// SPDX-License-Identifier: GPL-3.0-or-later

// Entering a phrase typed as text (agreed 16 December 2026): , p asks for it, and :phrase TEXT
// takes it, putting its notes in at the cursor as p puts; and Insert mode, i, putting each note in
// as it's typed.

#include <modal/core/phrase.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

// The pitch a phrase's first note goes nearest where the cursor has none of its own: the last
// note's before a time, the lowest of those struck together, or else middle C.
int pitchBefore(const core::EventList& events, core::Tick at)
{
    constexpr int kMiddleC = 60;
    std::optional<std::pair<core::Tick, int>> last;
    for (const auto& event : events.all())
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        if (note == nullptr || event.tick >= at)
            continue;
        if (!last || event.tick > last->first ||
            (event.tick == last->first && note->pitch < last->second))
            last = {event.tick, note->pitch};
    }
    return last ? last->second : kMiddleC;
}

std::string notesText(std::size_t count)
{
    return count == 1 ? std::string{"1 note"} : std::to_string(count) + " notes";
}

// What a phrase has, its notes and the chords it names counted apart.
std::string enteringText(const core::Phrase& phrase)
{
    const auto chords = phrase.chords.size();
    const auto named = chords == 1 ? std::string{"1 chord"} : std::to_string(chords) + " chords";
    if (chords == 0)
        return notesText(phrase.notes.size());
    return phrase.notes.empty() ? named : notesText(phrase.notes.size()) + " and " + named;
}

// What a phrase goes into: its track, or the take being edited.
std::string intoText(const core::Song& song, const core::EditTarget& target)
{
    return target.take ? "take " + std::to_string(target.take->take)
                       : song.track(target.track)->name;
}

std::string enteredText(const core::Song& song, const core::EditTarget& target,
                        const core::Phrase& phrase, core::Tick at)
{
    const auto& meter = song.meter(target.track);
    const bool onBar = meter.barStart(meter.toBarBeatTick(at).bar) == at;
    return "Entered " + enteringText(phrase) + " in " + intoText(song, target) + " at " +
           putPlace(meter, at, onBar);
}

core::PhraseStart startOf(const core::Song& song, const core::EditTarget& target, core::Tick at,
                          int nearest, core::OwnChords own, bool unfinished)
{
    const auto& track = *song.track(target.track);
    return {.meter = song.meter(target.track),
            .at = at,
            .nearest = nearest,
            .length = track.defaultLength(),
            .velocity = track.noteVelocity,
            .own = own,
            .unfinished = unfinished};
}

} // namespace

std::variant<core::Song, std::string> Workspace::withPhrase(const core::Song& song,
                                                            const core::EditTarget& target,
                                                            const core::Phrase& phrase) const
{
    auto edited = song;
    if (!phrase.notes.empty())
    {
        auto merged = addedToTake(song, target, phrase.notes);
        if (auto* why = std::get_if<std::string>(&merged))
            return std::move(*why);
        core::updateTargetEvents(edited, target, [&](core::EventList& events)
                                 { events = std::get<core::EventList>(std::move(merged)); });
    }
    if (phrase.chords.empty())
        return edited;
    if (auto refusal = chordPlaceRefusal(*song.track(target.track), target, "enter chords"))
        return std::move(*refusal);
    // As notes past the song's end grow it, so do chords, by whole bars.
    const auto reaches = std::ranges::max(phrase.chords, {}, &core::ChordObject::end).end();
    while (edited.end() < reaches && edited.resizeSection(edited.sections().size() - 1, 1))
    {
    }
    for (const auto& object : phrase.chords)
        if (const auto made = edited.addChordObject(target.track, object); !made.done())
            return chordRefusalText(made);
    return edited;
}

std::variant<Workspace::PhrasePlace, CommandResult> Workspace::phrasePlace() const
{
    const auto cursor = view().cursor();
    const auto target = view().editTarget();
    if (!cursor.track || !target)
        return CommandResult::error("A phrase goes on a track");
    if (const auto refusal = eventEditRefusal(*cursor.track))
        return CommandResult::error(*refusal);

    PhrasePlace place{.target = *target, .at = cursor.tick, .nearest = 0};
    if (phraseEnd_ && phraseEnd_->version == document_.version() && phraseEnd_->cursor == cursor)
    {
        // On from the last one, which may end where the cursor can't go: past the song's last
        // place, or between the event list's rows.
        place.at = phraseEnd_->at;
        place.nearest = phraseEnd_->nearest;
    }
    else if (where() == Where::PianoRoll && cursor.pitch)
        place.nearest = *cursor.pitch;
    else
        place.nearest = pitchBefore(*core::targetEvents(document_.song(), *target), place.at);
    return place;
}

std::string Workspace::phraseLabel(core::Tick at) const
{
    return "Phrase at " + view().position(at) + ": ";
}

std::string Workspace::insertLabel() const
{
    return phraseLabel(insert_->place.at);
}

void Workspace::goToPhraseEnd(core::TrackId track, const core::Phrase& phrase)
{
    // To its end, or in the event list, with no row there, the last note or chord entered.
    view().setCursor({track, phrase.end, static_cast<std::uint8_t>(phrase.last)});
    if (where() != Where::EventList || view().cursor().tick == phrase.end)
        return;
    const bool chordLast =
        !phrase.chords.empty() &&
        (phrase.notes.empty() || phrase.chords.back().start > phrase.notes.back().tick);
    if (chordLast)
    {
        const auto& last = phrase.chords.back();
        view().setCursor({track, last.start, static_cast<std::uint8_t>(phrase.last)});
    }
    else if (!phrase.notes.empty())
    {
        const auto& last = phrase.notes.back();
        view().setCursor({track, last.tick, std::get<core::Note>(last.data).pitch});
    }
}

CommandResult Workspace::phraseCommand(std::string_view text)
{
    const auto found = phrasePlace();
    if (const auto* refused = std::get_if<CommandResult>(&found))
        return *refused;
    const auto place = std::get<PhrasePlace>(found);
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return enterPhrase(text, place);

    // . types the phrase entered, whatever was recalled or corrected at the prompt to get it.
    const auto opening = repeat_.changeKeys.size();
    askFor(phraseLabel(place.at),
           [this, place, opening](const std::string& answer)
           {
               const auto result = enterPhrase(answer, place);
               report(result);
               if (result.refused || repeat_.replaying || opening == 0)
                   return;
               repeat_.changeKeys.resize(opening);
               for (const char32_t character : decodeUtf8(answer))
                   repeat_.changeKeys.push_back(Key::typed(character));
               repeat_.changeKeys.push_back(Key::of(NamedKey::Enter));
           });
    std::swap(prompt_.line, prompt_.phraseLine);
    prompt_.line.open();
    prompt_.phrasePrompt = true;
    return {true};
}

CommandResult Workspace::enterPhrase(std::string_view text, const PhrasePlace& place)
{
    const auto& song = document_.song();
    const auto id = place.target.track;
    if (song.track(id) == nullptr)
        return CommandResult::error("That track is gone");
    auto read = core::readPhrase(
        text, startOf(song, place.target, place.at, place.nearest, ownChords(), false));
    if (auto* error = std::get_if<core::PhraseError>(&read))
        return CommandResult::error(std::move(error->message));
    const auto& phrase = std::get<core::Phrase>(read);
    if (phrase.notes.empty() && phrase.chords.empty())
        return CommandResult::error("Nothing to enter: the phrase has no notes");

    auto entered = withPhrase(song, place.target, phrase);
    if (auto* why = std::get_if<std::string>(&entered))
        return CommandResult::error(std::move(*why));
    // Said before the edit, which replaces the song the meter belongs to.
    auto said = enteredText(song, place.target, phrase, place.at);
    const auto title = "Enter " + enteringText(phrase) + " in " + intoText(song, place.target);
    if (!document_.edit(title, view().place(), [&](core::Song& edited)
                        { edited = std::get<core::Song>(std::move(entered)); }))
    {
        if (auto why = document_.takeRefusal())
            return CommandResult::error(std::move(*why));
        return CommandResult::error("The phrase changed nothing");
    }
    view().refresh();
    goToPhraseEnd(id, phrase);
    phraseEnd_ = PhraseEnd{.version = document_.version(),
                           .cursor = view().cursor(),
                           .at = phrase.end,
                           .nearest = phrase.last};
    return {true, std::move(said), false};
}

bool Workspace::startInsert()
{
    const auto found = phrasePlace();
    if (const auto* refused = std::get_if<CommandResult>(&found))
    {
        report(*refused);
        return true;
    }
    const auto& place = std::get<PhrasePlace>(found);
    if (repeat_.playbackSettings && repeat_.playbackSettings->command == kInsertCommand)
    {
        // . enters what was typed, all of it or none.
        const auto again = *std::exchange(repeat_.playbackSettings, std::nullopt);
        report(enterPhrase(again.arguments, place));
        return true;
    }
    if (document_.hasPreview())
    {
        refuse("Not while another preview is shown");
        return true;
    }
    following_ = false; // the cursor is where notes go, not with the playhead
    document_.breakMerge();
    insert_.emplace(InsertState{.place = place,
                                .before = document_.song(),
                                .from = view().place(),
                                .cursor = view().cursor(),
                                .version = document_.version(),
                                .opening = repeat_.changeKeys.size()});
    mode_ = Mode::Insert;
    return true;
}

// Reads what's typed in Insert mode: the phrase as far as it can go in, and if its last note
// can't yet, though the next key may change it, why; or why it's refused.
std::variant<Workspace::Typed, std::string> Workspace::readInsert(std::string_view text) const
{
    const auto& state = *insert_;
    const auto start = startOf(state.before, state.place.target, state.place.at,
                               state.place.nearest, ownChords(), true);
    const auto fits = [&](const core::Phrase& phrase)
    { return withPhrase(state.before, state.place.target, phrase); };

    auto read = core::readPhrase(text, start);
    core::PhraseTail tail;
    std::string why;
    if (auto* error = std::get_if<core::PhraseError>(&read))
    {
        tail = error->tail;
        why = std::move(error->message);
    }
    else
    {
        auto& phrase = std::get<core::Phrase>(read);
        auto merged = fits(phrase);
        if (auto* song = std::get_if<core::Song>(&merged))
            return Typed{.phrase = std::move(phrase), .song = std::move(*song)};
        tail = phrase.tail;
        why = std::get<std::string>(std::move(merged));
    }
    if (!tail.open)
        return why;
    // Without the note being typed.
    auto earlier = core::readPhrase(text.substr(0, tail.from), start);
    if (auto* error = std::get_if<core::PhraseError>(&earlier))
        return std::move(error->message);
    auto& phrase = std::get<core::Phrase>(earlier);
    auto merged = fits(phrase);
    if (auto* refused = std::get_if<std::string>(&merged))
        return std::move(*refused);
    return Typed{.phrase = std::move(phrase),
                 .song = std::get<core::Song>(std::move(merged)),
                 .waiting = std::move(why),
                 .waitingFrom = tail.from};
}

bool Workspace::typeInsert(std::string text, bool heard)
{
    auto read = readInsert(text);
    if (const auto* why = std::get_if<std::string>(&read))
    {
        refuse(*why);
        macros_.failed = macros_.depth > 0;
        return false;
    }
    auto& typed = std::get<Typed>(read);
    auto& state = *insert_;
    const auto& target = state.place.target;
    const auto& notes = typed.phrase.notes;
    // From the song as it was each time, so nothing's left of what's typed and taken back, such
    // as bars added for notes past the end; one undo step, gone if it comes to nothing.
    const auto title =
        "Enter " + enteringText(typed.phrase) + " in " + intoText(state.before, target);
    document_.edit(
        title, state.from, [&](core::Song& song) { song = std::move(typed.song); },
        "insert " + std::to_string(state.version));
    if (auto why = document_.takeRefusal())
    {
        refuse(std::move(*why));
        return false;
    }
    state.entered = document_.version();
    state.text = std::move(text);
    state.waitingFrom = typed.waitingFrom;
    view().refresh();
    if (typed.phrase.end == state.place.at)
        view().setCursor(state.cursor);
    else
        goToPhraseEnd(target.track, typed.phrase);
    if (!typed.waiting.empty())
        setMessage(std::move(typed.waiting), MessageKind::Information);

    // The note typed, or changed by the key, is heard; a chord once it's closed, and a chord's
    // name once its closing quote is typed.
    std::vector<core::Note> struck;
    core::Tick at = 0;
    const auto& tail = typed.phrase.tail;
    if (!typed.waitingFrom && !tail.unclosed && !tail.naming)
    {
        for (const auto i : tail.struck)
        {
            struck.push_back(std::get<core::Note>(notes[i].data));
            at = notes[i].tick;
        }
        if (tail.chord)
        {
            const auto& object = typed.phrase.chords[*tail.chord];
            for (const int pitch : core::chordObjectPitches(object, {}))
                struck.push_back({.pitch = static_cast<std::uint8_t>(pitch),
                                  .velocity = static_cast<std::uint8_t>(object.velocity),
                                  .duration = object.length});
            at = object.start;
        }
    }
    if (heard && !struck.empty() && (struck != state.struck || tail.from != state.struckFrom))
    {
        if (struck.size() == 1)
            auditionNote(target.track, {at, struck.front()});
        else
            auditionChord(target.track, struck, at);
    }
    state.struck = std::move(struck);
    state.struckFrom = tail.from;
    return true;
}

bool Workspace::insertKey(char32_t character)
{
    if (!insertStands())
        return true;
    typeInsert(insert_->text + encodeUtf8(std::u32string(1, character)), true);
    return true;
}

bool Workspace::insertBackspace()
{
    if (!insertStands())
        return true;
    auto text = decodeUtf8(insert_->text);
    if (text.empty())
    {
        refuse("Nothing more typed to take back", MessageKind::Information);
        return true;
    }
    text.pop_back();
    typeInsert(encodeUtf8(text), false);
    return true;
}

bool Workspace::insertStands()
{
    // The song changed by something else, as a recording ending: what's typed is kept, and
    // Insert mode, which edits the song as it was, ends.
    const auto refusal = eventEditRefusal(insert_->place.target.track);
    if (document_.version() == insert_->entered.value_or(insert_->version) && !refusal)
        return true;
    insert_.reset();
    mode_ = Mode::Normal;
    refuse(refusal.value_or("The song changed, so Insert mode ended"));
    return false;
}

void Workspace::endInsert()
{
    if (!insert_)
        return;
    if (!insertStands())
        return;
    // A note that couldn't go in is dropped, a chord left open closed, a chord's name left open
    // dropped, and a tie to nothing taken off, leaving a phrase , p would take.
    auto text = insert_->text;
    std::string dropped;
    if (insert_->waitingFrom)
    {
        dropped = text.substr(*insert_->waitingFrom);
        text.resize(*insert_->waitingFrom);
    }
    if (const auto read = readInsert(text); const auto* typed = std::get_if<Typed>(&read))
    {
        const auto& tail = typed->phrase.tail;
        if (tail.unclosed)
            text = tail.struck.empty() ? text.substr(0, tail.from) : text + ">";
        if (tail.naming)
        {
            dropped = text.substr(tail.from);
            text.resize(tail.from);
        }
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '~'))
        text.pop_back();
    message_.clear();
    typeInsert(text, false);

    const auto read = readInsert(text);
    const auto state = std::move(*std::exchange(insert_, std::nullopt));
    mode_ = Mode::Normal;
    document_.breakMerge();
    const auto* typed = std::get_if<Typed>(&read);
    if (typed == nullptr)
        return;
    const auto& phrase = typed->phrase;
    const auto left = dropped.empty() ? std::string{} : "; " + dropped + " left out";
    if (phrase.notes.empty() && phrase.chords.empty())
    {
        if (!left.empty())
            setMessage("Nothing entered" + left, MessageKind::Information);
        return;
    }
    phraseEnd_ = PhraseEnd{.version = document_.version(),
                           .cursor = view().cursor(),
                           .at = phrase.end,
                           .nearest = phrase.last};
    if (state.opening > 0)
    {
        repeat_.changeKeys.resize(state.opening);
        repeat_.changeSettings = SettingsRepeat{std::string{kInsertCommand}, text};
    }
    setMessage(enteredText(state.before, state.place.target, phrase, state.place.at) + left,
               MessageKind::Information);
}

} // namespace modal::ui
