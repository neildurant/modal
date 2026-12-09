// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/lane_drawing.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

using namespace modal::ui;

namespace
{

// A lane 100 pixels wide and high, values 0 to 100 from its foot to its top, so a value's
// height is 100 less the value.
LaneValues lane(std::vector<LaneMark> marks, std::optional<int> held = std::nullopt)
{
    return {.area = {.width = 100, .lineWidth = 1, .low = 0, .high = 100, .top = 0, .floor = 100},
            .base = 100,
            .stemWidth = 2,
            .held = held,
            .lineRole = Role::Note,
            .lineAlpha = 110,
            .marks = std::move(marks),
            .fill = std::nullopt,
            .stemGap = 0};
}

LaneMark mark(int x, int value)
{
    return {.x = x,
            .value = value,
            .holds = true,
            .stem = true,
            .role = Role::Note,
            .stemAlpha = 160,
            .dot = LaneDot::Solid,
            .dotSize = 4};
}

bool has(const std::vector<Shape>& shapes, const Shape& shape)
{
    return std::ranges::find(shapes, shape) != shapes.end();
}

} // namespace

TEST_CASE("a lane's held line runs at each value until the next, stepping between them")
{
    Region region;
    addLaneValues(region, lane({mark(20, 50), mark(60, 30)}, 10));
    // From the left edge at the value held there, up to 50, then down to 30 to the lane's end.
    CHECK(has(region.under, {{0, 90, 20, 1}, Role::Note, 110}));
    CHECK(has(region.under, {{20, 50, 1, 41}, Role::Note, 110}));
    CHECK(has(region.under, {{20, 50, 40, 1}, Role::Note, 110}));
    CHECK(has(region.under, {{60, 50, 1, 21}, Role::Note, 110}));
    CHECK(has(region.under, {{60, 70, 40, 1}, Role::Note, 110}));
}

TEST_CASE("a lane has no held line before its first value if none is held from the left")
{
    Region region;
    addLaneValues(region, lane({mark(20, 50)}));
    CHECK_FALSE(std::ranges::any_of(region.under, [](const Shape& s) { return s.rect.x < 20; }));
    CHECK(has(region.under, {{20, 50, 80, 1}, Role::Note, 110}));
}

TEST_CASE("a lane's mark that doesn't hold leaves the line at the value before")
{
    // As a muted event is drawn but isn't heard.
    Region region;
    auto muted = mark(20, 50);
    muted.holds = false;
    muted.role = Role::Dim;
    addLaneValues(region, lane({muted}, 10));
    CHECK(has(region.under, {{0, 90, 100, 1}, Role::Note, 110}));
    CHECK(has(region.under, {{20, 50, 2, 50}, Role::Dim, 160}));
}

TEST_CASE("a lane's stems run from its base up or down to each value")
{
    Region region;
    auto values = lane({mark(20, 80), mark(60, 20)});
    values.base = 50; // as pitch bend's middle
    addLaneValues(region, values);
    CHECK(has(region.under, {{20, 20, 2, 30}, Role::Note, 160}));
    CHECK(has(region.under, {{60, 50, 2, 30}, Role::Note, 160}));
    // A value at the base still has a stem a pixel high.
    Region flat;
    values.marks = {mark(20, 50)};
    addLaneValues(flat, values);
    CHECK(has(flat.under, {{20, 50, 2, 1}, Role::Note, 160}));
}

TEST_CASE("a lane's dots are solid in their mark's colour, hollow, or left out")
{
    Region region;
    auto hollow = mark(60, 50);
    hollow.dot = LaneDot::Hollow;
    hollow.dotSize = 6;
    hollow.stem = false;
    auto none = mark(80, 50);
    none.dot = LaneDot::None;
    auto solid = mark(20, 50);
    solid.role = Role::Accent;
    addLaneValues(region, lane({solid, hollow, none}));
    // Centred on the stem, which is two pixels wide.
    CHECK(has(region.over, {{19, 48, 4, 4}, Role::Accent, 255}));
    // Cleared inside, with its four sides.
    CHECK(has(region.over, {{59, 48, 4, 4}, Role::Background, 255}));
    CHECK(has(region.over, {{58, 47, 6, 1}, Role::Note, 255}));
    CHECK(has(region.over, {{58, 52, 6, 1}, Role::Note, 255}));
    CHECK(has(region.over, {{58, 47, 1, 6}, Role::Note, 255}));
    CHECK(has(region.over, {{63, 47, 1, 6}, Role::Note, 255}));
    CHECK(region.over.size() == 6);
    // The hollow one has no stem; the one with no dot has.
    CHECK_FALSE(std::ranges::any_of(region.under, [](const Shape& s)
                                    { return s.rect.x == 60 && s.rect.width == 2; }));
    CHECK(has(region.under, {{80, 50, 2, 50}, Role::Note, 160}));
}

TEST_CASE("a lane's dots shrink as their neighbours crowd closer")
{
    // A thin line of a pixel: dots from 4 pixels, as close together, to 8, well apart.
    CHECK(laneDotSizes(std::vector<int>{}, 1).empty());
    CHECK(laneDotSizes(std::vector{50}, 1) == std::vector{8});
    CHECK(laneDotSizes(std::vector{0, 20, 26, 28}, 1) == std::vector{8, 6, 4, 4});
    // In proportion to a thicker line.
    CHECK(laneDotSizes(std::vector{0, 100}, 2) == std::vector{12, 12});
}

TEST_CASE("a lane's fill shades beneath the held line down to its base")
{
    Region region;
    auto values = lane({mark(20, 50)}, 10);
    values.fill = LaneFill{.role = Role::EventSign, .alpha = 60};
    addLaneValues(region, values);
    // Beneath the line at 10 to 20, and beneath the line at 50 from there.
    CHECK(has(region.under, {{0, 91, 20, 9}, Role::EventSign, 60}));
    CHECK(has(region.under, {{20, 51, 80, 49}, Role::EventSign, 60}));
    // A line at the base has nothing beneath it to fill.
    Region low;
    values.held = 0;
    values.marks.clear();
    addLaneValues(low, values);
    CHECK(low.under.size() == 1);
}

TEST_CASE("a lane's stems crowding closer than its gap are thinned to an even comb")
{
    Region region;
    auto values = lane({mark(10, 50), mark(11, 51), mark(12, 52), mark(13, 53), mark(14, 54),
                        mark(15, 55), mark(16, 56)});
    values.stemGap = 3;
    addLaneValues(region, values);
    std::vector<int> stems;
    for (const auto& shape : region.under)
    {
        if (shape.rect.width == 2)
            stems.push_back(shape.rect.x);
    }
    CHECK(stems == std::vector{10, 13, 16});
    // The held line still steps at every mark, and every dot is drawn.
    CHECK(has(region.under, {{11, 49, 1, 2}, Role::Note, 110}));
    CHECK(region.over.size() == 7);
}
