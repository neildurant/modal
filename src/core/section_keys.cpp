// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/section_keys.hpp>

#include <algorithm>
#include <cstdint>
#include <utility>
#include <variant>

namespace modal::core
{

namespace
{

// A key is clear where it matches this well, and by this much better than any other: starting
// values from three recorded songs, whose doubtful stretches mostly lay between a key and its
// parallel minor or dominant, a few hundredths apart.
constexpr double kClearScore = 0.8;
constexpr double kClearMargin = 0.1;

// How far each side of a bar line is looked at for a change of key: at least so many bars, as
// fewer are often a passing chord or two, and at most so many, so a later change isn't mixed in.
constexpr std::int64_t kFewestBars = 8;
constexpr std::int64_t kMostBars = 16;

struct Clear
{
    Key key;
    double score = 0;
};

std::optional<Clear> clearKey(std::span<const Sounding> notes, std::span<const Scale> scales)
{
    if (notes.size() < kEnoughForKey)
    {
        return std::nullopt;
    }
    const auto matches = matchKeys(notes, scales);
    if (matches.size() < 2 || matches[0].score < kClearScore ||
        matches[0].score - matches[1].score < kClearMargin)
    {
        return std::nullopt;
    }
    return Clear{matches[0].key, matches[0].score};
}

// Whether two keys have the same notes, as a major key and its relative minor do.
bool sameNotes(const Key& a, const Key& b)
{
    for (int pitch = 60; pitch < 72; ++pitch)
    {
        if (a.holds(pitch) != b.holds(pitch))
        {
            return false;
        }
    }
    return true;
}

} // namespace

std::vector<Sounding> pitchedSoundings(const Song& song, Tick from, Tick to)
{
    std::vector<Sounding> notes;
    for (const auto& track : song.tracks())
    {
        if (track->percussion)
        {
            continue;
        }
        for (const auto& event : song.soundingEvents(track->id()).startingIn(from, to))
        {
            if (const auto* note = std::get_if<Note>(&event.data); note != nullptr && !event.muted)
            {
                const auto end = std::min(event.tick + note->duration, to);
                notes.push_back({note->pitch, std::max<Tick>(end - event.tick, 1)});
            }
        }
    }
    return notes;
}

SectionKey findSectionKey(const Song& song, std::size_t section, std::span<const Scale> scales)
{
    SectionKey result;
    const auto start = song.sectionStart(section);
    const auto end = song.sectionStart(section + 1);
    if (const auto whole = clearKey(pitchedSoundings(song, start, end), scales))
    {
        result.clear = whole->key;
    }
    // At each bar line, the bars before against those after. The same change shows at several
    // lines near it, of which the best matched is kept.
    const auto& meter = song.meter();
    const auto first = meter.toBarBeatTick(start).bar;
    const auto last = meter.toBarBeatTick(std::max(end - 1, start)).bar + 1;
    double best = 0;
    for (auto bar = first + kFewestBars; bar + kFewestBars <= last; ++bar)
    {
        const auto at = meter.barStart(bar);
        const auto from = std::max(meter.barStart(std::max(bar - kMostBars, first)), start);
        const auto to = std::min(meter.barStart(std::min(bar + kMostBars, last)), end);
        const auto before = clearKey(pitchedSoundings(song, from, at), scales);
        const auto after = before ? clearKey(pitchedSoundings(song, at, to), scales) : std::nullopt;
        if (!after || sameNotes(before->key, after->key))
        {
            continue;
        }
        const auto score = before->score + after->score;
        const bool again = !result.changes.empty() && result.changes.back().before == before->key &&
                           result.changes.back().after == after->key;
        if (!again)
        {
            result.changes.push_back({before->key, after->key, at});
            best = score;
        }
        else if (score > best)
        {
            result.changes.back().at = at;
            best = score;
        }
    }
    return result;
}

const Key* SectionKeys::at(const Song& song, Tick tick)
{
    std::vector<std::shared_ptr<const EventList>> events;
    for (const auto& track : song.tracks())
    {
        if (!track->percussion)
        {
            events.push_back(song.soundingSnapshot(track->id()));
        }
    }
    std::vector<Tick> starts;
    for (std::size_t index = 0; index <= song.sections().size(); ++index)
    {
        starts.push_back(song.sectionStart(index));
    }
    if (events != events_ || starts != starts_)
    {
        events_ = std::move(events);
        starts_ = std::move(starts);
        keys_.clear();
        for (std::size_t section = 0; section < song.sections().size(); ++section)
        {
            const auto notes = pitchedSoundings(song, starts_[section], starts_[section + 1]);
            const auto keys = notes.size() >= kEnoughForKey ? suggestKeys(notes, builtInScales())
                                                            : std::vector<Key>{};
            keys_.push_back(keys.empty() ? std::nullopt : std::optional{keys.front()});
        }
    }
    if (keys_.empty())
    {
        return nullptr;
    }
    const auto& key = keys_[std::min(song.sectionAt(tick), keys_.size() - 1)];
    return key ? &*key : nullptr;
}

const Key* chordSpellingKey(const Song& song, std::optional<TrackId> track, Tick tick,
                            const Key* guessed)
{
    const auto* found = track ? song.track(*track) : nullptr;
    if (found != nullptr && found->percussion)
    {
        return nullptr;
    }
    if (const auto* key = song.keyAt(tick))
    {
        return key;
    }
    return guessed;
}

} // namespace modal::core
