// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/edit_target.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/join_inspector.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <string>
#include <tuple>
#include <variant>

namespace modal::ui
{

// ]t and [t choose among the cursor's section and track's takes in stack order.

namespace
{

std::string trackName(const core::Song& song, core::TrackId id)
{
    const auto tracks = song.tracks();
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        if (tracks[i]->id() == id)
            return tracks[i]->name.empty() ? "track " + std::to_string(i + 1) : tracks[i]->name;
    }
    return "the track";
}

// "bar 5" or "bars 5–6", in the song's bars.
std::string barsText(const core::Song& song, core::Tick from, core::Tick to)
{
    const auto first = song.meter().toBarBeatTick(from).bar;
    const auto last = song.meter().toBarBeatTick(to - 1).bar;
    return first == last ? "bar " + std::to_string(first)
                         : "bars " + std::to_string(first) + "–" + std::to_string(last);
}

// The song given is what plays, the chooser's choices so far included, so the highlight starts
// on what's heard.
TakeChoice rangeChoice(const core::Song& song, core::TrackId track, std::size_t section,
                       core::Tick from, core::Tick to, bool singleBar)
{
    TakeChoice choice{.track = track,
                      .section = section,
                      .from = from,
                      .to = to,
                      .candidates = {},
                      .singleBar = singleBar,
                      .chosen = {}};
    const auto* part = song.sections()[section]->content(track);
    if (!part)
        return choice;
    const auto start = song.sectionStart(section);
    const auto active = core::activeSource(*part, from - start);
    // None first, as its lane is, always; then the takes with time in the range, a take covering
    // only part of it chosen where it covers (agreed 28 November 2026).
    choice.candidates.push_back(0);
    for (const auto& take : part->takes)
    {
        if (take.from < to - start && take.to > from - start)
            choice.candidates.push_back(take.id);
    }
    const auto found = std::ranges::find(choice.candidates, active);
    choice.selected = found == choice.candidates.end()
                          ? 0
                          : static_cast<std::size_t>(found - choice.candidates.begin());
    return choice;
}

// The section-relative range a choice applies to: where the take covers the chooser's range, or
// all of it for None.
core::TakeRange chosenRange(const core::Song& song, const TakeChoice& choice)
{
    const auto start = song.sectionStart(choice.section);
    core::TakeRange range{choice.from - start, choice.to - start, choice.take()};
    if (const auto* part = song.sections()[choice.section]->content(choice.track);
        part && range.take != 0)
    {
        if (const auto* take = part->take(range.take))
        {
            range.from = std::max(range.from, take->from);
            range.to = std::min(range.to, take->to);
        }
    }
    return range;
}

std::string choiceText(const core::Song& song, core::TrackId track, std::size_t section,
                       core::TakeRange range)
{
    const auto start = song.sectionStart(section);
    const auto& meter = song.meter(track);
    const bool none = range.take == 0;
    return (none ? std::string{"None"} : "Take " + std::to_string(range.take)) + " on " +
           trackName(song, track) + ", " + positionText(meter, start + range.from) + " to " +
           positionText(meter, start + range.to) + (none ? ": silent there" : "");
}

} // namespace

std::span<const core::TrackId> Workspace::expandedTakeTracks() const
{
    const auto found = expandedTakeTracks_.find(document_.underlying().identity());
    return found == expandedTakeTracks_.end() ? std::span<const core::TrackId>{}
                                              : std::span<const core::TrackId>{found->second};
}

CommandResult Workspace::toggleTakeLanes()
{
    const auto track = view().cursor().track;
    if (!track)
        return CommandResult::error("Go to a track to show its takes");
    const auto& song = document_.underlying();
    auto& expanded = expandedTakeTracks_[song.identity()];
    const auto found = std::ranges::find(expanded, *track);
    const bool show = found == expanded.end();
    if (show && std::ranges::none_of(song.sections(),
                                     [&](const auto& section)
                                     {
                                         const auto* part = section->content(*track);
                                         return part && !part->takes.empty();
                                     }))
        return {false, "No takes on " + trackName(song, *track), false, true};
    if (show)
        expanded.push_back(*track);
    else
        expanded.erase(found);
    layOut();
    return {true, "Take lanes " + std::string{show ? "shown on " : "hidden on "} +
                      trackName(song, *track)};
}

std::variant<Workspace::TakeTarget, CommandResult>
Workspace::takeTargetWithLanes(bool wholeSection, std::string_view doing)
{
    if (shown() != ViewKind::Arrangement && shown() != ViewKind::PianoRoll)
        return CommandResult::error(std::string{doing} + " in the arrangement or piano roll");
    return takeTarget(wholeSection, doing);
}

std::variant<Workspace::TakeTarget, CommandResult> Workspace::takeTarget(bool wholeSection,
                                                                         std::string_view doing)
{
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    const auto cursor = view().cursor();
    if (!cursor.track)
        return CommandResult::error("Go to a track first");

    const auto& song = document_.underlying();
    const auto& meter = song.meter(*cursor.track);
    const auto bar = meter.toBarBeatTick(cursor.tick).bar;
    auto from = meter.barStart(bar);
    auto to = std::min(meter.barStart(bar + 1), song.end());
    if (selection_)
    {
        const auto span = view().selectionSpan();
        if (!span)
            return CommandResult::error("Select some time first");
        if (shown() == ViewKind::Arrangement && selection_->anchor.track != cursor.track)
            return CommandResult::error(std::string{doing} + " on one track at a time");
        std::tie(from, to) = *span;
    }
    const auto section = song.sectionAt(selection_ ? from : cursor.tick);
    const auto start = song.sectionStart(section);
    const auto end = song.sectionStart(section + 1);
    if (!selection_)
    {
        from = wholeSection ? start : std::max(from, start);
        to = wholeSection ? end : std::min(to, end);
    }
    if (from >= to || from < start || to > end)
        return CommandResult::error(std::string{doing} + " within one section");
    return TakeTarget{*cursor.track, section, from, to};
}

bool Workspace::editingTake() const
{
    const auto target = view().editTarget();
    return target && target->take;
}

bool Workspace::takeInAnyPane() const
{
    return std::ranges::any_of(pianoRolls_->all(),
                               [](const auto& pane) { return pane->editedTake().has_value(); });
}

CommandResult Workspace::chooseTakeRange()
{
    // Editing a take hides the comp the chooser chooses for.
    if (editingTake())
        return {false, "Takes are chosen in the comp, not in a take", false, true};
    auto target = takeTargetWithLanes(false, "Choose a take");
    if (auto* refused = std::get_if<CommandResult>(&target))
        return *refused;
    const auto [track, section, from, to] = std::get<TakeTarget>(target);
    const auto& song = document_.underlying();
    // With None to choose, a part with one take has a choice too.
    const auto* part = song.sections()[section]->content(track);
    if (!part || part->takes.empty())
        return CommandResult::error("No takes here");

    auto choice = rangeChoice(document_.song(), track, section, from, to, !selection_);
    // From a lane, on its take, if it has time here.
    if (const auto lane = view().cursorTake())
    {
        if (const auto found = std::ranges::find(choice.candidates, *lane);
            found != choice.candidates.end())
            choice.selected = static_cast<std::size_t>(found - choice.candidates.begin());
    }
    endVisual();
    takeChoice_ = std::move(choice);
    layOut();
    return {true};
}

CommandResult Workspace::inspectJoin()
{
    // Editing a take hides the comp its joins are in.
    if (editingTake())
        return {false, "Joins are in the comp: Backspace to leave the take", false, true};
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    const auto cursor = view().cursor();
    if (!cursor.track)
        return CommandResult::error("Go to a track first");
    const auto& song = document_.underlying();
    const auto found = joinAt(song, *cursor.track, cursor.tick);
    if (const auto* why = std::get_if<std::string>(&found))
        return {false, *why, false, true};
    const auto& place = std::get<JoinPlace>(found);
    auto opened = JoinInspector::open(document_, place);
    if (auto* why = std::get_if<std::string>(&opened))
        return {false, std::move(*why), false, true};
    endVisual();
    // From the arrangement, in the piano roll, as gr goes there (decided 2 December 2026).
    show(ViewKind::PianoRoll);
    pianoRoll().inspectJoin(std::get<JoinInspector>(std::move(opened)),
                            song.sectionStart(place.section) + place.join.at);
    return {true};
}

CommandResult Workspace::bakeCompToTrackCommand()
{
    // What the track plays, written to a new track below it, which mutes it, or to another
    // track, replacing what that has over the time (agreed 2 December 2026). Its ramps go as
    // ramps, as it bakes the takes, not the track.
    if (editingTake())
        return {false, "Bake the comp, not a take: Backspace to leave the take", false, true};
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    if (shown() != ViewKind::Arrangement && shown() != ViewKind::PianoRoll)
        return CommandResult::error("Bake comp to track in the arrangement or piano roll");
    const auto source = view().cursor().track;
    if (!source)
        return CommandResult::error("Go to a track first");
    const auto& song = document_.underlying();
    core::Tick from = 0;
    core::Tick to = song.end();
    if (selection_)
    {
        const auto selected = view().selectionSpan();
        if (!selected)
            return CommandResult::error("Select some time first");
        std::tie(from, to) = *selected;
    }
    if (song.performedEvents(*source).startingIn(from, to).empty())
        return {false, "Nothing plays on " + trackName(song, *source) + " there to bake", false,
                true};
    std::vector<std::string> labels{"New track below, muting this one"};
    std::vector<std::optional<core::TrackId>> destinations{std::nullopt};
    for (const auto& track : song.tracks())
    {
        if (track->id() != *source)
        {
            labels.push_back(trackName(song, track->id()));
            destinations.emplace_back(track->id());
        }
    }
    ChoiceList list{std::move(labels), 0, true};
    list.name("track");
    chooser_.emplace("Bake comp to: ", std::move(list),
                     [this, source = *source, from, to,
                      destinations = std::move(destinations)](std::size_t chosen)
                     { report(bakeCompToTrack(source, destinations[chosen], from, to)); });
    return {true};
}

CommandResult Workspace::bakeCompToTrack(core::TrackId source,
                                         std::optional<core::TrackId> destination, core::Tick from,
                                         core::Tick to)
{
    const auto& song = document_.underlying();
    const auto name = trackName(song, source);
    const auto replaced = destination ? trackName(song, *destination) : std::string{};
    // A percussion track can't have chord objects (decided 17 December 2026).
    if (const auto* onto = destination ? song.track(*destination) : nullptr;
        onto != nullptr && onto->percussion &&
        std::ranges::any_of(song.chordObjects(source), [&](const core::ChordObject& object)
                            { return object.start < to && object.end() > from; }))
        return CommandResult::error("Chord objects are for pitched tracks, and " + replaced +
                                    " is a percussion track: , h b bakes " + name +
                                    "'s into notes first");
    const auto tracks = song.tracks();
    const auto below = static_cast<std::size_t>(
                           std::ranges::find(tracks, source, &core::Track::id) - tracks.begin()) +
                       1;
    std::uint32_t made = 0;
    std::optional<core::TrackId> onto = destination;
    document_.edit("Bake comp to track", view().place(),
                   [&](core::Song& edited)
                   {
                       if (!onto)
                       {
                           // Sounding as the source does: its settings, under a name of its own.
                           const auto settings = *edited.track(source);
                           const auto id = edited.addTrack(below, settings.name + " comp");
                           edited.updateTrack(id,
                                              [&](core::Track& track)
                                              {
                                                  const auto named = track.name;
                                                  track = settings.withId(id);
                                                  track.name = named;
                                                  track.mute = false;
                                                  track.solo = false;
                                              });
                           edited.updateTrack(source,
                                              [](core::Track& track) { track.mute = true; });
                           onto = id;
                       }
                       made = core::bakeCompToTrack(edited, source, *onto, from, to);
                   });
    endVisual();
    refresh();
    if (made == 0)
        return {false, "Nothing to bake on " + name, false, true};
    const auto& now = document_.underlying();
    const auto where = barsText(now, from, to);
    if (!destination)
        return {true, "Baked the comp of " + name + " to " + trackName(now, *onto) + ", " + where +
                          "; " + name + " muted"};
    return {true, "Baked the comp of " + name + " to " + replaced + ", " + where +
                      ", replacing what it had there"};
}

CommandResult Workspace::putAsTake()
{
    // The register as a new take on each track, chosen over its time, what played there kept
    // as an alternative, with joins at its ends (agreed 2 December 2026); a piece in each
    // section, as a recording has.
    if (editingTake())
        return {false, "Put as a take on the comp: Backspace to leave the take", false, true};
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    if (shown() != ViewKind::Arrangement && shown() != ViewKind::PianoRoll)
        return CommandResult::error("Put as a take in the arrangement or piano roll");
    const auto cursor = view().cursor();
    if (!cursor.track)
        return CommandResult::error("Go to a track first");
    const auto& reg = registers_.unnamed();
    if (!reg.sections.empty() || !reg.wholeTracks.empty())
        return {false, "Put as a take puts events, not whole tracks or sections", true, true};
    if (reg.empty())
        return {false, "Nothing yanked or deleted to put", true, true};
    const auto& song = document_.underlying();
    const auto tracks = song.tracks();
    const auto first = static_cast<std::size_t>(
        std::ranges::find(tracks, *cursor.track, &core::Track::id) - tracks.begin());
    if (first >= tracks.size())
        return CommandResult::error("Go to a track first");

    // Where it goes and how long it is: the register's time, from the cursor or its bar, or
    // the selection's, in its place.
    core::Tick from = cursor.tick;
    core::Tick span = reg.span;
    core::Tick starts = 0; // the latest event's start
    core::Tick extent = 0; // and the latest end
    for (const auto& events : reg.tracks)
    {
        for (const auto& event : events)
        {
            starts = std::max(starts, event.tick);
            const auto* note = std::get_if<core::Note>(&event.data);
            extent = std::max(extent, event.tick + (note ? note->duration : 0));
        }
    }
    if (selection_)
    {
        const auto selected = view().selectionSpan();
        if (!selected)
            return CommandResult::error("Select some time first");
        from = selected->first;
        span = selected->second - selected->first;
        if (starts >= span && extent > 0)
            return {false, "The register is longer than the selection", true, true};
    }
    else if (reg.bars)
    {
        const auto& meter = song.meter(*cursor.track);
        from = meter.barStart(meter.toBarBeatTick(cursor.tick).bar);
    }
    if (span <= 0)
        span = std::max<core::Tick>(extent, 1);
    const auto to = from + span;
    if (to > song.end())
        return CommandResult::error("Past the song's end: lengthen it first");

    const auto count = std::min(reg.tracks.size(), tracks.size() - first);
    // The tracks' ids, as the edit replaces the song they're read from.
    std::vector<core::TrackId> onto;
    for (std::size_t i = 0; i < count; ++i)
        onto.push_back(tracks[first + i]->id());
    std::size_t events = 0;
    bool ramps = false;
    bool chords = false;
    for (std::size_t i = 0; i < count; ++i)
    {
        events += reg.tracks[i].size();
        ramps = ramps || (i < reg.ramps.size() && !reg.ramps[i].empty());
        chords = chords || (i < reg.chords.size() && !reg.chords[i].empty());
    }
    const auto before = song.nextTakeId();
    document_.edit("Put as a take", view().place(),
                   [&](core::Song& edited)
                   {
                       for (std::size_t i = 0; i < count; ++i)
                       {
                           core::EventList put;
                           for (auto event : reg.tracks[i])
                           {
                               event.tick += from;
                               put.insert(std::move(event));
                           }
                           edited.addRecordedTake(onto[i], from, to, 0, put);
                       }
                   });
    endVisual();
    refresh();
    const auto& now = document_.underlying();
    const auto after = now.nextTakeId();
    if (after == before)
        return {false, "Nothing to put there", false, true};
    const auto takes = after - before == 1
                           ? "take " + std::to_string(before)
                           : "takes " + std::to_string(before) + "–" + std::to_string(after - 1);
    const auto names =
        count == 1 ? trackName(now, onto.front()) : std::to_string(count) + " tracks";
    return {true, "Put " + std::to_string(events) + (events == 1 ? " event" : " events") + " as " +
                      takes + " on " + names + ", " + barsText(now, from, to) +
                      (ramps && chords ? "; ramps and chord objects left out, as they're the part's"
                       : ramps         ? "; ramps left out, as they're the part's"
                       : chords        ? "; chord objects left out, as they're the part's"
                                       : "")};
}

bool Workspace::moveTakeBar(int direction)
{
    const auto& song = document_.underlying();
    const auto& current = *takeChoice_;
    const auto& meter = song.meter(current.track);
    const auto next = direction < 0 ? current.from - 1 : current.to;
    if (next < 0 || next >= song.end())
        return false;
    const auto bar = meter.toBarBeatTick(next).bar;
    const auto section = song.sectionAt(next);
    const auto from = std::max(meter.barStart(bar), song.sectionStart(section));
    const auto to = std::min(meter.barStart(bar + 1), song.sectionStart(section + 1));
    const auto track = current.track;
    auto chosen = std::move(takeChoice_->chosen);
    takeChoice_ = rangeChoice(document_.song(), track, section, from, to, true);
    takeChoice_->chosen = std::move(chosen);
    auto cursor = view().cursor();
    cursor.tick = from;
    view().setCursor(cursor);
    layOut();
    return true;
}

bool Workspace::takeChoiceKey(const Key& key)
{
    const auto binding = keymap_.match(Mode::Normal, std::vector<Key>{key});
    if (binding.binding &&
        (binding.binding->command == "play-toggle" || binding.binding->command == "play-cursor" ||
         binding.binding->command == "panic"))
        return transport(binding.binding->command);
    if (key.modifiers != kNoModifiers)
        return false;
    if (key.named == NamedKey::Escape)
    {
        closeTakeChoice();
        setMessage("Take choice cancelled", MessageKind::Information);
        return true;
    }
    auto& choice = *takeChoice_;
    if (choice.singleBar)
    {
        if (key.character == U'h' || key.named == NamedKey::Left)
            return moveTakeBar(-1);
        if (key.character == U'l' || key.named == NamedKey::Right)
            return moveTakeBar(1);
    }
    if (key.character == U'j' || key.named == NamedKey::Down)
    {
        choice.selected = std::min(choice.selected + 1, choice.candidates.size() - 1);
    }
    else if (key.character == U'k' || key.named == NamedKey::Up)
    {
        if (choice.selected > 0)
            --choice.selected;
    }
    else if (key.character == U'c')
    {
        // Heard from now, while the chooser's open, but kept only by Enter.
        choice.chosen.push_back({choice.section, chosenRange(document_.underlying(), choice)});
        updateTakePreview();
    }
    else if (key.named == NamedKey::Enter)
    {
        const auto track = choice.track;
        const auto chosen = std::move(choice.chosen);
        // Kept before the audition ends, so playback hears the choices once, as kept.
        if (!chosen.empty())
            applyTakeChoices(track, chosen);
        closeTakeChoice();
        if (chosen.empty())
            setMessage("Nothing chosen: c chooses the highlighted take", MessageKind::Information);
        return true;
    }
    else
    {
        return false;
    }
    return true;
}

void Workspace::applyTakeChoices(core::TrackId track, std::span<const TakeChoice::Chosen> chosen)
{
    const auto& song = document_.underlying();
    // Where each applies, as a take may cover only part of the range.
    std::string message;
    if (chosen.size() == 1)
        message = choiceText(song, track, chosen.front().section, chosen.front().range);
    else
    {
        auto from = song.end();
        core::Tick to = 0;
        for (const auto& [section, range] : chosen)
        {
            from = std::min(from, song.sectionStart(section) + range.from);
            to = std::max(to, song.sectionStart(section) + range.to);
        }
        message = "Takes chosen in " + std::to_string(chosen.size()) + " places on " +
                  trackName(song, track) + ", " + barsText(song, from, to);
    }
    const bool none = chosen.size() == 1 && chosen.front().range.take == 0;
    document_.edit(chosen.size() > 1 ? "Choose takes"
                   : none            ? "Choose None for range"
                                     : "Choose take for range",
                   view().place(),
                   [&](core::Song& edited)
                   {
                       for (const auto& [section, range] : chosen)
                           edited.updatePart(section, track, [&](core::TrackContent& part)
                                             { core::assignTake(part, range); });
                   });
    refresh();
    setMessage(message, MessageKind::Information);
}

CommandResult Workspace::chooseTakeHere(int count)
{
    auto target = takeTargetWithLanes(false, "Choose a take");
    if (auto* refused = std::get_if<CommandResult>(&target))
        return *refused;
    const auto [track, section, from, to] = std::get<TakeTarget>(target);
    const auto& song = document_.underlying();
    const auto where = " on " + trackName(song, track) + " in " + song.sections()[section]->name();
    if (const auto edited = view().editTarget();
        count <= 0 && edited && edited->take &&
        edited->take->section != song.sections()[section]->id())
    {
        return {false,
                "Take " + std::to_string(edited->take->take) + " has no time in " +
                    barsText(song, from, to) + where,
                false, true};
    }
    const auto* part = song.sections()[section]->content(track);
    if (!part || part->takes.empty())
        return {false, "No takes" + where, false, true};
    std::uint32_t take = 0;
    if (count > 0)
        take = static_cast<std::uint32_t>(count);
    else if (const auto lane = view().cursorTake())
        take = *lane;
    else
        return {false, "Go onto a take's lane to choose it, or give its number", false, true};
    const auto start = song.sectionStart(section);
    core::TakeRange range{from - start, to - start, take};
    if (take != 0)
    {
        const auto* chosen = part->take(take);
        if (!chosen)
            return {false, "No take " + std::to_string(take) + where, false, true};
        range.from = std::max(range.from, chosen->from);
        range.to = std::min(range.to, chosen->to);
        if (range.from >= range.to)
            return {false,
                    "Take " + std::to_string(take) + " has no time in " + barsText(song, from, to) +
                        where,
                    false, true};
    }
    endVisual();
    const auto playing = core::activeTakeRanges(*part, range.from, range.to);
    if (std::ranges::all_of(playing, [&](const core::TakeRange& r) { return r.take == take; }))
    {
        const auto already = take == 0 ? std::string{"None"} : "Take " + std::to_string(take);
        return {false, already + " already plays there" + where, false, true};
    }
    const TakeChoice::Chosen chosen[] = {{section, range}};
    applyTakeChoices(track, chosen);
    return {true, message_};
}

void Workspace::updateTakePreview()
{
    const auto& choice = *takeChoice_;
    if (!choice.chosen.empty())
    {
        // Heard through the document's listener, as every change is.
        auto preview = [track = choice.track, chosen = choice.chosen](const core::Song& song)
        {
            auto shown = song;
            for (const auto& [section, range] : chosen)
                shown.updatePart(section, track,
                                 [&](core::TrackContent& part) { core::assignTake(part, range); });
            return shown;
        };
        if (choicePreview_)
            choicePreview_.change(std::move(preview));
        else
            choicePreview_ =
                document_.holdPreview(core::Document::PreviewKind::Audition, std::move(preview));
    }
    else if (choicePreview_)
    {
        choicePreview_.reset();
    }
    else
    {
        return;
    }
    refresh();
}

void Workspace::closeTakeChoice()
{
    if (!takeChoice_)
        return;
    // Committed playback heard again, unless the choices were just kept.
    if (choicePreview_)
    {
        choicePreview_.reset();
        refresh();
    }
    const auto take = takeChoice_->take();
    takeChoice_.reset();
    layOut();
    view().setCursorTake(take);
}

CommandResult Workspace::stepTake(int count, bool forward)
{
    // Editing a take hides the comp they choose for.
    if (editingTake())
        return {false, "Takes are chosen in the comp, not in a take", false, true};
    auto target = takeTarget(false, "Step through takes");
    if (auto* refused = std::get_if<CommandResult>(&target))
        return *refused;
    const auto [track, section, from, to] = std::get<TakeTarget>(target);
    const auto& song = document_.underlying();
    const auto& in = *song.sections()[section];
    const auto where = " on " + trackName(song, track) + " in " + in.name();
    const auto* part = in.content(track);
    if (part == nullptr || part->takes.empty())
        return {false, "No takes" + where, false, true};
    const auto start = song.sectionStart(section);

    // Where a take covers the range, and so what choosing it there does.
    const auto covered = [&](const core::Take& take)
    {
        return core::TakeRange{std::max(from - start, take.from), std::min(to - start, take.to),
                               take.id};
    };
    const bool continuing = takeSteps_ && takeSteps_->track == track &&
                            takeSteps_->section == section && takeSteps_->from == from &&
                            takeSteps_->to == to && takeSteps_->version == document_.version() &&
                            takeSteps_->song == songNumber_ && takeSteps_->view == shown() &&
                            takeSteps_->after == view().cursor();
    if (!continuing)
    {
        // What played there first, then each take with time there whose choosing would change
        // what's heard, in stack order; what played there is that take's place if a take alone
        // played over all of it, and else first (decided 1 December 2026). None isn't among
        // them, as stepping into silence would surprise; , k c and the chooser choose it.
        const auto before = core::activeTakeRanges(*part, from - start, to - start);
        const auto alone = before.size() == 1 ? before.front().take : 0;
        TakeSteps steps{.track = track,
                        .section = section,
                        .from = from,
                        .to = to,
                        .cycle = {},
                        .start = 0,
                        .at = 0,
                        .stepped = false,
                        .version = 0,
                        .song = 0,
                        .view = shown(),
                        .after = {}};
        if (alone == 0)
            steps.cycle.push_back(0);
        for (const auto& take : part->takes)
        {
            if (take.from >= to - start || take.to <= from - start)
                continue;
            auto chosen = *part;
            core::assignTake(chosen, covered(take));
            if (take.id == alone)
            {
                steps.start = steps.cycle.size();
                steps.cycle.push_back(take.id);
            }
            else if (core::activeTakeRanges(chosen, from - start, to - start) != before)
                steps.cycle.push_back(take.id);
        }
        if (steps.cycle.size() < 2)
            return {false, "No other takes" + where + ", " + barsText(song, from, to), false, true};
        steps.at = steps.start;
        takeSteps_ = std::move(steps);
    }

    auto& steps = *takeSteps_;
    const auto size = static_cast<std::ptrdiff_t>(steps.cycle.size());
    const auto by = static_cast<std::ptrdiff_t>(std::max(count, 1));
    steps.at = static_cast<std::size_t>(
        ((static_cast<std::ptrdiff_t>(steps.at) + (forward ? by : -by)) % size + size) % size);
    const auto id = steps.cycle[steps.at];
    const bool back = steps.at == steps.start;
    const auto* take = part->take(id);
    const auto range =
        back || take == nullptr ? core::TakeRange{from - start, to - start, id} : covered(*take);
    const auto title =
        (id == 0 ? std::string{"Step back"} : "Choose take " + std::to_string(id)) + where;
    const auto choose = [&](core::Song& edited)
    {
        edited.updatePart(section, track,
                          [&](core::TrackContent& content) { core::assignTake(content, range); });
    };
    // Each step from the song as the first step found it, in the same undo step; back where
    // they started, no step (decided 1 December 2026), as a put and its swaps are one.
    if (steps.stepped)
    {
        const auto* latest = document_.latestStep();
        core::Document::AtomicGroup amend{document_, title, latest ? latest->place : view().place(),
                                          core::Document::amendLatest};
        if (!amend)
            return CommandResult::error("Couldn't step the take here");
        if (!back)
            document_.edit(title, view().place(), choose);
        amend.keep();
    }
    else if (!back)
    {
        document_.edit(title, view().place(), choose);
    }
    steps.stepped = !back;
    refresh();
    steps.version = document_.version();
    steps.song = songNumber_;
    steps.after = view().cursor();

    const auto& meter = song.meter(track);
    const auto span = range.from == from - start && range.to == to - start
                          ? barsText(song, from, to)
                          : positionText(meter, start + range.from) + " to " +
                                positionText(meter, start + range.to);
    const auto what = id == 0 ? std::string{"As it was"} : "Take " + std::to_string(id);
    return {true, what + where + ", " + span + " (" + std::to_string(steps.at + 1) + " of " +
                      std::to_string(steps.cycle.size()) + ")"};
}

// Messages begin with a word that can't be read as the verb "take" (decided 29 November 2026).

CommandResult Workspace::newTakeCommand()
{
    auto target = takeTargetWithLanes(true, "Make a new take");
    if (auto* refused = std::get_if<CommandResult>(&target))
        return *refused;
    const auto [track, section, from, to] = std::get<TakeTarget>(target);
    const auto& song = document_.underlying();
    const auto start = song.sectionStart(section);
    const auto where = " on " + trackName(song, track) + " in " + song.sections()[section]->name() +
                       ", " + barsText(song, from, to);
    std::uint32_t made = 0;
    document_.edit("New take", view().place(), [&](core::Song& edited)
                   { made = core::newTake(edited, section, track, from - start, to - start); });
    endVisual();
    if (made == 0)
        return CommandResult::error("Couldn't make a new take here");
    refresh();
    // It isn't chosen, what played going on playing (decided 1 December 2026), so it's written
    // into from its lane: in the arrangement, the lanes open with the cursor on it.
    if (shown() != ViewKind::Arrangement)
        return {true, "New take " + std::to_string(made) + where +
                          ", empty: Enter on its lane in the arrangement to write into it"};
    auto& expanded = expandedTakeTracks_[document_.underlying().identity()];
    if (std::ranges::find(expanded, track) == expanded.end())
        expanded.push_back(track);
    layOut();
    view().setCursorTake(made);
    return {true, "New take " + std::to_string(made) + where +
                      ", empty: Enter on its lane to write into it"};
}

std::variant<Workspace::NamedTake, CommandResult> Workspace::namedTake(int count,
                                                                       std::string_view doing)
{
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    const auto track = view().cursor().track;
    if (!track)
        return CommandResult::error("Go to a track first");
    const auto& song = document_.underlying();
    if (const auto edited = view().editTarget(); count <= 0 && edited && edited->take)
    {
        const auto found = core::targetTake(song, *edited);
        if (!found)
            return CommandResult::error("That take is gone");
        const auto where = " on " + trackName(song, edited->track) + " in " +
                           song.sections()[found->section]->name();
        return NamedTake{edited->track, found->section, found->take->id, where};
    }
    const auto tick = view().cursor().tick;
    const auto index = song.sectionAt(tick);
    const auto& section = *song.sections()[index];
    auto where = " on " + trackName(song, *track) + " in " + section.name();
    const auto* part = section.content(*track);
    if (part == nullptr || part->takes.empty())
        return CommandResult{false, "No takes" + where, false, true};
    // A count names the take by its number, as on its lane.
    if (count > 0)
    {
        const auto named = static_cast<std::uint32_t>(count);
        if (!part->take(named))
            return CommandResult{false, "No take " + std::to_string(named) + where, false, true};
        return NamedTake{*track, index, named, std::move(where)};
    }
    // On a lane, its take.
    if (const auto lane = view().cursorTake())
    {
        if (*lane == 0)
            return CommandResult{false, "Nothing to " + std::string{doing} + " on the None lane",
                                 false, true};
        return NamedTake{*track, index, *lane, std::move(where)};
    }
    if (const auto playing = core::playingTake(*part, tick - song.sectionStart(index)))
        return NamedTake{*track, index, *playing, std::move(where)};
    return CommandResult{false, "No take playing here to " + std::string{doing} + where, false,
                         true};
}

CommandResult Workspace::duplicateTakeCommand(int count)
{
    auto named = namedTake(count, "duplicate");
    if (auto* refused = std::get_if<CommandResult>(&named))
        return *refused;
    const auto& [track, index, original, where] = std::get<NamedTake>(named);
    const auto& song = document_.underlying();
    const auto* copied = song.sections()[index]->content(track)->take(original);
    const auto start = song.sectionStart(index);
    const auto span = barsText(song, start + copied->from, start + copied->to);
    std::uint32_t made = 0;
    document_.edit("Duplicate take " + std::to_string(original), view().place(),
                   [&](core::Song& edited)
                   { made = core::duplicateTake(edited, index, track, original); });
    if (made == 0)
        return CommandResult::error("Couldn't duplicate take " + std::to_string(original));
    refresh();
    return {true, "Duplicated take " + std::to_string(original) + " as take " +
                      std::to_string(made) + where + ", " + span};
}

CommandResult Workspace::discardTakeCommand(int count)
{
    auto named = namedTake(count, "discard");
    if (auto* refused = std::get_if<CommandResult>(&named))
        return *refused;
    const auto& [track, index, take, where] = std::get<NamedTake>(named);
    const auto number = std::to_string(take);
    const auto& song = document_.underlying();
    const bool lastTake = song.sections()[index]->content(track)->takes.size() == 1;
    const bool changed =
        document_.edit("Discard take " + number + where, view().place(),
                       [&](core::Song& edited) { core::discardTake(edited, index, track, take); });
    if (!changed)
        return {false, ""};
    refresh();
    return {true, "Discarded take " + number + where + (lastTake ? ". No takes left" : "")};
}

CommandResult Workspace::restoreTakeCommand(int count)
{
    auto named = namedTake(count, "restore");
    if (auto* refused = std::get_if<CommandResult>(&named))
        return *refused;
    const auto& [track, index, take, where] = std::get<NamedTake>(named);
    const auto& song = document_.underlying();
    const auto* restored = song.sections()[index]->content(track)->take(take);
    const auto start = song.sectionStart(index);
    const auto span = barsText(song, start + restored->from, start + restored->to);
    const auto number = std::to_string(take);
    bool changed = false;
    document_.edit("Restore take " + number + where, view().place(), [&](core::Song& edited)
                   { changed = core::restoreTake(edited, index, track, take); });
    if (!changed)
        return {false, "Take " + number + " already plays over all its span" + where, false, true};
    refresh();
    return {true, "Restored take " + number + where + ", " + span};
}

CommandResult Workspace::bakeCompCommand()
{
    if (recording_.pending())
        return CommandResult::error("Recording: Space stops it first");
    const auto track = view().cursor().track;
    if (!track)
        return CommandResult::error("Go to a track first");
    const auto& song = document_.underlying();
    const auto index = song.sectionAt(view().cursor().tick);
    const auto& section = *song.sections()[index];
    const auto where = " on " + trackName(song, *track) + " in " + section.name();
    const auto* part = section.content(*track);
    if (part == nullptr || part->takes.empty())
        return {false, "No takes" + where, false, true};
    const auto replaced = part->takes.size();
    std::uint32_t made = 0;
    document_.edit("Bake comp in place" + where, view().place(),
                   [&](core::Song& edited) { made = core::bakeComp(edited, index, *track); });
    if (made == 0)
        return {false, "Nothing to bake" + where + ": one take, no choices", false, true};
    refresh();
    return {true, "Baked the comp" + where + " into take " + std::to_string(made) + ", replacing " +
                      std::to_string(replaced) + (replaced == 1 ? " take" : " takes")};
}

CommandResult Workspace::createTakeFromCompCommand()
{
    auto target = takeTargetWithLanes(true, "Create a take from the comp");
    if (auto* refused = std::get_if<CommandResult>(&target))
        return *refused;
    const auto [track, section, from, to] = std::get<TakeTarget>(target);
    const auto& song = document_.underlying();
    const auto* part = song.sections()[section]->content(track);
    if (!part || part->takes.empty())
        return CommandResult::error("No takes here to make a comp of");
    const auto start = song.sectionStart(section);
    const auto where = " on " + trackName(song, track) + " in " + song.sections()[section]->name() +
                       ", " + barsText(song, from, to);
    std::uint32_t made = 0;
    document_.edit(
        "Create take from comp", view().place(), [&](core::Song& edited)
        { made = core::createTakeFromComp(edited, section, track, from - start, to - start); });
    endVisual();
    if (made == 0)
        return CommandResult::error("Couldn't create a take from the comp here");
    refresh();
    return {true, "Created take " + std::to_string(made) + " from the comp" + where};
}

CommandResult Workspace::copyToTakeCommand(int count)
{
    // Copy to take (agreed 29 November 2026): what's selected, from the comp or a take, to
    // another take at the same ticks, off the grid too, keeping the originals. A selection only
    // (decided 1 December 2026), within one section, as a take is a section's.
    const auto selection = view().copySelection();
    if (!selection)
        return {false, "Select what to copy first", false, true};
    if (const auto* why = std::get_if<std::string>(&*selection))
        return {false, *why, false, true};
    const auto& copy = std::get<CopySelection>(*selection);
    if (copy.events.empty())
    {
        // A ramp's points stay with the ramp, said as d and y say it (decided 1 December 2026).
        return {false,
                copy.rampsLeft > 0
                    ? "No events but a ramp's points; " + rampsLeftAlone(copy.rampsLeft)
                    : std::string{"Nothing selected to copy"},
                false, true};
    }
    const auto& song = document_.underlying();
    const auto [low, high] = std::ranges::minmax(copy.events, {}, &core::Event::tick);
    const auto section = song.sectionAt(low.tick);
    if (song.sectionAt(high.tick) != section)
        return {false, "Select within one section: a take belongs to one section", false, true};
    if (count > 0)
        return copyToTake(copy, section, static_cast<std::uint32_t>(count));

    // The takes the whole selection fits in, other than the one it comes from, to choose from
    // (decided 1 December 2026), as one it doesn't fit would only be refused.
    const auto& from = *song.sections()[section];
    const auto where = " on " + trackName(song, copy.source.track) + " in " + from.name();
    const auto* part = from.content(copy.source.track);
    const auto start = song.sectionStart(section);
    const auto own = copy.source.take && copy.source.take->section == from.id()
                         ? std::optional{copy.source.take->take}
                         : std::nullopt;
    std::vector<std::string> labels;
    std::vector<std::uint32_t> takes;
    for (std::size_t i = 0; part != nullptr && i < part->takes.size(); ++i)
    {
        const auto& take = part->takes[i];
        if (take.id != own && take.from <= low.tick - start && high.tick - start < take.to)
        {
            labels.push_back("Take " + std::to_string(take.id));
            takes.push_back(take.id);
        }
    }
    if (takes.empty())
        return {false, "No other take covers all of the selection" + where, false, true};
    ChoiceList list{std::move(labels), 0, true};
    list.name("take");
    chooser_.emplace("Copy to take: ", std::move(list),
                     [this, copy, section, takes = std::move(takes)](std::size_t chosen)
                     {
                         const auto result = copyToTake(copy, section, takes[chosen]);
                         report(result);
                         if (result.refused)
                             return;
                         // . copies the next selection to the same take (decided 1 December
                         // 2026), as N, k t would.
                         repeat_.changeKeys.clear();
                         for (const char c : std::to_string(takes[chosen]))
                             repeat_.changeKeys.push_back(Key::typed(static_cast<char32_t>(c)));
                         for (const auto& [keys, binding] : keymap_.bindings(Mode::Visual))
                         {
                             if (binding.command == "take-copy")
                             {
                                 std::ranges::copy(keys, std::back_inserter(repeat_.changeKeys));
                                 break;
                             }
                         }
                     });
    return {true};
}

CommandResult Workspace::copyToTake(const CopySelection& copy, std::size_t section,
                                    std::uint32_t take)
{
    const auto& song = document_.underlying();
    const auto track = copy.source.track;
    const auto& in = *song.sections()[section];
    const auto where = " on " + trackName(song, track) + " in " + in.name();
    const auto* part = in.content(track);
    if (!part || part->take(take) == nullptr)
        return {false, "No take " + std::to_string(take) + where, false, true};
    const core::EditTarget into{track, core::TakeRef{in.id(), take}};
    if (copy.source == into)
        return {false, "That's the take they're copied from", false, true};
    if (const auto refusal = eventEditRefusal(track))
        return CommandResult::error(*refusal);
    auto merged = addedToTake(song, into, copy.events);
    if (const auto* why = std::get_if<std::string>(&merged))
        return CommandResult::error(*why);
    const auto what = eventCount(copy.events.size());
    const auto title = "Copy " + what + " to take " + std::to_string(take);
    if (!document_.edit(title, view().place(),
                        [&](core::Song& edited)
                        {
                            core::updateTargetEvents(edited, into, [&](core::EventList& list)
                                                     { list = std::get<core::EventList>(merged); });
                        }))
    {
        if (auto why = document_.takeRefusal())
            return CommandResult::error(std::move(*why));
        return {false, "Take " + std::to_string(take) + " has those already", false, true};
    }
    endVisual();
    refresh();
    const auto left = copy.rampsLeft > 0 ? "; " + rampsLeftAlone(copy.rampsLeft) : std::string{};
    return {true, "Copied " + what + " to take " + std::to_string(take) + where + left, false};
}

} // namespace modal::ui
