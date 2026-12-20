// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/pedalling.hpp>
#include <modal/core/song_chords.hpp>

#include <algorithm>
#include <array>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace modal::core
{

namespace
{

constexpr std::size_t kClasses = 12;
using Weights = std::array<double, kClasses>; // by pitch class, C first

// A chord that may be named, and how much each of its notes is missed where it isn't heard: a
// fifth hardly at all, while a third or a seventh is what makes it that chord.
struct Kind
{
    std::string_view name;
    std::array<double, kClasses> notes{}; // by semitones above the root; 0 for one not in it
    double rarity = 0;                    // how much better it must fit than a plain triad
};

constexpr Kind kind(std::string_view name, double rarity,
                    std::initializer_list<std::pair<int, double>> notes)
{
    Kind result{name, {}, rarity};
    result.notes[0] = 1;
    for (const auto& [above, missed] : notes)
    {
        result.notes[static_cast<std::size_t>(above)] = missed;
    }
    return result;
}

// The basic kinds a chord is found as; a note it adds is named only where it's clearly heard.
constexpr std::array kKinds{
    kind("", 0, {{4, 1}, {7, .5}}),
    kind("m", 0, {{3, 1}, {7, .5}}),
    kind("7", .12, {{4, 1}, {7, .2}, {10, 1}}),
    kind("Maj7", .12, {{4, 1}, {7, .4}, {11, 1}}),
    kind("m7", .10, {{3, 1}, {7, .4}, {10, 1}}),
    kind("sus4", .22, {{5, 1}, {7, .8}}),
    kind("sus2", .25, {{2, 1}, {7, .8}}),
    kind("7sus4", .30, {{5, 1}, {7, .5}, {10, 1}}),
    kind("dim", .25, {{3, 1}, {6, 1}}),
    kind("m7b5", .30, {{3, 1}, {6, 1}, {10, 1}}),
    kind("dim7", .30, {{3, 1}, {6, 1}, {9, 1}}),
    kind("aug", .35, {{4, 1}, {8, 1}}),
};

constexpr std::array<std::string_view, kClasses> kRoots{"C",  "Db", "D",  "Eb", "E",  "F",
                                                        "F#", "G",  "Ab", "A",  "Bb", "B"};

// How much is taken off for each thing, beside a pitch class sounding for a cell counting 1.
constexpr double kOutside = 1.1;     // for each heard that isn't the chord's
constexpr double kMissed = 1.1;      // for each of the chord's that isn't heard
constexpr double kBassRoot = 1.0;    // added where the bass is on the root
constexpr double kBassOff = .6;      // and taken off where it isn't in the chord
constexpr double kAtBar = 1.2;       // for changing chord at a bar
constexpr double kAtBeat = 2.4;      // at a beat in one
constexpr double kOffBeat = 5.0;     // and off the beat
constexpr double kAlone = .5;        // how much a note counts that its track plays alone
constexpr double kPaired = .8;       // or with one other
constexpr double kClear = .5;        // of a chord's time a note is heard in, to be named
constexpr double kSlash = .6;        // of its bass, on another note, to be named after a slash
constexpr double kShort = 2.0;       // for a chord shorter than a beat
constexpr double kForeign = .2;      // or where a plain chord has a bass of its own
constexpr std::size_t kPlain = 5;    // the kinds, from the first, that may have a foreign bass
constexpr std::size_t kLongest = 32; // cells one chord is looked for over at once

struct Heard
{
    Tick start = 0;
    Tick end = 0;
    int pitch = 0;
    double weight = 1;
};

struct Cell
{
    Tick start = 0;
    Tick end = 0;
    double change = 0; // what it costs to change chord here
    int lowest = 128;
    int brief = 128; // the lowest struck short in it
    int struck = 0;  // notes struck at its start
    Weights heard{};
    Weights bass{};
};

// Where a track plays a tune over its own chords, the tune counts as a line's: a top note struck
// by itself over two others or more that were struck together and are held on under it; and the
// note struck on top of them, let go as the tune moved on. One that only sounds as the chords do
// is part of them, and so are a broken chord's, its lower notes not struck together (agreed
// 20 December 2026).
void markTune(std::vector<Heard>& notes, Tick longest, Tick together)
{
    for (auto& note : notes)
    {
        const auto begin = std::ranges::lower_bound(notes, note.start - longest, {}, &Heard::start);
        bool alone = true;
        std::vector<const Heard*> held;
        for (auto other = begin; other != notes.end() && other->start <= note.start + together;
             ++other)
        {
            if (&*other == &note)
            {
                continue;
            }
            alone = alone && other->start + together < note.start;
            if (other->end > note.start + 2 * together)
            {
                held.push_back(&*other);
            }
        }
        if (!alone || held.empty())
        {
            continue;
        }
        const auto struck = held.back()->start;
        const auto withChord = [&](const Heard& each)
        { return each.start <= struck && each.start + together >= struck; };
        std::erase_if(held, [&](const Heard* each) { return !withChord(*each); });
        const auto highest = std::ranges::max(held, {}, &Heard::pitch)->pitch;
        if (held.size() < 2 || note.pitch < highest)
        {
            continue;
        }
        note.weight = kAlone;
        for (auto other = begin; other != notes.end() && other->start <= struck; ++other)
        {
            if (withChord(*other) && other->pitch > highest &&
                other->end <= note.start + 2 * together)
            {
                other->weight = kAlone;
            }
        }
    }
}

void addNotes(std::vector<Heard>& all, const EventList& events, Tick songEnd, Tick together)
{
    EventList played;
    for (const auto& event : events.all())
    {
        if (!event.muted)
        {
            played.insert(event);
        }
    }
    const auto pedals = pedalRegions(played, 64, songEnd);
    std::vector<Heard> notes;
    Tick longest = 0;
    auto pedal = pedals.begin();
    for (const auto& event : played.all())
    {
        const auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr)
        {
            continue;
        }
        const auto end = event.tick + std::max<Tick>(note->duration, 1);
        auto heard = end;
        while (pedal != pedals.end() && pedal->end <= event.tick)
        {
            ++pedal;
        }
        for (auto region = pedal; region != pedals.end() && region->start < end; ++region)
        {
            heard = std::max(heard, region->end);
        }
        notes.push_back({event.tick, heard, note->pitch, 1});
        longest = std::max(longest, heard - event.tick);
    }
    // A line counts for less than a chord: a note with two others or more for half its time is
    // in a chord.
    for (auto& note : notes)
    {
        std::vector<int> with;
        for (auto other = std::ranges::lower_bound(notes, note.start - longest, {}, &Heard::start);
             other != notes.end() && other->start < note.end; ++other)
        {
            const auto shared = std::min(note.end, other->end) - std::max(note.start, other->start);
            if (other->pitch != note.pitch && 2 * shared >= note.end - note.start &&
                std::ranges::find(with, other->pitch) == with.end())
            {
                with.push_back(other->pitch);
            }
        }
        note.weight = with.size() > 1 ? 1 : with.empty() ? kAlone : kPaired;
    }
    markTune(notes, longest, together);
    all.insert(all.end(), notes.begin(), notes.end());
}

std::vector<Cell> cellsOf(const Song& song)
{
    const auto& meter = song.meter();
    const auto eighth = song.ppqn().quarter() / 2;
    std::vector<Cell> cells;
    for (std::int64_t bar = 1; meter.barStart(bar) < song.end(); ++bar)
    {
        const auto start = meter.barStart(bar);
        const auto end = std::min(meter.barStart(bar + 1), song.end());
        for (auto at = start; at < end; at += eighth)
        {
            cells.push_back({.start = at,
                             .end = std::min(at + eighth, end),
                             .change = at == start                        ? kAtBar
                                       : (at - start) % (2 * eighth) == 0 ? kAtBeat
                                                                          : kOffBeat});
        }
    }
    return cells;
}

struct Fit
{
    double score = 0;
    std::optional<std::pair<std::size_t, std::size_t>> chord; // its root and kind
};

Fit bestChord(const Weights& heard, const Weights& bass, double cells)
{
    double total = 0;
    double bassTotal = 0;
    for (std::size_t pc = 0; pc < kClasses; ++pc)
    {
        total += heard[pc];
        bassTotal += bass[pc];
    }
    const auto classes =
        std::ranges::count_if(heard, [&](double weight) { return weight > .04 * total; });
    if (total < .3 * cells || classes < 3)
    {
        return {}; // too little heard to name
    }
    const auto lowest = static_cast<std::size_t>(std::ranges::max_element(bass) - bass.begin());
    Fit best{-std::numeric_limits<double>::infinity(), {}};
    for (std::size_t root = 0; root < kClasses; ++root)
    {
        for (std::size_t k = 0; k < kKinds.size(); ++k)
        {
            const auto& notes = kKinds[k].notes;
            double inside = 0;
            double bassInside = 0;
            int count = 0;
            for (std::size_t above = 0; above < kClasses; ++above)
            {
                if (notes[above] > 0)
                {
                    inside += heard[(root + above) % kClasses];
                    bassInside += bass[(root + above) % kClasses];
                    ++count;
                }
            }
            const auto enough = .35 * inside / count;
            double missed = 0;
            for (std::size_t above = 0; above < kClasses && enough > 0; ++above)
            {
                missed +=
                    notes[above] * std::max(0.0, 1 - heard[(root + above) % kClasses] / enough);
            }
            double outside = kOutside * (total - inside);
            double off = kBassOff * (bassTotal - bassInside);
            // A plain chord over a bass of its own, D/G: the bass isn't a wrong note.
            if (k < kPlain && notes[(lowest + kClasses - root) % kClasses] == 0 &&
                2 * bass[lowest] > bassTotal)
            {
                outside -= kOutside * heard[lowest];
                off = kBassOff * (bassTotal - bassInside - bass[lowest]) + kForeign * total;
            }
            const double score = inside - outside - kMissed * missed * total / 3 -
                                 kKinds[k].rarity * total + kBassRoot * bass[root] - off;
            if (score > best.score)
            {
                best = {score, std::pair{root, k}};
            }
        }
    }
    return best;
}

// The chords found, with those written as chord objects in place of them. Where two tracks'
// overlap, the one that starts first is named, and the other from its end.
std::vector<HeardChord> withWritten(std::span<const HeardChord> found,
                                    std::vector<HeardChord> written)
{
    std::ranges::stable_sort(written, {}, &HeardChord::start);
    std::vector<HeardChord> result;
    Tick to = 0;
    for (auto& object : written)
    {
        object.start = std::max(object.start, to);
        if (object.start < object.end)
        {
            to = object.end;
            result.push_back(std::move(object));
        }
    }
    const auto named = result.size();
    for (const auto& chord : found)
    {
        auto from = chord.start;
        for (std::size_t w = 0; w < named && from < chord.end; ++w)
        {
            if (result[w].end <= from || result[w].start >= chord.end)
            {
                continue;
            }
            const auto start = result[w].start;
            const auto end = result[w].end;
            if (start > from)
            {
                result.push_back({from, start, chord.chord});
            }
            from = end;
        }
        if (from < chord.end)
        {
            result.push_back({from, chord.end, chord.chord});
        }
    }
    std::ranges::sort(result, {}, &HeardChord::start);
    return result;
}

// Where the last note of a stretch of cells is heard, to end its chord there rather than after a
// silence.
std::size_t lastHeard(std::span<const Cell> cells, std::size_t from, std::size_t to)
{
    while (to > from + 1 && std::ranges::max(cells[to - 1].heard) < .1)
    {
        --to;
    }
    return to;
}

// A chord found as a basic kind, with what else is clearly heard in it: a note held through most
// of its time, as an added ninth or a sharp fifth, by its standard name or one of the user's own;
// and the band's bass after a slash where it's clearly on another note.
Chord named(std::span<const Cell> cells, std::size_t from, std::size_t to, std::size_t root,
            const Kind& kind, OwnChords own)
{
    std::array<int, kClasses> in{};
    int sounding = 0;
    int deepest = 128;
    for (auto c = from; c < to; ++c)
    {
        if (std::ranges::max(cells[c].heard) < .1)
        {
            continue;
        }
        ++sounding;
        deepest = std::min({deepest, cells[c].lowest, cells[c].brief});
        for (std::size_t pc = 0; pc < kClasses; ++pc)
        {
            in[pc] += cells[c].heard[pc] >= .4 ? 1 : 0;
        }
    }
    const auto clear = [&](std::size_t pc) { return in[pc] >= kClear * sounding; };
    // The band's bass: the lowest notes over the chord's time, those an octave or more above the
    // deepest not among them, as a part over a bass that has stopped for a moment isn't a bass.
    Weights bass{};
    double all = 0;
    for (auto c = from; c < to; ++c)
    {
        const auto& cell = cells[c];
        for (const auto [pitch, weight] : {std::pair{cell.lowest, 1.0}, std::pair{cell.brief, .5}})
        {
            if (pitch < 128 && pitch < deepest + 12 && (weight < 1 || pitch <= cell.brief))
            {
                bass[static_cast<std::size_t>(pitch) % kClasses] += weight;
                all += weight;
            }
        }
    }
    const auto most = static_cast<std::size_t>(std::ranges::max_element(bass) - bass.begin());
    const auto under =
        most != root && bass[most] > kSlash * all ? std::optional{most} : std::nullopt;
    std::vector<std::uint8_t> pitches{static_cast<std::uint8_t>(48 + root)};
    for (std::size_t above = 1; above < kClasses; ++above)
    {
        const auto pc = (root + above) % kClasses;
        // Its third or seventh, which make it the kind it is, always; a fifth only where it's
        // heard at all, so that an altered one is named in its place.
        const bool needed = kind.notes[above] >= 1 || (kind.notes[above] > 0 && in[pc] > 0);
        // Not the band's bass, where it isn't one of the chord's: that's the note after a slash.
        if (needed || (clear(pc) && pc != under))
        {
            pitches.push_back(static_cast<std::uint8_t>(60 + root + above));
        }
    }
    if (under)
    {
        // A common chord on the bass with these notes is named so: Am9 for CMaj7/A, and C6 for
        // Am7/C.
        auto onBass = pitches;
        onBass.insert(onBass.begin(), static_cast<std::uint8_t>(36 + *under));
        if (auto chord = findChord(onBass, false, own);
            chord && chord->root == static_cast<int>(*under))
        {
            return *chord;
        }
    }
    auto chord = findChord(pitches, true, own);
    if (!chord || chord->root != static_cast<int>(root))
    {
        chord = parseChord(std::string{kRoots[root]} + std::string{kind.name}).value();
    }
    if (under)
    {
        // As a slash chord is read, the bass below its notes where it isn't one of them.
        if (auto over = parseChord(
                typedChord(*chord, nullptr, own) + "/" + std::string{kRoots[*under]}, own))
        {
            return *over;
        }
    }
    return *chord;
}

} // namespace

std::vector<HeardChord> songChords(const Song& song, OwnChords own)
{
    const auto tracks = song.tracks();
    const bool anySolo = std::ranges::any_of(tracks, [](const auto& t) { return t->solo; });
    std::vector<Heard> notes;
    std::vector<HeardChord> written;
    for (const auto& track : tracks)
    {
        if (!track->percussion && (anySolo ? track->solo : !track->mute))
        {
            addNotes(notes, song.soundingEvents(track->id()), song.end(),
                     song.ppqn().quarter() / 8);
            for (const auto& object : song.chordObjects(track->id()))
            {
                if (!object.muted)
                {
                    written.push_back({object.start, object.end(), object.chord});
                }
            }
        }
    }
    auto cells = cellsOf(song);
    const auto over = [&](const Heard& note, auto each)
    {
        auto cell = std::ranges::upper_bound(cells, note.start, {}, &Cell::start);
        for (cell -= cell == cells.begin() ? 0 : 1; cell != cells.end() && cell->start < note.end;
             ++cell)
        {
            each(*cell, static_cast<double>(std::min(cell->end, note.end) -
                                            std::max(cell->start, note.start)) /
                            static_cast<double>(cell->end - cell->start));
        }
    };
    for (const auto& note : notes)
    {
        over(note,
             [&](Cell& cell, double part)
             {
                 if (part >= .4)
                 {
                     cell.lowest = std::min(cell.lowest, note.pitch);
                 }
                 else if (part >= .15 && note.start >= cell.start)
                 {
                     cell.brief = std::min(cell.brief, note.pitch);
                 }
             });
    }
    for (const auto& note : notes)
    {
        over(note,
             [&](Cell& cell, double part)
             {
                 const auto pc = static_cast<std::size_t>(note.pitch) % kClasses;
                 // Doubled, it counts for a little more, but not for as much as another note.
                 cell.heard[pc] = std::min(cell.heard[pc] + part * note.weight, 1.5);
                 if (note.pitch == cell.lowest)
                 {
                     cell.bass[pc] = std::min(cell.bass[pc] + part, 1.0);
                 }
             });
    }

    // A chord changes where one is struck, wherever that falls (agreed 20 December 2026): less is
    // taken off for changing where several notes strike together, and more where none do.
    const auto near = song.ppqn().quarter() / 6;
    for (const auto& note : notes)
    {
        auto cell = std::ranges::upper_bound(cells, note.start + near, {}, &Cell::start);
        if (cell != cells.begin() && (--cell)->start + near >= note.start)
        {
            ++cell->struck;
        }
    }
    for (auto& cell : cells)
    {
        cell.change *= cell.struck >= 3 ? .4 : cell.struck == 2 ? .7 : cell.struck == 1 ? .9 : 1.6;
    }

    // The way of parting the song into chords that fits what's heard best, for the changes made.
    struct Step
    {
        double score = -std::numeric_limits<double>::infinity();
        std::size_t from = 0;
        Fit fit;
    };
    std::vector<Step> steps(cells.size() + 1);
    steps[0].score = 0;
    for (std::size_t to = 1; to <= cells.size(); ++to)
    {
        Weights heard{};
        Weights bass{};
        for (std::size_t from = to; from-- > 0 && to - from <= kLongest;)
        {
            for (std::size_t pc = 0; pc < kClasses; ++pc)
            {
                heard[pc] += cells[from].heard[pc];
                bass[pc] += cells[from].bass[pc];
            }
            const auto fit = bestChord(heard, bass, static_cast<double>(to - from));
            const auto score =
                steps[from].score + fit.score - cells[from].change - (to - from < 2 ? kShort : 0);
            if (score > steps[to].score)
            {
                steps[to] = {score, from, fit};
            }
        }
    }
    std::vector<HeardChord> result;
    for (auto to = cells.size(); to > 0; to = steps[to].from)
    {
        const auto& step = steps[to];
        if (!step.fit.chord)
        {
            continue;
        }
        const auto [root, k] = *step.fit.chord;
        result.push_back({cells[step.from].start, cells[lastHeard(cells, step.from, to) - 1].end,
                          named(cells, step.from, to, root, kKinds[k], own)});
    }
    std::ranges::reverse(result);
    // One held for longer than it was looked for over is still one.
    std::vector<HeardChord> joined;
    for (auto& heard : result)
    {
        if (!joined.empty() && joined.back().end == heard.start &&
            joined.back().chord == heard.chord)
        {
            joined.back().end = heard.end;
        }
        else
        {
            joined.push_back(std::move(heard));
        }
    }
    return withWritten(joined, std::move(written));
}

} // namespace modal::core
