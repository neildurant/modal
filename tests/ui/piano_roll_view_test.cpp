// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/demo_song.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/key_notation.hpp>
#include <modal/ui/settings.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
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

// Ticks for a note value at a resolution.
struct Ticks
{
    core::Ppqn ppqn;

    core::Tick quarters(core::Tick n) const { return n * ppqn.quarter(); }
    core::Tick bar(std::int64_t n) const { return quarters(4 * (n - 1)); } // in 4/4
    core::Tick sixteenth() const { return ppqn.quarter() / 4; }
};

// A song of 12 bars in 4/4 and two sections, Section 1 of bars 1–2 and Verse of bars 3–12,
// and two tracks: a bass with a chord at the start (G1 then E1, as added), an A2 in bar 2,
// a C2 just after bar 5's start and an A1 in bar 12; and a lead with no notes.
core::Song bassAndLead(core::Ppqn ppqn)
{
    const Ticks t{ppqn};
    core::Song song{ppqn};
    const auto bass = song.addTrack("Bass");
    song.addTrack("Lead");
    song.updateEvents(bass,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{31, 80, t.quarters(1) / 2}});
                          events.insert({0, core::Note{28, 96, t.quarters(1) / 2}});
                          events.insert({t.bar(2), core::Note{45, 50, t.quarters(1)}});
                          events.insert({t.bar(5) + 7, core::Note{36, 100, t.sixteenth()}});
                          events.insert({t.bar(12), core::Note{33, 70, t.quarters(4)}});
                      });
    song.splitSection(t.bar(3), "Verse");
    song.fitToContent();
    return song;
}

// The song in a workspace of 120 by 30 cells, opened in the piano roll from the arrangement.
struct Rolling
{
    explicit Rolling(core::Ppqn ppqn = core::kPpqn)
        : t{ppqn}
        , document{bassAndLead(ppqn)}
    {
        registry.add(windowCommands());
        ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
        ws.show(ViewKind::Arrangement);
        type(U"gr");
    }

    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            ws.handle(Key::typed(key), 0);
        }
    }
    void press(const Key& key) { ws.handle(key, 0); }

    const PianoRollView& view() const { return ws.pianoRoll(); }

    // The status line's text.
    std::u32string statusText() const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (const auto& run : frame.back().text)
        {
            text += run.text;
        }
        return text;
    }

    // The inspector's text, row by row, a | between rows, its runs in order across.
    std::u32string inspectorRows() const
    {
        const auto frame = ws.frame();
        std::vector<TextRun> runs;
        for (const auto& region : frame)
        {
            if (region.background == Role::Panel)
            {
                runs.insert(runs.end(), region.text.begin(), region.text.end());
            }
        }
        std::ranges::sort(runs, [](const TextRun& a, const TextRun& b)
                          { return a.y != b.y ? a.y < b.y : a.x < b.x; });
        std::u32string text;
        for (std::size_t i = 0; i < runs.size(); ++i)
        {
            text += (i > 0 && runs[i].y != runs[i - 1].y ? U"|" : U" ") + runs[i].text;
        }
        return text;
    }

    // The view's bar in a window wide enough for all of it, which 120 cells isn't.
    std::u32string barText()
    {
        ws.resize(240 * kCell.width, 30 * kCell.height, kCell);
        std::u32string text; // the bar's colour, but not the status line, the last
        const auto frame = ws.frame();
        for (std::size_t r = 0; r + 1 < frame.size(); ++r)
            if (frame[r].background == Role::Bar)
                for (const auto& run : frame[r].text)
                    text += run.text + U" ";
        ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
        return text;
    }

    // The text of the regions on a background, such as the inspector's panel.
    std::u32string textOn(Role background) const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (const auto& region : frame)
        {
            if (region.background == background)
            {
                for (const auto& run : region.text)
                {
                    text += run.text + U" ";
                }
            }
        }
        return text;
    }
    std::u32string status() const
    {
        std::u32string text;
        const auto frame = ws.frame();
        for (const auto& run : frame.back().text)
        {
            text += run.text;
        }
        return text;
    }

    Ticks t;
    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

bool contains(const std::u32string& text, std::u32string_view part)
{
    return text.find(part) != std::u32string::npos;
}

} // namespace

TEST_CASE("the piano roll opens on the track at the cursor, centred on its notes")
{
    Rolling r;
    REQUIRE(r.ws.shown() == ViewKind::PianoRoll);
    CHECK(r.view().track() == 0);
    CHECK(r.view().time() == 0);
    CHECK(r.view().pitch() == 36); // the middle of E1 to A2
    // Centred: as many rows above the cursor's pitch as below, give or take one.
    const int above = r.view().topPitch() - r.view().pitch();
    CHECK(std::abs(above - r.view().noteRows() / 2) <= 1);
    // Four bars, from the section's first, running on into the next section.
    CHECK(r.view().page() ==
          PianoRollView::Page{
              .firstBar = 1, .lastBar = 4, .start = 0, .end = r.t.bar(5), .section = 0});
    CHECK(contains(r.textOn(Role::Bar), U"Bass"));
    CHECK(contains(r.barText(), U"1–4"));
    // Where the cursor is, in the bar above; its pitch in the inspector.
    // Right-aligned to the song's widest, as the counter is.
    CHECK(contains(r.textOn(Role::Bar), U"Position:"));
    CHECK(contains(r.textOn(Role::Bar), U"1:1:000"));
    CHECK(contains(r.textOn(Role::Bar), U"Time:"));
    CHECK(contains(r.textOn(Role::Bar), U"0:00.000"));
    CHECK_FALSE(contains(r.status(), U"C2"));
}

TEST_CASE("Enter on a bar in the arrangement opens it in the piano roll, at its start")
{
    Rolling r;
    r.type(U"ga");
    REQUIRE(r.ws.shown() == ViewKind::Arrangement);
    r.type(U"llll"); // bar 5
    r.press(Key::of(NamedKey::Enter));
    REQUIRE(r.ws.shown() == ViewKind::PianoRoll);
    CHECK(r.view().time() == r.t.bar(5));
    CHECK(r.view().page().firstBar == 3); // pages restart at the section
    CHECK(r.view().page().lastBar == 6);
    CHECK(contains(r.textOn(Role::Bar), U"Verse"));
}

TEST_CASE("the piano roll's time motions go by the grid and bars")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.type(U"l");
    CHECK(r.view().time() == t.sixteenth());
    r.type(U"4l");
    CHECK(r.view().time() == 5 * t.sixteenth());
    r.type(U"h");
    CHECK(r.view().time() == t.quarters(1));
    r.type(U"4l");
    CHECK(r.view().time() == t.quarters(2));
    r.type(U"$");
    CHECK(r.view().time() == t.bar(2) - t.sixteenth());
    r.type(U"0");
    CHECK(r.view().time() == 0);
    r.type(U"}l");
    CHECK(r.view().time() == t.bar(2) + t.sixteenth());
    r.type(U"]b");
    CHECK(r.view().time() == t.bar(3));
    r.type(U"G");
    CHECK(r.view().time() == t.bar(13) - t.sixteenth());
    r.type(U"l"); // the end: no further
    CHECK(r.view().time() == t.bar(13) - t.sixteenth());
    r.type(U"gg");
    CHECK(r.view().time() == 0);
    r.type(U"7G");
    CHECK(r.view().time() == t.bar(7));
    r.type(U"[s");
    CHECK(r.view().time() == t.bar(3));

    // From off the grid, the grid steps either side first.
    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab)); // C2, 7 ticks into bar 5
    REQUIRE(r.view().time() == t.bar(5) + 7);
    // On it, a sixteenth long, l goes off it to the first grid step at or after its end.
    r.type(U"l");
    CHECK(r.view().time() == t.bar(5) + 2 * t.sixteenth());
    r.press(Key::of(NamedKey::Tab));
    r.press(Key::of(NamedKey::Tab, kShift));
    r.type(U"h");
    CHECK(r.view().time() == t.bar(5));
}

TEST_CASE("the piano roll turns by its width as the cursor moves past an edge")
{
    Rolling r;
    const auto& t = r.t;
    r.type(U"3}"); // bar 4, still in view
    CHECK(r.view().page().start == 0);
    r.type(U"}");
    CHECK(r.view().page().start == t.bar(5));
    CHECK(r.view().page().end == t.bar(9));
    r.type(U"G"); // the song's last grid step, in bar 12
    CHECK(r.view().page().start == t.bar(9));
    r.type(U"gg");
    CHECK(r.view().page().start == 0);
}

TEST_CASE("zz centres the piano roll on the cursor in time, and turning keeps the view's place")
{
    Rolling r;
    const auto& t = r.t;
    r.type(U"5G4l"); // bar 5, beat 2
    r.type(U"zz");
    CHECK(r.view().page().start == t.bar(3) + t.quarters(1));
    CHECK(r.view().page().end == t.bar(7) + t.quarters(1));
    CHECK(r.view().page().firstBar == 3);
    CHECK(r.view().page().lastBar == 7);
    CHECK(contains(r.barText(), U"3–7"));
    r.type(U"2}"); // past the right edge: on by four bars, still at beat 2
    CHECK(r.view().page().start == t.bar(7) + t.quarters(1));
    r.type(U"3{"); // back past the left edge
    CHECK(r.view().page().start == t.bar(3) + t.quarters(1));

    // Near the end, the view may run past the song's end; never before its start.
    r.type(U"Gzz");
    CHECK(r.view().page().end > r.document.song().end());
    r.type(U"ggzz");
    CHECK(r.view().page().start == 0);
}

TEST_CASE("Ctrl with h, l, { and } scroll the piano roll with the cursor")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.type(U"5G"); // bar 5: the view is bars 5-8
    REQUIRE(r.view().page().start == t.bar(5));
    r.press(Key::typed(U'l', kCtrl));
    CHECK(r.view().time() == t.bar(5) + t.sixteenth());
    CHECK(r.view().page().start == t.bar(5) + t.sixteenth());
    r.press(Key::typed(U'h', kCtrl));
    r.press(Key::typed(U'h', kCtrl));
    CHECK(r.view().time() == t.bar(5) - t.sixteenth());
    CHECK(r.view().page().start == t.bar(5) - t.sixteenth());
    r.press(Key::typed(U'}', kCtrl));
    CHECK(r.view().time() == t.bar(6) - t.sixteenth());
    CHECK(r.view().page().start == t.bar(6) - t.sixteenth());
    r.ws.run("cursor-bar-previous-scroll", 2);
    CHECK(r.view().time() == t.bar(4) - t.sixteenth());
    CHECK(r.view().page().start == t.bar(4) - t.sixteenth());
    // As far back as bar 1 goes, the view moving as the cursor does.
    r.ws.run("cursor-bar-previous-scroll", 5);
    CHECK(r.view().time() == t.bar(1) + t.quarters(4) - t.sixteenth());
    CHECK(r.view().page().start == r.view().time());
    // At the start the view stops, and the cursor goes on.
    r.type(U"4l");
    r.ws.run("cursor-left-scroll", 16);
    CHECK(r.view().page().start == 0);
    CHECK(r.view().time() == 3 * t.sixteenth());
}

TEST_CASE("Ctrl-Shift-l and Ctrl-Shift-h scroll the piano roll by a page")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.type(U"5Gl"); // bar 5 and a step: the view is bars 5-8
    REQUIRE(r.view().page().start == t.bar(5));
    const auto across = [&] { return r.view().time() - r.view().page().start; };
    r.press(Key::typed(U'l', kCtrl | kShift));
    CHECK(r.view().time() == t.bar(9) + t.sixteenth());
    CHECK(r.view().page().start == t.bar(9));
    // Past the last step, only as far as it, the view moving as far.
    r.press(Key::of(NamedKey::Right, kCtrl | kShift));
    CHECK(r.view().time() < t.bar(13) + t.sixteenth());
    CHECK(r.view().time() > t.bar(9) + t.sixteenth());
    CHECK(across() == t.sixteenth());
    r.press(Key::typed(U'h', kCtrl | kShift));
    CHECK(across() == t.sixteenth());
    // At the start the view stops, and the cursor goes on.
    r.ws.run("scroll-page-left", 3);
    CHECK(r.view().page().start == 0);
    CHECK(r.view().time() == 0);
}

TEST_CASE("scrolling the piano roll in time keeps its scale over bars of another length")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.document.edit("3/4 from bar 7", {},
                    [&](core::Song& song)
                    {
                        song.updateMeter([&](core::MeterMap& meter)
                                         { meter.set(t.bar(7), core::TimeSignature{3, 4}); });
                    });
    const auto& m = r.document.song().meter();
    const auto length = [&] { return r.view().page().end - r.view().page().start; };
    const auto across = [&] { return r.view().time() - r.view().page().start; };
    r.type(U"5G"); // bars 5-8: two of 4/4, then two of 3/4
    REQUIRE(r.view().page().start == t.bar(5));
    REQUIRE(length() == t.quarters(14));
    r.press(Key::typed(U'l', kCtrl));
    r.press(Key::typed(U'}', kCtrl));
    CHECK(r.view().time() == t.bar(6) + t.sixteenth());
    CHECK(across() == 0); // still at the left edge
    CHECK(length() == t.quarters(14));
    r.ws.run("cursor-bar-next-scroll", 2); // into the 3/4 bars
    CHECK(r.view().time() == m.barStart(8) + t.sixteenth());
    CHECK(across() == 0); // still at the left edge
    CHECK(length() == t.quarters(14));

    // Turning goes on from the view's end, four bars wide again.
    const auto end = r.view().page().end;
    r.type(U"5}");
    CHECK(r.view().time() == m.barStart(13) + t.sixteenth());
    CHECK(r.view().page().start == end);
    CHECK(length() == t.quarters(12));
}

TEST_CASE("zooming the piano roll keeps the cursor in its place on screen")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.type(U"5G"); // bars 5-8 in view
    r.type(U"2}"); // the start of bar 7, halfway across
    r.type(U"zo"); // eight bars, bar 7 still halfway
    CHECK(r.view().pageBars() == 8);
    CHECK(r.view().page().firstBar == 3);
    CHECK(r.view().page().lastBar == 10);
    r.type(U"zi");
    CHECK(r.view().page().firstBar == 5);
    r.type(U"zi"); // two bars
    CHECK(r.view().page().firstBar == 6);
    CHECK(r.view().page().lastBar == 7);

    // z0 goes back to whole bars, the section's page holding the cursor.
    r.type(U"z0");
    CHECK(r.view().pageBars() == 4);
    CHECK(r.view().page().start == t.bar(7));

    // Off the bar lines too, zooming out and back in comes back to the same view.
    r.type(U"12l"); // beat 4, three quarters of sixteen across
    r.type(U"zo");
    CHECK(r.view().page().start == t.bar(7) - t.quarters(3));
    r.type(U"zozizi");
    CHECK(r.view().page().start == t.bar(7));

    // Near the start the view stops at bar 1; and the cursor always stays in view.
    r.type(U"gg8lzo");
    CHECK(r.view().page().start == 0);
    CHECK(r.view().time() == t.quarters(2));
    r.type(U"G4zi");
    CHECK(r.view().pageBars() == 1);
    CHECK(r.view().time() >= r.view().page().start);
    CHECK(r.view().time() < r.view().page().end);
}

namespace
{

// The runs on a row of the ruler above the notes, as x and text, in order.
std::vector<std::pair<int, std::u32string>> rulerRow(const Rolling& r, int row)
{
    const auto frame = r.ws.frame();
    std::vector<std::pair<int, std::u32string>> runs;
    for (const auto& region : frame)
    {
        if (region.bounds.height == PianoRollView::kRulerRows * kCell.height && region.bounds.x > 0)
        {
            for (const auto& run : region.text)
            {
                if (run.y == row * kCell.height)
                {
                    runs.emplace_back(region.bounds.x + run.x, run.text);
                }
            }
        }
    }
    std::ranges::sort(runs);
    return runs;
}

std::vector<std::u32string> texts(const std::vector<std::pair<int, std::u32string>>& runs)
{
    std::vector<std::u32string> result;
    for (const auto& run : runs)
    {
        result.push_back(run.second);
    }
    return result;
}

} // namespace

TEST_CASE("the piano roll's ruler names the sections and labels and numbers the bars")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    r.document.edit("Label", {}, [&](core::Song& song) { song.setLabel(t.bar(4), "Fill"); });
    using Texts = std::vector<std::u32string>;
    // Bars 1-4: Section 1, then the Verse from bar 3, with the label in it.
    CHECK(texts(rulerRow(r, 0)) == Texts{U"Section 1", U"Verse", U"Fill"});
    CHECK(texts(rulerRow(r, 2)) == Texts{U"1", U"2", U"3", U"4"});
    // The section's start a line down through the notes, stronger than the label's.
    std::vector<std::uint8_t> lines;
    const auto frame = r.ws.frame();
    for (const auto& region : frame)
    {
        if (region.bounds.y > 0 && region.bounds.height > 10 * kCell.height)
        {
            for (const auto& shape : region.under)
            {
                if (shape.role == Role::Label)
                {
                    lines.push_back(shape.alpha);
                }
            }
        }
    }
    REQUIRE(lines.size() == 2);
    CHECK(lines[0] > lines[1]);

    // Scrolled into the Verse, its name stays at the left edge.
    r.type(U"5G4l");
    r.press(Key::typed(U'l', kCtrl));
    const auto top = rulerRow(r, 0);
    REQUIRE(!top.empty());
    CHECK(top.front().second == U"Verse");
    CHECK(top.front().first < (PianoRollView::kKeyColumns + 1) * kCell.width);
    CHECK(texts(rulerRow(r, 2)) == Texts{U"6", U"7", U"8", U"9"});

    // A label at a section's start, after its name, in a plain face.
    r.type(U"gg");
    r.document.edit("Label", {}, [&](core::Song& song) { song.setLabel(t.bar(3), "Fill in"); });
    const auto named = rulerRow(r, 0);
    CHECK(texts(named) == Texts{U"Section 1", U"Verse", U" \u00B7 Fill in", U"Fill"});
}

TEST_CASE("the piano roll's ruler shows the track's meter at the left and where it changes")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    using Texts = std::vector<std::u32string>;
    // Bars 1-4, all in 4/4: the meter at the left only.
    CHECK(texts(rulerRow(r, 1)) == Texts{U"4/4"});

    // The Bass in 3/4 of its own from bar 3, two bars and a 2/4 remainder bar, after a mark
    // there, as the meter is for the whole bar.
    r.document.edit("Meter", {}, [&](core::Song& song)
                    { song.setMeter(song.tracks()[0]->id(), t.bar(3), t.bar(5), {3, 4}); });
    r.type(U"3Gma");
    const auto row = rulerRow(r, 1);
    REQUIRE(texts(row).size() >= 3);
    CHECK(texts(row)[0] == U"4/4");
    CHECK(texts(row)[1] == U"a");
    CHECK(texts(row)[2] == U"3/4");
    CHECK(row[1].first < row[2].first);

    // The view's bar says the meter is the track's own there.
    std::u32string all;
    for (const auto& region : r.ws.frame())
        for (const auto& run : region.text)
            all += run.text;
    CHECK(all.find(U"3/4 own") != std::u32string::npos);
}

TEST_CASE("a text sign goes after the signs at its place and their labels, or is a tick")
{
    const int w = kCell.width;
    const auto runs = [&](const Region& region)
    {
        std::vector<std::pair<int, std::u32string>> found;
        for (const auto& run : region.text)
            found.emplace_back(run.x, run.text);
        std::ranges::sort(found);
        return found;
    };
    using Runs = std::vector<std::pair<int, std::u32string>>;
    Region spaced;
    addRowSigns(spaced,
                {{0, 0, U'\0', Role::Dim, {}, true, U"3/4"},
                 {0, 0, U'◆', Role::EventSign, U"96"},
                 {10 * w, 0, U'k'}},
                kCell);
    CHECK(runs(spaced) == Runs{{0, U"◆"}, {w, U"96"}, {3 * w + w / 2, U"3/4"}, {10 * w, U"k"}});

    // With no room before the next sign, a tick, and the next where it was.
    Region crowded;
    addRowSigns(crowded,
                {{0, 0, U'\0', Role::Dim, {}, true, U"3/4"},
                 {0, 0, U'◆', Role::EventSign, U"96"},
                 {5 * w, 0, U'k'}},
                kCell);
    CHECK(runs(crowded) == Runs{{0, U"◆"}, {w, U"96"}, {5 * w, U"k"}});
    CHECK(std::ranges::any_of(crowded.under,
                              [](const Shape& shape) { return shape.role == Role::Dim; }));
}

TEST_CASE("the piano roll keeps its view when it's shown again, but Enter opens whole bars")
{
    Rolling r;
    r.type(U"5G4lzz");
    const auto scrolled = r.view().page().start;
    r.type(U"gagr");
    CHECK(r.view().page().start == scrolled);
    r.type(U"ga");
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.view().page().start == r.t.bar(3)); // the Verse's page holding bar 5
    // Coming back to a time outside the view starts again from whole bars too.
    r.type(U"zz");
    r.type(U"ga2Ggr");
    CHECK(r.view().page().start == 0);
}

TEST_CASE("the piano roll's cursor moves by semitones and octaves, keeping its pitch in view")
{
    Rolling r;
    r.type(U"k");
    CHECK(r.view().pitch() == 37);
    r.type(U"3j");
    CHECK(r.view().pitch() == 34);
    r.type(U"K");
    CHECK(r.view().pitch() == 46);
    r.type(U"2J");
    CHECK(r.view().pitch() == 22);
    r.type(U"20K");
    CHECK(r.view().pitch() == 127);
    CHECK(r.view().topPitch() == 127);
    r.type(U"200j");
    CHECK(r.view().pitch() == 0);
    CHECK(r.view().topPitch() == r.view().noteRows() - 1);
    // Scrolling moves the cursor with the rows; zz centres on it.
    r.type(U"60k");
    const auto top = r.view().topPitch();
    r.ws.run("cursor-up-scroll", 2);
    CHECK(r.view().pitch() == 62);
    CHECK(r.view().topPitch() == top + 2);
    r.type(U"zz");
    CHECK(std::abs(r.view().topPitch() - 62 - r.view().noteRows() / 2) <= 1);
}

TEST_CASE("Tab and Shift-Tab go to each note's start in turn, low to high at the same time")
{
    Rolling r;
    const auto& t = r.t;
    r.type(U"G");
    const auto back = [&]
    {
        r.press(Key::of(NamedKey::Tab, kShift));
        return std::pair{r.view().time(), r.view().pitch()};
    };
    CHECK(back() == std::pair{t.bar(12), std::uint8_t{33}});
    CHECK(back() == std::pair{t.bar(5) + 7, std::uint8_t{36}});
    CHECK(back() == std::pair{t.bar(2), std::uint8_t{45}});
    CHECK(back() == std::pair{core::Tick{0}, std::uint8_t{31}});
    CHECK(back() == std::pair{core::Tick{0}, std::uint8_t{28}});
    CHECK(back() == std::pair{core::Tick{0}, std::uint8_t{28}}); // the first: no further
    r.press(Key::of(NamedKey::Tab));
    CHECK(r.view().pitch() == 31);
    r.ws.run("cursor-note-next", 2);
    CHECK(r.view().time() == t.bar(5) + 7);
}

TEST_CASE("( and ) go to the starts of chords, on their lowest notes")
{
    Rolling r;
    r.type(U")");
    CHECK(r.view().time() == r.t.bar(2));
    CHECK(r.view().pitch() == 45);
    r.type(U"(");
    CHECK(r.view().time() == 0);
    CHECK(r.view().pitch() == 28);
}

TEST_CASE("the note under the piano roll's cursor is the current note, which the inspector shows")
{
    Rolling r;
    r.type(U"8j"); // E1, at the start
    REQUIRE(r.view().pitch() == 28);
    REQUIRE(r.view().currentNote());
    CHECK(r.document.song()
              .events(r.document.song().tracks()[0]->id())[*r.view().currentNote()]
              .tick == 0);
    auto inspector = r.textOn(Role::Panel);
    CHECK(contains(inspector, U"Pitch:"));
    CHECK(contains(inspector, U"E1 (28)"));
    CHECK(contains(inspector, U"96"));
    r.type(U"l"); // off it in one step, to its end, rather than a grid step inside it
    CHECK_FALSE(r.view().currentNote());
    inspector = r.textOn(Role::Panel);
    CHECK(contains(inspector, U"No note"));
    CHECK(contains(inspector, U"1:1:480"));
    CHECK(contains(inspector, U"E1 (28)"));

    // The current note is drawn in its own colour.
    r.type(U"0");
    const auto frame = r.ws.frame();
    CHECK(std::ranges::any_of(frame,
                              [](const Region& region)
                              {
                                  return std::ranges::any_of(
                                      region.under, [](const Shape& shape)
                                      { return shape.role == Role::NoteSelected; });
                              }));
}

TEST_CASE("piano-roll notes show pitch or drum names when the visible bar has room")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    const auto labels = [&]
    {
        std::vector<std::u32string> found;
        for (const auto& region : r.ws.frame())
            for (const auto& run : region.text)
                if (run.style.foreground == Role::NoteText)
                    found.push_back(run.text);
        return found;
    };

    r.type(U"8jzi"); // bring the E1 at the start into view
    const auto pitched = labels();
    CHECK(std::ranges::find(pitched, U"E1") != pitched.end());
    const auto bass = r.document.song().tracks()[0]->id();
    r.document.edit("Name drums", {},
                    [&](core::Song& song)
                    {
                        song.updateTrack(bass,
                                         [](core::Track& track)
                                         {
                                             core::DrumMap map;
                                             map.notes[28] = "Snare";
                                             map.notes[31] = "Closed hi-hat with pedal";
                                             track.drumMap = std::move(map);
                                         });
                    });
    r.ws.refresh();
    const auto narrower = labels();
    CHECK(std::ranges::find(narrower, U"CHHWP") == narrower.end());
    r.type(U"zi");
    const auto drums = labels();
    CHECK(std::ranges::find(drums, U"Snare") != drums.end());
    CHECK(std::ranges::find(drums, U"CHHWP") != drums.end());
    CHECK(std::ranges::find(drums, U"Closed hi-hat with pedal") == drums.end());
    CHECK(std::ranges::find(drums, U"G1") == drums.end());

    r.document.edit("Rename drum", {},
                    [&](core::Song& song)
                    {
                        song.updateTrack(bass, [](core::Track& track)
                                         { track.drumMap->notes[31] = "Tambourinearticulation"; });
                    });
    r.ws.refresh();
    const auto shortened = labels();
    CHECK(std::ranges::any_of(shortened, [](const auto& name)
                              { return name.starts_with(U"Tamb") && name.ends_with(U'…'); }));

    r.type(U"ga,Tn");
    CHECK(r.ws.message() == "Note names hidden");
    r.type(U"grzizi");
    CHECK(labels().empty());
    CHECK(contains(r.textOn(Role::Background), U"Snare")); // the keyboard still names it
    r.type(U",Tn");
    CHECK_FALSE(labels().empty());
}

TEST_CASE("the piano roll shares the cursor with the other views")
{
    Rolling r;
    r.type(U")"); // A2 in bar 2
    r.type(U"ga");
    CHECK(r.ws.arrangement().page().bar() == 2);
    r.type(U"gr");
    CHECK(r.view().time() == r.t.bar(2));
    CHECK(r.view().pitch() == 45);
    r.type(U"ge");
    REQUIRE(r.ws.shown() == ViewKind::EventList);
    CHECK(r.ws.eventList().cursor().pitch == 45); // on the note's own row
    r.press(Key::of(NamedKey::Backspace));
    CHECK(r.ws.shown() == ViewKind::PianoRoll);
    CHECK(r.view().pitch() == 45);
}

TEST_CASE(
    "Ctrl-PageDown and Ctrl-PageUp go between the tracks in the piano roll, each keeping its pitch")
{
    Rolling r;
    r.type(U"K");
    r.press(Key::of(NamedKey::PageDown, kCtrl));
    CHECK(r.view().track() == 1);
    CHECK(r.view().pitch() == 60); // no notes: middle C
    CHECK(contains(r.textOn(Role::Bar), U"Lead"));
    r.press(Key::of(NamedKey::PageDown, kCtrl)); // round to the first
    CHECK(r.view().track() == 0);
    CHECK(r.view().pitch() == 48);
    r.type(U"3");
    r.press(Key::of(NamedKey::PageDown, kCtrl));
    CHECK(r.view().track() == 1);
    r.press(Key::of(NamedKey::PageUp, kCtrl));
    CHECK(r.view().track() == 0);
}

TEST_CASE("the piano roll follows the playhead from page to page")
{
    Rolling r;
    r.ws.pianoRoll().showPlayhead(r.t.bar(8), Follow::Cursor);
    CHECK(r.view().page().firstBar == 5);
    r.ws.pianoRoll().stopPlayhead(r.t.bar(1));
    CHECK(r.view().time() == 0);
    CHECK(r.view().page().firstBar == 1);

    // Not following, the pages turn with the playhead, the cursor staying where it is, and
    // come back to it when playback stops.
    r.ws.pianoRoll().showPlayhead(r.t.bar(4), Follow::View);
    CHECK(r.view().page().firstBar == 1);
    r.ws.pianoRoll().showPlayhead(r.t.bar(6), Follow::View);
    r.ws.pianoRoll().showPlayhead(r.t.bar(10), Follow::None); // moved away from it
    CHECK(r.view().page().firstBar == 5);
    CHECK(r.view().page().firstBar == 5);
    CHECK(r.view().time() == 0);
    r.ws.pianoRoll().stopPlayhead(std::nullopt);
    CHECK(r.view().page().firstBar == 1);
}

TEST_CASE("the piano roll shows a song with no tracks")
{
    core::Document document{core::Song{core::kPpqn}};
    CommandRegistry registry;
    registry.add(windowCommands());
    Workspace ws{registry, document};
    ws.resize(120 * kCell.width, 30 * kCell.height, kCell);
    ws.show(ViewKind::PianoRoll);
    CHECK(ws.shown() == ViewKind::PianoRoll);
    for (const char32_t key : std::u32string_view{U"lkG)"})
    {
        ws.handle(Key::typed(key), 0);
    }
    ws.handle(Key::of(NamedKey::Tab), 0);
    CHECK_FALSE(ws.frame().empty());
}

TEST_CASE("zl, zh and Ctrl-T change the track's grid, which h and l step by")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    CHECK(r.view().grid() == core::NoteFraction{1, 16});
    r.type(U"zh");
    CHECK(r.view().grid() == core::NoteFraction{1, 32});
    r.type(U"2zl");
    CHECK(r.view().grid() == core::NoteFraction{1, 8});
    // In the bar above, as the track's own, not the status line, which is the same in every view.
    CHECK(contains(r.barText(), U"Grid:  1/8 ")); // label and value, a space between runs
    CHECK_FALSE(contains(r.statusText(), U"Grid"));
    r.press(Key::typed(U't', kCtrl));
    CHECK(r.view().grid() == core::NoteFraction{1, 12});
    CHECK(contains(r.barText(), U"Grid:  1/8t"));
    r.type(U"l");
    CHECK(r.view().time() == t.quarters(1) / 3);
    r.press(Key::typed(U't', kCtrl));
    CHECK(r.view().grid() == core::NoteFraction{1, 8});
    r.type(U"9zl"); // no coarser than a whole note
    CHECK(r.view().grid() == core::NoteFraction{1, 1});
    r.type(U"9zh"); // nor finer than a 1/64
    CHECK(r.view().grid() == core::NoteFraction{1, 64});
    CHECK(r.document.modified());

    // The changes one after another undo together.
    r.type(U"u");
    CHECK(r.view().grid() == core::NoteFraction{1, 16});
    CHECK_FALSE(r.document.canUndo());

    // Each track has its own.
    r.type(U"zl");
    r.press(Key::of(NamedKey::PageDown, kCtrl));
    CHECK(r.view().grid() == core::NoteFraction{1, 16});
    r.press(Key::of(NamedKey::PageUp, kCtrl));
    CHECK(r.view().grid() == core::NoteFraction{1, 8});
}

TEST_CASE("the default note key takes the current note's length and velocity, as , n n")
{
    Rolling r;
    const auto& bass = [&]() -> const core::Track& { return *r.document.song().tracks()[0]; };
    // The note o would add, stacked at the inspector's right.
    CHECK(contains(r.inspectorRows(), U"New note|"));
    CHECK(contains(r.inspectorRows(), U"Length: grid|"));
    CHECK(contains(r.inspectorRows(), U"Velocity: 100"));
    r.type(U",nn"); // on no note
    CHECK(r.ws.message() == "No note here to take as the default");
    CHECK_FALSE(bass().noteLength);

    r.type(U"8j"); // E1, an eighth note at velocity 96
    r.type(U",nn");
    CHECK(bass().noteLength == core::NoteFraction{1, 8});
    CHECK(bass().noteVelocity == 96);
    CHECK(r.ws.message() == "Default note: 1/8, velocity 96");
    CHECK(contains(r.inspectorRows(), U"Length: 1/8"));
    CHECK(contains(r.inspectorRows(), U"Velocity: 96"));
    r.type(U"u");
    CHECK_FALSE(bass().noteLength);
    CHECK(bass().noteVelocity == 100);
}

TEST_CASE("M mutes the note under the cursor or the notes selected, or unmutes them")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto muted = [&]
    {
        const auto& song = r.document.song();
        std::vector<bool> found;
        for (const auto& event : song.events(song.tracks()[0]->id()).all())
            found.push_back(event.muted);
        return found;
    };
    // The chord at the start, A2 in bar 2, C2 in bar 5, A1 in bar 12.
    const std::vector<bool> none(5, false);

    // Off a note, refused, saying what mutes the track here.
    r.type(U"M");
    CHECK(muted() == none);
    CHECK(r.ws.message().starts_with("No note here to mute: "));
    CHECK(r.ws.message().ends_with(" mutes the track"));
    CHECK(r.ws.message().find("M ") == std::string::npos);

    // On A2: muted, said in the inspector, and an undo step of its own.
    r.press(Key::of(NamedKey::Tab));
    REQUIRE(r.view().time() == r.t.bar(2));
    r.type(U"M");
    CHECK(muted() == std::vector<bool>{false, false, true, false, false});
    CHECK(r.document.latestStep()->title == "Mute A2 in Bass");
    CHECK(contains(r.inspectorRows(), U"Note muted"));
    r.type(U"M"); // and unmuted
    CHECK(muted() == none);
    CHECK_FALSE(contains(r.inspectorRows(), U"muted"));
    r.type(U"u");
    CHECK(muted() == std::vector<bool>{false, false, true, false, false});
    r.type(U"u");
    CHECK(muted() == none);

    // . mutes the next note the same way; a muted note is drawn in grey.
    const auto greys = [&]
    {
        std::size_t found = 0;
        for (const auto& region : r.ws.frame())
            found +=
                static_cast<std::size_t>(std::ranges::count(region.under, Role::Dim, &Shape::role));
        return found;
    };
    const auto unmutedGreys = greys();
    r.type(U"M");
    r.press(Key::of(NamedKey::Tab));
    r.type(U".");
    CHECK(muted() == std::vector<bool>{false, false, true, true, false});
    CHECK(greys() > unmutedGreys);

    // Visual: the chord and A2 muted together, as A2 isn't yet all of them; then all unmuted.
    r.type(U"uu0");
    REQUIRE(muted() == none);
    r.type(U"gg");
    r.type(U"v]b]b");
    REQUIRE(r.ws.mode() == Mode::Visual);
    r.type(U"M");
    CHECK(muted() == std::vector<bool>{true, true, true, false, false});
    CHECK(r.document.latestStep()->title == "Mute 3 notes in Bass");
    r.type(U"M");
    CHECK(muted() == none);
    // Yanked muted, put muted.
    r.type(U"My");
    REQUIRE(r.ws.mode() == Mode::Normal);
    r.type(U"6]bp");
    CHECK(std::ranges::count(muted(), true) == 6);
    r.type(U"uu");
    REQUIRE(muted() == none);

    // :mute and :unmute say which they do, whatever the note is now.
    r.ws.setLineHandler([&](const std::string& line) { r.registry.runLine(line); });
    r.press(Key::of(NamedKey::Tab));
    r.type(U":mute");
    r.press(Key::of(NamedKey::Enter));
    r.type(U":mute");
    r.press(Key::of(NamedKey::Enter));
    CHECK(std::ranges::count(muted(), true) == 1);
    r.type(U":unmute");
    r.press(Key::of(NamedKey::Enter));
    CHECK(muted() == none);

    // The track's own mute is on its keys, untouched by M.
    CHECK_FALSE(r.document.song().tracks()[0]->mute);
    r.type(U",tm");
    CHECK(r.document.song().tracks()[0]->mute);
    CHECK(muted() == none);
}

TEST_CASE("the default note group sets its length by key, dotted, triplet or following the grid")
{
    Rolling r;
    const auto& bass = [&]() -> const core::Track& { return *r.document.song().tracks()[0]; };
    const auto grid = r.view().grid();
    r.type(U",n8");
    CHECK(bass().noteLength == core::NoteFraction{1, 8});
    CHECK(r.ws.message() == "Default note: 1/8, velocity 100");
    CHECK(contains(r.inspectorRows(), U"Length: 1/8"));
    r.type(U",n."); // dotted
    CHECK(bass().noteLength == core::NoteFraction{3, 16});
    r.type(U",nt"); // a triplet in place of the dot
    CHECK(bass().noteLength == core::NoteFraction{1, 12});
    r.type(U",nt"); // and straight again
    CHECK(bass().noteLength == core::NoteFraction{1, 8});
    r.type(U",n.,n."); // dotted, and not
    CHECK(bass().noteLength == core::NoteFraction{1, 8});
    for (const auto& [key, denominator] :
         {std::pair{U"1", 1}, {U"2", 2}, {U"4", 4}, {U"6", 16}, {U"3", 32}})
    {
        r.type(std::u32string{U",n"} + key);
        CHECK(bass().noteLength == core::NoteFraction{1, denominator});
    }
    r.type(U",ng");
    CHECK_FALSE(bass().noteLength);
    CHECK(r.ws.message() == "Default note: grid, velocity 100");
    r.type(U",nt"); // from the grid's length
    CHECK(bass().noteLength == (core::NoteFraction{grid.numerator() * 2, grid.denominator() * 3}));
    r.type(U"u");
    CHECK_FALSE(bass().noteLength);
    r.type(U"u");
    CHECK(bass().noteLength == core::NoteFraction{1, 32});
    const auto version = r.document.version();
    r.type(U",n3"); // as it is: said, with no undo step
    CHECK(r.document.version() == version);
    CHECK(r.ws.message() == "Default note: 1/32, velocity 100");
}

TEST_CASE("the default note's velocity is asked for with the dynamics offered")
{
    Rolling r;
    const auto& bass = [&]() -> const core::Track& { return *r.document.song().tracks()[0]; };
    r.type(U",nv");
    REQUIRE(r.ws.mode() == Mode::CommandLine);
    REQUIRE(r.ws.completions());
    CHECK(r.ws.completions()->matches == std::vector<std::string>{"16 ppp", "32 pp", "48 p",
                                                                  "64 mp", "80 mf", "96 f",
                                                                  "112 ff", "127 fff"});
    r.type(U"mf"); // a dynamic's name finds it
    CHECK_FALSE(r.ws.completions());
    r.press(Key::of(NamedKey::Enter));
    CHECK(bass().noteVelocity == 80);
    CHECK(r.ws.message() == "Default note: grid, velocity 80");
    CHECK(contains(r.inspectorRows(), U"Velocity: 80"));

    r.type(U",nv");
    r.type(U"f"); // f, ff and fff
    REQUIRE(r.ws.completions());
    CHECK(r.ws.completions()->matches == std::vector<std::string>{"96 f", "112 ff", "127 fff"});
    r.press(Key::of(NamedKey::Up)); // the nearest the line
    r.press(Key::of(NamedKey::Enter));
    CHECK(bass().noteVelocity == 96);

    r.type(U",nv");
    r.press(Key::of(NamedKey::Enter)); // the velocity it has, kept
    CHECK(bass().noteVelocity == 96);
    r.type(U",nv200");
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.ws.message() == "Not a velocity: 200; type 1 to 127, or a dynamic from ppp to fff");
    CHECK(bass().noteVelocity == 96);
    CHECK(r.registry.runLine("default-velocity 101").changed);
    CHECK(bass().noteVelocity == 101);
    r.type(U"u");
    CHECK(bass().noteVelocity == 96);
}

TEST_CASE("the default note's settings panel sets its length and velocity as one undo step")
{
    Rolling r;
    const auto& bass = [&]() -> const core::Track& { return *r.document.underlying().tracks()[0]; };
    const auto before = r.document.version();
    r.type(U",ns");
    REQUIRE(r.ws.mode() == Mode::CommandLine);
    CHECK(contains(r.inspectorRows(), U"Default note · Bass"));
    CHECK(contains(r.inspectorRows(), U"[ Keep ]"));
    r.type(U"1/8");
    r.press(Key::of(NamedKey::Enter));
    CHECK(contains(r.inspectorRows(), U"Length: 1/8")); // New note shows the draft
    CHECK_FALSE(bass().noteLength);                     // only shown so far
    r.press(Key::of(NamedKey::Tab));
    r.type(U"mf"); // a dynamic
    r.press(Key::of(NamedKey::Enter));
    for (int i = 0; i < 3; ++i)
        r.press(Key::of(NamedKey::Up));
    CHECK(contains(r.inspectorRows(), U"Velocity: 83"));
    CHECK(bass().noteVelocity == 100);
    r.press(Key::of(NamedKey::Enter, kCtrl));
    CHECK(r.ws.mode() == Mode::Normal);
    CHECK(bass().noteLength == core::NoteFraction{1, 8});
    CHECK(bass().noteVelocity == 83);
    CHECK(r.ws.message() == "Default note: 1/8, velocity 83");
    r.type(U"u"); // both, in one step
    CHECK_FALSE(bass().noteLength);
    CHECK(bass().noteVelocity == 100);
    CHECK(r.document.version() == before);

    // Down steps the length shorter, from the grid's while it follows the grid; a length that
    // isn't one is refused; Escape keeps nothing.
    r.type(U",ns");
    r.press(Key::of(NamedKey::Down));
    CHECK(contains(r.inspectorRows(), U"Length: " + decodeUtf8(core::toString(
                                                        stepQuantizeGrid(r.view().grid(), -1)))));
    r.type(U"long");
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.ws.message() == "Not a length: long; type a note length, as 1/8, or grid");
    r.press(Key::of(NamedKey::Escape));
    r.press(Key::of(NamedKey::Escape));
    CHECK(r.ws.mode() == Mode::Normal);
    CHECK_FALSE(bass().noteLength);
    CHECK(r.document.version() == before);

    r.type(U"ga"); // the arrangement has no default note
    r.type(U",ns");
    CHECK(r.ws.mode() == Mode::Normal);
}

TEST_CASE(":grid and :len set the track's grid and default length")
{
    Rolling r;
    const auto& bass = [&]() -> const core::Track& { return *r.document.song().tracks()[0]; };
    const auto line = [&](std::string_view text) { return r.registry.runLine(text); };
    CHECK(line("grid 1/8t") == CommandResult{true});
    CHECK(bass().grid == core::NoteFraction{1, 12});
    CHECK(line("grid") == CommandResult{false, "Grid 1/8t", false});
    CHECK(line("grid 1/256") == CommandResult::error("The grid can be from 1/64 to 1/1"));
    CHECK(line("grid long") ==
          CommandResult::error("long isn't a note length, such as 1/16, 1/8. or 1/8t"));
    CHECK(line("len 1/4.") == CommandResult{true});
    CHECK(bass().noteLength == core::NoteFraction{3, 8});
    CHECK(line("len") == CommandResult{false, "Default note 1/4. v100", false});
    CHECK(line("len grid") == CommandResult{true});
    CHECK_FALSE(bass().noteLength);
    CHECK(bass().defaultLength() == core::NoteFraction{1, 12});

    r.type(U"ge"); // not in the event list
    line("grid 1/4");
    CHECK(r.ws.message() == "Grid is for the piano roll");
    CHECK(bass().grid == core::NoteFraction{1, 12});
}

TEST_CASE("the piano roll's cursor covers the current note, or the default note it would add")
{
    Rolling r;
    const auto& t = r.t;
    r.type(U"8j"); // E1, an eighth note at the start
    CHECK(r.view().cursorSpan() == std::pair{core::Tick{0}, t.quarters(1) / 2});
    r.type(U"l"); // past it in one: the default note, the grid's length
    CHECK(r.view().cursorSpan() == std::pair{t.quarters(1) / 2, t.quarters(1) / 2 + t.sixteenth()});
    r.registry.runLine("len 1/2");
    CHECK(r.view().cursorSpan() == std::pair{t.quarters(1) / 2, t.quarters(1) / 2 + t.quarters(2)});
    r.type(U"h"); // back onto its last grid step
    CHECK(r.view().cursorSpan() == std::pair{core::Tick{0}, t.quarters(1) / 2});
    CHECK(r.view().time() == t.quarters(1) / 2 - t.sixteenth());
}

TEST_CASE("h and l go off a long note in one step, to the grid steps either side of it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    // A half note on E1 at bar 3's second beat, the grid a sixteenth.
    const auto start = t.bar(3) + t.quarters(1);
    r.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            song.tracks()[0]->id(), [&](core::EventList& events)
                            { events.insert({start, core::Note{28, 90, t.quarters(2)}}); });
                    });
    r.ws.pianoRoll().setCursor(
        {.track = r.document.song().tracks()[0]->id(), .tick = start + t.quarters(1), .pitch = 28});
    REQUIRE(r.view().currentNote());
    r.type(U"l");
    CHECK(r.view().time() == start + t.quarters(2)); // its end
    CHECK_FALSE(r.view().currentNote());
    r.type(U"h"); // back onto its last step
    CHECK(r.view().time() == start + t.quarters(2) - t.sixteenth());
    r.type(U"h"); // and off before its start
    CHECK(r.view().time() == start - t.sixteenth());
    r.type(U"2l"); // onto its start, then past its end
    CHECK(r.view().time() == start + t.quarters(2));

    // While selecting, a grid step at a time, each changing what's selected.
    r.type(U"hv");
    r.type(U"h");
    CHECK(r.view().time() == start + t.quarters(2) - 2 * t.sixteenth());
    r.type(U"3l");
    CHECK(r.view().time() == start + t.quarters(2) + t.sixteenth());
    r.press(Key::of(NamedKey::Escape));
}

TEST_CASE("the piano roll draws at any window size, even none")
{
    Rolling r;
    r.type(U"8j");
    for (const auto& [width, height] : {std::pair{0, 0}, std::pair{1, 1}, std::pair{50, 30},
                                        std::pair{120 * kCell.width, 3 * kCell.height},
                                        std::pair{3 * kCell.width, 30 * kCell.height},
                                        std::pair{120 * kCell.width, 30 * kCell.height}})
    {
        r.ws.resize(width, height, kCell);
        CHECK_FALSE(r.ws.frame().empty());
        r.type(U"kjlhG");
        r.press(Key::of(NamedKey::Tab));
        CHECK_FALSE(r.ws.frame().empty());
    }
}

namespace
{

// The bass's notes, as tick and pitch, in order.
std::vector<std::pair<core::Tick, int>> bassNotes(const Rolling& r)
{
    std::vector<std::pair<core::Tick, int>> notes;
    const auto& song = r.document.song();
    for (const auto& event : song.events(song.tracks()[0]->id()).all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
        {
            notes.emplace_back(event.tick, note->pitch);
        }
    }
    std::ranges::sort(notes);
    return notes;
}

} // namespace

TEST_CASE("o adds the track's default note at the piano roll's cursor, and x deletes it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto& song = r.document.song();
    const auto before = bassNotes(r);
    r.type(U"o"); // C2 at the start
    const auto index = r.view().currentNote();
    REQUIRE(index);
    const auto& event = song.events(song.tracks()[0]->id())[*index];
    CHECK(event.tick == 0);
    CHECK(std::get<core::Note>(event.data) == core::Note{36, 100, t.sixteenth()});
    r.type(U"o");
    CHECK(r.ws.message() == "There's a note here already");

    // Not into another of its pitch: the C2 just after bar 5's start.
    r.type(U"5Go");
    CHECK(r.ws.message().starts_with("Would run into the C2 at 5:1"));
    CHECK(bassNotes(r).size() == before.size() + 1);

    r.type(U"ggx");
    CHECK(bassNotes(r) == before);
    r.type(U"x");
    CHECK(r.ws.message() == "No note here to delete");
    r.type(U"u"); // back, with the cursor on it
    CHECK(r.view().currentNote());
    CHECK(r.view().time() == 0);
    CHECK(bassNotes(r).size() == before.size() + 1);
}

TEST_CASE("x and Y take the piano roll's current note, which p puts at the cursor's time")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto before = bassNotes(r);
    r.type(U"8jY"); // E1 at the start
    CHECK(r.ws.message() == "E1 yanked");
    r.type(U"8k}p"); // at C2, a bar on: the E1 at its own pitch
    auto expected = before;
    expected.emplace_back(t.bar(2), 28);
    std::ranges::sort(expected);
    CHECK(bassNotes(r) == expected);
    r.type(U"p");
    CHECK(r.ws.message().starts_with("Would overlap the E1 at 2:1"));

    r.type(U"8jx");
    CHECK(bassNotes(r) == before);
    r.type(U"din"); // as x
    CHECK(r.ws.message() == "No note here to delete");
    r.type(U"ggp"); // the deleted E1 back at the start overlaps the one there
    CHECK(r.ws.message().starts_with("Would overlap the E1 at 1:1"));
}

TEST_CASE("dd and yy take the bar's notes in the piano roll, which p puts from a bar's start")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto before = bassNotes(r);
    r.type(U"8ldd"); // from mid-bar, bar 1's two notes
    CHECK(bassNotes(r) ==
          std::vector<std::pair<core::Tick, int>>(before.begin() + 2, before.end()));
    r.type(U"u");
    r.type(U"gg8ldib"); // ib is the same
    CHECK(bassNotes(r).size() == before.size() - 2);
    r.type(U"u");

    r.type(U"yy");
    CHECK(r.ws.message() == "2 notes yanked");
    r.type(U"3G8lp"); // from mid-bar 3, at its start
    CHECK(std::ranges::count(bassNotes(r), std::pair<core::Tick, int>{t.bar(3), 28}) == 1);
    CHECK(std::ranges::count(bassNotes(r), std::pair<core::Tick, int>{t.bar(3), 31}) == 1);
}

TEST_CASE("d and y with a motion in the piano roll take the notes starting in that time")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto before = bassNotes(r);
    r.type(U"d]b"); // bar 1, at every pitch, but not the A2 at bar 2's start
    CHECK(bassNotes(r) ==
          std::vector<std::pair<core::Tick, int>>(before.begin() + 2, before.end()));
    r.type(U"u");
    CHECK(bassNotes(r) == before);

    r.type(U"5GdG"); // from bar 5 to the end, the last grid step too
    CHECK(bassNotes(r) ==
          std::vector<std::pair<core::Tick, int>>(before.begin(), before.begin() + 3));
    r.type(U"uggy]b");
    CHECK(r.ws.message() == "2 notes yanked");
    r.type(U"3G}p"); // a bar later at the same pitches
    CHECK(bassNotes(r).size() == before.size() + 2);
    CHECK(std::ranges::count(bassNotes(r), std::pair<core::Tick, int>{t.bar(4), 31}) == 1);

    r.type(U"dj");
    CHECK(r.ws.message() == "Ranges across pitches come with Visual mode");
}

TEST_CASE("Ctrl-A and Ctrl-X step the piano roll's current note's velocity, undoing together")
{
    Rolling r;
    const auto velocity = [&]
    {
        const auto& song = r.document.song();
        return std::get<core::Note>(
                   song.events(song.tracks()[0]->id())[*r.view().currentNote()].data)
            .velocity;
    };
    r.press(Key::typed(U'a', kCtrl));
    CHECK(r.ws.message() == "No note here to step");
    r.type(U"8j"); // E1, at 96
    r.press(Key::typed(U'a', kCtrl));
    CHECK(velocity() == 97);
    r.type(U"10");
    r.press(Key::typed(U'x', kCtrl));
    CHECK(velocity() == 87);
    r.type(U"200");
    r.press(Key::typed(U'a', kCtrl));
    CHECK(velocity() == 127);
    r.type(U"u");
    CHECK(velocity() == 96);
}

namespace
{

// The bass's note at a pitch nearest after a tick, as its tick and length; or none.
std::optional<std::pair<core::Tick, core::Tick>> bassNote(const Rolling& r, int pitch,
                                                          core::Tick from = 0)
{
    const auto& song = r.document.song();
    for (const auto& event : song.events(song.tracks()[0]->id()).all())
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        if (note != nullptr && note->pitch == pitch && event.tick >= from)
        {
            return std::pair{event.tick, note->duration};
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("Alt with h and l moves the piano roll's current note to the grid, the cursor with it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto bar5 = t.bar(5);
    const auto alt = [&](char32_t key) { r.press(Key::typed(key, kAlt)); };
    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab)); // the C2 just after bar 5's start, off the grid
    CHECK(r.view().time() == bar5 + 7);
    alt(U'l'); // onto the grid, the next step
    CHECK(bassNote(r, 36)->first == bar5 + t.sixteenth());
    CHECK(r.view().time() == bar5 + t.sixteenth());
    CHECK(r.view().currentNote());
    alt(U'h');
    alt(U'h'); // over the bar line
    CHECK(bassNote(r, 36)->first == bar5 - t.sixteenth());
    r.type(U"3");
    alt(U'l');
    CHECK(bassNote(r, 36)->first == bar5 + 2 * t.sixteenth());
    r.type(U"u");
    CHECK(bassNote(r, 36)->first == bar5 - t.sixteenth());
    CHECK(r.view().time() == bar5 - t.sixteenth());

    // A bar on and back, at the same place in the bar; not past the song's end.
    alt(U'}');
    CHECK(bassNote(r, 36)->first == t.bar(6) - t.sixteenth());
    r.type(U"2");
    alt(U'{');
    CHECK(bassNote(r, 36)->first == t.bar(4) - t.sixteenth());
    r.type(U"20");
    alt(U'}');
    CHECK(bassNote(r, 36)->first == t.bar(4) - t.sixteenth());

    // Nothing to move on an empty spot, and not before the start.
    r.type(U"l");
    alt(U'l');
    CHECK(r.ws.message() == "No note here to move");
    r.type(U"gg");
    r.type(U"8j"); // E1 at the start
    alt(U'h');
    CHECK(bassNote(r, 28)->first == 0);
}

TEST_CASE("Alt with k, j, K and J move the piano roll's current note in pitch")
{
    Rolling r;
    const auto alt = [&](char32_t key, Modifiers more = kNoModifiers)
    { r.press(Key::typed(key, kAlt | more)); };
    r.type(U"8j"); // E1 at the start
    alt(U'k');
    CHECK(bassNote(r, 29));
    CHECK(r.view().pitch() == 29);
    r.type(U"2");
    alt(U'k'); // onto the G1 there
    CHECK(r.ws.message().starts_with("Would overlap the G1 at 1:1"));
    CHECK(bassNote(r, 29));
    alt(U'k', kShift);
    CHECK(bassNote(r, 41));
    CHECK(r.view().pitch() == 41);
    alt(U'j', kShift);
    alt(U'j');
    CHECK(bassNote(r, 28));
    r.type(U"200");
    alt(U'j'); // below the lowest pitch
    CHECK(bassNote(r, 28));
}

TEST_CASE("Alt and Alt-Shift with the arrow keys move notes as with h, j, k and l")
{
    Rolling r;
    const auto& t = r.t;
    const auto arrow = [&](NamedKey key, Modifiers more = kNoModifiers)
    { r.press(Key::of(key, kAlt | more)); };
    r.type(U"8j"); // E1 at the start
    arrow(NamedKey::Right);
    CHECK(bassNote(r, 28)->first == t.sixteenth());
    arrow(NamedKey::Left);
    CHECK(bassNote(r, 28)->first == 0);
    arrow(NamedKey::Right, kShift);
    CHECK(bassNote(r, 28)->first > 0);
    CHECK(bassNote(r, 28)->first < t.sixteenth());
    arrow(NamedKey::Left, kShift);
    CHECK(bassNote(r, 28)->first == 0);
    arrow(NamedKey::Up);
    CHECK(bassNote(r, 29));
    arrow(NamedKey::Up, kShift);
    CHECK(bassNote(r, 41));
    arrow(NamedKey::Down, kShift);
    arrow(NamedKey::Down);
    CHECK(bassNote(r, 28));
}

TEST_CASE("= and - move the end of the piano roll's current note to the grid")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto bar5 = t.bar(5);
    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab)); // C2 at 7 ticks in, a sixteenth long
    r.type(U"=");
    CHECK(bassNote(r, 36)->second == 2 * t.sixteenth() - 7);
    r.type(U"2=");
    CHECK(bassNote(r, 36)->second == 4 * t.sixteenth() - 7);
    r.type(U"5-"); // no shorter than a grid step
    CHECK(bassNote(r, 36)->second == t.sixteenth());
    r.type(U"-");
    CHECK(r.ws.message() == "A note can't be shortened below a grid step");
    CHECK(bassNote(r, 36)->second == t.sixteenth());
    CHECK(bassNote(r, 36)->first == bar5 + 7);

    // Not into the next note of its pitch.
    r.type(U"gg");
    r.type(U"8j");
    r.type(U"o"); // a second E1 after the first, which then can't reach it
    r.type(U"8l");
    r.type(U"o");
    r.type(U"8h");
    r.type(U"8=");
    CHECK(r.ws.message().starts_with("Would run into the E1 at 1:"));
}

TEST_CASE("Alt-H and Alt-L nudge the piano roll's current note, + and _ its end, by the nudge")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto& tempo = r.document.song().tempo();
    r.ws.setNudge(std::chrono::milliseconds{50}); // a tenth of a quarter at 120 BPM
    const auto nudge = t.quarters(1) / 10;
    const auto alt = [&](char32_t key) { r.press(Key::typed(key, kAlt | kShift)); };
    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab));
    const auto start = t.bar(5) + 7;
    alt(U'l');
    CHECK(bassNote(r, 36)->first ==
          tempo.toTick(tempo.toTime(start) + std::chrono::milliseconds{50}));
    CHECK(bassNote(r, 36)->first - start >= nudge);
    CHECK(r.view().currentNote());
    r.type(U"2");
    alt(U'h');
    const auto back = bassNote(r, 36)->first;
    CHECK(back < start);
    CHECK(start - back <= nudge + 2); // rounding to whole ticks

    const auto length = bassNote(r, 36)->second;
    r.type(U"+");
    CHECK(bassNote(r, 36)->second > length);
    r.type(U"_");
    r.type(U"_");
    CHECK(bassNote(r, 36)->second < length);
    r.type(U"20_"); // no shorter than a nudge
    CHECK(bassNote(r, 36)->second >= nudge);
    CHECK(bassNote(r, 36)->second <= nudge + 1);
    r.type(U"_");
    CHECK(r.ws.message() == "A note can't be shortened below a nudge");

    // A nudge is at least a tick, however short.
    r.ws.setNudge(std::chrono::milliseconds{0});
    const auto at = bassNote(r, 36)->first;
    alt(U'l');
    CHECK(bassNote(r, 36)->first == at + 1);
}

TEST_CASE("Ctrl-w t chooses the piano roll's track from a list, showing each as it's reached")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.document.edit("Add", {}, [](core::Song& song) { song.addTrack("Strings"); });
    const auto version = r.document.version();
    const auto choose = [&] { r.press(Key::typed(U'w', kCtrl)), r.type(U"t"); };
    r.type(U"5Gjj");
    const auto place = r.view().place();

    // From its own track, the next shown at the same time, and back as it was with Escape.
    choose();
    CHECK(r.view().track() == 0);
    r.press(Key::of(NamedKey::Down));
    CHECK(r.view().track() == 1);
    CHECK(r.view().time() == r.t.bar(5));
    r.press(Key::of(NamedKey::Down));
    CHECK(r.view().track() == 2);
    r.press(Key::of(NamedKey::Escape));
    CHECK(r.view().place() == place);

    // By part of its name or its number, kept with Enter; nothing matching changes nothing.
    choose();
    r.type(U"str");
    CHECK(r.view().track() == 2);
    r.type(U"zz");
    CHECK(r.view().track() == 2);
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.ws.message() == "No track matches that");
    r.press(Key::of(NamedKey::Backspace));
    r.press(Key::of(NamedKey::Backspace));
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.view().track() == 2);
    r.type(U"l"); // a key of the piano roll's again
    CHECK(r.view().time() > r.t.bar(5));
    choose();
    r.type(U"2");
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.view().track() == 1);

    // A selection stays with its track: ended by another, but not by leaving the list.
    r.type(U"v");
    choose();
    r.press(Key::of(NamedKey::Up));
    r.press(Key::of(NamedKey::Escape));
    CHECK(r.ws.mode() == Mode::Visual);
    choose();
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.ws.mode() == Mode::Visual);
    choose();
    r.press(Key::of(NamedKey::Up));
    r.press(Key::of(NamedKey::Enter));
    CHECK(r.view().track() == 0);
    CHECK(r.ws.mode() == Mode::Normal);

    CHECK(r.document.version() == version);
    r.type(U"ga");
    CHECK(r.ws.run("pane-track", 0).message ==
          "Choosing a pane's track works only in the piano roll");
    CHECK(r.ws.shown() == ViewKind::Arrangement);
}

TEST_CASE("another song's views keep to the settings, not their defaults")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    const auto& tempo = r.document.song().tempo();
    r.ws.setNudge(std::chrono::milliseconds{50});
    r.ws.setGridAdvance(true);
    r.ws.setChordWindow(std::chrono::milliseconds{1000});
    const auto kept = r.ws.leaveSong();
    r.ws.returnToSong(nullptr); // new to the window, so with views of its own

    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab));
    const auto start = r.view().time();
    r.press(Key::typed(U'l', kAlt | kShift));
    CHECK(r.view().time() == tempo.toTick(tempo.toTime(start) + std::chrono::milliseconds{50}));

    // A quarter from bar 6 with a step of a sixteenth.
    r.registry.runLine("len 1/4");
    r.registry.runLine("grid 1/16");
    r.type(U"6GO");
    CHECK(r.view().time() == r.t.bar(6) + r.t.sixteenth());

    // Two notes half a second apart, one chord by the window.
    r.type(U"8GO");
    r.registry.runLine("grid 1/4");
    r.type(U"8GlO8G");
    r.type(U")");
    CHECK(r.view().time() >= r.t.bar(9));
    r.ws.show(ViewKind::EventList);
    r.type(U"8G)");
    CHECK(r.ws.eventList().cursor().tick >= r.t.bar(9));
}

TEST_CASE("O adds notes one after another, moving on by the note's length or the grid step")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto before = bassNotes(r).size();
    r.registry.runLine("len 1/8");
    r.type(U"kO"); // C#2 at the start, the cursor after it
    CHECK(bassNote(r, 37)->first == 0);
    CHECK(r.view().time() == t.quarters(1) / 2);
    r.type(U"3O");
    CHECK(bassNotes(r).size() == before + 4);
    CHECK(r.view().time() == t.quarters(2));
    r.type(U"u"); // the three as one step
    CHECK(bassNotes(r).size() == before + 1);

    // By the grid step, the notes overlapping a little: another pitch each time.
    r.type(U",Tg");
    CHECK(r.ws.message() == "O moves on by the grid step");
    r.type(U"5GkO");
    CHECK(r.view().time() == t.bar(5) + t.sixteenth());
    r.type(U"kO");
    CHECK(bassNote(r, 39, t.bar(5))->first == t.bar(5) + t.sixteenth());
    // At the same pitch, the cursor is still on the last, which is in the way.
    r.type(U"3O");
    CHECK(r.ws.message() == "There's a note here already");
    CHECK(bassNotes(r).size() == before + 3);
    r.type(U",Tg");
    CHECK(r.ws.message() == "O moves on by the note's length");

    // o stays put.
    r.type(U"ggjjo");
    CHECK(r.view().time() == 0);
}

TEST_CASE("dab in the piano roll takes a bar out of the track, controllers too, and P puts it in")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto& song = r.document.song();
    const auto id = song.tracks()[0]->id();
    r.document.edit("CC", {},
                    [&](core::Song& s)
                    {
                        s.updateEvents(id, [&](core::EventList& events)
                                       { events.insert({t.bar(4), core::ControlChange{1, 64}}); });
                    });
    const auto ccAt = [&]
    {
        for (const auto& event : song.events(id).all())
        {
            if (std::holds_alternative<core::ControlChange>(event.data))
            {
                return event.tick;
            }
        }
        return core::Tick{-1};
    };

    r.type(U"3G8ldab"); // bar 3, empty: what's after it in the Verse moves up a bar
    CHECK(ccAt() == t.bar(3));
    CHECK(bassNote(r, 36)->first == t.bar(4) + 7);
    CHECK(bassNote(r, 33)->first == t.bar(11));
    CHECK(bassNote(r, 45)->first == t.bar(2)); // before it, in Section 1
    CHECK(r.ws.registerArea().span == t.bar(2));
    r.type(U"u");
    CHECK(ccAt() == t.bar(4));

    // Bar 5 yanked as time, then put in before bar 4 from mid-bar: the rest of the Verse moves
    // on a bar, the A1 past its end, so it asks to grow.
    r.type(U"5Gyab4G8lP");
    CHECK(r.ws.message() == "Lengthen Verse by a bar to make room? (y/n)");
    r.type(U"y");
    CHECK(bassNote(r, 36)->first == t.bar(4) + 7);
    CHECK(bassNote(r, 36, t.bar(4) + 8)->first == t.bar(6) + 7);
    CHECK(ccAt() == t.bar(5));
    CHECK(bassNote(r, 33)->first == t.bar(13));
    r.type(U"u");
    CHECK(bassNote(r, 33)->first == t.bar(12));

    // The C2 yanked, then inserted where it is: it and what follows move on by its length.
    r.type(U"5G");
    r.press(Key::of(NamedKey::Tab));
    r.type(U"YP");
    CHECK(bassNote(r, 36)->first == t.bar(5) + 7);
    CHECK(bassNote(r, 36, t.bar(5) + 8)->first == t.bar(5) + 7 + t.sixteenth());
    CHECK(bassNote(r, 33)->first == t.bar(12) + t.sixteenth());

    r.type(U"gedab");
    CHECK(r.ws.message() == "ab isn't in the event list, which is for events rather than time");
}

TEST_CASE("e edits the current note's fields in the inspector, Tab and Shift-Tab going round, "
          "Keep and Cancel too")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto& t = r.t;
    const auto& editor = r.view().inspectorEditor();
    const auto tab = [&] { r.press(Key::of(NamedKey::Tab)); };
    r.type(U"e");
    CHECK(r.ws.message() == "No note here to edit");
    CHECK_FALSE(editor.active());

    r.type(U"8je"); // the E1 at the start, on pitch first
    REQUIRE(editor.active());
    CHECK(editor.heading() == "Pitch");
    for (const auto heading :
         {"Velocity", "Release", "Start step", "Start fine", "Position", "Length steps",
          "Length fine", "Length", "Ends step", "Ends fine", "Ends", "Keep", "Cancel", "Pitch"})
    {
        tab();
        CHECK(editor.heading() == heading);
    }
    for (int i = 0; i < 5; ++i)
        tab();
    CHECK(editor.heading() == "Position");
    CHECK(editor.line().text().starts_with(U"1:1:0"));
    r.type(U"2:1");
    tab(); // moved to bar 2, the cursor with it
    CHECK(bassNote(r, 28)->first == t.bar(2));
    CHECK(r.view().time() == t.bar(2));
    for (int i = 0; i < 8; ++i)
        tab(); // round the times and the buttons to Pitch
    CHECK(editor.heading() == "Pitch");
    CHECK(editor.line().text() == U"E1");
    r.type(U"A2"); // onto the A2 there
    tab();
    CHECK(r.ws.message().starts_with("Would overlap the A2 at 2:1"));
    CHECK(editor.heading() == "Pitch"); // to put right
    r.press(Key::of(NamedKey::Backspace));
    r.press(Key::of(NamedKey::Backspace));
    r.type(U"F1");
    tab();
    CHECK(bassNote(r, 29)->first == t.bar(2));
    CHECK(editor.heading() == "Velocity");
    r.type(U"+10");
    r.press(Key::of(NamedKey::Enter)); // set, staying on the field
    CHECK(editor.active());
    CHECK(editor.heading() == "Velocity");
    r.press(Key::of(NamedKey::Enter, kCtrl)); // kept
    CHECK_FALSE(editor.active());
    REQUIRE(r.view().currentNote());
    const auto velocity = [&]
    {
        const auto& song = r.document.song();
        return std::get<core::Note>(
                   song.events(song.tracks()[0]->id())[*r.view().currentNote()].data)
            .velocity;
    };
    CHECK(velocity() == 106);
    // One undo takes the whole edit back: the move, the pitch and the velocity.
    r.type(U"u");
    CHECK(r.ws.message() == "Undid: Set velocity of F1 in Bass");
    CHECK(bassNote(r, 28)->first == 0);
    CHECK_FALSE(bassNote(r, 29));
    CHECK(velocity() == 96);

    // Again on the field last edited; Up steps it straight away; Escape puts back what's
    // typed, and then cancels the edit, the step too.
    r.type(U"e");
    CHECK(editor.heading() == "Velocity");
    r.press(Key::of(NamedKey::Up));
    CHECK(velocity() == 97);
    CHECK(editor.line().text() == U"97");
    r.type(U"50");
    r.press(Key::of(NamedKey::Escape));
    CHECK(editor.active());
    CHECK(velocity() == 97);
    r.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(editor.active());
    CHECK(velocity() == 96);

    // End editing remains available in the exact-timing group, and Tab wraps to pitch.
    r.type(U"e");
    for (int i = 0; i < 10; ++i)
        tab();
    CHECK(editor.heading() == "Ends");
    r.type(U"2:2");
    tab();
    CHECK(bassNote(r, 28)->second == t.bar(2) + t.quarters(1));
    CHECK(editor.heading() == "Keep");
    r.press(Key::of(NamedKey::Tab, kShift));
    CHECK(editor.heading() == "Ends");
    r.press(Key::of(NamedKey::Escape));
    r.type(U"e");
    CHECK(editor.heading() == "Ends");
    r.type(U"1:1"); // the note's own start, back at bar 1
    tab();
    CHECK(r.ws.message() == "A note has to end after it starts");
}

TEST_CASE("after an operator the hint menu lists its ranges and objects, with what each takes")
{
    Rolling r;
    r.ws.setHints(true, 0);
    const auto title = [&](std::string_view keys) -> std::string
    {
        for (const auto& hint : r.ws.hints().value_or(std::vector<Workspace::Hint>{}))
        {
            if (hint.keys == keys)
            {
                return hint.title;
            }
        }
        return "(none)";
    };
    r.type(U"d");
    REQUIRE(r.ws.hints());
    CHECK(r.ws.hints()->front() == Workspace::Hint{"d", "this bar's notes", false});
    CHECK(title("ib") == "this bar's notes");
    CHECK(title("ab") == "this bar, closing the gap");
    CHECK(title("in") == "this note");
    CHECK(title("ic") == "this chord");
    CHECK(title("ac") == "this chord object");
    CHECK(title("]b") == "to the next bar line");
    CHECK(title("l/→") == "to the next grid step"); // the arrow too
    CHECK(title("G") == "to the end of the song");
    for (const auto* moves : {"}", "$", "0", "<Tab>", ")", "y", "j"})
    {
        CAPTURE(moves);
        CHECK(title(moves) == "(none)");
    }
    r.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(r.ws.hints());
    r.type(U"y");
    CHECK(title("yy") == "(none)");
    CHECK(title("y") == "this bar's notes");
    CHECK(title("ab") == "this bar as time, controllers too");
    r.press(Key::of(NamedKey::Escape));

    // Each view its own: the event list has no time to take out; the strip takes sections.
    r.type(U"ged");
    CHECK(title("ab") == "(none)");
    CHECK(title("in") == "this event");
    CHECK(title("ac") == "this chord object");
    CHECK(title("j/↓") == "this event and the next");
    r.press(Key::of(NamedKey::Escape));
    r.type(U"gagsd");
    CHECK(title("l/→") == "this section");
    CHECK(title("d") == "(none)");
    CHECK(title("ib") == "(none)");
}

namespace
{

// Every binding offered in a place, run there afresh, does something there rather than saying
// it's for somewhere else. Each place is its own test, so they can run side by side.
void checkOfferedDoSomething(std::u32string_view to, Where where)
{
    const auto keymap = Workspace::defaultKeymap();
    Rolling place;
    place.type(to);
    REQUIRE(place.ws.where() == where);
    for (const auto& [keys, binding] : keymap.bindings(Mode::Normal))
    {
        if (!place.ws.offered(binding.command))
        {
            continue;
        }
        Rolling r;
        r.type(to);
        for (const auto& key : keys)
        {
            r.press(key.named == NamedKey::Leader ? Key::typed(U',') : key);
        }
        CAPTURE(static_cast<int>(where), binding.command, formatKeys(keys));
        CHECK(r.ws.message().find(" is for ") == std::string::npos);
        CHECK(r.ws.message().find(" does nothing here") == std::string::npos);
    }
}

} // namespace

TEST_CASE("the hint menu offers only the commands that do something in the piano roll")
{
    checkOfferedDoSomething(U"", Where::PianoRoll);
    // And gs, for the arrangement, isn't offered there.
    Rolling r;
    CHECK_FALSE(r.ws.offered("go-section-strip"));
    r.type(U"ga");
    CHECK(r.ws.offered("go-section-strip"));
}

TEST_CASE("the hint menu offers only the commands that do something on a controller lane")
{
    checkOfferedDoSomething(U"gl", Where::Lane);
}

TEST_CASE("the hint menu offers only the commands that do something on the tracks")
{
    checkOfferedDoSomething(U"ga", Where::Tracks);
}

TEST_CASE("the hint menu offers only the commands that do something on the section strip")
{
    checkOfferedDoSomething(U"gags", Where::Strip);
}

TEST_CASE("the hint menu offers only the commands that do something in the event list")
{
    checkOfferedDoSomething(U"ge", Where::EventList);
}

TEST_CASE("the hint menu offers only the commands that do something in the track list")
{
    checkOfferedDoSomething(U"gt", Where::TrackList);
}

TEST_CASE("the hint menu shows after an operator once it has waited, its keys ignoring case")
{
    Rolling r;
    r.ws.setHints(true, 400);
    r.ws.handle(Key::typed(U'd'), 1000);
    CHECK_FALSE(r.ws.hints());
    CHECK(r.ws.wake(1400));
    REQUIRE(r.ws.hints());
    CHECK(r.ws.hints()->front().keys == "d");
    r.ws.handle(Key::of(NamedKey::Escape), 1500);

    // After g, its keys in order, t and T together; gs, for the arrangement, isn't offered.
    r.ws.handle(Key::typed(U'g'), 2000);
    r.ws.wake(2400);
    const auto shown = r.ws.hints();
    REQUIRE(shown);
    std::vector<std::string> keys;
    for (const auto& hint : *shown)
    {
        keys.push_back(hint.keys);
    }
    CHECK(keys == std::vector<std::string>{"a", "c", "e", "g", "j/↓", "k/↑", "l", "m", "n", "p",
                                           "r", "t", "v"});
}

TEST_CASE("keys bound to one command show together in the hint menu, arrows as arrows")
{
    Rolling r;
    r.ws.setHints(true, 0);
    r.type(U"z");
    const auto shown = r.ws.hints();
    REQUIRE(shown);
    CHECK(std::ranges::count(*shown, Workspace::Hint{"h/←", "Finer grid", false}) == 1);
    CHECK(std::ranges::count(*shown, Workspace::Hint{"l/→", "Coarser grid", false}) == 1);
}

TEST_CASE("the list of keys, , ?, shows those that do something here, in modalrc's groups")
{
    Rolling r;
    const auto before = bassNotes(r);
    r.type(U",?");
    REQUIRE(r.ws.showingKeys());
    const auto groups = r.ws.keyList();
    REQUIRE(!groups.empty());
    CHECK(groups.front().title == "Moving the cursor");
    const auto has = [&](std::string_view group, const Workspace::Hint& key)
    {
        const auto it = std::ranges::find(groups, group, &Workspace::KeyGroup::title);
        return it != groups.end() && std::ranges::find(it->keys, key) != it->keys.end();
    };
    CHECK(has("Moving the cursor", {"j/↓", "Down", false}));
    CHECK(has("Moving the cursor", {"G", "End, or bar N", false}));
    CHECK(has("Pitch in the piano roll", {"K", "Up an octave", false}));
    CHECK(has("After an operator", {"ib", "This bar's events", false}));
    CHECK(has("Help", {",?", "The keys here", false}));
    CHECK(has("Adding and moving notes", {"<A-h>/<A-Left>", "Move earlier", false}));
    CHECK(has("Pitch in the piano roll", {"J", "Down an octave", false}));
    // What the step keys do here, each once; and one key for bigger text, the others unlisted.
    CHECK(has("Adding and moving notes", {"=", "Lengthen to the grid", false}));
    CHECK(has("Editing fields", {"<C-a>", "Velocity up", false}));
    CHECK(has("Operators", {"<", "Transpose down", false})); // not as <lt>
    CHECK(has("Text size", {"<C-+>", "Bigger text", false}));
    CHECK(
        std::ranges::none_of(groups, [](const auto& g) { return g.title == "The section strip"; }));
    const auto frame = r.ws.frame();
    CHECK(std::ranges::any_of(
        frame, [](const Region& region)
        { return region.background == Role::Panel && region.bounds.height > 10 * kCell.height; }));

    // While it shows, keys turn its pages or close it, and change nothing.
    r.type(U"xdd");
    CHECK(r.ws.showingKeys());
    CHECK(bassNotes(r) == before);
    r.type(U"q");
    CHECK_FALSE(r.ws.showingKeys());

    // Elsewhere, what's there: the strip's keys on the strip, and no pitch keys.
    r.type(U"gags,?");
    const auto strip = r.ws.keyList();
    CHECK(std::ranges::any_of(strip, [](const auto& g) { return g.title == "The section strip"; }));
    CHECK(std::ranges::none_of(strip,
                               [](const auto& g) { return g.title == "Pitch in the piano roll"; }));
    r.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(r.ws.showingKeys());

    // In the event list, the keys that step a field do the same, so show as one.
    r.type(U"ge,?");
    const auto list = r.ws.keyList();
    const auto changing = std::ranges::find(list, "Editing fields", &Workspace::KeyGroup::title);
    REQUIRE(changing != list.end());
    CHECK(std::ranges::count(changing->keys, Workspace::Hint{"+/=/<C-a>", "Step up", false}) == 1);
}

TEST_CASE("the list of keys keeps each group whole in one column")
{
    Rolling r;
    // Small groups that don't fit below the last start the next column; one longer than a whole
    // column goes on in the next, its title again, continued.
    const auto keys = [](int count)
    {
        std::vector<Workspace::Hint> hints;
        for (int i = 0; i < count; ++i)
        {
            hints.push_back({std::to_string(i), "Key " + std::to_string(i), false});
        }
        return hints;
    };
    r.ws.resize(120 * kCell.width, 17 * kCell.height, kCell);
    const std::vector<Workspace::KeyGroup> groups{
        {"First", keys(3)}, {"Second", keys(4)}, {"Long", keys(30)}, {"Last", keys(2)}};
    const auto pages = r.ws.keyPages(groups);
    std::vector<const Workspace::KeyColumn*> columns;
    for (const auto& page : pages)
    {
        for (const auto& column : page)
        {
            columns.push_back(&column);
        }
    }
    REQUIRE(columns.size() >= 4);
    const auto titles = [](const Workspace::KeyColumn& column)
    {
        std::vector<std::string> found;
        for (const auto& line : column.lines)
        {
            if (line.key == nullptr && line.group != nullptr)
            {
                found.push_back(line.group->title + (line.continued ? "+" : ""));
            }
        }
        return found;
    };
    CHECK(titles(*columns[0]) == std::vector<std::string>{"First"});
    CHECK(titles(*columns[1]) == std::vector<std::string>{"Second"});
    CHECK(titles(*columns[2]) == std::vector<std::string>{"Long"});
    CHECK(titles(*columns[3]) == std::vector<std::string>{"Long+"});
    for (const auto* column : columns)
    {
        // Each group's keys are under its title, in the same column.
        const Workspace::KeyGroup* group = nullptr;
        for (const auto& line : column->lines)
        {
            if (line.key == nullptr)
            {
                group = line.group;
            }
            else
            {
                CHECK(line.group == group);
            }
        }
    }
}

TEST_CASE("A value being edited in the inspector sits against the right of its box")
{
    // As a spreadsheet's cell does (decided November 2026, after use), left again once set.
    Rolling r;
    r.type(U"8je"); // the E1's pitch
    REQUIRE(r.view().inspectorEditor().heading() == "Pitch");
    std::u32string box;
    for (const auto& region : r.ws.frame())
    {
        for (const auto& run : region.text)
        {
            if (run.style.background == Role::Selection &&
                run.text.find(U"E1") != std::u32string::npos)
            {
                box = run.text;
            }
        }
    }
    CHECK(box.ends_with(U"E1")); // where it was before editing
    CHECK(box.starts_with(U" "));
}

TEST_CASE("Starting to edit an inspector value leaves it where it is")
{
    Rolling r;
    r.type(U"8j"); // the E1
    const auto xOf = [&](std::u32string_view text)
    {
        for (const auto& region : r.ws.frame())
            if (region.background == Role::Panel)
                for (const auto& run : region.text)
                    if (run.text == text)
                        return run.x;
        return -1;
    };
    const int before = xOf(U"E1 (28)");
    REQUIRE(before >= 0);
    r.type(U"e");
    // The edit text is E1, on the right, as the value's end was.
    const int edited = xOf(U"E1");
    CHECK(edited == before + 5 * 10);
    // A cursor moved within it needs no room; one past its end takes a cell, moving it along.
    r.press(Key::of(NamedKey::Left));
    CHECK(xOf(U"1") == edited + 10);
    r.press(Key::of(NamedKey::Right));
    CHECK(xOf(U" ") == edited + 10);
}

TEST_CASE("A value on the left of its inspector box stays there when edited")
{
    core::Document document{demoSong()};
    CommandRegistry registry;
    Workspace ws{registry, document};
    registry.add(windowCommands());
    ws.resize(1200, 600, {10, 20});
    ws.show(ViewKind::Arrangement);
    for (const auto c : std::u32string_view{U"gs"})
        ws.handle(Key::typed(c), 0);
    const auto xOf = [&](std::u32string_view text)
    {
        for (const auto& region : ws.frame())
            if (region.background == Role::Panel)
                for (const auto& run : region.text)
                    if (run.text.starts_with(text)) // a field, filled out to its width
                        return run.x;
        return -1;
    };
    const auto name = decodeUtf8(document.song().sections()[0]->name());
    const int before = xOf(name);
    REQUIRE(before >= 0);
    ws.handle(Key::typed(U'e'), 0);
    CHECK(xOf(name) == before);
}

TEST_CASE("the ruler marks a track's own program changes, and not its setup")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto runs = [&]
    {
        std::vector<TextRun> found;
        const auto frame = r.ws.frame();
        for (const auto& region : frame)
        {
            for (const auto& run : region.text)
            {
                if (run.text == U"\u25C6" || run.text == U"12" || run.text == U"34")
                {
                    found.push_back(run);
                }
            }
        }
        return found;
    };
    r.document.edit(
        "Set up", {}, [&](core::Song& song)
        { song.updateTrack(id, [](core::Track& track) { track.programSetup.program = 99; }); });
    CHECK(runs().empty());

    r.document.edit("Add programs", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            id,
                            [&](core::EventList& events)
                            {
                                events.insert({r.t.quarters(1), core::ProgramChange{12}});
                                events.insert({r.t.quarters(1) + 1, core::ProgramChange{34}});
                            });
                    });
    const auto shown = runs();
    REQUIRE(shown.size() == 3); // two signs, with room for only the later one's number
    CHECK(shown[0].text == U"\u25C6");
    CHECK(shown[0].style.foreground == Role::EventSign); // not the play-from marker's or a label's
    CHECK(shown[0].y == kCell.height);
    CHECK(std::ranges::count(shown, U"34", &TextRun::text) == 1);
    CHECK(std::ranges::count(shown, U"12", &TextRun::text) == 0);
}

TEST_CASE("the piano roll's tempo strip shows after the marks where the tempo's heard to change")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const int h = kCell.height;
    // The ruler's tempo strip, its tempo signs, and where its bar numbers are.
    struct Ruler
    {
        std::ptrdiff_t strip = 0;
        std::ptrdiff_t signs = 0;
        std::optional<int> numbers;
    };
    const auto ruler = [&]
    {
        Ruler found;
        const auto frame = r.ws.frame();
        for (const auto& region : frame)
        {
            if (region.bounds.x == 0 || region.bounds.height != r.view().rulerRows() * h)
                continue;
            found.strip = std::ranges::count_if(region.under,
                                                [&](const Shape& shape)
                                                {
                                                    return shape.role == Role::EventSign &&
                                                           shape.rect.y >= 2 * h &&
                                                           shape.rect.y < 3 * h;
                                                });
            for (const auto& run : region.text)
            {
                found.signs += run.y == h && run.style.foreground == Role::EventSign ? 1 : 0;
                if (run.text == U"1")
                    found.numbers = run.y;
            }
        }
        return found;
    };
    CHECK(r.view().tempoRows() == 0); // its starting tempo isn't a change
    CHECK(ruler().strip == 0);
    CHECK(ruler().numbers == 2 * h);
    const auto setTempo = [&](double bpm)
    {
        r.document.edit("Tempo", {},
                        [&](core::Song& song)
                        {
                            song.updateTempo(
                                [&](core::TempoMap& tempo)
                                { tempo.set(r.t.quarters(2), core::Tempo::fromBpm(bpm)); });
                        });
    };
    setTempo(96);
    CHECK(r.view().tempoRows() == 1);
    const auto shown = ruler();
    CHECK(shown.strip > 0);
    CHECK(shown.signs == 0);
    CHECK(shown.numbers == 3 * h);
    // Set back to the tempo already playing, it's no change.
    setTempo(120);
    CHECK(r.view().tempoRows() == 0);
    CHECK(ruler().numbers == 2 * h);
}

TEST_CASE("a quantised track's notes are marked where they'll be heard, unless far too close")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto marks = [&]
    {
        std::size_t count = 0;
        const auto frame = r.ws.frame();
        for (const auto& region : frame)
        {
            for (const auto& shape : region.over)
            {
                count += shape.role == Role::Note && shape.alpha < 255 ? 1 : 0;
            }
        }
        return count;
    };
    CHECK(marks() == 0);
    // The C2 just after bar 5's start is 7 ticks late: too close to mark at 960, not at 96.
    r.document.edit("Quantise", {},
                    [&](core::Song& song)
                    {
                        song.updateTrack(id, [](core::Track& track) { track.quantize.on = true; });
                        song.updateEvents(id,
                                          [&](core::EventList& events)
                                          {
                                              events.insert({r.t.bar(1) + r.t.sixteenth() / 2 + 1,
                                                             core::Note{33, 100, 10}});
                                          });
                    });
    const auto shown = marks();
    CHECK(shown >= 1);
    r.type(U",Tm");
    CHECK(marks() == 0);
    r.type(U",Tm");
    CHECK(marks() == shown);
    r.document.edit(
        "Off", {}, [&](core::Song& song)
        { song.updateTrack(id, [](core::Track& track) { track.quantize.on = false; }); });
    CHECK(marks() == 0);
}

TEST_CASE("the moving keys move every note a selection takes, and the selection with them")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto ticks = [&]
    {
        std::vector<core::Tick> found;
        for (const auto& event : r.document.song().events(id).all())
        {
            found.push_back(event.tick);
        }
        return found;
    };
    const auto before = ticks(); // the chord at the start, an A2 in bar 2, ...
    // Bars 1 and 2 at every pitch, by time, the cursor on no note.
    r.type(U"v");
    r.type(U"]b]b");
    REQUIRE(r.ws.mode() == Mode::Visual);

    r.press(Key::of(NamedKey::Right, kAlt | kShift)); // a nudge later
    const auto nudged = ticks();
    REQUIRE(nudged.size() == before.size());
    CHECK(nudged[0] > before[0]);
    CHECK(nudged[1] > before[1]);
    CHECK(nudged[2] > before[2]);  // bar 2's A2 too
    CHECK(nudged[3] == before[3]); // after the selection
    r.press(Key::of(NamedKey::Right, kAlt | kShift));
    CHECK(ticks()[2] > nudged[2]);
    CHECK(r.ws.mode() == Mode::Visual); // still selected, to go on

    // The two nudges undo together.
    r.press(Key::of(NamedKey::Escape));
    r.type(U"u");
    CHECK(ticks() == before);

    SECTION("a semitone up, the selection too")
    {
        r.type(U"ggv]b]b");
        r.press(Key::of(NamedKey::Up, kAlt));
        r.press(Key::of(NamedKey::Up, kAlt));
        std::vector<int> pitches;
        for (const auto& event : r.document.song().events(id).all())
        {
            pitches.push_back(std::get<core::Note>(event.data).pitch);
        }
        CHECK(pitches[0] == 33); // G1 and E1, then A2, two semitones up
        CHECK(pitches[1] == 30);
        CHECK(pitches[2] == 47);
        CHECK(pitches[3] == 36); // the C2 after it, as it was
    }
    SECTION("a move that would run notes of a pitch together is refused whole")
    {
        r.document.edit(
            "Another", {},
            [&](core::Song& song)
            {
                song.updateEvents(
                    id, [&](core::EventList& events)
                    { events.insert({r.t.bar(4) + r.t.sixteenth(), core::Note{45, 90, 1}}); });
            });
        r.type(U"ggv]b]b");
        r.press(Key::typed(U'}', kAlt)); // a bar later, the selection too
        const auto moved = ticks();
        REQUIRE(moved != before);
        r.press(Key::typed(U'}', kAlt)); // bar 2's A2, now in bar 3, into bar 4's
        CHECK(ticks() == moved);
        CHECK(r.ws.message().find("Would") != std::string::npos);
    }
}

TEST_CASE("operators and replacement objects follow a moved note selection")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto original = r.document.song();
    r.ws.pianoRoll().setCursor({id, 0, 31});
    r.type(U"vin");
    r.press(Key::of(NamedKey::Up, kAlt));
    REQUIRE(r.view().pitch() == 32);
    REQUIRE(r.ws.mode() == Mode::Visual);
    const auto moved = r.document.song();

    SECTION("delete the moved note")
    {
        r.type(U"d");
        CHECK(r.document.song().events(id).size() == 4);
        CHECK(r.ws.message().find("No note") == std::string::npos);
        r.type(U"u");
        CHECK(r.document.song() == moved);
        r.type(U"u");
        CHECK(r.document.song() == original);
    }
    SECTION("recall and delete the moved selection")
    {
        r.press(Key::of(NamedKey::Escape));
        r.type(U"gvd");
        CHECK(r.document.song().events(id).size() == 4);
    }
    SECTION("yank the moved note")
    {
        r.type(U"y");
        CHECK(r.document.song() == moved);
        r.ws.pianoRoll().setCursor({id, r.t.bar(3), 32});
        r.type(U"p");
        const auto pasted = r.document.song().events(id).startingIn(r.t.bar(3), r.t.bar(4));
        REQUIRE(pasted.size() == 1);
        CHECK(std::get<core::Note>(pasted.front().data).pitch == 32);
    }
    SECTION("a colon transform takes the moved note")
    {
        r.ws.setLineHandler([&](const std::string& line)
                            { r.ws.report(r.registry.runLine(line)); });
        r.type(U":transpose +1");
        r.press(Key::of(NamedKey::Enter));
        const auto& events = r.document.song().events(id);
        CHECK(std::ranges::any_of(
            events.all(), [](const core::Event& event)
            { return event.tick == 0 && std::get<core::Note>(event.data).pitch == 33; }));
    }
    SECTION("another object replaces it from its moved origin")
    {
        r.type(U"icd");
        CHECK(r.document.song().events(id).size() == 3);
    }
}

TEST_CASE("deleting a moved bar selection keeps the notes it passed over")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    r.type(U"vib");
    r.press(Key::typed(U'}', kAlt));
    REQUIRE(r.document.song().events(id)[0].tick == r.t.bar(2));
    r.type(U"d");
    CHECK(r.document.song().events(id).size() == 3);
    CHECK(r.document.song().events(id)[0].tick == r.t.bar(2));
    CHECK(std::get<core::Note>(r.document.song().events(id)[0].data).pitch == 45);
    CHECK(r.document.song().events(id)[1].tick == r.t.bar(5) + 7);
}

TEST_CASE("a selected nudge before the song is refused without moving any notes")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    r.type(U"v]b]b");
    const auto before = r.document.song();
    const auto cursor = r.view().cursor();
    const auto selected = r.view().selectionStatus();
    const auto version = r.document.version();
    r.press(Key::of(NamedKey::Left, kAlt | kShift));
    CHECK(r.document.song() == before);
    CHECK(r.document.version() == version);
    CHECK_FALSE(r.document.canUndo());
    CHECK(r.view().cursor() == cursor);
    CHECK(r.view().selectionStatus() == selected);
    CHECK(r.ws.mode() == Mode::Visual);
    CHECK(r.ws.message() == "Not all the selected notes can go there");

    // A refusal keeps the selection available for a move that can be made.
    r.press(Key::of(NamedKey::Right, kAlt | kShift));
    CHECK(r.document.song() != before);
    r.press(Key::of(NamedKey::Escape));
    r.type(U"u");
    CHECK(r.document.song() == before);
}

TEST_CASE("moving a Visual selection does not collect neighbouring notes")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto step = r.t.sixteenth();
    r.document.edit("Test notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(id,
                                          [&](core::EventList& events)
                                          {
                                              events = {};
                                              events.insert({0, core::Note{60, 100, step / 2}});
                                              events.insert({step, core::Note{62, 90, step / 2}});
                                          });
                    });
    const auto original = r.document.song();
    const auto noteAt = [&](core::Tick tick, int pitch)
    {
        return std::ranges::any_of(r.document.song().events(id).all(),
                                   [&](const core::Event& e)
                                   {
                                       const auto* note = std::get_if<core::Note>(&e.data);
                                       return e.tick == tick && note && note->pitch == pitch;
                                   });
    };
    r.ws.pianoRoll().setCursor({id, 0, 60});
    r.type(U"v");
    r.press(Key::of(NamedKey::Right, kAlt)); // the box now includes the unselected D4
    REQUIRE(noteAt(step, 60));
    REQUIRE(noteAt(step, 62));

    SECTION("repeated moves retain their notes, including when moving back")
    {
        r.press(Key::of(NamedKey::Right, kAlt));
        CHECK(noteAt(2 * step, 60));
        CHECK(noteAt(step, 62));
        r.press(Key::of(NamedKey::Left, kAlt));
        r.press(Key::of(NamedKey::Left, kAlt));
        CHECK(r.document.song() == original);
    }
    SECTION("delete takes only the moved notes")
    {
        r.type(U"d");
        CHECK_FALSE(noteAt(step, 60));
        CHECK(noteAt(step, 62));
        CHECK(r.document.song().events(id).size() == 1);
    }
    SECTION("recalling and yanking the moved selection retains its notes")
    {
        r.press(Key::of(NamedKey::Escape));
        r.type(U"gvy");
        r.ws.pianoRoll().setCursor({id, 4 * step, 60});
        r.type(U"p");
        CHECK(r.document.song().events(id).size() == 3);
        CHECK(noteAt(4 * step, 60));
        CHECK_FALSE(noteAt(4 * step, 62));
        CHECK(noteAt(step, 62));
    }
    SECTION("colon transforms take only the moved notes")
    {
        r.ws.setLineHandler([&](const std::string& line)
                            { r.ws.report(r.registry.runLine(line)); });
        r.type(U":transpose +1");
        r.press(Key::of(NamedKey::Enter));
        CHECK(noteAt(step, 61));
        CHECK(noteAt(step, 62));
        CHECK_FALSE(noteAt(step, 63));
    }
    SECTION("deliberate cursor extension selects the new area")
    {
        r.type(U"l");
        r.press(Key::of(NamedKey::Right, kAlt));
        CHECK(noteAt(2 * step, 60));
        CHECK(noteAt(2 * step, 62));
    }
    SECTION("a collision refusal keeps the selected set and all events")
    {
        r.press(Key::of(NamedKey::Up, kAlt));
        REQUIRE(noteAt(step, 61));
        const auto beforeRefusal = r.document.song();
        r.press(Key::of(NamedKey::Up, kAlt)); // into the unselected D4
        CHECK(r.document.song() == beforeRefusal);
        CHECK(r.ws.message().find("Would") != std::string::npos);
        r.press(Key::of(NamedKey::Down, kAlt));
        CHECK(noteAt(step, 60));
        CHECK(noteAt(step, 62));
    }
    SECTION("undo restores the original events")
    {
        r.press(Key::of(NamedKey::Right, kAlt));
        r.press(Key::of(NamedKey::Escape));
        r.type(U"u");
        CHECK(r.document.song() == original);
    }
}

TEST_CASE("moving selected pitch rows does not collect notes in their gaps")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool box = GENERATE(false, true);
    const bool swapEnds = GENERATE(false, true);
    CAPTURE(box, swapEnds);
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto step = r.t.sixteenth();
    r.document.edit("Test notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(id,
                                          [&](core::EventList& events)
                                          {
                                              events = {};
                                              events.insert({0, core::Note{60, 100, step / 2}});
                                              events.insert({step, core::Note{61, 90, step / 2}});
                                          });
                    });
    r.ws.pianoRoll().setCursor({id, 0, 60});
    if (box)
    {
        r.press(Key::typed(U'v', kCtrl));
        r.type(U"l");
    }
    else
    {
        r.type(U"V");
    }
    r.press(Key::of(NamedKey::Up, kAlt));
    if (swapEnds)
    {
        r.type(U"o");
    }
    r.press(Key::of(NamedKey::Up, kAlt));
    const auto& events = r.document.song().events(id);
    REQUIRE(events.size() == 2);
    CHECK(std::get<core::Note>(events[0].data).pitch == 62);
    CHECK(std::get<core::Note>(events[1].data).pitch == 61);
    r.type(U"d");
    INFO(r.ws.message());
    REQUIRE(r.document.song().events(id).size() == 1);
    CHECK(r.document.song().events(id)[0].tick == step);
    CHECK(std::get<core::Note>(r.document.song().events(id)[0].data).pitch == 61);
}

TEST_CASE("a moved selection covers all of its notes after snapping changes their spacing")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto step = r.t.sixteenth();
    r.document.edit("Off-grid test notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(
                            id,
                            [&](core::EventList& events)
                            {
                                events = {};
                                events.insert({step - 1, core::Note{60, 100, step / 2}});
                                events.insert({step, core::Note{62, 90, step / 2}});
                                events.insert({2 * step, core::Note{64, 80, step / 2}});
                            });
                    });
    const auto noteAt = [&](core::Tick tick, int pitch)
    {
        return std::ranges::any_of(r.document.song().events(id).all(),
                                   [&](const core::Event& e)
                                   {
                                       const auto* note = std::get_if<core::Note>(&e.data);
                                       return e.tick == tick && note && note->pitch == pitch;
                                   });
    };
    r.ws.pianoRoll().setCursor({id, step - 1, 60});
    r.type(U"vl");
    r.press(Key::of(NamedKey::Right, kAlt));
    r.press(Key::of(NamedKey::Right, kAlt));
    REQUIRE(noteAt(2 * step, 60));
    REQUIRE(noteAt(3 * step, 62));
    REQUIRE(noteAt(2 * step, 64)); // not part of the original selection
    SECTION("deleting takes both retained notes")
    {
        r.type(U"d");
        CHECK(r.document.song().events(id).size() == 1);
        CHECK(noteAt(2 * step, 64));
    }
    SECTION("yanking takes both retained notes")
    {
        r.type(U"y");
        r.ws.pianoRoll().setCursor({id, 6 * step, 60});
        r.type(U"p");
        CHECK(r.document.song().events(id).size() == 5);
        CHECK(noteAt(6 * step, 60));
        CHECK(noteAt(7 * step, 62));
        CHECK_FALSE(noteAt(6 * step, 64));
    }
    SECTION("a colon transform takes both retained notes")
    {
        r.ws.setLineHandler([&](const std::string& line)
                            { r.ws.report(r.registry.runLine(line)); });
        r.type(U":transpose +1");
        r.press(Key::of(NamedKey::Enter));
        CHECK(noteAt(2 * step, 61));
        CHECK(noteAt(3 * step, 63));
        CHECK(noteAt(2 * step, 64));
    }
}

TEST_CASE("separate Visual move gestures undo separately")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Rolling r{ppqn};
    const auto id = r.document.song().tracks()[0]->id();
    const auto step = r.t.sixteenth();
    r.document.edit("Test notes", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(id,
                                          [&](core::EventList& events)
                                          {
                                              events = {};
                                              events.insert({0, core::Note{60, 100, step / 2}});
                                              events.insert(
                                                  {3 * step, core::Note{62, 90, step / 2}});
                                          });
                    });
    r.document.markSaved();
    const auto original = r.document.song();
    r.ws.pianoRoll().setCursor({id, 0, 60});
    r.type(U"v");
    r.press(Key::of(NamedKey::Right, kAlt));
    r.press(Key::of(NamedKey::Right, kAlt));
    const auto first = r.document.song();
    REQUIRE(first != original);

    bool secondNoteMoves = false;
    SECTION("a different Visual selection")
    {
        r.press(Key::of(NamedKey::Escape));
        r.ws.pianoRoll().setCursor({id, 3 * step, 62});
        r.type(U"v");
        secondNoteMoves = true;
    }
    SECTION("recalling a selection after Escape")
    {
        r.press(Key::of(NamedKey::Escape));
        r.type(U"gv");
    }
    SECTION("choosing another object")
    {
        r.type(U"ib");
        secondNoteMoves = true;
    }
    SECTION("selecting a new area from the leader")
    {
        r.type(U",St");
        secondNoteMoves = true;
    }
    SECTION("changing Visual kind")
    {
        r.press(Key::typed(U'v', kCtrl));
    }
    SECTION("extending the selection with cursor movement")
    {
        r.type(U"l");
    }
    REQUIRE(r.ws.mode() == Mode::Visual);
    r.press(Key::of(NamedKey::Right, kAlt));
    r.press(Key::of(NamedKey::Right, kAlt));
    const auto second = r.document.song();
    REQUIRE(second != first);
    if (secondNoteMoves)
    {
        const auto& last = second.events(id).all().back();
        CHECK(last.tick == 5 * step);
        CHECK(std::get<core::Note>(last.data).pitch == 62);
    }
    r.type(U"u"); // undo while still in Visual mode
    CHECK(r.document.song() == first);
    CHECK(r.document.modified());
    r.type(U"u");
    CHECK(r.document.song() == original);
    CHECK_FALSE(r.document.modified());
    r.press(Key::typed(U'r', kCtrl));
    CHECK(r.document.song() == first);
    r.press(Key::typed(U'r', kCtrl));
    CHECK(r.document.song() == second);
}

TEST_CASE("adding a track in the piano roll shows the new track there")
{
    Rolling r;
    r.ws.setLineHandler([&](const std::string& line) { r.registry.runLine(line); });
    r.type(U",ta");
    r.press(Key::of(NamedKey::Enter));
    const auto& song = r.document.song();
    REQUIRE(song.tracks().size() == 3);
    CHECK(song.tracks()[1]->name == "Track 1");
    CHECK(r.view().cursor().track == song.tracks()[1]->id());
}

TEST_CASE("New note shows where a note can be added, giving its corner to Keep and Cancel while "
          "editing")
{
    Rolling r;
    CHECK(contains(r.inspectorRows(), U"New note"));
    CHECK_FALSE(contains(r.inspectorRows(), U"[ Keep ]"));
    r.type(U"8je"); // the E1 at the start
    REQUIRE(r.view().inspectorEditor().panel());
    CHECK_FALSE(contains(r.inspectorRows(), U"New note"));
    CHECK(contains(r.inspectorRows(), U"[ Keep ]"));
    CHECK(contains(r.inspectorRows(), U"[ Cancel ]"));
    r.press(Key::of(NamedKey::Escape));
    CHECK(contains(r.inspectorRows(), U"New note"));
    CHECK_FALSE(contains(r.inspectorRows(), U"[ Keep ]"));
    // Not in the lane, where no note is added.
    r.type(U"gl");
    REQUIRE(r.view().inLane());
    CHECK_FALSE(contains(r.inspectorRows(), U"New note"));
    r.press(Key::of(NamedKey::Escape));
    CHECK(contains(r.inspectorRows(), U"New note"));
}

TEST_CASE("drum-map rows have room for names and the inspector keeps their full text",
          "[drum-maps]")
{
    Settings timing;
    REQUIRE(timing.set("timingunit", "1/128.").empty());
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.ws.setSettings(&timing);
    r.press(Key::of(NamedKey::Tab)); // an actual note, with the inspector's musical timing fields
    const auto id = *r.view().cursor().track;
    const auto pitch = r.view().pitch();
    const std::string longName = "Caisse claire tr\xC3\xA8s longue";
    r.document.edit("Set drum map", {},
                    [&](core::Song& song)
                    {
                        song.updateTrack(id,
                                         [&](core::Track& track)
                                         {
                                             track.drumMap = core::DrumMap{};
                                             track.drumMap->name = "Custom kit";
                                             track.drumMap->notes[pitch] = "Low hit";
                                             track.drumMap->notes[pitch - 1] = longName;
                                         });
                    });
    r.ws.refresh();
    const auto labels = [&]()
    {
        const auto frame = r.ws.frame();
        const auto keyboard =
            std::ranges::find_if(frame,
                                 [](const Region& region)
                                 {
                                     return region.bounds.x == 0 &&
                                            region.bounds.width == 20 * kCell.width &&
                                            region.bounds.height > 3 * kCell.height;
                                 });
        REQUIRE(keyboard != frame.end());
        std::u32string text;
        for (const auto& run : keyboard->text)
            text += run.text;
        return text;
    };
    CHECK(contains(labels(), U"Low hit"));
    CHECK(contains(r.inspectorRows(), U"Low hit"));
    CHECK(contains(r.inspectorRows(), decodeUtf8(pitchText(pitch))));
    if (r.t.ppqn == core::Ppqn{96})
    {
        const auto frame = r.ws.frame();
        std::optional<TextRun> drum;
        std::optional<TextRun> rounded;
        for (const auto& region : frame)
            for (const auto& run : region.text)
            {
                if (run.text == U"Drum:")
                    drum = run;
                if (run.text == U"Unit rounded to ticks")
                    rounded = run;
            }
        REQUIRE(drum);
        REQUIRE(rounded);
        CHECK(drum->x + static_cast<int>(drum->text.size()) * kCell.width <= rounded->x);
    }
    r.type(U"j");
    CHECK(r.view().pitch() == pitch - 1);
    CHECK(contains(labels(), U"Caisse claire trè…"));
    CHECK(contains(r.inspectorRows(), decodeUtf8(longName)));
    r.type(U"j");
    CHECK(contains(labels(), decodeUtf8(core::pitchName(r.view().pitch()))));
    CHECK_FALSE(contains(r.inspectorRows(), U"Drum:"));
    r.type(U"u");
    CHECK_FALSE(r.document.song().track(id)->drumMap);
    const auto frame = r.ws.frame();
    CHECK(std::ranges::any_of(frame,
                              [](const Region& region)
                              {
                                  return region.bounds.x == 0 &&
                                         region.bounds.width ==
                                             PianoRollView::kKeyColumns * kCell.width &&
                                         region.bounds.height > 3 * kCell.height;
                              }));
}

TEST_CASE("zs tints the rows in the key's scale, its tonic's more, by the key in each span")
{
    Rolling r;
    const auto& t = r.t;
    // The rows of the notes' region with a shape of a role and opacity, one for each row and span.
    const auto rows = [&](Role role, std::uint8_t alpha)
    {
        std::vector<Rect> found;
        const auto frame = r.ws.frame();
        const Region* notes = nullptr;
        for (const auto& region : frame)
        {
            if (region.bounds.height > 10 * kCell.height &&
                (notes == nullptr || region.bounds.width > notes->bounds.width))
                notes = &region;
        }
        REQUIRE(notes != nullptr);
        for (const auto& shape : notes->under)
        {
            if (shape.role == role && shape.alpha == alpha && shape.rect.height == kCell.height)
                found.push_back(shape.rect);
        }
        return found;
    };
    const auto at = [](const std::vector<Rect>& rects, int y, int x = 0)
    { return std::ranges::any_of(rects, [&](Rect s) { return s.y == y && s.x == x; }); };
    constexpr std::uint8_t kBlack = 64;
    constexpr std::uint8_t kScale = 22;
    constexpr std::uint8_t kTonic = 56;

    // Off, or with no key, the black keys' rows shaded.
    const auto blackKeys = rows(Role::Panel, kBlack);
    REQUIRE_FALSE(blackKeys.empty());
    r.type(U"zs");
    CHECK(r.ws.message().find("once the song has a key") != std::string::npos);
    CHECK(rows(Role::Accent, kTonic).empty());
    CHECK(rows(Role::Panel, kBlack) == blackKeys);
    r.type(U"zs");
    CHECK(r.ws.message() == "Rows marked as the black keys");

    r.document.edit("Key", {},
                    [&](core::Song& song)
                    {
                        song.setKey(0, core::parseKey("D major", core::builtInScales()));
                        song.setKey(t.bar(3), core::parseKey("Eb major", core::builtInScales()));
                    });
    r.ws.refresh();
    r.type(U"zs");
    CHECK(r.ws.message() == "Rows in the key's scale tinted, its tonic's more");
    CHECK(rows(Role::Panel, kBlack).empty());
    const auto scale = rows(Role::Accent, kScale);
    const auto tonics = rows(Role::Accent, kTonic);
    // In D major, from the left: the D's row is the tonic's; the C#'s below it, a black key,
    // is in the scale, and the D#'s above it isn't.
    const auto d = std::ranges::find_if(tonics, [](Rect s) { return s.x == 0; });
    REQUIRE(d != tonics.end());
    CHECK(at(scale, d->y + kCell.height));
    CHECK_FALSE(at(scale, d->y - kCell.height));
    // From bar 3, Eb major: the Eb's row is its tonic's, the D's below in it, the C#'s not.
    const auto eb = std::ranges::find_if(tonics, [](Rect s) { return s.x > 0; });
    REQUIRE(eb != tonics.end());
    CHECK(at(scale, eb->y + kCell.height, eb->x));
    CHECK_FALSE(at(scale, eb->y + 2 * kCell.height, eb->x));
}

namespace
{

// The ghosts drawn, each by the faint fill inside its outline.
std::vector<Rect> ghostsDrawn(const Workspace& ws)
{
    std::vector<Rect> found;
    const auto frame = ws.frame();
    for (const auto& region : frame)
        for (const auto& fill : region.under)
            if (fill.role == Role::Dim && fill.alpha == 45)
                found.push_back(fill.rect);
    return found;
}

// The hits in the percussion ghosts' band, by their ticks' size.
std::vector<Rect> bandTicks(const Workspace& ws)
{
    std::vector<Rect> found;
    const int row = kCell.height * 2 / 3;
    const int height = row - 2 * std::max(row / 8, 1);
    const auto frame = ws.frame();
    for (const auto& region : frame)
        for (const auto& shape : region.under)
            if (shape.role == Role::Dim && shape.alpha == 255 && shape.rect.height == height &&
                shape.rect.width == std::max(kCell.width / 2, 3))
                found.push_back(shape.rect);
    return found;
}

} // namespace

TEST_CASE("]g and [g show one other track as a ghost, coming round through none")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.document.edit("Add", {}, [](core::Song& song) { song.addTrack("Keys"); });
    const auto tracks = r.document.song().tracks();
    const auto bass = tracks[0]->id();
    const auto lead = tracks[1]->id();
    const auto keys = tracks[2]->id();
    const auto ghosts = [&] { return r.document.song().track(bass)->ghosts; };
    using Ids = std::vector<core::TrackId>;

    r.type(U"]g");
    CHECK(ghosts() == Ids{lead});
    CHECK(r.ws.message() == "Ghost: track 2, Lead");
    r.type(U"]g");
    CHECK(ghosts() == Ids{keys});
    r.type(U"]g");
    CHECK(ghosts().empty());
    CHECK(r.ws.message() == "No ghosts");
    r.type(U"[g");
    CHECK(ghosts() == Ids{keys});
    r.type(U"2[g");
    CHECK(ghosts().empty());

    // From several, the track after this one alone.
    r.document.edit("Ghosts", {}, [&](core::Song& song)
                    { song.updateTrack(bass, [&](core::Track& t) { t.ghosts = {lead, keys}; }); });
    r.type(U"]g");
    CHECK(ghosts() == Ids{lead});
    // Steps in a row undo together.
    r.type(U"]g");
    r.type(U"u");
    CHECK(ghosts() == Ids{lead, keys});

    // Visual mode goes on, and the lane takes them too.
    r.type(U"v]g");
    CHECK(ghosts() == Ids{lead});
    CHECK(contains(r.statusText(), U"VISUAL"));
    r.press(Key::of(NamedKey::Escape));
    r.type(U"gl]g");
    CHECK(ghosts() == Ids{keys});
}

TEST_CASE("a song's only track has no ghost to show")
{
    Rolling r;
    r.document.edit("Delete", {},
                    [](core::Song& song) { song.removeTrack(song.tracks()[1]->id()); });
    r.type(U"]g");
    CHECK(r.ws.message() == "There's no other track to show as a ghost");
}

TEST_CASE("ghosts are drawn at their pitches, less muted notes, and aren't the track's to edit")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell); // every pitch they're at in view
    r.ws.run("track-next", 0);
    CHECK(ghostsDrawn(r.ws).empty());
    r.type(U"]g"); // round from this one, the last, to the bass
    const auto bass = r.document.song().tracks()[0]->id();
    const auto lead = r.document.song().tracks()[1]->id();
    REQUIRE(r.document.song().track(lead)->ghosts == std::vector{bass});
    // G1 and E1 together, three rows apart, and A2 in bar 2, of the four bars in view.
    const auto drawn = ghostsDrawn(r.ws);
    REQUIRE(drawn.size() == 3);
    CHECK(drawn[0].x == drawn[1].x);
    CHECK(drawn[1].y - drawn[0].y == 3 * kCell.height);
    CHECK(drawn[2].x > drawn[0].x);

    r.document.edit("Mute", {}, [&](core::Song& song)
                    { song.updateEvents(bass, [](core::EventList& e) { e.setMuted(0, true); }); });
    CHECK(ghostsDrawn(r.ws).size() == 2);
    // A muted track still shows.
    r.document.edit("Mute", {}, [&](core::Song& song)
                    { song.updateTrack(bass, [](core::Track& t) { t.mute = true; }); });
    CHECK(ghostsDrawn(r.ws).size() == 2);
    // Selecting everything and deleting takes none of the bass's notes.
    const auto before = r.document.song().events(bass);
    r.type(U"ggVGd");
    CHECK(r.document.song().events(bass) == before);
}

namespace
{

struct EdgeMarks
{
    std::vector<Shape> top;
    std::vector<Shape> bottom;
};

// The lines marking notes above and below the rows in view: a thin line's thickness, that much
// in from the edge of the notes.
EdgeMarks edgeMarks(const Workspace& ws)
{
    EdgeMarks marks;
    const int thickness = std::max(kCell.height / 7, 2);
    const auto frame = ws.frame();
    for (const auto& region : frame)
        for (const auto& shape : region.over)
        {
            if (shape.rect.height != thickness || shape.alpha != 255 ||
                (shape.role != Role::Note && shape.role != Role::Dim && shape.role != Role::Accent))
                continue;
            if (shape.rect.y == thickness)
                marks.top.push_back(shape);
            else if (shape.rect.bottom() == region.bounds.height - thickness)
                marks.bottom.push_back(shape);
        }
    return marks;
}

} // namespace

TEST_CASE("notes above and below the rows in view are marked along the edges for their time")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    const auto bass = r.document.song().tracks()[0]->id();
    // None with all of the first page's three notes in view, in a tall window.
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    CHECK(edgeMarks(r.ws).top.empty());
    CHECK(edgeMarks(r.ws).bottom.empty());
    r.ws.resize(120 * kCell.width, 30 * kCell.height, kCell);

    // Up past them: G1 and E1 for an eighth, A2 for a quarter, in the notes' colour.
    r.type(U"gpC8");
    r.press(Key::of(NamedKey::Enter));
    auto marks = edgeMarks(r.ws);
    CHECK(marks.top.empty());
    REQUIRE(marks.bottom.size() == 3);
    CHECK(marks.bottom[0].rect.x == marks.bottom[1].rect.x);
    CHECK(marks.bottom[2].rect.x > marks.bottom[0].rect.x);
    CHECK(marks.bottom[2].rect.width > marks.bottom[0].rect.width);
    for (const auto& mark : marks.bottom)
        CHECK(mark.role == Role::Note);

    // A muted one in grey, beneath the others.
    r.document.edit("Mute", {}, [&](core::Song& song)
                    { song.updateEvents(bass, [](core::EventList& e) { e.setMuted(2, true); }); });
    marks = edgeMarks(r.ws);
    REQUIRE(marks.bottom.size() == 3);
    CHECK(marks.bottom[0].role == Role::Dim);
    CHECK(marks.bottom[1].role == Role::Note);

    // From lower down, those above at the top.
    r.document.edit("High", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(bass, [&](core::EventList& e)
                                          { e.insert({0, core::Note{120, 90, r.t.quarters(1)}}); });
                    });
    r.type(U"gpC1");
    r.press(Key::of(NamedKey::Enter));
    marks = edgeMarks(r.ws);
    REQUIRE(marks.top.size() == 2); // the muted A2 too, too high to fit
    CHECK(marks.top[0].role == Role::Dim);
    CHECK(marks.top[1].role == Role::Note);
}

TEST_CASE("ghosts out of view are marked in grey, and their muted notes aren't")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    const auto bass = r.document.song().tracks()[0]->id();
    r.ws.run("track-next", 0);
    r.type(U"gpC8");
    r.press(Key::of(NamedKey::Enter));
    CHECK(edgeMarks(r.ws).bottom.empty());
    r.type(U"]g");
    const auto marks = edgeMarks(r.ws);
    REQUIRE(marks.bottom.size() == 3);
    for (const auto& mark : marks.bottom)
        CHECK(mark.role == Role::Dim);
    r.document.edit("Mute", {}, [&](core::Song& song)
                    { song.updateEvents(bass, [](core::EventList& e) { e.setMuted(0, true); }); });
    CHECK(edgeMarks(r.ws).bottom.size() == 2);
}

TEST_CASE("a ghost on a row the fold hides isn't marked as out of view")
{
    Rolling r;
    const auto lead = r.document.song().tracks()[1]->id();
    r.document.edit("Lead", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(lead, [&](core::EventList& e)
                                          { e.insert({0, core::Note{84, 90, r.t.quarters(1)}}); });
                    });
    r.ws.run("track-next", 0);
    r.type(U"gpC8");
    r.press(Key::of(NamedKey::Enter));
    r.type(U"]g");
    REQUIRE(edgeMarks(r.ws).bottom.size() == 4); // the lead's own and the bass's three
    r.type(U"za");
    const auto folded = edgeMarks(r.ws);
    CHECK(folded.top.empty());
    CHECK(folded.bottom.empty());
}

TEST_CASE("the ghost list shows tracks as they're ticked, Enter keeping them and Escape not")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        const auto kit = song.addTrack("Kit");
                        song.updateTrack(kit, [](core::Track& t) { t.percussion = true; });
                        song.updateEvents(kit, [&](core::EventList& e)
                                          { e.insert({0, core::Note{40, 90, r.t.sixteenth()}}); });
                    });
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    const auto tracks = r.document.song().tracks();
    const auto bass = tracks[0]->id();
    const auto lead = tracks[1]->id();
    const auto kit = tracks[2]->id();
    const auto ghosts = [&] { return r.document.song().track(bass)->ghosts; };
    using Ids = std::vector<core::TrackId>;

    // The other tracks, from the one after this, with their notes and whether they're drums.
    r.type(U",g");
    std::u32string all;
    for (const auto frame = r.ws.frame(); const auto& region : frame)
        for (const auto& run : region.text)
            all += run.text + U"|";
    CHECK(contains(all, U"[ ] 2  Lead      0 notes"));
    CHECK(contains(all, U"[ ] 3  Kit       1 note   percussion"));
    CHECK_FALSE(contains(all, U"1  Bass"));
    CHECK(contains(all, U"Ghosts behind Bass: 0 of 2 ticked"));

    // Shown while ticked, with the song as it was; Escape puts back what there was.
    r.type(U"j ");
    CHECK(bandTicks(r.ws).size() == 1);
    CHECK(ghosts().empty());
    r.press(Key::of(NamedKey::Escape));
    CHECK(bandTicks(r.ws).empty());
    CHECK(ghosts().empty());

    r.type(U",ga");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghosts() == Ids{lead, kit});
    CHECK(r.ws.message() == "Ghosts: 2 Lead, 3 Kit");
    CHECK(bandTicks(r.ws).size() == 1);
    // One undo step.
    r.type(U"u");
    CHECK(ghosts().empty());
    r.press(Key::typed(U'r', kCtrl));
    CHECK(ghosts() == Ids{lead, kit});

    // It opens with them ticked, and unticking all keeps none.
    r.type(U",g ");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghosts() == Ids{kit});
    r.type(U",g ");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghosts().empty());
    CHECK(r.ws.message() == "No ghosts");
}

TEST_CASE("ghosts are hidden and shown again without being forgotten")
{
    Rolling r;
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    r.ws.run("track-next", 0);
    r.type(U"]g");
    const auto lead = r.document.song().tracks()[1]->id();
    REQUIRE(ghostsDrawn(r.ws).size() == 3);
    r.type(U",TG");
    CHECK(r.ws.message() == "Ghosts hidden");
    CHECK(ghostsDrawn(r.ws).empty());
    CHECK(r.document.song().track(lead)->ghosts.size() == 1);
    r.type(U",TG");
    CHECK(r.ws.message() == "Ghosts shown");
    CHECK(ghostsDrawn(r.ws).size() == 3);

    // Choosing one shows them again.
    r.type(U",TG]g[g");
    CHECK(ghostsDrawn(r.ws).size() == 3);
    r.type(U",TG,g");
    CHECK(ghostsDrawn(r.ws).size() == 3); // while choosing
    r.press(Key::of(NamedKey::Escape));
    CHECK(ghostsDrawn(r.ws).empty());
    r.type(U",g");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghostsDrawn(r.ws).size() == 3);
}

TEST_CASE("percussion ghosts show in a band or at their pitches, b in the list choosing")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        const auto kit = song.addTrack("Kit");
                        song.updateTrack(kit,
                                         [](core::Track& t)
                                         {
                                             t.percussion = true;
                                             t.drumMap = core::generalMidiDrumMap();
                                         });
                        song.updateEvents(
                            kit,
                            [&](core::EventList& e)
                            {
                                e.insert({0, core::Note{36, 90, r.t.sixteenth()}});
                                e.insert({r.t.quarters(1), core::Note{38, 90, r.t.quarters(1)}});
                                e.insert({r.t.quarters(2), core::Note{36, 90, r.t.sixteenth()}});
                            });
                    });
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    const auto bass = r.document.song().tracks()[0]->id();
    const auto kit = r.document.song().tracks()[2]->id();
    const auto text = [&]
    {
        std::u32string all;
        for (const auto frame = r.ws.frame(); const auto& region : frame)
            for (const auto& run : region.text)
                all += run.text + U"|";
        return all;
    };

    // Behind a pitched track, the band: a row each for the snare and bass drum, and a tick of
    // one size for each hit.
    r.type(U"[g");
    REQUIRE(r.document.song().track(bass)->ghosts == std::vector{kit});
    auto ticks = bandTicks(r.ws);
    REQUIRE(ticks.size() == 3);
    CHECK(ghostsDrawn(r.ws).empty());
    CHECK(ticks[0].y < ticks[1].y); // the snare above
    CHECK(ticks[1].y == ticks[2].y);
    CHECK(ticks[1].x < ticks[0].x);
    CHECK(ticks[0].x < ticks[2].x);
    CHECK(contains(text(), U"|AS|BD1|"));

    // b turns them to their pitches as the list is open, Escape putting the band back.
    r.type(U",g");
    CHECK(contains(text(), U"b drums: in a band"));
    r.type(U"b");
    CHECK(contains(text(), U"b drums: at their pitches"));
    CHECK(bandTicks(r.ws).empty());
    CHECK(ghostsDrawn(r.ws).size() == 3);
    r.press(Key::of(NamedKey::Escape));
    CHECK(bandTicks(r.ws).size() == 3);
    CHECK_FALSE(r.document.song().track(bass)->ghostPercussion);
    r.type(U",gb");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghostsDrawn(r.ws).size() == 3);
    CHECK(r.document.song().track(bass)->ghostPercussion == core::GhostPercussion::Pitches);
    r.type(U"u");
    CHECK(bandTicks(r.ws).size() == 3);

    // With no percussion ticked, b has nothing to change.
    r.type(U",ga ab"); // all, the first off, all, then none
    r.press(Key::of(NamedKey::Escape));
    CHECK(bandTicks(r.ws).size() == 3);

    // Behind a percussion track, at their pitches until chosen.
    r.document.edit("Drums", {}, [&](core::Song& song)
                    { song.updateTrack(bass, [](core::Track& t) { t.percussion = true; }); });
    CHECK(bandTicks(r.ws).empty());
    CHECK(ghostsDrawn(r.ws).size() == 3);
}

TEST_CASE("the ghosts' band takes rows from the notes, leaving the cursor in view")
{
    Rolling r;
    r.document.edit("Add", {},
                    [&](core::Song& song)
                    {
                        const auto kit = song.addTrack("Kit");
                        song.updateTrack(kit, [](core::Track& t) { t.percussion = true; });
                        song.updateEvents(kit,
                                          [&](core::EventList& e)
                                          {
                                              for (std::uint8_t pitch = 36; pitch < 46; ++pitch)
                                                  e.insert({0, core::Note{pitch, 90, 10}});
                                          });
                    });
    // Down to the lowest row in view: the cursor's name is lit there.
    const auto lit = [&](std::u32string_view name)
    {
        for (const auto frame = r.ws.frame(); const auto& region : frame)
            for (const auto& run : region.text)
                if (run.text == name && run.style.background == Role::Cursor && run.y >= 0 &&
                    run.y + kCell.height <= region.bounds.height)
                    return true;
        return false;
    };
    r.type(U"gpC0");
    r.press(Key::of(NamedKey::Enter));
    r.type(U"gpC1");
    r.press(Key::of(NamedKey::Enter));
    r.type(U"gpC0");
    r.press(Key::of(NamedKey::Enter));
    REQUIRE(lit(U"C0"));
    r.type(U"[g");
    CHECK(!bandTicks(r.ws).empty());
    CHECK(bandTicks(r.ws).size() <= 6);
    CHECK(lit(U"C0"));
    // Never all ten in so short a window, however many are asked for.
    r.ws.setGhostDrums(24);
    CHECK(bandTicks(r.ws).size() < 10);
    CHECK(lit(U"C0"));
    // In a tall one, six until asked for more or fewer.
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    CHECK(bandTicks(r.ws).size() == 10);
    r.ws.setGhostDrums(6);
    CHECK(bandTicks(r.ws).size() == 6);
    r.ws.setGhostDrums(2);
    CHECK(bandTicks(r.ws).size() == 2);
    // A song opened later has as many.
    const auto kept = r.ws.leaveSong();
    r.ws.returnToSong(nullptr);
    CHECK(bandTicks(r.ws).size() == 2);
}

TEST_CASE("notes the settings being tried take away show as ghosts until they're settled")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    const auto bass = r.document.song().tracks()[0]->id();
    const auto all = r.document.song().events(bass);
    CHECK(ghostsDrawn(r.ws).empty());

    // Split, bar 1's G1 and E1: G1 and above going, a ghost where it was.
    r.type(U"!!yG1");
    r.press(Key::of(NamedKey::Enter));
    REQUIRE(r.document.song().events(bass).size() == all.size() - 1);
    CHECK(ghostsDrawn(r.ws).size() == 1);
    const auto place = ghostsDrawn(r.ws).front();
    // Shown even with other tracks' ghosts hidden, as it's no track's.
    r.ws.setGhosts(false);
    CHECK(ghostsDrawn(r.ws) == std::vector{place});
    // Escape, and it's the note again.
    r.press(Key::of(NamedKey::Escape));
    CHECK(r.document.song().events(bass) == all);
    CHECK(ghostsDrawn(r.ws).empty());
    // Kept, it's gone.
    r.type(U"!!yG1");
    r.press(Key::of(NamedKey::Enter));
    r.press(Key::of(NamedKey::Enter, kCtrl));
    CHECK(r.document.song().events(bass).size() == all.size() - 1);
    CHECK(ghostsDrawn(r.ws).empty());
}

TEST_CASE("the notes Filter's fields match show as ghosts until they're settled")
{
    Rolling r{GENERATE(core::kPpqn, core::Ppqn{96})};
    r.ws.resize(120 * kCell.width, 120 * kCell.height, kCell);
    r.type(U"!!f");
    CHECK(ghostsDrawn(r.ws).empty());
    r.type(U"G1");
    r.press(Key::of(NamedKey::Tab));
    CHECK(ghostsDrawn(r.ws).size() == 1);
    r.press(Key::of(NamedKey::Escape));
    CHECK(ghostsDrawn(r.ws).empty());
}

TEST_CASE("a folded view keeps the rows of notes the settings being tried take away")
{
    Rolling r;
    r.type(U"za");
    r.type(U"!!yG1");
    r.press(Key::of(NamedKey::Enter));
    CHECK(ghostsDrawn(r.ws).size() == 1);
}
