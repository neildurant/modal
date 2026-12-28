// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/merge.hpp>
#include <modal/core/playback_transform.hpp>
#include <modal/core/ramp.hpp>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

namespace modal::core
{
namespace
{

bool sameOffset(const TimeOffset& a, const TimeOffset& b)
{
    return a.amount() == b.amount() && (a.amount() == 0 || a.musical() == b.musical());
}

// Whether two tracks quantise alike as they play, a grid left to the track's being its own.
bool sameQuantize(const Track& a, const Track& b)
{
    const auto& x = a.quantize;
    const auto& y = b.quantize;
    if (!x.on || !y.on)
    {
        return x.on == y.on;
    }
    return x.grid.value_or(a.grid) == y.grid.value_or(b.grid) && x.strength == y.strength &&
           x.swing == y.swing && x.move == y.move;
}

// Nearest tick in elapsed time, with a tie going to the earlier tick, as Freeze rounds.
Tick nearestTick(const TempoMap& tempo, std::chrono::nanoseconds time)
{
    const auto before = tempo.toTick(time);
    const auto since = time - tempo.toTime(before);
    const auto until = tempo.toTime(before + 1) - time;
    return since > until ? before + 1 : before;
}

// What one source brings: its events, ramps and chord objects, at ticks from the song's start.
struct Prepared
{
    std::vector<Event> events;
    std::vector<ControllerRamp> ramps;
    std::vector<ChordObject> chords;
};

std::variant<Prepared, MergeRefusal> prepare(const Song& song, const Track& source,
                                             const Track& target, MergeSound sound, Merged& merged)
{
    const auto id = source.id();
    const auto refuse = [&](Tick at, std::string why) -> std::variant<Prepared, MergeRefusal>
    { return MergeRefusal{id, at, std::move(why)}; };
    const auto ramps = song.ramps(id);
    Prepared prepared;
    prepared.ramps.assign(ramps.begin(), ramps.end());
    const auto chords = song.chordObjects(id);
    prepared.chords.assign(chords.begin(), chords.end());
    // What it performs, but for its ramps' points, as the ramps make them again.
    EventList performed;
    for (const auto& event : song.performedEvents(id).all())
    {
        if (!ownedByRamp(event, ramps))
        {
            performed.insert(event);
        }
    }
    if (sound == MergeSound::AsStored)
    {
        prepared.events.assign(performed.all().begin(), performed.all().end());
        return prepared;
    }

    // Its quantise first, where the target's wouldn't do the same, as playback quantises
    // before offsetting.
    std::vector<Event> events;
    if (source.quantize.on && !sameQuantize(source, target))
    {
        auto result = playbackQuantized(song, source, performed);
        if (auto* quantized = std::get_if<QuantizedTrack>(&result))
        {
            merged.leftInPlace += quantized->leftInPlace;
            prepared.chords = std::move(quantized->chords);
            for (auto& event : quantized->events)
            {
                events.push_back(std::move(event.event));
            }
        }
        else
        {
            merged.quantizeFallback = true;
        }
    }
    if (events.empty())
    {
        events.assign(performed.all().begin(), performed.all().end());
    }

    // Heard through the source's settings, then stored so the target's give the same.
    const auto& tempo = song.tempo();
    const auto& from = source.timeOffset;
    const auto& to = target.timeOffset;
    const bool timing = !sameOffset(from, to);
    const auto moved = [&](Tick tick) -> std::optional<Tick>
    {
        if (!timing)
        {
            return tick;
        }
        if (from.musical() && to.musical())
        {
            const auto by = from.amount() - to.amount();
            if ((by < 0 && tick < -by) || (by > 0 && tick > std::numeric_limits<Tick>::max() - by))
            {
                return std::nullopt;
            }
            return tick + by;
        }
        auto time = from.at(tempo, tick);
        Tick undone = 0;
        if (to.musical())
        {
            undone = -to.amount();
        }
        else
        {
            time -= std::chrono::milliseconds{to.amount()};
        }
        if (time < std::chrono::nanoseconds{0})
        {
            return std::nullopt;
        }
        const auto result = nearestTick(tempo, time) + undone;
        if (result < 0)
        {
            return std::nullopt;
        }
        return result;
    };
    const auto pitched = [&](std::uint8_t pitch) -> std::optional<std::uint8_t>
    {
        const auto heard = playbackPitch(pitch, source.transpose);
        return heard ? playbackPitch(*heard, -target.transpose) : std::nullopt;
    };

    // Each pitch's previous note before and after moving, to keep overlaps already there but
    // refuse a collision made by rounding two starts onto one tick, as Freeze does.
    struct Previous
    {
        Event before;
        Event after;
    };
    std::array<std::optional<Previous>, 128> previous{};
    const std::string outside = "would put a note outside MIDI pitches 0 to 127";
    for (const auto& original : events)
    {
        auto event = original;
        const auto start = moved(event.tick);
        if (!start)
        {
            return refuse(original.tick, "The time offsets would move an event out of the song");
        }
        event.tick = *start;
        if (auto* note = std::get_if<Note>(&event.data))
        {
            const auto pitch = pitched(note->pitch);
            if (!pitch)
            {
                return refuse(original.tick, "Transposing " + outside);
            }
            note->pitch = *pitch;
            note->velocity = playbackVelocity(
                playbackVelocity(note->velocity, source.velocityOffset), -target.velocityOffset);
            if (note->duration > std::numeric_limits<Tick>::max() - original.tick)
            {
                return refuse(original.tick, "A note's end is outside the tick range");
            }
            const auto end = moved(original.tick + note->duration);
            if (!end)
            {
                return refuse(original.tick,
                              "The time offsets would move a note's end out of the song");
            }
            if (note->duration > 0 && *end <= event.tick)
            {
                return refuse(original.tick, "Rounding to ticks would give a note no length");
            }
            note->duration = *end - event.tick;
            if (timing)
            {
                auto& last = previous[note->pitch];
                if (last)
                {
                    const auto& before = std::get<Note>(last->before.data);
                    const auto& after = std::get<Note>(last->after.data);
                    const bool metBefore = last->before.tick == original.tick ||
                                           last->before.tick + before.duration > original.tick;
                    const bool meetNow = last->after.tick == event.tick ||
                                         last->after.tick + after.duration > event.tick;
                    if (!metBefore && meetNow)
                    {
                        return refuse(original.tick,
                                      "Rounding to ticks would make notes of one pitch collide");
                    }
                }
                last = Previous{original, event};
            }
        }
        else if (auto* pressure = std::get_if<PolyPressure>(&event.data))
        {
            const auto pitch = pitched(pressure->pitch);
            if (!pitch)
            {
                return refuse(original.tick, "Transposing polyphonic pressure " + outside);
            }
            pressure->pitch = *pitch;
        }
        prepared.events.push_back(std::move(event));
    }
    for (auto& ramp : prepared.ramps)
    {
        const auto start = moved(ramp.start);
        const auto end = moved(ramp.end());
        if (!start || !end || *end <= *start)
        {
            return refuse(ramp.start, "The time offsets would move a ramp out of the song");
        }
        ramp.start = *start;
        ramp.length = *end - *start;
    }
    // A chord object as the source's settings play it: moved, transposed with its register, and
    // offset in velocity.
    const int semitones = source.transpose - target.transpose;
    for (auto& object : prepared.chords)
    {
        const auto start = moved(object.start);
        const auto end = moved(object.end());
        if (!start || !end || *end <= *start)
        {
            return refuse(object.start, "The time offsets would move a chord out of the song");
        }
        const int registerPitch = object.registerPitch + semitones;
        if (registerPitch < 0 || registerPitch > 127)
        {
            return refuse(object.start, "Transposing a chord " + outside);
        }
        object.start = *start;
        object.length = *end - *start;
        if (semitones != 0)
        {
            object.chord = transposedChord(object.chord, semitones);
            object.registerPitch = registerPitch;
        }
        object.velocity = playbackVelocity(
            playbackVelocity(static_cast<std::uint8_t>(object.velocity), source.velocityOffset),
            -target.velocityOffset);
    }
    return prepared;
}

} // namespace

std::vector<MergeDifference> mergeDifferences(const Song& song, std::span<const TrackId> sources,
                                              TrackId target)
{
    std::vector<MergeDifference> result;
    const auto* to = song.track(target);
    if (to == nullptr)
    {
        return result;
    }
    for (const auto id : sources)
    {
        const auto* from = song.track(id);
        if (from == nullptr || id == target)
        {
            continue;
        }
        const MergeDifference difference{
            .source = id,
            .transpose = from->transpose != to->transpose,
            .velocity = from->velocityOffset != to->velocityOffset,
            .timeOffset = !sameOffset(from->timeOffset, to->timeOffset),
            .quantize = !sameQuantize(*from, *to),
            .drumMap = from->drumMap && to->drumMap && *from->drumMap != *to->drumMap,
        };
        if (difference.settings() || difference.drumMap)
        {
            result.push_back(difference);
        }
    }
    return result;
}

std::variant<Merged, MergeRefusal> mergeTracks(Song& song, std::span<const TrackId> sources,
                                               TrackId target, MergeSound sound)
{
    const auto refuse = [](TrackId track, Tick at, std::string why)
    { return MergeRefusal{track, at, std::move(why)}; };
    const auto* to = song.track(target);
    if (to == nullptr)
    {
        return refuse(target, 0, "No track to merge into");
    }
    if (sources.empty())
    {
        return refuse(target, 0, "No tracks to merge");
    }
    Merged merged;
    std::vector<Prepared> prepared;
    for (std::size_t i = 0; i < sources.size(); ++i)
    {
        const auto id = sources[i];
        const auto* from = song.track(id);
        if (from == nullptr)
        {
            return refuse(id, 0, "No track to merge");
        }
        if (id == target)
        {
            return refuse(id, 0, "A track can't be merged into itself");
        }
        if (std::find(sources.begin(), sources.begin() + static_cast<std::ptrdiff_t>(i), id) !=
            sources.begin() + static_cast<std::ptrdiff_t>(i))
        {
            return refuse(id, 0, "The same track is merged twice");
        }
        auto result = prepare(song, *from, *to, sound, merged);
        if (auto* refusal = std::get_if<MergeRefusal>(&result))
        {
            return std::move(*refusal);
        }
        if (const auto& chords = std::get<Prepared>(result).chords;
            to->percussion && !chords.empty())
        {
            return refuse(id, chords.front().start,
                          "Its chord objects can't go on " + to->name +
                              ", a percussion track: , h b bakes them into notes first");
        }
        prepared.push_back(std::get<Prepared>(std::move(result)));
    }

    // A ramp mustn't meet another of its controller, the target's or another source's.
    std::vector<ControllerRamp> ramps{song.ramps(target).begin(), song.ramps(target).end()};
    for (std::size_t i = 0; i < prepared.size(); ++i)
    {
        for (const auto& ramp : prepared[i].ramps)
        {
            const auto met = std::ranges::find_if(ramps, [&](const ControllerRamp& other)
                                                  { return other.collides(ramp); });
            if (met != ramps.end())
            {
                return refuse(sources[i], ramp.start,
                              "Its " + toString(ramp.lane) + " ramp would meet one already on " +
                                  to->name);
            }
            ramps.push_back(ramp);
        }
    }
    // Nor a chord object another on the target, the target's or another source's.
    std::vector<ChordObject> chords{song.chordObjects(target).begin(),
                                    song.chordObjects(target).end()};
    for (std::size_t i = 0; i < prepared.size(); ++i)
    {
        for (const auto& object : prepared[i].chords)
        {
            if (std::ranges::any_of(chords, [&](const ChordObject& other)
                                    { return other.collides(object); }))
            {
                return refuse(sources[i], object.start,
                              "Its chord would overlap one already on " + to->name);
            }
            chords.push_back(object);
        }
    }

    Song result = song;
    const auto edit = result.updateTrackContent(
        target,
        [&](EventList& events, std::vector<ControllerRamp>& kept,
            std::vector<ChordObject>& keptChords)
        {
            for (auto& piece : prepared)
            {
                merged.events += piece.events.size();
                merged.ramps += piece.ramps.size();
                merged.chords += piece.chords.size();
                events = core::merged(events, std::move(piece.events));
                kept.insert(kept.end(), piece.ramps.begin(), piece.ramps.end());
                keptChords.insert(keptChords.end(), piece.chords.begin(), piece.chords.end());
            }
        });
    if (!edit.done())
    {
        const std::string what = edit.chord ? "a chord" : "a ramp";
        return refuse(target, 0,
                      edit.refusal == Song::RampRefusal::CrossesSection
                          ? "The time offsets would move " + what + " across a section's start"
                          : "The time offsets would move " + what + " past the song's end");
    }
    song = std::move(result);
    return merged;
}

} // namespace modal::core
