// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/event_text.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/ramp_fields.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <cctype>
#include <iterator>
#include <string>
#include <string_view>
#include <utility>

namespace modal::ui
{

namespace
{

// A typed number in a lane's values, a unit of them to each whole number: up to five digits,
// and where a unit is more than one, decimals down to it (96.5 BPM is 9650 hundredths).
std::optional<int> typedValue(std::string_view text, int unit)
{
    const auto digits = [](std::string_view s)
    {
        return std::ranges::all_of(s, [](char c)
                                   { return std::isdigit(static_cast<unsigned char>(c)); });
    };
    const auto point = text.find('.');
    const auto whole = text.substr(0, point);
    const auto fraction =
        point == std::string_view::npos ? std::string_view{} : text.substr(point + 1);
    int places = 0;
    for (int u = unit; u > 1; u /= 10)
        ++places;
    if (whole.size() > 5 || !digits(whole) || !digits(fraction) ||
        (whole.empty() && fraction.empty()) ||
        (point != std::string_view::npos && (fraction.empty() || std::ssize(fraction) > places)))
        return std::nullopt;
    int value = whole.empty() ? 0 : std::stoi(std::string{whole}) * unit;
    int scale = unit;
    for (const char c : fraction)
    {
        scale /= 10;
        value += (c - '0') * scale;
    }
    return value;
}

// A whole number typed into a field, or a change to one, as +5 or -5.
std::optional<int> typedNumber(std::string_view text, int current)
{
    while (!text.empty() && text.front() == ' ')
    {
        text.remove_prefix(1);
    }
    while (!text.empty() && text.back() == ' ')
    {
        text.remove_suffix(1);
    }
    const bool relative = !text.empty() && (text.front() == '+' || text.front() == '-');
    const auto digits = text.substr(relative ? 1 : 0);
    if (digits.empty() || digits.size() > 6 ||
        !std::ranges::all_of(digits, [](char c) { return c >= '0' && c <= '9'; }))
    {
        return std::nullopt;
    }
    const int number = std::stoi(std::string{digits});
    if (!relative)
    {
        return number;
    }
    return text.front() == '+' ? current + number : current - number;
}

bool isTempo(const core::Lane& lane)
{
    return lane.kind == core::Lane::Kind::Tempo;
}

// The values From and To can have, a tempo's in hundredths of a BPM.
std::pair<int, int> valueRange(const core::Lane& lane)
{
    return isTempo(lane) ? std::pair{ConductorLaneSource::kLowest, ConductorLaneSource::kHighest}
                         : std::pair{lane.lowest(), lane.highest()};
}

// Sets a whole number from what's typed, within a range; why not, if it can't be.
std::optional<std::string> setNumber(int& value, std::string_view text, int lowest, int highest,
                                     std::string_view what)
{
    const auto typed = typedNumber(text, value);
    if (!typed || *typed < lowest || *typed > highest)
        return std::string{what} + " goes from " + std::to_string(lowest) + " to " +
               std::to_string(highest);
    value = *typed;
    return std::nullopt;
}

} // namespace

std::optional<std::function<int(int)>> valueChange(std::string_view text, int lowest, int highest,
                                                   int unit)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    const bool percent = text.ends_with('%');
    if (percent)
        text.remove_suffix(1);
    // A value and a change after it, as typed after the value the prompt starts with (64+10):
    // the two together, a value.
    if (const auto at = text.find_first_of("+-", 1); at != std::string_view::npos && !percent)
    {
        const auto base = text.substr(0, at);
        const bool negative = base.starts_with('-');
        const auto number = typedValue(negative ? base.substr(1) : base, unit);
        const auto by = typedValue(text.substr(at + 1), unit);
        if (!number || !by)
            return std::nullopt;
        const int sum = (negative ? -1 : 1) * *number + (text[at] == '+' ? 1 : -1) * *by;
        return [sum, lowest, highest](int) { return std::clamp(sum, lowest, highest); };
    }
    const char sign =
        !text.empty() && (text.front() == '+' || text.front() == '-') ? text.front() : '\0';
    if (sign != '\0')
        text.remove_prefix(1);
    if (percent)
    {
        // A whole percentage, of whatever the value is.
        const auto number = typedValue(text, 1);
        if (!number || sign != '\0')
            return std::nullopt;
        return [number = *number](int value) { return (value * number + 50) / 100; };
    }
    const auto number = typedValue(text, unit);
    if (!number)
        return std::nullopt;
    if (sign == '+')
        return [number = *number](int value) { return value + number; };
    if (sign == '-')
        return [number = *number](int value) { return value - number; };
    if (*number < std::max(lowest, 0) || *number > highest)
        return std::nullopt;
    return [number = *number](int) { return number; };
}

std::optional<std::string> setRampField(core::ControllerRamp& ramp, std::string_view heading,
                                        std::string_view text)
{
    const bool tempo = isTempo(ramp.lane);
    if (heading == "From" || heading == "To")
    {
        auto& value = heading == "From" ? ramp.from : ramp.to;
        const auto [lowest, highest] = valueRange(ramp.lane);
        if (!tempo)
            return setNumber(value, text, lowest, highest, "A value");
        // In BPM, decimals allowed, as the tempo lane's values are.
        const auto change = valueChange(text, lowest, highest, ConductorLaneSource::kUnit);
        const auto changed = change ? std::optional{(*change)(value)} : std::nullopt;
        if (!changed || *changed < lowest || *changed > highest)
            return "A tempo goes from 1 to 1000 BPM";
        value = *changed;
        return std::nullopt;
    }
    if (heading == "Shape")
    {
        const auto shapes = rampShapes(ramp.lane);
        const auto it =
            std::ranges::find_if(shapes, [&](const auto& each) { return each.second == text; });
        if (it == shapes.end())
            return tempo ? "A tempo ramp's shape is linear, curve or S-curve"
                         : "A shape is linear, curve, S-curve or equal power";
        ramp.shape = it->first;
        return std::nullopt;
    }
    if (heading == "Amount")
        return setNumber(ramp.amount, text, -core::ControllerRamp::kMaxAmount,
                         core::ControllerRamp::kMaxAmount, "The amount");
    if (heading == "Density")
        return setNumber(ramp.density, text, 1, core::ControllerRamp::kMaxDensity, "The density");
    return std::string{heading} + " can't be changed";
}

bool stepRampField(core::ControllerRamp& ramp, std::string_view heading, int steps)
{
    if (heading == "From" || heading == "To")
    {
        // By 1, pitch bend's by 64 and a tempo by 1 BPM, within the lane's range.
        auto& value = heading == "From" ? ramp.from : ramp.to;
        const int unit = ramp.lane.kind == core::Lane::Kind::PitchBend ? 64
                         : isTempo(ramp.lane)                          ? ConductorLaneSource::kUnit
                                                                       : 1;
        const auto [lowest, highest] = valueRange(ramp.lane);
        value = std::clamp(value + steps * unit, lowest, highest);
    }
    else if (heading == "Shape")
    {
        const auto shapes = rampShapes(ramp.lane);
        const auto at = std::ranges::find(
            shapes, ramp.shape, &std::pair<core::ControllerRamp::Shape, std::string_view>::first);
        const auto size = static_cast<int>(shapes.size());
        const auto next = ((static_cast<int>(at - shapes.begin()) + steps) % size + size) % size;
        ramp.shape = shapes[static_cast<std::size_t>(next)].first;
    }
    else if (heading == "Amount")
        ramp.amount = std::clamp(ramp.amount + steps * 5, -core::ControllerRamp::kMaxAmount,
                                 core::ControllerRamp::kMaxAmount);
    else if (heading == "Density")
        ramp.density = std::clamp(ramp.density + steps, 1, core::ControllerRamp::kMaxDensity);
    else
        return false;
    return true;
}

std::string rampRefusal(const core::Song::RampEdit& edit, const core::Song& song,
                        const core::Lane& lane, std::optional<core::TrackId> track,
                        const core::MeterMap& meter)
{
    using Refusal = core::Song::RampRefusal;
    switch (edit.refusal)
    {
    case Refusal::Invalid:
        return std::string{"A ramp needs a length, "} +
               (isTempo(lane) ? "tempos from 1 to 1000 BPM" : "values in the lane's range") +
               ", an amount from -100 to 100 and a density from 1 to " +
               std::to_string(core::ControllerRamp::kMaxDensity);
    case Refusal::PastEnd:
        return "A ramp ends before the song does";
    case Refusal::CrossesSection:
        return "A ramp keeps to its section";
    case Refusal::Collides:
    {
        core::Tick at = 0;
        if (isTempo(lane) && edit.index < song.tempoRamps().size())
            at = song.tempoRamps()[edit.index].start;
        else if (!isTempo(lane) && track && edit.index < song.ramps(*track).size())
            at = song.ramps(*track)[edit.index].start;
        return "That would touch or overlap the ramp at " + positionText(meter, at);
    }
    case Refusal::Percussion: // only chord objects are refused for it
    case Refusal::NoTrack:
    case Refusal::NoRamp:
    case Refusal::None:
        break;
    }
    return "There's no ramp here";
}

} // namespace modal::ui
