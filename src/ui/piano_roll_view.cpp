// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/controllers.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/bar_lines.hpp>
#include <modal/ui/cell_grid.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/lane_drawing.hpp>
#include <modal/ui/musical_time.hpp>
#include <modal/ui/piano_roll_view.hpp>
#include <modal/ui/ramp_fields.hpp>
#include <modal/ui/taken_notes.hpp>
#include <modal/ui/time_motions.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/view_state.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <limits>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

constexpr std::array kCommands{
    CommandInfo{.name = "octave-up", .description = "Up an octave, {count} times", .count = true},
    CommandInfo{
        .name = "octave-down", .description = "Down an octave, {count} times", .count = true},
    CommandInfo{.name = "note-lengthen",
                .description = "Lengthen the current note to the next grid step after its end, "
                               "{count} times",
                .count = true},
    CommandInfo{.name = "note-shorten",
                .description = "Shorten the current note to the grid step before its end, "
                               "{count} times",
                .count = true},
    CommandInfo{.name = "note-lengthen-fine",
                .description = "Lengthen the current note by a nudge (the nudge setting), "
                               "{count} times",
                .count = true},
    CommandInfo{.name = "note-shorten-fine",
                .description = "Shorten the current note by a nudge (the nudge setting), "
                               "{count} times",
                .count = true},
    CommandInfo{
        .name = "note-mute-toggle",
        .description = "Mute the current note, or the notes and chord objects selected, or "
                       "unmute them",
        .title = "Mute or unmute notes",
        .here = {"", "", "", "Mute the current event, or the events selected, or unmute them"}},
    CommandInfo{.name = "note-mute",
                .description = "Mute the current note, or the notes selected",
                .aliases = "mute",
                .range = true,
                .here = {"", "", "", "Mute the current event, or the events selected"}},
    CommandInfo{.name = "note-unmute",
                .description = "Unmute the current note, or the notes selected",
                .aliases = "unmute",
                .range = true,
                .here = {"", "", "", "Unmute the current event, or the events selected"}},
    CommandInfo{.name = "velocity-up",
                .description = "The current note's velocity up, {count} at a time",
                .count = true},
    CommandInfo{.name = "velocity-down",
                .description = "The current note's velocity down, {count} at a time",
                .count = true},
    CommandInfo{.name = "cursor-note-next",
                .description = "Next note's start, at any pitch",
                .count = true},
    CommandInfo{.name = "cursor-note-previous",
                .description = "Note's start before, at any pitch",
                .count = true},
    CommandInfo{.name = "cursor-bar-next-scroll",
                .description = "Same place, next bar, scrolling, {count} times",
                .count = true},
    CommandInfo{.name = "cursor-bar-previous-scroll",
                .description = "Same place, bar before, scrolling, {count} times",
                .count = true},
    CommandInfo{.name = "scroll-page-left",
                .description = "A page earlier, scrolling, {count} times",
                .count = true},
    CommandInfo{.name = "scroll-page-right",
                .description = "A page later, scrolling, {count} times",
                .count = true},
    CommandInfo{.name = "grid-coarser",
                .description = "Make the track's grid coarser, {count} times",
                .count = true},
    CommandInfo{.name = "grid-finer",
                .description = "Make the track's grid finer, {count} times",
                .count = true},
    CommandInfo{.name = "grid-triplets",
                .description = "Turn triplets in the track's grid on or off"},
    CommandInfo{.name = "default-note-set",
                .description = "Take this note's, or chord object's, length and velocity as the "
                               "track's default note"},
    CommandInfo{.name = "default-length-1", .description = "Default note length 1/1 note"},
    CommandInfo{.name = "default-length-2", .description = "Default note length 1/2 note"},
    CommandInfo{.name = "default-length-4", .description = "Default note length 1/4 note"},
    CommandInfo{.name = "default-length-8", .description = "Default note length 1/8 note"},
    CommandInfo{.name = "default-length-16", .description = "Default note length 1/16 note"},
    CommandInfo{.name = "default-length-32", .description = "Default note length 1/32 note"},
    CommandInfo{.name = "default-length-dotted",
                .description = "Dot the default note's length, or take its dot away"},
    CommandInfo{.name = "default-length-triplet",
                .description = "Make the default note's length a triplet, or straight again"},
    CommandInfo{.name = "default-length-grid",
                .description = "Make the default note's length follow the grid again"},
    CommandInfo{.name = "note-add-advance",
                .description = "Add {count} notes one after another, moving on past each",
                .count = true},
    CommandInfo{.name = "move-up",
                .description = "Move this note up a semitone, {count} times",
                .count = true},
    CommandInfo{.name = "move-down",
                .description = "Move this note down a semitone, {count} times",
                .count = true},
    CommandInfo{.name = "move-octave-up",
                .description = "Move this note up an octave, {count} times",
                .count = true},
    CommandInfo{.name = "move-octave-down",
                .description = "Move this note down an octave, {count} times",
                .count = true},
    CommandInfo{.name = "move-bar-next",
                .description = "Move this note a bar later, {count} times",
                .count = true},
    CommandInfo{.name = "move-bar-previous",
                .description = "Move this note a bar earlier, {count} times",
                .count = true},
    CommandInfo{.name = "move-right-fine",
                .description = "Nudge this note later, {count} times",
                .count = true},
    CommandInfo{.name = "move-left-fine",
                .description = "Nudge this note earlier, {count} times",
                .count = true},
    CommandInfo{.name = "cursor-chord-up",
                .description = "Up to the chord's next note, {count} times",
                .count = true},
    CommandInfo{.name = "cursor-chord-down",
                .description = "Down to the chord's next note, {count} times",
                .count = true},
    CommandInfo{.name = "ghost-next",
                .description = "Show the next track's notes as a ghost behind this one's, or none "
                               "on coming round to this track, {count} tracks on",
                .count = true},
    CommandInfo{.name = "ghost-previous",
                .description = "Show the notes of the track before as a ghost behind this one's, "
                               "or none on coming round to this track, {count} tracks back",
                .count = true},
    CommandInfo{.name = "lane-go", .description = "Into the lane, below the notes"},
    CommandInfo{.name = "lane-choose",
                .description = "Choose what the lane shows: velocity, a controller, pitch bend "
                               "or aftertouch"},
    CommandInfo{.name = "lane-height",
                .description = "Make the lane taller for precise work: its three rows, a "
                               "quarter of the view, half, and back"},
    CommandInfo{.name = "lane-values-toggle",
                .description = "Show a pedal's values in the lane, or its regions again"},
    CommandInfo{.name = "lane-ramp",
                .description = "Ramp the lane's controller across the selection or this bar, "
                               "then shape it in the inspector"},
    CommandInfo{.name = "lane-ramp-convert",
                .description = "Make the ramp here ordinary events, to edit one by one"},
    CommandInfo{.name = "lane-controller-next",
                .description = "Show the track's next controller in the lane",
                .count = true},
    CommandInfo{.name = "lane-controller-previous",
                .description = "Show the track's controller before in the lane",
                .count = true},
    CommandInfo{.name = "lane-event-add",
                .description = "Add an event at the cursor, at the value before it"},
    CommandInfo{.name = "lane-event-delete", .description = "Delete this event"},
    CommandInfo{.name = "lane-region-longer",
                .description = "Lift a pedal's region at the grid step after, {count} times",
                .count = true},
    CommandInfo{.name = "lane-region-shorter",
                .description = "Lift a pedal's region at the grid step before, {count} times",
                .count = true},
    CommandInfo{.name = "lane-region-longer-fine",
                .description = "Lift a pedal's region a nudge later, {count} times",
                .count = true},
    CommandInfo{.name = "lane-region-shorter-fine",
                .description = "Lift a pedal's region a nudge earlier, {count} times",
                .count = true},
    CommandInfo{.name = "lane-event-earlier",
                .description = "Move this event onto the grid step before, {count} times",
                .count = true},
    CommandInfo{.name = "lane-event-later",
                .description = "Move this event onto the next grid step, {count} times",
                .count = true},
    CommandInfo{.name = "lane-event-earlier-fine",
                .description = "Nudge this event earlier, {count} times",
                .count = true},
    CommandInfo{.name = "lane-event-later-fine",
                .description = "Nudge this event later, {count} times",
                .count = true},
    CommandInfo{.name = "cursor-nudge-left",
                .description = "A nudge earlier, off the grid, {count} times",
                .count = true},
    CommandInfo{.name = "cursor-nudge-right",
                .description = "A nudge later, off the grid, {count} times",
                .count = true},
    CommandInfo{.name = "lane",
                .description = "Show velocity, a controller (cc74), bend or pressure in the "
                               "lane, or say which it shows",
                .usage = "[velocity|ccN|bend|pressure]",
                .keys = false},
    CommandInfo{
        .name = "lane-value-up", .description = "Raise the velocity by {count}", .count = true},
    CommandInfo{
        .name = "lane-value-down", .description = "Lower the velocity by {count}", .count = true},
    CommandInfo{.name = "lane-value-set",
                .description = "Set the velocity to the number typed, or ask for it or a change",
                .count = true},
    CommandInfo{.name = "lane-box-up",
                .description = "Raise a Ctrl-v box's velocity edge by {count}",
                .count = true},
    CommandInfo{.name = "lane-box-down",
                .description = "Lower a Ctrl-v box's velocity edge by {count}",
                .count = true},
    CommandInfo{.name = "lane-box-up-coarse",
                .description = "Raise a Ctrl-v box's velocity edge by 10, {count} times",
                .count = true},
    CommandInfo{.name = "lane-box-down-coarse",
                .description = "Lower a Ctrl-v box's velocity edge by 10, {count} times",
                .count = true},
    CommandInfo{.name = "lane-event-next",
                .description = "Next note's velocity, a chord's low to high",
                .count = true},
    CommandInfo{
        .name = "lane-event-previous", .description = "Note's velocity before", .count = true},
    CommandInfo{.name = "grid",
                .description = "Set the track's grid, or show it with no length",
                .usage = "[LENGTH]",
                .keys = false,
                .choices = {Choices::Length}},
    CommandInfo{.name = "len",
                .description = "Set the length of the track's default note, or grid to follow "
                               "the grid; or show it with no length",
                .usage = "[LENGTH|grid]",
                .keys = false,
                .choices = {Choices::Length}},
};

// The grid's limits, without triplets: from a 1/64 note to a whole note.
constexpr core::NoteFraction kFinestGrid{1, 64};
constexpr std::uint8_t kQuantizeMark = 140; // how strongly a quantised note's mark shows
constexpr core::NoteFraction kCoarsestGrid{1, 1};

bool isTriplet(core::NoteFraction grid)
{
    return grid.denominator() % 3 == 0;
}

// The grid without its triplets: 1/8t is 1/8.
core::NoteFraction straight(core::NoteFraction grid)
{
    return isTriplet(grid) ? core::NoteFraction{grid.numerator() * 3, grid.denominator() * 2}
                           : grid;
}

// The default note, as the view's bar shows it: its length, or grid while it follows the
// grid, and its velocity.
std::string noteText(const core::Track& track)
{
    return (track.noteLength ? core::toString(*track.noteLength) : std::string{"grid"}) + " v" +
           std::to_string(track.noteVelocity);
}

constexpr std::uint8_t kBand = 80;              // the opacity of the crosshair's row and column
constexpr std::uint8_t kPaneFade = 95;          // over a pane without the focus
constexpr std::uint8_t kWaitingSelection = 110; // a selection waiting in one
constexpr std::uint8_t kPaneTime = 120;         // the focused pane's time in the others
constexpr std::uint8_t kBlackKeys = 64;         // and of the black keys' rows, just apart
constexpr std::uint8_t kFaint = 96;             // and of labels' lines, as in the arrangement
constexpr std::uint8_t kJoinLine = 200;       // a join between takes, in its incoming take's colour
constexpr std::uint8_t kDimmed = 150;         // and of the shade over a note's part outside a range
constexpr std::uint8_t kHeldLine = 110;       // and of the line a controller's values hold along
constexpr std::uint8_t kControllerBar = 160;  // and of a controller's events' bars
constexpr std::uint8_t kMutedNote = 140;      // and of a muted note or event, in grey
constexpr std::uint8_t kGhostFill = 45;       // and inside a ghost's outline, in grey
constexpr std::uint8_t kBandTint = 45;        // and of the band percussion ghosts show in
constexpr std::uint8_t kBandGroupLine = 130;  // and of the lines between its tracks
constexpr std::uint8_t kRampTint = 36;        // and of a ramp's span
constexpr std::uint8_t kCurrentRampTint = 64; // and of the one the cursor's in
constexpr std::uint8_t kRampCurve = 200;      // and of its curve
constexpr std::uint8_t kChordObjectTint = 16; // and inside a chord object's frame, in grey
constexpr std::uint8_t kScaleTint = 22;       // and of the scale's rows, with scalerows on
constexpr std::uint8_t kTonicTint = 56;       // and of its tonic's

bool isBlackKey(int pitch)
{
    const int key = pitch % 12;
    return key == 1 || key == 3 || key == 6 || key == 8 || key == 10;
}

// A note's opacity, from its velocity: faint for the softest, solid for the loudest; and its
// body's after its start, lighter.
std::uint8_t velocityAlpha(std::uint8_t velocity)
{
    return static_cast<std::uint8_t>(96 + velocity * 159 / 127);
}

std::uint8_t bodyAlpha(std::uint8_t velocity)
{
    return static_cast<std::uint8_t>(velocityAlpha(velocity) * 3 / 5);
}

std::u32string shortDrumName(std::u32string_view name, std::size_t room)
{
    std::u32string initials;
    bool wordStart = true;
    for (const auto c : name)
    {
        const bool separator = c == U' ' || c == U'\t' || c == U'-' || c == U'‐' || c == U'‑';
        if (wordStart && !separator)
            initials.push_back(c >= U'a' && c <= U'z' ? c - U'a' + U'A' : c);
        wordStart = separator;
    }
    if (initials.size() > 1 && initials.size() <= room)
        return initials;
    if (initials.size() == 1 && room > 1)
        return std::u32string{name.substr(0, room - 1)} + U'…';
    return {};
}

} // namespace

std::span<const CommandInfo> PianoRollView::commands()
{
    return kCommands;
}

PianoRollView::PianoRollView(core::Document& document, ViewHost& host)
    : document_(document)
    , host_(host)
{
}

std::vector<int> PianoRollView::topHeights(CellSize cell) const
{
    return {cell.height, inspectorHeight(cell) + 2 * cell.height};
}

void PianoRollView::resize(const WindowLayout& layout, int width, CellSize cell)
{
    layout_ = layout;
    width_ = width;
    cell_ = {std::max(cell.width, 1), std::max(cell.height, 1)};
    follow();
}

std::vector<std::pair<core::Tick, std::uint8_t>>
PianoRollView::matchPlaces(const core::EventQuery& query) const
{
    std::vector<std::pair<core::Tick, std::uint8_t>> places;
    const auto id = trackId();
    if (!id)
    {
        return places;
    }
    const auto& song = document_.song();
    for (const auto events = targetEvents(); const auto& event : events->all())
    {
        if (core::matches(query, event.data, song.ppqn()))
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            places.emplace_back(event.tick, note != nullptr ? note->pitch : pitch_);
        }
    }
    std::ranges::sort(places);
    places.erase(std::ranges::unique(places).begin(), places.end());
    return places;
}

std::optional<core::EventQuery> PianoRollView::queryHere() const
{
    // The cursor's pitch, the note's when it's on one.
    core::EventQuery query;
    query.pitch = pitch_;
    return query;
}

std::optional<OperatorTarget::Part> PianoRollView::matchesHere(const core::EventQuery& query) const
{
    // At the cursor's time: a matching note at its pitch, or any other matching event.
    const auto id = trackId();
    if (!id)
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    OperatorTarget::Part part{*editTarget(), {}};
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto* note = std::get_if<core::Note>(&events[i].data);
        if (events[i].tick == time_ && (note == nullptr || note->pitch == pitch_) &&
            core::matches(query, events[i].data, song.ppqn()))
        {
            part.events.push_back(i);
        }
    }
    return part.events.empty() ? std::nullopt : std::optional{std::move(part)};
}

std::string PianoRollView::matchStatus(const core::EventQuery& query) const
{
    return matchCount(matchPlaces(query), std::pair{time_, pitch_});
}

std::optional<core::TrackId> PianoRollView::trackId() const
{
    const auto tracks = document_.song().tracks();
    if (tracks.empty())
    {
        return std::nullopt;
    }
    return tracks[std::min(track_, tracks.size() - 1)]->id();
}

std::optional<core::EditTarget> PianoRollView::editTarget() const
{
    if (const auto take = editedTake())
        return take;
    const auto id = trackId();
    return id ? std::optional{core::EditTarget{*id}} : std::nullopt;
}

void PianoRollView::editTake(std::optional<core::EditTarget> take)
{
    take_ = std::move(take);
    takeEvents_.reset();
}

std::optional<core::EditTarget> PianoRollView::editedTake() const
{
    // On its track, and while it's there: undo can take it away.
    if (!take_ || trackId() != take_->track || !core::targetTake(document_.song(), *take_))
        return std::nullopt;
    return take_;
}

std::span<const core::ControllerRamp> PianoRollView::shownRamps() const
{
    // Ramps belong to the part, not to a take, so a take's events are shown without them.
    if (editedTake())
        return {};
    return document_.song().ramps(*trackId());
}

std::span<const core::ChordObject> PianoRollView::shownChordObjects() const
{
    if (editedTake())
        return {};
    return document_.song().chordObjects(*trackId());
}

std::vector<std::vector<int>> PianoRollView::shownChordVoicings() const
{
    return editedTake() ? std::vector<std::vector<int>>{}
                        : document_.song().chordVoicings(*trackId());
}

std::vector<core::ControllerRamp> PianoRollView::laneRamps() const
{
    if (tempoLane())
    {
        std::vector<core::ControllerRamp> ramps;
        for (const auto& ramp : document_.song().tempoRamps())
            ramps.push_back(ConductorLaneSource::laneRamp(ramp));
        return ramps;
    }
    const auto shown = shownRamps();
    return {shown.begin(), shown.end()};
}

std::optional<std::uint32_t> PianoRollView::cursorTake() const
{
    const auto take = editedTake();
    return take ? std::optional{take->take->take} : std::nullopt;
}

std::shared_ptr<const core::EventList> PianoRollView::targetEvents() const
{
    const auto& song = document_.song();
    const auto target = *editTarget();
    if (!target.take)
        return song.eventSnapshot(target.track);
    const auto section = *core::sectionWithId(song, target.take->section);
    const auto& source = song.sections()[section];
    const auto start = song.sectionStart(section);
    if (!takeEvents_ || takeEvents_->section.lock() != source || takeEvents_->start != start)
        takeEvents_ = TakeEvents{source, start, core::targetEvents(song, target)};
    return takeEvents_->events;
}

const core::MeterMap& PianoRollView::meter() const
{
    const auto id = trackId();
    return id ? document_.song().meter(*id) : document_.song().meter();
}

core::Tick PianoRollView::lastTick() const
{
    return std::max<core::Tick>(document_.song().end() - 1, 0);
}

core::NoteFraction PianoRollView::grid() const
{
    const auto tracks = document_.song().tracks();
    return tracks.empty() ? core::Track::kDefaultGrid
                          : tracks[std::min(track_, tracks.size() - 1)]->grid;
}

core::Tick PianoRollView::gridTicks() const
{
    return std::max<core::Tick>(grid().toTicks(document_.song().ppqn()), 1);
}

std::string PianoRollView::trackName() const
{
    const auto tracks = document_.song().tracks();
    if (tracks.empty())
    {
        return {};
    }
    const auto& track = *tracks[std::min(track_, tracks.size() - 1)];
    return track.name.empty() ? "track " + std::to_string(track_ + 1) : track.name;
}

void PianoRollView::changeTrack(std::string title, std::string_view mergeKey,
                                const std::function<void(core::Track&)>& change)
{
    const auto id = trackId();
    if (!id)
    {
        return;
    }
    document_.edit(
        std::move(title), place(), [&](core::Song& song) { song.updateTrack(*id, change); },
        mergeKey);
    refresh();
}

void PianoRollView::setDefaultLength(std::optional<core::NoteFraction> length)
{
    const auto tracks = document_.song().tracks();
    if (!trackId() || tracks.empty())
        return;
    const auto& track = *tracks[std::min(track_, tracks.size() - 1)];
    const auto text = length ? core::toString(*length) : std::string{"grid"};
    if (track.noteLength != length)
        changeTrack("Default length " + text + " in " + trackName(), {},
                    [&](core::Track& t) { t.noteLength = length; });
    host_.setMessage("Default note: " + text + ", velocity " + std::to_string(track.noteVelocity),
                     MessageKind::Information);
}

void PianoRollView::setGrid(core::NoteFraction grid)
{
    // Steps one after another undo together, on each track.
    const auto id = trackId();
    if (!id)
    {
        return;
    }
    changeTrack("Grid " + core::toString(grid) + " in " + trackName(),
                "grid " + std::to_string(id->value),
                [&](core::Track& track) { track.grid = grid; });
}

bool PianoRollView::editEvents(std::string title,
                               const std::function<void(core::EventList&)>& change,
                               std::string_view mergeKey,
                               const std::function<void(core::Song&)>& also)
{
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    if (const auto refusal = host_.eventEditRefusal(*id))
    {
        host_.refuse(*refusal);
        return false;
    }
    const auto target = *editTarget();
    auto changed = *targetEvents();
    change(changed);
    if (const auto why = targetEditRefusal(document_.song(), target, changed))
    {
        host_.refuse(*why, MessageKind::Warning);
        return false;
    }
    const bool edited = document_.edit(
        std::move(title), place(),
        [&](core::Song& song)
        {
            core::updateTargetEvents(song, target,
                                     [&](core::EventList& events) { events = changed; });
            if (also)
                also(song);
        },
        mergeKey);
    refresh();
    return edited;
}

bool PianoRollView::selecting() const
{
    const auto selection = visual();
    return selection && selection->where == Where::PianoRoll;
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::selected() const
{
    const auto selection = visual();
    if (!selection || selection->where != Where::PianoRoll || !trackId())
    {
        return std::nullopt;
    }
    std::pair<core::Tick, core::Tick> span;
    if (selection->span)
    {
        span = *selection->span;
    }
    else if (selection->kind == SelectionKind::Rows)
    {
        span = {page().start, page().end};
    }
    else
    {
        const auto from = std::min(selection->anchor.tick, time_);
        const auto last = std::max(selection->anchor.tick, time_);
        span = {from, std::max(gridAfter(last), last + 1)};
    }
    if (const auto& moved = selection->movedNotes;
        moved && moved->track == *trackId() && !moved->positions.empty())
    {
        // Snapping off-grid notes needn't translate them all by the same amount. Keep the
        // visible/editable span around every retained start, without collecting its neighbours.
        span.first = std::min(span.first, moved->positions.front().first);
        const auto last = moved->positions.back().first;
        if (last >= span.second)
            span.second = gridAfter(last);
    }
    return span;
}

std::optional<std::pair<std::uint8_t, std::uint8_t>> PianoRollView::selectedPitches() const
{
    const auto selection = visual();
    if (!selection || selection->where != Where::PianoRoll ||
        selection->kind == SelectionKind::Range)
    {
        return std::nullopt;
    }
    // From the pitch where it started to the cursor's, both in.
    const auto anchor = selection->anchor.pitch.value_or(pitch_);
    return std::pair{std::min(anchor, pitch_), std::max(anchor, pitch_)};
}

bool PianoRollView::takes(core::Tick tick, std::uint8_t pitch) const
{
    const auto span = selected();
    const auto pitches = selectedPitches();
    const auto selection = visual();
    if (selection && selection->movedNotes)
    {
        const auto id = trackId();
        return id && selection->movedNotes->contains(*id, tick, pitch);
    }
    const auto starts = selection && selection->starts ? selection->starts : span;
    const auto displayed = foldedSelectionPitches();
    return starts && tick >= starts->first && tick < starts->second &&
           (!pitches || (pitch >= pitches->first && pitch <= pitches->second)) &&
           (!displayed || (*displayed)[pitch]);
}

std::optional<CutRange> PianoRollView::cutRange(std::string_view motion, int count)
{
    // The selection's time and its pitches, or the time a range or object takes.
    const auto id = trackId();
    if (!id)
    {
        return std::nullopt;
    }
    std::optional<std::pair<core::Tick, core::Tick>> span;
    if (motion == "visual")
    {
        span = selected();
    }
    else if (motion == "operator-line" || motion.starts_with("object-"))
    {
        span = objectSpan(motion, count);
    }
    else
    {
        span = timeSpan(motion, count);
    }
    if (!span)
    {
        return std::nullopt;
    }
    return CutRange{.targets = {*editTarget()},
                    .from = span->first,
                    .to = span->second,
                    .pitches = motion == "visual" ? selectedPitches() : std::nullopt,
                    .displayed = motion == "visual" ? foldedSelectionPitches() : std::nullopt};
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::timeOf(std::string_view motion,
                                                                       int count)
{
    const auto range = cutRange(motion, count);
    return range ? std::optional{std::pair{range->from, range->to}} : std::nullopt;
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::rowsSpan() const
{
    // The whole track, as v takes every pitch, rather than the page's, which would make what V
    // takes depend on what's shown (decided November 2026); , s v selects what's shown.
    return std::pair{core::Tick{0}, document_.song().end()};
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::selectionSpan() const
{
    return laneSelecting() ? laneSpan() : selected();
}

std::optional<std::string> PianoRollView::selectionStatus() const
{
    if (const auto lane = laneSpan())
    {
        // The lane's: how many notes or events it takes, and in a box, between which values.
        const auto& m = meter();
        const auto taken = laneTaken().size();
        std::string values;
        if (const auto box = laneValues())
        {
            const auto name = laneValueName();
            const auto source = laneSource();
            values = ", " +
                     (name == "velocity" ? std::string{"velocities"}
                      : name == "value"  ? std::string{"values"}
                                         : name) +
                     " " + source->text(box->first) +
                     (box->second == box->first ? "" : "–" + source->text(box->second));
        }
        return laneTaking(taken) + values + ", " + positionText(m, lane->first) + " to " +
               positionText(m, lane->second) + laneIn();
    }
    const auto span = selected();
    if (!span)
    {
        return std::nullopt;
    }
    const auto& m = meter();
    std::string rows;
    if (const auto pitches = selectedPitches())
    {
        rows = pitchNameAt(pitches->first, span->first) +
               (pitches->second == pitches->first
                    ? ""
                    : " to " + pitchNameAt(pitches->second, span->first)) +
               ", ";
    }
    return rows + positionText(m, span->first) + " to " + positionText(m, span->second) + " in " +
           trackName();
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::objectSpan(std::string_view object,
                                                                           int count)
{
    // The time an object takes: a note's or a chord's from its start to its last end, or the
    // span of bars, sections or the track.
    const auto id = trackId();
    if (!id)
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    std::vector<std::size_t> taken;
    if (object == "object-note")
    {
        if (const auto index = noteHere("select"))
        {
            taken.push_back(*index);
        }
    }
    else if (object == "object-chord")
    {
        taken = chordHere(count);
    }
    else if (object == "object-track" || object == "object-song")
    {
        return std::pair{core::Tick{0}, song.end()};
    }
    else if (object == "object-visible")
    {
        return std::pair{viewStart_, std::min(viewEnd(viewStart_), song.end())};
    }
    else if (object == "object-beat")
    {
        const auto [from, to] = beatSpan(meter(), time_);
        return std::pair{from, std::min(to, song.end())};
    }
    else if (isSectionObject(object))
    {
        const auto range = sectionsFrom(song, time_, count);
        return std::pair{range.from, range.to};
    }
    else
    {
        const auto& m = meter();
        const auto bar = m.toBarBeatTick(time_).bar;
        return std::pair{m.barStart(bar),
                         std::min(m.barStart(bar + std::max(count, 1)), song.end())};
    }
    if (taken.empty())
    {
        return std::nullopt;
    }
    core::Tick end = 0;
    for (const auto i : taken)
    {
        end = std::max(end, events[i].tick + std::get<core::Note>(events[i].data).duration);
    }
    return std::pair{events[taken.front()].tick, end};
}

void PianoRollView::selectObject(std::string_view object, int count, Selection& selection)
{
    // in and ic select what an operator takes with them, their notes and only those: a box of
    // their pitches over their starts (decided November 2026, so vind is dind); the other
    // objects their time, on every pitch, as their operators take it. On a chord object, ic and
    // ac select the box of its notes over its time, which an operator then takes it by.
    if (object == "object-chord" || object == "object-chord-object")
    {
        if (const auto index = inLane_ ? std::nullopt : currentChordObject())
        {
            const auto objects = shownChordObjects();
            const auto& chord = objects[*index];
            const auto pitches = shownChordVoicings()[*index];
            if (!pitches.empty())
            {
                const auto low = static_cast<std::uint8_t>(pitches.front());
                const auto high = static_cast<std::uint8_t>(pitches.back());
                selection.kind = SelectionKind::Box;
                selection.anchor = SongCursor{trackId(), chord.start, low};
                selection.span = std::pair{chord.start, chord.end()};
                selection.starts = std::pair{chord.start, chord.start + 1};
                setCursor(SongCursor{trackId(), chord.start, high});
            }
            return;
        }
        if (object == "object-chord-object")
        {
            host_.refuse("No chord object here", MessageKind::Warning);
            return;
        }
    }
    if (object != "object-note" && object != "object-chord")
    {
        const auto span = objectSpan(object, count);
        View::selectObject(object, count, selection);
        if (inLane_ && span)
        {
            // In the lane, from the first note in its time to the last, so it stays inside
            // it, rather than the cursor at its last tick going on to the next note (decided
            // 14 November 2026, after use, where vib ran into the next bar); a box takes
            // every velocity they have.
            std::vector<LaneEntry> inside;
            for (const auto& entry : laneEntries())
            {
                if (entry.tick >= span->first && entry.tick < span->second)
                {
                    inside.push_back(entry);
                }
            }
            if (!inside.empty())
            {
                const bool notes = velocityLane();
                selection.anchor = SongCursor{trackId(), inside.front().tick,
                                              notes ? inside.front().pitch : pitch_};
                setCursor(SongCursor{trackId(), inside.back().tick,
                                     notes ? inside.back().pitch : pitch_});
                if (selection.kind == SelectionKind::Box)
                {
                    const auto source = laneSource();
                    auto low = source->highest();
                    auto high = source->lowest();
                    for (const auto& entry : inside)
                    {
                        const auto value = source->point(entry.index)->value;
                        low = std::min(low, value);
                        high = std::max(high, value);
                    }
                    selection.values = std::pair{low, high};
                }
            }
        }
        return;
    }
    if (inLane_)
    {
        host_.refuse("In the lane a selection takes time: in and ic are for the notes",
                     MessageKind::Information);
        return;
    }
    const auto id = trackId();
    if (!id)
    {
        return;
    }
    std::vector<std::size_t> taken;
    if (object == "object-note")
    {
        if (const auto index = noteHere("select"))
        {
            taken.push_back(*index);
        }
    }
    else
    {
        taken = chordHere(count);
    }
    if (taken.empty())
    {
        return;
    }
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    auto low = std::uint8_t{127};
    auto high = std::uint8_t{0};
    auto first = events[taken.front()].tick;
    auto last = first;
    core::Tick end = 0;
    for (const auto i : taken)
    {
        const auto& note = std::get<core::Note>(events[i].data);
        low = std::min(low, note.pitch);
        high = std::max(high, note.pitch);
        first = std::min(first, events[i].tick);
        last = std::max(last, events[i].tick);
        end = std::max(end, events[i].tick + std::max<core::Tick>(note.duration, 1));
    }
    selection.kind = SelectionKind::Box;
    selection.anchor = SongCursor{*id, first, low};
    selection.span = std::pair{first, end};
    selection.starts = std::pair{first, last + 1};
    setCursor(SongCursor{*id, first, high});
}

std::vector<std::size_t> PianoRollView::chordOfCurrent() const
{
    const auto index = currentNote();
    if (!index)
    {
        return {};
    }
    const auto& song = document_.song();
    return chordNotes(song, *targetEvents(), *index, 1, host_.chordWindow());
}

void PianoRollView::addChord(Region& inspector) const
{
    // On a note of a chord, its name, how many notes, and their velocities' range, so their
    // balance shows while each is changed (decided 15 November 2026): after the fields, its
    // headings dim and values in the text colour, as the note's are; left out where there's no
    // room.
    const auto chord = chordOfCurrent();
    if (chord.size() < 2)
    {
        return;
    }
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    std::vector<std::uint8_t> pitches;
    int low = 127;
    int high = 1;
    for (const auto i : chord)
    {
        const auto& note = std::get<core::Note>(events[i].data);
        pitches.push_back(note.pitch);
        low = std::min<int>(low, note.velocity);
        high = std::max<int>(high, note.velocity);
    }
    std::vector<std::pair<std::u32string, std::u32string>> rows;
    // Drums struck together make no chord to name (decided 20 December 2026).
    if (!document_.song().track(*trackId())->percussion)
    {
        const auto name =
            core::chordName(pitches, keyAt(events[chord.front()].tick), host_.ownChords());
        rows.emplace_back(U"Name:", decodeUtf8(name.value_or("-")));
    }
    rows.emplace_back(U"Notes:", decodeUtf8(std::to_string(chord.size())));
    rows.emplace_back(U"Vel:",
                      decodeUtf8(low == high ? std::to_string(low)
                                             : std::to_string(low) + "–" + std::to_string(high)));
    // Read-only, so dim, as every value that can't be edited is (decided 17 November 2026).
    const Style label{Role::Dim, Role::Panel, kPlain};
    const Style value{Role::Dim, Role::Panel, kPlain};
    constexpr int kLabels = 6;
    constexpr int kWide = kLabels + 1 + 9; // as wide as a long name, Bbmmaj7, or 127–127
    const int margin = BarSpacing::forCell(cell_).margin;
    int used = 0;
    for (const auto& run : inspector.text)
    {
        // Not the Keep and Cancel buttons, on their own row at the right.
        if (run.y < panelButtonsY(inspector.bounds, cell_))
        {
            used = std::max(used, run.x + static_cast<int>(run.text.size()) * cell_.width);
        }
    }
    const int x = used + 3 * cell_.width;
    if (x + kWide * cell_.width >
            inspector.bounds.width - margin - (kPanelButtonColumns + 2) * cell_.width ||
        cell_.height * 4 > inspector.bounds.height)
    {
        return;
    }
    const int top = cell_.height / 4;
    inspector.text.push_back({x, top, U"Chord", label});
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const int y = top + static_cast<int>(i + 1) * cell_.height;
        inspector.text.push_back({x, y, rows[i].first, label});
        inspector.text.push_back({x + (kLabels + 1) * cell_.width, y, rows[i].second, value});
    }
}

std::vector<std::size_t> PianoRollView::chordHere(int count) const
{
    const auto index = currentNote();
    if (!index)
    {
        host_.refuse("No chord here", MessageKind::Warning);
        return {};
    }
    const auto& song = document_.song();
    return chordNotes(song, *targetEvents(), *index, count, host_.chordWindow());
}

std::optional<std::size_t> PianoRollView::noteHere(std::string_view what) const
{
    const auto index = currentNote();
    if (!index)
    {
        host_.refuse("No note here to " + std::string{what}, MessageKind::Warning);
    }
    return index;
}

bool PianoRollView::addNote(int count, bool advance)
{
    // The track's default note at the cursor, unless there's a note there or it would run into
    // one. o takes no count; O adds one after another, each where the last ends, or with
    // gridadvance at the next grid step, as far as the song's end or a note in the way.
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    if (currentNote())
    {
        host_.refuse("There's a note here already", MessageKind::Warning);
        return true;
    }
    const auto& song = document_.song();
    const auto& track = *song.tracks()[track_];
    const auto length = std::max<core::Tick>(track.defaultLength().toTicks(song.ppqn()), 1);
    const int n = advance ? std::max(count, 1) : 1;
    auto events = *targetEvents();
    auto tick = time_;
    const core::Event first{tick, core::Note{pitch_, track.noteVelocity, length}};
    int added = 0;
    for (; added < n && tick <= lastTick(); ++added)
    {
        const core::Event note{tick, core::Note{pitch_, track.noteVelocity, length}};
        if (auto why = overlap(events, std::nullopt, note, meter(), keyAt(note.tick)))
        {
            host_.refuse(std::move(*why), MessageKind::Warning);
            break;
        }
        events.insert(note);
        tick = host_.gridAdvance() ? gridAfter(tick) : tick + length;
    }
    if (added == 0)
    {
        return true;
    }
    editEvents(
        "Add " + (added == 1 ? pitchNameAt(pitch_, first.tick) : std::to_string(added) + " notes") +
            " in " + trackName(),
        [&](core::EventList& list) { list = events; });
    if (advance)
    {
        moveTo(tick);
    }
    host_.auditionNote(*id, first); // the first added, if O adds several
    return true;
}

bool PianoRollView::operateOn(std::string_view op, const std::vector<std::size_t>& notes,
                              core::Tick from, core::Tick span,
                              const std::vector<std::size_t>& chords)
{
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    auto& reg = host_.eventRegister();
    reg = EventRegister{};
    host_.took(op == "operator-yank" ? Taken::Yank : Taken::Delete);
    auto& taken = reg.tracks.emplace_back();
    for (const auto i : notes)
    {
        auto event = events[i];
        event.tick -= from;
        taken.push_back(std::move(event));
    }
    // The chord objects starting in the range go with its notes, as ramps do with a bar's.
    const auto objects = shownChordObjects();
    if (!chords.empty())
    {
        auto& takenChords = reg.chords.emplace_back();
        for (const auto c : chords)
        {
            auto object = objects[c];
            object.start -= from;
            takenChords.push_back(object);
        }
    }
    reg.span = span;
    reg.pitch = cursor().pitch;
    const auto what = notesAndChords(notes, chords);
    if (op == "operator-yank")
    {
        host_.setMessage(what + " yanked", MessageKind::Information);
        return true;
    }
    if (notes.empty() && chords.empty())
    {
        host_.refuse("No notes there to delete", MessageKind::Information);
        return true;
    }
    const auto id = *trackId();
    editEvents(
        "Delete " + what + " in " + trackName(),
        [&](core::EventList& list)
        {
            for (auto it = notes.rbegin(); it != notes.rend(); ++it)
            {
                list.erase(*it);
            }
        },
        {},
        [&](core::Song& song)
        {
            for (auto it = chords.rbegin(); it != chords.rend(); ++it)
                song.removeChordObject(id, *it);
        });
    return true;
}

std::vector<std::size_t> PianoRollView::chordObjectsIn(core::Tick from, core::Tick to,
                                                       bool selection) const
{
    std::vector<std::size_t> found;
    const auto objects = shownChordObjects();
    const auto voicings = shownChordVoicings();
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].start < from || objects[i].start >= to)
            continue;
        if (selection && (voicings[i].empty() ||
                          !takes(objects[i].start, static_cast<std::uint8_t>(voicings[i].front()))))
            continue;
        found.push_back(i);
    }
    return found;
}

bool PianoRollView::put(bool insert, bool ending, bool atPitch)
{
    if (inLane_ && tempoLane())
    {
        host_.refuse("p puts a track's events: in the tempo lane, o adds a tempo change",
                     MessageKind::Information);
        return true;
    }
    // At the cursor's pitch too (Alt-p, Alt-P): its notes moved by as many semitones as take
    // the pitch the cursor was on when they were taken, or their lowest, to the cursor's,
    // refused where one would go out of range.
    auto moved = host_.eventRegister();
    const auto here = cursor().pitch;
    if (atPitch && here && !moved.empty() && moved.sections.empty())
    {
        auto from = moved.pitch;
        for (const auto& events : moved.tracks)
        {
            for (const auto& event : events)
            {
                if (const auto* note = std::get_if<core::Note>(&event.data); note && !moved.pitch)
                {
                    from = std::min(from.value_or(note->pitch), note->pitch);
                }
            }
        }
        const int by = from ? int{*here} - int{*from} : 0;
        for (auto& events : moved.tracks)
        {
            for (auto& event : events)
            {
                if (auto* note = std::get_if<core::Note>(&event.data))
                {
                    const int pitch = note->pitch + by;
                    if (pitch < 0 || pitch > 127)
                    {
                        host_.refuse(pitchNameAt(note->pitch, time_) + " would go out of range, " +
                                         (by > 0 ? "above G9" : "below C-1"),
                                     MessageKind::Warning);
                        return true;
                    }
                    note->pitch = static_cast<std::uint8_t>(pitch);
                }
            }
        }
        // Chord objects transposed as far, their registers with them.
        for (auto& chords : moved.chords)
        {
            for (auto& chord : chords)
            {
                const int to = chord.registerPitch + by;
                if (to < 0 || to > 127)
                {
                    host_.refuse(
                        "The " +
                            core::chordText(chord.chord, chordKeyAt(time_), host_.ownChords()) +
                            " would go out of range, " + (by > 0 ? "above G9" : "below C-1"),
                        MessageKind::Warning);
                    return true;
                }
                chord.chord = core::transposedChord(chord.chord, by);
                chord.registerPitch = to;
            }
        }
    }
    // Ramps put in a ramp's lane become its controller's, keeping their values; between a
    // 0 to 127 controller and pitch bend that's refused, as either mapping would be a guess
    // (decided 17 November 2026).
    if (inLane_ && !velocityLane() && !isSwitchLane() && core::rampable(lane()))
    {
        const auto shown = lane();
        for (auto& ramps : moved.ramps)
        {
            for (auto& ramp : ramps)
            {
                const bool bend = shown.kind == core::Lane::Kind::PitchBend;
                if (bend != (ramp.lane.kind == core::Lane::Kind::PitchBend))
                {
                    host_.refuse("A " + core::toString(ramp.lane) + " ramp can't go into the " +
                                     laneLabel() +
                                     " lane: pitch bend's values and a controller's differ",
                                 MessageKind::Warning);
                    return true;
                }
                ramp.lane = shown;
            }
        }
    }
    const auto& reg = moved;
    const auto as = putAs(reg, editTarget(),
                          insert   ? PutKind::Insert
                          : ending ? PutKind::Ending
                                   : PutKind::Merge);
    if (const auto* refused = std::get_if<PutRefusal>(&as))
    {
        host_.refuse(refused->why,
                     refused->warning ? MessageKind::Warning : MessageKind::Information);
        return true;
    }
    if (std::get<PutAs>(as) == PutAs::NewTracks)
    {
        // Workspace puts whole tracks as new tracks before the view is asked.
        host_.refuse("Put whole tracks in the tracks view");
        return true;
    }
    // At the cursor's time, or taken as bars at the start of the cursor's bar, at the notes'
    // own pitches, onto this track and those after it for a register of several; over what's
    // there, refused where a note would run into one of its pitch, or with P inserted, moving
    // what's after it in the section later, asking first if the section must grow.
    const auto& song = document_.song();
    const auto tracks = song.tracks();
    const auto& m = meter();
    const auto bar = reg.bars ? m.barStart(m.toBarBeatTick(time_).bar) : time_;
    const auto starts = ending ? startToEnd(reg, bar) : std::optional{bar};
    if (!starts)
    {
        host_.refuse("Ending at " + putPlace(m, bar, reg.bars) + ", it would start before the song",
                     MessageKind::Warning);
        return true;
    }
    const auto at = *starts;
    // Into a take being edited: one track's events, over what's there and within its span, as
    // inserting would move the song's time (agreed 29 November 2026).
    if (const auto take = editedTake())
    {
        std::vector<core::Event> added;
        for (auto event : reg.tracks.front())
        {
            event.tick += at;
            added.push_back(event);
        }
        const auto what = eventCount(added.size());
        auto merged = addedToTake(song, *take, std::move(added));
        if (const auto* why = std::get_if<std::string>(&merged))
        {
            host_.refuse(*why, MessageKind::Warning);
            return true;
        }
        const auto into = "take " + std::to_string(take->take->take);
        // Said before the edit, which replaces the song the meter belongs to.
        const auto said = "Put " + what + " in " + into + " at " + putPlace(m, at, reg.bars) +
                          ", over what's there";
        if (editEvents("Put " + what + " in " + into, [&](core::EventList& events)
                       { events = std::move(std::get<core::EventList>(merged)); }))
            host_.setMessage(said, MessageKind::Information);
        return true;
    }
    std::size_t total = 0;
    for (std::size_t i = 0; i < reg.tracks.size() && track_ + i < tracks.size(); ++i)
    {
        const auto id = tracks[track_ + i]->id();
        for (auto event : reg.tracks[i])
        {
            event.tick += at;
            const auto why = overlap(song.events(id), std::nullopt, event, song.meter(id),
                                     core::spellingKey(song, id, event.tick));
            if (why && !insert)
            {
                host_.refuse(*why, MessageKind::Warning);
                return true;
            }
            ++total;
        }
    }
    if (const auto why = contentPutRefusal(song, reg, track_, at, insert,
                                           insert ? barsToInsert(song, reg, track_, at) : 0))
    {
        host_.refuse(*why, MessageKind::Warning);
        return true;
    }
    const auto what = putWhat(total, rampCount(reg), chordCount(reg));
    const auto where =
        registerWidth(reg) > 1 ? trackName() + " and the tracks after it" : trackName();
    const auto said = "Put " + what + " in " + where +
                      (ending ? ", ending at " + putPlace(m, bar, reg.bars)
                              : " at " + putPlace(m, at, reg.bars)) +
                      (atPitch && here ? ", from " + pitchNameAt(*here, at) : std::string{}) +
                      keptBarsText(song, reg, track_, at);
    if (!insert)
    {
        document_.edit("Put " + what + " in " + where, place(),
                       [&](core::Song& s) { putRegister(s, reg, track_, at); });
        refresh();
        host_.setMessage(said + ", over what's there", MessageKind::Information);
        return true;
    }
    const auto bars = barsToInsert(song, reg, track_, at);
    const auto section = song.sectionAt(at);
    const auto title = "Insert " + what + " in " + where;
    const auto moving =
        said + ", moving the rest of " + song.sections()[section]->name() + " later";
    const auto insertIt = [this, reg, bars, section, title, moving, at, track = track_]
    {
        document_.edit(title, place(),
                       [&](core::Song& s)
                       {
                           if (bars > 0)
                           {
                               s.resizeSection(section, bars);
                           }
                           rippleInsert(s, reg, track, at);
                       });
        refresh();
        host_.setMessage(moving, MessageKind::Information);
    };
    if (bars == 0)
    {
        insertIt();
        return true;
    }
    host_.ask("Lengthen " + song.sections()[section]->name() + " by " +
                  (bars == 1 ? std::string{"a bar"} : std::to_string(bars) + " bars") +
                  " to make room?",
              insertIt);
    return true;
}

std::optional<bool> PianoRollView::runTyping(std::string_view command)
{
    if (joinInspector_)
        return runInJoin(command);
    if (laneChooser_)
    {
        if (command == "command-line-cancel")
        {
            laneChooser_.reset();
            host_.stopTyping();
            return true;
        }
        if (command == "command-line-run")
        {
            const auto chosen = laneChooser_->chosen();
            if (!chosen)
            {
                host_.refuse(laneChooser_->nothing(), MessageKind::Warning);
                return true;
            }
            const auto shown = laneChoices_[*chosen];
            laneChooser_.reset();
            host_.stopTyping();
            showLane(shown);
            return true;
        }
        laneChooser_->run(command);
        return true;
    }
    if (chordDraft_)
    {
        // A chord object's settings, as a ramp's draft is.
        return editor_.run(command, host_,
                           {.inspection = [this] { return inspection(); },
                            .set = [this](const std::string& heading, const std::string& text)
                            { return setChordField(heading, text); },
                            .step = [this](const std::string& heading, int steps)
                            { return stepChordField(heading, steps); },
                            .finished = [this](bool kept) { chordFinished(kept); }});
    }
    if (rampDraft_)
    {
        // A ramp's draft, in the inspector panel as any is edited.
        return editor_.run(command, host_,
                           {.inspection = [this] { return inspection(); },
                            .set = [this](const std::string& heading, const std::string& text)
                            { return setRampField(heading, text); },
                            .step = [this](const std::string& heading, int steps)
                            { return stepRampField(heading, steps); },
                            .finished = [this](bool kept) { rampFinished(kept); }});
    }
    // The current note's fields in the inspector, with e.
    const auto& m = meter();
    const auto noteNow = [this]() -> std::optional<core::Event>
    {
        const auto index = currentNote();
        return index ? std::optional{(*targetEvents())[*index]} : std::nullopt;
    };
    const auto set = [&](const std::string& heading,
                         const EditResult& result) -> std::optional<std::string>
    {
        if (const auto* why = std::get_if<std::string>(&result))
        {
            return *why;
        }
        return setNote(heading, std::get<core::Event>(result));
    };
    InspectorEditor::Hooks hooks{
        .inspection = [this] { return inspection(); },
        .set = [&](const std::string& heading,
                   const std::string& text) -> std::optional<std::string>
        {
            const auto note = noteNow();
            if (!note)
            {
                return "No note here to edit";
            }
            return set(heading,
                       isMusicalTimingField(heading)
                           ? setMusicalTiming(*note, heading, text, m, host_.timingUnit(grid()))
                           : setInspectorField(*note, heading, text, m));
        },
        .step = [&](const std::string& heading, int steps) -> std::optional<std::string>
        {
            const auto note = noteNow();
            if (!note)
            {
                return std::nullopt;
            }
            const auto result =
                isMusicalTimingField(heading)
                    ? stepMusicalTiming(*note, heading, steps, m, host_.timingUnit(grid()))
                    : stepInspectorField(*note, heading, steps, m);
            return std::holds_alternative<std::string>(result) ? std::nullopt
                                                               : set(heading, result);
        },
        .finished = [this](bool) { refresh(); }};
    return editor_.run(command, host_, hooks);
}

std::optional<std::string> PianoRollView::setNote(const std::string& heading,
                                                  const core::Event& changed)
{
    // The current note made what an inspector field says, unless it would run into another of
    // its pitch or past the song's end; the cursor stays on it.
    const auto index = currentNote();
    const auto old = (*targetEvents())[*index];
    if (changed == old)
    {
        return std::nullopt;
    }
    if (changed.tick > lastTick())
    {
        return "That's past the song's end";
    }
    if (auto why = overlap(*targetEvents(), *index, changed, meter(), keyAt(changed.tick)))
    {
        return why;
    }
    auto field = heading.starts_with("Ends") ? "end" + heading.substr(4) : heading;
    field[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(field[0])));
    editEvents("Set " + field + " of " +
                   pitchNameAt(std::get<core::Note>(old.data).pitch, old.tick) + " in " +
                   trackName(),
               [&](core::EventList& events)
               {
                   events.erase(*index);
                   events.insert(changed);
               });
    moveTo(time_ + changed.tick - old.tick);
    moveToPitch(std::get<core::Note>(changed.data).pitch);
    return std::nullopt;
}

std::vector<std::size_t> PianoRollView::selectedNotes() const
{
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    const auto selection = visual();
    std::vector<std::size_t> which;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto* note = std::get_if<core::Note>(&events[i].data);
        if (note != nullptr && takes(events[i].tick, note->pitch) &&
            (!selection || !selection->filter || selection->movedNotes ||
             core::matches(*selection->filter, events[i].data, song.ppqn())))
        {
            which.push_back(i);
        }
    }
    return which;
}

bool PianoRollView::muteNotes(std::string_view command)
{
    // M on what the cursor is on (decided 7 December 2026): here a note, or the notes selected;
    // off one it's refused rather than muting the track, which has keys of its own here.
    const bool toggle = command == "note-mute-toggle";
    const auto eventRead = targetEvents();
    if (!eventRead)
    {
        return false;
    }
    const auto& events = *eventRead;
    if (inLane_ && tempoLane())
    {
        return muteTempo(command);
    }
    if (inLane_)
    {
        return muteLaneEvents(command);
    }
    std::vector<std::size_t> which;
    if (selecting())
    {
        which = selectedNotes();
        // Its chord objects with them, as the operators take them (decided 15 December 2026);
        // a selection of a search's matches takes only those.
        const auto span = selected();
        if (span && !visual()->filter)
        {
            const auto chords = chordObjectsIn(span->first, span->second, true);
            if (!chords.empty())
                return muteWithChords(command, which, chords);
        }
    }
    else if (const auto index = currentNote())
    {
        which.push_back(*index);
    }
    else
    {
        const bool unmuting = command == "note-unmute";
        host_.refuse(std::string{"No note here to "} + (unmuting ? "unmute" : "mute") + ": " +
                         host_.keysOf("track-mute-toggle") + " mutes the track",
                     MessageKind::Warning);
        return true;
    }
    const bool mute =
        toggle ? !std::ranges::all_of(which, [&](std::size_t i) { return events[i].muted; })
               : command == "note-mute";
    return changeNote(mute ? "Mute" : "Unmute",
                      [mute](core::Event& event)
                      {
                          event.muted = mute;
                          return true;
                      });
}

bool PianoRollView::muteWithChords(std::string_view command, const std::vector<std::size_t>& notes,
                                   const std::vector<std::size_t>& chords)
{
    const auto id = *trackId();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    const auto objects = shownChordObjects();
    const auto all = [&](bool muted)
    {
        return std::ranges::all_of(notes,
                                   [&](std::size_t i) { return events[i].muted == muted; }) &&
               std::ranges::all_of(chords,
                                   [&](std::size_t c) { return objects[c].muted == muted; });
    };
    const bool mute = command == "note-mute-toggle" ? !all(true) : command == "note-mute";
    if (all(mute))
    {
        return true; // as they are already
    }
    editEvents((mute ? "Mute " : "Unmute ") + notesAndChords(notes, chords) + " in " + trackName(),
               [&](core::EventList& list)
               {
                   for (const auto i : notes)
                       list.setMuted(i, mute);
               },
               {},
               [&](core::Song& song)
               {
                   for (const auto c : chords)
                   {
                       auto object = song.chordObjects(id)[c];
                       object.muted = mute;
                       song.replaceChordObject(id, c, object);
                   }
               });
    return true;
}

std::string PianoRollView::notesAndChords(const std::vector<std::size_t>& notes,
                                          const std::vector<std::size_t>& chords) const
{
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    const auto objects = shownChordObjects();
    const auto noteText = notes.size() == 1
                              ? pitchNameAt(std::get<core::Note>(events[notes.front()].data).pitch,
                                            events[notes.front()].tick)
                              : std::to_string(notes.size()) + " notes";
    const auto chordText =
        chords.size() == 1
            ? "the " + core::chordText(objects[chords.front()].chord,
                                       chordKeyAt(objects[chords.front()].start), host_.ownChords())
            : std::to_string(chords.size()) + " chord objects";
    return chords.empty() ? noteText : notes.empty() ? chordText : noteText + " and " + chordText;
}

bool PianoRollView::muteLaneEvents(std::string_view command)
{
    // In the lane, its event under the cursor or those its selection takes: a pedal by its
    // whole region, press and lift together, as muting one would leave it held or lift
    // nothing; and a ramp as a whole, its points being made from it (decided 8 December 2026).
    const auto id = *trackId();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    std::vector<std::size_t> which;
    if (laneSelecting())
    {
        which = laneTaken();
    }
    else if (const auto index = laneNote())
    {
        which.push_back(*index);
    }
    if (isSwitchLane())
    {
        std::vector<std::size_t> regions;
        for (const auto& region : pedalRegions(lane().controller))
            if (std::ranges::find(which, region.index) != which.end())
                std::ranges::copy(regionEvents(region), std::back_inserter(regions));
        which = std::move(regions);
    }
    const auto ramps = shownRamps();
    std::vector<std::size_t> rampsTaken;
    for (const auto i : which)
        for (std::size_t r = 0; r < ramps.size(); ++r)
            if (ramps[r].owns(events[i]))
                rampsTaken.push_back(r);
    if (!laneSelecting())
        if (const auto ramp = currentRamp())
            rampsTaken.push_back(*ramp);
    std::erase_if(which, [&](std::size_t i) { return core::ownedByRamp(events[i], ramps); });
    std::ranges::sort(which);
    which.erase(std::ranges::unique(which).begin(), which.end());
    std::ranges::sort(rampsTaken);
    rampsTaken.erase(std::ranges::unique(rampsTaken).begin(), rampsTaken.end());
    if (which.empty() && rampsTaken.empty())
    {
        host_.refuse(laneNothing(), MessageKind::Information);
        return true;
    }
    const bool mute =
        command == "note-mute-toggle"
            ? !(std::ranges::all_of(which, [&](std::size_t i) { return events[i].muted; }) &&
                std::ranges::all_of(rampsTaken, [&](std::size_t r) { return ramps[r].muted; }))
            : command == "note-mute";
    // What it mutes: the ramp, by its lane, or how many events and ramps.
    const auto counted = [](std::size_t n, std::string_view one, std::string_view many)
    { return std::to_string(n) + " " + std::string{n == 1 ? one : many}; };
    std::string what;
    if (which.empty() && rampsTaken.size() == 1)
        what = "the " + toString(ramps[rampsTaken[0]].lane) + " ramp";
    else
    {
        if (!which.empty())
            what = velocityLane() ? counted(which.size(), "note", "notes")
                                  : counted(which.size(), "event", "events");
        if (!rampsTaken.empty())
            what += (what.empty() ? "" : " and ") + counted(rampsTaken.size(), "ramp", "ramps");
    }
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    const auto target = *editTarget();
    auto changed = events;
    for (const auto i : which)
        changed.setMuted(i, mute);
    document_.edit(std::string{mute ? "Mute " : "Unmute "} + what + " in " + trackName(), place(),
                   [&](core::Song& song)
                   {
                       core::updateTargetEvents(song, target,
                                                [&](core::EventList& list) { list = changed; });
                       for (const auto r : rampsTaken)
                       {
                           auto ramp = song.ramps(id)[r];
                           ramp.muted = mute;
                           song.replaceRamp(id, r, ramp);
                       }
                   });
    refresh();
    return true;
}

bool PianoRollView::muteTempo(std::string_view command)
{
    // Muted as a track's events are, to try the music without them (decided 9 December 2026,
    // after use): kept and shown grey, but not played; a ramp as a whole. A section's own tempo
    // at its start plays, as the section needs one.
    const auto& song = document_.song();
    const auto written = song.writtenTempo();
    std::vector<std::size_t> which;
    if (laneSelecting())
        which = laneTaken();
    else if (const auto index = laneNote())
        which.push_back(*index);
    std::vector<std::size_t> rampsTaken;
    for (const auto i : which)
        if (written[i].ramp)
            rampsTaken.push_back(*written[i].ramp);
    if (!laneSelecting())
        if (const auto ramp = currentRamp())
            rampsTaken.push_back(*ramp);
    std::erase_if(which, [&](std::size_t i) { return written[i].ramp.has_value(); });
    const auto sectionStart = [&](core::Tick tick)
    {
        for (std::size_t s = 0; s < song.sections().size(); ++s)
            if (song.sectionStart(s) == tick)
                return true;
        return false;
    };
    const auto starts =
        std::erase_if(which, [&](std::size_t i) { return sectionStart(written[i].change.tick); });
    std::ranges::sort(rampsTaken);
    rampsTaken.erase(std::ranges::unique(rampsTaken).begin(), rampsTaken.end());
    if (which.empty() && rampsTaken.empty())
    {
        host_.refuse(starts > 0 ? "A section's own tempo at its start can't be muted, as the "
                                  "section needs a tempo there"
                                : laneNothing(),
                     MessageKind::Information);
        return true;
    }
    const auto ramps = song.tempoRamps();
    const bool mute =
        command == "note-mute-toggle"
            ? !(std::ranges::all_of(which,
                                    [&](std::size_t i) { return written[i].change.muted; }) &&
                std::ranges::all_of(rampsTaken, [&](std::size_t r) { return ramps[r].muted; }))
            : command == "note-mute";
    const auto counted = [](std::size_t n, std::string_view one, std::string_view many)
    { return std::to_string(n) + " " + std::string{n == 1 ? one : many}; };
    std::string what;
    if (which.empty() && rampsTaken.size() == 1)
        what = "the tempo ramp";
    else if (which.size() == 1 && rampsTaken.empty())
        what = "tempo " + ConductorLaneSource::bpmText(
                              ConductorLaneSource::valueOf(written[which[0]].change.tempo));
    else
    {
        if (!which.empty())
            what = counted(which.size(), "tempo change", "tempo changes");
        if (!rampsTaken.empty())
            what += (what.empty() ? "" : " and ") +
                    counted(rampsTaken.size(), "tempo ramp", "tempo ramps");
    }
    std::vector<core::Tick> ticks;
    for (const auto i : which)
        ticks.push_back(written[i].change.tick);
    document_.edit(std::string{mute ? "Mute " : "Unmute "} + what, place(),
                   [&](core::Song& s)
                   {
                       s.updateTempoChanges(
                           [&](std::vector<core::TempoChange>& changes)
                           {
                               for (auto& change : changes)
                                   if (std::ranges::find(ticks, change.tick) != ticks.end())
                                       change.muted = mute;
                           });
                       for (const auto r : rampsTaken)
                       {
                           auto ramp = s.tempoRamps()[r];
                           ramp.muted = mute;
                           s.replaceTempoRamp(r, ramp);
                       }
                   });
    refresh();
    return true;
}

bool PianoRollView::changeSelected(std::string_view verb,
                                   const std::function<bool(core::Event&)>& change)
{
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    const auto which = selectedNotes();
    if (which.empty())
    {
        host_.refuse("No notes in the selection", MessageKind::Warning);
        return true;
    }
    std::vector<std::pair<core::Event, core::Event>> moves; // each as it was and would be
    for (const auto i : which)
    {
        auto changed = events[i];
        if (!change(changed) || changed.tick < 0 || changed.tick > lastTick())
        {
            host_.refuse("Not all the selected notes can go there", MessageKind::Warning);
            return true;
        }
        moves.emplace_back(events[i], changed);
    }
    const auto pitchOf = [](const core::Event& e) { return std::get<core::Note>(e.data).pitch; };
    const auto& [first, firstTo] = moves.front();
    const auto by = firstTo.tick - first.tick;
    const auto up = int{pitchOf(firstTo)} - int{pitchOf(first)};
    if (std::ranges::all_of(moves, [](const auto& m) { return m.first == m.second; }))
    {
        return true;
    }
    // Each in turn, those ahead first, so none runs into one still to move out of its way.
    std::ranges::sort(moves,
                      [&](const auto& a, const auto& b)
                      {
                          if (by != 0 && a.first.tick != b.first.tick)
                          {
                              return by > 0 ? a.first.tick > b.first.tick
                                            : a.first.tick < b.first.tick;
                          }
                          return up > 0 ? pitchOf(a.first) > pitchOf(b.first)
                                        : pitchOf(a.first) < pitchOf(b.first);
                      });
    auto working = events;
    for (const auto& [was, to] : moves)
    {
        const auto at = std::ranges::find(working.all(), was) - working.all().begin();
        working.erase(static_cast<std::size_t>(at));
        if (auto why = overlap(working, std::nullopt, to, meter(), keyAt(to.tick)))
        {
            host_.refuse(std::move(*why), MessageKind::Warning);
            return true;
        }
        working.insert(to);
    }
    const auto count = moves.size();
    editEvents(
        std::string{verb} + " " + std::to_string(count) + (count == 1 ? " note" : " notes") +
            " in " + trackName(),
        [&](core::EventList& list) { list = working; }, "selected-" + std::string{verb});
    moveTo(time_ + by);
    moveToPitch(std::clamp(int{pitch_} + up, 0, 127));
    std::vector<Selection::NotePosition> notes;
    notes.reserve(moves.size());
    for (const auto& [was, to] : moves)
    {
        notes.emplace_back(to.tick, pitchOf(to));
    }
    host_.moveSelection(by, up, std::move(notes));
    return true;
}

bool PianoRollView::changeNote(std::string_view verb,
                               const std::function<bool(core::Event&)>& change)
{
    if (selecting())
    {
        return changeSelected(verb, change);
    }
    const auto index = noteHere(verb == "Move" || verb == "Nudge" ? "move" : "change");
    if (!index)
    {
        return true;
    }
    const auto id = *trackId();
    const auto old = (*targetEvents())[*index];
    auto changed = old;
    if (!change(changed) || changed == old || changed.tick < 0 || changed.tick > lastTick())
    {
        return true;
    }
    if (auto why = overlap(*targetEvents(), *index, changed, meter(), keyAt(changed.tick)))
    {
        host_.refuse(std::move(*why), MessageKind::Warning);
        return true;
    }
    const auto pitch = std::get<core::Note>(changed.data).pitch;
    editEvents(std::string{verb} + " " +
                   pitchNameAt(std::get<core::Note>(old.data).pitch, old.tick) + " in " +
                   trackName(),
               [&](core::EventList& events)
               {
                   events.erase(*index);
                   events.insert(changed);
               });
    // The cursor at the same place in the note.
    moveTo(time_ + changed.tick - old.tick);
    moveToPitch(pitch);
    if (pitch != std::get<core::Note>(old.data).pitch)
    {
        host_.auditionNote(id, changed); // heard at its new pitch; a selection moved isn't
    }
    return true;
}

core::Tick PianoRollView::nudged(core::Tick tick, int nudges) const
{
    const auto& tempo = document_.song().tempo();
    const auto to = tempo.toTickExtended(tempo.toTime(tick) + host_.nudge() * nudges);
    if (nudges > 0)
    {
        return std::max(to, tick + 1);
    }
    return nudges < 0 ? std::min(to, tick - 1) : tick;
}

core::Tick PianoRollView::gridAfter(core::Tick tick) const
{
    const auto& m = meter();
    const auto bar = m.toBarBeatTick(tick).bar;
    const auto start = m.barStart(bar);
    const auto g = gridTicks();
    return std::min(start + ((tick - start) / g + 1) * g, m.barStart(bar + 1));
}

core::Tick PianoRollView::gridBefore(core::Tick tick) const
{
    if (tick <= 0)
    {
        return 0;
    }
    const auto& m = meter();
    const auto start = m.barStart(m.toBarBeatTick(tick - 1).bar);
    return start + (tick - 1 - start) / gridTicks() * gridTicks();
}

core::Tick PianoRollView::viewEnd(core::Tick start) const
{
    if (viewLength_)
    {
        return start + *viewLength_;
    }
    const auto& m = meter();
    return std::max(sameInBar(m, start, pageBars(), offsetInBar(m, start)), start + 1);
}

core::Tick PianoRollView::pageStart(core::Tick tick) const
{
    // Pages of whole bars, counted from the section's first bar, in the track's bars.
    const auto& song = document_.song();
    const auto& m = meter();
    const auto section = song.sectionAt(tick);
    const auto sectionStart = song.sectionStart(section);
    const auto first = m.toBarBeatTick(sectionStart).bar;
    const auto bar = std::max(m.toBarBeatTick(tick).bar, first);
    return std::max(m.barStart(first + (bar - first) / pageBars() * pageBars()), sectionStart);
}

void PianoRollView::align()
{
    viewLength_.reset();
    viewStart_ = pageStart(time_);
}

void PianoRollView::turn(core::Tick tick)
{
    const auto& m = meter();
    for (;;)
    {
        const auto end = viewEnd(viewStart_);
        if (tick >= viewStart_ && tick < end)
        {
            return;
        }
        viewLength_.reset();
        if (tick >= end)
        {
            viewStart_ = end;
        }
        else
        {
            const auto back = sameInBar(m, viewStart_, -pageBars(), offsetInBar(m, viewStart_));
            viewStart_ = back < viewStart_ ? back : 0; // not before bar 1
        }
    }
}

void PianoRollView::zoomTo(std::size_t size)
{
    openedBars_.reset(); // pages back in line with the section
    // The cursor kept at the same place across the view, so zooming back returns to the same
    // view; as far as the view can't start before bar 1.
    const auto across = time_ - viewStart_;
    const auto width = viewEnd(viewStart_) - viewStart_;
    viewLength_.reset();
    pageSize_ = size;
    // The new view's length depends on where it starts, over bars of different lengths; a
    // few rounds settle it.
    auto start = time_;
    for (int round = 0; round < 3; ++round)
    {
        const auto length = viewEnd(start) - start;
        start = std::max<core::Tick>(time_ - across * length / width, 0);
    }
    viewStart_ = start;
    turn(time_);
}

PianoRollView::Page PianoRollView::page() const
{
    if (!focused())
    {
        const auto& bars = meter();
        return {.firstBar = bars.toBarBeatTick(pane_->start).bar,
                .lastBar = bars.toBarBeatTick(pane_->end - 1).bar,
                .start = pane_->start,
                .end = pane_->end,
                .section = document_.song().sectionAt(pane_->time)};
    }
    const auto& m = meter();
    const auto end = viewEnd(viewStart_);
    return {.firstBar = m.toBarBeatTick(viewStart_).bar,
            .lastBar = m.toBarBeatTick(end - 1).bar,
            .start = viewStart_,
            .end = end,
            .section = document_.song().sectionAt(time_)};
}

int PianoRollView::noteRows() const
{
    return std::max((layout_.main.height - rulerRows() * cell_.height - laneHeight() -
                     bandHeight(bandRows().size())) /
                        cell_.height,
                    1);
}

std::vector<core::Event> PianoRollView::draftTakes() const
{
    const auto* before = host_.songBeforeDraft();
    const auto target = editTarget();
    if (before == nullptr || !target || before->track(target->track) == nullptr)
    {
        return {};
    }
    // Notes made into chord objects are still there, in them.
    if (document_.song().chordObjects(target->track).size() !=
        before->chordObjects(target->track).size())
    {
        return {};
    }
    return takenNotes(*core::targetEvents(*before, *target), *targetEvents());
}

std::vector<GhostDrum> PianoRollView::bandRows() const
{
    const auto id = trackId();
    if (!id || host_.ghostPercussionShown(*id) != core::GhostPercussion::Band)
    {
        return {};
    }
    // As many as ghostdrums says, or fewer in a small window, two of the band's rows to each
    // three pitches' height keeping it to a third of the space.
    const int rows =
        (layout_.main.height - rulerRows() * cell_.height - laneHeight()) / cell_.height;
    return ghostDrums(document_.song(), host_.ghostsShown(*id),
                      static_cast<std::size_t>(std::clamp(rows / 2, 0, host_.ghostDrums())));
}

int PianoRollView::bandRowHeight() const
{
    // Closer together than pitches, as names in capitals and ticks need no more (chosen from
    // renders, 28 December 2026).
    return std::max(cell_.height * 2 / 3, 1);
}

int PianoRollView::bandHeight(std::size_t rows) const
{
    return rows == 0 ? 0 : static_cast<int>(rows) * bandRowHeight() + 2 * bandMargin();
}

int PianoRollView::bandMargin() const
{
    return std::max(cell_.height / 10, 1);
}

int PianoRollView::rulerRows() const
{
    return (pane_ ? 1 : songRulerRows()) + chordRows() + takeBandRows();
}

int PianoRollView::tempoRows() const
{
    // None in a window too short for it, and large only where it leaves the lane and two rows
    // of notes.
    if (songHeight() < (kRulerRows + 2) * cell_.height)
        return 0;
    const auto& song = document_.song();
    const auto strip = shownTempoStrip(song, song.rollTempoStrip);
    if (strip == core::TempoStrip::Large &&
        songHeight() < (kRulerRows + kLargeTempoStripRows + kLaneRows + 2) * cell_.height)
        return tempoStripRows(core::TempoStrip::Small);
    return tempoStripRows(strip);
}

const core::Key* PianoRollView::keyAt(core::Tick tick) const
{
    return core::spellingKey(document_.song(), trackId(), tick);
}

const core::Key* PianoRollView::chordKeyAt(core::Tick tick) const
{
    return host_.chordKey(document_.song(), trackId(), tick);
}

std::string PianoRollView::pitchNameAt(std::uint8_t pitch, core::Tick tick) const
{
    return core::pitchName(pitch, keyAt(tick));
}

int PianoRollView::keyRows() const
{
    // Left out, as the tempo strip is, of a window too short for it and two rows of notes.
    return !document_.song().keys().empty() &&
                   songHeight() >= (kRulerRows + tempoRows() + 1 + 2) * cell_.height
               ? 1
               : 0;
}

int PianoRollView::chordRows() const
{
    // Left out, as the key strip is, of a window too short for it and two rows of notes.
    const int above = pane_ ? 1 : songRulerRows();
    return host_.chordNames() && layout_.main.height >= (above + 1 + 2) * cell_.height ? 1 : 0;
}

int PianoRollView::takeBandRows() const
{
    const auto track = trackId();
    if (!track || layout_.main.height < (kRulerRows + 2) * cell_.height)
    {
        return 0;
    }
    const bool hasTakes = std::ranges::any_of(document_.song().sections(),
                                              [&](const auto& section)
                                              {
                                                  const auto* part = section->content(*track);
                                                  return part && core::hasComping(*part);
                                              });
    // The lanes cover the top of the notes rather than moving them (decided 28 November 2026).
    return hasTakes ? 1 : 0;
}

int PianoRollView::takeRows() const
{
    const auto track = trackId();
    const auto expanded = host_.expandedTakeTracks();
    if (!track || (!host_.takeChoice() && std::ranges::find(expanded, *track) == expanded.end()))
        return 0;
    const int below = layout_.main.height / cell_.height - (rulerRows() - takeBandRows()) - 1;
    return takeLaneDisplay(document_.song(), cursor(), host_.takeChoice()).rows(below / 2);
}

core::LaneHeight PianoRollView::laneSize() const
{
    const auto tracks = document_.song().tracks();
    return tracks.empty() ? core::LaneHeight::Rows
                          : tracks[std::min(track_, tracks.size() - 1)]->laneHeight;
}

int PianoRollView::laneHeight() const
{
    // Three rows, or a quarter or half of what's below the ruler, always leaving a row of notes
    // (decided 17 November 2026). In a small window a quarter is still twice the three rows,
    // and half three times, so that each step makes it taller.
    const int h = cell_.height;
    const int below = std::max(layout_.main.height - rulerRows() * h, 0);
    const auto size = laneSize();
    const int rows = size == core::LaneHeight::Half      ? std::max(below / h / 2, 3 * kLaneRows)
                     : size == core::LaneHeight::Quarter ? std::max(below / h / 4, 2 * kLaneRows)
                                                         : kLaneRows;
    return std::clamp(rows * h, 0, std::max(below - h, 0));
}

void PianoRollView::follow()
{
    if (activeFold())
    {
        const auto pitches = pitchRows();
        topPitch_ = static_cast<std::uint8_t>(pitches.pitches[topRow(pitches)]);
        return;
    }
    const int rows = noteRows();
    int top = std::clamp(int{topPitch_}, std::min(rows - 1, 127), 127);
    // Below the take lanes, where they cover the top rows.
    top = std::max(top, std::min(pitch_ + takeRows(), 127));
    top = std::min(top, pitch_ + rows - 1);
    topPitch_ = static_cast<std::uint8_t>(top);
}

void PianoRollView::centre()
{
    if (activeFold())
    {
        const auto pitches = pitchRows();
        const int first = std::clamp(pitches.index[pitch_] - noteRows() / 2, 0,
                                     std::max(pitches.count - noteRows(), 0));
        topPitch_ = static_cast<std::uint8_t>(pitches.pitches[first]);
        return;
    }
    const int rows = noteRows();
    topPitch_ =
        static_cast<std::uint8_t>(std::clamp(pitch_ + rows / 2, std::min(rows - 1, 127), 127));
    follow();
}

bool PianoRollView::hasDrumMap() const
{
    const auto id = trackId();
    return id && document_.song().track(*id)->drumMap.has_value();
}

bool PianoRollView::toggleFold()
{
    const auto id = trackId();
    if (!id)
        return false;
    auto& fold = folds_[*id];
    fold.enabled = !fold.enabled;
    if (fold.enabled)
        startFold();
    else
        follow();
    return fold.enabled;
}

void PianoRollView::setFold(FoldMode mode, bool section)
{
    if (const auto id = trackId())
    {
        folds_[*id] = Fold{mode, section, true};
        startFold();
    }
}

const PianoRollView::Fold* PianoRollView::activeFold() const
{
    if (const auto id = trackId())
    {
        const auto fold = folds_.find(*id);
        if (fold != folds_.end() && fold->second.enabled)
            return &fold->second;
    }
    return nullptr;
}

const PianoRollView::PitchMask& PianoRollView::foldPitches() const
{
    const auto id = *trackId();
    const auto& fold = *activeFold();
    const auto& song = document_.song();
    const auto section = fold.section ? std::optional{song.sectionAt(time_)} : std::nullopt;
    const auto version = document_.version();
    if (foldCache_ && foldCache_->track == id && foldCache_->version == version &&
        foldCache_->section == section && foldCache_->mode == fold.mode)
        return foldCache_->pitches;
    foldCache_ = FoldCache{id, version, fold.mode, section, {}};
    auto& pitches = foldCache_->pitches;
    const auto& map = song.track(id)->drumMap;
    if (map)
        pitches = map->alwaysShow;
    if (map && fold.mode != FoldMode::Occupied)
    {
        for (std::size_t pitch = 0; pitch < map->notes.size(); ++pitch)
        {
            if (!map->notes[pitch].empty())
                pitches.set(pitch);
        }
    }
    if (fold.mode != FoldMode::Named || !map)
    {
        const auto from = section ? song.sectionStart(*section) : core::Tick{0};
        const auto to = section ? song.sectionStart(*section + 1) : song.end();
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            if (event.tick >= to)
                break;
            if (const auto* note = std::get_if<core::Note>(&event.data);
                note && (!section || event.tick + note->duration > from))
                pitches.set(note->pitch);
        }
    }
    return pitches;
}

PianoRollView::PitchMask PianoRollView::displayedPitches() const
{
    if (!activeFold())
    {
        PitchMask all;
        all.set();
        return all;
    }
    auto mask = foldPitches();
    // Direct moves can reveal a hidden row. Keep the selection visible when its notes move.
    mask.set(pitch_);
    // And the rows of notes being taken away, which show as ghosts until it's settled.
    for (const auto& event : draftTakes())
        mask.set(std::get<core::Note>(event.data).pitch);
    const auto id = trackId();
    if (const auto selection = visual(); selection && selection->where == Where::PianoRoll &&
                                         selection->kind == SelectionKind::Rows &&
                                         selection->anchor.track == id)
    {
        if (selection->anchor.pitch)
            mask.set(*selection->anchor.pitch);
        if (selection->movedNotes && selection->movedNotes->track == *id)
        {
            for (const auto& position : selection->movedNotes->positions)
                mask.set(position.second);
        }
    }
    return mask;
}

std::optional<PianoRollView::PitchMask> PianoRollView::foldedSelectionPitches() const
{
    if (!activeFold())
        return std::nullopt;
    const auto selection = visual();
    if (selection && selection->where == Where::PianoRoll && selection->kind == SelectionKind::Rows)
        return displayedPitches();
    return std::nullopt;
}

PianoRollView::PitchRows PianoRollView::pitchRows() const
{
    const auto displayed = displayedPitches();
    PitchRows rows;
    rows.index.fill(-1);
    for (int pitch = 127; pitch >= 0; --pitch)
    {
        if (displayed[static_cast<std::size_t>(pitch)])
        {
            rows.index[pitch] = rows.count;
            rows.pitches[rows.count++] = pitch;
        }
    }
    return rows;
}

int PianoRollView::topRow(const PitchRows& pitches) const
{
    const auto first = pitches.pitches.begin();
    const auto at = std::lower_bound(first, first + pitches.count, topPitch_, std::greater{});
    const int cursor = pitches.index[pitch_];
    const int room = noteRows();
    // Below the take lanes, where they cover the top rows.
    const int last = std::max(std::min(cursor - takeRows(), std::max(pitches.count - room, 0)), 0);
    return std::clamp(static_cast<int>(at - first), std::min(std::max(cursor - room + 1, 0), last),
                      last);
}

void PianoRollView::stepPitchRows(int by, bool scroll)
{
    if (!activeFold())
    {
        if (scroll)
            topPitch_ = static_cast<std::uint8_t>(std::clamp(topPitch_ + by, 0, 127));
        moveToPitch(pitch_ + by);
        return;
    }
    const auto pitches = pitchRows();
    const int current = pitches.index[pitch_];
    const int next = std::clamp(current - by, 0, pitches.count - 1);
    if (scroll)
        topPitch_ = static_cast<std::uint8_t>(
            pitches.pitches[std::clamp(topRow(pitches) + next - current, 0, pitches.count - 1)]);
    moveToPitch(pitches.pitches[next]);
}

void PianoRollView::startFold()
{
    const auto& pitches = foldPitches();
    // On entering a fold, start on its nearest row. The empty fold keeps the cursor as a row.
    for (int distance = 0; distance < 128; ++distance)
    {
        const int above = pitch_ + distance;
        const int below = pitch_ - distance;
        if (above < 128 && pitches[static_cast<std::size_t>(above)])
        {
            pitch_ = static_cast<std::uint8_t>(above);
            break;
        }
        if (below >= 0 && pitches[static_cast<std::size_t>(below)])
        {
            pitch_ = static_cast<std::uint8_t>(below);
            break;
        }
    }
    centre();
}

std::uint8_t PianoRollView::middlePitch() const
{
    const auto id = trackId();
    if (!id)
    {
        return 60;
    }
    std::optional<std::uint8_t> low;
    std::optional<std::uint8_t> high;
    for (const auto events = targetEvents(); const auto& event : events->all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
        {
            low = std::min(low.value_or(note->pitch), note->pitch);
            high = std::max(high.value_or(note->pitch), note->pitch);
        }
    }
    return low ? static_cast<std::uint8_t>((*low + *high) / 2) : std::uint8_t{60};
}

void PianoRollView::moveTo(core::Tick tick)
{
    time_ = std::clamp<core::Tick>(tick, 0, lastTick());
    turn(time_);
}

void PianoRollView::moveToPitch(int pitch)
{
    pitch_ = static_cast<std::uint8_t>(std::clamp(pitch, 0, 127));
    follow();
}

std::unique_ptr<PianoRollView> PianoRollView::split() const
{
    auto other = std::make_unique<PianoRollView>(document_, host_);
    other->track_ = track_;
    other->shownTrack_ = shownTrack_;
    other->take_ = take_;
    other->time_ = time_;
    other->viewStart_ = viewStart_;
    other->viewLength_ = viewLength_;
    other->pitch_ = pitch_;
    other->topPitch_ = topPitch_;
    other->pageSize_ = pageSize_;
    other->openedBars_ = openedBars_;
    other->opened_ = opened_;
    other->pitches_ = pitches_;
    other->pageSizes_ = pageSizes_;
    other->folds_ = folds_;
    other->inLane_ = inLane_;
    other->pedalValues_ = pedalValues_;
    return other;
}

void PianoRollView::keepPageEnd(core::Tick end)
{
    viewLength_.reset();
    if (viewEnd(viewStart_) != end && end > viewStart_)
        viewLength_ = end - viewStart_;
}

void PianoRollView::takeView(PianoRollView& from)
{
    const auto end = from.viewEnd(from.viewStart_);
    time_ = from.time_;
    pageSize_ = from.pageSize_;
    openedBars_ = from.openedBars_;
    viewStart_ = from.viewStart_;
    keepPageEnd(end);
    playhead_ = std::exchange(from.playhead_, std::nullopt);
    barOffset_.reset();
    heldChord_.reset();
}

void PianoRollView::showTrack(std::size_t track, std::optional<std::uint8_t> pitch)
{
    const auto tracks = document_.song().tracks();
    // Among several panes the page and zoom are all of theirs, so they stay.
    const auto end = pane_ ? std::optional{viewEnd(viewStart_)} : std::nullopt;
    if (!pane_)
        openedBars_.reset(); // another track's pages
    if (tracks.empty())
    {
        return;
    }
    if (const auto id = trackId(); id && opened_)
    {
        pitches_[*id] = pitch_;
        pageSizes_[*id] = pageSize_;
    }
    opened_ = true;
    track_ = std::min(track, tracks.size() - 1);
    const auto id = tracks[track_]->id();
    shownTrack_ = id;
    if (end)
    {
        keepPageEnd(*end);
    }
    else
    {
        const auto size = pageSizes_.find(id);
        pageSize_ = size != pageSizes_.end() ? size->second : kDefaultPageSize;
    }
    const auto known = pitches_.find(id);
    pitch_ = pitch ? *pitch : known != pitches_.end() ? known->second : middlePitch();
    // The view centred on the track's notes, as far as the cursor's pitch stays in it.
    const int rows = noteRows();
    topPitch_ = static_cast<std::uint8_t>(
        std::clamp(middlePitch() + rows / 2, std::min(rows - 1, 127), 127));
    follow();
}

std::optional<std::size_t> PianoRollView::currentNote() const
{
    if (!focused())
        return std::nullopt;
    if (inLane_)
    {
        return velocityLane() ? laneNote() : std::nullopt;
    }
    if (holdsChordObject())
    {
        return std::nullopt; // the chord object just moved keeps the cursor
    }
    return noteAt(time_);
}

std::optional<std::size_t> PianoRollView::noteAt(core::Tick tick) const
{
    const auto id = trackId();
    if (!id)
    {
        return std::nullopt;
    }
    const auto eventRead = targetEvents();
    const auto events = eventRead->all();
    std::optional<std::size_t> found;
    for (std::size_t i = 0; i < events.size() && events[i].tick <= tick; ++i)
    {
        const auto* note = std::get_if<core::Note>(&events[i].data);
        if (note != nullptr && note->pitch == pitch_ &&
            tick < events[i].tick + std::max<core::Tick>(note->duration, 1))
        {
            found = i;
        }
    }
    return found;
}

core::Tick PianoRollView::stepLeft(core::Tick tick) const
{
    // Off a note at the cursor's pitch in one step, to the grid step before its start, rather
    // than a step at a time through it (decided October 2026, after use); but a grid step at a
    // time while selecting, where each step changes what's selected.
    if (const auto index = selecting() || inLane_ ? std::nullopt : noteAt(tick))
    {
        return gridBefore((*targetEvents())[*index].tick);
    }
    return gridBefore(tick);
}

core::Tick PianoRollView::stepRight(core::Tick tick) const
{
    // And to the first grid step at or after its end.
    if (const auto index = selecting() || inLane_ ? std::nullopt : noteAt(tick))
    {
        const auto eventRead = targetEvents();
        const auto& event = (*eventRead)[*index];
        const auto end =
            event.tick + std::max<core::Tick>(std::get<core::Note>(event.data).duration, 1);
        return std::max(gridAfter(end - 1), gridAfter(tick));
    }
    return gridAfter(tick);
}

std::pair<core::Tick, core::Tick> PianoRollView::cursorSpan() const
{
    const auto& song = document_.song();
    if (const auto index = currentNote())
    {
        const auto eventRead = targetEvents();
        const auto& event = (*eventRead)[*index];
        const auto& note = std::get<core::Note>(event.data);
        return {event.tick, event.tick + std::max<core::Tick>(note.duration, 1)};
    }
    const auto tracks = song.tracks();
    const auto length =
        tracks.empty() ? grid() : tracks[std::min(track_, tracks.size() - 1)]->defaultLength();
    return {time_, time_ + std::max<core::Tick>(length.toTicks(song.ppqn()), 1)};
}

std::vector<core::Tick> PianoRollView::chordStarts() const
{
    std::vector<core::Tick> starts;
    const auto id = trackId();
    if (!id)
    {
        return starts;
    }
    const auto& song = document_.song();
    std::optional<core::Tick> first;
    for (const auto events = targetEvents(); const auto& event : events->all())
    {
        if (event.isNote() && (!first || !together(song, *first, event.tick, host_.chordWindow())))
        {
            starts.push_back(event.tick);
            first = event.tick;
        }
    }
    return starts;
}

core::Lane PianoRollView::lane() const
{
    // While the join inspector is on a controller, pedal, bend or aftertouch, that item's lane,
    // for the view alone: the track's own is left as it is, and shows again on a note, the
    // program, or leaving (decided 2 December 2026).
    if (joinInspector_)
    {
        const auto* item = joinInspector_->focused();
        if (const auto shown = item ? streamLane(item->stream) : std::nullopt)
            return *shown;
    }
    const auto tracks = document_.song().tracks();
    return tracks.empty() ? core::Lane{} : tracks[std::min(track_, tracks.size() - 1)]->lane;
}

bool PianoRollView::velocityLane() const
{
    return lane().kind == core::Lane::Kind::Velocity;
}

bool PianoRollView::tempoLane() const
{
    return lane().kind == core::Lane::Kind::Tempo;
}

std::unique_ptr<LaneSource> PianoRollView::laneSource() const
{
    if (tempoLane())
    {
        return std::make_unique<ConductorLaneSource>(
            document_.song(), ConductorLaneSource::EditSong{}, ConductorLaneSource::Refuse{});
    }
    return std::make_unique<TrackLaneSource>(
        targetEvents(), lane(),
        velocityLane() ? std::span<const core::ControllerRamp>{} : shownRamps(),
        document_.song().ppqn(), TrackLaneSource::EditEvents{});
}

std::unique_ptr<LaneSource> PianoRollView::laneSource()
{
    if (tempoLane())
    {
        // The conductor's, undone as one step, whichever track's piano roll it's edited in.
        return std::make_unique<ConductorLaneSource>(
            document_.song(),
            [this](std::string title, const std::function<void(core::Song&)>& change,
                   std::string_view mergeKey)
            {
                const bool edited = document_.edit(std::move(title), place(), change, mergeKey);
                if (auto why = document_.takeRefusal())
                {
                    host_.refuse(std::move(*why));
                }
                refresh();
                return edited;
            },
            [this](std::string why) { host_.refuse(std::move(why), MessageKind::Information); });
    }
    return std::make_unique<TrackLaneSource>(
        targetEvents(), lane(),
        velocityLane() ? std::span<const core::ControllerRamp>{} : shownRamps(),
        document_.song().ppqn(),
        [this](std::string title, const std::function<void(core::EventList&)>& change,
               std::string_view mergeKey)
        { return editEvents(std::move(title), change, mergeKey); });
}

bool PianoRollView::isPedalLane() const
{
    // Sustain, portamento, sostenuto, soft, legato and hold 2: on or off.
    const auto shown = lane();
    return shown.kind == core::Lane::Kind::Controller && shown.controller >= 64 &&
           shown.controller <= 69;
}

bool PianoRollView::isSwitchLane() const
{
    // A pedal's lane shows regions, unless , c v has it show its values (decided 15 November
    // 2026, after renders), where half-pedalling and what's below 64 can be seen and edited.
    return isPedalLane() && !pedalValues_;
}

std::vector<std::size_t> PianoRollView::regionEvents(const core::PedalRegion& region) const
{
    return core::pedalRegionEvents(*targetEvents(), lane().controller, region);
}

std::optional<bool> PianoRollView::editPedal(std::string_view command, int n)
{
    const auto& song = document_.song();
    const auto controller = lane().controller;
    const auto id = *trackId();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    const auto name = laneTitle(lane());
    const bool moving =
        command.starts_with("lane-event-earlier") || command.starts_with("lane-event-later");
    // The core owns the musical edit and its refusals. Keys, destinations, messages, undo
    // grouping and the cursor/selection remain the view's responsibility.
    const auto apply =
        [&](core::PedalRegionResult result, std::string title, std::string_view mergeKey = {})
    {
        if (const auto* refused = std::get_if<core::PedalRegionRefusal>(&result))
        {
            using Refusal = core::PedalRegionRefusal;
            const char* message = "";
            switch (*refused)
            {
            case Refusal::AlreadyDown:
                message = "The pedal's down here already: = and - lift it later or earlier, x "
                          "deletes it";
                break;
            case Refusal::LiftsHere:
                message = "The pedal lifts here: press it after the lift (L nudges on)";
                break;
            case Refusal::NoRoom:
                message = "There's no room before the next region";
                break;
            case Refusal::BeforeStart:
                message = "That would go past the song's start or end";
                break;
            case Refusal::PastEnd:
                message = moving ? "That would go past the song's start or end"
                                 : "That would go past the song's end";
                break;
            case Refusal::Collision:
                message = moving ? "That would run into another region"
                                 : "That would run into the next region";
                break;
            case Refusal::NoLift:
                message = "That region holds to the song's end, with no lift to move";
                break;
            case Refusal::EmptyRegion:
                message = "That would leave nothing of the region: x deletes it";
                break;
            }
            host_.refuse(message, MessageKind::Information);
            return false;
        }
        editEvents(
            std::move(title), [&](core::EventList& list)
            { list = std::get<core::EventList>(std::move(result)); }, mergeKey);
        return true;
    };
    if (command == "lane-event-add")
    {
        const auto length =
            std::max<core::Tick>(song.tracks()[track_]->defaultLength().toTicks(song.ppqn()), 1);
        apply(core::insertPedalRegion(events, controller, time_, time_ + length, song.end()),
              "Pedal down for " + name + " in " + trackName());
        return true;
    }
    const auto regions = pedalRegions(controller);
    std::vector<core::PedalRegion> targets;
    if (laneSelecting())
    {
        const auto taken = laneTaken();
        for (const auto& region : regions)
        {
            if (std::ranges::find(taken, region.index) != taken.end())
            {
                targets.push_back(region);
            }
        }
    }
    else if (const auto here = laneNote())
    {
        const auto current = std::ranges::find(regions, *here, &core::PedalRegion::index);
        if (current != regions.end())
        {
            targets.push_back(*current);
        }
    }
    if (targets.empty())
    {
        host_.refuse(laneSelecting() ? "No regions there" : "No region here: Tab goes to the next",
                     MessageKind::Information);
        return true;
    }
    const auto what =
        targets.size() == 1 ? std::string{"a region"} : std::to_string(targets.size()) + " regions";
    if (command == "lane-event-delete")
    {
        apply(core::erasePedalRegions(events, controller, targets),
              "Delete " + what + " of " + name + " in " + trackName());
        return true;
    }
    const bool fine = command.ends_with("-fine");
    if (moving)
    {
        const bool earlier = command.starts_with("lane-event-earlier");
        const auto first = targets.front().start;
        auto to = first;
        if (fine)
        {
            to = nudged(first, earlier ? -n : n);
        }
        else
        {
            for (int i = 0; i < n; ++i)
            {
                to = earlier ? gridBefore(to) : gridAfter(to);
            }
        }
        const auto by = to - first;
        if (by == 0)
        {
            return false;
        }
        if (!apply(core::movePedalRegions(events, controller, targets, by, song.end()),
                   "Move " + what + " of " + name + " " + (earlier ? "earlier" : "later") + " in " +
                       trackName(),
                   "pedal move " + std::to_string(id.value)))
        {
            return true;
        }
        if (laneSelecting())
        {
            std::vector<Selection::NotePosition> positions;
            for (const auto& target : targets)
            {
                positions.emplace_back(target.start + by, std::uint8_t{0});
            }
            host_.moveSelection(by, 0, std::move(positions));
        }
        moveTo(std::max<core::Tick>(time_ + by, 0));
        return true;
    }
    const bool longer = command.starts_with("lane-region-longer");
    const auto endAt = [&](core::Tick end)
    {
        if (fine)
        {
            return nudged(end, longer ? n : -n);
        }
        for (int i = 0; i < n; ++i)
        {
            end = longer ? gridAfter(end) : gridBefore(end);
        }
        return end;
    };
    apply(core::resizePedalRegions(events, controller, targets, endAt, song.end()),
          (longer ? "Lengthen " : "Shorten ") + what + " of " + name + " in " + trackName(),
          "pedal length " + std::to_string(id.value));
    return true;
}

std::vector<core::PedalRegion> PianoRollView::pedalRegions(std::uint8_t controller) const
{
    const auto id = trackId();
    return id ? core::pedalRegions(*targetEvents(), controller, document_.song().end())
              : std::vector<core::PedalRegion>{};
}

void PianoRollView::enterLane()
{
    // Onto the velocity of the note the cursor was on, from wherever in it the cursor was; in
    // a controller's lane the cursor stays at its time, where there may be no event.
    if (const auto index = velocityLane() ? noteAt(time_) : std::nullopt)
    {
        moveTo((*targetEvents())[*index].tick);
    }
    inLane_ = true;
    lanePick();
}

std::optional<std::size_t> PianoRollView::laneNote() const
{
    if (!focused())
        return std::nullopt;
    const auto id = trackId();
    if (!id)
    {
        return std::nullopt;
    }
    const auto shown = lane();
    const bool notes = velocityLane();
    // A pedal's region the cursor is in, by its press.
    if (isSwitchLane())
    {
        for (const auto& region : pedalRegions(shown.controller))
        {
            if (time_ >= region.start && time_ < region.end)
            {
                return region.index;
            }
        }
        return std::nullopt;
    }
    // A note at the cursor's pitch starting in its grid step; or a controller's event at its
    // time.
    const auto end = notes ? std::max(gridAfter(time_), time_ + 1) : time_ + 1;
    const auto source = laneSource();
    for (const auto& point : source->points())
    {
        if (point.tick >= end)
        {
            break;
        }
        if (point.tick >= time_ && (!notes || point.place == pitch_))
        {
            return point.index;
        }
    }
    return std::nullopt;
}

void PianoRollView::lanePick()
{
    const auto id = trackId();
    if (!id || !velocityLane() || laneNote())
    {
        return;
    }
    const auto end = std::max(gridAfter(time_), time_ + 1);
    std::optional<std::uint8_t> lowest;
    for (const auto events = targetEvents(); const auto& event : events->all())
    {
        if (event.tick >= end)
        {
            break;
        }
        const auto* note = std::get_if<core::Note>(&event.data);
        if (note != nullptr && event.tick >= time_ && (!lowest || note->pitch < *lowest))
        {
            lowest = note->pitch;
        }
    }
    if (lowest)
    {
        moveToPitch(*lowest);
    }
}

std::vector<std::pair<core::Tick, std::uint8_t>> PianoRollView::laneOrder() const
{
    std::vector<std::pair<core::Tick, std::uint8_t>> result;
    for (const auto& entry : laneEntries())
    {
        result.emplace_back(entry.tick, entry.pitch);
    }
    return result;
}

std::vector<PianoRollView::LaneEntry> PianoRollView::laneEntries() const
{
    // Each chord's notes together, in time and those starting together low to high, as their
    // bars are drawn; or a controller's events in time.
    const auto id = trackId();
    if (!id)
    {
        return {};
    }
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto events = eventRead->all();
    std::vector<LaneEntry> result;
    if (isSwitchLane())
    {
        for (const auto& region : pedalRegions(lane().controller))
        {
            result.push_back({region.start, 0, region.index});
        }
        return result;
    }
    if (!velocityLane())
    {
        const auto source = laneSource();
        for (const auto& point : source->points())
        {
            result.push_back({point.tick, point.place, point.index});
        }
        return result;
    }
    std::vector<std::tuple<core::Tick, core::Tick, std::uint8_t, std::size_t>> order;
    std::optional<core::Tick> first;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (const auto* note = std::get_if<core::Note>(&events[i].data))
        {
            if (!first || !together(song, *first, events[i].tick, host_.chordWindow()))
            {
                first = events[i].tick;
            }
            order.emplace_back(*first, events[i].tick, note->pitch, i);
        }
    }
    std::ranges::sort(order);
    result.reserve(order.size());
    for (const auto& [chord, tick, pitch, index] : order)
    {
        result.push_back({tick, pitch, index});
    }
    return result;
}

std::vector<int> PianoRollView::laneBarXs(const TimeScale& scale) const
{
    // Each at its own time, a bar overlapping the one before in its chord moved just clear of
    // it (decided 14 November 2026, after use, where a loose chord's late note was drawn with
    // the others).
    const auto id = trackId();
    if (!id)
    {
        return {};
    }
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto events = eventRead->all();
    std::vector<int> xs(events.size(), 0);
    if (tempoLane())
    {
        return xs; // the song's tempo changes, not the track's events
    }
    if (!velocityLane())
    {
        for (const auto& entry : laneEntries())
        {
            xs[entry.index] = scale.toX(entry.tick);
        }
        return xs;
    }
    const int lineWidth = hairline(cell_);
    const int barWidth = std::max(2 * lineWidth, 2);
    std::vector<std::tuple<core::Tick, std::uint8_t, std::size_t>> chord;
    core::Tick first = 0;
    const auto spread = [&]
    {
        std::ranges::sort(chord);
        std::optional<int> last;
        for (const auto& [tick, pitch, index] : chord)
        {
            int x = scale.toX(tick);
            if (last)
            {
                x = std::max(x, *last + barWidth + lineWidth);
            }
            xs[index] = x;
            last = x;
        }
        chord.clear();
    };
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto* note = std::get_if<core::Note>(&events[i].data);
        if (note == nullptr)
        {
            continue;
        }
        if (!chord.empty() && !together(song, first, events[i].tick, host_.chordWindow()))
        {
            spread();
        }
        if (chord.empty())
        {
            first = events[i].tick;
        }
        chord.emplace_back(events[i].tick, note->pitch, i);
    }
    spread();
    return xs;
}

std::optional<std::pair<std::size_t, std::size_t>> PianoRollView::laneRange() const
{
    // From the event the selection started on to the one the cursor's on, as Tab takes them,
    // both in (decided 14 November 2026, after use, rather than their times, which took the
    // rest of a chord and ran on to the next grid step); where an end is between a
    // controller's events, from the first after it or to the last before it.
    if (!laneSelecting())
    {
        return std::nullopt;
    }
    const auto selection = *visual();
    if (selection.span)
    {
        return std::nullopt;
    }
    const auto entries = laneEntries();
    if (entries.empty())
    {
        return std::nullopt;
    }
    const bool notes = velocityLane();
    const auto exact = [&](core::Tick tick, std::uint8_t pitch) -> std::optional<std::size_t>
    {
        const auto it =
            std::ranges::find_if(entries, [&](const LaneEntry& e)
                                 { return e.tick == tick && (!notes || e.pitch == pitch); });
        if (it == entries.end())
        {
            return std::nullopt;
        }
        return static_cast<std::size_t>(it - entries.begin());
    };
    const auto anchor = exact(selection.anchor.tick, selection.anchor.pitch.value_or(pitch_));
    const auto cursor = exact(time_, pitch_);
    if (anchor && cursor)
    {
        return std::pair{std::min(*anchor, *cursor), std::max(*anchor, *cursor)};
    }
    const bool anchorFirst = selection.anchor.tick <= time_;
    const auto earlier = anchorFirst ? anchor : cursor;
    const auto later = anchorFirst ? cursor : anchor;
    const auto from = std::min(selection.anchor.tick, time_);
    const auto to = std::max(selection.anchor.tick, time_);
    std::size_t lo = 0;
    if (earlier)
    {
        lo = *earlier;
    }
    else
    {
        const auto it =
            std::ranges::find_if(entries, [&](const LaneEntry& e) { return e.tick >= from; });
        if (it == entries.end())
        {
            return std::nullopt;
        }
        lo = static_cast<std::size_t>(it - entries.begin());
    }
    std::optional<std::size_t> hi = later;
    if (!hi)
    {
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            if (entries[i].tick <= to)
            {
                hi = i;
            }
        }
    }
    if (!hi || *hi < lo)
    {
        return std::nullopt;
    }
    return std::pair{lo, *hi};
}

bool PianoRollView::laneSelecting() const
{
    const auto selection = visual();
    return selection && selection->where == Where::Lane && trackId();
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::laneSpan() const
{
    if (!laneSelecting())
    {
        return std::nullopt;
    }
    const auto selection = *visual();
    if (selection.span)
    {
        return selection.span;
    }
    const auto range = laneRange();
    if (!range)
    {
        return std::pair{std::min(selection.anchor.tick, time_),
                         std::max(selection.anchor.tick, time_) + 1};
    }
    const auto entries = laneEntries();
    core::Tick from = entries[range->first].tick;
    core::Tick last = from;
    for (auto i = range->first; i <= range->second; ++i)
    {
        from = std::min(from, entries[i].tick);
        last = std::max(last, entries[i].tick);
    }
    return std::pair{from, last + 1};
}

std::optional<std::pair<int, int>> PianoRollView::laneValues() const
{
    const auto selection = visual();
    if (!laneSelecting() || selection->kind != SelectionKind::Box)
    {
        return std::nullopt;
    }
    const auto source = laneSource();
    const auto [anchor, edge] =
        selection->values.value_or(std::pair{source->lowest(), source->highest()});
    return std::pair{std::min(anchor, edge), std::max(anchor, edge)};
}

std::optional<std::pair<int, int>> PianoRollView::boxValues() const
{
    if (!inLane_)
    {
        return std::nullopt;
    }
    // From the current event's value, or the middle of the range on an empty spot.
    const auto shown = lane();
    int value = shown.kind == core::Lane::Kind::PitchBend ? 0 : 64;
    if (const auto index = laneNote())
    {
        value = laneSource()->point(*index)->value;
    }
    else if (!velocityLane())
    {
        value = heldValue(time_); // between events, the value they hold there
    }
    return std::pair{value, value};
}

std::vector<std::size_t> PianoRollView::wholeRegions(const std::vector<std::size_t>& starts) const
{
    std::vector<std::size_t> whole;
    for (const auto& region : pedalRegions(lane().controller))
    {
        if (std::ranges::find(starts, region.index) != starts.end())
        {
            std::ranges::copy(regionEvents(region), std::back_inserter(whole));
        }
    }
    std::ranges::sort(whole);
    return whole;
}

std::optional<std::variant<CopySelection, std::string>> PianoRollView::copySelection() const
{
    // The notes a selection takes; in a lane, its events, without those a ramp makes, which go
    // with the ramp, and a pedal's whole regions.
    if (!trackId() || !(inLane_ ? laneSelecting() : selecting()))
    {
        return std::nullopt;
    }
    if (inLane_ && tempoLane())
    {
        return std::string{"Tempo changes can't be copied: a selection there takes the "
                           "conductor's tempo, not a track's events"};
    }
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    std::vector<std::size_t> taken;
    std::size_t rampsLeft = 0;
    if (inLane_)
    {
        taken = laneTaken();
        if (!velocityLane())
        {
            const auto ramps = shownRamps();
            for (const auto& ramp : ramps)
            {
                rampsLeft +=
                    std::erase_if(taken, [&](std::size_t i) { return ramp.owns(events[i]); }) > 0;
            }
        }
        if (isSwitchLane())
        {
            taken = wholeRegions(taken);
        }
    }
    else if (const auto span = selected())
    {
        for (const auto i : notesIn(span->first, span->second))
        {
            if (takes(events[i].tick, std::get<core::Note>(events[i].data).pitch))
            {
                taken.push_back(i);
            }
        }
    }
    CopySelection copy{*editTarget(), {}, rampsLeft};
    for (const auto i : taken)
    {
        copy.events.push_back(events[i]);
    }
    return copy;
}

std::vector<std::size_t> PianoRollView::laneTaken() const
{
    std::vector<std::size_t> taken;
    const auto span = laneSpan();
    if (!span)
    {
        return taken;
    }
    const auto values = laneValues();
    // A box whose values have changed keeps those it took, though they've left it.
    const auto selection = visual();
    const auto kept = values ? selection->movedNotes : nullptr;
    const auto id = *trackId();
    const auto source = laneSource();
    const auto takes = [&](const LaneSource::Point& point)
    {
        return kept ? kept->contains(id, point.tick, point.place)
                    : !values || (point.value >= values->first && point.value <= values->second);
    };
    if (const auto range = laneRange())
    {
        const auto entries = laneEntries();
        for (auto i = range->first; i <= range->second; ++i)
        {
            if (takes(*source->point(entries[i].index)))
            {
                taken.push_back(entries[i].index);
            }
        }
        std::ranges::sort(taken);
        return taken;
    }
    if (!selection->span)
    {
        return taken; // between a controller's events, taking none
    }
    // An object's time, every event of the lane's starting in it.
    for (const auto& point : source->points())
    {
        if (point.tick >= span->second)
        {
            break;
        }
        if (point.tick >= span->first && takes(point))
        {
            taken.push_back(point.index);
        }
    }
    return taken;
}

bool PianoRollView::setLaneValues(const std::vector<std::size_t>& indices,
                                  const std::function<int(int)>& change, std::string title,
                                  std::string_view mergeKey)
{
    const auto source = laneSource();
    LaneSource::Edit edit;
    for (const auto i : indices)
    {
        const auto& point = *source->point(i);
        const auto to = source->limit(change(point.value));
        if (to != point.value)
        {
            edit.changed.push_back({i, point.tick, to});
        }
    }
    if (edit.changed.empty())
    {
        return false;
    }
    if (laneValues())
    {
        std::vector<Selection::NotePosition> kept;
        for (const auto i : indices)
        {
            const auto& point = *source->point(i);
            kept.emplace_back(point.tick, point.place);
        }
        host_.keepSelectionNotes(std::move(kept));
    }
    // From the last, as the events were taken out and put back.
    std::ranges::sort(edit.changed, std::greater{}, &LaneSource::Edit::Change::index);
    source->apply(std::move(title), edit, mergeKey);
    return true;
}

std::string PianoRollView::laneValueName() const
{
    switch (lane().kind)
    {
    case core::Lane::Kind::Velocity:
        return "velocity";
    case core::Lane::Kind::PitchBend:
        return "bend";
    case core::Lane::Kind::Pressure:
        return "pressure";
    case core::Lane::Kind::Tempo:
        return "tempo";
    case core::Lane::Kind::Controller:
        break;
    }
    return "value";
}

std::string PianoRollView::laneTaking(std::size_t count) const
{
    const bool notes = velocityLane();
    if (tempoLane())
    {
        return std::to_string(count) + (count == 1 ? " tempo change" : " tempo changes");
    }
    return std::to_string(count) +
           (notes ? (count == 1 ? " note" : " notes") : (count == 1 ? " event" : " events"));
}

std::string PianoRollView::laneNothing() const
{
    return velocityLane() ? "No note starts here: Tab goes to the next"
           : tempoLane()  ? "No tempo change here: Tab goes to the next"
                          : "No event here: Tab goes to the next";
}

std::string PianoRollView::laneNoneThere() const
{
    return velocityLane() ? "No notes there"
           : tempoLane()  ? "No tempo changes there"
                          : "No events there";
}

std::string PianoRollView::laneIn() const
{
    return tempoLane() ? std::string{} : " in " + trackName();
}

std::string PianoRollView::laneLabel() const
{
    const auto shown = lane();
    switch (shown.kind)
    {
    case core::Lane::Kind::Controller:
        return "cc" + std::to_string(shown.controller);
    case core::Lane::Kind::PitchBend:
        return "bend";
    case core::Lane::Kind::Pressure:
        return "pres";
    case core::Lane::Kind::Tempo:
        return "tempo";
    case core::Lane::Kind::Velocity:
        break;
    }
    return "vel";
}

namespace
{

// The lane an event's on, for a controller, pitch bend or pressure; or none.
std::optional<core::Lane> laneOf(const core::EventData& data)
{
    if (const auto* change = std::get_if<core::ControlChange>(&data))
        return core::Lane{.kind = core::Lane::Kind::Controller, .controller = change->controller};
    if (std::holds_alternative<core::PitchBend>(data))
        return core::Lane{.kind = core::Lane::Kind::PitchBend};
    if (std::holds_alternative<core::ChannelPressure>(data))
        return core::Lane{.kind = core::Lane::Kind::Pressure};
    return std::nullopt;
}

} // namespace

std::vector<std::pair<core::Lane, std::string>> PianoRollView::laneChoices() const
{
    // Velocity first, the way back; then those used most lately, remembered across songs; then
    // the track's own, most events first, with how many; then, before any have been used,
    // Volume, Modulation, pitch bend and aftertouch; then every other controller, so typing a
    // number finds it (decided 15 November 2026).
    std::vector<std::pair<core::Lane, std::string>> choices;
    const auto add = [&](const core::Lane& lane, std::string title)
    {
        if (std::ranges::find(choices, lane, &std::pair<core::Lane, std::string>::first) ==
            choices.end())
        {
            choices.emplace_back(lane, std::move(title));
        }
    };
    std::map<std::string, std::size_t> counts;
    std::vector<core::Lane> own;
    if (const auto id = trackId())
    {
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            if (const auto of = laneOf(event.data))
            {
                if (counts[core::toString(*of)]++ == 0)
                {
                    own.push_back(*of);
                }
            }
        }
    }
    const auto titled = [&](const core::Lane& lane)
    {
        const auto count = counts.find(core::toString(lane));
        return laneTitle(lane) +
               (count == counts.end() ? "" : " (" + std::to_string(count->second) + ")");
    };
    add(core::Lane{}, "Velocity");
    // The song's tempo next, the conductor's, in any track's piano roll (decided 8 December
    // 2026).
    add(core::Lane{.kind = core::Lane::Kind::Tempo}, "Tempo");
    for (const auto& name : host_.recentLanes())
    {
        if (const auto lane = core::parseLane(name))
        {
            add(*lane, titled(*lane));
        }
    }
    std::ranges::stable_sort(own, std::greater{},
                             [&](const core::Lane& lane) { return counts[core::toString(lane)]; });
    for (const auto& lane : own)
    {
        add(lane, titled(lane));
    }
    using enum core::Lane::Kind;
    for (const auto& lane : {core::Lane{.kind = Controller, .controller = 7},
                             core::Lane{.kind = Controller, .controller = 1},
                             core::Lane{.kind = PitchBend}, core::Lane{.kind = Pressure}})
    {
        add(lane, titled(lane));
    }
    for (int controller = 0; controller < 128; ++controller)
    {
        const core::Lane lane{.kind = Controller,
                              .controller = static_cast<std::uint8_t>(controller)};
        add(lane, titled(lane));
    }
    return choices;
}

bool PianoRollView::chooseLane()
{
    if (!trackId())
    {
        return false;
    }
    if (visual())
    {
        host_.refuse("The lane is chosen from Normal mode: Escape ends the selection",
                     MessageKind::Information);
        return true;
    }
    laneChoices_.clear();
    std::vector<std::string> titles;
    for (auto& [lane, title] : laneChoices())
    {
        laneChoices_.push_back(lane);
        titles.push_back(std::move(title));
    }
    const auto current = std::ranges::find(laneChoices_, lane());
    laneChooser_.emplace(std::move(titles),
                         static_cast<std::size_t>(current - laneChoices_.begin()), true);
    laneChooser_->name("lane");
    host_.startTyping();
    return true;
}

void PianoRollView::showLane(const core::Lane& shown, bool chosen)
{
    // Only a lane chosen counts as used, not one stepped past with ]c.
    if (chosen)
    {
        host_.usedLane(core::toString(shown));
    }
    if (shown == lane())
    {
        return;
    }
    // Choosing again before anything else undoes as one, as stepping the grid does.
    changeTrack("Lane " + laneTitle(shown) + " for " + trackName(), "lane",
                [&](core::Track& track) { track.lane = shown; });
    if (inLane_)
    {
        lanePick();
    }
}

bool PianoRollView::stepGhost(int by)
{
    // Round the tracks from the only ghost, or from this track with none or several. This
    // track's own turn shows none, so stepping on always comes back to a plain view.
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    const auto tracks = document_.song().tracks();
    if (tracks.size() < 2)
    {
        host_.refuse("There's no other track to show as a ghost", MessageKind::Information);
        return true;
    }
    const auto& ghosts = document_.song().track(*id)->ghosts;
    const auto from = ghosts.size() == 1 ? ghosts.front() : *id;
    const auto at = std::ranges::find(tracks, from, [](const auto& track) { return track->id(); }) -
                    tracks.begin();
    const auto size = std::ssize(tracks);
    const auto to = static_cast<std::size_t>(((at + by) % size + size) % size);
    const auto ghost = tracks[to]->id();
    const bool none = ghost == *id;
    const auto said = none ? std::string{"No ghosts"}
                           : "Ghost: track " + std::to_string(to + 1) + ", " + tracks[to]->name;
    // Steps one after another undo together, on each track.
    changeTrack("Ghosts of " + trackName(), "ghosts " + std::to_string(id->value),
                [&](core::Track& track)
                {
                    track.ghosts.clear();
                    if (!none)
                    {
                        track.ghosts.push_back(ghost);
                    }
                });
    host_.showGhosts();
    host_.setMessage(said, MessageKind::Information);
    return true;
}

bool PianoRollView::stepLane(int by)
{
    // Through what the track has: velocity, the song's tempo (decided 8 December 2026, as what's
    // wanted matters more than whose it is), then its controllers by number, then pitch bend and
    // aftertouch.
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    std::vector<core::Lane> lanes{core::Lane{}, core::Lane{.kind = core::Lane::Kind::Tempo}};
    for (const auto events = targetEvents(); const auto& event : events->all())
    {
        if (const auto of = laneOf(event.data); of && std::ranges::find(lanes, *of) == lanes.end())
        {
            lanes.push_back(*of);
        }
    }
    const auto order = [](const core::Lane& lane)
    {
        return std::pair{static_cast<int>(lane.kind == core::Lane::Kind::Velocity     ? 0
                                          : lane.kind == core::Lane::Kind::Tempo      ? 1
                                          : lane.kind == core::Lane::Kind::Controller ? 2
                                          : lane.kind == core::Lane::Kind::PitchBend  ? 3
                                                                                      : 4),
                         static_cast<int>(lane.controller)};
    };
    std::ranges::sort(lanes, {}, order);
    const auto here = std::ranges::find(lanes, lane());
    const auto at = here == lanes.end() ? 0 : here - lanes.begin();
    const auto size = std::ssize(lanes);
    showLane(lanes[static_cast<std::size_t>(((at + by) % size + size) % size)], false);
    return true;
}

bool PianoRollView::askValue()
{
    // The events it's for, by their places, found again when it's answered.
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    std::vector<std::size_t> taken;
    if (laneSelecting())
    {
        taken = laneTaken();
    }
    else if (const auto index = laneNote())
    {
        taken.push_back(*index);
    }
    if (taken.empty() && !laneSelecting() && !velocityLane())
    {
        // On an empty spot in a controller's lane, a new event's value, or a change to the
        // value before it.
        const auto source = laneSource();
        const auto lowest = source->lowest();
        const auto highest = source->highest();
        const auto unit = source->unit();
        const auto tick = time_;
        const auto held = heldValue(tick);
        const bool tempo = tempoLane();
        host_.askValue(tempo ? std::string{"Tempo for a new tempo change (120, 96.5, +10, -10): "}
                             : "Value for a new " + laneLabel() + " event (100, +10, -10): ",
                       source->text(held),
                       [this, lowest, highest, unit, tick, held, tempo](const std::string& answer)
                       {
                           const auto change = valueChange(answer, lowest, highest, unit);
                           if (!change)
                           {
                               host_.refuse(
                                   tempo ? std::string{"A tempo is 1 to 1000 BPM, or a change such "
                                                       "as +10 or -10"}
                                         : "A value is " + std::to_string(std::max(lowest, 0)) +
                                               " to " + std::to_string(highest) +
                                               ", or a change such as +10 or -10",
                                   MessageKind::Warning);
                               return;
                           }
                           addLaneEvent(tick, std::clamp((*change)(held), lowest, highest));
                       });
        return true;
    }
    if (taken.empty())
    {
        host_.refuse(laneSelecting() ? laneNoneThere() : laneNothing(), MessageKind::Information);
        return true;
    }
    std::vector<std::pair<core::Tick, std::uint8_t>> places;
    const auto source = laneSource();
    for (const auto i : taken)
    {
        const auto& point = *source->point(i);
        places.emplace_back(point.tick, point.place);
    }
    const auto shown = lane();
    const auto what = taken.size() == 1 && velocityLane()
                          ? pitchNameAt(places.front().second, places.front().first)
                          : laneTaking(taken.size());
    auto name = laneValueName();
    name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    const auto example = shown.kind == core::Lane::Kind::PitchBend ? "(0, +500, -500 or 80%)"
                         : tempoLane()                             ? "(120, 96.5, +10 or 80%)"
                                                                   : "(100, +10, -10 or 80%)";
    // Filled with the value, as a reference to change or type over, where they're all the same.
    std::string now;
    const auto first = source->point(taken.front())->value;
    if (std::ranges::all_of(taken, [&](std::size_t i) { return source->point(i)->value == first; }))
    {
        now = source->text(first);
    }
    const auto lowest = shown.kind == core::Lane::Kind::Velocity ? 1 : source->lowest();
    const auto highest = source->highest();
    const auto unit = source->unit();
    const auto range = tempoLane()
                           ? std::string{"1 to 1000 BPM"}
                           : std::to_string(std::max(lowest, 0)) + " to " + std::to_string(highest);
    host_.askValue(
        name + " for " + what + " " + example + ": ", now,
        [this, places, what, name, lowest, highest, unit, range](const std::string& answer)
        {
            const auto change = valueChange(answer, lowest, highest, unit);
            if (!change)
            {
                host_.refuse(name + " is " + range +
                                 ", a change such as +10 or -10, or a scale such as 80%",
                             MessageKind::Warning);
                return;
            }
            std::vector<std::size_t> found;
            const auto source = laneSource();
            for (const auto& point : source->points())
            {
                if (std::ranges::find(places, std::pair{point.tick, point.place}) != places.end())
                {
                    found.push_back(point.index);
                }
            }
            if (!found.empty())
            {
                setLaneValues(found, *change, name + " " + answer + " for " + what + laneIn(), {});
            }
        });
    return true;
}

std::optional<int> PianoRollView::priorValue(core::Tick tick) const
{
    // The value of the lane's last point at or before a time, as it sounds there.
    std::optional<int> value;
    const auto source = laneSource();
    for (const auto& point : source->points())
    {
        if (point.tick > tick)
        {
            break;
        }
        if (!point.muted) // a muted event isn't heard
        {
            value = point.value;
        }
    }
    return value;
}

int PianoRollView::heldValue(core::Tick tick) const
{
    // Or, before any, the value at rest.
    return priorValue(tick).value_or(laneSource()->rest());
}

bool PianoRollView::addLaneEvent(core::Tick tick, int value)
{
    const auto source = laneSource();
    const auto points = source->points();
    if (std::ranges::find(points, tick, &LaneSource::Point::tick) != points.end())
    {
        host_.refuse(std::string{tempoLane() ? "There's a tempo change here already"
                                             : "There's an event here already"} +
                         ": Ctrl-a, Ctrl-x or Enter change it",
                     MessageKind::Information);
        return true;
    }
    const auto to = source->limit(value);
    LaneSource::Edit edit;
    edit.added.emplace_back(tick, to);
    source->apply("Add " + laneLabel() + " " + source->text(to) + laneIn(), edit, {});
    return true;
}

bool PianoRollView::moveLaneEvents(std::string_view command, int n)
{
    // The current event, or a selection's, moved together, each by as much as the first
    // moves, keeping their spacing; refused where one would land on another of the lane's or
    // go past the song's ends.
    const auto id = *trackId();
    const auto source = laneSource();
    std::vector<std::size_t> moving;
    if (laneSelecting())
    {
        moving = laneTaken();
    }
    else if (const auto index = laneNote())
    {
        moving.push_back(*index);
    }
    if (moving.empty())
    {
        host_.refuse(laneSelecting() ? laneNoneThere() : laneNothing(), MessageKind::Information);
        return true;
    }
    const auto first = source->point(moving.front())->tick;
    const bool earlier = command.starts_with("lane-event-earlier");
    core::Tick to = first;
    if (command.ends_with("-fine"))
    {
        to = nudged(first, earlier ? -n : n);
    }
    else
    {
        for (int i = 0; i < n; ++i)
        {
            to = earlier ? gridBefore(to) : gridAfter(to);
        }
    }
    const auto by = to - first;
    if (by == 0)
    {
        return false;
    }
    LaneSource::Edit edit;
    std::vector<Selection::NotePosition> positions;
    for (const auto i : moving)
    {
        const auto& point = *source->point(i);
        const auto tick = point.tick + by;
        if (tick < 0 || tick > lastTick())
        {
            host_.refuse("That would go past the song's start or end", MessageKind::Information);
            return true;
        }
        edit.changed.push_back({i, tick, point.value});
        positions.emplace_back(tick, point.place);
    }
    for (const auto& point : source->points())
    {
        if (std::ranges::find(moving, point.index) == moving.end() &&
            std::ranges::find(edit.changed, point.tick, &LaneSource::Edit::Change::tick) !=
                edit.changed.end())
        {
            host_.refuse(tempoLane() ? "Another tempo change is there already"
                                     : "Another event is there already",
                         MessageKind::Information);
            return true;
        }
    }
    const auto key = "lane move " + std::to_string(id.value);
    if (!source->apply("Move " + laneTaking(moving.size()) + " " + (earlier ? "earlier" : "later") +
                           laneIn(),
                       edit, key))
    {
        return true;
    }
    if (laneSelecting())
    {
        host_.moveSelection(by, 0, std::move(positions));
    }
    moveTo(time_ + by);
    return true;
}

bool PianoRollView::laneOperate(std::string_view op, std::string_view motion, int count)
{
    // d and y in a controller's lane take its events: a selection's, or those a motion or
    // object covers; into the register as notes go, so p puts them back.
    if (op != "operator-delete" && op != "operator-yank")
    {
        host_.refuse("In a controller's lane, d and y take its events; the transforms work on "
                     "a selection",
                     MessageKind::Information);
        return true;
    }
    // dd and yy on a ramp take it, as x does, without needing a selection (asked for 17
    // November 2026, after use).
    if (const auto ramp =
            motion == "operator-line" && !laneSelecting() ? currentRamp() : std::nullopt)
    {
        if (op == "operator-delete")
        {
            return deleteRamp(*ramp);
        }
        auto taken = shownRamps()[*ramp];
        auto& reg = host_.eventRegister();
        reg = EventRegister{};
        host_.took(Taken::Yank);
        reg.tracks.emplace_back();
        reg.span = taken.length + 1;
        taken.start = 0;
        reg.ramps.push_back({taken});
        host_.setMessage("Yanked the " + core::toString(taken.lane) + " ramp",
                         MessageKind::Information);
        return true;
    }
    const auto shown = lane();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    std::vector<std::size_t> taken;
    std::pair<core::Tick, core::Tick> span{time_, time_ + 1};
    if (motion == "visual")
    {
        taken = laneTaken();
        if (const auto s = laneSpan())
        {
            span = *s;
        }
    }
    else
    {
        std::optional<std::pair<core::Tick, core::Tick>> range;
        if (motion == "operator-line" || motion == "object-bar-contents" || motion == "object-bar")
        {
            const auto& m = meter();
            const auto bar = m.toBarBeatTick(time_).bar;
            range = std::pair{m.barStart(bar), std::min(m.barStart(bar + std::max(count, 1)),
                                                        document_.song().end())};
        }
        else if (const auto object = objectSpan(motion, count);
                 object && motion.starts_with("object-"))
        {
            range = object;
        }
        else
        {
            range = timeSpan(motion, count);
        }
        if (!range)
        {
            return true;
        }
        span = *range;
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            if (shown.shows(events[i].data) && events[i].tick >= span.first &&
                events[i].tick < span.second)
            {
                taken.push_back(i);
            }
        }
    }
    // A ramp of the lane's controller wholly in the span goes with it, without the events it
    // hides, which stay where they are; a span cutting through one is refused (decided 17
    // November 2026). Its points aren't taken as events, being made from it.
    std::vector<std::size_t> rampsTaken;
    const auto ramps = shownRamps();
    if (!isSwitchLane() && !velocityLane() && !ramps.empty())
    {
        auto times = span;
        if (motion == "visual")
        {
            const auto selection = *visual();
            times = selection.span ? *selection.span
                                   : std::pair{std::min(selection.anchor.tick, time_),
                                               std::max(selection.anchor.tick, time_) + 1};
        }
        const auto mine = [&](const core::Lane& other)
        {
            return other.kind == shown.kind && (other.kind != core::Lane::Kind::Controller ||
                                                other.controller == shown.controller);
        };
        for (std::size_t r = 0; r < ramps.size(); ++r)
        {
            if (!mine(ramps[r].lane))
            {
                continue;
            }
            const bool inside = ramps[r].start >= times.first && ramps[r].end() < times.second;
            const bool touches = ramps[r].start < times.second && ramps[r].end() >= times.first;
            if (inside)
            {
                rampsTaken.push_back(r);
            }
            else if (touches)
            {
                host_.refuse("That would cut the " + core::toString(ramps[r].lane) + " ramp at " +
                                 positionText(meter(), ramps[r].start) +
                                 ": take all of it, or , c R makes it events",
                             MessageKind::Warning);
                return true;
            }
        }
        std::erase_if(taken, [&](std::size_t i) { return core::ownedByRamp(events[i], ramps); });
        if (!rampsTaken.empty())
        {
            span = {std::min(span.first, times.first), std::max(span.second, times.second)};
        }
    }
    if (isSwitchLane() && motion == "visual")
    {
        taken = wholeRegions(taken);
    }
    else if (isSwitchLane())
    {
        // A pedal's whole regions starting in the range.
        std::vector<std::size_t> whole;
        for (const auto& region : pedalRegions(shown.controller))
        {
            if (region.start >= span.first && region.start < span.second)
            {
                std::ranges::copy(regionEvents(region), std::back_inserter(whole));
            }
        }
        std::ranges::sort(whole);
        taken = std::move(whole);
    }
    auto& reg = host_.eventRegister();
    reg = EventRegister{};
    host_.took(op == "operator-yank" ? Taken::Yank : Taken::Delete);
    auto& kept = reg.tracks.emplace_back();
    for (const auto i : taken)
    {
        auto event = events[i];
        event.tick -= span.first;
        kept.push_back(std::move(event));
    }
    reg.span = span.second - span.first;
    auto& keptRamps = reg.ramps.emplace_back();
    for (const auto r : rampsTaken)
    {
        auto ramp = ramps[r];
        ramp.start -= span.first;
        keptRamps.push_back(ramp);
    }
    const auto what =
        laneTaking(taken.size()) + (rampsTaken.empty() ? std::string{}
                                    : rampsTaken.size() == 1
                                        ? std::string{" and a ramp"}
                                        : " and " + std::to_string(rampsTaken.size()) + " ramps");
    if (op == "operator-yank")
    {
        host_.setMessage(what + " yanked", MessageKind::Information);
        return true;
    }
    if (taken.empty() && rampsTaken.empty())
    {
        host_.refuse("No events there to delete", MessageKind::Information);
        return true;
    }
    if (rampsTaken.empty())
    {
        editEvents("Delete " + what + " in " + trackName(),
                   [&](core::EventList& list)
                   {
                       for (auto it = taken.rbegin(); it != taken.rend(); ++it)
                       {
                           list.erase(*it);
                       }
                   });
        return true;
    }
    // The ramps and the events they hid go with the events taken.
    const auto id = *trackId();
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    std::vector<core::Event> gone;
    for (const auto i : taken)
    {
        gone.push_back(events[i]);
    }
    document_.edit("Delete " + what + " in " + trackName(), place(),
                   [&](core::Song& s)
                   {
                       s.updateTrackContent(
                           id,
                           [&](core::EventList& source, std::vector<core::ControllerRamp>& kept)
                           {
                               std::vector<core::ControllerRamp> removed;
                               for (auto it = rampsTaken.rbegin(); it != rampsTaken.rend(); ++it)
                               {
                                   removed.push_back(kept[*it]);
                                   kept.erase(kept.begin() + static_cast<std::ptrdiff_t>(*it));
                               }
                               core::EventList left;
                               for (const auto& event : source.all())
                               {
                                   if (core::ownedByRamp(event, removed))
                                   {
                                       continue;
                                   }
                                   if (const auto it = std::ranges::find(gone, event);
                                       it != gone.end())
                                   {
                                       gone.erase(it);
                                       continue;
                                   }
                                   left.insert(event);
                               }
                               source = std::move(left);
                           });
                   });
    refresh();
    return true;
}

std::optional<bool> PianoRollView::runLane(std::string_view command, int count)
{
    const int n = std::max(count, 1);
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    const auto shown = lane();
    const bool notes = velocityLane();
    if (command == "lane-event-next" || command == "lane-event-previous")
    {
        const auto entries = laneEntries();
        const bool next = command == "lane-event-next";
        std::ptrdiff_t at = -1;
        if (const auto index = laneNote())
        {
            const auto here = std::ranges::find(entries, *index, &LaneEntry::index);
            at = (here - entries.begin()) + (next ? n : -n);
        }
        else
        {
            const auto later =
                std::ranges::find_if(entries, [&](const LaneEntry& e) { return e.tick >= time_; });
            at = (later - entries.begin()) + (next ? n - 1 : -n);
        }
        if (at < 0 || at >= std::ssize(entries))
        {
            return false;
        }
        const auto& entry = entries[static_cast<std::size_t>(at)];
        moveTo(entry.tick);
        if (notes)
        {
            moveToPitch(entry.pitch);
        }
        return true;
    }
    if (isSwitchLane() &&
        (command == "lane-event-add" || command == "lane-event-delete" ||
         command.starts_with("lane-event-earlier") || command.starts_with("lane-event-later") ||
         command.starts_with("lane-region-")))
    {
        return editPedal(command, n);
    }
    if (command.starts_with("lane-region-"))
    {
        host_.refuse("= and - lift a pedal's region later or earlier: , c c chooses sustain",
                     MessageKind::Information);
        return true;
    }
    if (isSwitchLane() && command.starts_with("lane-value-"))
    {
        host_.refuse("A pedal's regions are down or up: , c v shows its values, to change them",
                     MessageKind::Information);
        return true;
    }
    if (command == "lane-event-add" || command == "lane-event-delete" ||
        command.starts_with("lane-event-earlier") || command.starts_with("lane-event-later"))
    {
        if (notes)
        {
            host_.refuse("A velocity belongs to its note: Escape goes back to the notes to add, "
                         "delete or move notes",
                         MessageKind::Information);
            return true;
        }
        if (command == "lane-event-add")
        {
            return addLaneEvent(time_, heldValue(time_));
        }
        if (command == "lane-event-delete")
        {
            const auto index = laneNote();
            if (!index)
            {
                host_.refuse(laneNothing(), MessageKind::Information);
                return true;
            }
            if (tempoLane())
            {
                // Not into the register, which holds a track's events (decided 8 December
                // 2026).
                const auto source = laneSource();
                LaneSource::Edit edit;
                edit.removed.push_back(*index);
                source->apply("Delete tempo " + source->text(source->point(*index)->value), edit,
                              {});
                return true;
            }
            const auto event = (*targetEvents())[*index];
            auto& reg = host_.eventRegister();
            reg = EventRegister{};
            host_.took(Taken::Delete);
            reg.tracks.emplace_back().push_back(
                {.tick = 0, .data = event.data, .muted = event.muted});
            reg.span = 1;
            LaneSource::Edit edit;
            edit.removed.push_back(*index);
            laneSource()->apply("Delete " + laneLabel() + " " +
                                    std::to_string(shown.value(event.data)) + " in " + trackName(),
                                edit, {});
            return true;
        }
        return moveLaneEvents(command, n);
    }
    const bool up = command.starts_with("lane-value-up") || command.starts_with("lane-box-up");
    const bool zero = command == "lane-value-set-zero";
    const bool set = command == "lane-value-set" || zero;
    const auto source = laneSource();
    // A step of one of what's typed, 1 BPM for the tempo, or ten coarsely.
    const int unit = source->unit();
    const int by = (command.ends_with("-coarse") ? 10 : 1) * n * (up ? 1 : -1) * unit;
    const int lowest = notes ? 1 : source->lowest();
    const int highest = source->highest();
    if (command.starts_with("lane-box-"))
    {
        // k and j size a Ctrl-v box, moving its other edge, as moves size any selection; the
        // values change with Ctrl-a and Ctrl-x, as in the notes (decided 14 November 2026,
        // after use).
        const auto selection = visual();
        if (!laneSelecting() || selection->kind != SelectionKind::Box)
        {
            host_.refuse("k and j size a Ctrl-v box: Ctrl-a and Ctrl-x change the " +
                             laneValueName(),
                         MessageKind::Information);
            return true;
        }
        const auto [anchor, edge] = selection->values.value_or(*boxValues());
        const auto bigger = shown.kind == core::Lane::Kind::PitchBend ? 64 : 1;
        const auto to = std::clamp(edge + by * bigger, lowest, highest);
        if (to == edge)
        {
            return false;
        }
        host_.setSelectionValues({anchor, to}, true);
        return true;
    }
    if (set && count == 0 && !zero && std::exchange(zeroTyped_, false) && !velocityLane())
    {
        // 0 and Enter: 0 began no count, as it's the motion to the start, so it waited.
        return runLane("lane-value-set-zero", 0);
    }
    if (set && count == 0 && !zero)
    {
        return askValue();
    }
    if (zero && velocityLane())
    {
        host_.refuse("A velocity goes from 1 to 127", MessageKind::Information);
        return true;
    }
    if (set && (count > highest / unit || count * unit < std::max(lowest, 0)))
    {
        host_.refuse(notes         ? std::string{"A velocity goes from 1 to 127"}
                     : tempoLane() ? std::string{"A tempo goes from 1 to 1000 BPM"}
                                   : "A value goes from " + std::to_string(std::max(lowest, 0)) +
                                         " to " + std::to_string(highest),
                     MessageKind::Information);
        return true;
    }
    const int typed = count * unit;
    const auto change = [&](int value) { return set ? typed : value + by; };
    if (laneSelecting())
    {
        // Every event taken, keeping their differences, or each set to the same.
        const auto taken = laneTaken();
        if (taken.empty())
        {
            host_.refuse(laneNoneThere(), MessageKind::Information);
            return true;
        }
        const auto key =
            "lane values " + std::to_string(id->value) + " " + std::to_string(laneSpan()->first);
        auto name = laneValueName();
        name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
        return setLaneValues(taken, change,
                             (set ? name + " " + source->text(typed) + " for " : name + " of ") +
                                 laneTaking(taken.size()) + laneIn(),
                             set ? std::string_view{} : std::string_view{key});
    }
    const auto index = laneNote();
    if (!index && set && !notes)
    {
        // A number and Enter on an empty spot in a controller's lane adds an event there.
        return addLaneEvent(time_, typed);
    }
    if (!index)
    {
        host_.refuse(laneNothing(), MessageKind::Information);
        return true;
    }
    const auto point = *source->point(*index);
    const auto to = std::clamp(change(point.value), lowest, highest);
    // Steps one after another on an event undo together, as the notes area's do.
    const auto key = "lane " + std::to_string(id->value) + " " + std::to_string(point.tick) + " " +
                     std::to_string(point.place);
    auto name = laneValueName();
    name.front() = static_cast<char>(std::toupper(static_cast<unsigned char>(name.front())));
    return setLaneValues(
        {*index}, change,
        tempoLane() ? "Tempo " + source->text(to)
                    : name + " " + source->text(to) + " for " +
                          (notes ? pitchNameAt(point.place, point.tick) : laneLabel()) + laneIn(),
        set ? std::string_view{} : std::string_view{key});
}

std::optional<bool> PianoRollView::run(std::string_view command, int count)
{
    // A chord object just moved keeps the cursor for its own edits, as a note it lands on would
    // otherwise take it, and gives it up at any other command.
    const bool chordEdit = command.starts_with("move-") || command.starts_with("note-lengthen") ||
                           command.starts_with("note-shorten") ||
                           command.starts_with("velocity-") || command.starts_with("note-mute") ||
                           command == "note-unmute" || command == "inspector-edit";
    if (!chordEdit)
    {
        heldChord_.reset();
    }
    if (command == "lane-go")
    {
        if (visual())
        {
            host_.refuse("gl goes into the lane from Normal mode: Escape ends the selection",
                         MessageKind::Information);
            return true;
        }
        if (!trackId())
        {
            return false;
        }
        enterLane();
        return true;
    }
    if (command == "lane-choose")
    {
        return chooseLane();
    }
    if (command == "lane-height")
    {
        if (document_.song().tracks().empty())
        {
            return false;
        }
        const auto size = laneSize();
        const auto next = size == core::LaneHeight::Rows      ? core::LaneHeight::Quarter
                          : size == core::LaneHeight::Quarter ? core::LaneHeight::Half
                                                              : core::LaneHeight::Rows;
        const std::string said = next == core::LaneHeight::Rows      ? "three rows"
                                 : next == core::LaneHeight::Quarter ? "a quarter of the view"
                                                                     : "half the view";
        // Stepping again before anything else undoes as one.
        changeTrack("Lane height for " + trackName(), "lane-height",
                    [&](core::Track& track) { track.laneHeight = next; });
        follow();
        host_.setMessage("The lane is " + said, MessageKind::Information);
        return true;
    }
    if (command == "lane-values-toggle")
    {
        if (!isPedalLane())
        {
            host_.refuse(", c v switches a pedal's lane between its regions and its values: "
                         ", c c chooses sustain or another pedal",
                         MessageKind::Information);
            return true;
        }
        pedalValues_ = !pedalValues_;
        host_.setMessage(pedalValues_ ? "The pedal's values, each event"
                                      : "The pedal's regions, where it's down",
                         MessageKind::Information);
        return true;
    }
    if (command == "lane-controller-next" || command == "lane-controller-previous")
    {
        return stepLane(command == "lane-controller-next" ? std::max(count, 1)
                                                          : -std::max(count, 1));
    }
    if (command == "ghost-next" || command == "ghost-previous")
    {
        return stepGhost(command == "ghost-next" ? std::max(count, 1) : -std::max(count, 1));
    }
    if (!inLane_)
    {
        return runNotes(command, count);
    }
    if (command == "lane-ramp")
    {
        return makeRamp();
    }
    if (command == "lane-ramp-convert")
    {
        return convertRamp();
    }
    if (!velocityLane() && !isSwitchLane())
    {
        // A ramp's points are made from it, so they're changed through it: e or Enter opens
        // it, and , c R makes them events to change one by one (decided 17 November 2026).
        const auto ramp = currentRamp();
        if (ramp && (command == "inspector-edit" ||
                     (command == "lane-value-set" && count == 0 && !zeroTyped_)))
        {
            return openRamp(*ramp, false);
        }
        if (ramp && !laneSelecting() && command == "lane-event-delete")
        {
            return deleteRamp(*ramp);
        }
        if (ramp && !laneSelecting() &&
            (command.starts_with("lane-event-earlier") || command.starts_with("lane-event-later") ||
             command.starts_with("lane-region-")))
        {
            return retimeRamp(*ramp, command, std::max(count, 1));
        }
        const bool pointEdit = command == "lane-event-add" || command == "lane-event-delete" ||
                               command.starts_with("lane-event-earlier") ||
                               command.starts_with("lane-event-later") ||
                               command.starts_with("lane-value-") || command == "cursor-first";
        if (pointEdit && (ramp || rampTaken()) && (command != "cursor-first" || count == 0))
        {
            if (command == "cursor-first")
            {
                // 0 for Enter to set 0 isn't for a ramp's point; 0 goes to the start.
                return runNotes(command, count);
            }
            zeroTyped_ = false;
            host_.refuse(tempoLane() ? "That's a tempo ramp's: e or Enter changes the ramp, , c R "
                                       "bakes it into tempo changes to edit one by one"
                                     : "That's a ramp's: e or Enter changes the ramp, , c R makes "
                                       "it events to edit one by one",
                         MessageKind::Information);
            return true;
        }
    }
    // 0 with no count, in a controller's lane, waits for Enter to set 0 rather than going to
    // the start, a number and Enter setting a value there (decided 15 November 2026, after use).
    const bool zero = std::exchange(zeroTyped_, false);
    if (command == "cursor-first" && count == 0 && !velocityLane() && !isSwitchLane())
    {
        zeroTyped_ = true;
        host_.setMessage("0: Enter sets the value to 0", MessageKind::Information);
        return true;
    }
    if (command == "lane-value-set" && zero)
    {
        zeroTyped_ = true; // for runLane to take
    }
    const auto before = std::pair{time_, pitch_};
    const bool notes = velocityLane();
    const auto done = [&]() -> std::optional<bool>
    {
        if (command.starts_with("lane-"))
        {
            return runLane(command, count);
        }
        if (command == "cursor-up" || command == "cursor-down")
        {
            return runLane(command == "cursor-up" ? "lane-box-up" : "lane-box-down", count);
        }
        if (notes && command.starts_with("cursor-nudge-"))
        {
            host_.refuse("H and L move by a nudge in the notes and a controller's lane; here h "
                         "and l go note to note",
                         MessageKind::Information);
            return true;
        }
        // In the velocity lane, h and l go note to note, as Tab does: the time between notes
        // means nothing there, and a selection grows a note at a time rather than overshooting
        // (decided 14 November 2026, after use). In a controller's or pedal's lane they move a
        // grid step, to get about quickly where events are to be added, Tab going event to
        // event and H and L a nudge (decided 16 November 2026, after use).
        if (notes && (command == "cursor-left" || command == "cursor-right"))
        {
            return runLane(command == "cursor-left" ? "lane-event-previous" : "lane-event-next",
                           count);
        }
        // Moves in time, onto a note's velocity where one starts; selecting, a move forward
        // onto the last event before where it ends, as a selection to a boundary stops short
        // of it, so v]b stays in the bar (decided 14 November 2026, after use).
        const auto from = time_;
        const auto current = laneNote();
        const auto result = runNotes(command, count);
        if (time_ > from && laneSelecting())
        {
            const auto entries = laneEntries();
            const auto at =
                current ? std::ranges::find(entries, *current, &LaneEntry::index) : entries.end();
            std::optional<LaneEntry> last;
            for (auto it = at == entries.end() ? entries.begin() : std::next(at);
                 it != entries.end() && it->tick < time_; ++it)
            {
                if (it->tick >= from)
                {
                    last = *it;
                }
            }
            if (last)
            {
                moveTo(last->tick);
                if (notes)
                {
                    moveToPitch(last->pitch);
                }
                return result;
            }
        }
        if (time_ != from)
        {
            lanePick();
        }
        return result;
    }();
    // A Ctrl-v box's moving corner goes to the value of the event the cursor moves to, so
    // the box runs from event to event, k and j adjusting it from there (decided 14 November
    // 2026, after use, where it stayed at the value the box started at); once k or j have set
    // it, it stays as set (decided 15 November 2026, after use).
    const auto selection = visual();
    if (std::pair{time_, pitch_} != before && laneSelecting() &&
        selection->kind == SelectionKind::Box && !selection->valuesSet)
    {
        if (const auto index = laneNote())
        {
            const auto value = laneSource()->point(*index)->value;
            const auto anchor = selection->values ? selection->values->first : value;
            host_.setSelectionValues({anchor, value});
        }
    }
    return done;
}

std::optional<bool> PianoRollView::runNotes(std::string_view command, int count)
{
    const bool keepsBarOffset = command == "cursor-bar-next" || command == "cursor-bar-previous" ||
                                command == "cursor-bar-next-scroll" ||
                                command == "cursor-bar-previous-scroll";
    if (!keepsBarOffset)
    {
        barOffset_.reset();
    }
    if (const auto done = runNoteMove(command, count, keepsBarOffset))
    {
        return done;
    }
    if (const auto done = runNoteJump(command, count))
    {
        return done;
    }
    if (const auto done = runChordObject(command, count))
    {
        return done;
    }
    return runNoteEdit(command, count);
}

// The notes' commands, in parts (split after a code review, November 2026), each returning
// nothing for a command that isn't its own. First the cursor's steps and the view's scrolling.
std::optional<bool> PianoRollView::runNoteMove(std::string_view command, int count,
                                               bool keepsBarOffset)
{
    const int n = std::max(count, 1);
    const auto& song = document_.song();
    const auto& m = meter();
    // Goes to a time, unless it's past the song's end, as a Vim motion fails there.
    const auto go = [&](core::Tick to)
    {
        if (to > lastTick())
        {
            return false;
        }
        moveTo(to);
        return true;
    };
    const auto scroll = [&](int by) // down if positive
    { stepPitchRows(-by, true); };

    // Moves the cursor and the view together, so the cursor stays put on screen, the view
    // keeping its length so its scale stays put too; at the song's start the view stops and
    // the cursor goes on.
    const auto scrollTo = [&](core::Tick to)
    {
        if (!viewLength_)
        {
            viewLength_ = viewEnd(viewStart_) - viewStart_;
        }
        viewStart_ = std::max<core::Tick>(viewStart_ + (to - time_), 0);
        moveTo(to);
    };

    if (command == "cursor-left" || command == "cursor-left-scroll")
    {
        auto tick = time_;
        for (int i = 0; i < n; ++i)
        {
            tick = stepLeft(tick);
        }
        if (command == "cursor-left-scroll")
        {
            scrollTo(tick);
        }
        else
        {
            moveTo(tick);
        }
    }
    else if (command == "cursor-right" || command == "cursor-right-scroll")
    {
        auto tick = time_;
        for (int i = 0; i < n && stepRight(tick) <= lastTick(); ++i)
        {
            tick = stepRight(tick);
        }
        if (command == "cursor-right-scroll")
        {
            scrollTo(tick);
        }
        else
        {
            moveTo(tick);
        }
    }
    else if (command == "cursor-bar-next-scroll" || command == "cursor-bar-previous-scroll")
    {
        // A bar on or back, keeping the cursor's place in the bar, the view moving with it.
        const auto by = command == "cursor-bar-next-scroll" ? n : -n;
        const auto offset = barOffset_.value_or(offsetInBar(m, time_));
        const auto to = sameInBar(m, time_, by, offset);
        barOffset_ = offset;
        if (to > lastTick())
        {
            return false;
        }
        scrollTo(to);
    }
    else if (keepsBarOffset)
    {
        const auto offset = barOffset_.value_or(offsetInBar(m, time_));
        const bool moved = go(sameInBar(m, time_, command == "cursor-bar-next" ? n : -n, offset));
        barOffset_ = offset;
        return moved;
    }
    else if (command == "cursor-bar-line-next")
    {
        return go(barLineAfter(m, time_, n));
    }
    else if (command == "cursor-bar-line-previous")
    {
        moveTo(barLineBefore(m, time_, n));
    }
    else if (command == "cursor-first" || command == "cursor-last")
    {
        // The start of the bar, or its last grid step.
        const auto bar = m.toBarBeatTick(time_).bar;
        const auto start = m.barStart(bar);
        const auto end = std::min(m.barStart(bar + 1), song.end());
        moveTo(command == "cursor-first"
                   ? start
                   : start + std::max<core::Tick>(end - 1 - start, 0) / gridTicks() * gridTicks());
    }
    else if (command == "go-first" || command == "go-last")
    {
        // The start or the last grid step of the track, or bar {count}.
        const auto last = m.toBarBeatTick(lastTick()).bar;
        if (count > 0)
        {
            moveTo(m.barStart(std::clamp<std::int64_t>(count, 1, last)));
        }
        else
        {
            moveTo(command == "go-first" ? 0 : gridBefore(song.end()));
        }
    }
    else if (command == "cursor-up" || command == "cursor-down")
    {
        stepPitchRows(command == "cursor-up" ? n : -n);
    }
    else if (command == "octave-up" || command == "octave-down")
    {
        moveToPitch(pitch_ + 12 * (command == "octave-up" ? n : -n));
    }
    else if (command == "cursor-up-scroll" || command == "cursor-down-scroll")
    {
        scroll(command == "cursor-down-scroll" ? n : -n);
    }
    else if (command == "scroll-page-left" || command == "scroll-page-right")
    {
        // By the view's length, as turning the page does, the cursor staying put on screen;
        // no further than the song's start or the last step.
        const auto length = viewEnd(viewStart_) - viewStart_;
        const auto by = length * (command == "scroll-page-left" ? -n : n);
        scrollTo(std::clamp<core::Tick>(time_ + by, 0, std::max(lastTick(), time_)));
    }
    else if (command.starts_with("scroll-half-") || command.starts_with("scroll-page-"))
    {
        const int rows = noteRows();
        const int page = std::max(command.starts_with("scroll-half-") ? rows / 2 : rows - 2, 1);
        scroll(n * page * (command.ends_with("down") ? 1 : -1));
    }
    else if (command == "scroll-centre")
    {
        // In time and in pitch.
        viewStart_ = std::max<core::Tick>(time_ - (viewEnd(viewStart_) - viewStart_) / 2, 0);
        turn(time_);
        centre();
    }
    else
    {
        return std::nullopt;
    }
    return true;
}

// The cursor's jumps: to what was found, a note, a chord, a mark, a section, a label or
// another track.
std::optional<bool> PianoRollView::runNoteJump(std::string_view command, int count)
{
    const int n = std::max(count, 1);
    const auto& song = document_.song();
    if (command.starts_with("cursor-find-") || command.starts_with("cursor-match-"))
    {
        // The next or previous match of a find (fE) or a search (/C1), in time and then low to
        // high, a search going round past the ends.
        const bool search = command.starts_with("cursor-match-");
        const auto query = search ? host_.searchQuery() : host_.findQuery();
        const bool forward = command.ends_with("-next");
        const auto to =
            query ? nthPlace(matchPlaces(*query), std::pair{time_, pitch_}, forward, n, search)
                  : std::nullopt;
        if (!to)
        {
            return false;
        }
        if (to->second)
        {
            host_.searchWrapped(forward);
        }
        moveTo(to->first.first);
        moveToPitch(to->first.second);
    }
    else if (command == "cursor-note-next" || command == "cursor-note-previous")
    {
        // Every note's start, in time and then low to high, landing on its pitch; and each
        // chord object's, on its lowest note, as they look and act as notes (asked for on
        // trial, 14 December 2026).
        const auto id = trackId();
        if (!id)
        {
            return false;
        }
        std::vector<std::pair<core::Tick, std::uint8_t>> starts;
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            if (const auto* note = std::get_if<core::Note>(&event.data))
            {
                starts.emplace_back(event.tick, note->pitch);
            }
        }
        const auto objects = shownChordObjects();
        const auto voicings = shownChordVoicings();
        for (std::size_t i = 0; i < objects.size(); ++i)
        {
            if (!voicings[i].empty())
            {
                starts.emplace_back(objects[i].start,
                                    static_cast<std::uint8_t>(voicings[i].front()));
            }
        }
        std::ranges::sort(starts);
        starts.erase(std::ranges::unique(starts).begin(), starts.end());
        const std::pair here{time_, pitch_};
        std::ptrdiff_t at = 0;
        if (command == "cursor-note-next")
        {
            at = std::ranges::upper_bound(starts, here) - starts.begin() + n - 1;
        }
        else
        {
            at = std::ranges::lower_bound(starts, here) - starts.begin() - n;
        }
        if (at < 0 || at >= static_cast<std::ptrdiff_t>(starts.size()))
        {
            return false;
        }
        const auto& [tick, notePitch] = starts[static_cast<std::size_t>(at)];
        moveTo(tick);
        moveToPitch(notePitch);
    }
    else if (command == "cursor-nudge-left" || command == "cursor-nudge-right")
    {
        // A nudge at a time, off the grid, to place a note or a controller's event exactly
        // (decided 15 November 2026, after use); h and l go back to the grid's steps.
        const auto to =
            std::max<core::Tick>(nudged(time_, command == "cursor-nudge-left" ? -n : n), 0);
        if (to == time_ || to > lastTick())
        {
            return false;
        }
        moveTo(to);
    }
    else if (command == "cursor-chord-up" || command == "cursor-chord-down")
    {
        // Through the chord's notes, low to high, each from its start, so its velocity can be
        // changed on its own (decided 15 November 2026); stopping at the top and bottom.
        const auto chord = chordOfCurrent();
        if (chord.size() < 2)
        {
            host_.refuse("gk and gj go through a chord's notes: no chord here",
                         MessageKind::Information);
            return true;
        }
        const auto eventRead = targetEvents();
        const auto& events = *eventRead;
        std::vector<std::pair<std::uint8_t, core::Tick>> notes;
        for (const auto i : chord)
        {
            notes.emplace_back(std::get<core::Note>(events[i].data).pitch, events[i].tick);
        }
        std::ranges::sort(notes);
        const auto here =
            std::ranges::find(notes, pitch_, &std::pair<std::uint8_t, core::Tick>::first);
        const auto at = here - notes.begin();
        const auto to = std::clamp<std::ptrdiff_t>(at + (command == "cursor-chord-up" ? n : -n), 0,
                                                   std::ssize(notes) - 1);
        if (to == at)
        {
            return false;
        }
        moveTo(notes[static_cast<std::size_t>(to)].second);
        moveToPitch(notes[static_cast<std::size_t>(to)].first);
    }
    else if (command == "cursor-chord-next" || command == "cursor-chord-previous")
    {
        // The start of a chord, on its lowest note.
        const auto starts = chordStarts();
        const auto to = command == "cursor-chord-next" ? nextOf(starts, time_, n)
                                                       : previousOf(starts, time_, n);
        if (!to)
        {
            return false;
        }
        moveTo(*to);
        std::optional<std::uint8_t> lowest;
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            if (note != nullptr && event.tick >= *to &&
                together(song, *to, event.tick, host_.chordWindow()))
            {
                lowest = std::min(lowest.value_or(note->pitch), note->pitch);
            }
        }
        moveToPitch(lowest.value_or(pitch_));
    }
    else if (command == "cursor-mark")
    {
        const auto at = host_.jumpTime();
        if (!at)
        {
            return false;
        }
        moveTo(*at);
    }
    else if (command.starts_with("cursor-join-"))
    {
        const auto id = trackId();
        if (!id)
        {
            return false;
        }
        const auto ticks = core::joinTimes(song, *id);
        const auto to =
            command.ends_with("-next") ? nextOf(ticks, time_, n) : previousOf(ticks, time_, n);
        if (!to)
        {
            return false;
        }
        moveTo(*to);
    }
    else if (command.starts_with("cursor-section-") || command.starts_with("cursor-label-"))
    {
        std::vector<core::Tick> ticks;
        if (command.starts_with("cursor-section-"))
        {
            for (std::size_t i = 0; i < song.sections().size(); ++i)
            {
                ticks.push_back(song.sectionStart(i));
            }
        }
        else
        {
            for (const auto& label : song.labels())
            {
                ticks.push_back(label.tick);
            }
        }
        const auto to =
            command.ends_with("-next") ? nextOf(ticks, time_, n) : previousOf(ticks, time_, n);
        if (!to)
        {
            return false;
        }
        moveTo(*to);
    }
    else if (command == "track-next" || command == "track-previous")
    {
        // The tracks in turn, with no conductor's here.
        const auto tracks = song.tracks().size();
        if (tracks == 0)
        {
            return false;
        }
        const auto steps = static_cast<std::size_t>(n) % tracks;
        const auto to = command == "track-next" ? (track_ + steps) % tracks
                                                : (track_ + tracks - steps) % tracks;
        chooseTrack(to);
    }
    else
    {
        return std::nullopt;
    }
    return true;
}

// The zoom and the grid, and what changes the notes.
std::optional<bool> PianoRollView::runNoteEdit(std::string_view command, int count)
{
    const int n = std::max(count, 1);
    const auto& song = document_.song();
    const auto& m = meter();
    if (command == "zoom-in" || command == "zoom-out")
    {
        // Fewer bars in view, or more.
        const auto last = static_cast<int>(kPageSizes.size()) - 1;
        zoomTo(static_cast<std::size_t>(
            std::clamp(static_cast<int>(pageSize_) + (command == "zoom-in" ? -n : n), 0, last)));
    }
    else if (command == "zoom-reset")
    {
        // The default number of bars, as whole bars, the page holding the cursor.
        pageSize_ = kDefaultPageSize;
        openedBars_.reset();
        align();
    }
    else if (command == "grid-coarser" || command == "grid-finer")
    {
        // Doubling or halving, keeping triplets, as far as the limits.
        auto to = grid();
        for (int i = 0; i < n; ++i)
        {
            const auto next = command == "grid-coarser"
                                  ? core::NoteFraction{to.numerator() * 2, to.denominator()}
                                  : core::NoteFraction{to.numerator(), to.denominator() * 2};
            if (straight(next) > kCoarsestGrid || straight(next) < kFinestGrid)
            {
                break;
            }
            to = next;
        }
        if (to == grid())
        {
            return false;
        }
        setGrid(to);
    }
    else if (command == "grid-triplets")
    {
        setGrid(isTriplet(grid()) ? straight(grid()) : grid().triplet());
    }
    else if (command == "note-add" || command == "note-add-advance")
    {
        return addNote(count, command == "note-add-advance");
    }
    else if (command == "event-delete")
    {
        return operate("operator-delete", "object-note", count);
    }
    else if (command == "put-merge" || command == "put-insert" || command == "put-ending")
    {
        return put(command == "put-insert", command == "put-ending");
    }
    else if (command == "put-merge-at-pitch" || command == "put-insert-at-pitch")
    {
        return put(command == "put-insert-at-pitch", false, true);
    }
    else if (command == "inspector-edit")
    {
        if (!noteHere("edit"))
        {
            return true;
        }
        if (editor_.openPanel(inspection(), document_, place()))
        {
            host_.startTyping();
        }
    }
    else if (command == "move-left" || command == "move-right")
    {
        // To the grid steps either side, counted from each bar line, as h and l go.
        return changeNote("Move",
                          [&](core::Event& event)
                          {
                              for (int i = 0; i < n; ++i)
                              {
                                  event.tick = command == "move-left" ? gridBefore(event.tick)
                                                                      : gridAfter(event.tick);
                              }
                              return true;
                          });
    }
    else if (command == "move-left-fine" || command == "move-right-fine")
    {
        return changeNote("Nudge",
                          [&](core::Event& event)
                          {
                              const auto to =
                                  nudged(event.tick, command == "move-left-fine" ? -n : n);
                              // A batch must refuse a start before zero, rather than change
                              // its spacing by stopping only some notes there.
                              event.tick = selecting() ? to : std::max<core::Tick>(to, 0);
                              return true;
                          });
    }
    else if (command == "move-bar-next" || command == "move-bar-previous")
    {
        // A bar on or back, at the same place in the bar.
        return changeNote("Move",
                          [&](core::Event& event)
                          {
                              event.tick =
                                  sameInBar(m, event.tick, command == "move-bar-next" ? n : -n,
                                            offsetInBar(m, event.tick));
                              return true;
                          });
    }
    else if (command.starts_with("move-up") || command.starts_with("move-down") ||
             command.starts_with("move-octave-"))
    {
        const auto step = command.starts_with("move-octave-") ? 12 : 1;
        const auto by = command.ends_with("up") ? n * step : -n * step;
        return changeNote("Move",
                          [&](core::Event& event)
                          {
                              auto& note = std::get<core::Note>(event.data);
                              const auto to = note.pitch + by;
                              if (to < 0 || to > 127)
                              {
                                  return false;
                              }
                              note.pitch = static_cast<std::uint8_t>(to);
                              return true;
                          });
    }
    else if (command == "note-lengthen" || command == "note-shorten")
    {
        // The end to the grid steps either side, never shorter than a grid step.
        const bool longer = command == "note-lengthen";
        return changeNote(longer ? "Lengthen" : "Shorten",
                          [&](core::Event& event)
                          {
                              auto& note = std::get<core::Note>(event.data);
                              auto end = event.tick + note.duration;
                              for (int i = 0; i < n; ++i)
                              {
                                  end = longer ? gridAfter(end) : gridBefore(end);
                              }
                              end = std::max(end, event.tick + gridTicks());
                              if (!longer && end >= event.tick + note.duration)
                              {
                                  host_.refuse("A note can't be shortened below a grid step",
                                               MessageKind::Warning);
                                  return false;
                              }
                              note.duration = end - event.tick;
                              return true;
                          });
    }
    else if (command == "note-lengthen-fine" || command == "note-shorten-fine")
    {
        // The end a nudge on or back, never shorter than a nudge.
        const bool longer = command == "note-lengthen-fine";
        return changeNote(
            longer ? "Lengthen" : "Shorten",
            [&](core::Event& event)
            {
                auto& note = std::get<core::Note>(event.data);
                const auto end = std::max(nudged(event.tick + note.duration, longer ? n : -n),
                                          nudged(event.tick, 1));
                if (!longer && end >= event.tick + note.duration)
                {
                    host_.refuse("A note can't be shortened below a nudge", MessageKind::Warning);
                    return false;
                }
                note.duration = end - event.tick;
                return true;
            });
    }
    else if (command == "note-mute-toggle" || command == "note-mute" || command == "note-unmute")
    {
        return muteNotes(command);
    }
    else if (command == "velocity-up" || command == "velocity-down")
    {
        // The current note's velocity, by 1 a press; steps one after another on a note undo
        // together, as the grid's do.
        const auto index = noteHere("step");
        if (!index)
        {
            return true;
        }
        const auto id = *trackId();
        auto event = (*targetEvents())[*index];
        auto& note = std::get<core::Note>(event.data);
        const auto to = static_cast<std::uint8_t>(
            std::clamp(note.velocity + (command == "velocity-up" ? n : -n), 1, 127));
        if (to == note.velocity)
        {
            return false;
        }
        const auto key = "velocity " + std::to_string(id.value) + " " + std::to_string(event.tick) +
                         " " + std::to_string(note.pitch);
        const auto title = "Velocity " + std::to_string(to) + " for " +
                           pitchNameAt(note.pitch, event.tick) + " in " + trackName();
        note.velocity = to;
        editEvents(
            title,
            [&](core::EventList& events)
            {
                events.erase(*index);
                events.insert(event);
            },
            key);
    }
    else if (command.starts_with("default-length-"))
    {
        // The length menu on , n (decided 7 December 2026): a plain length by its denominator,
        // dotted or a triplet from the length now (the grid's while it follows the grid), one
        // in place of the other, or following the grid again.
        const auto tracks = song.tracks();
        if (tracks.empty())
            return false;
        const auto& track = *tracks[std::min(track_, tracks.size() - 1)];
        const auto now = track.noteLength.value_or(grid());
        const bool dotted = now.numerator() % 3 == 0;
        const auto plain =
            dotted ? core::NoteFraction{now.numerator() / 3 * 2, now.denominator()} : straight(now);
        const auto which = command.substr(std::string_view{"default-length-"}.size());
        if (which == "grid")
            setDefaultLength(std::nullopt);
        else if (which == "dotted")
            setDefaultLength(dotted ? plain : plain.dotted());
        else if (which == "triplet")
            setDefaultLength(isTriplet(now) ? plain : plain.triplet());
        else
        {
            int denominator = 0;
            std::from_chars(which.data(), which.data() + which.size(), denominator);
            if (denominator <= 0)
                return std::nullopt;
            setDefaultLength(core::NoteFraction{1, denominator});
        }
    }
    else if (command == "default-note-set")
    {
        // The current note's length and velocity, or the current chord object's, as the track's
        // default note.
        const auto object = currentChordObject();
        const auto index = currentNote();
        if (!object && !index)
        {
            host_.refuse("No note here to take as the default", MessageKind::Warning);
            return true;
        }
        core::Note note;
        if (object)
        {
            const auto& chosen = shownChordObjects()[*object];
            note.duration = chosen.length;
            note.velocity = static_cast<std::uint8_t>(chosen.velocity);
        }
        else
        {
            note = std::get<core::Note>((*targetEvents())[*index].data);
        }
        const auto length =
            core::NoteFraction{std::max<core::Tick>(note.duration, 1), song.ppqn().whole()};
        changeTrack("Default note " + core::toString(length) + " v" +
                        std::to_string(note.velocity) + " in " + trackName(),
                    {},
                    [&](core::Track& track)
                    {
                        track.noteLength = length;
                        track.noteVelocity = note.velocity;
                    });
        host_.setMessage("Default note: " + core::toString(length) + ", velocity " +
                             std::to_string(note.velocity),
                         MessageKind::Information);
    }
    else
    {
        return std::nullopt;
    }
    return true;
}

std::optional<CommandResult> PianoRollView::runLine(std::string_view command,
                                                    std::string_view arguments)
{
    if (command == "lane")
    {
        if (!trackId())
        {
            return CommandResult::error("No track to show a lane on");
        }
        if (arguments.empty())
        {
            return CommandResult{.message = "Lane " + laneTitle(lane())};
        }
        const auto shown = core::parseLane(arguments);
        if (!shown)
        {
            return CommandResult::error(
                "A lane is velocity, a controller such as cc74, bend or pressure");
        }
        showLane(*shown);
        return CommandResult{.changed = true, .message = "Lane " + laneTitle(*shown)};
    }
    if (command != "grid" && command != "len")
    {
        return std::nullopt;
    }
    const auto tracks = document_.song().tracks();
    if (tracks.empty())
    {
        return CommandResult::error("There's no track");
    }
    const auto& track = *tracks[std::min(track_, tracks.size() - 1)];
    if (arguments.empty())
    {
        return CommandResult{false,
                             command == "grid" ? "Grid " + core::toString(track.grid)
                                               : "Default note " + noteText(track),
                             false};
    }
    if (command == "len" && arguments == "grid")
    {
        changeTrack("Default length grid in " + trackName(), {},
                    [](core::Track& t) { t.noteLength.reset(); });
        return CommandResult{true};
    }
    const auto length = core::parseNoteFraction(arguments);
    if (!length)
    {
        return CommandResult::error(std::string{arguments} +
                                    " isn't a note length, such as 1/16, 1/8. or 1/8t");
    }
    if (command == "grid")
    {
        if (straight(*length) > kCoarsestGrid || straight(*length) < kFinestGrid)
        {
            return CommandResult::error("The grid can be from 1/64 to 1/1");
        }
        setGrid(*length);
    }
    else
    {
        changeTrack("Default length " + core::toString(*length) + " in " + trackName(), {},
                    [&](core::Track& t) { t.noteLength = *length; });
    }
    return CommandResult{true};
}

bool PianoRollView::operate(std::string_view op, std::string_view motion, int count)
{
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    if (inLane_ && tempoLane())
    {
        // The register holds a track's events, not the conductor's tempo (decided 8 December
        // 2026; copying tempo changes is an idea for later, in schedule.md).
        host_.refuse("In the tempo lane, x deletes a tempo change; d, y and the transforms "
                     "take a track's events",
                     MessageKind::Information);
        return true;
    }
    if (inLane_ && !velocityLane())
    {
        return laneOperate(op, motion, count);
    }
    if (inLane_)
    {
        // A velocity belongs to its note, so there's nothing in its lane to delete or yank.
        host_.refuse("Velocities change in the lane rather than going: Escape goes back to the "
                     "notes",
                     MessageKind::Information);
        return true;
    }
    // dd and yy on a chord object take it, as x does, as they do a ramp.
    if (const auto object =
            motion == "operator-line" && !selecting() ? currentChordObject() : std::nullopt)
    {
        return takeChordObject(*object, op == "operator-delete");
    }
    if (const auto done = operateOnChordObject(op, motion))
    {
        return *done;
    }
    if (motion == "operator-line" || motion == "object-bar-contents" || motion == "object-bar")
    {
        return operateOnBars(op, count, motion == "object-bar");
    }
    if (motion == "visual" || motion == "visual-time")
    {
        // A selection: its notes, put at the cursor's time rather than a bar's; with D its
        // time too, every event there, the gap closing as far as the section's end.
        const auto span = selected();
        if (!span)
        {
            return false;
        }
        const auto [from, to] = *span;
        if (motion == "visual")
        {
            std::vector<std::size_t> taken;
            const auto eventRead = targetEvents();
            const auto& events = *eventRead;
            for (const auto i : notesIn(from, to))
            {
                if (takes(events[i].tick, std::get<core::Note>(events[i].data).pitch))
                {
                    taken.push_back(i);
                }
            }
            return operateOn(op, taken, from, to - from, chordObjectsIn(from, to, true));
        }
        if (selectedPitches())
        {
            host_.refuse("D takes time out of the whole track, not some of its pitches; v "
                         "selects every pitch",
                         MessageKind::Information);
            return true;
        }
        const auto& song = document_.song();
        const auto end = std::min(to, sectionEndAt(song, from));
        if (const auto cut = rampCut(song, track_, track_, from, end))
        {
            host_.refuse(rampCutText(song, *cut));
            return true;
        }
        if (const auto take = editedTake())
        {
            host_.refuse(takeEditRefusal(song, *take), MessageKind::Information);
            return true;
        }
        document_.edit("Delete " + *selectionStatus() + ", closing the gap", place(),
                       [&](core::Song& s)
                       { host_.eventRegister() = rippleDelete(s, track_, track_, from, end); });
        host_.took(Taken::Delete);
        refresh();
        moveTo(from);
        return true;
    }
    if (motion == "object-track" || motion == "object-song")
    {
        // it, and ie, the song as far as this track goes: the track's notes, from the start, taken
        // as bars.
        const auto end = document_.song().end();
        const bool done = operateOn(op, notesIn(0, end), 0, end, chordObjectsIn(0, end));
        host_.eventRegister().bars = true;
        return done;
    }
    if (isSectionObject(motion))
    {
        // is: this section's notes and as many sections' after it as the count says less one,
        // taken as bars.
        const auto range = sectionsFrom(document_.song(), time_, count);
        const bool done = operateOn(op, notesIn(range.from, range.to), range.from,
                                    range.to - range.from, chordObjectsIn(range.from, range.to));
        host_.eventRegister().bars = true;
        return done;
    }
    if (motion == "object-chord")
    {
        const auto chord = chordHere(count);
        if (chord.empty())
        {
            return true;
        }
        const auto eventRead = targetEvents();
        const auto& events = *eventRead;
        core::Tick end = 0;
        for (const auto i : chord)
        {
            end = std::max(end, events[i].tick + std::get<core::Note>(events[i].data).duration);
        }
        const auto from = events[chord.front()].tick;
        return operateOn(op, chord, from, std::max<core::Tick>(end - from, 1));
    }
    if (motion == "object-note")
    {
        // in, x, Y: the current note (a count waits, as o's does).
        const auto index = noteHere(op == "operator-yank" ? "yank" : "delete");
        if (!index)
        {
            return true;
        }
        const auto eventRead = targetEvents();
        const auto& event = (*eventRead)[*index];
        return operateOn(op, {*index}, event.tick,
                         std::max<core::Tick>(std::get<core::Note>(event.data).duration, 1));
    }
    if (acrossPitches(motion))
    {
        return true;
    }
    const auto span = motion == "object-beat" ? objectSpan(motion, count) : timeSpan(motion, count);
    return span && operateOn(op, notesIn(span->first, span->second), span->first,
                             span->second - span->first, chordObjectsIn(span->first, span->second));
}

bool PianoRollView::acrossPitches(std::string_view motion) const
{
    const bool across = motion == "cursor-up" || motion == "cursor-down" || motion == "octave-up" ||
                        motion == "octave-down";
    if (across)
    {
        host_.refuse("Ranges across pitches come with Visual mode", MessageKind::Information);
    }
    return across;
}

std::optional<std::pair<core::Tick, core::Tick>> PianoRollView::timeSpan(std::string_view motion,
                                                                         int count)
{
    // Where the motion goes in time, without moving the cursor or the view.
    const auto time = time_;
    const auto pitch = pitch_;
    const auto top = topPitch_;
    const auto start = viewStart_;
    const auto length = viewLength_;
    const auto moved = run(motion, count);
    const auto landed = time_;
    const auto landedPitch = pitch_;
    time_ = time;
    pitch_ = pitch;
    topPitch_ = top;
    viewStart_ = start;
    viewLength_ = length;
    if (!moved || !*moved)
    {
        return std::nullopt;
    }
    // From the cursor up to where it lands, as Vim's character motions go; with G and gg, the
    // grid step landed on too.
    const bool inclusive = motion == "go-first" || motion == "go-last" || motion == "cursor-last";
    const auto from = std::min(time, landed);
    auto to = std::max(time, landed);
    if (inclusive)
    {
        to = gridAfter(to);
    }
    // A find takes the note it finds too, to its end, as Vim's f does the character (dfE).
    if (motion == "cursor-find-next")
    {
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            if (note != nullptr && event.tick == landed && note->pitch == landedPitch)
            {
                to = std::max(to, landed + note->duration);
            }
        }
    }
    if (from == to)
    {
        return std::nullopt;
    }
    return std::pair{from, to};
}

std::optional<OperatorTarget> PianoRollView::target(std::string_view motion, int count)
{
    // The notes a range or object takes, at every pitch, and with them the controllers there,
    // which follow quantised notes as pedals do; only the notes move otherwise.
    const auto id = trackId();
    if (!id || acrossPitches(motion))
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    OperatorTarget result{.parts = {{*editTarget(), {}}}, .what = {}, .notesOnly = true};
    auto& taken = result.parts.front().events;
    if (motion == "visual" && laneSelecting() && tempoLane())
    {
        host_.refuse("The transforms take a track's events, not the conductor's tempo",
                     MessageKind::Information);
        return std::nullopt;
    }
    if (motion == "visual" && laneSelecting())
    {
        taken = laneTaken();
        if (taken.empty())
        {
            host_.refuse(velocityLane() ? "No notes there" : "No events there",
                         MessageKind::Information);
            return std::nullopt;
        }
        result.what = laneTaking(taken.size()) + " in " + trackName();
        result.notesOnly = velocityLane();
        result.span = laneSpan();
        if (!velocityLane() && laneRange() && result.span)
        {
            // The last value lasts as long as the gap before it, so evenly spaced points
            // reverse where they are, but not past the lane's next event or its bar's end
            // (decided 18 November 2026, after trial).
            const auto last = result.span->second - 1;
            const auto& m = meter();
            core::Tick end = m.barStart(m.toBarBeatTick(last).bar + 1);
            std::optional<core::Tick> before;
            for (const auto& entry : laneEntries())
            {
                if (entry.tick > last)
                {
                    end = std::min(end, entry.tick);
                }
                else if (entry.tick < last && entry.tick >= result.span->first)
                {
                    before = std::max(before.value_or(entry.tick), entry.tick);
                }
            }
            if (before)
            {
                end = std::min(end, last + (last - *before));
            }
            result.heldEnd = end;
        }
        return result;
    }
    // On a chord object, ac and ic both give the transforms the object, whose notes it makes.
    if ((motion == "object-chord" || motion == "object-chord-object") && !inLane_)
    {
        if (const auto index = currentChordObject())
        {
            const auto objects = shownChordObjects();
            result.parts.front().chords.push_back(*index);
            result.what = "the " +
                          core::chordText(objects[*index].chord, chordKeyAt(objects[*index].start),
                                          host_.ownChords()) +
                          " in " + trackName();
            return result;
        }
        if (motion == "object-chord-object")
        {
            host_.refuse("No chord object here", MessageKind::Warning);
            return std::nullopt;
        }
    }
    if (motion == "object-chord")
    {
        taken = chordHere(count);
        if (taken.empty())
        {
            return std::nullopt;
        }
        result.what = std::to_string(taken.size()) + " notes in " + trackName();
        if (taken.size() == 1)
        {
            result.what = pitchNameAt(std::get<core::Note>(events[taken.front()].data).pitch,
                                      events[taken.front()].tick) +
                          " in " + trackName();
        }
        return result;
    }
    if (motion == "object-note")
    {
        const auto index = noteHere("change");
        if (!index)
        {
            return std::nullopt;
        }
        taken.push_back(*index);
        result.what =
            pitchNameAt(std::get<core::Note>(events[*index].data).pitch, events[*index].tick) +
            " in " + trackName();
        return result;
    }
    std::optional<std::pair<core::Tick, core::Tick>> span;
    if (motion == "operator-line" || motion == "object-bar-contents" || motion == "object-bar")
    {
        const auto& m = meter();
        const auto bar = m.toBarBeatTick(time_).bar;
        span =
            std::pair{m.barStart(bar), std::min(m.barStart(bar + std::max(count, 1)), song.end())};
    }
    else if (motion == "object-track" || motion == "object-song")
    {
        span = std::pair{core::Tick{0}, song.end()};
    }
    else if (motion == "object-beat")
    {
        span = objectSpan(motion, count);
    }
    else if (motion == "visual")
    {
        span = selected();
    }
    else if (isSectionObject(motion))
    {
        // is, and as, which is is to the operators that don't take time out.
        const auto range = sectionsFrom(song, time_, count);
        span = std::pair{range.from, range.to};
    }
    else
    {
        span = timeSpan(motion, count);
    }
    if (!span)
    {
        return std::nullopt;
    }
    std::size_t notes = 0;
    std::optional<std::size_t> only;
    const auto pitches = motion == "visual" ? selectedPitches() : std::nullopt;
    const auto selection = visual();
    const bool moved = motion == "visual" && selection && selection->movedNotes;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        // With V, only the notes at its pitches, not the controllers with them.
        const auto* note = std::get_if<core::Note>(&events[i].data);
        if ((pitches || moved) && (note == nullptr || !takes(events[i].tick, note->pitch)))
        {
            continue;
        }
        if (events[i].tick >= span->first && events[i].tick < span->second)
        {
            taken.push_back(i);
            if (events[i].isNote())
            {
                ++notes;
                only = i;
            }
        }
    }
    // The chord objects starting there, in a box those whose lowest note it holds, as the
    // range operators take them.
    auto& chords = result.parts.front().chords;
    if (!inLane_)
    {
        chords = chordObjectsIn(span->first, span->second, motion == "visual");
    }
    // A controller lane can contain useful data on a track with no notes at all; so can the
    // notes, for remapping a range's program changes, which the workspace sorts out.
    if (notes == 0 && chords.empty() && (velocityLane() || taken.empty()))
    {
        host_.refuse("No notes there", MessageKind::Information);
        return std::nullopt;
    }
    result.noNotes = notes == 0 && chords.empty() && !inLane_;
    std::string what;
    if (notes > 0 || chords.empty())
    {
        what = notes == 0 ? laneTaking(taken.size())
               : notes == 1
                   ? pitchNameAt(std::get<core::Note>(events[*only].data).pitch, events[*only].tick)
                   : std::to_string(notes) + " notes";
    }
    if (!chords.empty())
    {
        const auto objects = shownChordObjects();
        const auto& first = objects[chords.front()];
        what += (what.empty() ? "" : " and ") +
                (chords.size() == 1 ? "the " + core::chordText(first.chord, chordKeyAt(first.start),
                                                               host_.ownChords())
                                    : std::to_string(chords.size()) + " chord objects");
    }
    result.what = what + " in " + trackName();
    return result;
}

std::vector<std::size_t> PianoRollView::notesIn(core::Tick from, core::Tick to) const
{
    std::vector<std::size_t> notes;
    const auto eventRead = targetEvents();
    const auto& events = *eventRead;
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        if (events[i].isNote() && events[i].tick >= from && events[i].tick < to)
        {
            notes.push_back(i);
        }
    }
    return notes;
}

bool PianoRollView::operateOnBars(std::string_view op, int count, bool time)
{
    // The cursor's bar and as many after it as the count says less one: its notes, or as time
    // (ab) all the track's events there, controllers too, since what moves stays together;
    // deleted, the gap closes as far as the section's end. Taken as bars either way.
    const auto& song = document_.song();
    const auto& m = meter();
    const auto bar = m.toBarBeatTick(time_).bar;
    const auto from = m.barStart(bar);
    auto to = std::min(m.barStart(bar + std::max(count, 1)), song.end());
    if (!time)
    {
        const bool done =
            operateOn(op, notesIn(from, to), from, to - from, chordObjectsIn(from, to));
        host_.eventRegister().bars = true;
        return done;
    }
    // On a take, its events in the bars are yanked, but deleting them as time would move the
    // song's time, which isn't done from a take.
    if (const auto take = editedTake())
    {
        if (op != "operator-yank")
        {
            host_.refuse(takeEditRefusal(song, *take), MessageKind::Information);
            return true;
        }
        auto& reg = host_.eventRegister();
        reg = EventRegister{};
        host_.took(Taken::Yank);
        auto& taken = reg.tracks.emplace_back();
        for (const auto events = targetEvents(); auto event : events->startingIn(from, to))
        {
            event.tick -= from;
            taken.push_back(event);
        }
        reg.span = to - from;
        reg.bars = true;
        auto what = barsText(m, from, to);
        what[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])));
        host_.setMessage(what + " yanked (" + eventCount(taken.size()) + ")",
                         MessageKind::Information);
        return true;
    }
    if (const auto cut =
            rampCut(song, track_, track_, from,
                    op == "operator-yank" ? to : std::min(to, sectionEndAt(song, from))))
    {
        host_.refuse(rampCutText(song, *cut));
        return true;
    }
    if (op == "operator-yank")
    {
        host_.eventRegister() = takeEvents(song, track_, track_, from, to);
        host_.eventRegister().bars = true;
        host_.took(Taken::Yank);
        auto what = barsText(m, from, to);
        what[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(what[0])));
        host_.setMessage(what + " yanked (" +
                             eventCount(host_.eventRegister().tracks.front().size()) + ")",
                         MessageKind::Information);
        return true;
    }
    to = std::min(to, sectionEndAt(song, from));
    document_.edit("Delete " + barsText(m, from, to) + " in " + trackName() + ", closing the gap",
                   place(),
                   [&](core::Song& s)
                   {
                       host_.eventRegister() = rippleDelete(s, track_, track_, from, to);
                       host_.eventRegister().bars = true;
                   });
    host_.took(Taken::Delete);
    refresh();
    moveTo(from);
    return true;
}

std::optional<std::string> PianoRollView::describeRange(std::string_view op,
                                                        std::string_view motion) const
{
    // The notes a range takes, at every pitch; a bar as time takes every event there.
    if (motion == "operator-line" || motion == "object-bar-contents")
    {
        return "this bar's notes";
    }
    if (motion == "object-bar")
    {
        // As time only for d and y; to the others it's ib.
        if (op != "operator-delete" && op != "operator-yank")
        {
            return std::nullopt;
        }
        return op == "operator-delete" ? "this bar, closing the gap"
                                       : "this bar as time, controllers too";
    }
    if (motion == "object-note")
    {
        return "this note";
    }
    if (motion == "object-chord")
    {
        return "this chord";
    }
    if (motion == "object-chord-object")
    {
        return "this chord object";
    }
    if (motion == "object-track")
    {
        return "this track's notes";
    }
    if (motion == "object-song")
    {
        return "the whole song, this track's notes";
    }
    if (motion == "object-section-contents")
    {
        return "this section's notes";
    }
    if (motion == "object-section")
    {
        return sectionDescription(op);
    }
    if (motion == "cursor-right")
    {
        return "to the next grid step";
    }
    if (motion == "cursor-left")
    {
        return "from the grid step before";
    }
    return describeTimeRange(motion);
}

Inspection PianoRollView::inspection() const
{
    // The current note, or on an empty spot the cursor's position and pitch; in a
    // controller's lane, its event there, or the position.
    const auto& song = document_.song();
    const auto& m = meter();
    if (inLane_ && isSwitchLane())
    {
        // A pedal's region: where it's pressed and lifted, and how long it's down.
        Inspection result;
        const auto shown = lane();
        result.kind = "Pedal";
        const auto regions = pedalRegions(shown.controller);
        const auto index = laneNote();
        const auto region = std::ranges::find(regions, index, [](const core::PedalRegion& r)
                                              { return std::optional{r.index}; });
        if (!index || region == regions.end())
        {
            result.kind = "Pedal up";
            result.fields.push_back({"Position", positionText(m, time_)});
            result.fields.push_back({"Controller", laneTitle(shown)});
            return result;
        }
        result.fields.push_back({"Position", positionText(m, region->start)});
        result.fields.push_back({"Ends", positionText(m, region->end)});
        result.fields.push_back({"Controller", laneTitle(shown)});
        return result;
    }
    if (const auto drafted = draftRamp())
    {
        return rampInspection(*drafted);
    }
    if (const auto ramp = currentRamp())
    {
        return rampInspection(laneRamps()[*ramp]);
    }
    if (inLane_ && !velocityLane())
    {
        Inspection result;
        const auto shown = lane();
        const auto index = laneNote();
        const bool tempo = tempoLane();
        result.kind = !index && tempo                              ? "No tempo change"
                      : !index                                     ? "No event"
                      : tempo                                      ? "Tempo"
                      : shown.kind == core::Lane::Kind::Controller ? "CC"
                      : shown.kind == core::Lane::Kind::PitchBend  ? "Bend"
                                                                   : "Pressure";
        result.fields.push_back({"Position", positionText(m, time_)});
        // Between events, the value held there from the last before, as it sounds (decided
        // 15 November 2026, after use).
        const auto source = laneSource();
        const auto held = index ? std::optional{source->point(*index)->value} : priorValue(time_);
        if (!held)
        {
            return result;
        }
        const auto value = source->text(*held);
        if (tempo)
        {
            // The tempo there, as it plays, the song's (decided 8 December 2026).
            result.fields.push_back({"BPM", value});
        }
        else if (shown.kind == core::Lane::Kind::Controller)
        {
            result.fields.push_back({"Controller", laneTitle(shown)});
            result.fields.push_back({"Value", value});
        }
        else
        {
            result.fields.push_back({result.kind, value});
        }
        return result;
    }
    Inspection result;
    if (const auto object = chordDraft_ ? std::optional{chordDraft_->index} : currentChordObject();
        object && *object < shownChordObjects().size())
    {
        const auto objects = shownChordObjects();
        const auto voicings = shownChordVoicings();
        const auto& chosen = objects[*object];
        return chordObjectInspection(chosen, voicings[*object], m, song.ppqn(),
                                     chordKeyAt(chosen.start), keyAt(chosen.start),
                                     host_.ownChords());
    }
    if (const auto index = currentNote())
    {
        const auto eventRead = targetEvents();
        const auto& event = (*eventRead)[*index];
        result.fields.push_back({"Position", positionText(m, event.tick)});
        addNoteFields(result, song, m, event.tick, std::get<core::Note>(event.data),
                      keyAt(event.tick));
        result.muted = event.muted;
        addDrumField(result, *song.track(*trackId()), std::get<core::Note>(event.data).pitch);
        markEditable(result);
        addMusicalTiming(result, event, m, host_.timingUnit(grid()));
        return result;
    }
    result.kind = "No note";
    result.fields.push_back({"Position", positionText(m, time_)});
    result.fields.push_back({"Pitch", pitchText(pitch_, keyAt(time_))});
    if (const auto id = trackId())
        addDrumField(result, *song.track(*id), pitch_);
    return result;
}

void PianoRollView::addRuler(Region& ruler, const TimeScale& scale, const Page& p) const
{
    const auto& song = document_.song();
    const auto& m = meter();
    const int h = cell_.height;
    const int lineWidth = hairline(cell_);
    const int width = ruler.bounds.width;
    const auto inView = [&](core::Tick tick) { return tick >= p.start && tick < p.end; };

    // The top row: each section a block across its span, neighbours in two shades as on the
    // arrangement's strip, named in the colour of its line from where it shows, so the name of a
    // section begun before the view stays at the left edge. Then the labels by name, one at a
    // section's start after the section's name ("Verse · fix the fill"). A name stops short of
    // the next. The names are drawn straight on the blocks, without a background of their own,
    // which would stand taller than the block.
    const int inset = std::max(h / 10, 1);
    const auto shade = [&](std::size_t section)
    { return section % 2 == 0 ? Role::Panel : Role::Bar; };
    struct Name
    {
        int x = 0;     // its line
        int right = 0; // as far as it can run: its section's end, for a section's name
        std::u32string text;
        Style style;
        std::u32string label = {}; // at a section's start, after its name
    };
    std::vector<Name> names;
    for (std::size_t i = 0; i < song.sections().size(); ++i)
    {
        const auto start = song.sectionStart(i);
        const auto finish = song.sectionStart(i + 1);
        if (finish <= p.start || start >= p.end)
        {
            continue;
        }
        const int x0 = start > p.start ? scale.toX(start) + lineWidth : 0;
        const int x1 = scale.toX(std::min(finish, p.end));
        if (x1 <= x0)
        {
            continue;
        }
        ruler.under.push_back({{x0, inset, x1 - x0, h - 2 * inset}, shade(i), 255});
        const auto labels = song.labels();
        const auto label = std::ranges::find(labels, start, &core::Label::tick);
        names.push_back({x0 - lineWidth,
                         x1,
                         decodeUtf8(song.sections()[i]->name()),
                         {Role::Label, Role::Background, kBold},
                         label != labels.end() && start >= p.start ? decodeUtf8(label->name)
                                                                   : std::u32string{}});
    }
    for (const auto& label : song.labels())
    {
        const auto section = song.sectionAt(label.tick);
        if (inView(label.tick) && label.tick != song.sectionStart(section))
        {
            names.push_back({scale.toX(label.tick),
                             width,
                             decodeUtf8(label.name),
                             {Role::Label, Role::Background, kPlain}});
        }
    }
    std::ranges::stable_sort(names, {}, &Name::x);
    for (std::size_t i = 0; i < names.size(); ++i)
    {
        auto& name = names[i];
        const int textX = name.x + 2 * lineWidth;
        int right = name.right;
        if (i + 1 < names.size())
        {
            right = std::min(right, names[i + 1].x);
        }
        const auto own = name.text.size(); // the section's name, before a label's
        if (!name.label.empty())
        {
            name.text += U" \u00B7 " + name.label;
        }
        const int room = (right - textX) / cell_.width;
        if (static_cast<int>(name.text.size()) > room)
        {
            if (room < kMinSegmentCharacters + 1)
            {
                continue;
            }
            name.text.resize(static_cast<std::size_t>(room - 1));
            name.text += U'\u2026';
        }
        // A label after a section's name in a plain face, as labels are.
        const auto bold = std::min(own, name.text.size());
        ruler.text.push_back({textX, 0, name.text.substr(0, bold), name.style});
        if (bold < name.text.size())
        {
            ruler.text.push_back({textX + static_cast<int>(bold) * cell_.width,
                                  0,
                                  name.text.substr(bold),
                                  {Role::Label, Role::Background, kPlain}});
        }
    }

    // The second row, a row of their own (decided November 2026, as they and the names ran
    // into each other in one): the play-from marker, and the marks (ma) on this track or the
    // conductor, each its letter; one with a pitch is a dot at it too, among the notes. Marks at
    // one time go in the order of their dots from the top, those without one first.
    std::vector<RowSign> signs;
    if (const auto* player = host_.player(); player != nullptr && inView(player->marker()))
    {
        signs.push_back({scale.toX(player->marker()), h, U'\u25B6', Role::Accent, {}, false});
    }
    std::vector<const core::Mark*> marks;
    for (const auto& mark : song.marks())
    {
        if ((!mark.track || mark.track == trackId()) && inView(mark.tick))
        {
            marks.push_back(&mark);
        }
    }
    const auto height = [](const core::Mark* mark)
    { return mark->track && mark->pitch != core::Mark::kNoPitch ? -mark->pitch : -128; };
    std::ranges::sort(marks, [&](const core::Mark* a, const core::Mark* b)
                      { return std::pair{a->tick, height(a)} < std::pair{b->tick, height(b)}; });
    for (const auto* mark : marks)
    {
        signs.push_back({scale.toX(mark->tick) + 2 * lineWidth,
                         h,
                         static_cast<char32_t>(mark->letter),
                         Role::Text,
                         {},
                         true,
                         {},
                         true});
    }
    // The track's own program changes, each with its number, since they explain why a passage
    // sounds different. Its setup isn't an event in the song, so has no place here. As played:
    // one a join doesn't play is dim, and one it adds, at the join, isn't shown but in the
    // join inspector (decided 2 December 2026).
    const auto* played = performedEvents();
    const auto programAt = [&](core::Tick tick) -> std::optional<int>
    {
        if (played == nullptr)
            return std::nullopt;
        for (const auto& event : played->startingIn(tick, tick + 1))
        {
            if (const auto* program = std::get_if<core::ProgramChange>(&event.data))
                return program->program;
        }
        return std::nullopt;
    };
    if (const auto track = trackId())
    {
        for (const auto events = targetEvents(); const auto& event : events->all())
        {
            if (const auto* program = std::get_if<core::ProgramChange>(&event.data);
                program != nullptr && inView(event.tick))
            {
                const bool heard = played == nullptr || programAt(event.tick) == program->program;
                signs.push_back({scale.toX(event.tick) + 2 * lineWidth, h, U'◆',
                                 heard ? Role::EventSign : Role::Dim,
                                 decodeUtf8(std::to_string(program->program))});
            }
        }
    }
    // The join inspector's program: what it is at the join, as the rule chosen makes it, as
    // briefly as the other program signs, so it fits before the next. A program change the
    // join sends is a sign, lit; where it sends none, the program playing on is in brackets,
    // without one (decided 2 December 2026).
    if (joinInspector_ && joinInspector_->focused() &&
        joinInspector_->focused()->stream.kind == core::JoinStream::Kind::Program)
    {
        const auto& place = joinInspector_->place();
        const auto& item = *joinInspector_->focused();
        const auto at = song.sectionStart(place.section) + place.join.at;
        const auto value = item.rule == core::JoinRule::Carry     ? item.carried
                           : item.rule == core::JoinRule::AtEntry ? item.entry
                                                                  : item.next;
        const auto words = item.rule == core::JoinRule::Carry     ? " carried"
                           : item.rule == core::JoinRule::AtEntry ? " at entry"
                                                                  : " next";
        if (value && inView(at))
        {
            const auto text = std::to_string(*value) + words;
            const int x = scale.toX(at) + 2 * lineWidth;
            if (programAt(at) == value)
                signs.push_back({x, h, U'◆', Role::Accent, decodeUtf8(text)});
            else
                signs.push_back({x, h, U'\0', Role::Dim, {}, true, decodeUtf8("(" + text + ")")});
        }
    }
    // The track's meters, in whose bars the view counts: each change, and at the left the one
    // in force there, so every bar's meter shows without counting lines (decided 13 November
    // 2026); after the other signs at their place, being for the whole bar.
    const auto meterSign = [&](core::Tick tick, core::TimeSignature signature)
    {
        signs.push_back({scale.toX(tick) + 2 * lineWidth,
                         h,
                         U'\0',
                         Role::Dim,
                         {},
                         true,
                         decodeUtf8(std::to_string(signature.numerator) + "/" +
                                    std::to_string(signature.denominator))});
    };
    const auto changes = m.changes();
    if (std::ranges::find(changes, p.start, &core::MeterChange::tick) == changes.end())
    {
        meterSign(p.start, m.signatureAt(p.start));
    }
    for (const auto& change : changes)
    {
        if (inView(change.tick))
        {
            meterSign(change.tick, change.signature);
        }
    }
    addRowSigns(ruler, std::move(signs), cell_);

    // The tempo strip, while it shows, after the marks.
    const int tempo = tempoRows();
    if (tempo > 0)
    {
        addTempoStrip(
            ruler, song.tempo(), song.tempoRamps(), p.start, p.end, 2 * h, tempo,
            [&](core::Tick tick) { return scale.toX(tick); }, cell_);
    }

    // The keys, where the song has any.
    const int keys = keyRows();
    if (keys > 0)
    {
        addKeyStrip(
            ruler, song, p.start, p.end, (2 + tempo) * h,
            [&](core::Tick tick) { return scale.toX(tick); }, cell_);
    }

    // The track's chords, while the chord-name lane shows.
    const int chords = pane_ ? 0 : chordRows(); // a pane draws its own
    if (chords > 0)
    {
        const auto track = trackId();
        addChordStrip(
            ruler, track ? host_.laneChords(*track) : std::span<const core::LaneChord>{}, song,
            track, p.start, p.end, (2 + tempo + keys) * h,
            [&](core::Tick tick) { return scale.toX(tick); }, cell_, host_.ownChords(), false,
            host_.guessed(document_.song()));
    }

    // Then the bars, in the track's bars, numbered at their lines, every so many
    // bars from each section's first, as few as fit the widest number and a space into the
    // shortest bar in view.
    core::Tick shortest = p.end - p.start;
    for (auto bar = p.firstBar; bar <= p.lastBar; ++bar)
    {
        shortest = std::min(shortest, m.barStart(bar + 1) - m.barStart(bar));
    }
    const auto label = static_cast<core::Tick>(std::to_string(p.lastBar).size() + 1) * cell_.width;
    std::int64_t every = 1;
    while (every < 1024 && every * shortest * width < label * (p.end - p.start))
    {
        every *= 2;
    }
    int next = 0; // where the next number can start, clear of the last
    for (auto bar = p.firstBar; bar <= p.lastBar; ++bar)
    {
        const auto start = m.barStart(bar);
        const auto first = m.toBarBeatTick(song.sectionStart(song.sectionAt(start))).bar;
        if (!inView(start) || (bar - first) % every != 0)
        {
            continue;
        }
        const int x = scale.toX(start) + 2 * lineWidth;
        if (x < next)
        {
            continue;
        }
        auto text = decodeUtf8(std::to_string(bar));
        next = x + static_cast<int>(text.size() + 1) * cell_.width;
        ruler.text.push_back({x,
                              (2 + tempo + keys + chords) * h,
                              std::move(text),
                              {Role::Dim, Role::Background, kPlain}});
    }

    // The punch and loop ranges armed, along the ruler's foot.
    addRangeBrackets(
        ruler, host_.armedRanges(), p.start, p.end, [&](core::Tick tick)
        { return scale.toX(tick); }, width, (kRulerRows + tempo + keys + chords) * h, cell_);
}

int PianoRollView::keyColumnsNeeded() const
{
    constexpr int kDrumColumns = 20;
    return hasDrumMap() ? kDrumColumns : kKeyColumns;
}

void PianoRollView::addPaneTitle(Frame& frame) const
{
    // The track by number and name, lit where the focus is, and whether the pane's folded.
    const auto& main = layout_.main;
    Region title{.bounds = {main.x, main.y, main.width, cell_.height},
                 .background = Role::Bar,
                 .text = {},
                 .under = {},
                 .over = {}};
    const auto name =
        decodeUtf8(trackId() ? std::to_string(track_ + 1) + "  " + trackName() : "No tracks");
    title.text.push_back({0, 0, U" " + name + U" ",
                          focused() ? Style{Role::CursorText, Role::Cursor, kBold}
                                    : Style{Role::BarText, Role::Bar, kPlain}});
    if (const auto* fold = activeFold())
        title.text.push_back({(static_cast<int>(name.size()) + 4) * cell_.width,
                              0,
                              fold->section ? U"Fold: section" : U"Fold: track",
                              {Role::Dim, Role::Bar, kPlain}});
    if (focused() && !pane_->number.empty())
    {
        const auto number = decodeUtf8("Pane " + pane_->number + " ");
        title.text.push_back({main.width - static_cast<int>(number.size()) * cell_.width,
                              0,
                              number,
                              {Role::Dim, Role::Bar, kPlain}});
    }
    frame.push_back(std::move(title));
}

void PianoRollView::addRegions(Frame& frame) const
{
    const auto& song = document_.song();
    const auto& main = layout_.main;
    const int h = cell_.height;
    const auto selectedTrackId = trackId();
    const auto* selectedTrack = selectedTrackId ? song.track(*selectedTrackId) : nullptr;
    const auto ghosts =
        selectedTrackId ? host_.ghostsShown(*selectedTrackId) : std::vector<core::TrackId>{};
    const auto* map = selectedTrack && selectedTrack->drumMap ? &*selectedTrack->drumMap : nullptr;
    const bool banded = selectedTrackId &&
                        host_.ghostPercussionShown(*selectedTrackId) == core::GhostPercussion::Band;
    const auto inBand = [&](core::TrackId ghost)
    {
        const auto* track = song.track(ghost);
        return banded && track != nullptr && track->percussion;
    };
    const int keyColumns = std::min(std::max(keyColumnsNeeded(), pane_ ? pane_->keyColumns : 0),
                                    std::max(main.width / cell_.width - 1, 0));
    const int keyWidth = keyColumns * cell_.width;
    const int rulerHeight = rulerRows() * h;
    const int laneHeight = this->laneHeight();
    const int notesTop = main.y + rulerHeight;
    const auto band = bandRows();
    const int bandHeight = this->bandHeight(band.size());
    const int notesHeight = std::max(main.height - rulerHeight - laneHeight - bandHeight, 0);
    const int laneTopY = notesTop + notesHeight + bandHeight;
    const int width = std::max(main.width - keyWidth, 0);
    const int rows = (notesHeight + h - 1) / h; // the last perhaps only partly shown
    const int lineWidth = hairline(cell_);
    const bool inLane = inLane_ && focused();
    const auto p = page();
    const auto rowsByPitch = pitchRows();
    // The cursor's row stays in view when a band of percussion ghosts takes some of the rows.
    const int firstRow = activeFold() ? topRow(rowsByPitch)
                                      : std::max(127 - topPitch_, 127 - pitch_ - noteRows() + 1);
    const int drawnRows = std::min(rows, rowsByPitch.count - firstRow);
    const auto pitchAt = [&](int row) { return rowsByPitch.pitches[firstRow + row]; };
    const auto rowOf = [&](int pitch) { return rowsByPitch.index[pitch] - firstRow; };
    const auto shown = [&](int pitch)
    { return pitch >= 0 && pitch < 128 && rowOf(pitch) >= 0 && rowOf(pitch) < rows; };
    const auto hasDrumName = [&](std::uint8_t pitch) { return map && !map->notes[pitch].empty(); };
    const auto nameOf = [&](std::uint8_t pitch, core::Tick tick)
    { return decodeUtf8(hasDrumName(pitch) ? map->notes[pitch] : pitchNameAt(pitch, tick)); };

    // The keyboard: each row's note name, the black keys' rows shaded faintly, the C's bold
    // and the cursor's pitch highlighted.
    CellGrid keys{keyColumns, rows};
    for (int row = 0; row < drawnRows; ++row)
    {
        const auto pitch = static_cast<std::uint8_t>(pitchAt(row));
        const bool named = hasDrumName(pitch);
        const bool lit = pitch == pitch_ && focused();
        // By the key at the cursor, as there's one set of names for all the time shown (decided 10
        // December 2026); a note's own name is by the key where it starts.
        auto name = nameOf(pitch, time_);
        const auto room = static_cast<std::size_t>(std::max(keyColumns - 2, 0));
        if (named && name.size() > room)
        {
            name.resize(room);
            if (!name.empty())
                name.back() = U'…';
        }
        const Style style = lit               ? Style{Role::CursorText, Role::Cursor, kBold}
                            : named           ? Style{Role::Text, Role::Background, kPlain}
                            : pitch % 12 == 0 ? Style{Role::Text, Role::Background, kBold}
                                              : Style{Role::Dim, Role::Background, kPlain};
        const int nameX = named ? 1 : keyColumns - 1 - static_cast<int>(name.size());
        keys.write(nameX, row, encodeUtf8(name), style);
        if (map && nameX > 0 && keyColumns > 1 && map->alwaysShow[static_cast<std::size_t>(pitch)])
            keys.write(0, row, "•", lit ? style : Style{Role::Accent, Role::Background, kPlain});
    }
    auto keyboard =
        gridRegion(keys, {main.x, notesTop, keyWidth, notesHeight}, cell_, Role::Background);
    // The rows marked across a span: with scalerows on where there's a key (agreed 14 December
    // 2026), the scale's tinted in the accent colour, its tonic's more, and the others left
    // plain, as shading reads as lighter in a dark theme and darker in a light one, where a
    // colour reads alike (decided on trial, 14 December 2026); otherwise the black keys' shaded.
    const auto shadeRows = [&](Region& region, int x, int w, const core::Key* key, bool keyboard)
    {
        const bool byScale = host_.scaleRows() && key != nullptr;
        for (int row = 0; row < drawnRows; ++row)
        {
            const int pitch = pitchAt(row);
            if (keyboard && pitch == pitch_ && focused())
                continue;
            if (!byScale)
            {
                if (isBlackKey(pitch))
                    region.under.push_back({{x, row * h, w, h}, Role::Panel, kBlackKeys});
            }
            else if (key->holds(pitch))
            {
                const bool tonic = (pitch - key->tonic) % 12 == 0;
                region.under.push_back(
                    {{x, row * h, w, h}, Role::Accent, tonic ? kTonicTint : kScaleTint});
            }
        }
    };
    shadeRows(keyboard, 0, keyWidth, keyAt(time_), true);
    frame.push_back(std::move(keyboard));
    Region laneName{.bounds = {main.x, laneTopY, keyWidth, laneHeight},
                    .background = Role::Background,
                    .text = {{laneLabel().size() > 4 ? 0 : cell_.width, (laneHeight - h) / 2,
                              decodeUtf8(laneLabel()),
                              inLane ? Style{Role::CursorText, Role::Cursor, kBold}
                                     : Style{Role::Dim, Role::Background, kPlain}}},
                    .under = {},
                    .over = {}};
    frame.push_back(std::move(laneName));

    // The notes, the page's bars stretched to the width, under the lines of the track's
    // meter at the grid.
    Region notes{.bounds = {main.x + keyWidth, notesTop, width, notesHeight},
                 .background = Role::Background,
                 .text = {},
                 .under = {},
                 .over = {}};
    Region lane{.bounds = {main.x + keyWidth, laneTopY, width, laneHeight},
                .background = Role::Background,
                .text = {},
                .under = {},
                .over = {}};
    const TimeScale scale{.start = p.start, .length = p.end - p.start, .x = 0, .width = width};
    {
        // Between the key changes on the page, by the key in each span.
        std::vector<core::Tick> starts{p.start};
        if (host_.scaleRows())
        {
            for (const auto& change : song.keys())
            {
                if (change.tick > p.start && change.tick < p.end)
                    starts.push_back(change.tick);
            }
        }
        for (std::size_t i = 0; i < starts.size(); ++i)
        {
            const int x0 = i == 0 ? 0 : scale.toX(starts[i]);
            const int x1 = i + 1 < starts.size() ? scale.toX(starts[i + 1]) : width;
            shadeRows(notes, x0, x1 - x0, keyAt(starts[i]), false);
        }
    }
    // Editing a take, the time outside its span shaded, where nothing can be entered (agreed
    // 29 November 2026).
    if (const auto take = editedTake())
    {
        const auto [from, to] = *core::targetSpan(song, *take);
        const auto shade = [&](core::Tick start, core::Tick end)
        {
            const int x = scale.toX(std::clamp(start, p.start, p.end));
            const int right = scale.toX(std::clamp(end, p.start, p.end));
            if (right > x)
            {
                // Dimming the grid there, and tinted, so it reads as out of bounds in any theme.
                for (auto* region : {&notes, &lane})
                {
                    const int height = region == &notes ? notesHeight : laneHeight;
                    region->over.push_back({{x, 0, right - x, height}, Role::Background, 150});
                    region->over.push_back({{x, 0, right - x, height}, Role::Dim, 45});
                }
            }
        };
        shade(p.start, from);
        shade(to, p.end);
    }
    // The crosshair: a faint band along the cursor's row, and down the time it covers through
    // the lane, under the notes.
    const bool onPage = focused() && time_ >= p.start && time_ < p.end;
    if (!focused() && pane_->time >= p.start && pane_->time < p.end)
    {
        // Where the focused pane's cursor is in time.
        const int x = scale.toX(pane_->time);
        notes.over.push_back({{x, 0, 2 * lineWidth, notesHeight}, Role::Cursor, kPaneTime});
        lane.over.push_back({{x, 0, 2 * lineWidth, laneHeight}, Role::Cursor, kPaneTime});
    }
    const auto [spanStart, spanEnd] = cursorSpan();
    const int cursorX = scale.toX(std::max(spanStart, p.start));
    const int cursorWidth = std::max(scale.toX(std::min(spanEnd, p.end)) - cursorX, 2 * lineWidth);
    if (focused() && shown(pitch_))
    {
        notes.under.push_back({{0, rowOf(pitch_) * h, width, h}, Role::Selection, kBand});
    }
    if (onPage)
    {
        notes.under.push_back({{cursorX, 0, cursorWidth, notesHeight}, Role::Selection, kBand});
        if (!inLane) // the lane's own tint shows where the cursor is there
        {
            lane.under.push_back({{cursorX, 0, cursorWidth, laneHeight}, Role::Selection, kBand});
        }
    }
    const std::uint8_t selectionAlpha = focused() ? 255 : kWaitingSelection;
    // A Visual selection: its time at every pitch, tinted through the notes and the lane; or
    // with V its rows, through the notes alone.
    if (const auto span = selected(); span && span->first < p.end && span->second > p.start)
    {
        const int x0 = scale.toX(std::max(span->first, p.start));
        const int x1 = scale.toX(std::min(span->second, p.end));
        if (const auto pitches = selectedPitches())
        {
            int top = 0;
            while (top < drawnRows && pitchAt(top) > pitches->second)
                ++top;
            int bottom = top;
            while (bottom < drawnRows && pitchAt(bottom) >= pitches->first)
                ++bottom;
            if (bottom > top)
            {
                notes.under.push_back(
                    {{x0, top * h, x1 - x0, (bottom - top) * h}, Role::Selection, selectionAlpha});
            }
        }
        else
        {
            notes.under.push_back({{x0, 0, x1 - x0, notesHeight}, Role::Selection, selectionAlpha});
            lane.under.push_back({{x0, 0, x1 - x0, laneHeight}, Role::Selection, selectionAlpha});
        }
    }
    const int laneInset = std::max(h / 4, 1);
    const int laneTop = laneInset + lineWidth;
    // From the lowest value at the bottom to the highest at the top, pitch bend's centre in the
    // middle.
    const auto shownLane = this->lane();
    const auto laneScale = trackId() ? laneSource()->scale() : std::pair{0, 127};
    const int laneLow = laneScale.first;
    const int laneHigh = laneScale.second;
    // The lowest a little above the lane's bottom, so a line holding 0 shows, apart from no
    // value at all (decided 15 November 2026, after use).
    const int laneFloor = laneHeight - std::max(2 * lineWidth, 2);
    const auto laneY = [&](int value)
    { return laneFloor - (laneFloor - laneTop) * (value - laneLow) / (laneHigh - laneLow); };
    for (const auto& line : meterLines(meter(), scale, 0, notesHeight, grid(), cell_))
    {
        notes.under.push_back(line);
    }
    for (const auto& line : meterLines(meter(), scale, 0, laneHeight, grid(), cell_))
    {
        if (line.role == Role::BarLine)
        {
            lane.under.push_back(line);
        }
    }
    lane.under.push_back({{0, 0, width, lineWidth}, Role::BarLine, 255});
    // Past the song's end, shaded, and its end marked.
    if (song.end() < p.end)
    {
        const int x = scale.toX(song.end());
        notes.under.push_back({{x, 0, width - x, notesHeight}, Role::Bar, 160});
        lane.under.push_back({{x, 0, width - x, laneHeight}, Role::Bar, 160});
        notes.under.push_back({{x, 0, 2 * lineWidth, notesHeight}, Role::BarLine, 255});
        lane.under.push_back({{x, 0, 2 * lineWidth, laneHeight}, Role::BarLine, 255});
    }
    // Where each section starts, a line down through the notes and the lane, stronger than a
    // bar line, so a view running on into the next section shows where; and each label, a
    // faint one.
    const auto boundary = [&](core::Tick tick, std::uint8_t alpha)
    {
        if (tick >= p.start && tick < p.end)
        {
            const int x = scale.toX(tick);
            notes.under.push_back({{x, 0, 2 * lineWidth, notesHeight}, Role::Label, alpha});
            lane.under.push_back({{x, 0, 2 * lineWidth, laneHeight}, Role::Label, alpha});
        }
    };
    for (std::size_t i = 1; i < song.sections().size(); ++i)
    {
        boundary(song.sectionStart(i), 255);
    }
    for (const auto& label : song.labels())
    {
        boundary(label.tick, kFaint);
    }
    // Each join between takes on the track, where what plays changes source: a thin line down
    // through the notes and the lane in the colour of the take coming in, or dim into None, as
    // a label's is faint (decided 2 December 2026).
    if (selectedTrackId)
    {
        const auto focusedJoin =
            joinInspector_ ? std::optional{joinInspector_->place()} : currentJoin();
        for (auto section = song.sectionAt(p.start); section < song.sections().size(); ++section)
        {
            const auto start = song.sectionStart(section);
            if (start >= p.end)
            {
                break;
            }
            const auto* part = song.sections()[section]->content(*selectedTrackId);
            if (!part)
            {
                continue;
            }
            for (const auto& join : core::partJoins(*part))
            {
                const auto at = start + join.at;
                if (at < p.start || at >= p.end)
                {
                    continue;
                }
                const auto* incoming = part->take(join.incoming);
                // The join the cursor is on, or being inspected, in the cursor's colour, as the
                // accent can be a take's (decided 2 December 2026, after renders).
                const bool here =
                    focusedJoin && focusedJoin->section == section && focusedJoin->join == join;
                const auto role = here       ? Role::Cursor
                                  : incoming ? takeColour(*incoming)
                                             : Role::Dim;
                const int x = scale.toX(at);
                // Over the cursor's column, which would wash it out, where it's current.
                auto& notesLayer = here ? notes.over : notes.under;
                auto& laneLayer = here ? lane.over : lane.under;
                const auto alpha = here ? std::uint8_t{255} : kJoinLine;
                notesLayer.push_back({{x, 0, lineWidth, notesHeight}, role, alpha});
                laneLayer.push_back({{x, 0, lineWidth, laneHeight}, role, alpha});
            }
        }
    }
    // Each note at its exact place: brighter the louder, with a solid start so repeated notes
    // read apart, and a pixel's gap before the next; the current note, and those a selection
    // takes, in their own colour.
    // In the lane, a bar for each note starting on the page, as high as its velocity.
    const auto current = currentNote();
    const auto span = selected();
    const auto pitches = selectedPitches();
    const auto selection = visual();
    const bool cutting = span && selection && selection->cut;
    const auto search = host_.searchQuery();
    const auto laneTakes = laneTaken();
    // Where the sustain pedal holds notes: a faint tint where it's down (sustaintint), and a
    // tail after each note it holds past its end, to where it lifts, seen through the notes it
    // crosses (sustaintails; decided 15 November 2026, after renders).
    // As played, where a join between takes changes the pedalling (decided 1 December 2026).
    // A muted pedal holds nothing (decided 7 December 2026), so not its events.
    std::vector<std::pair<core::Tick, core::Tick>> sustained;
    const auto* asPlayed = performedEvents();
    const auto own = asPlayed != nullptr || !trackId() ? nullptr : targetEvents();
    if (const auto* pedalled = asPlayed != nullptr ? asPlayed : own.get())
    {
        core::EventList heard;
        const bool anyMuted = std::ranges::any_of(pedalled->all(), &core::Event::muted);
        if (anyMuted)
        {
            for (const auto& event : pedalled->all())
                if (!event.muted)
                    heard.insert(event);
        }
        for (const auto& region : core::pedalRegions(anyMuted ? heard : *pedalled, 64, song.end()))
        {
            sustained.emplace_back(region.start, region.end);
        }
    }
    if (host_.sustainTint())
    {
        for (const auto& [down, up] : sustained)
        {
            if (down < p.end && up > p.start)
            {
                const int a = scale.toX(std::max(down, p.start));
                const int b = scale.toX(std::min(up, p.end));
                notes.under.push_back({{a, 0, b - a, notesHeight}, Role::Note, 22});
            }
        }
    }
    // Ghosts (agreed 28 December 2026): other tracks' notes as the comp plays them, those chord
    // objects make included and muted ones left out, outlined in grey with a faint fill behind the
    // track's own; and the track's own that the settings being tried take away.
    const auto taken = draftTakes();
    const auto drawGhost = [&](const core::Event& event)
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        const auto end =
            event.tick + (note != nullptr ? std::max<core::Tick>(note->duration, 1) : 0);
        if (note == nullptr || event.tick >= p.end || end <= p.start || !shown(note->pitch))
        {
            return;
        }
        const int inset = std::max(h / 8, 1);
        const int t = std::max(lineWidth, 1);
        const int x0 = scale.toX(std::max(event.tick, p.start));
        const int x1 = scale.toX(std::min(end, p.end));
        const Rect box{x0, rowOf(note->pitch) * h + inset, std::max(x1 - x0 - 1, 1), h - 2 * inset};
        notes.under.push_back({box, Role::Dim, kGhostFill});
        notes.under.push_back({{box.x, box.y, box.width, t}, Role::Dim});
        notes.under.push_back({{box.x, box.y + box.height - t, box.width, t}, Role::Dim});
        // No side where it goes on past the page.
        if (event.tick >= p.start)
        {
            notes.under.push_back({{box.x, box.y, t, box.height}, Role::Dim});
        }
        if (end <= p.end)
        {
            notes.under.push_back({{box.x + box.width - t, box.y, t, box.height}, Role::Dim});
        }
    };
    for (const auto ghost : ghosts)
    {
        if (inBand(ghost))
        {
            continue;
        }
        const auto& sounding = song.soundingEvents(ghost);
        for (const auto& event : sounding.all())
        {
            if (event.tick >= p.end)
            {
                break;
            }
            if (!event.muted)
            {
                drawGhost(event);
            }
        }
    }
    std::ranges::for_each(taken, drawGhost);
    // Chord objects (agreed 14 December 2026): the notes each makes, in the accent colour as a
    // ramp's are, as made rather than played, framed together over its time with a light tint,
    // and its symbol in the row above its highest note, all under the track's own notes, which
    // it can overlap; the one the cursor's on as the current note is, framed in the cursor's
    // colour, and while selecting, those the selection takes instead, as notes are (28 December
    // 2026). A muted one in grey.
    if (trackId())
    {
        const auto objects = shownChordObjects();
        const auto voicings = shownChordVoicings();
        const auto links = core::chordLinks(objects);
        // None with only matches of a search selected, which are the track's own events.
        std::vector<std::size_t> standing;
        if (chordDraft_)
            standing.push_back(chordDraft_->index);
        else if (span && !(selection && selection->filter))
            standing = chordObjectsIn(span->first, span->second, true);
        else if (const auto here = selecting() ? std::nullopt : currentChordObject())
            standing.push_back(*here);
        const int inset = std::max(h / 8, 1);
        const int t = std::max(lineWidth, 1);
        for (std::size_t i = 0; i < objects.size(); ++i)
        {
            const auto& object = objects[i];
            const auto& voiced = voicings[i];
            if (object.end() <= p.start || object.start >= p.end || voiced.empty())
            {
                continue;
            }
            const bool onIt = std::ranges::find(standing, i) != standing.end();
            const auto role = onIt ? Role::NoteSelected : object.muted ? Role::Dim : Role::Accent;
            const int x0 = scale.toX(std::max(object.start, p.start));
            const int x1 = scale.toX(std::min(object.end(), p.end));
            const int objectWidth = std::max(x1 - x0 - 1, 1);
            const auto velocity = static_cast<std::uint8_t>(object.velocity);
            for (const int pitch : voiced)
            {
                if (!shown(pitch))
                {
                    continue;
                }
                const int y = rowOf(pitch) * h + inset;
                const int start = object.start >= p.start
                                      ? std::min(objectWidth, std::max(cell_.width / 2, 2))
                                      : 0;
                notes.under.push_back({{x0, y, start, h - 2 * inset},
                                       role,
                                       object.muted ? kMutedNote : velocityAlpha(velocity)});
                notes.under.push_back({{x0 + start, y, objectWidth - start, h - 2 * inset},
                                       role,
                                       object.muted ? kMutedNote : bodyAlpha(velocity)});
            }
            // The frame, from the highest note's row to the lowest's, cut where it leaves the
            // rows shown.
            const int topRowShown = std::max(rowOf(voiced.back()), 0);
            const int bottomRowShown = std::min(rowOf(voiced.front()), rows - 1);
            if (bottomRowShown < topRowShown)
            {
                continue;
            }
            const auto frameRole = onIt ? Role::Cursor : role;
            const Rect box{x0, topRowShown * h, objectWidth,
                           (bottomRowShown - topRowShown + 1) * h};
            // Inside, a faint neutral tint, apart from a Visual selection's (chosen from renders,
            // 14 December 2026), or the current note's colour for the one the cursor's on.
            notes.under.push_back({box, onIt ? Role::Cursor : Role::Text,
                                   onIt ? kCurrentRampTint : kChordObjectTint});
            const bool topEdge = rowOf(voiced.back()) >= 0;
            const bool bottomEdge = rowOf(voiced.front()) < rows;
            if (topEdge)
                notes.over.push_back({{box.x, box.y, box.width, t}, frameRole, 255});
            if (bottomEdge)
                notes.over.push_back(
                    {{box.x, box.y + box.height - t, box.width, t}, frameRole, 255});
            if (object.start >= p.start)
                notes.over.push_back({{box.x, box.y, t, box.height}, frameRole, 255});
            if (object.end() <= p.end)
                notes.over.push_back(
                    {{box.x + box.width - t, box.y, t, box.height}, frameRole, 255});
            // Its symbol above it, or at the top where its highest note is above the rows shown,
            // cut short where it would run past its end.
            const int room = std::max((objectWidth - cell_.width / 2) / cell_.width, 0);
            auto symbol =
                markedSymbol(decodeUtf8(core::chordText(object.chord, chordKeyAt(object.start),
                                                        host_.ownChords())),
                             links[i], static_cast<std::size_t>(room));
            const int symbolRow = topEdge ? std::max(rowOf(voiced.back()) - 1, 0) : 0;
            if (!symbol.empty())
            {
                notes.text.push_back({x0 + cell_.width / 4,
                                      symbolRow * h,
                                      std::move(symbol),
                                      {onIt ? Role::Cursor : role, Role::Background, kBold}});
            }
        }
    }

    if (const auto id = trackId())
    {
        const auto eventRead = targetEvents();
        const auto events = eventRead->all();
        const int inset = std::max(h / 8, 1);
        // A chord's bars in the lane fan out side by side, so each note's velocity shows and
        // can be reached (decided 14 November 2026).
        const int barWidth = std::max(2 * lineWidth, 2);
        const auto barXs = laneBarXs(scale);
        // Where a join between takes plays a note otherwise than it's stored, the comp shows it
        // as played, what's stored but not played dashed (decided 1 December 2026): the rest of
        // a retriggered note, or the whole of one tied into or kept out, a tied note running to
        // where it's held; a take being edited shows its own.
        const auto target = editTarget();
        const auto joined =
            target && target->take ? std::span<const core::JoinedNote>{} : song.joinedNotes(*id);
        for (std::size_t i = 0; i < events.size() && events[i].tick < p.end; ++i)
        {
            const auto& event = events[i];
            const auto* note = std::get_if<core::Note>(&event.data);
            if (note == nullptr)
            {
                continue;
            }
            const auto end = event.tick + std::max<core::Tick>(note->duration, 1);
            if (end <= p.start)
            {
                continue;
            }
            // The current note stands out; or while selecting, the notes the selection takes,
            // those starting in it, and only those, even the one under the cursor.
            const bool picked =
                laneSelecting() ? std::ranges::binary_search(laneTakes, i)
                : span          ? takes(event.tick, note->pitch) &&
                                      (!selection || !selection->filter || selection->movedNotes ||
                                       core::matches(*selection->filter, event.data, song.ppqn()))
                                : current == i;
            const Role role = picked && focused() ? Role::NoteSelected : Role::Note;
            const bool matched = search && core::matches(*search, event.data, song.ppqn());
            auto played = end;
            const auto change = std::ranges::lower_bound(joined, std::pair{event.tick, note->pitch},
                                                         {}, [](const core::JoinedNote& c)
                                                         { return std::pair{c.start, c.pitch}; });
            if (change != joined.end() && change->start == event.tick &&
                change->pitch == note->pitch)
            {
                played = change->end;
            }
            const bool silent = played <= event.tick;
            const int x0 = scale.toX(std::max(event.tick, p.start));
            const int x1 = scale.toX(std::min(std::max(played, event.tick + 1), p.end));
            const int noteWidth = std::max(x1 - x0 - 1, 1);
            if (shown(note->pitch))
            {
                const int y = rowOf(note->pitch) * h + inset;
                const int start =
                    event.tick >= p.start ? std::min(noteWidth, std::max(cell_.width / 2, 2)) : 0;
                if (!silent && event.muted)
                {
                    // Muted, in grey (decided 8 December 2026): there, but not heard; its
                    // start in the selection's colour where it's current or selected, so it
                    // still stands out. Outlines are for ghost notes.
                    const auto head = picked ? role : Role::Dim;
                    notes.under.push_back({{x0, y, start, h - 2 * inset}, head, kMutedNote});
                    notes.under.push_back(
                        {{x0 + start, y, noteWidth - start, h - 2 * inset}, Role::Dim, kMutedNote});
                }
                else if (!silent)
                {
                    notes.under.push_back(
                        {{x0, y, start, h - 2 * inset}, role, velocityAlpha(note->velocity)});
                    notes.under.push_back({{x0 + start, y, noteWidth - start, h - 2 * inset},
                                           role,
                                           bodyAlpha(note->velocity)});
                    const int rowTop = y - inset;
                    const int padding = cell_.width / 2;
                    const int nameRoom = (noteWidth - start - 2 * padding) / cell_.width;
                    if (host_.noteNames() && nameRoom > 0 && rowTop + h <= notesHeight)
                    {
                        auto name = nameOf(note->pitch, event.tick);
                        const auto room = static_cast<std::size_t>(nameRoom);
                        if (name.size() > room)
                            name = hasDrumName(note->pitch) ? shortDrumName(name, room)
                                                            : std::u32string{};
                        if (!name.empty())
                            notes.text.push_back({x0 + start + padding,
                                                  rowTop,
                                                  std::move(name),
                                                  {Role::NoteText, Role::Background, kPlain}});
                    }
                }
                if (played < end && played < p.end)
                {
                    // What a join doesn't play, dashed along the row's middle.
                    const int a = scale.toX(std::max(played, p.start));
                    const int b = scale.toX(std::min(end, p.end));
                    const int dash = std::max(cell_.width / 2, 2);
                    const int thickness = std::max(lineWidth, 1);
                    for (int x = a; x < b; x += 2 * dash)
                    {
                        notes.under.push_back({{x, y + (h - 2 * inset - thickness) / 2,
                                                std::min(dash, b - x), thickness},
                                               role,
                                               160});
                    }
                }
                // Nothing held of a muted note, which doesn't sound.
                if (host_.sustainTails() && !silent && !event.muted)
                {
                    for (const auto& [down, up] : sustained)
                    {
                        if (played >= down && played < up)
                        {
                            const int a = scale.toX(std::min(played, p.end));
                            const int b = scale.toX(std::min(up, p.end));
                            if (b > a)
                            {
                                const int third = (h - 2 * inset) / 3;
                                notes.under.push_back(
                                    {{a, y + third, b - a, h - 2 * inset - 2 * third}, role, 90});
                            }
                        }
                    }
                }
                // A search's match, outlined, so it shows over the current note and a
                // selection's colour alike.
                if (matched)
                {
                    const int t = std::max(lineWidth, 1);
                    const Rect box{x0, y, noteWidth, h - 2 * inset};
                    for (const Rect side : {Rect{box.x, box.y, box.width, t},
                                            Rect{box.x, box.y + box.height - t, box.width, t},
                                            Rect{box.x, box.y, t, box.height},
                                            Rect{box.x + box.width - t, box.y, t, box.height}})
                    {
                        notes.under.push_back({side, Role::Match, 255});
                    }
                }
                // At a selection's edges: cutting, the part of a note sounding in from before
                // stands out and the part outside is dimmed, as is, either way, the part of a
                // note it takes sounding on past its end.
                const auto part =
                    [&](core::Tick from, core::Tick to, Role partRole, std::uint8_t alpha)
                {
                    const int a = scale.toX(std::clamp(from, p.start, p.end));
                    const int b =
                        std::min(scale.toX(std::clamp(to, p.start, p.end)), x0 + noteWidth);
                    if (b > a)
                    {
                        notes.under.push_back({{a, y, b - a, h - 2 * inset}, partRole, alpha});
                    }
                };
                if (span &&
                    (!pitches || (note->pitch >= pitches->first && note->pitch <= pitches->second)))
                {
                    if (cutting && event.tick < span->first && end > span->first)
                    {
                        part(event.tick, span->first, Role::Background, kDimmed);
                        part(span->first, std::min(end, span->second), Role::NoteSelected,
                             bodyAlpha(note->velocity));
                    }
                    if (event.tick < span->second && end > span->second &&
                        (cutting || event.tick >= span->first))
                    {
                        part(span->second, end, Role::Background, kDimmed);
                    }
                }
            }
            if (event.tick >= p.start && velocityLane())
            {
                const int x = barXs[i];
                const int y = laneY(note->velocity);
                // A match's velocity in the match's colour, so it reads with the note above
                // (decided November 2026), unless it's the current note or selected. With the
                // cursor in the lane, the note it's on in the brightest colour, not a selection's
                // (decided 14 November 2026, after use).
                const bool here = inLane && current == i;
                // The others as strong as the notes' bodies above, so the current one stands
                // out (decided 14 November 2026, after use).
                const bool bright = here;
                lane.under.push_back({{x, y, barWidth, laneHeight - y},
                                      bright                   ? Role::Text
                                      : event.muted && !picked ? Role::Dim
                                      : matched && !picked     ? Role::Match
                                                               : role,
                                      bright ? std::uint8_t{255} : bodyAlpha(note->velocity)});
            }
        }
    }

    // The lane's own contents, a pedal's regions or a controller's values; velocity's bars
    // were drawn with the notes.
    const LaneDrawing laneDrawing{lane,      p,       scale,    width,   laneHeight, lineWidth,
                                  shownLane, laneLow, laneHigh, laneTop, laneFloor,  laneTakes};
    if (trackId() && isSwitchLane())
    {
        addPedalRegions(laneDrawing);
    }
    else if (trackId() && !velocityLane())
    {
        addControllerValues(laneDrawing);
    }

    // The lane's selection, from its first note's bar to its last's, and in a Ctrl-v box between
    // its values, so a box just started shows nothing, as a Visual box at one cell doesn't
    // (decided 14 November 2026, after use); under the bars.
    if (const auto laneTime = laneSpan();
        laneTime && laneTime->first < p.end && laneTime->second > p.start)
    {
        int x0 = scale.toX(std::max(laneTime->first, p.start));
        int x1 = scale.toX(std::min(laneTime->second, p.end));
        if (const auto range = laneRange())
        {
            const int barWidth = std::max(2 * lineWidth, 2);
            const auto entries = laneEntries();
            const auto xs = laneBarXs(scale);
            x0 = xs[entries[range->first].index];
            x1 = x0 + barWidth;
            for (auto i = range->first; i <= range->second; ++i)
            {
                x0 = std::min(x0, xs[entries[i].index]);
                x1 = std::max(x1, xs[entries[i].index] + barWidth);
            }
            x0 = std::max(x0 - lineWidth, 0);
            x1 += lineWidth;
        }
        // In a controller's lane an end can be between events, where the cursor or the
        // selection's start is; it reaches there, staying with the cursor (decided 15 November
        // 2026, after use).
        if (!velocityLane() && selection && !selection->span)
        {
            for (const auto tick : {selection->anchor.tick, time_})
            {
                const int x = scale.toX(std::clamp(tick, p.start, p.end));
                x0 = std::min(x0, x);
                x1 = std::max(x1, x + lineWidth);
            }
        }
        int top = 0;
        int bottom = laneHeight;
        if (const auto values = laneValues())
        {
            top = laneY(values->second);
            bottom = laneY(values->first);
        }
        if (bottom > top)
        {
            lane.under.insert(lane.under.begin(),
                              Shape{{x0, top, x1 - x0, bottom - top}, Role::Selection, 255});
        }
    }

    // Where a quantised track's notes will be heard, faintly, for those far enough from where
    // they're stored to see: a few ticks, as a played part's notes all are slightly off.
    if (const auto id = trackId(); id && host_.quantizeMarks())
    {
        const auto* player = host_.player();
        const auto& track = *song.track(*id);
        if (track.quantize.on && (player == nullptr || !player->bypassQuantize()))
        {
            const auto result = core::playbackQuantized(song, track);
            if (const auto* quantized = std::get_if<core::QuantizedTrack>(&result))
            {
                const auto near = std::max<core::Tick>(song.ppqn().quarter() / 48, 2);
                const auto mark = [&](const core::Event& event, core::Tick stored)
                {
                    const auto* note = std::get_if<core::Note>(&event.data);
                    if (note != nullptr && std::abs(event.tick - stored) > near &&
                        event.tick >= p.start && event.tick < p.end && shown(note->pitch))
                    {
                        notes.over.push_back({{scale.toX(event.tick), rowOf(note->pitch) * h,
                                               std::max(2 * lineWidth, 2), h},
                                              Role::Note,
                                              kQuantizeMark});
                    }
                };
                for (const auto& [event, stored] : quantized->events)
                    mark(event, stored);
                const auto objects = song.chordObjects(*id);
                const auto voicings =
                    core::chordObjectVoicings(quantized->chords, song.track(*id)->leadingRange);
                for (std::size_t i = 0; i < objects.size(); ++i)
                    for (const int pitch : voicings[i])
                        if (!objects[i].muted)
                            mark({quantized->chords[i].start,
                                  core::Note{static_cast<std::uint8_t>(pitch), 1, 1}},
                                 objects[i].start);
            }
        }
    }

    // Marks with a pitch, on this track: a dot over the notes at the mark's time and pitch, its
    // letter above in the ruler.
    for (const auto& mark : song.marks())
    {
        if (mark.track && mark.track == trackId() && mark.pitch != core::Mark::kNoPitch &&
            mark.tick >= p.start && mark.tick < p.end && shown(mark.pitch))
        {
            addMarkDot(notes, scale.toX(mark.tick) + 2 * lineWidth, rowOf(mark.pitch) * h, cell_);
        }
    }

    // The cursor's cell boxed, over the notes, and the playhead, a line through the notes and
    // the lane.
    if (inLane)
    {
        // The lane tinted along its length while the cursor's in it, as the cursor's pitch row
        // is in the notes, the bar it's on in the brightest colour; no other mark, which in a
        // Ctrl-v box looked untidy (decided 14 November 2026, after use).
        lane.under.insert(lane.under.begin(),
                          Shape{{0, 0, width, laneHeight}, Role::Selection, kBand});
    }
    else if (onPage && shown(pitch_) && !host_.takeChoice())
    {
        // Hidden while choosing a take, the chooser's highlight the only cursor (agreed 29
        // November 2026).
        const int y = rowOf(pitch_) * h;
        const int edge = std::max(h / 10, 1);
        const int side = std::max(lineWidth, 1);
        notes.over.push_back({{cursorX, y, cursorWidth, edge}, Role::Cursor, 255});
        notes.over.push_back({{cursorX, y + h - edge, cursorWidth, edge}, Role::Cursor, 255});
        notes.over.push_back({{cursorX, y, side, h}, Role::Cursor, 255});
        notes.over.push_back({{cursorX + cursorWidth - side, y, side, h}, Role::Cursor, 255});
    }
    // The join inspector's note overlap: what its rule doesn't play, labelled beside the dashes
    // on the row below, or above at the bottom (decided 2 December 2026).
    if (joinInspector_ && joinInspector_->focused())
    {
        const auto& place = joinInspector_->place();
        const auto& item = *joinInspector_->focused();
        const auto mark = joinNoteMark(item, item.rule, place.join, joinKey(song, place));
        const auto start = song.sectionStart(place.section);
        const int pitch = item.stream.number;
        if (mark && shown(pitch) && start + mark->from < p.end && start + mark->to > p.start)
        {
            const int row = rowOf(pitch) + 1 < drawnRows ? rowOf(pitch) + 1 : rowOf(pitch) - 1;
            notes.text.push_back({scale.toX(std::max(start + mark->from, p.start)), row * h,
                                  decodeUtf8(mark->text),
                                  Style{Role::Accent, Role::Background, kPlain}});
        }
    }
    Region ruler{.bounds = {main.x + keyWidth, main.y, width, rulerHeight},
                 .background = Role::Background,
                 .text = {},
                 .under = {},
                 .over = {}};
    Region songRuler = ruler;
    if (pane_)
    {
        // The song's rows once, from the focused pane, above them all.
        songRuler.bounds = {main.x + keyWidth, pane_->songRuler.y, width, pane_->songRuler.height};
        if (chordRows() > 0 && selectedTrackId)
            addChordStrip(
                ruler, host_.laneChords(*selectedTrackId), song, *selectedTrackId, p.start, p.end,
                h, [&](core::Tick tick) { return scale.toX(tick); }, cell_, host_.ownChords(),
                false, host_.guessed(song));
    }
    if (focused())
        addRuler(pane_ ? songRuler : ruler, scale, p);
    if (selectedTrackId && takeBandRows() > 0)
    {
        addTakeBands(ruler, song, *selectedTrackId, scale, p.start, p.end,
                     (rulerRows() - takeBandRows()) * h, cell_);
    }
    if (const auto playhead = focused() ? playhead_ : pane_->playhead;
        playhead && *playhead >= p.start && *playhead < p.end)
    {
        const int x = scale.toX(*playhead);
        songRuler.over.push_back({{x, 0, 2 * lineWidth, songRuler.bounds.height}, Role::Accent});
        notes.over.push_back({{x, 0, 2 * lineWidth, notesHeight}, Role::Accent, 255});
        lane.over.push_back({{x, 0, 2 * lineWidth, laneHeight}, Role::Accent, 255});
        ruler.over.push_back({{x, 0, 2 * lineWidth, rulerHeight}, Role::Accent, 255});
    }
    // Notes above and below the rows in view, the track's own and its ghosts', each a thin line
    // along that edge for its time (chosen from renders, 28 December 2026): only those scrolling
    // would show, so not those on rows a fold hides. Ghosts and muted notes in grey, under the
    // rest where they meet.
    if (selectedTrack)
    {
        std::vector<Shape> grey;
        std::vector<Shape> coloured;
        const int thickness = std::max(h / 7, 2);
        // A little in from the edge, apart from the line above the lane, which is grey too.
        const int gap = thickness;
        const int topEdgeRow = takeRows(); // below the take lanes, where they cover the top rows
        const auto markHidden = [&](int pitch, core::Tick start, core::Tick end, Role role)
        {
            if (pitch < 0 || pitch > 127 || rowsByPitch.index[pitch] < 0 || end <= p.start ||
                start >= p.end)
            {
                return;
            }
            const int row = rowOf(pitch);
            const bool above = row < topEdgeRow;
            // One the bottom edge cuts off by half or more counts as below it.
            if (!above && row * h + h / 2 < notesHeight)
            {
                return;
            }
            const int x0 = scale.toX(std::max(start, p.start));
            const int x1 = scale.toX(std::min(end, p.end));
            const int y = above ? topEdgeRow * h + gap : notesHeight - gap - thickness;
            (role == Role::Dim ? grey : coloured)
                .push_back({{x0, y, std::max(x1 - x0 - 1, 1), thickness}, role});
        };
        const auto markNotes = [&](const core::EventList& events, bool ghost)
        {
            for (const auto& event : events.all())
            {
                if (event.tick >= p.end)
                {
                    break;
                }
                // A muted note isn't shown as a ghost.
                const auto* note = std::get_if<core::Note>(&event.data);
                if (note != nullptr && !(ghost && event.muted))
                {
                    markHidden(note->pitch, event.tick,
                               event.tick + std::max<core::Tick>(note->duration, 1),
                               ghost || event.muted ? Role::Dim : Role::Note);
                }
            }
        };
        for (const auto ghost : ghosts)
        {
            if (!inBand(ghost))
                markNotes(song.soundingEvents(ghost), true);
        }
        for (const auto& event : taken)
        {
            const auto& note = std::get<core::Note>(event.data);
            markHidden(note.pitch, event.tick, event.tick + std::max<core::Tick>(note.duration, 1),
                       Role::Dim);
        }
        const auto objects = shownChordObjects();
        const auto voicings = shownChordVoicings();
        for (std::size_t i = 0; i < objects.size(); ++i)
        {
            for (const int pitch : voicings[i])
            {
                markHidden(pitch, objects[i].start, objects[i].end(),
                           objects[i].muted ? Role::Dim : Role::Accent);
            }
        }
        markNotes(*targetEvents(), false);
        notes.over.insert(notes.over.end(), grey.begin(), grey.end());
        notes.over.insert(notes.over.end(), coloured.begin(), coloured.end());
    }
    // The band percussion ghosts show in (agreed 28 December 2026): a row for each drum, named
    // by its track's drum map, and a tick for each hit, as when it is matters and its length
    // doesn't.
    if (!band.empty())
    {
        const int rowHeight = bandRowHeight();
        Region names{.bounds = {main.x, notesTop + notesHeight, keyWidth, bandHeight},
                     .background = Role::Background,
                     .text = {},
                     .under = {{{0, 0, keyWidth, bandHeight}, Role::Panel, kBandTint}},
                     .over = {{{0, 0, keyWidth, lineWidth}, Role::Dim}}};
        Region hits{.bounds = {main.x + keyWidth, notesTop + notesHeight, width, bandHeight},
                    .background = Role::Background,
                    .text = {},
                    .under = {{{0, 0, width, bandHeight}, Role::Panel, kBandTint}},
                    .over = {}};
        // What runs the whole height of the notes, as grid lines, the cursor's time, a selection
        // and the playhead do, goes on down the band; but not the sustain's tint, in the notes'
        // colour, as the pedal is the track's own.
        const auto carryDown = [&](const std::vector<Shape>& from, std::vector<Shape>& to)
        {
            for (const auto& shape : from)
            {
                if (shape.rect.y == 0 && shape.rect.height == notesHeight &&
                    shape.role != Role::Note)
                {
                    to.push_back(
                        {{shape.rect.x, 0, shape.rect.width, bandHeight}, shape.role, shape.alpha});
                }
            }
        };
        carryDown(notes.under, hits.under);
        const int inset = std::max(rowHeight / 8, 1);
        const int tick = std::max(cell_.width / 2, 3);
        for (std::size_t row = 0; row < band.size(); ++row)
        {
            const auto& drum = band[row];
            const int y = bandMargin() + static_cast<int>(row) * rowHeight;
            if (row > 0 && band[row - 1].track != drum.track)
            {
                hits.under.push_back({{0, y, width, lineWidth}, Role::Dim, kBandGroupLine});
                names.under.push_back({{0, y, keyWidth, lineWidth}, Role::Dim, kBandGroupLine});
            }
            const auto& drums = song.track(drum.track)->drumMap;
            const bool named = drums && !drums->notes[drum.pitch].empty();
            auto name = decodeUtf8(named ? drums->notes[drum.pitch] : core::pitchName(drum.pitch));
            const auto room = static_cast<std::size_t>(std::max(keyColumns - 1, 0));
            if (name.size() > room)
            {
                name = shortDrumName(name, room);
            }
            names.text.push_back({(keyColumns - 1 - static_cast<int>(name.size())) * cell_.width,
                                  y + (rowHeight - h) / 2,
                                  std::move(name),
                                  {Role::Dim, Role::Background, kPlain}});
            const auto& sounding = song.soundingEvents(drum.track);
            for (const auto& event : sounding.startingIn(p.start, p.end))
            {
                const auto* note = std::get_if<core::Note>(&event.data);
                if (note != nullptr && !event.muted && note->pitch == drum.pitch)
                {
                    hits.under.push_back(
                        {{scale.toX(event.tick), y + inset, tick, rowHeight - 2 * inset},
                         Role::Dim});
                }
            }
        }
        carryDown(notes.over, hits.over);
        hits.over.push_back({{0, 0, width, lineWidth}, Role::Dim});
        frame.push_back(std::move(names));
        frame.push_back(std::move(hits));
    }
    if (!focused())
    {
        // Faded, so the focused pane stands out (chosen from renders, 29 December 2026).
        notes.over.push_back({{0, 0, width, notesHeight}, Role::Background, kPaneFade});
        lane.over.push_back({{0, 0, width, laneHeight}, Role::Background, kPaneFade});
    }
    frame.push_back(std::move(notes));
    frame.push_back(std::move(lane));
    Region keyRuler{.bounds = {main.x, main.y, keyWidth, rulerHeight},
                    .background = Role::Background,
                    .text = {},
                    .under = {},
                    .over = {}};
    if (const auto* fold = activeFold(); fold && !pane_ && keyColumns >= 4)
    {
        keyRuler.text.push_back({0, h, U"Fold", {Role::Accent, Role::Background, kPlain}});
        keyRuler.text.push_back({0,
                                 (2 + tempoRows() + keyRows() + chordRows()) * h,
                                 fold->section ? U"sec" : U"trk",
                                 {Role::Text, Role::Background, kPlain}});
    }
    frame.push_back(std::move(keyRuler));
    frame.push_back(std::move(ruler));
    if (pane_)
    {
        if (focused())
        {
            frame.push_back(
                {.bounds = {main.x, songRuler.bounds.y, keyWidth, songRuler.bounds.height},
                 .background = Role::Background,
                 .text = {},
                 .under = {},
                 .over = {}});
            frame.push_back(std::move(songRuler));
        }
        addPaneTitle(frame);
    }
    if (const int laneRows = takeRows(); laneRows > 0)
    {
        auto takeScale = scale;
        takeScale.x = keyWidth;
        const auto lanes = takeLaneDisplay(song, cursor(), host_.takeChoice());
        // The edited take's label lit, where its lane shows.
        std::optional<TakeLaneCursor> edited;
        if (const auto take = editedTake(); take && lanes.part && !host_.takeChoice())
        {
            const auto& takes = lanes.part->takes;
            const auto found = std::ranges::find(takes, take->take->take, &core::Take::id);
            if (found != takes.end() && &*found == core::targetTake(song, *take)->take)
                edited = TakeLaneCursor{static_cast<std::size_t>(found - takes.begin()) + 1, 0, 0,
                                        std::nullopt};
        }
        frame.push_back(takeLanes(lanes, {main.x, notesTop, main.width, laneRows * h}, takeScale,
                                  cell_, false, edited));
    }
    if ((takeBandRows() > 0 || takeRows() > 0) && notesHeight > 0)
    {
        frame.push_back({.bounds = {main.x, notesTop + takeRows() * h, main.width, lineWidth},
                         .background = Role::BarLine,
                         .text = {},
                         .under = {},
                         .over = {}});
    }

    if (focused())
        addBars(frame, p);
    if (laneChooser_)
    {
        frame.push_back(laneChooser_->region({main.x, laneTopY, keyWidth, h}, main, cell_));
    }
}

// A switch controller's lane, sustain and the other pedals: each time it's down (64 and
// above) a bar along the lane, like a note, with a solid start, lighter where a recorded
// value below 127 holds it partly down, as half-pedalling does (proposed 15 November
// 2026).
void PianoRollView::addPedalRegions(const LaneDrawing& d) const
{
    const auto eventRead = targetEvents();
    const auto events = eventRead->all();
    const int inset = std::max(d.height / 5, 1);
    const int startWidth = std::max(cell_.width / 2, 2);
    // Where a join between takes changes the pedalling, the comp shows it as played: a press
    // as stored, but up where the join lifts it, dashed there; and one the join adds outlined
    // (decided 1 December 2026).
    const auto* played = performedEvents();
    struct Span
    {
        core::Tick from;
        core::Tick to;
    };
    const auto downSpans = [&](std::span<const core::Event> list)
    {
        std::vector<Span> spans;
        std::optional<int> value;
        core::Tick at = 0;
        for (const auto& event : list)
        {
            if (!d.shown.shows(event.data))
                continue;
            if (value && *value >= 64 && event.tick > at)
                spans.push_back({at, event.tick});
            value = d.shown.value(event.data);
            at = event.tick;
        }
        if (value && *value >= 64)
            spans.push_back({at, std::numeric_limits<core::Tick>::max()});
        return spans;
    };
    const auto playedDown = played ? downSpans(played->all()) : std::vector<Span>{};
    const auto storedDown = played ? downSpans(events) : std::vector<Span>{};
    // The parts of [from, to) inside spans and outside them.
    const auto split = [](core::Tick from, core::Tick to, const std::vector<Span>& spans,
                          const auto& inside, const auto& outside)
    {
        auto at = from;
        for (const auto& span : spans)
        {
            if (span.to <= at || span.from >= to)
                continue;
            if (span.from > at)
                outside(at, span.from);
            inside(std::max(span.from, at), std::min(span.to, to));
            at = std::min(span.to, to);
        }
        if (at < to)
            outside(at, to);
    };
    const auto dashed = [&](core::Tick from, core::Tick to, Role role)
    {
        const int a = d.scale.toX(std::max(from, d.page.start));
        const int b = d.scale.toX(std::min(to, d.page.end));
        const int dash = std::max(cell_.width / 2, 2);
        for (int x = a; x < b; x += 2 * dash)
        {
            d.lane.under.push_back(
                {{x, d.height / 2 - d.lineWidth / 2, std::min(dash, b - x), d.lineWidth},
                 role,
                 160});
        }
    };
    std::optional<int> held;
    core::Tick from = d.page.start;
    bool regionStart = false;
    // The region the cursor's on, by its press, or kNone: not an optional, which GCC's release
    // build takes for uninitialised once this is a function of its own.
    constexpr auto kNone = std::numeric_limits<std::size_t>::max();
    const std::size_t onRegion = (inLane_ && focused()) ? laneNote().value_or(kNone) : kNone;
    std::optional<std::size_t> press; // the region being drawn, by its press
    const auto segment = [&](core::Tick to)
    {
        if (!held || *held < 64 || to <= d.page.start || from >= d.page.end)
        {
            return;
        }
        // Fully down as a note's start is bright; partly down lighter, by how far.
        const auto alpha = static_cast<std::uint8_t>(60 + (*held - 64) * 100 / 63);
        // The region the cursor's in, in the brightest colour, as a current event is.
        // And those a selection takes in its colour, as notes are (decided 16 November 2026).
        // A muted region in grey (decided 8 December 2026).
        const auto role = press && *press == onRegion ? Role::Text
                          : press && std::ranges::binary_search(d.taken, *press)
                              ? Role::NoteSelected
                          : press && events[*press].muted ? Role::Dim
                                                          : Role::Note;
        const auto down = [&](core::Tick a, core::Tick b)
        {
            const int x0 = d.scale.toX(std::max(a, d.page.start));
            const int x1 = d.scale.toX(std::min(b, d.page.end));
            if (x1 <= x0)
            {
                return;
            }
            d.lane.under.push_back({{x0, inset, x1 - x0, d.height - 2 * inset}, role, alpha});
            if (regionStart && a == from && from >= d.page.start)
            {
                d.lane.under.push_back(
                    {{x0, inset, std::min(startWidth, x1 - x0), d.height - 2 * inset}, role, 255});
            }
        };
        if (played)
        {
            split(from, to, playedDown, down,
                  [&](core::Tick a, core::Tick b) { dashed(a, b, role); });
        }
        else
        {
            down(from, to);
        }
    };
    for (std::size_t i = 0; i < events.size(); ++i)
    {
        const auto& event = events[i];
        if (event.tick >= d.page.end)
        {
            break;
        }
        if (!d.shown.shows(event.data))
        {
            continue;
        }
        const int value = d.shown.value(event.data);
        segment(event.tick);
        regionStart = (!held || *held < 64) && value >= 64;
        if (regionStart)
        {
            press = i;
        }
        held = value;
        from = event.tick;
    }
    segment(d.page.end);
    // Presses the join adds, outlined, as they can't be edited.
    for (const auto& span : playedDown)
    {
        split(
            std::max(span.from, d.page.start), std::min(span.to, d.page.end), storedDown,
            [](core::Tick, core::Tick) {},
            [&](core::Tick a, core::Tick b)
            {
                const int x0 = d.scale.toX(a);
                const int x1 = d.scale.toX(b);
                if (x1 <= x0)
                    return;
                const Rect box{x0, inset, x1 - x0, d.height - 2 * inset};
                const int t = d.lineWidth;
                for (const Rect side : {Rect{box.x, box.y, box.width, t},
                                        Rect{box.x, box.y + box.height - t, box.width, t},
                                        Rect{box.x, box.y, t, box.height},
                                        Rect{box.x + box.width - t, box.y, t, box.height}})
                {
                    d.lane.under.push_back({side, Role::Note, 200});
                }
            });
    }
    // The join inspector's pedal: what the join does to it, the first press it lifts or adds
    // from the join labelled where it does (decided 2 December 2026).
    if (const auto* item = joinLaneItem(d.shown); item && played)
    {
        const auto& place = joinInspector_->place();
        const auto& song = document_.song();
        const auto at = song.sectionStart(place.section) + place.join.at;
        const auto name = joinItemName(*item);
        // Where it happens, and where its label goes: a lifted press's at the start of its
        // dashes, an added one's after its outline, clear of it.
        struct Label
        {
            core::Tick at;
            core::Tick x;
            std::string text;
        };
        std::optional<Label> label;
        const auto note = [&](core::Tick a, core::Tick x, std::string text)
        {
            if (a >= at && (!label || a < label->at))
                label = Label{a, x, std::move(text)};
        };
        for (const auto& span : storedDown)
            split(
                span.from, span.to, playedDown, [](core::Tick, core::Tick) {},
                [&](core::Tick a, core::Tick)
                { note(a, a, name + " lifted at " + joinPlaceText(meter(), a)); });
        for (const auto& span : playedDown)
            split(
                span.from, span.to, storedDown, [](core::Tick, core::Tick) {},
                [&](core::Tick a, core::Tick b) { note(a, b, name + " held by the join"); });
        if (label && label->x >= d.page.start && label->x < d.page.end)
        {
            d.lane.text.push_back({d.scale.toX(label->x) + cell_.width / 2, 0,
                                   decodeUtf8(label->text),
                                   Style{Role::Accent, Role::Background, kPlain}});
        }
    }
    // Between regions, a thin line where the cursor is, as between a controller's events.
    if ((inLane_ && focused()) && onRegion == kNone && time_ >= d.page.start && time_ < d.page.end)
    {
        d.lane.over.push_back({{d.scale.toX(time_), 0, d.lineWidth, d.height}, Role::Text, 255});
    }
}

const core::JoinItem* PianoRollView::joinLaneItem(const core::Lane& shown) const
{
    const auto* item = joinInspector_ ? joinInspector_->focused() : nullptr;
    if (item == nullptr)
        return nullptr;
    const auto stream = laneStream(shown);
    return stream && *stream == item->stream ? item : nullptr;
}

// The track's events as performed (see Song::performedEvents), where a join between takes makes
// them differ from the comp being shown; none for a take being edited, which shows its own.
const core::EventList* PianoRollView::performedEvents() const
{
    const auto id = trackId();
    const auto target = editTarget();
    if (!id || (target && target->take))
        return nullptr;
    const auto& song = document_.song();
    const auto& performed = song.performedEvents(*id);
    return &performed == &song.events(*id) ? nullptr : &performed;
}

// A controller's lane: a bar for each event, up from the bottom, or for pitch bend up or
// down from the middle, as bright as velocity's, and a faint line joining them at the value
// each holds until the next, as it sounds (decided 15 November 2026).
void PianoRollView::addControllerValues(const LaneDrawing& d) const
{
    const auto search = host_.searchQuery();
    const auto source = laneSource();
    const auto points = source->points();
    const int base = d.shown.kind == core::Lane::Kind::PitchBend ? d.y(0) : d.height;
    const auto onEvent = laneNote();
    addRamps(d);
    // Where a join between takes changes the values, the line follows them as played, and a
    // value the join adds is a hollow dot, as it can't be edited (decided 1 December 2026).
    const auto* played = tempoLane() ? nullptr : performedEvents();
    LaneValues values{.area = {.width = d.width,
                               .lineWidth = d.lineWidth,
                               .low = d.low,
                               .high = d.high,
                               .top = d.top,
                               .floor = d.floor},
                      .base = base,
                      .stemWidth = std::max(2 * d.lineWidth, 2),
                      .held = std::nullopt,
                      .lineRole = Role::Note,
                      .lineAlpha = kHeldLine,
                      .marks = {},
                      .fill = std::nullopt,
                      .stemGap = 0};
    std::vector<int> xs; // of the points on the page, for their dots' sizes
    for (std::size_t i = 0; i < points.size() && points[i].tick < d.page.end; ++i)
    {
        const auto& point = points[i];
        // A muted event in grey, and not in the value held, as it isn't heard (decided
        // 8 December 2026).
        const bool muted = point.muted;
        if (point.tick < d.page.start)
        {
            if (!muted && played == nullptr)
                values.held = point.value;
            continue;
        }
        const bool here = (inLane_ && focused()) && onEvent == point.index;
        const bool picked = std::ranges::binary_search(d.taken, point.index);
        const bool matched = search && source->matches(*search, point);
        // A ramp's points in its colour, as its own (decided 17 November 2026).
        const bool owned = point.owned;
        const auto role = here      ? Role::Text
                          : picked  ? Role::NoteSelected
                          : muted   ? Role::Dim
                          : matched ? Role::Match
                          : owned   ? Role::Accent
                                    : Role::Note;
        // A dot at its value, in the bar's colour at full strength, so even a small value's
        // event shows, and which is current (decided 15 November 2026, after use).
        values.marks.push_back({.x = d.scale.toX(point.tick),
                                .value = point.value,
                                .holds = played == nullptr && !muted,
                                .stem = true,
                                .role = role,
                                .stemAlpha = here    ? std::uint8_t{255}
                                             : muted ? kMutedNote
                                                     : kControllerBar,
                                .dot = LaneDot::Solid,
                                .dotSize = 0});
        xs.push_back(values.marks.back().x);
    }
    const auto dots = laneDotSizes(xs, d.lineWidth);
    for (std::size_t i = 0; i < dots.size(); ++i)
        values.marks[i].dotSize = dots[i];
    addLaneValues(d.lane, values);
    if (played != nullptr)
    {
        // The line through what plays, the points having drawn none, with a ring where the
        // join adds a value: the track's own events tell those apart.
        values.held.reset();
        values.marks.clear();
        xs.clear();
        const auto eventRead = targetEvents();
        const auto events = eventRead->all();
        std::vector<std::size_t> ringAt; // each mark's place in xs
        for (const auto& event : played->all())
        {
            if (event.tick >= d.page.end)
                break;
            if (!d.shown.shows(event.data))
                continue;
            const int value = d.shown.value(event.data);
            if (event.tick < d.page.start)
            {
                if (!event.muted)
                    values.held = value;
                continue;
            }
            // The rings' sizes are from every value the lane shows on the page, muted ones too.
            xs.push_back(d.scale.toX(event.tick));
            if (event.muted)
                continue;
            const bool own = std::ranges::find(events, event) != events.end();
            values.marks.push_back({.x = xs.back(),
                                    .value = value,
                                    .holds = true,
                                    .stem = false,
                                    .role = Role::Note,
                                    .stemAlpha = 255,
                                    .dot = own ? LaneDot::None : LaneDot::Hollow,
                                    .dotSize = 0});
            ringAt.push_back(xs.size() - 1);
        }
        const auto rings = laneDotSizes(xs, d.lineWidth);
        for (std::size_t i = 0; i < values.marks.size(); ++i)
            values.marks[i].dotSize = rings[ringAt[i]];
        addLaneValues(d.lane, values);
    }
    if (isPedalLane())
    {
        // The line between up and down, in a pedal's values.
        d.lane.under.push_back({{0, d.y(64), d.width, d.lineWidth}, Role::BarLine, 255});
    }
    if (d.shown.kind == core::Lane::Kind::PitchBend)
    {
        d.lane.under.push_back({{0, base, d.width, d.lineWidth}, Role::BarLine, 255});
    }
    // The join inspector's controller, bend or aftertouch: from the join to the incoming take's
    // first event, each value its rules could give, the one chosen solid and the others dashed,
    // each labelled, as in the mock-ups (decided 2 December 2026).
    if (const auto* item = joinLaneItem(d.shown))
    {
        const auto& place = joinInspector_->place();
        const auto start = document_.song().sectionStart(place.section);
        const auto at = start + place.join.at;
        // To the incoming take's next event, or with none, a beat on: the lane's own line shows
        // the value held from there.
        const auto until =
            item->nextAt ? start + *item->nextAt : at + document_.song().ppqn().quarter();
        if (at < d.page.end && until > d.page.start)
        {
            const int x0 = d.scale.toX(std::max(at, d.page.start));
            const int x1 = std::max(d.scale.toX(std::min(until, d.page.end)), x0 + 2 * cell_.width);
            struct Label
            {
                int y;
                std::u32string text;
                bool chosen;
            };
            std::vector<Label> labels;
            for (const auto rule : core::joinRules(item->stream))
            {
                const auto text = joinValueLabel(*item, rule, place.join);
                if (!text)
                    continue;
                const int value = rule == core::JoinRule::Carry     ? *item->carried
                                  : rule == core::JoinRule::AtEntry ? *item->entry
                                                                    : *item->next;
                const int y = d.y(value);
                const bool chosen = rule == item->rule;
                if (chosen)
                {
                    d.lane.under.push_back({{x0, y, x1 - x0, d.lineWidth}, Role::Accent, 255});
                }
                else
                {
                    const int dash = std::max(cell_.width / 2, 2);
                    for (int x = x0; x < x1; x += 2 * dash)
                        d.lane.under.push_back(
                            {{x, y, std::min(dash, x1 - x), d.lineWidth}, Role::Dim, 255});
                }
                labels.push_back({y - cell_.height, decodeUtf8(*text), chosen});
            }
            // Above their lines, a row each, kept apart and within the lane.
            std::ranges::sort(labels, {}, &Label::y);
            for (std::size_t i = 0; i < labels.size(); ++i)
            {
                labels[i].y = std::max(labels[i].y, 0);
                if (i > 0)
                    labels[i].y = std::max(labels[i].y, labels[i - 1].y + cell_.height);
            }
            const int over = labels.empty() ? 0 : labels.back().y + cell_.height - d.height;
            for (auto& label : labels)
            {
                label.y = std::max(label.y - std::max(over, 0), 0);
                const int wide = static_cast<int>(label.text.size()) * cell_.width;
                // After the lines, as their shapes would show through text over them; or
                // where they run off the page, after the join.
                const int after = x1 + cell_.width / 2;
                const int x = after + wide <= d.width
                                  ? after
                                  : std::max(std::min(x0 + cell_.width / 2, d.width - wide), 0);
                d.lane.text.push_back({x, label.y, std::move(label.text),
                                       label.chosen ? Style{Role::Accent, Role::Background, kBold}
                                                    : Style{Role::Dim, Role::Background, kPlain}});
            }
        }
    }
    // Between events, where nothing's lit, a thin line in the brightest colour at the
    // cursor's time, where an event would go (decided 15 November 2026, after use, as H and
    // L moved nothing to be seen in the lane).
    if ((inLane_ && focused()) && !onEvent && time_ >= d.page.start && time_ < d.page.end)
    {
        d.lane.over.push_back({{d.scale.toX(time_), 0, d.lineWidth, d.height}, Role::Text, 255});
    }
}

// The view's bar: the track and its grid, then the page, its section and bars, and where
// the cursor is. The grid is here as the track's own, not in the status line with what's
// the same in every view (decided 12 November 2026), padded so what follows stays put; the
// note a new one would be is in the inspector, being the cursor's (decided November 2026).
void PianoRollView::addHeader(Frame& frame, const Page& p) const
{
    const auto& song = document_.song();
    std::vector<BarPair> left;
    std::vector<BarPair> right;
    if (const auto track = trackId())
    {
        left = trackPairs(song, track_ + 1);
        // After the output, before what comes and goes from track to track.
        left.insert(left.begin() + std::min<std::ptrdiff_t>(3, std::ssize(left)),
                    BarPair{"Grid:", padText(core::toString(grid()), 5, false), kDropGrid});
        const auto nameWidth = static_cast<int>(decodeUtf8(left.front().value).size());
        const bool compact = width_ / cell_.width < 92 + nameWidth;
        if (const auto edited = editedTake())
        {
            // The take edited, and whether it's what's heard at the cursor.
            const auto number = std::to_string(edited->take->take);
            const auto found = core::targetTake(song, *edited);
            const auto* part = song.sections()[found->section]->content(*track);
            const auto at = time_ - song.sectionStart(found->section);
            const bool heard = found->section == song.sectionAt(time_) &&
                               core::activeSource(*part, at) == edited->take->take;
            left[1].drop = kDropSection;      // channel
            left[2].drop = kDropQuantise + 1; // output
            left.insert(
                left.begin() + (compact ? 0 : 1),
                BarPair{compact ? "Edit:" : "Editing:", (compact ? "T" : "Take ") + number +
                                                            (heard     ? ""
                                                             : compact ? " unheard"
                                                                       : ", not playing here")});
        }
        else if (const auto* part = song.sections()[p.section]->content(*track);
                 part && core::hasComping(*part) && !host_.takeChoice())
        {
            const auto source = core::activeSource(*part, time_ - song.sectionStart(p.section));
            const auto take = std::ranges::find(part->takes, source, &core::Take::id);
            const auto target = take == part->takes.end()
                                    ? std::string{"Part"}
                                    : (compact ? "T" : "Take ") + std::to_string(take->id);
            // Keep the edit destination visible when the header is too narrow for the track's
            // full name and routing as well.
            left[1].drop = kDropSection;      // channel
            left[2].drop = kDropQuantise + 1; // output
            left.insert(left.begin() + (compact ? 0 : 1),
                        BarPair{compact ? "Edit:" : "Editing:", target});
        }
    }
    else
    {
        left.push_back({"No tracks", {}});
    }
    right.push_back({"Section:", song.sections()[p.section]->name(), kDropSection});
    right.push_back({"Bars:",
                     p.firstBar == p.lastBar
                         ? std::to_string(p.firstBar)
                         : std::to_string(p.firstBar) + "–" + std::to_string(p.lastBar),
                     kDropBars});
    std::ranges::move(cursorPlacePairs(song, meter(), time_, trackId()), std::back_inserter(right));
    frame.push_back(labelledBar(left, right, layout_.top[0], width_, cell_));
}

void PianoRollView::addBars(Frame& frame, const Page& p) const
{
    if (layout_.top.empty())
        return;
    if (layout_.top.size() > 1)
        addHeader(frame, p);
    const auto& song = document_.song();
    if (joinInspector_)
    {
        frame.push_back(joinInspectorRegion(*joinInspector_, song, layout_.top.back(), cell_));
        return;
    }
    if (const auto join = currentJoin())
    {
        const auto* part = song.sections()[join->section]->content(join->track);
        frame.push_back(joinPanelRegion(*join, core::joinItems(*part, join->join), song,
                                        layout_.top.back(), cell_));
        return;
    }
    Rect listAt{};
    auto inspector = inspectorRegion(inspection(), layout_.top.back(), width_, cell_,
                                     static_cast<int>(positionText(meter(), lastTick()).size()),
                                     &editor_, &listAt, true);
    if (trackId())
    {
        addChord(inspector);
        addNewNote(inspector, *song.tracks()[track_]);
    }
    frame.push_back(std::move(inspector));
    // A field's list of choices, such as a ramp's shapes, over the view below.
    addChoiceList(frame, &editor_, listAt, {0, 0, width_, layout_.main.y + layout_.main.height},
                  cell_);
}

void PianoRollView::addNewNote(Region& inspector, const core::Track& track) const
{
    // At the inspector's right, stacked: the note o would add where the cursor is, its length
    // and velocity, dim as e doesn't edit them; left out where the fields need the room, while
    // editing, when Keep and Cancel take its corner, and in the lane, where no note is added
    // (decided 17 November 2026, after use).
    if (editor_.panel() || inLane_)
    {
        return;
    }
    const Style label{Role::Dim, Role::Panel, kPlain};
    const std::array<std::pair<std::u32string, std::u32string>, 2> rows{{
        {U"Length:", decodeUtf8(track.noteLength ? core::toString(*track.noteLength) : "grid")},
        {U"Velocity:", decodeUtf8(std::to_string(track.noteVelocity))},
    }};
    const std::u32string title = U"New note";
    std::size_t labels = 0;
    std::size_t values = 0;
    for (const auto& [name, value] : rows)
    {
        labels = std::max(labels, name.size());
        values = std::max(values, value.size());
    }
    const auto wide = std::max(title.size(), labels + 1 + std::max<std::size_t>(values, 4));
    const int margin = BarSpacing::forCell(cell_).margin;
    const int x = inspector.bounds.width - margin - static_cast<int>(wide) * cell_.width;
    int used = 0;
    for (const auto& run : inspector.text)
    {
        // Not the Keep and Cancel buttons, on their own row at the right.
        if (run.y < panelButtonsY(inspector.bounds, cell_))
        {
            used = std::max(used, run.x + static_cast<int>(run.text.size()) * cell_.width);
        }
    }
    if (x < used + 3 * cell_.width || cell_.height * 3 > inspector.bounds.height)
    {
        return;
    }
    const int top = cell_.height / 4;
    inspector.text.push_back({x, top, title, label});
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const int y = top + static_cast<int>(i + 1) * cell_.height;
        inspector.text.push_back({x, y, rows[i].first, label});
        inspector.text.push_back(
            {x + static_cast<int>(labels + 1) * cell_.width, y, rows[i].second, label});
    }
}

std::string PianoRollView::position(core::Tick tick) const
{
    return positionText(meter(), tick);
}

SongCursor PianoRollView::cursor() const
{
    return {.track = trackId(), .tick = time_, .pitch = pitch_};
}

void PianoRollView::setCursor(const SongCursor& cursor)
{
    // From the conductor's list, the track the piano roll was last on.
    auto track = track_;
    if (cursor.track)
    {
        const auto tracks = document_.song().tracks();
        const auto it =
            std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == *cursor.track; });
        if (it != tracks.end())
        {
            track = static_cast<std::size_t>(it - tracks.begin());
        }
    }
    // Coming to a time outside the view, or to another track, whole bars again, as a track
    // opens; otherwise the view stays as it was left.
    const auto tick = std::clamp<core::Tick>(cursor.tick, 0, lastTick());
    const bool fresh = !opened_ || track != track_;
    if (fresh)
    {
        showTrack(track, cursor.pitch);
    }
    else if (cursor.pitch)
    {
        moveToPitch(*cursor.pitch);
    }
    time_ = tick;
    if ((fresh && !pane_) || tick < viewStart_ || tick >= viewEnd(viewStart_))
    {
        align();
    }
}

void PianoRollView::open(const SongCursor& cursor)
{
    foldCache_.reset();
    openedBars_.reset();
    inLane_ = false;
    setCursor(cursor);
    align();
}

void PianoRollView::openBars(const SongCursor& cursor, core::Tick from, core::Tick to)
{
    open(cursor);
    const auto& m = meter();
    const auto bars = m.toBarBeatTick(std::max(to - 1, from)).bar - m.toBarBeatTick(from).bar + 1;
    openedBars_ = std::clamp<std::int64_t>(bars, 1, kPageSizes.back());
    viewStart_ = from;
    viewLength_.reset();
}

core::EditPlace PianoRollView::place() const
{
    return placeWith(trackId(), time_,
                     PianoRollState{.pitch = pitch_,
                                    .topPitch = topPitch_,
                                    .pageSize = pageSize_,
                                    .viewStart = viewStart_,
                                    .viewLength = viewLength_});
}

void PianoRollView::restore(const core::EditPlace& place)
{
    heldChord_.reset();
    refresh();
    setCursor({.track = place.track, .tick = place.tick, .pitch = std::nullopt});
    // The view as it was, when the change was made in the piano roll.
    if (const auto state = pianoRollStateOf(place))
    {
        pitch_ = state->pitch;
        topPitch_ = state->topPitch;
        pageSize_ = std::min(state->pageSize, kPageSizes.size() - 1);
        viewStart_ = state->viewStart;
        viewLength_ = state->viewLength;
        turn(time_);
        follow();
    }
}

void PianoRollView::refresh()
{
    foldCache_.reset();
    const auto tracks = document_.song().tracks();
    // The same track, wherever it is now, or if it's gone the one in its place.
    const auto same =
        std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == shownTrack_; });
    if (same != tracks.end())
        track_ = static_cast<std::size_t>(same - tracks.begin());
    track_ = tracks.empty() ? 0 : std::min(track_, tracks.size() - 1);
    if (opened_)
        shownTrack_ = trackId();
    if (waiting_ && waiting_->selection.anchor.track != trackId())
        waiting_.reset(); // on a track that's gone
    if (!editedTake())
        editTake(std::nullopt);
    if (focused())
        followChordObject();
    moveTo(time_);
    follow();
    chordsShown_.reset();
    if (const auto id = trackId())
    {
        const auto objects = shownChordObjects();
        chordsShown_ = ChordsShown{.track = *id,
                                   .objects = {objects.begin(), objects.end()},
                                   .voicings = shownChordVoicings()};
    }
}

void PianoRollView::followChordObject()
{
    // The chord object the cursor was in, as last shown, rather than a note of the track's own.
    const auto id = trackId();
    if (!chordsShown_ || inLane_ || !id || chordsShown_->track != *id)
        return;
    const auto& old = *chordsShown_;
    std::optional<std::size_t> was;
    for (std::size_t i = 0; i < old.objects.size(); ++i)
    {
        const auto& pitches = old.voicings[i];
        if (old.objects[i].start <= time_ && time_ < old.objects[i].end() && !pitches.empty() &&
            pitches.front() <= pitch_ && pitch_ <= pitches.back())
            was = i;
    }
    if (!was || (currentNote() && heldChord_ != was))
        return;
    // Still starting there, but with its notes no longer about the cursor's pitch.
    const auto objects = shownChordObjects();
    const auto now = std::ranges::find(objects, old.objects[*was].start, &core::ChordObject::start);
    if (now == objects.end() || time_ >= now->end())
        return;
    const auto index = static_cast<std::size_t>(now - objects.begin());
    const auto voicings = shownChordVoicings();
    const auto& pitches = voicings[index];
    if (pitches.empty() || (pitches.front() <= pitch_ && pitch_ <= pitches.back()))
        return;
    moveToPitch(std::clamp(int{pitch_}, pitches.front(), pitches.back()));
    heldChord_ = index;
}

void PianoRollView::showSong()
{
    track_ = 0;
    shownTrack_.reset();
    waiting_.reset();
    editTake(std::nullopt);
    time_ = 0;
    viewStart_ = 0;
    viewLength_.reset();
    pitch_ = 60;
    topPitch_ = 72;
    barOffset_.reset();
    pageSize_ = kDefaultPageSize;
    playhead_.reset();
    opened_ = false;
    pitches_.clear();
    pageSizes_.clear();
    folds_.clear();
    foldCache_.reset();
}

void PianoRollView::showPlayhead(core::Tick playhead, Follow follow)
{
    // The pages turn with the playhead, and following, the cursor goes with it too; if not,
    // the view comes back to the cursor when playback stops.
    playhead_ = playhead;
    if (follow == Follow::Cursor)
    {
        moveTo(playhead);
    }
    else if (follow == Follow::View)
    {
        turn(playhead);
    }
}

void PianoRollView::stopPlayhead(std::optional<core::Tick> cursorTo)
{
    playhead_.reset();
    moveTo(cursorTo.value_or(time_));
}

namespace
{

bool sameStream(const core::Lane& a, const core::Lane& b)
{
    return a.kind == b.kind &&
           (a.kind != core::Lane::Kind::Controller || a.controller == b.controller);
}

} // namespace

std::optional<JoinPlace> PianoRollView::currentJoin() const
{
    if (!focused())
        return std::nullopt;
    const auto id = trackId();
    if (!id || typing() || editedTake())
        return std::nullopt;
    if (inLane_ ? (laneNote().has_value() || currentRamp().has_value()) : currentNote().has_value())
        return std::nullopt;
    const auto& song = document_.song();
    const auto section = song.sectionAt(time_);
    if (section >= song.sections().size())
        return std::nullopt;
    const auto* part = song.sections()[section]->content(*id);
    if (part == nullptr)
        return std::nullopt;
    const auto start = song.sectionStart(section);
    for (const auto& join : core::partJoins(*part))
    {
        if (start + join.at == time_)
            return JoinPlace{*id, section, join};
    }
    return std::nullopt;
}

std::optional<std::size_t> PianoRollView::currentRamp() const
{
    if (!focused())
        return std::nullopt;
    const auto id = trackId();
    if (!inLane_ || !id || velocityLane() || isSwitchLane())
    {
        return std::nullopt;
    }
    const auto shown = lane();
    const auto ramps = laneRamps();
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        if (sameStream(ramps[i].lane, shown) && ramps[i].start <= time_ && time_ <= ramps[i].end())
        {
            return i;
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> PianoRollView::currentChordObject() const
{
    if (!focused())
        return std::nullopt;
    if (holdsChordObject())
    {
        return heldChord_;
    }
    if (inLane_ || !trackId() || currentNote())
    {
        return std::nullopt;
    }
    return chordObjectUnderCursor();
}

bool PianoRollView::holdsChordObject() const
{
    return heldChord_ && !inLane_ && trackId() && chordObjectUnderCursor() == heldChord_;
}

std::optional<std::size_t> PianoRollView::chordObjectUnderCursor() const
{
    const auto objects = shownChordObjects();
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].start <= time_ && time_ < objects[i].end())
        {
            const auto voicings = shownChordVoicings();
            const auto& pitches = voicings[i];
            if (!pitches.empty() && pitches.front() <= pitch_ && pitch_ <= pitches.back())
            {
                return i;
            }
            return std::nullopt; // two never overlap, so no other is here
        }
    }
    return std::nullopt;
}

std::optional<core::ControllerRamp> PianoRollView::draftRamp() const
{
    if (!rampDraft_)
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    if (rampDraft_->lane.kind == core::Lane::Kind::Tempo)
    {
        const auto tempoRamps = song.tempoRamps();
        return rampDraft_->index < tempoRamps.size()
                   ? std::optional{ConductorLaneSource::laneRamp(tempoRamps[rampDraft_->index])}
                   : std::nullopt;
    }
    if (!song.track(rampDraft_->track))
    {
        return std::nullopt;
    }
    const auto ramps = song.ramps(rampDraft_->track);
    return rampDraft_->index < ramps.size() ? std::optional{ramps[rampDraft_->index]}
                                            : std::nullopt;
}

Inspection PianoRollView::rampInspection(const core::ControllerRamp& ramp) const
{
    return ui::rampInspection(ramp, meter());
}

bool PianoRollView::rampTaken() const
{
    if (!laneSelecting())
    {
        return false;
    }
    const auto source = laneSource();
    return std::ranges::any_of(laneTaken(),
                               [&](std::size_t index) { return source->point(index)->owned; });
}

bool PianoRollView::makeRamp()
{
    const auto id = trackId();
    if (!id)
    {
        return false;
    }
    const bool tempo = tempoLane();
    if (const auto take = tempo ? std::nullopt : editedTake())
    {
        host_.refuse("Ramps belong to the part, not a take: make them on the comp",
                     MessageKind::Information);
        return true;
    }
    const auto shown = lane();
    if (!tempo && (velocityLane() || isSwitchLane() || !core::rampable(shown)))
    {
        host_.refuse(", c r ramps a continuous controller, pitch bend or aftertouch: , c c chooses "
                     "one",
                     MessageKind::Information);
        return true;
    }
    // From one end of the selection to the other, or across an object's time or the cursor's
    // bar, ending on its last tick so ramps on bars one after another don't touch.
    core::Tick start = 0;
    core::Tick end = 0;
    if (laneSelecting())
    {
        const auto selection = *visual();
        start = selection.span ? selection.span->first : std::min(selection.anchor.tick, time_);
        end = selection.span ? selection.span->second - 1 : std::max(selection.anchor.tick, time_);
    }
    else
    {
        const auto& m = meter();
        const auto bar = m.toBarBeatTick(time_).bar;
        start = m.barStart(bar);
        end = m.barStart(bar + 1) - 1;
    }
    if (end <= start)
    {
        host_.refuse("A ramp needs time to go from one value to another: select more than one "
                     "place",
                     MessageKind::Information);
        return true;
    }
    core::ControllerRamp ramp{.lane = shown,
                              .start = start,
                              .length = end - start,
                              .from = heldValue(start),
                              .to = heldValue(end)};
    if (tempo)
    {
        ramp.density = core::TempoRamp::kDefaultDensity; // fewer than a controller's
    }
    if (const auto refusal = tempo ? std::nullopt : host_.eventEditRefusal(*id))
    {
        host_.refuse(*refusal);
        return true;
    }
    auto song = document_.song();
    const auto made = changeRamp(song, *id, RampOp::Add, 0, ramp);
    if (!made.done())
    {
        host_.refuse(rampRefusal(made, song, shown, *id, meter()), MessageKind::Warning);
        return true;
    }
    // Made inside the panel's group, so cancelling it makes no ramp.
    document_.beginGroup({}, place());
    if (!document_.edit(tempo ? "Make a tempo ramp" : "Ramp " + laneLabel() + " in " + trackName(),
                        place(), [&](core::Song& s) { changeRamp(s, *id, RampOp::Add, 0, ramp); }))
    {
        document_.cancelGroup();
        if (auto why = document_.takeRefusal())
        {
            host_.refuse(std::move(*why));
        }
        return true;
    }
    host_.endSelection();
    if (time_ < ramp.start || time_ > ramp.end())
    {
        moveTo(ramp.start);
    }
    return openRamp(made.index, true);
}

bool PianoRollView::openRamp(std::size_t index, bool created)
{
    const auto id = *trackId();
    const auto ramps = laneRamps();
    if (index >= ramps.size())
    {
        if (created)
        {
            document_.cancelGroup();
        }
        return false;
    }
    rampDraft_ = RampDraft{id, index, created, ramps[index].lane};
    // A new ramp opens on From, the first of its values (asked for 17 November 2026); a new
    // tempo ramp on To, as it starts at the tempo there and where it goes is what's set
    // (decided 8 December 2026).
    const std::string_view first = !created ? std::string_view{} : tempoLane() ? "To" : "From";
    if (!editor_.openPanel(inspection(), document_, place(), first, created))
    {
        rampDraft_.reset();
        return false;
    }
    host_.startTyping();
    refresh();
    return true;
}

std::optional<std::string> PianoRollView::setRampField(const std::string& heading,
                                                       const std::string& text)
{
    auto ramp = draftRamp();
    if (!ramp)
    {
        return "There's no ramp here";
    }
    const auto& m = meter();
    const auto position = [&](core::Tick from) -> std::variant<core::Tick, std::string>
    {
        const auto moved =
            setInspectorField({from, core::ControlChange{0, 0}}, "Position", text, m);
        if (const auto* why = std::get_if<std::string>(&moved))
        {
            return *why;
        }
        return std::get<core::Event>(moved).tick;
    };
    if (heading == "Start" || heading == "End")
    {
        // Each end on its own, the other staying where it is.
        const auto moved = position(heading == "Start" ? ramp->start : ramp->end());
        if (const auto* why = std::get_if<std::string>(&moved))
        {
            return *why;
        }
        const auto tick = std::get<core::Tick>(moved);
        const auto end = heading == "Start" ? ramp->end() : tick;
        const auto start = heading == "Start" ? tick : ramp->start;
        if (end <= start)
        {
            return std::string{"A ramp has to end after it starts"};
        }
        ramp->start = start;
        ramp->length = end - start;
    }
    else if (auto why = ui::setRampField(*ramp, heading, text))
    {
        return why;
    }
    return applyRamp(*ramp);
}

std::optional<std::string> PianoRollView::stepRampField(const std::string& heading, int steps)
{
    auto ramp = draftRamp();
    if (!ramp)
    {
        return std::nullopt;
    }
    if (heading == "Start" || heading == "End")
    {
        // A grid step, the other end staying where it is.
        const auto by = steps * gridTicks();
        if (heading == "Start")
        {
            const auto start = std::max<core::Tick>(ramp->start + by, 0);
            ramp->length = ramp->end() - start;
            ramp->start = start;
        }
        else
        {
            ramp->length += by;
        }
        if (ramp->length <= 0)
        {
            return std::string{"A ramp has to end after it starts"};
        }
    }
    else if (!ui::stepRampField(*ramp, heading, steps))
    {
        return std::nullopt;
    }
    return applyRamp(*ramp);
}

std::optional<std::string> PianoRollView::applyRamp(const core::ControllerRamp& ramp)
{
    // Each change made at once, to see and hear, the panel's group making them one undo
    // step.
    const auto id = rampDraft_->track;
    const bool tempo = ramp.lane.kind == core::Lane::Kind::Tempo;
    auto song = document_.song();
    const auto changed = changeRamp(song, id, RampOp::Replace, rampDraft_->index, ramp);
    if (!changed.done())
    {
        return rampRefusal(changed, song, ramp.lane, id, meter());
    }
    if (const auto refusal = tempo ? std::nullopt : host_.eventEditRefusal(id))
    {
        return *refusal;
    }
    const auto title = !rampDraft_->created ? "Change " + rampName(ramp.lane)
                       : tempo              ? std::string{"Make a tempo ramp"}
                                            : "Ramp " + toString(ramp.lane) + " in " + trackName();
    document_.edit(title, place(), [&](core::Song& s)
                   { changeRamp(s, id, RampOp::Replace, rampDraft_->index, ramp); });
    if (auto why = document_.takeRefusal())
    {
        return why;
    }
    rampDraft_->index = changed.index;
    if (time_ < ramp.start || time_ > ramp.end())
    {
        moveTo(std::clamp(time_, ramp.start, ramp.end()));
    }
    refresh();
    return std::nullopt;
}

void PianoRollView::cancelEditing()
{
    if (joinInspector_)
    {
        joinInspector_->cancel();
        joinInspector_.reset();
        host_.stopTyping();
    }
    if (editor_.panel())
    {
        editor_.abandon();
        host_.stopTyping();
    }
    rampDraft_.reset();
    chordDraft_.reset();
    refresh();
}

void PianoRollView::inspectJoin(JoinInspector inspector, core::Tick at)
{
    const auto track = inspector.place().track;
    joinInspector_.emplace(std::move(inspector));
    auto here = cursor();
    here.track = track;
    here.tick = at;
    setCursor(here);
    showJoinItem();
    host_.startTyping();
    refresh();
}

void PianoRollView::showJoinItem()
{
    // A note's overlap brings its pitch into view, the cursor on it (decided 2 December 2026).
    const auto* item = joinInspector_->focused();
    if (item != nullptr && item->stream.kind == core::JoinStream::Kind::Note && !inLane_)
    {
        auto here = cursor();
        here.pitch = item->stream.number;
        setCursor(here);
    }
}

void PianoRollView::typeInJoin(char32_t character)
{
    auto& inspector = *joinInspector_;
    std::optional<std::string> why;
    if (character == U' ')
    {
        host_.togglePlayback(); // to hear the rules as they're chosen
        return;
    }
    if (character == U'j' || character == U'k')
    {
        if (inspector.moveItem(character == U'j' ? 1 : -1))
            showJoinItem();
    }
    else if (character == U'h' || character == U'l')
        why = inspector.stepRule(character == U'l' ? 1 : -1);
    else if (character >= U'1' && character <= U'9')
        why = inspector.chooseRule(static_cast<std::size_t>(character - U'1'));
    else
        return;
    if (why)
        host_.refuse(*why, MessageKind::Information);
    refresh();
}

std::optional<bool> PianoRollView::runInJoin(std::string_view command)
{
    auto& inspector = *joinInspector_;
    using Button = JoinInspector::Button;
    std::optional<std::string> why;
    if (command == "command-line-cancel")
    {
        finishJoin(false);
        return true;
    }
    if (command == "command-line-keep")
    {
        finishJoin(true);
        return true;
    }
    if (command == "command-line-run")
    {
        // Enter presses the button Tab is on; on the items, the rules are already chosen.
        if (inspector.button() != Button::None)
            finishJoin(inspector.button() == Button::Keep);
        return true;
    }
    if (command == "command-line-next" || command == "command-line-previous")
        inspector.tab(command == "command-line-next" ? 1 : -1);
    else if (command == "command-line-older" || command == "command-line-newer")
    {
        if (inspector.moveItem(command == "command-line-newer" ? 1 : -1))
            showJoinItem();
    }
    else if (command == "command-line-left" || command == "command-line-right")
        why = inspector.stepRule(command == "command-line-right" ? 1 : -1);
    else if (command.starts_with("command-line-join-"))
        why = moveJoin(command);
    if (why)
        host_.refuse(*why, MessageKind::Information);
    refresh();
    return true;
}

std::optional<std::string> PianoRollView::moveJoin(std::string_view command)
{
    // To the grid line before or after, or by a nudge, as a note moves; stopping at the edge of
    // the time its takes cover, off the grid if need be, and refused there or at a join either
    // side, saying where (decided 2 December 2026).
    auto& inspector = *joinInspector_;
    const auto limits = inspector.limits();
    if (!limits)
        return std::nullopt;
    using Why = core::JoinLimit::Why;
    const auto& song = document_.song();
    const auto& place = inspector.place();
    const auto start = song.sectionStart(place.section);
    const auto at = start + place.join.at;
    const bool earlier = command.ends_with("earlier");
    const auto to = command.starts_with("command-line-join-nudge-") ? nudged(at, earlier ? -1 : 1)
                    : earlier                                       ? gridBefore(at)
                                                                    : gridAfter(at);
    const auto& limit = earlier ? limits->earliest : limits->latest;
    auto target = to - start;
    if (earlier ? target < limit.at : target > limit.at)
    {
        const bool edge = limit.why == Why::IncomingStarts || limit.why == Why::OutgoingEnds;
        if (!edge || place.join.at == limit.at)
        {
            const auto where = positionText(meter(), start + limit.edge);
            const auto take = [&](std::uint32_t id)
            { return id == 0 ? std::string{"None"} : "Take " + std::to_string(id); };
            switch (limit.why)
            {
            case Why::IncomingStarts:
                return take(place.join.incoming) + " starts at " + where;
            case Why::OutgoingEnds:
                return take(place.join.outgoing) + " ends at " + where;
            case Why::JoinBefore:
                return "The join before is at " + where;
            case Why::JoinAfter:
                return "The next join is at " + where;
            case Why::PartStarts:
                return take(place.join.outgoing) + " plays from " + where;
            case Why::PartEnds:
                return take(place.join.incoming) + " plays to " + where;
            }
        }
        target = limit.at;
    }
    inspector.moveTo(target);
    // The cursor goes with it, so it's on the join as it was opened on it.
    time_ = start + target;
    return std::nullopt;
}

void PianoRollView::finishJoin(bool keep)
{
    std::string message = "Join inspector cancelled";
    if (keep)
        message = joinInspector_->keep(place());
    else
    {
        joinInspector_->cancel();
        // Back on the join, where it was.
        const auto& place = joinInspector_->place();
        time_ = document_.song().sectionStart(place.section) + joinInspector_->openedAt();
    }
    joinInspector_.reset();
    host_.stopTyping();
    refresh();
    host_.setMessage(std::move(message), MessageKind::Information);
}

void PianoRollView::rampFinished(bool kept)
{
    if (!rampDraft_)
    {
        return;
    }
    const auto draft = *rampDraft_;
    rampDraft_.reset();
    refresh();
    if (kept)
    {
        host_.setMessage(draft.created ? "Made the ramp" : "Kept the ramp's changes",
                         MessageKind::Information);
        return;
    }
    host_.setMessage(draft.created ? "No ramp made" : "The ramp is as it was",
                     MessageKind::Information);
    // A tempo needs nothing sent: the song's tempo is played from the playhead as it is.
    if (!playhead_ || !document_.song().track(draft.track) ||
        draft.lane.kind == core::Lane::Kind::Tempo)
    {
        return;
    }
    // What plays where playback has got to goes again, the draft's value having been heard
    // (decided 17 November 2026): the last event of the ramp's controller there, or bend's and
    // pressure's rest.
    std::optional<core::EventData> playing;
    for (const auto& event : document_.song().events(draft.track).all())
    {
        if (event.tick > *playhead_)
        {
            break;
        }
        if (draft.lane.shows(event.data))
        {
            playing = event.data;
        }
    }
    if (!playing && draft.lane.kind == core::Lane::Kind::PitchBend)
    {
        playing = core::PitchBend{0};
    }
    else if (!playing && draft.lane.kind == core::Lane::Kind::Pressure)
    {
        playing = core::ChannelPressure{0};
    }
    if (playing)
    {
        host_.sendValue(draft.track, *playing);
    }
}

bool PianoRollView::deleteRamp(std::size_t index)
{
    const auto id = *trackId();
    if (tempoLane())
    {
        // Without the register, which holds a track's events, as a tempo change's x is.
        const auto ramp = laneRamps()[index];
        document_.edit("Delete " + rampName(ramp.lane), place(),
                       [&](core::Song& s) { changeRamp(s, id, RampOp::Remove, index, ramp); });
        refresh();
        host_.setMessage("Deleted the tempo ramp: the tempo changes it hid play again",
                         MessageKind::Information);
        return true;
    }
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    auto ramp = shownRamps()[index];
    auto& reg = host_.eventRegister();
    reg = EventRegister{};
    host_.took(Taken::Delete);
    reg.tracks.emplace_back();
    reg.span = ramp.length + 1;
    ramp.start = 0;
    reg.ramps.push_back({ramp});
    document_.edit("Delete the " + toString(ramp.lane) + " ramp in " + trackName(), place(),
                   [&](core::Song& s) { s.removeRamp(id, index); });
    refresh();
    host_.setMessage("Deleted the ramp: what it hid plays again", MessageKind::Information);
    return true;
}

bool PianoRollView::retimeRamp(std::size_t index, std::string_view command, int n)
{
    const auto id = *trackId();
    const bool tempo = tempoLane();
    if (const auto refusal = tempo ? std::nullopt : host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    const auto old = laneRamps()[index];
    auto ramp = old;
    const bool fine = command.ends_with("-fine");
    const bool moving = command.starts_with("lane-event-");
    const bool forward =
        command.starts_with("lane-event-later") || command.starts_with("lane-region-longer");
    for (int i = 0; i < n; ++i)
    {
        const auto at = moving ? ramp.start : ramp.end();
        const auto to = fine      ? nudged(at, forward ? 1 : -1)
                        : forward ? gridAfter(at)
                                  : gridBefore(at);
        if (moving)
        {
            ramp.start = to;
        }
        else
        {
            ramp.length = to - ramp.start;
        }
    }
    if (ramp.start < 0 || (moving && !forward && ramp == old))
    {
        host_.refuse("That's before the song's start", MessageKind::Information);
        return true;
    }
    if (ramp.length <= 0)
    {
        host_.refuse("A ramp has to end after it starts", MessageKind::Information);
        return true;
    }
    auto song = document_.song();
    const auto changed = changeRamp(song, id, RampOp::Replace, index, ramp);
    if (!changed.done())
    {
        host_.refuse(rampRefusal(changed, song, ramp.lane, id, meter()), MessageKind::Warning);
        return true;
    }
    document_.edit((moving ? "Move " : "Resize ") + rampName(ramp.lane), place(),
                   [&](core::Song& s) { changeRamp(s, id, RampOp::Replace, index, ramp); },
                   tempo ? std::string{"ramp timing tempo"}
                         : "ramp timing " + std::to_string(id.value) + " " + toString(ramp.lane));
    // The cursor goes with a moved ramp, and stays in a resized one.
    moveTo(moving ? time_ + (ramp.start - old.start) : std::clamp(time_, ramp.start, ramp.end()));
    refresh();
    return true;
}

core::Song::RampEdit PianoRollView::changeRamp(core::Song& song, core::TrackId id, RampOp op,
                                               std::size_t index,
                                               const core::ControllerRamp& ramp) const
{
    using Edit = core::Song::RampEdit;
    using Refusal = core::Song::RampRefusal;
    if (ramp.lane.kind == core::Lane::Kind::Tempo)
    {
        const auto ramps = song.tempoRamps();
        const auto was =
            op != RampOp::Add && index < ramps.size() ? std::optional{ramps[index]} : std::nullopt;
        const auto tempo = ConductorLaneSource::tempoRamp(ramp, was ? &*was : nullptr);
        switch (op)
        {
        case RampOp::Add:
            return song.addTempoRamp(tempo);
        case RampOp::Replace:
            return song.replaceTempoRamp(index, tempo);
        case RampOp::Remove:
            return song.removeTempoRamp(index) ? Edit{} : Edit{Refusal::NoRamp};
        case RampOp::Convert:
            return song.convertTempoRamp(index) ? Edit{} : Edit{Refusal::NoRamp};
        }
    }
    switch (op)
    {
    case RampOp::Add:
        return song.addRamp(id, ramp);
    case RampOp::Replace:
        return song.replaceRamp(id, index, ramp);
    case RampOp::Remove:
        return song.removeRamp(id, index) ? Edit{} : Edit{Refusal::NoRamp};
    case RampOp::Convert:
        return song.convertRamp(id, index) ? Edit{} : Edit{Refusal::NoRamp};
    }
    return Edit{Refusal::NoRamp};
}

std::string PianoRollView::rampName(const core::Lane& lane) const
{
    if (lane.kind == core::Lane::Kind::Tempo)
        return "the tempo ramp";
    return "the " + core::toString(lane) + " ramp in " + trackName();
}

bool PianoRollView::convertRamp()
{
    const auto ramp = currentRamp();
    if (!ramp)
    {
        host_.refuse(tempoLane()
                         ? ", c R bakes a tempo ramp into tempo changes: the lane's cursor goes "
                           "into one first"
                         : ", c R makes a ramp events: the lane's cursor goes into one first",
                     MessageKind::Information);
        return true;
    }
    const auto id = *trackId();
    if (tempoLane())
    {
        const auto shown = laneRamps()[*ramp];
        document_.edit("Bake " + rampName(shown.lane), place(),
                       [&](core::Song& s) { changeRamp(s, id, RampOp::Convert, *ramp, shown); });
        refresh();
        host_.setMessage("The ramp is tempo changes now, to edit one by one",
                         MessageKind::Information);
        return true;
    }
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    document_.edit("Make the " + laneLabel() + " ramp events in " + trackName(), place(),
                   [&](core::Song& s) { s.convertRamp(id, *ramp); });
    refresh();
    host_.setMessage("The ramp is events now, to edit one by one", MessageKind::Information);
    return true;
}

void PianoRollView::addRamps(const LaneDrawing& d) const
{
    // Each ramp of the lane's controller: a light tint across its span, its ends marked, and
    // its curve, its points being drawn as the lane's events are (decided 17 November 2026).
    const auto ramps = laneRamps();
    const auto current = rampDraft_ ? std::optional{rampDraft_->index} : currentRamp();
    const int cap = std::max(2 * d.lineWidth, 2);
    const int dot = std::max(d.lineWidth, 2);
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        const auto& ramp = ramps[i];
        if (!sameStream(ramp.lane, d.shown) || ramp.end() < d.page.start ||
            ramp.start >= d.page.end)
        {
            continue;
        }
        const auto first = std::max(ramp.start, d.page.start);
        const auto last = std::min(ramp.end(), d.page.end - 1);
        const int x0 = d.scale.toX(first);
        const int x1 = d.scale.toX(last) + cap;
        // A muted ramp in grey, as muted events are (decided 8 December 2026).
        const auto role = ramp.muted ? Role::Dim : Role::Accent;
        d.lane.under.push_back({{x0, 0, std::max(x1 - x0, 1), d.height},
                                role,
                                i == current ? kCurrentRampTint : kRampTint});
        for (const auto end : {ramp.start, ramp.end()})
        {
            if (end >= d.page.start && end < d.page.end)
            {
                d.lane.over.push_back({{d.scale.toX(end), 0, cap, d.height}, role, 255});
            }
        }
        // The curve, a dot every few pixels.
        const int steps = std::max((x1 - x0) / std::max(2 * dot, 4), 1);
        for (int s = 0; s <= steps; ++s)
        {
            const auto tick = first + (last - first) * s / steps;
            const int value = static_cast<int>(std::lround(ramp.valueAt(tick)));
            d.lane.over.push_back(
                {{d.scale.toX(tick), d.y(value) - dot / 2, dot, dot}, role, kRampCurve});
        }
    }
}

std::optional<bool> PianoRollView::runChordObject(std::string_view command, int count)
{
    const auto index = selecting() ? std::nullopt : currentChordObject();
    if (!index)
    {
        return std::nullopt;
    }
    const int n = std::max(count, 1);
    const auto& m = meter();
    const auto key = std::to_string(trackId()->value) + " " + std::to_string(*index);
    const auto retime =
        [&](const std::string& title, const std::function<core::Tick(core::Tick)>& to)
    {
        return changeChordObject(
            *index, title,
            [&](core::ChordObject& object)
            {
                object.start = to(object.start);
                return true;
            },
            "chord object timing " + key);
    };
    if (command == "event-delete")
    {
        return takeChordObject(*index, true);
    }
    if (command == "inspector-edit")
    {
        return openChordObject(*index);
    }
    if (command == "move-left" || command == "move-right")
    {
        return retime("Move",
                      [&](core::Tick start)
                      {
                          for (int i = 0; i < n; ++i)
                              start = command == "move-left" ? gridBefore(start) : gridAfter(start);
                          return start;
                      });
    }
    if (command == "move-left-fine" || command == "move-right-fine")
    {
        return retime("Nudge",
                      [&](core::Tick start)
                      {
                          return std::max<core::Tick>(
                              nudged(start, command == "move-left-fine" ? -n : n), 0);
                      });
    }
    if (command == "move-bar-next" || command == "move-bar-previous")
    {
        return retime("Move",
                      [&](core::Tick start)
                      {
                          return sameInBar(m, start, command == "move-bar-next" ? n : -n,
                                           offsetInBar(m, start));
                      });
    }
    if (command.starts_with("move-up") || command.starts_with("move-down") ||
        command.starts_with("move-octave-"))
    {
        // A semitone transposes the chord, F becoming F#, its register going with it so it
        // stays where it was rather than jumping an octave; an octave moves the register alone.
        const bool octave = command.starts_with("move-octave-");
        const int by = (command.ends_with("up") ? n : -n) * (octave ? 12 : 1);
        if (octave)
        {
            // Led from the chord before, its register doesn't place it, so an octave would
            // change nothing heard (found on trial, 14 December 2026).
            const auto objects = shownChordObjects();
            const auto& object = objects[*index];
            const bool led = object.nearest && core::hasChordBefore(objects, *index);
            if (led)
            {
                host_.refuse(
                    "The " +
                        core::chordText(object.chord, chordKeyAt(object.start), host_.ownChords()) +
                        " is led from the chord before it, which places it: turn its "
                        "Leading off (e) to move it an octave",
                    MessageKind::Information);
                return true;
            }
        }
        return changeChordObject(
            *index, octave ? "Move" : "Transpose",
            [&](core::ChordObject& object)
            {
                const int to = object.registerPitch + by;
                if (to < 0 || to > 127)
                {
                    host_.refuse("Its register would go out of range, " +
                                     std::string{by > 0 ? "above G9" : "below C-1"},
                                 MessageKind::Warning);
                    return false;
                }
                object.registerPitch = to;
                if (!octave)
                {
                    object.chord = core::transposedChord(object.chord, by);
                }
                return true;
            },
            "chord object pitch " + key, true);
    }
    if (command == "note-lengthen" || command == "note-shorten" ||
        command == "note-lengthen-fine" || command == "note-shorten-fine")
    {
        // The end to the grid steps either side, or a nudge, never shorter than one.
        const bool longer = command.starts_with("note-lengthen");
        const bool fine = command.ends_with("-fine");
        return changeChordObject(
            *index, longer ? "Lengthen" : "Shorten",
            [&](core::ChordObject& object)
            {
                auto end = object.end();
                if (fine)
                {
                    end = std::max(nudged(end, longer ? n : -n), nudged(object.start, 1));
                }
                else
                {
                    for (int i = 0; i < n; ++i)
                        end = longer ? gridAfter(end) : gridBefore(end);
                    end = std::max(end, object.start + gridTicks());
                }
                if (!longer && end >= object.end())
                {
                    host_.refuse(fine ? "A chord object can't be shortened below a nudge"
                                      : "A chord object can't be shortened below a grid step",
                                 MessageKind::Warning);
                    return false;
                }
                object.length = end - object.start;
                return true;
            },
            "chord object timing " + key);
    }
    if (command == "note-mute-toggle" || command == "note-mute" || command == "note-unmute")
    {
        const auto& object = shownChordObjects()[*index];
        const bool mute =
            command == "note-mute" || (command == "note-mute-toggle" && !object.muted);
        if (mute == object.muted)
        {
            host_.setMessage(mute ? "It's already muted" : "It isn't muted",
                             MessageKind::Information);
            return true;
        }
        const auto name =
            core::chordText(object.chord, chordKeyAt(object.start), host_.ownChords());
        if (changeChordObject(*index, mute ? "Mute" : "Unmute",
                              [&](core::ChordObject& changed)
                              {
                                  changed.muted = mute;
                                  return true;
                              },
                              {}))
        {
            host_.setMessage((mute ? "Muted the " : "Unmuted the ") + name,
                             MessageKind::Information);
        }
        return true;
    }
    if (command == "velocity-up" || command == "velocity-down")
    {
        const auto by = command == "velocity-up" ? n : -n;
        return changeChordObject(
            *index, "Velocity",
            [&](core::ChordObject& object)
            {
                const int to = std::clamp(object.velocity + by, 1, 127);
                if (to == object.velocity)
                {
                    return false;
                }
                object.velocity = to;
                return true;
            },
            "chord object velocity " + key);
    }
    return std::nullopt;
}

bool PianoRollView::changeChordObject(std::size_t index, const std::string& title,
                                      const std::function<bool(core::ChordObject&)>& change,
                                      const std::string& mergeKey, bool follow)
{
    const auto id = *trackId();
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    const auto& song = document_.song();
    const auto old = song.chordObjects(id)[index];
    const auto before = song.chordVoicings(id)[index];
    auto object = old;
    if (!change(object))
    {
        return false;
    }
    if (object.start < 0)
    {
        host_.refuse("It would start before the song", MessageKind::Warning);
        return true;
    }
    auto trial = song;
    const auto tried = trial.replaceChordObject(id, index, object);
    if (!tried.done())
    {
        host_.refuse(chordRefusalText(tried), MessageKind::Warning);
        return true;
    }
    const auto name = core::chordText(object.chord, chordKeyAt(object.start), host_.ownChords());
    const auto edited = [&](core::Song& s) { s.replaceChordObject(id, index, object); };
    const auto fullTitle = title + " the " + name + " in " + trackName();
    if (mergeKey.empty())
        document_.edit(fullTitle, place(), edited);
    else
        document_.edit(fullTitle, place(), edited, mergeKey);
    // The cursor goes with it, staying in it as it's resized.
    moveTo(object.start == old.start ? std::clamp(time_, object.start, object.end() - 1)
                                     : time_ + (object.start - old.start));
    if (follow)
    {
        // By as far as its lowest note moved, which Leading can make other than the step, and
        // then into it, so the next step finds it.
        const auto after = document_.song().chordVoicings(id)[tried.index];
        if (!before.empty() && !after.empty())
        {
            moveToPitch(
                std::clamp(pitch_ + after.front() - before.front(), after.front(), after.back()));
        }
    }
    refresh();
    if (follow || object.velocity != old.velocity)
    {
        hearChordObject(tried.index);
    }
    heldChord_ = tried.index;
    return true;
}

std::optional<bool> PianoRollView::operateOnChordObject(std::string_view op,
                                                        std::string_view motion)
{
    const bool whole = motion == "object-chord-object";
    if (!whole && motion != "object-chord")
    {
        return std::nullopt;
    }
    const auto index = currentChordObject();
    if (!index)
    {
        if (!whole)
            return std::nullopt; // ic on notes, as before
        host_.refuse("No chord object here", MessageKind::Warning);
        return true;
    }
    if (whole)
    {
        return takeChordObject(*index, op == "operator-delete");
    }
    const auto objects = shownChordObjects();
    const auto& object = objects[*index];
    const auto name = core::chordText(object.chord, chordKeyAt(object.start), host_.ownChords());
    if (op != "operator-yank")
    {
        host_.refuse("The " + name + "'s notes are made by it: " + host_.keysOf("operator-delete") +
                         "ac deletes it",
                     MessageKind::Information);
        return true;
    }
    const auto voicings = shownChordVoicings();
    host_.eventRegister() = chordObjectNotes(object, voicings[*index]);
    host_.eventRegister().pitch = pitch_;
    host_.took(Taken::Yank);
    host_.setMessage("Yanked the " + name + "'s notes", MessageKind::Information);
    return true;
}

bool PianoRollView::takeChordObject(std::size_t index, bool remove)
{
    const auto id = *trackId();
    if (remove)
    {
        if (const auto refusal = host_.eventEditRefusal(id))
        {
            host_.refuse(*refusal);
            return true;
        }
    }
    auto object = shownChordObjects()[index];
    const auto name = core::chordText(object.chord, chordKeyAt(object.start), host_.ownChords());
    auto& reg = host_.eventRegister();
    reg = EventRegister{};
    host_.took(remove ? Taken::Delete : Taken::Yank);
    reg.tracks.emplace_back();
    reg.span = object.length;
    reg.pitch = pitch_;
    object.start = 0;
    reg.chords.push_back({object});
    if (!remove)
    {
        host_.setMessage("Yanked the " + name, MessageKind::Information);
        return true;
    }
    document_.edit("Delete the " + name + " in " + trackName(), place(),
                   [&](core::Song& s) { s.removeChordObject(id, index); });
    refresh();
    host_.setMessage("Deleted the " + name, MessageKind::Information);
    return true;
}

void PianoRollView::hearChordObject(std::size_t index) const
{
    const auto objects = shownChordObjects();
    if (index >= objects.size())
    {
        return;
    }
    const auto& object = objects[index];
    std::vector<core::Note> notes;
    // Kept whole: a range-for over an element of the temporary would outlive it.
    const auto voicings = shownChordVoicings();
    for (const int pitch : voicings[index])
    {
        notes.push_back({static_cast<std::uint8_t>(pitch),
                         static_cast<std::uint8_t>(object.velocity), object.length});
    }
    host_.auditionChord(*trackId(), notes, object.start);
}

bool PianoRollView::openChordObject(std::size_t index)
{
    const auto id = *trackId();
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        host_.refuse(*refusal);
        return true;
    }
    chordDraft_ = ChordDraft{id, index};
    if (!editor_.openPanel(inspection(), document_, place()))
    {
        chordDraft_.reset();
        return false;
    }
    host_.startTyping();
    refresh();
    return true;
}

std::optional<core::ChordObject> PianoRollView::draftChordObject() const
{
    if (!chordDraft_ || !document_.song().track(chordDraft_->track))
    {
        return std::nullopt;
    }
    const auto objects = document_.song().chordObjects(chordDraft_->track);
    return chordDraft_->index < objects.size() ? std::optional{objects[chordDraft_->index]}
                                               : std::nullopt;
}

std::optional<std::string> PianoRollView::setChordField(const std::string& heading,
                                                        const std::string& text)
{
    auto object = draftChordObject();
    if (!object)
    {
        return std::string{"There's no chord object here"};
    }
    if (auto why = setChordObjectField(*object, heading, text, meter(), host_.ownChords()))
    {
        return why;
    }
    // Heard where its notes may have changed, not as it's moved.
    return applyChordObject(*object, heading != "Start" && heading != "Length");
}

std::optional<std::string> PianoRollView::stepChordField(const std::string& heading, int steps)
{
    auto object = draftChordObject();
    if (!object)
    {
        return std::nullopt;
    }
    // By a grid step in time.
    const auto stepped = stepChordObjectField(*object, heading, steps, gridTicks());
    if (const auto* why = std::get_if<std::string>(&stepped))
    {
        return *why;
    }
    if (!std::get<bool>(stepped))
    {
        return std::nullopt;
    }
    return applyChordObject(*object, heading != "Start" && heading != "Length");
}

std::optional<std::string> PianoRollView::applyChordObject(const core::ChordObject& object,
                                                           bool heard)
{
    // Each change made at once, to see and hear, the panel's group making them one undo step.
    const auto id = chordDraft_->track;
    auto song = document_.song();
    if (auto why = leadingRefusal(song.chordObjects(id), chordDraft_->index, object))
    {
        return why;
    }
    const auto changed = song.replaceChordObject(id, chordDraft_->index, object);
    if (!changed.done())
    {
        return chordRefusalText(changed);
    }
    if (const auto refusal = host_.eventEditRefusal(id))
    {
        return *refusal;
    }
    const auto old = *draftChordObject();
    document_.edit(
        "Change the " + core::chordText(old.chord, chordKeyAt(old.start), host_.ownChords()) +
            " in " + trackName(),
        place(), [&](core::Song& s) { s.replaceChordObject(id, chordDraft_->index, object); });
    if (auto why = document_.takeRefusal())
    {
        return why;
    }
    chordDraft_->index = changed.index;
    if (time_ < object.start || time_ >= object.end())
    {
        moveTo(std::clamp(time_, object.start, object.end() - 1));
    }
    refresh();
    if (heard)
    {
        hearChordObject(changed.index);
    }
    return std::nullopt;
}

void PianoRollView::chordFinished(bool kept)
{
    const auto draft = chordDraft_;
    chordDraft_.reset();
    refresh();
    if (!draft)
    {
        return;
    }
    const auto objects = document_.song().chordObjects(draft->track);
    const auto name =
        draft->index < objects.size()
            ? "the " + core::chordText(objects[draft->index].chord,
                                       chordKeyAt(objects[draft->index].start), host_.ownChords())
            : std::string{"the chord object"};
    host_.setMessage(kept ? "Kept " + name + "'s changes" : "The chord object is as it was",
                     MessageKind::Information);
}

} // namespace modal::ui
