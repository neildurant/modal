// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/lane_drawing.hpp>

#include <algorithm>
#include <cstdlib>

namespace modal::ui
{

void addLaneValues(Region& lane, const LaneValues& values)
{
    const auto& area = values.area;
    const int stemWidth = values.stemWidth;
    std::optional<int> held = values.held;
    int heldX = 0; // where the value held was set
    auto line = values.heldLine;
    std::optional<int> stemX; // the last stem's
    const auto hold = [&](int to)
    {
        if (held && to > heldX)
        {
            const int y = area.y(*held);
            if (values.fill && values.base > y + area.lineWidth)
            {
                lane.under.push_back(
                    {{heldX, y + area.lineWidth, to - heldX, values.base - y - area.lineWidth},
                     line.value_or(values.fill->role),
                     values.fill->alpha});
            }
            lane.under.push_back({{heldX, y, to - heldX, area.lineWidth},
                                  line.value_or(values.lineRole),
                                  values.lineAlpha});
        }
    };
    for (const auto& mark : values.marks)
    {
        if (mark.holds)
        {
            hold(mark.x);
            if (held)
            {
                const int a = area.y(*held);
                const int b = area.y(mark.value);
                lane.under.push_back(
                    {{mark.x, std::min(a, b), area.lineWidth, std::abs(a - b) + area.lineWidth},
                     mark.line.value_or(values.lineRole),
                     values.lineAlpha});
            }
            line = mark.line;
            held = mark.value;
            heldX = mark.x;
        }
        const int y = area.y(mark.value);
        if (mark.stem && (!stemX || mark.x >= *stemX + values.stemGap))
        {
            stemX = mark.x;
            lane.under.push_back({{mark.x, std::min(y, values.base), stemWidth,
                                   std::max(std::abs(values.base - y), 1)},
                                  mark.role,
                                  mark.stemAlpha});
        }
        const Rect box{mark.x + stemWidth / 2 - mark.dotSize / 2, y - mark.dotSize / 2,
                       mark.dotSize, mark.dotSize};
        if (mark.dot == LaneDot::Solid)
        {
            lane.over.push_back({box, mark.role, 255});
        }
        else if (mark.dot == LaneDot::Hollow)
        {
            // Cleared inside, so it reads as hollow (decided after trial, 1 December 2026).
            const int t = std::max(area.lineWidth, 1);
            lane.over.push_back({{box.x + t, box.y + t, box.width - 2 * t, box.height - 2 * t},
                                 Role::Background,
                                 255});
            for (const Rect side : {Rect{box.x, box.y, box.width, t},
                                    Rect{box.x, box.y + box.height - t, box.width, t},
                                    Rect{box.x, box.y, t, box.height},
                                    Rect{box.x + box.width - t, box.y, t, box.height}})
            {
                lane.over.push_back({side, mark.role, 255});
            }
        }
    }
    hold(area.width);
}

std::vector<int> laneDotSizes(std::span<const int> xs, int lineWidth)
{
    const int smallDot = std::max(3 * lineWidth, 4);
    const int largeDot = 2 * smallDot;
    std::vector<int> sizes(xs.size(), smallDot);
    for (std::size_t i = 0; i < xs.size(); ++i)
    {
        int gap = largeDot;
        if (i > 0)
            gap = std::min(gap, xs[i] - xs[i - 1]);
        if (i + 1 < xs.size())
            gap = std::min(gap, xs[i + 1] - xs[i]);
        sizes[i] = std::clamp(gap, smallDot, largeDot);
    }
    return sizes;
}

} // namespace modal::ui
