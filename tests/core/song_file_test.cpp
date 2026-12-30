// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"
#include "support/temp_directory.hpp"

#include <modal/core/song_file.hpp>
#include <modal/core/version.hpp>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <string_view>
#include <vector>

using namespace modal::core;
using namespace std::chrono_literals;

namespace
{

// A song that uses everything the format holds.
Song everything(Ppqn ppqn)
{
    const Tick q = ppqn.quarter();
    const Tick bar = ppqn.whole();
    Song song{ppqn};
    song.title = "Everything \"quoted\" \\ and \xE9 raw";
    song.metronome.when = MetronomeSettings::When::Always;
    song.metronome.port = "Drum Module";
    song.recordMode = RecordMode::Overdub;
    song.metronome.channel = 9;
    song.metronome.downbeatNote = 37;
    song.metronome.downbeatVelocity = 127;
    song.metronome.beatNote = 42;
    song.metronome.beatVelocity = 64;
    song.metronome.length = NoteFraction{1, 16};
    song.countIn.mode = CountInSettings::Mode::PreRoll;
    song.countIn.bars = 2;
    song.countIn.beats = 3;
    song.countIn.preRollBars = 4;
    song.countIn.preRollBeats = 5;

    const auto bass = song.addTrack("Bass");
    const auto lead = song.addTrack("Lead");
    song.addTrack(""); // nothing in it, and no name
    song.updateTrack(bass,
                     [](Track& track)
                     {
                         track.port = "Pro-800";
                         track.input = "Keys \"A\" \\ input";
                         track.channel = 3;
                         track.transpose = -12;
                         track.velocityOffset = 10;
                         track.timeOffset = -40ms;
                         track.mute = true;
                         track.solo = true;
                         track.arm = true;
                         track.thru = false;
                         track.chaseNotes = false;
                         track.programSetup = {1, 0, 127};
                         track.quantize = {true, NoteFraction{1, 8}.triplet(), 80, 60,
                                           QuantizeMove::Both};
                         track.grid = NoteFraction{1, 8}.triplet();
                         track.noteLength = NoteFraction{437, 3840}; // not a common length
                         track.noteVelocity = 90;
                         track.lane = Lane{.kind = Lane::Kind::Controller, .controller = 74};
                         track.laneHeight = LaneHeight::Half;
                     });
    song.updateTrack(lead,
                     [](Track& track)
                     {
                         track.noteLength = NoteFraction{1, 4};
                         track.lane = Lane{.kind = Lane::Kind::PitchBend};
                     });

    song.updateMeter([&](MeterMap& meter) { meter.set(8 * q, {3, 4}); });
    song.updateMeter(lead, [](MeterMap& meter) { meter = MeterMap{meter.ppqn(), {7, 8}}; });
    song.updateTempo(
        [&](TempoMap& tempo)
        {
            tempo.set(0, Tempo{523'456}); // a tempo needing decimals
            tempo.set(2 * bar + q, Tempo::fromBpm(140));
        });
    song.setLabel(q, "fix \"this\" fill");
    song.setLabel(5 * bar, "later");
    song.setMark({'a', q + 1, bass, 60});                       // off the grid, with a pitch
    song.setMark({'z', 5 * bar, std::nullopt, Mark::kNoPitch}); // the conductor's
    song.setMark({'m', 3 * bar, lead, Mark::kNoPitch});
    song.updateEvents(bass,
                      [&](EventList& events)
                      {
                          events.insert({0, Note{40, 96, q / 2}});
                          events.insert({q, Note{41, 1, 437, 0}}); // a length in ticks
                          events.insert({q, Note{127, 127, 0}});   // a zero length
                          events.insert({2 * q, Note{0, 50, 3 * bar}});
                          events.insert({q, ControlChange{74, 64}});
                          events.insert({q + 1, ProgramChange{5}});
                          events.insert({2 * q, PitchBend{PitchBend::kMin}});
                          events.insert({2 * q, PitchBend{PitchBend::kMax}});
                          events.insert({3 * q, ChannelPressure{33}});
                          events.insert({3 * q, PolyPressure{61, 44}});
                          events.insert({4 * bar, makeSysEx({0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7})});
                          events.insert({4 * bar, makeMetaText(MetaText::Kind::Text, "t\nx")});
                          events.insert({4 * bar, makeMetaText(MetaText::Kind::Copyright, "(c)")});
                          events.insert(
                              {4 * bar, makeMetaText(MetaText::Kind::InstrumentName, "i")});
                          events.insert({4 * bar, makeMetaText(MetaText::Kind::Lyric, "la")});
                          events.insert({4 * bar, makeMetaText(MetaText::Kind::CuePoint, "")});
                          // Muted, and a text that reads as the word for it.
                          events.insert({.tick = 5 * q, .data = Note{50, 80, q}, .muted = true});
                          events.insert({.tick = 5 * q, .data = PitchBend{100}, .muted = true});
                          events.insert({4 * bar, makeMetaText(MetaText::Kind::Text, "muted")});
                          events.insert({.tick = 4 * bar,
                                         .data = makeMetaText(MetaText::Kind::Lyric, "muted"),
                                         .muted = true});
                      });
    song.updateEvents(lead, [&](EventList& events)
                      { events.insert({3 * bar, Note{72, 100, q / 3}}); }); // a triplet

    song.splitSection(2 * bar, "Verse");         // mid-bar on the lead's 7/8
    song.splitSection(2 * bar + 5 * q, "Verse"); // numbered, and mid-bar on the conductor
    song.renameSection(0, "Intro");
    return song;
}

std::string lineOf(const std::string& error)
{
    return error.substr(0, error.find(':'));
}

} // namespace

TEST_CASE("a song reads back the same, and writes the same text again")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto song = everything(ppqn);
    const auto text = writeSong(song);
    INFO(text);

    const auto back = readSong(text, ppqn);
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(*back.song == song);
    CHECK(writeSong(*back.song) == text);

    // The flattened timeline is the same too.
    CHECK(back.song->end() == song.end());
    CHECK(std::ranges::equal(back.song->tempo().changes(), song.tempo().changes()));
    CHECK(back.song->meter() == song.meter());
    for (const auto& track : song.tracks())
    {
        CHECK(back.song->meter(track->id()) == song.meter(track->id()));
        CHECK(back.song->events(track->id()) == song.events(track->id()));
    }
}

TEST_CASE("the song format")
{
    const Ppqn ppqn = kPpqn;
    const Tick q = ppqn.quarter();
    Song song{ppqn};
    song.title = "Untitled";
    const auto bass = song.addTrack("Bass");
    const auto drums = song.addTrack("Drums");
    song.updateTrack(bass, [](Track& track) { track.port = "Pro-800"; });
    song.updateTrack(drums, [](Track& track) { track.channel = 10; });
    song.updateMeter(drums, [](MeterMap& meter) { meter = MeterMap{meter.ppqn(), {7, 8}}; });
    song.updateEvents(bass, [&](EventList& events) { events.insert({0, Note{28, 96, q / 2}}); });
    song.updateEvents(drums, [&](EventList& events)
                      { events.insert({7 * q / 2 + q / 4, Note{36, 110, q / 4}}); });
    song.setLabel(8 * q, "fix this fill");
    song.setMark({'b', 4 * q, bass, 40});
    song.setMark({'a', 0, std::nullopt, Mark::kNoPitch});
    song.splitSection(16 * q, "Verse 1");
    song.renameSection(0, "Intro");
    song.fitToContent();

    CHECK(writeSong(song) == "modal-song 3 modal=" + std::string{version()} + R"(
song "Untitled" ppqn=960 next-take=3
metronome when=recording ch=10 downbeat=E5 downbeatvel=110 beat=F5 beatvel=80 len=1/32
countin mode=countin bars=1 beats=0 preroll=1

track 1 "Bass" ch=1 port="Pro-800"
track 2 "Drums" ch=10

section "Intro" bars=4
  meter 1:1:0 4/4
  tempo 1:1:0 120
  label 3:1:0 "fix this fill"
  mark a 1:1:0
  mark b 2:1:0 track=1 pitch=E2
  track 1 take=1 colour=1
    1:1:0 note E1 v=96 len=1/8
  track 2 take=2 colour=1
    meter 1:1:0 7/8
    meter 5:1:0 4/8
    2:1:240 note C2 v=110 len=1/16

section "Verse 1" bars=1
  meter 1:1:0 4/4
  tempo 1:1:0 120
  track 1 take=1 colour=1
  track 2 take=2 colour=1
    meter 1:1:0 7/8
)");
}

TEST_CASE("songs in every format so far are read, with nothing lost")
{
    const std::filesystem::path samples = std::filesystem::path{MODAL_FIXTURE_DIR} / "formats";
    for (int format = 1; format <= kSongFormat; ++format)
    {
        CAPTURE(format);
        const auto file = samples / ("format-" + std::to_string(format) + ".modal");
        CHECK(songFileFormat(file) == format);
        std::ifstream in{file, std::ios::binary};
        const std::string text{std::istreambuf_iterator<char>{in}, {}};
        const auto read = readSongFile(file);
        INFO(read.error);
        REQUIRE(read.song);
        CHECK(read.warnings.empty());

        // Written again, only the first line changes, and the join rules' version of format 2.
        auto expected = "modal-song " + std::to_string(std::max(format, 3)) +
                        " modal=" + std::string{version()} + text.substr(text.find('\n'));
        const std::string rules = " join-rules=1";
        if (const auto at = expected.find(rules); at != std::string::npos)
            expected.erase(at, rules.size());
        CHECK(writeSong(*read.song) == expected);
    }
    CHECK_FALSE(songFileFormat(samples / "missing.modal"));
}

TEST_CASE("a muted event says so after its values, and reads back muted")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick q = ppqn.quarter();
    Song song{ppqn};
    const auto bass = song.addTrack("Bass");
    song.updateEvents(bass,
                      [&](EventList& events)
                      {
                          events.insert({0, Note{28, 96, q / 2}});
                          events.insert({.tick = q, .data = Note{31, 90, q / 2}, .muted = true});
                          events.insert({.tick = q, .data = ControlChange{64, 127}, .muted = true});
                      });
    const auto text = writeSong(song);
    INFO(text);
    CHECK(text.find("1:1:0 note E1 v=96 len=1/8\n") != std::string::npos);
    CHECK(text.find("1:2:0 note G1 v=90 len=1/8 muted\n") != std::string::npos);
    CHECK(text.find("1:2:0 cc 64 127 muted\n") != std::string::npos);

    const auto back = readSong(text, ppqn);
    INFO(back.error);
    REQUIRE(back.song);
    const auto events = back.song->events(back.song->tracks()[0]->id()).all();
    REQUIRE(events.size() == 3);
    CHECK_FALSE(events[0].muted);
    CHECK(events[1].muted);
    CHECK(events[2].muted);

    // A muted ramp says so after its settings, and its points come back muted.
    const Lane modulation{.kind = Lane::Kind::Controller, .controller = 1};
    REQUIRE(song.addRamp(bass, {.lane = modulation,
                                .start = 2 * q,
                                .length = q,
                                .from = 0,
                                .to = 100,
                                .muted = true})
                .done());
    const auto withRamp = writeSong(song);
    INFO(withRamp);
    CHECK(withRamp.find("ramp 1:3:0 cc1 len=1/4 from=0 to=100 muted\n") != std::string::npos);
    const auto rampBack = readSong(withRamp, ppqn);
    REQUIRE(rampBack.song);
    const auto id = rampBack.song->tracks()[0]->id();
    REQUIRE(rampBack.song->ramps(id).size() == 1);
    CHECK(rampBack.song->ramps(id)[0].muted);
    std::size_t points = 0;
    for (const auto& event : rampBack.song->events(id).all())
        if (rampBack.song->ramps(id)[0].owns(event))
        {
            ++points;
            CHECK(event.muted);
        }
    CHECK(points > 1);

    // Only last, and only alone: anywhere else it's a setting the event doesn't have.
    std::string misplaced = text;
    misplaced.replace(misplaced.find("v=90 len=1/8 muted"), 18, "muted v=90 len=1/8");
    CHECK_FALSE(readSong(misplaced, ppqn).song);
}

TEST_CASE("a song at another resolution is rescaled")
{
    const Tick q = kPpqn.quarter();
    Song song{kPpqn};
    const auto piano = song.addTrack("Piano");
    song.updateEvents(piano,
                      [&](EventList& events)
                      {
                          events.insert({0, Note{60, 100, 437}});   // touching the next
                          events.insert({437, Note{62, 100, q}});   // off the grid
                          events.insert({4 * q, Note{64, 100, q}}); // on a bar line
                      });
    song.setLabel(5, "early");
    song.setMark({'a', q, piano, 60});
    song.setKey(4 * q, *parseKey("D dorian", builtInScales()));
    REQUIRE(
        song.addChordObject(piano, {.start = 4 * q, .length = 3 * q, .chord = *parseChord("Em9")})
            .done());
    song.updateTempoChanges([&](std::vector<TempoChange>& changes)
                            { changes.push_back({4 * q, Tempo::fromBpm(90), true}); });
    const auto text = writeSong(song);

    for (const Ppqn to : {Ppqn{96}, Ppqn{6720}})
    {
        CAPTURE(to.value);
        const auto back = readSong(text, to);
        REQUIRE(back.song);
        CHECK(back.song->ppqn() == to);
        CHECK(back.song->end() == 8 * to.whole());
        const auto& events = back.song->events(back.song->tracks()[0]->id());
        REQUIRE(events.size() == 3);
        const auto& first = std::get<Note>(events[0].data);
        CHECK(events[0].tick + first.duration == events[1].tick); // still touching
        CHECK(events[2].tick == to.whole());
        CHECK(std::get<Note>(events[2].data).duration == to.quarter());
        REQUIRE(back.song->mark('a') != nullptr);
        CHECK(back.song->mark('a')->tick == to.quarter());
        REQUIRE(back.song->keys().size() == 1);
        CHECK(back.song->keys()[0].tick == to.whole());
        const auto chords = back.song->chordObjects(back.song->tracks()[0]->id());
        REQUIRE(chords.size() == 1);
        CHECK(chords[0].start == to.whole());
        CHECK(chords[0].length == 3 * to.quarter());
        CHECK(chords[0].chord == *parseChord("Em9"));
        REQUIRE(back.song->writtenTempo().size() == 2);
        CHECK(back.song->writtenTempo()[1].change ==
              TempoChange{to.whole(), Tempo::fromBpm(90), true});
    }
}

TEST_CASE("a song's punch range is saved as a section, two labels or a span of time")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    Song song{ppqn};
    song.addTrack("Keys");
    song.splitSection(2 * bar, "Verse");
    song.splitSection(5 * bar, "Chorus");
    song.setLabel(3 * bar, "in");
    song.setLabel(6 * bar + ppqn.quarter(), "out \"late\"");

    struct Case
    {
        ArmedRange range;
        std::string line;
        ArmedSpan span;
    };
    const auto at = [&](Tick tick)
    {
        const auto position = song.meter().toBarBeatTick(tick);
        return std::to_string(position.bar) + ":" + std::to_string(position.beat) + ":" +
               std::to_string(position.tick);
    };
    const std::vector<Case> cases{
        {ArmedRange::section(song, 1), "punch section=2", {2 * bar, 5 * bar}},
        {ArmedRange::labels(song, 0, 1),
         R"(punch from="in" from-section=2 to="out \"late\"" to-section=3)",
         {3 * bar, 6 * bar + ppqn.quarter()}},
        {ArmedRange::time(bar + 1, 4 * bar),
         "punch from=" + at(bar + 1) + " to=" + at(4 * bar),
         {bar + 1, 4 * bar}},
    };
    for (const auto& c : cases)
    {
        CAPTURE(c.line);
        song.punch = c.range;
        const auto text = writeSong(song);
        CHECK(text.find("\n" + c.line + "\n") != std::string::npos);
        const auto back = readSong(text, ppqn);
        REQUIRE(back.song);
        REQUIRE(back.song->punch);
        CHECK(find(*back.song, *back.song->punch).span == c.span);
        CHECK(writeSong(*back.song) == text);

        // At another resolution, the same place, where the times fall on its ticks.
        const Ppqn other{ppqn == Ppqn{96} ? 960 : 96};
        const auto rescaled = readSong(text, other);
        REQUIRE(rescaled.song);
        REQUIRE(rescaled.song->punch);
        const auto scale = [&](Tick tick) { return tick * other.value / ppqn.value; };
        if ((c.span.from * other.value) % ppqn.value == 0)
        {
            CHECK(find(*rescaled.song, *rescaled.song->punch).span ==
                  ArmedSpan{scale(c.span.from), scale(c.span.to)});
        }
    }

    // Without one, no line, and none read.
    song.punch.reset();
    const auto text = writeSong(song);
    CHECK(text.find("punch") == std::string::npos);
    const auto back = readSong(text, ppqn);
    REQUIRE(back.song);
    CHECK_FALSE(back.song->punch);
}

TEST_CASE("a punch line naming what a song hasn't stops it being read, saying where")
{
    const std::string header = "modal-song 1\nsong \"S\" ppqn=960\ntrack 1 \"T\" ch=1\n";
    const std::string sections = "section \"A\" bars=2\n  meter 1:1:0 4/4\n  tempo 1:1:0 120\n"
                                 "  label 2:1:0 \"in\"\n";
    struct Bad
    {
        std::string text;
        std::string line;
        std::string_view says;
    };
    const std::vector<Bad> cases{
        {"punch section=2\n", "line 4", "section the song hasn't"},
        {"punch section=0\n", "line 4", "a number from 1"},
        {"punch section=1 to=2:1:0\n", "line 4", "a section, two labels or two positions"},
        {"punch from=\"in\" from-section=1 to=\"gone\" to-section=1\n", "line 4",
         "the label gone is gone"},
        {"punch from=2:1:0 to=1:1:0\n", "line 4", "end after its start"},
        {"punch from=3:1:0 to=4:1:0\n", "line 4", "nowhere"},
        {"punch from=1:1:0 to=2:1:0 colour=red\n", "line 4", "unknown punch setting"},
        {"punch section=1\npunch section=1\n", "line 5", "one punch line"},
    };
    for (const auto& bad : cases)
    {
        CAPTURE(bad.text);
        const auto result = readSong(header + bad.text + sections, kPpqn);
        CHECK_FALSE(result.song);
        CHECK(lineOf(result.error) == bad.line);
        CHECK(result.error.find(bad.says) != std::string::npos);
    }
    // After the sections, it's out of place.
    const auto late = readSong(header + sections + "punch section=1\n", kPpqn);
    CHECK(late.error.find("comes before the sections") != std::string::npos);
}

TEST_CASE("a song keeps each view's tempo strip as chosen, and leaves out what hasn't been")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song{ppqn};
    song.addTrack("Keys");
    CHECK(writeSong(song).find("tempo-strip") == std::string::npos);
    song.arrangeTempoStrip = TempoStrip::Large;
    {
        const auto text = writeSong(song);
        CHECK(text.find("\ntempo-strip arrange=large\n") != std::string::npos);
        const auto back = readSong(text, ppqn);
        REQUIRE(back.song);
        CHECK(back.song->arrangeTempoStrip == TempoStrip::Large);
        CHECK_FALSE(back.song->rollTempoStrip);
    }
    song.rollTempoStrip = TempoStrip::Hidden;
    const auto text = writeSong(song);
    CHECK(text.find("\ntempo-strip arrange=large roll=hidden\n") != std::string::npos);
    const auto back = readSong(text, ppqn);
    REQUIRE(back.song);
    CHECK(back.song->arrangeTempoStrip == TempoStrip::Large);
    CHECK(back.song->rollTempoStrip == TempoStrip::Hidden);
    CHECK(writeSong(*back.song) == text);
}

TEST_CASE("a song's loop is saved as its punch range is, with off when looping is off")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const Tick bar = ppqn.whole();
    Song song{ppqn};
    song.addTrack("Keys");
    song.splitSection(2 * bar, "Verse");
    song.setLabel(bar, "in");
    song.setLabel(3 * bar, "out");
    song.punch = ArmedRange::section(song, 1);
    song.loop = ArmedRange::labels(song, 0, 1);
    {
        // Punching off, as looping can be.
        song.punchOn = false;
        const auto text = writeSong(song);
        CHECK(text.find("\npunch section=2 off\n") != std::string::npos);
        const auto back = readSong(text, ppqn);
        REQUIRE(back.song);
        CHECK(back.song->punch);
        CHECK_FALSE(back.song->punchOn);
        song.punchOn = true;
    }
    for (const bool on : {true, false})
    {
        CAPTURE(on);
        song.loopOn = on;
        const auto text = writeSong(song);
        const std::string line = R"(loop from="in" from-section=1 to="out" to-section=2)";
        CHECK(text.find("\npunch section=2\n" + line + (on ? "\n" : " off\n")) !=
              std::string::npos);
        const auto back = readSong(text, ppqn);
        REQUIRE(back.song);
        REQUIRE(back.song->loop);
        CHECK(find(*back.song, *back.song->loop).span == ArmedSpan{bar, 3 * bar});
        CHECK(back.song->loopOn == on);
        CHECK(writeSong(*back.song) == text);
    }

    const std::string header = "modal-song 1\nsong \"S\" ppqn=960\n";
    const std::string sections = "section \"A\" bars=2\n  meter 1:1:0 4/4\n  tempo 1:1:0 120\n";
    for (const auto& [bad, says] : std::vector<std::pair<std::string, std::string_view>>{
             {"loop section=1\nloop section=1\n", "one loop line"},
             {"loop section=1 off off\n", "unknown loop setting"},
             {"punch section=1 on\n", "unknown punch setting"},
             {"loop section=3\n", "the loop range names a section the song hasn't"}})
    {
        CAPTURE(bad);
        const auto result = readSong(header + bad + sections, kPpqn);
        CHECK_FALSE(result.song);
        CHECK(result.error.find(says) != std::string::npos);
    }
}

TEST_CASE("comments, blank lines, indentation and Windows line ends are allowed")
{
    const auto back = readSong("\" A comment\r\n"
                               "modal-song 1\r\n"
                               "\r\n"
                               "song \"S\" ppqn=96\r\n"
                               "track 5 \"T\" ch=2\r\n"
                               "section \"A\" bars=1\r\n"
                               "meter 1:1:0 4/4\r\n"
                               "     \" indented comment\r\n"
                               "tempo 1:1:0 90.5\r\n"
                               "track 5\r\n"
                               "1:2:0 note c4 v=1 len=1/4\r\n",
                               Ppqn{96});
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(back.song->title == "S");
    CHECK(back.song->tempo().tempoAt(0) == Tempo::fromBpm(90.5));
    CHECK(back.song->events(TrackId{5}).size() == 1);
    CHECK(back.song->events(TrackId{5})[0].tick == 96);
}

TEST_CASE("a song saved when labels were markers still reads")
{
    const auto back = readSong("modal-song 1\n"
                               "song \"S\" ppqn=96\n"
                               "section \"A\" bars=2\n"
                               "  meter 1:1:0 4/4\n"
                               "  tempo 1:1:0 120\n"
                               "  marker 2:1:0 \"fix this fill\"\n",
                               Ppqn{96});
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(std::ranges::equal(back.song->labels(), std::vector<Label>{{4 * 96, "fix this fill"}}));
}

TEST_CASE("playback and recording lead-ins round-trip independently")
{
    const auto old = readSong("modal-song 1\n"
                              "song \"S\" ppqn=96\n"
                              "countin mode=countin bars=2 beats=0 preroll=1\n"
                              "section \"A\" bars=2\n"
                              "  meter 1:1:0 4/4\n"
                              "  tempo 1:1:0 120\n",
                              Ppqn{96});
    INFO(old.error);
    REQUIRE(old.song);
    CHECK(old.song->playbackLeadIn == kDefaultPlaybackLeadIn);
    CHECK_FALSE(old.song->repeatPlaybackLeadIn);
    CHECK(old.song->countIn.bars == 2);
    CHECK(writeSong(*old.song).find("playback-lead-in") == std::string::npos);

    auto changed = *old.song;
    changed.playbackLeadIn = {.mode = CountInSettings::Mode::None, .beats = 3, .preRollBeats = 2};
    const auto text = writeSong(changed);
    const auto back = readSong(text, Ppqn{96});
    INFO(back.error);
    REQUIRE(back.song);
    CHECK(back.song->playbackLeadIn == changed.playbackLeadIn);
    CHECK(back.song->countIn == old.song->countIn);
    CHECK(*back.song == changed);
    CHECK(writeSong(*back.song) == text);

    auto repeat = *old.song;
    repeat.repeatPlaybackLeadIn = true;
    const auto repeated = readSong(writeSong(repeat), Ppqn{96});
    INFO(repeated.error);
    REQUIRE(repeated.song);
    CHECK(repeated.song->repeatPlaybackLeadIn);
    CHECK(repeated.song->playbackLeadIn == kDefaultPlaybackLeadIn);
    CHECK(*repeated.song == repeat);

    // Recording's every-pass lead-in is its own, on the countin line (decided 2 December 2026).
    CHECK_FALSE(old.song->repeatRecordingLeadIn);
    auto recording = *old.song;
    recording.repeatRecordingLeadIn = true;
    const auto written = writeSong(recording);
    CHECK(written.find("countin mode=countin bars=2 beats=0 preroll=1 loop=every\n") !=
          std::string::npos);
    CHECK(written.find("playback-lead-in") == std::string::npos);
    const auto recorded = readSong(written, Ppqn{96});
    INFO(recorded.error);
    REQUIRE(recorded.song);
    CHECK(recorded.song->repeatRecordingLeadIn);
    CHECK_FALSE(recorded.song->repeatPlaybackLeadIn);
    CHECK(*recorded.song == recording);
}

TEST_CASE("anything wrong in a song file stops it being read, saying where")
{
    const std::string header = "modal-song 1\nsong \"S\" ppqn=960\ntrack 1 \"T\" ch=1\n";
    const std::string section = "section \"A\" bars=2\n  meter 1:1:0 4/4\n  tempo 1:1:0 120\n";
    struct Bad
    {
        std::string text;
        std::string line;
        std::string_view says;
    };
    const std::vector<Bad> cases{
        {"", "line 1", "empty"},
        {"MThd\n", "line 1", "not a Modal song"},
        {"modal-song 5\n", "line 1", "needs a newer Modal: it's in format 5, and this one reads"},
        {"modal-song 5 modal=0.2.0 and=more\n", "line 1", "format 5, written by Modal 0.2.0, and"},
        {"modal-song 3 modal=0.1.0 and=more\n", "line 1", "unknown setting \"and=more\""},
        {"modal-song 3\nsong \"S\" ppqn=960 join-rules=1\n", "line 2", "unknown song setting"},
        {"modal-song 1\nsection \"A\" bars=1\n", "line 2", "song line"},
        {"modal-song 1\nsong \"S\"\n", "line 2", "ppqn"},
        {header, "line 4", "no sections"},
        {header + "track 1 \"Again\" ch=1\n", "line 4", "already a track 1"},
        {header + "track 2 \"T\" ch=17\n", "line 4", "channel"},
        {header + "track 2 \"T\" colour=red\n", "line 4", "unknown track setting"},
        {header + "track 2 \"T\" grid=1/0\n", "line 4", "grid should be a note length"},
        {header + "track 2 \"T\" len=long\n", "line 4", "len should be a note length"},
        {header + "track 2 \"T\" vel=0\n", "line 4", "vel should be a velocity"},
        {header + "track 2 \"T\" lane=cc128\n", "line 4", "lane should be velocity"},
        {header + "track 2 \"T\" laneheight=tall\n", "line 4", "laneheight should be rows"},
        {header + "track 2 \"T\" program=128\n", "line 4", "program should be from 0 to 127"},
        {header + "track 2 \"T\" quantize=yes\n", "line 4", "quantize should be on or off"},
        {header + "track 2 \"T\" qgrid=1/0\n", "line 4", "qgrid should be a note length"},
        {header + "track 2 \"T\" qstrength=101\n", "line 4", "qstrength should be from 0"},
        {header + "track 2 \"T\" qswing=80\n", "line 4", "qswing should be from 25"},
        {header + "track 2 \"T\" qmove=all\n", "line 4", "qmove should be starts"},
        {header + "track 2 \"T\" bankmsb=-1\n", "line 4", "bankmsb should be from 0 to 127"},
        {header + "track 2 \"T\" banklsb=x\n", "line 4", "banklsb should be from 0 to 127"},
        {header + "section \"A\"\n", "line 4", "bars=N"},
        {header + "section \"A\" bars=1\n  tempo 1:1:0 120\n", "line 5", "meter comes before"},
        {header + "section \"A\" bars=1\n  meter 1:1:0 4/4\n", "line 4", "no tempo"},
        {header + section + "  meter 2:1:0 3/4\n", "line 7", "meter lines come first"},
        {header + section + "  tempo 1:2:0 1001\n", "line 7", "1 to 1000 BPM"},
        {header + section + "  tempo 3:1:0 100\n", "line 7", "past the end"},
        {header + section + "  label 1:1:0 \"a\"\n  label 2:1:0 \"a\"\n", "line 8",
         "already a label \"a\""},
        {header + section + "  meter 1:1:0 4/4\n", "line 7", "meter lines come first"},
        {header + section + "  track 2\n", "line 7", "no track 2"},
        {header + section + "  track 1\n  track 1\n", "line 8", "comes twice"},
        {header + section + "  1:1:0 cc 1 2\n", "line 7", "belongs in a track"},
        {header + section + "  track 1\n    1:5:0 cc 1 2\n", "line 8", "only 4 beats"},
        {header + section + "  track 1\n    1:1:960 cc 1 2\n", "line 8", "only 960 ticks"},
        {header + section + "  track 1\n    3:1:0 cc 1 2\n", "line 8", "past the end"},
        {header + section + "  track 1\n    1:1:0 cc 1 128\n", "line 8", "0 to 127"},
        {header + section + "  track 1\n    1:1:0 note H2 v=1 len=1/4\n", "line 8", "pitch"},
        {header + section + "  track 1\n    1:1:0 note C2 len=1/4\n", "line 8",
         "velocity and length"},
        {header + section + "  track 1\n    1:1:0 note C2 v=1 len=1/3x\n", "line 8", "length"},
        {header + section + "  track 1\n    1:1:0 sysex F0 7E\n", "line 8", "out of range"},
        {header + section + "  track 1\n    1:1:0 lyric la\n", "line 8", "text in quotes"},
        {header + section + "  track 1\n    1:1:0 notee C2\n", "line 8", "unknown event type"},
        {header + section + "  track 1\n    1:1:0 text \"open\n", "line 8", "quote isn't closed"},
        {header + section + "  track 1\n    1:1:0 text \"\\q\"\n", "line 8", "unknown escape"},
        {header + section + "  track 1\n    meter 1:1:0 7/7\n", "line 8", "time signature"},
        {header + section + "section \"A\" bars=1\n", "line 7", "already a section"},
        {header + section + "metronome when=off\n", "line 7", "before the sections"},
        {header + "metronome when=sometimes\n", "line 4", "off, recording or always"},
        {header + "countin bars=-1\n", "line 4", "0 to 999"},
        {header + "record mode=sometimes\n", "line 4", "replace or overdub"},
        {header + "record take=1\n", "line 4", "unknown record setting"},
        {header + section + "record mode=overdub\n", "line 7", "before the sections"},
        {header + "tempo-strip arrange=tall\n", "line 4", "hidden, small or large"},
        {header + "tempo-strip arrange=large lane=small\n", "line 4", "unknown tempo-strip"},
        {header + "tempo-strip arrange=large\ntempo-strip roll=small\n", "line 5",
         "one tempo-strip line"},
        {header + section + "tempo-strip roll=small\n", "line 7", "before the sections"},
        {header + "bogus\n", "line 4", "unknown line"},
        {header + section + "  mark A 1:1:0\n", "line 7", "letter from a to z"},
        {header + section + "  mark a 1:1:0\n  mark a 2:1:0\n", "line 8", "already a mark a"},
        {header + section + "  mark a 1:1:0 track=2\n", "line 7", "isn't one of the song's"},
        {header + section + "  mark a 1:1:0 pitch=H2\n", "line 7", "pitch"},
        {header + section + "  mark a 1:1:0 colour=red\n", "line 7", "track= and a pitch="},
        {header + section + "  mark a 3:1:0\n", "line 7", "past the end"},
        {header + section + "  track 1\n  mark a 1:1:0\n", "line 8", "before the section's"},
    };
    for (const auto& [text, line, says] : cases)
    {
        CAPTURE(text);
        const auto result = readSong(text);
        CAPTURE(result.error);
        CHECK_FALSE(result.song);
        CHECK(lineOf(result.error) == line);
        CHECK(result.error.find(says) != std::string::npos);
    }
}

TEST_CASE("a song file is written whole, or not at all")
{
    const modal::test::TempDirectory temporary{"modal-song-file-test"};
    const auto& directory = temporary.path();
    const auto path = directory / "song.modal";

    const auto song = everything(kPpqn);
    // A file there named as a temporary file might be isn't touched, and none is left behind.
    {
        std::ofstream{directory / "song.modal.tmp"} << "mine";
    }
    CHECK(writeSongFile(song, path).empty());
    CHECK(std::distance(std::filesystem::directory_iterator{directory},
                        std::filesystem::directory_iterator{}) == 2);
    std::string mine;
    std::ifstream{directory / "song.modal.tmp"} >> mine;
    CHECK(mine == "mine");
    const auto back = readSongFile(path);
    REQUIRE(back.song);
    CHECK(*back.song == song);

    CHECK_FALSE(writeSongFile(song, directory / "missing" / "song.modal").empty());
    // A name as long as names go: written, or an error to report, never thrown.
    std::string written;
    CHECK_NOTHROW(written = writeSongFile(song, directory / (std::string(240, 'a') + ".modal")));
    const auto missing = readSongFile(directory / "nothing.modal");
    CHECK_FALSE(missing.song);
    CHECK(missing.error.find("can't read") != std::string::npos);

    {
        std::ofstream{directory / "bad.modal"} << "modal-song 1\nsong \"S\" ppqn=960\nbogus\n";
    }
    const auto bad = readSongFile(directory / "bad.modal");
    CHECK(bad.error.find("bad.modal, line 3: unknown line") != std::string::npos);

    // A name outside ASCII, and outside most code pages, is said in UTF-8, and never thrown.
    const std::string name = "\xD0\xBF\xD0\xB5\xD1\x81\xD0\xBD\xD1\x8F \xE2\x99\xAB.modal";
    const std::filesystem::path named =
        directory / std::u8string{reinterpret_cast<const char8_t*>(name.data()), name.size()};
    SongReadResult gone;
    CHECK_NOTHROW(gone = readSongFile(named));
    CHECK(gone.error.find(name) != std::string::npos);
    {
        std::ofstream{named} << "modal-song 1\nsong \"S\" ppqn=960\nbogus\n";
    }
    SongReadResult wrong;
    CHECK_NOTHROW(wrong = readSongFile(named));
    CHECK(wrong.error.find(name + ", line 3: unknown line") != std::string::npos);
}

TEST_CASE("a program setup is saved only as far as it's set, with zero distinct from unset")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song{ppqn};
    const auto unset = song.addTrack("Unset");
    const auto bank = song.addTrack("Bank");
    const auto zero = song.addTrack("Zero");
    song.updateTrack(bank, [](Track& track) { track.programSetup.bankLsb = 3; });
    song.updateTrack(zero, [](Track& track) { track.programSetup.program = 0; });

    const auto text = writeSong(song);
    CHECK(text.find("\"Unset\" ch=1\n") != std::string::npos);
    CHECK(text.find("\"Bank\" ch=1 banklsb=3\n") != std::string::npos);
    CHECK(text.find("\"Zero\" ch=1 program=0\n") != std::string::npos);

    const auto read = readSong(text, ppqn);
    REQUIRE(read.song);
    CHECK(read.song->track(unset)->programSetup.empty());
    CHECK(read.song->track(bank)->programSetup == ProgramSetup{std::nullopt, 3, std::nullopt});
    CHECK(read.song->track(zero)->programSetup == ProgramSetup{std::nullopt, std::nullopt, 0});
}

TEST_CASE("playback quantise keeps its settings while off, saved only where they differ")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Song song{ppqn};
    const auto plain = song.addTrack("Plain");
    const auto off = song.addTrack("Off");
    song.updateTrack(off,
                     [](Track& track)
                     {
                         track.quantize.strength = 70;
                         track.quantize.grid = NoteFraction{1, 8};
                     });
    const auto text = writeSong(song);
    CHECK(text.find("\"Plain\" ch=1\n") != std::string::npos);
    CHECK(text.find("\"Off\" ch=1 qgrid=1/8 qstrength=70\n") != std::string::npos);
    const auto read = readSong(text, ppqn);
    REQUIRE(read.song);
    CHECK(read.song->track(plain)->quantize == PlaybackQuantize{});
    CHECK_FALSE(read.song->track(off)->quantize.on);
    CHECK(read.song->track(off)->quantize.strength == 70);
}
