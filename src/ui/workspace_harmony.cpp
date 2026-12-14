// SPDX-License-Identifier: GPL-3.0-or-later

// The Harmony group (decided 10 December 2026): , h k sets the key from the cursor on, or over
// the selection, , h d deletes the key change here, and , h c makes a chord object.

#include <modal/core/chords.hpp>
#include <modal/core/scale.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

std::string keyName(const core::Key* key)
{
    return key ? key->text() : "no key";
}

bool sameKey(const core::Key* a, const core::Key* b)
{
    return a == b || (a && b && *a == *b);
}

// Where a key set at a tick stops: the next key change, or the section's end.
core::Tick keyEnd(const core::Song& song, core::Tick tick)
{
    auto end = song.sectionStart(song.sectionAt(tick) + 1);
    for (const auto& change : song.keys())
        if (change.tick > tick)
            end = std::min(end, change.tick);
    return end;
}

// What the tracks without a drum map play from one tick to another, to suggest keys by.
std::vector<core::Sounding> pitchedNotes(const core::Song& song, core::Tick from, core::Tick to)
{
    std::vector<core::Sounding> notes;
    for (const auto& track : song.tracks())
    {
        if (track->drumMap)
            continue;
        for (const auto& event : song.events(track->id()).startingIn(from, to))
            if (const auto* note = std::get_if<core::Note>(&event.data); note && !event.muted)
                notes.push_back({note->pitch, note->duration});
    }
    return notes;
}

} // namespace

std::optional<std::pair<core::Tick, core::Tick>> Workspace::harmonySelection() const
{
    auto span = selection_ ? view().selectionSpan() : std::nullopt;
    if (span && where() == Where::EventList)
    {
        const auto& meter = meterHere();
        span->second = meter.barStart(meter.toBarBeatTick(span->second - 1).bar + 1);
    }
    if (span)
        span->second = std::min(span->second, document_.song().end());
    return span;
}

CommandResult Workspace::keyCommand(std::string_view text)
{
    const auto& song = document_.song();
    const auto span = harmonySelection();
    if (selection_ && (!span || span->first >= span->second))
        return CommandResult::error("The selection has no time in the song to set a key for");
    const bool arrangement = where() == Where::Tracks || where() == Where::Strip;
    const auto from = span          ? span->first
                      : arrangement ? tempoRampSpan().first
                                    : view().cursor().tick;
    const auto to = span ? std::optional{span->second} : std::nullopt;
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return setKey(text, from, to);

    // By the notes the key would cover in its section.
    const auto end = to ? *to : std::max(keyEnd(song, from), from);
    const auto* here = song.keyAt(from);
    const auto question = to ? "Key for " + view().position(from) + " to " + view().position(*to)
                             : "Key from " + view().position(from);
    askKeyText(question, pitchedNotes(song, from, end), std::nullopt,
               here ? here->text() : lastKey_,
               [this, from, to](const std::string& answer) { report(setKey(answer, from, to)); });
    return {true};
}

CommandResult Workspace::setKey(std::string_view text, core::Tick from,
                                std::optional<core::Tick> to)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    const auto key = core::parseKey(text, scales());
    if (!key && text != "none")
        return CommandResult::error("Not a key: " + std::string{text} +
                                    "; type a tonic and a scale, as D dorian, a tonic alone for "
                                    "major, as Eb, or none");
    if (key)
        lastKey_ = key->text();
    const auto change = [&](core::Song& song)
    {
        if (to)
            song.setKey(from, *to, key);
        else
            song.setKey(from, key);
    };
    auto tried = document_.song();
    change(tried);
    const bool repeats = !to && sameKey(tried.keyAt(from), document_.song().keyAt(from));
    if (tried == document_.song() || repeats)
        return {true, "It's already " + keyName(tried.keyAt(from)) + " here", false};
    document_.edit("Set the key to " + (key ? key->text() : std::string{"none"}), view().place(),
                   change);
    layOut();
    refresh();
    const auto& song = document_.song();
    const auto end = to ? *to : keyEnd(song, from);
    auto said = keyName(song.keyAt(from)) + " from " + view().position(from) +
                (end == song.end() ? std::string{" to the end"} : " to " + view().position(end));
    said[0] = said[0] == 'n' ? 'N' : said[0];
    return {true, std::move(said), false};
}

CommandResult Workspace::deleteHarmony()
{
    const auto& song = document_.song();
    const auto span = harmonySelection();
    const bool arrangement = where() == Where::Tracks || where() == Where::Strip;
    const auto tick = view().cursor().tick;
    const auto [from, to] = span          ? *span
                            : arrangement ? tempoRampSpan()
                                          : std::pair{tick, tick + 1};
    // A section's having no key at its start is among the song's changes, but isn't one to
    // delete.
    std::vector<core::KeyChange> doomed;
    for (const auto& change : song.keys())
    {
        if (change.tick >= from && change.tick < to &&
            (change.key || song.sectionStart(song.sectionAt(change.tick)) != change.tick))
            doomed.push_back(change);
    }
    if (doomed.empty())
    {
        if (span)
            return CommandResult::error("There are no key changes in the selection");
        const auto* key = song.keyAt(from);
        if (!key)
            return CommandResult::error("There's no key here; " + keysOf("key") + " sets one");
        const auto keys = song.keys();
        const auto set =
            std::prev(std::ranges::upper_bound(keys, from, {}, &core::KeyChange::tick));
        return CommandResult::error("No key change here; " + key->text() + " is set at " +
                                    view().position(set->tick));
    }
    // The first in the arrangement's bar or section, as the cursor there is all of it.
    if (!span)
        doomed.resize(1);
    const auto first = doomed.front();
    const auto name = first.key ? first.key->text() : std::string{"none"};
    const auto what = doomed.size() == 1 ? "the key change to " + name
                                         : std::to_string(doomed.size()) + " key changes";
    document_.edit("Delete " + what, view().place(),
                   [&](core::Song& edited)
                   {
                       for (const auto& change : doomed)
                           edited.removeKey(change.tick);
                   });
    endVisual();
    layOut();
    refresh();
    auto said = "Deleted " + what;
    if (doomed.size() == 1)
        said += " at " + view().position(first.tick) + ", leaving " +
                keyName(document_.song().keyAt(first.tick));
    return {true, std::move(said), false};
}

CommandResult Workspace::chordCommand(std::string_view text)
{
    const auto& song = document_.song();
    const auto here = view().cursor();
    const auto* track = here.track ? song.track(*here.track) : nullptr;
    if (track == nullptr)
        return CommandResult::error("A chord object goes on a track");
    if (track->drumMap)
        return CommandResult::error("Chord objects are for pitched tracks, and " + track->name +
                                    " has a drum map");
    if (const auto target = view().editTarget(); target && target->take)
        return CommandResult::error(
            "Chord objects belong to the part, not a take: make them on the comp");
    const auto span = harmonySelection();
    if (selection_ && (!span || span->first >= span->second))
        return CommandResult::error("The selection has no time in the song for a chord");
    const auto& meter = meterHere();
    const auto bar = meter.toBarBeatTick(here.tick).bar;
    const auto [from, to] = span ? *span : std::pair{meter.barStart(bar), meter.barStart(bar + 1)};
    const int pitch = here.pitch ? int{*here.pitch} : core::ChordObject::kDefaultRegister;
    const auto id = *here.track;
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return makeChordObject(text, id, from, to, pitch);

    // The chord object before it on the track offered, so one can be repeated with Enter.
    std::string offered = lastChord_;
    for (const auto& object : song.chordObjects(id))
        if (object.start < from)
            offered = core::chordText(object.chord, song.keyAt(object.start));
    askValue("Chord to play from " + view().position(from) + " to " + view().position(to) +
                 " (Am7, G/B): ",
             offered, [this, id, from, to, pitch](const std::string& answer)
             { report(makeChordObject(answer, id, from, to, pitch)); });
    return {true};
}

CommandResult Workspace::makeChordObject(std::string_view text, core::TrackId track,
                                         core::Tick from, core::Tick to, int registerPitch)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    const auto chord = core::parseChord(text);
    if (!chord)
        return CommandResult::error("Not a chord: " + std::string{text} +
                                    "; type its name, as Am7 or G/B, or its notes from the root, "
                                    "as C(1 3 4)");
    core::ChordObject object;
    object.start = from;
    object.length = to - from;
    object.chord = *chord;
    object.registerPitch = registerPitch;
    auto tried = document_.song();
    const auto made = tried.addChordObject(track, object);
    if (!made.done())
        return CommandResult::error(chordRefusalText(made));
    const auto name = core::chordText(*chord, tried.keyAt(from));
    lastChord_ = std::string{text};
    document_.edit("Make the " + name + " chord object", view().place(),
                   [&](core::Song& song) { song.addChordObject(track, object); });
    endVisual();
    refresh();
    return {true, "Made the " + name + ", " + view().position(from) + " to " + view().position(to),
            false};
}

} // namespace modal::ui
