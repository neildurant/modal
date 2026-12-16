// SPDX-License-Identifier: GPL-3.0-or-later

// Entering a phrase typed as text, with , p and :phrase.

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// Four bars of 4/4 and a Lead track, its default note a 1/4 at velocity 90, with a C4 on
// bar 4's first beat.
core::Song lead(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Lead");
    song.updateTrack(id,
                     [](core::Track& track)
                     {
                         track.grid = core::NoteFraction{1, 4};
                         track.noteLength = core::NoteFraction{1, 4};
                         track.noteVelocity = 90;
                     });
    song.updateEvents(id, [&](core::EventList& events)
                      { events.insert({12 * q, core::Note{60, 70, q}}); });
    return song;
}

struct Phrases
{
    explicit Phrases(core::Ppqn ppqn = core::kPpqn)
        : q{ppqn.quarter()}
        , document{lead(ppqn)}
        , track{document.song().tracks()[0]->id()}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { said = registry.runLine(line).message; });
        ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        ws.show(ViewKind::PianoRoll);
        goTo(0);
        REQUIRE(cursor().pitch == 60); // the middle of the track's notes
    }

    // Along the piano roll's grid to a time.
    void goTo(core::Tick tick)
    {
        for (int i = 0; i < 64 && cursor().tick != tick; ++i)
            type(cursor().tick < tick ? U"l" : U"h");
        REQUIRE(cursor().tick == tick);
    }

    SongCursor cursor() const { return ws.pianoRoll().cursor(); }
    std::string promptText() const { return encodeUtf8(ws.commandLine().text()); }

    // Keys typed, \n for Enter, \x1b for Escape and ^ for Up.
    void type(std::u32string_view keys)
    {
        for (const char32_t each : keys)
            ws.handle(each == U'\n'     ? Key::of(NamedKey::Enter)
                      : each == U'\x1b' ? Key::of(NamedKey::Escape)
                      : each == U'^'    ? Key::of(NamedKey::Up)
                                        : Key::typed(each),
                      0);
    }

    struct Played
    {
        core::Tick at;
        int pitch;
        core::Tick length;

        friend bool operator==(const Played&, const Played&) = default;
    };
    // The track's notes but the one it began with.
    std::vector<Played> notes() const
    {
        std::vector<Played> found;
        for (const auto& event : document.song().events(track).all())
            if (const auto* note = std::get_if<core::Note>(&event.data);
                note && note->velocity != 70)
            {
                CHECK(note->velocity == 90);
                found.push_back({event.tick, note->pitch, note->duration});
            }
        return found;
    }

    core::Tick q;
    std::string said; // by the last command typed at the : prompt
    core::Document document;
    core::TrackId track;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("the leader then p enters a phrase at the cursor and moves past it")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.goTo(4 * q);
    t.type(U",pc4 d e f | g2 g\n");
    CHECK(t.ws.message() == "Entered 6 notes in Lead at bar 2");
    const std::vector<Phrases::Played> phrase{{4 * q, 60, q},     {5 * q, 62, q},
                                              {6 * q, 64, q},     {7 * q, 65, q},
                                              {8 * q, 67, 2 * q}, {10 * q, 67, 2 * q}};
    CHECK(t.notes() == phrase);
    CHECK(t.cursor().tick == 12 * q);
    CHECK(t.cursor().pitch == 67);

    SECTION("as one undo step")
    {
        t.type(U"u");
        CHECK(t.notes().empty());
        CHECK_FALSE(t.document.canUndo());
    }

    SECTION("leaving the register alone")
    {
        CHECK(t.ws.registerArea().empty());
    }
}

TEST_CASE("a phrase goes on from the one before, and . enters it again")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.type(U",pe8 d\n");
    t.type(U".");
    CHECK(t.notes() ==
          std::vector<Phrases::Played>{
              {0, 64, q / 2}, {q / 2, 62, q / 2}, {q, 64, q / 2}, {q + q / 2, 62, q / 2}});
    CHECK(t.ws.message().starts_with("Entered 2 notes in Lead at 1:2:0"));
    t.type(U"u");
    CHECK(t.notes().size() == 2);
}

TEST_CASE("Up recalls earlier phrases, and . repeats the one recalled and changed")
{
    Phrases t;
    const auto q = t.q;
    t.type(U",pc d\n,pe\n");
    REQUIRE(t.notes().size() == 3);
    t.type(U",p^^ e\n"); // c d e
    REQUIRE(t.notes().size() == 6);
    t.goTo(13 * q);
    t.type(U"."); // not what Up, Up gives now
    const auto notes = t.notes();
    REQUIRE(notes.size() == 9);
    CHECK(notes[6].pitch == 60);
    CHECK(notes[7].pitch == 62);
    CHECK(notes[8].pitch == 64);

    // Kept apart from the : prompt's lines.
    t.type(U":^");
    CHECK(t.promptText().empty());
    t.type(U"\x1b");
}

TEST_CASE("a phrase that can't be entered is refused whole, and kept to put right")
{
    Phrases t;
    const auto version = t.document.version();
    SECTION("not read")
    {
        t.type(U",pc d h\n");
        CHECK(t.ws.message() == "Can't read \"h\", the 3rd in the phrase");
        CHECK(t.document.version() == version);
        t.type(U",p^");
        CHECK(t.promptText() == "c d h");
        t.type(U"\x1b");
        CHECK(t.document.version() == version);
    }
    SECTION("onto a note of its pitch")
    {
        t.goTo(11 * t.q);
        t.type(U",pd c\n");
        CHECK(t.ws.message() == "Would overlap the C4 at 4:1:000");
        CHECK(t.document.version() == version);
    }
    SECTION("only rests")
    {
        t.type(U",pr2\n");
        CHECK(t.ws.message() == "Nothing to enter: the phrase has no notes");
        CHECK(t.document.version() == version);
    }
}

TEST_CASE("the phrase command takes the phrase on the line")
{
    Phrases t;
    t.type(U":phrase <c e g>1\n");
    CHECK(t.said == "Entered 3 notes in Lead at bar 1");
    CHECK(t.notes().size() == 3);
    CHECK(t.cursor().pitch == 60); // the chord's first
}

TEST_CASE("phrases ending at the song's end carry on past it")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto end = t.document.song().end();
    t.goTo(end - 4 * q);
    t.type(U",pc'1\n,pd1\n");
    const auto notes = t.notes();
    REQUIRE(notes.size() == 2);
    CHECK(notes[1] == Phrases::Played{end, 74, 4 * q});
}

TEST_CASE("phrases in the event list go near the note before, and carry on")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.ws.show(ViewKind::EventList);
    const auto cursor = [&] { return t.ws.eventList().cursor(); };
    REQUIRE(cursor().tick == 0);
    t.type(U",pa8 b\n"); // near middle C
    CHECK(t.notes() == std::vector<Phrases::Played>{{0, 57, q / 2}, {q / 2, 59, q / 2}});
    // With no row where it ended, on its last note, the next going on from its end.
    CHECK(cursor().tick == q / 2);
    t.type(U",pc\n");
    REQUIRE(t.notes().size() == 3);
    CHECK(t.notes()[2] == Phrases::Played{q, 60, q});

    // Moved away and back, at the cursor again.
    t.type(U"kj");
    REQUIRE(cursor().tick == q);
    t.type(U",pe\n");
    REQUIRE(t.notes().size() == 4);
    CHECK(std::ranges::count(t.notes(), q, &Phrases::Played::at) == 2);
}

TEST_CASE("phrases are refused where there's no track to take them")
{
    Phrases t;
    const auto version = t.document.version();
    SECTION("in the arrangement")
    {
        t.ws.show(ViewKind::Arrangement);
        t.type(U",p");
        CHECK(t.ws.message().find("piano roll and the event list") != std::string::npos);
    }
    SECTION("in the conductor's list")
    {
        t.ws.show(ViewKind::EventList);
        t.ws.handle(Key::of(NamedKey::PageUp, kCtrl), 0);
        t.type(U",p");
        CHECK(t.ws.message() == "A phrase goes on a track");
    }
    CHECK(t.ws.mode() == Mode::Normal);
    CHECK(t.document.version() == version);
}
