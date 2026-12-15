// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/chord_object.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/merge.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

Chord chord(std::string_view text)
{
    const auto parsed = parseChord(text);
    REQUIRE(parsed);
    return *parsed;
}

ChordObject object(std::string_view text, Tick start, Tick length)
{
    return {.start = start, .length = length, .chord = chord(text)};
}

std::vector<int> pitches(const ChordObject& object, std::vector<int> before = {})
{
    return chordObjectPitches(object, before);
}

// The pitches of the notes sounding at a tick, lowest first.
std::vector<int> soundingAt(const Song& song, TrackId id, Tick tick)
{
    std::vector<int> result;
    for (const auto& event : song.soundingEvents(id).all())
    {
        if (const auto* note = std::get_if<Note>(&event.data); note && event.tick == tick)
        {
            result.push_back(note->pitch);
        }
    }
    std::ranges::sort(result);
    return result;
}

// A song of sections A and B, four bars of 4/4 each, with a track.
struct Fixture
{
    explicit Fixture(Ppqn ppqn)
        : song{ppqn}
        , bar{ppqn.whole()}
    {
        song.renameSection(0, "A");
        song.resizeSection(0, -4);
        song.insertEmptySection(1, "B", 4);
        id = song.addTrack("Keys");
    }

    Song song;
    Tick bar;
    TrackId id{};
};

} // namespace

TEST_CASE("a chord's base voicing stacks its notes above the bass, nearest the register")
{
    CHECK(baseVoicing(chord("C"), 60) == std::vector{60, 64, 67});
    CHECK(baseVoicing(chord("C"), 54) == std::vector{48, 52, 55}); // as near either way: lower
    CHECK(baseVoicing(chord("Em9"), 60) == std::vector{64, 67, 71, 74, 78});
    // A slash chord's bass lowest: inverted where it's one of the chord's notes, else below them.
    CHECK(baseVoicing(chord("G/B"), 60) == std::vector{59, 62, 67});
    CHECK(baseVoicing(chord("C/E"), 60) == std::vector{64, 67, 72});
    CHECK(baseVoicing(chord("G/A"), 60) == std::vector{57, 67, 71, 74});
    // Kept within MIDI's range where an octave lower or higher fits.
    CHECK(baseVoicing(chord("C"), 127) == std::vector{120, 124, 127});
    CHECK(baseVoicing(chord("C"), 0) == std::vector{0, 4, 7});
}

TEST_CASE("a chord object is inverted and shaped from its base voicing, as the voicing panel does")
{
    auto c = object("C", 0, 1);
    CHECK(pitches(c) == std::vector{60, 64, 67});
    c.inversion = 1;
    CHECK(pitches(c) == std::vector{64, 67, 72});
    c.inversion = 2;
    CHECK(pitches(c) == std::vector{67, 72, 76});
    c.inversion = -1;
    CHECK(pitches(c) == std::vector{55, 60, 64});

    auto maj7 = object("Cmaj7", 0, 1);
    maj7.shape = ChordObject::Shape::Drop2;
    CHECK(pitches(maj7) == std::vector{55, 60, 64, 71});
    maj7.inversion = 1; // drop-2 of the first inversion
    CHECK(pitches(maj7) == std::vector{59, 64, 67, 72});
    maj7.inversion = 0;
    maj7.shape = ChordObject::Shape::Spread;
    CHECK(pitches(maj7) == std::vector{60, 67, 76, 83});

    // Where the shape can't be made, the base voicing: drop-3 needs three notes.
    c.inversion = 0;
    c.shape = ChordObject::Shape::Drop3;
    CHECK(pitches(c) == std::vector{48, 64, 67});
    auto fifth = object("C(1 5)", 0, 1);
    fifth.shape = ChordObject::Shape::Drop3;
    CHECK(pitches(fifth) == std::vector{60, 67});
}

TEST_CASE("a chord object with leading nearest moves least from the one before")
{
    auto f = object("F", 0, 1);
    f.nearest = true;
    f.inversion = 2;                                            // set aside
    CHECK(pitches(f) == std::vector{65, 69, 72});               // none before: as based
    CHECK(pitches(f, {60, 64, 67}) == std::vector{60, 65, 69}); // C F A after C E G

    std::vector chain{object("C", 0, 1), object("F", 1, 1), object("G", 2, 1)};
    chain[1].nearest = true;
    chain[2].nearest = true;
    const auto notes = chordObjectNotes(chain);
    std::vector<int> g;
    for (const auto& note : notes)
    {
        if (note.tick == 2)
        {
            g.push_back(std::get<Note>(note.data).pitch);
        }
    }
    std::ranges::sort(g);
    CHECK(g == std::vector{59, 62, 67}); // B D G, nearer the G as based than D G B

    SECTION("a muted chord object is passed over, and leads nothing")
    {
        chain[1].muted = true;
        std::size_t muted = 0;
        g.clear();
        for (const auto& note : chordObjectNotes(chain))
        {
            muted += note.tick == 1 ? 1 : 0;
            if (note.tick == 2)
            {
                g.push_back(std::get<Note>(note.data).pitch);
            }
        }
        std::ranges::sort(g);
        CHECK(muted == 0);
        CHECK(g == std::vector{59, 62, 67}); // from C E G

        // Shown as it would play, led from the C before it, without leading the G.
        const auto voicings = chordObjectVoicings(chain);
        REQUIRE(voicings.size() == 3);
        CHECK(voicings[0] == std::vector{60, 64, 67});
        CHECK(voicings[1] == std::vector{60, 65, 69});
        CHECK(voicings[2] == std::vector{59, 62, 67});
    }
}

TEST_CASE("a chord object's notes are held for its length at its velocity")
{
    auto c = object("C", 10, 20);
    c.velocity = 70;
    const auto notes = chordObjectNotes(std::vector{c});
    REQUIRE(notes.size() == 3);
    for (const auto& note : notes)
    {
        CHECK(note.tick == 10);
        CHECK(std::get<Note>(note.data).duration == 20);
        CHECK(std::get<Note>(note.data).velocity == 70);
    }
}

TEST_CASE("a shape's name is read in any case")
{
    CHECK(parseChordShape("Drop-2") == ChordObject::Shape::Drop2);
    CHECK(parseChordShape("spread") == ChordObject::Shape::Spread);
    CHECK_FALSE(parseChordShape("drop2"));
    CHECK(toString(ChordObject::Shape::Drop3) == "drop-3");
}

TEST_CASE("chord objects sound on their track without being among the events edited")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, f.bar)).done());
    CHECK(song.events(f.id).empty());
    CHECK(song.performedEvents(f.id).empty());
    CHECK(soundingAt(song, f.id, 0) == std::vector{60, 64, 67});
    REQUIRE(song.chordObjects(f.id).size() == 1);
    CHECK(song.sections()[0]->content(f.id)->chords.size() == 1);

    // Leading follows the one before across a section's start.
    auto fChord = object("F", 4 * f.bar, f.bar);
    fChord.nearest = true;
    const auto added = song.addChordObject(f.id, fChord);
    REQUIRE(added.done());
    CHECK(added.index == 1);
    CHECK(soundingAt(song, f.id, 4 * f.bar) == std::vector{60, 65, 69});
    CHECK(song.sections()[1]->content(f.id)->chords[0].start == 0);

    SECTION("re-voiced by replacing it")
    {
        auto c = song.chordObjects(f.id)[0];
        c.inversion = 1;
        REQUIRE(song.replaceChordObject(f.id, 0, c).done());
        CHECK(soundingAt(song, f.id, 0) == std::vector{64, 67, 72});
        CHECK(soundingAt(song, f.id, 4 * f.bar) == std::vector{65, 69, 72}); // led from there
    }
    SECTION("removed")
    {
        REQUIRE(song.removeChordObject(f.id, 0));
        CHECK_FALSE(song.removeChordObject(f.id, 1));
        CHECK(song.chordObjects(f.id).size() == 1);
        CHECK(soundingAt(song, f.id, 4 * f.bar) == std::vector{65, 69, 72}); // none before
    }
    SECTION("baked into notes as it sounds")
    {
        const auto before = song.soundingEvents(f.id);
        REQUIRE(song.bakeChordObject(f.id, 1));
        CHECK(song.chordObjects(f.id).size() == 1);
        CHECK(song.events(f.id).size() == 3);
        CHECK(song.soundingEvents(f.id) == before);
        REQUIRE(song.bakeChordObject(f.id, 0));
        CHECK(song.chordObjects(f.id).empty());
        CHECK(song.events(f.id) == before);
        CHECK_FALSE(song.bakeChordObject(f.id, 0));
    }
}

TEST_CASE("a chord object is refused where it would overlap another or leave its section")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, f.bar)).done());
    CHECK(song.addChordObject(f.id, object("F", f.bar, f.bar)).done()); // touching
    const auto overlapping = song.addChordObject(f.id, object("G", f.bar / 2, f.bar));
    CHECK(overlapping.refusal == Song::RampRefusal::Collides);
    CHECK(overlapping.index == 0);
    CHECK(song.addChordObject(f.id, object("G", 3 * f.bar, 2 * f.bar)).refusal ==
          Song::RampRefusal::CrossesSection);
    CHECK(song.addChordObject(f.id, object("G", 7 * f.bar, 2 * f.bar)).refusal ==
          Song::RampRefusal::PastEnd);
    auto loud = object("G", 2 * f.bar, f.bar);
    loud.velocity = 128;
    CHECK(song.addChordObject(f.id, loud).refusal == Song::RampRefusal::Invalid);
    CHECK(song.addChordObject(TrackId{99}, object("G", 2 * f.bar, f.bar)).refusal ==
          Song::RampRefusal::NoTrack);
    CHECK(song.replaceChordObject(f.id, 0, object("G", 0, 2 * f.bar)).refusal ==
          Song::RampRefusal::Collides);
    CHECK(song.replaceChordObject(f.id, 5, object("G", 0, f.bar)).refusal ==
          Song::RampRefusal::NoRamp);
    CHECK(song.chordObjects(f.id).size() == 2);
}

TEST_CASE("a track's content is edited with its chord objects, refused as adding them would be")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, f.bar)).done());
    const auto moved = song.updateTrackContent(
        f.id,
        [&](EventList& events, std::vector<ControllerRamp>&, std::vector<ChordObject>& chords)
        {
            events.insert({0, Note{40, 90, f.bar}});
            chords[0].start = f.bar;
        });
    CHECK(moved.done());
    CHECK(song.chordObjects(f.id)[0].start == f.bar);
    CHECK(song.events(f.id).size() == 1);

    const auto before = song;
    const auto refused = song.updateTrackContent(
        f.id,
        [&](EventList& events, std::vector<ControllerRamp>&, std::vector<ChordObject>& chords)
        {
            events = EventList{};
            chords.push_back(object("F", f.bar + 1, f.bar));
        });
    CHECK(refused.refusal == Song::RampRefusal::Collides);
    CHECK(refused.chord);
    CHECK(refused.index == 1);
    CHECK(song == before);
}

TEST_CASE("chord objects go with their sections, cut where a section is split")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, 2 * f.bar)).done());
    REQUIRE(song.addChordObject(f.id, object("F", 2 * f.bar, f.bar)).done());
    const auto sounding = song.soundingEvents(f.id);
    const auto starts = [&]
    {
        std::vector<Tick> result;
        for (const auto& object : song.chordObjects(f.id))
        {
            result.push_back(object.start / f.bar);
            result.push_back(object.end() / f.bar);
        }
        return result;
    };

    SECTION("split and joined")
    {
        REQUIRE(song.splitSection(f.bar, "A2"));
        CHECK(starts() == std::vector<Tick>{0, 1, 1, 2, 2, 3});
        CHECK(song.sections()[1]->content(f.id)->chords[0].start == 0);
        REQUIRE(song.joinSections(0));
        CHECK(starts() == std::vector<Tick>{0, 1, 1, 2, 2, 3}); // each played again
    }
    SECTION("shortened")
    {
        REQUIRE(song.resizeSection(0, -3));
        CHECK(starts() == std::vector<Tick>{0, 1});
    }
    SECTION("bars inserted and removed")
    {
        REQUIRE(song.insertBars(2 * f.bar, 1).done);
        CHECK(starts() == std::vector<Tick>{0, 2, 3, 4});
        REQUIRE(song.removeBars(2 * f.bar, 1).done);
        CHECK(song.soundingEvents(f.id) == sounding);
    }
    SECTION("the song's end fitted after the last")
    {
        Song alone{ppqn};
        const auto id = alone.addTrack("Keys");
        REQUIRE(alone.addChordObject(id, object("C", 2 * f.bar, f.bar)).done());
        alone.fitToContent();
        CHECK(alone.end() == 3 * f.bar);
    }
}

TEST_CASE("chord objects are saved with the song, with their settings")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    auto c = object("C(1 3 4)/E", 0, f.bar);
    c.registerPitch = 48;
    c.inversion = -1;
    c.shape = ChordObject::Shape::Drop2;
    c.velocity = 80;
    c.muted = true;
    REQUIRE(song.addChordObject(f.id, c).done());
    auto fm = object("Fmaj7", f.bar, f.bar / 2);
    fm.nearest = true;
    REQUIRE(song.addChordObject(f.id, fm).done());
    const auto text = writeSong(song);
    CHECK(text.find("    chord 1:1:0 \"C(1 3 4)/E\" len=1/1 register=C3 inversion=-1 shape=drop-2 "
                    "vel=80 muted\n") != std::string::npos);
    CHECK(text.find("    chord 2:1:0 FMaj7 len=1/2 leading=nearest\n") != std::string::npos);
    const auto read = readSong(text, ppqn);
    INFO(read.error);
    REQUIRE(read.song);
    CHECK(*read.song == song);
    CHECK(writeSong(*read.song) == text);
}

TEST_CASE("a song file's chord lines say what's wrong with them")
{
    const auto error = [](const std::string& lines)
    {
        Song song;
        song.addTrack("Keys");
        REQUIRE(
            song.addChordObject(song.tracks()[0]->id(), object("C", 0, kPpqn.quarter())).done());
        auto text = writeSong(song);
        const auto at = text.find("    chord 1:1:0 C len=1/4\n");
        REQUIRE(at != std::string::npos);
        text.replace(at, std::string_view{"    chord 1:1:0 C len=1/4\n"}.size(), lines);
        return readSong(text).error;
    };
    CHECK(error("    chord 1:1:0 Em9 len=1/1\n").empty());
    CHECK(error("    chord 1:1:0 H7 len=1/1\n").find("unknown chord") != std::string::npos);
    CHECK(error("    chord 1:1:0 C\n").find("needs its length") != std::string::npos);
    CHECK(error("    chord 1:1:0\n").find("a chord is a position") != std::string::npos);
    CHECK(error("    chord 1:1:0 C len=1/1 shape=drop2\n").find("shape is") != std::string::npos);
    CHECK(error("    chord 1:1:0 C len=1/1 inversion=4\n").find("-3 to 3") != std::string::npos);
    CHECK(error("    chord 1:1:0 C len=1/1 register=H\n").find("register") != std::string::npos);
    CHECK(error("    chord 1:1:0 C len=1/1 leading=far\n").find("unknown chord setting") !=
          std::string::npos);
    CHECK(error("    chord 8:1:0 C len=2/1\n").find("past the end") != std::string::npos);
    CHECK(error("    chord 1:1:0 C len=1/1\n    chord 1:3:0 D len=1/1\n").find("overlaps") !=
          std::string::npos);
}

TEST_CASE("merging tracks brings their chord objects as chord objects")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    const auto pad = song.addTrack("Pad");
    REQUIRE(song.addChordObject(pad, object("C", 0, f.bar)).done());
    REQUIRE(song.addChordObject(f.id, object("F", f.bar, f.bar)).done());

    SECTION("as stored")
    {
        const std::vector sources{pad};
        const auto result = mergeTracks(song, sources, f.id, MergeSound::AsStored);
        REQUIRE(std::holds_alternative<Merged>(result));
        CHECK(std::get<Merged>(result).chords == 1);
        CHECK(song.chordObjects(f.id).size() == 2);
        CHECK(song.events(f.id).empty());
    }
    SECTION("transposed as the source's settings play it")
    {
        song.updateTrack(pad, [](Track& track) { track.transpose = 2; });
        const std::vector sources{pad};
        REQUIRE(std::holds_alternative<Merged>(
            mergeTracks(song, sources, f.id, MergeSound::AsOnSource)));
        const auto merged = song.chordObjects(f.id)[0];
        CHECK(chordText(merged.chord, nullptr) == "D");
        CHECK(merged.registerPitch == 62);
    }
    SECTION("refused where one would overlap the target's")
    {
        REQUIRE(song.replaceChordObject(pad, 0, object("C", f.bar / 2, f.bar)).done());
        const std::vector sources{pad};
        const auto before = song;
        const auto result = mergeTracks(song, sources, f.id, MergeSound::AsStored);
        REQUIRE(std::holds_alternative<MergeRefusal>(result));
        CHECK(std::get<MergeRefusal>(result).reason.find("overlap") != std::string::npos);
        CHECK(song == before);
    }
}

TEST_CASE("a track copied along time keeps its chord objects, cut at the song's sections")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 2 * f.bar, 2 * f.bar)).done());
    const auto copy = song.copyTrack(f.id);
    REQUIRE(copy);

    Song other{ppqn}; // one section, of 8 bars after growing, split differently
    other.resizeSection(0, -5);
    other.insertEmptySection(1, "B", 5);
    const auto id = other.insertTrack(0, *copy);
    REQUIRE(id);
    const auto chords = other.chordObjects(*id);
    REQUIRE(chords.size() == 2);
    CHECK(chords[0].start == 2 * f.bar);
    CHECK(chords[0].end() == 3 * f.bar);
    CHECK(chords[1].start == 3 * f.bar);
    CHECK(chords[1].end() == 4 * f.bar);
}

TEST_CASE("a chord transposed in a key moves each note along the scale and is named again")
{
    using namespace modal::core;
    const auto key = *parseKey("C major", builtInScales());
    const auto moved = [&](std::string_view name, int degrees)
    { return chordText(transposedChordInKey(*parseChord(name), key, degrees), &key); };
    CHECK(moved("C", 2) == "Em");
    CHECK(moved("C", 1) == "Dm");
    CHECK(moved("G7", 2) == "Bm7b5");
    CHECK(moved("Am7", 1) == "Bm7b5");
    CHECK(moved("CMaj7", 3) == "FMaj7");
    CHECK(moved("Em", -2) == "C");
    CHECK(moved("G/B", 1) == "Am/C");
    // Notes making no standard name keep the quality, the root moving along the scale.
    CHECK(moved("C(1 3 4)", 1) == "D(1 3 4)");
    // In a minor key, spelled by it.
    const auto eb = *parseKey("C minor", builtInScales());
    CHECK(chordText(transposedChordInKey(*parseChord("Cm"), eb, 2), &eb) == "Eb");

    // A chord object's register goes as many degrees.
    ChordObject object;
    object.chord = *parseChord("C");
    object.registerPitch = 60;
    REQUIRE(transposeChordObjectInKey(object, key, 2));
    CHECK(object.registerPitch == 64);
    CHECK(chordText(object.chord, &key) == "Em");
    object.registerPitch = 127;
    CHECK_FALSE(transposeChordObjectInKey(object, key, 1));
    CHECK(object.registerPitch == 127);
}
