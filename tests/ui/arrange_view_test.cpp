// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>
#include <modal/ui/demo_song.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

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

// The demo song in a workspace of 120 by 30 cells, in the arrangement.
struct Arranging
{
    explicit Arranging(core::Song song = demoSong())
        : document{std::move(song)}
    {
        registry.add(windowCommands());
        // The timeline these tests measure, beside the track names and their buttons.
        ws.resize(132 * kCell.width, 30 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
    }

    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(Key::typed(key), 0);
        }
    }
    void press(const Key& key) { ws.handle(key, 0); }

    const ArrangePage& page() const { return ws.arrangement().page(); }
    const core::MeterMap& meterOf(std::size_t track) const
    {
        return document.song().meter(document.song().tracks()[track]->id());
    }

    // The view's bar above: the text of the bars but the status line, the last.
    std::u32string barText() const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (std::size_t r = 0; r + 1 < frame.size(); ++r)
            if (frame[r].background == Role::Bar)
                for (const auto& run : frame[r].text)
                    text += run.text;
        return text;
    }

    std::u32string status() const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (const auto& region : frame) // the message row and the status line
            if (region.bounds.y >= frame.back().bounds.y - frame.back().bounds.height)
                for (const auto& run : region.text)
                    text += run.text;
        return text;
    }

    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

bool contains(const std::u32string& text, std::u32string_view part)
{
    return text.find(part) != std::u32string::npos;
}

} // namespace

TEST_CASE("the arrangement's cursor is a bar of a track, moved by bars and tracks")
{
    Arranging a;
    REQUIRE(a.ws.shown() == ViewKind::Arrangement);
    CHECK(a.page().track() == 0);
    CHECK(a.page().bar() == 1);
    CHECK(contains(a.barText(), U"1:1:000   Time:"));

    a.type(U"3l");
    CHECK(a.page().bar() == 4);
    a.type(U"h");
    CHECK(a.page().bar() == 3);
    a.type(U"2j");
    CHECK(a.page().track() == 2);
    CHECK(a.page().time() == a.meterOf(0).barStart(3)); // keeping the time
    a.type(U"k");
    CHECK(a.page().track() == 1);
    a.type(U"G");
    CHECK(a.page().bar() == a.meterOf(1).toBarBeatTick(a.document.song().end() - 1).bar);
    a.type(U"gg");
    CHECK(a.page().bar() == 1);
    a.type(U"5gg");
    CHECK(a.page().bar() == 5);
    a.type(U"$");
    CHECK(a.page().bar() == a.meterOf(1).toBarBeatTick(a.document.song().end() - 1).bar);
    a.type(U"0");
    CHECK(a.page().bar() == 1);

    // The view's bar names the cursor's track, and the inspector its bar.
    const auto frame = a.ws.frame();
    std::u32string bar;
    for (const auto& run : frame[frame.size() - 4].text)
    {
        bar += run.text;
    }
    CHECK(contains(bar, U"Track 2:"));
    std::u32string inspector;
    for (const auto& run : frame[frame.size() - 3].text)
    {
        inspector += run.text + U" ";
    }
    CHECK(contains(inspector, U"Bar"));
    CHECK(contains(inspector, U"1 of"));
}

TEST_CASE("Ctrl-Shift-l and Ctrl-Shift-h scroll the arrangement by a page of bars")
{
    Arranging a;
    const auto bars = a.page().barsInView();
    REQUIRE(bars > 1);
    a.type(U"3l");
    const auto onScreen = [&] { return a.page().time() - a.page().leftTick(); };
    const auto before = onScreen();
    a.press(Key::typed(U'l', kCtrl | kShift));
    CHECK(a.page().bar() == 4 + bars);
    CHECK(onScreen() == before);
    // Back by the bars wholly in view there, which needn't be as many.
    const auto back = a.page().barsInView();
    a.press(Key::of(NamedKey::Left, kCtrl | kShift));
    CHECK(a.page().bar() == 4 + bars - back);
    CHECK(a.page().leftTick() == 0);
    // At the start the view stops, and the cursor goes on.
    a.press(Key::typed(U'h', kCtrl | kShift));
    CHECK(a.page().bar() == 1);

    // Not on the section strip.
    a.type(U"gs");
    a.press(Key::typed(U'l', kCtrl | kShift));
    CHECK(a.ws.message() == "Paging is for the tracks' bars: j goes back to them");
    CHECK(a.page().stripCursor() == 0);
}

TEST_CASE("zi, zo and z0 zoom the arrangement")
{
    Arranging a;
    const auto start = a.page().zoom();
    a.type(U"zo");
    CHECK(a.page().zoom() == start + 1);
    a.type(U"2zo");
    CHECK(a.page().zoom() == start + 3);
    a.type(U"zi");
    CHECK(a.page().zoom() == start + 2);
    a.type(U"z0");
    CHECK(a.page().zoom() == start);
}

TEST_CASE("ga, ge and Backspace go between the views, keeping the cursor")
{
    Arranging a;
    a.type(U"j4l"); // track 2, bar 5
    const auto tick = a.page().time();
    const auto id = a.document.song().tracks()[1]->id();

    a.type(U"ge");
    REQUIRE(a.ws.shown() == ViewKind::EventList);
    const auto& list = a.ws.eventList();
    CHECK(list.track() == 2);
    CHECK(list.list().rows()[list.row()].tick >= tick);

    // Moving in the event list moves the shared cursor; the arrangement shows its bar.
    a.type(U"}");
    const auto moved = list.list().rows()[list.row()].tick;
    a.press(Key::of(NamedKey::Backspace));
    REQUIRE(a.ws.shown() == ViewKind::Arrangement);
    CHECK(a.page().track() == 1);
    CHECK(a.page().bar() == a.meterOf(1).toBarBeatTick(moved).bar);
    CHECK(a.ws.arrangement().cursor().track == id);

    // Back again: the history went arrangement, event list; Backspace from the arrangement now
    // has nowhere to go but the view before it, which it left.
    a.press(Key::of(NamedKey::Backspace));
    CHECK(a.ws.shown() == ViewKind::EventList);
    a.press(Key::of(NamedKey::Backspace));
    CHECK(a.ws.shown() == ViewKind::EventList);
    CHECK(a.ws.message() == "No view to go back to");
}

TEST_CASE("coming back to the event list lands on the note it left")
{
    // A chord: three notes at one time, so only the pitch says which row the cursor was on.
    core::Song song{core::kPpqn};
    const auto keys = song.addTrack("Keys");
    song.updateEvents(keys,
                      [](core::EventList& events)
                      {
                          for (const int pitch : {60, 64, 67})
                          {
                              events.insert(
                                  {core::kPpqn.quarter(),
                                   core::Note{static_cast<std::uint8_t>(pitch), 100, 100}});
                          }
                      });
    Arranging a{std::move(song)};
    a.type(U"ge");
    const auto& list = a.ws.eventList();
    a.type(U"gg");
    while (list.list().rows()[list.row()].kind != RowKind::Event)
    {
        a.type(U"j");
    }
    a.type(U"j"); // the second note of the chord, E4
    const auto second = list.row();
    a.type(U"ga");
    REQUIRE(a.ws.shown() == ViewKind::Arrangement);
    a.type(U"ge");
    CHECK(list.row() == second);
}

TEST_CASE("Enter on a bar opens it in the piano roll")
{
    Arranging a;
    a.type(U"2j3l");
    const auto tick = a.page().time();
    a.press(Key::of(NamedKey::Enter));
    REQUIRE(a.ws.shown() == ViewKind::PianoRoll);
    CHECK(a.ws.pianoRoll().track() == 2);
    CHECK(a.ws.pianoRoll().time() == tick);
}

TEST_CASE("a command a view doesn't have says so")
{
    Arranging a;
    a.type(U"=");
    CHECK(a.ws.message() ==
          "= is for the section strip, the piano roll, the event list and the tracks view");
    a.registry.runLine("note-lengthen"); // by name, not keys
    CHECK(a.ws.message() == "Note lengthen is for the piano roll");
    a.type(U"ge");
    a.type(U"zi");
    CHECK(a.ws.message() ==
          "Zoom in is for the arrangement's tracks, the section strip and the piano roll");
}

TEST_CASE(":section-split starts a section at the cursor's bar in the arrangement too")
{
    core::Song song{core::kPpqn}; // one section of eight bars of 4/4
    song.addTrack("Bass");
    Arranging a{std::move(song)};
    a.type(U"2l"); // bar 3
    CHECK(a.registry.runLine("section-split Chorus") ==
          CommandResult{true, "Chorus starts at 3:1:000", false});
    REQUIRE(a.document.song().sections().size() == 2);
    CHECK(a.document.song().sections()[1]->name() == "Chorus");
    CHECK(a.document.song().sectionStart(1) == 2 * core::kPpqn.whole());
    CHECK(a.ws.shown() == ViewKind::Arrangement);
    CHECK(a.page().bar() == 3); // the cursor stays
}

namespace
{

// Two tracks of eight bars of 4/4: Bass with a note starting in each of bars 1 to 4, the one
// in bar 2 held into bar 3, and Lead with a note in bar 2.
core::Song operatorSong()
{
    core::Song song{core::kPpqn};
    const auto bass = song.addTrack("Bass");
    const auto lead = song.addTrack("Lead");
    const auto bar = core::kPpqn.whole();
    const auto q = core::kPpqn.quarter();
    song.updateEvents(bass,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{40, 100, q}});
                          events.insert({bar + 2 * q, core::Note{41, 100, bar}}); // into bar 3
                          events.insert({2 * bar, core::Note{42, 100, q}});
                          events.insert({3 * bar + q, core::Note{43, 100, q}});
                      });
    song.updateEvents(lead, [&](core::EventList& events)
                      { events.insert({bar, core::Note{72, 90, q}}); });
    return song;
}

std::vector<core::Tick> ticksOf(const core::Document& document, std::size_t track)
{
    std::vector<core::Tick> ticks;
    for (const auto& event : document.song().events(document.song().tracks()[track]->id()).all())
    {
        ticks.push_back(event.tick);
    }
    return ticks;
}

constexpr core::Tick kBar = core::kPpqn.whole();
constexpr core::Tick kQuarter = core::kPpqn.quarter();

} // namespace

// Whether each of a track's events is muted, in order.
std::vector<bool> mutedOf(const core::Document& document, std::size_t track)
{
    std::vector<bool> muted;
    for (const auto& event : document.song().events(document.song().tracks()[track]->id()).all())
        muted.push_back(event.muted);
    return muted;
}

TEST_CASE("M on a Ctrl-v box mutes the bars' events on its tracks, and on v across them all")
{
    Arranging a{operatorSong()};
    // The grey drawn under the bars: how many shapes the bar's height, and how many bands.
    const auto grey = [&]
    {
        std::pair<int, int> found{0, 0};
        for (const auto& region : a.ws.frame())
            for (const auto& shape : region.under)
                if (shape.role == Role::Dim)
                    ++(shape.rect.height > kCell.height / 2 ? found.first : found.second);
        return found;
    };
    const auto before = grey();

    // Bars 2 and 3 of the Bass and the Lead.
    a.type(U"l");
    a.press(Key::typed(U'v', kCtrl));
    a.type(U"jlM");
    CHECK(mutedOf(a.document, 0) == std::vector<bool>{false, true, true, false});
    CHECK(mutedOf(a.document, 1) == std::vector<bool>{true});
    CHECK(a.document.latestStep()->title.starts_with("Mute "));
    CHECK(a.ws.mode() == Mode::Normal);
    // Bar 2 of the Bass all muted and bar 3 too, and the Lead's bar 2: grey, as tall as a bar.
    CHECK(grey().first == before.first + 3);
    a.type(U"gvM");
    CHECK(mutedOf(a.document, 0) == std::vector<bool>{false, false, false, false});
    CHECK(mutedOf(a.document, 1) == std::vector<bool>{false});
    CHECK(a.document.latestStep()->title.starts_with("Unmute "));

    // Bar 1 to 2 across every track: the Bass's first note and the Lead's.
    a.type(U"gg0vlM");
    CHECK(mutedOf(a.document, 0) == std::vector<bool>{true, true, false, false});
    CHECK(mutedOf(a.document, 1) == std::vector<bool>{true});
    a.type(U"u");
    CHECK(mutedOf(a.document, 0) == std::vector<bool>{false, false, false, false});

    // A bar partly muted gets a band along its foot, not a grey bar.
    const auto unmuted = grey();
    a.document.edit("Mute one", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(song.tracks()[0]->id(), [](core::EventList& events)
                                          { events.setMuted(0, true); });
                    });
    a.document.edit("Add one", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            song.tracks()[0]->id(), [](core::EventList& events)
                            { events.insert({kQuarter, core::Note{50, 100, kQuarter}}); });
                    });
    a.ws.refresh();
    CHECK(grey().first == unmuted.first);
    CHECK(grey().second == unmuted.second + 1);

    // V's tracks are muted whole; the leader then t and m mutes the tracks a box covers.
    a.type(U"kVM");
    CHECK(a.document.song().tracks()[0]->mute);
    // A muted track's bars are grey, the Bass's four bars with notes.
    CHECK(grey().first == unmuted.first + 4);
    a.type(U"l");
    a.press(Key::typed(U'v', kCtrl));
    a.type(U"j,tm"); // as the cursor's track, the Lead, isn't
    CHECK(a.document.song().tracks()[0]->mute);
    CHECK(a.document.song().tracks()[1]->mute);
}

TEST_CASE("dd deletes the events starting in the cursor's bar, and u brings them back")
{
    Arranging a{operatorSong()};
    a.type(U"2l"); // bar 3
    a.type(U"dd");
    // The note held into bar 3 from bar 2 starts outside it, so it stays.
    CHECK(ticksOf(a.document, 0) ==
          std::vector<core::Tick>{0, kBar + 2 * kQuarter, 3 * kBar + kQuarter});
    CHECK(a.page().bar() == 3);
    CHECK(a.ws.registerArea().tracks.size() == 1);
    CHECK(a.ws.registerEvents().size() == 1);
    CHECK(a.ws.registerEvents()[0].tick == 0); // from the bar's start
    a.type(U"u");
    CHECK(a.ws.message() == "Undid: Delete bar 3 of Bass");
    CHECK(ticksOf(a.document, 0).size() == 4);
}

TEST_CASE("operators take bars across to where a motion goes, or tracks down")
{
    SECTION("2dd and d2l: this bar and the next")
    {
        for (const auto* keys : {U"2dd", U"d2l"})
        {
            Arranging a{operatorSong()};
            a.type(U"l");
            a.type(keys);
            CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{0, 3 * kBar + kQuarter});
        }
    }
    SECTION("dh: the bar before")
    {
        Arranging a{operatorSong()};
        a.type(U"2ldh");
        CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{0, 2 * kBar, 3 * kBar + kQuarter});
        CHECK(a.page().bar() == 2); // at the area's start
    }
    SECTION("dG: to the end, the last bar too")
    {
        Arranging a{operatorSong()};
        a.type(U"2ldG");
        CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{0, kBar + 2 * kQuarter});
    }
    SECTION("$ and 0 are ranges to the last and first bars, those too, and } to the next bar")
    {
        Arranging a{operatorSong()};
        a.type(U"2ldG");
        const auto toEnd = ticksOf(a.document, 0);
        a.type(U"ugg2ld$");
        CHECK(ticksOf(a.document, 0) == toEnd);
        a.type(U"uggdd");
        const auto thisBar = ticksOf(a.document, 0);
        a.type(U"uggd}");
        CHECK(ticksOf(a.document, 0) == thisBar);
    }
    SECTION("keys that only move aren't ranges, and say what is")
    {
        Arranging a{operatorSong()};
        const auto before = ticksOf(a.document, 0);
        a.type(U"d)");
        CHECK(a.ws.message() ==
              ") only moves the cursor; for a range, use ]b or ]s, or an object such as ib");
        CHECK(ticksOf(a.document, 0) == before);
    }
    SECTION("dgg: from the first bar, this one too")
    {
        Arranging a{operatorSong()};
        a.type(U"ldgg");
        CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{2 * kBar, 3 * kBar + kQuarter});
    }
    SECTION("dj: this bar on this track and the next")
    {
        Arranging a{operatorSong()};
        a.type(U"ldj");
        CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{0, 2 * kBar, 3 * kBar + kQuarter});
        CHECK(ticksOf(a.document, 1).empty());
        CHECK(a.ws.message().empty());
        a.type(U"u");
        CHECK(a.ws.message() == "Undid: Delete bar 2 of Bass and Lead");
    }
}

TEST_CASE("y yanks an area of several tracks, and p puts it at the cursor's bar")
{
    Arranging a{operatorSong()};
    a.type(U"lyj");
    CHECK(a.ws.message() == "Bar 2 of Bass and Lead yanked (2 events)");
    REQUIRE(a.ws.registerArea().tracks.size() == 2);
    a.type(U"4lp"); // bar 6
    CHECK(ticksOf(a.document, 0).back() == 5 * kBar + 2 * kQuarter);
    CHECK(ticksOf(a.document, 1).back() == 5 * kBar);
    a.type(U"u");
    CHECK(a.ws.message() == "Undid: Put 2 events in Bass and the tracks after it");
}

TEST_CASE("dd deletes the cursor's bar, saying when there's nothing in it; x and Y want a note")
{
    Arranging a{operatorSong()};
    a.type(U"6l"); // bar 7, empty
    a.type(U"dd");
    CHECK(a.ws.message() == "Nothing to delete in bar 7 of Bass");
    for (const auto* keys : {U"x", U"Y", U"din"})
    {
        a.type(keys);
        CHECK(a.ws.message() == "There's no single note here; dd takes this bar's events");
    }
    a.type(U"gg3dd");
    CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{3 * kBar + kQuarter});
    a.type(U"u2dib"); // ib is the same
    CHECK(ticksOf(a.document, 0) == std::vector<core::Tick>{2 * kBar, 3 * kBar + kQuarter});
}

TEST_CASE("events yanked in the event list are put in the arrangement at the cursor's bar")
{
    Arranging a{operatorSong()};
    a.type(U"ge");
    a.type(U"gg");
    const auto& list = a.ws.eventList();
    while (list.list().rows()[list.row()].kind != RowKind::Event)
    {
        a.type(U"j");
    }
    a.type(U"yy");
    a.type(U"ga");
    a.type(U"4lp"); // bar 5
    CHECK(ticksOf(a.document, 0).back() == 4 * kBar);
}

namespace
{

// Eight bars of 4/4 in sections A (bars 1-2), B (3-5) and C (6-8), and Bass with a note
// starting each bar; the : prompt runs lines through the registry, as the program's does.
struct Strip : Arranging
{
    Strip()
        : Arranging{song()}
    {
        ws.setLineHandler(
            [this](const std::string& line)
            {
                const auto result = registry.runLine(line);
                ws.setMessage(result.message,
                              result.warning ? MessageKind::Warning : MessageKind::Information);
            });
    }

    static core::Song song()
    {
        core::Song song{core::kPpqn};
        const auto bass = song.addTrack("Bass");
        song.updateEvents(
            bass,
            [](core::EventList& events)
            {
                for (int i = 0; i < 8; ++i)
                {
                    events.insert(
                        {i * kBar, core::Note{static_cast<std::uint8_t>(40 + i), 100, kQuarter}});
                }
            });
        song.renameSection(0, "A");
        song.splitSection(2 * kBar, "B");
        song.splitSection(5 * kBar, "C");
        return song;
    }

    std::vector<std::string> names() const
    {
        std::vector<std::string> result;
        for (const auto& section : document.song().sections())
        {
            result.push_back(section->name());
        }
        return result;
    }

    std::optional<std::size_t> strip() const { return page().stripCursor(); }
};

} // namespace

TEST_CASE("k from the first track, or gs, goes onto the section strip, and j back")
{
    Strip s;
    s.type(U"3l"); // bar 4, in B
    s.type(U"k");
    REQUIRE(s.strip() == 1u);
    std::u32string inspector;
    const auto frame = s.ws.frame();
    for (const auto& run : frame[frame.size() - 3].text)
    {
        inspector += run.text + U" ";
    }
    CHECK(contains(inspector, U"Section"));
    CHECK(contains(inspector, U"3–5"));

    // Back on the same section, the cursor goes back to where it was.
    s.type(U"j");
    CHECK_FALSE(s.strip());
    CHECK(s.page().bar() == 4);

    // From a section moved to, to its start.
    s.type(U"gsl");
    CHECK(s.strip() == 2u);
    s.type(U"j");
    CHECK(s.page().bar() == 6);
    s.type(U"gs0");
    CHECK(s.strip() == 0u);
    s.type(U"$");
    CHECK(s.strip() == 2u);
    s.type(U"2gg");
    CHECK(s.strip() == 1u);
}

TEST_CASE("sections are deleted, yanked and put like lines")
{
    Strip s;
    s.type(U"gsl"); // B
    s.type(U"x");
    CHECK(s.names() == std::vector<std::string>{"A", "C"});
    CHECK(s.strip() == 1u); // on what followed
    s.type(U"u");
    CHECK(s.ws.message() == "Undid: Delete section B");
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});

    // dd, yy and the objects are bars and notes, which the strip doesn't hold.
    for (const auto* keys : {U"dd", U"yy", U"dib", U"yab", U"din"})
    {
        s.type(keys);
        CHECK(s.ws.message() == "The strip holds sections, not bars or notes: as takes this "
                                "section, and is its events on every track");
        CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});
    }

    // Yank B, put it after C, and a copy before A.
    s.type(U"Y");
    CHECK(s.ws.message() == "B yanked");
    s.type(U"$p");
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C", "B (2)"});
    CHECK(s.strip() == 3u);
    s.type(U"0P");
    CHECK(s.names() == std::vector<std::string>{"B (3)", "A", "B", "C", "B (2)"});

    // d with a motion: this section and the next.
    s.type(U"d2l");
    CHECK(s.names() == std::vector<std::string>{"B", "C", "B (2)"});
    // A song keeps at least one section.
    s.type(U"dG");
    CHECK(s.ws.message() == "A song keeps at least one section");
    CHECK(s.names().size() == 3);

    // Sections don't go on tracks, nor bars on the strip.
    s.type(U"jp");
    CHECK(s.ws.message() == "The register holds sections: put them on the section strip");
    s.type(U"yy");
    s.type(U"gsp");
    CHECK(s.ws.message() == "The register holds bars of tracks: put them on the tracks");
}

TEST_CASE("Alt-h and Alt-l move a section, J joins, and + and - resize")
{
    Strip s;
    s.type(U"gs");
    s.press(Key::typed(U'l', kAlt));
    CHECK(s.names() == std::vector<std::string>{"B", "A", "C"});
    CHECK(s.strip() == 1u); // with it
    s.press(Key::typed(U'h', kAlt));
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});
    // Alt with the arrows too, as tracks move with Alt-Up and Alt-Down.
    s.press(Key::of(NamedKey::Right, kAlt));
    CHECK(s.names() == std::vector<std::string>{"B", "A", "C"});
    s.press(Key::of(NamedKey::Left, kAlt));
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});

    s.type(U"J");
    CHECK(s.names() == std::vector<std::string>{"A", "C"});
    CHECK(s.document.song().sectionStart(1) == 5 * kBar);
    s.type(U"$J");
    CHECK(s.ws.message() == "C is the last section, with none after to join");

    s.type(U"0+");
    CHECK(s.document.song().sectionStart(1) == 6 * kBar);
    s.type(U"6-"); // can't go below a bar
    CHECK(s.ws.message() == "A can't be shorter than a bar");
}

TEST_CASE("i and a ask a new section's name and then insert it named, as c renames one")
{
    // Named first, so it goes in named as one step, and Escape inserts none (decided
    // November 2026, after use).
    Strip s;
    s.type(U"gsl"); // B
    s.type(U"a");
    REQUIRE(s.ws.mode() == Mode::CommandLine);
    CHECK(s.ws.commandLine().text() == U"Section 1");
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});
    for (int i = 0; i < 9; ++i) // over the name given
    {
        s.press(Key::of(NamedKey::Backspace));
    }
    s.type(U"Bridge");
    s.press(Key::of(NamedKey::Enter));
    CHECK(s.names() == std::vector<std::string>{"A", "B", "Bridge", "C"});
    CHECK(s.document.song().sectionStart(3) == 9 * kBar); // four bars
    s.type(U"u");
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"}); // one step
    s.press(Key::typed(U'r', kCtrl));
    CHECK(s.names() == std::vector<std::string>{"A", "B", "Bridge", "C"});
    s.type(U"hhhll"); // on Bridge

    s.type(U"2i"); // two bars, before it; the numbering starts again with no Section N left
    CHECK(s.ws.commandLine().text() == U"Section 1");
    s.press(Key::of(NamedKey::Enter));
    CHECK(s.names()[2] == "Section 1");
    CHECK(s.document.song().sectionStart(3) - s.document.song().sectionStart(2) == 2 * kBar);
    s.type(U"a");
    s.press(Key::of(NamedKey::Escape)); // inserts none
    CHECK(s.names().size() == 5);

    s.type(U"c");
    CHECK(s.ws.commandLine().text() == U"section-rename Section 1");
    s.press(Key::of(NamedKey::Escape));

    // Backspace on an empty line does nothing, so a press too many leaves the question there
    // (decided November 2026, after use); Escape gives it up.
    s.type(U"a");
    for (int i = 0; i < 12; ++i)
    {
        s.press(Key::of(NamedKey::Backspace));
    }
    CHECK(s.ws.mode() == Mode::CommandLine);
    CHECK(s.ws.commandLine().text().empty());
    CHECK(s.ws.shown() == ViewKind::Arrangement);
    s.press(Key::of(NamedKey::Escape));
    CHECK(s.ws.mode() == Mode::Normal);
    CHECK(s.names().size() == 5);
}

TEST_CASE("Enter on a section plays from its start")
{
    Strip s;
    s.type(U"gsl");
    s.press(Key::of(NamedKey::Enter));
    CHECK(s.ws.message() == "Nothing to play to"); // there's no player here
}

namespace
{

// Eight bars of 4/4 in two sections, Section 1 of bars 1–4 and B of bars 5–8, with a note on
// each bar's start on the first track, pitch 60 plus the bar's number, and one on the second
// track's first bar.
core::Song barNotes()
{
    core::Song song{core::kPpqn};
    const auto first = song.addTrack("One");
    const auto second = song.addTrack("Two");
    const auto bar = [&](std::int64_t n) { return song.meter().barStart(n); };
    song.updateEvents(first,
                      [&](core::EventList& events)
                      {
                          for (std::int64_t n = 1; n <= 8; ++n)
                          {
                              events.insert({bar(n), core::Note{static_cast<std::uint8_t>(60 + n),
                                                                100, core::kPpqn.quarter()}});
                          }
                      });
    song.updateEvents(second, [&](core::EventList& events)
                      { events.insert({0, core::Note{40, 100, core::kPpqn.quarter()}}); });
    song.splitSection(bar(5), "B");
    return song;
}

// The bar each note of a track starts in, as bar and pitch.
std::vector<std::pair<std::int64_t, int>> notesByBar(const Arranging& a, std::size_t track)
{
    std::vector<std::pair<std::int64_t, int>> notes;
    const auto& song = a.document.song();
    for (const auto& event : song.events(song.tracks()[track]->id()).all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
        {
            notes.emplace_back(song.meter().toBarBeatTick(event.tick).bar, note->pitch);
        }
    }
    return notes;
}

using BarNotes = std::vector<std::pair<std::int64_t, int>>;

} // namespace

TEST_CASE("dab deletes bars and closes the gap, as far as the section's end; dib leaves it")
{
    Arranging a{barNotes()};
    const auto before = notesByBar(a, 0);
    a.type(U"ldib"); // bar 2's notes, leaving the bar
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 61}, {3, 63}, {4, 64}, {5, 65}, {6, 66}, {7, 67}, {8, 68}});
    a.type(U"u");
    a.type(U"dab"); // bar 2: bars 3 and 4 move up, bar 4 left silent
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 61}, {2, 63}, {3, 64}, {5, 65}, {6, 66}, {7, 67}, {8, 68}});
    CHECK(notesByBar(a, 1) == BarNotes{{1, 40}});
    CHECK(a.ws.registerEvents().size() == 1);
    CHECK(a.ws.registerArea().span == a.document.song().meter().barStart(2));
    a.type(U"u");
    CHECK(notesByBar(a, 0) == before);

    a.type(U"l5dab"); // from bar 3, stopping at the section's end
    CHECK(notesByBar(a, 0) == BarNotes{{1, 61}, {2, 62}, {5, 65}, {6, 66}, {7, 67}, {8, 68}});
    a.type(U"u");
    a.type(U"ggdab");
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 62}, {2, 63}, {3, 64}, {5, 65}, {6, 66}, {7, 67}, {8, 68}});
    CHECK(a.document.song().sectionStart(1) == a.document.song().meter().barStart(5));
}

TEST_CASE("P inserts what was yanked, moving the rest of the section later, asking to grow it")
{
    Arranging a{barNotes()};
    const auto& song = a.document.song();
    const auto before = notesByBar(a, 0);
    a.type(U"yylP"); // bar 1's note into bar 2: bar 4's would go past the section's end
    CHECK(a.ws.message() == "Lengthen Section 1 by a bar to make room? (y/n)");
    a.type(U"n");
    CHECK(a.ws.message() == "Nothing done");
    CHECK(notesByBar(a, 0) == before);

    a.type(U"Py");
    CHECK(
        notesByBar(a, 0) ==
        BarNotes{{1, 61}, {2, 61}, {3, 62}, {4, 63}, {5, 64}, {6, 65}, {7, 66}, {8, 67}, {9, 68}});
    CHECK(song.sectionStart(1) == song.meter().barStart(6));
    CHECK(notesByBar(a, 1) == BarNotes{{1, 40}});
    a.type(U"u"); // the growing and the insert as one step
    CHECK(notesByBar(a, 0) == before);
    CHECK(song.sectionStart(1) == song.meter().barStart(5));

    // With room at the section's end, no question; an empty bar inserts silence.
    a.type(U"gg3lyy"); // bar 4
    a.type(U"dd");     // now empty
    a.type(U"ggyyP");
    CHECK(a.ws.message().starts_with("Put 1 event in "));
    CHECK(a.ws.message().find(" at bar 1, moving the rest of " + song.sections()[0]->name() +
                              " later") != std::string::npos);
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 61}, {2, 61}, {3, 62}, {4, 63}, {5, 65}, {6, 66}, {7, 67}, {8, 68}});
}

TEST_CASE(":bar-delete takes bars out of every track, keeping them in the register as a section")
{
    Arranging a{barNotes()};
    const auto& song = a.document.song();
    const auto before = notesByBar(a, 0);
    a.type(U"l"); // bar 2
    CHECK(a.registry.runLine("bar-delete") ==
          CommandResult{true,
                        "Deleted bar 2 on every track; p on the section strip puts them back as a "
                        "section",
                        false});
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 61}, {2, 63}, {3, 64}, {4, 65}, {5, 66}, {6, 67}, {7, 68}});
    CHECK(song.sectionStart(1) == song.meter().barStart(4));
    CHECK(song.sections().size() == 2);
    REQUIRE(a.ws.registerArea().sections.size() == 1);
    CHECK(a.ws.registerArea().sections[0]->name() == "From Section 1");

    // Put back as a section of its own, from the strip.
    a.type(U"gs$p");
    REQUIRE(song.sections().size() == 3);
    CHECK(song.sections()[2]->name() == "From Section 1");
    CHECK(notesByBar(a, 0).back() == std::pair<std::int64_t, int>{8, 62});
    a.type(U"p"); // another copy, numbered
    CHECK(song.sections()[3]->name() == "From Section 1 (2)");
    a.type(U"uuu");
    CHECK(notesByBar(a, 0) == before);
    CHECK(a.ws.message() == "Undid: Delete bar 2 on every track");

    a.type(U"jgg");
    CHECK(a.registry.runLine("bar-delete 2").message.starts_with("Deleted bars 1–2"));
    CHECK(notesByBar(a, 1).empty());
}

TEST_CASE(":bar-insert puts empty bars in on every track, in a meter given or the one there")
{
    Arranging a{barNotes()};
    const auto& song = a.document.song();
    a.type(U"l"); // bar 2
    CHECK(a.registry.runLine("bar-insert") == CommandResult{true, {}, false});
    CHECK(notesByBar(a, 0) ==
          BarNotes{{1, 61}, {3, 62}, {4, 63}, {5, 64}, {6, 65}, {7, 66}, {8, 67}, {9, 68}});
    CHECK(song.sectionStart(1) == song.meter().barStart(6));
    a.type(U"u");
    CHECK(a.ws.message() == "Undid: Insert a bar before bar 2 on every track");

    CHECK_FALSE(a.registry.runLine("bar-insert 3/4 2").warning);
    CHECK(song.meter().signatureAt(song.meter().barStart(2)) == core::TimeSignature{3, 4});
    CHECK(song.meter().signatureAt(song.meter().barStart(4)) == core::TimeSignature{4, 4});
    CHECK(notesByBar(a, 0)[1] == std::pair<std::int64_t, int>{4, 62});
    CHECK(a.registry.runLine("bar-insert 3/5").message ==
          "bar-insert takes a number of bars and a meter, such as 2 3/4");
}

TEST_CASE("bars on every track are refused where a track's own bars wouldn't line up")
{
    auto threeFour = barNotes();
    threeFour.updateMeter(threeFour.tracks()[1]->id(),
                          [](core::MeterMap& meter) { meter.set(0, core::TimeSignature{3, 4}); });
    Arranging a{std::move(threeFour)};
    const auto before = a.document.song();
    a.type(U"l"); // bar 2, a beat into Two's second bar
    CHECK(a.registry.runLine("bar-insert").message ==
          "Two's bars don't line up with a bar; put them in on each track instead");
    CHECK(a.registry.runLine("bar-delete").message ==
          "Two's bars don't line up with bar 2; delete them on each track instead");
    CHECK(a.document.song() == before);
    CHECK_FALSE(a.document.modified());
}

TEST_CASE("e edits the section's name and length in the inspector on the strip")
{
    Strip s;
    const auto& song = s.document.song();
    const auto& editor = s.ws.arrangement().inspectorEditor();
    s.type(U"e"); // on a track
    CHECK(s.ws.message() == "Nothing to edit in a bar here; e edits a note in the piano roll, "
                            "or a section on the section strip");
    CHECK_FALSE(editor.active());

    s.type(U"gsle"); // B, three bars
    REQUIRE(editor.active());
    CHECK(editor.heading() == "Section");
    CHECK(editor.line().text() == U"B");
    s.type(U"Bridge");
    s.press(Key::of(NamedKey::Tab));
    CHECK(s.names() == std::vector<std::string>{"A", "Bridge", "C"});
    CHECK(editor.heading() == "Length");
    CHECK(editor.line().text() == U"3");
    s.press(Key::of(NamedKey::Up)); // a bar longer, straight away
    CHECK(song.sectionStart(2) == 6 * kBar);
    s.type(U"x");
    s.press(Key::of(NamedKey::Enter));
    CHECK(s.ws.message() == "A length is a number of bars, such as 8, or a change such as +2");
    s.press(Key::of(NamedKey::Backspace));
    s.type(U"-3");
    s.press(Key::of(NamedKey::Enter)); // set, staying on the field
    CHECK(editor.active());
    CHECK(song.sectionStart(2) == 3 * kBar);
    s.press(Key::of(NamedKey::Enter, kCtrl)); // kept
    CHECK_FALSE(editor.active());
    s.type(U"u"); // the whole edit, one step
    CHECK(s.ws.message() == "Undid: Shorten Bridge to 1 bar");
    CHECK(s.names() == std::vector<std::string>{"A", "B", "C"});
}

namespace
{

// One section of eight bars, with labels at the start, at bar 3, and two in bar 5, off its
// bar line.
core::Song labelSong()
{
    core::Song song{core::kPpqn};
    song.addTrack("Bass");
    song.setLabel(0, "Top");
    song.setLabel(2 * kBar, "Chorus");
    song.setLabel(4 * kBar + kQuarter, "Fill");
    song.setLabel(4 * kBar + 2 * kQuarter, "Late");
    return song;
}

std::vector<std::string> sectionNames(const core::Song& song)
{
    std::vector<std::string> names;
    for (const auto& section : song.sections())
    {
        names.push_back(section->name());
    }
    return names;
}

} // namespace

TEST_CASE(":label-to-section starts a section at a label, asking unless it's on it")
{
    Arranging a{labelSong()};
    const auto& song = a.document.song();
    a.type(U"2l"); // bar 3, on Chorus
    CHECK(a.registry.runLine("label-to-section") == CommandResult{true, {}, false});
    CHECK(a.ws.message() == "Chorus starts at 3:1:000, from its label");
    CHECK(sectionNames(song) == std::vector<std::string>{"Section 1", "Chorus"});
    CHECK(song.sectionStart(1) == 2 * kBar);
    CHECK(song.labels().size() == 3);
    a.type(U"u");
    CHECK(song.sections().size() == 1);

    a.type(U"l"); // bar 4: the label before, Chorus, asked about
    a.registry.runLine("label-to-section");
    CHECK(a.ws.message() == "Start a section from the label Chorus at 3:1:000? (y/n)");
    a.type(U"n");
    CHECK(a.ws.message() == "Nothing done");
    CHECK(song.sections().size() == 1);

    a.type(U"2l"); // bar 6: Late, off its bar line, the section at the bar line before
    a.registry.runLine("label-to-section");
    CHECK(a.ws.message() == "Start a section at 5:1:000 from the label Late at 5:3:000? (y/n)");
    a.type(U"y");
    CHECK(sectionNames(song) == std::vector<std::string>{"Section 1", "Late"});
    CHECK(song.sectionStart(1) == 4 * kBar);

    a.type(U"gg"); // Top, at the section's start
    CHECK(a.registry.runLine("label-to-section").message ==
          "Top is at the start of Section 1, so there's no section to start");
}

TEST_CASE("gc shows the conductor's list in the event list, at the cursor's time")
{
    Arranging a{labelSong()};
    a.type(U"2l"); // bar 3, on Chorus
    a.type(U"gc");
    REQUIRE(a.ws.shown() == ViewKind::EventList);
    CHECK(a.ws.eventList().track() == 0);
    CHECK(a.ws.eventList().cursor().tick == 2 * kBar);
    a.press(Key::of(NamedKey::PageDown, kCtrl)); // and on to the first track
    CHECK(a.ws.eventList().track() == 1);
}

TEST_CASE(":label puts a label at the cursor or renames it, and :label-delete deletes them")
{
    Arranging a{labelSong()};
    const auto& song = a.document.song();
    a.type(U"l"); // bar 2, with no label
    CHECK(a.registry.runLine("label Bridge") == CommandResult{true, "Labelled Bridge", false});
    CHECK(song.labels()[1] == core::Label{kBar, "Bridge"});
    CHECK(a.registry.runLine("label  Middle ").message == "Renamed it Middle");
    CHECK(song.labels()[1].name == "Middle");
    CHECK(a.registry.runLine("label Middle").message == "The label here is already Middle");
    a.type(U"u");
    CHECK(song.labels()[1].name == "Bridge");

    // Alone, it asks, with the name there to edit.
    CHECK(a.registry.runLine("label") == CommandResult{true});
    CHECK(a.ws.commandLine().text() == U"label Bridge");
    a.press(Key::of(NamedKey::Escape));

    CHECK(a.registry.runLine("label-delete") == CommandResult{true, "Deleted label Bridge", false});
    CHECK(song.labels().size() == 4);
    CHECK(a.registry.runLine("label-delete").message ==
          "There's no label here; ]l goes to the next");
    a.type(U"u");
    CHECK(song.labels().size() == 5);

    // Over a selection, every label in it, as one step: bars 2 to 5.
    a.ws.setLineHandler([&](const std::string& line) { a.registry.runLine(line); });
    a.type(U"v3l:");
    a.type(U"label-delete");
    a.press(Key::of(NamedKey::Enter));
    CHECK(song.labels().size() == 1);
    CHECK(a.ws.mode() == Mode::Normal);
    a.type(U"u");
    CHECK(song.labels().size() == 5);
}

TEST_CASE("The leader then l and v moves a label to the cursor, chosen with the nearest first")
{
    Arranging a{labelSong()};
    a.ws.setLineHandler([&](const std::string& line) { a.ws.report(a.registry.runLine(line)); });
    const auto& song = a.document.song();
    const auto ticks = [&]
    {
        std::vector<core::Tick> result;
        for (const auto& label : song.labels())
            result.push_back(label.tick);
        return result;
    };
    const auto before = song;

    // Bar 4: Chorus, at bar 3, is the nearest; the positions lined up after the names.
    a.type(U"lll,lv");
    const auto offers = [&](std::u32string_view text)
    {
        for (const auto& region : a.ws.frame())
            for (const auto& run : region.text)
                if (run.text.starts_with(text))
                    return true;
        return false;
    };
    CHECK(offers(U" Top     1:1:000"));
    CHECK(offers(U" Chorus  3:1:000"));
    a.press(Key::of(NamedKey::Enter));
    CHECK(a.ws.message() == "Moved Chorus from 3:1:000 to 4:1:000");
    CHECK(song.labels()[1] == core::Label{3 * kBar, "Chorus"});
    a.type(U"u");
    CHECK(a.ws.message() == "Undid: Move label Chorus to 4:1:000");
    CHECK(song == before);

    // Typing narrows the labels to another.
    a.type(U",lvLate");
    a.press(Key::of(NamedKey::Enter));
    CHECK(ticks() == std::vector<core::Tick>{0, 2 * kBar, 3 * kBar, 4 * kBar + kQuarter});
    CHECK(song.labels()[2].name == "Late");
    a.type(U"u");

    // Named, at once; onto another label, refused.
    CHECK(a.registry.runLine("label-move Fill").message == "Moved Fill from 5:2:000 to 4:1:000");
    a.type(U"u");
    a.type(U"0");
    CHECK(a.registry.runLine("label-move Fill").message == "Top is there already");
    CHECK(a.registry.runLine("label-move Nowhere").message == "No label named Nowhere");
    CHECK(song == before);

    // A loop armed between labels follows; its ends aren't crossed.
    a.document.edit("Loop", {}, [](core::Song& edited)
                    { edited.loop = core::ArmedRange::labels(edited, 1, 2); });
    a.type(U"lll");
    CHECK(a.registry.runLine("label-move Chorus").changed);
    CHECK(core::find(song, *song.loop).span == core::ArmedSpan{3 * kBar, 4 * kBar + kQuarter});
    a.type(U"$");
    CHECK(a.registry.runLine("label-move Chorus").message ==
          "That would put the loop's start after its end");
}

TEST_CASE(":label-to-section on a selection goes through its labels, asking about those off a "
          "bar line")
{
    Arranging a{labelSong()};
    const auto& song = a.document.song();
    // The : prompt runs lines through the registry, showing messages as the program does.
    a.ws.setLineHandler(
        [&](const std::string& line)
        {
            const auto result = a.registry.runLine(line);
            if (!result.message.empty())
            {
                a.ws.setMessage(result.message,
                                result.warning ? MessageKind::Warning : MessageKind::Information);
            }
        });
    const auto run = [&](std::u32string_view line)
    {
        a.type(U":");
        a.type(line);
        a.press(Key::of(NamedKey::Enter));
    };
    a.type(U"lggvG"); // the whole song, the cursor at its end, where it comes back to
    const auto back = a.page().bar();
    CHECK(a.ws.commandLine().text().empty());
    run(U"label-to-section");
    CHECK(a.ws.message() ==
          "Start a section at 5:1:000 from the label Fill at 5:2:000? (y/n, Escape stops)");
    CHECK(a.page().bar() == 5);         // showing it
    CHECK(song.sections().size() == 1); // nothing yet
    a.type(U"y");                       // Late is then in a bar with Fill
    CHECK(a.ws.message() == "Turned 2 labels into sections; 1 was at a section's start; 1 was "
                            "in a bar with another");
    CHECK(sectionNames(song) == std::vector<std::string>{"Section 1", "Chorus", "Fill"});
    CHECK(song.labels().size() == 2);
    CHECK(a.page().bar() == back);
    CHECK(a.ws.mode() == Mode::Normal);
    a.type(U"u"); // all of it, as one step
    CHECK(song.sections().size() == 1);
    CHECK(song.labels().size() == 4);

    // Escape stops, with nothing done; no goes on to the next.
    a.type(U"gv");
    run(U"label-to-section");
    a.press(Key::of(NamedKey::Escape));
    CHECK(a.ws.message() == "Nothing done");
    CHECK(song.sections().size() == 1);
    a.type(U"gv");
    run(U"label-to-section");
    a.type(U"n");
    CHECK(a.ws.message() ==
          "Start a section at 5:1:000 from the label Late at 5:3:000? (y/n, Escape stops)");
    a.type(U"n");
    CHECK(a.ws.message() == "Turned 1 label into a section; 1 was at a section's start; 2 were "
                            "left as they were");
    a.type(U"u");

    // Only the labels in the selection: none in bar 2.
    a.type(U"gglv");
    run(U"label-to-section");
    CHECK(a.ws.message() == "There are no labels in bar 2 on every track");

    // A command that takes no range says so, doing nothing.
    a.type(U"v");
    run(U"zoom-in");
    CHECK(a.ws.message() == "zoom-in doesn't take a selection");
    CHECK(a.ws.mode() == Mode::Normal);

    // :bar-delete takes the selection's bars, on every track.
    const auto end = song.end();
    a.type(U"ggv");
    run(U"bar-delete");
    CHECK(song.end() == end - kBar);
    a.type(U"u");

    // On the strip, vie is the whole song, its labels with it.
    a.type(U"gsvie");
    run(U"label-to-section");
    CHECK(a.ws.message() ==
          "Start a section at 5:1:000 from the label Fill at 5:2:000? (y/n, Escape stops)");
}

TEST_CASE("Tab and Shift-Tab go past empty bars to the bars with events on the track")
{
    // Bass: a note in bar 1, only a sustain pedal in bar 5, and a note late in bar 9; Lead:
    // a note in bar 3.
    core::Song song{core::kPpqn};
    const auto bass = song.addTrack("Bass");
    const auto lead = song.addTrack("Lead");
    song.updateEvents(bass,
                      [](core::EventList& events)
                      {
                          events.insert({0, core::Note{40, 100, kQuarter}});
                          events.insert({4 * kBar + kQuarter, core::ControlChange{64, 127}});
                          events.insert({8 * kBar + 3 * kQuarter, core::Note{43, 100, kQuarter}});
                      });
    song.updateEvents(lead, [](core::EventList& events)
                      { events.insert({2 * kBar, core::Note{60, 100, kQuarter}}); });
    song.fitToContent();
    Arranging a{std::move(song)};
    const auto tab = [&] { a.press(Key::of(NamedKey::Tab)); };
    const auto backTab = [&] { a.press(Key::of(NamedKey::Tab, kShift)); };

    tab();
    CHECK(a.page().bar() == 5); // the pedal's bar, not the lead's bar 3
    CHECK(a.page().time() == 4 * kBar);
    tab();
    CHECK(a.page().bar() == 9);
    tab();
    CHECK(a.ws.message() == "No bars with events after this on Bass");
    CHECK(a.page().bar() == 9);
    backTab();
    CHECK(a.page().bar() == 5);
    a.type(U"G");
    a.type(U"2");
    backTab(); // two back, from bar 9
    CHECK(a.page().bar() == 1);
    a.type(U"gg");
    backTab();
    CHECK(a.ws.message() == "No bars with events before this on Bass");

    // A count goes as far as there are.
    a.type(U"5");
    tab();
    CHECK(a.page().bar() == 9);

    // It only moves the cursor, so isn't a range.
    a.type(U"gg");
    a.type(U"d");
    tab();
    CHECK(a.ws.message() == "<Tab> isn't a range or object after d");
    CHECK(a.document.song().events(a.document.song().tracks()[0]->id()).size() == 3);
}

TEST_CASE("The leader's Bars group deletes and inserts bars on every track, with counts")
{
    // The Bars group under the leader (decided November 2026), as :bar-delete and :bar-insert.
    Arranging a{labelSong()};
    const auto& song = a.document.song();
    const auto end = song.end();
    a.type(U",bd");
    CHECK(song.end() == end - kBar);
    a.type(U"u2,bd");
    CHECK(song.end() == end - 2 * kBar);
    // , b i asks how many and in what meter, Enter taking one bar in the meter there; a
    // count answers the first.
    const auto enter = [&] { a.press(Key::of(NamedKey::Enter)); };
    a.type(U"u,bi");
    CHECK(a.ws.mode() == Mode::CommandLine);
    enter();
    CHECK(a.ws.mode() == Mode::CommandLine); // the meter now
    enter();
    CHECK(song.end() == end + kBar);
    a.type(U"u3,bi");
    enter();
    CHECK(song.end() == end + 3 * kBar);
    a.type(U"u,bi2");
    enter();
    a.type(U"3/4");
    enter();
    CHECK(song.end() == end + 2 * (kBar * 3 / 4));
    a.type(U"u,bi");
    a.press(Key::of(NamedKey::Escape));
    CHECK(song.end() == end);
    CHECK(a.ws.mode() == Mode::Normal);
}

namespace
{
// A run of the inspector's text, by what it says, a field's filled out to its width.
const TextRun& inspectorRun(const Frame& frame, std::u32string_view text)
{
    const auto& region = frame[frame.size() - 3];
    const auto run = std::ranges::find_if(region.text,
                                          [&](const TextRun& r)
                                          {
                                              return r.text.starts_with(text) &&
                                                     r.text.find_first_not_of(U' ', text.size()) ==
                                                         std::u32string::npos;
                                          });
    REQUIRE(run != region.text.end());
    return *run;
}
} // namespace

TEST_CASE("a section's name goes under its heading, its Bars and Length where a bar's are")
{
    Arranging a;
    const auto onBar = a.ws.frame();
    a.type(U"gs");
    const auto onStrip = a.ws.frame();
    const auto& kind = inspectorRun(onStrip, U"Section");
    const auto& name = inspectorRun(onStrip, decodeUtf8(a.document.song().sections()[0]->name()));
    CHECK(name.x == kind.x);
    CHECK(name.y == kind.y + kCell.height);
    // The bar's column, after its kind, which says the same.
    const auto& barRuns = onBar[onBar.size() - 3].text;
    const auto column = std::ranges::find_if(barRuns, [](const TextRun& run)
                                             { return run.text == U"Bar" && run.x > 100; });
    REQUIRE(column != barRuns.end());
    CHECK(inspectorRun(onStrip, U"Bars").x == column->x);
    CHECK(inspectorRun(onStrip, U"Length").x == inspectorRun(onBar, U"Notes").x);
    CHECK(inspectorRun(onStrip, U"Bars").x > name.x + 13 * kCell.width);
    // Neither says where it is or its meter, which the bar above does.
    for (const auto* frame : {&onBar, &onStrip})
    {
        const auto& runs = (*frame)[frame->size() - 3].text;
        CHECK(std::ranges::find(runs, U"Position", &TextRun::text) == runs.end());
        CHECK(std::ranges::find(runs, U"Meter", &TextRun::text) == runs.end());
    }
}

TEST_CASE(
    "a bar's inspector counts its notes and other events, and leaves its section to the strip")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    core::Song song{ppqn};
    const auto id = song.addTrack("Bass");
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{40, 90, ppqn.quarter()}});
                          events.insert({0, core::ControlChange{1, 64}});
                          events.insert({ppqn.quarter(), core::PitchBend{100}});
                          events.insert({ppqn.quarter(), core::ProgramChange{5}});
                      });
    song.fitToContent();
    Arranging a{std::move(song)};
    const auto frame = a.ws.frame();
    const auto valueUnder = [&](std::u32string_view heading)
    {
        const auto& title = inspectorRun(frame, heading);
        const auto& region = frame[frame.size() - 3];
        const auto run = std::ranges::find_if(
            region.text, [&](const TextRun& candidate)
            { return candidate.x == title.x && candidate.y == title.y + kCell.height; });
        REQUIRE(run != region.text.end());
        return run->text;
    };
    CHECK(valueUnder(U"Notes") == U"1");
    CHECK(valueUnder(U"Other events") == U"3");
    const auto& region = frame[frame.size() - 3];
    CHECK(std::ranges::find(region.text, U"Section", &TextRun::text) == region.text.end());
}

TEST_CASE("tracks can be moved from the arrangement, but not the conductor or the strip")
{
    Arranging a;
    const auto name = [&](std::size_t i) { return a.document.song().tracks()[i]->name; };
    const auto first = name(0);
    const auto second = name(1);

    a.type(U",toj");
    CHECK(name(1) == first);
    CHECK(a.ws.arrangement().cursor().track == a.document.song().tracks()[1]->id());
    a.press(Key::of(NamedKey::Enter));
    CHECK(name(0) == second);

    a.press(Key::of(NamedKey::Up, kAlt));
    CHECK(name(0) == first);
    CHECK(a.ws.arrangement().cursor().track == a.document.song().tracks()[0]->id());

    // The strip has no track to move.
    const auto before = a.document.song();
    a.type(U"gs,to");
    a.type(U"j");
    CHECK(a.document.song() == before);
}

namespace
{
// Every event of every track, to check a meter change moved nothing.
std::vector<std::vector<core::Event>> allEvents(const core::Song& song)
{
    std::vector<std::vector<core::Event>> events;
    for (const auto& track : song.tracks())
    {
        const auto all = song.events(track->id()).all();
        events.emplace_back(all.begin(), all.end());
    }
    return events;
}
} // namespace

TEST_CASE("the leader then b and m puts in a meter from the cursor to its section's end, for the "
          "song, the prompt saying so first, and nothing moves")
{
    Arranging a;
    const auto ppqn = a.document.song().ppqn();
    const auto q = ppqn.quarter();
    const auto before = allEvents(a.document.song());
    const auto meter = a.document.song().meter();
    a.type(U"ll"); // bar 3 of the Intro, on the Drums
    a.type(U",bm");
    CHECK(contains(a.status(), U"Meter from bar 3 of Intro, for the song (4/4): "));
    a.type(U"3/4");
    a.press(Key::of(NamedKey::Enter));
    const auto& song = a.document.song();
    CHECK(song.meter().signatureAt(8 * q) == core::TimeSignature{3, 4});
    CHECK(song.meter().signatureAt(31 * q) == core::TimeSignature{3, 4});
    CHECK(song.meter().signatureAt(32 * q) == core::TimeSignature{7, 8}); // the Verse's own
    CHECK(a.meterOf(0) == song.meter());                                  // the Drums follow it
    CHECK(a.ws.message() == "3/4 from bar 3 to the end of Intro, for the song");
    CHECK(allEvents(song) == before);
    a.type(U"u");
    CHECK(a.document.song().meter() == meter);
}

TEST_CASE("on a track with a meter of its own, a meter put in is that track's")
{
    Arranging a;
    const auto conductor = a.document.song().meter();
    a.type(U"6j"); // the Ostinato, in 3/4 of its own
    REQUIRE(a.document.song().tracks()[6]->name == "Ostinato");
    a.type(U"l,bm");
    CHECK(contains(a.status(), U", for Ostinato (3/4): "));
    a.type(U"6/8");
    a.press(Key::of(NamedKey::Enter));
    const auto tick = a.ws.arrangement().cursor().tick;
    CHECK(a.meterOf(6).signatureAt(tick) == core::TimeSignature{6, 8});
    CHECK(a.document.song().meter() == conductor);
    CHECK(a.ws.message().ends_with(", for Ostinato"));
}

TEST_CASE("in Visual mode the leader then b and m rebars a range for the song, tracks with their "
          "own meter keeping it")
{
    Arranging a;
    const auto q = a.document.song().ppqn().quarter();
    const auto before = allEvents(a.document.song());
    const auto ostinato = a.meterOf(6);
    a.type(U"lvl"); // bars 2 and 3
    a.type(U",bm");
    CHECK(contains(a.status(), U"Rebar bars 2–3, for the song, in the meter (4/4): "));
    a.type(U"3/4");
    a.press(Key::of(NamedKey::Enter));
    const auto& song = a.document.song();
    // Eight beats of 3/4: two bars and a 2/4 bar, then 4/4 again at bar 4's old line.
    CHECK(song.meter().signatureAt(4 * q) == core::TimeSignature{3, 4});
    CHECK(song.meter().signatureAt(10 * q) == core::TimeSignature{2, 4});
    CHECK(song.meter().signatureAt(12 * q) == core::TimeSignature{4, 4});
    CHECK(a.meterOf(6) == ostinato);
    CHECK(a.ws.message() == "Rebarred bars 2–3 to 3/4, for the song; Ostinato keeps its own "
                            "3/4; Clave keeps its own 5/8");
    CHECK(a.ws.mode() == Mode::Normal);
    CHECK(allEvents(song) == before);
}

TEST_CASE(":meter takes the meter at the prompt")
{
    Arranging a;
    const auto q = a.document.song().ppqn().quarter();
    a.type(U"l");
    // As the : prompt runs it.
    CHECK(a.registry.runLine("meter 5/4").message ==
          "5/4 from bar 2 to the end of Intro, for the song");
    CHECK(a.document.song().meter().signatureAt(4 * q) == core::TimeSignature{5, 4});
}

TEST_CASE("a box rebars only its tracks, each then with a meter of its own in the sections it "
          "touches, and the leader then s and f sets them following again")
{
    Arranging a;
    const auto q = a.document.song().ppqn().quarter();
    const auto before = allEvents(a.document.song());
    const auto conductor = a.document.song().meter();
    a.type(U"l");
    a.press(Key::typed(U'v', kCtrl));
    a.type(U"jl,bm"); // the Drums and Bass, bars 2 and 3
    CHECK(contains(a.status(), U"Rebar bars 2–3, for Drums, Bass, in the meter (4/4): "));
    a.type(U"7/8");
    a.press(Key::of(NamedKey::Enter));
    const auto& song = a.document.song();
    CHECK(a.meterOf(0).signatureAt(4 * q) == core::TimeSignature{7, 8});
    CHECK(a.meterOf(1).signatureAt(4 * q) == core::TimeSignature{7, 8});
    CHECK(a.meterOf(2) == conductor); // the Piano, outside the box
    CHECK(song.meter() == conductor);
    CHECK(a.ws.message() == "Rebarred bars 2–3 to 7/8, for Drums, Bass");
    CHECK(allEvents(song) == before);
    // Their own in the Intro, which the box touched; the Verse still followed.
    const auto drums = song.tracks()[0]->id();
    REQUIRE(song.sections()[0]->content(drums));
    CHECK(song.sections()[0]->content(drums)->meter);
    const auto* verse = song.sections()[1]->content(drums);
    CHECK((verse == nullptr || !verse->meter));

    // The Drums following again in the Intro, and the Piano, which already did, said so.
    a.type(U"k,sf");
    CHECK(a.ws.message() == "Drums follows the song's meter in Intro");
    CHECK(a.meterOf(0) == conductor);
    CHECK(a.meterOf(1).signatureAt(4 * q) == core::TimeSignature{7, 8});
    a.type(U"jj,sf");
    CHECK(a.ws.message() == "Piano already follows the song's meter in Intro");
    a.type(U"u");
    CHECK(a.meterOf(0).signatureAt(4 * q) == core::TimeSignature{7, 8});
}

TEST_CASE("rows rebar their tracks for the whole song, and in the piano roll a selection rebars "
          "the track shown")
{
    Arranging a;
    const auto conductor = a.document.song().meter();
    // Counted in the cursor's track's bars, as it was selected: the Clave's 5/8.
    const auto clave = a.meterOf(7).toBarBeatTick(a.document.song().end() - 1).bar;
    a.type(U"6jVj,bm"); // the Ostinato and Clave, every bar
    a.type(U"4/4");
    a.press(Key::of(NamedKey::Enter));
    for (const std::size_t track : {6U, 7U})
        CHECK(a.meterOf(track).changes().size() >= 1);
    CHECK(a.meterOf(6).signatureAt(0) == core::TimeSignature{4, 4});
    CHECK(a.meterOf(7).signatureAt(0) == core::TimeSignature{4, 4});
    CHECK(a.ws.message() ==
          "Rebarred bars 1–" + std::to_string(clave) + " to 4/4, for Ostinato, Clave");
    CHECK(a.document.song().meter() == conductor);
}

TEST_CASE("in the piano roll a Visual rebar is the track shown")
{
    Arranging a;
    const auto q = a.document.song().ppqn().quarter();
    const auto conductor = a.document.song().meter();
    a.type(U"jl"); // the Bass, bar 2
    a.ws.show(ViewKind::PianoRoll);
    a.type(U"vab"); // the bar
    a.type(U",bm3/4");
    a.press(Key::of(NamedKey::Enter));
    CHECK(a.ws.message() == "Rebarred bar 2 to 3/4, for Bass");
    CHECK(a.meterOf(1).signatureAt(4 * q) == core::TimeSignature{3, 4});
    CHECK(a.meterOf(1).signatureAt(7 * q) == core::TimeSignature{1, 4});
    CHECK(a.meterOf(1).signatureAt(8 * q) == core::TimeSignature{4, 4});
    CHECK(a.meterOf(0) == conductor);
    CHECK(a.document.song().meter() == conductor);
}

TEST_CASE("a box over tracks in different meters cuts remainder bars where it starts and ends "
          "inside a track's bar, keeping that track's later bar lines")
{
    Arranging a;
    const auto q = a.document.song().ppqn().quarter();
    const auto barLine = [&](std::size_t track, core::Tick tick)
    {
        const auto at = a.meterOf(track).toBarBeatTick(tick);
        return at.beat == 1 && at.tick == 0;
    };
    // The Ostinato's 3/4 bar 2, then down to the Clave, in 5/8: its bar 2 from 5/8 in.
    a.type(U"6jl");
    a.press(Key::typed(U'v', kCtrl));
    a.type(U"j,bm1/4");
    a.press(Key::of(NamedKey::Enter));
    // In the Clave's bars, the cursor's: its bar 2, from 5/8 to 5/4 in, two 1/4 bars and
    // a 1/8 remainder.
    CHECK(a.ws.message() == "Rebarred bar 2 to 1/4, for Ostinato, Clave");
    const auto from = q * 5 / 2;
    const auto to = q * 5;
    for (const std::size_t track : {6U, 7U})
    {
        CHECK(a.meterOf(track).signatureAt(from) == core::TimeSignature{1, 4});
        CHECK(barLine(track, from));
        CHECK(barLine(track, from + q));
        CHECK(barLine(track, from + 2 * q));
        CHECK(barLine(track, to));
    }
    // The Ostinato's 3/4 bar cut short before the box and after it, its bar line at 6/4 kept.
    CHECK(a.meterOf(6).signatureAt(0) == core::TimeSignature{5, 8});
    CHECK(a.meterOf(6).signatureAt(to) == core::TimeSignature{1, 4});
    CHECK(barLine(6, 6 * q));
    CHECK(a.meterOf(6).signatureAt(6 * q) == core::TimeSignature{3, 4});
    CHECK(barLine(6, 9 * q));
    CHECK(a.meterOf(7).signatureAt(to) == core::TimeSignature{5, 8});
    CHECK(barLine(7, q * 15 / 2));
}

TEST_CASE("following the song's meter takes a selection only of whole sections, and v across "
          "them sets every track following")
{
    Arranging a;
    const auto& song = a.document.song();
    const auto conductor = song.meter();
    const auto ostinato = song.tracks()[6]->id();
    const auto clave = song.tracks()[7]->id();
    const auto own = [&](core::TrackId id, std::size_t section)
    {
        const auto* content = a.document.song().sections()[section]->content(id);
        return content != nullptr && content->meter.has_value();
    };
    REQUIRE(own(ostinato, 0));
    REQUIRE(own(clave, 0));

    // Part of the Intro, in a box or across every track, refused, nothing changed.
    a.type(U"6j");
    a.press(Key::typed(U'v', kCtrl));
    a.type(U"j,sf");
    CHECK(a.ws.message() == "A track follows the song's meter for whole sections: select "
                            "whole sections, or none for the cursor's");
    CHECK(own(ostinato, 0));
    a.press(Key::of(NamedKey::Escape));
    a.type(U"vl,sf");
    CHECK(a.ws.message().starts_with("A track follows the song's meter for whole sections"));
    CHECK(own(clave, 0));
    a.press(Key::of(NamedKey::Escape));

    // The Intro whole, in a box over the Clave: only it.
    a.press(Key::typed(U'v', kCtrl));
    a.type(U",Ss,sf");
    CHECK(a.ws.message() == "Clave follows the song's meter in Intro");
    CHECK(!own(clave, 0));
    CHECK(own(ostinato, 0));
    CHECK(a.meterOf(7) != conductor); // its own still in later sections

    // The Intro whole across every track, on the strip: every track with its own there.
    a.type(U"gsv,sf");
    CHECK(a.ws.message() == "Ostinato follows the song's meter in Intro");
    CHECK(!own(ostinato, 0));
    a.type(U"v,sf");
    CHECK(a.ws.message() == "Every track already follows the song's meter in Intro");
    a.type(U"uu");
    CHECK(own(ostinato, 0));
    CHECK(own(clave, 0));
}

TEST_CASE("a track's bars are tinted where it has a meter of its own, for whole sections, and "
          "the leader then T and b turns it off")
{
    Arranging a;
    const int h = kCell.height;
    const int tracksTop = ArrangePage::kRulerRows * h;
    // The rows tinted, by their tops in the timeline.
    const auto tinted = [&]
    {
        std::vector<int> rows;
        for (const auto& region : a.ws.frame())
            for (const auto& shape : region.under)
                if (shape.role == Role::OwnMeter)
                    rows.push_back((shape.rect.y - tracksTop) / h);
        std::ranges::sort(rows);
        rows.erase(std::unique(rows.begin(), rows.end()), rows.end());
        return rows;
    };
    CHECK(tinted() == std::vector<int>{6, 7}); // the Ostinato and the Clave

    // The Drums rebarred for a bar: its whole Intro, as it won't follow the song's there.
    const auto q = a.document.song().ppqn().quarter();
    a.document.edit("Rebar", {}, [&](core::Song& song)
                    { song.setMeter(song.tracks()[0]->id(), 4 * q, 8 * q, {3, 4}); });
    a.ws.refresh();
    CHECK(tinted() == std::vector<int>{0, 6, 7});
    // As wide as the Clave's there, which is its own for the whole song.
    std::vector<int> widths;
    for (const auto& region : a.ws.frame())
        for (const auto& shape : region.under)
            if (shape.role == Role::OwnMeter && shape.rect.x == 0 &&
                (shape.rect.y == tracksTop || shape.rect.y == tracksTop + 7 * h))
                widths.push_back(shape.rect.width);
    REQUIRE(widths.size() == 2);
    CHECK(widths[0] == widths[1]);

    // Its view bar says so, and the Bass's doesn't.
    CHECK(contains(a.barText(), U"Meter: 4/4 own"));
    a.type(U"j");
    CHECK(contains(a.barText(), U"Meter: 4/4"));
    CHECK(!contains(a.barText(), U" own"));

    a.type(U",Tb");
    CHECK(tinted().empty());
    CHECK(a.ws.message() == "Bars in a track's own meter not tinted");
    a.type(U",Tb");
    CHECK(tinted() == std::vector<int>{0, 6, 7});
}

TEST_CASE("the leader then t and a adds a track after the cursor's, named Track and a number, "
          "on the lowest channel free and its port, asking for its name")
{
    Arranging a;
    a.ws.setLineHandler([&](const std::string& line) { a.registry.runLine(line); });
    const auto& song = a.document.song();
    const auto before = song.tracks().size();
    a.document.edit(
        "Port", {}, [&](core::Song& s)
        { s.updateTrack(s.tracks()[1]->id(), [](core::Track& track) { track.port = "Synth"; }); });
    a.ws.refresh();
    a.type(U"j,ta"); // after the Bass
    CHECK(a.ws.commandLine().text() == U"track-rename Track 1");
    a.press(Key::of(NamedKey::Enter)); // kept
    REQUIRE(song.tracks().size() == before + 1);
    const auto& added = *song.tracks()[2];
    CHECK(added.name == "Track 1");
    CHECK(added.channel == 11); // 1 to 10 used
    CHECK(added.port == "Synth");
    CHECK(a.ws.arrangement().page().track() == 2);
    a.type(U"u");
    CHECK(song.tracks().size() == before);

    // Several before it, counting on; or one named, with no question.
    CHECK(a.ws.arrangement().page().track() == 1); // back on the Bass
    a.type(U"3,ti");
    CHECK(a.ws.message() == "Added 3 tracks before Bass");
    CHECK(song.tracks()[1]->name == "Track 1");
    CHECK(song.tracks()[3]->name == "Track 3");
    CHECK(song.tracks()[3]->channel == 13);
    CHECK(a.registry.runLine("track-add Keys").message == "Added Keys after Track 1");
    CHECK(song.tracks()[2]->name == "Keys");
}

TEST_CASE("the leader then t and d deletes the cursor's track, or those V or Ctrl-v selects, "
          "and t and r renames it")
{
    Arranging a;
    a.ws.setLineHandler([&](const std::string& line) { a.registry.runLine(line); });
    const auto& song = a.document.song();
    const auto before = song.tracks().size();
    a.type(U"j,td");
    CHECK(a.ws.message() == "Deleted Bass");
    CHECK(song.tracks().size() == before - 1);
    CHECK(song.tracks()[1]->name == "Piano"); // the cursor on the track after it
    CHECK(a.ws.arrangement().page().track() == 1);
    REQUIRE(a.ws.registerArea().wholeTracks.size() == 1);
    CHECK(a.ws.registerArea().wholeTracks[0].settings.name == "Bass");
    a.type(U"u");
    CHECK(song.tracks()[1]->name == "Bass");

    // A v range is time across every track, so refused; V rows are tracks.
    Arranging b;
    b.type(U"jvj,td");
    CHECK(b.ws.message().starts_with("v selects time across every track"));
    CHECK(b.document.song().tracks().size() == before);
    b.press(Key::of(NamedKey::Escape));
    b.type(U"kVj,td");
    CHECK(b.ws.message() == "Deleted Bass, Piano");
    CHECK(b.document.song().tracks().size() == before - 2);

    Arranging c;
    c.ws.setLineHandler([&](const std::string& line) { c.registry.runLine(line); });
    c.type(U"jj,tr");
    CHECK(c.ws.commandLine().text() == U"track-rename Piano");
    c.press(Key::of(NamedKey::Escape));
    CHECK(c.registry.runLine("track-rename Keys").message == "Renamed Piano to Keys");
    CHECK(c.document.song().tracks()[2]->name == "Keys");
}

TEST_CASE("the arrangement shows Mute, Solo and Arm beside the track names")
{
    Arranging a;
    const auto badge = [&](std::u32string_view letter)
    {
        const auto frame = a.ws.frame();
        const auto headers = std::ranges::find_if(
            frame,
            [](const Region& region)
            {
                return std::ranges::any_of(region.text, [](const TextRun& run)
                                           { return run.text.starts_with(U"Trk Name"); });
            });
        REQUIRE(headers != frame.end());
        const int y =
            (ArrangePage::kRulerRows + static_cast<int>(a.page().track() - a.page().topTrack())) *
            kCell.height;
        const auto run =
            std::ranges::find_if(headers->text, [&](const TextRun& candidate)
                                 { return candidate.y == y && candidate.text == letter; });
        REQUIRE(run != headers->text.end());
        // After the name, before the line and the bars.
        CHECK(run->x >= (4 + ArrangePage::kNameColumns) * kCell.width);
        CHECK(run->x + 3 * kCell.width < a.page().headerColumns() * kCell.width);
        return run->style.foreground;
    };
    CHECK(badge(U" M ") == Role::Dim);
    CHECK(badge(U" S ") == Role::Dim);
    a.type(U"M");
    CHECK(badge(U" M ") == Role::ToggleText);
    a.type(U"S");
    CHECK(badge(U" S ") == Role::ToggleText);
    a.type(U"MS");
    CHECK(badge(U" M ") == Role::Dim);
    CHECK(badge(U" S ") == Role::Dim);
    // Several, chosen by V, follow the cursor's track; a v range, across every track, chooses
    // none for the leader then t and m (M mutes the events in it).
    a.type(U"Vj");
    a.type(U"M");
    CHECK(a.ws.message() == "Mute on: " + a.document.song().tracks()[a.page().track() - 1]->name +
                                ", " + a.document.song().tracks()[a.page().track()]->name);
    CHECK(badge(U" M ") == Role::ToggleText);
    CHECK(a.document.song().tracks()[a.page().track() - 1]->mute);
    a.type(U"v,tm");
    CHECK(a.ws.message().starts_with("v selects time across every track"));
    a.press(Key::of(NamedKey::Escape));

    // Names keep their width, the column widening for the buttons, K's among them, as the demo's
    // tracks have takes.
    CHECK(a.page().headerColumns() == 4 + ArrangePage::kNameColumns + 2 + 4 * 4);
}
