// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/armed_range.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/document.hpp>
#include <modal/core/edit_target.hpp>
#include <modal/core/event.hpp>
#include <modal/core/event_query.hpp>
#include <modal/core/player.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/ui/command_line.hpp>
#include <modal/ui/commands.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/layout.hpp>

#include <algorithm>
#include <bitset>
#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

class PortTable;
struct EventRegister;
enum class Taken : std::uint8_t;

// A message in the status line: information in the message colour, or a warning.
enum class MessageKind : std::uint8_t
{
    Information,
    Warning,
};

// The cursor the views share (decided for milestone 5): a track (none for the conductor), a
// time and a pitch. Each view shows it its own way: the arrangement as the bar holding the
// time, the piano roll as a crosshair, the event list as the row at the time. The pitch is
// none until there's one to keep, from a note or the piano roll, so the piano roll can start
// at the middle of a track's notes.
struct SongCursor
{
    std::optional<core::TrackId> track;
    core::Tick tick = 0;
    std::optional<std::uint8_t> pitch;

    friend bool operator==(const SongCursor&, const SongCursor&) = default;
};

// How a view goes with the playhead while playing: not at all, once the view's been moved
// away from it; its view only, the cursor staying put (with rewind); or the cursor too.
enum class Follow
{
    None,
    View,
    Cursor,
};

// The views of the song (decided for milestone 5): the arrangement, the home view; the piano
// roll; and the event list.
enum class ViewKind : std::uint8_t
{
    Arrangement,
    PianoRoll,
    EventList,
    Tracks,
    Ports,
};

struct TakeChoice
{
    core::TrackId track;
    std::size_t section;
    core::Tick from;
    core::Tick to;
    // 0 for None, then the takes with time in the range, in stack order (agreed 28 November
    // 2026).
    std::vector<std::uint32_t> candidates;
    std::size_t selected = 0;
    bool singleBar = false;
    // What c has chosen so far, in order, each in its section: heard, but kept only by Enter
    // (agreed 29 November 2026).
    struct Chosen
    {
        std::size_t section;
        core::TakeRange range;
    };
    std::vector<Chosen> chosen;

    std::uint32_t take() const { return candidates.empty() ? 0 : candidates[selected]; }
};

// A Visual selection (milestone 6): where it started, the cursor being its other end, and its
// kind: v a time range, V whole rows, Ctrl-v a box. Where the view counts in rows a time can't
// tell apart, as the event list's rows at one time, or the strip's sections, it keeps its own
// index there too, for the place it was started in.
enum class SelectionKind : std::uint8_t
{
    Range,
    Rows,
    Box,
};

struct Selection
{
    SongCursor anchor;
    SelectionKind kind = SelectionKind::Range;
    Where where = Where::Tracks;
    std::optional<std::size_t> index;
    // The time whole rows (V) take, once an object has set it (Vis); until then the whole
    // song's, or in the piano roll the page's when V was pressed.
    std::optional<std::pair<core::Tick, core::Tick>> span;
    // The starts it takes, within its span, where an object set them: a chord's (vic), so
    // a note starting while the chord sounds isn't taken with it.
    std::optional<std::pair<core::Tick, core::Tick>> starts = std::nullopt;
    bool cut = false; // cutting at its edges (|)
    // Only the events a search matches in it (, s S, decided November 2026), which operators
    // take; D and p, which take its time, are refused.
    std::optional<core::EventQuery> filter = {};
    // The object that made it from v's, its count and the view's place then and after, until
    // the cursor moves or it changes kind: operators take it as they would that object, so vXd
    // is always dX (decided November 2026, after a review).
    struct Object
    {
        std::string name;
        int count = 0;
        core::EditPlace at;
        core::EditPlace after;
        bool moved = false; // operators take the moved selection rather than resolving it again

        friend bool operator==(const Object&, const Object&) = default;
    };
    std::optional<Object> object = std::nullopt;

    // After moving, retain the notes originally taken rather than adopting whatever the
    // moved area crosses. Start/pitch pairs identify notes in the track; imported identical
    // notes at a start are selected together. Shared immutable state keeps view queries cheap.
    using NotePosition = std::pair<core::Tick, std::uint8_t>;
    struct MovedNotes
    {
        core::TrackId track;
        std::vector<NotePosition> positions; // sorted, at their current places
        core::EditPlace after; // explicit cursor movement starts an area selection again

        bool contains(core::TrackId id, core::Tick tick, std::uint8_t pitch) const
        {
            return id == track && std::ranges::binary_search(positions, NotePosition{tick, pitch});
        }
    };
    std::shared_ptr<const MovedNotes> movedNotes = nullptr;
    // A Ctrl-v box in a controller lane: the values it takes between, where it started and its
    // other edge, which k and j move (decided 14 November 2026).
    std::optional<std::pair<int, int>> values = std::nullopt;
    // Whether its moving edge has been set with k or j, after which it no longer takes the
    // value of the events the cursor goes to (decided 15 November 2026, after use).
    bool valuesSet = false;

    friend bool operator==(const Selection&, const Selection&) = default;
};

// What an operator other than d and y takes over a range or object (decided for milestone 6):
// on each track, the events it takes, by index among the track's events, in order; what they
// are, for messages and undo ("4 notes in Bass", "bar 3 of Bass"); and whether only notes are
// to be moved in time, as in the piano roll, which shows only notes, while elsewhere what
// moves in time moves together, controllers too.
// Where a range's edges cut notes, when cutting at the edges (|, decided October 2026): its
// targets, its time, and with V or Ctrl-v in the piano roll its pitches, lowest and highest.
struct CutRange
{
    std::vector<core::EditTarget> targets;
    core::Tick from = 0;
    core::Tick to = 0;
    std::optional<std::pair<std::uint8_t, std::uint8_t>> pitches;

    std::optional<std::bitset<128>> displayed = std::nullopt;

    bool takes(const core::Note& note) const
    {
        return (!pitches || (note.pitch >= pitches->first && note.pitch <= pitches->second)) &&
               (!displayed || (*displayed)[note.pitch]);
    }
};

// What Copy to take copies from a Visual selection: its events, at their song ticks, where
// they're copied from, and how many ramps it left alone, their points belonging to the ramp
// (decided 1 December 2026).
struct CopySelection
{
    core::EditTarget source;
    std::vector<core::Event> events;
    std::size_t rampsLeft = 0;
};

struct OperatorTarget
{
    // A target's events, by their indices in its list.
    struct Part
    {
        core::EditTarget target;
        std::vector<std::size_t> events;
        // The track's chord objects taken, by their indices in chordObjects(); only for the
        // track's own events, not a take's. Transposing and retrograde change them, and the
        // other transforms leave them alone (agreed 15 December 2026).
        std::vector<std::size_t> chords = {};
    };

    std::vector<Part> parts;
    std::string what;
    bool notesOnly = false;
    // Cutting at the range's edges first, in the same change; the parts' events are then those
    // starting in it once cut.
    std::optional<CutRange> cut = std::nullopt;
    // The stretch of time it covers, where the view can say, for the pedalling tools, which act
    // on the time and not only the notes a range takes in the piano roll.
    std::optional<std::pair<core::Tick, core::Tick>> span = std::nullopt;
    // The stretch of time chosen as time, whose keys may move with the notes transposed; none for
    // a note or chord, which is only itself (decided 15 December 2026).
    std::optional<std::pair<core::Tick, core::Tick>> keySpan = std::nullopt;
    // The stretch of time as the view's timeOf() gives it, for a transform filling it.
    std::optional<std::pair<core::Tick, core::Tick>> time = std::nullopt;
    // The active lane for controller timing transforms; other transforms keep their usual target.
    std::optional<core::Lane> controlLane = std::nullopt;
    // For a selection of a controller lane's events, which has no time of its own: where its
    // last value is taken to end, as long after it as the gap before it, but not past the
    // lane's next event or the end of that value's bar. Retrograde reverses up to there.
    std::optional<core::Tick> heldEnd = std::nullopt;
    // A range of the piano roll's notes holding other events but no notes: only remapping and
    // filtering take it, the other transforms saying there are no notes (decided 19 November
    // 2026; filtering added 29 December 2026). A range with nothing at all, its parts empty, is
    // only for filling (2 January 2027).
    bool noNotes = false;
};

// What a view asks of the workspace that shows it.
class ViewHost
{
public:
    virtual ~ViewHost() = default;

    // Shows a message in the status line until the next key.
    virtual void setMessage(std::string message, MessageKind kind) = 0;
    // A command not doing what was asked, refused or given up, saying why: a macro stops at
    // it, whatever its message's kind (decided November 2026), and only then; a warning from a
    // command that did what was asked doesn't stop one.
    virtual void refuse(std::string message, MessageKind kind = MessageKind::Warning) = 0;
    // The shortest keys for a command here, as typed, for a message to name; or its name.
    virtual std::string keysOf(std::string_view command) const { return std::string{command}; }

    // Refuses event mutation before a view uses indices from a live preview.
    virtual std::optional<std::string> eventEditRefusal(core::TrackId) const
    {
        return std::nullopt;
    }

    // A view starts or stops taking typed keys itself, as the event list does when a field is
    // edited in place: the mode is the command line's while it does.
    virtual void startTyping() = 0;
    virtual void stopTyping() = 0;

    // The unnamed register, shared by the views. A yank or delete that fills it says so with
    // took(), so the paste history and "0 keep it once the key's done (decided 1 December
    // 2026), its kind told where it's made rather than guessed from the song.
    virtual EventRegister& eventRegister() = 0;
    virtual void took(Taken taken) = 0;

    // The player, for the play-from marker, if there is one.
    virtual const core::Player* player() const = 0;

    // Whether to mark where a quantised track's notes will be heard (quantizemarks).
    virtual bool quantizeMarks() const = 0;

    // Whether to tint the bars where a track has a meter of its own (ownmeter).
    virtual bool ownMeter() const = 0;
    virtual bool noteNames() const { return true; }
    // Whether the piano roll tints the rows in the key's scale, the tonic's more, rather than
    // shading the black keys' (scalerows).
    virtual bool scaleRows() const { return false; }
    // The tracks to show as ghosts behind one: its own, those being chosen for it, or none with
    // them hidden (ghosts).
    virtual std::vector<core::TrackId> ghostsShown(core::TrackId /*track*/) const { return {}; }
    // Where percussion tracks among them show.
    virtual core::GhostPercussion ghostPercussionShown(core::TrackId /*track*/) const
    {
        return core::GhostPercussion::Pitches;
    }
    // The most drums the band they show in has rows for (ghostdrums).
    virtual int ghostDrums() const { return 6; }
    // How far apart events can start and still be one chord (chordwindow).
    virtual std::chrono::milliseconds chordWindow() const { return std::chrono::milliseconds{30}; }
    // How far Alt-H and Alt-L nudge a note, and + and _ lengthen and shorten it (nudge).
    virtual std::chrono::milliseconds nudge() const { return std::chrono::milliseconds{5}; }
    // Whether O in the piano roll moves the cursor on by the grid step rather than the note's
    // length (gridadvance).
    virtual bool gridAdvance() const { return false; }
    // The song as it was before the settings being tried, while a settings panel is open.
    virtual const core::Song* songBeforeDraft() const { return nullptr; }
    // Shows ghosts again if they're hidden, as choosing one does.
    virtual void showGhosts() {}
    virtual const TakeChoice* takeChoice() const { return nullptr; }
    virtual std::span<const core::TrackId> expandedTakeTracks() const { return {}; }
    // Where the punch range armed in the song is, to show it in the ruler.
    virtual std::optional<core::ArmedSpan> punchSpan() const { return std::nullopt; }
    // The punch and loop ranges armed, where they are now, for the rulers' brackets.
    virtual core::ArmedSpans armedRanges() const { return {}; }
    // Whether the piano roll shows where the sustain pedal holds notes: tails after them to
    // where it lifts (sustaintails), and a faint tint where it's down (sustaintint).
    virtual bool sustainTails() const { return true; }
    virtual bool sustainTint() const { return false; }

    // The tracks being moved through the others, to show them.
    virtual std::vector<core::TrackId> movingTracks() const = 0;

    // The output ports there are now, to choose from.
    virtual std::vector<std::string> outputPorts() const = 0;
    virtual std::vector<std::string> inputPorts() const { return {}; }

    // This machine's MIDI ports, as the Ports view sets them, or none where there are no ports;
    // changing them, which saves them and puts them into use; and looking for the ports there
    // are now, as when a device is plugged in.
    virtual const PortTable* portTable() const { return nullptr; }
    // Plays the song's click once, the downbeat's or the other beats', to hear it.
    virtual void auditionClick(bool) {}
    // Plays a note of a track, as one is added or moved to a new pitch, if audition is on.
    virtual void auditionNote(core::TrackId, const core::Event&) {}
    // Plays notes of a track together, as a chord object's, as one is moved or re-voiced.
    virtual void auditionChord(core::TrackId, std::span<const core::Note>, core::Tick) {}
    virtual void changePorts(const PortTable&) {}
    virtual void lookForPorts() {}
    // Opens the current track's map chooser, shared with :drum-map in other track views.
    virtual void chooseDrumMap() {}
    virtual std::string drumMapSummary(const core::DrumMap&) const { return {}; }

    // Shows another view at the cursor; or opens it afresh there, as Enter on a bar in the
    // arrangement does (see View::open).
    virtual void show(ViewKind kind) = 0;
    virtual void open(ViewKind kind) = 0;
    // Opens the piano roll on one take, as Enter on its lane does.
    virtual void openTake(core::EditTarget take) = 0;

    // Opens the : prompt with a line in it to edit, as renaming a section does.
    virtual void openPrompt(std::string line) = 0;
    // Asks for a name at the prompt, after a label, with one there to edit; answer runs with
    // what's given (Enter), and Escape runs nothing.
    virtual void askName(std::string label, std::string name,
                         std::function<void(const std::string&)> answer) = 0;
    // Asks for a value, with the one there now as a reference that a number typed replaces and
    // a change typed after it (+10) builds on.
    virtual void askValue(std::string label, std::string value,
                          std::function<void(const std::string&)> answer)
    {
        askName(std::move(label), std::move(value), std::move(answer));
    }

    // Asks a question in the status line, running yes if the next key is y and no for any
    // other, or for Escape stop, if there's one, which stops a run of questions; with nothing
    // to run, it says nothing was done.
    virtual void ask(std::string question, std::function<void()> yes, std::function<void()> no = {},
                     std::function<void()> stop = {}) = 0;

    // Puts the play-from marker at a time and plays from there, as Enter on a section does.
    virtual void playFrom(core::Tick tick) = 0;
    // Starts or stops playback, as Space does, while a ramp's draft holds the keys.
    virtual void togglePlayback() {}
    // Sends a track's controller, bend or pressure value now, while playing, as cancelling a
    // ramp's draft puts back the value playing.
    virtual void sendValue(core::TrackId /*track*/, const core::EventData& /*data*/) {}
    // Ends a Visual selection, as making a ramp from one does.
    virtual void endSelection() {}

    // The unit used to display coarse/fine note timing; by default the track's editing grid.
    virtual core::NoteFraction timingUnit(core::NoteFraction grid) const { return grid; }

    // The Visual selection, if there is one; operators take it as the motion "visual".
    virtual std::optional<Selection> selection() const = 0;
    // Moves it with what it took, as its notes moved: its start and pitch, the cursor being
    // moved by the view itself.
    virtual void moveSelection(core::Tick by, int pitches,
                               std::vector<Selection::NotePosition> notes) = 0;
    // Sets the values a Ctrl-v box in a controller lane takes between; and keeps the notes it
    // took as their values change, until the cursor moves or its values do.
    virtual void setSelectionValues(std::pair<int, int> values, bool set = false) = 0;
    virtual void keepSelectionNotes(std::vector<Selection::NotePosition> notes) = 0;

    // The lanes used most lately in the piano roll, the latest first, as their names (cc74), and
    // one used, remembered on the machine across songs (decided 15 November 2026).
    virtual std::vector<std::string> recentLanes() const { return {}; }
    virtual void usedLane(const std::string& /*lane*/) {}

    // The scales a key can be in: those built in, and the modalrc's.
    virtual std::vector<core::Scale> scales() const
    {
        const auto builtIn = core::builtInScales();
        return {builtIn.begin(), builtIn.end()};
    }

    // The modalrc's own names for chords, by which they're shown and read before the standard ones.
    virtual core::OwnChords ownChords() const { return {}; }
    // The key the notes of a song's section suggest at a time, by which chords are spelled where
    // it sets none; and the key a chord's name is spelled by at a time, that or the song's.
    virtual const core::Key* guessedKey(const core::Song& /*song*/, core::Tick /*tick*/) const
    {
        return nullptr;
    }
    const core::Key* chordKey(const core::Song& song, std::optional<core::TrackId> track,
                              core::Tick tick) const
    {
        return core::chordSpellingKey(song, track, tick, guessedKey(song, tick));
    }
    core::GuessedKey guessed(const core::Song& song) const
    {
        return [this, &song](core::Tick tick) { return guessedKey(song, tick); };
    }
    // Whether the rulers show the chord-name lane (chordnames), and a track's chords for it,
    // found only while it shows.
    virtual bool chordNames() const { return false; }
    virtual std::span<const core::LaneChord> laneChords(core::TrackId) const { return {}; }

    // A meter the user chose, typed in a field or at the prompt, offered from now on if it
    // isn't among the built-in ones.
    virtual void chosenMeter(core::TimeSignature /*meter*/) {}

    // The time of the mark an operator's range goes to ('a), for the motion cursor-mark.
    virtual std::optional<core::Tick> jumpTime() const { return std::nullopt; }

    // What a find goes to (fE, a pitch class), for the motions cursor-find-next and
    // cursor-find-previous; and what the last search looks for (/C1), for cursor-match-next and
    // cursor-match-previous, which go round past the ends, as Vim's do, saying so.
    virtual std::optional<core::EventQuery> findQuery() const { return std::nullopt; }
    virtual std::optional<core::EventQuery> searchQuery() const { return std::nullopt; }
    virtual void searchWrapped(bool /*forward*/) {}
};

// A view of the song in the workspace: the event list, and later the arrangement and the
// piano roll. It draws its own area, its bar above it and the inspector; the workspace draws
// the status line and the : prompt, handles keys, and runs the commands every view shares.
class View
{
public:
    virtual ~View() = default;

    // Its name, for messages: "the event list".
    virtual std::string_view name() const = 0;

    // The heights of the view's regions at the top of the window, in pixels: its bar, then
    // the inspector.
    virtual std::vector<int> topHeights(CellSize cell) const = 0;

    // Fits the view to the window's layout, scrolling if the cursor would be out of view.
    virtual void resize(const WindowLayout& layout, int width, CellSize cell) = 0;

    // Runs one of the view's own commands, returning whether what's shown changed, or nothing
    // if it has no command of that name.
    virtual std::optional<bool> run(std::string_view command, int count) = 0;

    // Runs one of the view's own commands that take arguments from the : line, such as
    // :section-split NAME, or nothing if it has no such command.
    virtual std::optional<CommandResult> runLine(std::string_view /*command*/,
                                                 std::string_view /*arguments*/)
    {
        return std::nullopt;
    }

    // Runs an operator (operator-delete or operator-yank) over where a motion goes, or with
    // operator-line over the cursor's place and as many after it as the count says.
    virtual bool operate(std::string_view op, std::string_view motion, int count) = 0;

    // Where a range, object or the selection (visual) cuts notes, when cutting at the edges,
    // or nothing where it can't, as in the event list, whose ranges are rows.
    virtual std::optional<CutRange> cutRange(std::string_view /*motion*/, int /*count*/)
    {
        return std::nullopt;
    }
    // The time a range, object or the selection (visual) covers on the one track shown, whether
    // or not anything's there, for what fills it; nothing where the view shows several.
    virtual std::optional<std::pair<core::Tick, core::Tick>> timeOf(std::string_view /*motion*/,
                                                                    int /*count*/)
    {
        return std::nullopt;
    }

    // What an operator other than d and y takes over a range or object here, or nothing if it
    // takes nothing, having said why where it's not plain.
    virtual std::optional<OperatorTarget> target(std::string_view /*motion*/, int /*count*/)
    {
        return std::nullopt;
    }

    // What an operator would take over a range or object here, for the hint menu after it
    // ("this bar's notes"), or nothing if it takes nothing over it in this view.
    virtual std::optional<std::string> describeRange(std::string_view /*op*/,
                                                     std::string_view /*motion*/) const
    {
        return std::nullopt;
    }

    // Its area, its bar and the inspector, in that order.
    virtual void addRegions(Frame& frame) const = 0;

    // The event under the cursor as what to search for (* and #): a note's pitch, or a
    // controller, or nothing if there's none; and where the cursor is among the matches of a
    // search, for the status line ("match 3/24").
    virtual std::optional<core::EventQuery> queryHere() const { return std::nullopt; }
    virtual std::string matchStatus(const core::EventQuery& /*query*/) const { return {}; }
    // The events of the cursor's track a query matches at the cursor, for gn: the note there,
    // the event list's row, or in the arrangement those in the cursor's bar; nothing if none.
    virtual std::optional<OperatorTarget::Part> matchesHere(const core::EventQuery& /*query*/) const
    {
        return std::nullopt;
    }

    // The Visual selection here, as words for the status line ("bars 3-4 on every track"), or
    // nothing if the view can't select; its span of time; its own index at the cursor, for a
    // selection started
    // there (see Selection); and the span of time an object takes, which Visual mode selects
    // (vis), or nothing, having said why.
    virtual std::optional<std::string> selectionStatus() const { return std::nullopt; }
    // A warning about what the selection would do, shown after it, as a box across a
    // section's start, whose time D takes out of each section apart.
    virtual std::optional<std::string> selectionWarning() const { return std::nullopt; }
    virtual std::optional<std::pair<core::Tick, core::Tick>> selectionSpan() const
    {
        return std::nullopt;
    }
    virtual std::optional<std::size_t> selectionIndex() const { return std::nullopt; }
    // The values a Ctrl-v box starts between, in a controller lane, or none elsewhere.
    virtual std::optional<std::pair<int, int>> boxValues() const { return std::nullopt; }
    // The time whole rows (V) take when they're first selected, if not the whole song's.
    virtual std::optional<std::pair<core::Tick, core::Tick>> rowsSpan() const
    {
        return std::nullopt;
    }
    virtual std::optional<std::pair<core::Tick, core::Tick>> objectSpan(std::string_view /*object*/,
                                                                        int /*count*/)
    {
        return std::nullopt;
    }
    // Makes a selection what an object takes, the cursor at its far end: by default from
    // the start of its span to its last tick; or for whole rows, its time.
    virtual void selectObject(std::string_view object, int count, Selection& selection)
    {
        if (const auto span = objectSpan(object, count);
            span && selection.kind == SelectionKind::Rows)
        {
            selection.span = span;
        }
        else if (span && selection.kind == SelectionKind::Box)
        {
            // Its time, keeping the rows: the corner it started at keeps its track or pitch.
            const auto here = cursor();
            selection.anchor.tick = span->first;
            setCursor(SongCursor{here.track, span->second - 1, here.pitch});
        }
        else if (span)
        {
            const auto here = cursor();
            selection.anchor = SongCursor{here.track, span->first, here.pitch};
            selection.index.reset();
            setCursor(SongCursor{here.track, span->second - 1, here.pitch});
        }
    }

    // A time's position, in the view's own bars.
    virtual std::string position(core::Tick tick) const = 0;

    // The shared cursor, and putting it somewhere, as when coming from another view.
    virtual SongCursor cursor() const = 0;
    virtual void setCursor(const SongCursor& cursor) = 0;
    // The take whose lane the cursor is on, by its number, 0 for None's lane; none off the lanes.
    virtual std::optional<std::uint32_t> cursorTake() const { return std::nullopt; }
    // What the view edits on the cursor's track, whose events its event indices count in.
    virtual std::optional<core::EditTarget> editTarget() const
    {
        const auto track = cursor().track;
        return track ? std::optional{core::EditTarget{*track}} : std::nullopt;
    }
    // What Copy to take copies (agreed 29 November 2026): the events a Visual selection here
    // takes, at their song ticks, from the comp or a take; none without a selection, or why
    // the selection can't be copied.
    virtual std::optional<std::variant<CopySelection, std::string>> copySelection() const
    {
        return std::nullopt;
    }
    // Puts the cursor on a take's lane, 0 for None's, where its lanes show.
    virtual void setCursorTake(std::uint32_t /*take*/) {}

    // Opens the view afresh at the cursor, as Enter on a bar in the arrangement opens the piano
    // roll: the same as setCursor, unless the view keeps a scroll it should start again from.
    virtual void open(const SongCursor& cursor) { setCursor(cursor); }

    // The meter the cursor's time is counted in, in the view's own bars: its track's, or the
    // conductor's in its list.
    virtual const core::MeterMap& cursorMeter() const = 0;

    // Where an edit is made, for undo; and going back there, after undo or redo.
    virtual core::EditPlace place() const = 0;
    virtual void restore(const core::EditPlace& place) = 0;

    // Shows the song as it is now, keeping the cursor's place; or a new song from its start.
    virtual void refresh() = 0;
    virtual void showSong() = 0;

    // The playhead while playing, the view and the cursor following it as asked; then its end,
    // the cursor going to a time if one is given.
    virtual void showPlayhead(core::Tick playhead, Follow follow) = 0;
    virtual void stopPlayhead(std::optional<core::Tick> cursorTo) = 0;

    // Typing in place, as the event list's field editing does, once the view has called
    // startTyping: whether it is, a typed character, and the command line's commands, which
    // edit its line rather than the : prompt's.
    virtual bool typing() const { return false; }
    // What can be typed into the field being edited, and what the keys do, for the status line.
    virtual std::optional<std::string> typingHint() const { return std::nullopt; }

    virtual void type(char32_t /*character*/) {}
    // Text pasted into the field, and the field's text to copy, empty if it has none.
    virtual void paste(std::u32string_view /*text*/) {}
    virtual std::u32string typedText() const { return {}; }
    // A digit typed in Normal mode with no count or keys before it, which a view may take to
    // start editing a number field with, rather than it starting a count (decided November
    // 2026); false to leave it as a count.
    virtual bool typeToEdit(char32_t /*digit*/) { return false; }
    virtual std::optional<bool> runTyping(std::string_view /*command*/) { return std::nullopt; }
    // Cancels what's being edited in the inspector, taking its changes back, as closing the
    // window does first.
    virtual void cancelEditing() {}
};

// Runs one of the command line's editing commands (command-line-backspace, -delete, -left,
// -right, -start, -end, -clear, -older, -newer) on a line, returning whether it changed, or
// nothing for another command.
std::optional<bool> editLine(CommandLine& line, std::string_view command);

} // namespace modal::ui
