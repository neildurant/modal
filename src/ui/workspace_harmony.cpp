// SPDX-License-Identifier: GPL-3.0-or-later

// The Harmony group (decided 10 December 2026): , h k sets the key from the cursor on, or over
// the selection, , h d deletes the key change here, , h c makes a chord object and , h b bakes them
// into notes.

#include <modal/core/chords.hpp>
#include <modal/core/scale.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cstdlib>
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

std::optional<std::pair<core::Tick, core::Tick>> Workspace::keyHere() const
{
    const auto& song = document_.song();
    if (selection_)
        return harmonySelection();
    if (where() == Where::Strip)
        return tempoRampSpan();
    // A change to what's there takes all of it, as Alt-k does a chord object, where setting a key
    // starts at the cursor (decided 15 December 2026). A bar in the arrangement is in the first
    // key it has.
    const bool bar = where() == Where::Tracks;
    const auto tick = view().cursor().tick;
    const auto [from, to] = bar ? tempoRampSpan() : std::pair{tick, tick + 1};
    const auto stretches = song.keyStretches(from, to);
    if (stretches.empty())
        return std::nullopt;
    const auto at = stretches.front().from;
    auto start = song.sectionStart(song.sectionAt(at));
    for (const auto& change : song.keys())
        if (change.tick <= at)
            start = std::max(start, change.tick);
    return std::pair{start, keyEnd(song, at)};
}

CommandResult Workspace::transposeKeysCommand(std::string_view text)
{
    const auto& song = document_.song();
    const auto span = keyHere();
    const auto stretches =
        span ? song.keyStretches(span->first, span->second) : std::vector<core::Song::KeyStretch>{};
    if (stretches.empty())
        return CommandResult::error("There's no key " +
                                    std::string{selection_ ? "in the selection" : "here"} + "; " +
                                    keysOf("key") + " sets one");
    const auto [from, to] = *span;
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return transposeKeys(text, from, to);
    const bool one = std::ranges::all_of(stretches, [&](const auto& each)
                                         { return each.key == stretches.front().key; });
    // Named with its time, as it can reach back before the cursor.
    const auto& meter = song.meter();
    const auto bars = [&]
    {
        const auto first = meter.toBarBeatTick(from).bar;
        const auto last = meter.toBarBeatTick(to - 1).bar;
        if (meter.barStart(first) != from || (meter.barStart(last + 1) != to && to != song.end()))
            return view().position(from) + " to " + view().position(to);
        return first == last ? "bar " + std::to_string(first)
                             : "bars " + std::to_string(first) + " to " + std::to_string(last);
    }();
    askFor("Transpose " +
               (one ? stretches.front().key.text()
                    : "the " + std::to_string(stretches.size()) + " keys") +
               ", " + bars + ", by how many semitones (+2, -3): ",
           [this, from, to](const std::string& answer)
           { report(transposeKeys(answer, from, to)); });
    return {true};
}

CommandResult Workspace::transposeKeys(std::string_view text, core::Tick from, core::Tick to)
{
    const auto by = semitones(text);
    if (!by)
        return CommandResult::error("Not a number of semitones: " + std::string{text} +
                                    "; type +2, -3 or 7");
    if (*by % 12 == 0)
        return {true, "That leaves a key as it is", false};
    const auto stretches = document_.song().keyStretches(from, to);
    const bool one = std::ranges::all_of(stretches, [&](const auto& each)
                                         { return each.key == stretches.front().key; });
    const auto what = one ? stretches.front().key.text() + " to " +
                                core::transposedKey(stretches.front().key, *by).text()
                          : std::to_string(stretches.size()) + " keys " +
                                (*by > 0 ? "up " : "down ") + std::to_string(std::abs(*by)) +
                                (std::abs(*by) == 1 ? " semitone" : " semitones");
    document_.edit("Transpose " + what, view().place(),
                   [&](core::Song& song) { song.transposeKeys(from, to, *by); });
    endVisual();
    layOut();
    refresh();
    const bool ends = to == document_.song().end();
    return {true,
            "Transposed " + what + " from " + view().position(from) +
                (ends ? std::string{" to the end"} : " to " + view().position(to)),
            false};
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
    // At the cursor for the track's default note length, as a note is, cut short where the next
    // chord object or section starts (decided 15 December 2026).
    const auto untilNext = [&]
    {
        const auto length = std::max<core::Tick>(track->defaultLength().toTicks(song.ppqn()), 1);
        auto end = here.tick + length;
        if (here.tick < song.end()) // past it, refused as leaving the song
            end = std::min(end, song.sectionStart(song.sectionAt(here.tick) + 1));
        for (const auto& object : song.chordObjects(*here.track))
            if (object.start > here.tick)
                end = std::min(end, object.start);
        return end;
    };
    const auto [from, to] = span ? *span : std::pair{here.tick, untilNext()};
    const int pitch = here.pitch ? int{*here.pitch} : core::ChordObject::kDefaultRegister;
    const auto id = *here.track;
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return makeChordObject(text, id, from, to, pitch);

    // The chord object before it on the track offered, so one can be repeated with Enter.
    std::string offered = lastChord_;
    for (const auto& object : song.chordObjects(id))
        if (object.start < from)
            offered = core::typedChord(object.chord, song.keyAt(object.start), ownChords());
    askValue("Chord to play from " + view().position(from) + " to " + view().position(to) +
                 " (Am7, G/B): ",
             offered, [this, id, from, to, pitch](const std::string& answer)
             { report(makeChordObject(answer, id, from, to, pitch)); });
    return {true};
}

CommandResult Workspace::bakeChords()
{
    const auto& song = document_.song();
    if (const auto target = view().editTarget(); target && target->take)
        return CommandResult::error("Chord objects belong to the part, not a take: bake them on "
                                    "the comp");
    const auto here = view().cursor();
    const bool onOne =
        !selection_ &&
        ((where() == Where::PianoRoll && pianoRoll_->currentChordObject().has_value()) ||
         (where() == Where::EventList && eventList_->onChordObject()));
    // The chord objects taken, by track.
    std::vector<std::pair<core::TrackId, std::vector<std::size_t>>> taken;
    if (selection_ || onOne)
    {
        const auto target = view().target(selection_ ? "visual" : "object-chord-object", 1);
        if (!target)
            return {true, {}, false, true}; // which has said why
        for (const auto& part : target->parts)
            if (!part.chords.empty())
                taken.emplace_back(part.target.track, part.chords);
    }
    else
    {
        // The bar's on the cursor's track, or on the strip its section's on every track.
        const auto [from, to] = tempoRampSpan();
        for (const auto& track : song.tracks())
        {
            if (where() != Where::Strip && here.track != track->id())
                continue;
            std::vector<std::size_t> which;
            const auto objects = song.chordObjects(track->id());
            for (std::size_t i = 0; i < objects.size(); ++i)
                if (objects[i].start >= from && objects[i].start < to)
                    which.push_back(i);
            if (!which.empty())
                taken.emplace_back(track->id(), std::move(which));
        }
    }
    if (taken.empty())
        return CommandResult::error(selection_ ? "No chord objects start in the selection"
                                    : where() == Where::Strip
                                        ? "No chord objects start in this section"
                                        : "No chord objects start in this bar");
    for (const auto& [track, which] : taken)
        if (const auto refusal = recording_.eventEditRefusal(track))
            return CommandResult::error(*refusal);

    std::size_t count = 0;
    for (const auto& [track, which] : taken)
        count += which.size();
    const auto& first = song.chordObjects(taken.front().first)[taken.front().second.front()];
    const auto what =
        count == 1
            ? "the " + core::chordText(first.chord,
                                       core::spellingKey(song, taken.front().first, first.start),
                                       ownChords())
            : std::to_string(count) + " chord objects";
    core::Song::BakedChords total;
    document_.edit("Bake " + what + " into notes", view().place(),
                   [&](core::Song& edited)
                   {
                       total = {};
                       for (const auto& [track, which] : taken)
                       {
                           const auto done = edited.bakeChordObjects(track, which);
                           if (!done)
                               continue;
                           total.notes += done->notes;
                           total.muted += done->muted;
                           total.fitted += done->fitted;
                           total.unled += done->unled;
                       }
                   });
    if (auto why = document_.takeRefusal())
        return CommandResult::error(std::move(*why));
    endVisual();
    layOut();
    refresh();
    if (onOne && where() == Where::PianoRoll && here.track && here.pitch)
    {
        // From between the chord's notes to the nearest of them, to edit next.
        std::optional<int> nearest;
        for (const auto& event : document_.song().events(*here.track).all())
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            if (note && event.tick <= here.tick && here.tick < event.tick + note->duration &&
                (!nearest ||
                 std::abs(note->pitch - *here.pitch) < std::abs(*nearest - *here.pitch)))
                nearest = note->pitch;
        }
        if (nearest)
            view().setCursor({here.track, here.tick, static_cast<std::uint8_t>(*nearest)});
    }

    auto said = "Baked " + what + " into " + std::to_string(total.notes) +
                (total.notes == 1 ? " note" : " notes");
    if (total.muted > 0)
        said += total.muted == total.notes ? ", all muted"
                                           : ", " + std::to_string(total.muted) + " of them muted";
    if (total.fitted > 0)
        said += "; " + std::to_string(total.fitted) + " fitted around notes already there";
    if (total.unled > 0)
        said += total.unled == 1 ? "; the chord after keeps its voicing, its Leading now off"
                                 : "; the " + std::to_string(total.unled) +
                                       " chords after keep their voicings, their Leading now off";
    return {true, std::move(said), false};
}

CommandResult Workspace::makeChordObject(std::string_view text, core::TrackId track,
                                         core::Tick from, core::Tick to, int registerPitch)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    const auto chord = core::parseChord(text, ownChords());
    if (!chord)
        return CommandResult::error("Not a chord: " + std::string{text} +
                                    "; type its name, as Am7 or G/B, or its notes from the root, "
                                    "as C(1 3 4)");
    core::ChordObject object;
    object.start = from;
    object.length = to - from;
    object.chord = *chord;
    object.registerPitch = registerPitch;
    // As a new note's: the track's default (decided 15 December 2026).
    if (const auto* on = document_.song().track(track))
        object.velocity = on->noteVelocity;
    auto tried = document_.song();
    const auto made = tried.addChordObject(track, object);
    if (!made.done())
        return CommandResult::error(chordRefusalText(made));
    const auto name = core::chordText(*chord, tried.keyAt(from), ownChords());
    lastChord_ = std::string{text};
    document_.edit("Make the " + name + " chord object", view().place(),
                   [&](core::Song& song) { song.addChordObject(track, object); });
    endVisual();
    refresh();
    return {true, "Made the " + name + ", " + view().position(from) + " to " + view().position(to),
            false};
}

} // namespace modal::ui
