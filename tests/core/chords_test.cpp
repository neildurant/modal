// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using modal::core::chordName;
using modal::core::chordText;
using modal::core::findChord;
using modal::core::parseChord;
using modal::core::tensionsText;
using modal::core::transposedChord;
using modal::core::transposedChordInKey;
using modal::core::typedChord;
using modal::core::withTensions;
using modal::core::writtenChord;

namespace
{

// The chord some notes, named as C4 E4 G4, make.
std::optional<std::string> name(std::string_view notes)
{
    std::vector<std::uint8_t> pitches;
    std::size_t at = 0;
    while (at < notes.size())
    {
        const auto end = std::min(notes.find(' ', at), notes.size());
        pitches.push_back(*modal::core::parsePitch(notes.substr(at, end - at)));
        at = end + 1;
    }
    return chordName(pitches);
}

} // namespace

TEST_CASE("chords are named as lead sheets name them")
{
    CHECK(name("C4 E4 G4") == "C");
    CHECK(name("A3 C4 E4") == "Am");
    CHECK(name("B3 D4 F4") == "Bdim");
    CHECK(name("C4 E4 G#4") == "Caug");
    CHECK(name("D4 G4 A4") == "Dsus4");
    CHECK(name("F3 A3 C4 E4") == "FMaj7");
    CHECK(name("G3 B3 D4 F4") == "G7");
    CHECK(name("A3 C4 E4 G4") == "Am7");
    CHECK(name("B3 D4 F4 A4") == "Bm7b5");
    CHECK(name("C4 D4 E4 G4") == "Cadd9");
    CHECK(name("C4 E4 G4 Bb4 D5") == "C9");
    // Major sevenths with a capital M, as in FmMaj7 (decided 15 November 2026, after use).
    CHECK(name("F3 Ab3 C4 E4") == "FmMaj7");
    CHECK(name("C4 E4 G4 B4 D5") == "CMaj9");
    // Spelled as lead sheets usually are.
    CHECK(name("Bb3 D4 F4") == "Bb");
    CHECK(name("F#3 A#3 C#4") == "F#");
    CHECK(name("Eb3 Gb3 Bb3 Db4") == "Ebm7");
}

TEST_CASE("a chord's root is on its bass where it can be, and a slash names an inversion")
{
    CHECK(name("E3 G3 C4") == "C/E");
    CHECK(name("G2 C4 E4") == "C/G");
    // The same notes, C6 with C in the bass and Am7 with A.
    CHECK(name("C3 E3 G3 A3") == "C6");
    CHECK(name("A2 C3 E3 G3") == "Am7");
    // Doubled notes and wide spacing don't matter.
    CHECK(name("C2 C3 G3 E4 C5") == "C");
    // A seventh with no fifth.
    CHECK(name("G2 F3 B3") == "G7");
}

TEST_CASE("a bass more than an octave below the rest is its root where it can be, or left out")
{
    // Agreed 23 December 2026: a low note gives a chord its root, as C2 under Eb G Bb does, but
    // never its third or seventh, as a pianist's left hand doesn't.
    CHECK(name("C2 Eb4 G4 Bb4") == "Cm7");
    CHECK(name("G1 B3 D4 G4") == "G");
    CHECK(name("Ab2 C4 F4 G4 Bb4") == "C7sus4");
    // A slash is the inversion of the notes above, never the separate bass.
    CHECK(name("E1 E2 F#4 B4 D#5") == "B/F#");
    CHECK(name("D2 G3 B3 D4") == "G");
    CHECK(name("E2 C4 E4 G4") == "C");
    // Within an octave, the bass is the chord's own, as before.
    CHECK(name("E3 G3 C4") == "C/E");
}

TEST_CASE("a low note under a close chord, or in octaves, stands apart nearer than an octave")
{
    // Agreed 24 December 2026: three or four notes within an octave are a close chord, a ninth
    // over them too, and a low note more than a fifth below is the left hand's.
    CHECK(name("G2 F3 A3 C4 E4") == "FMaj7");
    CHECK(name("Eb3 F4 Ab4 Db5") == "Db/F");
    CHECK(name("A2 C4 E4 G4 B4") == "Am9"); // its root, as it can be
    // A fifth below, it's the chord's own.
    CHECK(name("A2 E3 G3 C4") == "Am7");
    // A top note more than an octave over a close chord is a tune's (agreed 25 December 2026).
    CHECK(name("B3 D#4 G4 G#5") == "Baug");
    CHECK(name("C4 E4 G4 D5") == "Cadd9"); // a ninth over them is the chord's
    // In octaves, it stands apart however near.
    CHECK(name("G1 G2 F3 A3 C4 E4") == "FMaj7");
    CHECK(name("G2 F3 A3 C4 E4 G4") == "FMaj9"); // a ninth above them, the G apart
}

TEST_CASE("a root and its third with one of them doubled is the chord without its fifth")
{
    // Agreed 23 December 2026: three notes, though only two different ones, look like a chord.
    CHECK(name("B3 D#4 B4") == "B");
    CHECK(name("B3 D4 B4") == "Bm");
    CHECK(name("D#3 B3 D#4") == "B/D#");
    CHECK(name("C4 E4 E5") == "C");
    // Two notes alone aren't named, nor a root and its fifth.
    CHECK_FALSE(name("B3 D#4"));
    CHECK_FALSE(name("C4 G4 C5"));
}

TEST_CASE("a chord's root outside a key with two flats or more is a flat")
{
    // Agreed 26 December 2026.
    const auto in = [](std::string_view chord, std::string_view key)
    {
        const auto found = modal::core::parseKey(key, modal::core::builtInScales());
        return chordText(*parseChord(chord), &*found);
    };
    CHECK(in("F#m7/C#", "Eb major") == "Gbm7/Db");
    CHECK(in("F#", "G minor") == "Gb");
    CHECK(in("Dbm", "E major") == "C#m"); // in the key, as it spells it
    // Elsewhere the usual root: a sharp key's chords borrowed from its minor are flats.
    CHECK(in("Bb", "G major") == "Bb");
    CHECK(in("Bb", "E major") == "Bb");
    CHECK(in("Bb", "C major") == "Bb");
    CHECK(in("F#", "A minor") == "F#");
    CHECK(in("F#7/E", "F major") == "F#7/E"); // leading to Gm
    CHECK(in("F#dim7", "D minor") == "F#dim7");
}

TEST_CASE("a seventh without its third is marked no3")
{
    // Agreed 26 December 2026.
    CHECK(name("E4 B4 D#5") == "EMaj7(no3)");
    CHECK(name("C4 G4 Bb4") == "C7(no3)");
    CHECK(name("G3 C4 Bb4") == "C7(no3)/G");
    // Not a sixth, which is a minor seventh without its fifth: C G A is Am7/C.
    CHECK(name("C4 G4 A4") == "Am7/C");
    // A major seventh with a sharp eleventh (agreed 27 December 2026), only where nothing else
    // names the notes: without the root, G Ab C is AbMaj7/G.
    CHECK(name("Db4 G4 Ab4 C5") == "DbMaj7#11(no3)");
    CHECK(name("G4 Ab4 C5") == "AbMaj7/G");
    // Typed, with or without its brackets.
    for (const auto* text : {"EMaj7(no3)", "Emaj7no3", "EM7no3"})
    {
        const auto chord = parseChord(text);
        REQUIRE(chord);
        CHECK(chordText(*chord, nullptr) == "EMaj7(no3)");
    }
    const auto eleventh = parseChord("DbMaj7#11no3");
    REQUIRE(eleventh);
    CHECK(chordText(*eleventh, nullptr) == "DbMaj7#11(no3)");
    const auto dominant = parseChord("C7no3");
    REQUIRE(dominant);
    CHECK(chordText(*dominant, nullptr) == "C7(no3)");
}

TEST_CASE("a chord with its fourth added is named inverted only where its top note is no tune's")
{
    // Agreed 27 December 2026: A D F# G, as a stab between two D/A, is Dadd11/A; otherwise the G
    // is a tune's over D/A.
    const std::vector<std::uint8_t> notes{57, 62, 66, 67};
    const auto plain = findChord(notes, true);
    REQUIRE(plain);
    CHECK(chordText(*plain, nullptr) == "D/A");
    const auto stab = findChord(notes, true, {}, true, true);
    REQUIRE(stab);
    CHECK(chordText(*stab, nullptr) == "Dadd11/A");
    // Other rarer chords aren't: C E G B with F# over B stays as it was.
    const std::vector<std::uint8_t> other{59, 64, 66, 67, 72};
    CHECK(findChord(other, true, {}, true, true) == findChord(other, true));
}

TEST_CASE("a seventh with a fourth and no fifth is named on its bass")
{
    // Agreed 23 December 2026: Eb7sus4 rather than Absus4/Eb.
    CHECK(name("Eb3 Ab3 Db4") == "Eb7sus4");
    CHECK(name("Ab3 Db4 Eb4") == "Absus4");
    CHECK(name("Db3 Eb3 Ab3") == "Dbsus2");
}

TEST_CASE("a melody note over a chord is left out when the chord won't name with it")
{
    // A1 E2 G2 with C4 on top is Am7, all of it; with D4 on top, Am over the bass and a melody
    // note.
    CHECK(name("A1 E2 G2 C4") == "Am7");
    CHECK(name("A1 C2 E2 D4") == "Am");
    // Two pitch classes aren't a chord, nor are notes that make none.
    CHECK(name("C3 C4") == std::nullopt);
    CHECK(name("A1 C4") == std::nullopt);
    CHECK(name("C4 C#4 D4") == std::nullopt);
}

TEST_CASE("a chord's root and bass are spelled by the key where they're in it")
{
    const auto in = [](std::string_view text, std::vector<std::uint8_t> pitches)
    {
        const auto key = modal::core::parseKey(text, modal::core::builtInScales());
        REQUIRE(key);
        return chordName(pitches, &*key);
    };
    CHECK(in("B major", {63, 66, 70}) == "D#m");
    CHECK(in("Db major", {63, 66, 70}) == "Ebm");
    CHECK(in("E major", {59, 64, 68}) == "E/B");
    CHECK(in("E major", {56, 59, 64}) == "E/G#");
    // Outside it, as usual.
    CHECK(in("C major", {58, 62, 65}) == "Bb");
    CHECK(in("G major", {63, 67, 70}) == "Eb");
}

TEST_CASE("a chord is read as a root, a name or another for it, and a bass")
{
    const auto shown = [](std::string_view text)
    {
        const auto chord = modal::core::parseChord(text);
        return chord ? modal::core::chordText(*chord, nullptr) : "none";
    };
    CHECK(shown("C") == "C");
    CHECK(shown(" em9 ") == "Em9");
    CHECK(shown("bb") == "Bb");
    CHECK(shown("C#m") == "C#m"); // as typed, with no key
    CHECK(shown("G/B") == "G/B");
    for (const auto* text : {"FMaj7", "Fmaj7", "FM7", "FMAJ7", "F△7", "FΔ"})
        CHECK(shown(text) == "FMaj7");
    for (const auto* text : {"Bm7b5", "Bø", "Bø7", "B-7b5", "Bm7(b5)", "Bm7-5", "Bm7(-5)", "B-7-5"})
        CHECK(shown(text) == "Bm7b5");
    // Altered degrees with - and + after a number; first, - and + are minor and augmented.
    for (const auto* text : {"C+", "C+5", "Caug", "C(#5)"})
        CHECK(shown(text) == "Caug");
    for (const auto* text : {"C7#5", "C7+5", "C7(+5)", "C+7", "Caug7"})
        CHECK(shown(text) == "C7#5");
    CHECK(shown("C7-5") == "C7b5");
    CHECK(shown("C7-9") == "C7b9");
    CHECK(shown("C7+9") == "C7#9");
    CHECK(shown("C9+11") == "C9#11");
    CHECK(shown("CMaj7+5") == "CMaj7#5");
    for (const auto* text : {"C7b9#5", "C7-9+5", "C7(b9#5)", "C7+5-9", "C7(b9 b13)"})
        CHECK(shown(text) == "C7b9#5");
    CHECK(shown("C9+5") == "C9#5");
    CHECK(shown("C9-5") == "C9b5");
    CHECK(shown("C13-9") == "C13b9");
    CHECK(shown("C13+11") == "C13#11");
    CHECK(shown("C7b9sus4") == "C7sus4b9");
    CHECK(shown("Cm7+5") == "Cm7#5");
    CHECK(shown("C-7") == "Cm7");
    CHECK(shown("Am") == "Am");
    CHECK(shown("AM") == "A");
    CHECK(shown("A-") == "Am");
    CHECK(shown("C6/9") == "C69");
    CHECK(shown("C6/9/E") == "C69/E");
    CHECK(shown("G7(b9)") == "G7b9");
    CHECK(shown("Cadd2") == "Cadd9");
    // By its notes, named where there's a name.
    CHECK(shown("C(1 3 4)") == "C(1 3 4)");
    CHECK(shown("C(1 3 4)/E") == "C(1 3 4)/E");
    CHECK(shown("C(1 3 5)") == "C");
    CHECK(shown("C(1 3 5 8)") == "C(1 3 5 8)");
    for (const auto* text : {"", "H", "Cnonsense", "C/H", "CM11", "Csus", "C()", "C(1)", "C(3 5)",
                             "C(1 5 3)", "C(1 16)", "C/", "/E"})
    {
        CAPTURE(text);
        CHECK(shown(text) == "none");
    }
    CHECK(modal::core::isNoChord("N.C."));
    CHECK(modal::core::isNoChord("nc"));
    CHECK_FALSE(modal::core::isNoChord("C"));
}

TEST_CASE("a bass note that's one of the chord's is spelled to suit its root")
{
    const auto shown = [](std::string_view text, std::string_view keyText)
    {
        const auto chord = modal::core::parseChord(text);
        REQUIRE(chord);
        const auto key = modal::core::parseKey(keyText, modal::core::builtInScales());
        return modal::core::chordText(*chord, key ? &*key : nullptr);
    };
    CHECK(shown("E/Ab", "") == "E/G#");
    CHECK(shown("E/Ab", "C major") == "E/G#");
    CHECK(shown("Ab/C", "C major") == "Ab/C");
    CHECK(shown("Caug/Ab", "") == "Caug/G#");
    CHECK(shown("Cm7b5/F#", "") == "Cm7b5/Gb");
    CHECK(shown("C7#9/Eb", "") == "C7#9/D#");
    // The key respells the root, and its bass goes with it.
    CHECK(shown("Db/F", "F# major") == "C#/E#");
    // One that isn't the chord's, as a root is.
    CHECK(shown("Am/F#", "C major") == "Am/F#");
    CHECK(shown("C/A#", "F major") == "C/Bb");
    CHECK(name("G#3 B3 E4") == "E/G#");
}

TEST_CASE("a chord is written so as to be read as the same one")
{
    using modal::core::parseChord;
    using modal::core::writtenChord;
    for (const auto* root : {"C", "C#", "Db", "F#", "Gb", "B", "Cb"})
    {
        for (const auto* suffix :
             {"",      "m",     "dim",    "aug",   "sus2",    "sus4",   "6",       "m6",
              "7",     "Maj7",  "m7",     "mMaj7", "m7b5",    "dim7",   "7sus4",   "add9",
              "madd9", "9",     "Maj9",   "m9",    "69",      "m69",    "add11",   "madd11",
              "7sus2", "9sus4", "13sus4", "7b5",   "7#5",     "Maj7b5", "Maj7#5",  "7b9",
              "7#9",   "7#11",  "7b13",   "mMaj9", "Maj7#11", "9#11",   "Maj9#11", "11",
              "m11",   "13",    "Maj13",  "m13",   "9#5",     "9b5",    "7b9#5",   "7b9b5",
              "7#9#5", "7#9b5", "13b9",   "13#11", "7sus4b9", "m7#5",   "Maj9#5",  "m7add11"})
        {
            for (const auto* bass : {"", "/E", "/Ab"})
            {
                const auto text = std::string{root} + suffix;
                const auto chord = parseChord(text + bass);
                CAPTURE(text, bass);
                REQUIRE(chord);
                // Every name is its own, shown as it's typed.
                CHECK(writtenChord(*chord).starts_with(text));
                CHECK(modal::core::chordText(*chord, nullptr) == writtenChord(*chord));
                CHECK(parseChord(writtenChord(*chord)) == chord);
            }
        }
    }
    // Notes a name doesn't mean exactly are written out, whatever they're shown as.
    for (const auto* text : {"C(1 3 5 8)", "G(1 3 b7)", "C(1 2 3 5)", "C(1 b2 #9 #11 15)/E"})
    {
        CAPTURE(text);
        const auto chord = parseChord(text);
        REQUIRE(chord);
        CHECK(writtenChord(*chord) == text);
        CHECK(parseChord(writtenChord(*chord)) == chord);
    }
    CHECK(modal::core::chordText(*parseChord("G(1 3 b7)"), nullptr) == "G7");
}

TEST_CASE("an altered dominant is a 3 and b7 with the tensions chosen for it")
{
    const auto chord = parseChord("C7alt");
    REQUIRE(chord);
    CHECK(chord->altered);
    CHECK(chord->above == std::vector<int>{4, 10, 15, 20}); // E Bb D# Ab
    CHECK(tensionsText(*chord) == "#9 b13");
    CHECK(parseChord("Calt") == chord);
    CHECK(parseChord("c7ALT") == chord);
    CHECK(parseChord("C7alt(#9 b13)") == chord);

    // Any of its tensions, in any order, the fifths among its notes and the rest above.
    const auto other = parseChord("C7alt b9, #5");
    REQUIRE(other);
    CHECK(other->above == std::vector<int>{4, 8, 10, 13});
    CHECK(tensionsText(*other) == "#5 b9");
    CHECK(withTensions(*chord, "b9 #5") == other);
    CHECK(withTensions(*chord, "b5")->above == std::vector<int>{4, 6, 10});
    CHECK(withTensions(*chord, "b9 #9 #11 b13")->above == std::vector<int>{4, 10, 13, 15, 18, 20});

    // Not a note that isn't altered, one twice over, or none.
    for (const auto* text : {"9", "5 b9", "b5 #11", "#5 b13", "b9 b9", "", "x"})
    {
        INFO(text);
        CHECK_FALSE(withTensions(*chord, text));
    }
    CHECK_FALSE(parseChord("C7alt(9)"));
    CHECK_FALSE(parseChord("C7altx"));
    CHECK_FALSE(withTensions(*parseChord("C7"), "b9"));
    CHECK(tensionsText(*parseChord("C7#9")).empty());
}

TEST_CASE("an altered dominant shows its name alone, and is written with its tensions")
{
    const auto shown = [](std::string_view text) { return chordText(*parseChord(text), nullptr); };
    CHECK(shown("C7alt(b9 b13)") == "C7alt");
    CHECK(shown("C7alt/E") == "C7alt/E");
    CHECK(shown("C7alt/G#") == "C7alt/Ab"); // the b13
    CHECK(shown("C7alt(#5)/Ab") == "C7alt/G#");
    CHECK(shown("C7alt(b9 #11)/Gb") == "C7alt/F#");
    CHECK(shown("C7alt(b5)/F#") == "C7alt/Gb");
    // The same notes by another name stay as they were typed.
    CHECK(shown("C7#9") == "C7#9");
    CHECK(shown("C(1 3 b7 #9 b13)") != "C7alt");

    CHECK(typedChord(*parseChord("C7alt/E"), nullptr) == "C7alt/E");
    CHECK(typedChord(*parseChord("C7alt(b9 b13)/E"), nullptr) == "C7alt(b9 b13)/E");
    CHECK(typedChord(*parseChord("Am7"), nullptr) == "Am7");
    CHECK(writtenChord(*parseChord("C7alt")) == "C7alt");
    CHECK(writtenChord(*parseChord("C7alt(b13 b9)/E")) == "C7alt(b9 b13)/E");
    for (const auto* text : {"C7alt", "Eb7alt(b9 b13)", "F#7alt(b5 b9 #9)/E", "G7alt(#5)/A"})
    {
        INFO(text);
        const auto chord = *parseChord(text);
        CHECK(parseChord(writtenChord(chord)) == chord);
    }
}

TEST_CASE("an altered dominant transposed keeps its tensions, in a key too")
{
    const auto chord = *parseChord("G7alt(b9 b13)/B");
    const auto up = transposedChord(chord, 2);
    CHECK(writtenChord(up) == "A7alt(b9 b13)/C#");
    const auto key = *modal::core::parseKey("C major", modal::core::builtInScales());
    // Along the scale from G to A, B with it as the third, C# and not the key's C.
    CHECK(transposedChordInKey(chord, key, 1) == up);
    CHECK(writtenChord(transposedChordInKey(*parseChord("G7alt"), key, -4)) == "C7alt");
}

namespace
{

// The names asked for, in order.
std::vector<modal::core::OwnChord> ownNames()
{
    std::vector<modal::core::OwnChord> own;
    const std::vector<std::pair<std::string, std::string>> names{
        {"8", "1 3 5 8"}, {"sus", "1 4 b7"},  {"34", "1 3 4"},      {"m34", "1 b3 4"},
        {"3", "1 3"},     {"m3", "1 b3"},     {"4", "1 4"},         {"5", "1 5"},
        {"58", "1 5 8"},  {"458", "1 4 5 8"}, {"8sus4", "1 4 5 8"}, {"8no5", "1 3 8"}};
    for (const auto& [name, degrees] : names)
        own.push_back(std::get<modal::core::OwnChord>(modal::core::parseOwnChord(name, degrees)));
    return own;
}

} // namespace

TEST_CASE("chord names of the user's own are read and shown for exactly their notes")
{
    const auto own = ownNames();
    const auto shown = [&](std::string_view text)
    {
        const auto chord = parseChord(text, own);
        REQUIRE(chord);
        return chordText(*chord, nullptr, own);
    };
    for (const auto* text :
         {"C8", "Eb8", "C8/E", "Csus", "C34", "Cm34", "C3", "Cm3", "C4", "C5", "F#58", "C458"})
    {
        INFO(text);
        CHECK(shown(text) == text);
        CHECK(typedChord(*parseChord(text, own), nullptr, own) == text);
    }
    CHECK(shown("C8sus4") == "C458"); // two names for the same notes, the first shown
    CHECK(shown("C(1 4 5 8)") == "C458");
    // The standard names beside them, and those not read without them.
    CHECK(shown("C") == "C");
    CHECK(shown("C7sus4") == "C7sus4");
    CHECK(shown("Csus4") == "Csus4");
    CHECK_FALSE(parseChord("C8"));
    CHECK_FALSE(parseChord("Csus"));
}

TEST_CASE("notes played are named by the user's own names where they're exactly theirs")
{
    const auto own = ownNames();
    const auto named = [&](std::string_view notes)
    {
        std::vector<std::uint8_t> pitches;
        std::size_t at = 0;
        while (at < notes.size())
        {
            const auto end = std::min(notes.find(' ', at), notes.size());
            pitches.push_back(*modal::core::parsePitch(notes.substr(at, end - at)));
            at = end + 1;
        }
        return chordName(pitches, nullptr, own).value_or("-");
    };
    CHECK(named("C4 E4 G4 C5") == "C8");
    CHECK(named("E4 G4 C5 E5") == "C8/E");
    CHECK(named("C4 F4 Bb4") == "Csus");
    CHECK(named("C4 E4 F4") == "C34");
    CHECK(named("C4 Eb4 F4") == "Cm34");
    CHECK(named("C4 E4") == "C3");
    CHECK(named("C4 Eb4") == "Cm3");
    CHECK(named("C4 F4") == "C4");
    CHECK(named("C4 G4") == "C5");
    CHECK(named("C4 G4 C5") == "C58");
    CHECK(named("C4 E4 C5") == "C8no5"); // the user's own before the chord without its fifth
    // Inverted, they come after a seventh without its third on its bass, the commoner chord, but
    // before one inverted too (agreed 26 December 2026): E B D# is EMaj7(no3) rather than B34/E,
    // while B D# E is B34 and E F C is C34/E rather than FMaj7(no3)/E.
    CHECK(named("E4 B4 D#5") == "EMaj7(no3)");
    CHECK(named("B3 D#4 E4") == "B34");
    CHECK(named("C#4 G#4 B4") == "Db7(no3)");
    CHECK(named("Db4 Eb4 Bb4") == "Bbm34/Db");
    CHECK(named("C4 F4 G4 C5") == "C458");
    // The octave isn't at the top, so it's only a C.
    CHECK(named("C4 G4 C5 E5") == "C");
    CHECK(named("C4 F4 G4 Bb4") == "C7sus4");
    // A bass apart from two notes over it doesn't leave them a chord of their own: F Ab isn't Fm3.
    CHECK(named("Eb3 F4 Ab4") == "Fm7/Eb");
    // An inversion of one without an 8 leaves the standard name first.
    CHECK(named("F4 Bb4 C5") == "Fsus4");
    CHECK(named("E4 F4 C5") == "C34/E");
}

TEST_CASE("a chord name of the user's own says what's wrong with it")
{
    const auto wrong = [](std::string_view name, std::string_view degrees)
    { return std::holds_alternative<std::string>(modal::core::parseOwnChord(name, degrees)); };
    CHECK_FALSE(wrong("8", "1 3 5 8"));
    CHECK(wrong("", "1 3 5"));
    CHECK(wrong("b5", "1 3 b5")); // Cb5 would be C flat's fifth
    CHECK(wrong("#5", "1 3 #5"));
    CHECK(wrong("6/9", "1 3 5 6 9"));
    CHECK(wrong("x(y)", "1 3 5"));
    CHECK(wrong("x", "3 5"));
    CHECK(wrong("x", "1 5 3"));
    CHECK(wrong("x", "1"));
    CHECK(wrong("x", "1 3 q"));
}

TEST_CASE("a chord with a note in two octaves is shown and typed with both")
{
    const auto chord = *parseChord("C(1 4 5 8)");
    CHECK(chordText(chord, nullptr) == "C(1 4 5 8)");
    CHECK(typedChord(chord, nullptr) == "C(1 4 5 8)");
    CHECK(chordText(*parseChord("C(1 3 5 8)/E"), nullptr) == "C(1 3 5 8)/E");
    // One whose name means its notes in other octaves is typed by them, to be the same again.
    CHECK(chordText(*parseChord("C(1 5 10)"), nullptr) == "C");
    CHECK(typedChord(*parseChord("C(1 5 10)/G"), nullptr) == "C(1 5 10)/G");
    CHECK(typedChord(*parseChord("F#m7"), nullptr) == "F#m7");
}

TEST_CASE("a chord moved along a scale keeps a note in two octaves, and the user's own names")
{
    const auto own = ownNames();
    const auto key = *modal::core::parseKey("C major", modal::core::builtInScales());
    const auto moved = [&](std::string_view text, int degrees)
    {
        return chordText(transposedChordInKey(*parseChord(text, own), key, degrees, own), &key,
                         own);
    };
    CHECK(moved("C8", 1) == "D(1 b3 5 8)");
    CHECK(moved("C8", 4) == "G8");
    CHECK(moved("C458", 1) == "D458");
    CHECK(moved("C34", 1) == "Dm34");
    CHECK(moved("C34", 4) == "G34");
    CHECK(moved("C", 1) == "Dm");
}
