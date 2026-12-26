// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/armed_range.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/track_fields.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace modal::ui
{

struct TakeChoice;

// The arrangement's tracks and ruler, first sketched in milestone 3's test view and drawn by the
// arrangement view (see ArrangeView). A row for each track, with its number and name in text cells,
// then its bars as blocks on one time scale, so a bar's block is as wide as the bar is long: shaded
// by how busy the bar is, with a gap before each while bars are wide enough, and a faint line for a
// bar with no notes. Section starts and labels are faint lines across every track. The ruler shows
// them by name, and the conductor's meters and bar numbers.
class ArrangePage
{
public:
    // The rows above the tracks, from the song's largest divisions to its smallest: the
    // section strip, labels' names, the play-from marker and the conductor's marks, the
    // conductor's meters, the tempo strip while it shows, the keys where the song has any, the
    // cursor's track's chords while the chord-name lane shows, and bar numbers, directly above
    // the bars they number and beside the track column's heading.
    static constexpr int kSectionRow = 0;
    static constexpr int kLabelRow = 1;
    static constexpr int kSignRow = 2;
    static constexpr int kMeterRow = 3;
    static constexpr int kTempoRow = 4;
    int tempoRows() const; // the tempo strip's, none while it's hidden
    int keyRows() const;   // the key strip's: one, or none without keys or the room
    int chordRows() const; // the chord-name lane's: one while it shows and there's room
    int rulerRows() const { return 5 + tempoRows() + keyRows() + chordRows(); }
    int numberRow() const { return 4 + tempoRows() + keyRows() + chordRows(); }
    // Shows or hides the chord-name lane's row.
    void setChordLane(bool shown);
    // The track column: the track's number, its name, its buttons, then a line, as wide as
    // they need. The name's width and the buttons are settings rather than fixed, so they can
    // later be configured.
    static constexpr int kNameColumns = 14; // the name's width unless set
    int headerColumns() const;
    void setNameColumns(int columns) { nameColumns_ = std::max(columns, 1); }
    void setTrackColumns(std::vector<TrackField> columns) { columns_ = std::move(columns); }

    // The length of time in a column of cells at each zoom, from zoomed in to out.
    static constexpr std::array<core::NoteFraction, 7> kZooms{
        core::NoteFraction{1, 16}, core::NoteFraction{1, 8}, core::NoteFraction{1, 4},
        core::NoteFraction{1, 2},  core::NoteFraction{1, 1}, core::NoteFraction{2, 1},
        core::NoteFraction{4, 1}};
    static constexpr std::size_t kDefaultZoom = 2; // a quarter note to a column

    explicit ArrangePage(core::Song song);

    // Shows the song as it is now, after a change, keeping the cursor's track and time as far
    // as they still exist.
    void setSong(core::Song song);

    // Puts the cursor on a track (counting from 0) at a time, on the bar holding it, keeping
    // it in view.
    void setCursor(std::size_t track, core::Tick time);

    // The playhead, drawn as a line through the ruler and tracks, or none; and keeping a time
    // in view, a third of the way across once it's moving through, as the playhead is. The
    // view starts at a column, or smoothly for the playhead, exactly a third of the way back,
    // so the view glides under it rather than jumping a column at a time, which made the
    // playhead jump back with it.
    void setPlayhead(std::optional<core::Tick> playhead) { playhead_ = playhead; }
    void showTime(core::Tick time, bool smooth = false);

    // The view's state, for going back to where a change was made: the top track, the time at
    // the left and the zoom.
    void setView(std::size_t topTrack, core::Tick leftTick, std::size_t zoom);

    // The cursor on the section strip, on a section (counting from 0) rather than a bar of a
    // track; or none, back on the tracks. The view keeps the section in view.
    void setStripCursor(std::optional<std::size_t> section);
    std::optional<std::size_t> stripCursor() const { return stripCursor_; }

    // Fits the page to the main area, scrolling if the cursor would be out of view.
    void resize(Rect main, CellSize cell);

    // The cursor moves by the current track's bars, and between tracks keeping its time, so
    // it lands on the bar there that holds it, stepping through a track's take lanes where
    // they're open, as rows of their own (agreed 29 November 2026), unless going over them, from
    // track to track. Each of these keeps the cursor in view.
    void moveBars(std::int64_t by);
    void moveTracks(std::int64_t by, bool overLanes = false);
    void goToBar(std::int64_t bar); // on the current track, counting from 1
    void goToLastBar();

    // Scrolls the tracks by some rows, down if positive, and moves the cursor as far, as
    // Vim's Ctrl-D does.
    void scrollTracks(std::int64_t by);

    // Moves the cursor by some of the current track's bars, right if positive, and scrolls
    // the view by as long in time, so the cursor stays exactly where it is on screen; at the
    // start or end of the song the view stops and the cursor moves on. The view can then
    // start anywhere, not only at a column.
    void scrollBars(std::int64_t by);
    // How many of the current track's bars are fully in view, at least one: how far a page
    // scrolls.
    std::int64_t barsInView() const;

    // Zooms out by some steps, or in if negative, as far as the zooms go; or back to the
    // default.
    void zoomBy(int steps);
    void resetZoom();

    // Scrolls to put the cursor's bar and track in the middle of the view, as far as the
    // song allows.
    void centre();

    // How many tracks' rows are fully in view.
    int viewTracks() const;
    void setTakeLanes(std::span<const core::TrackId> expanded, const TakeChoice* choice);

    // The tracks and ruler, with the play-from marker in the ruler if there's one.
    // A Visual selection, drawn in place of the cursor's bar across the tracks: the tracks
    // from the top to the bottom one, counting from 0, from one time to another.
    struct Selected
    {
        std::size_t top;
        std::size_t bottom;
        core::Tick from;
        core::Tick to;
        bool sections = false; // on the strip, sections, drawn there too
    };
    // ownMeters tints a track's bars where it has a meter of its own, for whole sections;
    // recording shows the armed tracks' buttons as being recorded.
    void addRegions(Frame& frame, std::optional<core::Tick> playFrom = std::nullopt,
                    std::optional<Selected> selected = std::nullopt,
                    const std::vector<core::TrackId>& moving = {}, bool ownMeters = true,
                    bool recording = false, const core::ArmedSpans& ranges = {},
                    const TakeChoice* choice = nullptr,
                    std::span<const core::LaneChord> laneChords = {}, core::OwnChords own = {},
                    const core::GuessedKey& guessed = {}) const;

    // The cursor's track, bar (of the track's last) and meter, and the length of time in a
    // column, for the status line.
    std::string status() const;

    std::size_t track() const { return track_; }
    // The take lane the cursor is on, counting None's as 0, or none on the track's own row;
    // and the take there, by its number, 0 for None.
    std::optional<std::size_t> lane() const { return lane_; }
    std::optional<std::uint32_t> laneTake() const;
    void setLaneTake(std::uint32_t take);
    std::int64_t bar() const; // on the current track, counting from 1
    core::Tick time() const { return time_; }
    std::size_t topTrack() const { return topTrack_; }
    core::Tick leftTick() const { return leftTick_; }
    // The time at the view's right edge.
    core::Tick rightTick() const { return leftTick_ + viewColumns() * columnTicks(); }
    std::size_t zoom() const { return zoom_; }
    core::Tick end() const { return end_; }

    // How busy a stretch of a track is, from the notes starting in it: 0 for none, then 1 to
    // 4 for under 3/4 of a note to a quarter note, under 1.5, under 3, and more.
    static int density(std::size_t notes, core::Tick length, core::Ppqn ppqn);

private:
    const core::Track& currentTrack() const;
    const core::MeterMap& meterOf(const core::Track& track) const;
    std::int64_t lastBar(const core::Track& track) const;
    void follow();
    int trackRowsInView() const;
    int takeRows(std::size_t track) const;
    // The take lanes a track shows, all of them, though fewer may fit: none where closed.
    const core::TrackContent* lanePart(std::size_t track) const;
    int laneCount(std::size_t track) const;
    void fixLane();
    void findTakeTracks();
    core::Tick columnTicks() const;
    int viewColumns() const;

    core::Song song_;
    std::optional<core::Tick> playhead_;
    std::optional<std::size_t> stripCursor_;
    core::Tick end_ = 0;
    std::size_t track_ = 0;
    std::optional<std::size_t> lane_;
    core::Tick time_ = 0; // the cursor's place in time, kept as it moves between tracks
    std::size_t topTrack_ = 0;
    core::Tick leftTick_ = 0;
    std::size_t zoom_ = kDefaultZoom;
    int nameColumns_ = kNameColumns;
    std::vector<TrackField> columns_{arrangementColumns().begin(), arrangementColumns().end()};
    std::vector<core::TrackId> takeTracks_;
    std::vector<core::TrackId> expandedTakeTracks_;
    bool chordLane_ = false;
    std::optional<std::pair<core::TrackId, std::size_t>> choosingTake_;
    Rect main_;
    CellSize cell_{1, 1};
};

} // namespace modal::ui
