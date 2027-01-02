// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/edit_target.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/inspector_edit.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/view.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

// Of places in order, the nth after here, or before it, going round past the ends if asked
// (as a search does, and a find doesn't); and whether it went round. Nothing if there are
// none, or not as many without going round.
template <typename Place>
std::optional<std::pair<Place, bool>> nthPlace(const std::vector<Place>& places, const Place& here,
                                               bool forward, int n, bool wrap)
{
    if (places.empty())
    {
        return std::nullopt;
    }
    const auto size = static_cast<std::ptrdiff_t>(places.size());
    auto at = forward ? std::ranges::upper_bound(places, here) - places.begin() + n - 1
                      : std::ranges::lower_bound(places, here) - places.begin() - n;
    const bool wrapped = at < 0 || at >= size;
    if (wrapped && !wrap)
    {
        return std::nullopt;
    }
    at = ((at % size) + size) % size;
    return std::pair{places[static_cast<std::size_t>(at)], wrapped};
}

// Where the cursor is among matches, for the status line: "match 3/24" on one, or "24
// matches".
template <typename Place>
std::string matchCount(const std::vector<Place>& places, const Place& here)
{
    if (places.empty())
    {
        return "no matches";
    }
    if (const auto at = std::ranges::find(places, here); at != places.end())
    {
        return "match " + std::to_string(at - places.begin() + 1) + "/" +
               std::to_string(places.size());
    }
    return places.size() == 1 ? std::string{"1 match"} : std::to_string(places.size()) + " matches";
}

// An event as what to search for (* and #): a note's exact pitch, a controller, or a bend.
std::optional<core::EventQuery> queryFor(const core::EventData& data);

// What every view draws above itself (decided in milestone 4): its own bar, a title for it,
// then the inspector.

// The inspector's height: two lines, with a quarter of a line's padding above and below.
int inspectorHeight(CellSize cell);

// The background of a field free text is typed into, columns wide at x, y: inset by a hairline
// above and below so fields in rows one under another show apart. Text over it keeps the
// view's background, which shapes are painted over.
void addField(Region& region, int x, int y, int columns, CellSize cell);

// A track's button, three cells wide at x, y, the same in every view showing it: filled in its
// colour when on, its letter grey when off; Thru on a track not armed is its letter in its
// colour, unfilled, as it does nothing until armed. Boxed when the cursor's on it. While
// recording, an armed track's Arm button says R, as it's being recorded, rather than A, which
// says what the key does (decided 13 November 2026).
void addTrackButton(Region& region, int x, int y, CellSize cell, TrackField field,
                    const core::Track& track, Role background, bool cursor, bool recording = false);
inline constexpr int kTrackButtonColumns = 3;

// The inspector, on a panel of its own: the kind of thing, then headings above their values.
// Each column is as wide as its longest value can be, so the columns stay put as the cursor
// moves, a position or end as wide as positionWidth; a value that doesn't fit is cut short,
// and those after it left out. Every value is dim but while editing, when those that can be
// edited are bright (decided 17 November 2026, after use, the same in every view). An
// inspector edited as a panel (see InspectorEditor) has its Keep and Cancel buttons at its
// bottom right while it's being edited, the fields always kept clear of them.
// Notes have the kind above pitch and velocities on the left, and to the right a row each for
// Start, Length and Ends, across their coarse, fine and exact values. With an editor, its field
// is boxed.
// A value in a box of some columns: what's being typed if the editor is on its field, with the
// cursor, or else the value itself, cut short if need be. A field with choices shows an arrow at
// its right, and while its list is open, where the field is goes in listAt, for the list to drop
// from (see listRegion).
void inspectorValue(Region& region, const InspectorField& field, std::u32string text, int x, int y,
                    int columns, CellSize cell, const InspectorEditor* editor,
                    bool rightAligned = false, Rect* listAt = nullptr);

Region inspectorRegion(const Inspection& inspection, Rect bounds, int width, CellSize cell,
                       int positionWidth, const InspectorEditor* editor = nullptr,
                       Rect* listAt = nullptr, bool panel = false);

// The settings panel's strip (decided 3 December 2026): its title, then its fields, two to a
// row where there's room; or, where they're in groups, a column for each group, with its name,
// a row for each setting and the fields after it on its row; the buttons at the bottom right.
// Where the groups don't fit, the first shows with the one being edited.
void addSettingsPanelRegion(Frame& frame, const Inspection& inspection, Rect bounds, CellSize cell,
                            const InspectorEditor& editor);
// How many rows of cells the strip takes for an inspection, at a window's width.
int settingsPanelRows(const Inspection& inspection, int width, CellSize cell);

// How many columns a panel's Keep and Cancel buttons take, and where their row is.
inline constexpr int kPanelButtonColumns = 20; // "[ Keep ]  [ Cancel ]"
int panelButtonsY(Rect bounds, CellSize cell);

// The editor's drop-down list, if it has one open, from the field at listAt, kept within a
// space; to go in the frame after what it covers.
void addChoiceList(Frame& frame, const InspectorEditor* editor, Rect listAt, Rect within,
                   CellSize cell);

// Text padded with spaces to a number of characters, on its left (aligning it right) or its
// right; text already as long is left as it is.
std::string padText(std::string text, std::size_t width, bool alignRight);

// A time's place in a meter: its position, the time from the song's start and the meter
// there, each padded to the widest the song needs, so what follows stays put as it changes.
struct PlaceParts
{
    std::string position;
    std::string time;
    std::string meter;
};
PlaceParts placeParts(const core::Song& song, const core::MeterMap& meter, core::Tick tick);

// What comes before recording, as the song's settings have it: "Count-in 1 bar", "Count-in 3
// beats", "Pre-roll 2 bars", or "No count-in".
std::string countInText(const core::CountInSettings& countIn);

// When the metronome plays: "off", "while recording" or "always".
std::string whenText(core::MetronomeSettings::When when);

// The tempo at a time, as `120 BPM`, its number padded to the song's widest tempo.
std::string tempoText(const core::Song& song, core::Tick tick);

// The name of the section holding a time, padded to the song's longest name, which is cut
// short at 16 characters, or fewer where there's less room.
std::string sectionText(const core::Song& song, core::Tick tick, std::size_t most = 16);

// A value in a view's bar after its label, dim; or a label alone. Where the bar is too narrow
// for everything, those with the highest drop are left out first, and those at 0 never.
struct BarPair
{
    std::string label;
    std::string value;
    int drop = 0;
};

// What may be left out of a view's bar, from the first to go to the last: a track's
// quantise, program and bank, which come and go, quantise the longest; the section's bars; the
// piano roll's grid; and the section.
inline constexpr int kDropQuantise = 6;
inline constexpr int kDropProgram = 5;
inline constexpr int kDropBank = 4;
inline constexpr int kDropBars = 3;
inline constexpr int kDropGrid = 2;
inline constexpr int kDropSection = 1;

// A view's bar of labelled values, on the left and the right, leaving out what it must.
Region labelledBar(const std::vector<BarPair>& left, const std::vector<BarPair>& right, Rect bounds,
                   int width, CellSize cell);

// A track's number and name, channel and port (track 0 being the conductor), the names padded
// to the song's longest so what follows them stays put from track to track; then its
// playback quantise, program and bank where it has them.
std::vector<BarPair> trackPairs(const core::Song& song, std::size_t track);

// Where the cursor is: its position, time and meter, fixed in width; for a track, the meter
// followed by "own" where the track has a meter of its own, which the song's changes don't
// reach (decided 13 November 2026).
std::vector<BarPair> cursorPlacePairs(const core::Song& song, const core::MeterMap& meter,
                                      core::Tick tick,
                                      std::optional<core::TrackId> track = std::nullopt);

// The bar naming a track; and, in a view with a timeline, where the cursor is at the right:
// its section and the section's bars, then its place.
Region trackBarRegion(const core::Song& song, std::size_t track, std::optional<core::Tick> tick,
                      const core::MeterMap& meter, Rect bounds, int width, CellSize cell);

// A character drawn at a time in a row, as a mark's letter (ma) or the play-from marker.
struct RowSign
{
    int x = 0;
    int y = 0;
    char32_t character = 0;
    Role role = Role::Text;
    std::u32string label = {}; // after it, if there's room before the next sign
    bool moves = true;         // false for the play-from marker, whose place matters
    // Drawn in place of the character, as a meter is, after the other signs at its place, as
    // it's for a whole bar: whole if there's room before the next sign, or else a tick.
    std::u32string text = {};
    // On a tile of its colour, the character in the background's, as a mark's letter is
    // (decided 9 December 2026): a hairline wider than the character either side, and a
    // hairline more before the next sign, so tiles side by side stay apart.
    bool tile = false;
};

// Signs, each in a box of the background, so a line through the row doesn't run through it.
// Those in a row that would overlap go one after another from the leftmost, so marks a beat
// apart read "ab" from the first's place; at the same place, in the order given, a text last.
// One that doesn't move stays at its place, the next going after it.
void addRowSigns(Region& region, std::vector<RowSign> signs, CellSize cell);

// A mark's dot, at its time in a row of bars or notes, its letter being in the ruler's row of
// marks: a small square in the text's colour, ringed by a pixel of the background so it shows
// over bars and notes of any shade (decided November 2026, after a letter boxed there blotted
// out the bar under it). Its ring starts at x, so from where letters start, a pixel clear of
// the line at the time.
void addMarkDot(Region& region, int x, int y, CellSize cell);

// How a view's tempo strip shows: as chosen, or until one is chosen small where the tempo's
// heard to change and hidden otherwise. Its rows: none hidden, one small and three large.
core::TempoStrip shownTempoStrip(const core::Song& song, std::optional<core::TempoStrip> chosen);
int tempoStripRows(core::TempoStrip strip);
inline constexpr int kLargeTempoStripRows = 3;

// Whether a tempo, as it plays, changes anywhere: a change to the tempo already playing, such
// as a section starting at it, isn't one, and neither is the first, which every song has.
bool tempoChanges(const core::TempoMap& tempo);

// The tempo strip (decided 9 December 2026): a ruler's small graph of the tempo as it plays,
// rows high at y, from one tick to another, in the event-sign colour. A held line with a faint
// fill beneath it, and a thin line at each change up to the graph line, so a change too slight
// to move the line still shows; where they crowd, as in a ramp, they thin to a comb. Scaled
// from the slowest tempo to the fastest, at least 20 BPM apart, so a tempo is at the same height
// wherever the view is scrolled. More than a row high, its top row is kept for values: each
// stretch of held tempo has its BPM just above its line, where the stretch is wide enough to
// hold it with a gap, so a ramp's or a crowded run's have none and no two meet. A tempo ramp that
// plays is in the accent colour over its span, as in the tempo lane, to tell one that can still
// be opened from one baked into tempo changes (decided 9 December 2026, after use).
void addTempoStrip(Region& region, const core::TempoMap& tempo,
                   std::span<const core::TempoRamp> ramps, core::Tick from, core::Tick to, int y,
                   int rows, const std::function<int(core::Tick)>& toX, CellSize cell);

// The key strip (chosen from renders, 10 December 2026): a ruler's row of the song's keys, at y,
// from one tick to another, each a faint block in the notes' colour over as long as it lasts
// in its section, with its name from where the block comes into view: a section in the same key as
// the one before has its own, as it has a key of its own (decided 10 December 2026, after use). A
// name with no room is cut short, keeping its tonic, or left out. Where there's no key there's no
// block.
void addKeyStrip(Region& region, const core::Song& song, core::Tick from, core::Tick to, int y,
                 const std::function<int(core::Tick)>& toX, CellSize cell);

// The chord-name lane (decided 21 December 2026, its look chosen from renders 22 December 2026):
// a ruler's row of one track's chords, at y, from one tick to another, each a block in a shade of
// the notes' colour over as long as it lasts, named from where it starts or comes into view,
// spelled in the key there, or the one guessed from its section's notes. A name with no room is cut
// short, keeping its root, or left out. Where there's no chord, nothing. With `bars`, as in the
// arrangement, a bar where a chord starts with no room for its name shows the one heard for half
// the bar or more over the whole bar, or none.
void addChordStrip(Region& region, std::span<const core::LaneChord> chords, const core::Song& song,
                   std::optional<core::TrackId> track, core::Tick from, core::Tick to, int y,
                   const std::function<int(core::Tick)>& toX, CellSize cell, core::OwnChords own,
                   bool bars = false, const core::GuessedKey& guessed = {});

struct TimeScale;

// The same palette entry for a take in each view, even if its displayed number changes.
// The colour a take shows in, and its label, T and its number.
Role takeColour(const core::Take& take);
std::string takeLabel(const core::Take& take);

// Fills an area with diagonal lines, for time where nothing is chosen to play.
void addHatch(std::vector<Shape>& shapes, Rect area, Role role, std::uint8_t alpha, CellSize cell);

// The rows a part's take lanes need: None's, then one for each take.
int takeLaneCount(const core::TrackContent& part);

struct TakeLaneDisplay
{
    const core::TrackContent* part = nullptr;
    core::Tick sectionStart = 0;
    core::Tick sectionLength = 0;
    const TakeChoice* choice = nullptr;

    int rows(int available) const;
};

TakeLaneDisplay takeLaneDisplay(const core::Song& song, SongCursor cursor,
                                const TakeChoice* choice);
// The cursor on a lane, counting None's as 0, boxing a span of time there, if it has one, and its
// label lit.
struct TakeLaneCursor
{
    std::size_t lane;
    core::Tick from;
    core::Tick to;
    // A Visual selection's time on the cursor's lane, shaded as on a track's row.
    std::optional<std::pair<core::Tick, core::Tick>> selection;
};
// The arrangement's highlight for the cursor's bar or a selection, from one x to another in the
// lanes' bounds, run through them so it reads as one column across the tracks.
struct TakeLaneColumn
{
    int from;
    int to;
    std::uint8_t alpha;
};
// How strongly the cursor's bar shows across the arrangement's tracks: a faint guide, a
// selection being drawn in full.
inline constexpr std::uint8_t kCursorColumnAlpha = 70;
Region takeLanes(const TakeLaneDisplay& display, Rect bounds, TimeScale scale, CellSize cell,
                 bool indent = false, std::optional<TakeLaneCursor> cursor = std::nullopt,
                 std::optional<TakeLaneColumn> column = std::nullopt);

// Label the part of each active take that is visible on a timeline row.
void addTakeBands(Region& region, const core::Song& song, core::TrackId track,
                  const TimeScale& scale, core::Tick from, core::Tick to, int y, CellSize cell);

// An armed range in a ruler (decided 24 November 2026): a thin line along the bottom of the
// ruler from x0 to x1, with a cap rising at each end that's in view, so its boundaries show
// whatever the selection. The punch range's is dashed, in the recording colour; the loop's
// solid, in the accent colour, dim while looping is off, and lifted above the punch range's
// where the two overlap (decided 25 November 2026). A range running out of view on a side has
// no cap there, reaching the edge.
struct RangeBracket
{
    int x0 = 0;
    int x1 = 0;
    bool startShown = true; // a cap at x0
    bool endShown = true;   // a cap at x1
    Role role = Role::IndicatorArm;
    bool dashed = true;
    bool lifted = false; // above another bracket's line
};
void addRangeBracket(Region& region, const RangeBracket& bracket, int bottom, CellSize cell);

// The punch and loop ranges' brackets in a ruler showing left to right (end exclusive), at
// toX, the edges of a range out of view at 0 and width.
void addRangeBrackets(Region& region, const core::ArmedSpans& ranges, core::Tick left,
                      core::Tick right, const std::function<int(core::Tick)>& toX, int width,
                      int bottom, CellSize cell);

// The sections is and as take: the one holding a time and as many after it as the count says
// less one, as far as the last; their span of time, and their names as words ("Verse", "3
// sections from Verse").
struct SectionRange
{
    std::size_t first = 0;
    std::size_t count = 1;
    core::Tick from = 0;
    core::Tick to = 0;
};
SectionRange sectionsFrom(const core::Song& song, core::Tick tick, int count);
std::string sectionsText(const core::Song& song, const SectionRange& range);

// What as takes after an operator, for the hint menu: the section itself for d and y, and
// nothing for the others, to which it's is.
std::optional<std::string> sectionDescription(std::string_view op);

// Whether a motion is is or as.
inline bool isSectionObject(std::string_view motion)
{
    return motion == "object-section-contents" || motion == "object-section";
}

// How a lane is named in its list and the inspector: Velocity, 74 Brightness, Pitch bend,
// Aftertouch.
// Why an ordinary event edit would disturb a ramp's owned points, if it would.
// Why a target's events can't be changed to these: for a take, an event outside its span
// (`Outside take 5, bars 3–4`, agreed 29 November 2026); for the comp, a ramp's point changed.
std::optional<std::string> targetEditRefusal(const core::Song& song, const core::EditTarget& target,
                                             const core::EventList& changed);
// The pitch for notes entered where the cursor has none of its own, as a phrase's first goes
// nearest: the last note's before a time, the lowest of those struck together, or else middle C.
int pitchBefore(const core::EventList& events, core::Tick at);
// Events added to a take, at song ticks, as a put into it or Copy to take adds them (decided
// 30 November 2026): its events with them merged in, over what's there, or why they can't go:
// a note running into one of its pitch there (`Would overlap the E2 at 1:1:000`), or an event
// outside the take's span.
std::variant<core::EventList, std::string>
addedToTake(const core::Song& song, const core::EditTarget& take, std::vector<core::Event> added);
// Why editing a take refuses what changes the song's time, or its part's ramps.
std::string takeEditRefusal(const core::Song& song, const core::EditTarget& target);
std::optional<std::string> rampEventEditRefusal(const core::Song& song, core::TrackId track,
                                                const core::EventList& changed);

std::string laneTitle(const core::Lane& lane);

// A ramp's shapes and their names, in the order Up and Down step through them.
inline constexpr std::array<std::pair<core::ControllerRamp::Shape, std::string_view>, 4>
    kRampShapes{{
        {core::ControllerRamp::Shape::Linear, "Linear"},
        {core::ControllerRamp::Shape::Curve, "Curve"},
        {core::ControllerRamp::Shape::SCurve, "S-curve"},
        {core::ControllerRamp::Shape::EqualPower, "Equal power"},
    }};
std::string shapeName(core::ControllerRamp::Shape shape);

// The shapes a ramp on a lane can have: all of them, but equal power for a tempo ramp, being
// for crossfades.
std::span<const std::pair<core::ControllerRamp::Shape, std::string_view>>
rampShapes(const core::Lane& lane);

// A ramp in the inspector: its span, its values, its shape, the curve's amount and how dense
// its points are, as the piano roll's lane edits them and the event list shows them; a tempo
// ramp's From and To in BPM, as the tempo lane has them.
Inspection rampInspection(const core::ControllerRamp& ramp, const core::MeterMap& meter);

// Why shortening a section by some bars (a negative count) would be refused for a ramp it
// would cut, if one would.
std::optional<std::string> shorteningCuts(const core::Song& song, std::size_t section,
                                          std::int64_t bars);
// The bars a span of time covers, as words in a meter: "bar 3", "bars 3–5".
std::string barsText(const core::MeterMap& meter, core::Tick from, core::Tick to);
std::pair<core::Tick, core::Tick> beatSpan(const core::MeterMap& meter, core::Tick at);

// What the ranges to boundaries in time take, the same in each view, for the hint menu: "to
// the next bar line", "from the section's start", "to the end of the song".
std::optional<std::string> describeTimeRange(std::string_view motion);

// How many events, as words: "1 event", "3 events".
std::string eventCount(std::size_t events);
// What an edit takes or puts, for its message and undo title: its events, and its ramps and
// chord objects where there are any, "3 events and a chord object", or the events alone if
// there's nothing else, however few.
std::string putWhat(std::size_t events, std::size_t ramps, std::size_t chords);
// How many ramps an edit left alone: `a ramp left alone`, `2 ramps left alone`.
std::string rampsLeftAlone(std::size_t ramps);

} // namespace modal::ui
