// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_finding.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/pedalling.hpp>

#include <algorithm>
#include <bitset>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <iterator>
#include <limits>
#include <optional>
#include <utility>
#include <variant>

namespace modal::core
{

namespace
{

using Classes = std::bitset<12>;

// A note as finding sees it.
struct Played
{
    std::size_t index = 0;
    int pitch = 0;
    int velocity = 0;
    Tick start = 0;
    Tick end = 0;            // where its key was let go
    Tick heard = 0;          // or where the pedal was
    Tick at = 0;             // where it counts from: the beat it's played slightly ahead of
    bool struck = false;     // with others making three different notes or more, or a chord
    bool paired = false;     // or two
    bool joined = false;     // or fewer than three, making a chord with one or two notes held
    bool top = false;        // part of the top line
    bool bottom = false;     // or of the bottom one
    bool bass = false;       // kept as a bass line's
    bool heldOver = false;   // started within an existing object and held past it, from its end,
                             // or before where finding starts and held into it
    bool passedOver = false; // within an existing object, only a guide to the lines around it
    std::size_t group = 0;   // those struck together, by a number of their own
};

using Pool = std::vector<std::size_t>; // of notes, by their place among those played

// A stretch one chord may hold through: a beat, or part of one where a chord is struck in it.
struct Stretch
{
    Tick start = 0;
    Tick end = 0;
    Tick beat = 1; // the length of the beat it's in
};

// A chord over neighbouring stretches.
struct Run
{
    Chord chord;
    std::size_t last = 0; // the last stretch it's in
    Tick first = 0;       // where its first stretch starts
    Tick lastStart = 0;   // and its last
    Pool opening;         // the notes it's voiced from
    Pool notes;           // and all that make it
    bool broken = false;  // its notes struck one by one over the pedal
    ChordVoicing voicing; // how it's voiced where it starts
};

std::size_t classOf(int pitch)
{
    return static_cast<std::size_t>(pitch % 12);
}

Classes classesOf(std::span<const Played> played, const Pool& pool)
{
    Classes classes;
    for (const auto n : pool)
    {
        classes.set(classOf(played[n].pitch));
    }
    return classes;
}

Classes classesOf(const Chord& chord)
{
    Classes classes;
    classes.set(classOf(chord.root));
    classes.set(classOf(chord.bass));
    for (const int above : chord.above)
    {
        classes.set(classOf(chord.root + above));
    }
    return classes;
}

bool sameChord(const Chord& a, const Chord& b)
{
    return a.root == b.root && a.bass == b.bass && classesOf(a) == classesOf(b);
}

bool holds(const Pool& pool, std::size_t n)
{
    return std::ranges::find(pool, n) != pool.end();
}

void add(Pool& pool, const Pool& more)
{
    for (const auto n : more)
    {
        if (!holds(pool, n))
        {
            pool.push_back(n);
        }
    }
}

// Whether a chord has one of its notes in two octaves, as C8 does, which only a name of the
// user's own says.
bool doubles(const Chord& chord)
{
    Classes classes;
    classes.set(classOf(chord.root));
    for (const int above : chord.above)
    {
        if (classes.test(classOf(chord.root + above)))
        {
            return true;
        }
        classes.set(classOf(chord.root + above));
    }
    return false;
}

// Three different notes or more make a chord: of the user's own where they're exactly one's,
// though two of them may be the same note in two octaves, C G C; or else of three or more
// different pitch classes.
std::optional<Chord> named(std::span<const Played> played, const Pool& pool, OwnChords own,
                           bool lastResorts = false, bool stab = false)
{
    std::vector<std::uint8_t> pitches;
    for (const auto n : pool)
    {
        pitches.push_back(static_cast<std::uint8_t>(played[n].pitch));
    }
    auto different = pitches;
    std::ranges::sort(different);
    const auto repeats = std::ranges::unique(different);
    different.erase(repeats.begin(), repeats.end());
    if (different.size() < 3)
    {
        return std::nullopt;
    }
    return findChord(pitches, true, own, lastResorts, stab);
}

// Whether notes struck together are a chord rather than a line: three different pitch classes,
// or two named even so, a root and its third with one doubled, B D# B, or a name of the user's
// own, C G C.
bool chordStruck(std::span<const Played> played, const Pool& pool, OwnChords own)
{
    return classesOf(played, pool).count() >= 3 || named(played, pool, own);
}

// The notes to look at, in order, with where each is heard to.
std::vector<Played> notesPlayed(const EventList& events, std::span<const std::size_t> which,
                                const ChordFinding& how)
{
    const auto read = how.pedals
                          ? std::vector<PedalRegion>{}
                          : sustainHeard(events, how.sections.empty() ? 0 : how.sections.back());
    const auto pedals = how.pedals.value_or(read);
    auto pedal = pedals.begin();
    std::vector<Played> played;
    for (const auto i : which)
    {
        const auto& event = events[i];
        const auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr || event.muted)
        {
            continue;
        }
        // One starting within an existing object is that object's, but where its key is held past
        // the object's end it's heard from there on, held, as it may be part of the next chord
        // (agreed 26 December 2026).
        const auto end = event.tick + std::max<Tick>(note->duration, 1);
        auto from = how.snap ? how.snap(event.tick) : event.tick;
        bool within = from < how.from;
        from = std::max(from, how.from);
        for (const auto& object : how.existing)
        {
            if (object.start <= from && from < object.end())
            {
                from = object.end();
                within = true;
            }
        }
        // One ending within it is only a guide to the tune and lines near it, never in a chord.
        const bool passedOver = within && end <= from;
        Played each;
        each.index = i;
        each.pitch = note->pitch;
        each.velocity = note->velocity;
        each.start = event.tick;
        each.end = event.tick + std::max<Tick>(note->duration, 1);
        each.heard = each.end;
        each.at = event.tick;
        while (pedal != pedals.end() && pedal->end <= each.start)
        {
            ++pedal;
        }
        // Held on by the pedal where it's down as its key is let go.
        for (auto region = pedal; region != pedals.end() && region->start < each.end; ++region)
        {
            each.heard = std::max(each.heard, region->end);
        }
        if (passedOver)
        {
            each.passedOver = true;
        }
        else if (within)
        {
            each.heldOver = true;
            each.start = from;
            each.at = from;
        }
        played.push_back(each);
    }
    std::ranges::stable_sort(played, {}, &Played::start);
    return played;
}

// The top and bottom lines: the notes without any above them, or below, for half their length or
// more.
void markLines(std::vector<Played>& played)
{
    Tick longest = 0;
    for (const auto& note : played)
    {
        longest = std::max(longest, note.end - note.start);
    }
    for (auto& note : played)
    {
        const auto outer = [&](auto beyond)
        {
            auto other = std::ranges::lower_bound(played, note.start - longest, {}, &Played::start);
            Tick covered = 0;
            Tick to = note.start;
            for (; other != played.end() && other->start < note.end; ++other)
            {
                if (beyond(other->pitch, note.pitch))
                {
                    const auto until = std::min(other->end, note.end);
                    covered += std::max<Tick>(until - std::max(other->start, to), 0);
                    to = std::max(to, until);
                }
            }
            return 2 * covered < note.end - note.start;
        };
        note.top = outer(std::greater<>{});
        note.bottom = outer(std::less<>{});
    }
}

// The beats the notes cover, parted where a chord is struck well off the beat, with each note
// counted from the beat it's slightly ahead of; the notes put in that order.
std::vector<Stretch> stretchesOf(std::vector<Played>& played, const ChordFinding& how)
{
    const auto& meter = how.meter;
    std::vector<Tick> parts;
    // A note held over from an object isn't struck, with others or alone; those passed over are
    // grouped only with each other.
    std::vector<bool> grouped(played.size(), false);
    for (std::size_t n = 0; n < played.size(); ++n)
    {
        if (played[n].heldOver)
        {
            played[n].group = n;
            grouped[n] = true;
        }
    }
    for (std::size_t first = 0; first < played.size(); ++first)
    {
        if (grouped[first])
        {
            continue;
        }
        // Struck together, or rolled: each soon after the one before, longer notes less soon.
        // Any slower is a line, however its notes overlap (decided on trial, 15 December 2026).
        const auto beatLength =
            meter.signatureAt(played[first].start).beatLength().toTicks(meter.ppqn());
        const auto with = [&](const Played& before, const Played& note)
        {
            const auto gap = note.start - before.start;
            const bool lasting =
                2 * std::min(before.end - before.start, note.end - note.start) >= beatLength;
            return 3 * (note.start - played[first].start) <= beatLength &&
                   (how.together(before.start, note.start) || 10 * gap <= beatLength ||
                    (lasting && 6 * gap <= beatLength));
        };
        Pool group{first};
        for (auto next = first + 1; next < played.size(); ++next)
        {
            if (grouped[next] || played[next].passedOver != played[first].passedOver)
            {
                continue;
            }
            if (!with(played[group.back()], played[next]))
            {
                break;
            }
            group.push_back(next);
        }
        const auto start = played[first].start;
        const auto beatStart = start - meter.toBarBeatTick(start).tick;
        const auto beatEnd = meter.beatAtOrAfter(start + 1);
        const auto length = beatEnd - beatStart;
        const bool early = how.together(start, beatEnd) || 8 * (beatEnd - start) <= length;
        const bool struck = chordStruck(played, group, how.own);
        const bool paired = classesOf(played, group).count() >= 2;
        const bool offBeat = !early && 5 * (start - beatStart) >= length;
        // Two notes struck over one held, or one over two, are a chord where all together have
        // three pitch classes or more, and sound together by their keys for two beats or more,
        // those held a beat old or more, as the notes of a tune or a picked chord seldom do
        // (agreed 27 December 2026, F_DAWN's choir bar 160). Over a whole chord held, they move or
        // join that one, as before, but where it was found already and so isn't seen here.
        const auto joins = [&]
        {
            if (struck || played[first].passedOver ||
                std::ranges::any_of(group, [&](std::size_t n)
                                    { return played[n].end - start < 2 * length; }))
            {
                return false;
            }
            Pool held;
            for (std::size_t n = 0; n < played.size(); ++n)
            {
                // One held over from a chord found already was struck before this, though heard
                // only from that chord's end, on the grid. A key let go within a third of a beat
                // isn't held.
                const auto& note = played[n];
                const bool before = note.heldOver ? 4 * (note.start - start) < length : n < first;
                if (!before || note.passedOver || 3 * (note.end - start) < length)
                {
                    continue;
                }
                if ((!note.heldOver && start - note.start < length) ||
                    note.end - start < 2 * length)
                {
                    return false;
                }
                held.push_back(n);
            }
            const auto under = classesOf(played, held);
            const bool found =
                std::ranges::all_of(held, [&](std::size_t n) { return played[n].heldOver; });
            return under.any() && (found || under.count() < 3) &&
                   (under | classesOf(played, group)).count() >= 3;
        }();
        for (const auto n : group)
        {
            auto& note = played[n];
            grouped[n] = true;
            note.struck = struck;
            note.paired = paired;
            note.joined = joins;
            note.group = first;
            if (early && note.heard > beatEnd)
            {
                note.at = std::max(note.start, beatEnd);
            }
            else if ((struck || joins) && offBeat)
            {
                note.at = start;
            }
        }
        if ((struck || joins) && offBeat && !played[first].passedOver)
        {
            parts.push_back(start);
        }
    }
    // The stretches cover the notes to be found from, not those passed over.
    Tick end = 0;
    std::optional<Tick> first;
    for (const auto& note : played)
    {
        if (!note.passedOver)
        {
            end = std::max(end, note.heard);
            first = std::min(first.value_or(note.start), note.start);
        }
    }
    if (!first)
    {
        return {};
    }
    const auto start = *first;
    std::ranges::stable_sort(played, {}, &Played::at);

    std::vector<Stretch> result;
    auto part = parts.begin();
    for (auto at = start - meter.toBarBeatTick(start).tick; at < end;)
    {
        const auto next = meter.beatAtOrAfter(at + 1);
        auto from = at;
        for (; part != parts.end() && *part < next; ++part)
        {
            if (*part > from)
            {
                result.push_back({from, *part, next - at});
                from = *part;
            }
        }
        result.push_back({from, next, next - at});
        at = next;
    }
    return result;
}

class Finder
{
public:
    Finder(const EventList& events, std::span<const std::size_t> which, const ChordFinding& how)
        : how_(how)
        , played_(notesPlayed(events, which, how))
    {
        if (played_.empty())
        {
            return;
        }
        markLines(played_);
        stretches_ = stretchesOf(played_, how);
        using Line = ChordFinding::Line;
        if (how.bass == Line::Keep || (how.bass == Line::Auto && hasBass()))
        {
            markBass(how.bass == Line::Keep);
        }
        markTune(how.melody);
        for (std::size_t s = 0; s < stretches_.size(); ++s)
        {
            s = look(s);
        }
        dropEarly();
    }

    FoundChords found() const;

private:
    using Named = std::optional<std::pair<Chord, Pool>>;

    // Whether three different pitches of a pool sound at once, held or by the pedal: a run of
    // notes each overlapping the next, as a fast line played legato does, isn't a chord
    // (decided on trial, 25 December 2026).
    bool together(const Pool& pool) const;

    // The notes in a stretch, by how surely they belong to its chord.
    struct Heard
    {
        Pool held;     // from before, by their keys
        Pool pedalled; // from before, by the pedal
        Pool struck;
        Pool passing; // short ones struck off the beat
    };

    // Marks the notes near a tune: one where the top line has a note of its own over a struck
    // chord, sounding with them or within a beat of them (decided 24 December 2026, rather than
    // once for every note given, as a held top note with no tune near is the chord's own); and
    // those a tune plays above while they're held, which are the chord's (25 December 2026).
    void markTune(ChordFinding::Line melody);
    // Whether a low note is the chords' own rather than a bass line's: held while the notes over
    // it change, and close under them.
    bool heldThrough(std::size_t n) const;
    // Whether the bottom line has one under a struck chord.
    bool hasBass() const;
    // Marks the bottom line's notes as a bass line's: those struck by themselves, and those
    // struck with a chord that's whole without them, unless always, only where they're held for
    // a different time from it.
    void markBass(bool always);
    // Whether a note is one to name a chord from first: not in the top line, where that's kept,
    // nor a tune's note dipping below the chord's top.
    bool under(std::size_t n) const
    {
        return !played_[n].bass && !dips_[n] && (!nearTune_[n] || !played_[n].top || underTune_[n]);
    }
    Pool under(const Pool& pool) const;

    Heard hear(const Stretch& in);
    // Names a pool, without the top line first, giving the notes of it in the chord.
    Named name(const Pool& pool) const;
    Named name(const Heard& heard) const;
    // Drops the brief chords made only by a note of the next chord played early.
    void dropEarly();
    // Looks for the chord in a stretch, and returns the last stretch taken in finding it.
    std::size_t look(std::size_t s);
    Named gather(std::size_t s, std::size_t& last, Pool pool);
    // Names the notes struck together without those held or struck around them, or leaving one
    // of them out: a chord and an extra note, where together they make none.
    Named struckAlone(const Pool& struck) const;
    // The chord without a bass note taken into it, where with it the object would play pitches
    // that weren't played, and without it wouldn't.
    Named withoutBass(const Chord& chord, const Pool& notes) const;
    // A chord with notes doubled in other octaves, which an object can't play, with only those
    // of them that lie closest together.
    Named closest(const Pool& notes) const;
    // Either of those, where it's called for.
    Named settled(Named found) const;
    std::vector<int> pitchesOf(const Pool& pool) const;
    bool rising(const Pool& notes) const;
    bool takesBass(std::size_t n) const
    {
        return how_.bass == ChordFinding::Line::TakeIn && played_[n].bottom;
    }

    // Where each chord starts, and where it ends short of a limit.
    std::vector<Tick> starts() const;
    Tick limitOf(std::size_t run, std::span<const Tick> starts) const;
    Tick endOf(const Run& run, Tick start, Tick limit) const;
    Tick snapped(Tick tick) const;
    // When a chord's first notes were struck: the first of them, or the middle one.
    std::optional<Tick> struckAt(const Run& run, bool middle) const;

    const ChordFinding& how_;
    std::vector<Played> played_;
    std::vector<Stretch> stretches_;
    std::vector<Run> runs_;
    std::vector<bool> nearTune_;
    std::vector<bool> underTune_;
    std::vector<bool> dips_; // a tune's note dipping below the top of the chord it's over
    // Whether chords are named as a last resort: a seventh without its third, or one of the
    // user's own names inverted.
    bool lastResorts_ = false;
    // Lets chords be named as a last resort while it lasts.
    class LastResorts
    {
    public:
        explicit LastResorts(Finder& finder)
            : finder_{finder}
        {
            finder_.lastResorts_ = true;
        }
        ~LastResorts() { finder_.lastResorts_ = false; }
        LastResorts(const LastResorts&) = delete;
        LastResorts& operator=(const LastResorts&) = delete;

    private:
        Finder& finder_;
    };
    std::size_t next_ = 0; // the first note not struck yet
    Pool sounding_;        // those struck that may still be heard
    std::size_t unnamed_ = 0;
    std::optional<std::size_t> lastUnnamed_;
};

void Finder::markTune(ChordFinding::Line melody)
{
    nearTune_.assign(played_.size(), melody == ChordFinding::Line::Keep);
    underTune_.assign(played_.size(), false);
    dips_.assign(played_.size(), false);
    if (melody != ChordFinding::Line::Auto)
    {
        return;
    }
    Pool tune;
    Pool chord; // the notes last struck together that may still sound
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        std::erase_if(chord, [&](std::size_t other) { return played_[other].end <= note.start; });
        if (note.struck)
        {
            chord.push_back(n);
        }
        else if (note.top &&
                 std::ranges::count_if(chord, [&](std::size_t other)
                                       { return played_[other].pitch < note.pitch; }) > 1)
        {
            tune.push_back(n);
        }
    }
    // A top note struck with a chord but gone well before it, stepping on to the next top note
    // within a beat, is a tune's too (agreed 25 December 2026).
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        if (!note.struck || !note.top)
        {
            continue;
        }
        Tick shortest = std::numeric_limits<Tick>::max();
        for (std::size_t other = 0; other < played_.size(); ++other)
        {
            if (other != n && played_[other].group == note.group)
            {
                shortest = std::min(shortest, played_[other].end - played_[other].start);
            }
        }
        const auto in = std::ranges::upper_bound(stretches_, note.at, {}, &Stretch::start);
        const auto beat = in == stretches_.begin() ? shortest : std::prev(in)->beat;
        const auto steps = [&](const Played& next)
        {
            return next.top && next.start >= note.end && next.start <= note.end + beat &&
                   next.pitch != note.pitch && std::abs(next.pitch - note.pitch) <= 2;
        };
        if (3 * (note.end - note.start) <= 2 * shortest && std::ranges::any_of(played_, steps))
        {
            tune.push_back(n);
        }
    }
    // A tune dipping below the top of the chord it's over (agreed 26 December 2026): a note not
    // struck in a chord, the highest of those struck with it, over a note of the chord, between
    // two of the tune's notes above it, each within a beat and an octave of it.
    Pool dipping;
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        if (note.struck || note.top || std::ranges::find(tune, n) != tune.end())
        {
            continue;
        }
        const auto in = std::ranges::upper_bound(stretches_, note.at, {}, &Stretch::start);
        const auto beat = in == stretches_.begin() ? note.end - note.start : std::prev(in)->beat;
        const auto near = [&](std::size_t m)
        { return played_[m].pitch > note.pitch && played_[m].pitch - note.pitch <= 12; };
        const bool highest =
            std::ranges::none_of(played_, [&](const Played& other)
                                 { return other.group == note.group && other.pitch > note.pitch; });
        const bool overChord =
            std::ranges::any_of(played_,
                                [&](const Played& other)
                                {
                                    return other.struck && other.pitch < note.pitch &&
                                           other.start <= note.start && other.end > note.start;
                                });
        const bool before = std::ranges::any_of(tune,
                                                [&](std::size_t m)
                                                {
                                                    return near(m) &&
                                                           played_[m].start < note.start &&
                                                           played_[m].end + beat >= note.start;
                                                });
        const bool after = std::ranges::any_of(tune,
                                               [&](std::size_t m)
                                               {
                                                   return near(m) &&
                                                          played_[m].start > note.start &&
                                                          played_[m].start <= note.end + beat;
                                               });
        if (highest && overChord && before && after)
        {
            dipping.push_back(n);
        }
    }
    for (const auto n : dipping)
    {
        dips_[n] = true;
        tune.push_back(n);
    }
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        const auto in = std::ranges::upper_bound(stretches_, note.at, {}, &Stretch::start);
        const auto beat = in == stretches_.begin() ? note.end - note.start : std::prev(in)->beat;
        nearTune_[n] = std::ranges::any_of(
            tune, [&](std::size_t m)
            { return played_[m].start < note.end + beat && played_[m].end + beat > note.start; });
        underTune_[n] = std::ranges::any_of(tune,
                                            [&](std::size_t m)
                                            {
                                                // Struck while it's held, half a beat or more
                                                // before it ends, not one ending as it starts, as a
                                                // tune played legato does.
                                                return played_[m].pitch > note.pitch &&
                                                       played_[m].start > note.start &&
                                                       2 * (note.end - played_[m].start) >= beat &&
                                                       played_[m].end > note.start;
                                            });
    }
}

// A note held on while the chord over it changes is one of each chord's, wherever it lies among
// them (agreed 27 December 2026, F_DAWN's choir bar 164); a bass line's note is let go for the
// next, or stands apart, more than a fifth below. Short stabs over it don't count as changes.
bool Finder::heldThrough(std::size_t n) const
{
    const auto& note = played_[n];
    std::optional<Classes> before;
    std::optional<std::size_t> group;
    int lowest = 128;
    bool changes = note.heldOver;
    Pool pool;
    const auto close = [&]
    {
        const auto classes = classesOf(played_, pool);
        changes = changes || (before && classes.any() && classes != *before);
        if (classes.any())
        {
            before = classes;
        }
        pool.clear();
    };
    for (std::size_t m = 0; m < played_.size(); ++m)
    {
        const auto& other = played_[m];
        const auto beat =
            how_.meter.signatureAt(other.start).beatLength().toTicks(how_.meter.ppqn());
        if (other.paired && other.pitch > note.pitch && other.start > note.start &&
            other.start < note.end && other.end - other.start >= beat)
        {
            if (group != other.group)
            {
                close();
                group = other.group;
            }
            pool.push_back(m);
            lowest = std::min(lowest, other.pitch);
        }
    }
    close();
    return changes && before && lowest - note.pitch <= 7;
}

bool Finder::hasBass() const
{
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        if (note.struck || !note.bottom || heldThrough(n))
        {
            continue;
        }
        // Those a little before it too, as notes are put in order of the beats they count from.
        const auto over =
            std::ranges::count_if(played_,
                                  [&](const Played& other)
                                  {
                                      return other.struck && other.pitch > note.pitch &&
                                             other.start > note.start && other.start < note.end;
                                  });
        if (over > 2)
        {
            return true;
        }
    }
    return false;
}

void Finder::markBass(bool always)
{
    for (std::size_t each = 0; each < played_.size(); ++each)
    {
        auto& note = played_[each];
        if (!note.bottom)
        {
            continue;
        }
        if (!note.struck)
        {
            note.bass = always || !heldThrough(each);
            continue;
        }
        Pool rest;
        std::vector<Tick> ends;
        for (std::size_t n = 0; n < played_.size(); ++n)
        {
            const auto& other = played_[n];
            if (other.struck && other.group == note.group && other.pitch > note.pitch)
            {
                rest.push_back(n);
                ends.push_back(other.end);
            }
        }
        if (!chordStruck(played_, rest, how_.own))
        {
            continue;
        }
        std::ranges::sort(ends);
        const auto beat =
            how_.meter.signatureAt(note.start).beatLength().toTicks(how_.meter.ppqn());
        note.bass = always || 4 * std::abs(note.end - ends[ends.size() / 2]) > beat;
    }
}

bool Finder::together(const Pool& pool) const
{
    for (const auto n : pool)
    {
        const auto at = played_[n].start;
        std::vector<int> sounding;
        for (const auto other : pool)
        {
            if (played_[other].start <= at && played_[other].heard > at &&
                std::ranges::find(sounding, played_[other].pitch) == sounding.end())
            {
                sounding.push_back(played_[other].pitch);
            }
        }
        if (sounding.size() >= 3)
        {
            return true;
        }
    }
    return false;
}

Pool Finder::under(const Pool& pool) const
{
    // A tune is one line: of the notes it could have, the highest is left out, and those struck at
    // other times, but not those struck with the highest, which are the chord's.
    std::optional<std::size_t> highest;
    for (const auto n : pool)
    {
        if (!played_[n].bass && !under(n) &&
            (!highest || played_[n].pitch > played_[*highest].pitch))
        {
            highest = n;
        }
    }
    Pool result;
    std::ranges::copy_if(
        pool, std::back_inserter(result),
        [&](std::size_t n)
        {
            return !played_[n].bass &&
                   (under(n) || (n != *highest && played_[n].group == played_[*highest].group));
        });
    return result;
}

Finder::Heard Finder::hear(const Stretch& in)
{
    // A note struck inside a chord but let go within half a beat, while three notes or more struck
    // with it are each held four times as long, is an ornament on it, as a grace note is, left out
    // as a passing note is (agreed 27 December 2026, F_DAWN's piano bar 155). Not its lowest or
    // highest, as a short bass or top note is the start of a line.
    const auto ornament = [&](std::size_t n, Tick beat)
    {
        const auto& note = played_[n];
        const auto length = note.end - note.start;
        if (!note.struck || 2 * length > beat)
        {
            return false;
        }
        Pool others;
        bool below = false;
        bool above = false;
        for (std::size_t other = 0; other < played_.size(); ++other)
        {
            if (other != n && played_[other].group == note.group)
            {
                if (played_[other].end - played_[other].start < 4 * length)
                {
                    return false;
                }
                others.push_back(other);
                below = below || played_[other].pitch < note.pitch;
                above = above || played_[other].pitch > note.pitch;
            }
        }
        return below && above && classesOf(played_, others).count() >= 3;
    };
    Heard heard;
    // A key let go within a quarter of a beat of a chord struck late in a beat isn't held into it.
    const auto half = std::max((in.end - in.start + 1) / 2, in.beat / 4);
    std::erase_if(sounding_, [&](std::size_t n) { return played_[n].heard <= in.start; });
    for (const auto n : sounding_)
    {
        if (played_[n].end - in.start >= half)
        {
            heard.held.push_back(n);
        }
        else if (played_[n].heard - in.start >= half)
        {
            heard.pedalled.push_back(n);
        }
    }
    for (; next_ < played_.size() && played_[next_].at < in.end; ++next_)
    {
        const auto& note = played_[next_];
        if (note.passedOver)
        {
            continue;
        }
        sounding_.push_back(next_);
        // Held over from an object, it's only ever held, and only where its key is held through
        // the whole stretch, not let go a little late, as a hand often is.
        if (note.heldOver)
        {
            if (note.end >= in.end)
            {
                heard.held.push_back(next_);
            }
            continue;
        }
        const bool passing = !note.struck && 5 * (note.at - in.start) >= in.beat &&
                             2 * (note.end - note.start) <= in.beat;
        (passing || ornament(next_, in.beat) ? heard.passing : heard.struck).push_back(next_);
    }
    return heard;
}

Finder::Named Finder::name(const Pool& pool) const
{
    Pool chords;
    std::ranges::copy_if(pool, std::back_inserter(chords),
                         [&](std::size_t n) { return !played_[n].bass; });
    // A short stab, its notes struck together and let go together within a beat, being the chord
    // before with its top note moved, has no tune's note on top, so a chord with its fourth added
    // may name it inverted: D/A struck again with a G for its A as Dadd11/A (agreed 27 December
    // 2026, Behind The Lines bar 36).
    const auto stab = [&](const Pool& notes)
    {
        if (notes.size() < 3)
        {
            return false;
        }
        const auto& first = played_[notes.front()];
        const auto in = std::ranges::upper_bound(stretches_, first.at, {}, &Stretch::start);
        if (in == stretches_.begin())
        {
            return false;
        }
        const auto beat = std::prev(in)->beat;
        Tick earliest = std::numeric_limits<Tick>::max();
        Tick latest = 0;
        for (const auto n : notes)
        {
            const auto& note = played_[n];
            if (!note.struck || note.group != first.group || note.end - note.start >= beat)
            {
                return false;
            }
            earliest = std::min(earliest, note.end);
            latest = std::max(latest, note.end);
        }
        if (4 * (latest - earliest) > beat || runs_.empty())
        {
            return false;
        }
        // The chord before with its top note moved, as a neighbour or a suspension of it.
        const auto top =
            std::ranges::max(notes, {}, [&](std::size_t n) { return played_[n].pitch; });
        const auto before = classesOf(runs_.back().chord);
        return !before.test(classOf(played_[top].pitch)) &&
               std::ranges::all_of(notes,
                                   [&](std::size_t n)
                                   {
                                       return n == top ||
                                              played_[n].pitch % 12 == played_[top].pitch % 12 ||
                                              before.test(classOf(played_[n].pitch));
                                   });
    };
    // A chord struck over notes held on from before, all of them lasting a beat or more together,
    // may have its fourth added by one of those: Dm over a C and a G held is Dm7add11/C (agreed 27
    // December 2026, F_DAWN's choir bar 164).
    const auto overHeld = [&](const Pool& notes)
    {
        Pool struck;
        std::ranges::copy_if(notes, std::back_inserter(struck),
                             [&](std::size_t n) { return played_[n].struck; });
        if (struck.empty() || struck.size() == notes.size())
        {
            return false;
        }
        const auto latest =
            std::ranges::max(struck, {}, [&](std::size_t n) { return played_[n].start; });
        const auto& last = played_[latest];
        Pool chord;
        std::ranges::copy_if(struck, std::back_inserter(chord),
                             [&](std::size_t n) { return played_[n].group == last.group; });
        const auto in = std::ranges::upper_bound(stretches_, last.at, {}, &Stretch::start);
        if (in == stretches_.begin() || chord.size() == notes.size() ||
            classesOf(played_, chord).count() < 3)
        {
            return false;
        }
        const auto first =
            played_[std::ranges::min(chord, {}, [&](std::size_t n) { return played_[n].start; })]
                .start;
        return std::ranges::all_of(notes,
                                   [&](std::size_t n)
                                   {
                                       const auto& note = played_[n];
                                       return note.end - last.start >= std::prev(in)->beat &&
                                              (holds(chord, n) || note.heldOver ||
                                               note.start < first);
                                   });
    };
    for (const auto& tried : {under(chords), chords})
    {
        if (auto chord =
                named(played_, tried, how_.own, lastResorts_, stab(tried) || overHeld(tried)))
        {
            const auto classes = classesOf(*chord);
            const auto in = [&](std::size_t n) { return classes.test(classOf(played_[n].pitch)); };
            // With no melody seen, a note struck with the chord is left out only where the notes
            // struck make none whole: struckAlone.
            // A note the name leaves out, standing apart below the chord or over it, is
            // accounted for.
            const auto lowest = std::ranges::min(tried, {}, [&](std::size_t n)
                                                 { return in(n) ? played_[n].pitch : 128; });
            const auto highest = std::ranges::max(tried, {}, [&](std::size_t n)
                                                  { return in(n) ? played_[n].pitch : -1; });
            const auto apart = [&](std::size_t n)
            {
                return played_[n].pitch < played_[lowest].pitch ||
                       played_[n].pitch > played_[highest].pitch + 12;
            };
            if (how_.melody == ChordFinding::Line::Auto &&
                std::ranges::none_of(tried, [&](std::size_t n) { return nearTune_[n]; }) &&
                std::ranges::any_of(tried, [&](std::size_t n)
                                    { return played_[n].struck && !in(n) && !apart(n); }))
            {
                continue;
            }
            Pool notes;
            std::ranges::copy_if(tried, std::back_inserter(notes), in);
            if (!together(notes))
            {
                continue;
            }
            return std::pair{std::move(*chord), std::move(notes)};
        }
    }
    return std::nullopt;
}

Finder::Named Finder::name(const Heard& heard) const
{
    // What's struck counts before what's only held by the pedal, which often runs on a little
    // past a change of chord.
    auto pool = heard.held;
    add(pool, heard.struck);
    if (auto found = name(pool))
    {
        return found;
    }
    // Then the short notes off the beat, where they sound with others.
    for (const auto n : heard.passing)
    {
        const auto& note = played_[n];
        const auto with = [&](std::size_t other)
        { return played_[other].start < note.end && played_[other].end > note.start; };
        if (note.heard > note.end || std::ranges::any_of(pool, with))
        {
            pool.push_back(n);
        }
    }
    if (auto found = name(pool))
    {
        return found;
    }
    add(pool, heard.pedalled);
    return name(pool);
}

// A chord broken over several beats, with the pedal holding it: its notes gathered to the end of
// the bar, until they make one.
Finder::Named Finder::gather(std::size_t s, std::size_t& last, Pool pool)
{
    const auto bar = how_.meter.toBarBeatTick(stretches_[s].start).bar;
    for (last = s + 1; last < stretches_.size(); ++last)
    {
        const auto& next = stretches_[last];
        const bool pedalled = std::ranges::all_of(
            pool, [&](std::size_t n)
            { return played_[n].heard > next.start && played_[n].heard > played_[n].end; });
        if (pool.empty() || !pedalled || how_.meter.toBarBeatTick(next.start).bar != bar ||
            std::ranges::binary_search(how_.sections, next.start))
        {
            return std::nullopt;
        }
        // Only looked at, until it's known whether they make a chord. A struck one makes its own.
        for (auto n = next_; n < played_.size() && played_[n].at < next.end; ++n)
        {
            if (played_[n].passedOver)
            {
                continue;
            }
            if (played_[n].struck)
            {
                return std::nullopt;
            }
            if (!holds(pool, n))
            {
                pool.push_back(n);
            }
        }
        if (auto found = name(pool))
        {
            return found;
        }
    }
    return std::nullopt;
}

Finder::Named Finder::struckAlone(const Pool& struck) const
{
    Pool pool;
    std::ranges::copy_if(under(struck), std::back_inserter(pool),
                         [&](std::size_t n) { return played_[n].struck; });
    if (pool.size() < 3 ||
        std::ranges::any_of(pool, [&](std::size_t n)
                            { return played_[n].group != played_[pool[0]].group; }))
    {
        return std::nullopt;
    }
    const auto whole = [&](const Pool& tried) -> Named
    {
        auto chord = named(played_, tried, how_.own, lastResorts_);
        if (!chord || (classesOf(played_, tried) & ~classesOf(*chord)).any() || !together(tried))
        {
            return std::nullopt;
        }
        return std::pair{std::move(*chord), tried};
    };
    if (auto found = whole(pool))
    {
        return found;
    }
    // The top first, as a melody's, then the bottom, as a bass's, then those between.
    std::ranges::sort(pool, std::ranges::greater{},
                      [&](std::size_t n) { return played_[n].pitch; });
    std::rotate(pool.begin() + 1, pool.end() - 1, pool.end());
    for (const auto extra : pool)
    {
        Pool rest;
        std::ranges::copy_if(pool, std::back_inserter(rest),
                             [&](std::size_t n) { return n != extra; });
        if (auto found = whole(rest))
        {
            return found;
        }
    }
    return std::nullopt;
}

// Whether the notes, in the order they start, each rise from the one before, within an octave and
// a half of the first: a chord broken upwards from its bass.
bool Finder::rising(const Pool& notes) const
{
    auto sorted = notes;
    std::ranges::sort(sorted, {},
                      [&](std::size_t n) { return std::pair{played_[n].start, played_[n].pitch}; });
    for (std::size_t i = 1; i < sorted.size(); ++i)
    {
        const int pitch = played_[sorted[i]].pitch;
        if (pitch <= played_[sorted[i - 1]].pitch || pitch - played_[sorted[0]].pitch > 18)
        {
            return false;
        }
    }
    return !sorted.empty();
}

std::vector<int> Finder::pitchesOf(const Pool& pool) const
{
    std::vector<int> pitches;
    for (const auto n : pool)
    {
        pitches.push_back(played_[n].pitch);
    }
    std::ranges::sort(pitches);
    const auto repeats = std::ranges::unique(pitches);
    pitches.erase(repeats.begin(), repeats.end());
    return pitches;
}

Finder::Named Finder::withoutBass(const Chord& chord, const Pool& notes) const
{
    Pool rest;
    std::ranges::copy_if(notes, std::back_inserter(rest),
                         [&](std::size_t n) { return !takesBass(n); });
    const auto adds = [&](const Chord& named, const Pool& from)
    {
        const auto pitches = pitchesOf(from);
        return !std::ranges::includes(pitches,
                                      chordObjectPitches(voicedNearest(named, pitches), {}));
    };
    if (rest.size() == notes.size() || !adds(chord, notes))
    {
        return std::nullopt;
    }
    auto found = name(rest);
    return found && !adds(found->first, found->second) ? found : std::nullopt;
}

Finder::Named Finder::closest(const Pool& notes) const
{
    const auto pitches = pitchesOf(notes);
    // Every way of taking one of each note, whatever its octave.
    std::vector<std::vector<int>> ways{{}};
    for (std::size_t wanted = 0; wanted < 12; ++wanted)
    {
        std::vector<std::vector<int>> more;
        for (const int pitch : pitches)
        {
            if (classOf(pitch) == wanted)
            {
                for (auto way : ways)
                {
                    way.push_back(pitch);
                    more.push_back(std::move(way));
                }
            }
        }
        if (!more.empty())
        {
            ways = std::move(more);
        }
    }
    if (ways.size() < 2)
    {
        return std::nullopt;
    }
    // A bass struck with the rest and within an octave of them is the chord's own.
    const auto lowest =
        *std::ranges::min_element(notes, {}, [&](std::size_t n) { return played_[n].pitch; });
    const bool ownBass =
        pitches[1] - pitches[0] < 12 && std::ranges::any_of(
                                            notes,
                                            [&](std::size_t n)
                                            {
                                                return played_[n].pitch == pitches[1] &&
                                                       played_[n].group == played_[lowest].group;
                                            });
    for (auto& way : ways)
    {
        std::ranges::sort(way);
    }
    if (ownBass)
    {
        std::erase_if(ways, [&](const auto& way) { return way.front() != pitches.front(); });
    }
    std::ranges::stable_sort(ways, {}, [](const auto& way) { return way.back() - way.front(); });
    for (const auto& way : ways)
    {
        Pool taken;
        std::ranges::copy_if(notes, std::back_inserter(taken), [&](std::size_t n)
                             { return std::ranges::binary_search(way, played_[n].pitch); });
        if (auto chord = named(played_, taken, how_.own, lastResorts_);
            chord && chordObjectPitches(voicedNearest(*chord, way), {}) == way)
        {
            return std::pair{std::move(*chord), std::move(taken)};
        }
    }
    return std::nullopt;
}

Finder::Named Finder::settled(Named found) const
{
    if (!found)
    {
        return found;
    }
    // A name of the user's own with a note in two octaves is tried as played, before doubled
    // notes are left aside.
    if (const auto pitches = pitchesOf(found->second);
        doubles(found->first) &&
        chordObjectPitches(voicedNearest(found->first, pitches), {}) == pitches)
    {
        return found;
    }
    if (auto close = closest(found->second))
    {
        return close;
    }
    auto without = withoutBass(found->first, found->second);
    return without ? without : found;
}

std::size_t Finder::look(std::size_t s)
{
    const auto& in = stretches_[s];
    auto heard = hear(in);
    // A bass struck as a chord ends isn't under it.
    const auto after = [&](std::size_t n)
    {
        const auto chord = [&](std::size_t other) { return played_[other].struck; };
        return takesBass(n) && !played_[n].struck && std::ranges::any_of(heard.struck, chord) &&
               std::ranges::none_of(heard.struck,
                                    [&](std::size_t other)
                                    {
                                        const auto& note = played_[other];
                                        return note.struck && 2 * (note.end - played_[n].start) >=
                                                                  note.end - note.start;
                                    });
    };
    Pool sounding;
    std::ranges::remove_copy_if(heard.struck, std::back_inserter(sounding), after);
    heard.struck = std::move(sounding);
    // The chord before, if it runs up to here; one never crosses into another section.
    const bool sectionStarts = std::ranges::binary_search(how_.sections, in.start);
    auto* const before =
        !sectionStarts && !runs_.empty() && runs_.back().last + 1 == s ? &runs_.back() : nullptr;
    const auto goOn = [&](const Pool& notes)
    {
        before->last = s;
        before->lastStart = in.start;
        add(before->notes, notes);
    };
    // A bass sounding apart below a chord's notes here, more than a fifth down.
    const auto bassUnder = [&](const Pool& notes) -> std::optional<std::size_t>
    {
        if (notes.empty())
        {
            return std::nullopt;
        }
        const auto pitch = [&](std::size_t n) { return played_[n].pitch; };
        const auto lowest = pitch(std::ranges::min(notes, {}, pitch));
        std::optional<std::size_t> result;
        for (const auto& sounding : {heard.struck, heard.held})
        {
            for (const auto n : sounding)
            {
                if (pitch(n) + 7 < lowest && (!result || pitch(n) < pitch(*result)))
                {
                    result = n;
                }
            }
        }
        return result;
    };
    const auto voicingOf = [&](const Pool& notes)
    {
        ChordVoicing result;
        if (notes.empty())
        {
            return result;
        }
        const auto bass = bassUnder(notes).value_or(
            std::ranges::min(notes, {}, [&](std::size_t n) { return played_[n].pitch; }));
        result.bass = static_cast<int>(classOf(played_[bass].pitch));
        result.bassStruck = holds(heard.struck, bass);
        Pool struck;
        std::ranges::copy_if(heard.struck, std::back_inserter(struck),
                             [&](std::size_t n) { return holds(notes, n); });
        result.pitches = pitchesOf(notes);
        result.struck = pitchesOf(struck).size();
        return result;
    };
    const auto take = [&](std::size_t last, Chord chord, const Pool& notes, bool broken = false)
    {
        runs_.push_back({.chord = std::move(chord),
                         .last = last,
                         .first = in.start,
                         .lastStart = stretches_[last].start,
                         .opening = notes,
                         .notes = notes,
                         .broken = broken,
                         .voicing = voicingOf(notes)});
    };

    auto held = heard.held;
    add(held, heard.pedalled);
    // A bass held on alone doesn't hold the chord.
    const auto stillHeld =
        before != nullptr
            ? std::ranges::count_if(held, [&](std::size_t n)
                                    { return !takesBass(n) && holds(before->notes, n); })
            : 0;
    const auto struck = under(heard.struck);
    // A new bass struck under the chord before, held on for half a beat or more over it, is a
    // new chord; one struck as the chord ends is the next note of a line.
    const auto newBass = [&]
    {
        if (before == nullptr)
        {
            return false;
        }
        Pool still;
        std::ranges::copy_if(held, std::back_inserter(still),
                             [&](std::size_t n) { return holds(before->notes, n); });
        const auto bass = bassUnder(still);
        const auto heldOn = [&](std::size_t n)
        { return 2 * (played_[n].end - played_[*bass].start) >= in.beat; };
        if (!bass || !holds(heard.struck, *bass) || !std::ranges::all_of(still, heldOn) ||
            !voicedAnew(before->voicing, voicingOf(still)))
        {
            return false;
        }
        // The chord held keeps its name, over the new bass where that's one of its notes.
        auto chord = overBass(before->chord, static_cast<int>(classOf(played_[*bass].pitch)));
        take(s, chord ? std::move(*chord) : before->chord, still);
        return true;
    };
    if (struck.empty() && stillHeld > 0)
    {
        if (newBass())
        {
            return s;
        }
        goOn({}); // nothing new but the top line, or passing notes
        return s;
    }
    // A chord held into a section is struck again there.
    const bool carried = sectionStarts && !runs_.empty() &&
                         std::ranges::count_if(held, [&](std::size_t n)
                                               { return holds(runs_.back().notes, n); }) > 1;
    if (!carried && std::ranges::none_of(heard.struck, [&](std::size_t n)
                                         { return played_[n].paired || played_[n].joined; }))
    {
        // A line, not a chord: it can only move a note of one held by its keys.
        const auto keysHeld = before != nullptr
                                  ? std::ranges::count_if(heard.held, [&](std::size_t n)
                                                          { return holds(before->notes, n); })
                                  : 0;
        auto moved = heard.held;
        add(moved, heard.struck);
        if (auto found = keysHeld > 1 ? settled(name(moved)) : std::nullopt)
        {
            if (!sameChord(before->chord, found->first))
            {
                take(s, std::move(found->first), found->second);
            }
            else if (!newBass())
            {
                goOn(found->second);
            }
            return s;
        }
        // Or be a chord broken over the pedal.
        const auto broken = [&]
        {
            auto pool = heard.struck;
            add(pool, heard.passing);
            auto last = s;
            auto found = gather(s, last, std::move(pool));
            return std::pair{std::move(found), last};
        };
        const auto takeBroken = [&](Named found, std::size_t last)
        {
            for (auto passed = s + 1; passed <= last; ++passed)
            {
                hear(stretches_[passed]);
            }
            take(last, std::move(found->first), found->second, true);
            return last;
        };
        if (stillHeld > 0)
        {
            // Under a chord the pedal alone holds, notes broken rising from the first, within an
            // octave and a half, make a new chord where they make another than that one (agreed 26
            // December 2026); a tune over it doesn't.
            if (keysHeld == 0 && !heard.struck.empty())
            {
                auto [found, last] = broken();
                if (found && !sameChord(before->chord, found->first) && rising(found->second))
                {
                    return takeBroken(std::move(found), last);
                }
            }
            if (!newBass())
            {
                goOn({});
            }
            return s;
        }
        if (auto [found, last] = broken(); found)
        {
            return takeBroken(std::move(found), last);
        }
        return s;
    }
    // Struck again off the beat after a rest, it's another, though on neighbouring beats it's one.
    Tick ended = 0;
    if (before != nullptr)
    {
        for (const auto n : before->notes)
        {
            // A bass held under stabs doesn't join them.
            if (!takesBass(n))
            {
                ended = std::max(ended, played_[n].heard);
            }
        }
    }
    const bool stabbed =
        how_.meter.beatAtOrAfter(in.start) != in.start && 5 * (in.start - ended) > in.beat;
    const auto partOfBefore = [&]
    {
        return before != nullptr && !struck.empty() &&
               (stillHeld > 0 || classesOf(played_, struck).count() > 1) &&
               (classesOf(played_, struck) & ~classesOf(before->chord)).none();
    };
    // Settled before it's compared with the one before, so that one struck again is the same. A
    // seventh without its third, or the user's own name inverted, only where nothing else names
    // them; and for notes all of the last chord found, sounding still or not, only as that chord
    // struck again (agreed 26 December 2026). All the notes are named so before a note struck is
    // left out, so a low D-flat isn't dropped to name what's left (agreed 27 December 2026).
    const auto tried = [&](const auto& naming)
    {
        if (auto found = naming())
        {
            return settled(std::move(found));
        }
        const LastResorts lastResorts{*this};
        auto found = settled(naming());
        if (found && !runs_.empty() && !sameChord(runs_.back().chord, found->first) &&
            (classesOf(played_, heard.struck) & ~classesOf(runs_.back().chord)).none())
        {
            found.reset();
        }
        return found;
    };
    auto found = tried([&] { return name(heard); });
    if (!found && !partOfBefore())
    {
        found = tried([&] { return struckAlone(heard.struck); });
    }
    if (found)
    {
        // Struck with a note in another octave, or without one, a name of the user's own is
        // another chord.
        if (before != nullptr && sameChord(before->chord, found->first) &&
            doubles(before->chord) == doubles(found->first) && !stabbed &&
            !voicedAnew(before->voicing, voicingOf(found->second)))
        {
            goOn(found->second);
        }
        else
        {
            take(s, std::move(found->first), found->second);
        }
        return s;
    }
    // Part of the chord before struck again, or something moving against it.
    if (partOfBefore())
    {
        if (newBass())
        {
            return s;
        }
        goOn(struck);
        return s;
    }
    if (stillHeld > 1)
    {
        goOn({});
        return s;
    }
    auto pool = heard.struck;
    add(pool, heard.passing);
    auto all = pool;
    add(all, held);
    if (classesOf(played_, all).count() >= 3)
    {
        if (!lastUnnamed_ || *lastUnnamed_ + 1 != s)
        {
            ++unnamed_;
        }
        lastUnnamed_ = s;
    }
    return s;
}

// A chord a third of a beat long or less, running up to another on the beat, is only that one
// played a little early where all that's struck in it is held on into the next for a beat or more
// (agreed 27 December 2026, F_DAWN's choir bar 170). A chord really that short is let go.
void Finder::dropEarly()
{
    for (std::size_t r = 0; r + 1 < runs_.size();)
    {
        const auto& run = runs_[r];
        const auto& next = runs_[r + 1];
        const auto beat = stretches_[run.last].beat;
        const bool leadsIn = run.last + 1 < stretches_.size() &&
                             stretches_[run.last + 1].start == next.first &&
                             3 * (next.first - struckAt(run, false).value_or(run.first)) <= beat &&
                             how_.meter.beatAtOrAfter(next.first) == next.first &&
                             !std::ranges::binary_search(how_.sections, next.first);
        bool any = false;
        const bool heldOn =
            std::ranges::all_of(run.notes,
                                [&](std::size_t n)
                                {
                                    const auto& note = played_[n];
                                    if (note.at < run.first || note.heldOver)
                                    {
                                        return true;
                                    }
                                    any = true;
                                    return note.end - next.first >= beat && holds(next.notes, n);
                                });
        if (leadsIn && heldOn && any)
        {
            runs_.erase(runs_.begin() + static_cast<std::ptrdiff_t>(r));
        }
        else
        {
            ++r;
        }
    }
}

Tick Finder::snapped(Tick tick) const
{
    if (!how_.snap)
    {
        return tick;
    }
    // Between two lines, the beat or half beat near it, where chords more often change, rather
    // than a finer line no nearer to speak of; only where the grid has that line.
    const auto line = how_.snap(tick);
    const auto& meter = how_.meter;
    const auto start = tick - meter.toBarBeatTick(tick).tick;
    const auto end = meter.beatAtOrAfter(tick + 1);
    const auto beat = end - start;
    if (16 * std::abs(tick - line) <= beat)
    {
        return line;
    }
    for (const auto strong : {start, start + beat / 2, end})
    {
        if (6 * std::abs(tick - strong) < beat && how_.snap(strong) == strong)
        {
            return strong;
        }
    }
    return line;
}

std::optional<Tick> Finder::struckAt(const Run& run, bool middle) const
{
    std::vector<Tick> struck;
    for (const auto n : run.opening)
    {
        if (played_[n].at >= run.first)
        {
            struck.push_back(played_[n].start);
        }
    }
    if (struck.empty())
    {
        return std::nullopt;
    }
    std::ranges::sort(struck);
    // A broken chord starts with its first, its others being beats away; of two in the middle,
    // the earlier, as a chord counts from its first notes heard together (decided on trial,
    // 25 December 2026: a seventh joining a chord counted from the note after it).
    return struck[middle && !run.broken ? (struck.size() - 1) / 2 : 0];
}

std::vector<Tick> Finder::starts() const
{
    // With its notes struck in its first stretch, or where that starts when it's only what
    // others left; clear of an object there.
    std::vector<Tick> result;
    for (const auto& run : runs_)
    {
        auto start = snapped(struckAt(run, how_.snap != nullptr).value_or(run.first));
        for (const auto& object : how_.existing)
        {
            if (object.start <= start && start < object.end())
            {
                start = object.end();
            }
        }
        result.push_back(start);
    }
    return result;
}

Tick Finder::limitOf(std::size_t run, std::span<const Tick> starts) const
{
    const auto start = starts[run];
    const auto section = std::ranges::upper_bound(how_.sections, start);
    if (section == how_.sections.end())
    {
        return start; // past the song's end
    }
    auto limit = *section;
    if (run + 1 < starts.size())
    {
        limit = std::min(limit, starts[run + 1]);
    }
    for (const auto& object : how_.existing)
    {
        if (object.start >= start)
        {
            return std::min(limit, object.start);
        }
    }
    return limit;
}

Tick Finder::endOf(const Run& run, Tick start, Tick limit) const
{
    // Where most of its notes have ended, going by the last time each is played.
    std::vector<std::pair<int, Tick>> ends;
    for (const auto n : run.notes)
    {
        const auto& note = played_[n];
        const auto same = std::ranges::find(ends, note.pitch, &std::pair<int, Tick>::first);
        if (same == ends.end())
        {
            ends.emplace_back(note.pitch, note.heard);
        }
        else
        {
            same->second = std::max(same->second, note.heard);
        }
    }
    std::erase_if(ends, [&](const auto& each) { return each.second <= run.lastStart; });
    std::ranges::sort(ends, {}, &std::pair<int, Tick>::second);
    const auto played = ends.empty() ? run.lastStart : ends[ends.size() / 2].second;
    const auto end = std::max(snapped(played), start + how_.shortest);
    // Up to the next where the gap played is only the hands moving; a longer one is a rest.
    const auto next =
        std::ranges::find_if(runs_, [&](const Run& other) { return other.first > run.lastStart; });
    const auto nextPlayed =
        next != runs_.end() ? struckAt(*next, false).value_or(next->first) : limit;
    const auto gap = std::max(limit, nextPlayed) - played;
    return end >= limit || 5 * gap <= stretches_[run.last].beat ? limit : end;
}

FoundChords Finder::found() const
{
    FoundChords result;
    result.unnamed = unnamed_;
    const auto from = starts();
    std::vector<Tick> covered(played_.size(), 0);
    std::vector<bool> made(played_.size(), false);
    for (std::size_t r = 0; r < runs_.size(); ++r)
    {
        const auto& run = runs_[r];
        const auto start = from[r];
        const auto limit = limitOf(r, from);
        if (limit <= start)
        {
            continue;
        }
        const auto end = endOf(run, start, limit);
        if (!how_.voiced)
        {
            ChordObject named;
            named.chord = run.chord;
            named.start = start;
            named.length = end - start;
            result.objects.push_back(std::move(named));
            result.voicings.push_back(run.voicing);
            continue;
        }
        const auto pitches = pitchesOf(run.opening);
        int loudness = 0;
        for (const auto n : run.notes)
        {
            loudness += played_[n].velocity;
        }
        const auto count = std::max(static_cast<int>(run.notes.size()), 1);
        auto object = voicedNearest(run.chord, pitches);
        object.start = start;
        object.length = end - start;
        object.velocity = std::clamp((loudness + count / 2) / count, 1, 127);
        const auto voiced = chordObjectPitches(object, {});
        // Played pitches it leaves out stay as notes, but for a broken chord's.
        result.inexact += std::ranges::includes(pitches, voiced) &&
                                  (!run.broken || voiced.size() == pitches.size())
                              ? 0U
                              : 1U;
        for (const auto n : run.notes)
        {
            // One the object can't play, such as a note doubled in another octave, stays a note
            // rather than being lost, unless it only struck the chord again.
            const bool needed = takesBass(n) || (!run.broken && holds(run.opening, n));
            if (!needed || std::ranges::binary_search(voiced, played_[n].pitch))
            {
                made[n] = true;
            }
        }
        for (std::size_t n = 0; n < played_.size(); ++n)
        {
            const auto& note = played_[n];
            if (note.passedOver)
            {
                continue;
            }
            // A short one of a pitch the object holds would only strike it again. In a broken
            // chord nothing is above its notes as they're struck, so they aren't a top line.
            const bool again =
                std::ranges::binary_search(voiced, note.pitch) ||
                // or, with no melody to keep, in another octave
                (run.broken && !nearTune_[n] && classesOf(run.chord).test(classOf(note.pitch)));
            if (again && !note.bass && (run.broken || under(n)) && note.start >= start &&
                note.end <= end)
            {
                made[n] = true;
            }
            covered[n] += std::max<Tick>(std::min(note.end, end) - std::max(note.start, start), 0);
        }
        result.objects.push_back(std::move(object));
        result.voicings.push_back(run.voicing);
    }
    // A note the objects leave mostly unheard, such as a long bass under chords not found, stays,
    // unless the bass is to be taken in.
    for (std::size_t n = 0; n < played_.size(); ++n)
    {
        const auto& note = played_[n];
        if (made[n] && (takesBass(n) || 2 * covered[n] >= note.end - note.start))
        {
            result.used.push_back(note.index);
        }
    }
    std::ranges::sort(result.used);
    return result;
}

// How far each of some pitches is from the nearest of others, added up.
int apart(std::span<const int> from, std::span<const int> to)
{
    int total = 0;
    for (const int pitch : from)
    {
        int least = 128;
        for (const int other : to)
        {
            least = std::min(least, std::abs(pitch - other));
        }
        total += least;
    }
    return total;
}

} // namespace

ChordObject voicedNearest(const Chord& chord, std::span<const int> pitches)
{
    using Shape = ChordObject::Shape;
    ChordObject best;
    best.chord = chord;
    if (pitches.empty())
    {
        return best;
    }
    // The register is the bass's pitch before inverting, so within two octaves or so of where
    // it ends up.
    const int lowest = std::max(pitches.front() - 30, 0);
    const int highest = std::min(pitches.front() + 30, 127);
    auto least = std::numeric_limits<int>::max();
    for (const auto shape : {Shape::None, Shape::Close, Shape::Spread, Shape::Drop2, Shape::Drop3})
    {
        for (const int inversion : {0, 1, -1, 2, -2, 3, -3})
        {
            for (int at = lowest + (chord.bass - lowest % 12 + 12) % 12; at <= highest; at += 12)
            {
                auto tried = best;
                tried.registerPitch = at;
                tried.inversion = inversion;
                tried.shape = shape;
                const auto voiced = chordObjectPitches(tried, {});
                if (voiced.empty())
                {
                    continue;
                }
                // The bass and the top matter most; then the plainest settings that do as well.
                const int distance = apart(pitches, voiced) + apart(voiced, pitches) +
                                     2 * std::abs(pitches.front() - voiced.front()) +
                                     std::abs(pitches.back() - voiced.back());
                const int cost =
                    16 * distance + 2 * std::abs(inversion) + (shape == Shape::None ? 0 : 1);
                if (cost < least)
                {
                    least = cost;
                    best = tried;
                }
            }
        }
    }
    return best;
}

std::vector<PedalRegion> sustainHeard(const EventList& events, Tick songEnd)
{
    EventList heard;
    for (const auto& event : events.all())
    {
        if (!event.muted)
        {
            heard.insert(event);
        }
    }
    return pedalRegions(heard, kSustain, songEnd);
}

bool voicedAnew(const ChordVoicing& before, const ChordVoicing& after)
{
    if (before.bass < 0 || after.bass < 0)
    {
        return false;
    }
    if (before.bassStruck && after.bassStruck && after.bass != before.bass)
    {
        return true;
    }
    const auto classes = [](std::span<const int> pitches)
    {
        Classes result;
        for (const int pitch : pitches)
        {
            result.set(classOf(pitch));
        }
        return result;
    };
    return after.struck >= 3 && classes(after.pitches) != classes(before.pitches);
}

FoundChords findChords(const EventList& events, std::span<const std::size_t> which,
                       const ChordFinding& how)
{
    return Finder{events, which, how}.found();
}

} // namespace modal::core
