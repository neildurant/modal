// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/pitch.hpp>
#include <modal/core/scale.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace modal::core;

TEST_CASE("a key is read as a tonic and a scale, major if none, and Dm for minor")
{
    const auto scales = builtInScales();
    const auto dorian = parseKey("D dorian", scales);
    REQUIRE(dorian);
    CHECK(dorian->tonic == 2);
    CHECK(dorian->text() == "D dorian");
    CHECK(parseKey("eb", scales)->text() == "Eb major");
    CHECK(parseKey("Dm", scales)->text() == "D minor");
    CHECK(parseKey("F# Aeolian", scales)->text() == "F# minor"); // by its alias
    CHECK(parseKey("C pentatonic", scales)->scale.steps.size() == 5);
    CHECK_FALSE(parseKey("H", scales));
    CHECK_FALSE(parseKey("D nonsense", scales));
    CHECK_FALSE(parseKey("", scales));
}

TEST_CASE("a note's place in a key is the scale's note at or below it, and how far above")
{
    const auto key = *parseKey("D dorian", builtInScales()); // D E F G A B C
    const auto d4 = key.place(62);
    CHECK(key.pitchOf(d4.degree) == 62);
    CHECK(d4.above == 0);
    const auto sharp = key.place(66); // F#4: F4 and one above
    CHECK(key.pitchOf(sharp.degree) == 65);
    CHECK(sharp.above == 1);
    CHECK(key.pitchOf(d4.degree + 7) == 74); // an octave of degrees up
    CHECK(key.pitchOf(d4.degree - 1) == 60); // C4, below D4
    CHECK(key.holds(60));
    CHECK_FALSE(key.holds(61));
    CHECK(key.place(0).degree >= 0); // C-1, the lowest note
}

TEST_CASE("a scale's degrees are read as a modalrc writes them")
{
    const auto hijaz = parseDegrees("1 b2 3 4 5 b6 b7");
    REQUIRE(std::holds_alternative<std::vector<int>>(hijaz));
    CHECK(std::get<std::vector<int>>(hijaz) == std::vector{0, 1, 4, 5, 7, 8, 10});
    CHECK(std::holds_alternative<std::string>(parseDegrees("2 3")));
    CHECK(std::holds_alternative<std::string>(parseDegrees("1 3 2")));
    CHECK(std::holds_alternative<std::string>(parseDegrees("1 x")));
    CHECK(std::holds_alternative<std::string>(parseDegrees("1")));
}

TEST_CASE("keys are suggested by how well the notes fit, best first")
{
    const auto scales = builtInScales();
    // A C major scale up and down, C held longest: C major.
    std::vector<Sounding> notes;
    for (const int pitch : {60, 62, 64, 65, 67, 69, 71, 72, 71, 69, 67, 65, 64, 62})
    {
        notes.push_back({pitch, 1});
    }
    notes.push_back({60, 8});
    auto keys = suggestKeys(notes, scales);
    REQUIRE(keys.size() >= 3);
    CHECK(keys[0].text() == "C major");
    // An A minor arpeggio and its leading note: A minor.
    keys = suggestKeys(std::vector<Sounding>{{57, 4}, {60, 2}, {64, 2}, {69, 4}, {68, 1}, {57, 4}},
                       scales);
    CHECK(keys[0].text() == "A minor");
    // A tune in D dorian: D minor, and D dorian among the rest, holding every note.
    keys = suggestKeys(
        std::vector<Sounding>{
            {62, 4}, {64, 1}, {65, 2}, {67, 1}, {69, 3}, {71, 2}, {72, 1}, {74, 4}, {62, 4}},
        scales);
    CHECK(keys[0].text() == "D minor");
    CHECK(std::ranges::find(keys, std::string{"D dorian"}, &Key::text) != keys.end());
    CHECK(suggestKeys({}, scales).empty());
}

TEST_CASE("a key spells its scale's notes as written in it, and other black notes as its signature")
{
    const auto names = [](std::string_view text)
    {
        const auto key = parseKey(text, builtInScales());
        REQUIRE(key);
        std::string all;
        for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
            all += (pitchClass == 0 ? "" : " ") + pitchClassName(pitchClass, &*key);
        return all;
    };
    const std::string sharps = "C C# D D# E F F# G G# A A# B";
    const std::string flats = "C Db D Eb E F Gb G Ab A Bb B";
    CHECK(names("C major") == sharps);
    CHECK(names("A minor") == sharps);
    CHECK(names("D dorian") == sharps);
    CHECK(names("E major") == sharps);
    CHECK(names("G major") == sharps);
    CHECK(names("Bb major") == flats);
    CHECK(names("D minor") == flats);
    CHECK(names("G dorian") == flats);
    // White notes in the signature.
    CHECK(names("F# major") == "C C# D D# E E# F# G G# A A# B");
    CHECK(names("Gb major") == "C Db D Eb E F Gb G Ab A Bb Cb");
    // A scale with both has both: the harmonic minor's leading note, and the blues' flat fifth.
    CHECK(names("D harmonic-minor") == "C C# D Eb E F Gb G Ab A Bb B");
    CHECK(names("A blues") == "C C# D Eb E F F# G G# A A# B");
    // Not F##.
    CHECK(names("G# harmonic-minor") == "C C# D D# E F F# G G# A A# B");
    // No signature: its tonic's major or minor.
    CHECK(names("C whole-tone") == sharps);
    CHECK(names("Db whole-tone") == flats);
    CHECK(pitchClassName(1, nullptr) == "C#");
}

TEST_CASE("the melodic minor's modes are built in, with the signature of the mode each alters")
{
    const auto notes = [](std::string_view text)
    {
        const auto key = parseKey(text, builtInScales());
        REQUIRE(key);
        std::string all;
        for (const int step : key->scale.steps)
            all += (all.empty() ? "" : " ") + pitchClassName((key->tonic + step) % 12, &*key);
        return all;
    };
    CHECK(notes("C melodic-minor") == "C D Eb F G A B");
    CHECK(notes("D dorian-b2") == "D Eb F G A B C");
    CHECK(notes("Eb lydian-augmented") == "Eb F G A B C D");
    CHECK(notes("F lydian-dominant") == "F G A B C D Eb");
    CHECK(notes("G mixolydian-b6") == "G A B C D Eb F");
    CHECK(notes("A locrian-#2") == "A B C D Eb F G");
    CHECK(notes("B altered") == "B C D Eb F G A");
    CHECK(notes("C altered") == "C Db Eb Fb Gb Ab Bb");
    CHECK(notes("C lydian-dominant") == "C D E F# G A Bb");
    for (const auto* alias :
         {"C super-locrian", "C phrygian-#6", "C lydian-#5", "C overtone", "C lydian-b7",
          "C aeolian-dominant", "C half-diminished", "C jazz-minor"})
    {
        CAPTURE(alias);
        CHECK(parseKey(alias, builtInScales()));
    }
    // Their signatures: C altered's is C locrian's five flats, its Fb an accidental.
    const auto signature = [](std::string_view text)
    { return keySignature(*parseKey(text, builtInScales())).value().sharps; };
    CHECK(signature("C altered") == -5);
    CHECK(signature("C lydian-dominant") == 1);
    CHECK(signature("A locrian-#2") == -2);
}

TEST_CASE("a pitch named in any key reads back as itself")
{
    const Key sharpest = *parseKey("C# major", builtInScales());
    CHECK(pitchName(60, &sharpest) == "B#3");
    CHECK(pitchName(0, &sharpest) == "C-1"); // there's no octave -2
    const Key flattest = *parseKey("Cb major", builtInScales());
    CHECK(pitchName(59, &flattest) == "Cb4");
    CHECK(pitchName(61, nullptr) == "C#4");
    std::vector<std::string> tonics(tonicNames().begin(), tonicNames().end());
    for (const auto* rare : {"Cb", "B#", "E#", "Fb"})
        tonics.emplace_back(rare);
    for (const auto& tonic : tonics)
    {
        for (const auto& scale : builtInScales())
        {
            const auto key = parseKey(tonic + " " + scale.name, builtInScales());
            REQUIRE(key);
            CHECK(pitchClassName(key->tonic, &*key) == tonic);
            for (int pitch = 0; pitch < 128; ++pitch)
            {
                const auto name = pitchName(static_cast<std::uint8_t>(pitch), &*key);
                if (parsePitch(name) != pitch)
                    FAIL_CHECK(key->text() + ": " + name + " for " + std::to_string(pitch));
            }
        }
    }
}
