// SPDX-License-Identifier: GPL-3.0-or-later

// The workspace's search (/, n, *, gn and the , s group's matches) and finds (f, F) (split
// from workspace.cpp, November 2026, after a code review).

#include "workspace_commands.hpp"

#include <modal/core/pitch.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/completion.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/drum_maps.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/key_notation.hpp>
#include <modal/ui/palette.hpp>
#include <modal/ui/piano_roll_view.hpp>
#include <modal/ui/settings.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <charconv>
#include <map>
#include <tuple>
#include <utility>

namespace modal::ui
{

namespace
{

std::string_view pitchText(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t");
    return first == text.npos ? std::string_view{}
                              : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::optional<std::uint8_t> midiPitch(std::string_view text)
{
    if (text.empty())
        return std::nullopt;
    int value = 0;
    const auto end = text.data() + text.size();
    const auto [after, error] = std::from_chars(text.data(), end, value);
    if (after == end && error == std::errc{} && value >= 0 && value <= 127)
        return static_cast<std::uint8_t>(value);
    return std::nullopt;
}

} // namespace

const core::DrumMap* Workspace::currentDrumMap() const
{
    const auto id = view().cursor().track;
    const auto* track = id ? document_.song().track(*id) : nullptr;
    return track && track->drumMap ? &*track->drumMap : nullptr;
}

const Workspace::PitchCounts& Workspace::pitchCounts(core::TrackId track) const
{
    const auto version = document_.version();
    if (!pitchCounts_ || pitchCounts_->track != track || pitchCounts_->version != version)
    {
        auto& usage = pitchCounts_.emplace(TrackPitchCounts{track, version});
        for (const auto& event : document_.song().events(track).all())
        {
            if (const auto* note = std::get_if<core::Note>(&event.data))
                ++usage.counts[note->pitch];
        }
    }
    return pitchCounts_->counts;
}

bool Workspace::withNamedDrumPitch(std::string_view name, std::function<void(std::uint8_t)> use)
{
    const auto* map = currentDrumMap();
    if (!map)
        return false;
    if (name.size() >= 2 && name.front() == '"' && name.back() == '"')
        name = name.substr(1, name.size() - 2);
    auto pitches = matchingDrumPitches(*map, name);
    if (pitches.empty())
        return false;
    if (pitches.size() == 1)
    {
        use(pitches.front());
        return true;
    }
    const auto& counts = pitchCounts(*view().cursor().track);
    std::ranges::stable_sort(pitches, std::greater{},
                             [&](std::uint8_t pitch) { return counts[pitch]; });
    std::vector<std::string> labels;
    for (const auto pitch : pitches)
    {
        const auto count = counts[pitch];
        labels.push_back(map->notes[pitch] + " [" + std::to_string(pitch) + "] · " +
                         std::to_string(count) + (count == 1 ? " note" : " notes"));
    }
    askChoice("Choose a drum pitch: ", std::move(labels),
              [pitches = std::move(pitches), use = std::move(use)](std::size_t at)
              { use(pitches[at]); });
    return true;
}

CommandResult Workspace::foldPianoRoll(bool toggle)
{
    if (where() != Where::PianoRoll)
        return CommandResult::error("Folding works only in the piano roll's notes");
    if (toggle)
        return {true, pianoRoll().toggleFold() ? "Folded pitches" : "All pitches", false};

    using FoldMode = PianoRollView::FoldMode;
    const std::array options{std::pair{FoldMode::Occupied, "Occupied"},
                             std::pair{FoldMode::Named, "Named"},
                             std::pair{FoldMode::Both, "Both"}};
    std::vector<std::string> labels;
    std::vector<std::pair<FoldMode, bool>> choices;
    for (const auto& [mode, text] : options)
    {
        if (mode != FoldMode::Occupied && !pianoRoll().hasDrumMap())
            continue;
        labels.push_back(std::string{text} + " · Whole track");
        choices.emplace_back(mode, false);
        labels.push_back(std::string{text} + " · Current section");
        choices.emplace_back(mode, true);
    }
    askChoice("Fold rows: ", std::move(labels),
              [this, choices = std::move(choices)](std::size_t at)
              {
                  const auto [mode, section] = choices[at];
                  pianoRoll().setFold(mode, section);
              });
    return {true};
}

CommandResult Workspace::pitchCommand(std::string_view text, bool selecting)
{
    if (where() != Where::PianoRoll)
        return CommandResult::error("This command works only in the piano roll's notes");
    text = pitchText(text);
    if (text.empty())
    {
        askFor(selecting ? "Select pitch: " : "Go to pitch: ",
               [this, selecting](const std::string& answer)
               { report(pitchCommand(answer, selecting)); });
        prompt_.answerChoices = Choices::Pitch;
        suggest();
        return {true};
    }
    const auto number = midiPitch(text);
    const auto pitch = number ? number : core::parsePitch(text);
    if (pitch)
        goToPitch(*pitch, selecting);
    else if (!withNamedDrumPitch(text, [this, selecting](std::uint8_t note)
                                 { goToPitch(note, selecting); }))
        return CommandResult::error("Unknown pitch \"" + std::string{text} + "\"");
    return {true};
}

void Workspace::goToPitch(std::uint8_t pitch, bool selecting)
{
    const auto before = view().cursor();
    auto to = before;
    to.pitch = pitch;
    view().setCursor(to);
    if (before != to)
    {
        if (!selection_)
            jumped(before);
        if (wasPlaying_)
            following_ = false;
    }
    if (selecting)
        run("visual-rows", 0);
}

bool Workspace::search(const std::string& text)
{
    // An empty search has nothing to match, so clears the matches (decided November 2026).
    const auto start = text.find_first_not_of(' ');
    if (start == std::string::npos)
    {
        searching_.query.reset();
        return true;
    }
    const auto parsed = core::parseQuery(text, scales());
    if (!parsed.query)
    {
        const auto name = pitchText(text);
        if (const auto pitch = midiPitch(name))
            return searchPitch(core::EventQuery{.pitch = *pitch}, std::string{name});
        if (withNamedDrumPitch(name, [this, name = std::string{name}](std::uint8_t pitch)
                               { searchPitch(core::EventQuery{.pitch = pitch}, name); }))
            return true;
        refuse(parsed.error, MessageKind::Warning);
        macros_.failed = macros_.depth > 0;
        return true;
    }
    return searchPitch(*parsed.query, std::string{pitchText(text)});
}

bool Workspace::searchPitch(core::EventQuery query, std::string text)
{
    searching_.query = query;
    searching_.text = std::move(text);
    searching_.forward = true;
    return goToMatch(true, 0);
}

bool Workspace::searchHere(bool forward, int count)
{
    // The exact pitch, as Vim's * takes the whole word (decided November 2026), or the
    // controller.
    const auto query = view().queryHere();
    if (!query)
    {
        refuse("No note or controller here to search for", MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        return true;
    }
    searching_.query = query;
    searching_.text = query->kind == core::EventQuery::Kind::Controller
                          ? "cc" + std::to_string(*query->controller)
                      : query->kind == core::EventQuery::Kind::Bend
                          ? std::string{"bend"}
                          : core::pitchName(*query->pitch, core::spellingKey(document_.song(),
                                                                             view().cursor().track,
                                                                             view().cursor().tick));
    searching_.forward = forward;
    return goToMatch(true, count);
}

bool Workspace::goToMatch(bool next, int count)
{
    // A jump, as in Vim, so '' goes back from it.
    const bool forward = next == searching_.forward;
    const auto command = forward ? "cursor-match-next" : "cursor-match-previous";
    const auto before = view().cursor();
    const auto moved = view().run(command, count);
    if (!moved)
    {
        return sayWhereFor(command);
    }
    if (wasPlaying_)
    {
        following_ = false;
    }
    if (view().cursor() == before)
    {
        const bool on = view().matchStatus(*searching_.query).starts_with("match");
        setMessage(on ? "This is the only match for " + searching_.text
                      : "No match for " + searching_.text + " on this track",
                   MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        return true;
    }
    if (mode_ != Mode::Visual)
    {
        jumped(before);
    }
    if (searching_.gnRun)
    {
        const auto status = view().matchStatus(*searching_.query);
        setMessage("Skipped to " + status + " · " + keysOf("repeat") + " changes it, " +
                       keysOf("search-next") + " skips again",
                   MessageKind::Information);
        searching_.gnKept = true;
    }
    return true;
}

bool Workspace::select(std::string_view command)
{
    // Lower case the bar, section, track or what's visible; the capitals (, s B) the matches
    // in it, a selection with the search as its filter (decided November 2026).
    const bool matches = command.starts_with("select-matches");
    if (matches && !searching_.query)
    {
        refuse("No search to select the matches of: " + keysOf("search") + " searches first",
               MessageKind::Information);
        return true;
    }
    if (command == "select-matches")
    {
        if (!selection_)
        {
            refuse("Nothing selected to keep the matches in", MessageKind::Information);
            return true;
        }
        document_.breakMerge();
        selection_->movedNotes.reset(); // explicitly selecting again replaces fixed membership
        selection_->filter = searching_.query;
        return true;
    }
    const auto object = command.ends_with("bar")       ? "object-bar-contents"
                        : command.ends_with("section") ? "object-section-contents"
                        : command.ends_with("track")   ? "object-track"
                                                       : "object-visible";
    if (!selection_)
    {
        selection_ = Selection{.anchor = view().cursor(),
                               .kind = SelectionKind::Range,
                               .where = where(),
                               .index = view().selectionIndex(),
                               .span = std::nullopt,
                               .cut = false};
    }
    view().selectObject(object, 0, *selection_);
    if (!refused_)
    {
        document_.breakMerge();
        selection_->movedNotes.reset();
    }
    selection_->filter = matches ? searching_.query : std::nullopt;
    mode_ = Mode::Visual;
    return true;
}

bool Workspace::onlyMatches(OperatorTarget& target)
{
    const auto& song = document_.song();
    std::size_t count = 0;
    for (auto& part : target.parts)
    {
        part.chords.clear(); // a search finds the track's own events
        const auto eventRead = core::targetEvents(song, part.target);
        const auto& events = *eventRead;
        std::erase_if(part.events,
                      [&](std::size_t i)
                      {
                          if (selection_->movedNotes)
                          {
                              const auto* note = std::get_if<core::Note>(&events[i].data);
                              return note == nullptr ||
                                     !selection_->movedNotes->contains(part.target.track,
                                                                       events[i].tick, note->pitch);
                          }
                          return !core::matches(*selection_->filter, events[i].data, song.ppqn());
                      });
        count += part.events.size();
    }
    if (count == 0)
    {
        refuse("No matches in the selection", MessageKind::Information);
        return false;
    }
    target.what = count == 1 ? std::string{"1 match"} : std::to_string(count) + " matches";
    return true;
}

bool Workspace::operateOnMatches(std::string_view op)
{
    // d and y on the matches in the selection: taken as a register holds them, from the
    // selection's start, as the selection would be, only fewer.
    auto target = view().target("visual", 0);
    if (target && target->noNotes)
    {
        refuse("No notes there", MessageKind::Information);
        return true;
    }
    if (!target || !onlyMatches(*target))
    {
        return true;
    }
    const auto span = view().selectionSpan();
    return takeTarget(op, *target, span ? span->first : 0, span ? span->second - span->first : 0);
}

bool Workspace::toMatchForGn()
{
    // The match at the cursor, unless gn has just changed it, or the next; whether there's one.
    if (!searching_.query)
    {
        refuse("No search yet: " + keysOf("search") + " searches", MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        return false;
    }
    if (!view().matchesHere(*searching_.query) ||
        (searching_.gnLast && *searching_.gnLast == view().cursor()))
    {
        const auto before = view().cursor();
        goToMatch(true, 0);
        if (view().cursor() == before && searching_.gnLast && *searching_.gnLast == before)
        {
            return false; // the only match, done already
        }
    }
    return view().matchesHere(*searching_.query).has_value();
}

bool Workspace::operateOnMatch(std::string_view op, int amount)
{
    if (!toMatchForGn())
    {
        return true;
    }
    const auto part = *view().matchesHere(*searching_.query);
    const auto status = view().matchStatus(*searching_.query);
    const auto at = status.starts_with("match") ? status : std::string{"the match"};
    const auto count = part.events.size();
    OperatorTarget target{.parts = {part},
                          .what = count == 1 ? std::string{"1 match"}
                                             : std::to_string(count) + " matches",
                          .notesOnly = false};
    const auto here = view().cursor();
    const bool taking = op == "operator-delete" || op == "operator-yank";
    if (taking)
    {
        takeTarget(op, target,
                   (*core::targetEvents(document_.song(), part.target))[part.events.front()].tick,
                   0);
    }
    else
    {
        presetTarget_ = std::move(target);
        transform(op, amount, "object-match", 0);
        presetTarget_.reset();
    }
    if (op == "operator-yank")
    {
        setMessage("Yanked " + at, MessageKind::Information);
        return true;
    }
    searching_.gnLast = here; // a change, which . goes on from
    const auto done = (op == "operator-delete" ? "Deleted " : "Changed ") + at;
    // Then on to the next match, so it's seen before . changes it (decided November 2026).
    const auto remind = [this, done]
    {
        const auto from = view().cursor();
        view().run("cursor-match-next", 1);
        if (view().cursor() == from || !view().matchesHere(*searching_.query))
        {
            setMessage(done + " · no other match", MessageKind::Information);
            return;
        }
        if (wasPlaying_)
        {
            following_ = false;
        }
        setMessage(done + " · on to the next: " + keysOf("repeat") + " changes it, " +
                       keysOf("search-next") + " skips it",
                   MessageKind::Information);
        searching_.gnRun = true;
        searching_.gnKept = true;
    };
    if (prompt_.answer)
    {
        // As ^ asks how far: once answered.
        prompt_.answer = [inner = std::move(prompt_.answer), remind](const std::string& text)
        {
            inner(text);
            remind();
        };
        return true;
    }
    remind();
    return true;
}

bool Workspace::selectMatch()
{
    // gn without an operator selects the match, as in Vim, only it, by the search's filter.
    if (!toMatchForGn())
    {
        return true;
    }
    if (!selection_)
    {
        selection_ = Selection{.anchor = view().cursor(),
                               .kind = SelectionKind::Range,
                               .where = where(),
                               .index = view().selectionIndex(),
                               .span = std::nullopt,
                               .cut = false};
    }
    view().selectObject(where() == Where::Tracks ? "object-bar-contents" : "object-note", 0,
                        *selection_);
    document_.breakMerge();
    selection_->movedNotes.reset();
    selection_->filter = searching_.query;
    mode_ = Mode::Visual;
    setMessage("The match selected · an operator changes it", MessageKind::Information);
    return true;
}

void Workspace::searchWrapped(bool forward)
{
    setMessage(forward ? "Past the last match, round to the first"
                       : "Before the first match, round to the last",
               MessageKind::Information);
}

bool Workspace::startFind(bool forward, int count)
{
    // f and F always take a note name and start a find (decided November 2026, replacing their
    // repeating it as Doom Emacs's evil-snipe does, which suited letters better than notes);
    // ; and Alt-; repeat it.
    awaiting_ = Awaiting{forward ? "find-next" : "find-previous", count};
    return true;
}

bool Workspace::repeatFind(bool same, int count)
{
    if (!finding_.query)
    {
        if (operator_)
        {
            operator_.reset();
            mode_ = Mode::Normal;
        }
        refuse("No find yet: " + keysOf("find-next") + " and a note name finds one",
               MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        return true;
    }
    const bool forward = same == finding_.forward;
    const bool found = operator_ ? operateToFound(forward, count) : goToFound(forward, count);
    if (!found)
    {
        macros_.failed = macros_.depth > 0;
    }
    return true;
}

void Workspace::cancelNaming()
{
    auto naming = *std::exchange(finding_.naming, std::nullopt);
    if (!naming.redo)
    {
        return;
    }
    auto& redo = *naming.redo;
    document_.edit({}, view().place(), [&](core::Song& song) { song = redo.song; });
    registers_.restore(std::move(redo.registers));
    registerName_ = redo.registerName;
    cutNext_ = false;
    document_.endGroup();
    refresh();
    view().setCursor(naming.from);
    operator_.reset();
    mode_ = Mode::Normal;
    refuse("Nothing done", MessageKind::Information);
}

bool Workspace::operateToFound(bool forward, int count)
{
    if (!runOperator(forward ? "cursor-find-next" : "cursor-find-previous", count))
    {
        sayNotFound(forward);
        return false;
    }
    return true;
}

bool Workspace::nameFind(std::string_view command, char32_t letter, int count)
{
    // The letter, in either case (decided November 2026, as capitals aren't needed to tell
    // notes apart). The cursor goes at once, and again from where it was if a sharp or flat
    // follows. So does an operator (decided November 2026, after waiting for the key timeout
    // first was too hurried): done again over the new range, as one undo step, if a sharp or
    // flat follows, however long after.
    const bool forward = command == "find-next";
    const char32_t upper = letter >= U'a' && letter <= U'g' ? letter - U'a' + U'A' : letter;
    if (upper < U'A' || upper > U'G')
    {
        refuse(keysOf(command) + " takes a note name after it, such as " + keysOf(command) + "E, " +
                   keysOf(command) + "F# or " + keysOf(command) + "Bb",
               MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        if (operator_)
        {
            operator_.reset();
            mode_ = Mode::Normal;
        }
        return true;
    }
    finding_.naming =
        Naming{.letter = upper, .forward = forward, .count = count, .from = view().cursor()};
    finding_.forward = forward;
    finding_.query =
        core::EventQuery{.pitchClass = core::parsePitchClass(encodeUtf8(std::u32string(1, upper)))};
    finding_.name = encodeUtf8(std::u32string(1, upper));
    if (operator_)
    {
        finding_.naming->redo = Redo{.op = *operator_,
                                     .song = document_.underlying(),
                                     .registers = registers_.snapshot(),
                                     .registerName = registerName_,
                                     .cut = cutNext_};
        document_.beginGroup({}, view().place());
        finding_.naming->failed = !operateToFound(forward, count);
        return true;
    }
    finding_.naming->failed = !goToFound(forward, count);
    return true;
}

bool Workspace::finishNaming(std::optional<char32_t> accidental)
{
    auto naming = *std::exchange(finding_.naming, std::nullopt);
    auto name = encodeUtf8(std::u32string(1, naming.letter));
    if (accidental)
    {
        name += static_cast<char>(*accidental);
    }
    finding_.query = core::EventQuery{.pitchClass = core::parsePitchClass(name)};
    finding_.name = name;
    if (naming.redo)
    {
        // The operator again, from the song, registers and cursor before it, in the undo group
        // it began, which then ends as one step.
        auto& redo = *naming.redo;
        if (accidental)
        {
            document_.edit({}, view().place(), [&](core::Song& song) { song = redo.song; });
            registers_.restore(std::move(redo.registers));
            registerName_ = redo.registerName;
            cutNext_ = redo.cut;
            refresh();
            view().setCursor(naming.from);
            operator_ = redo.op;
            mode_ = Mode::OperatorPending;
            if (!operateToFound(naming.forward, naming.count))
            {
                macros_.failed = macros_.depth > 0;
            }
        }
        else if (naming.failed && macros_.depth > 0)
        {
            macros_.failed = true;
        }
        document_.endGroup();
        refresh();
        return true;
    }
    // Again from where the find started, for the sharp or flat.
    view().setCursor(naming.from);
    if (!goToFound(naming.forward, naming.count))
    {
        macros_.failed = macros_.depth > 0;
    }
    return true;
}

void Workspace::settleNaming()
{
    // A name with nothing after it: an operator's done as it is, and a find that found nothing
    // fails a macro now.
    if (!finding_.naming)
    {
        return;
    }
    if (finding_.naming->redo)
    {
        finishNaming(std::nullopt);
        return;
    }
    if (finding_.naming->failed && macros_.depth > 0)
    {
        macros_.failed = true;
    }
    finding_.naming.reset();
}

bool Workspace::goToFound(bool forward, int count)
{
    // Not a jump, as Vim's f isn't, so '' stays where it was.
    const auto command = forward ? "cursor-find-next" : "cursor-find-previous";
    const auto before = view().cursor();
    const auto moved = view().run(command, count);
    if (!moved)
    {
        sayWhereFor(command);
        return false;
    }
    if (wasPlaying_)
    {
        following_ = false;
    }
    if (view().cursor() == before)
    {
        sayNotFound(forward);
        return false;
    }
    return true;
}

void Workspace::sayNotFound(bool forward)
{
    // "No E after here in Bass".
    const auto& song = document_.song();
    const auto cursor = view().cursor();
    const auto* track = cursor.track ? song.track(*cursor.track) : nullptr;
    std::string text = "No " + finding_.name + (forward ? " after here" : " before here");
    if (track != nullptr && !track->name.empty())
    {
        text += " in " + track->name;
    }
    setMessage(text, MessageKind::Information); // a find fails a macro once its name is done
}

} // namespace modal::ui
