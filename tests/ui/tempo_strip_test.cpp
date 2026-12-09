// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/ramp.hpp>
#include <modal/core/tempo_map.hpp>
#include <modal/ui/view_parts.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
#include <utility>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

// A hairline of a pixel, so a stem is a pixel wide and a strip a row high draws its line between
// heights 2 and 17, its stems and fill reaching down to 19.
constexpr CellSize kCell{10, 20};

// Ten pixels to a quarter note.
auto quarters(core::Ppqn ppqn)
{
    return [q = ppqn.quarter()](core::Tick tick) { return static_cast<int>(tick * 10 / q); };
}

// The strip's thin lines at its changes, by where they are.
std::vector<int> stems(const Region& region)
{
    std::vector<int> found;
    for (const auto& shape : region.under)
    {
        if (shape.role == Role::EventSign && shape.alpha == 150)
            found.push_back(shape.rect.x);
    }
    return found;
}

// The height of the held line where it runs across x.
std::optional<int> lineAt(const Region& region, int x)
{
    for (const auto& shape : region.under)
    {
        if (shape.role == Role::EventSign && shape.alpha == 255 && shape.rect.height == 1 &&
            shape.rect.x <= x && shape.rect.right() > x)
            return shape.rect.y;
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("a tempo changes where it's heard to, not where it starts or repeats itself")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn};
    CHECK_FALSE(tempoChanges(tempo));
    // As a section starting at the tempo already playing.
    tempo.set(4 * q, core::Tempo::fromBpm(120));
    CHECK_FALSE(tempoChanges(tempo));
    tempo.set(8 * q, core::Tempo::fromBpm(96));
    CHECK(tempoChanges(tempo));
}

TEST_CASE("the tempo strip has a thin line at each change of tempo, up to the graph line")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    tempo.set(2 * q, core::Tempo::fromBpm(60));
    tempo.set(4 * q, core::Tempo::fromBpm(60)); // a repeat: no change
    tempo.set(6 * q, core::Tempo::fromBpm(90));
    Region region;
    addTempoStrip(region, tempo, {}, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
    // None at the start, which every song has.
    CHECK(stems(region) == std::vector{20, 60});
    // The fastest at the top, the slowest at the foot, the stems reaching up to the line.
    CHECK(lineAt(region, 10) == 2);
    CHECK(lineAt(region, 30) == 17);
    CHECK(lineAt(region, 70) == 10);
    CHECK(std::ranges::any_of(region.under, [](const Shape& shape)
                              { return shape.alpha == 150 && shape.rect == Rect{60, 10, 1, 9}; }));
    // A faint fill beneath it, to the foot.
    CHECK(std::ranges::any_of(region.under, [](const Shape& shape)
                              { return shape.alpha == 60 && shape.rect == Rect{60, 11, 40, 8}; }));
}

TEST_CASE("the tempo strip draws a tempo at the same height wherever the view is scrolled")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    tempo.set(2 * q, core::Tempo::fromBpm(60));
    tempo.set(8 * q, core::Tempo::fromBpm(100));
    Region whole;
    addTempoStrip(whole, tempo, {}, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
    // From the third quarter, the line held from the left edge at 60, and no stem for it.
    Region scrolled;
    const auto from = 3 * q;
    addTempoStrip(
        scrolled, tempo, {}, from, 10 * q, 0, 1,
        [&](core::Tick tick) { return quarters(ppqn)(tick - from); }, kCell);
    CHECK(lineAt(scrolled, 0) == lineAt(whole, 30));
    CHECK(lineAt(scrolled, 60) == lineAt(whole, 90));
    CHECK(stems(scrolled) == std::vector{50});
}

TEST_CASE("the tempo strip's scale spans at least 20 BPM, so a slight change stays slight")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    tempo.set(4 * q, core::Tempo::fromBpm(122));
    Region region;
    addTempoStrip(region, tempo, {}, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
    // Neither at the top nor the foot, and only a pixel or two apart; but a stem shows it.
    const auto before = lineAt(region, 10);
    const auto after = lineAt(region, 50);
    REQUIRE(before);
    REQUIRE(after);
    CHECK(*before - *after <= 2);
    CHECK(*after > 2);
    CHECK(*before < 17);
    CHECK(stems(region) == std::vector{40});
}

TEST_CASE("the tempo strip's lines thin to a comb where changes crowd, as in a ramp")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    // A change every 1/32 note over a bar, ten pixels to a quarter: a pixel or so apart.
    for (int i = 1; i <= 32; ++i)
        tempo.set(i * q / 8, core::Tempo::fromBpm(120 - i));
    Region region;
    addTempoStrip(region, tempo, {}, 0, 8 * q, 0, 1, quarters(ppqn), kCell);
    const auto found = stems(region);
    REQUIRE(found.size() >= 10);
    CHECK(found.size() < 32);
    CHECK(std::ranges::adjacent_find(found, [](int a, int b) { return b - a < 3; }) == found.end());
}

namespace
{

// The values the strip shows, each with where it is.
std::vector<std::pair<int, std::u32string>> valuesOf(const Region& region)
{
    std::vector<std::pair<int, std::u32string>> found;
    for (const auto& run : region.text)
        found.emplace_back(run.x, run.text);
    return found;
}

} // namespace

TEST_CASE("the large tempo strip has each held tempo's value above its line, where there's room")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    tempo.set(2 * q, core::Tempo::fromBpm(60));
    tempo.set(4 * q, core::Tempo::fromBpm(60)); // a repeat, the stretch running on through it
    tempo.set(6 * q, core::Tempo::fromBpm(96.5));
    // Forty pixels to a quarter note.
    const auto wide = [q](core::Tick tick) { return static_cast<int>(tick * 40 / q); };
    Region region;
    addTempoStrip(region, tempo, {}, 0, 10 * q, 0, kLargeTempoStripRows, wide, kCell);
    // Two pixels in from each stretch's start; the line's top row the fastest, the values
    // above their lines, the top one in the row kept for them.
    CHECK(valuesOf(region) ==
          std::vector<std::pair<int, std::u32string>>{{2, U"120"}, {82, U"60"}, {242, U"96.5"}});
    REQUIRE(region.text.size() == 3);
    CHECK(region.text[0].y == 0);
    CHECK(region.text[0].y + kCell.height == lineAt(region, 10));
    CHECK(region.text[1].y + kCell.height == lineAt(region, 100));
    CHECK(region.text[2].style.foreground == Role::Dim);

    // A row high, none.
    Region small;
    addTempoStrip(small, tempo, {}, 0, 10 * q, 0, 1, wide, kCell);
    CHECK(small.text.empty());
}

TEST_CASE("the large tempo strip leaves out values with too little room, as in a ramp")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    // A ramp of a change every 1/32 note over a bar from the sixth quarter, then 80 held.
    for (int i = 1; i <= 32; ++i)
        tempo.set(5 * q + i * q / 8, core::Tempo::fromBpm(120 - static_cast<double>(i) * 40 / 32));
    // Ten pixels to a quarter: 120 has fifty pixels, room for its value and a gap; the ramp's
    // tempos have a pixel or so each, and 80 the thirty to the end, too few.
    Region region;
    addTempoStrip(region, tempo, {}, 0, 12 * q, 0, kLargeTempoStripRows, quarters(ppqn), kCell);
    CHECK(valuesOf(region) == std::vector<std::pair<int, std::u32string>>{{2, U"120"}});
    // Zoomed in, the stretches widen: 80 has room now, the ramp's still none.
    const auto wide = [q](core::Tick tick) { return static_cast<int>(tick * 40 / q); };
    Region zoomed;
    addTempoStrip(zoomed, tempo, {}, 0, 12 * q, 0, kLargeTempoStripRows, wide, kCell);
    CHECK(valuesOf(zoomed) ==
          std::vector<std::pair<int, std::u32string>>{{2, U"120"}, {362, U"80"}});
}

TEST_CASE("the tempo strip draws a ramp that plays in the accent colour, and not a baked one")
{
    const auto ppqn = MODAL_ANY_PPQN();
    const auto q = ppqn.quarter();
    core::TempoRamp ramp{.start = 2 * q,
                         .length = 4 * q,
                         .from = core::Tempo::fromBpm(120),
                         .to = core::Tempo::fromBpm(80)};
    core::TempoMap tempo{ppqn, core::Tempo::fromBpm(120)};
    for (const auto& change : core::tempoRampChanges(ramp, ppqn))
        tempo.set(change.tick, change.tempo);
    // Where the strip's accent-coloured shapes start and end.
    const auto accent = [&](std::vector<core::TempoRamp> ramps, core::Tick from = 0)
    {
        Region region;
        addTempoStrip(
            region, tempo, ramps, from, 10 * q, 0, 1,
            [&](core::Tick tick) { return quarters(ppqn)(tick - from); }, kCell);
        std::optional<std::pair<int, int>> span;
        for (const auto& shape : region.under)
            if (shape.role == Role::Accent)
                span = {std::min(span ? span->first : shape.rect.x, shape.rect.x),
                        std::max(span ? span->second : 0, shape.rect.right())};
        return span;
    };
    // From its start, though the tempo doesn't change there, to its end, and no further.
    CHECK(accent({ramp}) == std::pair{20, 60});
    // Scrolled into the middle of it, from the left edge.
    CHECK(accent({ramp}, 4 * q) == std::pair{0, 20});
    // Baked, the same changes are ordinary ones; muted, a ramp isn't what plays.
    CHECK_FALSE(accent({}));
    ramp.muted = true;
    CHECK_FALSE(accent({ramp}));
}
