// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/ui/command_line.hpp>
#include <modal/ui/commands.hpp>
#include <modal/ui/event_list.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/inspector_edit.hpp>
#include <modal/ui/layout.hpp>
#include <modal/ui/view.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modal::ui
{

// The event list (decided in milestone 4): one track's events at a time, with the
// conductor's section starts, meter and tempo changes and labels among them, dimmed, and
// the end of the song last; or the conductor's own list, track 0. A row for each event,
// with its fields in columns under fixed headings; the cursor is on one field of one row.
// A bar at the top names the track and the section the cursor is in, and the inspector below
// it shows the cursor's row in full.
class EventListView final : public View
{
public:
    // The view's own commands.
    static std::span<const CommandInfo> commands();

    // Shows the document's song, from track 1 (or the conductor's list, if there are no
    // tracks). The document and the host outlive the view.
    EventListView(core::Document& document, ViewHost& host);
    EventListView(const EventListView&) = delete;
    EventListView& operator=(const EventListView&) = delete;

    std::string_view name() const override { return "the event list"; }
    std::optional<std::string> selectionStatus() const override;
    std::optional<std::pair<core::Tick, core::Tick>> selectionSpan() const override;
    std::optional<std::size_t> selectionIndex() const override { return row_; }
    std::optional<std::variant<CopySelection, std::string>> copySelection() const override;
    void selectObject(std::string_view object, int count, Selection& selection) override;
    std::vector<int> topHeights(CellSize cell) const override;
    void resize(const WindowLayout& layout, int width, CellSize cell) override;
    std::optional<bool> run(std::string_view command, int count) override;
    bool operate(std::string_view op, std::string_view motion, int count) override;
    std::optional<OperatorTarget> target(std::string_view motion, int count) override;
    std::optional<std::pair<core::Tick, core::Tick>> timeOf(std::string_view motion,
                                                            int count) override;
    // Whether the cursor is on a chord object's row.
    bool onChordObject() const;
    std::optional<std::string> describeRange(std::string_view op,
                                             std::string_view motion) const override;
    void addRegions(Frame& frame) const override;
    std::optional<core::EventQuery> queryHere() const override;
    std::string matchStatus(const core::EventQuery& query) const override;
    std::optional<OperatorTarget::Part> matchesHere(const core::EventQuery& query) const override;
    std::string position(core::Tick tick) const override;
    SongCursor cursor() const override;
    const core::MeterMap& cursorMeter() const override;
    void setCursor(const SongCursor& cursor) override;
    core::EditPlace place() const override;
    void restore(const core::EditPlace& place) override;
    void refresh() override;
    void showSong() override;
    void showPlayhead(core::Tick playhead, Follow follow) override;
    void stopPlayhead(std::optional<core::Tick> cursorTo) override;
    bool typing() const override { return field_.has_value() || editor_.active(); }
    std::optional<std::string> typingHint() const override
    {
        // On a ramp's point, where to change it, as the piano roll's lane says on a ramp.
        if (!typing() && !host_.selection() && rampOf(row_))
            return "A ramp's point: change the ramp in the piano roll's lane";
        if (!typing() && !host_.selection() && tempoRampOf(row_))
            return "A tempo ramp's change: change the ramp in the tempo lane";
        if (!typing())
            return std::nullopt;
        return "Enter sets it, Tab goes on, Escape leaves it; Up and Down step it";
    }
    void type(char32_t character) override;
    void paste(std::u32string_view text) override;
    std::u32string typedText() const override;
    std::optional<bool> runTyping(std::string_view command) override;
    void cancelEditing() override;

    // The track shown: 0 for the conductor, then 1 for the first track.
    std::size_t track() const { return track_; }
    const EventList& list() const { return list_; }
    std::size_t row() const { return row_; }
    Column field() const; // the cursor's, on its row
    std::size_t top() const { return top_; }
    int viewRows() const; // rows of events fully shown

    // The row playing, while playing: the last at or before the playhead.
    std::optional<std::size_t> playheadRow() const { return playheadRow_; }

    // Whether a field is being edited in place (after Enter), and what's typed there.
    bool editingField() const { return field_.has_value(); }
    const CommandLine& fieldLine() const { return fieldLine_; }

private:
    // The row a mark is shown on, and lands on.
    std::size_t markRow(const core::Mark& mark) const;
    void refuse(std::string message, MessageKind kind = MessageKind::Warning)
    {
        host_.refuse(std::move(message), kind);
    }
    void setMessage(std::string message, MessageKind kind)
    {
        host_.setMessage(std::move(message), kind);
    }

    // Shows a track's list, the cursor at or after a tick.
    void showTrack(std::size_t track, core::Tick tick);
    EventList listOf(std::size_t track) const;
    void moveRows(std::int64_t by);

    // Moves to the first row at or after a time a motion reached. Going back, if that row
    // isn't earlier than the cursor's, the motion is taken again from there until it is, or it
    // can go no further, so it never sticks.
    void land(core::Tick target, bool forward, const std::function<core::Tick(core::Tick)>& again);

    // The rows starting chords: events starting together, within the chord window of the
    // first of them; in the conductor's list, its rows.
    std::vector<std::size_t> chordStarts() const;
    // The rows of the track's events a query matches, in order.
    std::vector<std::size_t> matchRows(const core::EventQuery& query) const;

    // The rows a range or object takes from the cursor, in either order; taken as bars, with
    // the bars' start and length.
    struct Rows
    {
        std::size_t from;
        std::size_t to;
        std::optional<core::Tick> bar = std::nullopt;
        core::Tick span = 0;
    };
    std::optional<Rows> rowsFor(std::string_view motion, int count);
    // The Visual selection's rows, first and last, or nothing if there's none here.
    std::optional<std::pair<std::size_t, std::size_t>> selectedRows() const;
    // A chord object's exact notes among those rows; controllers between them aren't selected.
    std::optional<std::vector<std::size_t>> selectedChord() const;

    // Deletes or yanks the track's own events among some rows, which may be in either order.
    // Deletes or yanks the track's events among rows; with a bar's start, taken as bars, their
    // ticks from it, and the bars' length.
    bool operateRows(std::string_view op, std::size_t from, std::size_t to,
                     std::optional<core::Tick> bar = std::nullopt, core::Tick span = 0);
    // The same for some of the track's events, and of its chord objects, each by index in
    // order, the cursor going to a row.
    bool operateEvents(std::string_view op, const std::vector<std::size_t>& taken, std::size_t row,
                       std::optional<core::Tick> bar = std::nullopt, core::Tick span = 0,
                       const std::vector<std::size_t>& chords = {});
    // The notes of the chord holding the note on the cursor's row and as many chords after it
    // as the count says less one (ic), or none, saying so, if it isn't a note's.
    std::vector<std::size_t> chordHere(int count);
    bool put(bool ending = false);

    // Starts editing the field under the cursor in place, with its value in it; then sets it
    // from what's typed, or steps it.
    Inspection inspection() const;
    // The ramp whose point the row is, as its index in the track's ramps; and a refusal to
    // edit that point one by one, saying where its ramp is changed.
    std::optional<std::size_t> rampOf(std::size_t row) const;
    bool refuseRampPoint(std::size_t ramp);
    // The tempo ramp a tempo row's change is made by, by its index in the song's, if one is.
    std::optional<std::size_t> tempoRampOf(std::size_t row) const;
    bool refuseTempoRampChange(std::size_t ramp);
    // M in the conductor's list: its tempo changes and ramps, as written.
    bool muteConductor(std::string_view command);
    // Mutes or unmutes the events selected or the one at the cursor; the toggle unmutes them
    // where they're all muted already.
    bool muteEvents(std::string_view command);
    std::optional<bool> runInspector(std::string_view command);
    bool openField();
    bool addNote(); // o: a note at the cursor's time, editing its pitch first
    bool finishField();
    bool stepFieldBy(int steps);

    // The conductor's list: sets a row's value (a section's or label's name, a tempo, a
    // meter) from text or steps it, or deletes the tempo and meter changes and labels among
    // some rows, but not a section's own tempo and meter at its start, nor a section.
    std::optional<std::string> setConductor(std::size_t row, std::string_view text);
    std::optional<std::string> stepConductor(std::size_t row, int steps);
    bool deleteConductor(std::size_t from, std::size_t to);

    // Replaces the event of a row with a changed one, if it doesn't overlap a note of its
    // pitch, and puts the cursor on it. Returns why not, or nothing.
    std::optional<std::string> replaceEvent(std::size_t row, const core::Event& changed,
                                            Column field);
    // Sets or, with steps, steps a field of a chord object's row, by its heading in the
    // inspector (Chord, Start, Length, Velocity and the others), as the piano roll does, and
    // puts the cursor on it where it's gone. Returns why not, or nothing.
    std::optional<std::string> changeChordRow(std::size_t row, std::string_view heading,
                                              std::string_view text, int steps);

    // Changes the song as one undo step, made where the cursor is, and shows the change.
    bool edit(std::string title, const std::function<void(core::Song&)>& change);
    std::string trackName() const;
    void moveFields(int by);
    void follow();
    std::size_t rowAtOrBefore(core::Tick tick) const;

    Region listRegion() const;
    Region inspectorRegion() const;
    int inspectorPadding() const { return cell_.height / 4; }
    Region barRegion() const;

    core::Document& document_;
    ViewHost& host_;
    std::size_t track_ = 0;
    EventList list_;
    std::size_t row_ = 0;
    Column wanted_ = Column::Position;    // the field the cursor keeps to, as rows change
    std::optional<core::Tick> barOffset_; // where in the bar { and } keep to, while repeated
    std::size_t top_ = 0;
    struct FieldPrompt
    {
        std::size_t row;
        Column column;
        bool fresh;                        // typing replaces the value; keys that edit it keep it
        std::optional<core::Event> adding; // a note being added by o, shown after the row
    };
    InspectorEditor editor_;
    std::optional<FieldPrompt> field_;
    CommandLine fieldLine_;
    int width_ = 0;
    CellSize cell_{1, 1};
    WindowLayout layout_;
    std::optional<std::size_t> playheadRow_;
};

} // namespace modal::ui
