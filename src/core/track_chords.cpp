// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_finding.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/core/transforms.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <numeric>
#include <span>
#include <utility>

namespace modal::core
{

std::vector<LaneChord> trackChords(const Song& song, TrackId id,
                                   const std::function<bool(Tick first, Tick tick)>& together,
                                   OwnChords own)
{
    return findTrackChords(song, id, together, own).chords;
}

namespace
{

// A bar's notes, or none outside the bars kept.
std::span<const Event> notesIn(const TrackChordBars& bars, std::int64_t bar)
{
    if (bar < bars.first || bar >= bars.first + std::ssize(bars.bars))
    {
        return {};
    }
    return bars.bars[static_cast<std::size_t>(bar - bars.first)].notes;
}

const TrackChordBars::Bar* barIn(const TrackChordBars& bars, std::int64_t bar)
{
    if (bar < bars.first || bar >= bars.first + std::ssize(bars.bars))
    {
        return nullptr;
    }
    return &bars.bars[static_cast<std::size_t>(bar - bars.first)];
}

} // namespace

TrackChords findTrackChords(const Song& song, TrackId id,
                            const std::function<bool(Tick first, Tick tick)>& together,
                            OwnChords own, const TrackChordBars* before)
{
    TrackChords result;
    const auto track = song.track(id);
    if (!track || track->percussion)
    {
        return result;
    }
    const auto& events = song.events(id);
    const auto all = events.all();
    std::vector<std::size_t> notes;
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        if (all[i].isNote() && !all[i].muted)
        {
            notes.push_back(i);
        }
    }
    const auto objects = song.chordObjects(id);
    std::vector<LaneChord> chords;
    std::vector<ChordVoicing> voicings; // how each is voiced where it starts
    for (const auto& object : objects)
    {
        if (!object.muted)
        {
            chords.push_back({object.start, object.end(), object.chord});
            voicings.emplace_back();
        }
    }
    if (!notes.empty())
    {
        // Where the song's sections start, and its end, as the finder keeps each chord within one.
        std::vector<Tick> sections;
        for (std::size_t s = 0; s <= song.sections().size(); ++s)
        {
            sections.push_back(song.sectionStart(s));
        }
        const auto& meter = song.meter(id);
        const auto grid = std::max<Tick>(track->grid.toTicks(song.ppqn()), 1);
        const auto snap = [&meter, grid](Tick tick) { return nearestGridLine(meter, tick, grid); };
        // Each note in the bar it was meant for, by its nearest grid line, as a downbeat's notes
        // are often played fractionally before the bar line (decided 23 December 2026). Snapping
        // keeps their order, so a bar's notes stay together.
        std::vector<std::int64_t> bars;
        bars.reserve(notes.size());
        for (const auto i : notes)
        {
            bars.push_back(meter.toBarBeatTick(snap(all[i].tick)).bar);
        }
        auto& kept = result.bars;
        kept.first = bars.front();
        kept.bars.resize(static_cast<std::size_t>(bars.back() - bars.front() + 1));
        for (std::size_t n = 0; n < notes.size(); ++n)
        {
            kept.bars[static_cast<std::size_t>(bars[n] - kept.first)].notes.push_back(
                all[notes[n]]);
        }
        kept.pedals = sustainHeard(events, sections.back());
        // The pedal holds notes on past their bars, so a change to it finds every bar again.
        const bool comparable = before != nullptr && before->pedals == kept.pedals;
        std::vector<ChordObject> known(objects.begin(), objects.end());
        std::vector<ChordObject> found;
        // A bar at a time, as , h f finds them, so that whether there's a tune on top or a bass
        // line under is decided near each bar, not once for the whole track; but each found with
        // the bars either side, so a chord at a bar's end sees where the next begins, and one
        // starting a bar sees the line it continues. Only the chords starting in the bar are kept.
        auto first = bars.begin();
        for (auto bar = bars.front(); bar <= bars.back(); ++bar)
        {
            first = std::ranges::lower_bound(first, bars.end(), bar - 1);
            const auto last = std::ranges::upper_bound(first, bars.end(), bar + 1);
            if (first == last)
            {
                continue;
            }
            auto& record = kept.bars[static_cast<std::size_t>(bar - kept.first)];
            record.searched = true;
            // The chords found before it that its window's notes could fall within.
            const auto reach = meter.barStart(std::max(bar - 1, kept.first));
            std::ranges::copy_if(found, std::back_inserter(record.before),
                                 [reach](const ChordObject& chord) { return chord.end() > reach; });
            const auto* was = comparable ? barIn(*before, bar) : nullptr;
            const bool same =
                was != nullptr && was->searched && was->before == record.before &&
                std::ranges::all_of(
                    std::array{bar - 1, bar, bar + 1}, [&](std::int64_t near)
                    { return std::ranges::equal(notesIn(*before, near), notesIn(kept, near)); });
            if (same)
            {
                record.chords = was->chords;
                record.voicings = was->voicings;
            }
            else
            {
                ++result.searched;
                const auto from = meter.barStart(bar);
                const auto to = meter.barStart(bar + 1);
                const std::span<const std::size_t> window{notes.begin() + (first - bars.begin()),
                                                          notes.begin() + (last - bars.begin())};
                ChordFinding how{
                    .meter = meter, .sections = sections, .existing = known, .together = together};
                how.own = own;
                how.pedals = kept.pedals;
                how.voiced = false;
                how.snap = snap;
                how.shortest = grid;
                auto inWindow = findChords(events, window, how);
                for (std::size_t i = 0; i < inWindow.objects.size(); ++i)
                {
                    if (inWindow.objects[i].start >= from && inWindow.objects[i].start < to)
                    {
                        record.chords.push_back(std::move(inWindow.objects[i]));
                        record.voicings.push_back(std::move(inWindow.voicings[i]));
                    }
                }
            }
            for (std::size_t i = 0; i < record.chords.size(); ++i)
            {
                const auto& chord = record.chords[i];
                chords.push_back({chord.start, chord.end(), chord.chord});
                voicings.push_back(record.voicings[i]);
                known.insert(std::ranges::upper_bound(known, chord.start, {}, &ChordObject::start),
                             chord);
                found.push_back(chord);
            }
        }
    }
    std::vector<std::size_t> order(chords.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::ranges::stable_sort(order, {}, [&](std::size_t i) { return chords[i].start; });
    // A chord struck again is shown held, unless voiced anew; each compared with the one shown.
    const ChordVoicing* shown = nullptr;
    for (const auto i : order)
    {
        if (!result.chords.empty() && result.chords.back().chord == chords[i].chord &&
            !(shown != nullptr && voicedAnew(*shown, voicings[i])))
        {
            result.chords.back().end = std::max(result.chords.back().end, chords[i].end);
        }
        else
        {
            result.chords.push_back(chords[i]);
            shown = &voicings[i];
        }
    }
    return result;
}

bool TrackChordCache::Entry::operator==(const Entry& other) const
{
    // All but the chords found from them.
    return events == other.events && sameButNotes(other);
}

bool TrackChordCache::Entry::sameButNotes(const Entry& other) const
{
    return objects == other.objects && meter == other.meter && sections == other.sections &&
           grid == other.grid && percussion == other.percussion && tempo == other.tempo &&
           window == other.window && own == other.own;
}

std::span<const LaneChord> TrackChordCache::chords(const Song& song, TrackId id,
                                                   std::chrono::milliseconds window, OwnChords own)
{
    // Forgets tracks the song no longer has.
    std::erase_if(entries_, [&](const auto& entry) { return !song.track(entry.first); });
    const auto track = song.track(id);
    if (!track)
    {
        return {};
    }
    const auto objects = song.chordObjects(id);
    const auto tempo = song.tempo().changes();
    Entry key{.events = song.eventSnapshot(id),
              .objects = {objects.begin(), objects.end()},
              .meter = song.meter(id),
              .sections = {},
              .grid = track->grid.toTicks(song.ppqn()),
              .percussion = track->percussion,
              .tempo = {tempo.begin(), tempo.end()},
              .window = window,
              .own = {own.begin(), own.end()},
              .chords = {},
              .bars = {}};
    for (std::size_t s = 0; s <= song.sections().size(); ++s)
    {
        key.sections.push_back(song.sectionStart(s));
    }
    auto& kept = entries_[id];
    if (const auto at = std::ranges::find(kept, key); at != kept.end())
    {
        std::rotate(kept.begin(), at, at + 1);
        return kept.front().chords;
    }
    // The latest found from the same song but for the notes, to keep the bars an edit leaves.
    const auto like =
        std::ranges::find_if(kept, [&](const Entry& entry) { return entry.sameButNotes(key); });
    const auto& tempoMap = song.tempo();
    auto found = findTrackChords(
        song, id, [&](Tick first, Tick tick)
        { return tempoMap.toTime(tick) - tempoMap.toTime(first) <= window; }, own,
        like != kept.end() ? &like->bars : nullptr);
    key.chords = std::move(found.chords);
    key.bars = std::move(found.bars);
    ++found_;
    searched_ += found.searched;
    kept.insert(kept.begin(), std::move(key));
    if (kept.size() > kKept)
    {
        kept.pop_back();
    }
    return kept.front().chords;
}

} // namespace modal::core
