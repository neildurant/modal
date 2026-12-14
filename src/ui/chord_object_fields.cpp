// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/view_parts.hpp>

#include <string>
#include <utility>

namespace modal::ui
{

Inspection chordObjectInspection(const core::ChordObject& object, std::span<const int> pitches,
                                 const core::MeterMap& meter, core::Ppqn ppqn, const core::Key* key)
{
    Inspection result;
    result.kind = "Chord";
    result.muted = object.muted;
    const auto add = [&](std::string heading, std::string value, bool editable = true)
    {
        result.fields.push_back(
            {.heading = std::move(heading), .value = std::move(value), .editable = editable});
    };
    add("Chord", core::chordText(object.chord, key));
    add("Start", positionText(meter, object.start));
    add("Length", lengthText(object.length, ppqn, meter.signatureAt(object.start)));
    add("Register", core::pitchName(static_cast<std::uint8_t>(object.registerPitch), key));
    add("Inversion", (object.inversion > 0 ? "+" : "") + std::to_string(object.inversion));
    add("Shape", std::string{core::toString(object.shape)});
    add("Leading", object.nearest ? "nearest" : "off");
    add("Velocity", std::to_string(object.velocity));
    std::string notes;
    for (const int pitch : pitches)
    {
        notes +=
            (notes.empty() ? "" : " ") + core::pitchName(static_cast<std::uint8_t>(pitch), key);
    }
    add("Notes", notes, false);
    return result;
}

} // namespace modal::ui
