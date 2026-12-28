// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/playback_transform.hpp>

#include <algorithm>
#include <cstddef>
#include <numeric>
#include <utility>
#include <vector>

namespace modal::core
{

std::optional<std::uint8_t> playbackPitch(std::uint8_t pitch, int transpose)
{
    const int result = pitch + transpose;
    if (result < 0 || result > 127)
    {
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(result);
}

std::uint8_t playbackVelocity(std::uint8_t velocity, int offset)
{
    return static_cast<std::uint8_t>(std::clamp(velocity + offset, 1, 127));
}

std::variant<QuantizedTrack, Refusal> playbackQuantized(const Song& song, const Track& track)
{
    return playbackQuantized(song, track, song.events(track.id()));
}

std::variant<QuantizedTrack, Refusal> playbackQuantized(const Song& song, const Track& track,
                                                        const EventList& events)
{
    const auto& quantize = track.quantize;
    const auto& meter = song.meter(track.id());
    const auto step = std::max<Tick>(quantize.grid.value_or(track.grid).toTicks(song.ppqn()), 1);
    const auto end = song.end();
    const auto nearest = [&](Tick tick)
    {
        const auto to = nearestGridLine(meter, tick, step, quantize.swing);
        return to < end ? to : tick;
    };
    QuantizeHow how{.strength = quantize.strength,
                    .move = quantize.move,
                    .step = [step](Tick) { return step; },
                    .nearestEnd = [&](Tick tick)
                    { return nearestGridLine(meter, tick, step, quantize.swing); }};
    const auto objects = song.chordObjects(track.id());
    std::vector<std::size_t> all(objects.size());
    std::iota(all.begin(), all.end(), std::size_t{0});
    auto chords = quantizeChordObjects(objects, all, nearest, how, [&](Tick tick)
                                       { return song.sectionStart(song.sectionAt(tick) + 1); });
    how.alsoMoved = std::move(chords.moved);
    auto result = quantizeAll(events, nearest, true, how);
    if (auto* quantized = std::get_if<QuantizedTrack>(&result))
    {
        if (chords.leftInPlace > 0)
        {
            quantized->firstLeft = quantized->leftInPlace == 0
                                       ? chords.firstLeft
                                       : std::min(quantized->firstLeft, chords.firstLeft);
            quantized->leftInPlace += chords.leftInPlace;
        }
        quantized->chords = std::move(chords.objects);
    }
    return result;
}

} // namespace modal::core
