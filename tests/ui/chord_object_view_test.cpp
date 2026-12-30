// SPDX-License-Identifier: GPL-3.0-or-later

// Chord objects in the piano roll.

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/core/drum_map.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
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
        ws.setLineHandler([&](const std::string& line) { said = registry.runLine(line).message; });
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

    // Tabs round the panel's fields to one.
    void goTo(std::string_view heading)
    {
        for (int i = 0; i < 12 && view().inspectorEditor().heading() != heading; ++i)
            type(U"\t");
    }

    // Along the grid to a quarter note, counted from the song's start.
    void goToBeat(int quarters)
    {
        for (int i = 0; i < 64 && view().cursor().tick != quarters * q; ++i)
            type(view().cursor().tick < quarters * q ? U"l" : U"h");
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
    std::string said; // by the last command typed at the : prompt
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

TEST_CASE("x deletes a chord object into the register, and p puts it back")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.type(U"x");
    CHECK(t.ws.message() == "Deleted the C");
    REQUIRE(t.document.song().chordObjects(id).size() == 1);
    REQUIRE(t.ws.registerArea().chords.size() == 1);
    CHECK(t.ws.registerArea().chords[0][0].start == 0);
    t.type(U"p");
    CHECK(t.ws.message().starts_with("Put a chord object in Keys at "));
    REQUIRE(t.document.song().chordObjects(id).size() == 2);
    CHECK(t.document.song().chordObjects(id)[0] == chordObject("C", 0, 4 * t.q));
    t.type(U"u");
    CHECK(t.document.song().chordObjects(id).size() == 1);

    SECTION("dd deletes it too, and yy yanks it")
    {
        t.type(U"uyy");
        CHECK(t.ws.message() == "Yanked the C");
        CHECK(t.document.song().chordObjects(id).size() == 2);
        t.type(U"dd");
        CHECK(t.ws.message() == "Deleted the C");
        CHECK(t.document.song().chordObjects(id).size() == 1);
    }

    SECTION("put where it would overlap another, it's refused")
    {
        t.type(U"]b");
        t.type(U"p");
        CHECK(t.ws.message() == "A chord object would overlap another there");
        CHECK(t.document.song().chordObjects(id).size() == 1);
    }

    SECTION("Alt-p puts it at the cursor's pitch, transposed")
    {
        t.type(U"kk"); // from E4 to F#4
        t.ws.handle(Key::typed(U'p', kAlt), 0);
        const auto put = t.document.song().chordObjects(id)[0];
        CHECK(core::chordText(put.chord, nullptr) == "D");
        CHECK(put.registerPitch == 62);
    }
}

TEST_CASE("a chord object moves and resizes as a note does, whole")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&] { return t.document.song().chordObjects(id)[0]; };
    const auto alt = [&](char32_t key, Modifiers more = kNoModifiers)
    { t.ws.handle(Key::typed(key, kAlt | more), 0); };

    // Running into the F after it is refused, as it is for a note.
    alt(U'l');
    CHECK(t.ws.message() == "A chord object would overlap another there");
    CHECK(object().start == 0);
    t.type(U"=");
    CHECK(t.ws.message() == "A chord object would overlap another there");

    t.type(U"-"); // a grid step shorter
    const auto step = 4 * t.q - object().length;
    CHECK(step > 0);
    alt(U'l');
    CHECK(object().start == step);
    CHECK(t.view().cursor().tick == step); // the cursor goes with it
    CHECK(t.view().currentChordObject() == 0);

    SECTION("a semitone transposes its symbol, and its register goes with it")
    {
        alt(U'k');
        CHECK(core::chordText(object().chord, nullptr) == "Db");
        CHECK(object().registerPitch == 61);
        CHECK(t.view().cursor().pitch == 65); // still on it, as Db F Ab
        alt(U'j', kShift);                    // an octave down: the register alone
        CHECK(core::chordText(object().chord, nullptr) == "Db");
        CHECK(object().registerPitch == 49);
        CHECK(t.view().currentChordObject() == 0);
        // The steps one after another undo together.
        t.type(U"u");
        CHECK(object().registerPitch == 60);
        CHECK(core::chordText(object().chord, nullptr) == "C");
    }

    SECTION("muting and velocity")
    {
        t.type(U"M");
        CHECK(object().muted);
        CHECK(t.ws.message() == "Muted the C");
        t.type(U"M");
        CHECK_FALSE(object().muted);
        t.ws.handle(Key::typed(U'a', kCtrl), 0);
        t.ws.handle(Key::typed(U'a', kCtrl), 0);
        CHECK(object().velocity == 102);
        t.type(U"u");
        CHECK(object().velocity == 100);
    }
}

TEST_CASE("the leader then h and c makes a chord object at the cursor, as long as a new note")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Half notes", {},
                    [&](core::Song& song)
                    {
                        song.updateTrack(id, [](core::Track& track)
                                         { track.noteLength = core::NoteFraction{1, 2}; });
                    });
    t.ws.refresh();
    t.type(U"]b]bk"); // bar 3, at F4
    t.type(U",hc");
    // The chord object before it is offered.
    t.type(U"\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 3);
    auto made = t.document.song().chordObjects(id)[2];
    CHECK(core::chordText(made.chord, nullptr) == "F");
    CHECK(made.start == 8 * t.q);
    CHECK(made.length == 2 * t.q);
    CHECK(made.registerPitch == 65);
    CHECK(t.ws.message().starts_with("Made the F, "));
    CHECK(t.view().currentChordObject() == 2);

    SECTION("as typed, replacing the one offered")
    {
        t.type(U"u,hc");
        for (int i = 0; i < 4; ++i)
            t.ws.handle(Key::of(NamedKey::Backspace), 0);
        t.type(U"Am7\n");
        made = t.document.song().chordObjects(id)[2];
        CHECK(core::chordText(made.chord, nullptr) == "Am7");
    }

    SECTION("over a selection")
    {
        t.type(U"u]bvll,hc");
        for (int i = 0; i < 4; ++i)
            t.ws.handle(Key::of(NamedKey::Backspace), 0);
        t.type(U"G/B\n");
        made = t.document.song().chordObjects(id)[2];
        CHECK(made.start == 12 * t.q);
        CHECK(made.length > 0);
        CHECK(made.length < 4 * t.q);
    }

    SECTION("another after it in the bar")
    {
        t.goToBeat(10);
        t.type(U":chord G\n");
        REQUIRE(t.document.song().chordObjects(id).size() == 4);
        made = t.document.song().chordObjects(id)[3];
        CHECK(made.start == 10 * t.q);
        CHECK(made.length == 2 * t.q);
    }

    SECTION("cut short where the next chord object or the section's end comes sooner")
    {
        t.document.edit("A section from bar 5", {},
                        [&](core::Song& song) { song.splitSection(16 * t.q, "B"); });
        t.ws.refresh();
        t.goToBeat(15);
        t.type(U":chord G\n");
        REQUIRE(t.document.song().chordObjects(id).size() == 4);
        CHECK(t.document.song().chordObjects(id)[3].length == t.q);
        t.goToBeat(14);
        t.type(U":chord D\n");
        REQUIRE(t.document.song().chordObjects(id).size() == 5);
        CHECK(t.document.song().chordObjects(id)[3].start == 14 * t.q);
        CHECK(t.document.song().chordObjects(id)[3].length == t.q);
    }

    SECTION("refused where it would overlap another, or isn't a chord")
    {
        t.type(U"[b,hc\n");
        CHECK(t.ws.message() == "A chord object would overlap another there");
        t.type(U"]b:chord Hm\n");
        CHECK(t.said.starts_with("Not a chord: Hm"));
        t.type(U":chord Em\n");
        CHECK(t.said == "A chord object would overlap another there");
        CHECK(t.document.song().chordObjects(id).size() == 3);
    }
}

TEST_CASE("the leader then n twice takes a chord object's length and velocity for new ones")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("A shorter, quieter C", {},
                    [&](core::Song& song)
                    {
                        auto c = song.chordObjects(id)[0];
                        c.length = 3 * t.q;
                        c.velocity = 70;
                        song.replaceChordObject(id, 0, c);
                    });
    t.ws.refresh();
    REQUIRE(t.view().currentChordObject() == 0);
    t.type(U",nn");
    const auto& track = *t.document.song().tracks()[0];
    CHECK(track.noteLength == core::NoteFraction{3, 4});
    CHECK(track.noteVelocity == 70);
    CHECK(t.ws.message() == "Default note: 1/2., velocity 70");
    t.type(U"]b]b:chord G\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 3);
    CHECK(t.document.song().chordObjects(id)[2].length == 3 * t.q);
    CHECK(t.document.song().chordObjects(id)[2].velocity == 70);

    // A note of the track's own comes first, as elsewhere.
    t.type(U"gg");
    t.type(U"\t");
    REQUIRE(t.view().inspection().kind == "Note");
    t.type(U",nn");
    CHECK(t.document.song().tracks()[0]->noteLength == core::NoteFraction{1, 4});
    CHECK(t.document.song().tracks()[0]->noteVelocity == 90);
}

TEST_CASE("a chord object isn't made on a track with a drum map")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    // Its chord objects gone first, as a track with them can't be given a drum map.
    t.document.edit(
        "Drums", {},
        [&](core::Song& song)
        {
            song.updateTrackContent(id,
                                    [](core::EventList&, auto&, auto& chords) { chords.clear(); });
            REQUIRE(song.updateTrack(id, [](core::Track& track) { track.drumMap.emplace(); }));
        });
    t.type(U"]b]b:chord C\n");
    CHECK(t.said == "Chord objects are for pitched tracks, and Keys is a percussion track");
    CHECK(t.document.song().chordObjects(id).empty());
}

TEST_CASE("e edits a chord object's settings in the inspector, as one undo step")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&] { return t.document.song().chordObjects(id)[0]; };
    const auto up = [&] { t.ws.handle(Key::of(NamedKey::Up), 0); };
    t.type(U"e");
    REQUIRE(t.ws.mode() == Mode::CommandLine);
    t.type(U"Dm\t"); // Chord, then on to Start
    CHECK(core::chordText(object().chord, nullptr) == "Dm");
    t.type(U"\t\t"); // past Length to Register
    up();
    CHECK(object().registerPitch == 61);
    t.type(U"\t-1\t"); // Inversion
    CHECK(object().inversion == -1);
    t.ws.handle(Key::of(NamedKey::Down), 0); // Shape, down its list
    CHECK(object().shape == core::ChordObject::Shape::Close);
    t.type(U"\t");
    up(); // Leading, with no chord object before it to lead from
    CHECK_FALSE(object().nearest);
    t.type(U"\t70\t"); // Velocity
    CHECK(object().velocity == 70);

    SECTION("kept, it undoes in one step")
    {
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(t.ws.message() == "Kept the Dm's changes");
        CHECK(t.ws.mode() == Mode::Normal);
        t.type(U"u");
        CHECK(object() == chordObject("C", 0, 4 * t.q));
    }

    SECTION("cancelled, it's as it was")
    {
        t.type(U"\x1b");
        CHECK(t.ws.message() == "The chord object is as it was");
        CHECK(object() == chordObject("C", 0, 4 * t.q));
    }

    SECTION("a setting that doesn't make sense is refused")
    {
        t.goTo("Inversion");
        t.type(U"4\t");
        CHECK(object().inversion == -1);
        CHECK(t.ws.message() == "An inversion is a number from -3 to 3");
    }
}

TEST_CASE("a chord object's length and start are edited as a note's")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&] { return t.document.song().chordObjects(id)[0]; };
    t.type(U"e\t\t1/2\n");
    CHECK(object().length == 2 * t.q);
    t.type(U"\t"); // Register
    t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
    t.ws.handle(Key::of(NamedKey::Tab, kShift), 0); // Start
    t.ws.handle(Key::of(NamedKey::Up), 0);
    CHECK(object().start > 0);
    t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    CHECK(object().length == 2 * t.q);
}

TEST_CASE("Tab and Shift-Tab go to chord objects too, on their lowest notes")
{
    Chords t{MODAL_ANY_PPQN()};
    t.type(U"\t");
    CHECK(t.view().cursor().tick == 2 * t.q); // the E4 note
    t.type(U"\t");
    CHECK(t.view().cursor().tick == 4 * t.q); // the F, from F4
    CHECK(t.view().cursor().pitch == 65);
    CHECK(t.view().currentChordObject() == 1);
    t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
    t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
    CHECK(t.view().cursor().tick == 0); // the C, from C4
    CHECK(t.view().cursor().pitch == 60);
    CHECK(t.view().currentChordObject() == 0);
}

TEST_CASE("a led chord object keeps the cursor as it's transposed, and isn't moved an octave")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Lead the F", {},
                    [&](core::Song& song)
                    {
                        auto f = song.chordObjects(id)[1];
                        f.muted = false;
                        f.nearest = true;
                        song.replaceChordObject(id, 1, f);
                    });
    t.ws.refresh();
    t.type(U"]b"); // on the F, led from C E G as C F A
    REQUIRE(t.view().currentChordObject() == 1);
    // Up a semitone at a time it re-voices nearest the C, jumping down now and then, and the
    // cursor stays on it.
    for (int i = 0; i < 12; ++i)
    {
        t.ws.handle(Key::typed(U'k', kAlt), 0);
        CHECK(t.view().currentChordObject() == 1);
    }
    CHECK(core::chordText(t.document.song().chordObjects(id)[1].chord, nullptr) == "F");

    const auto registerPitch = t.document.song().chordObjects(id)[1].registerPitch;
    t.ws.handle(Key::typed(U'k', kAlt | kShift), 0);
    CHECK(t.ws.message().starts_with("The F is led from the chord before it"));
    CHECK(t.document.song().chordObjects(id)[1].registerPitch == registerPitch);
}

TEST_CASE("the leader then h and c asks for a chord, giving examples")
{
    Chords t;
    t.type(U"]b]b,hc");
    bool asked = false;
    for (const auto& region : t.ws.frame())
        for (const auto& run : region.text)
            asked = asked || run.text.find(U"(Am7, G/B): ") != std::u32string::npos;
    CHECK(asked);
}

TEST_CASE("the chord offered gives way to another typed, or is added to")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    const auto made = [&](std::u32string_view typed)
    {
        const auto before = t.document.song().chordObjects(id);
        t.type(U"]b]b,hc");
        t.type(typed);
        t.type(U"\n");
        const auto after = t.document.song().chordObjects(id);
        REQUIRE(after.size() == before.size() + 1);
        return core::chordText(after.back().chord, nullptr);
    };
    const auto offered = core::chordText(t.document.song().chordObjects(id).back().chord, nullptr);
    CHECK(made(U"Am7") == "Am7");
    t.type(U"u[b[b");
    CHECK(made(U"") == offered);
    t.type(U"u[b[b");
    CHECK(made(U"7") == offered + "7");
}

TEST_CASE("a chord object moved onto a note keeps the cursor until another command")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Room", {}, [&](core::Song& song) { song.removeChordObject(id, 1); });
    t.ws.refresh();
    const auto object = [&] { return t.document.song().chordObjects(id)[0]; };
    t.type(U"-"); // a grid step shorter, to move by grid steps to the E4 note at 2 quarters
    const auto step = 4 * t.q - object().length;
    REQUIRE(step > 0);
    REQUIRE(2 * t.q % step == 0);
    for (core::Tick at = 0; at < 2 * t.q; at += step)
        t.ws.handle(Key::typed(U'l', kAlt), 0);
    REQUIRE(object().start == 2 * t.q);
    REQUIRE(t.view().cursor().tick == 2 * t.q);
    REQUIRE(t.view().cursor().pitch == 64); // on the E4 note
    CHECK(t.view().currentChordObject() == 0);
    CHECK_FALSE(t.view().currentNote());
    CHECK(t.view().inspection().kind == "Chord");
    t.ws.handle(Key::typed(U'l', kAlt), 0); // the chord object moves on, not the note
    CHECK(object().start == 2 * t.q + step);
    const auto note = t.document.song().events(id).all()[0];
    CHECK(note.tick == 2 * t.q);

    // A motion gives it up: back on the note's pitch, still in its time, the note is current.
    t.type(U"kj");
    REQUIRE(t.view().cursor().tick == 2 * t.q + step);
    CHECK(t.view().currentNote());
    CHECK_FALSE(t.view().currentChordObject());
}

namespace
{

// The Keys track's event list, at its first row.
struct Listed : Chords
{
    explicit Listed(core::Ppqn ppqn = core::kPpqn)
        : Chords{ppqn}
    {
        ws.show(ViewKind::EventList);
        type(U"gg");
    }
    const EventListView& list() const { return ws.eventList(); }
    const EventRow& row() const { return list().list().rows()[list().row()]; }
    std::string cell(Column column) const
    {
        return list().list().text(list().row(), ws.ownChords())[column];
    }
    // To the row of a chord object.
    void toChord(std::size_t index)
    {
        type(U"gg");
        for (int i = 0; i < 20 && !(row().kind == RowKind::Chord && row().index == index); ++i)
            type(U"j");
        REQUIRE(row().kind == RowKind::Chord);
        REQUIRE(row().index == index);
    }
    core::TrackId id() const { return document.song().tracks()[0]->id(); }
    core::ChordObject object(std::size_t index) const
    {
        return document.song().chordObjects(id())[index];
    }
};

} // namespace

TEST_CASE("chord objects are rows of the event list, among the notes, in the accent colour")
{
    Listed t{MODAL_ANY_PPQN()};
    std::vector<std::pair<std::string, std::string>> rows;
    const auto& list = t.list().list();
    for (std::size_t r = 0; r < list.rows().size(); ++r)
    {
        if (list.rows()[r].kind == RowKind::Chord || list.rows()[r].kind == RowKind::Event)
        {
            const auto data = list.text(r)[Column::Data];
            rows.emplace_back(list.text(r)[Column::Event], data.substr(0, data.find(" (")));
        }
    }
    using Rows = std::vector<std::pair<std::string, std::string>>;
    CHECK(rows == Rows{{"chord", "C"}, {"note", "E4"}, {"chord", "F"}});
    t.toChord(0);
    CHECK(t.cell(Column::Value) == "100");
    CHECK(t.cell(Column::Length) == t.list().list().text(t.list().row())[Column::Length]);
    // The inspector shows it as the piano roll does.
    bool shown = false;
    for (const auto& region : t.ws.frame())
        for (const auto& run : region.text)
            shown = shown || run.text == U"Inversion";
    CHECK(shown);
    // ) stops on it as on a chord of notes.
    t.type(U")");
    CHECK(t.row().kind == RowKind::Event);
    t.type(U")");
    CHECK(t.row().kind == RowKind::Chord);
    CHECK(t.row().index == 1);
    // Switching to the piano roll lands on it.
    t.ws.show(ViewKind::PianoRoll);
    CHECK(t.view().currentChordObject() == 1);
}

TEST_CASE("a chord object's fields are edited in the event list as a note's are")
{
    Listed t{MODAL_ANY_PPQN()};
    t.toChord(0);
    // Its symbol, typed.
    t.type(U"l"); // Position to Data
    REQUIRE(t.list().field() == Column::Data);
    t.type(U"\n");
    REQUIRE(t.list().editingField());
    t.ws.handle(Key::of(NamedKey::Backspace), 0);
    t.type(U"Am7\n");
    CHECK(core::chordText(t.object(0).chord, nullptr) == "Am7");
    CHECK(t.cell(Column::Data) == "Am7");
    t.type(U"\n");
    t.ws.handle(Key::of(NamedKey::Backspace), 0);
    t.ws.handle(Key::of(NamedKey::Backspace), 0);
    t.ws.handle(Key::of(NamedKey::Backspace), 0);
    t.type(U"Q\n");
    CHECK(t.ws.message().starts_with("Not a chord: Q"));
    t.ws.handle(Key::of(NamedKey::Escape), 0);
    CHECK(core::chordText(t.object(0).chord, nullptr) == "Am7");

    // Its velocity, stepped.
    t.type(U"l");
    REQUIRE(t.list().field() == Column::Value);
    t.ws.handle(Key::typed(U'a', kCtrl), 0);
    CHECK(t.object(0).velocity == 101);
    // The F's start, stepped a beat at a time, the cursor going with it; the C fills bar 1,
    // so it can't go back into it.
    t.toChord(1);
    while (t.list().field() != Column::Position)
        t.type(U"h");
    t.ws.handle(Key::typed(U'a', kCtrl), 0);
    t.ws.handle(Key::typed(U'a', kCtrl), 0);
    CHECK(t.object(1).start == 6 * t.q);
    CHECK(t.row().kind == RowKind::Chord);
    CHECK(t.row().index == 1);
    t.type(U"u");
    CHECK(t.object(1).start == 5 * t.q);
    t.ws.handle(Key::typed(U'x', kCtrl), 0);
    t.ws.handle(Key::typed(U'x', kCtrl), 0);
    CHECK(t.ws.refused());
    CHECK(t.object(1).start == 4 * t.q);
}

TEST_CASE("e opens a chord object's panel in the event list, and x, yy, p and M act on it")
{
    Listed t{MODAL_ANY_PPQN()};
    t.toChord(0);
    t.type(U"e");
    REQUIRE(t.ws.mode() == Mode::CommandLine);
    for (int i = 0; i < 5; ++i) // Chord, Start, Length, Register, Inversion, to Shape
        t.ws.handle(Key::of(NamedKey::Tab), 0);
    t.ws.handle(Key::of(NamedKey::Down), 0);
    t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    CHECK(t.object(0).shape == core::ChordObject::Shape::Close);
    CHECK(t.ws.mode() == Mode::Normal);

    t.type(U"M");
    CHECK(t.object(0).muted);
    t.type(U"M");

    t.type(U"x");
    REQUIRE(t.document.song().chordObjects(t.id()).size() == 1);
    CHECK(t.object(0).chord == *core::parseChord("F"));
    // Put back where it was, as a chord object with its settings.
    t.type(U"gg");
    t.type(U"p");
    INFO(t.ws.message());
    CHECK(t.ws.message().starts_with("Put a chord object in Keys"));
    const auto objects = t.document.song().chordObjects(t.id());
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].chord == *core::parseChord("C"));
    CHECK(objects[0].start == 0);
    CHECK(objects[0].shape == core::ChordObject::Shape::Close);

    t.toChord(1);
    t.type(U"yy");
    CHECK(t.ws.message() == "Yanked the F");
}

TEST_CASE("ranges take chord objects starting in them, with the notes")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    const auto notes = [&] { return t.document.song().events(id).all().size(); };

    SECTION("dib takes bar 1's note and its C, and p puts them in bar 3")
    {
        t.type(U"dib");
        CHECK(t.ws.message() == "");
        REQUIRE(objects().size() == 1);
        CHECK(notes() == 0);
        CHECK(t.document.latestStep()->title == "Delete E4 and the C in Keys");
        t.type(U"]b]b");
        t.type(U"p");
        REQUIRE(objects().size() == 2);
        CHECK(objects()[1].start == 8 * t.q);
        CHECK(objects()[1].chord == *core::parseChord("C"));
        CHECK(notes() == 1);
    }
    SECTION("a Visual selection takes one whose lowest note it holds, a box by its pitches")
    {
        t.type(U"0vjjjj"); // from bar 1's start, at E4 down to C4, to its end
        t.type(U"]bh");
        t.type(U"y");
        CHECK(t.ws.message() == "E4 and the C yanked");
        t.type(U"\x1b");
        // A box (Ctrl-v) from E4 up to F#4: not holding the C's lowest note.
        t.type(U"kkkk0");
        t.ws.handle(Key::typed(U'v', kCtrl), 0);
        t.type(U"kk]bhy");
        CHECK(t.ws.message() == "E4 yanked");
    }
    SECTION("dab takes bar 1 as time, the F closing up into it")
    {
        t.type(U"dab");
        REQUIRE(objects().size() == 1);
        CHECK(objects()[0].start == 0);
        CHECK(objects()[0].chord == *core::parseChord("F"));
        t.type(U"u");
        REQUIRE(objects().size() == 2);
    }
    SECTION("one running into time taken out is shortened by it")
    {
        t.document.edit("Room", {},
                        [&](core::Song& song)
                        {
                            song.removeChordObject(id, 1);
                            auto c = song.chordObjects(id)[0];
                            c.length = 6 * t.q;
                            song.replaceChordObject(id, 0, c);
                        });
        t.ws.refresh();
        t.type(U"]bdab"); // bar 2, as time
        REQUIRE(objects().size() == 1);
        CHECK(objects()[0].start == 0);
        CHECK(objects()[0].length == 4 * t.q);
    }
}

TEST_CASE("M over a selection mutes chord objects with the notes, in the piano roll")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    const auto noteMuted = [&] { return t.document.song().events(id)[0].muted; };

    SECTION("the note and the C together, and unmuted together once both are muted")
    {
        t.type(U"0vjjjj"); // from bar 1's start, at E4 down to C4, to its end
        t.type(U"]bh");
        t.type(U"M");
        CHECK(noteMuted());
        CHECK(objects()[0].muted);
        CHECK(t.document.latestStep()->title == "Mute E4 and the C in Keys");
        CHECK(t.ws.mode() == Mode::Visual); // the selection stays, as it does for notes
        t.type(U"M");
        CHECK_FALSE(noteMuted());
        CHECK_FALSE(objects()[0].muted);
        CHECK(objects()[1].muted); // the F, outside it, as it was
        t.type(U"\x1bu");
        CHECK(noteMuted());
        CHECK(objects()[0].muted);
        t.type(U"u");
        CHECK_FALSE(noteMuted());
        CHECK_FALSE(objects()[0].muted);
    }
    SECTION("a chord object not yet muted has all of them muted")
    {
        t.document.edit(
            "Mute the note", {}, [&](core::Song& song)
            { song.updateEvents(id, [](core::EventList& events) { events.setMuted(0, true); }); });
        t.ws.refresh();
        t.type(U"0vjjjj]bhM");
        CHECK(noteMuted());
        CHECK(objects()[0].muted);
    }
    SECTION("chord objects alone")
    {
        t.document.edit("No note", {}, [&](core::Song& song)
                        { song.updateEvents(id, [](core::EventList& e) { e.erase(0); }); });
        t.ws.refresh();
        t.type(U"0vjjjj]bh");
        t.type(U"M");
        CHECK(objects()[0].muted);
        CHECK(t.document.latestStep()->title == "Mute the C in Keys");
        // :mute leaves what's muted as it is.
        t.type(U":mute\n");
        CHECK(objects()[0].muted);
        t.type(U":unmute\n");
        CHECK_FALSE(objects()[0].muted);
    }
    SECTION("a box not holding the C's lowest note leaves it")
    {
        t.type(U"0");
        t.ws.handle(Key::typed(U'v', kCtrl), 0);
        t.type(U"kk]bhM");
        CHECK(noteMuted());
        CHECK_FALSE(objects()[0].muted);
    }
}

TEST_CASE("M over bars in the arrangement mutes their chord objects too")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    const auto noteMuted = [&] { return t.document.song().events(id)[0].muted; };
    t.ws.show(ViewKind::Arrangement);

    // Bar 1: its note and the C.
    t.type(U"0vM");
    CHECK(noteMuted());
    CHECK(objects()[0].muted);
    t.type(U"vM");
    CHECK_FALSE(noteMuted());
    CHECK_FALSE(objects()[0].muted);
    // Bar 2 holds the F alone, muted already, so it's unmuted; a box does the same.
    t.type(U"lvM");
    CHECK_FALSE(objects()[1].muted);
    t.ws.handle(Key::typed(U'v', kCtrl), 0);
    t.type(U"M");
    CHECK(objects()[1].muted);
    CHECK_FALSE(objects()[0].muted);
    t.type(U"u");
    CHECK_FALSE(objects()[1].muted);
}

TEST_CASE("ac takes a chord object and ic its notes, which d leaves to dac")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.type(U"jjjj"); // to C4, in the C, under the E4 note's time
    REQUIRE(t.view().currentChordObject() == 0);
    t.type(U"yic");
    CHECK(t.ws.message() == "Yanked the C's notes");
    t.type(U"dic");
    CHECK(t.ws.message().starts_with("The C's notes are made by it: dac deletes it"));
    REQUIRE(t.document.song().chordObjects(id).size() == 2);
    t.type(U"yac");
    CHECK(t.ws.message() == "Yanked the C");

    // The notes yic yanked put as plain notes, at the cursor's time.
    t.type(U"yic]b]bp");
    const auto events = t.document.song().events(id).all();
    std::vector<int> put;
    for (const auto& event : events)
        if (event.tick == 8 * t.q)
            put.push_back(std::get<core::Note>(event.data).pitch);
    CHECK(put == std::vector<int>{60, 64, 67});
    t.type(U"u");

    // vac selects its notes over its time, which d then deletes it by.
    t.type(U"[b[b");
    REQUIRE(t.view().currentChordObject() == 0);
    t.type(U"vac");
    REQUIRE(t.ws.mode() == Mode::Visual);
    t.type(U"d");
    CHECK(t.document.song().chordObjects(id).size() == 1);
    t.type(U"u");

    t.type(U"dac");
    CHECK(t.document.song().chordObjects(id).size() == 1);
    // Off one, ac says so.
    t.type(U"kkkkkkkkkkkk");
    t.type(U"dac");
    CHECK(t.ws.message() == "No chord object here");
}

TEST_CASE("in the event list ac takes a chord object's row and ic its notes")
{
    Listed t{MODAL_ANY_PPQN()};
    t.toChord(1);
    t.type(U"yic");
    CHECK(t.ws.message() == "Yanked the F's notes");
    t.type(U"dic");
    CHECK(t.ws.message().starts_with("The F's notes are made by it"));
    t.type(U"dac");
    CHECK(t.document.song().chordObjects(t.id()).size() == 1);
}

TEST_CASE("the arrangement takes chord objects with a bar's events, and shades bars by them")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.ws.show(ViewKind::Arrangement);
    // Bar 2 holds only the muted F: shaded grey, not drawn as an empty bar's line.
    const auto emptyLines = [&]
    {
        std::size_t lines = 0;
        for (const auto& region : t.ws.frame())
            for (const auto& shape : region.under)
                lines += shape.role == Role::BeatLine ? 1 : 0;
        return lines;
    };
    const auto before = emptyLines();
    t.document.edit("No F", {}, [&](core::Song& song) { song.removeChordObject(id, 1); });
    t.ws.refresh();
    CHECK(emptyLines() == before + 1);
    t.type(U"u");

    t.type(U"0yib");
    CHECK(t.ws.message().ends_with("yanked (1 event and a chord object)"));
    t.type(U"dib");
    CHECK(t.document.song().chordObjects(id).size() == 1);
}

TEST_CASE("transposing a chord object moves its symbol and register, in a key along the scale")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&](std::size_t i) { return t.document.song().chordObjects(id)[i]; };
    const auto name = [&](std::size_t i) { return core::chordText(object(i).chord, nullptr); };

    SECTION("by semitones, with ac")
    {
        t.type(U"jjjj"); // C4, in the C
        t.type(U",xtac2\n");
        CHECK(name(0) == "D");
        CHECK(object(0).registerPitch == 62);
        CHECK(t.document.latestStep()->title == "Transpose the C in Keys up 2 semitones");
    }
    SECTION("a range takes the notes with the chord objects")
    {
        t.type(U",xtib2\n");
        CHECK(name(0) == "D");
        const auto& events = t.document.song().events(id).all();
        REQUIRE(events.size() == 1);
        CHECK(std::get<core::Note>(events[0].data).pitch == 66);
        CHECK(t.document.latestStep()->title == "Transpose E4 and the C in Keys up 2 semitones");
    }
    SECTION("with the quick operators too")
    {
        t.type(U"2>ib");
        CHECK(name(0) == "D");
        CHECK(object(0).registerPitch == 62);
        t.type(U"2<ib");
        CHECK(name(0) == "C");
    }
    SECTION("in a key, each note along its scale, named again")
    {
        t.type(U"jjjj");
        t.type(U",xTac");
        t.type(U"C major\n2\n");
        CHECK(name(0) == "Em");
        CHECK(object(0).registerPitch == 64);
        // The F, alone in bar 2, up a degree is G.
        t.type(U"]b,xTib");
        t.type(U"\n1\n"); // the key it last had
        CHECK(name(1) == "G");
    }
    SECTION("too high for a register is refused")
    {
        t.document.edit("High", {},
                        [&](core::Song& song)
                        {
                            auto c = song.chordObjects(id)[0];
                            c.registerPitch = 126;
                            song.replaceChordObject(id, 0, c);
                        });
        t.ws.refresh();
        t.type(U",xtib2\n");
        CHECK(t.ws.message() == "That would take a chord object's register outside 0-127");
        CHECK(name(0) == "C");
    }
}

TEST_CASE("retrograde mirrors chord objects with the notes in the time they cover")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.type(U"0v]b]bh,xx");
    const auto objects = t.document.song().chordObjects(id);
    REQUIRE(objects.size() == 2);
    CHECK(objects[0].start == 0);
    CHECK(objects[0].chord == *core::parseChord("F"));
    CHECK(objects[0].muted);
    CHECK(objects[1].start == 4 * t.q);
    CHECK(objects[1].chord == *core::parseChord("C"));
    const auto& events = t.document.song().events(id).all();
    REQUIRE(events.size() == 1);
    CHECK(events[0].tick == 5 * t.q);
    t.type(U"u");
    CHECK(t.document.song().chordObjects(id)[0].chord == *core::parseChord("C"));
}

TEST_CASE("the event list's transforms take its chord object rows")
{
    Listed t{MODAL_ANY_PPQN()};
    t.toChord(0);
    t.type(U",xtac-1\n");
    CHECK(core::chordText(t.document.song().chordObjects(t.id())[0].chord, nullptr) == "B");
}

TEST_CASE("the arrangement's transforms take the chord objects in a bar")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.ws.show(ViewKind::Arrangement);
    t.type(U"0,xtib2\n");
    CHECK(core::chordText(t.document.song().chordObjects(id)[0].chord, nullptr) == "D");
    CHECK(std::get<core::Note>(t.document.song().events(id).all()[0].data).pitch == 66);
}

TEST_CASE("voicing a chord object sets its Inversion, Shape and Leading")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto c = [&] { return t.document.song().chordObjects(id)[0]; };
    t.type(U"jjjj"); // C4, in the C

    SECTION("inverting from where it is, as far as an inversion goes")
    {
        t.type(U",xCkac");
        CHECK(c().inversion == 1);
        CHECK(t.document.latestStep()->title == "Invert up the chords in the C in Keys");
        t.type(U",xCkac");
        t.type(U",xCkac");
        CHECK(c().inversion == 3);
        t.type(U",xCkac");
        CHECK(c().inversion == 3);
        CHECK(t.ws.message() ==
              "Nothing changed in the C in Keys; a chord object left as it was, led nearest the "
              "one before or inverted as far as an inversion goes (3)");
        t.type(U",xCjic");
        CHECK(c().inversion == 2);
    }
    SECTION("shapes and leading")
    {
        t.type(U",xC2ac");
        CHECK(c().shape == core::ChordObject::Shape::Drop2);
        t.type(U",xCoac");
        CHECK(c().shape == core::ChordObject::Shape::Spread);
        t.document.edit("Led", {},
                        [&](core::Song& song)
                        {
                            auto f = song.chordObjects(id)[1];
                            f.muted = false;
                            f.nearest = true;
                            song.replaceChordObject(id, 1, f);
                        });
        t.ws.refresh();
        // A led one isn't inverted, as Alt-k leaves it.
        t.type(U"]b");
        REQUIRE(t.view().currentChordObject() == 1);
        t.type(U",xCkac");
        CHECK(t.document.song().chordObjects(id)[1].inversion == 0);
        CHECK(t.document.song().chordObjects(id)[1].nearest);
        CHECK(t.ws.message().starts_with("Nothing changed in the F"));
    }
    SECTION("a range's notes are voiced, its chord objects set")
    {
        t.type(U",xC3ib");
        CHECK(c().shape == core::ChordObject::Shape::Drop3);
        CHECK(t.document.song().events(id).all().size() == 1);
    }
    SECTION("the panel starts from its settings, and sets all three")
    {
        t.document.edit("Inverted", {},
                        [&](core::Song& song)
                        {
                            auto object = song.chordObjects(id)[0];
                            object.inversion = 2;
                            object.shape = core::ChordObject::Shape::Close;
                            song.replaceChordObject(id, 0, object);
                        });
        t.ws.refresh();
        t.type(U",xCsac");
        CHECK(c().inversion == 2);
        t.ws.handle(Key::of(NamedKey::Up), 0);
        CHECK(c().inversion == 3);
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(c().inversion == 3);
        CHECK(c().shape == core::ChordObject::Shape::Close);
        CHECK(t.document.latestStep()->title ==
              "Voice the chords in the C in Keys, inverted up 3 times and closed");
    }
}

TEST_CASE("Leading isn't turned on with no chord object before to lead from")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&](std::size_t i) { return t.document.song().chordObjects(id)[i]; };
    t.document.edit("Both heard, the C inverted", {},
                    [&](core::Song& song)
                    {
                        auto c = song.chordObjects(id)[0];
                        c.inversion = 1;
                        song.replaceChordObject(id, 0, c);
                        auto f = song.chordObjects(id)[1];
                        f.muted = false;
                        f.inversion = 1;
                        song.replaceChordObject(id, 1, f);
                    });
    t.ws.refresh();

    SECTION("by , x C n, the first keeping its inversion and the rest led")
    {
        t.type(U"vit,xCn");
        CHECK_FALSE(object(0).nearest);
        CHECK(object(0).inversion == 1);
        CHECK(object(1).nearest);
        CHECK(object(1).inversion == 0);
        CHECK(t.ws.message().ends_with("; no chord object before the first to lead it from"));
    }
    SECTION("but with one before, its panel turns it on")
    {
        t.type(U"}kkk"); // in bar 2's F, A4 C5 F5 once inverted, or near it
        for (int i = 0; i < 24 && t.view().currentChordObject() != 1; ++i)
            t.type(U"k");
        REQUIRE(t.view().currentChordObject() == 1);
        t.type(U"e");
        t.goTo("Leading");
        t.ws.handle(Key::of(NamedKey::Up), 0);
        CHECK(object(1).nearest);
    }
    SECTION("in its panel, saying why")
    {
        REQUIRE(t.view().currentChordObject() == 0);
        t.type(U"e");
        t.goTo("Leading");
        t.ws.handle(Key::of(NamedKey::Up), 0);
        CHECK_FALSE(object(0).nearest);
        CHECK(t.ws.message() == "No chord object before this one to lead from");
    }
}

TEST_CASE("a chord object left first on its track has its Leading turned off")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    t.document.edit("Lead the F", {},
                    [&](core::Song& song)
                    {
                        auto f = song.chordObjects(id)[1];
                        f.muted = false;
                        f.nearest = true;
                        song.replaceChordObject(id, 1, f);
                    });
    t.ws.refresh();
    REQUIRE(t.view().currentChordObject() == 0);

    SECTION("by deleting the one before, undone with it")
    {
        t.type(U"x");
        REQUIRE(objects().size() == 1);
        CHECK_FALSE(objects()[0].nearest);
        t.type(U"]b");
        for (int i = 0; i < 24 && !t.view().currentChordObject(); ++i)
            t.type(U"k");
        CHECK(t.field("Leading") == "off");
        t.type(U"u");
        REQUIRE(objects().size() == 2);
        CHECK(objects()[1].nearest);
    }
    SECTION("but not by muting it, as it can be heard again")
    {
        t.type(U"M");
        CHECK(objects()[0].muted);
        CHECK(objects()[1].nearest);
    }
}

TEST_CASE("arrows mark a chord object led from the one before, and the one it's led from")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    const auto lead = [&](bool on)
    {
        t.document.edit("Lead the F", {},
                        [&](core::Song& song)
                        {
                            auto f = song.chordObjects(id)[1];
                            f.muted = false;
                            f.nearest = on;
                            song.replaceChordObject(id, 1, f);
                        });
        t.ws.refresh();
    };
    lead(false);
    CHECK(t.shows(U"C"));
    CHECK(t.shows(U"F"));
    lead(true);
    CHECK(t.shows(U"C→"));
    CHECK(t.shows(U"→F"));
    t.ws.show(ViewKind::EventList);
    CHECK(t.shows(U"C→"));
    CHECK(t.shows(U"→F"));
}

TEST_CASE("a symbol with arrows gives way to a small room, the arrow after it last")
{
    CHECK(markedSymbol(U"Am7", {.led = true, .leads = true}, 5) == U"→Am7→");
    CHECK(markedSymbol(U"Am7", {.led = true, .leads = true}, 4) == U"→A…→");
    CHECK(markedSymbol(U"Am7", {.led = true, .leads = true}, 3) == U"A…→");
    CHECK(markedSymbol(U"Am7", {.led = true, .leads = true}, 2) == U"A…");
    CHECK(markedSymbol(U"Am7", {.led = true, .leads = false}, 3) == U"→A…");
    CHECK(markedSymbol(U"C", {.led = false, .leads = true}, 1) == U"C");
    CHECK(markedSymbol(U"C", {.led = true, .leads = true}, 0).empty());
    CHECK(markedSymbol(U"Am7", {}, 3) == U"Am7");
}

TEST_CASE("the leader then h and b bakes chord objects into notes")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id).size(); };
    const auto notes = [&] { return t.document.song().events(id).size(); };

    SECTION("the one the cursor is on, leaving it on the nearest of the notes")
    {
        t.type(U"jj"); // D4, between the C's notes
        REQUIRE(t.view().currentChordObject() == 0);
        t.type(U",hb");
        // The E4 of the C ends where the track's own starts on beat 3.
        CHECK(t.ws.message() == "Baked the C into 3 notes; 1 fitted around notes already there");
        CHECK(objects() == 1);
        CHECK(notes() == 4);
        CHECK(std::get<core::Note>(t.document.song().events(id)[1].data).duration == 2 * t.q);
        CHECK(t.view().inspection().kind == "Note");
        CHECK(t.document.latestStep()->title == "Bake the C into notes");
        t.type(U"u");
        CHECK(objects() == 2);
        CHECK(notes() == 1);
    }
    SECTION("off one, those starting in the bar, a muted one into muted notes, and . repeats")
    {
        t.type(U"kkkkkkkk"); // above the C
        REQUIRE_FALSE(t.view().currentChordObject());
        t.type(U",hb");
        CHECK(objects() == 1);
        t.type(U"}.");
        CHECK(objects() == 0);
        CHECK(t.ws.message() == "Baked the F into 3 notes, all muted");
        t.type(U",hb");
        CHECK(t.ws.message() == "No chord objects start in this bar");
    }
    SECTION("a selection's, in one step")
    {
        t.type(U"vit,hb");
        CHECK(objects() == 0);
        CHECK(notes() == 7);
        CHECK(t.ws.message() ==
              "Baked 2 chord objects into 6 notes, 3 of them muted; 1 fitted around notes already "
              "there");
        t.type(U"u");
        CHECK(objects() == 2);
    }
    SECTION("the chord after keeps its voicing")
    {
        t.document.edit("Led", {},
                        [&](core::Song& song)
                        {
                            auto f = song.chordObjects(id)[1];
                            f.muted = false;
                            f.nearest = true;
                            song.replaceChordObject(id, 1, f);
                        });
        t.ws.refresh();
        t.type(U"jj,hb");
        CHECK(t.ws.message().ends_with("; the chord after keeps its voicing, its Leading now off"));
        CHECK_FALSE(t.document.song().chordObjects(id)[0].nearest);
    }
    SECTION("in the event list, the row's")
    {
        t.ws.show(ViewKind::EventList);
        t.type(U"gg,hb");
        CHECK(objects() == 1);
        CHECK(t.document.latestStep()->title == "Bake the C into notes");
    }
    SECTION("in the arrangement, the bar's, or on the strip the section's")
    {
        t.ws.show(ViewKind::Arrangement);
        t.type(U"0,hb");
        CHECK(objects() == 1);
        t.type(U"u");
        t.type(U"kkk,hb");
        CHECK(objects() == 0);
    }
}

TEST_CASE("the leader then h and f finds the chords in notes, its panel saying how")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    const auto notes = [&] { return t.document.song().events(id).all(); };
    // In bar 3 an Am under a G, and in bar 4 a G.
    t.document.edit(
        "Played", {},
        [&](core::Song& song)
        {
            song.updateEvents(
                id,
                [&](core::EventList& events)
                {
                    for (const int pitch : {57, 60, 64, 67})
                        events.insert({8 * t.q + t.q / 48,
                                       core::Note{static_cast<std::uint8_t>(pitch), 90, 4 * t.q}});
                    for (const int pitch : {55, 59, 62})
                        events.insert(
                            {12 * t.q, core::Note{static_cast<std::uint8_t>(pitch), 90, 4 * t.q}});
                });
        });
    t.ws.refresh();
    const auto before = t.document.song();
    t.type(U"]b]b");

    SECTION("the bar's, kept as one undo step")
    {
        t.type(U",hf");
        REQUIRE(t.ws.mode() == Mode::CommandLine);
        CHECK(objects().size() == 3); // previewed
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        REQUIRE(objects().size() == 3);
        CHECK(core::chordText(objects()[2].chord, nullptr) == "Am7");
        CHECK(objects()[2].start == 8 * t.q);
        CHECK(objects()[2].length == 4 * t.q);
        CHECK(objects()[2].velocity == 90);
        CHECK(notes().size() == 4); // bar 1's E4 and bar 4's three
        CHECK(t.ws.message() == "Found 1 chord in 4 notes");
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("with the top line kept, and the notes muted")
    {
        t.type(U",hf\t");
        t.ws.handle(Key::of(NamedKey::Down), 0); // Melody, from auto
        t.type(U"\t\t");
        t.ws.handle(Key::of(NamedKey::Up), 0); // Original notes
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        REQUIRE(objects().size() == 3);
        CHECK(core::chordText(objects()[2].chord, nullptr) == "Am");
        CHECK(notes().size() == 8);
        CHECK(std::ranges::count_if(notes(), &core::Event::muted) == 3);
        CHECK(t.ws.message() == "Found 1 chord in 3 notes, now muted");
    }
    SECTION("as played")
    {
        t.type(U",hf");
        t.ws.handle(Key::of(NamedKey::Up), 0);
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        REQUIRE(objects().size() == 3);
        CHECK(objects()[2].start == 8 * t.q + t.q / 48);
    }
    SECTION("cancelled, nothing changes")
    {
        t.type(U",hf\x1b");
        CHECK(t.document.song() == before);
        CHECK(t.ws.mode() == Mode::Normal);
    }
    SECTION("over a selection, in the event list, and by a command")
    {
        t.type(U"vit,hf");
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(objects().size() == 4);
        CHECK(t.ws.mode() == Mode::Normal);
        t.type(U"u");
        t.ws.show(ViewKind::EventList);
        t.type(U"gg]b]b:chord-find\n");
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(objects().size() == 3);
    }
    SECTION("refused where there are none")
    {
        t.type(U"[b,hf");
        CHECK(t.ws.message() == "There are no notes in this bar");
        t.type(U"[b,hf");
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(t.ws.message() == "No chords found to keep");
        CHECK(t.document.song() == before);
    }
}

TEST_CASE("an altered dominant's Tensions are listed, stepped and typed in the panel")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto chord = [&] { return t.document.song().chordObjects(id)[0].chord; };
    const auto up = [&] { t.ws.handle(Key::of(NamedKey::Up), 0); };
    const auto down = [&] { t.ws.handle(Key::of(NamedKey::Down), 0); };
    t.type(U"jjjj"); // C4, in the C
    CHECK_FALSE(t.field("Tensions"));

    // The field comes once the chord is one, and goes when it isn't.
    t.type(U"e");
    t.goTo("Chord");
    t.type(U"C7alt\n");
    CHECK(t.field("Chord") == "C7alt");
    CHECK(t.field("Tensions") == "#9 b13");
    CHECK(t.field("Notes") == "C4 E4 A#4 D#5 G#5");

    t.goTo("Tensions");
    down();
    CHECK(t.field("Tensions") == "b9 b13");
    down();
    CHECK(t.field("Tensions") == "b9 #11");
    up();
    up();
    up();
    CHECK(t.field("Tensions") == "#9 #11"); // round to the last
    t.type(U"b9 #5\n");
    CHECK(t.field("Tensions") == "#5 b9");
    CHECK(t.field("Chord") == "C7alt");
    down(); // from others, the first of the usual ones
    CHECK(t.field("Tensions") == "#9 b13");
    t.type(U"9\n");
    CHECK(t.ws.message().starts_with("Tensions are from b9"));
    CHECK(t.field("Tensions") == "#9 b13");
    t.type(U"\x1b"); // what was typed put back
    t.type(U"b9 b13\n");

    // Another typed over it keeps them, unless it says its own; another chord has none.
    t.goTo("Chord");
    t.type(U"F7alt\n");
    CHECK(t.field("Tensions") == "b9 b13");
    t.type(U"F7alt(b5)\n");
    CHECK(t.field("Tensions") == "b5");
    t.type(U"C7\n");
    CHECK_FALSE(t.field("Tensions"));
    t.type(U"C7alt(b9 b13)");
    t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    CHECK(t.ws.mode() == Mode::Normal);
    CHECK(chord() == *core::parseChord("C7alt(b9 b13)"));
    t.type(U"u"); // the panel's one undo step
    CHECK(chord() == *core::parseChord("C"));
}

TEST_CASE("the leader then h and c repeats an altered dominant with its tensions")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    t.type(U"]b]b,hcG7alt(b9 b13)\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 3);
    t.type(U"]b,hc\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 4);
    CHECK(t.document.song().chordObjects(id)[3].chord == *core::parseChord("G7alt(b9 b13)"));
}

TEST_CASE("the leader then x, C and t chooses altered dominants' tensions, once")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&](std::size_t i) { return t.document.song().chordObjects(id)[i]; };
    const auto set = [&](std::size_t i, std::string_view name, bool muted = false)
    {
        t.document.edit("Set", {},
                        [&](core::Song& song)
                        {
                            auto changed = song.chordObjects(id)[i];
                            changed.chord = *core::parseChord(name);
                            changed.muted = muted;
                            song.replaceChordObject(id, i, changed);
                        });
        t.ws.refresh();
    };

    SECTION("by the chord before, then kept as it changes")
    {
        set(0, "Dm7");
        set(1, "G7alt(b5)");
        const auto expected =
            core::nearestTensions(object(1), t.document.song().chordVoicings(id)[0]);
        REQUIRE(expected);
        t.type(U"]b,xCtib");
        CHECK(object(1).chord == *expected);
        CHECK(t.ws.message() == "G7alt: " + core::tensionsText(*expected) + ", closest to Dm7");
        CHECK(t.document.latestStep()->title == "Choose the tensions of the G7alt in Keys");
        set(0, "Abm7");
        CHECK(object(1).chord == *expected);
    }
    SECTION("over a selection, the first having none before it, the notes left alone")
    {
        set(0, "D7alt(b5)");
        set(1, "G7alt(b5)");
        t.type(U"vit,xCt");
        CHECK(object(0).chord == *core::parseChord("D7alt(b5)"));
        CHECK(object(1).chord != *core::parseChord("G7alt(b5)"));
        CHECK(t.ws.message().ends_with("; the first has no chord object before it"));
        CHECK(std::get<core::Note>(t.document.song().events(id)[0].data).pitch == 64);
    }
    SECTION("a muted chord before isn't one to go by")
    {
        set(0, "Dm7", true);
        set(1, "G7alt(b5)");
        t.type(U"]b,xCtib");
        CHECK(object(1).chord == *core::parseChord("G7alt(b5)"));
        CHECK(t.ws.refused());
        CHECK(t.ws.message() == "No chord object before it to choose its tensions by");
    }
    SECTION("refused where there are none")
    {
        t.type(U",xCtib");
        CHECK(t.ws.refused());
        CHECK(t.ws.message().starts_with("No altered dominants in E4 and the C in Keys"));
    }
}

TEST_CASE("the chord panel's fields keep their places as each is edited")
{
    Chords t;
    t.document.edit("Both heard", {},
                    [&](core::Song& song)
                    {
                        const auto id = song.tracks()[0]->id();
                        auto f = song.chordObjects(id)[1];
                        f.muted = false;
                        f.chord = *core::parseChord("F7alt");
                        song.replaceChordObject(id, 1, f);
                    });
    t.ws.refresh();
    t.type(U"\t\t");
    REQUIRE(t.view().currentChordObject() == 1);
    // Where each heading is, left to right.
    const auto places = [&]
    {
        std::vector<int> found;
        const auto frame = t.ws.frame();
        for (const auto* heading : {U"Chord", U"Tensions", U"Start", U"Length", U"Register",
                                    U"Inversion", U"Shape", U"Leading", U"Velocity"})
        {
            // The last of that name, as the kind is Chord too.
            int x = -1;
            for (const auto& region : frame)
                for (const auto& run : region.text)
                    if (run.text == heading)
                        x = std::max(x, run.x);
            CHECK(x >= 0);
            found.push_back(x);
        }
        return found;
    };
    const auto unedited = places();
    CHECK(std::ranges::is_sorted(unedited));
    t.type(U"e");
    for (const auto* heading : {"Chord", "Tensions", "Start", "Length", "Register", "Inversion",
                                "Shape", "Leading", "Velocity"})
    {
        INFO(heading);
        t.goTo(heading);
        CHECK(places() == unedited);
    }
    // Nor as something shorter is typed, or a choice with a longer name is made.
    t.goTo("Chord");
    t.type(U"A");
    CHECK(places() == unedited);
    t.type(U"\x1b");
    t.goTo("Leading");
    t.ws.handle(Key::of(NamedKey::Down), 0);
    REQUIRE(t.field("Leading") == "nearest");
    CHECK(places() == unedited);
}

TEST_CASE("chord objects are typed and shown by the user's own names, in both views")
{
    Listed t{MODAL_ANY_PPQN()};
    t.ws.setOwnChords({{"8", {4, 7, 12}}, {"458", {5, 7, 12}}});
    const auto shown = [&](std::u32string_view text)
    {
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (run.text == text)
                    return true;
        return false;
    };
    t.toChord(0);
    t.type(U"l\n"); // Data, typed over
    t.ws.handle(Key::of(NamedKey::Backspace), 0);
    t.type(U"G458\n");
    CHECK(t.object(0).chord.above == std::vector<int>{5, 7, 12});
    CHECK(t.cell(Column::Data).starts_with("G458"));
    CHECK(shown(U"G458"));
    // Without the names, or with others, the notes are the same and only what's shown changes.
    t.ws.setOwnChords({});
    CHECK(t.cell(Column::Data).starts_with("G(1 4 5 8)"));
}

TEST_CASE("the user's own chord names are made, offered, edited and moved along a scale")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto object = [&](std::size_t i) { return t.document.song().chordObjects(id)[i]; };
    t.type(U"]b]b,hcC458\n");
    CHECK(t.document.song().chordObjects(id).size() == 2); // not a chord without its name
    t.type(U"\x1b");
    t.ws.setOwnChords({{"8", {4, 7, 12}}, {"458", {5, 7, 12}}, {"34", {4, 5}}, {"m34", {3, 5}}});
    t.type(U",hcC458\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 3);
    CHECK(object(2).chord.above == std::vector<int>{5, 7, 12});
    CHECK(t.field("Chord") == "C458");
    CHECK(t.shows(U"C458"));
    // Offered by its name after it, its octave kept.
    t.type(U"]b,hc\n");
    REQUIRE(t.document.song().chordObjects(id).size() == 4);
    CHECK(object(3).chord == object(2).chord);
    // The Chord field reads them.
    t.type(U"e");
    t.goTo("Chord");
    t.type(U"C34\t");
    t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
    CHECK(t.field("Chord") == "C34");
    t.type(U",xTacC major\n1\n");
    CHECK(t.field("Chord") == "Dm34");
}

TEST_CASE("notes struck together are named by the user's own names")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Chords t{ppqn};
    t.ws.setOwnChords({{"8", {4, 7, 12}}});
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Add notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            id,
                            [&](core::EventList& events)
                            {
                                for (const auto pitch : std::array<std::uint8_t, 4>{60, 64, 67, 72})
                                    events.insert({8 * t.q, core::Note{pitch, 90, t.q}});
                            });
                    });
    t.type(U"]b]b");
    CHECK(t.shows(U"C8"));
}

TEST_CASE("the leader then h and f finds chords by the user's own names, as played")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto objects = [&] { return t.document.song().chordObjects(id); };
    t.document.edit(
        "Played", {},
        [&](core::Song& song)
        {
            song.updateEvents(
                id,
                [&](core::EventList& events)
                {
                    for (const int pitch : {60, 64, 67, 72})
                        events.insert(
                            {8 * t.q, core::Note{static_cast<std::uint8_t>(pitch), 90, 4 * t.q}});
                });
        });
    t.ws.refresh();
    t.type(U"]b]b");
    const auto found = [&]
    {
        t.type(U",hf");
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        REQUIRE(objects().size() == 3);
        return core::chordText(objects()[2].chord, nullptr, t.ws.ownChords());
    };
    SECTION("with them, its octave kept")
    {
        t.ws.setOwnChords({{"8", {4, 7, 12}}});
        CHECK(found() == "C8");
        CHECK(t.document.song().events(id).size() == 1); // bar 1's E4
    }
    SECTION("without them, its doubled note left aside")
    {
        CHECK(found() == "C");
        CHECK(t.document.song().events(id).size() == 2);
    }
}

TEST_CASE("a track with chord objects isn't given a drum map, nor are they baked onto one")
{
    Chords t;
    const auto id = t.document.song().tracks()[0]->id();
    t.type(U":drum-map\n");
    CHECK(t.said == "Keys has 2 chord objects: bake them into notes (, h b) or delete them before "
                    "choosing a drum map");
    CHECK_FALSE(t.document.song().track(id)->drumMap);

    t.document.edit("Kit", {},
                    [&](core::Song& song)
                    {
                        const auto kit = song.addTrack("Kit");
                        song.updateTrack(kit, [](core::Track& track)
                                         { track.drumMap = core::generalMidiDrumMap(); });
                    });
    t.ws.refresh();
    const auto version = t.document.version();
    t.type(U",kB");
    t.ws.handle(Key::of(NamedKey::Down), 0); // to Kit
    t.type(U"\n");
    CHECK(t.ws.message() ==
          "Chord objects are for pitched tracks, and Kit is a percussion track: , h b bakes Keys's "
          "into notes first");
    CHECK(t.document.version() == version);
}

TEST_CASE("the leader then h and s tries other chords in place of one, and keeps one")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    // C, G7 and F over bars 1 to 3, in C major.
    t.document.edit("Set", {},
                    [&](core::Song& song)
                    {
                        song.removeChordObject(id, 1);
                        song.addChordObject(id, chordObject("G7", 4 * t.q, 4 * t.q));
                        song.addChordObject(id, chordObject("F", 8 * t.q, 4 * t.q));
                    });
    t.ws.refresh();
    t.type(U":key C major\n");
    const auto before = t.document.song();
    const auto object = [&](std::size_t i) { return t.document.song().chordObjects(id)[i]; };
    const auto name = [&](std::size_t i) { return core::chordText(object(i).chord, nullptr); };
    const auto press = [&](NamedKey key, int times = 1)
    {
        for (int i = 0; i < times; ++i)
            t.ws.handle(Key::of(key), 0);
    };
    const auto keep = [&] { t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0); };
    // Text anywhere in the window, as the panel's rows are each one run.
    const auto shown = [&](std::u32string_view text)
    {
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (run.text.find(text) != std::u32string::npos)
                    return true;
        return false;
    };
    // Down the list until the song has a chord.
    const auto choose = [&](std::string_view wanted)
    {
        for (int i = 0; i < 20 && name(1) != wanted; ++i)
            press(NamedKey::Down);
        REQUIRE(name(1) == wanted);
    };
    t.goToBeat(4);
    t.type(U"jj");
    REQUIRE(t.view().currentChordObject() == 1);

    SECTION("each shown in its place, the one kept as one undo step")
    {
        t.type(U",hs");
        REQUIRE(t.ws.mode() == Mode::CommandLine);
        CHECK(shown(U"Substitute for G7"));
        CHECK(shown(U"as it is"));
        CHECK(shown(U"From C"));
        CHECK(shown(U"To F"));
        // Its voicing beside the list, each value next to its heading.
        int heading = 0;
        int value = 0;
        int ignored = 0;
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (region.background == Role::Panel && region.bounds.y > 300)
                    (run.text == U"Register" ? heading
                     : run.text == U"C4"     ? value
                                             : ignored) = run.x;
        CHECK(value - heading == 11 * kCell.width);
        CHECK(name(1) == "G7");
        press(NamedKey::Up); // the first already
        CHECK(name(1) == "G7");
        choose("Db7"); // scrolled down to
        CHECK(shown(U"tritone sub of G7"));
        CHECK(shown(U"0 shared, up m2"));
        CHECK(shown(U"1 shared, up M3"));
        keep();
        CHECK(t.ws.mode() == Mode::Normal);
        CHECK(name(1) == "Db7");
        CHECK(t.ws.message() == "Db7 in place of G7");
        CHECK(t.document.latestStep()->title == "Substitute Db7 for G7 in Keys");
        CHECK(t.view().currentChordObject() == 1); // the cursor still on it
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("cancelled, nothing changes")
    {
        t.type(U",hs");
        choose("Db7");
        t.type(U"\x1b");
        CHECK(t.ws.mode() == Mode::Normal);
        CHECK(t.document.song() == before);
        t.type(U",hs");
        keep(); // as it is
        CHECK(t.document.song() == before);
        CHECK(t.ws.message() == "The G7 is as it was");
    }
    SECTION("with its voicing, which goes from chord to chord")
    {
        t.type(U",hs\t\t"); // Register, then Inversion
        press(NamedKey::Up);
        CHECK(object(1).inversion == 1);
        t.type(U"\t\t"); // Leading
        press(NamedKey::Up);
        CHECK(object(1).nearest);
        t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
        t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
        t.ws.handle(Key::of(NamedKey::Tab, kShift), 0);
        t.ws.handle(Key::of(NamedKey::Tab, kShift), 0); // back to the list
        choose("Db7");
        CHECK(object(1).inversion == 1);
        CHECK(object(1).nearest);
        keep();
        CHECK(object(1).nearest);
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("leading refused on the first, as its inspector does")
    {
        t.goToBeat(0);
        REQUIRE(t.view().currentChordObject() == 0);
        t.type(U",hs\t\t\t\t");
        press(NamedKey::Up);
        CHECK(t.ws.message() == "No chord object before this one to lead from");
        CHECK_FALSE(object(0).nearest);
        t.type(U"\x1b");
    }
    SECTION("a narrow window, with how it moves in the message row")
    {
        t.ws.resize(90 * kCell.width, 35 * kCell.height, kCell);
        t.type(U",hs");
        CHECK_FALSE(shown(U"From C"));
        CHECK(shown(U"from C: 1 shared, down 4th"));
        press(NamedKey::Down);
        CHECK(name(1) != "G7");
        // Widened while it's open, the list goes on.
        const auto second = name(1);
        t.ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        press(NamedKey::Up);
        CHECK(name(1) == "G7");
        press(NamedKey::Down);
        CHECK(name(1) == second);
        t.type(U"\x1b");
    }
    SECTION("repeated, the panel opens for the chord there")
    {
        t.type(U",hs");
        choose("Db7");
        keep();
        t.goToBeat(8);
        for (int i = 0; i < 24 && t.view().currentChordObject() != 2; ++i)
            t.type(U"k");
        REQUIRE(t.view().currentChordObject() == 2);
        t.type(U".");
        CHECK(t.ws.mode() == Mode::CommandLine);
        CHECK(shown(U"Substitute for F"));
        CHECK(name(2) == "F");
        t.type(U"\x1b");
    }
    SECTION("in the event list, by the command, and refused on a note")
    {
        t.ws.show(ViewKind::EventList);
        t.type(U"gg");
        for (int i = 0; i < 20 && !shown(U"Substitute for G7"); ++i)
            t.type(U"\x1bj:chord-substitute\n");
        CHECK(shown(U"Substitute for G7"));
        press(NamedKey::Down);
        keep();
        CHECK(name(1) != "G7");
        t.ws.show(ViewKind::PianoRoll);
        t.goToBeat(2);
        while (t.view().cursor().pitch < 80)
            t.type(U"k");
        t.type(U",hs");
        CHECK(t.ws.mode() == Mode::Normal);
        CHECK(t.ws.message().find("finds chords in notes") != std::string::npos);
    }
}

TEST_CASE("q and the quantise transform move chord objects with notes")
{
    // Agreed 28 December 2026.
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto late = t.q / 12;
    const auto put = [&](core::Tick firstEnd, core::Tick second)
    {
        t.document.edit(
            "Late", {},
            [&](core::Song& song)
            {
                song.updateTrack(id,
                                 [](core::Track& track) { track.grid = core::NoteFraction{1, 4}; });
                song.updateEvents(id,
                                  [&](core::EventList& events)
                                  {
                                      events = {};
                                      events.insert({2 * t.q + late, core::Note{64, 90, t.q}});
                                      events.insert({second + late, core::ControlChange{64, 127}});
                                  });
                song.updateTrackContent(id,
                                        [&](core::EventList&, std::vector<core::ControllerRamp>&,
                                            std::vector<core::ChordObject>& chords)
                                        {
                                            chords = {chordObject("C", late, firstEnd - late),
                                                      chordObject("F", second, 2 * t.q)};
                                        });
            });
        t.ws.refresh();
    };
    const auto chords = [&] { return t.document.song().chordObjects(id); };
    put(4 * t.q + late, 4 * t.q + late);
    const auto before = t.document.song();
    SECTION("both, in one undo step, touching still")
    {
        t.type(U"2qq");
        REQUIRE(chords().size() == 2);
        CHECK(chords()[0].start == 0);
        CHECK(chords()[0].end() == 4 * t.q);
        CHECK(chords()[1].start == 4 * t.q);
        CHECK(t.document.song().events(id).all()[0].tick == 2 * t.q);
        // The pedal goes with the chord before it.
        CHECK(t.document.song().events(id).all()[1].tick == 4 * t.q + late);
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("the transform, with its settings")
    {
        t.type(U"v7l:quantize 1/4 strength=50 swing=50 move=starts pedals=stay\n");
        CHECK(chords()[0].start == late - late * 50 / 100);
        CHECK(chords()[0].end() == chords()[1].start);
    }
    SECTION("the transform's panel shows them moved before they're kept")
    {
        t.type(U"v7l,xq");
        CHECK(chords()[0].start == 0);
        CHECK(chords()[1].start == 4 * t.q);
        t.type(U"\x1b");
        CHECK(t.document.song() == before);
    }
    SECTION("and keeps them as one undo step")
    {
        t.type(U"v7l,xq");
        t.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(chords()[1].start == 4 * t.q);
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("a bar with only a chord object, and one in the arrangement")
    {
        t.document.edit("Clear", {}, [&](core::Song& song)
                        { song.updateEvents(id, [](core::EventList& events) { events = {}; }); });
        t.ws.refresh();
        t.type(U"qq");
        CHECK(chords()[0].start == 0);
        CHECK(chords()[1].start == 4 * t.q + late);
        t.type(U"u");
        t.ws.show(ViewKind::Arrangement);
        t.type(U"qq");
        CHECK(chords()[0].start == 0);
    }
    SECTION("not with only a search's matches selected")
    {
        t.type(U"/E4\n");
        t.type(U",ST");
        t.type(U"q");
        CHECK(t.document.song().events(id).all()[0].tick == 2 * t.q);
        CHECK(chords()[0].start == late);
        CHECK(chords()[1].start == 4 * t.q + late);
    }
    SECTION("two nearest one line: the further stays, and it says so")
    {
        put(t.q / 4, t.q / 3);
        t.type(U"qq");
        CHECK(chords()[0].start == 0);
        CHECK(chords()[1].start == t.q / 3);
        CHECK(t.ws.message() ==
              "1 chord object left where it was, as another is nearer its grid line");
    }
}

TEST_CASE("in the piano roll the chord objects a selection takes stand out, as notes do")
{
    // Asked for on trial, 28 December 2026.
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Clear", {}, [&](core::Song& song)
                    { song.updateEvents(id, [](core::EventList& events) { events = {}; }); });
    t.ws.refresh();
    const auto standing = [&]
    {
        int count = 0;
        for (const auto& region : t.ws.frame())
            for (const auto& shape : region.under)
                count += shape.role == Role::NoteSelected ? 1 : 0;
        return count;
    };
    const auto one = standing(); // the C, under the cursor
    REQUIRE(one > 0);
    t.type(U"v");
    CHECK(standing() == one);
    t.type(U"}"); // to the end, taking the F too
    CHECK(standing() == 2 * one);
    t.type(U"\x1b");

    // From inside the C on, it isn't taken, though the cursor started on it.
    t.type(U"gr");
    t.goToBeat(2);
    t.type(U"v");
    CHECK(standing() == 0);
    t.type(U"\x1b");
    CHECK(standing() == one);

    // A box takes those whose lowest note it holds.
    t.type(U"0");
    REQUIRE(t.view().cursor().pitch == 64);
    t.ws.handle(Key::typed(U'v', kCtrl), 0);
    CHECK(standing() == 0);
    t.type(U"jjjj");
    CHECK(standing() == one);
}

TEST_CASE("time stretch and note lengths change chord objects with the notes")
{
    // Agreed 28 December 2026.
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    using Spans = std::vector<std::pair<core::Tick, core::Tick>>;
    const auto put = [&](const Spans& spans, const std::vector<core::Event>& events)
    {
        t.document.edit("Put", {},
                        [&](core::Song& song)
                        {
                            song.updateEvents(id,
                                              [&](core::EventList& list)
                                              {
                                                  list = {};
                                                  for (const auto& event : events)
                                                      list.insert(event);
                                              });
                            song.updateTrackContent(
                                id,
                                [&](core::EventList&, std::vector<core::ControllerRamp>&,
                                    std::vector<core::ChordObject>& chords)
                                {
                                    chords.clear();
                                    for (const auto& [start, end] : spans)
                                        chords.push_back(chordObject("C", start, end - start));
                                });
                        });
        t.ws.refresh();
    };
    const auto spans = [&]
    {
        Spans found;
        for (const auto& each : t.document.song().chordObjects(id))
            found.emplace_back(each.start, each.end());
        return found;
    };
    const auto events = [&]
    {
        const auto& all = t.document.song().events(id).all();
        return std::vector<core::Event>{all.begin(), all.end()};
    };
    const auto q = t.q;
    const std::vector<core::Event> played{{q, core::Note{64, 90, q}},
                                          {q + q / 4, core::ControlChange{64, 127}},
                                          {q + q / 2, core::ControlChange{1, 30}},
                                          {2 * q, core::ControlChange{64, 0}}};

    SECTION("stretched together about the first of them, with the pedalling, in one undo step")
    {
        put({{0, q}, {q, 2 * q}}, played);
        const auto before = t.document.song();
        t.type(U",xsib2\n");
        CHECK(spans() == Spans{{0, 2 * q}, {2 * q, 4 * q}});
        CHECK(events() == std::vector<core::Event>{{q + q / 2, core::ControlChange{1, 30}},
                                                   {2 * q, core::Note{64, 90, 2 * q}},
                                                   {2 * q + q / 2, core::ControlChange{64, 127}},
                                                   {4 * q, core::ControlChange{64, 0}}});
        t.type(U"u");
        CHECK(t.document.song() == before);
    }
    SECTION("with only chord objects there, and . again")
    {
        put({{0, q}, {q, 4 * q}}, {});
        t.type(U",xsib1/2\n");
        CHECK(spans() == Spans{{0, q / 2}, {q / 2, 2 * q}});
        t.type(U".");
        CHECK(spans() == Spans{{0, q / 4}, {q / 4, q}});
    }
    SECTION("in the arrangement, with every event")
    {
        put({{0, q}, {q, 2 * q}}, played);
        t.ws.show(ViewKind::Arrangement);
        t.type(U"0,xsib2\n");
        CHECK(spans() == Spans{{0, 2 * q}, {2 * q, 4 * q}});
        REQUIRE(events().size() == 4);
        CHECK(events()[0].tick == 2 * q);
        CHECK(events()[2] == core::Event{3 * q, core::ControlChange{1, 30}});
    }
    SECTION("refused onto another, and out of its section, changing nothing")
    {
        put({{0, 4 * q}, {5 * q, 6 * q}}, played);
        const auto before = t.document.song();
        t.type(U",xsib2\n");
        CHECK(t.ws.message() == "A chord object would overlap another there");
        t.type(U",xsib64\n");
        CHECK(t.document.song() == before);
    }
    SECTION("refused where a pedal would pass another left where it is")
    {
        auto more = played;
        more.push_back({5 * q, core::ControlChange{64, 127}});
        put({{0, q}}, more);
        const auto before = t.document.song();
        t.type(U",xsib4\n");
        CHECK(t.ws.message().find("would move past") != std::string::npos);
        CHECK(t.document.song() == before);
    }
    SECTION("lengths, the notes' apart from the chord objects'")
    {
        put({{0, q}, {2 * q, 3 * q}},
            {{0, core::Note{64, 90, q / 4}}, {q, core::Note{65, 90, q / 4}}});
        t.type(U",xnib1/8\n");
        CHECK(spans() == Spans{{0, q / 2}, {2 * q, 2 * q + q / 2}});
        t.type(U"u,xnib300%\n");
        CHECK(spans() == Spans{{0, 2 * q}, {2 * q, 5 * q}});
        t.type(U"u,xniblegato\n");
        CHECK(spans() == Spans{{0, 2 * q}, {2 * q, 3 * q}});
        CHECK(std::get<core::Note>(events()[0].data).duration == q);
    }
    SECTION("the event list's rows")
    {
        put({{0, q}, {2 * q, 3 * q}}, {});
        t.ws.show(ViewKind::EventList);
        t.type(U"gg,xnib1/8\n");
        CHECK(spans() == Spans{{0, q / 2}, {2 * q, 2 * q + q / 2}});
        t.type(U",xsib2\n");
        CHECK(spans() == Spans{{0, q}, {4 * q, 5 * q}});
    }
}

TEST_CASE("the leader then t and v keeps a track's led chords within a range")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    const auto range = [&] { return t.document.song().track(id)->leadingRange; };
    t.type(U",tv");
    REQUIRE(t.ws.mode() == Mode::CommandLine);
    t.type(U"g3 G5\n");
    CHECK(range() == core::PitchRange{.lowest = 55, .highest = 79});
    CHECK(t.ws.message() == "Voice-leading range of Keys: G3 to G5");

    // The range there is offered at Enter, and undo takes it back.
    t.type(U",tv\n");
    CHECK(range() == core::PitchRange{.lowest = 55, .highest = 79});
    t.type(U"u");
    CHECK(range().whole());

    t.type(U":voice-leading-range G5 G3\n"); // either way round
    CHECK(range() == core::PitchRange{.lowest = 55, .highest = 79});
    t.type(U":voice-leading-range none\n");
    CHECK(range().whole());
    CHECK(t.said == "Voice-leading range of Keys: none");
    for (const auto* wrong : {U":voice-leading-range G3\n", U":voice-leading-range G3 H5\n",
                              U":voice-leading-range G3 G4 G5\n"})
    {
        t.type(wrong);
        CHECK(t.said.starts_with("Not a range of pitches"));
        CHECK(range().whole());
    }
}

TEST_CASE("a led chord the range has no room for is said, and percussion has no range")
{
    Chords t{MODAL_ANY_PPQN()};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit("Lead the F", t.ws.pianoRoll().place(),
                    [&](core::Song& song)
                    {
                        auto f = song.chordObjects(id)[1];
                        f.muted = false;
                        f.nearest = true;
                        REQUIRE(song.replaceChordObject(id, 1, f).done());
                    });
    t.ws.refresh();
    t.type(U":voice-leading-range C4 E4\n");
    CHECK(t.said == "Voice-leading range of Keys: C4 to E4; a chord doesn't fit it, so goes "
                    "outside as little as it can");

    t.document.edit("Drums", t.ws.pianoRoll().place(),
                    [&](core::Song& song)
                    {
                        const auto drums = song.addTrack("Drums");
                        song.updateTrack(drums,
                                         [](core::Track& track) { track.setPercussion(true); });
                    });
    t.ws.refresh();
    // Both tracks selected, the drums are left out.
    t.type(U"gtggVj:voice-leading-range G3 G5\n");
    CHECK(t.said == "Voice-leading range of Keys: G3 to G5");
    CHECK(t.document.song().tracks()[1]->leadingRange.whole());
    t.type(U"2gt:voice-leading-range G3 G5\n");
    CHECK(t.said == "Chords aren't led on a percussion track");
}

TEST_CASE("voicing notes nearest keeps to the track's leading range")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Chords t{ppqn};
    const auto id = t.document.song().tracks()[0]->id();
    t.document.edit(
        "Chords of notes", t.ws.pianoRoll().place(),
        [&](core::Song& song)
        {
            while (!song.chordObjects(id).empty())
                song.removeChordObject(id, 0);
            song.updateEvents(
                id,
                [&](core::EventList& events)
                {
                    events = {};
                    for (const int pitch : {60, 64, 67})
                        events.insert({0, core::Note{static_cast<std::uint8_t>(pitch), 90, t.q}});
                    for (const int pitch : {77, 81, 84})
                        events.insert({t.q, core::Note{static_cast<std::uint8_t>(pitch), 90, t.q}});
                });
            song.updateTrack(id, [](core::Track& track)
                             { track.leadingRange = {.lowest = 64, .highest = 79}; });
        });
    t.ws.refresh();
    t.type(U"gg,xCnib");
    for (const auto& event : t.document.song().events(id).all())
    {
        const auto& note = std::get<core::Note>(event.data);
        CHECK(note.pitch >= 64);
        CHECK(note.pitch <= 79);
    }
}
