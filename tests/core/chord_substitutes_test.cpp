// SPDX-License-Identifier: GPL-3.0-or-later

// Chords to try in place of another.

#include <modal/core/chord_substitutes.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace modal::core;

namespace
{

using Kind = ChordSubstitute::Kind;
using Names = std::vector<std::string>;

// The substitutes for a chord in a key, "" for none, between two others, "" for none.
struct Offered
{
    Offered(std::string_view chord, std::string_view keyText, std::string_view beforeText = "",
            std::string_view afterText = "")
        : key{parseKey(keyText, builtInScales())}
        , before{parseChord(beforeText)}
        , after{parseChord(afterText)}
        , all{chordSubstitutes(
              parseChord(chord).value(),
              {before ? &*before : nullptr, after ? &*after : nullptr, key ? &*key : nullptr, {}})}
    {
    }

    std::string name(const ChordSubstitute& each) const
    {
        return chordText(each.chord, key ? &*key : nullptr);
    }

    // Of one kind, in the order offered.
    Names ordered(Kind kind) const
    {
        Names names;
        for (const auto& each : all)
        {
            if (each.kind == kind)
            {
                names.push_back(name(each));
            }
        }
        return names;
    }

    Names of(Kind kind) const
    {
        auto names = ordered(kind);
        std::ranges::sort(names);
        return names;
    }

    const ChordSubstitute* find(std::string_view wanted) const
    {
        const auto found = std::ranges::find_if(all, [&](const ChordSubstitute& each)
                                                { return name(each) == wanted; });
        return found == all.end() ? nullptr : &*found;
    }

    std::string reason(std::string_view wanted) const
    {
        const auto* found = find(wanted);
        return found ? found->reason : "not offered";
    }

    std::optional<Key> key;
    std::optional<Chord> before;
    std::optional<Chord> after;
    std::vector<ChordSubstitute> all;
};

} // namespace

TEST_CASE("chord substitutes: Am7 before FMaj7 in C major has one of each kind that suits it")
{
    const Offered offered{"Am7", "C major", "", "FMaj7"};
    CHECK(offered.of(Kind::Colour) == Names{"A7sus4", "Am", "Am11", "Am9", "Amadd9", "Asus4"});
    // FMaj7, the third below, is the next chord already.
    CHECK(offered.of(Kind::Shares) == Names{"CMaj7"});
    CHECK(offered.reason("CMaj7") == "relative major");
    CHECK(offered.of(Kind::Tritone).empty());
    CHECK(offered.of(Kind::Borrowed) == Names{"AbMaj7"});
    CHECK(offered.reason("AbMaj7") == "from C minor");
    CHECK(offered.of(Kind::Follows).empty());
    CHECK(offered.of(Kind::Leads) == Names{"C7", "Edim7", "Gb7"});
    CHECK(offered.reason("C7") == "dominant of FMaj7");
    CHECK(offered.reason("Gb7") == "tritone sub of C7");
    CHECK(offered.reason("Edim7") == "a semitone below FMaj7");
}

TEST_CASE("chord substitutes: colours keep to the key's notes")
{
    // No F#, so no ninth on E.
    CHECK(Offered{"Em", "C major"}.of(Kind::Colour) == Names{"E7sus4", "Em7", "Esus4"});
    CHECK(Offered{"F", "C major"}.of(Kind::Colour) ==
          Names{"F6", "F69", "FMaj7", "FMaj9", "Fadd9", "Fsus2"});
    // The seventh the key has there.
    const Offered mixolydian{"C", "C mixolydian"};
    CHECK(mixolydian.find("C7"));
    CHECK_FALSE(mixolydian.find("CMaj7"));
    // Plainer ones are always there.
    CHECK(Offered{"Dm9", "C major"}.find("Dm"));
}

TEST_CASE("chord substitutes: a dominant has its tensions, its third above and its tritone sub")
{
    const Offered offered{"G7", "C major"};
    CHECK(offered.of(Kind::Colour) == Names{"G", "G13", "G7alt", "G7b9", "G7sus4", "G9"});
    CHECK(offered.of(Kind::Shares) == Names{"Bm7b5"});
    CHECK(offered.of(Kind::Tritone) == Names{"Db7"});
    CHECK(offered.reason("Db7") == "tritone sub of G7");

    // Into a minor chord, those of its key.
    const Offered minor{"E7", "A minor", "", "Am"};
    CHECK(minor.find("E7b9"));
    CHECK(minor.find("E7b13"));
    CHECK_FALSE(minor.find("E13"));

    // A plain chord on the fifth is the dominant too; the same chord as I isn't.
    CHECK(Offered{"G", "C major"}.of(Kind::Tritone) == Names{"Db7"});
    CHECK(Offered{"G", "G major"}.of(Kind::Tritone).empty());
}

TEST_CASE("chord substitutes: one is borrowed from the parallel minor or major")
{
    CHECK(Offered{"F", "C major"}.of(Kind::Borrowed) == Names{"Fm"});
    CHECK(Offered{"Fm7", "C minor"}.of(Kind::Borrowed) == Names{"FMaj7"});
    // Not where there's no key, or the chord isn't in it.
    CHECK(Offered{"F", ""}.of(Kind::Borrowed).empty());
    CHECK(Offered{"Db7", "C major"}.of(Kind::Borrowed).empty());
}

TEST_CASE("chord substitutes: the chord before says what's expected after it")
{
    const Offered afterE7{"Am7", "C major", "E7"};
    CHECK(afterE7.of(Kind::Follows) == Names{"AMaj7"});
    CHECK(afterE7.reason("AMaj7") == "where E7 resolves, but major");
    // The deceptive one is the third below already.
    CHECK(afterE7.reason("FMaj7") == "a third below");

    const Offered afterG7{"F", "C major", "G7"};
    CHECK(afterG7.reason("C") == "where G7 resolves");
    CHECK(afterG7.reason("Cm") == "where G7 resolves, but minor");

    CHECK(Offered{"F", "C major", "Dm7"}.reason("G7") == "ii\xE2\x80\x93V after Dm7");
    // Am7 to D7 only on the way to G.
    CHECK(Offered{"F", "C major", "Am7"}.reason("D7") == "not offered");
    CHECK(Offered{"F", "C major", "Am7", "G"}.reason("D7") == "ii\xE2\x80\x93V after Am7");

    CHECK(Offered{"G", "C major", "Em7", "Dm7"}.reason("Ebdim7") == "passing from Em7 to Dm7");
}

TEST_CASE("chord substitutes: before a dominant there's its ii")
{
    CHECK(Offered{"C", "C major", "", "G7"}.reason("Dm7") == "ii\xE2\x80\x93V into G7");
    CHECK(Offered{"Cm", "C minor", "", "G7"}.reason("Dm7b5") == "ii\xE2\x80\x93V into G7");
}

TEST_CASE("chord substitutes: never the chord itself, its neighbours or one another")
{
    for (const std::string_view chord : {"C", "Am7", "G7", "Bm7b5", "Bdim7", "Caug", "C(1 5)",
                                         "Dsus4", "G7alt", "F#m11", "Db7", "C/E", "F/G"})
    {
        for (const std::string_view key : {"", "C major", "Eb minor", "A blues", "F# major"})
        {
            for (const std::string_view before : {"", "E7", "Dm7", "C#dim7"})
            {
                for (const std::string_view after : {"", "FMaj7", "G7", "Cm"})
                {
                    CAPTURE(chord, key, before, after);
                    const Offered offered{chord, key, before, after};
                    CHECK(offered.all.size() >= 3);
                    CHECK(offered.all.size() <= 18);
                    Names names;
                    for (const auto& each : offered.all)
                    {
                        const auto name = writtenChord(each.chord);
                        CAPTURE(name);
                        CHECK(parseChord(name) == each.chord);
                        CHECK(name != chord);
                        CHECK(name != before);
                        CHECK(name != after);
                        CHECK(std::ranges::find(names, name) == names.end());
                        CHECK_FALSE(each.reason.empty());
                        CHECK(each.before.has_value() == !before.empty());
                        CHECK(each.after.has_value() == !after.empty());
                        names.push_back(name);
                    }
                    CHECK(std::ranges::is_sorted(offered.all, {}, &ChordSubstitute::kind));
                }
            }
        }
    }
}

TEST_CASE("chord substitutes: a slash chord's colours keep its bass where it's still an inversion")
{
    const Offered offered{"C/E", "C major"};
    CHECK(offered.find("CMaj7/E"));
    CHECK(offered.find("C6/E"));
    CHECK_FALSE(offered.find("Csus4/E"));
    // A bass outside the chord is kept under them all.
    CHECK(Offered{"F/G", "C major"}.find("FMaj7/G"));
}

TEST_CASE("chord substitutes: each says how it moves from the chord before and to the one after")
{
    const Offered offered{"Am7", "C major", "Am", "FMaj7"};
    const auto* c7 = offered.find("C7");
    REQUIRE(c7);
    CHECK(c7->before == ChordMove{2, 3}); // C and E, up a minor third
    CHECK(c7->after == ChordMove{2, 5});  // C and E, up a fourth
    CHECK(chordMove(parseChord("C").value(), parseChord("G").value()) == ChordMove{1, -5});
    CHECK(chordMove(parseChord("C").value(), parseChord("F#").value()) == ChordMove{0, 6});
}

TEST_CASE("chord substitutes: those of a kind that move least come first")
{
    // Am has two of F's notes and Em none of them, but two of G's, with the other a tone away.
    CHECK(Offered{"C", "C major"}.ordered(Kind::Shares) == Names{"Em", "Am"});
    CHECK(Offered{"C", "C major", "", "F"}.ordered(Kind::Shares) == Names{"Am", "Em"});
    CHECK(Offered{"C", "C major", "F", ""}.ordered(Kind::Shares) == Names{"Am", "Em"});
    CHECK(Offered{"C", "C major", "", "G"}.ordered(Kind::Shares) == Names{"Em", "Am"});
}
