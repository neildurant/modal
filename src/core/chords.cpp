// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <cctype>
#include <cstddef>
#include <iterator>
#include <set>
#include <utility>

namespace modal::core
{

namespace
{

constexpr std::array<std::string_view, 12> kNames{"C",  "Db", "D",  "Eb", "E",  "F",
                                                  "F#", "G",  "Ab", "A",  "Bb", "B"};
constexpr int kHighest = 24; // semitones above a root: two octaves, a fifteenth

constexpr std::string_view kLetters = "CDEFGAB";
constexpr int kOctave = 12;
constexpr std::array<int, 7> kNaturals{0, 2, 4, 5, 7, 9, 11};

std::vector<std::string_view> words(std::string_view text)
{
    std::vector<std::string_view> result;
    while (true)
    {
        const auto start = text.find_first_not_of(' ');
        if (start == std::string_view::npos)
        {
            return result;
        }
        text.remove_prefix(start);
        const auto size = std::min(text.find(' '), text.size());
        result.push_back(text.substr(0, size));
        text.remove_prefix(size);
    }
}

std::string lowered(std::string_view text)
{
    std::string result{text};
    for (char& c : result)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return result;
}

// The semitones above the root of a degree, 1 to 15 after any flats or sharps: b7 is 10, #11 18.
std::optional<int> degreeSemitones(std::string_view text)
{
    int semitones = 0;
    while (!text.empty() && (text[0] == 'b' || text[0] == '#'))
    {
        semitones += text[0] == '#' ? 1 : -1;
        text.remove_prefix(1);
    }
    if (text.empty() || text.size() > 2 ||
        !std::ranges::all_of(text, [](char c) { return c >= '0' && c <= '9'; }))
    {
        return std::nullopt;
    }
    int degree = 0;
    for (const char c : text)
    {
        degree = degree * 10 + (c - '0');
    }
    if (degree < 1 || degree > 15)
    {
        return std::nullopt;
    }
    return semitones + kNaturals[static_cast<std::size_t>((degree - 1) % 7)] +
           (degree - 1) / 7 * 12;
}

// The notes above the root of a chord written as degrees, 1 3 5 b7, from 1 and rising.
std::optional<std::vector<int>> parseNotes(std::string_view text)
{
    const auto degrees = words(text);
    if (degrees.size() < 2 || degrees[0] != "1")
    {
        return std::nullopt;
    }
    std::vector<int> above;
    for (std::size_t i = 1; i < degrees.size(); ++i)
    {
        const auto semitones = degreeSemitones(degrees[i]);
        if (!semitones || *semitones <= (above.empty() ? 0 : above.back()) || *semitones > kHighest)
        {
            return std::nullopt;
        }
        above.push_back(*semitones);
    }
    return above;
}

// A degree's name by its semitones above the root, from 0 to kHighest.
std::string_view degreeName(int semitones)
{
    constexpr std::array<std::string_view, kHighest + 1> kDegrees{
        "1",  "b2", "2",  "b3", "3",  "4",   "b5", "5",   "b6", "6",   "b7", "7", "8",
        "b9", "9",  "#9", "10", "11", "#11", "12", "b13", "13", "b14", "14", "15"};
    return kDegrees[static_cast<std::size_t>(semitones)];
}

std::string notesText(std::span<const int> above)
{
    std::string text{degreeName(0)};
    for (const int semitones : above)
    {
        text += " ";
        text += degreeName(semitones);
    }
    return text;
}

// Pitch classes; a chord's counted from its root, its 0 among them.
using Classes = std::bitset<12>;

Classes classesOf(std::span<const int> above)
{
    Classes classes{1};
    for (const int semitones : above)
    {
        classes.set(static_cast<std::size_t>(semitones % 12));
    }
    return classes;
}

// Whether a chord has a note in two octaves, which no standard name says.
bool doubles(std::span<const int> above)
{
    return classesOf(above).count() < above.size() + 1;
}

const OwnChord* ownFor(std::span<const int> above, OwnChords own)
{
    const auto found = std::ranges::find_if(own, [&](const OwnChord& each)
                                            { return std::ranges::equal(each.above, above); });
    return found == own.end() ? nullptr : &*found;
}

// The standard names, the one table that chords are shown, read and found by.
struct Quality
{
    std::string_view name;
    std::vector<int> above;
    Classes classes;
    std::vector<std::string_view> aliases; // only read
    bool finds;                            // whether it's one that notes played are named as
    bool thirdless; // a seventh without its third, found only as a last resort
};

const std::vector<Quality>& qualities()
{
    struct Row
    {
        std::string_view name;
        std::string_view notes;
        std::string_view aliases = {};
    };
    // Those notes are named as, the commonest first, then those only written: rarer ones would
    // take the place of a commoner chord's inversion, or of a melody over one. Plain sus isn't
    // read, as it means different notes to different people.
    static constexpr std::array kFound{
        Row{"", "1 3 5", "maj major M"},
        Row{"m", "1 b3 5", "min minor mi -"},
        Row{"dim", "1 b3 b5", "° o mb5"},
        Row{"aug", "1 3 #5", "+ #5 +5"},
        Row{"sus2", "1 2 5"},
        Row{"sus4", "1 4 5"},
        Row{"6", "1 3 5 6", "maj6 M6"},
        Row{"m6", "1 b3 5 6", "min6 mi6 -6"},
        Row{"7", "1 3 5 b7", "dom7"},
        Row{"Maj7", "1 3 5 7", "maj7 ma7 M7 △7 △ Δ7 Δ"},
        Row{"m7", "1 b3 5 b7", "min7 mi7 -7"},
        Row{"mMaj7", "1 b3 5 7", "mmaj7 minmaj7 mM7 m△7 mΔ7 -△7 -Δ7 -M7"},
        Row{"m7b5", "1 b3 b5 b7", "min7b5 mi7b5 -7b5 ø7 ø"},
        Row{"dim7", "1 b3 b5 bb7", "°7 o7"},
        Row{"7sus4", "1 4 5 b7"},
        Row{"add9", "1 3 5 9", "add2"},
        Row{"madd9", "1 b3 5 9", "minadd9 madd2"},
        Row{"9", "1 3 5 b7 9"},
        Row{"Maj9", "1 3 5 7 9", "maj9 ma9 M9 △9 Δ9"},
        Row{"m9", "1 b3 5 b7 9", "min9 mi9 -9"},
        // Sevenths with no fifth, as they're often voiced.
        Row{"7", "1 3 b7"},
        Row{"Maj7", "1 3 7"},
        Row{"m7", "1 b3 b7"},
        // Named on its bass rather than as a sus4 over its seventh (agreed 23 December 2026).
        Row{"7sus4", "1 4 b7"},
        // Sevenths with no third, marked so (agreed 26 December 2026). A sixth without its third
        // isn't, as it's a minor seventh without its fifth on another root, and the ninths and
        // above without their thirds are 7sus2, 9sus4 and the like.
        Row{"7(no3)", "1 5 b7", "7no3"},
        Row{"Maj7(no3)", "1 5 7", "Maj7no3 maj7no3 M7no3"},
        // As heard (agreed 27 December 2026): Db Ab C G, Melt's Rhodes bar 175.
        Row{"Maj7#11(no3)", "1 5 7 #11", "Maj7#11no3 maj7#11no3 M7#11no3"},
    };
    static constexpr std::array kWritten{
        Row{"69", "1 3 5 6 9", "6/9 6add9"},
        Row{"m69", "1 b3 5 6 9", "m6/9 min69 -69"},
        Row{"add11", "1 3 5 11", "add4"},
        Row{"madd11", "1 b3 5 11", "minadd11 madd4"},
        // Agreed 27 December 2026, F_DAWN's choir bar 164.
        Row{"m7add11", "1 b3 5 b7 11", "min7add11 mi7add11 -7add11 m7add4"},
        Row{"7sus2", "1 2 5 b7"},
        Row{"9sus4", "1 4 5 b7 9"},
        Row{"13sus4", "1 4 5 b7 9 13"},
        Row{"7b5", "1 3 b5 b7"},
        Row{"7#5", "1 3 #5 b7", "aug7 +7 7+"},
        Row{"Maj7b5", "1 3 b5 7", "maj7b5 M7b5"},
        Row{"Maj7#5", "1 3 #5 7", "maj7#5 M7#5 augMaj7 +Maj7"},
        Row{"7b9", "1 3 5 b7 b9"},
        Row{"7#9", "1 3 5 b7 #9"},
        Row{"7#11", "1 3 5 b7 #11"},
        Row{"7b13", "1 3 5 b7 b13"},
        Row{"mMaj9", "1 b3 5 7 9", "mmaj9 minmaj9 mM9"},
        Row{"Maj7#11", "1 3 5 7 #11", "maj7#11 M7#11"},
        Row{"9#11", "1 3 5 b7 9 #11"},
        Row{"Maj9#11", "1 3 5 7 9 #11", "maj9#11 M9#11"},
        Row{"11", "1 3 5 b7 9 11"},
        Row{"m11", "1 b3 5 b7 9 11", "min11 mi11 -11"},
        Row{"13", "1 3 5 b7 9 13"},
        Row{"Maj13", "1 3 5 7 9 13", "maj13 ma13 M13"},
        Row{"m13", "1 b3 5 b7 9 13", "min13 mi13 -13"},
        // Agreed 20 December 2026.
        Row{"9#5", "1 3 #5 b7 9", "aug9 +9"},
        Row{"9b5", "1 3 b5 b7 9"},
        Row{"7b9#5", "1 3 #5 b7 b9", "7#5b9 7b9b13"},
        Row{"7b9b5", "1 3 b5 b7 b9", "7b5b9"},
        Row{"7#9#5", "1 3 #5 b7 #9", "7#5#9 7#9b13"},
        Row{"7#9b5", "1 3 b5 b7 #9", "7b5#9"},
        Row{"13b9", "1 3 5 b7 b9 13"},
        Row{"13#11", "1 3 5 b7 9 #11 13"},
        Row{"7sus4b9", "1 4 5 b7 b9", "7b9sus4"},
        Row{"m7#5", "1 b3 #5 b7", "min7#5 mi7#5 -7#5"},
        Row{"Maj9#5", "1 3 #5 7 9", "maj9#5 M9#5"},
    };
    static const auto kAll = []
    {
        std::vector<Quality> all;
        const auto add = [&](std::span<const Row> rows, bool finds)
        {
            for (const auto& row : rows)
            {
                auto above = parseNotes(row.notes).value();
                const auto classes = classesOf(above);
                all.push_back({row.name, std::move(above), classes, words(row.aliases), finds,
                               row.name.ends_with("(no3)")});
            }
        };
        add(kFound, true);
        add(kWritten, false);
        return all;
    }();
    return kAll;
}

// An altered dominant's name, and what it always plays above its root, the 3 and the b7.
constexpr std::string_view kAltered = "7alt";
constexpr std::array<int, 2> kAlteredCore{4, 10};
constexpr std::array<std::string_view, 4> kUsualTensions{"#9 b13", "b9 b13", "b9 #11", "#9 #11"};

// An altered dominant's notes above its root, with tensions as degrees, b9 #5 or b9,#5.
std::optional<std::vector<int>> alteredNotes(std::string_view tensions)
{
    std::string spaced{tensions};
    std::ranges::replace(spaced, ',', ' ');
    std::vector<int> above(kAlteredCore.begin(), kAlteredCore.end());
    auto classes = classesOf(above);
    const auto degrees = words(spaced);
    if (degrees.empty())
    {
        return std::nullopt;
    }
    for (const auto degree : degrees)
    {
        constexpr std::array<std::string_view, 6> kTensions{"b5", "#5", "b9", "#9", "#11", "b13"};
        if (std::ranges::find(kTensions, degree) == kTensions.end())
        {
            return std::nullopt;
        }
        const int semitones = degreeSemitones(degree).value();
        const auto at = static_cast<std::size_t>(semitones % 12);
        if (classes[at])
        {
            return std::nullopt; // the same note twice, as b5 and #11
        }
        classes.set(at);
        above.push_back(semitones);
    }
    std::ranges::sort(above);
    return above;
}

// The notes above the root of an altered dominant as typed after it, 7alt, alt or 7alt(b9 b13);
// none if it isn't one.
std::optional<std::vector<int>> readAltered(std::string_view text)
{
    const auto lower = lowered(text);
    const std::size_t name = lower.starts_with(kAltered) ? kAltered.size()
                             : lower.starts_with("alt")  ? 3
                                                         : 0;
    if (name == 0)
    {
        return std::nullopt;
    }
    text.remove_prefix(name);
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    if (text.empty())
    {
        return alteredNotes(kUsualTensions.front());
    }
    if (text.size() > 2 && text.front() == '(' && text.back() == ')')
    {
        text = text.substr(1, text.size() - 2);
    }
    return alteredNotes(text);
}

const Quality* readQuality(std::string_view text)
{
    const auto find = [](std::string_view wanted, const auto& same) -> const Quality*
    {
        for (const auto& quality : qualities())
        {
            if (same(quality.name, wanted) ||
                std::ranges::any_of(quality.aliases,
                                    [&](std::string_view alias) { return same(alias, wanted); }))
            {
                return &quality;
            }
        }
        return nullptr;
    };
    const auto exactly = [](std::string_view a, std::string_view b) { return a == b; };
    if (const auto* match = find(text, exactly))
    {
        return match;
    }
    // Without brackets, 7(b9), and then in either case, but for an M, which isn't m.
    std::string plain;
    std::ranges::copy_if(text, std::back_inserter(plain),
                         [](char c) { return c != '(' && c != ')' && c != ' '; });
    if (plain.empty())
    {
        return nullptr;
    }
    // An altered degree after a number written with - and +, m7-5 for m7b5 and 7+5 for 7#5, as
    // lead sheets also write them (asked for on trial, 14 December 2026). A - or + first is
    // minor or augmented, as in -7 and +7, so only one after a digit is read this way.
    for (std::size_t i = 1; i + 1 < plain.size(); ++i)
    {
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        if ((plain[i] == '-' || plain[i] == '+') && digit(plain[i - 1]) && digit(plain[i + 1]))
        {
            plain[i] = plain[i] == '-' ? 'b' : '#';
        }
    }
    if (const auto* match = find(plain, exactly))
    {
        return match;
    }
    const auto lower = lowered(plain);
    if (plain[0] == 'M' && !lower.starts_with("maj") && !lower.starts_with("min"))
    {
        return nullptr;
    }
    return find(lower, [](std::string_view a, std::string_view b) { return lowered(a) == b; });
}

// A note's name at the start of text, as C, eb or F#, with a capital, taken off text.
std::optional<std::string> takeNote(std::string_view& text)
{
    const std::size_t size = text.size() > 1 && (text[1] == '#' || text[1] == 'b') ? 2 : 1;
    if (text.empty() || !parsePitchClass(text.substr(0, size)))
    {
        return std::nullopt;
    }
    std::string name{text.substr(0, size)};
    name[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(name[0])));
    text.remove_prefix(size);
    return name;
}

// How a chord's own note is spelled above its root: the third of E as G#. None if it isn't one of
// the chord's, or would need a double sharp or flat.
std::optional<std::string> chordToneName(const Chord& chord, std::string_view rootName, int note)
{
    const int step = (note - chord.root + 12) % 12;
    const auto classes = classesOf(chord.above);
    if (!classes[static_cast<std::size_t>(step)])
    {
        return std::nullopt;
    }
    // The letters above the root's: three semitones a minor third, or with a major one a #9; six a
    // flat fifth, or with a fifth a #11; and eight a b13, or without a fifth a sharp one.
    constexpr std::array<std::size_t, 12> kSteps{0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
    // An altered dominant's, which has no fifth to tell them by, are as its tensions say.
    const auto holds = [&](int semitones)
    { return chord.altered && std::ranges::find(chord.above, semitones) != chord.above.end(); };
    const auto letters = step == 3 && classes[4]                  ? std::size_t{1}
                         : step == 6 && (classes[7] || holds(18)) ? std::size_t{3}
                         : step == 8 && !classes[7] && !holds(20)
                             ? std::size_t{4}
                             : kSteps[static_cast<std::size_t>(step)];
    const auto letter = (kLetters.find(rootName[0]) + letters) % kLetters.size();
    const int accidental = (note - kNaturals[letter] + 18) % 12 - 6;
    if (accidental < -1 || accidental > 1)
    {
        return std::nullopt;
    }
    return std::string{kLetters[letter]} + (accidental > 0 ? "#" : accidental < 0 ? "b" : "");
}

Chord makeChord(std::string rootName, std::vector<int> above,
                const std::optional<std::string>& bassName, bool altered = false)
{
    Chord chord;
    chord.altered = altered;
    chord.root = parsePitchClass(rootName).value();
    chord.rootName = std::move(rootName);
    chord.above = std::move(above);
    chord.bass = bassName ? parsePitchClass(*bassName).value() : chord.root;
    chord.bassName = chordToneName(chord, chord.rootName, chord.bass)
                         .value_or(bassName.value_or(chord.rootName));
    return chord;
}

std::string withBass(const std::string& name, const Chord& chord, const std::string& bassName)
{
    return chord.bass == chord.root ? name : name + "/" + bassName;
}

// One of the user's own chords, its root lowest, or else inverted, whose notes are exactly these,
// rising; those with an 8 or those without.
std::optional<Chord> ownChordOf(std::span<const int> pitches, OwnChords own, bool inverted,
                                bool octaves)
{
    const auto fromLowest = [&](int pitch) { return pitch - pitches.front(); };
    const auto lowest = static_cast<std::size_t>(pitches.front() % 12);
    for (const auto& each : own)
    {
        const bool octave = std::ranges::find(each.above, kOctave) != each.above.end();
        if (octave != octaves || each.above.size() + 1 != pitches.size() ||
            (inverted && pitches.size() < 3))
        {
            continue;
        }
        if (!inverted)
        {
            if (std::ranges::equal(each.above, pitches.subspan(1), {}, {}, fromLowest))
            {
                return makeChord(std::string{kNames[lowest]}, each.above, std::nullopt);
            }
            continue;
        }
        for (const int bass : each.above)
        {
            if (bass % kOctave == 0)
            {
                continue;
            }
            const auto root = static_cast<std::size_t>(((pitches.front() - bass) % 12 + 12) % 12);
            auto chord =
                makeChord(std::string{kNames[root]}, each.above, std::string{kNames[lowest]});
            const auto stacked = stackedChord(chord);
            if (std::ranges::equal(
                    stacked, pitches, {}, [&](int pitch) { return pitch - stacked.front(); },
                    fromLowest))
            {
                return chord;
            }
        }
    }
    return std::nullopt;
}

// Where a seventh without its third can be found: nowhere, on the bass alone, or on any root.
enum class Thirdless
{
    none,
    onBass,
    any,
};

// The chord those notes make over that bass, the rarer ones as well, or only on the bass.
std::optional<Chord> chordOf(Classes classes, int bass, bool rarer = false, bool onBass = false,
                             Thirdless thirdless = Thirdless::none, bool fourthInverted = false)
{
    if (classes.count() < 3)
    {
        return std::nullopt;
    }
    // Roots from the bass up, so the bass is tried first.
    for (int step = 0; step < (onBass ? 1 : 12); ++step)
    {
        const int root = (bass + step) % 12;
        if (!classes[static_cast<std::size_t>(root)])
        {
            continue;
        }
        Classes above;
        for (int pc = 0; pc < 12; ++pc)
        {
            if (classes[static_cast<std::size_t>(pc)])
            {
                above.set(static_cast<std::size_t>((pc - root + 12) % 12));
            }
        }
        for (const auto& quality : qualities())
        {
            // A rarer one on another root could hide a plain chord with a note over it, C with an
            // Ab as AbMaj7#5/C; but a seventh with its fifth altered has no plain chord in it, and
            // a chord with its fourth added may be named inverted where the caller knows its top
            // note is no tune's.
            const bool allowed =
                quality.finds != rarer && (quality.name != "m7add11" || fourthInverted) &&
                (!quality.thirdless || thirdless == Thirdless::any ||
                 (thirdless == Thirdless::onBass && step == 0)) &&
                (!rarer || step == 0 || quality.name == "7#5" || quality.name == "7b5" ||
                 (fourthInverted && (quality.name == "add11" || quality.name == "madd11" ||
                                     quality.name == "m7add11")));
            if (allowed && quality.classes == above)
            {
                return makeChord(std::string{kNames[static_cast<std::size_t>(root)]}, quality.above,
                                 std::string{kNames[static_cast<std::size_t>(bass)]});
            }
        }
    }
    return std::nullopt;
}

} // namespace

Chord transposedChord(const Chord& chord, int semitones)
{
    const auto moved = [&](int pitchClass) { return ((pitchClass + semitones) % 12 + 12) % 12; };
    const auto root = moved(chord.root);
    const auto bass = moved(chord.bass);
    return makeChord(std::string{kNames[static_cast<std::size_t>(root)]}, chord.above,
                     bass == root
                         ? std::nullopt
                         : std::optional{std::string{kNames[static_cast<std::size_t>(bass)]}},
                     chord.altered);
}

namespace
{

// A chord with each of its notes, from the root in one octave, moved as moved() moves a pitch,
// and named again, its root and bass spelled in the key it's moved into; an altered dominant's
// root alone, its quality kept, as moving its notes would undo its alterations.
template <typename Moved>
Chord movedChord(const Chord& chord, const Key& key, const Moved& moved, OwnChords own)
{
    const int root = 60 + chord.root;
    const int newRoot = moved(root);
    if (chord.altered)
    {
        // As it is on its new root, a bass that's one of its notes with it.
        const auto rootClass = ((newRoot % 12) + 12) % 12;
        const auto bassStep = (chord.bass - chord.root + 12) % 12;
        const auto bassClass = classesOf(chord.above)[static_cast<std::size_t>(bassStep)]
                                   ? (rootClass + bassStep) % 12
                                   : ((moved(60 + chord.bass) % 12) + 12) % 12;
        return makeChord(pitchClassName(rootClass, &key), chord.above,
                         bassClass == rootClass ? std::nullopt
                                                : std::optional{pitchClassName(bassClass, &key)},
                         true);
    }
    std::vector<int> intervals;
    for (const int interval : chord.above)
    {
        int to = moved(root + interval) - newRoot;
        while (to <= 0)
            to += 12;
        while (to > kHighest)
            to -= 12;
        intervals.push_back(to);
    }
    const auto named = std::ranges::find(qualities(), classesOf(intervals), &Quality::classes);
    // As moved where that's a name of the user's own, or has a note in two octaves, which a
    // standard name would lose.
    std::ranges::sort(intervals);
    const bool rising = std::ranges::adjacent_find(intervals) == intervals.end();
    const bool exact = rising && (ownFor(intervals, own) != nullptr ||
                                  (named != qualities().end() && doubles(intervals)));
    auto above = named != qualities().end() ? named->above : chord.above;
    if (exact)
    {
        above = std::move(intervals);
    }
    const auto rootClass = ((newRoot % 12) + 12) % 12;
    std::optional<std::string> bass;
    if (chord.bass != chord.root)
    {
        const auto bassClass = ((moved(60 + chord.bass) % 12) + 12) % 12;
        if (bassClass != rootClass)
            bass = pitchClassName(bassClass, &key);
    }
    return makeChord(pitchClassName(rootClass, &key), std::move(above), bass);
}

} // namespace

Chord transposedChordInKey(const Chord& chord, const Key& key, int degrees, OwnChords own)
{
    return movedChord(
        chord, key,
        [&](int pitch)
        {
            const auto place = key.place(pitch);
            return key.pitchOf(place.degree + degrees) + place.above;
        },
        own);
}

Chord chordInMode(const Chord& chord, const Key& from, const Key& to, OwnChords own)
{
    return movedChord(chord, to, [&](int pitch) { return pitchInMode(pitch, from, to); }, own);
}

std::variant<OwnChord, std::string> parseOwnChord(std::string_view name, std::string_view degrees)
{
    if (name.empty() || name.front() == 'b' || name.front() == '#' ||
        name.find_first_of("/() ") != std::string_view::npos)
    {
        return "a chord's name is what follows its root, as 8 or m34, not starting with b or # "
               "nor with a slash or brackets in it";
    }
    auto above = parseNotes(degrees);
    if (!above)
    {
        return "a chord's notes are degrees from 1 up, rising, as 1 3 5 8 or 1 4 b7";
    }
    return OwnChord{std::string{name}, std::move(*above)};
}

bool hasOctave(const Chord& chord)
{
    return std::ranges::find(chord.above, kOctave) != chord.above.end();
}

std::vector<int> stackedChord(const Chord& chord)
{
    std::vector<int> pitches{chord.root};
    for (const int above : chord.above)
    {
        pitches.push_back(chord.root + above);
    }
    const auto isBass = [&](int pitch) { return (pitch - chord.bass) % 12 == 0; };
    if (std::ranges::none_of(pitches, isBass))
    {
        pitches.insert(pitches.begin(),
                       chord.root - kOctave + ((chord.bass - chord.root) % 12 + 12) % 12);
        return pitches;
    }
    if (isBass(chord.root))
    {
        return pitches;
    }
    // Inverted up until the bass is lowest, an 8 left out and put back over it.
    const bool octave = hasOctave(chord);
    if (octave)
    {
        std::erase(pitches, chord.root + kOctave);
    }
    while (!isBass(pitches.front()))
    {
        int moved = pitches.front();
        pitches.erase(pitches.begin());
        while (moved <= pitches.back())
        {
            moved += kOctave;
        }
        pitches.push_back(moved);
    }
    if (octave)
    {
        const int eighth = pitches.front() + kOctave;
        const auto at = std::ranges::lower_bound(pitches, eighth);
        if (at == pitches.end() || *at != eighth)
        {
            pitches.insert(at, eighth);
        }
    }
    return pitches;
}

std::optional<Chord> parseChord(std::string_view text, OwnChords own)
{
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ')
    {
        text.remove_suffix(1);
    }
    auto root = takeNote(text);
    if (!root)
    {
        return std::nullopt;
    }
    // A bass note after the last slash, unless it's the one in 6/9.
    std::optional<std::string> bass;
    if (const auto slash = text.rfind('/'); slash != std::string_view::npos)
    {
        auto after = text.substr(slash + 1);
        if (auto note = takeNote(after); note && after.empty())
        {
            bass = std::move(note);
            text = text.substr(0, slash);
        }
    }
    if (text.size() > 2 && text.front() == '(' && text.back() == ')')
    {
        if (auto above = parseNotes(text.substr(1, text.size() - 2)))
        {
            return makeChord(std::move(*root), std::move(*above), bass);
        }
    }
    if (const auto named = std::ranges::find(own, text, &OwnChord::name); named != own.end())
    {
        return makeChord(std::move(*root), named->above, bass);
    }
    if (auto above = readAltered(text))
    {
        return makeChord(std::move(*root), std::move(*above), bass, true);
    }
    const auto* quality = readQuality(text);
    if (quality == nullptr)
    {
        return std::nullopt;
    }
    return makeChord(std::move(*root), quality->above, bass);
}

std::span<const std::string_view> usualTensions()
{
    return kUsualTensions;
}

std::string tensionsText(const Chord& chord)
{
    if (!chord.altered)
    {
        return {};
    }
    std::vector<int> tensions;
    std::ranges::copy_if(
        chord.above, std::back_inserter(tensions), [](int semitones)
        { return std::ranges::find(kAlteredCore, semitones) == kAlteredCore.end(); });
    std::string text;
    for (const int semitones : tensions)
    {
        // The sharp fifth is a b6 where a chord is written as its notes.
        text +=
            (text.empty() ? "" : " ") + std::string{semitones == 8 ? "#5" : degreeName(semitones)};
    }
    return text;
}

std::optional<Chord> overBass(const Chord& chord, int bass)
{
    if (bass == chord.root)
    {
        auto result = chord;
        result.bass = chord.root;
        result.bassName = chord.rootName;
        return result;
    }
    auto name = chordToneName(chord, chord.rootName, bass);
    if (!name)
    {
        return std::nullopt;
    }
    auto result = chord;
    result.bass = bass;
    result.bassName = std::move(*name);
    return result;
}

std::optional<Chord> withTensions(const Chord& chord, std::string_view tensions)
{
    auto above = chord.altered ? alteredNotes(tensions) : std::nullopt;
    if (!above)
    {
        return std::nullopt;
    }
    return makeChord(chord.rootName, std::move(*above),
                     chord.bass == chord.root ? std::nullopt : std::optional{chord.bassName}, true);
}

bool isNoChord(std::string_view text)
{
    const auto wanted = lowered(text);
    return wanted == "n.c." || wanted == "n.c" || wanted == "nc";
}

namespace
{

// An altered dominant's tensions in brackets, to follow its name; nothing for the default.
std::string writtenTensions(const Chord& chord)
{
    const auto tensions = tensionsText(chord);
    return tensions == kUsualTensions.front() ? std::string{} : "(" + tensions + ")";
}

} // namespace

std::string typedChord(const Chord& chord, const Key* key, OwnChords own)
{
    auto text = chordText(chord, key, own);
    if (chord.altered)
    {
        text.insert(text.find(kAltered) + kAltered.size(), writtenTensions(chord));
        return text;
    }
    const auto read = parseChord(text, own);
    if (!read || read->above != chord.above)
    {
        // Its name means other notes, as C does for C(1 5 10): the notes in place of it.
        const auto slash = chord.bass == chord.root ? std::string::npos : text.rfind('/');
        const auto bass = slash == std::string::npos ? std::string{} : text.substr(slash);
        const std::size_t root = text.size() > 1 && (text[1] == '#' || text[1] == 'b') ? 2 : 1;
        return text.substr(0, root) + "(" + notesText(chord.above) + ")" + bass;
    }
    return text;
}

std::string chordText(const Chord& chord, const Key* key, OwnChords own)
{
    // A root in the key as the key spells it; one outside it in a key with two flats or more as a
    // flat (agreed 26 December 2026), Gb in Eb major, where it's a chord borrowed from the minor;
    // and elsewhere as it was typed or found, Bb in C major, Eb in G major, the chords sharp keys
    // borrow from their minor being written with flats, and F# in F major, as F#dim7 leads to Gm.
    const auto flat = [&]
    {
        const auto signature = key ? keySignature(*key) : std::nullopt;
        return signature && signature->sharps <= -2;
    }();
    const auto spelled = [&](int note, const std::string& name)
    { return key && (key->holds(note + 60) || flat) ? pitchClassName(note, key) : name; };
    const auto root = spelled(chord.root, chord.rootName);
    const auto bass =
        chordToneName(chord, root, chord.bass).value_or(spelled(chord.bass, chord.bassName));
    if (chord.altered)
    {
        return withBass(root + std::string{kAltered}, chord, bass);
    }
    if (const auto* named = ownFor(chord.above, own))
    {
        return withBass(root + named->name, chord, bass);
    }
    const auto quality =
        doubles(chord.above)
            ? qualities().end()
            : std::ranges::find(qualities(), classesOf(chord.above), &Quality::classes);
    return withBass(root + (quality != qualities().end() ? std::string{quality->name}
                                                         : "(" + notesText(chord.above) + ")"),
                    chord, bass);
}

std::string writtenChord(const Chord& chord)
{
    if (chord.altered)
    {
        return withBass(chord.rootName + std::string{kAltered} + writtenTensions(chord), chord,
                        chord.bassName);
    }
    // A name two rows have, as 7, is read as the first of them.
    const auto quality = std::ranges::find(qualities(), chord.above, &Quality::above);
    const bool named = quality != qualities().end() && readQuality(quality->name) == &*quality;
    return withBass(chord.rootName +
                        (named ? std::string{quality->name} : "(" + notesText(chord.above) + ")"),
                    chord, chord.bassName);
}

namespace
{

// What a chord is looked for among besides the usual ones, each tried only where those before it
// name nothing: a seventh without its third on the bass, the user's own names inverted, and a
// seventh without its third inverted, as an uncommon chord inverted is less likely than a common
// one without its third, though not than that one inverted too.
enum class Resort
{
    none,
    thirdlessOnBass,
    inverted,
    thirdless,
};

// The chord some notes make, looking as far as resort.
std::optional<Chord> findChordAs(std::span<const std::uint8_t> pitches, bool rarer, OwnChords own,
                                 Resort resort, bool fourthInverted)
{
    const auto thirdless = resort == Resort::none        ? Thirdless::none
                           : resort == Resort::thirdless ? Thirdless::any
                                                         : Thirdless::onBass;
    if (pitches.empty())
    {
        return std::nullopt;
    }
    std::vector<std::uint8_t> sorted(pitches.begin(), pitches.end());
    std::ranges::sort(sorted);
    const auto pitchClasses = [](std::span<const std::uint8_t> notes)
    {
        Classes classes;
        for (const auto pitch : notes)
        {
            classes.set(pitch % 12);
        }
        return classes;
    };
    const int bass = sorted.front() % 12;
    // A pitch struck twice is one of the chord's notes.
    std::vector<int> exactly(sorted.begin(), sorted.end());
    const auto repeats = std::ranges::unique(exactly);
    exactly.erase(repeats.begin(), repeats.end());
    for (const auto& [inverted, octaves] :
         {std::pair{false, true}, std::pair{false, false}, std::pair{true, true}})
    {
        if (auto chord = ownChordOf(exactly, own, inverted, octaves))
        {
            return chord;
        }
    }
    // A root and its third alone, one of them in two octaves or more, is the chord without its
    // fifth, as a missing fifth changes little (agreed 23 December 2026): B D# B is B. Two
    // notes alone are too many chords to name.
    if (const auto struck = pitchClasses(sorted); exactly.size() >= 3 && struck.count() == 2)
    {
        for (int root = 0; root < 12; ++root)
        {
            const auto has = [&](int pc) { return struck.test(static_cast<std::size_t>(pc % 12)); };
            if (has(root) && (has(root + 3) || has(root + 4)))
            {
                auto classes = struck;
                classes.set(static_cast<std::size_t>((root + 7) % 12));
                return chordOf(classes, bass);
            }
        }
    }
    // A top note more than an octave over a close chord, three notes or more within an octave
    // below it, is a tune's, left out where those name a chord (agreed 25 December 2026).
    if (sorted.size() >= 4)
    {
        const int top = sorted.back();
        const int next = sorted[sorted.size() - 2];
        const std::span<const std::uint8_t> below{sorted.data(), sorted.size() - 1};
        const auto close = std::ranges::count_if(std::set<std::uint8_t>(below.begin(), below.end()),
                                                 [&](int pitch) { return next - pitch <= 12; });
        if (top - next > 12 && close >= 3)
        {
            if (auto chord = findChordAs(below, rarer, own, resort, fourthInverted))
            {
                return chord;
            }
        }
    }
    // A low note stands apart from the chord over it (agreed 23 and 24 December 2026): where three
    // notes or more over it sit within an octave, a close chord, and it's more than a fifth below
    // them; below a chord spread wider, more than an octave; or where it's played in octaves with
    // nothing between. It's then the root where it can be one, or else left out, so it never
    // gives the chord a third or a seventh, and a slash names the inversion of the notes above.
    const auto upperStart =
        std::ranges::find_if(sorted, [&](int pitch) { return pitch % 12 != bass; });
    const auto stands = [&]
    {
        if (upperStart == sorted.end())
        {
            return false;
        }
        std::set<std::uint8_t> low(sorted.begin(), upperStart);
        if (low.size() >= 2)
        {
            return true;
        }
        const std::set<std::uint8_t> close(upperStart,
                                           std::find_if(upperStart, sorted.end(), [&](int pitch)
                                                        { return pitch - *upperStart > 12; }));
        return *upperStart - *(upperStart - 1) > (close.size() >= 3 ? 7 : 12);
    };
    if (stands())
    {
        for (const bool rarerToo : {false, rarer})
        {
            if (auto chord = chordOf(pitchClasses(sorted), bass, rarerToo, true, thirdless))
            {
                return chord;
            }
        }
        // Only where three notes or more are left, as two over a bass aren't a chord.
        const std::span upper{upperStart, sorted.end()};
        if (std::set<std::uint8_t>(upper.begin(), upper.end()).size() >= 3)
        {
            if (auto chord = findChordAs(upper, rarer, own, resort, fourthInverted))
            {
                return chord;
            }
        }
    }
    if (auto chord = chordOf(pitchClasses(sorted), bass, false, false, thirdless))
    {
        return chord;
    }
    if (rarer)
    {
        // An altered dominant on its root with the usual tensions comes before 7b9#5 and the
        // others with the same notes, whose fifth is in the octave below its b13 or #11.
        for (const auto tensions : kUsualTensions)
        {
            auto above = alteredNotes(tensions).value();
            Classes classes;
            for (int pc = 0; pc < 12; ++pc)
            {
                classes[static_cast<std::size_t>((bass + pc) % 12)] =
                    classesOf(above)[static_cast<std::size_t>(pc)];
            }
            if (classes == pitchClasses(sorted))
            {
                return makeChord(std::string{kNames[static_cast<std::size_t>(bass)]},
                                 std::move(above), std::nullopt, true);
            }
        }
        if (auto chord =
                chordOf(pitchClasses(sorted), bass, true, false, Thirdless::none, fourthInverted))
        {
            return chord;
        }
    }
    if (resort >= Resort::inverted)
    {
        if (auto chord = ownChordOf(exactly, own, true, false))
        {
            return chord;
        }
    }
    // A melody note over a chord: the chord without it, if that changes what's there.
    const std::span<const std::uint8_t> below{sorted.data(), sorted.size() - 1};
    if (below.size() >= 3 && pitchClasses(below) != pitchClasses(sorted))
    {
        return chordOf(pitchClasses(below), bass, false, false, thirdless);
    }
    return std::nullopt;
}

} // namespace

std::optional<Chord> findChord(std::span<const std::uint8_t> pitches, bool rarer, OwnChords own,
                               bool lastResorts, bool fourthInverted)
{
    // A seventh without its third only where nothing else names them, so the third a tune note
    // gives it isn't left out; and the user's own names inverted after one on its bass (agreed 26
    // December 2026).
    for (const auto resort :
         {Resort::none, Resort::thirdlessOnBass, Resort::inverted, Resort::thirdless})
    {
        if (auto chord = findChordAs(pitches, rarer, own, resort, fourthInverted);
            chord || (resort == Resort::none && !lastResorts))
        {
            return chord;
        }
    }
    return std::nullopt;
}

std::optional<std::string> chordName(std::span<const std::uint8_t> pitches, const Key* key,
                                     OwnChords own)
{
    const auto chord = findChord(pitches, false, own);
    return chord ? std::optional{chordText(*chord, key, own)} : std::nullopt;
}

} // namespace modal::core
