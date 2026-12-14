// SPDX-License-Identifier: GPL-3.0-or-later

// Chord objects in the piano roll.

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

core::ChordObject chordObject(std::string_view name, core::Tick start, core::Tick length)
{
    core::ChordObject object;
    object.start = start;
    object.length = length;
    object.chord = *core::parseChord(name);
    return object;
}

// Four bars of 4/4 and a Keys track: a C chord object over bar 1 at C4, as C4 E4 G4, an E4
// note of its own on bar 1's third beat, and a muted F chord object over bar 2.
core::Song keys(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Keys");
    song.updateEvents(id, [&](core::EventList& events)
                      { events.insert({2 * q, core::Note{64, 90, q}}); });
    song.addChordObject(id, chordObject("C", 0, 4 * q));
    auto f = chordObject("F", 4 * q, 4 * q);
    f.muted = true;
    song.addChordObject(id, f);
    return song;
}

struct Chords
{
    explicit Chords(core::Ppqn ppqn = core::kPpqn)
        : q{ppqn.quarter()}
        , document{keys(ppqn)}
    {
        registry.add(windowCommands());
        ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        type(U"gr"); // on bar 1, at the E4, the middle of the track's notes
    }

    // Keys typed, \t for Tab, \n for Enter and \x1b for Escape.
    void type(std::u32string_view keys)
    {
        for (const char32_t each : keys)
            ws.handle(each == U'\t'     ? Key::of(NamedKey::Tab)
                      : each == U'\n'   ? Key::of(NamedKey::Enter)
                      : each == U'\x1b' ? Key::of(NamedKey::Escape)
                                        : Key::typed(each),
                      0);
    }

    const PianoRollView& view() const { return ws.pianoRoll(); }

    // An inspector field's value, or none.
    std::optional<std::string> field(std::string_view heading) const
    {
        for (const auto& each : view().inspection().fields)
            if (each.heading == heading)
                return each.value;
        return std::nullopt;
    }

    bool shows(std::u32string_view text)
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text == text)
                    return true;
        return false;
    }

    core::Tick q;
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("the cursor is on a chord object between its lowest and highest notes")
{
    Chords t{MODAL_ANY_PPQN()};
    REQUIRE(t.view().cursor().pitch == 64);
    CHECK(t.view().currentChordObject() == 0);
    CHECK(t.view().inspection().kind == "Chord");
    CHECK(t.field("Chord") == "C");
    CHECK(t.field("Register") == "C4");
    CHECK(t.field("Inversion") == "0");
    CHECK(t.field("Shape") == "none");
    CHECK(t.field("Leading") == "off");
    CHECK(t.field("Velocity") == "100");
    CHECK(t.field("Notes") == "C4 E4 G4");
    CHECK(t.shows(U"C"));
    CHECK(t.shows(U"F"));

    SECTION("up to its highest note and down to its lowest")
    {
        t.type(U"kkk"); // G4
        CHECK(t.view().currentChordObject() == 0);
        t.type(U"k"); // G#4
        CHECK_FALSE(t.view().currentChordObject());
        CHECK(t.view().inspection().kind == "No note");
        t.type(U"jjjjjjjj"); // C4
        CHECK(t.view().currentChordObject() == 0);
        t.type(U"j");
        CHECK_FALSE(t.view().currentChordObject());
    }

    SECTION("a note of the track's own there is current rather than the object")
    {
        t.type(U"\t");
        REQUIRE(t.view().cursor().tick == 2 * t.q);
        CHECK_FALSE(t.view().currentChordObject());
        CHECK(t.view().inspection().kind == "Note");
    }

    SECTION("a muted one is shown so")
    {
        t.type(U"]b"); // E4, below it
        CHECK_FALSE(t.view().currentChordObject());
        t.type(U"k");
        CHECK(t.view().currentChordObject() == 1);
        CHECK(t.view().inspection().muted);
        CHECK(t.field("Notes") == "F4 A4 C5"); // as it would play, F nearest C4
    }
}
