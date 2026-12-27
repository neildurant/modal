// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/pitch.hpp>
#include <modal/core/scale.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <functional>

namespace modal::core
{

namespace
{

std::string lowered(std::string_view text)
{
    std::string lower{text};
    std::ranges::transform(lower, lower.begin(),
                           [](char c) { return static_cast<char>(std::tolower(c)); });
    return lower;
}

int floorDivide(int a, int b)
{
    return a >= 0 ? a / b : -((-a + b - 1) / b);
}

std::vector<std::string_view> words(std::string_view text)
{
    std::vector<std::string_view> found;
    std::size_t at = 0;
    while (at < text.size())
    {
        const auto start = text.find_first_not_of(" \t", at);
        if (start == std::string_view::npos)
        {
            break;
        }
        const auto end = std::min(text.find_first_of(" \t", start), text.size());
        found.push_back(text.substr(start, end - start));
        at = end;
    }
    return found;
}

} // namespace

std::span<const Scale> builtInScales()
{
    static const std::array<Scale, 21> kScales{{
        {"major", {0, 2, 4, 5, 7, 9, 11}, "ionian"},
        {"minor", {0, 2, 3, 5, 7, 8, 10}, "aeolian"},
        {"harmonic-minor", {0, 2, 3, 5, 7, 8, 11}},
        {"melodic-minor", {0, 2, 3, 5, 7, 9, 11}, "jazz-minor"},
        {"dorian", {0, 2, 3, 5, 7, 9, 10}},
        {"phrygian", {0, 1, 3, 5, 7, 8, 10}},
        {"lydian", {0, 2, 4, 6, 7, 9, 11}},
        {"mixolydian", {0, 2, 4, 5, 7, 9, 10}},
        {"locrian", {0, 1, 3, 5, 6, 8, 10}},
        // The melodic minor's other modes, named as the mode each alters (added 14 December
        // 2026), after the modes so each plain mode is offered first.
        {"dorian-b2", {0, 1, 3, 5, 7, 9, 10}, "phrygian-#6"},
        {"lydian-augmented", {0, 2, 4, 6, 8, 9, 11}, "lydian-#5"},
        {"lydian-dominant", {0, 2, 4, 6, 7, 9, 10}, "lydian-b7 overtone"},
        {"mixolydian-b6", {0, 2, 4, 5, 7, 8, 10}, "aeolian-dominant"},
        {"locrian-#2", {0, 2, 3, 5, 6, 8, 10}, "half-diminished"},
        {"altered", {0, 1, 3, 4, 6, 8, 10}, "super-locrian"},
        {"major-pentatonic", {0, 2, 4, 7, 9}, "pentatonic"},
        {"minor-pentatonic", {0, 3, 5, 7, 10}},
        {"blues", {0, 3, 5, 6, 7, 10}},
        {"whole-tone", {0, 2, 4, 6, 8, 10}},
        {"diminished", {0, 2, 3, 5, 6, 8, 9, 11}, "whole-half"},
        {"dominant-diminished", {0, 1, 3, 4, 6, 7, 9, 10}, "half-whole"},
    }};
    return kScales;
}

std::variant<std::vector<int>, std::string> parseDegrees(std::string_view text)
{
    constexpr std::array<int, 7> kMajor{0, 2, 4, 5, 7, 9, 11};
    std::vector<int> steps;
    for (auto word : words(text))
    {
        int shift = 0;
        while (!word.empty() && (word.front() == 'b' || word.front() == '#'))
        {
            shift += word.front() == 'b' ? -1 : 1;
            word.remove_prefix(1);
        }
        if (word.size() != 1 || word[0] < '1' || word[0] > '7')
        {
            return "a scale's degrees are 1 to 7, with b or # before them, as 1 b2 3 4 5 b6 b7";
        }
        const int step = kMajor[static_cast<std::size_t>(word[0] - '1')] + shift;
        if ((steps.empty() && step != 0) || (!steps.empty() && step <= steps.back()) || step >= 12)
        {
            return "a scale's degrees start at 1 and rise within the octave";
        }
        steps.push_back(step);
    }
    if (steps.size() < 2)
    {
        return "a scale needs two degrees or more, as 1 b2 3 4 5 b6 b7";
    }
    return steps;
}

std::string degreesText(std::span<const int> steps)
{
    constexpr std::array<std::string_view, 12> kDegrees{"1",  "b2", "2",  "b3", "3",  "4",
                                                        "b5", "5",  "b6", "6",  "b7", "7"};
    std::string text;
    for (const int step : steps)
    {
        text += text.empty() ? "" : " ";
        text += kDegrees[static_cast<std::size_t>(step)];
    }
    return text;
}

namespace
{

// The letters in order of fifths, F one flatter than C.
constexpr std::string_view kFifths = "FCGDAEB";

// The scales with a key signature, and how many more sharps it has than their tonic's major.
struct Signed
{
    std::string_view scale;
    int sharps;
};
constexpr std::array<Signed, 18> kSigned{{
    {"major", 0},
    {"minor", -3},
    {"dorian", -2},
    {"phrygian", -4},
    {"lydian", 1},
    {"mixolydian", -1},
    {"locrian", -5},
    {"harmonic-minor", -3},
    {"melodic-minor", -3},
    // The melodic minor's other modes by the mode each alters, its altered note an accidental
    // (decided 14 December 2026), as the parent melodic minor's can be far from the tonic's:
    // C altered is Db melodic minor.
    {"dorian-b2", -2},
    {"lydian-augmented", 1},
    {"lydian-dominant", 1},
    {"mixolydian-b6", -1},
    {"locrian-#2", -5},
    {"altered", -5},
    {"major-pentatonic", 0},
    {"minor-pentatonic", -3},
    {"blues", -3},
}};

} // namespace

std::optional<KeySignature> keySignature(const Key& key)
{
    // By the notes rather than the name, as a modalrc can name a scale anything.
    const auto found = std::ranges::find_if(
        kSigned, [&](const Signed& s)
        { return findScale(s.scale, builtInScales())->steps == key.scale.steps; });
    if (found == kSigned.end() || key.tonicName.empty())
    {
        return std::nullopt;
    }
    int sharps = static_cast<int>(kFifths.find(key.tonicName[0])) - 1 + found->sharps;
    for (const char accidental : std::string_view{key.tonicName}.substr(1))
    {
        sharps += accidental == '#' ? 7 : -7;
    }
    while (sharps > 7)
    {
        sharps -= 12;
    }
    while (sharps < -7)
    {
        sharps += 12;
    }
    return KeySignature{sharps, std::ranges::find(key.scale.steps, 3) != key.scale.steps.end()};
}

namespace
{

// The semitones above C of each letter from C.
constexpr std::string_view kLetters = "CDEFGAB";
constexpr std::array<int, 7> kNaturals{0, 2, 4, 5, 7, 9, 11};

// The sharps in a key's signature, flats negative, as its tonic is spelled: G# major's eight.
int spelledSharps(const Key& key)
{
    const auto found = std::ranges::find_if(
        kSigned, [&](const Signed& s)
        { return findScale(s.scale, builtInScales())->steps == key.scale.steps; });
    const auto has = [&](int step)
    { return std::ranges::find(key.scale.steps, step) != key.scale.steps.end(); };
    const int mode = found != kSigned.end() ? found->sharps : has(3) && !has(4) ? -3 : 0;
    int sharps = static_cast<int>(kFifths.find(key.tonicName[0])) - 1 + mode;
    for (const char accidental : std::string_view{key.tonicName}.substr(1))
    {
        sharps += accidental == '#' ? 7 : -7;
    }
    return sharps;
}

// How many letters above the tonic a step of a key's scale is written, if it says: one each for
// seven notes, and as the degrees are for the pentatonics and blues, which have some of them.
// Other scales, as whole tone, have no one way to be written.
std::optional<std::size_t> letterOf(const Key& key, int step)
{
    const auto& steps = key.scale.steps;
    const auto at = std::ranges::find(steps, step);
    if (at == steps.end())
    {
        return std::nullopt;
    }
    if (steps.size() == 7)
    {
        return static_cast<std::size_t>(at - steps.begin());
    }
    if (step == 0 || keySignature(key))
    {
        constexpr std::array<std::size_t, 12> kDegrees{0, 1, 1, 2, 2, 3, 4, 4, 5, 5, 6, 6};
        return kDegrees[static_cast<std::size_t>(step)];
    }
    return std::nullopt;
}

} // namespace

std::string pitchClassName(int pitchClass, const Key* key)
{
    constexpr std::array<std::string_view, 12> kSharps{"C",  "C#", "D",  "D#", "E",  "F",
                                                       "F#", "G",  "G#", "A",  "A#", "B"};
    constexpr std::array<std::string_view, 12> kFlats{"C",  "Db", "D",  "Eb", "E",  "F",
                                                      "Gb", "G",  "Ab", "A",  "Bb", "B"};
    const auto index = static_cast<std::size_t>(pitchClass);
    if (key == nullptr || key->tonicName.empty())
    {
        return std::string{kSharps[index]};
    }
    if (const auto above = letterOf(*key, (pitchClass - key->tonic + 12) % 12))
    {
        const auto letter = (kLetters.find(key->tonicName[0]) + *above) % kLetters.size();
        // From six below the natural to five above it.
        const int accidental = (pitchClass - kNaturals[letter] + 18) % 12 - 6;
        if (accidental >= -1 && accidental <= 1)
        {
            return std::string{kLetters[letter]} + (accidental > 0   ? "#"
                                                    : accidental < 0 ? "b"
                                                                     : "");
        }
    }
    return std::string{(spelledSharps(*key) < 0 ? kFlats : kSharps)[index]};
}

std::string pitchName(std::uint8_t pitch, const Key* key)
{
    const auto name = pitchClassName(pitch % 12, key);
    // B# is named in the octave below its sound, and Cb in the one above.
    const int octave = pitch / 12 - 1 + (name == "Cb" ? 1 : name == "B#" ? -1 : 0);
    return octave < -1 ? pitchName(pitch) : name + std::to_string(octave);
}

std::optional<Key> keyOf(KeySignature signature)
{
    if (signature.sharps < -7 || signature.sharps > 7)
    {
        return std::nullopt;
    }
    // Counted from F, a minor key's tonic being three fifths on from its major's.
    const int fifth = signature.sharps + 1 + (signature.minor ? 3 : 0);
    const int accidentals = floorDivide(fifth, 7);
    std::string tonic{kFifths[static_cast<std::size_t>(fifth - accidentals * 7)]};
    if (accidentals != 0)
    {
        tonic += accidentals > 0 ? '#' : 'b';
    }
    return parseKey(tonic + (signature.minor ? " minor" : " major"), builtInScales());
}

Key::Place Key::place(int pitch) const
{
    // Counted from the tonic in octave -1, so as not to go below 0.
    const int size = static_cast<int>(scale.steps.size());
    const int from = pitch - (tonic - 12);
    const int octave = floorDivide(from, 12);
    const int within = from - octave * 12;
    const auto above = std::ranges::upper_bound(scale.steps, within);
    const int index = static_cast<int>(above - scale.steps.begin()) - 1;
    return {octave * size + index, within - scale.steps[static_cast<std::size_t>(index)]};
}

int Key::pitchOf(int degree) const
{
    const int size = static_cast<int>(scale.steps.size());
    const int octave = floorDivide(degree, size);
    const int index = degree - octave * size;
    return tonic - 12 + octave * 12 + scale.steps[static_cast<std::size_t>(index)];
}

int pitchInMode(int pitch, const Key& from, const Key& to)
{
    const auto at = from.place(pitch);
    return to.pitchOf(at.degree) + at.above;
}

const Scale* findScale(std::string_view name, std::span<const Scale> scales)
{
    const auto wanted = lowered(name);
    // The last of a name, so a modalrc's scale replaces a built-in one.
    const Scale* found = nullptr;
    for (const auto& scale : scales)
    {
        const auto aliases = words(scale.aliases);
        if (scale.name == wanted || std::ranges::find(aliases, wanted) != aliases.end())
        {
            found = &scale;
        }
    }
    return found;
}

std::optional<Key> parseKey(std::string_view text, std::span<const Scale> scales)
{
    const auto parts = words(text);
    if (parts.empty() || parts.size() > 2)
    {
        return std::nullopt;
    }
    auto tonicName = parts[0];
    auto scaleName = parts.size() == 2 ? parts[1] : std::string_view{"major"};
    if (parts.size() == 1 && tonicName.size() > 1 && tonicName.ends_with('m') &&
        parsePitchClass(tonicName.substr(0, tonicName.size() - 1)))
    {
        tonicName.remove_suffix(1);
        scaleName = "minor";
    }
    const auto tonic = parsePitchClass(tonicName);
    const auto* scale = findScale(scaleName, scales);
    if (!tonic || scale == nullptr)
    {
        return std::nullopt;
    }
    std::string spelled{tonicName};
    spelled[0] = static_cast<char>(std::toupper(spelled[0]));
    return Key{*tonic, spelled, *scale};
}

std::vector<KeyMatch> matchKeys(std::span<const Sounding> notes, std::span<const Scale> scales)
{
    std::array<double, 12> weight{};
    for (const auto& note : notes)
    {
        weight[static_cast<std::size_t>(((note.pitch % 12) + 12) % 12)] +=
            static_cast<double>(std::max<std::int64_t>(note.length, 1));
    }
    const auto* major = findScale("major", scales);
    const auto* minor = findScale("minor", scales);
    if (notes.empty() || major == nullptr || minor == nullptr)
    {
        return {};
    }
    constexpr std::array<double, 12> kMajor{6.35, 2.23, 3.48, 2.33, 4.38, 4.09,
                                            2.52, 5.19, 2.39, 3.66, 2.29, 2.88};
    constexpr std::array<double, 12> kMinor{6.33, 2.68, 3.52, 5.38, 2.60, 3.53,
                                            2.54, 4.75, 3.98, 2.69, 3.34, 3.17};
    const auto correlation = [&](const std::array<double, 12>& profile, int tonic)
    {
        double meanX = 0;
        double meanY = 0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            meanX += weight[i] / 12;
            meanY += profile[i] / 12;
        }
        double xy = 0;
        double xx = 0;
        double yy = 0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            const double x = weight[(i + static_cast<std::size_t>(tonic)) % 12] - meanX;
            const double y = profile[i] - meanY;
            xy += x * y;
            xx += x * x;
            yy += y * y;
        }
        return xx > 0 && yy > 0 ? xy / std::sqrt(xx * yy) : 0.0;
    };
    // Spelled as their key signatures spell them.
    constexpr std::array<std::string_view, 12> kMajorNames{"C",  "Db", "D",  "Eb", "E",  "F",
                                                           "F#", "G",  "Ab", "A",  "Bb", "B"};
    constexpr std::array<std::string_view, 12> kMinorNames{"C",  "C#", "D",  "Eb", "E",  "F",
                                                           "F#", "G",  "G#", "A",  "Bb", "B"};
    std::vector<KeyMatch> fits;
    for (int tonic = 0; tonic < 12; ++tonic)
    {
        const auto t = static_cast<std::size_t>(tonic);
        fits.push_back(
            {correlation(kMajor, tonic), Key{tonic, std::string{kMajorNames[t]}, *major}});
        fits.push_back(
            {correlation(kMinor, tonic), Key{tonic, std::string{kMinorNames[t]}, *minor}});
    }
    std::ranges::stable_sort(fits, std::ranges::greater{}, &KeyMatch::score);
    return fits;
}

std::vector<Key> suggestKeys(std::span<const Sounding> notes, std::span<const Scale> scales)
{
    const auto fits = matchKeys(notes, scales);
    if (fits.empty())
    {
        return {};
    }
    std::array<double, 12> weight{};
    for (const auto& note : notes)
    {
        weight[static_cast<std::size_t>(((note.pitch % 12) + 12) % 12)] +=
            static_cast<double>(std::max<std::int64_t>(note.length, 1));
    }
    std::vector<Key> found;
    for (std::size_t i = 0; i < 3; ++i)
    {
        found.push_back(fits[i].key);
    }
    // How much of the notes' time a key's scale holds.
    const auto held = [&](const Key& key)
    {
        double in = 0;
        for (std::size_t i = 0; i < 12; ++i)
        {
            if (key.holds(static_cast<int>(i) + 60))
            {
                in += weight[i];
            }
        }
        return in;
    };
    const auto best = found.front(); // a copy, as found grows
    const double bestHeld = held(best);
    for (const auto& scale : scales)
    {
        const Key other{best.tonic, best.tonicName, scale};
        if (scale.name != "major" && scale.name != "minor" && held(other) >= bestHeld &&
            std::ranges::find(found, other) == found.end())
        {
            found.push_back(other);
        }
    }
    return found;
}

Key transposedKey(const Key& key, int semitones)
{
    if (semitones % 12 == 0)
    {
        return key;
    }
    auto moved = key;
    moved.tonic = ((key.tonic + semitones) % 12 + 12) % 12;
    // One name or two, the second the flat's.
    std::optional<int> fewest;
    for (const auto name : tonicNames())
    {
        auto tried = moved;
        tried.tonicName = name;
        if (parseKey(name, builtInScales())->tonic != moved.tonic)
        {
            continue;
        }
        const int marks = std::abs(spelledSharps(tried));
        if (!fewest || marks < *fewest || (marks == *fewest && semitones < 0))
        {
            fewest = marks;
            moved.tonicName = name;
        }
    }
    return moved;
}

std::span<const std::string_view> tonicNames()
{
    static constexpr std::array<std::string_view, 17> kNames{"C",  "C#", "Db", "D",  "D#", "Eb",
                                                             "E",  "F",  "F#", "Gb", "G",  "G#",
                                                             "Ab", "A",  "A#", "Bb", "B"};
    return kNames;
}

} // namespace modal::core
