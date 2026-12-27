// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_scoring.hpp>
#include <modal/core/pedalling.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdlib>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace modal::core
{
namespace
{

// The chords that notes are named as, with what each costs for being less common.
struct Kind
{
    std::string_view name;
    double simpler;
};
constexpr std::array kKinds{
    Kind{"", 0},          Kind{"m", 0},
    Kind{"dim", 0.1},     Kind{"aug", 0.1},
    Kind{"sus2", 0.08},   Kind{"sus4", 0.06},
    Kind{"6", 0.06},      Kind{"m6", 0.08},
    Kind{"7", 0.03},      Kind{"Maj7", 0.04},
    Kind{"m7", 0.03},     Kind{"mMaj7", 0.12},
    Kind{"m7b5", 0.06},   Kind{"dim7", 0.08},
    Kind{"7sus4", 0.06},  Kind{"add9", 0.06},
    Kind{"madd9", 0.08},  Kind{"9", 0.08},
    Kind{"Maj9", 0.08},   Kind{"m9", 0.08},
    Kind{"7(no3)", 0.15}, Kind{"Maj7(no3)", 0.15},
};
constexpr std::array<std::string_view, 12> kRoots{"C",  "Db", "D",  "Eb", "E",  "F",
                                                  "F#", "G",  "Ab", "A",  "Bb", "B"};

struct Candidate
{
    Chord chord;
    std::bitset<12> classes;
    int third = -1; // the third's pitch class, where it has one
    int fifth = -1;
    double simpler = 0;
};

const std::vector<Candidate>& candidates()
{
    static const auto all = []
    {
        std::vector<Candidate> result;
        for (int root = 0; root < 12; ++root)
        {
            for (const auto& kind : kKinds)
            {
                const auto chord = parseChord(std::string{kRoots[static_cast<std::size_t>(root)]} +
                                              std::string{kind.name});
                Candidate candidate;
                candidate.chord = *chord;
                candidate.simpler = kind.simpler;
                candidate.classes.set(static_cast<std::size_t>(root));
                for (const int above : chord->above)
                {
                    const int pitchClass = (root + above) % 12;
                    candidate.classes.set(static_cast<std::size_t>(pitchClass));
                    if (above == 3 || above == 4)
                        candidate.third = pitchClass;
                    if (above >= 6 && above <= 8)
                        candidate.fifth = pitchClass;
                }
                result.push_back(std::move(candidate));
            }
        }
        return result;
    }();
    return all;
}

struct PlayedNote
{
    Tick start = 0;
    Tick end = 0;   // as played
    Tick pedal = 0; // held on by the pedal until, where that's later
    int pitch = 0;
    double loud = 1;   // its velocity, a hundred being 1
    bool tune = false; // struck alone over notes sounding, as a tune's
};

// What sounds in one half beat.
struct Heard
{
    std::array<double, 12> weight{}; // each pitch class's share, adding up to 1
    double total = 0;
    int bass = -1;
    // The notes struck in it, and the lowest of them where it's the lowest sounding and lasts half
    // a beat or more, as a new bass.
    std::bitset<12> struck;
    int struckNotes = 0;
    int newBass = -1;
};

Heard hear(std::span<const PlayedNote> notes, Tick from, Tick to, const ChordScoring& weights)
{
    Heard heard;
    const double length = static_cast<double>(to - from);
    int lowest = 128;
    int lowestPlayed = 128;
    for (const auto& note : notes)
    {
        if (note.start >= to || std::max(note.end, note.pedal) <= from)
            continue;
        lowest = std::min(lowest, note.pitch);
        if (note.end > from)
            lowestPlayed = std::min(lowestPlayed, note.pitch);
    }
    for (const auto& note : notes)
    {
        if (note.start >= to || std::max(note.end, note.pedal) <= from)
            continue;
        const auto part = [&](Tick start, Tick end)
        {
            return static_cast<double>(
                       std::max<Tick>(std::min(end, to) - std::max(start, from), 0)) /
                   length;
        };
        double weight = part(note.start, note.end) + weights.pedalled * part(note.end, note.pedal);
        weight *= note.loud;
        const bool struck = note.start >= from;
        if (struck)
        {
            weight *= weights.struck;
            heard.struck.set(static_cast<std::size_t>(note.pitch % 12));
            ++heard.struckNotes;
            if (note.pitch == lowest && note.end - note.start >= to - from)
                heard.newBass = note.pitch % 12;
        }
        if (note.tune)
            weight *= weights.tune;
        heard.weight[static_cast<std::size_t>(note.pitch % 12)] += weight;
        heard.total += weight;
    }
    if (heard.total > 0)
    {
        for (auto& weight : heard.weight)
            weight /= heard.total;
        heard.bass = (lowestPlayed < 128 ? lowestPlayed : lowest) % 12;
    }
    return heard;
}

ChordScore score(const Candidate& candidate, const Heard& heard, const ChordScoring& weights)
{
    ChordScore result{.chord = candidate.chord};
    int tones = 0;
    for (std::size_t pitchClass = 0; pitchClass < 12; ++pitchClass)
    {
        const double weight = heard.weight[pitchClass];
        if (!candidate.classes.test(pitchClass))
        {
            result.extra -= weights.extra * weight;
            continue;
        }
        result.present += weight;
        if (weight >= weights.sounding)
        {
            ++tones;
            continue;
        }
        const int pc = static_cast<int>(pitchClass);
        result.missing -= pc == candidate.chord.root ? weights.missingRoot
                          : pc == candidate.third    ? weights.missingThird
                          : pc == candidate.fifth    ? weights.missingFifth
                                                     : weights.missingOther;
    }
    if (tones < 3)
        result.missing -= weights.tooFew;
    if (heard.bass == candidate.chord.root)
        result.bass = weights.bassRoot;
    else if (heard.bass >= 0 && !candidate.classes.test(static_cast<std::size_t>(heard.bass)))
        result.bass = -weights.bassForeign;
    result.simpler = -candidate.simpler;
    result.total = result.present + result.extra + result.missing + result.bass + result.simpler;
    return result;
}

std::vector<PlayedNote> heldNotes(const EventList& events, const MeterMap& meter,
                                  std::span<const PedalRegion> pedals)
{
    std::vector<PlayedNote> notes;
    for (const auto& event : events.all())
    {
        const auto* note = std::get_if<Note>(&event.data);
        if (note == nullptr || event.muted)
            continue;
        // Counted from the nearest half beat where it's played fractionally off it, as a
        // downbeat's notes often are a little early.
        const auto beat = meter.signatureAt(event.tick).beatLength().toTicks(meter.ppqn());
        const auto half = std::max<Tick>(beat / 2, 1);
        const auto off = meter.toBarBeatTick(event.tick).tick % half;
        const Tick start = off <= beat / 8          ? event.tick - off
                           : half - off <= beat / 8 ? event.tick + half - off
                                                    : event.tick;
        PlayedNote sounding{.start = start,
                            .end = std::max(event.tick + note->duration, start + 1),
                            .pitch = note->pitch,
                            .loud = note->velocity / 100.0};
        sounding.pedal = sounding.end;
        for (const auto& region : pedals)
            if (region.start <= sounding.end && sounding.end < region.end)
                sounding.pedal = region.end;
        notes.push_back(sounding);
    }
    // Struck together, as chordwindow takes it at its least: within a sixty-fourth.
    const Tick together = meter.ppqn().quarter() / 16;
    for (auto& note : notes)
    {
        bool alone = true;
        bool over = false;
        bool top = true;
        for (const auto& other : notes)
        {
            if (&other == &note)
                continue;
            if (std::abs(other.start - note.start) <= together)
                alone = false;
            else if (other.start < note.start && std::max(other.end, other.pedal) > note.start)
            {
                over = over || other.pitch < note.pitch;
                top = top && other.pitch < note.pitch;
            }
        }
        note.tune = alone && over && top;
    }
    return notes;
}

} // namespace

std::optional<ChordScoring> chordScoringFrom(std::string_view text, ChordScoring weights)
{
    static constexpr std::array<std::pair<std::string_view, double ChordScoring::*>, 16> kNamed{{
        {"struck", &ChordScoring::struck},
        {"pedalled", &ChordScoring::pedalled},
        {"tune", &ChordScoring::tune},
        {"extra", &ChordScoring::extra},
        {"missingRoot", &ChordScoring::missingRoot},
        {"missingThird", &ChordScoring::missingThird},
        {"missingFifth", &ChordScoring::missingFifth},
        {"missingOther", &ChordScoring::missingOther},
        {"bassRoot", &ChordScoring::bassRoot},
        {"bassForeign", &ChordScoring::bassForeign},
        {"tooFew", &ChordScoring::tooFew},
        {"none", &ChordScoring::none},
        {"changeOnBar", &ChordScoring::changeOnBar},
        {"changeOnBeat", &ChordScoring::changeOnBeat},
        {"changeOffBeat", &ChordScoring::changeOffBeat},
        {"sounding", &ChordScoring::sounding},
    }};
    while (!text.empty())
    {
        const auto comma = text.find(',');
        const auto part = text.substr(0, comma);
        text = comma == std::string_view::npos ? std::string_view{} : text.substr(comma + 1);
        const auto equals = part.find('=');
        if (equals == std::string_view::npos)
            return std::nullopt;
        const auto named =
            std::ranges::find(kNamed, part.substr(0, equals),
                              &std::pair<std::string_view, double ChordScoring::*>::first);
        if (named == kNamed.end())
            return std::nullopt;
        const std::string value{part.substr(equals + 1)};
        char* end = nullptr;
        const double number = std::strtod(value.c_str(), &end);
        if (value.empty() || end != value.c_str() + value.size())
            return std::nullopt;
        weights.*(named->second) = number;
    }
    return weights;
}

ScoredChords scoreTrackChords(const Song& song, TrackId id, const ChordScoring& weights)
{
    ScoredChords result;
    const auto* track = song.track(id);
    if (track == nullptr || track->percussion)
        return result;
    const auto& events = song.events(id);
    const auto pedals = pedalRegions(events, kSustain, song.end());
    const auto& meter = song.meter(id);
    const auto notes = heldNotes(events, meter, pedals);
    if (notes.empty())
        return result;
    Tick last = 0;
    for (const auto& note : notes)
        last = std::max({last, note.end, note.pedal});

    // The half beats, from the first bar with a note.
    const auto& all = candidates();
    const auto first = std::ranges::min(notes, {}, &PlayedNote::start).start;
    std::vector<Heard> heard;
    for (Tick at = meter.barStart(meter.toBarBeatTick(first).bar); at < last;)
    {
        const auto beat = meter.signatureAt(at).beatLength().toTicks(song.ppqn());
        const auto place = meter.toBarBeatTick(at);
        const Tick end = at + std::max<Tick>(beat / 2, 1);
        ScoredSlice slice;
        slice.start = at;
        slice.end = end;
        slice.change = place.tick == 0 && place.beat == 1 ? weights.changeOnBar
                       : place.tick == 0                  ? weights.changeOnBeat
                                                          : weights.changeOffBeat;
        result.slices.push_back(std::move(slice));
        heard.push_back(hear(notes, at, end, weights));
        at = end;
    }

    // The best path: with changing chord costing the same whichever two, each chord's best is the
    // better of carrying it on and changing to it from the best of all.
    const std::size_t count = all.size() + 1; // the last is no chord
    const std::size_t slices = result.slices.size();
    std::vector<std::vector<double>> best(slices, std::vector<double>(count));
    std::vector<std::vector<bool>> carried(slices, std::vector<bool>(count));
    std::vector<std::size_t> leader(slices);
    for (std::size_t s = 0; s < slices; ++s)
    {
        std::vector<ChordScore> scores;
        scores.reserve(all.size());
        for (const auto& candidate : all)
            scores.push_back(score(candidate, heard[s], weights));
        const bool silent = heard[s].total == 0;
        for (std::size_t k = 0; k < count; ++k)
        {
            const double here = silent           ? (k + 1 == count ? 0.0 : -1.0)
                                : k < all.size() ? scores[k].total
                                                 : weights.none;
            if (s == 0)
            {
                best[s][k] = here;
                continue;
            }
            const double carry = best[s - 1][k];
            const double change = best[s - 1][leader[s - 1]] - result.slices[s].change;
            carried[s][k] = carry >= change;
            best[s][k] = here + std::max(carry, change);
        }
        leader[s] = static_cast<std::size_t>(std::ranges::max_element(best[s]) - best[s].begin());
        std::ranges::partial_sort(scores, scores.begin() + 4,
                                  [](const ChordScore& a, const ChordScore& b)
                                  { return a.total > b.total; });
        result.slices[s].best.assign(scores.begin(), scores.begin() + 4);
    }
    std::vector<std::size_t> path(slices);
    path[slices - 1] = leader[slices - 1];
    for (std::size_t s = slices - 1; s > 0; --s)
        path[s - 1] = carried[s][path[s]] ? path[s] : leader[s - 1];

    // The chords along it, each named over the lowest note where it starts, where that's one of
    // its own. One carried on starts a new block where it's voiced anew, as the rules have it: over
    // a new bass struck under it, or struck again with other notes among three or more.
    int blockBass = -1;
    std::bitset<12> blockStruck;
    for (std::size_t s = 0; s < slices; ++s)
    {
        auto& slice = result.slices[s];
        slice.changed = s == 0 || path[s] != path[s - 1];
        if (path[s] + 1 == count)
            continue;
        slice.taken = all[path[s]].chord;
        const auto& candidate = all[path[s]];
        const auto& here = heard[s];
        const bool newBass = here.newBass >= 0 && here.newBass != blockBass &&
                             candidate.classes.test(static_cast<std::size_t>(here.newBass));
        const bool anew = here.struckNotes >= 3 && here.struck != blockStruck;
        if (!slice.changed && !result.chords.empty() && result.chords.back().end == slice.start &&
            !newBass && !anew)
        {
            result.chords.back().end = slice.end;
            continue;
        }
        auto chord = candidate.chord;
        const int bass = newBass ? here.newBass : here.bass;
        if (bass >= 0 && bass != chord.root)
            if (auto over = overBass(chord, bass))
                chord = std::move(*over);
        blockBass = bass;
        blockStruck = here.struck;
        result.chords.push_back({slice.start, slice.end, std::move(chord)});
    }
    return result;
}

} // namespace modal::core
