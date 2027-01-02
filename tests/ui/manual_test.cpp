// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/fake_clock.hpp"
#include "support/playback.hpp"
#include "support/ppqn.hpp"

#include <modal/core/chord_substitutes.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/document.hpp>
#include <modal/core/player.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/sdl/window.hpp>
#include <modal/ui/themes.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <initializer_list>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace
{

using namespace modal;
using namespace modal::ui;

core::Song tutorial(core::Ppqn ppqn)
{
    const auto loaded = core::readSongFile(
        std::filesystem::path{MODAL_MANUAL_SOURCE_DIR} / "examples/first-phrase.modal", ppqn);
    INFO(loaded.error);
    REQUIRE(loaded.song);
    return *loaded.song;
}

struct Manual
{
    explicit Manual(core::Ppqn ppqn)
        : document{tutorial(ppqn)}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { registry.runLine(line); });
        ws.resize(1200, 760, {10, 20});
        ws.show(ViewKind::Arrangement);
    }

    void type(std::u32string_view keys)
    {
        for (const auto key : keys)
        {
            ws.handle(Key::typed(key), 0);
            INFO(ws.message());
            REQUIRE_FALSE(ws.refused());
        }
    }

    void press(NamedKey key, Modifiers modifiers = kNoModifiers)
    {
        ws.handle(Key::of(key, modifiers), 0);
        INFO(ws.message());
        REQUIRE_FALSE(ws.refused());
    }

    void piano()
    {
        type(U"gtgggrgg");
        press(NamedKey::Tab);
        press(NamedKey::Tab, kShift);
    }

    // The performance chapter's five against four, at C5 over the melody's first bar, its panel
    // open.
    void fiveOverFour() { type(U"12k,xpib"); }

    // The controllers chapter's swell: expression across the opening phrase, its draft open on
    // To with 110 typed.
    void swell()
    {
        piano();
        type(U":lane cc11");
        press(NamedKey::Enter);
        type(U"glv}}},cr40");
        press(NamedKey::Tab);
        type(U"110");
    }

    // The tempo chapter's ritardando: Phrase slowing to 70 over its last two bars, its panel
    // open.
    void ritardando()
    {
        type(U"gagg3Gvl,ar70");
        press(NamedKey::Enter);
    }

    void answer(std::u32string_view text)
    {
        type(text);
        press(NamedKey::Enter);
    }

    // The keys and chords chapter's song in C major, a Chords track holding the progression over
    // the bass line of Phrase, a bar each, every chord after the first led from the one before.
    // Ends on the Am7 in the piano roll.
    void progression()
    {
        answer(U"gsvie,hkC major");
        type(U"gagg0jj,ta");
        press(NamedKey::Escape);
        answer(U":track-rename Chords");
        answer(U"grgggpC4");
        answer(U",n1,hcC");
        answer(U"]b,hcAm7");
        answer(U"]b,hcFmaj7");
        answer(U"]b,hcG7");
        type(U"ggv3]b,xCngg");
        press(NamedKey::Tab);
    }

    // The keys and chords chapter's named part: chords over a bass stepping down, under a tune, on
    // a track of its own over Phrase. Ends in its piano roll with the chord-name lane shown.
    core::TrackId named()
    {
        core::TrackId id{};
        document.edit("Keys", {},
                      [&](core::Song& song)
                      {
                          const auto e = song.ppqn().quarter() / 2;
                          id = song.addTrack("Keys");
                          song.updateEvents(
                              id,
                              [&](core::EventList& events)
                              {
                                  const auto play =
                                      [&](std::initializer_list<int> pitches, int at, int length)
                                  {
                                      for (const int pitch : pitches)
                                          events.insert(
                                              {at * e, core::Note{static_cast<std::uint8_t>(pitch),
                                                                  80, length * e}});
                                  };
                                  play({48, 55, 60, 64}, 0, 8);
                                  play({47, 55, 59, 62}, 8, 8);
                                  play({45, 55, 60, 64}, 16, 8);
                                  play({41, 53, 57, 60}, 24, 4);
                                  play({43, 53, 59, 62}, 28, 4);
                                  for (const auto& [pitch, at, length] :
                                       std::initializer_list<std::array<int, 3>>{{67, 0, 3},
                                                                                 {69, 3, 1},
                                                                                 {72, 4, 4},
                                                                                 {74, 8, 3},
                                                                                 {72, 11, 1},
                                                                                 {71, 12, 4},
                                                                                 {72, 16, 2},
                                                                                 {71, 18, 2},
                                                                                 {69, 20, 4},
                                                                                 {69, 24, 2},
                                                                                 {72, 26, 2},
                                                                                 {71, 28, 4}})
                                      play({pitch}, at, length);
                              });
                      });
        ws.refresh();
        type(U"gagg0jjjgr");
        type(U"gg");
        ws.setChordNames(true); // as , T c does, its setting not kept here
        answer(U"gpD5");        // the whole of the part in view
        answer(U"gpE2");
        return id;
    }

    // The takes chapter's join: a copy of the melody's take with bar 2 a minor third higher,
    // the original kept for bar 1, its G4 there held into bar 2, where the copy starts on a G4.
    // Ends in the comp's piano roll with the join inspector open.
    void join()
    {
        piano();
        type(U",kN]b3>ib");
        type(U"gg,kkkc");
        press(NamedKey::Enter);
        // Take 1's own G4, lengthened in the take, as bar 2 of the comp plays the copy's G4.
        type(U"gaggKjj");
        press(NamedKey::Enter);
        type(U"gg");
        press(NamedKey::Tab); // from bar 1's C4, to its E4, then the G4
        press(NamedKey::Tab);
        type(U"====");
        press(NamedKey::Backspace);
        type(U"K");
        piano();
        type(U"]j,kj");
    }

    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("the manual's tutorial song and worked edits agree", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Manual m{ppqn};
    const auto original = m.document.song();
    REQUIRE(original.tracks().size() == 2);
    REQUIRE(original.sections().size() == 2);
    CHECK(original.sections()[0]->length() == 4 * ppqn.whole());
    CHECK(original.sections()[1]->length() == 4 * ppqn.whole());
    const auto melody = original.tracks()[0]->id();
    const auto bass = original.tracks()[1]->id();
    REQUIRE(original.events(melody).size() == 14);
    REQUIRE(original.events(bass).size() == 8);
    m.piano();

    SECTION("selecting a bar and transposing equals the direct object")
    {
        m.type(U"vib>");
        const auto selected = m.document.song();
        CHECK(std::get<core::Note>(selected.events(melody)[0].data).pitch == 61);
        CHECK(selected.events(bass) == original.events(bass));
        m.press(NamedKey::Escape);
        m.type(U"u");
        CHECK(m.document.song() == original);
        m.type(U">ib");
        CHECK(m.document.song() == selected);
        m.type(U"u");
        CHECK(m.document.song() == original);
    }

    SECTION("a motion from beat two differs from the whole bar")
    {
        m.press(NamedKey::Tab);
        CHECK(m.ws.pianoRoll().cursor().tick == ppqn.quarter());
        m.type(U"d]b");
        const auto& events = m.document.song().events(melody);
        REQUIRE(events.size() == 12);
        CHECK(events[0] == original.events(melody)[0]);
        m.type(U"u");
        m.type(U"dib");
        CHECK(m.document.song().events(melody).size() == 11);
        m.type(U"u");
        CHECK(m.document.song() == original);
    }

    SECTION("count before transpose is the amount")
    {
        m.type(U"3>ib");
        CHECK(std::get<core::Note>(m.document.song().events(melody)[0].data).pitch == 63);
        CHECK(m.document.song().events(melody)[3] == original.events(melody)[3]);
    }

    SECTION("count after transpose is the number of bars")
    {
        m.type(U">3ib");
        const auto& events = m.document.song().events(melody);
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            const auto before = std::get<core::Note>(original.events(melody)[i].data).pitch;
            const auto after = std::get<core::Note>(events[i].data).pitch;
            CHECK(after == before + (events[i].tick < 3 * ppqn.whole() ? 1 : 0));
        }
    }

    SECTION("contents leave silence, a bar as time closes up")
    {
        m.type(U"dib");
        CHECK(m.document.song().events(melody)[0].tick == ppqn.whole());
        m.type(U"u");
        m.type(U"dab");
        CHECK(m.document.song().events(melody)[0].tick == 0);
        CHECK(m.document.song().sections()[0]->length() == original.sections()[0]->length());
        CHECK(m.document.song().sections()[1] == original.sections()[1]);
        m.type(U"u");
        CHECK(m.document.song() == original);
    }

    SECTION("the strip's section object reaches both tracks")
    {
        m.type(U"gaggvisd");
        CHECK(m.document.song().events(melody).size() == 6);
        CHECK(m.document.song().events(bass) == original.events(bass));
        m.press(NamedKey::Escape);
        m.type(U"ugsggvisd");
        CHECK(m.document.song().events(melody).size() == 6);
        CHECK(m.document.song().events(bass).size() == 4);
        m.press(NamedKey::Escape);
        m.type(U"u");
        CHECK(m.document.song() == original);
    }

    SECTION("a copied bar merges into bar two and undoes")
    {
        m.type(U"yib2Gp");
        CHECK(m.document.song().events(melody).size() == 17);
        CHECK(m.document.song().events(bass) == original.events(bass));
        m.type(U"u");
        CHECK(m.document.song() == original);
    }

    SECTION("a swell of expression is one ramp, kept or cancelled whole")
    {
        m.swell();
        m.press(NamedKey::Enter, kCtrl);
        const auto ramps = m.document.song().ramps(melody);
        REQUIRE(ramps.size() == 1);
        CHECK(ramps[0].lane == core::Lane{.kind = core::Lane::Kind::Controller, .controller = 11});
        CHECK(ramps[0].start == 0);
        CHECK(ramps[0].end() == 3 * ppqn.whole());
        CHECK(ramps[0].from == 40);
        CHECK(ramps[0].to == 110);
        CHECK(m.document.song().events(bass) == original.events(bass));
        // Choosing the lane is the track's, and stays; the ramp is undone whole.
        m.type(U"u");
        CHECK(m.document.song().ramps(melody).empty());
        CHECK(m.document.song().events(melody) == original.events(melody));

        // Escape puts back what's typed, and then makes no ramp.
        m.type(U"ggv}}},cr40");
        m.press(NamedKey::Escape);
        CHECK(m.document.song().ramps(melody).size() == 1);
        m.press(NamedKey::Escape);
        CHECK(m.document.song().ramps(melody).empty());
        CHECK(m.document.song().events(melody) == original.events(melody));
    }

    SECTION("a ritardando over Phrase's last bars, Answer returning to its own tempo")
    {
        const auto bar = ppqn.whole();
        m.ritardando();
        m.press(NamedKey::Enter, kCtrl);
        const auto& song = m.document.song();
        REQUIRE(song.tempoRamps().size() == 1);
        CHECK(song.tempoRamps()[0].start == 2 * bar);
        CHECK(song.tempo().tempoAt(2 * bar) == core::Tempo::fromBpm(100));
        CHECK(song.tempo().tempoAt(4 * bar - 1) == core::Tempo::fromBpm(70));
        CHECK(song.tempo().tempoAt(4 * bar) == core::Tempo::fromBpm(100));
        // Opened again from either bar, and baked, the tempo as it was.
        m.type(U"3G,ar");
        CHECK(m.document.hasPreview());
        m.press(NamedKey::Escape);
        m.type(U",aR");
        CHECK(m.document.song().tempoRamps().empty());
        CHECK(m.document.song().tempo().tempoAt(4 * bar - 1) == core::Tempo::fromBpm(70));
        m.type(U"uu");
        CHECK(m.document.song() == original);
        // Phrase scaled from the strip, its ramp with it, and Answer as it was.
        m.ritardando();
        m.press(NamedKey::Enter, kCtrl);
        m.type(U"gagggs,as90%");
        m.press(NamedKey::Enter);
        m.press(NamedKey::Enter, kCtrl);
        REQUIRE(song.tempoRamps().size() == 1);
        CHECK(song.tempo().tempoAt(0) == core::Tempo::fromBpm(90));
        CHECK(song.tempoRamps()[0].from == core::Tempo::fromBpm(90));
        CHECK(song.tempoRamps()[0].to == core::Tempo::fromBpm(63));
        CHECK(song.tempo().tempoAt(4 * bar) == core::Tempo::fromBpm(100));
    }
}

TEST_CASE("the notes chapter's phrases say what they're said to", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    struct Heard
    {
        core::Tick at;
        int pitch;
        core::Tick length;

        bool operator==(const Heard&) const = default;
    };
    // On a track of its own, from middle C.
    const auto entered = [&](std::u32string_view text)
    {
        Manual m{ppqn};
        m.type(U"gagg0j,ta");
        m.press(NamedKey::Escape);
        m.type(U"grgg");
        m.answer(U"gpC4");
        m.answer(U",p" + std::u32string{text});
        std::vector<Heard> notes;
        for (const auto& event : m.document.song().events(*m.ws.pianoRoll().cursor().track).all())
        {
            const auto& note = std::get<core::Note>(event.data);
            notes.push_back({event.tick, note.pitch, note.duration});
        }
        return notes;
    };
    const auto pitches = [&](std::u32string_view text)
    {
        std::vector<int> found;
        for (const auto& note : entered(text))
            found.push_back(note.pitch);
        return found;
    };
    using Notes = std::vector<Heard>;
    using Pitches = std::vector<int>;
    CHECK(entered(U"c4 d e f | g2 g") == Notes{{0, 60, q},
                                               {q, 62, q},
                                               {2 * q, 64, q},
                                               {3 * q, 65, q},
                                               {4 * q, 67, 2 * q},
                                               {6 * q, 67, 2 * q}});
    CHECK(pitches(U"c f") == Pitches{60, 65});
    CHECK(pitches(U"c g") == Pitches{60, 55});
    CHECK(pitches(U"c g'") == Pitches{60, 67});
    CHECK(pitches(U"eb") == Pitches{63});
    CHECK(pitches(U"e b") == Pitches{64, 59});
    CHECK(pitches(U"c8 d e f g a b c") == Pitches{60, 62, 64, 65, 67, 69, 71, 72});
    CHECK(pitches(U"<c e g>2 <a c e>") == Pitches{60, 64, 67, 57, 60, 64});
    // From the first bar's last beat to the middle of the second.
    const auto tied = entered(U"g2. a4~ | a2 g");
    REQUIRE(tied.size() == 3);
    CHECK(tied[1].at == 3 * q);
    CHECK(tied[1].length == 3 * q);
}

TEST_CASE("the notes chapter's chords by name say what they're said to", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    // On a track of its own, from middle C.
    struct Entered
    {
        std::vector<core::ChordObject> chords;
        std::vector<int> pitches;
    };
    const auto entered = [&](std::u32string_view text)
    {
        Manual m{ppqn};
        m.type(U"gagg0j,ta");
        m.press(NamedKey::Escape);
        m.type(U"grgg");
        m.answer(U"gpC4");
        m.answer(U",p" + std::u32string{text});
        const auto track = *m.ws.pianoRoll().cursor().track;
        const auto& song = m.document.song();
        Entered found{{song.chordObjects(track).begin(), song.chordObjects(track).end()}, {}};
        for (const auto& event : song.events(track).all())
            found.pitches.push_back(std::get<core::Note>(event.data).pitch);
        return found;
    };
    const auto registers = [&](std::u32string_view text)
    {
        std::vector<int> found;
        for (const auto& object : entered(text).chords)
            found.push_back(object.registerPitch);
        return found;
    };

    const auto progression = entered(U"\"Dm7\"2 \"G7\"2 | \"Cmaj7\"1").chords;
    REQUIRE(progression.size() == 3);
    CHECK(progression[0].chord == *core::parseChord("Dm7"));
    CHECK(progression[2].length == 4 * q);
    // A progression stays where it is.
    CHECK(registers(U"\"Dm7\" \"G7\" \"Cmaj7\"") == std::vector<int>{60, 60, 60});
    CHECK(registers(U"\"C\" \"F\"' \"G\"") == std::vector<int>{60, 72, 72});
    // The D just above G/B's B.
    CHECK(entered(U"\"G/B\"1 d").pitches == std::vector<int>{62});
    const auto held = entered(U"\"C\"1~ | \"C\"1").chords;
    REQUIRE(held.size() == 1);
    CHECK(held[0].length == 8 * q);
    // Anything , h c accepts.
    CHECK(entered(U"\"C7alt(b9 b13)\" \"C(1 3 4)/E\"").chords.size() == 2);
}

TEST_CASE("the performance chapter's polyrhythm says what it's said to", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Manual m{ppqn};
    const auto q = ppqn.quarter();
    const auto id = m.document.song().tracks()[0]->id();
    m.piano();
    m.fiveOverFour();
    m.press(NamedKey::Enter, kCtrl);
    std::vector<core::Tick> starts;
    for (const auto& event : m.document.song().events(id).all())
        if (const auto* note = std::get_if<core::Note>(&event.data); note && note->pitch == 72)
            starts.push_back(event.tick);
    REQUIRE(starts.size() == 5);
    // Each four fifths of a beat after the last, to the nearest tick.
    for (std::size_t i = 0; i < starts.size(); ++i)
        CHECK(std::abs(5 * starts[i] - 4 * static_cast<core::Tick>(i) * q) <= 2);
}

TEST_CASE("the keys and chords chapter's progression, led, transposed and baked", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto bar = ppqn.whole();
    Manual m{ppqn};
    const auto original = m.document.song();
    const auto melody = original.tracks()[0]->id();
    m.progression();
    const auto& song = m.document.song();
    const auto chords = song.tracks()[2]->id();
    const auto keyAt = [&](core::Tick tick)
    {
        const auto* key = song.keyAt(tick);
        return key != nullptr ? key->text() : "none";
    };
    const auto names = [&]
    {
        std::string all;
        for (const auto& object : song.chordObjects(chords))
            all += core::chordText(object.chord, song.keyAt(object.start)) + " ";
        return all;
    };
    const auto baked = [&]
    {
        // What each bar plays, lowest first.
        m.type(U"grggv3]b,hb");
        std::vector<std::vector<int>> bars(4);
        for (const auto& event : song.events(chords).all())
            bars[static_cast<std::size_t>(event.tick / bar)].push_back(
                int{std::get<core::Note>(event.data).pitch});
        for (auto& pitches : bars)
            std::ranges::sort(pitches);
        return bars;
    };
    CHECK(keyAt(0) == "C major");
    CHECK(keyAt(4 * bar) == "C major");
    CHECK(names() == "C Am7 FMaj7 G7 ");

    SECTION("the symbols in the table are read, and plain sus refused")
    {
        for (const auto* symbol :
             {"C", "Cm", "Cdim", "C+", "C7", "Cmaj7", "CM7", "Cm7", "Bm7b5", "B\xc3\xb8", "Em9",
              "G13", "C7#9", "Csus2", "Csus4", "G/B", "G/A", "C(1 3 4)"})
        {
            INFO(symbol);
            CHECK(core::parseChord(symbol));
        }
        CHECK_FALSE(core::parseChord("Csus"));
    }
    SECTION("a chord object deleted, and one bar of the whole song moved, then its key")
    {
        m.type(U"ggdac");
        CHECK(names() == "Am7 FMaj7 G7 ");
        m.type(U"u");
        m.type(U"ga0v,xt");
        m.answer(U"2"); // one bar of every track
        CHECK(m.ws.message() == "Move the song's key too (C major to D major)? (y/n)");
        m.type(U"n");
        CHECK(names() == "D Am7 FMaj7 G7 ");
        CHECK(keyAt(0) == "C major");
        m.answer(U",ht-1");
        CHECK(keyAt(0) == "B major");
        CHECK(keyAt(4 * bar) == "C major");
        m.answer(U",ht2");
        CHECK(keyAt(0) == "Db major");
        m.type(U",hd");
        CHECK(keyAt(0) == "none");
    }
    SECTION("chords tried in place of the Am7")
    {
        m.type(U"gg]b,hs");
        // The list's rows, as each scrolls into view.
        std::u32string listed;
        for (int i = 0; i < 20; ++i)
        {
            for (const auto& region : m.ws.frame())
                for (const auto& run : region.text)
                    listed += run.text + U"\n";
            m.ws.handle(Key::of(NamedKey::Down), 0);
        }
        const auto offers = [&](std::u32string_view chord, std::u32string_view why)
        {
            for (std::size_t at = listed.find(chord); at != std::u32string::npos;
                 at = listed.find(chord, at + 1))
                if (listed.substr(at, listed.find(U'\n', at) - at).find(why) !=
                    std::u32string::npos)
                    return true;
            return false;
        };
        CHECK(offers(U"Am9 ", U"same root"));
        CHECK(offers(U"CMaj7 ", U"relative major"));
        CHECK(offers(U"AbMaj7 ", U"from C minor"));
        CHECK(offers(U"C7 ", U"dominant of FMaj7"));
        CHECK(offers(U"Gb7 ", U"tritone sub of C7"));
        CHECK(offers(U"Edim7 ", U"a semitone below FMaj7"));
        const auto tried = [&]
        {
            const auto& shown = m.document.song();
            return core::chordText(shown.chordObjects(chords)[1].chord, shown.keyAt(bar));
        };
        for (int i = 0; i < 20 && tried() != "C7"; ++i)
            m.ws.handle(Key::of(NamedKey::Up), 0);
        m.ws.handle(Key::of(NamedKey::Enter, kCtrl), 0);
        CHECK(names() == "C C7 FMaj7 G7 ");
        m.type(U"u");
        CHECK(names() == "C Am7 FMaj7 G7 ");
        // The table's others.
        const auto has = [&](std::string_view chord, std::string_view before,
                             std::string_view other, std::string_view why)
        {
            const auto wanted = core::parseChord(other).value();
            const auto previous = core::parseChord(before);
            const auto all = core::chordSubstitutes(
                core::parseChord(chord).value(),
                {previous ? &*previous : nullptr, nullptr, song.keyAt(0), {}});
            return std::ranges::any_of(all, [&](const core::ChordSubstitute& each)
                                       { return each.chord == wanted && each.reason == why; });
        };
        CHECK(has("G7", "", "Db7", "tritone sub of G7"));
        CHECK(has("F", "", "Fm", "from C minor"));
        CHECK(has("Am", "E7", "A", "where E7 resolves, but major"));
    }
    SECTION("the key questions take a minor, and none")
    {
        m.answer(U":key Dm");
        CHECK(keyAt(bar) == "D minor");
        m.answer(U":key none");
        CHECK(keyAt(bar) == "none");
        CHECK(keyAt(0) == "C major");
    }
    SECTION("the voicings the text gives, as baked")
    {
        CHECK(baked() == std::vector<std::vector<int>>{
                             {60, 64, 67}, {60, 64, 67, 69}, {60, 64, 65, 69}, {59, 62, 65, 67}});
        CHECK(song.chordObjects(chords).empty());
        m.type(U"u");
        CHECK(names() == "C Am7 FMaj7 G7 ");
    }
    SECTION("a chord retyped, those after it led afresh")
    {
        m.type(U"e");
        for (int i = 0; i < 3; ++i)
            m.press(NamedKey::Backspace);
        m.answer(U"Em");
        m.press(NamedKey::Enter, kCtrl);
        CHECK(names() == "C Em FMaj7 G7 ");
    }
    SECTION("one track leaves the key, and the whole song asks about it")
    {
        m.answer(U",xtib2");
        CHECK(names() == "C Bm7 FMaj7 G7 ");
        CHECK(m.ws.message() ==
              "C major left as it is, as other tracks weren't transposed; ,ht moves it");
        m.answer(U"ugags,xtie2");
        CHECK(m.ws.message() == "Move the song's key too (C major to D major)? (y/n)");
        m.type(U"y");
        CHECK(names() == "D Bm7 GMaj7 A7 ");
        CHECK(keyAt(0) == "D major");
        CHECK(keyAt(4 * bar) == "D major");
        CHECK(std::get<core::Note>(song.events(melody)[0].data).pitch == 62);
        m.type(U"u");
        CHECK(names() == "C Am7 FMaj7 G7 ");
        CHECK(keyAt(0) == "C major");
        CHECK(song.events(melody) == original.events(melody));
    }
    SECTION("along the key's scale, the chords staying in it")
    {
        m.type(U"ggv3]b,xT");
        m.press(NamedKey::Enter);
        m.answer(U"2");
        CHECK(names() == "Em CMaj7 Am7 Bm7b5 ");
    }
    SECTION("into C minor, the key following")
    {
        m.type(U"gags,xMie");
        m.press(NamedKey::Enter); // C major, the song's
        m.press(NamedKey::Enter); // minor, offered from major
        CHECK(m.ws.message() == "Set the song's key to C minor here too? (y/n)");
        m.type(U"y");
        CHECK(names() == "Cm AbMaj7 Fm7 Gm7 ");
        CHECK(keyAt(0) == "C minor");
        std::string bass;
        for (const auto& event : song.events(song.tracks()[1]->id()).all())
            bass += std::to_string(int{std::get<core::Note>(event.data).pitch}) + " ";
        CHECK(bass.starts_with("36 32 29 31 ")); // C, Ab, F, G in Phrase
    }
}

TEST_CASE("the keys and chords chapter's named part and found key say what they're said to",
          "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Manual m{ppqn};
    m.type(U"gs,sk");
    CHECK(m.ws.message() == "C major for Phrase, from its notes");
    m.type(U"u");
    const auto id = m.named();
    REQUIRE(m.ws.pianoRoll().cursor().track == id);
    std::string names;
    for (const auto& chord : core::trackChords(m.document.song(), id,
                                               [](core::Tick a, core::Tick b) { return a == b; }))
        names += core::chordText(chord.chord, nullptr) + " ";
    CHECK(names == "C G/B Am7 F G7 ");
}

TEST_CASE("the takes chapter's join holds take 1's G4 into the copy's G4", "[manual]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Manual m{ppqn};
    m.join();
    const auto* inspector = m.ws.pianoRoll().joinInspector();
    REQUIRE(inspector != nullptr);
    const auto bar = ppqn.whole();
    CHECK(inspector->place().join.at == bar);
    REQUIRE(inspector->focused() != nullptr);
    const auto& item = *inspector->focused();
    CHECK(item.stream == core::JoinStream{core::JoinStream::Kind::Note, 67});
    CHECK(item.rule == core::JoinRule::Retrigger);
    // The text's labels, as each rule is chosen.
    const auto shows = [&](std::u32string_view text)
    {
        for (const auto& region : m.ws.frame())
        {
            for (const auto& run : region.text)
            {
                if (run.text.find(text) != std::u32string::npos)
                    return true;
            }
        }
        return false;
    };
    CHECK(shows(U"Take 1 G4, released early"));
    m.type(U"l");
    CHECK(shows(U"Take 5 G4, tied over"));
    m.type(U"l");
    CHECK(shows(U"Take 5 G4, skipped"));
    m.press(NamedKey::Escape);
    CHECK(m.ws.pianoRoll().joinInspector() == nullptr);
}

TEST_CASE("render the manual's worked examples offscreen", "[.manual-images]")
{
    using namespace modal::ui::sdl;
    const char* output = std::getenv("MODAL_MANUAL_IMAGES");
    REQUIRE(output != nullptr);
    const std::filesystem::path directory{output};
    std::filesystem::create_directories(directory);
    auto opened = Window::open({.width = 1200, .height = 760, .offscreen = true, .font = {}});
    if (const auto* error = std::get_if<std::string>(&opened))
    {
        FAIL(*error);
    }
    auto window = std::move(std::get<std::unique_ptr<Window>>(opened));
    modal::test::RecordingSink sink;
    modal::test::FakeClock clock;
    modal::core::Engine engine{sink, clock};
    modal::core::Player player{engine,
                               [](std::string_view) { return modal::core::DestinationId{1}; }};
    Manual m{modal::core::kPpqn};
    player.update(m.document.song());
    m.ws.setPlayer(&player);
    m.ws.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    const auto theme = *builtInTheme(kDefaultTheme);
    const auto save = [&](std::string_view name)
    {
        window->draw(m.ws.frame(), theme);
        CHECK(window->saveFrame(utf8Text(directory / (std::string{name} + ".bmp"))));
    };
    save("arrangement");
    m.piano();
    save("piano-roll");
    m.type(U"gl");
    save("velocity-lane");
    m.press(NamedKey::Escape);
    m.type(U"vib");
    save("selection");
    m.press(NamedKey::Escape);
    m.type(U"gg>");
    m.ws.wake(500);
    save("operator-hints");
    m.press(NamedKey::Escape);
    m.ws.handle(Key::typed(U'p', kCtrl), 600);
    m.type(U"piano");
    save("palette");

    // Guide labels are extra drawing regions in a gutter, not changes to the application.
    // Keep them in this render so an interface change can be reviewed with its annotations.
    struct Callout
    {
        int x;
        int y;
        std::u32string_view title;
    };
    const auto cell = window->cellSize();
    const int width = window->pixelWidth();
    const int height = window->pixelHeight();
    const int gutter = 24 * cell.width;
    const int viewWidth = width - gutter;
    const int labelX = viewWidth + cell.width;
    const auto guide = [&](std::string_view name, std::initializer_list<Callout> callouts)
    {
        m.ws.resize(viewWidth, height, cell);
        auto frame = m.ws.frame();
        for (const auto& callout : callouts)
        {
            frame.push_back({.bounds = {callout.x, callout.y, labelX - callout.x, 2},
                             .background = Role::Accent,
                             .text = {},
                             .under = {},
                             .over = {}});
            frame.push_back(
                {.bounds = {labelX, callout.y - cell.height / 2, width - labelX, cell.height},
                 .background = Role::Chrome,
                 .text = {{0, 0, std::u32string{callout.title}, {Role::Text, Role::Chrome, kBold}}},
                 .under = {},
                 .over = {}});
        }
        window->draw(frame, theme);
        CHECK(window->saveFrame(utf8Text(directory / (std::string{name} + ".bmp"))));
        m.ws.resize(width, height, cell);
    };
    m.press(NamedKey::Escape);
    m.type(U"gtgg");
    save("tracks");
    // The metronome's settings over the tracks, then closed.
    m.type(U",ms");
    save("metronome");
    m.press(NamedKey::Escape);
    // Quantise's settings panel under bar 1 of the melody, its eighth notes made quarters by a
    // quarter grid and Move set to lengths, shown at once; then Remap's, its types listed
    // beside From and To, C4 becoming D4. Each cancelled after, so the song is as it was.
    m.piano();
    m.type(U"vib,xq1/4");
    m.press(NamedKey::Tab);
    m.press(NamedKey::Tab);
    m.press(NamedKey::Tab);
    for (int step = 0; step < 3; ++step)
        m.press(NamedKey::Down);
    save("quantise-inspector");
    m.press(NamedKey::Escape);
    m.press(NamedKey::Escape);
    m.type(U",xmib");
    m.press(NamedKey::Tab);
    m.press(NamedKey::Tab);
    m.type(U"D4");
    m.press(NamedKey::Enter);
    save("remap-panel");
    m.press(NamedKey::Escape);
    m.press(NamedKey::Escape);
    // Filter's, with bar 1's one note softer than 90 shown going.
    m.type(U",xfib");
    m.press(NamedKey::Tab);
    m.type(U"<90");
    m.press(NamedKey::Enter);
    save("filter-panel");
    m.press(NamedKey::Escape);
    // The second section armed as a punch range, then cleared so the guides don't show it.
    m.type(U"gagg]s,PP");
    save("punch-range");
    // The first section armed as a loop beside the punch range, then both cleared.
    m.type(U"gg,LL");
    save("loop-range");
    m.type(U",Ld,Pd");
    // Comping the melody: a duplicate of its take with bar 2 a minor third higher, the original
    // chosen for bar 1 and None for bar 4, so the comp row shows both takes' colours and hatching.
    // Undone after, with the lanes hidden again, so the guides don't show it.
    m.piano();
    m.type(U",kN]b3>ib");
    m.type(U"gg,kkkc");
    m.press(NamedKey::Enter);
    m.type(U",kklllkkc");
    m.press(NamedKey::Enter);
    m.type(U"gaggK");
    save("takes-arrangement");
    // The chooser open on bar 2 in the piano roll, the original take highlighted over the copy.
    m.piano();
    m.type(U"]b,kkk");
    save("takes-piano-roll");
    m.press(NamedKey::Escape);
    m.type(U"uuuugaggK");
    m.type(U"gagg");
    guide("arrangement-guide",
          {{viewWidth, cell.height / 2, U"1 Track / position"},
           {viewWidth - 8 * cell.width, 3 * cell.height, U"2 Inspector"},
           {2 * viewWidth / 3, 5 * cell.height, U"3 Section strip"},
           {viewWidth / 2, 11 * cell.height, U"4 Track rows"},
           {viewWidth - 3 * cell.width, height - 3 * cell.height / 2, U"5 Message row"},
           {viewWidth - 3 * cell.width, height - cell.height / 2, U"6 Status line"}});
    m.piano();
    guide("piano-roll-guide",
          {{viewWidth, cell.height / 2, U"1 Track / position"},
           {viewWidth - 8 * cell.width, 3 * cell.height, U"2 Inspector"},
           {viewWidth / 2, 9 * cell.height, U"7 Time ruler"},
           {4 * viewWidth / 5, 21 * cell.height, U"8 Notes"},
           {viewWidth / 2, height - 3 * cell.height, U"9 Controller lane"},
           {viewWidth - 3 * cell.width, height - 3 * cell.height / 2, U"5 Message row"},
           {viewWidth - 3 * cell.width, height - cell.height / 2, U"6 Status line"}});

    // The swell with its draft still open, shaped as a late-blooming curve, in a half-height
    // lane.
    m.piano();
    m.type(U",ch,ch");
    m.swell();
    m.press(NamedKey::Tab);
    m.press(NamedKey::Down);
    m.press(NamedKey::Tab);
    m.type(U"40");
    m.press(NamedKey::Enter);
    save("controller-ramp");

    // A join with a note to resolve, its inspector open, in a song of its own.
    Manual j{modal::core::kPpqn};
    player.update(j.document.song());
    j.ws.setPlayer(&player);
    j.ws.resize(width, height, cell);
    j.join();
    window->draw(j.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "takes-join.bmp")));

    // The ritardando, in a song of its own, as a curve that saves most of its slowing for the
    // end.
    Manual tempo{modal::core::kPpqn};
    player.update(tempo.document.song());
    tempo.ws.setPlayer(&player);
    tempo.ws.resize(width, height, cell);
    tempo.type(U"zi");
    tempo.ritardando();
    tempo.press(NamedKey::Tab);
    tempo.press(NamedKey::Down);
    tempo.press(NamedKey::Tab);
    tempo.type(U"40");
    tempo.press(NamedKey::Enter);
    window->draw(tempo.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "tempo-ramp.bmp")));

    // The keys and chords chapter's progression, in a song of its own, on the Am7.
    Manual harmony{modal::core::kPpqn};
    player.update(harmony.document.song());
    harmony.ws.setPlayer(&player);
    harmony.ws.resize(width, height, cell);
    harmony.progression();
    window->draw(harmony.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "chord-objects.bmp")));

    // That chapter's part with its chords named in the ruler.
    auto taller = Window::open({.width = 1200, .height = 1080, .offscreen = true, .font = {}});
    REQUIRE(std::holds_alternative<std::unique_ptr<Window>>(taller));
    auto tall = std::move(std::get<std::unique_ptr<Window>>(taller));
    Manual lane{modal::core::kPpqn};
    player.update(lane.document.song());
    lane.ws.setPlayer(&player);
    lane.ws.resize(tall->pixelWidth(), tall->pixelHeight(), tall->cellSize());
    lane.named();
    tall->draw(lane.ws.frame(), theme);
    CHECK(tall->saveFrame(utf8Text(directory / "chord-lane.bmp")));

    // Muting, in a song of its own: the melody's E4 in bar 2 muted in the piano roll, so its bar
    // is partly muted, and bars 3 and 4 of both tracks muted with a Ctrl-v box in the arrangement,
    // zoomed in so the bars are wider, the cursor left on bar 6 of the bass, clear of them.
    Manual muted{modal::core::kPpqn};
    player.update(muted.document.song());
    muted.ws.setPlayer(&player);
    muted.ws.resize(width, height, cell);
    muted.piano();
    for (int note = 0; note < 3; ++note)
        muted.press(NamedKey::Tab);
    muted.type(U"Mga0ll");
    muted.ws.handle(Key::typed(U'v', kCtrl), 0);
    muted.type(U"jlMgg0lllllzi");
    window->draw(muted.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "muted-bars.bmp")));

    // Ghosts, in a song of its own: behind the melody, the bass two octaves up, near enough
    // to be in view, and a drum part in its band.
    Manual ghosts{modal::core::kPpqn};
    ghosts.document.edit(
        "Drums and bass", {},
        [](modal::core::Song& song)
        {
            using modal::core::Note;
            const auto quarter = song.ppqn().quarter();
            const auto melody = song.tracks()[0]->id();
            const auto bass = song.tracks()[1]->id();
            song.updateEvents(bass,
                              [](modal::core::EventList& events)
                              {
                                  modal::core::EventList higher;
                                  for (auto event : events.all())
                                  {
                                      if (auto* note = std::get_if<Note>(&event.data))
                                          note->pitch = static_cast<std::uint8_t>(note->pitch + 24);
                                      higher.insert(event);
                                  }
                                  events = higher;
                              });
            const auto drums = song.addTrack("Drums");
            song.updateTrack(drums,
                             [](modal::core::Track& track)
                             {
                                 track.channel = 10;
                                 track.percussion = true;
                                 track.drumMap = modal::core::generalMidiDrumMap();
                             });
            song.updateEvents(drums,
                              [&](modal::core::EventList& events)
                              {
                                  for (int eighth = 0; eighth < 64; ++eighth)
                                  {
                                      const auto at = eighth * quarter / 2;
                                      events.insert({at, Note{42, 70, quarter / 8}});
                                      if (eighth % 4 == 0)
                                          events.insert({at, Note{36, 100, quarter / 8}});
                                      if (eighth % 4 == 2)
                                          events.insert({at, Note{38, 95, quarter / 8}});
                                  }
                              });
            song.updateTrack(melody,
                             [&](modal::core::Track& track) { track.ghosts = {bass, drums}; });
        });
    player.update(ghosts.document.song());
    ghosts.ws.setPlayer(&player);
    ghosts.ws.resize(width, height, cell);
    ghosts.piano();
    window->draw(ghosts.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "ghost-notes.bmp")));

    // Five notes at C5 over bar 1, in Polyrhythm's draft.
    Manual five{modal::core::kPpqn};
    player.update(five.document.song());
    five.ws.setPlayer(&player);
    five.ws.resize(window->pixelWidth(), window->pixelHeight(), window->cellSize());
    five.piano();
    five.fiveOverFour();
    window->draw(five.ws.frame(), theme);
    CHECK(window->saveFrame(utf8Text(directory / "polyrhythm.bmp")));

    // The melody above the bass, in panes, the bass with the focus, in the taller window.
    Manual panes{modal::core::kPpqn};
    player.update(panes.document.song());
    panes.ws.setPlayer(&player);
    panes.ws.resize(tall->pixelWidth(), tall->pixelHeight(), tall->cellSize());
    panes.piano();
    panes.ws.handle(Key::typed(U'w', kCtrl), 0);
    panes.type(U"s");
    panes.press(NamedKey::PageDown, kCtrl);
    REQUIRE(panes.ws.pianoRolls().all().size() == 2);
    REQUIRE(panes.ws.pianoRoll().track() == 1);
    tall->draw(panes.ws.frame(), theme);
    CHECK(tall->saveFrame(utf8Text(directory / "split-panes.bmp")));
}
