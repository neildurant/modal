// SPDX-License-Identifier: GPL-3.0-or-later

// Entering a phrase typed as text (agreed 16 December 2026): , p asks for it, and :phrase TEXT
// takes it, putting its notes in at the cursor as p puts.

#include <modal/core/phrase.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>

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

} // namespace

CommandResult Workspace::phraseCommand(std::string_view text)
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

    if (text.find_first_not_of(' ') != std::string_view::npos)
        return enterPhrase(text, place);

    // . types the phrase entered, whatever was recalled or corrected at the prompt to get it.
    const auto opening = repeat_.changeKeys.size();
    askFor("Phrase at " + view().position(place.at) + ": ",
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
    const auto* track = song.track(id);
    if (track == nullptr)
        return CommandResult::error("That track is gone");
    const auto& meter = song.meter(id);
    auto read = core::readPhrase(text, {.meter = meter,
                                        .at = place.at,
                                        .nearest = place.nearest,
                                        .length = track->defaultLength(),
                                        .velocity = track->noteVelocity});
    if (auto* error = std::get_if<core::PhraseError>(&read))
        return CommandResult::error(std::move(error->message));
    auto& phrase = std::get<core::Phrase>(read);
    if (phrase.notes.empty())
        return CommandResult::error("Nothing to enter: the phrase has no notes");
    const auto count = phrase.notes.size();
    const auto lastNote = phrase.notes.back();

    auto merged = addedToTake(song, place.target, std::move(phrase.notes));
    if (auto* why = std::get_if<std::string>(&merged))
        return CommandResult::error(std::move(*why));
    const auto what = count == 1 ? std::string{"1 note"} : std::to_string(count) + " notes";
    const auto into =
        place.target.take ? "take " + std::to_string(place.target.take->take) : track->name;
    // Said before the edit, which replaces the song the meter belongs to.
    const bool onBar = meter.barStart(meter.toBarBeatTick(place.at).bar) == place.at;
    auto said = "Entered " + what + " in " + into + " at " + putPlace(meter, place.at, onBar);
    if (!document_.edit("Enter " + what + " in " + into, view().place(),
                        [&](core::Song& edited)
                        {
                            core::updateTargetEvents(
                                edited, place.target, [&](core::EventList& events)
                                { events = std::get<core::EventList>(merged); });
                        }))
    {
        if (auto why = document_.takeRefusal())
            return CommandResult::error(std::move(*why));
        return CommandResult::error("The phrase changed nothing");
    }
    view().refresh();

    // On to its end, or in the event list, with no row there, its last note.
    const auto pitch = static_cast<std::uint8_t>(phrase.last);
    view().setCursor({id, phrase.end, pitch});
    if (where() == Where::EventList && view().cursor().tick != phrase.end)
        view().setCursor({id, lastNote.tick, std::get<core::Note>(lastNote.data).pitch});
    phraseEnd_ = PhraseEnd{.version = document_.version(),
                           .cursor = view().cursor(),
                           .at = phrase.end,
                           .nearest = phrase.last};
    return {true, std::move(said), false};
}

} // namespace modal::ui
