// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/ramp.hpp>
#include <modal/core/tempo_shaping.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace modal::core
{

namespace
{

// Allows for a tempo at the very end of the range, or a step, not being exact in BPM.
constexpr double kBpmRounding = 1e-3;

// The first tick from an edge of a range that isn't a playing ramp's last, where a change would
// be hidden.
Tick edgeAfterRamp(const Song& song, Tick edge)
{
    return std::ranges::any_of(song.tempoRamps(), [&](const TempoRamp& ramp)
                               { return !ramp.muted && ramp.end() == edge; })
               ? edge + 1
               : edge;
}

bool startsSection(const Song& song, Tick tick)
{
    return song.sectionStart(song.sectionAt(tick)) == tick;
}

bool hidden(const Song& song, Tick tick)
{
    return std::ranges::any_of(song.tempoRamps(), [&](const TempoRamp& ramp)
                               { return !ramp.muted && ramp.owns(tick); });
}

// Whether any of a ramp's time is between two changes.
bool rampBetween(const Song& song, Tick before, Tick after, bool mutedToo)
{
    return std::ranges::any_of(
        song.tempoRamps(), [&](const TempoRamp& ramp)
        { return (mutedToo || !ramp.muted) && ramp.start < after && ramp.end() > before; });
}

// Removes the changes at the ticks, returning how many.
std::size_t removeChanges(Song& song, const std::vector<Tick>& ticks)
{
    if (!ticks.empty())
    {
        song.updateTempoChanges(
            [&](std::vector<TempoChange>& changes)
            {
                std::erase_if(changes, [&](const TempoChange& change)
                              { return std::ranges::binary_search(ticks, change.tick); });
            });
    }
    return ticks.size();
}

// The changes that play, with the sections' own, in tick order.
std::vector<TempoChange> plainChanges(const Song& song)
{
    std::vector<TempoChange> result;
    for (const auto& written : song.writtenTempo())
    {
        if (!written.ramp && !written.change.muted && !hidden(song, written.change.tick))
            result.push_back(written.change);
    }
    return result;
}

} // namespace

std::optional<Tempo> TempoScale::of(Tempo tempo) const
{
    const double bpm = kind == Kind::Percent ? tempo.bpm() * amount / 100 : tempo.bpm() + amount;
    const double lowest = Tempo{Tempo::kMaxMicrosPerQuarter}.bpm();
    const double highest = Tempo{Tempo::kMinMicrosPerQuarter}.bpm();
    if (!std::isfinite(bpm) || bpm < lowest - kBpmRounding || bpm > highest + kBpmRounding)
        return std::nullopt;
    return Tempo::fromBpm(bpm);
}

std::string TempoScale::text() const
{
    std::array<char, 64> buffer{};
    const auto [end, error] = std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                                            std::abs(amount), std::chars_format::fixed);
    const std::string number{buffer.data(), end};
    return kind == Kind::Percent ? number + "%" : (amount < 0 ? "-" : "+") + number;
}

std::optional<TempoScale> parseTempoScale(std::string_view text)
{
    while (text.starts_with(' '))
        text.remove_prefix(1);
    while (text.ends_with(' '))
        text.remove_suffix(1);
    const bool percent = text.ends_with('%');
    const bool negative = text.starts_with('-');
    if (percent)
        text.remove_suffix(1);
    else if (negative || text.starts_with('+'))
        text.remove_prefix(1);
    else
        return std::nullopt;
    double number = 0;
    const auto [end, error] =
        std::from_chars(text.data(), text.data() + text.size(), number, std::chars_format::fixed);
    if (error != std::errc{} || end != text.data() + text.size() || text.starts_with('-') ||
        !std::isfinite(number) || number > 100'000)
        return std::nullopt;
    number = std::round(number * 100) / 100;
    if (percent)
        return number > 0 ? std::optional{TempoScale{TempoScale::Kind::Percent, number}}
                          : std::nullopt;
    return TempoScale{TempoScale::Kind::Offset, negative && number > 0 ? -number : number};
}

TempoScaleResult scaleTempo(Song& song, Tick from, Tick to, TempoScale scale)
{
    from = std::max(from, Tick{0});
    to = std::min(to, song.end());
    if (from >= to)
        return {};

    const auto ramps = song.tempoRamps();
    const auto outside = [&](const TempoRamp& ramp)
    { return ramp.end() <= from || ramp.start >= to; };
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        if (!outside(ramps[i]) && (ramps[i].start < from || ramps[i].end() > to))
            return {.refusal = TempoScaleRefusal::PartOfRamp, .ramp = i};
    }
    if (scale.unchanged())
        return {};

    std::vector<std::pair<std::size_t, TempoRamp>> scaledRamps;
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        auto ramp = ramps[i];
        if (outside(ramp))
            continue;
        for (auto* tempo : {&ramp.from, &ramp.to})
        {
            const auto scaled = scale.of(*tempo);
            if (!scaled)
                return {.refusal = TempoScaleRefusal::OutOfRange, .tempo = *tempo};
            *tempo = *scaled;
        }
        scaledRamps.emplace_back(i, ramp);
    }

    // The tempo held into each edge, which a change there carries on, scaled or not. It's the
    // one before the edge, as a ramp starting on it could be taken away.
    const auto first = edgeAfterRamp(song, from);
    const auto last = edgeAfterRamp(song, to);
    const auto heldInto = [&](Tick tick)
    { return song.tempo().tempoAt(std::max(tick - 1, Tick{0})); };
    const auto atFirst = heldInto(first);
    const auto atLast = heldInto(last);

    TempoScaleResult result;
    auto edited = song;
    edited.updateTempoChanges(
        [&](std::vector<TempoChange>& changes)
        {
            const auto addAt = [&](Tick tick, Tempo tempo)
            {
                const auto there = std::ranges::find(changes, tick, &TempoChange::tick);
                if (there == changes.end())
                    changes.push_back({tick, tempo});
                else if (there->muted)
                    *there = {tick, tempo};
            };
            if (first < last)
                addAt(first, atFirst);
            for (auto& change : changes)
            {
                if (change.tick < first || change.tick >= last)
                    continue;
                if (const auto scaled = scale.of(change.tempo))
                    change.tempo = *scaled;
                else if (result.done())
                    result = {.refusal = TempoScaleRefusal::OutOfRange, .tempo = change.tempo};
            }
            if (last < song.end())
                addAt(last, atLast);
        });
    if (!result.done())
        return result;
    for (const auto& [index, ramp] : scaledRamps)
        edited.replaceTempoRamp(index, ramp);
    song = std::move(edited);
    return result;
}

std::size_t plainTempoChanges(const Song& song, Tick from, Tick to)
{
    return static_cast<std::size_t>(
        std::ranges::count_if(plainChanges(song), [&](const TempoChange& change)
                              { return change.tick >= from && change.tick < to; }));
}

std::size_t thinTempo(Song& song, Tick from, Tick to, Tick spacing, double step, Tick runGap)
{
    std::vector<TempoChange> changes;
    for (const auto& change : plainChanges(song))
    {
        if (change.tick >= from && change.tick < to)
            changes.push_back(change);
    }
    // Whether a run goes on from one change to the next.
    const auto joined = [&](const TempoChange& before, const TempoChange& after)
    {
        return after.tick - before.tick <= runGap && !startsSection(song, after.tick) &&
               !rampBetween(song, before.tick, after.tick, false);
    };
    std::vector<Tick> removed;
    std::size_t kept = 0;
    for (std::size_t i = 1; i < changes.size(); ++i)
    {
        const bool inside = joined(changes[i - 1], changes[i]) && i + 1 < changes.size() &&
                            joined(changes[i], changes[i + 1]);
        const auto change = std::abs(changes[i].tempo.bpm() - changes[kept].tempo.bpm());
        if (inside &&
            (changes[i].tick - changes[kept].tick < spacing || change < step - kBpmRounding))
            removed.push_back(changes[i].tick);
        else
            kept = i;
    }
    return removeChanges(song, removed);
}

std::size_t removeRepeatedTempo(Song& song, Tick from, Tick to)
{
    const auto changes = plainChanges(song);
    const auto written = song.writtenTempo();
    std::vector<Tick> removed;
    std::size_t kept = 0;
    for (std::size_t i = 1; i < changes.size(); ++i)
    {
        const auto before = changes[kept].tick;
        const auto tick = changes[i].tick;
        const bool mutedBetween = std::ranges::any_of(
            written, [&](const WrittenTempo& each)
            { return each.change.muted && each.change.tick > before && each.change.tick < tick; });
        if (tick >= from && tick < to && changes[i].tempo == changes[kept].tempo &&
            !startsSection(song, tick) && !mutedBetween && !rampBetween(song, before, tick, true))
            removed.push_back(tick);
        else
            kept = i;
    }
    return removeChanges(song, removed);
}

} // namespace modal::core
