// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/heard_tempo.hpp"
#include "support/ppqn.hpp"

#include <modal/core/ramp.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/song_file.hpp>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

using namespace modal::core;

namespace
{

Tempo bpm(double value)
{
    return Tempo::fromBpm(value);
}

TempoRamp tempoRamp(Tick start, Tick length, double from, double to, int density = 1)
{
    return {.start = start, .length = length, .from = bpm(from), .to = bpm(to), .density = density};
}

std::vector<TempoChange> changesOf(std::span<const TempoChange> changes)
{
    return {changes.begin(), changes.end()};
}

// Tempo changes from ticks and BPM.
std::vector<TempoChange> changesAt(std::initializer_list<std::pair<Tick, double>> bpms)
{
    std::vector<TempoChange> changes;
    for (const auto& [tick, value] : bpms)
    {
        changes.push_back({tick, bpm(value)});
    }
    return changes;
}

// A song at 120 BPM with 100 at the third beat and 140 at the third bar's start.
struct Fixture
{
    Ppqn ppqn = MODAL_ANY_PPQN();
    Tick q = ppqn.quarter();
    Song song{ppqn};

    Fixture()
    {
        song.updateTempo(
            [&](TempoMap& tempo)
            {
                tempo.set(2 * q, bpm(100));
                tempo.set(8 * q, bpm(140));
            });
    }
};

} // namespace

TEST_CASE("a tempo ramp's changes are spaced from its start, in BPM, ending on its last tempo")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();

    // Interpolated in BPM, so halfway from 120 to 60 is 90.
    CHECK(changesOf(tempoRampChanges(tempoRamp(q, 2 * q, 120, 60), ppqn)) ==
          changesAt({{q, 120}, {2 * q, 90}, {3 * q, 60}}));

    const auto dense =
        tempoRampChanges(tempoRamp(0, 2 * q, 120, 60, TempoRamp::kDefaultDensity), ppqn);
    REQUIRE(dense.size() == 2 * TempoRamp::kDefaultDensity + 1);
    CHECK(dense[1].tick == q / TempoRamp::kDefaultDensity);
    CHECK(dense.back() == TempoChange{2 * q, bpm(60)});

    // A tempo repeating the one before is left out; the last is always there.
    CHECK(changesOf(tempoRampChanges(tempoRamp(0, 2 * q, 90, 90, 8), ppqn)) ==
          changesAt({{0, 90}, {2 * q, 90}}));
}

TEST_CASE("a tempo ramp's shapes")
{
    auto ramp = tempoRamp(0, 100, 120, 60);
    CHECK(ramp.bpmAt(50) == Catch::Approx(90));
    ramp.shape = TempoRamp::Shape::Curve;
    ramp.amount = 100; // the fourth power, staying near the start
    CHECK(ramp.bpmAt(50) == Catch::Approx(120 - 60 * 0.0625));
    ramp.amount = -100;
    CHECK(ramp.bpmAt(50) == Catch::Approx(60 + 60 * 0.0625));
    ramp.shape = TempoRamp::Shape::SCurve;
    CHECK(ramp.bpmAt(50) == Catch::Approx(90));
    CHECK(ramp.bpmAt(25) > 90 + 15);
}

TEST_CASE("which tempo ramps make sense")
{
    CHECK(tempoRamp(0, 1, 1, 1000).valid());
    CHECK_FALSE(tempoRamp(0, 0, 120, 60).valid());
    CHECK_FALSE(tempoRamp(-1, 10, 120, 60).valid());
    CHECK_FALSE(tempoRamp(0, 10, 120, 60, 0).valid());
    CHECK_FALSE(tempoRamp(0, 10, 120, 60, ControllerRamp::kMaxDensity + 1).valid());
    CHECK_FALSE(TempoRamp{.length = 10, .to = Tempo{1}}.valid());
    auto ramp = tempoRamp(0, 10, 120, 60);
    ramp.shape = TempoRamp::Shape::EqualPower; // for crossfades
    CHECK_FALSE(ramp.valid());
    ramp.shape = TempoRamp::Shape::Curve;
    ramp.amount = 101;
    CHECK_FALSE(ramp.valid());
}

TEST_CASE("a tempo ramp hides the tempo changes beneath it, and its last tempo holds")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    const auto source = song.tempo();
    const auto added = song.addTempoRamp(tempoRamp(q, 2 * q, 120, 60));
    REQUIRE(added.done());
    CHECK(added.index == 0);
    REQUIRE(song.tempoRamps().size() == 1);

    // Its first tempo repeats the one before, kept as written, silent.
    CHECK(changesOf(song.tempo().changes()) ==
          changesAt({{0, 120}, {q, 120}, {2 * q, 90}, {3 * q, 60}, {8 * q, 140}}));
    CHECK(song.sourceTempo().changes().size() == source.changes().size());
    CHECK(std::ranges::equal(song.sourceTempo().changes(), source.changes()));
    CHECK(song.tempo().tempoAt(6 * q) == bpm(60));

    SECTION("removed, what it hid is heard again")
    {
        REQUIRE(song.removeTempoRamp(0));
        CHECK(song.tempoRamps().empty());
        CHECK(std::ranges::equal(song.tempo().changes(), source.changes()));
        CHECK_FALSE(song.removeTempoRamp(0));
    }
    SECTION("moved away, the same")
    {
        REQUIRE(song.replaceTempoRamp(0, tempoRamp(4 * q, q, 100, 80)).done());
        CHECK(song.tempo().tempoAt(2 * q) == bpm(100));
        CHECK(song.tempo().tempoAt(5 * q) == bpm(80));
        CHECK(song.tempo().tempoAt(8 * q) == bpm(140));
    }
    SECTION("baked, its changes become ordinary ones in place of those it hid")
    {
        const auto played = song.tempo();
        REQUIRE(song.convertTempoRamp(0));
        CHECK(song.tempoRamps().empty());
        CHECK(std::ranges::equal(song.tempo().changes(), played.changes()));
        CHECK(std::ranges::equal(song.sourceTempo().changes(), played.changes()));
        CHECK_FALSE(song.convertTempoRamp(0));
    }
    SECTION("an edit of the tempo as it plays leaves its span as it was")
    {
        song.updateTempo(
            [&](TempoMap& tempo)
            {
                tempo.set(2 * q, bpm(200)); // beneath it
                tempo.set(5 * q, bpm(80));
            });
        CHECK(changesOf(song.tempo().changes()) ==
              changesAt({{0, 120}, {q, 120}, {2 * q, 90}, {3 * q, 60}, {5 * q, 80}, {8 * q, 140}}));
        CHECK(song.sourceTempo().tempoAt(2 * q) == bpm(100));
        REQUIRE(song.removeTempoRamp(0));
        CHECK(song.tempo().tempoAt(2 * q) == bpm(100));
    }
    SECTION("a change repeating its last tempo, silent as it plays, is kept through edits")
    {
        song.updateTempo([&](TempoMap& tempo) { tempo.set(5 * q, bpm(60)); });
        // Silent, but there as written, with the ramp's first, repeating the tempo before it.
        CHECK(changesOf(song.tempo().changes()) ==
              changesAt({{0, 120}, {q, 120}, {2 * q, 90}, {3 * q, 60}, {5 * q, 60}, {8 * q, 140}}));
        song.updateTempo([&](TempoMap& tempo) { tempo.set(9 * q, bpm(130)); });
        REQUIRE(song.removeTempoRamp(0));
        CHECK(song.tempo().tempoAt(4 * q) == bpm(100));
        CHECK(song.tempo().tempoAt(5 * q) == bpm(60));
    }
}

TEST_CASE("a tempo ramp at a section's start keeps the section's own tempo beneath it")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    Song song{ppqn};
    REQUIRE(song.addTempoRamp(tempoRamp(0, 2 * q, 80, 100)).done());
    CHECK(song.tempo().tempoAt(0) == bpm(80));
    CHECK(song.sections()[0]->tempo().front().tempo == bpm(120));

    song.updateTempo([&](TempoMap& tempo) { tempo.set(4 * q, bpm(90)); });
    CHECK(song.sections()[0]->tempo().front().tempo == bpm(120));
    REQUIRE(song.removeTempoRamp(0));
    CHECK(song.tempo().tempoAt(0) == bpm(120));
    CHECK(song.tempo().tempoAt(4 * q) == bpm(90));
}

TEST_CASE("tempo ramps can't touch or overlap, or leave their section")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    REQUIRE(song.addTempoRamp(tempoRamp(4 * q, 2 * q, 120, 60)).done());
    const auto before = song;
    using Refusal = Song::RampRefusal;

    auto edit = song.addTempoRamp(tempoRamp(q, 3 * q, 100, 90)); // touches at its end
    CHECK(edit.refusal == Refusal::Collides);
    CHECK(edit.index == 0);
    CHECK(song.addTempoRamp(tempoRamp(q, 0, 100, 90)).refusal == Refusal::Invalid);
    CHECK(song.addTempoRamp(tempoRamp(30 * q, 2 * q, 100, 90)).refusal == Refusal::PastEnd);
    CHECK(song.replaceTempoRamp(1, tempoRamp(q, q, 100, 90)).refusal == Refusal::NoRamp);
    CHECK(song == before);

    // A ramp can be replaced over where it was.
    REQUIRE(song.replaceTempoRamp(0, tempoRamp(5 * q, 2 * q, 120, 60)).done());

    REQUIRE(song.splitSection(8 * q, "B"));
    CHECK(song.addTempoRamp(tempoRamp(7 * q, q / 2, 100, 90)).refusal == Refusal::Collides);
    CHECK(song.addTempoRamp(tempoRamp(7 * q + q / 2, q, 100, 90)).refusal ==
          Refusal::CrossesSection);
    REQUIRE(song.addTempoRamp(tempoRamp(8 * q, q, 100, 90)).done());
    CHECK(song.tempoRamps().size() == 2);
    CHECK(song.sections()[1]->tempoRamps().front().start == 0);
}

TEST_CASE("a tempo ramp keeps to its section through the section's edits")
{
    Fixture f;
    const auto q = f.q;
    const auto bar = 4 * q;
    auto& song = f.song;
    REQUIRE(song.addTempoRamp(tempoRamp(q, 2 * q, 120, 60)).done());

    SECTION("splitting or removing bars through it is refused, naming it")
    {
        const auto before = song;
        CHECK_FALSE(song.splitSection(2 * q, "B"));
        CHECK_FALSE(song.splitSection(3 * q, "B")); // at its end
        const auto across = song.rampAcross(2 * q);
        REQUIRE(across);
        CHECK_FALSE(across->track);
        CHECK(across->index == 0);
        CHECK_FALSE(song.rampAcross(q)); // a section may start where it does
        CHECK(song == before);
        REQUIRE(song.replaceTempoRamp(0, tempoRamp(q, 4 * q, 120, 60)).done());
        const auto removed = song.removeBars(bar, 1);
        CHECK_FALSE(removed.done);
        REQUIRE(removed.ramp);
        CHECK_FALSE(removed.ramp->track);
        const auto inserted = song.insertBars(bar, 1);
        CHECK_FALSE(inserted.done);
        REQUIRE(inserted.ramp);
        CHECK_FALSE(inserted.ramp->track);
    }
    SECTION("a section split after it starts at the tempo it holds")
    {
        const auto played = song.tempo();
        REQUIRE(song.splitSection(bar, "B"));
        CHECK(song.sections()[1]->tempo().front().tempo == bpm(60));
        CHECK(song.sections()[0]->tempoRamps().size() == 1);
        CHECK(song.sections()[1]->tempoRamps().empty());
        CHECK(modal::test::heardTempo(song.tempo()) == modal::test::heardTempo(played));

        // Joined again, the same as it plays.
        REQUIRE(song.joinSections(0));
        CHECK(modal::test::heardTempo(song.tempo()) == modal::test::heardTempo(played));
        CHECK(song.tempoRamps().size() == 1);
    }
    SECTION("a section split where it starts takes it along, the tempo beneath it kept")
    {
        REQUIRE(song.replaceTempoRamp(0, tempoRamp(q, 2 * q, 80, 60)).done());
        const auto played = song.tempo();
        REQUIRE(song.splitSection(q, "B"));
        REQUIRE(song.sections()[1]->tempoRamps().size() == 1);
        CHECK(song.sections()[1]->tempoRamps().front().start == 0);
        CHECK(song.sections()[1]->tempo().front().tempo == bpm(120));
        CHECK(song.tempoRamps().front().start == q);
        CHECK(std::ranges::equal(song.tempo().changes(), played.changes()));
    }
    SECTION("bars inserted at a bar line before it move it later")
    {
        REQUIRE(song.insertBars(0, 1).done);
        REQUIRE(song.tempoRamps().size() == 1);
        CHECK(song.tempoRamps().front().start == bar + q);
    }
    SECTION("bars removed with it take it")
    {
        REQUIRE(song.removeBars(0, 1).done);
        CHECK(song.tempoRamps().empty());
    }
    SECTION("a section shortened to before it takes it")
    {
        REQUIRE(song.addTempoRamp(tempoRamp(7 * bar, q, 120, 60)).done());
        REQUIRE(song.resizeSection(0, -1));
        CHECK(song.tempoRamps().size() == 1);
    }
}

TEST_CASE("a song file keeps tempo ramps and the tempo changes they hide")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    auto curved = tempoRamp(q, 2 * q, 120, 60, 16);
    curved.shape = TempoRamp::Shape::Curve;
    curved.amount = 30;
    REQUIRE(song.addTempoRamp(curved).done());
    REQUIRE(song.addTempoRamp(tempoRamp(4 * q, q, 100, 92.5, TempoRamp::kDefaultDensity)).done());
    const auto text = writeSong(song);
    CHECK(text.find("  tempo 1:3:0 100\n") != std::string::npos);
    CHECK(text.find("  tempo-ramp 1:2:0 len=1/2 from=120 to=60 shape=curve amount=30 "
                    "density=16\n") != std::string::npos);
    CHECK(text.find("  tempo-ramp 2:1:0 len=1/4 from=100 to=92.5\n") != std::string::npos);

    const auto read = readSong(text, f.ppqn);
    REQUIRE(read.error.empty());
    REQUIRE(read.song);
    CHECK(*read.song == song);
    CHECK(std::ranges::equal(read.song->tempo().changes(), song.tempo().changes()));
    CHECK(std::ranges::equal(read.song->sourceTempo().changes(), song.sourceTempo().changes()));

    SECTION("at another resolution")
    {
        const Ppqn other{f.ppqn == kPpqn ? 96 : kPpqn.value};
        const auto rescaled = readSong(text, other);
        REQUIRE(rescaled.error.empty());
        REQUIRE(rescaled.song);
        REQUIRE(rescaled.song->tempoRamps().size() == 2);
        CHECK(rescaled.song->tempoRamps()[0].start == other.quarter());
        CHECK(rescaled.song->tempoRamps()[0].length == 2 * other.quarter());
        CHECK(rescaled.song->tempo().tempoAt(4 * other.quarter()) == bpm(100));
    }
}

TEST_CASE("a song file's tempo ramps are checked")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const std::string head = "modal-song 1\nsong \"\" ppqn=" + std::to_string(ppqn.value) +
                             "\ntrack 1 \"A\" ch=1\nsection \"S\" bars=1\n  meter 1:1:0 4/4\n"
                             "  tempo 1:1:0 120\n";
    const auto error = [&](const std::string& lines) { return readSong(head + lines, ppqn).error; };
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120 to=60\n").empty());
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120 to=60 shape=scurve density=96\n").empty());
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120\n").find("needs its length and tempos") !=
          std::string::npos);
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120 to=1001\n").find("from 1 to 1000") !=
          std::string::npos);
    CHECK(error("  tempo-ramp 1:1:0 len=0 from=120 to=60\n").find("needs a length") !=
          std::string::npos);
    CHECK(error("  tempo-ramp 1:1:0 len=1/1 from=120 to=60\n").find("past the end") !=
          std::string::npos);
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120 to=60 shape=equalpower\n")
              .find("linear, curve or scurve") != std::string::npos);
    CHECK(error("  tempo-ramp 1:1:0 len=1/4 from=120 to=60 quiet\n").find("unknown tempo ramp") !=
          std::string::npos);
    CHECK(error("  tempo-ramp 1:2:0 len=1/4 from=120 to=60\n"
                "  tempo-ramp 1:1:0 len=1/4 from=120 to=60\n")
              .find("touches or overlaps") != std::string::npos);
    CHECK(error("  track 1\n  tempo-ramp 1:1:0 len=1/4 from=120 to=60\n")
              .find("before the section's tracks") != std::string::npos);
}

TEST_CASE("a MIDI file is written with the tempo as it plays")
{
    const auto q = kPpqn.quarter();
    Song song{kPpqn};
    song.updateTempo([&](TempoMap& tempo) { tempo.set(q, bpm(100)); });
    REQUIRE(song.addTempoRamp(tempoRamp(0, 2 * q, 120, 60)).done());
    const auto exported = exportSmf(song);
    REQUIRE(exported.error.empty());
    const auto imported = importSmf(exported.bytes);
    REQUIRE(imported.song);
    CHECK(changesOf(imported.song->tempo().changes()) ==
          changesAt({{0, 120}, {q, 90}, {2 * q, 60}}));
    CHECK(imported.song->tempoRamps().empty());
}

TEST_CASE("a muted tempo change is kept and shown as written, but not played")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    const auto mute = [&](Tick tick, bool muted)
    {
        song.updateTempoChanges(
            [&](std::vector<TempoChange>& changes)
            {
                for (auto& change : changes)
                    if (change.tick == tick)
                        change.muted = muted;
            });
    };
    mute(2 * q, true);
    CHECK(changesOf(song.tempo().changes()) == changesAt({{0, 120}, {8 * q, 140}}));
    CHECK(song.sourceTempo().tempoAt(2 * q) == bpm(120));
    REQUIRE(song.writtenTempo().size() == 3);
    CHECK(song.writtenTempo()[1].change == TempoChange{2 * q, bpm(100), true});
    CHECK_FALSE(song.writtenTempo()[1].ramp);

    // Kept through an edit of the tempo as it plays, until one is set at its tick.
    song.updateTempo([&](TempoMap& tempo) { tempo.set(4 * q, bpm(90)); });
    CHECK(song.writtenTempo()[1].change == TempoChange{2 * q, bpm(100), true});
    song.updateTempo([&](TempoMap& tempo) { tempo.set(2 * q, bpm(110)); });
    CHECK(song.writtenTempo()[1].change == TempoChange{2 * q, bpm(110), false});

    // Saved and read back muted.
    mute(4 * q, true);
    const auto text = writeSong(song);
    CHECK(text.find("  tempo 2:1:0 90 muted\n") != std::string::npos);
    const auto read = readSong(text, f.ppqn);
    REQUIRE(read.error.empty());
    REQUIRE(read.song);
    CHECK(*read.song == song);
    CHECK(std::ranges::equal(read.song->writtenTempo(), song.writtenTempo()));

    // Unmuted, it plays again.
    mute(4 * q, false);
    CHECK(song.tempo().tempoAt(4 * q) == bpm(90));
}

TEST_CASE("a section's own tempo at its start can't be muted or deleted")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    REQUIRE(song.splitSection(8 * q, "B"));
    song.updateTempoChanges(
        [&](std::vector<TempoChange>& changes)
        {
            for (auto& change : changes)
                change.muted = true;
            std::erase_if(changes, [&](const TempoChange& c) { return c.tick == 8 * q; });
        });
    CHECK(song.tempo().tempoAt(0) == bpm(120));
    CHECK(song.tempo().tempoAt(8 * q) == bpm(140));
    CHECK(song.sections()[1]->tempo().front() == TempoChange{0, bpm(140)});
    CHECK(song.tempo().tempoAt(2 * q) == bpm(120)); // the one within, muted

    // In a file, refused.
    auto text = writeSong(song);
    const auto at = text.find("  tempo 1:1:0 120\n");
    REQUIRE(at != std::string::npos);
    text.insert(at + std::string_view{"  tempo 1:1:0 120"}.size(), " muted");
    CHECK(readSong(text, f.ppqn).error.find("can't be muted") != std::string::npos);
}

TEST_CASE("a muted tempo ramp is kept and shown, but plays and hides nothing")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    auto ramp = tempoRamp(q, 2 * q, 120, 60);
    ramp.muted = true;
    REQUIRE(song.addTempoRamp(ramp).done());
    CHECK(changesOf(song.tempo().changes()) == changesAt({{0, 120}, {2 * q, 100}, {8 * q, 140}}));
    // Its changes as written, muted, with the change beneath it.
    std::vector<std::pair<Tick, bool>> written;
    for (const auto& w : song.writtenTempo())
        written.emplace_back(w.change.tick, w.ramp.has_value());
    CHECK(written ==
          std::vector<std::pair<Tick, bool>>{
              {0, false}, {q, true}, {2 * q, false}, {2 * q, true}, {3 * q, true}, {8 * q, false}});
    CHECK(std::ranges::all_of(song.writtenTempo(), [](const WrittenTempo& w)
                              { return !w.ramp || (w.change.muted && *w.ramp == 0); }));

    const auto text = writeSong(song);
    CHECK(text.find("  tempo-ramp 1:2:0 len=1/2 from=120 to=60 density=1 muted\n") !=
          std::string::npos);
    const auto read = readSong(text, f.ppqn);
    REQUIRE(read.song);
    CHECK(*read.song == song);

    // Unmuted, it plays and hides the change beneath it again.
    ramp.muted = false;
    REQUIRE(song.replaceTempoRamp(0, ramp).done());
    CHECK(song.tempo().tempoAt(2 * q) == bpm(90));
}

TEST_CASE("splitting and joining sections keep tempo changes muted")
{
    Fixture f;
    const auto q = f.q;
    auto& song = f.song;
    song.updateTempoChanges([&](std::vector<TempoChange>& changes) { changes[1].muted = true; });
    REQUIRE(song.splitSection(q, "B"));
    CHECK(song.sections()[1]->tempo()[1] == TempoChange{q, bpm(100), true});
    CHECK(song.tempo().tempoAt(2 * q) == bpm(120));
    REQUIRE(song.joinSections(0));
    CHECK(song.sections()[0]->tempo()[1] == TempoChange{2 * q, bpm(100), true});
    CHECK(song.tempo().tempoAt(2 * q) == bpm(120));
}
