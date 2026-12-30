// SPDX-License-Identifier: GPL-3.0-or-later

// The Harmony group (decided 10 December 2026): , h k sets the key from the cursor on, or over
// the selection, , h d deletes the key change here, , h c makes a chord object and , h b bakes them
// into notes.

#include <modal/core/chord_object.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/track_fields.hpp>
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
    askKeyText(question, core::pitchedSoundings(song, from, end), std::nullopt,
               here ? here->text() : lastKey_,
               [this, from, to](const std::string& answer) { report(setKey(answer, from, to)); });
    return {true};
}

CommandResult Workspace::findSectionKeys()
{
    // The cursor's section, or each the selection touches (agreed 27 December 2026).
    const auto& song = document_.song();
    const auto span = harmonySelection();
    if (selection_ && (!span || span->first >= span->second))
        return CommandResult::error("The selection has no time in the song to find a key for");
    const auto tick = span ? span->first : view().cursor().tick;
    if (tick >= song.end())
        return CommandResult::error("There's no section here");
    const auto first = song.sectionAt(tick);
    const auto last = span ? song.sectionAt(span->second - 1) : first;
    const auto name = [&](std::size_t section) { return song.sections()[section]->name(); };
    const auto changing = [&](std::size_t section, const core::SectionKey& found)
    {
        const auto& change = found.changes.front();
        return name(section) + " looks like " + change.before.text() + ", then " +
               change.after.text() + " from about bar " +
               std::to_string(song.meter().toBarBeatTick(change.at).bar) +
               (found.changes.size() > 1 ? ", and changes again" : "");
    };
    if (first == last)
    {
        const auto start = song.sectionStart(first);
        const auto end = song.sectionStart(first + 1);
        const auto found = core::findSectionKey(song, first, scales());
        if (!found.changes.empty())
            return CommandResult::error(changing(first, found) +
                                        "; no key set: split it there, "
                                        "or set each part's with " +
                                        keysOf("key"));
        if (!found.clear)
        {
            const auto notes = core::pitchedSoundings(song, start, end);
            const auto* here = song.keyAt(start);
            askKeyText((notes.size() < core::kEnoughForKey ? "Too few notes to tell; key for "
                                                           : "Not clear from its notes; key for ") +
                           name(first),
                       notes, std::nullopt, here ? here->text() : lastKey_,
                       [this, start, end](const std::string& answer)
                       { report(setKey(answer, start, end)); });
            return {true};
        }
    }
    std::vector<std::pair<std::size_t, core::Key>> clear;
    std::string set;
    std::string left;
    const auto list = [](std::string& to, const std::string& what)
    { to += (to.empty() ? "" : ", ") + what; };
    for (auto section = first; section <= last; ++section)
    {
        const auto found = core::findSectionKey(song, section, scales());
        if (found.clear && found.changes.empty())
        {
            clear.emplace_back(section, *found.clear);
            list(set, found.clear->text() + " for " + name(section));
        }
        else
            list(left, name(section) + (found.changes.empty() ? "" : " (its key changes)"));
    }
    if (!left.empty())
        left = "not clear, so left: " + left;
    if (clear.empty())
        return CommandResult::error("No keys set; " + left);
    const auto change = [&](core::Song& edited)
    {
        for (const auto& [section, key] : clear)
            edited.setKey(edited.sectionStart(section), edited.sectionStart(section + 1), key);
    };
    auto tried = song;
    change(tried);
    const auto rest = left.empty() ? std::string{} : "; " + left;
    if (tried == song)
        return {true, "Already " + set + rest, false};
    lastKey_ = clear.back().second.text();
    // Said before the edit, which changes the song it's read from.
    auto said = set + ", from " + (clear.size() == 1 ? "its" : "their") + " notes" + rest;
    document_.edit(clear.size() == 1 ? "Set the key to " + clear[0].second.text()
                                     : std::string{"Set the sections' keys"},
                   view().place(), change);
    layOut();
    refresh();
    return {true, std::move(said), false};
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

CommandResult Workspace::leadingRangeCommand(std::string_view text)
{
    const auto cursor = view().cursor().track;
    if (!cursor || where() == Where::Strip)
        return CommandResult::error("A voice-leading range needs a track");
    const auto& song = document_.song();
    std::vector<core::TrackId> ids{*cursor};
    if (const auto block = selection_ ? trackBlock() : std::nullopt)
    {
        if (selection_->kind == SelectionKind::Range)
            return CommandResult::error(
                "v selects time across every track: V or Ctrl-v selects tracks");
        ids.clear();
        for (std::size_t i = 0; i < block->second; ++i)
            ids.push_back(song.tracks()[block->first + i]->id());
    }
    std::erase_if(ids, [&](core::TrackId id) { return song.track(id)->percussion; });
    if (ids.empty())
        return CommandResult::error("Chords aren't led on a percussion track");
    if (text.find_first_not_of(' ') != std::string_view::npos)
        return setLeadingRange(text, ids);
    const auto now = song.track(ids.front())->leadingRange;
    const bool alike = std::ranges::all_of(ids, [&](core::TrackId id)
                                           { return song.track(id)->leadingRange == now; });
    const bool set = alike && !now.whole();
    const auto pitch = [](int each) { return core::pitchName(static_cast<std::uint8_t>(each)); };
    const auto given = pitch(now.lowest) + " " + pitch(now.highest);
    askFor(
        "Keep led chords on " + trackNames(song, ids) + " between" +
            (set ? " (" + given + "), or none: " : ", such as G3 G5: "),
        [this, ids](const std::string& answer) { report(setLeadingRange(answer, ids)); },
        set ? given : std::string{});
    return {true};
}

CommandResult Workspace::setLeadingRange(std::string_view text,
                                         const std::vector<core::TrackId>& ids)
{
    std::vector<std::string> words;
    for (std::size_t at = 0; (at = text.find_first_not_of(' ', at)) != std::string_view::npos;)
    {
        const auto end = std::min(text.find(' ', at), text.size());
        words.emplace_back(text.substr(at, end - at));
        at = end;
    }
    core::PitchRange range;
    if (words.size() != 1 || words.front() != "none")
    {
        const auto lowest = words.size() == 2 ? core::parsePitch(words[0]) : std::nullopt;
        const auto highest = words.size() == 2 ? core::parsePitch(words[1]) : std::nullopt;
        if (!lowest || !highest)
            return CommandResult::error("Not a range of pitches: " + std::string{text} +
                                        "; type the lowest and highest, such as G3 G5, or none");
        const auto [low, high] = std::minmax(*lowest, *highest);
        range = {.lowest = low, .highest = high};
    }
    const auto names = trackNames(document_.song(), ids);
    const auto what = range.whole() ? std::string{"none"} : rangeText(range);
    document_.edit("Voice-leading range of " + names + ": " + what, view().place(),
                   [&](core::Song& song)
                   {
                       for (const auto id : ids)
                           song.updateTrack(id, [&](core::Track& track)
                                            { track.leadingRange = range; });
                   });
    endVisual();
    refresh();
    std::size_t outside = 0;
    for (const auto id : ids)
        outside += core::ledOutside(document_.song().chordObjects(id), range);
    return {true, "Voice-leading range of " + names + ": " + what + outsideText(outside), false};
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
    if (auto refusal = chordPlaceRefusal(*track, view().editTarget(), "make them"))
        return CommandResult::error(std::move(*refusal));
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
        ((where() == Where::PianoRoll && pianoRoll().currentChordObject().has_value()) ||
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
        count == 1 ? "the " + core::chordText(first.chord,
                                              chordKey(song, taken.front().first, first.start),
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
    const auto name = core::chordText(*chord, chordKey(tried, track, from), ownChords());
    lastChord_ = std::string{text};
    document_.edit("Make the " + name + " chord object", view().place(),
                   [&](core::Song& song) { song.addChordObject(track, object); });
    endVisual();
    refresh();
    return {true, "Made the " + name + ", " + view().position(from) + " to " + view().position(to),
            false};
}

} // namespace modal::ui
