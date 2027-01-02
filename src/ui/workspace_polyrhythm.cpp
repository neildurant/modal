// SPDX-License-Identifier: GPL-3.0-or-later

// Polyrhythm spans (agreed 2 January 2027): , x p and :polyrhythm fill a stretch of a track's
// time with evenly spaced notes, added to what's there.

#include <modal/core/note_fraction.hpp>
#include <modal/core/polyrhythm.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <charconv>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace modal::ui
{

namespace
{

// The time filled, as bars where it's whole ones: bar 3, bars 3–4 or 3:3:000–4:1:000.
std::string timeText(const core::MeterMap& meter, std::pair<core::Tick, core::Tick> time,
                     const View& view)
{
    const auto first = meter.toBarBeatTick(time.first).bar;
    const auto after = meter.toBarBeatTick(time.second).bar;
    if (meter.barStart(first) != time.first || meter.barStart(after) != time.second)
        return view.position(time.first) + "–" + view.position(time.second);
    return after == first + 1 ? "bar " + std::to_string(first)
                              : "bars " + std::to_string(first) + "–" + std::to_string(after - 1);
}

// The settings as the transform's written with, or why one can't be read.
std::variant<core::Polyrhythm, std::string> readRhythm(const std::string& text)
{
    core::Polyrhythm rhythm;
    std::string_view rest = text;
    const auto trim = [&]
    { rest.remove_prefix(std::min(rest.find_first_not_of(" \t,"), rest.size())); };
    for (trim(); !rest.empty(); trim())
    {
        auto word = rest.substr(0, rest.find_first_of(" \t,"));
        if (word == "over=each")
        {
            const auto second = rest.find_first_not_of(' ', word.size());
            if (second != std::string_view::npos)
                word = rest.substr(0, rest.find_first_of(" \t,", second));
        }
        rest.remove_prefix(word.size());
        const auto equals = word.find('=');
        const auto value =
            std::string{equals == std::string_view::npos ? word : word.substr(equals + 1)};
        if (equals == std::string_view::npos)
        {
            int notes = 0;
            const auto* const end = value.data() + value.size();
            const auto [after, error] = std::from_chars(value.data(), end, notes);
            if (error != std::errc{} || after != end || notes < 1 ||
                notes > core::Polyrhythm::kMaxNotes)
                return "Not a number of notes: " + value + "; type 1 to " +
                       std::to_string(core::Polyrhythm::kMaxNotes);
            rhythm.notes = notes;
        }
        else if (word.starts_with("over="))
        {
            using Over = core::Polyrhythm::Over;
            if (value == "range")
                rhythm.over = Over::Range;
            else if (value.starts_with("each ") && value.ends_with(" bar"))
                rhythm.over = Over::EachBar;
            else if (value.starts_with("each ") && value.ends_with(" beat"))
                rhythm.over = Over::EachBeat;
            else
                return "Not what to spread them over: " + value +
                       "; type range, each bar or each beat";
        }
        else if (word.starts_with("length="))
        {
            rhythm.length = value == "full" ? std::nullopt : core::parseNoteFraction(value);
            if (value != "full" && !rhythm.length)
                return "Not a length: " + value + "; type full or a note length, as 1/16";
        }
        else
            return "A polyrhythm takes over= and length=, not " +
                   std::string{word.substr(0, equals)} + "=";
    }
    return rhythm;
}

} // namespace

std::optional<OperatorTarget> Workspace::timeTarget(std::string_view motion, int count)
{
    return toFill(OperatorTarget{.parts = {}, .what = {}, .time = view().timeOf(motion, count)});
}

std::optional<OperatorTarget> Workspace::toFill(const OperatorTarget& target)
{
    const auto into = view().editTarget();
    if ((where() != Where::PianoRoll && where() != Where::EventList) || !into)
    {
        refuse("A polyrhythm goes on a track, in the piano roll or event list");
        return std::nullopt;
    }
    if (!target.time || target.time->first >= target.time->second)
    {
        // Unless why not has been said, as no note to find.
        if (!refused_)
            refuse("A polyrhythm needs a stretch of time, as a bar or a selection");
        return std::nullopt;
    }
    const auto& song = songToChange();
    return OperatorTarget{.parts = {{*into, {}}},
                          .what = timeText(song.meter(into->track), *target.time, view()) + " in " +
                                  song.track(into->track)->name,
                          .notesOnly = true,
                          .time = target.time};
}

OperatorTarget Workspace::emptyTarget() const
{
    return {.parts = {{*view().editTarget(), {}}}, .what = {}, .noNotes = true};
}

bool Workspace::nothingIn(std::pair<core::Tick, core::Tick> time) const
{
    const auto target = view().editTarget();
    if (!target)
        return false;
    const auto within = [&](core::Tick tick) { return tick >= time.first && tick < time.second; };
    const auto& song = songToChange();
    const auto events = core::targetEvents(song, *target);
    return std::ranges::none_of(events->all(), within, &core::Event::tick) &&
           std::ranges::none_of(song.chordObjects(target->track), within,
                                &core::ChordObject::start);
}

bool Workspace::refusedEmpty(std::string_view op, const OperatorTarget& target)
{
    if (!target.noNotes || op == kPolyrhythm)
        return false;
    const bool others = std::ranges::any_of(target.parts, [](const OperatorTarget::Part& part)
                                            { return !part.events.empty(); });
    if (others && (op == "transform-remap" || op == "transform-filter"))
        return false;
    refuse("No notes there", MessageKind::Information);
    return true;
}

bool Workspace::applyPolyrhythm(std::string_view /*name*/, const OperatorTarget& target,
                                const std::string& text)
{
    auto read = readRhythm(text);
    if (auto* why = std::get_if<std::string>(&read))
    {
        refuse(std::move(*why), MessageKind::Warning);
        return true;
    }
    auto& rhythm = std::get<core::Polyrhythm>(read);
    const auto into = target.parts.front().target;
    if (const auto refusal = eventEditRefusal(into.track))
    {
        refuse(*refusal);
        return true;
    }
    const auto& song = songToChange();
    const auto& track = *song.track(into.track);
    const auto [from, to] = *target.time;
    const auto cursor = view().cursor();
    rhythm.pitch =
        static_cast<std::uint8_t>(where() == Where::PianoRoll && cursor.pitch
                                      ? int{*cursor.pitch}
                                      : pitchBefore(*core::targetEvents(song, into), from));
    rhythm.velocity = track.noteVelocity;

    auto notes = core::polyrhythmNotes(song.meter(into.track), from, to, rhythm);
    if (!notes)
    {
        refuse("Too many notes for the time: they'd be closer together than a tick",
               MessageKind::Warning);
        return true;
    }
    const auto count =
        notes->size() == 1 ? std::string{"1 note"} : std::to_string(notes->size()) + " notes";
    auto merged = addedToTake(song, into, std::move(*notes));
    if (auto* why = std::get_if<std::string>(&merged))
    {
        refuse(std::move(*why), MessageKind::Warning);
        return true;
    }
    const bool pulled = track.quantize.on;
    const bool draft = editInto_ != nullptr;
    const bool edited =
        editSong("Polyrhythm of " + count + " over " + target.what,
                 [&](core::Song& changed)
                 {
                     core::updateTargetEvents(changed, into, [&](core::EventList& events)
                                              { events = std::get<core::EventList>(merged); });
                 });
    if (edited && !draft)
        setMessage("Added " + count + " over " + target.what +
                       (pulled ? "; playback quantise moves them to its grid (" +
                                     keysOf("track-quantize-toggle") + " turns it off)"
                               : std::string{}),
                   MessageKind::Information);
    return true;
}

} // namespace modal::ui
