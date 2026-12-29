// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>
#include <modal/ui/key_notation.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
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

// Twelve bars of 4/4 and three tracks, each with a note at the start of every bar: Bass at C2,
// Keys at C4 and Lead at C6; in the piano roll, on Bass, in a window with room for three panes.
struct Panes
{
    explicit Panes(core::Ppqn ppqn = core::kPpqn, int rows = 60)
        : ppqn(ppqn)
        , document{song(ppqn)}
    {
        registry.add(windowCommands());
        ws.resize(120 * kCell.width, rows * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        keys("gr");
    }

    static core::Song song(core::Ppqn ppqn)
    {
        core::Song song{ppqn};
        for (const auto& [name, pitch] : {std::pair{"Bass", 36}, {"Keys", 60}, {"Lead", 84}})
            song.updateEvents(song.addTrack(name),
                              [&](core::EventList& events)
                              {
                                  for (int bar = 0; bar < 12; ++bar)
                                      events.insert({bar * 4 * ppqn.quarter(),
                                                     core::Note{static_cast<std::uint8_t>(pitch),
                                                                80, ppqn.quarter()}});
                              });
        song.fitToContent();
        return song;
    }

    // Keys as the config writes them.
    void keys(std::string_view text)
    {
        const auto parsed = parseKeys(text);
        REQUIRE(std::holds_alternative<std::vector<Key>>(parsed));
        for (const auto& key : std::get<std::vector<Key>>(parsed))
            ws.handle(key, 0);
    }

    core::Tick bar(std::int64_t n) const { return 4 * (n - 1) * ppqn.quarter(); }
    const PianoRollView& view() const { return ws.pianoRoll(); }
    std::size_t count() { return ws.pianoRolls().all().size(); }
    std::size_t focus() { return ws.pianoRolls().focus(); }
    // The panes' tracks, counting from 1, from the top.
    std::vector<std::size_t> tracks()
    {
        ws.frame(); // which brings those without the focus up to date
        std::vector<std::size_t> shown;
        for (const auto& pane : ws.pianoRolls().all())
            shown.push_back(pane->track() + 1);
        return shown;
    }
    // Where the title of each pane showing is, down the window, from the top.
    std::vector<int> titles()
    {
        std::vector<int> tops;
        for (const auto& region : ws.frame())
            if (region.background == Role::Bar && region.bounds.x == 0 && !region.text.empty() &&
                region.text.front().text.starts_with(U" ") &&
                (region.text.front().text.ends_with(U"Bass ") ||
                 region.text.front().text.ends_with(U"Keys ") ||
                 region.text.front().text.ends_with(U"Lead ")))
                tops.push_back(region.bounds.y);
        std::ranges::sort(tops);
        return tops;
    }
    // All the window's text.
    std::u32string text() const
    {
        std::u32string all;
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                all += run.text + U"\n";
        return all;
    }
    // Bass, Keys and Lead in three panes, the last with the focus.
    void three() { keys("<C-w>s<C-PageDown><C-w>s<C-PageDown>"); }

    core::Ppqn ppqn;
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

using Tracks = std::vector<std::size_t>;

} // namespace

TEST_CASE("Ctrl-w s splits the piano roll's pane, the new one below on the same track")
{
    Panes p{GENERATE(core::kPpqn, core::Ppqn{96})};
    p.keys("5Gjj");
    const auto pitch = p.view().pitch();
    const auto version = p.document.version();
    p.keys("<C-w>s");
    CHECK(p.count() == 2);
    CHECK(p.focus() == 1);
    CHECK(p.view().time() == p.bar(5));
    CHECK(p.view().pitch() == pitch);
    CHECK(p.tracks() == Tracks{1, 1});

    // Each with a track and pitch of its own, at the one time and page.
    p.keys("<C-PageDown>");
    CHECK(p.tracks() == Tracks{1, 2});
    CHECK(p.view().pitch() == 60);
    p.keys("9G");
    const auto from = p.view().pageFrom();
    p.keys("<C-w>k");
    CHECK(p.focus() == 0);
    CHECK(p.view().track() == 0);
    CHECK(p.view().pitch() == pitch);
    CHECK(p.view().time() == p.bar(9));
    CHECK(p.view().pageFrom() == from);

    // The new one goes straight below the one split, over those already there.
    p.keys("<C-w>s");
    CHECK(p.tracks() == Tracks{1, 1, 2});
    CHECK(p.focus() == 1);
    CHECK(p.document.version() == version);
}

TEST_CASE("the piano roll's panes are gone between, round and closed by Ctrl-w's keys and , w's")
{
    Panes p;
    const auto prefix = GENERATE(std::string{"<C-w>"}, std::string{",w"});
    const auto pane = [&](std::string_view key) { p.keys(prefix + std::string{key}); };
    pane("s");
    p.keys("<C-PageDown>");
    pane("s");
    p.keys("<C-PageDown>");
    REQUIRE(p.tracks() == Tracks{1, 2, 3});

    pane("j");
    CHECK(p.focus() == 2);
    CHECK(p.ws.message() == "This is the bottom pane");
    pane("k");
    CHECK(p.focus() == 1);
    p.keys("5" + prefix + "k"); // as far as there are
    CHECK(p.focus() == 0);
    pane("k");
    CHECK(p.ws.message() == "This is the top pane");
    pane("<Down>");
    CHECK(p.focus() == 1);
    pane("<Up>");
    CHECK(p.focus() == 0);
    pane("w");
    pane("w");
    CHECK(p.focus() == 2);
    pane("w");
    CHECK(p.focus() == 0);
    p.keys("<C-S-`>");
    CHECK(p.focus() == 2);
    p.keys("<C-`>");
    CHECK(p.focus() == 0);

    // Closed, the one above takes the focus, or from the top the one below.
    pane("c");
    CHECK(p.tracks() == Tracks{2, 3});
    CHECK(p.focus() == 0);
    pane("j");
    pane("0");
    CHECK(p.tracks() == Tracks{2});
    pane("c");
    CHECK(p.count() == 1);
    CHECK(p.ws.message().starts_with("There's only one pane"));
    pane("s");
    pane("s");
    pane("k");
    pane("1");
    CHECK(p.count() == 1);
    CHECK(p.view().track() == 1);
}

TEST_CASE("the piano roll's panes each have at least twelve rows")
{
    Panes p{core::kPpqn, 30};
    p.keys("<C-w>s");
    CHECK(p.count() == 1);
    CHECK(p.ws.message() == "No room for another pane: each needs 12 rows");
    p.ws.resize(120 * kCell.width, 60 * kCell.height, kCell);
    for (int i = 0; i < 9; ++i)
        p.keys("<C-w>s");
    CHECK(p.count() > 1);
    CHECK(p.ws.message() == "No room for another pane: each needs 12 rows");

    // A window made too short for them still draws.
    for (const int rows : {30, 12, 5, 1})
    {
        p.ws.resize(120 * kCell.width, rows * kCell.height, kCell);
        CHECK_FALSE(p.ws.frame().empty());
        p.keys("<C-`>");
    }
}

TEST_CASE("the piano roll's panes keep their page and zoom together, whatever their meters")
{
    Panes p{GENERATE(core::kPpqn, core::Ppqn{96})};
    p.document.edit("Meter", {}, [&](core::Song& song)
                    { song.setMeter(song.tracks()[1]->id(), 0, p.bar(13), {3, 4}); });
    p.ws.refresh();
    p.keys("<C-w>s");
    p.keys("zo5G");
    const auto from = p.view().pageFrom();
    const auto to = p.view().pageTo();
    // Another track in the pane, or another pane, leaves them where they are.
    p.keys("<C-PageDown>");
    CHECK(p.view().pageFrom() == from);
    CHECK(p.view().pageTo() == to);
    p.keys("<C-w>k");
    CHECK(p.view().pageFrom() == from);
    CHECK(p.view().pageTo() == to);
    p.keys("<C-w>j");
    CHECK(p.view().pageFrom() == from);
    CHECK(p.view().pageTo() == to);
}

TEST_CASE("the piano roll's panes keep their tracks as others are moved and deleted")
{
    Panes p;
    p.three();
    p.keys("<C-w>1<C-w>s<C-w>k<C-PageUp><C-w>j"); // Keys above Lead
    REQUIRE(p.tracks() == Tracks{2, 3});
    const auto keys = p.document.song().tracks()[1]->id();
    p.document.edit("Move", {}, [](core::Song& song) { song.moveTracks(0, 1, 2); });
    p.ws.pianoRoll().refresh(); // as a view does after its own edits, the others catching up
    CHECK(p.tracks() == Tracks{1, 2});
    p.document.undo();
    p.ws.pianoRoll().refresh();
    CHECK(p.tracks() == Tracks{2, 3});
    p.document.edit("Delete", {},
                    [](core::Song& song) { song.removeTrack(song.tracks()[0]->id()); });
    p.ws.pianoRoll().refresh();
    CHECK(p.tracks() == Tracks{1, 2});
    p.keys("<C-w>k");
    CHECK(p.view().cursor().track == keys);
}

TEST_CASE("the piano roll's panes stay through visits to other views, whose keys aren't theirs")
{
    Panes p;
    p.three();
    p.keys("ga");
    p.keys("<C-w>s");
    CHECK(p.count() == 3);
    CHECK(p.ws.message() == "Pane split is for the piano roll");
    p.keys("gr");
    CHECK(p.count() == 3);
    CHECK(p.focus() == 2);
}

TEST_CASE("a Visual selection waits in its own pane while another has the focus")
{
    Panes p{GENERATE(core::kPpqn, core::Ppqn{96})};
    p.keys("<C-w>s<C-PageDown><C-w>k");
    p.keys("3Gv5G");
    const auto span = p.view().selectionSpan();
    REQUIRE(span);
    CHECK(span->first == p.bar(3));
    REQUIRE(p.ws.mode() == Mode::Visual);

    // Elsewhere there's none, and commands act on the pane with the focus alone.
    p.keys("<C-w>j");
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK_FALSE(p.view().selectionSpan());
    CHECK(p.view().time() == p.bar(5));
    p.keys("x");
    CHECK(p.document.song().events(p.document.song().tracks()[0]->id()).size() == 12);
    CHECK(p.document.song().events(p.document.song().tracks()[1]->id()).size() == 11);

    // Come back to from another page, it's as it was, the page turning to its end.
    p.keys("12G<C-w>k");
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.view().selectionSpan() == span);
    CHECK(p.view().time() == p.bar(5));
    CHECK(p.view().pageFrom() <= p.bar(5));
    CHECK(p.view().pageTo() > p.bar(5));
    p.keys("d");
    CHECK(p.document.song().events(p.document.song().tracks()[0]->id()).size() == 9);
    CHECK(p.ws.mode() == Mode::Normal);
}

TEST_CASE("each piano-roll pane has a Visual selection of its own, on the same track too")
{
    Panes p;
    p.keys("3Gv");
    const auto first = p.view().selectionSpan();
    REQUIRE(first);
    p.keys("<C-w>s");
    CHECK(p.ws.mode() == Mode::Normal);
    p.keys("7GV");
    const auto second = p.view().selectionSpan(); // the page, V taking whole rows
    REQUIRE(second);
    REQUIRE(second != first);
    p.keys("<C-w>w");
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.view().selectionSpan() == first);
    p.keys("<C-w>w");
    CHECK(p.view().selectionSpan() == second);

    // Closing the others leaves this one's going; closing its own pane ends it, gv going back.
    p.keys("<C-w>1");
    CHECK(p.ws.mode() == Mode::Visual);
    p.keys("<Esc><C-w>s3Gv<C-w>c");
    CHECK(p.count() == 1);
    CHECK(p.ws.mode() == Mode::Normal);
    p.keys("gv");
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.view().selectionSpan() == first);
}

TEST_CASE("a selection waiting in a pane stays over its time and pitches when its notes change")
{
    Panes p;
    // An object's, over bar 3, whose note the other pane on the track moves to bar 4's end.
    p.keys("<C-w>s<C-w>k3Gvib");
    const auto span = p.view().selectionSpan();
    REQUIRE(span);
    p.keys("<C-w>j3Gx<C-w>k");
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.view().selectionSpan() == span);
    p.keys("<C-w>j2Gx<C-w>k");
    CHECK(p.view().selectionSpan() == span);

    // Deleting its track ends it.
    p.keys("<C-w>j<C-PageDown>");
    p.document.edit("Delete", {},
                    [](core::Song& song) { song.removeTrack(song.tracks()[0]->id()); });
    p.ws.refresh();
    p.keys("<C-w>k");
    CHECK(p.ws.mode() == Mode::Normal);
}

TEST_CASE("undo goes to a pane showing the track changed, or else changes the focused one's")
{
    Panes p{GENERATE(core::kPpqn, core::Ppqn{96})};
    p.keys("<C-w>s<C-PageDown>"); // Bass above Keys
    p.keys("3Gx<C-w>k5Gx");
    REQUIRE(p.focus() == 0);
    p.keys("u");
    CHECK(p.focus() == 0);
    p.keys("u");
    CHECK(p.focus() == 1);
    CHECK(p.view().time() == p.bar(3));
    CHECK(p.tracks() == Tracks{1, 2});
    p.keys("<C-r><C-r>");
    CHECK(p.focus() == 0);
    CHECK(p.view().time() == p.bar(5));

    // Shown by the focused pane as well as another, it's the focused one's.
    p.keys("<C-w>j<C-PageUp>u");
    CHECK(p.focus() == 1);
    // By none, the focused one changes track.
    p.keys("<C-PageDown><C-PageDown><C-w>k<C-PageUp>");
    REQUIRE(p.tracks() == Tracks{3, 3});
    p.keys("u");
    CHECK(p.tracks() == Tracks{2, 3});
}

TEST_CASE("jumps and marks go to a pane showing their track")
{
    Panes p;
    p.keys("<C-w>s<C-PageDown>"); // Bass above Keys
    p.keys("3Gma<C-w>k9G");
    p.keys("'a");
    CHECK(p.focus() == 1);
    CHECK(p.view().time() == p.bar(3));
    p.keys("<C-o>");
    CHECK(p.focus() == 0);
    CHECK(p.view().time() == p.bar(9));
    p.keys("<C-i>");
    CHECK(p.focus() == 1);
    CHECK(p.view().time() == p.bar(3));
    CHECK(p.tracks() == Tracks{1, 2});
}

TEST_CASE("coming to the piano roll goes to a pane showing the track")
{
    Panes p;
    p.keys("<C-w>s<C-PageDown>"); // Bass above Keys
    p.keys("gak");
    p.keys("gr");
    CHECK(p.focus() == 0);
    p.keys("gajj<Enter>"); // Lead, which neither shows
    CHECK(p.focus() == 0);
    CHECK(p.tracks() == Tracks{3, 2});
}

TEST_CASE("a selection waiting in a pane undo or a jump goes to ends, gv selecting it again")
{
    Panes p;
    p.keys("5Gma3Gv4G");
    const auto span = p.view().selectionSpan();
    REQUIRE(span);
    p.keys("<C-w>s<C-PageDown>'a");
    CHECK(p.focus() == 0);
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(p.view().time() == p.bar(5));
    p.keys("<C-w>jgv");
    CHECK(p.focus() == 0);
    CHECK(p.ws.mode() == Mode::Visual);
    CHECK(p.view().selectionSpan() == span);
    CHECK(p.tracks() == Tracks{1, 2});
}

TEST_CASE("the piano roll's panes are made taller, shorter and even, none under twelve rows")
{
    Panes p{core::kPpqn, 70};
    const auto prefix = GENERATE(std::string{"<C-w>"}, std::string{",w"});
    const auto pane = [&](std::string_view key) { p.keys(prefix + std::string{key}); };
    p.three();
    const auto even = p.titles();
    REQUIRE(even.size() == 3);
    const int row = kCell.height;

    // From the pane below, the bottom one's from above.
    pane("k");
    pane("+");
    CHECK(p.titles() == std::vector{even[0], even[1], even[2] + 3 * row});
    pane("-");
    CHECK(p.titles() == even);
    pane("="); // + without Shift
    CHECK(p.titles() == std::vector{even[0], even[1], even[2] + 3 * row});
    pane("-");
    pane("j");
    p.keys("1" + prefix + "+");
    CHECK(p.titles() == std::vector{even[0], even[1], even[2] - 3 * row});

    // As far as the others have rows to give, then refused.
    p.keys("99" + prefix + "+");
    const auto most = p.titles();
    CHECK(most[1] - most[0] == 12 * row);
    CHECK(most[2] - most[1] == 12 * row);
    pane("+");
    CHECK(p.ws.message() == "No taller: each other pane needs 12 rows");
    CHECK(p.titles() == most);
    p.keys("99" + prefix + "-");
    pane("-");
    CHECK(p.ws.message() == "No shorter: a pane needs 12 rows");

    // A window made shorter and taller again leaves them as they were set.
    const auto set = p.titles();
    p.ws.resize(120 * kCell.width, 60 * row, kCell);
    CHECK(p.titles().size() == 3);
    p.ws.resize(120 * kCell.width, 70 * row, kCell);
    CHECK(p.titles() == set);
    pane("e");
    CHECK(p.titles() == even);
    CHECK(p.focus() == 2);
}

TEST_CASE("a window too short for the piano roll's panes hides some, never the focused one")
{
    Panes p;
    p.three();
    REQUIRE(p.titles().size() == 3);
    const auto shown = [&](int rows)
    {
        p.ws.resize(120 * kCell.width, rows * kCell.height, kCell);
        return p.titles().size();
    };
    CHECK(shown(40) == 2);
    CHECK(p.text().find(U"Pane 3 of 3") != std::u32string::npos);
    CHECK(p.text().find(U"1  Bass") == std::u32string::npos);
    // Going to one that's hidden brings it in.
    p.keys("<C-w>k<C-w>k");
    CHECK(p.focus() == 0);
    CHECK(p.titles().size() == 2);
    CHECK(p.text().find(U"1  Bass") != std::u32string::npos);
    CHECK(p.text().find(U"3  Lead") == std::u32string::npos);
    p.keys("<C-w>+");
    CHECK(p.ws.message().starts_with("The window's too short for every pane"));
    CHECK(shown(25) == 1);
    CHECK(p.text().find(U"Pane 1 of 3") != std::u32string::npos);
    CHECK(shown(60) == 3);
    CHECK(p.text().find(U"Pane 1") == std::u32string::npos);
    CHECK(p.tracks() == Tracks{1, 2, 3});
}
