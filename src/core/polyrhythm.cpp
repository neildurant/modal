// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/polyrhythm.hpp>

#include <algorithm>
#include <cassert>
#include <utility>

namespace modal::core
{

namespace
{

// The whole bar or beat a tick is in, or the whole range.
std::pair<Tick, Tick> spanAt(const MeterMap& meter, Tick tick, std::pair<Tick, Tick> range,
                             Polyrhythm::Over over)
{
    if (over == Polyrhythm::Over::Range)
        return range;
    const auto place = meter.toBarBeatTick(tick);
    if (over == Polyrhythm::Over::EachBar)
        return {meter.barStart(place.bar), meter.barStart(place.bar + 1)};
    return {tick - place.tick, meter.beatAtOrAfter(tick + 1)};
}

} // namespace

std::optional<std::vector<Event>> polyrhythmNotes(const MeterMap& meter, Tick from, Tick to,
                                                  const Polyrhythm& rhythm)
{
    assert(from >= 0 && from < to);
    assert(rhythm.notes >= 1 && rhythm.notes <= Polyrhythm::kMaxNotes);

    std::vector<Event> notes;
    for (Tick at = from; at < to;)
    {
        const auto [start, end] = spanAt(meter, at, {from, to}, rhythm.over);
        const Tick count = rhythm.notes;
        if (end - start < count)
            return std::nullopt;
        const auto place = [&](Tick note)
        { return start + (2 * note * (end - start) + count) / (2 * count); };
        for (Tick note = 0; note < count; ++note)
        {
            const Tick tick = place(note);
            if (tick < from || tick >= to)
                continue;
            Tick duration = std::min(place(note + 1), to) - tick;
            if (rhythm.length)
                duration = std::clamp(rhythm.length->toTicks(meter.ppqn()), Tick{1}, duration);
            notes.push_back({.tick = tick,
                             .data = Note{.pitch = rhythm.pitch,
                                          .velocity = rhythm.velocity,
                                          .duration = duration}});
        }
        at = end;
    }
    return notes;
}

} // namespace modal::core
