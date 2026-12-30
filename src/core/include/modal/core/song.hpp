// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/armed_range.hpp>
#include <modal/core/chord_object.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/metronome.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/tempo_map.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <algorithm>
#include <compare>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace modal::core
{

// What recording does to what's already in the recorded range of the armed tracks.
enum class RecordMode : std::uint8_t
{
    Replace, // what was in the recorded range goes
    Overdub, // the take is merged with it
};

// How a view's tempo strip shows (decided 9 December 2026).
enum class TempoStrip : std::uint8_t
{
    Hidden,
    Small, // a row
    Large, // three rows, with values
};

// A bookmark: a named position with no structural meaning.
struct Label
{
    Tick tick;
    std::string name;

    friend bool operator==(const Label&, const Label&) = default;
};

// Where the key changes (decided 10 December 2026): to a key, or to none.
struct KeyChange
{
    Tick tick;
    std::optional<Key> key;

    friend bool operator==(const KeyChange&, const KeyChange&) = default;
};

// A mark (ma, decided October 2026): a place named by a letter, a to z, saved with the song
// and kept in the section it's in, so it goes where the section goes: a track (none for the
// conductor), a time and, for one set in the piano roll, a pitch (kNoPitch otherwise, rather
// than an optional, which GCC's release build takes for uninitialised).
struct Mark
{
    static constexpr int kNoPitch = -1;

    char letter = 'a';
    Tick tick = 0;
    std::optional<TrackId> track;
    int pitch = kNoPitch;

    friend bool operator==(const Mark&, const Mark&) = default;
};

// A performance in a track's part, positioned from the section's start. Every event in a part
// belongs to a take (decided 27 November 2026): one recorded, or one made when material is
// entered, imported or read into a part without one, covering the section.
struct Take
{
    // Numbered across the song, above zero, and never used again for another take (decided 27
    // November 2026). The pieces of one pass in different sections share it. Zero, only while
    // a song is being put together, asks the song for a new number.
    std::uint32_t id = 1;
    Tick from = 0;
    Tick to = 0;
    std::int64_t recorded = 0; // when, in seconds since 1970 (UTC); 0 if not known
    EventList events;
    // Which of the take colours it shows in, below kTakeColours, chosen when it's made and kept,
    // so it doesn't change as other takes come and go.
    std::uint8_t colour = 0;

    friend bool operator==(const Take&, const Take&) = default;
};

inline constexpr std::uint8_t kTakeColours = 4;

// The colour for a new take beside these: the first none of them has, or else the least used.
std::uint8_t newTakeColour(std::span<const Take> takes);

struct TakeRange
{
    Tick from;
    Tick to;
    std::uint32_t take; // zero chooses none, so the range is silent

    friend bool operator==(const TakeRange&, const TakeRange&) = default;
};

// What a join between takes resolves on its own (decided 1 December 2026): the notes of one
// pitch overlapping across it, a controller (a pedal among them), the program, pitch bend or
// channel aftertouch.
struct JoinStream
{
    enum class Kind : std::uint8_t
    {
        Note,
        Controller,
        Program,
        PitchBend,
        Pressure,
    };
    Kind kind = Kind::Note;
    std::uint8_t number = 0; // the pitch or controller; zero for the others

    friend auto operator<=>(const JoinStream&, const JoinStream&) = default;
};

// How a join resolves a stream. Notes: Retrigger ends the outgoing note at the incoming one's
// attack, Tie keeps the outgoing attack to the later end, and KeepOutgoing plays the outgoing
// note to its end without the incoming one. Pedals: Held holds the pedal across the join as
// either take does, OutgoingRelease keeps the outgoing release whatever the incoming take does,
// and IncomingOnly plays the incoming take's own state from the join. Other streams: Carry
// keeps what was playing, AtEntry takes the incoming take's own value at the join and Next its
// first value after it.
enum class JoinRule : std::uint8_t
{
    Retrigger,
    Tie,
    KeepOutgoing,
    Held,
    OutgoingRelease,
    IncomingOnly,
    Carry,
    AtEntry,
    Next,
};

// The rule a stream follows at a join unless one is chosen.
JoinRule defaultJoinRule(JoinStream stream);

// The rules that can be chosen for a stream, the default first.
std::span<const JoinRule> joinRules(JoinStream stream);

// A rule chosen at a join, overriding the default, kept by the join's time and its two takes
// (zero for None).
struct JoinChoice
{
    Tick at = 0;
    std::uint32_t outgoing = 0;
    std::uint32_t incoming = 0;
    JoinStream stream;
    JoinRule rule = JoinRule::Retrigger;

    friend bool operator==(const JoinChoice&, const JoinChoice&) = default;
};

// One track's part of a section, positioned from the section's start.
struct TrackContent
{
    // The track's own meter here, or none to follow the conductor's. The section's end cuts
    // its last bar short if the bar would run past it.
    std::optional<MeterMap> meter;
    // Its controller ramps, in order of start, each ending before the section does. They belong
    // to the part rather than a take (decided 27 November 2026).
    std::vector<ControllerRamp> ramps;
    // Its takes, oldest first, holding all its events, including any its ramps hide, and
    // explicit playback choices in time order.
    std::vector<Take> takes;
    std::vector<TakeRange> comp{};
    // Rules chosen at its joins, in order of time, takes and stream; a join without one follows
    // the defaults. A choice goes when its join does.
    std::vector<JoinChoice> joins{};
    // Its chord objects (agreed 14 December 2026), in order of start, none overlapping, each
    // ending by the section's end. Like ramps, they belong to the part rather than a take.
    std::vector<ChordObject> chords{};

    bool empty() const { return !meter && ramps.empty() && takes.empty() && chords.empty(); }

    // The take of an id, or null.
    const Take* take(std::uint32_t id) const;
    std::uint8_t newTakeColour() const { return core::newTakeColour(takes); }
    bool validTakes(Tick sectionLength) const;

    friend bool operator==(const TrackContent&, const TrackContent&) = default;
};

// A part of these events, as one take over a section `length` long, which the song numbers
// when it's made with it.
TrackContent plainPart(EventList events, Tick length);

// A section of the song, spanning every track. Everything in it is positioned from its start,
// so moving or copying a section changes nothing inside it. Only the song changes sections.
// A tempo change as written (see Section::writtenTempo and Song::writtenTempo), with the tempo
// ramp that makes it, if one does.
struct WrittenTempo
{
    TempoChange change;
    std::optional<std::size_t> ramp;

    friend bool operator==(const WrittenTempo&, const WrittenTempo&) = default;
};

class Section
{
public:
    Section(std::string name, Tick length, MeterMap meter, Tempo tempo);

    const std::string& name() const { return name_; }
    const std::optional<std::string>& colour() const { return colour_; }

    // Which section this is, for the session: kept as it's edited, moved, renamed or resized and
    // through undo, and new for a section made, split off or copied in, so something can follow
    // a section through edits (decided 24 November 2026, for armed ranges). Not saved, and not
    // compared: two sections alike are equal whatever their ids.
    std::uint64_t id() const { return id_; }
    Tick length() const { return length_; }

    // The conductor's tempo changes, in tick order, the first at 0, including those its tempo
    // ramps hide.
    std::span<const TempoChange> tempo() const { return tempo_; }

    // The conductor's tempo ramps, in order of start, each ending before the section does.
    std::span<const TempoRamp> tempoRamps() const { return tempoRamps_; }

    // The tempo changes as they play: those the ramps hide taken out, and theirs put in, the
    // muted left out.
    std::vector<TempoChange> playedTempo() const;
    // As they're written, to show and edit: the muted too, those an unmuted ramp hides taken
    // out, and every ramp's put in, a muted ramp's muted, each with its ramp's index.
    std::vector<WrittenTempo> writtenTempo() const;

    // The conductor's meter. The section is a whole number of its bars.
    const MeterMap& meter() const { return meter_; }

    // Its key changes in tick order, each lasting to the next or the section's end. Without one
    // at 0 it starts in no key, whatever the section before is in, so it keeps its key wherever
    // it's moved (decided 10 December 2026).
    std::span<const KeyChange> keys() const { return keys_; }
    // The key at a tick, or null for none.
    const Key* keyAt(Tick tick) const;

    // Bookmarks in tick order, each with a name of its own within the section.
    std::span<const Label> labels() const { return labels_; }

    // The marks in it, by letter.
    std::span<const Mark> marks() const { return marks_; }

    // A track's content here, or null if it has no events and follows the conductor.
    const TrackContent* content(TrackId id) const;

    // For building a section to make a song from, as reading a file does. A section in a
    // song can't be changed this way, since the song gives out only const sections.
    void setColour(std::optional<std::string> colour) { colour_ = std::move(colour); }
    void addTempo(TempoChange change); // after the others; at 0, replaces the first
    void addTempoRamp(TempoRamp ramp); // after the others, inside the section
    void addKey(KeyChange change);     // after the others; at the last one's tick, replaces it
    void addLabel(Label label);        // after the others
    void addMark(Mark mark);           // of a letter not there yet
    void setContent(TrackId id, TrackContent content);

    friend bool operator==(const Section& a, const Section& b);

private:
    friend class Song;

    static std::uint64_t newId();

    std::uint64_t id_ = newId();
    std::string name_;
    std::optional<std::string> colour_;
    Tick length_;
    std::vector<TempoChange> tempo_;
    std::vector<TempoRamp> tempoRamps_;
    MeterMap meter_;
    std::vector<KeyChange> keys_;
    std::vector<Label> labels_;
    std::vector<Mark> marks_;
    std::map<TrackId, std::shared_ptr<const TrackContent>> content_;
};

// A whole track in a register, independent of later edits to its source. Each part keeps its
// section's name, length and conductor's meter, so a put can tell whether the destination's
// sections are the same, and keep the track's bars where they aren't.
struct TrackCopy
{
    Track settings;
    Ppqn ppqn;
    struct Part
    {
        std::string section;
        Tick length;
        TrackContent content;
        MeterMap conductor; // the section's, which the track followed where it had no meter
        friend bool operator==(const Part&, const Part&) = default;
    };
    std::vector<Part> parts;
    // The names of the tracks in settings.ghosts, in their order, to find them by in another
    // song, where their IDs mean nothing.
    std::vector<std::string> ghosts = {};

    friend bool operator==(const TrackCopy&, const TrackCopy&) = default;
};

// A song: its tracks, and the sections that hold their content, in order, covering the song
// from tick 0 with no gaps. A value that is cheap to copy, since copies share their tracks
// and sections. Each edit changes a copy, and what it touches is copied on write, so the
// engine can keep playing a previous snapshot while the editor works on the next.
//
// The song also keeps its flattened timeline, rebuilt after each edit: the tempo, the
// conductor's meter, and each track's meter and events, at ticks from the song's start.
// Playback, export and the views read these. Edits given in those ticks are shared out to
// the sections, and anything put past the end grows the last section by whole bars.
// A note the rules for joins between takes play otherwise than it's stored (see performComp):
// where it starts, its pitch, and where it ends as played: sooner where it's retriggered, later
// where it's tied, and where it starts where it isn't played, tied into or kept out.
struct JoinedNote
{
    Tick start;
    std::uint8_t pitch;
    Tick end;

    friend bool operator==(const JoinedNote&, const JoinedNote&) = default;
};

class Song
{
public:
    static constexpr std::int64_t kNewSongBars = 8;

    // A song of one section, "Section 1", eight bars of 4/4 at 120 BPM.
    explicit Song(Ppqn ppqn = kPpqn);

    // A song made from its parts, as reading a file does: its tracks in display order, and at
    // least one section, whose content is for those tracks, in order. The parts must fit
    // together: each section's conductor meter a whole number of bars, and its tempo changes,
    // labels and events inside it. Takes numbered 0 are numbered here, as new takes, from
    // `nextTakeId` or above the highest take, whichever is higher, so a number a saved song's
    // count has passed is never used again.
    Song(Ppqn ppqn, std::vector<Track> tracks, std::vector<Section> sections,
         std::uint32_t nextTakeId = 1);

    Ppqn ppqn() const { return tempo_.ppqn(); }

    // Which song this is: new for each song made or read, and kept through copies, edits and
    // undo, so that playback can tell an edited song from a different one.
    std::uint64_t identity() const { return identity_; }

    std::string title;
    MetronomeSettings metronome;
    CountInSettings countIn;
    CountInSettings playbackLeadIn = kDefaultPlaybackLeadIn;
    bool repeatPlaybackLeadIn = false;
    // Loop recording's lead-in before every pass, rather than the first alone (decided
    // 2 December 2026), apart from playback's, as practising and recording want different ones.
    bool repeatRecordingLeadIn = false;
    RecordMode recordMode = RecordMode::Replace;
    // The punch range armed for recording (decided 24 November 2026), saved with the song and
    // armed or cleared as an undo step (decided 25 November 2026).
    std::optional<ArmedRange> punch;
    // Whether punching is on, so the range can be off without being forgotten (decided 25
    // November 2026, as the loop's is): off, R records from the play-from marker.
    bool punchOn = true;
    // The playback loop armed for Space (decided 25 November 2026), saved and undone as the
    // punch range is, and whether looping is on, so it can be off without being forgotten.
    std::optional<ArmedRange> loop;
    bool loopOn = true;
    // The arrangement's and the piano roll's tempo strips as chosen with , a l (decided
    // 9 December 2026), saved with the song; none until chosen, when a strip shows where the
    // tempo's heard to change.
    std::optional<TempoStrip> arrangeTempoStrip;
    std::optional<TempoStrip> rollTempoStrip;

    // Tracks in display order; track 1 is tracks()[0].
    std::span<const std::shared_ptr<const Track>> tracks() const { return tracks_; }

    // The track with the given ID, or null if there isn't one.
    const Track* track(TrackId id) const;

    // Adds an empty track at the end (or before the given position) and returns its ID.
    TrackId addTrack(std::string name = {});
    TrackId addTrack(std::size_t position, std::string name);

    // Copies the track's settings, lets `edit` change the copy, and replaces the track with
    // it. Other songs sharing the old track are unaffected. Returns false if there's no such
    // track.
    // A first drum map makes it a percussion track (decided 20 December 2026). False, changing
    // nothing, for no such track, or an edit making one with chord objects percussion. Ghosts
    // that aren't other tracks of the song are left out.
    bool updateTrack(TrackId id, const std::function<void(Track&)>& edit);

    bool removeTrack(TrackId id);

    // Moves some adjoining tracks, from first on, so the first of them is at the position `to`
    // of the tracks as they'll be. A track's settings, events, meters and marks go with it, being
    // held by its ID. Returns false if they don't all fit there, leaving the song as it was.
    bool moveTracks(std::size_t first, std::size_t count, std::size_t to);

    std::optional<TrackCopy> copyTrack(TrackId id) const;
    // Whether a copy can go in: one at the song's PPQN.
    bool canInsertTrack(const TrackCopy& copy) const;
    // New ID and a unique name; settings survive. Into the same sections (names and lengths),
    // each part goes to its section with its own or following meter. Into different ones
    // (decided 20 November 2026), the parts are laid along time from the song's start and cut
    // at its sections, a section of whole bars being added at the end for anything past it;
    // where the copy's bars differ from the song's, the track keeps them as its own meter, and
    // a ramp that would cross a section becomes its events. Refuses a different PPQN, leaving
    // the song unchanged.
    std::optional<TrackId> insertTrack(std::size_t position, const TrackCopy& copy);

    // The number the next take made in the song gets. Take numbers are counted across the song
    // and never used again, even after undo (decided 27 November 2026). A song made from its
    // parts starts above the highest take in it.
    std::uint32_t nextTakeId() const { return nextTakeId_; }
    // Raises the count, as reading a saved song does; never lowers it.
    void reserveTakeIds(std::uint32_t next) { nextTakeId_ = std::max(nextTakeId_, next); }

    // Sections in order.
    std::span<const std::shared_ptr<const Section>> sections() const { return sections_; }

    // Where a section starts, and (for the section count) where the song ends.
    Tick sectionStart(std::size_t index) const { return starts_[index]; }
    Tick end() const { return starts_.back(); }

    // The section holding a tick; the last section for ticks past the end.
    std::size_t sectionAt(Tick tick) const;

    // What splitting a section cut short: the conductor's bar, and the bars of tracks with
    // meters of their own. Tracks following the conductor are cut with it.
    struct Split
    {
        std::size_t index; // of the new section
        bool conductor;
        std::vector<TrackId> tracks;
    };

    // Starts a new section at the tick, which must be inside a section and not at its start,
    // taking the rest of that section. A bar the tick falls inside becomes a remainder bar in
    // the earlier section, and the new section starts a new bar in the same meter; so its end
    // too may become a remainder bar, or if it's the last section, grow to the next bar line.
    // The name is numbered if another section has it. Returns nothing if the tick isn't
    // inside a section.
    std::optional<Split> splitSection(Tick tick, std::string name);

    // Renames a section, numbering the name if another section has it. Returns false if
    // there's no such section.
    bool renameSection(std::size_t index, std::string name);

    // A name for a new section: "Section" and one more than the highest number of a section
    // already named that way, so new sections count up in the order they're made.
    std::string newSectionName() const;

    // Whole sections, as the section strip works on them (decided October 2026). Each keeps
    // what's in it; the sections after follow on, so later material closes up or moves along.

    // Removes sections from an index; at least one section always stays. Returns whether any
    // went.
    bool removeSections(std::size_t index, std::size_t count);

    // Inserts copies of sections before an index (or after the last, at the number of
    // sections), each numbered if another section has its name. Content for tracks the song
    // no longer has is left out. Returns whether it inserted any.
    bool insertSections(std::size_t index,
                        std::span<const std::shared_ptr<const Section>> sections);

    // Inserts copies of sections taken from another song, whose tracks are given, as
    // insertSections does. Each of its tracks' content goes to this song's track of the same
    // name, each used once; a track with content and no match here is added after the others,
    // with its settings (decided 20 November 2026). Returns the names of the tracks added.
    std::vector<std::string>
    insertSectionsFrom(std::size_t index, std::span<const std::shared_ptr<const Section>> sections,
                       std::span<const std::shared_ptr<const Track>> from);

    // Inserts an empty section of whole bars before an index (or after the last), in the meter
    // and at the tempo where it goes and in no key, numbered if another section has its name.
    // Returns whether it could.
    bool insertEmptySection(std::size_t index, std::string name, std::int64_t bars);

    // Moves a section by places, earlier if negative, as far as the ends go, past its
    // neighbours. Returns where it is now.
    std::size_t moveSection(std::size_t index, std::ptrdiff_t by);

    // Lengthens a section by bars at its end, in the meter there, or shortens it, removing its
    // last bars and everything starting in them, never to less than a bar. Returns whether it
    // changed.
    bool resizeSection(std::size_t index, std::int64_t bars);

    // Joins a section with the one after it, which becomes its later part: its tempo and meter
    // changes, labels and each track's events and meter, positioned from the first section's
    // start. A track with a meter of its own in either keeps it, following the conductor's
    // in the other part. Returns whether there was one after to join.
    bool joinSections(std::size_t index);

    // A ramp a tick would cut, if a section started there: one starting before it and ending
    // at it or after. As a track and the ramp's index in ramps(track), or, for none, the
    // index in tempoRamps().
    struct RampAt
    {
        std::optional<TrackId> track;
        std::size_t index;
    };

    // Bars on every track (decided October 2026), from a bar line of the conductor's, as
    // :bar-delete and :bar-insert make them, each section staying one section. What an edit
    // did, or why it couldn't, leaving the song as it was.
    struct BarsEdit
    {
        bool done = false;
        std::optional<TrackId> misaligned; // a track with a meter of its own whose bars it cuts
        std::optional<RampAt> ramp;        // a ramp it would cut
        std::vector<std::shared_ptr<const Section>> removed; // what removeBars took out
    };

    // Removes bars of the conductor's, as far as the song's end, with everything starting in
    // them: tempo and meter changes, labels, and every track's events and meter, what's after
    // closing up. What went comes back as sections, named "From" and those it was taken from. Not
    // done if it would leave no bars, the tick isn't a bar line, or a track's own bars don't line
    // up with them.
    BarsEdit removeBars(Tick from, std::int64_t count);

    // Inserts empty bars before a bar line of the conductor's, in the section there, in a meter
    // given or the one there and at the tempo there, the meter after them going on as before.
    // A track with a meter of its own keeps it through them, so they must be whole bars of it.
    BarsEdit insertBars(Tick at, std::int64_t count,
                        std::optional<TimeSignature> signature = std::nullopt);

    // The ramp a tick would cut, if any.
    std::optional<RampAt> rampAcross(Tick tick) const;

    // Sets the last section to the fewest whole bars, at least one, that hold everything in
    // it, including the ends of notes.
    void fitToContent();

    // The flattened timeline. The tempo as it plays, with the tempo ramps' changes in place of
    // those they hide; every change as written, one repeating the tempo before it too.
    const TempoMap& tempo() const { return tempo_; }
    // The tempo changes beneath, including those the ramps hide, but not the muted.
    const TempoMap& sourceTempo() const { return sourceTempo_; }
    // The tempo changes as written, to show and edit: those muted too, and the ramps' (each
    // with its index in tempoRamps()), but not those an unmuted ramp hides; in tick order.
    std::span<const WrittenTempo> writtenTempo() const { return writtenTempo_; }
    // The tempo ramps, at ticks from the song's start, in order of start.
    std::span<const TempoRamp> tempoRamps() const { return tempoRamps_; }
    const MeterMap& meter() const { return meter_; } // the conductor's
    // The key changes as written, one repeating the key before it too, with a change to none
    // where a section in no key follows one in a key.
    std::span<const KeyChange> keys() const { return keys_; }
    // The key at a tick, or null for none, as there is past the song's end.
    const Key* keyAt(Tick tick) const;
    std::span<const Label> labels() const { return labels_; }
    // The marks, by letter, at ticks from the song's start; and one by its letter, if set.
    std::span<const Mark> marks() const { return marks_; }
    const Mark* mark(char letter) const;

    // A track's meter (its own where it has one, the conductor's elsewhere) and events. Not
    // to be asked of a track the song doesn't have.
    const MeterMap& meter(TrackId id) const;
    // What plays: the track's events with its ramps' in place of those they hide.
    const EventList& events(TrackId id) const;
    // Owns the current playing events across edits and reads of other songs.
    std::shared_ptr<const EventList> eventSnapshot(TrackId id) const;
    // The take each of events() comes from, parallel to it: zero for a ramp's points and where
    // no take does, so the editors show what playback resolved rather than working it out again.
    std::span<const std::uint32_t> eventTakes(TrackId id) const;
    // What the track performs: events() with the rules for joins between takes applied (see
    // performComp in takes.hpp), as playback, chase and export hear it, while the editors edit
    // events(); the same list where the rules change nothing.
    const EventList& performedEvents(TrackId id) const;
    // The notes those rules play otherwise than they're stored, at ticks from the song's start,
    // in time order.
    std::span<const JoinedNote> joinedNotes(TrackId id) const;
    // The track's own events, including those its ramps hide.
    const EventList& sourceEvents(TrackId id) const;
    // Its ramps, at ticks from the song's start, in order of start.
    std::span<const ControllerRamp> ramps(TrackId id) const;

    // Controller ramps (designed 17 November 2026). An edit is refused, changing nothing, for
    // no such track or ramp, settings that don't make sense, a ramp reaching the song's end or
    // the next section, or one touching or overlapping another of its controller on the track.
    enum class RampRefusal : std::uint8_t
    {
        None,
        NoTrack,
        NoRamp,
        Invalid,
        PastEnd,
        CrossesSection,
        Collides,
        Percussion, // a chord object on a percussion track
    };
    struct RampEdit
    {
        RampRefusal refusal = RampRefusal::None;
        std::size_t index = 0; // the ramp's index afterwards, or the one it collides with

        bool done() const { return refusal == RampRefusal::None; }
    };
    RampEdit addRamp(TrackId id, ControllerRamp ramp);
    // Replaces a ramp, by its index in ramps(id), as moving, resizing or reshaping it does.
    RampEdit replaceRamp(TrackId id, std::size_t index, ControllerRamp ramp);
    // Removes a ramp, showing the events it hid again.
    bool removeRamp(TrackId id, std::size_t index);
    // Makes a ramp's events ordinary ones, in place of those it hid, and removes it.
    bool convertRamp(TrackId id, std::size_t index);
    // Edits a track's own events, those its ramps hide included, and its ramps together, both
    // at ticks from the song's start, as moving time or putting a register does, so a ramp and
    // what it hides stay together. Refused, changing nothing, if a ramp it leaves wouldn't be
    // allowed where it is (see addRamp), with the index of the one at fault among those left.
    RampEdit updateTrackContent(
        TrackId id,
        const std::function<void(EventList& source, std::vector<ControllerRamp>& ramps)>& edit);
    // As above, with the track's chord objects too, refused as addChordObject would refuse one.
    // A chord object's refusal is told from a ramp's by `chord`.
    struct ContentEdit
    {
        RampRefusal refusal = RampRefusal::None;
        std::size_t index = 0; // the ramp or chord object at fault, among those left
        bool chord = false;    // whether that's a chord object

        bool done() const { return refusal == RampRefusal::None; }
    };
    ContentEdit updateTrackContent(
        TrackId id, const std::function<void(EventList& source, std::vector<ControllerRamp>& ramps,
                                             std::vector<ChordObject>& chords)>& edit);

    // Chord objects (agreed 14 December 2026), at ticks from the song's start, in order of
    // start. An edit is refused as a ramp's is: for no such track or object, settings that don't
    // make sense, an object reaching past the song's end or into the next section, or one
    // overlapping another on the track (Collides); and on a percussion track (Percussion).
    std::span<const ChordObject> chordObjects(TrackId id) const;
    // The pitches each of them plays, within the track's leading range (see chordObjectVoicings).
    std::vector<std::vector<int>> chordVoicings(TrackId id) const;
    RampEdit addChordObject(TrackId id, ChordObject object);
    // Replaces one, by its index in chordObjects(id), as moving, resizing or re-voicing does.
    RampEdit replaceChordObject(TrackId id, std::size_t index, ChordObject object);
    bool removeChordObject(TrackId id, std::size_t index);
    // Makes the notes chord objects play ordinary ones, as they're now voiced, and removes the
    // objects, all at once, by their indices in chordObjects(id). A muted one's notes are muted;
    // notes meeting the track's own are fitted round them (see insertBaked); and an object left
    // that was led from one baked keeps its voicing, its Leading turned off (see unledAs).
    // Nothing, changing nothing, if there's no such track or object, or none are given.
    struct BakedChords
    {
        std::size_t objects = 0;
        std::size_t notes = 0;  // made, the muted ones among them
        std::size_t muted = 0;  // of those, how many are muted
        std::size_t fitted = 0; // how many met a note of the track's own
        std::size_t unled = 0;  // the objects after them that had Leading turned off
    };
    std::optional<BakedChords> bakeChordObjects(TrackId id, std::span<const std::size_t> which);
    // Turns Leading off for each track's first chord object, which has none before it to be led
    // from (decided 15 December 2026). A document does it after every edit, and reading a song
    // file does, so a setting never claims what isn't so. One after only muted ones keeps it, to
    // be led again when they're unmuted.
    void endLeadingFromNone();
    // What the track sounds: performedEvents() with its chord objects' notes, as playback, chase
    // and export hear it.
    const EventList& soundingEvents(TrackId id) const;
    // Owns them across edits, as eventSnapshot() does.
    std::shared_ptr<const EventList> soundingSnapshot(TrackId id) const;

    // Edits the tempo, the conductor's meter, a track's meter or a track's events in ticks
    // from the song's start, then shares the result out to the sections. A track's events are
    // edited as they play; its ramps' events can't be changed this way, being made from the
    // ramps, so whatever the edit leaves of a ramp's controller in its span is set aside and
    // the events the ramp hid kept. A section keeps its
    // length when the conductor's meter changes, ending in a remainder bar if need be, except
    // the last, which grows to the next bar line instead. Editing a track's meter gives it a
    // meter of its own in every section. Return false if there's no such track.
    void updateTempo(const std::function<void(TempoMap&)>& edit);
    // Edits the tempo changes as written, the ramps' not among them, at ticks from the song's
    // start, muted ones too, and their muting; muted changes are kept through updateTempo too.
    // A change made at a tick another has replaces it. A section's own tempo at its start
    // can't be deleted or muted: one taken away is put back, and one muted plays.
    void updateTempoChanges(const std::function<void(std::vector<TempoChange>&)>& edit);

    // Tempo ramps (decided 8 December 2026), refused as controller ramps are: settings that
    // don't make sense, reaching the song's end or the next section, or touching or overlapping
    // another. An index is in tempoRamps(). Editing the tempo above, as it plays, leaves a
    // ramp's span as it was, the tempo changes the ramp hides kept.
    RampEdit addTempoRamp(TempoRamp ramp);
    RampEdit replaceTempoRamp(std::size_t index, TempoRamp ramp);
    // Removes a ramp, the tempo changes it hid heard again.
    bool removeTempoRamp(std::size_t index);
    // Makes a ramp's tempo changes ordinary ones, in place of those it hid, and removes it.
    bool convertTempoRamp(std::size_t index);
    void updateMeter(const std::function<void(MeterMap&)>& edit);
    bool updateMeter(TrackId id, const std::function<void(MeterMap&)>& edit);
    bool updateEvents(TrackId id, const std::function<void(EventList&)>& edit);

    // Edits a track's part of one section, using section-relative positions. Its meter is kept.
    // Returns false for an unknown section or track, or for invalid events, takes or choices.
    bool updatePart(std::size_t section, TrackId id,
                    const std::function<void(TrackContent&)>& edit);

    void addRecordedTake(TrackId id, Tick from, Tick to, std::int64_t recorded,
                         const EventList& events);

    // Sets the meter over a span of time, never moving an event: the conductor's (and so the
    // tracks following it), or one track's, which then has a meter of its own in each section
    // the span touches, a copy of the conductor's outside the span. In each such section, the
    // meter there before resumes at the span's end, and changes inside the span go. A span
    // starting inside a bar cuts it to a remainder bar first; one ending inside a bar of the
    // meter before ends with a remainder bar of the new, and if that end isn't on a bar line of
    // the meter before, a remainder bar after it brings the bars back onto their old lines, so
    // the bars after the span stay where they were. Sections keep their places and lengths.
    // Returns false, changing nothing, for no such track, an empty span or one outside the
    // song, or a signature whose beat isn't a whole number of ticks.
    bool setMeter(std::optional<TrackId> track, Tick from, Tick to, TimeSignature signature);

    // Gives a track the bars of another meter (from that meter's start) over a span, as its own
    // meter, where they differ from the track's bars there; the meter before resumes after the
    // span as setMeter leaves it. For material brought with its bars (decided 20 November
    // 2026). Returns whether the track's bars changed.
    bool keepBars(TrackId id, Tick from, Tick length, const MeterMap& bars);

    // Sets the track following the conductor's meter in every section, or in those a span of
    // time touches. Returns false if there's no such track.
    bool followConductor(TrackId id);
    bool followConductor(TrackId id, Tick from, Tick to);

    // Sets the key, or none, from a tick to the next key change or the section's end, growing the
    // song to hold it. No other section is changed, so each has only a key it was given (decided
    // 10 December 2026, after use).
    void setKey(Tick tick, const std::optional<Key>& key);
    // Sets the key, or none, over a span of time, the keys in it going and the key there before
    // resuming at its end. Returns false for an empty span or one outside the song.
    bool setKey(Tick from, Tick to, const std::optional<Key>& key);
    // The stretches of one key each in a span of time, within the song and each within a section;
    // none where there's no key.
    struct KeyStretch
    {
        Tick from;
        Tick to;
        Key key;
    };
    std::vector<KeyStretch> keyStretches(Tick from, Tick to) const;
    // Moves the keys in a span of time by semitones, a key running into it or on past it changing
    // only within it. Returns false for an empty span or one outside the song, or with no key.
    bool transposeKeys(Tick from, Tick to, int semitones);
    // Removes the key change at a tick, the key before it in its section going on, or none at
    // the section's start. Returns false if its section has none there.
    bool removeKey(Tick tick);

    // Adds a bookmark, or renames the one at that tick. The name is numbered if another
    // bookmark in the same section has it.
    void setLabel(Tick tick, std::string name);
    bool removeLabel(Tick tick);

    // Sets a mark, at a tick from the song's start, moving it if it's set already; and
    // removes one. Marks go with their sections; those in sections taken out go with them, and
    // sections put in bring none, so a letter marks one place. Removing a track removes its
    // marks.
    void setMark(Mark mark);
    bool removeMark(char letter);

    // Whether two songs have the same settings, tracks and sections.
    friend bool operator==(const Song& a, const Song& b);

    // A song without its flattened timeline, which can be rebuilt from the rest: for keeping
    // past versions of a song, as undo does, without the timeline's copy of every event.
    // The tracks and sections are shared with the song's.
    struct Parts
    {
        Ppqn ppqn;
        std::string title;
        MetronomeSettings metronome;
        CountInSettings countIn;
        CountInSettings playbackLeadIn;
        bool repeatPlaybackLeadIn;
        bool repeatRecordingLeadIn;
        RecordMode recordMode;
        std::optional<ArmedRange> punch;
        bool punchOn;
        std::optional<ArmedRange> loop;
        bool loopOn;
        std::optional<TempoStrip> arrangeTempoStrip;
        std::optional<TempoStrip> rollTempoStrip;
        std::vector<std::shared_ptr<const Track>> tracks;
        std::vector<std::shared_ptr<const Section>> sections;
        std::uint64_t nextTrackId;
        std::uint32_t nextTakeId;
        std::uint64_t identity;
    };

    Parts parts() const;

    // The song again from its parts, rebuilding the timeline.
    explicit Song(Parts parts);

private:
    static std::uint64_t newIdentity();

    using Takes = std::vector<std::uint32_t>;
    struct Flattened
    {
        MeterMap meter;
        std::shared_ptr<const EventList> events; // what plays; shared, so copying is cheap
        std::shared_ptr<const EventList> source; // the same list when there are no ramps
        std::vector<ControllerRamp> ramps;
        std::shared_ptr<const Takes> takes;       // each event's take, parallel to events
        std::shared_ptr<const Takes> sourceTakes; // and to source
        // The source and events as performed, with the join rules applied: the same lists
        // where those change nothing.
        std::shared_ptr<const EventList> performedSource;
        std::shared_ptr<const EventList> performed;
        std::shared_ptr<const std::vector<JoinedNote>> joined;
        std::vector<ChordObject> chords;
        // performed with the chord objects' notes: the same list where there are none.
        std::shared_ptr<const EventList> sounding;
    };

    // What plays from the source and its ramps, with each event's take, and what sounds with
    // the chord objects.
    void playRamps(std::size_t trackIndex);
    void playChords(std::size_t trackIndex);

    std::size_t indexOf(TrackId id) const;
    // A track's ghosts in order of ID, less any that aren't other tracks here.
    void tidyGhosts(Track& track) const;
    // The ghosts of a track copied, as tracks here: the same one where it still has its name,
    // or else the first of that name; those with neither are left out.
    std::vector<TrackId> ghostsHere(const TrackCopy& copy) const;

    // A number for a new take, from the song's count.
    std::uint32_t newTakeId() { return nextTakeId_++; }

    // Shares a track's own events out to the sections, and rebuilds what plays.
    void setSource(std::size_t trackIndex, EventList source);
    // Shares a track's ramps out to the sections, and rebuilds what plays.
    void setRamps(std::size_t trackIndex, std::vector<ControllerRamp> ramps);
    // Gathers a track's chord objects from the sections again, as splitting one may cut them.
    void rebuildChords(std::size_t trackIndex);
    // Shares a track's chord objects out to the sections, and rebuilds what sounds.
    void setChords(std::size_t trackIndex, std::vector<ChordObject> chords);
    // Whether ramps, in order of start, are each allowed where they are, and none meets another.
    RampEdit checkRamps(std::span<const ControllerRamp> ramps) const;
    // Whether a chord object is allowed where it is, among others on its track.
    RampEdit checkChord(std::size_t index, std::span<const ChordObject> chords,
                        const ChordObject& object, std::optional<std::size_t> except) const;
    RampEdit checkRamp(std::size_t trackIndex, const ControllerRamp& ramp,
                       std::optional<std::size_t> except) const;
    RampEdit checkTempoRamp(const TempoRamp& ramp, std::optional<std::size_t> except) const;
    // Lets `edit` change a section's tempo changes and tempo ramps, keeping the result if it
    // changed; the conductor is rebuilt after.
    void updateSectionTempo(
        std::size_t index,
        const std::function<void(std::vector<TempoChange>&, std::vector<TempoRamp>&)>& edit);

    // Lets `edit` change a section's key changes; the conductor is rebuilt after.
    void updateSectionKeys(std::size_t index,
                           const std::function<void(std::vector<KeyChange>&)>& edit);

    // Grows the last section to the bar line at or after the tick.
    void growTo(Tick end);

    // Replaces a section, if it changed, keeping the old one's sharing otherwise.
    void replaceSection(std::size_t index, std::shared_ptr<Section> section);

    // Lets `edit` change a track's content in a section (empty if it has none), and keeps the
    // result if it changed, dropping it if it ends with no events and no meter of its own.
    void updateContent(std::size_t index, TrackId id,
                       const std::function<void(TrackContent&)>& edit);

    // Rebuilds the flattened timeline: the conductor's (with the section starts and labels),
    // the tracks' meters, one track's events, or all of it.
    void rebuildConductor();
    void rebuildMeters();
    void rebuildEvents(std::size_t trackIndex);
    void rebuildAll();

    // The name, numbered if a section other than the one given has it.
    std::string uniqueSectionName(std::string name,
                                  std::optional<std::size_t> except = std::nullopt) const;

    std::vector<std::shared_ptr<const Track>> tracks_;
    std::vector<std::shared_ptr<const Section>> sections_;
    std::uint64_t nextTrackId_ = 1;
    std::uint32_t nextTakeId_ = 1;
    std::uint64_t identity_ = newIdentity();

    // Flattened.
    TempoMap tempo_;       // as it plays
    TempoMap sourceTempo_; // beneath the ramps
    std::vector<WrittenTempo> writtenTempo_;
    std::vector<TempoRamp> tempoRamps_;
    MeterMap meter_;
    std::vector<KeyChange> keys_;
    std::vector<Label> labels_;
    std::vector<Mark> marks_;
    std::vector<Tick> starts_;         // each section's start, then the song's end
    std::vector<Flattened> flattened_; // parallel to tracks_
};

// The key a track's notes are spelled by at a tick, or null for sharps: the song's there, but none
// on a percussion track, whose pitches are drums (decided 10 December 2026).
const Key* spellingKey(const Song& song, std::optional<TrackId> track, Tick tick);

} // namespace modal::core
