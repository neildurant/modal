// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/event_register.hpp>
#include <modal/ui/event_text.hpp>

#include <algorithm>
#include <iterator>
#include <utility>
#include <variant>

namespace modal::ui
{

std::variant<PutAs, PutRefusal> putAs(const EventRegister& reg,
                                      const std::optional<core::EditTarget>& target, PutKind kind)
{
    if (reg.empty())
        return PutRefusal{"Nothing yanked or deleted to put", true};
    if (!reg.sections.empty())
        return PutRefusal{"The register holds sections: put them on the section strip", true};
    const bool intoTake = target && target->take;
    const PutRefusal oneTrack{
        "Only one track's events, without ramps or chord objects, go into a take"};
    if (!reg.wholeTracks.empty())
        return intoTake ? std::variant<PutAs, PutRefusal>{oneTrack} : PutAs::NewTracks;
    if (intoTake && kind == PutKind::Insert)
        return PutRefusal{"Not while editing a take"};
    if (intoTake && (reg.tracks.size() != 1 || rampCount(reg) > 0 || chordCount(reg) > 0))
        return oneTrack;
    return PutAs::Events;
}

Put putRegister(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at)
{
    // Into each track's own events, so what goes under a ramp is kept beneath it, with the
    // register's ramps and chord objects.
    Put put;
    const auto tracks = song.tracks();
    for (std::size_t i = 0; i < registerWidth(reg) && firstTrack + i < tracks.size(); ++i)
    {
        auto added = i < reg.tracks.size() ? reg.tracks[i] : std::vector<core::Event>{};
        auto ramps = i < reg.ramps.size() ? reg.ramps[i] : std::vector<core::ControllerRamp>{};
        auto chords = i < reg.chords.size() ? reg.chords[i] : std::vector<core::ChordObject>{};
        if (added.empty() && ramps.empty() && chords.empty())
        {
            continue;
        }
        for (auto& event : added)
        {
            event.tick += at;
        }
        for (auto& ramp : ramps)
        {
            ramp.start += at;
        }
        for (auto& chord : chords)
        {
            chord.start += at;
        }
        const auto id = tracks[firstTrack + i]->id();
        const auto count = added.size();
        const auto done = song.updateTrackContent(
            id,
            [&](core::EventList& source, std::vector<core::ControllerRamp>& kept,
                std::vector<core::ChordObject>& keptChords)
            {
                source = core::merged(source, std::move(added));
                std::ranges::copy(ramps, std::back_inserter(kept));
                std::ranges::copy(chords, std::back_inserter(keptChords));
                std::ranges::sort(keptChords, {}, &core::ChordObject::start);
            });
        if (!done.done())
        {
            put.refused = done;
            put.refusedTrack = id;
            return put;
        }
        put.events += count;
        put.ramps += ramps.size();
        put.chords += chords.size();
        ++put.tracks;
    }
    putBars(song, reg, firstTrack, at);
    return put;
}

void takeBars(EventRegister& reg, const core::Song& song, std::size_t first, core::Tick from)
{
    const auto tracks = song.tracks();
    const auto span = registerSpan(reg);
    reg.meters.clear();
    for (auto i = first; i < first + reg.tracks.size() && i < tracks.size(); ++i)
    {
        const auto& meter = song.meter(tracks[i]->id());
        core::MeterMap bars{song.ppqn(), meter.signatureAt(from)};
        for (const auto& change : meter.changes())
        {
            if (change.tick > from && change.tick < from + span)
                bars.set(change.tick - from, change.signature);
        }
        reg.meters.push_back(std::move(bars));
    }
}

bool putBars(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at)
{
    if (!reg.bars)
        return false;
    const auto tracks = song.tracks();
    const auto span = registerSpan(reg);
    bool changed = false;
    for (std::size_t i = 0; i < reg.meters.size() && firstTrack + i < tracks.size(); ++i)
        changed = song.keepBars(tracks[firstTrack + i]->id(), at, span, reg.meters[i]) || changed;
    return changed;
}

std::string keptBarsText(const core::Song& song, const EventRegister& reg, std::size_t firstTrack,
                         core::Tick at)
{
    if (!reg.bars || reg.meters.empty())
        return {};
    auto tried = song; // cheap: copies share their tracks and sections
    if (!putBars(tried, reg, firstTrack, at))
        return {};
    const auto signature = reg.meters.front().signatureAt(0);
    return ", keeping its " + std::to_string(signature.numerator) + "/" +
           std::to_string(signature.denominator);
}

std::optional<RampCut> rampCut(const core::Song& song, std::size_t first, std::size_t last,
                               core::Tick at)
{
    const auto tracks = song.tracks();
    for (auto i = first; i <= last && i < tracks.size(); ++i)
    {
        const auto ramps = song.ramps(tracks[i]->id());
        for (std::size_t r = 0; r < ramps.size(); ++r)
        {
            if (ramps[r].start < at && ramps[r].end() >= at)
            {
                return RampCut{tracks[i]->id(), r};
            }
        }
    }
    return std::nullopt;
}

std::optional<RampCut> rampCut(const core::Song& song, std::size_t first, std::size_t last,
                               core::Tick from, core::Tick to)
{
    if (auto cut = rampCut(song, first, last, from))
    {
        return cut;
    }
    return rampCut(song, first, last, to);
}

std::string rampRefusalText(const core::Song::RampEdit& edit)
{
    using Refusal = core::Song::RampRefusal;
    switch (edit.refusal)
    {
    case Refusal::Collides:
        return "A ramp would touch or overlap another of its controller there";
    case Refusal::CrossesSection:
        return "A ramp would run past its section's end";
    case Refusal::PastEnd:
        return "A ramp would run past the song's end";
    case Refusal::Invalid:
        return "A ramp wouldn't fit there";
    case Refusal::Percussion: // only chord objects are refused for it
    case Refusal::NoTrack:
    case Refusal::NoRamp:
    case Refusal::None:
        break;
    }
    return "There's no ramp there";
}

std::string chordRefusalText(const core::Song::RampEdit& edit)
{
    using Refusal = core::Song::RampRefusal;
    switch (edit.refusal)
    {
    case Refusal::Collides:
        return "A chord object would overlap another there";
    case Refusal::CrossesSection:
        return "A chord object would run past its section's end";
    case Refusal::PastEnd:
        return "A chord object would run past the song's end";
    case Refusal::Invalid:
        return "A chord object wouldn't fit there";
    case Refusal::Percussion:
        return "Chord objects are for pitched tracks, not a percussion track";
    case Refusal::NoTrack:
    case Refusal::NoRamp:
    case Refusal::None:
        break;
    }
    return "There's no chord object there";
}

std::optional<std::string> chordPlaceRefusal(const core::Track& track,
                                             const std::optional<core::EditTarget>& target,
                                             std::string_view made)
{
    if (track.percussion)
        return "Chord objects are for pitched tracks, and " + track.name + " is a percussion track";
    if (target && target->take)
        return "Chord objects belong to the part, not a take: " + std::string{made} +
               " on the comp";
    return std::nullopt;
}

std::string contentRefusalText(const core::Song::ContentEdit& edit)
{
    const core::Song::RampEdit as{edit.refusal, edit.index};
    return edit.chord ? chordRefusalText(as) : rampRefusalText(as);
}

std::size_t chordCount(const EventRegister& reg)
{
    std::size_t count = 0;
    for (const auto& chords : reg.chords)
    {
        count += chords.size();
    }
    return count;
}

std::size_t registerWidth(const EventRegister& reg)
{
    return std::max({reg.tracks.size(), reg.ramps.size(), reg.chords.size()});
}

std::size_t rampCount(const EventRegister& reg)
{
    std::size_t count = 0;
    for (const auto& ramps : reg.ramps)
    {
        count += ramps.size();
    }
    return count;
}

std::optional<std::string> contentPutRefusal(const core::Song& song, const EventRegister& reg,
                                             std::size_t firstTrack, core::Tick at, bool insert,
                                             std::int64_t bars)
{
    const auto width = std::max<std::size_t>(registerWidth(reg), 1);
    if (insert)
    {
        if (const auto cut = rampCut(song, firstTrack, firstTrack + width - 1, at))
        {
            return rampCutText(song, *cut);
        }
    }
    if (rampCount(reg) == 0 && chordCount(reg) == 0)
    {
        return std::nullopt;
    }
    auto trial = song;
    Put put;
    if (insert)
    {
        if (bars > 0)
        {
            trial.resizeSection(trial.sectionAt(at), bars);
        }
        put = rippleInsert(trial, reg, firstTrack, at);
    }
    else
    {
        put = putRegister(trial, reg, firstTrack, at);
    }
    return put.refused ? std::optional{contentRefusalText(*put.refused)} : std::nullopt;
}

std::string rampCutText(const core::Song& song, const RampCut& cut)
{
    if (!cut.track)
    {
        return "That would cut the tempo ramp at " +
               positionText(song.meter(), song.tempoRamps()[cut.index].start) +
               ": move it in the tempo lane, or , a R bakes it";
    }
    const auto& ramp = song.ramps(*cut.track)[cut.index];
    const auto* track = song.track(*cut.track);
    return "That would cut the " + core::toString(ramp.lane) + " ramp at " +
           positionText(song.meter(*cut.track), ramp.start) +
           (track != nullptr && !track->name.empty() ? " in " + track->name : std::string{}) +
           ": move it, or , c R makes it events";
}

std::string sectionsAddedText(const core::Song& song, std::size_t before)
{
    const auto sections = song.sections();
    std::string names;
    for (auto i = before; i < sections.size(); ++i)
        names += (names.empty() ? "" : ", ") + sections[i]->name();
    if (names.empty())
        return {};
    return (sections.size() - before == 1 ? "; added section " : "; added sections ") + names;
}

core::Tick sectionEndAt(const core::Song& song, core::Tick tick)
{
    return song.sectionStart(song.sectionAt(tick) + 1);
}

EventRegister rippleDelete(core::Song& song, std::size_t first, std::size_t last, core::Tick from,
                           core::Tick to)
{
    EventRegister removed;
    const auto end = sectionEndAt(song, from);
    to = std::min(to, end);
    removed.span = std::max<core::Tick>(to - from, 0);
    const auto tracks = song.tracks();
    for (auto i = first; i <= last && i < tracks.size(); ++i)
    {
        // Each track's own events and its ramps, a ramp inside the span going with it and those
        // after it closing up as the events do; callers refuse a span through a ramp first. Its
        // chord objects as its ramps, but one running into the span is shortened by the time
        // taken out, as it can't be cut (decided 15 December 2026).
        auto& taken = removed.tracks.emplace_back();
        auto& takenRamps = removed.ramps.emplace_back();
        auto& takenChords = removed.chords.emplace_back();
        song.updateTrackContent(tracks[i]->id(),
                                [&](core::EventList& events,
                                    std::vector<core::ControllerRamp>& ramps,
                                    std::vector<core::ChordObject>& chords)
                                {
                                    core::EventList kept;
                                    for (auto event : events.all())
                                    {
                                        if (event.tick >= from && event.tick < to)
                                        {
                                            event.tick -= from;
                                            taken.push_back(std::move(event));
                                            continue;
                                        }
                                        if (event.tick >= to && event.tick < end)
                                        {
                                            event.tick -= to - from;
                                        }
                                        kept.insert(std::move(event));
                                    }
                                    events = std::move(kept);
                                    std::vector<core::ControllerRamp> left;
                                    for (auto ramp : ramps)
                                    {
                                        if (ramp.start >= from && ramp.start < to)
                                        {
                                            ramp.start -= from;
                                            takenRamps.push_back(ramp);
                                            continue;
                                        }
                                        if (ramp.start >= to && ramp.start < end)
                                        {
                                            ramp.start -= to - from;
                                        }
                                        left.push_back(ramp);
                                    }
                                    ramps = std::move(left);
                                    std::vector<core::ChordObject> keptChords;
                                    for (auto object : chords)
                                    {
                                        if (object.start >= from && object.start < to)
                                        {
                                            object.start -= from;
                                            takenChords.push_back(object);
                                            continue;
                                        }
                                        if (object.start >= to && object.start < end)
                                        {
                                            object.start -= to - from;
                                        }
                                        else if (object.start < from && object.end() > from)
                                        {
                                            object.length -= std::min(object.end(), to) - from;
                                        }
                                        keptChords.push_back(object);
                                    }
                                    chords = std::move(keptChords);
                                });
    }
    takeBars(removed, song, first, from);
    return removed;
}

EventRegister chordObjectNotes(const core::ChordObject& object, std::span<const int> pitches)
{
    EventRegister reg;
    auto& taken = reg.tracks.emplace_back();
    for (const int pitch : pitches)
    {
        core::Event note{0, core::Note{static_cast<std::uint8_t>(pitch),
                                       static_cast<std::uint8_t>(object.velocity), object.length}};
        note.muted = object.muted;
        taken.push_back(note);
    }
    reg.span = object.length;
    return reg;
}

EventRegister takeEvents(const core::Song& song, std::size_t first, std::size_t last,
                         core::Tick from, core::Tick to)
{
    EventRegister taken;
    const auto tracks = song.tracks();
    for (auto i = first; i <= last && i < tracks.size(); ++i)
    {
        // A track's own events and the ramps starting in the span, so what's put plays as this
        // did (decided 17 November 2026); callers refuse a span through a ramp first.
        const auto id = tracks[i]->id();
        auto& events = taken.tracks.emplace_back();
        for (auto event : song.sourceEvents(id).startingIn(from, to))
        {
            event.tick -= from;
            events.push_back(std::move(event));
        }
        auto& ramps = taken.ramps.emplace_back();
        for (auto ramp : song.ramps(id))
        {
            if (ramp.start >= from && ramp.start < to)
            {
                ramp.start -= from;
                ramps.push_back(ramp);
            }
        }
        // And chord objects, as ramps: those starting in the span, whole.
        auto& chords = taken.chords.emplace_back();
        for (auto object : song.chordObjects(id))
        {
            if (object.start >= from && object.start < to)
            {
                object.start -= from;
                chords.push_back(object);
            }
        }
    }
    taken.span = to - from;
    takeBars(taken, song, first, from);
    return taken;
}

core::Tick registerSpan(const EventRegister& reg)
{
    if (reg.span > 0)
    {
        return reg.span;
    }
    core::Tick span = 0;
    for (const auto& events : reg.tracks)
    {
        for (const auto& event : events)
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            span =
                std::max(span, event.tick + (note ? std::max<core::Tick>(note->duration, 1) : 1));
        }
    }
    for (const auto& chords : reg.chords)
    {
        for (const auto& chord : chords)
        {
            span = std::max(span, chord.end());
        }
    }
    return span;
}

std::int64_t barsToInsert(const core::Song& song, const EventRegister& reg, std::size_t firstTrack,
                          core::Tick at)
{
    // The latest start once inserted: the events moved on, and the register's own.
    const auto end = sectionEndAt(song, at);
    const auto span = registerSpan(reg);
    const auto tracks = song.tracks();
    core::Tick latest = -1;
    for (std::size_t i = 0; i < registerWidth(reg) && firstTrack + i < tracks.size(); ++i)
    {
        for (const auto& event : i < reg.tracks.size() ? reg.tracks[i] : std::vector<core::Event>{})
        {
            latest = std::max(latest, at + event.tick);
        }
        for (const auto& event : song.events(tracks[firstTrack + i]->id()).startingIn(at, end))
        {
            latest = std::max(latest, event.tick + span);
        }
        // A ramp's end too, which must stay in the section.
        if (i < reg.ramps.size())
        {
            for (const auto& ramp : reg.ramps[i])
            {
                latest = std::max(latest, at + ramp.end());
            }
        }
        for (const auto& ramp : song.ramps(tracks[firstTrack + i]->id()))
        {
            if (ramp.start >= at && ramp.start < end)
            {
                latest = std::max(latest, ramp.end() + span);
            }
        }
        // And a chord object's, which mustn't run past it either.
        if (i < reg.chords.size())
        {
            for (const auto& chord : reg.chords[i])
            {
                latest = std::max(latest, at + chord.end() - 1);
            }
        }
        for (const auto& chord : song.chordObjects(tracks[firstTrack + i]->id()))
        {
            if (chord.start >= at && chord.start < end)
            {
                latest = std::max(latest, chord.end() - 1 + span);
            }
        }
    }
    // A bar at a time, in the meter the section ends in, until it reaches.
    const auto section = song.sectionAt(at);
    auto longer = song;
    std::int64_t bars = 0;
    while (longer.sectionStart(section + 1) <= latest && longer.resizeSection(section, 1))
    {
        ++bars;
    }
    return bars;
}

Put rippleInsert(core::Song& song, const EventRegister& reg, std::size_t firstTrack, core::Tick at)
{
    const auto end = sectionEndAt(song, at);
    const auto span = registerSpan(reg);
    const auto tracks = song.tracks();
    for (std::size_t i = 0; i < registerWidth(reg) && firstTrack + i < tracks.size(); ++i)
    {
        // The events, ramps and chord objects from there to the section's end, together;
        // callers refuse an insertion inside a ramp first.
        song.updateTrackContent(tracks[firstTrack + i]->id(),
                                [&](core::EventList& events,
                                    std::vector<core::ControllerRamp>& ramps,
                                    std::vector<core::ChordObject>& chords)
                                {
                                    core::EventList moved;
                                    for (auto event : events.all())
                                    {
                                        if (event.tick >= at && event.tick < end)
                                        {
                                            event.tick += span;
                                        }
                                        moved.insert(std::move(event));
                                    }
                                    events = std::move(moved);
                                    for (auto& ramp : ramps)
                                    {
                                        if (ramp.start >= at && ramp.start < end)
                                        {
                                            ramp.start += span;
                                        }
                                    }
                                    for (auto& chord : chords)
                                    {
                                        if (chord.start >= at && chord.start < end)
                                        {
                                            chord.start += span;
                                        }
                                    }
                                });
    }
    return putRegister(song, reg, firstTrack, at);
}

std::optional<core::Tick> startToEnd(const EventRegister& reg, core::Tick end)
{
    const auto at = end - registerSpan(reg);
    return at >= 0 ? std::optional{at} : std::nullopt;
}

std::string putPlace(const core::MeterMap& meter, core::Tick at, bool bars)
{
    return bars ? "bar " + std::to_string(meter.toBarBeatTick(at).bar) : positionText(meter, at);
}

} // namespace modal::ui
