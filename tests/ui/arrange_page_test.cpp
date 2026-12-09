// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/edit_track.hpp"

#include <modal/core/event.hpp>
#include <modal/core/song.hpp>
#include <modal/ui/arrange_page.hpp>
#include <modal/ui/demo_song.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// The demo song's page in a main area of 92 by 22 cells: 60 columns of timeline beside the
// track names and buttons, and 19 tracks' rows below the ruler.
ArrangePage page96x22()
{
    ArrangePage page{demoSong()};
    page.resize({0, kCell.height, 96 * kCell.width, 22 * kCell.height}, kCell);
    page.zoomBy(1); // to a half note to a column, as these tests measure
    return page;
}

// Moves as the test view's default key bindings do, with a count (0 for none).
void type(ArrangePage& page, std::u32string_view keys, int count = 0)
{
    const int n = std::max(count, 1);
    for (const char32_t key : keys)
    {
        switch (key)
        {
        case U'h':
            page.moveBars(-n);
            break;
        case U'l':
            page.moveBars(n);
            break;
        case U'j':
            page.moveTracks(n);
            break;
        case U'k':
            page.moveTracks(-n);
            break;
        case U'0':
            page.goToBar(1);
            break;
        case U'$':
            page.goToLastBar();
            break;
        case U'G':
            count > 0 ? page.goToBar(count) : page.goToLastBar();
            break;
        case U'+':
            page.zoomBy(-n);
            break;
        case U'-':
            page.zoomBy(n);
            break;
        default:
            FAIL("no such key in these tests");
        }
    }
}

// The shapes in a role across a track's row, in the timeline region.
std::vector<Shape> rowShapes(const ArrangePage& page, const Region& timeline, int track, Role role)
{
    std::vector<Shape> shapes;
    const int top = (page.rulerRows() + track) * kCell.height;
    for (const auto& shape : timeline.under)
    {
        if (shape.role == role && shape.rect.y >= top && shape.rect.y < top + kCell.height)
        {
            shapes.push_back(shape);
        }
    }
    return shapes;
}

bool isDensity(Role role)
{
    return role == Role::Density1 || role == Role::Density2 || role == Role::Density3 ||
           role == Role::Density4;
}

} // namespace

TEST_CASE("density goes from sparse to busy by the notes starting to a quarter note")
{
    const auto ppqn = core::kPpqn;
    const auto bar = core::NoteFraction{1, 1}.toTicks(ppqn); // four quarter notes
    CHECK(ArrangePage::density(0, bar, ppqn) == 0);
    CHECK(ArrangePage::density(1, bar, ppqn) == 1);
    CHECK(ArrangePage::density(2, bar, ppqn) == 1);
    CHECK(ArrangePage::density(3, bar, ppqn) == 2); // 0.75 to a quarter note
    CHECK(ArrangePage::density(5, bar, ppqn) == 2);
    CHECK(ArrangePage::density(6, bar, ppqn) == 3);
    CHECK(ArrangePage::density(11, bar, ppqn) == 3);
    CHECK(ArrangePage::density(12, bar, ppqn) == 4);
    CHECK(ArrangePage::density(64, bar, ppqn) == 4);
}

TEST_CASE("the arrangement's cursor moves by each track's bars, and between tracks in time")
{
    auto page = page96x22();
    const auto song = demoSong();
    const auto& drums = song.meter(song.tracks()[0]->id());

    type(page, U"l", 8); // to bar 9, the verse in 7/8
    CHECK(page.track() == 0);
    CHECK(page.bar() == 9);
    CHECK(page.time() == drums.barStart(9));

    // 32 quarter notes in, where the ostinato's bars start again with the verse: ten bars of
    // 3/4 and a 2/4 remainder bar make up the intro, so this is its bar 12.
    type(page, U"j", 6);
    CHECK(page.track() == 6);
    CHECK(page.bar() == 12);
    type(page, U"k", 6); // back where it was, since the time is kept
    CHECK(page.track() == 0);
    CHECK(page.bar() == 9);

    // Moving by the ostinato's bars moves the time: its remainder bar starts in the drums'
    // bar 8.
    type(page, U"j", 6);
    type(page, U"l");
    CHECK(page.bar() == 13);
    type(page, U"h", 2);
    CHECK(page.bar() == 11);
    type(page, U"k", 6);
    CHECK(page.bar() == 8);

    type(page, U"$");
    CHECK(page.bar() == 53);
    type(page, U"j", 6);
    CHECK(page.bar() == 68);
    type(page, U"$");
    CHECK(page.bar() == 69); // the last 3/4 bar, cut short by the song's end
    type(page, U"0");
    CHECK(page.bar() == 1);
    type(page, U"G", 20);
    CHECK(page.bar() == 20);
    type(page, U"G");
    CHECK(page.bar() == 69);

    type(page, U"j", 100);
    CHECK(page.track() == 13);
    type(page, U"h", 1000);
    CHECK(page.bar() == 1);
}

TEST_CASE("the arrangement scrolls in whole columns to keep the cursor's bar in view")
{
    auto page = page96x22();
    CHECK(page.leftTick() == 0);
    const auto column = ArrangePage::kZooms[page.zoom()].toTicks(core::kPpqn);

    type(page, U"$");
    CHECK(page.leftTick() > 0);
    CHECK(page.leftTick() % column == 0);
    // The song's end at the view's right edge: 205 quarter notes, in columns of two.
    CHECK(page.leftTick() == (103 - 60) * column);

    type(page, U"0");
    CHECK(page.leftTick() == 0);
}

TEST_CASE("zooming changes the time in a column, within its limits, and back to a quarter")
{
    ArrangePage page{demoSong()};
    page.resize({0, kCell.height, 92 * kCell.width, 22 * kCell.height}, kCell);
    CHECK(ArrangePage::kZooms[page.zoom()] == core::NoteFraction{1, 4});
    type(page, U"-");
    CHECK(page.zoom() == ArrangePage::kDefaultZoom + 1);
    type(page, U"-", 100);
    CHECK(page.zoom() == ArrangePage::kZooms.size() - 1);
    type(page, U"+", 100);
    CHECK(page.zoom() == 0);
    type(page, U"+");
    CHECK(page.zoom() == 0);
    page.resetZoom();
    CHECK(page.zoom() == ArrangePage::kDefaultZoom);
    type(page, U"+", 2);

    // Zoomed in, the view follows the cursor's bar, in the new zoom's columns.
    type(page, U"G", 30);
    const auto column = ArrangePage::kZooms[0].toTicks(core::kPpqn);
    CHECK(page.leftTick() % column == 0);
    CHECK(page.leftTick() <= page.time());
}

TEST_CASE("bars are drawn as blocks as wide as they are long, shaded by density")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    REQUIRE(frame.size() == 2); // the headers, then the timeline
    const auto& timeline = frame[1];
    CHECK(timeline.bounds == Rect{page.headerColumns() * kCell.width, kCell.height,
                                  60 * kCell.width, 22 * kCell.height});

    // Drums: eight bars of 4/4 at density 3, each two columns less a gap of one pixel, then
    // six bars of 7/8 at density 4, each one and three quarter columns.
    std::vector<Shape> blocks;
    for (const auto& shape : timeline.under)
    {
        const int top = page.rulerRows() * kCell.height;
        if (isDensity(shape.role) && shape.rect.y >= top && shape.rect.y < top + kCell.height)
        {
            blocks.push_back(shape);
        }
    }
    REQUIRE(blocks.size() >= 14);
    CHECK(blocks[0].role == Role::Density3);
    CHECK(blocks[0].rect.x == 1);
    CHECK(blocks[0].rect.width == 19);
    CHECK(blocks[1].rect.x == 21);
    CHECK(blocks[8].role == Role::Density4);
    CHECK(blocks[8].rect.x == 161);
    CHECK(blocks[9].rect.x == 161 + 17); // 17.5 pixels on, rounded down

    // The bass is silent in the intro: a thin line in each bar.
    const auto bass = rowShapes(page, timeline, 1, Role::BeatLine);
    REQUIRE(bass.size() >= 8);
    CHECK(bass[0].rect.height == 1);
    // Dim where it crosses the cursor's bar, the first, so as to show through the selection.
    const auto crossing = rowShapes(page, timeline, 1, Role::Dim);
    REQUIRE(crossing.size() == 1);
    CHECK(crossing[0].rect == bass[0].rect);

    // The empty tracks have dots.
    CHECK(rowShapes(page, timeline, 10, Role::Dim).size() >= 20);
    CHECK(std::ranges::none_of(timeline.under,
                               [&](const Shape& shape)
                               {
                                   return isDensity(shape.role) &&
                                          shape.rect.y >= (page.rulerRows() + 10) * kCell.height;
                               }));
}

TEST_CASE("labels are named in the ruler, with faint lines through it and every track")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    const auto& timeline = frame[1];
    const int tracksTop = page.rulerRows() * kCell.height;
    std::vector<int> lines;
    for (const auto& shape : timeline.under)
    {
        if (shape.role == Role::Label && shape.rect.y < tracksTop)
        {
            if (shape.rect.y == ArrangePage::kLabelRow * kCell.height)
            {
                lines.push_back(shape.rect.x);
            }
            CHECK(shape.rect.height == kCell.height); // a row of the ruler at a time
            CHECK(shape.alpha < 255);
        }
        else if (shape.role == Role::Label)
        {
            CHECK(shape.rect.y == tracksTop);
            CHECK(shape.rect.height == 14 * kCell.height);
            CHECK(shape.alpha < 255);
        }
    }
    // Intro at 0, the verse at bar 9 (16 columns), the chorus 21 quarter notes later, and
    // the bridge 50 after that; the second chorus is out of view.
    CHECK(lines == std::vector<int>{0, 160, 265, 515});

    // The sections are named on the strip, not in the labels' row, where only labels are: the
    // demo song has the one.
    int names = 0;
    for (const auto& run : timeline.text)
    {
        if (run.y == ArrangePage::kLabelRow * kCell.height && run.style.foreground == Role::Label)
        {
            CHECK(run.text.starts_with(U"Sounds change"));
        }
        names += run.y == ArrangePage::kSectionRow * kCell.height ? 1 : 0;
    }
    CHECK(names == 4);

    // The lines go on through the strip, over its blocks.
    const int strip = ArrangePage::kSectionRow * kCell.height;
    const auto block = std::ranges::find_if(timeline.under, [&](const Shape& shape)
                                            { return shape.role == Role::Panel; });
    REQUIRE(block != timeline.under.end());
    for (const int x : lines)
    {
        CHECK(std::any_of(
            block, timeline.under.end(), [&](const Shape& shape)
            { return shape.role == Role::Label && shape.rect.x == x && shape.rect.y == strip; }));
    }
}

namespace
{

// The text of the runs on a row of the ruler, in order.
std::vector<std::u32string> rulerText(const Region& timeline, int row)
{
    std::vector<std::u32string> texts;
    for (const auto& run : timeline.text)
    {
        if (run.y == row * kCell.height)
        {
            texts.push_back(run.text);
        }
    }
    return texts;
}

} // namespace

TEST_CASE("section names are cut short to their sections, or left out if there's no room")
{
    auto page = page96x22();
    type(page, U"-", 2); // eight quarter notes to a column
    Frame frame;
    page.addRegions(frame);
    // The intro, verse and bridge have room for fewer than three characters and an
    // ellipsis; the first chorus, twelve bars, has room for its whole name, and the second
    // for four characters; the outro starts too near the edge for any.
    CHECK(rulerText(frame[1], ArrangePage::kSectionRow) ==
          std::vector<std::u32string>{U"Chorus", U"Chor…"});
}

TEST_CASE("bars are numbered from bar 1 and each label, every so many bars")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    // The shortest bar, of 2/4, is ten pixels, and "53 " is thirty: every fourth bar, from
    // bar 1, the verse at 9, the chorus at 15 and the bridge at 28. Bar 27 would crowd 28.
    CHECK(rulerText(frame[1], page.numberRow()) ==
          std::vector<std::u32string>{U"1", U"5", U"9", U"13", U"15", U"19", U"23", U"28", U"32"});

    type(page, U"-", 2); // a 2/4 bar is now 2.5 pixels: every sixteenth bar
    frame.clear();
    page.addRegions(frame);
    CHECK(rulerText(frame[1], page.numberRow()) ==
          std::vector<std::u32string>{U"1", U"9", U"15", U"28", U"36", U"48"});
}

TEST_CASE("a meter change too short for its name is shown by a tick, not hiding the next")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    // The single bar of 2/4 is ten pixels, too narrow for "2/4", so the bridge's 3/4 shows.
    CHECK(rulerText(frame[1], ArrangePage::kMeterRow) ==
          std::vector<std::u32string>{U"4/4", U"7/8", U"4/4", U"3/4"});
    std::vector<int> ticks;
    for (const auto& shape : frame[1].under)
    {
        if (shape.role == Role::Dim && shape.rect.y > ArrangePage::kMeterRow * kCell.height &&
            shape.rect.y < (ArrangePage::kMeterRow + 1) * kCell.height)
        {
            ticks.push_back(shape.rect.x);
        }
    }
    CHECK(ticks == std::vector<int>{505}); // 101 quarter notes in

    type(page, U"+", 2); // a sixteenth to a column: the 2/4 bar is 80 pixels
    type(page, U"G", 27);
    frame.clear();
    page.addRegions(frame);
    const auto meters = rulerText(frame[1], ArrangePage::kMeterRow);
    CHECK(std::ranges::find(meters, U"2/4") != meters.end());
}

TEST_CASE("an empty track's dots are on its bar lines")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    const auto dots = rowShapes(page, frame[1], 10, Role::Dim);
    REQUIRE(dots.size() >= 2);
    CHECK(dots[0].rect.x == 0);
    CHECK(dots[1].rect.x == 20);
}

TEST_CASE("the cursor boxes its bar on all four sides")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    std::vector<Rect> sides;
    for (const auto& shape : frame[1].over)
    {
        if (shape.role == Role::Cursor)
        {
            sides.push_back(shape.rect);
        }
    }
    // Bar 1 of the drums, from 0 to the end of the gap after it at 21.
    const int y = page.rulerRows() * kCell.height;
    CHECK(sides ==
          std::vector<Rect>{{0, y, 21, 2}, {0, y + 18, 21, 2}, {0, y, 1, 20}, {20, y, 1, 20}});
}

TEST_CASE("a label's line through the ruler breaks only where text sits across it")
{
    // A label halfway through bar 1, which its meter and number run across.
    core::Song song;
    const auto id = song.addTrack("Piano");
    song.updateEvents(id, [&](core::EventList& events)
                      { events.insert({0, core::Note{60, 100, song.ppqn().quarter()}}); });
    song.setLabel(core::NoteFraction{1, 2}.toTicks(song.ppqn()), "Middle");
    ArrangePage page{song};
    page.resize({0, kCell.height, 92 * kCell.width, 22 * kCell.height}, kCell);
    page.zoomBy(1); // a half note to a column, so the label is ten pixels in
    Frame frame;
    page.addRegions(frame);

    std::vector<int> rows;
    for (const auto& shape : frame[1].under)
    {
        if (shape.role == Role::Label && shape.rect.x == 10 &&
            shape.rect.y < page.rulerRows() * kCell.height)
        {
            rows.push_back(shape.rect.y / kCell.height);
        }
    }
    // Beside its name and through the empty row below, but not through the section's name,
    // "4/4" or "1".
    CHECK(rows == std::vector<int>{ArrangePage::kLabelRow, ArrangePage::kSignRow});
}

TEST_CASE("the play-from marker and marks have a row of their own, laid out not to overlap")
{
    // A label halfway through bar 1, ten pixels in at a half note to a column.
    core::Song song;
    const auto id = song.addTrack("Piano");
    song.updateEvents(id, [&](core::EventList& events)
                      { events.insert({0, core::Note{60, 100, 16 * song.ppqn().quarter()}}); });
    const auto quarter = song.ppqn().quarter();
    const auto half = 2 * quarter;
    song.setLabel(half, "Middle");
    song.setMark({'b', half, std::nullopt, core::Mark::kNoPitch});
    song.setMark({'a', half + quarter, std::nullopt, core::Mark::kNoPitch}); // 5 pixels on
    song.setMark({'c', 4 * half, id, core::Mark::kNoPitch});
    song.setMark({'d', 4 * half + quarter, id, core::Mark::kNoPitch});
    ArrangePage page{song};
    page.resize({0, kCell.height, 92 * kCell.width, 22 * kCell.height}, kCell);
    page.zoomBy(1);
    using Runs = std::vector<std::pair<int, std::u32string>>;
    const auto row = [&](const Frame& frame, int y)
    {
        Runs runs;
        for (const auto& run : frame[1].text)
        {
            if (run.y == y)
            {
                runs.emplace_back(run.x, run.text);
            }
        }
        std::ranges::sort(runs);
        return runs;
    };
    Frame frame;
    page.addRegions(frame, half);
    // The label's name doesn't give way to the play-from marker, which is a row down, where
    // the marks go after it, each a tile on from the one before; the track's too.
    CHECK(row(frame, ArrangePage::kLabelRow * kCell.height) == Runs{{12, U"Middle"}});
    const int signs = ArrangePage::kSignRow * kCell.height;
    CHECK(row(frame, signs) == Runs{{10, U"▶"}, {21, U"b"}, {34, U"a"}, {47, U"c"}, {60, U"d"}});
    // Each letter on a tile of the text's colour, a pixel wider either side, a pixel apart.
    std::vector<Rect> tiles;
    for (const auto& shape : frame[1].under)
    {
        if (shape.role == Role::Text && shape.rect.y > signs && shape.rect.y < signs + kCell.height)
            tiles.push_back(shape.rect);
    }
    CHECK(tiles == std::vector<Rect>{{20, signs + 1, 12, 18},
                                     {33, signs + 1, 12, 18},
                                     {46, signs + 1, 12, 18},
                                     {59, signs + 1, 12, 18}});
    CHECK(std::ranges::all_of(frame[1].text,
                              [&](const TextRun& run)
                              {
                                  return run.y != signs || run.text == U"▶" ||
                                         run.style.foreground == Role::Background;
                              }));
    // The track's marks are dots in its row, at their times, each ringed in the background.
    const int y = page.rulerRows() * kCell.height;
    CHECK(row(frame, y).empty());
    std::vector<int> dots;
    std::size_t rings = 0;
    for (const auto& shape : frame[1].under)
    {
        if (shape.rect.y > y && shape.rect.y < y + kCell.height && shape.rect.width < kCell.width)
        {
            if (shape.role == Role::Text)
            {
                dots.push_back(shape.rect.x);
            }
            rings += shape.role == Role::Background ? 1 : 0;
        }
    }
    CHECK(dots == std::vector<int>{43, 48}); // a pixel clear of the line
    CHECK(rings == 2);
    for (const auto& number : rulerText(frame[1], page.numberRow()))
    {
        CHECK(number != U"▶");
    }
}

TEST_CASE("marks at one time are lettered in the order of their rows, from the top")
{
    core::Song song;
    const auto first = song.addTrack("Bass");
    const auto second = song.addTrack("Drums");
    const auto bar = song.ppqn().whole();
    song.setMark({'a', bar, second, core::Mark::kNoPitch});
    song.setMark({'b', bar, first, core::Mark::kNoPitch});
    song.setMark({'c', bar, std::nullopt, core::Mark::kNoPitch});
    ArrangePage page{song};
    page.resize({0, kCell.height, 92 * kCell.width, 22 * kCell.height}, kCell);
    Frame frame;
    page.addRegions(frame);
    std::u32string letters;
    for (const auto& run : frame[1].text)
    {
        if (run.y == ArrangePage::kSignRow * kCell.height)
        {
            letters += run.text;
        }
    }
    CHECK(letters == U"cba");
}

TEST_CASE("a label at a section's start is named in the labels' row")
{
    core::Song song;
    song.addTrack("Piano");
    song.setLabel(0, "Top");
    ArrangePage page{song};
    page.resize({0, kCell.height, 92 * kCell.width, 22 * kCell.height}, kCell);
    Frame frame;
    page.addRegions(frame);
    CHECK(rulerText(frame[1], ArrangePage::kLabelRow) == std::vector<std::u32string>{U"Top"});
}

TEST_CASE("the view glides under the playhead, which stays a third of the way across")
{
    auto page = page96x22(); // a half note to a column
    const auto quarter = core::kPpqn.quarter();
    page.showTime(60 * quarter, true);
    const auto left = page.leftTick();
    REQUIRE(left > 0);
    // Moving on by less than a column, the view moves exactly as far, not a column at a time.
    page.showTime(60 * quarter + quarter / 3, true);
    CHECK(page.leftTick() == left + quarter / 3);
    // Elsewhere, such as for the strip's cursor, the view starts at a column.
    page.showTime(90 * quarter + quarter / 3);
    CHECK(page.leftTick() % (2 * quarter) == 0);
}

TEST_CASE("narrow bars lose their gaps")
{
    auto page = page96x22();
    type(page, U"-", 2); // two whole notes to a column: a bar of 4/4 is five pixels
    Frame frame;
    page.addRegions(frame);
    const auto drums = rowShapes(page, frame[1], 0, Role::Density3);
    REQUIRE(drums.size() >= 2);
    CHECK(drums[0].rect.x == 0);
    CHECK(drums[0].rect.width == 5);
    CHECK(drums[1].rect.x == 5);
}

TEST_CASE("centring puts the cursor's bar and track in the middle of the view")
{
    auto page = page96x22(); // 60 columns of two quarter notes, 19 tracks' rows
    type(page, U"G", 30);    // bar 30, from 109 quarter notes, of three
    CHECK(page.leftTick() == 0);
    page.centre();
    // The bar's middle, 110.5 quarter notes in, less 60 quarter notes, in whole columns.
    const auto column = ArrangePage::kZooms[page.zoom()].toTicks(core::kPpqn);
    CHECK(page.leftTick() == 25 * column);
    CHECK(page.topTrack() == 0); // all 14 tracks fit

    type(page, U"0");
    page.centre();
    CHECK(page.leftTick() == 0); // no further left than the start
}

TEST_CASE("a page of the arrangement is as many of the cursor's track's bars as are wholly in view")
{
    auto page = page96x22(); // 120 quarter notes in view
    const auto song = demoSong();
    const auto right = 120 * core::kPpqn.quarter();
    for (const std::size_t track : {std::size_t{0}, std::size_t{6}}) // 4/4 and 7/8; 3/4
    {
        const auto& meter = song.meter(song.tracks()[track]->id());
        page.setCursor(track, 0);
        const auto bars = page.barsInView();
        INFO("track " << track);
        CHECK(meter.barStart(bars + 1) <= right); // the last of them ends in view
        CHECK(meter.barStart(bars + 2) > right);  // the next doesn't
    }
}

TEST_CASE("the arrangement's status shows the track, bar, meter and zoom")
{
    auto page = page96x22();
    type(page, U"l", 8);
    type(page, U"j", 6);
    CHECK(page.status() == "track 7  bar 12/69  3/4  zoom 1/2");
}

TEST_CASE("scrolling by bars keeps the cursor exactly where it is on screen")
{
    auto page = page96x22(); // 60 columns of two quarter notes: 120 quarter notes in view
    const auto song = demoSong();
    const auto& ostinato = song.meter(song.tracks()[6]->id()); // 3/4, from each section

    // At the start the view can't scroll left, so the cursor just moves.
    page.scrollBars(-1);
    CHECK(page.bar() == 1);
    CHECK(page.leftTick() == 0);

    // In the middle, the view moves as far as the cursor, by bars that aren't whole columns.
    type(page, U"j", 6);
    page.goToBar(10);
    const auto onScreen = [&] { return page.time() - page.leftTick(); };
    const auto before = onScreen();
    page.scrollBars(1);
    CHECK(page.bar() == 11);
    CHECK(page.leftTick() == ostinato.barStart(11) - ostinato.barStart(10)); // 3 quarters
    CHECK(onScreen() == before);
    page.scrollBars(3);
    CHECK(page.bar() == 14);
    CHECK(onScreen() == before);
    page.scrollBars(-4);
    CHECK(page.leftTick() == 0);
    CHECK(onScreen() == before);

    // Near the end, the view scrolls only as far as the song's end at its right edge (86
    // quarter notes in, the last 120 of 205 rounded up to columns), and the cursor moves on.
    page.goToBar(40);
    page.scrollBars(100);
    CHECK(page.bar() == 69);
    CHECK(page.leftTick() == 86 * core::kPpqn.quarter());
}

TEST_CASE("the track column's heading sits directly above the names, Sections beside the strip")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    const auto find = [&](std::u32string_view text)
    {
        return std::ranges::find_if(frame[0].text, [&](const TextRun& candidate)
                                    { return candidate.text.find(text) != candidate.text.npos; });
    };
    const auto rowOf = [&](std::u32string_view text)
    {
        const auto run = find(text);
        REQUIRE(run != frame[0].text.end());
        return run->y / kCell.height;
    };
    // The strip at the top, the largest division; bar numbers at the foot, above the bars.
    CHECK(rowOf(U"Sections") == ArrangePage::kSectionRow);
    CHECK(ArrangePage::kSectionRow == 0);
    CHECK(rowOf(U"Trk Name") == page.numberRow());
    CHECK(page.numberRow() + 1 == page.rulerRows());
    CHECK(rowOf(decodeUtf8(demoSong().tracks()[0]->name)) == page.rulerRows());
    // No title, which the window's title bar and the song tabline show.
    CHECK(find(decodeUtf8(demoSong().title)) == frame[0].text.end());
}

TEST_CASE("the tempo strip shows between the meters and the bar numbers where the tempo changes")
{
    // The tempo strip's shapes in a row, and any tempo signs left in the marks' row.
    const auto strip = [](const Region& timeline, int row)
    {
        return std::ranges::count_if(timeline.under,
                                     [&](const Shape& shape)
                                     {
                                         return shape.role == Role::EventSign &&
                                                shape.rect.y >= row * kCell.height &&
                                                shape.rect.y < (row + 1) * kCell.height;
                                     });
    };
    const auto signs = [](const Region& timeline)
    {
        return std::ranges::count_if(timeline.text,
                                     [](const TextRun& run)
                                     {
                                         return run.y == ArrangePage::kSignRow * kCell.height &&
                                                run.style.foreground == Role::EventSign;
                                     });
    };
    auto page = page96x22(); // the demo song, to its slower bridge
    Frame frame;
    page.addRegions(frame);
    CHECK(page.tempoRows() == 1);
    CHECK(strip(frame[1], ArrangePage::kTempoRow) > 0);
    CHECK(signs(frame[1]) == 0);
    CHECK(ArrangePage::kMeterRow + 1 == ArrangePage::kTempoRow);
    CHECK(rulerText(frame[1], ArrangePage::kMeterRow).front() == U"4/4");
    CHECK(page.numberRow() == ArrangePage::kTempoRow + 1);

    // A song whose tempo stays the same has none, the bar numbers moving up.
    auto song = demoSong();
    song.updateTempo([](core::TempoMap& tempo) { tempo = core::TempoMap{tempo.ppqn()}; });
    ArrangePage steady{song};
    steady.resize({0, kCell.height, 96 * kCell.width, 22 * kCell.height}, kCell);
    Frame steadyFrame;
    steady.addRegions(steadyFrame);
    CHECK(steady.tempoRows() == 0);
    CHECK(steady.numberRow() == ArrangePage::kTempoRow);
    CHECK(steady.rulerRows() == page.rulerRows() - 1);
    CHECK(std::ranges::none_of(steadyFrame[1].under,
                               [](const Shape& shape) { return shape.role == Role::EventSign; }));
}

TEST_CASE("the track rows are shaded across the names and bars, with no line between them")
{
    auto page = page96x22();
    Frame frame;
    page.addRegions(frame);
    REQUIRE(frame.size() == 2);
    const auto& headers = frame[0];
    const auto& timeline = frame[1];
    const int top = page.rulerRows() * kCell.height;
    const auto tracks = static_cast<int>(demoSong().tracks().size());
    for (const auto& run : headers.text)
    {
        CHECK(run.text.find(U'│') == std::u32string::npos);
        // Within the track column: the grid's cells beyond it are under the timeline.
        if (run.x < page.headerColumns() * kCell.width && run.y >= top &&
            run.y < top + tracks * kCell.height && run.style.background != Role::Cursor)
        {
            CHECK(run.style.background == Role::TrackRows);
        }
        if (run.y < top) // the ruler stays on the background
        {
            CHECK(run.style.background != Role::TrackRows);
        }
    }
    // Behind every track's bars, from the first row to the last, under everything else.
    REQUIRE_FALSE(timeline.under.empty());
    CHECK(timeline.under.front() ==
          Shape{{0, top, timeline.bounds.width, tracks * kCell.height}, Role::TrackRows, 255});
}

TEST_CASE("a quiet bar's line is brighter only where the selection or cursor's bar covers it")
{
    auto page = page96x22();
    const int thickness = std::max(kCell.height / 16, 1);
    const auto brightRows = [&](std::optional<ArrangePage::Selected> selected)
    {
        Frame frame;
        page.addRegions(frame, std::nullopt, selected);
        std::vector<int> rows;
        for (const auto& shape : frame[1].under)
        {
            if (shape.role == Role::Dim && shape.rect.height == thickness &&
                shape.rect.width != thickness)
            {
                rows.push_back(shape.rect.y / kCell.height - page.rulerRows());
            }
        }
        std::ranges::sort(rows);
        const auto [first, last] = std::ranges::unique(rows);
        rows.erase(first, last);
        return rows;
    };
    // The cursor's bar spans every track, so some quiet bars there are brightened.
    REQUIRE(brightRows(std::nullopt).size() > 1);
    // A box of one track brightens that track's alone.
    const auto all = brightRows(std::nullopt);
    const auto track = static_cast<std::size_t>(all.front());
    const auto rows = brightRows(ArrangePage::Selected{track, track, 0, page.rightTick()});
    CHECK(rows == std::vector<int>{all.front()});
}
