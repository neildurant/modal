// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/track.hpp>
#include <modal/ui/bar_lines.hpp>
#include <modal/ui/choice_list.hpp>
#include <modal/ui/commands.hpp>
#include <modal/ui/ghost_drums.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/inspector_edit.hpp>
#include <modal/ui/join_inspector.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/view.hpp>

#include <array>
#include <bitset>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

// The piano roll (decided October 2026): one track's notes, pitch rows against time, a page of
// whole bars at a time stretched to the width, with the keyboard down the left and the
// velocity lane below. The cursor is a crosshair, a time and a pitch; the note it's on, from
// its start to its end, is the current note, which the inspector shows.
class PianoRollView final : public View
{
public:
    std::optional<core::EditTarget> editTarget() const override;
    std::optional<std::variant<CopySelection, std::string>> copySelection() const override;
    // Edits one take of the track at the cursor, from its lane in the arrangement, or the comp
    // again with none (agreed 29 November 2026). Leaving the view leaves the take.
    void editTake(std::optional<core::EditTarget> take);
    // The take being edited, while it's there.
    std::optional<core::EditTarget> editedTake() const;
    // The events the view edits and auditions, in song time. Requires a track.
    std::shared_ptr<const core::EventList> targetEvents() const;
    std::optional<std::uint32_t> cursorTake() const override;
    // The commands only the piano roll has; it shares the others' names with the other views.
    static std::span<const CommandInfo> commands();

    // Bars to a page, stepped through by zi and zo, and the one it starts at.
    static constexpr std::array<std::int64_t, 5> kPageSizes{1, 2, 4, 8, 16};
    static constexpr std::size_t kDefaultPageSize = 2; // four bars

    static constexpr int kKeyColumns = 5; // the keyboard's note names, and a space
    static constexpr int kRulerRows = 3;  // the sections and labels, marks, and bar numbers, above,
                                          // with the tempo strip's and take bands' as needed
    static constexpr int kLaneRows = 3;   // the lane, at its usual height

    // The document and the host outlive the view.
    PianoRollView(core::Document& document, ViewHost& host);

    // How the view is drawn as one of several panes (agreed 29 December 2026): under a title
    // line in place of the song's ruler, which the focused pane draws for them all, on the
    // focused pane's page.
    struct Pane
    {
        bool focused = true;
        Rect songRuler;     // where the focused one draws the song's rows
        int viewHeight = 0; // of all the panes and the ruler, which sizes the song's rows
        int keyColumns = 0; // the widest pane's keyboard, so their times line up
        std::string number; // "2 of 3", said in the focused one's title while some are hidden
        // What the others take from the focused one.
        core::Tick start = 0;
        core::Tick end = 0;
        core::Tick time = 0;
        std::optional<core::Tick> playhead;
    };
    void setPane(std::optional<Pane> pane) { pane_ = std::move(pane); }
    // Without the focus, the page and times the focused pane has.
    void showWith(core::Tick start, core::Tick end, core::Tick time,
                  std::optional<core::Tick> playhead)
    {
        pane_->start = start;
        pane_->end = end;
        pane_->time = time;
        pane_->playhead = playhead;
    }
    // The rows the song's ruler takes above the panes, and the columns this one's keyboard needs.
    int songRulerRows() const { return kRulerRows + tempoRows() + keyRows(); }
    int keyColumnsNeeded() const;
    core::Tick pageFrom() const { return page().start; }
    core::Tick pageTo() const { return page().end; }
    std::optional<core::Tick> playhead() const { return playhead_; }
    // Shows another track at the same time, as Ctrl-PageDown does.
    void chooseTrack(std::size_t track)
    {
        showTrack(track, std::nullopt);
        if (!pane_)
            align();
    }
    // Another of the same, for a pane split from this one: its track, place, folds and lane.
    std::unique_ptr<PianoRollView> split() const;
    // Takes over the time, page, zoom and playhead from the pane that had the focus, before
    // it's laid out without it. The page keeps its length whatever this track's meter.
    void takeView(PianoRollView& from);
    // A Visual selection waiting here while another pane has the focus: where the cursor was,
    // its other end; and the song's version then, as an edit elsewhere leaves it over the same
    // time and pitches, rather than the notes it was following.
    struct Waiting
    {
        Selection selection;
        std::optional<Selection> beforeObject;
        SongCursor cursor;
        std::uint64_t version = 0;
    };
    void keepWaiting(Waiting waiting) { waiting_ = std::move(waiting); }
    std::optional<Waiting> takeWaiting() { return std::exchange(waiting_, std::nullopt); }

    enum class FoldMode : std::uint8_t
    {
        Occupied,
        Named,
        Both
    };
    bool hasDrumMap() const;
    bool toggleFold();
    void setFold(FoldMode mode, bool section);

    std::string_view name() const override { return "the piano roll"; }
    std::optional<std::string> selectionStatus() const override;
    std::optional<std::pair<core::Tick, core::Tick>> selectionSpan() const override;
    std::optional<std::pair<core::Tick, core::Tick>> rowsSpan() const override;
    std::optional<std::pair<int, int>> boxValues() const override;
    std::optional<CutRange> cutRange(std::string_view motion, int count) override;
    std::optional<std::pair<core::Tick, core::Tick>> timeOf(std::string_view motion,
                                                            int count) override;
    void selectObject(std::string_view object, int count, Selection& selection) override;
    std::optional<std::pair<core::Tick, core::Tick>> objectSpan(std::string_view object,
                                                                int count) override;
    std::vector<int> topHeights(CellSize cell) const override;
    void resize(const WindowLayout& layout, int width, CellSize cell) override;
    std::optional<bool> run(std::string_view command, int count) override;
    std::optional<CommandResult> runLine(std::string_view command,
                                         std::string_view arguments) override;
    bool operate(std::string_view op, std::string_view motion, int count) override;
    std::optional<OperatorTarget> target(std::string_view motion, int count) override;
    std::optional<std::string> describeRange(std::string_view op,
                                             std::string_view motion) const override;
    void addRegions(Frame& frame) const override;
    std::optional<core::EventQuery> queryHere() const override;
    std::string matchStatus(const core::EventQuery& query) const override;
    std::optional<OperatorTarget::Part> matchesHere(const core::EventQuery& query) const override;
    std::string position(core::Tick tick) const override;
    SongCursor cursor() const override;
    void setCursor(const SongCursor& cursor) override;
    void open(const SongCursor& cursor) override;
    const core::MeterMap& cursorMeter() const override { return meter(); }
    core::EditPlace place() const override;
    void restore(const core::EditPlace& place) override;
    void refresh() override;
    void showSong() override;
    void showPlayhead(core::Tick playhead, Follow follow) override;
    void stopPlayhead(std::optional<core::Tick> cursorTo) override;
    // Editing the inspector's fields, with e; or choosing the lane's controller from its list.
    bool typing() const override
    {
        return editor_.active() || laneChooser_.has_value() || joinInspector_.has_value();
    }
    std::optional<std::string> typingHint() const override
    {
        if (joinInspector_)
            return std::string{kJoinInspectorHint};
        if (rampDraft_)
            return std::string{kPanelHint} + "; Space plays";
        // On a ramp in the lane, how to change it (asked for 17 November 2026, after use).
        if (!typing() && !host_.selection() && currentRamp())
            return "A ramp: e or Enter changes it, , c R makes it events";
        if (!typing() && !host_.selection() && currentJoin())
            return "A take join: e or Enter changes it";
        if (laneChooser_)
            return "Enter chooses, Escape leaves it; a number or a name narrows the list";
        if (!typing())
            return std::nullopt;
        return std::string{kPanelHint};
    }
    const InspectorEditor& inspectorEditor() const { return editor_; }
    void type(char32_t character) override
    {
        // While a ramp's draft holds the keys, Space still plays and stops, to hear it (decided
        // 17 November 2026); none of its fields takes a space.
        if (rampDraft_ && character == U' ')
            host_.togglePlayback();
        else if (joinInspector_)
            typeInJoin(character);
        else if (laneChooser_)
            laneChooser_->type(character);
        else
            editor_.type(character);
    }
    void paste(std::u32string_view text) override
    {
        if (laneChooser_)
            laneChooser_->paste(text);
        else if (!joinInspector_)
            editor_.paste(text);
    }
    std::u32string typedText() const override
    {
        return laneChooser_ || joinInspector_ ? std::u32string{} : editor_.text();
    }
    std::optional<bool> runTyping(std::string_view command) override;

    // What's in view (see Piano roll pages in the design): where it starts and ends in time,
    // a whole number of bars from wherever it starts; the first and last bars it shows, in the
    // track's bars, partial ones included; and the section the cursor is in.
    struct Page
    {
        std::int64_t firstBar = 1;
        std::int64_t lastBar = 1;
        core::Tick start = 0;
        core::Tick end = 0;
        std::size_t section = 0;

        friend bool operator==(const Page&, const Page&) = default;
    };
    Page page() const;

    std::size_t track() const { return track_; } // counting from 0
    core::Tick time() const { return time_; }
    std::uint8_t pitch() const { return pitch_; }
    std::uint8_t topPitch() const { return topPitch_; }
    std::int64_t pageBars() const { return openedBars_.value_or(kPageSizes[pageSize_]); }

    // Opens a selection of bars as the page (Enter on a selection in the arrangement): from a
    // time to another, as many bars as there, up to the most a page holds; turning then moves
    // on by as many, until zooming brings pages back into line.
    void openBars(const SongCursor& cursor, core::Tick from, core::Tick to);
    core::NoteFraction grid() const; // the track's
    void addNewNote(Region& inspector, const core::Track& track) const;
    int noteRows() const; // the pitch rows fully in view
    int rulerRows() const;
    // The song's key at a time as this track's notes are spelled by it, and a pitch named by it.
    const core::Key* keyAt(core::Tick tick) const;
    // The key a chord's name is spelled by there: that, or the one its section's notes suggest.
    const core::Key* chordKeyAt(core::Tick tick) const;
    std::string pitchNameAt(std::uint8_t pitch, core::Tick tick) const;
    int keyRows() const;      // the key strip's, after the tempo's, none without keys
    int chordRows() const;    // the chord-name lane's, after the keys, while it shows
    int tempoRows() const;    // the tempo strip's, after the marks, none while it's hidden
    int takeBandRows() const; // the take bands', below the bar numbers
    int takeRows() const;
    // The track's lane height, , c h, and the lane's height in pixels from it.
    core::LaneHeight laneSize() const;
    int laneHeight() const;
    // The notes the settings being tried take away from what's being edited.
    std::vector<core::Event> draftTakes() const;
    // The band percussion ghosts show in, above the lane: its rows, one's height and all of it.
    std::vector<GhostDrum> bandRows() const;
    int bandRowHeight() const;
    int bandHeight(std::size_t rows) const;
    int bandMargin() const; // above its first row and below its last

    // The note the cursor is on, at its pitch from its start to before its end, as an index
    // into the track's events; or none. Of two, the one starting later.
    std::optional<std::size_t> currentNote() const;
    // The same at another time, at the cursor's pitch.
    std::optional<std::size_t> noteAt(core::Tick tick) const;
    // Where h and l go from a time: a grid step, or off a note there in one.
    core::Tick stepLeft(core::Tick tick) const;
    core::Tick stepRight(core::Tick tick) const;

    // Whether the cursor is in the controller lane below the notes (gl), where it moves in time
    // and changes values (see Editing in the lane in the design); and going in and out.
    bool inLane() const { return inLane_; }
    void enterLane();
    void leaveLane() { inLane_ = false; }
    // What the lane shows, the track's own (velocity, a controller, pitch bend or pressure), or
    // while the join inspector is on a controller's item, its; whether it's the notes'
    // velocities, and its name on the left: vel, cc1, bend or pres.
    core::Lane lane() const;
    bool velocityLane() const;
    // Whether it's the song's tempo, the conductor's, rather than the track's.
    bool tempoLane() const;
    // The points the lane shows and edits, and their values: the track's events in it, or the
    // song's tempo changes. Only
    // the view's own changes edit through it; the const one is for reading.
    std::unique_ptr<LaneSource> laneSource() const;
    std::unique_ptr<LaneSource> laneSource();
    // Whether the lane is a pedal's, sustain and the like; and drawn as its regions, not its
    // values (, c v).
    bool isPedalLane() const;
    bool isSwitchLane() const;
    // Where a pedal is down on the track, each from its press to its lift, with the press's
    // index into the track's events.
    std::vector<core::PedalRegion> pedalRegions(std::uint8_t controller) const;
    // A region's events, by index: its press, any values within it, and its lift.
    std::vector<std::size_t> regionEvents(const core::PedalRegion& region) const;
    // Adding, deleting, moving, lengthening and shortening a pedal's regions, as notes are.
    std::optional<bool> editPedal(std::string_view command, int n);
    std::string laneLabel() const;
    // Shows a lane on the track, as , c c's list and :lane choose it, remembering it as used
    // when chosen, and not when ]c and [c step to it.
    void showLane(const core::Lane& lane, bool chosen = true);
    // The list , c c opens, while it's open: the choices as shown, and the lanes they are.
    const ChoiceList* laneChooser() const { return laneChooser_ ? &*laneChooser_ : nullptr; }
    // The note whose velocity the lane's cursor is on: at the cursor's pitch, starting in its
    // grid step; or none.
    std::optional<std::size_t> laneNote() const;
    // The notes a Visual selection in the lane takes: those starting in its time, and in a
    // Ctrl-v box only those whose velocities are between its values.
    std::vector<std::size_t> laneTaken() const;
    // A pedal's whole regions, down to up, for those whose starts a selection takes.
    std::vector<std::size_t> wholeRegions(const std::vector<std::size_t>& starts) const;

    // The time the cursor covers, from its start to its end (decided October 2026): the
    // current note's, or on an empty spot the default note's from the cursor, the note o would
    // add, so it shows what you'd get.
    std::pair<core::Tick, core::Tick> cursorSpan() const;

    // Controller ramps in the lane (designed 17 November 2026), and in the tempo lane the
    // song's tempo ramps (8 December 2026). The ramp of the lane's stream the cursor is in, from
    // its start to its end, by its index in laneRamps(); and whether a ramp's draft is open in
    // the inspector.
    std::optional<std::size_t> currentRamp() const;
    // The chord object the cursor's on (agreed 14 December 2026): in its time and between its
    // lowest and highest notes, in the notes rather than the lane, where no note is current, as
    // a note is the more particular, unless it's the one just moved or changed, which keeps
    // the cursor until another command (decided on trial, 14 December 2026); by its index in
    // shownChordObjects().
    std::optional<std::size_t> currentChordObject() const;
    // Plays the notes one makes, together, a muted one's too, as a muted note is heard.
    void hearChordObject(std::size_t index) const;
    // What the inspector shows: the current note, the lane's event or ramp, or an open draft.
    Inspection inspection() const;
    bool draftingRamp() const { return rampDraft_.has_value(); }
    // Cancels what's being edited in the inspector, as closing the window does first.
    void cancelEditing() override;

    // The join inspector (, k j), on the inspector's panel, the keys its own until it's kept
    // or cancelled; opened on a join at a time in the song, the cursor going there.
    void inspectJoin(JoinInspector inspector, core::Tick at);
    // The join the cursor stands on, at its time and off a note, in the comp, as a ramp is
    // current in its span (decided 2 December 2026); none while editing.
    std::optional<JoinPlace> currentJoin() const;
    const JoinInspector* joinInspector() const
    {
        return joinInspector_ ? &*joinInspector_ : nullptr;
    }
    // What the status line says while it's open.
    static constexpr std::string_view kJoinInspectorHint =
        "j k items, h l or 1-3 rules, Alt-h Alt-l move it; Ctrl-Enter keeps, Escape cancels; "
        "Space plays";

private:
    const core::MeterMap& meter() const;
    std::optional<core::TrackId> trackId() const;
    // The track's ramps, as shown: none on a take, as they belong to the part.
    std::span<const core::ControllerRamp> shownRamps() const;
    // The ramps the lane draws and edits: the track's as shown, or in the tempo lane the song's
    // tempo ramps, From and To in the lane's values.
    std::vector<core::ControllerRamp> laneRamps() const;
    // The track's chord objects, as shown: none on a take, as they belong to the part, as ramps
    // do.
    std::span<const core::ChordObject> shownChordObjects() const;
    std::vector<std::vector<int>> shownChordVoicings() const;
    // Where the track's events a query matches are, in order: a note at its time and pitch,
    // and others at their time and the cursor's pitch, which going to one keeps.
    std::vector<std::pair<core::Tick, std::uint8_t>>
    matchPlaces(const core::EventQuery& query) const;
    // Where the view would end, starting at a tick: as many bars on, at the same place in the
    // bar, or while it's scrolled, its length on. And where the section's page of whole bars
    // holding a tick starts, pages restarting at each section.
    core::Tick viewEnd(core::Tick start) const;
    core::Tick pageStart(core::Tick tick) const;
    // Turns the view by its own width until a time, the cursor's or the playhead's, is in it,
    // keeping its place in the bar, as many bars wide again.
    void turn(core::Tick tick);
    // Shows the section's page of whole bars holding the cursor, as when a track opens.
    void align();
    // Zooms to a page size, keeping the cursor's place on screen.
    void zoomTo(std::size_t size);
    core::Tick gridTicks() const;
    // The grid steps, counted from each bar line: the next after a tick, and the last before.
    core::Tick gridAfter(core::Tick tick) const;
    core::Tick gridBefore(core::Tick tick) const;
    core::Tick lastTick() const; // the song's last, where the cursor can go

    // Moves the cursor in time, or to a pitch, or to another track, keeping it in view.
    void moveTo(core::Tick tick);
    void moveToPitch(int pitch);
    void showTrack(std::size_t track, std::optional<std::uint8_t> pitch);

    // Keeps the cursor's pitch in view, scrolling no further than it must; or puts it in the
    // middle of the view.
    void follow();
    struct Fold
    {
        FoldMode mode = FoldMode::Occupied;
        bool section = false;
        bool enabled = false;
    };
    using PitchMask = std::bitset<128>;
    struct PitchRows
    {
        std::array<int, 128> pitches{};
        std::array<int, 128> index{};
        int count = 0;
    };
    const Fold* activeFold() const;
    const PitchMask& foldPitches() const;
    PitchMask displayedPitches() const;
    std::optional<PitchMask> foldedSelectionPitches() const;
    PitchRows pitchRows() const;
    int topRow(const PitchRows& pitches) const;
    void stepPitchRows(int by, bool scroll = false);
    void startFold();
    void centre();
    // The middle of the track's notes' range, or middle C if it has none.
    std::uint8_t middlePitch() const;
    // Where ( and ) go: the start of each chord of the track's notes.
    std::vector<core::Tick> chordStarts() const;
    // The ruler above the notes: the sections, labels and play-from marker, then the bars.
    void addRuler(Region& ruler, const TimeScale& scale, const Page& page) const;
    // What drawing a lane's contents shares: the lane's region and size, the page across it,
    // its scale of values, from the lowest a little above its bottom to the highest at its
    // top, and the events a selection takes.
    struct LaneDrawing
    {
        Region& lane;
        const Page& page;
        const TimeScale& scale;
        int width;
        int height;
        int lineWidth;
        const core::Lane& shown;
        int low;
        int high;
        int top;
        int floor;
        const std::vector<std::size_t>& taken;

        int y(int value) const { return floor - (floor - top) * (value - low) / (high - low); }
    };
    void addPedalRegions(const LaneDrawing& d) const;
    const core::EventList* performedEvents() const;
    void addControllerValues(const LaneDrawing& d) const;
    // The join inspector's focused item, if it's the stream a lane shows.
    const core::JoinItem* joinLaneItem(const core::Lane& shown) const;
    // The view's bar and the inspector, above the ruler.
    void addBars(Frame& frame, const Page& page) const;
    void addHeader(Frame& frame, const Page& page) const;

    // The track's name, or its number if it has none, for messages.
    std::string trackName() const;
    // Changes the track's settings as an undo step, merged with the step before if it has the
    // same merge key (see core::Document::edit).
    void changeTrack(std::string title, std::string_view mergeKey,
                     const std::function<void(core::Track&)>& change);
    void setGrid(core::NoteFraction grid);
    // The default note's length, or nothing to follow the grid, as an undo step, and said.
    void setDefaultLength(std::optional<core::NoteFraction> length);
    // Changes the track's events as an undo step, merged as changeTrack's are, with anything
    // else in the song changed with them in the same step.
    bool editEvents(std::string title, const std::function<void(core::EventList&)>& change,
                    std::string_view mergeKey = {},
                    const std::function<void(core::Song&)>& also = {});
    // The note the cursor is on, or a message saying there's none to do something to.
    std::optional<std::size_t> noteHere(std::string_view what) const;
    // The notes of the chord holding the note under the cursor and as many chords after it as
    // the count says less one (ic), or none, saying so, if there's no note there.
    std::vector<std::size_t> chordHere(int count) const;
    // The notes of the chord holding the current note, by index, or none; and the inspector's
    // Chord block on one, its name, size and velocities.
    std::vector<std::size_t> chordOfCurrent() const;
    void addChord(Region& inspector) const;

    // Adds the default note at the cursor, or with advancing (O) as many as the count says one
    // after another, the cursor moving on past each; deletes or yanks notes, as indices into
    // the track's events, into the register with their ticks from a time; and puts the
    // register at the cursor's time.
    bool addNote(int count, bool advance);
    bool operateOn(std::string_view op, const std::vector<std::size_t>& notes, core::Tick from,
                   core::Tick span, const std::vector<std::size_t>& chords = {});
    // The chord objects shown starting in a time, by index; in a selection, those whose
    // lowest note it holds too, as the cursor is on one there (agreed 15 December 2026).
    std::vector<std::size_t> chordObjectsIn(core::Tick from, core::Tick to,
                                            bool selection = false) const;
    bool put(bool insert, bool ending = false, bool atPitch = false);
    // Makes the current note what an inspector field set it to, or says why it can't be.
    std::optional<std::string> setNote(const std::string& heading, const core::Event& changed);
    // The track's notes starting in a span of time, by index.
    std::vector<std::size_t> notesIn(core::Tick from, core::Tick to) const;
    // The Visual selection's span: from where it started to the cursor, the grid step at the
    // later end in, at every pitch; or nothing if there's none here.
    std::optional<std::pair<core::Tick, core::Tick>> selected() const;
    // With V, the pitches it takes, lowest and highest; with v, every pitch, so nothing.
    std::optional<std::pair<std::uint8_t, std::uint8_t>> selectedPitches() const;
    // Whether a note at a time and pitch is one the selection takes.
    bool takes(core::Tick tick, std::uint8_t pitch) const;
    bool selecting() const; // whether there's a Visual selection here
    // Where a range goes in time from the cursor, or nothing if it goes nowhere; and whether a
    // motion goes across pitches, which isn't a range yet, saying so if it does.
    std::optional<std::pair<core::Tick, core::Tick>> timeSpan(std::string_view motion, int count);
    bool acrossPitches(std::string_view motion) const;
    // Deletes or yanks the cursor's bar and those after it, its notes or as time (ab).
    bool operateOnBars(std::string_view op, int count, bool time);
    // The lane's Visual selection: its time, and with Ctrl-v the values it takes between,
    // lowest and highest; or none if it isn't in the lane.
    bool laneSelecting() const;
    std::optional<std::pair<core::Tick, core::Tick>> laneSpan() const;
    std::optional<std::pair<int, int>> laneValues() const;
    // The track's notes in the order Tab takes them in the lane: by chord, then low to high,
    // as their bars fan out, each with its own start and pitch.
    std::vector<std::pair<core::Tick, std::uint8_t>> laneOrder() const;
    // The same, each with its index into the track's events.
    struct LaneEntry
    {
        core::Tick tick = 0;
        std::uint8_t pitch = 0;
        std::size_t index = 0;
    };
    std::vector<LaneEntry> laneEntries() const;
    // The lane's v or Ctrl-v selection, as places in that order, from the first note it takes
    // to the last; or none, for no selection or one an object made, which takes time.
    std::optional<std::pair<std::size_t, std::size_t>> laneRange() const;
    // Where each note's bar is across the lane, by its index into the track's events, a
    // chord's fanned out side by side.
    std::vector<int> laneBarXs(const TimeScale& scale) const;
    // After a move in the lane, onto a note starting in the cursor's grid step if none there
    // is at its pitch, the lowest.
    void lanePick();
    // Asks for a value, or a change to it, for the lane's event or selection (Enter alone).
    bool askValue();
    // For messages: what the lane's values are (velocity, value, bend, pressure), so many of
    // what it takes (3 notes, 1 event), and that the cursor's on none.
    std::string laneValueName() const;
    std::string laneTaking(std::size_t count) const;
    std::string laneNothing() const;
    std::string laneNoneThere() const; // that a selection takes none
    // Where an edit in the lane is, for its undo step's title: in the track, or nothing for the
    // tempo, the song's.
    std::string laneIn() const;
    // The value the lane holds at a time, from its last event there; adding an event with a
    // value; moving the current event or a selection's (Alt-h, Alt-l, Alt-H, Alt-L); and d
    // and y on a controller's events.
    int heldValue(core::Tick tick) const;
    std::optional<int> priorValue(core::Tick tick) const;
    bool addLaneEvent(core::Tick tick, int value);
    bool moveLaneEvents(std::string_view command, int n);
    bool laneOperate(std::string_view op, std::string_view motion, int count);
    // , c c: opens the list of lanes to choose from; ]c and [c: the track's next or previous.
    bool chooseLane();
    bool stepLane(int by);
    // Shows the track so many on from the ghost shown as the only one.
    bool stepGhost(int by);
    // The lanes offered, in the list's order, with how each is shown.
    std::vector<std::pair<core::Lane, std::string>> laneChoices() const;
    // The lane's own commands: k, j, K, J, Enter and Tab there.
    std::optional<bool> runLane(std::string_view command, int count);
    // Sets each of some events' values in the lane to what a change makes of it, as an undo
    // step merged with the next if it has the same merge key, saying if none changed.
    bool setLaneValues(const std::vector<std::size_t>& indices,
                       const std::function<int(int)>& change, std::string title,
                       std::string_view mergeKey);
    // Controller ramps. A draft is a ramp being made or changed in the inspector: its changes
    // are one undo step, merged by its key, kept by Enter and taken back by Escape.
    struct RampDraft
    {
        core::TrackId track;
        std::size_t index; // in the track's ramps, or the song's tempo ramps
        bool created;      // made by , c r, so cancelling it makes none
        core::Lane lane;
    };
    // A change to a ramp in a song, the track's or the tempo's as the ramp's lane says.
    enum class RampOp : std::uint8_t
    {
        Add,
        Replace,
        Remove,
        Convert,
    };
    core::Song::RampEdit changeRamp(core::Song& song, core::TrackId id, RampOp op,
                                    std::size_t index, const core::ControllerRamp& ramp) const;
    // A ramp as titles name it: "the cc1 ramp in Piano", or "the tempo ramp".
    std::string rampName(const core::Lane& lane) const;
    std::optional<core::ControllerRamp> draftRamp() const;
    Inspection rampInspection(const core::ControllerRamp& ramp) const;
    // Whether a lane selection takes a ramp's events, which can't be changed one by one.
    bool rampTaken() const;
    // , c r: a ramp across the selection or the cursor's bar, opened as a draft; and opening
    // the cursor's ramp as one, with e or Enter.
    bool makeRamp();
    bool openRamp(std::size_t index, bool created);
    // Sets or steps a draft's field, saying why not if it can't be.
    std::optional<std::string> setRampField(const std::string& heading, const std::string& text);
    std::optional<std::string> stepRampField(const std::string& heading, int steps);
    std::optional<std::string> applyRamp(const core::ControllerRamp& ramp);
    // Once a draft is kept or cancelled: says which, and on cancelling while playing sends
    // the value at the playhead again.
    void rampFinished(bool kept);
    // , c R: makes the cursor's ramp ordinary events.
    bool convertRamp();
    // x on a ramp: removes it, what it hid playing again, into the register for p.
    bool deleteRamp(std::size_t index);
    // Alt-h, Alt-l and their fine forms move a ramp, = - + _ move its end, the curve stretched
    // over its new length (decided 17 November 2026); steps one after another undo together.
    bool retimeRamp(std::size_t index, std::string_view command, int n);
    void addRamps(const LaneDrawing& d) const;

    // A chord object's commands (agreed 14 December 2026), with the cursor on one and nothing
    // selected, in place of the current note's: x deletes it into the register, the moves move
    // it in time, Alt-k and Alt-j transpose its symbol a semitone with its register and Alt-K
    // and Alt-J move its register an octave, = - + _ move its end, and the mute and velocity
    // keys act on it. Nothing for another command.
    std::optional<bool> runChordObject(std::string_view command, int count);
    // Changes one, as the change makes it, merging steps with the same key into one undo step;
    // refused, saying why, where the song refuses it. The cursor goes with it in time, and with
    // `follow` in pitch, as far as its lowest note moves, so it stays on it however Leading
    // re-voices it; and it's heard if its notes change.
    bool changeChordObject(std::size_t index, const std::string& title,
                           const std::function<bool(core::ChordObject&)>& change,
                           const std::string& mergeKey, bool follow = false);
    // dd, yy and x: one into the register, its start at the register's, out of the song if
    // deleted.
    bool takeChordObject(std::size_t index, bool remove);
    // ic and ac on a chord object (agreed 15 December 2026): ac the object itself, d and y
    // taking it; ic its notes, y yanking them as plain notes, as baking it into the register,
    // and d refused, as they're made by it. Nothing done (none) where it isn't on one.
    std::optional<bool> operateOnChordObject(std::string_view op, std::string_view motion);
    // e on one: its settings in the inspector panel, each change made at once and
    // heard, all one undo step, Escape putting it back as it was.
    struct ChordDraft
    {
        core::TrackId track;
        std::size_t index; // in the track's chord objects
    };
    std::optional<ChordDraft> chordDraft_;
    // The chord object just changed, which keeps the cursor though it's moved onto a note, until
    // a command other than its edits; and the one the cursor's on in its time and pitch, notes
    // aside, which it's kept while it's there.
    std::optional<std::size_t> heldChord_;
    // The track's chord objects and their notes as last shown, so when one the cursor was on is
    // voiced again under it, by a transform, its panel or undo, the cursor goes into its notes.
    struct ChordsShown
    {
        core::TrackId track;
        std::vector<core::ChordObject> objects;
        std::vector<std::vector<int>> voicings;
    };
    std::optional<ChordsShown> chordsShown_;
    void followChordObject();
    std::optional<std::size_t> chordObjectUnderCursor() const;
    bool holdsChordObject() const;
    bool openChordObject(std::size_t index);
    std::optional<core::ChordObject> draftChordObject() const;
    std::optional<std::string> setChordField(const std::string& heading, const std::string& text);
    std::optional<std::string> stepChordField(const std::string& heading, int steps);
    std::optional<std::string> applyChordObject(const core::ChordObject& object, bool heard);
    void chordFinished(bool kept);

    // The commands run in the notes area, and in the lane, moves in time.
    std::optional<bool> runNotes(std::string_view command, int count);
    // Its parts, each returning nothing for a command that isn't its own.
    std::optional<bool> runNoteMove(std::string_view command, int count, bool keepsBarOffset);
    std::optional<bool> runNoteJump(std::string_view command, int count);
    std::optional<bool> runNoteEdit(std::string_view command, int count);

    // Changes the current note, the cursor going with it, unless it would go before the song's
    // start or past its last tick, or run into another note of its pitch. The change says
    // whether it can be made, giving its own message if not.
    bool changeNote(std::string_view verb, const std::function<bool(core::Event&)>& change);
    // The same change to every note a selection takes, refused whole if it can't be made to
    // one, the selection going with them; moves one after another undo together.
    bool changeSelected(std::string_view verb, const std::function<bool(core::Event&)>& change);
    // The notes a selection takes, by their index in the events.
    std::vector<std::size_t> selectedNotes() const;
    // Mutes or unmutes the selected notes or the current one; the toggle unmutes them where
    // they're all muted already.
    bool muteNotes(std::string_view command);
    // The same in the lane: its events, a pedal by its whole region.
    // The notes and chord objects a selection takes, muted or unmuted together, by index.
    bool muteWithChords(std::string_view command, const std::vector<std::size_t>& notes,
                        const std::vector<std::size_t>& chords);
    // What they're called in messages and undo steps, as "E4 and the C" or "3 notes".
    std::string notesAndChords(const std::vector<std::size_t>& notes,
                               const std::vector<std::size_t>& chords) const;
    bool muteLaneEvents(std::string_view command);
    // In the tempo lane, the tempo changes and ramps it takes, as written.
    bool muteTempo(std::string_view command);
    // A time a number of nudges on, or back if negative: at least a tick each way, however
    // short the nudge is at the tempo there.
    core::Tick nudged(core::Tick tick, int nudges) const;

    // Keeps the page's end where it is, its bars now another track's.
    void keepPageEnd(core::Tick end);

    core::Document& document_;
    ViewHost& host_;
    std::optional<Pane> pane_; // among several, how it's drawn; none alone
    std::optional<Waiting> waiting_;
    bool focused() const { return !pane_ || pane_->focused; }
    // The Visual selection here: the window's in the focused pane, or the one waiting.
    std::optional<Selection> visual() const
    {
        if (focused())
            return host_.selection();
        return waiting_ ? std::optional{waiting_->selection} : std::nullopt;
    }
    int songHeight() const { return pane_ ? pane_->viewHeight : layout_.main.height; }
    void addPaneTitle(Frame& frame) const;
    std::size_t track_ = 0;
    std::optional<core::TrackId> shownTrack_; // which that was, to follow it as tracks move
    std::optional<core::EditTarget> take_;    // the take edited, if one is
    // Reuse the projection while drawing and moving around the same take.
    struct TakeEvents
    {
        std::weak_ptr<const core::Section> section;
        core::Tick start;
        std::shared_ptr<const core::EventList> events;
    };
    mutable std::optional<TakeEvents> takeEvents_;
    core::Tick time_ = 0;
    core::Tick viewStart_ = 0;
    // While scrolled in time, the view's length, kept so its scale stays put over bars of
    // another length; until it turns or zooms, or a track opens, when it's whole bars again.
    std::optional<core::Tick> viewLength_;
    std::uint8_t pitch_ = 60;
    std::uint8_t topPitch_ = 72;
    std::optional<core::Tick> barOffset_; // where in the bar { and } keep to, while repeated
    std::size_t pageSize_ = kDefaultPageSize;
    std::optional<std::int64_t> openedBars_; // the bars of a selection opened as the page
    std::optional<core::Tick> playhead_;
    bool opened_ = false;                            // on a track yet, since the song was shown
    std::map<core::TrackId, std::uint8_t> pitches_;  // the pitch last used on each track
    std::map<core::TrackId, std::size_t> pageSizes_; // and the page size
    std::map<core::TrackId, Fold> folds_;
    struct FoldCache
    {
        core::TrackId track;
        std::uint64_t version;
        FoldMode mode;
        std::optional<std::size_t> section;
        PitchMask pitches{};
    };
    mutable std::optional<FoldCache> foldCache_;
    bool inLane_ = false;
    bool pedalValues_ = false; // a pedal's lane showing its values, not its regions (, c v)
    bool zeroTyped_ = false;   // 0 typed in a controller's lane, for Enter to set 0
    std::optional<ChoiceList> laneChooser_;
    std::optional<RampDraft> rampDraft_;
    std::optional<JoinInspector> joinInspector_;
    void typeInJoin(char32_t character);
    std::optional<bool> runInJoin(std::string_view command);
    void finishJoin(bool keep);
    void showJoinItem();
    // Moves the join in the inspector a grid step or a nudge; why not, if it can't.
    std::optional<std::string> moveJoin(std::string_view command);
    std::vector<core::Lane> laneChoices_; // what laneChooser_'s choices are
    InspectorEditor editor_;
    int width_ = 0;
    CellSize cell_{1, 1};
    WindowLayout layout_;
};

} // namespace modal::ui
