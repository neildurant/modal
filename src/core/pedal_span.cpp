// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/pedal_span.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/track_chords.hpp>

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <variant>
#include <vector>

namespace modal::core
{

namespace
{

using std::chrono::milliseconds;

bool isSustain(const Event& event)
{
    const auto* change = std::get_if<ControlChange>(&event.data);
    return change != nullptr && change->controller == kSustain;
}

// Something heard, a note or a chord object, from its start to its end.
struct Sound
{
    Tick start;
    Tick end;
};

// What's heard, in order of start.
std::vector<Sound> soundsOf(const PedalMusic& music)
{
    std::vector<Sound> sounds;
    for (const auto& event : music.events.all())
    {
        if (const auto* note = std::get_if<Note>(&event.data); note != nullptr && !event.muted)
        {
            sounds.push_back({event.tick, event.tick + note->duration});
        }
    }
    for (const auto& object : music.objects)
    {
        if (!object.muted)
        {
            sounds.push_back({object.start, object.end()});
        }
    }
    std::ranges::stable_sort(sounds, {}, &Sound::start);
    return sounds;
}

// Everything struck on the track, what's struck together as one.
std::vector<Tick> strikes(std::span<const Sound> sounds, const TempoMap& tempo,
                          milliseconds together)
{
    std::vector<Tick> starts;
    for (const auto& sound : sounds)
    {
        if (starts.empty() || tempo.toTime(sound.start) - tempo.toTime(starts.back()) > together)
        {
            starts.push_back(sound.start);
        }
    }
    return starts;
}

// Where the track's harmony changes, each where the first of its notes is played.
std::vector<Tick> harmonyChanges(const PedalMusic& music, std::span<const Sound> sounds,
                                 milliseconds together)
{
    // Without the sustain, which these changes are to decide.
    EventList notes;
    for (const auto& event : music.events.all())
    {
        if (event.isNote())
        {
            notes.insert(event);
        }
    }
    const auto grid = std::max<Tick>(music.grid, 1);
    const auto found = findTrackChords(
        {.events = notes,
         .objects = music.objects,
         .meter = music.meter,
         .grid = grid,
         .sections = music.sections},
        [&](Tick first, Tick tick)
        { return music.tempo.toTime(tick) - music.tempo.toTime(first) <= together; });
    std::vector<Tick> changes;
    for (const auto& chord : found.chords)
    {
        // The lane puts a chord on its grid line; the pedal goes by when it's played.
        const auto played = std::ranges::find_if(
            sounds, [&](const Sound& sound)
            { return nearestGridLine(music.meter, sound.start, grid) == chord.start; });
        changes.push_back(played != sounds.end() ? played->start : chord.start);
    }
    std::ranges::sort(changes);
    const auto repeated = std::ranges::unique(changes);
    changes.erase(repeated.begin(), repeated.end());
    return changes;
}

std::vector<Tick> allChanges(const PedalSpan& span, const PedalMusic& music,
                             std::span<const Sound> sounds)
{
    return span.follow == PedalSpan::Follow::Harmony ? harmonyChanges(music, sounds, span.together)
                                                     : strikes(sounds, music.tempo, span.together);
}

// Those a span follows. The one before it counts where what was struck there still sounds, unless
// a span it runs on from has it already.
std::vector<Tick> changesIn(const PedalSpan& span, std::span<const Tick> all,
                            std::span<const Sound> sounds, bool runsOn)
{
    const auto first = std::ranges::lower_bound(all, span.start);
    const auto last = std::ranges::lower_bound(all, span.end());
    std::vector<Tick> changes;
    if (!runsOn && first != all.begin())
    {
        const auto before = *(first - 1);
        if (std::ranges::any_of(sounds,
                                [&](const Sound& sound)
                                {
                                    return sound.start >= before && sound.start < span.start &&
                                           sound.end > span.start;
                                }))
        {
            changes.push_back(before);
        }
    }
    changes.insert(changes.end(), first, last);
    return changes;
}

} // namespace

bool PedalSpan::valid() const
{
    const auto inRange = [](milliseconds time) { return time >= -kMaxTime && time <= kMaxTime; };
    return start >= 0 && length > 0 && inRange(lift) && inRange(press) && lift < press &&
           together >= milliseconds{0} && together <= kMaxTime;
}

bool PedalSpan::owns(const Event& event) const
{
    return isSustain(event) && event.tick >= start && event.tick < end();
}

std::vector<Tick> pedalChanges(const PedalSpan& span, const PedalMusic& music)
{
    const auto sounds = soundsOf(music);
    return changesIn(span, allChanges(span, music, sounds), sounds, false);
}

EventList withPedalSpans(const PedalMusic& music, std::span<const PedalSpan> spans)
{
    std::vector<PedalSpan> playing;
    std::ranges::copy_if(spans, std::back_inserter(playing),
                         [](const PedalSpan& span) { return !span.muted; });
    if (playing.empty())
    {
        return music.events;
    }
    // A muted pedal event says nothing of where the pedal is, so those outside the spans are put
    // back afterwards.
    EventList events;
    std::vector<Event> muted;
    for (const auto& event : music.events.all())
    {
        if (!event.muted || !isSustain(event))
        {
            events.insert(event);
        }
        else if (std::ranges::none_of(playing,
                                      [&](const PedalSpan& span) { return span.owns(event); }))
        {
            muted.push_back(event);
        }
    }
    const auto sounds = soundsOf(music);
    const auto shifted = [&](Tick tick, milliseconds by)
    {
        const auto time = music.tempo.toTime(tick) + by;
        return time.count() < 0 ? Tick{0} : music.tempo.toTickExtended(time);
    };
    // Finding the harmony is the costly part, so spans alike share it.
    std::vector<std::pair<PedalSpan, std::vector<Tick>>> known;
    const auto changesFor = [&](const PedalSpan& span) -> const std::vector<Tick>&
    {
        const auto at = std::ranges::find_if(
            known, [&](const auto& each)
            { return each.first.follow == span.follow && each.first.together == span.together; });
        return at != known.end() ? at->second
                                 : known.emplace_back(span, allChanges(span, music, sounds)).second;
    };
    // Spans that touch are pedalled as one, each change by the settings of the span it's in.
    for (std::size_t first = 0; first < playing.size();)
    {
        auto next = first + 1;
        while (next < playing.size() && playing[next].start == playing[next - 1].end())
        {
            ++next;
        }
        const auto run = std::span{playing}.subspan(first, next - first);
        const auto from = run.front().start;
        const auto to = run.back().end();
        std::vector<Tick> changes;
        for (std::size_t i = 0; i < run.size(); ++i)
        {
            const auto those = changesIn(run[i], changesFor(run[i]), sounds, i > 0);
            changes.insert(changes.end(), those.begin(), those.end());
        }
        const auto spanAt = [&](Tick tick) -> const PedalSpan&
        {
            const auto after = std::ranges::upper_bound(run, tick, {}, &PedalSpan::start);
            return after == run.begin() ? run.front() : *(after - 1);
        };
        Tick end = from;
        for (const auto& sound : sounds)
        {
            if (sound.start < to)
            {
                end = std::max(end, sound.end);
            }
        }
        const PedalTiming timing{[&](Tick tick) { return shifted(tick, spanAt(tick).lift); },
                                 [&](Tick tick) { return shifted(tick, spanAt(tick).press); }};
        // It never refuses: it only replaces the sustain in its stretch.
        events = std::get<EventList>(repedal(events, from, to, changes, end, timing));
        first = next;
    }
    for (auto& event : muted)
    {
        events.insert(std::move(event));
    }
    return events;
}

} // namespace modal::core
