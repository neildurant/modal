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

    MeterMap meter;
    Tick q;
    Tick at = 0;
    int nearest = 60;
    NoteFraction length{1, 4};
    bool unfinished = false;
};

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
