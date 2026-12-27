// SPDX-License-Identifier: GPL-3.0-or-later

// The Harmony group and the key strip.

#include "support/ppqn.hpp"

#include <modal/core/chords.hpp>
#include <modal/core/document.hpp>
#include <modal/core/scale.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

core::Key key(std::string_view text)
{
    return *core::parseKey(text, core::builtInScales());
}

// Twelve bars of 4/4 in sections A, B and C of four, the piano playing up a scale of D minor in A
// and a drum track, with a drum map, hammering C sharps.
core::Song threeSections(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    song.renameSection(0, "A");
    song.resizeSection(0, -4);
    song.insertEmptySection(1, "B", 4);
    song.insertEmptySection(2, "C", 4);
    const auto piano = song.addTrack("Piano");
    song.updateEvents(piano,
                      [&](core::EventList& events)
                      {
                          int at = 0;
                          for (const int pitch : {62, 64, 65, 67, 69, 70, 72, 74, 69, 65, 62})
                              events.insert(
                                  {at++ * q, core::Note{static_cast<std::uint8_t>(pitch), 90, q}});
                      });
    const auto drums = song.addTrack("Drums");
    song.updateTrack(drums, [](core::Track& track) { track.drumMap.emplace(); });
    song.updateEvents(drums,
                      [&](core::EventList& events)
                      {
                          for (int i = 0; i < 64; ++i)
                              events.insert({i * q / 4, core::Note{61, 90, 4 * q}});
                      });
    return song;
}

struct Harmony
{
    explicit Harmony(core::Ppqn ppqn = core::kPpqn)
        : bar{ppqn.whole()}
        , document{threeSections(ppqn)}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { said = registry.runLine(line).message; });
        ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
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
    std::string at(core::Tick tick) const
    {
        const auto* found = document.song().keyAt(tick);
        return found ? found->text() : "none";
    }
    void set(core::Tick from, core::Tick to, std::string_view text)
    {
        document.edit("Set", {}, [&](core::Song& song) { song.setKey(from, to, key(text)); });
        ws.refresh();
    }
    // The key strip's names, left to right.
    std::vector<std::u32string> names()
    {
        std::vector<std::pair<int, std::u32string>> found;
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.style.foreground == Role::Note && run.style.attributes == kBold)
                    found.emplace_back(run.x, run.text);
        std::ranges::sort(found);
        std::vector<std::u32string> result;
        for (auto& [x, text] : found)
            result.push_back(std::move(text));
        return result;
    }

    bool shows(std::u32string_view text)
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text.find(text) != std::u32string::npos)
                    return true;
        return false;
    }
    // A bar's start as messages write it, as wide as the resolution needs.
    std::string pos(int number) const
    {
        return positionText(document.song().meter(), (number - 1) * bar);
    }

    core::Tick bar;
    std::string said; // by the last command typed at the : prompt
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("the leader then h and k sets the key from here to the section's end")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.type(U"l,hkd dorian\n"); // bar 2
    CHECK(t.at(0) == "none");
    CHECK(t.at(t.bar) == "D dorian");
    CHECK(t.at(4 * t.bar) == "none");
    CHECK(t.ws.message() == "D dorian from " + t.pos(2) + " to " + t.pos(5));
    t.type(U",hkD dorian\n");
    CHECK(t.ws.message() == "It's already D dorian here");
    t.type(U"u");
    CHECK(t.at(t.bar) == "none");
}

TEST_CASE("the whole song's key is set from a track with vit, and from the section strip with vie")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.type(U"vit,hkG\n");
    for (const int bar : {0, 4, 8, 11})
        CHECK(t.at(bar * t.bar) == "G major");
    t.type(U"gsvie,hkE minor\n");
    for (const int bar : {0, 4, 8, 11})
        CHECK(t.at(bar * t.bar) == "E minor");
    t.type(U"u");
    t.ws.show(ViewKind::PianoRoll);
    t.type(U"vit,hkA\n");
    for (const int bar : {0, 4, 8, 11})
        CHECK(t.at(bar * t.bar) == "A major");
    t.type(U"u");
    t.ws.show(ViewKind::Arrangement);
    t.type(U"gsvie,hkB\n");
    CHECK(t.ws.message() == "B major from " + t.pos(1) + " to the end");
    CHECK(t.names() == std::vector<std::u32string>{U"B major", U"B major", U"B major"});
}

TEST_CASE("the key offered is the one the pitched tracks' notes fit, not the drums'")
{
    Harmony t;
    t.type(U",hk\n");
    CHECK(t.at(0) == "D minor");
    // None to tell by, so the key there.
    t.set(4 * t.bar, 8 * t.bar, "Eb lydian");
    t.type(U"4l,hkA\x1b");
    CHECK(t.at(4 * t.bar) == "Eb lydian");
    t.type(U",hkA\n");
    CHECK(t.at(4 * t.bar) == "A major");
}

TEST_CASE("in Visual mode the key is set over the selected time, the key before resuming")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.set(0, 12 * t.bar, "C major");
    t.type(U"lvl,hkG\n"); // bars 2 and 3
    CHECK(t.at(0) == "C major");
    CHECK(t.at(t.bar) == "G major");
    CHECK(t.at(3 * t.bar - 1) == "G major");
    CHECK(t.at(3 * t.bar) == "C major");
    CHECK(t.ws.mode() == Mode::Normal);
    CHECK(t.ws.message() == "G major from " + t.pos(2) + " to " + t.pos(4));
}

TEST_CASE("no key can be set, and what isn't a key is refused")
{
    Harmony t;
    t.set(0, 12 * t.bar, "C major");
    t.type(U"2l:key none\n"); // bar 3
    CHECK(t.at(2 * t.bar) == "none");
    CHECK(t.at(4 * t.bar) == "C major");
    CHECK(t.said == "No key from " + t.pos(3) + " to " + t.pos(5));
    t.type(U":key H minor\n");
    CHECK(t.said.starts_with("Not a key: H minor"));
    t.type(U":key Bb mixolydian\n");
    CHECK(t.at(2 * t.bar) == "Bb mixolydian");
}

TEST_CASE("a key is completed at the : prompt, its tonic and then its scale")
{
    Harmony t;
    t.type(U":key F# dor\t\n");
    CHECK(t.at(0) == "F# dorian");
}

TEST_CASE("the leader then h and d deletes the key change here, saying what's left")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.type(U",hd");
    CHECK(t.ws.message().starts_with("There's no key here"));
    t.set(0, 8 * t.bar, "C major");
    t.set(2 * t.bar, 4 * t.bar, "G major");
    t.type(U"l,hd"); // bar 2
    CHECK(t.ws.message() == "No key change here; C major is set at " + t.pos(1));
    t.type(U"l,hd"); // bar 3
    CHECK(t.at(2 * t.bar) == "C major");
    CHECK(t.ws.message() ==
          "Deleted the key change to G major at " + t.pos(3) + ", leaving C major");
    t.type(U"2l,hd"); // bar 5, B's own
    CHECK(t.at(4 * t.bar) == "none");
    CHECK(t.ws.message() ==
          "Deleted the key change to C major at " + t.pos(5) + ", leaving no key");
    t.type(U"uu0v7l,hd");
    CHECK(t.document.song().keys().empty());
    CHECK(t.ws.message() == "Deleted 3 key changes");
    CHECK(t.ws.mode() == Mode::Normal);
}

TEST_CASE("the piano roll sets and deletes a key at the cursor's time")
{
    Harmony t;
    t.ws.show(ViewKind::PianoRoll);
    t.type(U"4l");
    const auto tick = t.ws.pianoRoll().cursor().tick;
    REQUIRE(tick > 0);
    REQUIRE(tick < t.bar);
    t.type(U",hkE\n");
    CHECK(t.at(tick - 1) == "none");
    CHECK(t.at(tick) == "E major");
    CHECK(t.names() == std::vector<std::u32string>{U"E major"});
    t.type(U"h,hd");
    CHECK(t.at(tick) == "E major");
    t.type(U"l,hd");
    CHECK(t.at(tick) == "none");
    CHECK(t.names().empty());
}

TEST_CASE("the conductor's list has the keys, changed and deleted there")
{
    Harmony t;
    t.set(0, 4 * t.bar, "C major");
    t.set(2 * t.bar, 4 * t.bar, "G major");
    t.ws.run("view-conductor", 0);
    EventList list{t.document.song(), std::nullopt};
    std::vector<std::string> keys;
    std::optional<std::size_t> second;
    for (std::size_t r = 0; r < list.rows().size(); ++r)
    {
        if (list.rows()[r].kind != RowKind::Key)
            continue;
        if (keys.size() == 1)
            second = r;
        const auto text = list.text(r);
        CHECK(text[Column::Event] == "key");
        keys.push_back(text[Column::Position] + " " + text[Column::Data]);
    }
    CHECK(keys == std::vector<std::string>{"1:1:000 C major", "3:1:000 G major", "5:1:000 none"});
    REQUIRE(second);
    // The only row at bar 3.
    t.type(U"gg");
    for (std::size_t r = 0; r < *second; ++r)
        t.type(U"j");
    REQUIRE(t.ws.eventList().cursor().tick == 2 * t.bar);
    t.type(U"dd");
    CHECK(t.at(2 * t.bar) == "C major");
    t.type(U"u");
    CHECK(t.at(2 * t.bar) == "G major");
    // Typed over in its field.
    t.type(U"l\nA minor\n");
    CHECK(t.at(2 * t.bar) == "A minor");
    t.type(U"\nnonsense\n");
    CHECK(t.at(2 * t.bar) == "A minor");
    CHECK(t.ws.message().starts_with("A key is a tonic and a scale"));
}

TEST_CASE("a transform in a key offers the song's key where its notes start")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.type(U",xTit"); // none in the song: the one the notes fit
    CHECK(t.shows(U"(D minor)"));
    t.type(U"\x1b");

    t.set(0, 4 * t.bar, "A phrygian");
    t.type(U",xTit");
    CHECK(t.shows(U"(A phrygian)"));
    CHECK_FALSE(t.shows(U"where the key changes"));
    REQUIRE(t.ws.completions());
    CHECK(t.ws.completions()->matches.front() == "A phrygian");
    CHECK(std::ranges::count(t.ws.completions()->matches, "D minor") == 1);
    t.type(U"\n+1\n"); // Enter takes it
    const auto& events = t.document.song().events(t.document.song().tracks()[0]->id());
    CHECK(std::get<core::Note>(events[1].data).pitch == 65); // E to F
    CHECK(std::get<core::Note>(events[4].data).pitch == 70); // A to Bb, not B
    t.type(U"u");

    t.set(t.bar, 4 * t.bar, "C major");
    t.type(U",xTit");
    CHECK(t.shows(U", where the key changes (A phrygian)"));
}

TEST_CASE("notes are spelled by the key where they are, but not a drum map's")
{
    Harmony t{MODAL_ANY_PPQN()};
    const auto piano = t.document.song().tracks()[0]->id();
    const auto drums = t.document.song().tracks()[1]->id();
    const auto data = [&](core::TrackId track, std::size_t event)
    {
        const EventList list{t.document.song(), track};
        for (std::size_t r = 0; r < list.rows().size(); ++r)
            if (list.rows()[r].kind == RowKind::Event && list.rows()[r].index == event)
                return list.text(r)[Column::Data];
        return std::string{};
    };
    CHECK(data(piano, 5) == "A#4 (70)");
    t.set(0, 4 * t.bar, "F major");
    CHECK(data(piano, 5) == "Bb4 (70)");
    CHECK(data(drums, 0) == "C#4 (61)");
    t.set(0, 4 * t.bar, "B major");
    CHECK(data(piano, 5) == "A#4 (70)");
}

TEST_CASE("the piano roll's keyboard is spelled by the key at the cursor")
{
    Harmony t;
    t.set(0, t.bar, "F major");
    t.set(t.bar, 4 * t.bar, "E major");
    t.ws.show(ViewKind::PianoRoll);
    const auto keyboard = [&](std::u32string_view text)
    {
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (run.style.foreground != Role::NoteText &&
                    region.bounds.width <= 10 * kCell.width &&
                    run.text.find(text) != std::u32string::npos)
                    return true;
        return false;
    };
    CHECK(keyboard(U"Bb4"));
    CHECK_FALSE(keyboard(U"A#4"));
    t.type(U"]b");
    REQUIRE(t.ws.pianoRoll().cursor().tick == t.bar);
    CHECK(keyboard(U"A#4"));
    CHECK_FALSE(keyboard(U"Bb4"));
}

TEST_CASE("notes in the piano roll are named by the key where they start, wherever the cursor is")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.document.edit(
        "Chords", {},
        [&](core::Song& song)
        {
            song.updateEvents(
                song.tracks()[0]->id(),
                [&](core::EventList& events)
                {
                    events = {};
                    for (const int bar : {0, 1})
                        for (const int pitch : {61, 65, 68, 71})
                            events.insert({bar * t.bar, core::Note{static_cast<std::uint8_t>(pitch),
                                                                   90, t.bar}});
                });
            song.setKey(0, t.bar, key("Bb minor"));
            song.setKey(t.bar, 4 * t.bar, key("C major"));
        });
    t.ws.refresh();
    t.ws.show(ViewKind::PianoRoll);
    const auto onNotes = [&](std::u32string_view text)
    {
        int found = 0;
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                found += run.style.foreground == Role::NoteText && run.text == text ? 1 : 0;
        return found;
    };
    for (const auto at : {t.bar, core::Tick{0}})
    {
        t.type(U"/Db4\n");
        REQUIRE(t.ws.pianoRoll().cursor().tick == at);
        CHECK(onNotes(U"Db4") == 1);
        CHECK(onNotes(U"C#4") == 1);
        // The chord's the same in either key.
        CHECK(t.shows(U"Db7"));
        CHECK_FALSE(t.shows(U"Db7/"));
    }
}

TEST_CASE("messages and questions about notes are spelled by the key")
{
    Harmony t;
    t.set(0, 4 * t.bar, "F major");
    t.ws.show(ViewKind::PianoRoll);
    t.type(U"/Bb4\n"); // to the Bb
    REQUIRE(t.ws.pianoRoll().cursor().pitch == 70);
    t.type(U"yin");
    CHECK(t.ws.message() == "Bb4 yanked");
    t.type(U",xiin"); // inverting asks what about
    CHECK(t.shows(U"Bb4"));
    t.type(U"\x1b*");
    CHECK(t.ws.message().find("A#") == std::string::npos);
}

TEST_CASE("the key strip has a block for each key in each section")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto bar = ppqn.whole();
    auto song = threeSections(ppqn);
    song.setKey(0, 8 * bar, key("D minor"));
    song.setKey(10 * bar, 12 * bar, key("F# harmonic-minor"));
    const auto toX = [&](core::Tick tick) { return static_cast<int>(tick * 40 / bar); };
    Region region;
    addKeyStrip(region, song, 0, 12 * bar, 60, toX, kCell);
    REQUIRE(region.under.size() == 3);
    CHECK(region.under[0].rect == Rect{1, 62, 159, 17});
    CHECK(region.under[1].rect == Rect{161, 62, 159, 17});
    CHECK(region.under[2].rect == Rect{401, 62, 79, 17});
    REQUIRE(region.text.size() == 3);
    CHECK(region.text[0].text == U"D minor");
    CHECK(region.text[0].x == 2);
    CHECK(region.text[1].text == U"D minor"); // B's own
    CHECK(region.text[1].x == 162);
    CHECK(region.text[2].text == U"F# har…");

    // Scrolled, it's named from the left edge.
    Region scrolled;
    addKeyStrip(
        scrolled, song, 2 * bar, 12 * bar, 0, [&](core::Tick tick) { return toX(tick - 2 * bar); },
        kCell);
    REQUIRE(scrolled.text.size() == 3);
    CHECK(scrolled.text[0].x == 2);

    // Too narrow for the tonic and an ellipsis: the block alone.
    Region narrow;
    addKeyStrip(
        narrow, song, 0, 12 * bar, 0, [&](core::Tick tick) { return toX(tick) / 4; }, kCell);
    CHECK(narrow.under.size() == 3);
    REQUIRE(narrow.text.size() == 2);
    CHECK(narrow.text[0].text == U"D \u2026");
}

TEST_CASE("the key strip takes a row of the ruler only where the song has keys")
{
    Harmony t;
    CHECK(t.names().empty());
    t.type(U",hkD minor\n");
    CHECK(t.names() == std::vector<std::u32string>{U"D minor"});
    t.ws.show(ViewKind::PianoRoll);
    CHECK(t.names() == std::vector<std::u32string>{U"D minor"});
    // Not in a window with no room for it.
    t.ws.resize(140 * kCell.width, 12 * kCell.height, kCell);
    CHECK(t.names().empty());
}

TEST_CASE("the chord-name lane has a named block for each chord")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto bar = ppqn.whole();
    core::Song song{ppqn};
    const auto piano = song.addTrack("Piano");
    const std::vector<core::LaneChord> chords{
        {0, 2 * bar, *core::parseChord("C")},
        {2 * bar + bar / 4, 4 * bar, *core::parseChord("F#m7")},
    };
    const auto toX = [&](core::Tick tick) { return static_cast<int>(tick * 40 / bar); };
    Region region;
    addChordStrip(region, chords, song, piano, 0, 4 * bar, 60, toX, kCell, {});
    REQUIRE(region.under.size() == 2);
    CHECK(region.under[0].rect == Rect{1, 62, 79, 17});
    CHECK(region.under[1].rect == Rect{91, 62, 69, 17}); // its odd start shows
    REQUIRE(region.text.size() == 2);
    CHECK(region.text[0].text == U"C");
    CHECK(region.text[0].x == 2);
    CHECK(region.text[1].text == U"F#m7");
    CHECK(region.text[1].x == 92);

    // Scrolled, it's named from the left edge.
    Region scrolled;
    addChordStrip(scrolled, chords, song, piano, bar, 4 * bar, 0,
                  [&](core::Tick tick) { return toX(tick - bar); }, kCell, {});
    REQUIRE(scrolled.text.size() == 2);
    CHECK(scrolled.text[0].text == U"C");
    CHECK(scrolled.text[0].x == 2);

    // With little room, cut short keeping its root, or left out, the block staying.
    Region narrow;
    addChordStrip(narrow, chords, song, piano, 0, 4 * bar, 0,
                  [&](core::Tick tick) { return toX(tick) / 2; }, kCell, {});
    REQUIRE(narrow.text.size() == 2);
    CHECK(narrow.text[1].text == U"F#\u2026");
    Region narrower;
    addChordStrip(narrower, chords, song, piano, 0, 4 * bar, 0,
                  [&](core::Tick tick) { return toX(tick) / 4; }, kCell, {});
    CHECK(narrower.under.size() == 2);
    REQUIRE(narrower.text.size() == 1);
    CHECK(narrower.text[0].text == U"C");
}

TEST_CASE("the chord-name lane in bars too short for their chords shows one heard for half the bar")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    core::Song song{ppqn};
    const auto piano = song.addTrack("Piano");
    const auto chord = [](std::string_view name) { return *core::parseChord(name); };
    const std::vector<core::LaneChord> chords{
        {0, 3 * beat, chord("Am7")}, // three beats of the first bar
        {3 * beat, bar, chord("D7")},
        {bar, bar + beat, chord("G")}, // none for half the second
        {bar + beat, bar + 2 * beat + beat / 2, chord("Em")},
        {bar + 2 * beat + beat / 2, 2 * bar, chord("A7")},
        {2 * bar, 4 * bar, chord("Dm")}, // two bars, with room enough
    };
    // Five cells to a bar.
    const auto toX = [&](core::Tick tick) { return static_cast<int>(tick * 50 / bar); };
    Region region;
    addChordStrip(region, chords, song, piano, 0, 4 * bar, 0, toX, kCell, {}, true);
    std::vector<std::u32string> names;
    for (const auto& run : region.text)
        names.push_back(run.text);
    CHECK(names == std::vector<std::u32string>{U"Am7", U"Dm"});
    REQUIRE(region.under.size() == 2);
    CHECK(region.under[0].rect.width == 49); // the whole bar
    CHECK(region.under[1].rect.x == 101);

    // Wide enough for each, each.
    Region wide;
    addChordStrip(
        wide, chords, song, piano, 0, 4 * bar, 0, [&](core::Tick tick) { return toX(tick) * 8; },
        kCell, {}, true);
    CHECK(wide.text.size() == chords.size());
}

TEST_CASE("the chord-name lane leaves a gap where one chord starts as another ends")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto bar = ppqn.whole();
    core::Song song{ppqn};
    const auto piano = song.addTrack("Piano");
    const std::vector<core::LaneChord> chords{
        {0, bar, *core::parseChord("C")},
        {bar, 2 * bar, *core::parseChord("F")},
        {2 * bar + bar / 2, 3 * bar, *core::parseChord("G")},
    };
    const auto toX = [&](core::Tick tick) { return static_cast<int>(tick * 40 / bar); };
    Region region;
    addChordStrip(region, chords, song, piano, 0, 3 * bar, 0, toX, kCell, {});
    REQUIRE(region.under.size() == 3);
    // Three pixels between C and F; F, followed by a rest, keeps its length.
    CHECK(region.under[0].rect == Rect{1, 2, 37, 17});
    CHECK(region.under[1].rect.x == 41);
    CHECK(region.under[1].rect.width == 39);
}

TEST_CASE("the chord-name lane spells chords by the key their section's notes suggest")
{
    // Agreed 26 December 2026: with no key set, E then C#m, not Dbm.
    Harmony t;
    const auto piano = t.document.song().tracks()[0]->id();
    t.document.edit(
        "Chords", {},
        [&](core::Song& song)
        {
            song.updateEvents(
                piano,
                [&](core::EventList& events)
                {
                    events = {};
                    for (const int pitch : {64, 68, 71})
                        events.insert({0, core::Note{static_cast<std::uint8_t>(pitch), 90, t.bar}});
                    for (const int pitch : {61, 64, 68})
                        events.insert(
                            {t.bar, core::Note{static_cast<std::uint8_t>(pitch), 90, t.bar}});
                });
        });
    t.ws.refresh();
    const auto chords = [&]
    {
        std::vector<std::pair<int, std::u32string>> found;
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (run.style.foreground == Role::Density4)
                    found.emplace_back(run.x, run.text);
        std::ranges::sort(found);
        std::vector<std::u32string> result;
        for (auto& [x, text] : found)
            result.push_back(std::move(text));
        return result;
    };
    t.ws.setChordNames(true);
    CHECK(chords() == std::vector<std::u32string>{U"E", U"C#m"});
    t.ws.show(ViewKind::PianoRoll);
    CHECK(chords() == std::vector<std::u32string>{U"E", U"C#m"});
    // A key set comes first.
    t.document.edit("Key", {}, [&](core::Song& song)
                    { song.setKey(0, core::parseKey("Ab major", core::builtInScales())); });
    t.ws.refresh();
    CHECK(chords() == std::vector<std::u32string>{U"E", U"Dbm"});
}

TEST_CASE("the chord-name lane shows the cursor's track's chords in a ruler row while it's on")
{
    Harmony t;
    const auto piano = t.document.song().tracks()[0]->id();
    t.document.edit(
        "Chords", {},
        [&](core::Song& song)
        {
            song.updateEvents(
                piano,
                [&](core::EventList& events)
                {
                    events = {};
                    for (const int pitch : {64, 68, 71})
                        events.insert({0, core::Note{static_cast<std::uint8_t>(pitch), 90, t.bar}});
                    for (const int pitch : {62, 65, 69})
                        events.insert(
                            {t.bar, core::Note{static_cast<std::uint8_t>(pitch), 90, t.bar}});
                });
        });
    t.ws.refresh();
    // The lane's names.
    const auto chords = [&]
    {
        std::vector<std::pair<int, std::u32string>> found;
        for (const auto& region : t.ws.frame())
            for (const auto& run : region.text)
                if (run.style.foreground == Role::Density4)
                    found.emplace_back(run.x, run.text);
        std::ranges::sort(found);
        std::vector<std::u32string> result;
        for (auto& [x, text] : found)
            result.push_back(std::move(text));
        return result;
    };
    const auto rows = [&] { return t.ws.arrangement().page().rulerRows(); };
    const int without = rows();
    CHECK(chords().empty());
    t.ws.setChordNames(true);
    CHECK(rows() == without + 1);
    CHECK(chords() == std::vector<std::u32string>{U"E", U"Dm"});
    t.type(U"j"); // the drums: none
    CHECK(chords().empty());
    CHECK(rows() == without + 1);
    t.type(U"k");
    t.ws.show(ViewKind::PianoRoll);
    CHECK(chords() == std::vector<std::u32string>{U"E", U"Dm"});
    // An edit shows at once.
    t.document.edit("More", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(piano, [&](core::EventList& events)
                                          { events.insert({0, core::Note{74, 90, t.bar}}); });
                    });
    t.ws.refresh();
    CHECK(chords() == std::vector<std::u32string>{U"E7", U"Dm"});
    // Not in a window with no room for it.
    t.ws.resize(140 * kCell.width, 12 * kCell.height, kCell);
    CHECK(chords().empty());
    t.ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
    t.ws.setChordNames(false);
    CHECK(chords().empty());

    // , T c toggles it.
    t.ws.setLineHandler({});
    t.type(U",Tc");
    CHECK(t.ws.message() == "The cursor's track's chords named in the ruler");
    CHECK(chords() == std::vector<std::u32string>{U"E7", U"Dm"});
    t.type(U",Tc");
    CHECK(t.ws.message() == "Chord names hidden");
    CHECK(chords().empty());
}

TEST_CASE("the leader then h and t transposes all of the key here, leaving the notes")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.type(U",ht");
    CHECK(t.ws.message().starts_with("There's no key here"));
    t.set(0, 8 * t.bar, "C major");
    t.set(2 * t.bar, 4 * t.bar, "G major");
    const auto notes = [&]
    { return t.document.song().events(t.document.song().tracks()[0]->id()); };
    const auto before = notes();

    SECTION("from before the cursor to the next key")
    {
        t.type(U"l,ht"); // bar 2
        CHECK(t.shows(U"Transpose C major, bars 1 to 2, by how many semitones"));
        t.type(U"+2\n");
        CHECK(t.at(0) == "D major");
        CHECK(t.at(2 * t.bar) == "G major");
        CHECK(t.at(4 * t.bar) == "C major"); // B's own
        CHECK(notes() == before);
        CHECK(t.ws.message() ==
              "Transposed C major to D major from " + t.pos(1) + " to " + t.pos(3));
        t.type(U"2l."); // bar 4, in the G
        CHECK(t.at(2 * t.bar) == "A major");
        t.type(U"uu");
        CHECK(t.at(0) == "C major");
    }
    SECTION("at the cursor in the piano roll, as a command")
    {
        t.ws.show(ViewKind::PianoRoll);
        t.type(U"4l:key-transpose -1\n");
        CHECK(t.at(0) == "B major");
        CHECK(t.at(2 * t.bar) == "G major");
        t.type(U":key-transpose x\n");
        CHECK(t.said.starts_with("Not a number of semitones: x"));
    }
    SECTION("every one in the section on the strip")
    {
        t.type(U"gs,ht");
        CHECK(t.shows(U"Transpose the 2 keys, bars 1 to 4, by how many semitones"));
        t.type(U"1\n");
        CHECK(t.at(0) == "Db major");
        CHECK(t.at(2 * t.bar) == "Ab major");
        CHECK(t.at(4 * t.bar) == "C major");
    }
    SECTION("only the time selected")
    {
        t.type(U"4lvl,ht2\n"); // bars 5 and 6
        CHECK(t.at(4 * t.bar) == "D major");
        CHECK(t.at(6 * t.bar) == "C major");
        CHECK(t.ws.mode() == Mode::Normal);
    }
}

TEST_CASE("transposing every pitched track asks whether the key moves too")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.set(0, 4 * t.bar, "D minor");
    const auto pitch = [&]
    {
        const auto& song = t.document.song();
        return int{std::get<core::Note>(song.events(song.tracks()[0]->id())[0].data).pitch};
    };
    const std::string question = "Move the song's key too (D minor to E minor)? (y/n)";

    SECTION("the drums not counting, the notes and the key one step")
    {
        t.type(U",xtib2\n");
        CHECK(t.ws.message() == question);
        CHECK(pitch() == 62); // until it's answered
        t.type(U"y");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "E minor");
        CHECK(t.at(t.bar) == "D minor"); // the bar's alone
        t.type(U"u");
        CHECK(pitch() == 62);
        CHECK(t.at(0) == "D minor");
    }
    SECTION("no leaves it, and Escape does nothing")
    {
        t.type(U",xtib2\nn");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "D minor");
        t.type(U"u,xtib2\n\x1b");
        CHECK(pitch() == 62);
        CHECK(t.at(0) == "D minor");
    }
    SECTION("repeated with . without asking, as answered")
    {
        t.type(U",xtib2\ny");
        t.type(U"l.");
        CHECK(t.at(t.bar) == "E minor");
        CHECK(t.at(2 * t.bar) == "D minor");
        CHECK(t.ws.mode() == Mode::Normal);
        t.type(U"2l."); // bar 4 has no notes of the piano's, so only the drums move
        CHECK(t.at(3 * t.bar) == "D minor");
        CHECK(t.ws.mode() == Mode::Normal);
    }
    SECTION("as harmony= says")
    {
        t.type(U":transpose 2 harmony=yes\n");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "E minor");
        t.type(U":transpose -2 harmony=no\n");
        CHECK(pitch() == 62);
        CHECK(t.at(0) == "E minor");
        t.type(U":transpose 2 harmony=perhaps\n");
        CHECK(pitch() == 62);
        CHECK(t.ws.message().starts_with("Not an option: harmony=perhaps"));
    }
    SECTION("not for octaves, nor where there's no key")
    {
        t.type(U",xtib12\n");
        CHECK(pitch() == 74);
        CHECK(t.ws.message().empty());
        t.type(U"u,hd,xtib2\n");
        CHECK(pitch() == 64);
        CHECK(t.ws.message().empty());
    }
    SECTION("not for the quick operator, which says it was left")
    {
        t.type(U">>");
        CHECK(pitch() == 63);
        CHECK(t.at(0) == "D minor");
        CHECK(t.ws.message() == "D minor left as it is; ,ht moves it");
    }
    SECTION("not where another pitched track stays, a chord object counting")
    {
        t.document.edit("Pad", {},
                        [&](core::Song& song)
                        {
                            core::ChordObject object;
                            object.chord = *core::parseChord("Dm");
                            object.length = t.bar;
                            song.addChordObject(song.addTrack("Pad"), object);
                            // The drums' overlap, and so can't be moved.
                            song.updateEvents(song.tracks()[1]->id(),
                                              [](core::EventList& events) { events = {}; });
                        });
        t.ws.refresh();
        t.ws.show(ViewKind::PianoRoll);
        t.type(U",xtib2\n");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "D minor");
        CHECK(t.ws.message() ==
              "D minor left as it is, as other tracks weren't transposed; ,ht moves it");
        t.type(U"u");

        // In the arrangement ib is the cursor's track's too, but v takes every track's.
        t.ws.show(ViewKind::Arrangement);
        t.type(U"gg0,xtib2\n");
        CHECK(t.ws.message() ==
              "D minor left as it is, as other tracks weren't transposed; ,ht moves it");
        t.type(U"uv,xt2\n");
        CHECK(t.ws.message() == question);
        t.type(U"y");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "E minor");
        CHECK(t.at(t.bar) == "D minor");
        CHECK(t.ws.mode() == Mode::Normal);
        t.type(U"ugs,xtie2\n"); // the whole song, from the strip
        CHECK(t.ws.message() == question);
        t.type(U"y");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "E minor");
        CHECK(t.at(3 * t.bar) == "E minor");
    }
    SECTION("nor where other notes of the track stay")
    {
        t.document.edit("Add", {},
                        [&](core::Song& song)
                        {
                            song.updateEvents(song.tracks()[0]->id(),
                                              [&](core::EventList& events)
                                              {
                                                  auto high = events[0];
                                                  std::get<core::Note>(high.data).pitch = 100;
                                                  events.insert(high);
                                              });
                        });
        t.ws.refresh();
        t.ws.show(ViewKind::PianoRoll);
        t.ws.pianoRoll().setCursor(
            {.track = t.document.song().tracks()[0]->id(), .tick = 0, .pitch = std::uint8_t{62}});
        t.ws.handle(Key::typed(U'v', kCtrl), 0); // a box of one pitch
        t.type(U"l,xt2\n");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "D minor");
        CHECK(t.ws.message() ==
              "D minor left as it is, as other notes there weren't transposed; ,ht moves it");
    }
    SECTION("nor for a note by itself, and nothing said of the key")
    {
        t.ws.show(ViewKind::PianoRoll);
        t.type(U"gg");
        t.ws.pianoRoll().setCursor(
            {.track = t.document.song().tracks()[0]->id(), .tick = 0, .pitch = std::uint8_t{62}});
        t.type(U",xtin2\n");
        CHECK(pitch() == 64);
        CHECK(t.ws.message().empty());
    }
    SECTION("in the piano roll and the event list too")
    {
        t.ws.show(GENERATE(ViewKind::PianoRoll, ViewKind::EventList));
        t.type(U",xtib2\n");
        CHECK(t.ws.message() == question);
        t.type(U"y");
        CHECK(pitch() == 64);
        CHECK(t.at(0) == "E minor");
        CHECK(t.at(t.bar) == "D minor");
    }
    SECTION("not asked about notes that can't move")
    {
        t.type(U",xtib100\n");
        CHECK(t.ws.message().find("above G9") != std::string::npos);
        CHECK(pitch() == 62);
    }
}

TEST_CASE("the leader then x and M changes the notes' mode, asking whether the song's key changes")
{
    Harmony t{MODAL_ANY_PPQN()};
    t.set(0, 4 * t.bar, "D minor");
    const auto pitches = [&]
    {
        const auto& song = t.document.song();
        const auto& events = song.events(song.tracks()[0]->id());
        std::vector<int> found;
        for (std::size_t i = 0; i < events.size(); ++i)
            found.push_back(std::get<core::Note>(events[i].data).pitch);
        return found;
    };
    const std::vector before{62, 64, 65, 67, 69, 70, 72, 74, 69, 65, 62};
    // Bar 2's Bb becomes a B in D dorian.
    const std::vector dorian{62, 64, 65, 67, 69, 71, 72, 74, 69, 65, 62};
    const std::string question = "Set the song's key to D dorian here too? (y/n)";

    SECTION("asking for the key and then the scale, the notes and the key one step")
    {
        t.type(U"l,xMib\n");
        CHECK(t.shows(U"from D minor to (major)"));
        REQUIRE(t.ws.completions());
        CHECK(std::ranges::count(t.ws.completions()->matches, "dorian") == 1);
        t.type(U"dorian\n");
        CHECK(t.ws.message() == question);
        CHECK(pitches() == before); // until it's answered
        t.type(U"y");
        CHECK(pitches() == dorian);
        CHECK(t.at(t.bar) == "D dorian");
        CHECK(t.at(0) == "D minor"); // the bar's alone
        CHECK(t.at(2 * t.bar) == "D minor");
        t.type(U"u");
        CHECK(pitches() == before);
        CHECK(t.at(t.bar) == "D minor");

        // The scale changed to is offered next time.
        t.type(U",xMib\n");
        CHECK(t.shows(U"from D minor to (dorian)"));
    }
    SECTION("no leaves the key, and Escape does nothing")
    {
        t.type(U"l,xMib\ndorian\nn");
        CHECK(pitches() == dorian);
        CHECK(t.at(t.bar) == "D minor");
        t.type(U"u,xMib\ndorian\n\x1b");
        CHECK(pitches() == before);
    }
    SECTION("as the : prompt says, a scale completed there")
    {
        t.type(U"l:mode dor\t key=D minor harmony=yes\n");
        CHECK(pitches() == dorian);
        CHECK(t.at(t.bar) == "D dorian");
        t.type(U":mode minor key=D dorian harmony=no\n");
        CHECK(pitches() == before);
        CHECK(t.at(t.bar) == "D dorian");
    }
    SECTION("a key other than the song's leaving it without asking")
    {
        t.type(U"l:mode minor key=C major\n");
        CHECK(pitches() != before);
        CHECK(t.ws.message().empty());
        CHECK(t.at(t.bar) == "D minor");
    }
    SECTION("refused between scales of different sizes, and for what isn't a scale")
    {
        t.type(U"l,xMib\nmajor-pentatonic\n");
        CHECK(pitches() == before);
        CHECK(t.ws.message() == "minor has 7 notes and major-pentatonic 5; the mode can change "
                                "only between scales with as many notes");
        t.type(U",xMib\nsideways\n");
        CHECK(t.ws.message().starts_with("Not a scale: sideways"));
        t.type(U",xMib\nminor\n");
        CHECK(t.ws.message() == "D minor and D minor have the same notes; nothing changed");
    }
    SECTION("refused on a track with a drum map, before asking")
    {
        t.type(U"j,xMib");
        CHECK(t.ws.message() ==
              "Changing mode is for pitched notes, and Drums is a percussion track");
        CHECK(t.ws.mode() == Mode::Normal);
    }
    SECTION("chord objects change with the notes, where other tracks stay saying the key's left")
    {
        t.document.edit("Pad", {},
                        [&](core::Song& song)
                        {
                            core::ChordObject object;
                            object.chord = *core::parseChord("Gm");
                            object.registerPitch = 55;
                            object.start = t.bar;
                            object.length = t.bar;
                            song.addChordObject(song.addTrack("Pad"), object);
                        });
        t.ws.refresh();
        const auto chord = [&]
        {
            const auto& song = t.document.song();
            const auto objects = song.chordObjects(song.tracks()[2]->id());
            return core::chordText(objects.front().chord, song.keyAt(t.bar));
        };
        t.type(U"l,xMib\ndorian\n"); // the piano's alone
        CHECK(pitches() == dorian);
        CHECK(chord() == "Gm");
        CHECK(t.ws.message() ==
              "D minor left as it is, as other tracks weren't changed; ,hk sets it");
        // Every track's bar 2, the drums' left alone rather than refused, and not cut at its
        // edges.
        const auto drums = t.document.song().events(t.document.song().tracks()[1]->id());
        t.type(U"uv,xM\ndorian\ny");
        CHECK(pitches() == dorian);
        CHECK(chord() == "G");
        CHECK(t.at(t.bar) == "D dorian");
        CHECK(t.document.song().events(t.document.song().tracks()[1]->id()) == drums);
    }
}

TEST_CASE("percussion stays where it is as pitched tracks are transposed with it")
{
    Harmony t{MODAL_ANY_PPQN()};
    // No map, so it's the setting that counts, and one hit, to be free to move.
    t.document.edit("Percussion", {},
                    [&](core::Song& song)
                    {
                        const auto drums = song.tracks()[1]->id();
                        song.updateTrack(drums, [](core::Track& track) { track.drumMap.reset(); });
                        song.updateEvents(drums,
                                          [&](core::EventList& events)
                                          {
                                              events = {};
                                              events.insert({0, core::Note{36, 90, t.bar / 4}});
                                          });
                    });
    t.ws.refresh();
    const auto pitch = [&](std::size_t track)
    {
        const auto& song = t.document.song();
        return int{std::get<core::Note>(song.events(song.tracks()[track]->id())[0].data).pitch};
    };
    t.ws.show(ViewKind::Arrangement);
    const std::string left = "Drums left as it is, being percussion";

    SECTION("by semitones, saying so, by the transform and by >")
    {
        t.type(U"v,xt2\n");
        CHECK(pitch(0) == 64);
        CHECK(pitch(1) == 36);
        CHECK(t.ws.message() == left);
        t.type(U"v>");
        CHECK(pitch(0) == 65);
        CHECK(pitch(1) == 36);
        CHECK(t.ws.message() == left);
    }
    SECTION("with a key there, whichever way its question is answered, or not asked")
    {
        t.type(U":key D minor\n");
        t.type(U"v,xt2\nn");
        CHECK(pitch(0) == 64);
        CHECK(pitch(1) == 36);
        CHECK(t.at(0) == "D minor");
        CHECK(t.ws.message() == left);
        t.type(U"uv>");
        CHECK(t.ws.message() == "D minor left as it is; ,ht moves it; " + left);
        t.type(U"uv,xt2\ny");
        CHECK(pitch(0) == 64);
        CHECK(pitch(1) == 36);
        CHECK(t.at(0) == "E minor");
    }
    SECTION("but moves by itself, to another drum")
    {
        t.type(U"j>ib");
        CHECK(pitch(0) == 62);
        CHECK(pitch(1) == 37);
    }
    SECTION("in a key, left out with others and refused by itself")
    {
        t.type(U"v:transpose-key 2 key=D minor\n");
        CHECK(pitch(0) == 65);
        CHECK(pitch(1) == 36);
        t.type(U"j,xTib");
        CHECK(t.ws.message() ==
              "Transposing in a key is for pitched notes, and Drums is a percussion track");
        t.type(U",xIib");
        CHECK(t.ws.message() ==
              "Inverting in a key is for pitched notes, and Drums is a percussion track");
        CHECK(pitch(1) == 36);
    }
    SECTION("and voicing leaves it out")
    {
        t.type(U"v:voice-close\n");
        CHECK(t.ws.message().starts_with("Nothing changed"));
        t.type(U"j,xCib");
        CHECK(pitch(1) == 36);
    }
}

TEST_CASE("the Sections group's k sets a section's key from its notes")
{
    // Agreed 27 December 2026.
    Harmony h;
    const auto fill = [&](std::size_t section, std::vector<std::vector<int>> chords)
    {
        h.document.edit(
            "Fill", {},
            [&](core::Song& song)
            {
                const auto from = song.sectionStart(section);
                song.updateEvents(
                    song.tracks()[0]->id(),
                    [&](core::EventList& events)
                    {
                        auto at = from;
                        for (const auto& chord : chords)
                        {
                            for (const int pitch : chord)
                                events.insert(
                                    {at, core::Note{static_cast<std::uint8_t>(pitch), 90, h.bar}});
                            at += h.bar;
                        }
                    });
            });
        h.ws.refresh();
    };
    fill(1, {{60, 64, 67}, {65, 69, 72}, {67, 71, 74}, {60, 64, 67}});
    SECTION("the cursor's, all of it, in place of the keys there, as one undo step")
    {
        h.set(5 * h.bar, 6 * h.bar, "Eb major");
        h.type(U"5G,sk");
        CHECK(h.at(4 * h.bar) == "C major");
        CHECK(h.at(5 * h.bar) == "C major");
        CHECK(h.at(8 * h.bar - 1) == "C major");
        CHECK(h.at(8 * h.bar) == "none");
        CHECK(h.ws.message() == "C major for B, from its notes");
        h.type(U"u");
        CHECK(h.at(4 * h.bar) == "none");
        CHECK(h.at(5 * h.bar) == "Eb major");
    }
    SECTION("asked for where the notes are too few to tell, Escape leaving it")
    {
        h.type(U"9G,sk");
        CHECK(h.at(8 * h.bar) == "none");
        h.type(U"D dorian\n");
        CHECK(h.at(8 * h.bar) == "D dorian");
        CHECK(h.at(12 * h.bar - 1) == "D dorian");
        h.type(U"u,sk\x1b");
        CHECK(h.at(8 * h.bar) == "none");
    }
    SECTION("those selected, the unclear ones left and named")
    {
        h.type(U"5Gv4l,sk");
        CHECK(h.at(4 * h.bar) == "C major");
        CHECK(h.at(8 * h.bar) == "none");
        CHECK(h.ws.message() == "C major for B, from its notes; not clear, so left: C");
    }
}
