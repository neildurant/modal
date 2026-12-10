// SPDX-License-Identifier: GPL-3.0-or-later

// The Harmony group (decided 10 December 2026): , h k sets the key from the cursor on, or over
// the selection, and , h d deletes the key change here.

#include <modal/core/scale.hpp>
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

// Where the key at a tick stops, through sections repeating it.
core::Tick keyEnd(const core::Song& song, core::Tick tick)
{
    const auto* key = song.keyAt(tick);
    for (const auto& change : song.keys())
        if (change.tick > tick && !sameKey(key, change.key ? &*change.key : nullptr))
            return change.tick;
    return song.end();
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
    auto end = to.value_or(song.end());
    if (!to && from < song.end())
    {
        end = song.sectionStart(song.sectionAt(from) + 1);
        for (const auto& change : song.keys())
            if (change.tick > from)
                end = std::min(end, change.tick);
    }
    const auto* here = song.keyAt(from);
    const auto question = to ? "Key for " + view().position(from) + " to " + view().position(*to)
                             : "Key from " + view().position(from);
    askKeyText(question, pitchedNotes(song, from, end), here ? here->text() : lastKey_,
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
    // How far it goes, as it may fill later sections or stop before them.
    const auto& song = document_.song();
    const auto end = keyEnd(song, from);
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

} // namespace modal::ui
