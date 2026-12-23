// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_finding.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/core/transforms.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace modal::core
{

std::vector<LaneChord> trackChords(const Song& song, TrackId id,
                                   const std::function<bool(Tick first, Tick tick)>& together,
                                   OwnChords own)
{
    const auto track = song.track(id);
    if (!track || track->percussion)
    {
        return {};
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
    for (const auto& object : objects)
    {
        if (!object.muted)
        {
            chords.push_back({object.start, object.end(), object.chord});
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
        const auto pedals = sustainHeard(events, sections.back());
        std::vector<ChordObject> known(objects.begin(), objects.end());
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
            const auto from = meter.barStart(bar);
            const auto to = meter.barStart(bar + 1);
            const std::span<const std::size_t> window{notes.begin() + (first - bars.begin()),
                                                      notes.begin() + (last - bars.begin())};
            ChordFinding how{
                .meter = meter, .sections = sections, .existing = known, .together = together};
            how.own = own;
            how.pedals = pedals;
            how.voiced = false;
            how.snap = snap;
            how.shortest = grid;
            for (auto& found : findChords(events, window, how).objects)
            {
                if (found.start < from || found.start >= to)
                {
                    continue;
                }
                chords.push_back({found.start, found.end(), found.chord});
                known.insert(std::ranges::upper_bound(known, found.start, {}, &ChordObject::start),
                             std::move(found));
            }
        }
    }
    std::ranges::sort(chords, {}, &LaneChord::start);
    std::vector<LaneChord> held;
    for (auto& chord : chords)
    {
        if (!held.empty() && held.back().chord == chord.chord)
        {
            held.back().end = std::max(held.back().end, chord.end);
        }
        else
        {
            held.push_back(std::move(chord));
        }
    }
    return held;
}

bool TrackChordCache::Entry::operator==(const Entry& other) const
{
    // All but the chords found from them.
    return events == other.events && objects == other.objects && meter == other.meter &&
           sections == other.sections && grid == other.grid && percussion == other.percussion &&
           tempo == other.tempo && window == other.window && own == other.own;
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
              .chords = {}};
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
    const auto& tempoMap = song.tempo();
    key.chords = trackChords(
        song, id, [&](Tick first, Tick tick)
        { return tempoMap.toTime(tick) - tempoMap.toTime(first) <= window; }, own);
    ++found_;
    kept.insert(kept.begin(), std::move(key));
    if (kept.size() > kKept)
    {
        kept.pop_back();
    }
    return kept.front().chords;
}

} // namespace modal::core
