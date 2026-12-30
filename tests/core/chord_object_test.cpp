// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/chord_object.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/drum_map.hpp>
#include <modal/core/merge.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/takes.hpp>
#include <modal/core/transforms.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <array>
#include <string>
#include <string_view>
#include <utility>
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
    const auto notes = chordObjectNotes(chain, {});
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
        for (const auto& note : chordObjectNotes(chain, {}))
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
        const auto voicings = chordObjectVoicings(chain, {});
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
    const auto notes = chordObjectNotes(std::vector{c}, {});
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
        REQUIRE(song.bakeChordObjects(f.id, std::array{std::size_t{1}}));
        CHECK(song.chordObjects(f.id).size() == 1);
        CHECK(song.events(f.id).size() == 3);
        CHECK(song.soundingEvents(f.id) == before);
        REQUIRE(song.bakeChordObjects(f.id, std::array{std::size_t{0}}));
        CHECK(song.chordObjects(f.id).empty());
        CHECK(song.events(f.id) == before);
        CHECK_FALSE(song.bakeChordObjects(f.id, std::array{std::size_t{0}}));
    }
}

TEST_CASE("baking chord objects keeps the voicing of one led from them, and mutes a muted one's")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, f.bar)).done());
    auto muted = object("Dm", f.bar, f.bar);
    muted.muted = true;
    REQUIRE(song.addChordObject(f.id, muted).done());
    auto led = object("F", 2 * f.bar, f.bar);
    led.nearest = true;
    REQUIRE(song.addChordObject(f.id, led).done());
    led.chord = chord("G7");
    led.start = 4 * f.bar; // in the next section
    REQUIRE(song.addChordObject(f.id, led).done());
    const auto before = song.soundingEvents(f.id);

    SECTION("the first, the next no longer led but the one after it still")
    {
        const auto done = song.bakeChordObjects(f.id, std::array{std::size_t{0}});
        REQUIRE(done);
        CHECK(done->objects == 1);
        CHECK(done->notes == 3);
        CHECK(done->muted == 0);
        CHECK(done->fitted == 0);
        CHECK(done->unled == 1);
        CHECK(song.soundingEvents(f.id) == before);
        REQUIRE(song.chordObjects(f.id).size() == 3);
        CHECK_FALSE(song.chordObjects(f.id)[1].nearest);
        CHECK(song.chordObjects(f.id)[2].nearest);
    }
    SECTION("several at once, a muted one into muted notes, which nothing was led from")
    {
        const auto done = song.bakeChordObjects(f.id, std::array{std::size_t{1}, std::size_t{2}});
        REQUIRE(done);
        CHECK(done->objects == 2);
        CHECK(done->notes == 6);
        CHECK(done->muted == 3);
        CHECK(done->unled == 1);
        REQUIRE(song.chordObjects(f.id).size() == 2);
        CHECK_FALSE(song.chordObjects(f.id)[1].nearest);
        std::vector<Event> heard;
        for (const auto& event : song.soundingEvents(f.id).all())
            if (!event.muted)
                heard.push_back(event);
        CHECK(std::ranges::equal(heard, before.all()));
    }
    SECTION("only the muted one, the next led as it was")
    {
        const auto done = song.bakeChordObjects(f.id, std::array{std::size_t{1}});
        REQUIRE(done);
        CHECK(done->unled == 0);
        CHECK(song.chordObjects(f.id)[1].nearest);
    }
}

TEST_CASE("chord objects are linked by Leading, past a muted one to the last heard")
{
    const auto led = [](std::string_view name, Tick start, bool muted = false)
    {
        auto made = object(name, start, 1);
        made.nearest = true;
        made.muted = muted;
        return made;
    };
    const std::vector<ChordObject> objects{led("C", 0), led("F", 1, true), led("G", 2),
                                           object("Am", 3, 1), object("Dm", 4, 1)};
    CHECK(chordLinks(objects) == std::vector<ChordLinks>{{.led = false, .leads = true},
                                                         {.led = true, .leads = false},
                                                         {.led = true, .leads = false},
                                                         {},
                                                         {}});
    CHECK(chordLinks({}).empty());
}

TEST_CASE("a song file's first chord object is read with Leading off, the next keeping it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    for (int i = 0; i < 2; ++i)
    {
        auto made = object("C", i * f.bar, f.bar);
        made.nearest = true;
        REQUIRE(f.song.addChordObject(f.id, made).done());
    }
    const auto read = readSong(writeSong(f.song), ppqn);
    REQUIRE(read.song);
    CHECK_FALSE(read.song->chordObjects(f.id)[0].nearest);
    CHECK(read.song->chordObjects(f.id)[1].nearest);
}

TEST_CASE("any voicing a chord object is led to can be kept with Leading off")
{
    using Shape = ChordObject::Shape;
    const auto shape = GENERATE(Shape::None, Shape::Close, Shape::Spread, Shape::Drop2);
    const std::vector<std::vector<int>> befores{{48, 52, 55}, {60, 64, 67, 71}, {72, 79, 88}};
    for (const std::string_view name : {"C", "F#m", "Bbmaj7", "Em9", "G/B", "G/A", "C13"})
    {
        for (const auto& before : befores)
        {
            auto led = object(name, 0, 1);
            led.nearest = true;
            led.shape = shape;
            const auto played = pitches(led, before);
            INFO(name << " before " << before.front());
            const auto kept = unledAs(led, played);
            REQUIRE(kept);
            CHECK_FALSE(kept->nearest);
            CHECK(kept->valid());
            CHECK(pitches(*kept) == played);
        }
    }
}

TEST_CASE("baked notes are fitted round the track's own of their pitch")
{
    // A baked C4 from 10 to 20, and one of the track's own.
    const auto note = [](Tick from, Tick to, bool muted = false)
    { return Event{from, Note{60, 100, to - from}, muted}; };
    const auto own = [](Tick from, Tick to, bool muted = false)
    { return Event{from, Note{60, 50, to - from}, muted}; };
    const auto fit = [](std::vector<Event> mine, Event baked)
    {
        EventList events;
        for (auto& event : mine)
            events.insert(event);
        const auto done = insertBaked(events, {baked});
        CHECK(done.fitted == 1);
        return std::vector<Event>{events.all().begin(), events.all().end()};
    };
    using Events = std::vector<Event>;

    // Whichever starts first ends where the other starts.
    CHECK(fit({own(5, 30)}, note(10, 20)) == Events{own(5, 10), note(10, 20)});
    CHECK(fit({own(15, 17)}, note(10, 20)) == Events{note(10, 15), own(15, 17)});
    CHECK(fit({own(5, 12), own(15, 17)}, note(10, 20)) ==
          Events{own(5, 10), note(10, 15), own(15, 17)});
    // Together, the track's own stays.
    CHECK(fit({own(10, 12)}, note(10, 20)) == Events{own(10, 12)});
    CHECK(fit({own(10, 12, true)}, note(10, 20, true)) == Events{own(10, 12, true)});
    // A muted baked note never changes one that's heard.
    CHECK(fit({own(5, 30)}, note(10, 20, true)) == Events{own(5, 30)});
    CHECK(fit({own(10, 12)}, note(10, 20, true)) == Events{own(10, 12)});
    CHECK(fit({own(15, 17)}, note(10, 20, true)) == Events{note(10, 15, true), own(15, 17)});
    // Nor does a muted note of the track's own change a baked one that's heard.
    CHECK(fit({own(5, 30, true)}, note(10, 20)) == Events{own(5, 10, true), note(10, 20)});
    CHECK(fit({own(10, 12, true)}, note(10, 20)) == Events{note(10, 20)});
    CHECK(fit({own(15, 17, true)}, note(10, 20)) == Events{note(10, 20)});

    // Touching, or at another pitch, they don't meet.
    EventList apart;
    apart.insert(own(5, 10));
    apart.insert(own(20, 25));
    apart.insert({10, Note{61, 50, 10}});
    CHECK(insertBaked(apart, {note(10, 20)}).fitted == 0);
    CHECK(apart.size() == 4);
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

TEST_CASE("chord objects change mode with each chord tone keeping its degree, named again")
{
    const auto major = *parseKey("C major", builtInScales());
    const auto dorian = *parseKey("C dorian", builtInScales());
    const auto minor = *parseKey("C minor", builtInScales());
    const auto changed = [](std::string_view name, const Key& from, const Key& to)
    { return chordText(chordInMode(*parseChord(name), from, to), &to); };
    CHECK(changed("G7", major, dorian) == "Gm7");
    CHECK(changed("C", major, minor) == "Cm");
    CHECK(changed("Em", major, dorian) == "Eb");
    CHECK(changed("Dm7", major, minor) == "Dm7b5");
    CHECK(changed("G/B", major, minor) == "Gm/Bb");
    CHECK(changed("F", major, dorian) == "F");
    // Back again, as the two scales have as many notes.
    CHECK(changed("Gm7", dorian, major) == "G7");
    // An altered dominant keeps its quality, its root moving.
    CHECK(changed("A7alt", major, minor) == "Ab7alt");

    // A chord object's register goes by degree too.
    ChordObject object;
    object.chord = *parseChord("C");
    object.registerPitch = 64;
    REQUIRE(changeChordObjectMode(object, major, minor));
    CHECK(object.registerPitch == 63);
    CHECK(chordText(object.chord, &minor) == "Cm");
    // G9 is the fifth degree, G#9 in lydian augmented, past the highest note.
    const auto augmented = *parseKey("C lydian-augmented", builtInScales());
    object.chord = *parseChord("G");
    object.registerPitch = 127;
    CHECK_FALSE(changeChordObjectMode(object, major, augmented));
    CHECK(object.registerPitch == 127);
    CHECK(chordText(object.chord, &major) == "G");
}

TEST_CASE("an altered dominant's tensions are chosen to move least from the chord before")
{
    auto altered = object("G7alt", 0, 1);
    altered.registerPitch = 55;
    const auto chosen = [&](const std::vector<int>& before)
    {
        const auto found = nearestTensions(altered, before);
        REQUIRE(found);
        return tensionsText(*found);
    };

    SECTION("each pair, after the notes it plays itself")
    {
        for (const bool nearest : {false, true})
            for (const auto pair : usualTensions())
            {
                INFO(pair);
                altered.nearest = false;
                altered.chord = *withTensions(altered.chord, pair);
                const auto before = pitches(altered);
                altered.nearest = nearest;
                altered.chord = chord("G7alt(b5)"); // whatever it had
                CHECK(chosen(before) == pair);
            }
    }
    SECTION("with Leading on, none of the others is voiced nearer")
    {
        altered.nearest = true;
        const std::vector<int> before{53, 57, 60, 62, 64}; // Dm9, as F A C D E
        altered.chord = *nearestTensions(altered, before);
        const auto best = voicingDistance(before, pitches(altered, before));
        for (const auto pair : usualTensions())
        {
            auto other = altered;
            other.chord = *withTensions(other.chord, pair);
            CHECK(voicingDistance(before, pitches(other, before)) >= best);
        }
    }
    SECTION("not without a chord before, nor for another chord")
    {
        CHECK_FALSE(nearestTensions(altered, {}));
        CHECK_FALSE(nearestTensions(object("G7", 0, 1), std::vector<int>{60, 64, 67}));
    }
}

TEST_CASE("an altered dominant is saved with its tensions, and transposed with them")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto altered = object("G7alt(b9 #11)", 0, f.bar);
    REQUIRE(f.song.addChordObject(f.id, altered).done());
    const auto read = readSong(writeSong(f.song), ppqn);
    INFO(read.error);
    REQUIRE(read.song);
    REQUIRE(read.song->chordObjects(f.id).size() == 1);
    CHECK(read.song->chordObjects(f.id)[0] == altered);

    CHECK(transposeChordObject(altered, 1));
    CHECK(altered.chord == chord("Ab7alt(b9 #11)"));
}

TEST_CASE("a chord's 8 is the octave of whichever note is lowest")
{
    auto c8 = object("C(1 3 5 8)", 0, 1);
    CHECK(pitches(c8) == std::vector<int>{60, 64, 67, 72});
    c8.inversion = 1;
    CHECK(pitches(c8) == std::vector<int>{64, 67, 72, 76}); // E G C E
    c8.inversion = 2;
    CHECK(pitches(c8) == std::vector<int>{67, 72, 76, 79});
    c8.inversion = -1;
    CHECK(pitches(c8) == std::vector<int>{55, 60, 64, 67});
    // Over a bass of its own the same, and over another the chord as it is.
    CHECK(pitches(object("C(1 3 5 8)/E", 0, 1)) == std::vector<int>{64, 67, 72, 76});
    CHECK(pitches(object("C(1 3 5 8)/D", 0, 1)) == std::vector<int>{62, 72, 76, 79, 84});
    // Led nearest too.
    c8.inversion = 0;
    c8.nearest = true;
    CHECK(pitches(c8, {55, 60, 64, 67}) == std::vector<int>{55, 60, 64, 67});
    CHECK(pitches(c8, {64, 67, 71, 76}) == std::vector<int>{64, 67, 72, 76});
    // Kept so with Leading off.
    const auto kept = unledAs(c8, std::vector<int>{64, 67, 72, 76});
    REQUIRE(kept);
    CHECK(pitches(*kept) == std::vector<int>{64, 67, 72, 76});
    // And one with no 8 but a note twice is inverted as its notes are.
    auto tenth = object("C(1 3 5 10)", 0, 1);
    tenth.inversion = 1;
    CHECK(pitches(tenth).front() == 64);
}

TEST_CASE("a song with chords of the user's own names is the same without them")
{
    const std::vector<OwnChord> own{{"458", {5, 7, 12}}, {"sus", {5, 11}}};
    const std::vector<OwnChord> other{{"four", {5, 7, 12}}};
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    for (const auto& [name, bar] : {std::pair{"C458", 0}, std::pair{"Gsus", 1}})
    {
        ChordObject made;
        made.start = bar * f.bar;
        made.length = f.bar;
        made.chord = *parseChord(name, own);
        REQUIRE(f.song.addChordObject(f.id, made).done());
    }
    const auto text = writeSong(f.song);
    CHECK(text.find("C(1 4 5 8)") != std::string::npos);
    CHECK(text.find("458") == std::string::npos);
    const auto read = readSong(text, ppqn);
    REQUIRE(read.song);
    CHECK(*read.song == f.song);
    const auto shown = [&](std::size_t i, OwnChords names)
    { return chordText(read.song->chordObjects(f.id)[i].chord, nullptr, names); };
    CHECK(shown(0, own) == "C458");
    CHECK(shown(1, own) == "Gsus");
    CHECK(shown(0, {}) == "C(1 4 5 8)");
    CHECK(shown(1, {}) == "G(1 4 7)");
    CHECK(shown(0, other) == "Cfour");
}

TEST_CASE("a percussion track can't have chord objects, by any edit")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    auto& song = f.song;
    REQUIRE(song.addChordObject(f.id, object("C", 0, f.bar)).done());
    const auto kit = song.addTrack("Kit");
    REQUIRE(song.updateTrack(kit, [](Track& track) { track.drumMap = generalMidiDrumMap(); }));

    // A drum map on a track with chord objects.
    CHECK_FALSE(song.updateTrack(f.id, [](Track& track) { track.drumMap.emplace(); }));
    CHECK_FALSE(song.track(f.id)->drumMap);
    CHECK_FALSE(song.updateTrack(f.id, [](Track& track) { track.setPercussion(true); }));
    CHECK_FALSE(song.track(f.id)->percussion);
    // Its other settings still change.
    CHECK(song.updateTrack(f.id, [](Track& track) { track.transpose = 2; }));

    // Chord objects on a track with a drum map, made, put or merged.
    CHECK(song.addChordObject(kit, object("C", 0, f.bar)).refusal == Song::RampRefusal::Percussion);
    const auto put = song.updateTrackContent(kit, [&](EventList&, auto&, auto& chords)
                                             { chords.push_back(object("F", 0, f.bar)); });
    CHECK(put.refusal == Song::RampRefusal::Percussion);
    CHECK(put.chord);
    const std::vector sources{f.id};
    const auto before = song;
    const auto merged = mergeTracks(song, sources, kit, MergeSound::AsStored);
    REQUIRE(std::holds_alternative<MergeRefusal>(merged));
    CHECK(std::get<MergeRefusal>(merged).reason ==
          "Its chord objects can't go on Kit, a percussion track: , h b bakes them into notes "
          "first");
    CHECK(song == before);
    // Baked to it from a comp, only where the comp has none in the range.
    CHECK(bakeCompToTrack(song, f.id, kit, 0, f.bar) == 0);
    CHECK(song == before);
    REQUIRE(song.updateEvents(f.id, [&](EventList& events)
                              { events.insert({2 * f.bar, Note{60, 90, f.bar}}); }));
    CHECK(bakeCompToTrack(song, f.id, kit, 2 * f.bar, 3 * f.bar) != 0);
    CHECK(song.chordObjects(kit).empty());

    // With percussion off its drum map only names pitches, so it can, and change its map.
    REQUIRE(song.updateTrack(kit, [](Track& track) { track.setPercussion(false); }));
    CHECK(song.addChordObject(kit, object("C", 0, f.bar)).done());
    CHECK(song.updateTrack(kit, [](Track& track) { track.drumMap->name = "Switches"; }));
    CHECK_FALSE(song.updateTrack(kit, [](Track& track) { track.setPercussion(true); }));
}

TEST_CASE("a song file's chord objects on a track with a drum map are read as notes")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Fixture f{ppqn};
    REQUIRE(f.song.addChordObject(f.id, object("C", 0, f.bar)).done());
    REQUIRE(f.song.addChordObject(f.id, object("F", f.bar, f.bar)).done());
    // As a file made by hand might have them.
    auto text = writeSong(f.song);
    const auto declared = text.find("\"Keys\"");
    REQUIRE(declared != std::string::npos);
    const auto lineEnd = text.find('\n', declared);
    text.insert(lineEnd + 1, "  drum-map \"Kit\"\n");

    const auto read = readSong(text, ppqn);
    REQUIRE(read.song);
    const auto& song = *read.song;
    REQUIRE(song.track(f.id)->drumMap);
    CHECK(song.chordObjects(f.id).empty());
    CHECK(soundingAt(song, f.id, 0) == pitches(object("C", 0, f.bar)));
    CHECK(soundingAt(song, f.id, f.bar) == pitches(object("F", f.bar, f.bar)));
    CHECK(read.warnings == std::vector<std::string>{
                               "Keys's chord objects are notes now, as a percussion track can't "
                               "have chord objects"});
    // And none to say for an ordinary song.
    CHECK(readSong(writeSong(f.song), ppqn).warnings.empty());
}

namespace
{

// Major chords twice round the cycle of fifths, each led from the one before.
std::vector<ChordObject> cycleOfFifths()
{
    std::vector<ChordObject> chain;
    for (int round = 0; round < 2; ++round)
        for (const std::string_view name :
             {"C", "F", "Bb", "Eb", "Ab", "Db", "Gb", "B", "E", "A", "D", "G"})
            chain.push_back(object(name, static_cast<Tick>(chain.size()), 1));
    chain.push_back(object("C", static_cast<Tick>(chain.size()), 1));
    for (std::size_t i = 1; i < chain.size(); ++i)
        chain[i].nearest = true;
    return chain;
}

} // namespace

TEST_CASE("chords led round the cycle of fifths climb, unless kept within a range")
{
    const auto chain = cycleOfFifths();
    const auto free = chordObjectVoicings(chain, {});
    CHECK(free.front() == std::vector{60, 64, 67});
    CHECK(free.back() == std::vector{84, 88, 91}); // two octaves up

    const PitchRange range{.lowest = 55, .highest = 79}; // G3 to G5
    const auto kept = chordObjectVoicings(chain, range);
    CHECK(kept.front() == free.front());
    for (const auto& pitches : kept)
    {
        CHECK(pitches.front() >= range.lowest);
        CHECK(pitches.back() <= range.highest);
    }
    CHECK(ledOutside(chain, range) == 0);
    // The same until one would go over the top.
    CHECK(kept[3] == free[3]);

    // Notes led the same way go the same places.
    EventList events;
    for (const auto& chord : chain)
        for (const int pitch : chordObjectPitches(chord, {}))
            events.insert({chord.start, Note{static_cast<std::uint8_t>(pitch), 90, 1}});
    std::vector<std::size_t> all(events.size());
    for (std::size_t i = 0; i < all.size(); ++i)
        all[i] = i;
    const auto led = voiceChordsNearest(
        events, all, [](Tick first, Tick tick) { return first == tick; }, {}, range);
    CHECK(led.outside == 0);
}

TEST_CASE("a chord with no voicing in the range goes outside it least, and one not led stays")
{
    const PitchRange narrow{.lowest = 60, .highest = 64};
    auto f = object("F", 1, 1);
    f.nearest = true;
    const std::vector chain{object("C", 0, 1), f};
    const auto voicings = chordObjectVoicings(chain, narrow);
    CHECK(voicings[0] == std::vector{60, 64, 67}); // where it was put
    // A C F, from 57 to 65, reaches 4 semitones outside; C F A, which moves less, reaches 5.
    CHECK(voicings[1] == std::vector{57, 60, 65});
    CHECK(narrow.outside(voicings[1].front(), voicings[1].back()) == 4);
    CHECK(ledOutside(chain, narrow) == 1);
}

TEST_CASE("a track's leading range is heard at once, and saved in song format 4")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song{ppqn};
    const auto id = song.addTrack("Pad");
    auto chain = cycleOfFifths();
    for (auto& chord : chain)
    {
        chord.start *= ppqn.quarter();
        chord.length = ppqn.quarter();
        REQUIRE(song.addChordObject(id, chord).done());
    }
    const Tick last = chain.back().start;
    CHECK(soundingAt(song, id, last) == std::vector{84, 88, 91});
    CHECK(formatFor(song) == 3);
    CHECK(writeSong(song).starts_with("modal-song 3 "));

    song.updateTrack(id, [](Track& track) { track.leadingRange = {.lowest = 55, .highest = 79}; });
    const auto sounding = soundingAt(song, id, last);
    REQUIRE(sounding.size() == 3);
    CHECK(sounding.back() <= 79);
    CHECK(sounding == song.chordVoicings(id).back());

    const auto text = writeSong(song);
    CHECK(text.starts_with("modal-song 4 "));
    CHECK(text.find(" leadingrange=G3,G5") != std::string::npos);
    const auto back = readSong(text, ppqn);
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(*back.song == song);
    CHECK(soundingAt(*back.song, id, last) == sounding);

    for (const std::string wrong : {"G3", "G5,G3", "G3,", "x,G5", ""})
    {
        CAPTURE(wrong);
        auto bad = text;
        bad.replace(bad.find("G3,G5"), 5, wrong);
        CHECK(readSong(bad, ppqn).error.find("leadingrange") != std::string::npos);
    }

    song.updateTrack(id, [](Track& track) { track.leadingRange = {}; });
    CHECK(soundingAt(song, id, last) == std::vector{84, 88, 91});
}
