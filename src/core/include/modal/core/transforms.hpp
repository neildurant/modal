// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_object.hpp>
#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::core
{

// The operators' changes to a track's events (decided for milestone 6). Each takes the track's
// events and the indices of those a range takes, in order, and gives the events after the
// change, or why it can't be made: the whole change is refused rather than made in part.
//
// Notes of a pitch never come to overlap: two at the same start are refused; and a note run
// into the next of its pitch is refused when pitches move, but when times move (shift,
// quantise, humanise) ends where the next starts, as notes played legato and quantised need.

struct Refusal
{
    enum class Reason : std::uint8_t
    {
        AboveHighest,          // a note would go above G9 (127)
        BelowLowest,           // or below C-1 (0)
        BeforeStart,           // an event would go before the song's start
        PastEnd,               // or at or after its end
        Overlap,               // a note would overlap another of its pitch
        Order,                 // a pedal would move past the next of its pedal
        UnknownControlValue,   // no held value is known at the start of the range
        PartialControlContour, // lane messages inside the range were omitted
        ControlStateChange,    // a reset, program change or SysEx interrupts the contour
    };

    Reason reason;
    Event event;                // proposed event, or stream/time for a controller refusal
    std::optional<Event> other; // what it would overlap or move past, as that would be
};

using Transformed = std::variant<EventList, Refusal>;

// Notes up or down by semitones; other events stay as they are.
Transformed transpose(const EventList& events, std::span<const std::size_t> which, int semitones);

// Events later or earlier by some ticks, only the notes if notesOnly is set; none at or after
// the end.
// Pitches changed in a key (decided November 2026): moved by degrees of its scale, or mirrored
// about a pivot's degree; a note outside the scale keeps its distance above the scale's note
// below it, so a chromatic passing note stays one. Refused as transpose() is.
Transformed transposeInKey(const EventList& events, std::span<const std::size_t> which,
                           const Key& key, int degrees);
Transformed invertInKey(const EventList& events, std::span<const std::size_t> which, const Key& key,
                        int pivot);

// Pitches moved from one key into another with as many notes, by degree (decided 17 December
// 2026), as pitchInMode() moves them: changing the mode, C major to C dorian. Refused as
// transpose() is.
Transformed changeMode(const EventList& events, std::span<const std::size_t> which, const Key& from,
                       const Key& to);

// Pitches mirrored about a pivot, chromatically: a note 3 above it goes 3 below.
Transformed invert(const EventList& events, std::span<const std::size_t> which, int pivot);

// The notes' order in time reversed, each starting as far before the last note's end as it
// ended after the first note's start, so the rhythm is mirrored too; or mirrored in a given
// stretch of time, as chord objects taken with them are, so together they keep their places.
Transformed retrograde(const EventList& events, std::span<const std::size_t> which,
                       std::optional<std::pair<Tick, Tick>> around = std::nullopt);

Transformed shift(const EventList& events, std::span<const std::size_t> which, Tick by, Tick end,
                  bool notesOnly);

// Time stretched by a ratio (numerator over denominator: 2/1 half time, 1/2 double time) about
// a tick, the first event of the whole range taken, on every track of it (decided November
// 2026): each event's distance from it and each note's length scaled. With notesOnly, only the
// notes and the pedals with them, a pedal before the tick staying put (agreed 28 December 2026).
// A pedal taken while down takes its lift too, though that's after those taken. Not rippling:
// what it runs into, it overlaps, a note onto another of its pitch refused, as are a pedal past
// one of its pedal left where it is and an event past the end. The ratio is at most kMaxStretch
// either way, and in its lowest terms neither is more than kMaxStretchTerm, so the scaling can't
// overflow.
inline constexpr std::int64_t kMaxStretch = 64;
inline constexpr std::int64_t kMaxStretchTerm = 10000;
Transformed stretch(const EventList& events, std::span<const std::size_t> which,
                    std::int64_t numerator, std::int64_t denominator, Tick about, Tick end,
                    bool notesOnly);

// Chord objects stretched with them, given all a track's in order of start, and those taken by
// index, in order. Those that touch still do. One may come to overlap another, or cross its
// section's end, which the song refuses.
std::vector<ChordObject> stretchChordObjects(std::span<const ChordObject> objects,
                                             std::span<const std::size_t> which,
                                             std::int64_t numerator, std::int64_t denominator,
                                             Tick about);

// Notes' lengths (decided November 2026): legato, each note or chord held until the next one
// starts, but for the last, which keeps its length, as there's nothing to say how long; a
// fixed length; or scaled by a percentage, never shorter than a tick.
enum class LengthChange : std::uint8_t
{
    Legato,
    Fixed,
    Percent,
};

Transformed changeLengths(const EventList& events, std::span<const std::size_t> which,
                          LengthChange how, Tick amount,
                          const std::function<bool(Tick first, Tick tick)>& together);

// Chord objects' lengths, given and taken as for stretchChordObjects(): legato, each held until
// the next one taken starts, apart from any notes. None runs into the next, taken or not, or past
// `limit`, its section's end from where it starts.
std::vector<ChordObject> changeChordObjectLengths(std::span<const ChordObject> objects,
                                                  std::span<const std::size_t> which,
                                                  LengthChange how, Tick amount,
                                                  const std::function<Tick(Tick)>& limit);

// The switch controllers, on or off rather than a curve: sustain, sostenuto, soft, legato and
// portamento (CC 64 to 68).
bool isSwitchController(int controller);

// The controllers thinning may thin, those whose values are a curve (decided November 2026,
// after a code review): modulation, breath, foot, portamento time, volume, balance, pan,
// expression, the effect controls and general purpose controllers, the sound controllers
// (70 to 79), the effects depths (91 to 95), and the undefined ones (3, 9, 14, 15, 20 to 31, 85
// to 87, 89, 90, 102 to 119), as knobs and faders are often set to send. Not the switches, nor
// bank select, data entry and increment, the RPNs and NRPNs, portamento control, the high
// resolution velocity prefix (88, which belongs to the note after it) or channel mode messages,
// each of which is an action or part of one, nor the least significant halves (32 to 63).
bool isThinnable(int controller);

// The continuous streams taken by thinning and controller shaping. Aftertouch includes
// channel pressure and each pitch's polyphonic pressure as independent streams.
struct ControlStreams
{
    enum class Kind : std::uint8_t
    {
        All,
        Controller,
        Bend,
        Aftertouch,
    };

    Kind kind = Kind::All;
    int controller = 0;

    friend bool operator==(const ControlStreams&, const ControlStreams&) = default;
};

// Thinning dense continuous data (decided November 2026): of each controller's events (not
// the switches'), pitch bend's, channel aftertouch's or each note's poly aftertouch, a gesture
// being those with no gap longer than gestureGap. Keep the first and last of each and every
// zero (including bend centre and repeated resets), even closer than spacing. Other events
// need at least spacing after the last kept and a change from it of step or more.
Transformed thin(const EventList& events, std::span<const std::size_t> which, ControlStreams what,
                 Tick spacing, int step, Tick gestureGap);

// Continuous values shaped about their stream's centre: pan and balance about 64,
// pitch bend about 0, the rest from 0. Scale and limit preserve resets (0), invert changes
// them. Values round to the nearest integer and clip to the stream's legal range.
int controlCentre(ControlStreams what);
struct ControlScale
{
    enum class Kind : std::uint8_t
    {
        Percent,
        Offset,
        Fit
    };
    Kind kind = Kind::Percent;
    int first = 100;
    int second = 127;
};

// Signed values are allowed for bend; ranges are ordered, within the stream's limits.
std::optional<ControlScale> parseControlRange(std::string_view text, ControlStreams what);
std::optional<ControlScale> parseControlScale(std::string_view text, ControlStreams what);
Transformed scaleControls(const EventList& events, std::span<const std::size_t> which,
                          ControlStreams what, ControlScale scale);
Transformed limitControls(const EventList& events, std::span<const std::size_t> which,
                          ControlStreams what, int low, int high);
Transformed invertControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what);

// Each selected value drawn towards its stream's original average within a centred window.
// Keep each gesture's first/last and every zero; no points are added or moved. A gesture
// ends at a gap longer than gestureGap, as thinning's does. Strength is 0 to 100 percent.
Transformed smoothControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what, const std::function<Tick(Tick)>& window,
                           int strength, Tick gestureGap);

// Drop selected values only when they repeat a value known to be held, including before
// the selection. Reset All Controllers, program changes and SysEx make that value unknown.
Transformed dedupeControls(const EventList& events, std::span<const std::size_t> which,
                           ControlStreams what);

// Reverse the held contour of a continuous lane over [from, to), using earlier context for
// its starting value. The target must include every lane message there. A boundary message
// starts the reversed contour; the new final value holds until an untouched later event.
// Unknown context, partial selections and state-changing messages inside the range refuse.
Transformed retrogradeControls(const EventList& events, std::span<const std::size_t> which,
                               Lane lane, Tick from, Tick to);

// The events taken for which drop says so, removed.
Transformed removed(const EventList& events, std::span<const std::size_t> which,
                    const std::function<bool(const Event&)>& drop);

// A controller's events made another's, or a pitch's notes another pitch's.
Transformed remapController(const EventList& events, std::span<const std::size_t> which, int from,
                            int to);
Transformed remapProgram(const EventList& events, std::span<const std::size_t> which, int from,
                         int to);
Transformed remapPitch(const EventList& events, std::span<const std::size_t> which, int from,
                       int to);

// The pedals that follow quantised notes: sustain, sostenuto and soft (CC 64, 66 and 67).
bool isPedal(const Event& event);

// Whether any of the events taken is a pedal.
bool hasPedals(const EventList& events, std::span<const std::size_t> which);

// Notes' starts moved to the grid line nearest, their lengths kept; and with pedals set, each
// pedal taken moved as far as the latest note at or before it moved, so it stays as far from
// the note (decided October 2026), those before any note staying put. A pedal moved past the
// next of its pedal is refused.
//
// How, for the transform menu's quantise (decided November 2026): how far towards the line
// (100% onto it, 50% halfway), and what's moved: starts, as q does; ends, keeping starts;
// both; or lengths, rounded to whole steps, keeping starts. A note whose end would come at or
// before its start, as a short one's would, is a step long instead: from its start with both, to
// the next line after its start with ends (decided November 2026, after use); without the step,
// it's left as it was.
struct QuantizeHow
{
    using Move = QuantizeMove;

    int strength = 100;
    Move move = Move::Starts;
    std::function<Tick(Tick)> step = {}; // the grid step at a tick, for lengths and short notes
    std::function<Tick(Tick)> nearestEnd = {}; // the line for an end, if not as for a start
    // Where else something starts, and how far it moved, in any order: chord objects, for
    // pedalling to follow as it does notes.
    std::vector<std::pair<Tick, Tick>> alsoMoved = {};
};

Transformed quantize(const EventList& events, std::span<const std::size_t> which,
                     const std::function<Tick(Tick)>& nearest, bool pedals,
                     const QuantizeHow& how = {});

// Chord objects quantised (agreed 28 December 2026), given all a track's in order of start, and
// those taken by index. Each moves as a note would, and its notes with it, but objects can't
// overlap: one that ended where the next started still does, wherever that goes, and one that
// would run into the next, or past `limit`, its section's end from where it starts, ends there,
// whether taken or not. Where two would start on one line, or change places, the one that would
// move further stays where it is, the later if they'd move as far.
struct QuantizedChords
{
    std::vector<ChordObject> objects;         // all of them, in the order given
    std::vector<std::pair<Tick, Tick>> moved; // for QuantizeHow::alsoMoved: those taken and heard
    std::size_t leftInPlace = 0;
    Tick firstLeft = 0; // the first of them
};
QuantizedChords quantizeChordObjects(std::span<const ChordObject> objects,
                                     std::span<const std::size_t> which,
                                     const std::function<Tick(Tick)>& nearest,
                                     const QuantizeHow& how,
                                     const std::function<Tick(Tick)>& limit);

// Every event of a track as quantize() would leave them, to play: each with the tick it's stored
// at, in tick order, notes after other events at a tick. Where two notes of a pitch would start
// on one line, the one that would move further stays where it's stored instead, as playback can't
// refuse the whole track as the transform does (decided November 2026, after use: on a coarse
// grid most tracks would otherwise play unquantised); a pedal that would pass the next of its
// pedal still refuses it.
struct QuantizedEvent
{
    Event event;
    Tick stored;
};
struct QuantizedTrack
{
    std::vector<QuantizedEvent> events;
    std::size_t leftInPlace = 0;          // notes left where they're stored
    Tick firstLeft = 0;                   // the first of them
    std::vector<ChordObject> chords = {}; // the track's chord objects, from playbackQuantized()
};
std::variant<QuantizedTrack, Refusal> quantizeAll(const EventList& events,
                                                  const std::function<Tick(Tick)>& nearest,
                                                  bool pedals, const QuantizeHow& how);

// The grid line nearest a tick, the lines a step apart from each bar line, which is one too.
// Halfway between two, the later. With swing, the line between each pair of steps from the
// bar line is moved to that percentage of the pair (50% straight, 66% a triplet feel, under
// 50% early).
Tick nearestGridLine(const MeterMap& meter, Tick tick, Tick step, int swing = 50);

// A change to velocities, as typed after ^: a value (80), a change (+10, -10) or a percentage
// (80%). Velocities stay between 1 and 127.
struct VelocityChange
{
    enum class Kind : std::uint8_t
    {
        Set,
        Add,
        Percent,
    };

    Kind kind;
    int amount;

    friend bool operator==(const VelocityChange&, const VelocityChange&) = default;
};

// None if the text isn't one: a value outside 1 to 127, a change beyond 126 either way, or a
// percentage outside 0 to 1000.
std::optional<VelocityChange> parseVelocityChange(std::string_view text);

// How velocity changes keep within the floor and 127 (decided October 2026): with a soft
// knee, a relative change (+10, 120%) is made in full in the middle of the range but eases off
// within kVelocityKnee of the limit it goes towards, never quite reaching it, and is made in
// full away from it; otherwise, plain clipping. Nothing goes below the floor, as 0 is note-off.
struct VelocityLimits
{
    bool soft = true;
    int floor = 1;

    friend bool operator==(const VelocityLimits&, const VelocityLimits&) = default;
};

inline constexpr int kVelocityKnee = 16;

std::uint8_t changedVelocity(std::uint8_t velocity, VelocityChange change,
                             VelocityLimits limits = {});

// A velocity moved towards a target as a relative change is, softly or clipped.
std::uint8_t eased(std::uint8_t velocity, double target, VelocityLimits limits);

Transformed changeVelocity(const EventList& events, std::span<const std::size_t> which,
                           VelocityChange change, VelocityLimits limits = {});

// Lifting moves each note's velocity a percentage of the way towards 127, and lowering towards
// the floor, keeping their order and proportions; neither reaches the limit short of 100%.
Transformed liftVelocity(const EventList& events, std::span<const std::size_t> which, int percent,
                         VelocityLimits limits = {});
Transformed lowerVelocity(const EventList& events, std::span<const std::size_t> which, int percent,
                          VelocityLimits limits = {});

// Velocities kept between low and high, those outside moved to the nearer.
Transformed limitVelocity(const EventList& events, std::span<const std::size_t> which, int low,
                          int high, VelocityLimits limits = {});

// A crescendo or diminuendo, by each note's time from the first note's to the last's: values
// set from one to the other (60-100), or the notes' own scaled by a changing percentage
// (80%-120%), as relative changes are.
struct VelocityRamp
{
    bool percent = false;
    int from = 0;
    int to = 0;

    friend bool operator==(const VelocityRamp&, const VelocityRamp&) = default;
};

Transformed rampVelocity(const EventList& events, std::span<const std::size_t> which,
                         VelocityRamp ramp, VelocityLimits limits = {});

// Compressing, expanding and shaping velocities over time (decided October and November 2026),
// relative to each note's local average, that of the notes taken starting within half the
// window either side of it: compressing pulls each note a percentage of the way towards the
// centre (the local average, the notes' average or a fixed value), expanding pushes it that
// much again away from it, and shaping scales the local averages' own contour about the
// notes' average (130% bigger swells, 70% flatter) keeping each note's place on it. A
// threshold leaves alone the notes not above (or below) it.
struct VelocityDynamics
{
    enum class Kind : std::uint8_t
    {
        Compress,
        Expand,
        Shape,
    };
    enum class Centre : std::uint8_t
    {
        Local,
        Average,
        Fixed,
    };

    Kind kind = Kind::Compress;
    int percent = 50;
    std::function<Tick(Tick)> window = {}; // the window's length at a note's start
    Centre centre = Centre::Local;
    int fixed = 64;
    std::optional<int> above = std::nullopt;
    std::optional<int> below = std::nullopt;
};

Transformed velocityDynamics(const EventList& events, std::span<const std::size_t> which,
                             const VelocityDynamics& dynamics, VelocityLimits limits = {});

// The chords among the notes taken, by index, each with its notes from lowest to highest:
// notes starting together, within the window from the chord's first, as together() says; and
// where a chord starts, its earliest note's start, not its lowest's.
std::vector<std::vector<std::size_t>>
chordsOf(const EventList& events, std::span<const std::size_t> which,
         const std::function<bool(Tick first, Tick tick)>& together);
Tick chordStart(const EventList& events, std::span<const std::size_t> chord);

// Within each chord of two notes or more (decided October 2026): accenting the top note up by
// an amount and the others down by it; balancing by pitch, a straight slope of velocities from
// the lowest note to the highest (70-95, or 95-70 to bring out the bass); and compressing or
// expanding the chord's velocities about its average by a percentage, as over time.
enum class ChordVelocity : std::uint8_t
{
    Accent,
    Balance,
    Compress,
    Expand,
};

Transformed chordVelocity(const EventList& events, std::span<const std::size_t> which,
                          const std::function<bool(Tick first, Tick tick)>& together,
                          ChordVelocity how, VelocityRamp amount, VelocityLimits limits = {});

// Chord voicings (decided 10 December 2026), changing only pitches:
// - inverting up, the lowest note up by octaves until it's above the highest, `amount` times,
//   and down, the highest down until it's below the lowest;
// - dropping, the note `amount` from the top (2 or 3) down an octave;
// - closing, the lowest note kept and the others packed into the octave above it, doubled notes
//   kept an octave apart;
// - spreading, every other note from the second lowest up an octave, keeping the bass.
enum class Voicing : std::uint8_t
{
    InvertUp,
    InvertDown,
    Drop,
    Close,
    Spread,
};

// A chord's pitches, lowest first, voiced again: each note's new pitch, in the same order, so a
// note moved keeps its own start, length and velocity; none where a note would leave
// 0-127 or two would meet, or the chord has too few notes for it (fewer than two, or than the
// note dropped).
std::optional<std::vector<int>> voiced(std::span<const int> pitches, Voicing how, int amount);

// One voicing of several applied in turn, as the settings panel's inversion and then shape
// (decided 11 December 2026), each taking the chord as the step before left it, lowest first.
struct VoicingStep
{
    Voicing how = Voicing::InvertUp;
    int amount = 1;
};

// As above, the steps applied in turn; the pitches unchanged for none. None where any step
// can't be made.
std::optional<std::vector<int>> voiced(std::span<const int> pitches,
                                       std::span<const VoicingStep> steps);

// The events after voicing each chord of the notes taken, chords as chordsOf() gives them. A
// chord that can't be voiced so is left as it is and counted, rather than refusing the whole
// change; a note meeting another of its pitch outside its chord refuses it, as transposing does.
// A chord with too few notes for a drop is passed over, neither voiced nor counted.
struct Revoiced
{
    Transformed events;
    std::size_t changed = 0; // the chords whose notes moved
    std::size_t left = 0;    // those left as they were, as a note would leave 0-127 or meet another
    std::size_t outside = 0; // those led that no voicing kept within the range asked for
};

Revoiced voiceChords(const EventList& events, std::span<const std::size_t> which,
                     const std::function<bool(Tick first, Tick tick)>& together, Voicing how,
                     int amount);
Revoiced voiceChords(const EventList& events, std::span<const std::size_t> which,
                     const std::function<bool(Tick first, Tick tick)>& together,
                     std::span<const VoicingStep> steps);

// How far one chord's notes move to another's, each lowest first (decided 14 December 2026):
// with as many notes in each, the semitones between the lowest and the lowest, the next and the
// next, and so on; else, from each note to the other chord's nearest, both ways.
int voicingDistance(std::span<const int> from, std::span<const int> to);

// A first form of voice-leading (decided 14 December 2026): of the chord's voicings, each of its
// inversions up or down, shaped by the steps and moved by octaves, the one moving least from the
// chord before (lowest first), as voicingDistance() measures it; where two move as little, the
// one nearer the chord as played, then the lower. Each note's new pitch, in the chord's order;
// none where no voicing fits 0-127 or the chord has too few notes for its shape. Given a range,
// those within it come first, however far they move, and where none is, those reaching outside it
// least (decided 30 December 2026).
std::optional<std::vector<int>> nearestVoicing(std::span<const int> pitches,
                                               std::span<const int> before,
                                               std::span<const VoicingStep> shape,
                                               PitchRange within = {});

// As above, of the voicings a chord has by its own rules: each inversion's pitches, from most
// down to most up, none where it hasn't one.
std::optional<std::vector<int>>
nearestVoicing(std::span<const int> pitches, std::span<const int> before, int most,
               const std::function<std::optional<std::vector<int>>(int inversions)>& inverted,
               PitchRange within = {});

// Each chord voiced nearest the one before it: the first from the last chord before the notes
// taken, among the part's unmuted notes and outside them, or else from itself as played; each
// after from the chord before as it now plays, voiced or left. Notes on their own are passed
// over and lead nothing.
Revoiced voiceChordsNearest(const EventList& events, std::span<const std::size_t> which,
                            const std::function<bool(Tick first, Tick tick)>& together,
                            std::span<const VoicingStep> shape, PitchRange within = {});

// Two numbers with a dash between, each 1 to 127 (20-110), or percentages up to 1000
// (80%-120%) where percentages are allowed; none if the text isn't one.
std::optional<VelocityRamp> parseVelocityRange(std::string_view text, bool percentages);

// A percentage from 0 to 100, with or without its %: 25%, 25.
std::optional<int> parsePercent(std::string_view text);

// Small random changes to notes: each start moved by up to maxShift(its tick) either way, not
// before 0 nor at or after the end, and each velocity by up to maxVelocity either way, between
// 1 and 127. random(low, high) gives a whole number from low to high, both included.
Transformed humanize(const EventList& events, std::span<const std::size_t> which,
                     const std::function<Tick(Tick)>& maxShift, int maxVelocity, Tick end,
                     const std::function<std::int64_t(std::int64_t, std::int64_t)>& random);

// Cuts the notes that sound across a time, those `which` takes, in two there (cutting at a
// range's edges, decided October 2026): a part ending there, its release velocity the usual
// 64, and a part starting there with the note's own velocity and release.
EventList cutAt(const EventList& events, Tick tick, const std::function<bool(const Note&)>& which);

} // namespace modal::core
