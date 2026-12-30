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

    // Keys typed, \n for Enter, \x1b for Escape, \b for Backspace and ^ for Up.
    void type(std::u32string_view keys)
    {
        for (const char32_t each : keys)
            ws.handle(each == U'\n'     ? Key::of(NamedKey::Enter)
                      : each == U'\x1b' ? Key::of(NamedKey::Escape)
                      : each == U'\b'   ? Key::of(NamedKey::Backspace)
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

    bool shows(std::u32string_view text) const
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text.find(text) != std::u32string::npos)
                    return true;
        return false;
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

TEST_CASE("i types a phrase in Insert mode, each note going in as it's typed")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    using Notes = std::vector<Phrases::Played>;
    t.type(U"i");
    CHECK(t.ws.mode() == Mode::Insert);
    CHECK(t.shows(U"Phrase at 1:1:0"));
    CHECK(t.shows(U" INSERT "));
    t.type(U"e");
    CHECK(t.notes() == Notes{{0, 64, q}});
    CHECK(t.cursor().tick == q);
    t.type(U"b"); // its flat
    CHECK(t.notes() == Notes{{0, 63, q}});
    t.type(U"8");
    CHECK(t.notes() == Notes{{0, 63, q / 2}});
    CHECK(t.cursor().tick == q / 2);
    t.type(U" d r <c e");
    CHECK(t.notes().size() == 4);
    CHECK(t.cursor().tick == q + q / 2); // still at the chord
    t.type(U">4");
    CHECK(t.cursor().tick == 2 * q + q / 2);
    CHECK(t.shows(U"eb8 d r <c e>4"));
    t.type(U"\x1b");
    CHECK(t.ws.mode() == Mode::Normal);
    CHECK(t.ws.message() == "Entered 4 notes in Lead at bar 1");
    CHECK_FALSE(t.shows(U"Phrase at"));
    const auto typed = t.notes();

    SECTION("as one undo step")
    {
        t.type(U"u");
        CHECK(t.notes().empty());
        CHECK_FALSE(t.document.canUndo());
    }

    SECTION("and the same as the prompt enters")
    {
        Phrases other{core::Ppqn{t.document.song().ppqn()}};
        other.type(U",peb8 d r <c e>4\n");
        CHECK(other.notes() == typed);
        CHECK(other.cursor().tick == t.cursor().tick);
    }

    SECTION("with . entering it again after it")
    {
        t.type(U".");
        CHECK(t.ws.mode() == Mode::Normal);
        const auto notes = t.notes();
        REQUIRE(notes.size() == 8);
        CHECK(notes[4].at == 2 * q + q / 2);
        t.type(U"u");
        CHECK(t.notes() == typed);
    }
}

TEST_CASE("Backspace in Insert mode takes back the last key, as far as where it began")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto version = t.document.version();
    t.type(U"ic2 d\b");
    CHECK(t.notes() == std::vector<Phrases::Played>{{0, 60, 2 * q}});
    t.type(U"\b\b");
    CHECK(t.notes() == std::vector<Phrases::Played>{{0, 60, q}});
    t.type(U"\b");
    CHECK(t.notes().empty());
    CHECK(t.cursor().tick == 0);
    t.type(U"\b");
    CHECK(t.ws.message() == "Nothing more typed to take back");
    CHECK(t.ws.mode() == Mode::Insert);
    t.type(U"\x1b");
    CHECK(t.document.version() == version);
    CHECK_FALSE(t.document.canUndo());
}

TEST_CASE("bars added by typing past the song's end go as it's taken back")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto end = t.document.song().end();
    t.goTo(end - 4 * t.q);
    t.type(U"ic'1 d");
    CHECK(t.document.song().end() > end);
    t.type(U"\b");
    CHECK(t.document.song().end() == end);
    t.type(U"\x1b");
}

TEST_CASE("a note that can't go in yet waits for the next key to change it")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.goTo(11 * q); // a C4 is on the next beat
    t.type(U"id c");
    CHECK(t.notes().size() == 1);
    CHECK(t.ws.message().starts_with("Would overlap the C4 at 4:1:0"));
    CHECK(t.cursor().tick == 12 * q);

    SECTION("going in once it fits")
    {
        t.type(U"#");
        REQUIRE(t.notes().size() == 2);
        CHECK(t.notes()[1] == Phrases::Played{12 * q, 61, q});
    }
    SECTION("another note refused until then")
    {
        t.type(U" ");
        CHECK(t.shows(U"d c"));
        CHECK(t.ws.message().starts_with("Would overlap the C4"));
        t.type(U"'e");
        CHECK(t.notes().size() == 3);
    }
    SECTION("left out by Escape")
    {
        t.type(U"\x1b");
        CHECK(t.notes().size() == 1);
        CHECK(t.ws.message().ends_with("; c left out"));
    }
}

TEST_CASE("a length of two digits can be typed, and keys the phrase can't take are refused")
{
    Phrases t{MODAL_ANY_PPQN()};
    t.type(U"ic3");
    CHECK(t.notes().empty());
    t.type(U"2");
    REQUIRE(t.notes().size() == 1);
    CHECK(t.notes()[0].length == t.q / 8);
    t.type(U"|");
    CHECK(t.ws.message() == "The 1st | is 1/32 into bar 1");
    t.type(U"h");
    CHECK(t.ws.message().starts_with("Can't read"));
    CHECK(t.ws.mode() == Mode::Insert);
    t.type(U"^"); // Up
    CHECK(t.ws.message().find("Escape leaves it") != std::string::npos);
    t.type(U" d\x1b");
    CHECK(t.notes().size() == 2);
}

TEST_CASE("Escape in Insert mode closes an open chord and lets go of a tie")
{
    Phrases t{MODAL_ANY_PPQN()};
    t.type(U"ic <e g\x1b");
    CHECK(t.notes().size() == 3);
    CHECK(t.cursor().tick == 2 * t.q);
    t.type(U"id~\x1b");
    CHECK(t.notes().size() == 4);
    t.type(U".");
    CHECK(t.notes().size() == 5);
}

TEST_CASE("Insert mode works in the event list, and not in the arrangement")
{
    Phrases t{MODAL_ANY_PPQN()};
    t.ws.show(ViewKind::EventList);
    t.type(U"ic8 d\x1bie\x1b");
    const auto notes = t.notes();
    REQUIRE(notes.size() == 3);
    CHECK(notes[2].at == t.q);
    t.ws.show(ViewKind::Arrangement);
    t.type(U"i");
    CHECK(t.ws.mode() == Mode::Normal);
}

TEST_CASE("a macro types in Insert mode, and leaves it if it stops there")
{
    Phrases t;
    t.type(U"Qaic d\x1bQ");
    REQUIRE(t.notes().size() == 2);
    t.type(U"@a");
    CHECK(t.notes().size() == 4);
    t.type(U"u");
    CHECK(t.notes().size() == 2);
    t.goTo(11 * t.q);
    t.type(U"@a"); // its c would run on to the C4, and its space is refused
    CHECK(t.ws.mode() == Mode::Normal);
}

TEST_CASE("chords named in a phrase go in as chord objects with its notes, as one undo step")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.type(U",p\"Dm7\"2 \"G7\"2 | \"Cmaj7\"1 e\n");
    CHECK(t.ws.message() == "Entered 1 note and 3 chords in Lead at bar 1");
    const auto chords = t.document.song().chordObjects(t.track);
    REQUIRE(chords.size() == 3);
    CHECK(chords[0].chord == *core::parseChord("Dm7"));
    CHECK(chords[1].chord == *core::parseChord("G7"));
    CHECK(chords[1].start == 2 * q);
    CHECK(chords[2].start == 4 * q);
    CHECK(chords[2].length == 4 * q);
    // At one register, the cursor's pitch, and the default note's velocity.
    CHECK(std::ranges::all_of(chords, [](const auto& c) { return c.registerPitch == 60; }));
    CHECK(chords[0].velocity == 90);
    // The note after them goes from the last one's lowest note, C4.
    CHECK(t.notes() == std::vector<Phrases::Played>{{8 * q, 64, 4 * q}});
    CHECK(t.cursor().tick == 12 * q);
    CHECK(t.cursor().pitch == 64);

    SECTION("as one undo step")
    {
        t.type(U"u");
        CHECK(t.document.song().chordObjects(t.track).empty());
        CHECK(t.notes().empty());
        CHECK_FALSE(t.document.canUndo());
    }
    SECTION("and . enters them again from there, growing the song")
    {
        t.type(U".");
        const auto again = t.document.song().chordObjects(t.track);
        REQUIRE(again.size() == 6);
        CHECK(again[3].start == 12 * q);
        CHECK(t.notes().size() == 2);
    }
}

TEST_CASE("a phrase of chords alone carries on from its last chord's lowest note")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.type(U",p\"G/B\"1\n");
    CHECK(t.ws.message() == "Entered 1 chord in Lead at bar 1");
    CHECK(t.cursor().tick == 4 * q);
    CHECK(t.cursor().pitch == 59); // G/B's B
    t.type(U",pd\n");
    CHECK(t.notes() == std::vector<Phrases::Played>{{4 * q, 62, q}});
}

TEST_CASE("the phrase command takes chords' names in quotes")
{
    Phrases t;
    t.type(U":phrase \"Am\"1 \"C7alt(b9 b13)\"1\n");
    CHECK(t.said == "Entered 2 chords in Lead at bar 1");
    const auto chords = t.document.song().chordObjects(t.track);
    REQUIRE(chords.size() == 2);
    CHECK(chords[1].chord == *core::parseChord("C7alt(b9 b13)"));
}

TEST_CASE("chords named in a phrase are refused where chord objects can't go")
{
    Phrases t;
    const auto q = t.q;
    SECTION("over another")
    {
        t.type(U",p\"C\"1\n");
        t.goTo(2 * q);
        const auto version = t.document.version();
        t.type(U",pc4 \"F\"\n");
        CHECK(t.ws.message() == "A chord object would overlap another there");
        CHECK(t.document.version() == version);
        CHECK(t.notes().empty());
    }
    SECTION("on a track with a drum map")
    {
        t.document.edit(
            "Drums", {}, [&](core::Song& song)
            { song.updateTrack(t.track, [](core::Track& track) { track.drumMap.emplace(); }); });
        const auto version = t.document.version();
        t.type(U",p\"C\"\n");
        CHECK(t.ws.message() ==
              "Chord objects are for pitched tracks, and Lead is a percussion track");
        CHECK(t.document.version() == version);
    }
}

TEST_CASE("chords named in a phrase past the song's end grow it, as notes do")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto end = t.document.song().end();
    t.goTo(end - 2 * q);
    t.type(U",p\"C\"1\n");
    const auto chords = t.document.song().chordObjects(t.track);
    REQUIRE(chords.size() == 1);
    CHECK(chords[0].end() == end + 2 * q);
    CHECK(t.document.song().end() == end + 4 * q);
}

TEST_CASE("chords named in a phrase in the event list leave the cursor on the last")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    t.ws.show(ViewKind::EventList);
    const auto cursor = [&] { return t.ws.eventList().cursor(); };
    t.type(U",p\"C\"8 \"F\"\n");
    REQUIRE(t.document.song().chordObjects(t.track).size() == 2);
    CHECK(cursor().tick == q / 2); // with no row where it ended
    // The next goes on from its end, from F's lowest note, F4.
    t.type(U",pe\n");
    CHECK(t.notes() == std::vector<Phrases::Played>{{q, 64, q}});
}

TEST_CASE("i types chords' names in Insert mode, each going in at its closing quote")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto chords = [&] { return t.document.song().chordObjects(t.track); };
    t.type(U"i\"Dm");
    CHECK(chords().empty());
    CHECK(t.cursor().tick == 0);
    t.type(U"7\"");
    REQUIRE(chords().size() == 1);
    CHECK(chords()[0].chord == *core::parseChord("Dm7"));
    CHECK(chords()[0].length == q);
    CHECK(t.cursor().tick == q);
    t.type(U"2"); // its length
    CHECK(chords()[0].length == 2 * q);
    CHECK(t.cursor().tick == 2 * q);
    t.type(U" \"G7\"");
    REQUIRE(chords().size() == 2);
    CHECK(chords()[1].start == 2 * q);
    CHECK(chords()[1].registerPitch == 60);
    t.type(U"'"); // an octave up
    CHECK(chords()[1].registerPitch == 72);

    // Backspace takes back a character at a time, the closing quote taking the chord out.
    t.type(U"\b");
    CHECK(chords()[1].registerPitch == 60);
    t.type(U"\b");
    CHECK(chords().size() == 1);
    CHECK(t.cursor().tick == 2 * q);
    CHECK(t.shows(U"\"Dm7\"2 \"G7"));
    t.type(U"\b6\"");
    REQUIRE(chords().size() == 2);
    CHECK(chords()[1].chord == *core::parseChord("G6"));

    t.type(U"\x1b");
    CHECK(t.ws.message() == "Entered 2 chords in Lead at bar 1");
    t.type(U"u");
    CHECK(chords().empty());
    CHECK_FALSE(t.document.canUndo());
}

TEST_CASE("a chord's name Insert mode can't read is refused at its closing quote, to put right")
{
    Phrases t;
    t.type(U"i\"Xm");
    t.type(U"\"");
    CHECK(t.ws.message() == "Can't read \"Xm\" as a chord, the 1st in the phrase");
    CHECK(t.ws.mode() == Mode::Insert);
    t.type(U"\b\bC\"");
    REQUIRE(t.document.song().chordObjects(t.track).size() == 1);
    t.type(U"\x1b");
}

TEST_CASE("Escape in Insert mode leaves out a chord's name left open")
{
    Phrases t;
    t.type(U"ic \"Em\x1b");
    CHECK(t.notes().size() == 1);
    CHECK(t.document.song().chordObjects(t.track).empty());
    CHECK(t.ws.message() == "Entered 1 note in Lead at bar 1; \"Em left out");
    t.type(U".");
    CHECK(t.notes().size() == 2);
}

TEST_CASE("a chord named in Insert mode that would overlap another waits for a shorter length")
{
    Phrases t{MODAL_ANY_PPQN()};
    const auto q = t.q;
    const auto chords = [&] { return t.document.song().chordObjects(t.track); };
    t.goTo(4 * q);
    t.type(U",p\"F\"1\n");
    t.goTo(q);
    t.type(U"i\"C\"1");
    CHECK(chords().size() == 1);
    CHECK(t.ws.message() == "A chord object would overlap another there");
    t.type(U"6"); // a 1/16
    REQUIRE(chords().size() == 2);
    CHECK(chords()[0].length == q / 4);
    t.type(U"\x1b");
}

TEST_CASE("Ctrl-v pastes a phrase at its prompt without entering it, and Ctrl-c copies the line")
{
    Phrases p;
    std::string clipboard = "\"C\"2 \"F\"\r\n\"Bb\"\r\n";
    p.ws.setClipboard({.write = [&](const std::string& text) { clipboard = text; },
                       .read = [&] { return std::optional{clipboard}; }});
    const auto ctrl = [&](char32_t key) { p.ws.handle(Key::typed(key, kCtrl), 0); };

    p.type(U",p");
    ctrl(U'c'); // nothing typed, so the clipboard is left alone
    ctrl(U'v');
    CHECK(p.promptText() == "\"C\"2 \"F\" \"Bb\"");
    CHECK(p.ws.mode() == Mode::CommandLine);
    CHECK(p.document.song().chordObjects(p.track).empty());
    ctrl(U'c');
    CHECK(clipboard == "\"C\"2 \"F\" \"Bb\"");
    p.type(U"\n");
    CHECK(p.document.song().chordObjects(p.track).size() == 3);

    // Elsewhere Ctrl-v still selects a box.
    ctrl(U'v');
    CHECK(p.ws.mode() == Mode::Visual);
}

TEST_CASE("pasting into the palette narrows it, and an empty clipboard pastes nothing")
{
    Phrases p;
    std::optional<std::string> clipboard;
    p.ws.setClipboard({.write = {}, .read = [&] { return clipboard; }});
    p.ws.handle(Key::typed(U'p', kCtrl), 0);
    p.ws.handle(Key::typed(U'v', kCtrl), 0);
    CHECK(p.promptText().empty());
    clipboard = "font-bigger";
    p.ws.handle(Key::typed(U'v', kCtrl), 0);
    CHECK(p.promptText() == "font-bigger");
    CHECK(p.shows(U"font-bigger"));
}

TEST_CASE("pasting into the inspector replaces the field's value, and Ctrl-c copies it")
{
    Phrases p;
    std::string clipboard = "33\n";
    p.ws.setClipboard({.write = [&](const std::string& text) { clipboard = text; },
                       .read = [&] { return std::optional{clipboard}; }});
    p.goTo(12 * p.q);
    p.type(U"e");
    REQUIRE(p.ws.mode() == Mode::CommandLine);
    const auto& editor = p.ws.pianoRoll().inspectorEditor();
    for (int i = 0; i < 12 && editor.heading() != "Velocity"; ++i)
        p.ws.handle(Key::of(NamedKey::Tab), 0);
    REQUIRE(editor.heading() == "Velocity");
    p.ws.handle(Key::typed(U'c', kCtrl), 0);
    CHECK(clipboard == "70");
    clipboard = "33\n";
    p.ws.handle(Key::typed(U'v', kCtrl), 0);
    CHECK(editor.line().text() == U"33");
    p.type(U"\n");
    const auto& events = p.document.song().events(p.track).all();
    CHECK(std::get<core::Note>(events.back().data).velocity == 33);
}
