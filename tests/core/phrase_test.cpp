// SPDX-License-Identifier: GPL-3.0-or-later

// Reading a phrase typed as text into notes.

#include "support/ppqn.hpp"

#include <modal/core/phrase.hpp>

#include <catch2/catch_test_macros.hpp>

#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

using Pitches = std::vector<int>;
using Ticks = std::vector<Tick>;

// Phrases read in 4/4 unless told otherwise, from the start of bar 1, nearest middle C.
struct Typing
{
    explicit Typing(Ppqn ppqn)
        : meter{ppqn}
        , q{ppqn.quarter()}
    {
    }

    std::variant<Phrase, PhraseError> read(std::string_view text) const
    {
        return readPhrase(text, {.meter = meter,
                                 .at = at,
                                 .nearest = nearest,
                                 .length = length,
                                 .velocity = 90,
                                 .own = own,
                                 .unfinished = unfinished});
    }
    Phrase phrase(std::string_view text) const
    {
        auto result = read(text);
        if (const auto* error = std::get_if<PhraseError>(&result))
        {
            FAIL(error->message);
        }
        return std::get<Phrase>(result);
    }
    PhraseError error(std::string_view text) const
    {
        auto result = read(text);
        REQUIRE(std::holds_alternative<PhraseError>(result));
        return std::get<PhraseError>(result);
    }
    Pitches pitches(std::string_view text) const
    {
        Pitches result;
        for (const auto& event : phrase(text).notes)
            result.push_back(std::get<Note>(event.data).pitch);
        return result;
    }
    // Each note's start and length, in order.
    Ticks starts(std::string_view text) const
    {
        Ticks result;
        for (const auto& event : phrase(text).notes)
            result.push_back(event.tick);
        return result;
    }
    Ticks lengths(std::string_view text) const
    {
        Ticks result;
        for (const auto& event : phrase(text).notes)
            result.push_back(std::get<Note>(event.data).duration);
        return result;
    }

    // The chord objects named, each one's start, length and register.
    std::vector<ChordObject> chords(std::string_view text) const { return phrase(text).chords; }
    Ticks chordStarts(std::string_view text) const
    {
        Ticks result;
        for (const auto& object : chords(text))
            result.push_back(object.start);
        return result;
    }
    Ticks chordLengths(std::string_view text) const
    {
        Ticks result;
        for (const auto& object : chords(text))
            result.push_back(object.length);
        return result;
    }
    Pitches registers(std::string_view text) const
    {
        Pitches result;
        for (const auto& object : chords(text))
            result.push_back(object.registerPitch);
        return result;
    }

    MeterMap meter;
    Tick q;
    Tick at = 0;
    int nearest = 60;
    NoteFraction length{1, 4};
    bool unfinished = false;
    std::vector<OwnChord> own;
};

Chord chord(std::string_view name)
{
    const auto read = parseChord(name);
    REQUIRE(read);
    return *read;
}

} // namespace

TEST_CASE("a phrase is read as LilyPond writes notes, lengths lasting until changed")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto phrase = t.phrase("c4 d e f | g2 g");
    CHECK(t.pitches("c4 d e f | g2 g") == Pitches{60, 62, 64, 65, 67, 67});
    CHECK(t.starts("c4 d e f | g2 g") == Ticks{0, q, 2 * q, 3 * q, 4 * q, 6 * q});
    CHECK(t.lengths("c4 d e f | g2 g") == Ticks{q, q, q, q, 2 * q, 2 * q});
    CHECK(phrase.end == 8 * q);
    CHECK(phrase.last == 67);
    CHECK(std::get<Note>(phrase.notes[0].data).velocity == 90);
    // A first note without a length has the default note's.
    t.length = NoteFraction{1, 8};
    CHECK(t.lengths("c d4 e") == Ticks{q / 2, q, q});
    // Capitals are the same notes.
    CHECK(t.pitches("C D E") == Pitches{60, 62, 64});
}

TEST_CASE("each note of a phrase is the nearest of its letter to the one before")
{
    Typing t{MODAL_ANY_PPQN()};
    CHECK(t.pitches("c f") == Pitches{60, 65}); // a fourth up
    CHECK(t.pitches("c g") == Pitches{60, 55}); // a fifth up is a fourth down
    CHECK(t.pitches("c b") == Pitches{60, 59});
    CHECK(t.pitches("c g'") == Pitches{60, 67});
    CHECK(t.pitches("c c' c,") == Pitches{60, 72, 60});
    CHECK(t.pitches("c''") == Pitches{84});
    CHECK(t.pitches("c,,") == Pitches{36});
    CHECK(t.pitches("a b c d e f g a") == Pitches{57, 59, 60, 62, 64, 65, 67, 69});
    // The first from the pitch it's nearest, the cursor's.
    t.nearest = 67;
    CHECK(t.pitches("a") == Pitches{69});
    CHECK(t.pitches("c") == Pitches{72});
    CHECK(t.pitches("d") == Pitches{62});
    t.nearest = 61; // C#4, on the staff as a C
    CHECK(t.pitches("b") == Pitches{59});
    CHECK(t.phrase("c e g").last == 67);
}

TEST_CASE("a letter in a phrase is always its own pitch, whatever its sharp or flat")
{
    Typing t{MODAL_ANY_PPQN()};
    CHECK(t.pitches("c# db") == Pitches{61, 61});
    CHECK(t.pitches("eb bb") == Pitches{63, 58});
    CHECK(t.pitches("e b") == Pitches{64, 59}); // a space keeps B from being E's flat
    CHECK(t.pitches("cb b#") == Pitches{59, 60});
    CHECK(t.pitches("f# g#'") == Pitches{66, 80});
}

TEST_CASE("a phrase's lengths may be dotted or triplets, and rests leave time")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    CHECK(t.lengths("c8. d16") == Ticks{3 * q / 4, q / 4});
    CHECK(t.starts("c8. d16 e2..") == Ticks{0, 3 * q / 4, q});
    CHECK(t.lengths("c2..") == Ticks{7 * q / 2});
    CHECK(t.starts("c8t d e f4") == Ticks{0, q / 3, 2 * q / 3, q});
    CHECK(t.starts("c4 r8 d8 r e") == Ticks{0, 3 * q / 2, 5 * q / 2});
    CHECK(t.starts("r4 c") == Ticks{q});
    CHECK(t.phrase("c4 r2").end == 3 * q);
    CHECK(t.pitches("c1 d2 e4 f8 g16 a32 b64").size() == 7);
    // Triplets add up without drifting, at any resolution.
    CHECK(t.phrase("c16t d e f g a b c d e f g").end == q * 2);
}

TEST_CASE("a tie in a phrase makes one note of two, across a bar line too")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    CHECK(t.lengths("c2~ c8 d") == Ticks{5 * q / 2, q / 2});
    CHECK(t.starts("c2~ c8 d") == Ticks{0, 5 * q / 2});
    CHECK(t.lengths("c4~ c~ c") == Ticks{3 * q});
    t.at = 3 * q;
    CHECK(t.lengths("c4~ | c1 | ") == Ticks{5 * q});
    t.at = 0;
    CHECK(t.lengths("<c e>4~ <e c>8") == Ticks{3 * q / 2, 3 * q / 2});
}

TEST_CASE("a chord in a phrase is struck together, the next note going from its first")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    CHECK(t.pitches("<c e g>2 d") == Pitches{60, 64, 67, 62});
    CHECK(t.starts("<c e g>2 d") == Ticks{0, 0, 0, 2 * q});
    CHECK(t.lengths("<c e g>2 d") == Ticks{2 * q, 2 * q, 2 * q, 2 * q});
    CHECK(t.pitches("<c e g c>") == Pitches{60, 64, 67, 72}); // each from the one before
    CHECK(t.pitches("<c e g c'>") == Pitches{60, 64, 67, 84});
    CHECK(t.pitches("< g b d >") == Pitches{55, 59, 62});
    CHECK(t.pitches("<g, b d>") == Pitches{43, 47, 50});
    CHECK(t.phrase("<c e g>").last == 60);
}

TEST_CASE("a bar check in a phrase must fall on a bar line, a pickup and other meters too")
{
    Typing t{MODAL_ANY_PPQN()};
    t.at = t.q; // a pickup of three beats
    CHECK(t.pitches("c4 d e | f").size() == 4);
    t.at = 0;
    CHECK(t.error("c4 d e | f").message == "The 1st | is 1/4 short of bar 2");
    CHECK(t.error("c4 | d").message == "The 1st | is 1/4 into bar 1");
    const auto off = t.error("c1 | c8 | c");
    CHECK(off.message == "The 2nd | is 1/8 into bar 2");
    CHECK(off.at == 8);
    t.meter.set(0, {3, 4});
    CHECK(t.pitches("c4 d e | f g a |").size() == 6);
}

TEST_CASE("a phrase that can't be read is refused, saying what and where")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto unreadable = t.error("c4 h e");
    CHECK(unreadable.message == "Can't read \"h\", the 2nd in the phrase");
    CHECK(unreadable.at == 3);
    CHECK(t.error("c4x").message == "Can't read \"c4x\", the 1st in the phrase");
    CHECK(t.error("   ").message == "Nothing to enter: type notes, as c4 d e f");
    CHECK(t.error("c3").message == "\"c3\": a length is 1, 2, 4, 8, 16, 32 or 64");
    CHECK(t.error("c.").message == "\"c.\": a dot goes after a length, as 8.");
    CHECK(t.error("c8.t").message == "\"c8.t\": dotted once or twice, or a triplet");
    CHECK(t.error("c4~ d").message == "\"d\" after a tie isn't the same note");
    CHECK(t.error("c4~ r").message == "\"r\" after a tie isn't the same note");
    CHECK(t.error("c4 d~").message == "\"d~\" is tied to nothing after it");
    CHECK(t.error("<c e g").message == "The chord \"<c e g\" isn't closed with >");
    CHECK(t.error("<c <e>").message == "A chord can't hold another: \"<e>\"");
    CHECK(t.error("<c r>").message == "A chord holds notes, not rests: \"r>\"");
    CHECK(t.error("<c4 e>").message == "A chord's length and tie go after its >, as <c e g>2~");
    CHECK(t.error("c e>").message == "\"e>\" closes a chord that wasn't opened with <");
    CHECK(t.error("<>").message == "A chord needs notes: \"<>\"");
    CHECK(t.error("<c c>").message == "A chord has \"c>\"'s note twice");
    CHECK(t.error("c''''''").message == "\"c''''''\" is above the highest note, G9");
    CHECK(t.error("c,,,,,,").message == "\"c,,,,,,\" is below the lowest note, C-1");
}

TEST_CASE("a phrase as typed so far may end in an open chord or a tie")
{
    Typing t{MODAL_ANY_PPQN()};
    t.unfinished = true;
    const auto open = t.phrase("c4 <e g");
    CHECK(t.pitches("c4 <e g") == Pitches{60, 64, 67});
    CHECK(t.starts("c4 <e g") == Ticks{0, t.q, t.q});
    CHECK(open.end == t.q); // it moves on as the chord's closed
    CHECK(t.phrase("c4 <").end == t.q);
    CHECK(t.lengths("c4~") == Ticks{t.q});
    // Other mistakes are still mistakes.
    CHECK(t.error("c4 h").message == "Can't read \"h\", the 2nd in the phrase");
}

TEST_CASE("a phrase as typed so far says what typing on could change")
{
    Typing t{MODAL_ANY_PPQN()};
    t.unfinished = true;
    CHECK(t.phrase("").notes.empty());
    CHECK(t.phrase("  ").end == 0);

    const auto tail = t.phrase("c4 <e g>").tail;
    CHECK(tail.from == 3);
    CHECK(tail.open); // a length may follow
    CHECK_FALSE(tail.unclosed);
    CHECK(tail.struck == std::vector<std::size_t>{1, 2});
    CHECK(t.phrase("c4 <e g").tail.unclosed);
    CHECK_FALSE(t.phrase("c4 ").tail.open);
    CHECK_FALSE(t.phrase("c4~").tail.open);
    CHECK_FALSE(t.phrase("c4 d e f |").tail.open);
    CHECK(t.phrase("c4 r").tail.struck.empty());
    CHECK(t.phrase("c4~ c").tail.struck == std::vector<std::size_t>{0});

    // Mistakes the next key could put right, and where the note they're in starts.
    for (const auto* text : {"d c3", "d c6", "d r3", "c#~c", "d <c c", "<c e>~ <c"})
    {
        CAPTURE(text);
        CHECK(t.error(text).tail.open);
    }
    CHECK(t.error("d c3").tail.from == 2);
    t.nearest = 127;
    CHECK(t.error("a").tail.open); // a, may follow
    t.nearest = 60;
    // And those it couldn't.
    for (const auto* text : {"c5", "c3 ", "c3.", "c.", "c h", "c#~c4", "c#~c ", "c4 d |", "c >"})
    {
        CAPTURE(text);
        CHECK_FALSE(t.error(text).tail.open);
    }
}

TEST_CASE("a chord's name in quotes in a phrase is a chord object, with a length as a note has")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto text = "\"Dm7\"2 \"G7\"2 | \"Cmaj7\"1";
    const auto phrase = t.phrase(text);
    CHECK(phrase.notes.empty());
    REQUIRE(phrase.chords.size() == 3);
    CHECK(phrase.chords[0].chord == chord("Dm7"));
    CHECK(phrase.chords[2].chord == chord("Cmaj7"));
    CHECK(t.chordStarts(text) == Ticks{0, 2 * q, 4 * q});
    CHECK(t.chordLengths(text) == Ticks{2 * q, 2 * q, 4 * q});
    CHECK(phrase.end == 8 * q);
    // The default voicing, at the default note's velocity.
    CHECK(phrase.chords[0].velocity == 90);
    CHECK(phrase.chords[0].inversion == 0);
    CHECK(phrase.chords[0].shape == ChordObject::Shape::None);
    CHECK_FALSE(phrase.chords[0].nearest);

    // Lengths last from notes to chords and back, the first from the default note's.
    t.length = NoteFraction{1, 8};
    CHECK(t.chordLengths("\"C\" \"F\"4") == Ticks{q / 2, q});
    CHECK(t.lengths("\"C\"2 e") == Ticks{2 * q});
    CHECK(t.chordStarts("c4 \"F\" r \"G\"") == Ticks{q, 3 * q});

    // Whatever , h c reads, spaces and all, and names of the user's own.
    CHECK(t.chords("\"G/B\"")[0].chord == chord("G/B"));
    CHECK(t.chords("\"C7alt(b9 b13)\"1")[0].chord == chord("C7alt(b9 b13)"));
    CHECK(t.chords("\" Am7 \"")[0].chord == chord("Am7"));
    t.own.push_back(std::get<OwnChord>(parseOwnChord("8", "1 3 5 8")));
    CHECK(t.chords("\"C8\"")[0].chord.above == std::vector<int>{4, 7, 12});
}

TEST_CASE("chords named in a phrase keep one register, the first placed by the note before")
{
    Typing t{MODAL_ANY_PPQN()};
    // A progression stays where it is, rather than climbing by fourths.
    CHECK(t.registers("\"Dm7\" \"G7\" \"Cmaj7\" \"Fmaj7\"") == Pitches{60, 60, 60, 60});
    CHECK(t.registers("\"C\" r \"F\"") == Pitches{60, 60});
    // The first from the pitch a first note would go nearest.
    t.nearest = 67;
    CHECK(t.registers("\"C\"") == Pitches{67});
    t.nearest = 60;
    // After a note, that note.
    CHECK(t.registers("c'4 \"G7\"") == Pitches{72});
    CHECK(t.registers("\"C\" e \"F\"") == Pitches{60, 64});
    CHECK(t.registers("<a c e> \"F\"") == Pitches{57});
    // Octave marks after the quote move it, and the chords after.
    CHECK(t.registers("\"C\" \"F\"' \"G\"") == Pitches{60, 72, 72});
    CHECK(t.registers("\"C\", \"F\"4") == Pitches{48, 48});
}

TEST_CASE("a note after a chord named in a phrase goes from the chord's lowest note")
{
    Typing t{MODAL_ANY_PPQN()};
    // G's lowest note is the G nearest middle C, G3; G/B's is the B, B3.
    CHECK(t.phrase("\"G\"").last == 55);
    CHECK(t.pitches("\"G\" d") == Pitches{50});
    CHECK(t.phrase("\"G/B\"").last == 59);
    CHECK(t.pitches("\"G/B\" d") == Pitches{62});
    CHECK(t.pitches("\"G/B\" d'") == Pitches{74});
}

TEST_CASE("a tie in a phrase makes one chord object of the same chord named twice")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    CHECK(t.chordLengths("\"C\"1~ | \"C\"1") == Ticks{8 * q});
    CHECK(t.phrase("\"C\"1~ | \"C\"1").end == 8 * q);
    CHECK(t.chordLengths("\"C\"4~ \"C\"~ \"C\" \"F\"") == Ticks{3 * q, q});
    CHECK(t.chordLengths("\"C#\"2~ \"Db\"2") == Ticks{4 * q}); // the same notes
    CHECK(t.error("\"C\"1~ \"D\"1").message == "\"D\"1 after a tie isn't the same chord");
    CHECK(t.error("\"C\"1~ c").message == "\"c\" after a tie isn't the same chord");
    CHECK(t.error("\"C\"1~ r").message == "\"r\" after a tie isn't the same chord");
    CHECK(t.error("c1~ \"C\"").message == "\"C\" after a tie isn't the same note");
    CHECK(t.error("\"C\"1~").message == "\"C\"1~ is tied to nothing after it");
}

TEST_CASE("a chord's name in a phrase that can't be read is refused, saying what and where")
{
    Typing t{MODAL_ANY_PPQN()};
    const auto unreadable = t.error("c4 \"Xm9\"2 e");
    CHECK(unreadable.message == "Can't read \"Xm9\" as a chord, the 2nd in the phrase");
    CHECK(unreadable.at == 3);
    // A name with spaces in it is one word.
    CHECK(t.error("\"C7alt(b9 b13)\" h").message == "Can't read \"h\", the 2nd in the phrase");
    CHECK(t.error("\"Em9 e").message == "The chord's name \"Em9 e isn't closed with \"");
    CHECK(t.error("\"\"2").message == "A chord's name goes between the quotes, as \"Am7\"");
    CHECK(t.error("<c \"F\">").message == "A chord's name can't go inside < >: \"F\">");
    CHECK(t.error("\"C\"3").message == "\"C\"3: a length is 1, 2, 4, 8, 16, 32 or 64");
    CHECK(t.error("\"C\"''''''").message == "\"C\"'''''' is above the highest note, G9");
    CHECK(t.error("\"C\",,,,,,").message == "\"C\",,,,,, is below the lowest note, C-1");
}

TEST_CASE("a chord's name as typed so far is open until its closing quote")
{
    Typing t{MODAL_ANY_PPQN()};
    t.unfinished = true;
    const auto naming = t.phrase("c4 \"Em");
    CHECK(naming.chords.empty());
    CHECK(naming.end == t.q);
    CHECK(naming.tail.naming);
    CHECK(naming.tail.open);
    CHECK(naming.tail.from == 3);
    CHECK(naming.tail.struck.empty()); // nothing to hear yet
    CHECK(t.phrase("c4 \"").tail.naming);

    const auto closed = t.phrase("c4 \"Em9\"").tail;
    CHECK_FALSE(closed.naming);
    CHECK(closed.open); // a length may follow
    CHECK(closed.chord == std::size_t{0});
    CHECK(closed.struck.empty());
    CHECK(t.phrase("\"C\"1~ \"C").tail.naming);
    CHECK(t.phrase("\"C\"1~ \"C\"").tail.chord == std::size_t{0});
    CHECK_FALSE(t.phrase("\"C\" e").tail.chord);
    CHECK(t.lengths("\"C\"1~").empty());

    // Mistakes the next key could put right, and those it couldn't.
    CHECK(t.error("\"C\"3").tail.open);
    CHECK(t.error("\"C\"''''''").tail.open);
    CHECK_FALSE(t.error("\"Xm9\"").tail.open);
    CHECK_FALSE(t.error("\"C\"1~ \"D\"").tail.open);
}
