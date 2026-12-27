// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/ramp_fields.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdlib>
#include <iterator>
#include <string>
#include <utility>

namespace modal::ui
{

namespace
{

constexpr std::array kShapes{core::ChordObject::Shape::None, core::ChordObject::Shape::Close,
                             core::ChordObject::Shape::Spread, core::ChordObject::Shape::Drop2,
                             core::ChordObject::Shape::Drop3};

std::string_view trimmed(std::string_view text)
{
    while (!text.empty() && text.front() == ' ')
        text.remove_prefix(1);
    while (!text.empty() && text.back() == ' ')
        text.remove_suffix(1);
    return text;
}

// Whether a chord typed says its tensions, C7alt(b9): a number after alt, before any bass.
bool saysTensions(std::string_view text)
{
    text = text.substr(0, text.rfind('/'));
    const auto alt = text.find_last_of("tT");
    return alt != std::string_view::npos &&
           text.find_first_of("0123456789", alt) != std::string_view::npos;
}

} // namespace

Inspection chordObjectInspection(const core::ChordObject& object, std::span<const int> pitches,
                                 const core::MeterMap& meter, core::Ppqn ppqn, const core::Key* key,
                                 const core::Key* notesKey, core::OwnChords own)
{
    Inspection result;
    result.kind = "Chord";
    result.muted = object.muted;
    const auto add = [&](std::string heading, std::string value, bool editable = true)
    {
        result.fields.push_back(
            {.heading = std::move(heading), .value = std::move(value), .editable = editable});
    };
    add("Chord", core::chordText(object.chord, key, own));
    if (object.chord.altered)
    {
        // The usual ones listed, and any others typed.
        add("Tensions", core::tensionsText(object.chord));
        for (const auto tensions : core::usualTensions())
            result.fields.back().choices.emplace_back(tensions);
        result.fields.back().suggestions = true;
    }
    add("Start", positionText(meter, object.start));
    add("Length", lengthText(object.length, ppqn, meter.signatureAt(object.start)));
    add("Register", core::pitchName(static_cast<std::uint8_t>(object.registerPitch), notesKey));
    add("Inversion", (object.inversion > 0 ? "+" : "") + std::to_string(object.inversion));
    add("Shape", std::string{core::toString(object.shape)});
    for (const auto shape : kShapes)
        result.fields.back().choices.emplace_back(core::toString(shape));
    add("Leading", object.nearest ? "nearest" : "off");
    result.fields.back().choices = {"off", "nearest"};
    add("Velocity", std::to_string(object.velocity));
    std::string notes;
    for (const int pitch : pitches)
    {
        notes += (notes.empty() ? "" : " ") +
                 core::pitchName(static_cast<std::uint8_t>(pitch), notesKey);
    }
    add("Notes", notes, false);
    return result;
}

std::optional<std::string> setChordObjectField(core::ChordObject& object, std::string_view heading,
                                               std::string_view text, const core::MeterMap& meter,
                                               core::OwnChords own)
{
    text = trimmed(text);
    if (heading == "Start" || heading == "Length")
    {
        // As a note's are typed: a position, or a length as bars:beats:ticks or a note value.
        const core::Event as{object.start, core::Note{60, 100, object.length}};
        const auto changed =
            setInspectorField(as, heading == "Start" ? "Position" : "Length", text, meter);
        if (const auto* why = std::get_if<std::string>(&changed))
            return *why;
        const auto& event = std::get<core::Event>(changed);
        object.start = event.tick;
        object.length = std::get<core::Note>(event.data).duration;
        return std::nullopt;
    }
    if (heading == "Chord")
    {
        const auto chord = core::parseChord(text, own);
        if (!chord)
            return "Not a chord: " + std::string{text} + "; type its name, as Am7 or G/B";
        // One altered dominant typed over another keeps its tensions, a field of their own,
        // unless it says others.
        const bool kept = object.chord.altered && chord->altered && !saysTensions(text);
        const auto tensions = core::tensionsText(object.chord);
        object.chord = kept ? core::withTensions(*chord, tensions).value_or(*chord) : *chord;
        return std::nullopt;
    }
    if (heading == "Tensions")
    {
        const auto chord = core::withTensions(object.chord, text);
        if (!chord)
            return std::string{"Tensions are from b9, #9, b5 or #11, and #5 or b13, as b9 #5"};
        object.chord = *chord;
        return std::nullopt;
    }
    if (heading == "Register")
    {
        if (const auto pitch = core::parsePitch(text))
        {
            object.registerPitch = *pitch;
            return std::nullopt;
        }
        const auto change = valueChange(text, 0, 127);
        if (!change || text.empty() || (text.front() != '+' && text.front() != '-'))
            return std::string{"A register is a note, as G#2, or a change in semitones, as +5"};
        const int to = (*change)(object.registerPitch);
        if (to < 0 || to > 127)
            return std::string{"That would take it out of range"};
        object.registerPitch = to;
        return std::nullopt;
    }
    if (heading == "Inversion")
    {
        // As it's shown, +1 or -2, a number rather than a change, as it's so small.
        auto digits = text.starts_with('+') ? text.substr(1) : text;
        int to = 0;
        const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), to);
        if (digits.empty() || error != std::errc{} || end != digits.data() + digits.size() ||
            std::abs(to) > core::ChordObject::kMaxInversion)
            return std::string{"An inversion is a number from -3 to 3"};
        object.inversion = to;
        return std::nullopt;
    }
    if (heading == "Shape")
    {
        const auto shape = core::parseChordShape(text);
        if (!shape)
            return std::string{"A shape is none, close, spread, drop-2 or drop-3"};
        object.shape = *shape;
        return std::nullopt;
    }
    if (heading == "Leading")
    {
        if (text != "off" && text != "nearest")
            return std::string{"Leading is off or nearest"};
        object.nearest = text == "nearest";
        return std::nullopt;
    }
    if (heading == "Velocity")
    {
        const auto change = valueChange(text, 1, 127);
        if (!change)
            return std::string{"A velocity is 1 to 127, or a change, as +10 or 80%"};
        object.velocity = std::clamp((*change)(object.velocity), 1, 127);
        return std::nullopt;
    }
    return "Can't set " + std::string{heading};
}

std::optional<std::string> leadingRefusal(std::span<const core::ChordObject> objects,
                                          std::size_t index, const core::ChordObject& changed)
{
    if (!changed.nearest || objects[index].nearest || core::hasChordBefore(objects, index))
        return std::nullopt;
    return std::string{"No chord object before this one to lead from"};
}

std::u32string markedSymbol(std::u32string symbol, core::ChordLinks links, std::size_t room)
{
    // Room for a letter and an ellipsis, or the whole of a shorter symbol.
    const auto least = std::min<std::size_t>(symbol.size(), 2);
    const auto arrows = [&] { return (links.led ? 1U : 0U) + (links.leads ? 1U : 0U); };
    if (least + arrows() > room)
        links.led = false;
    if (least + arrows() > room)
        links.leads = false;
    const std::size_t left = room - std::min<std::size_t>(arrows(), room);
    if (symbol.size() > left)
    {
        symbol.resize(left);
        if (!symbol.empty())
            symbol.back() = U'…';
    }
    if (links.led)
        symbol.insert(symbol.begin(), U'→');
    if (links.leads)
        symbol.push_back(U'→');
    return symbol;
}

std::variant<bool, std::string> stepChordObjectField(core::ChordObject& object,
                                                     std::string_view heading, int steps,
                                                     core::Tick timeStep)
{
    const auto old = object;
    if (heading == "Start")
    {
        object.start = std::max<core::Tick>(object.start + steps * timeStep, 0);
    }
    else if (heading == "Length")
    {
        if (object.length + steps * timeStep <= 0)
            return std::string{"A chord object has to end after it starts"};
        object.length += steps * timeStep;
    }
    else if (heading == "Chord")
    {
        if (!core::transposeChordObject(object, steps))
            return false;
    }
    else if (heading == "Tensions" && object.chord.altered)
    {
        // Through the usual ones as Up and Down go through a list, from the first if it has
        // others.
        const auto usual = core::usualTensions();
        const auto at = std::ranges::find(usual, core::tensionsText(object.chord));
        const auto count = std::ssize(usual);
        const auto from = at - usual.begin();
        const auto to =
            at == usual.end() ? std::ptrdiff_t{0} : ((from - steps) % count + count) % count;
        object.chord =
            core::withTensions(object.chord, usual[static_cast<std::size_t>(to)]).value();
    }
    else if (heading == "Register")
    {
        object.registerPitch = std::clamp(object.registerPitch + steps, 0, 127);
    }
    else if (heading == "Inversion")
    {
        object.inversion = std::clamp(object.inversion + steps, -core::ChordObject::kMaxInversion,
                                      core::ChordObject::kMaxInversion);
    }
    else if (heading == "Shape")
    {
        const auto at = std::ranges::find(kShapes, object.shape) - kShapes.begin();
        const auto count = static_cast<long>(kShapes.size());
        object.shape = kShapes[static_cast<std::size_t>(((at + steps) % count + count) % count)];
    }
    else if (heading == "Leading")
    {
        object.nearest = (steps % 2 != 0) != object.nearest;
    }
    else if (heading == "Velocity")
    {
        object.velocity = std::clamp(object.velocity + steps, 1, 127);
    }
    else
    {
        return false;
    }
    return !(object == old);
}

} // namespace modal::ui
