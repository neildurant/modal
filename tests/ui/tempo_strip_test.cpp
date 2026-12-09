// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/tempo_map.hpp>
#include <modal/ui/view_parts.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <optional>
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
    addTempoStrip(region, tempo, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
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
    addTempoStrip(whole, tempo, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
    // From the third quarter, the line held from the left edge at 60, and no stem for it.
    Region scrolled;
    const auto from = 3 * q;
    addTempoStrip(
        scrolled, tempo, from, 10 * q, 0, 1,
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
    addTempoStrip(region, tempo, 0, 10 * q, 0, 1, quarters(ppqn), kCell);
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
    addTempoStrip(region, tempo, 0, 8 * q, 0, 1, quarters(ppqn), kCell);
    const auto found = stems(region);
    REQUIRE(found.size() >= 10);
    CHECK(found.size() < 32);
    CHECK(std::ranges::adjacent_find(found, [](int a, int b) { return b - a < 3; }) == found.end());
}
