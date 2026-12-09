// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/frame.hpp>
#include <modal/ui/style.hpp>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace modal::ui
{

// Where a lane draws its values, in pixels from its top left: its width, a thin line's width,
// and the values from low at floor up to high at top.
struct LaneArea
{
    int width = 0;
    int lineWidth = 1;
    int low = 0;
    int high = 127;
    int top = 0;
    int floor = 0;

    int y(int value) const { return floor - (floor - top) * (value - low) / (high - low); }
};

enum class LaneDot : std::uint8_t
{
    None,
    Solid,  // in the mark's colour
    Hollow, // a ring, cleared inside, for a value that can't be edited
};

// A value to draw at x: whether the held line steps to it, a stem to it from the base in a
// colour and strength, and a dot of a size at it.
struct LaneMark
{
    int x = 0;
    int value = 0;
    bool holds = true;
    bool stem = true;
    Role role = Role::Note;
    std::uint8_t stemAlpha = 255;
    LaneDot dot = LaneDot::Solid;
    int dotSize = 0;
    // The colour of the held line and its fill from here to the next that steps it, where it
    // isn't the lane's own, as a tempo ramp's in the tempo strip.
    std::optional<Role> line = std::nullopt;
};

// A shade beneath the held line, down to the base.
struct LaneFill
{
    Role role = Role::Note;
    std::uint8_t alpha = 255;
};

// A lane's values: a line at the value each holds until the next, as it sounds, through the
// marks that step it, perhaps with a fill beneath it; and each mark's stem and dot. Stems
// closer than stemGap to the last drawn are left out, so where marks crowd they thin to an
// even comb.
struct LaneValues
{
    LaneArea area;
    int base = 0;            // where stems start: the lane's foot, or bend's middle
    int stemWidth = 2;       // a dot is centred on its stem
    std::optional<int> held; // the value held from the left edge, if any
    Role lineRole = Role::Note;
    std::uint8_t lineAlpha = 255;
    std::vector<LaneMark> marks; // in time order, on the page
    std::optional<LaneFill> fill;
    int stemGap = 0;
    std::optional<Role> heldLine = std::nullopt; // as a mark's line, for what's held from the left
};

// Draws the values: the held line, a hairline, and stems beneath the text; dots over it.
void addLaneValues(Region& lane, const LaneValues& values);

// The size of a dot at each of xs, in order: large where its neighbours are well apart, as
// most hand-placed values are, shrinking towards half that as they crowd closer, as in a
// recorded sweep, so the line's shape still shows (decided after trial, 1 December 2026).
std::vector<int> laneDotSizes(std::span<const int> xs, int lineWidth);

} // namespace modal::ui
