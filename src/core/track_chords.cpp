// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_finding.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/core/transforms.hpp>

#include <algorithm>
#include <cstddef>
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
        // A bar at a time, as , h f finds them, so that whether there's a tune on top or a bass
        // line under is decided for each bar, not once for the whole track.
        std::vector<ChordObject> known(objects.begin(), objects.end());
        std::size_t next = 0;
        while (next < notes.size())
        {
            const auto bar = meter.toBarBeatTick(all[notes[next]].tick).bar;
            const auto end = meter.barStart(bar + 1);
            std::vector<std::size_t> inBar;
            for (; next < notes.size() && all[notes[next]].tick < end; ++next)
            {
                inBar.push_back(notes[next]);
            }
            ChordFinding how{
                .meter = meter, .sections = sections, .existing = known, .together = together};
            how.own = own;
            how.snap = [&meter, grid](Tick tick) { return nearestGridLine(meter, tick, grid); };
            how.shortest = grid;
            for (auto& found : findChords(events, inBar, how).objects)
            {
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

} // namespace modal::core
