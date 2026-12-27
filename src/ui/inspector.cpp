// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_object.hpp>
#include <modal/core/controllers.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/inspector.hpp>

#include <algorithm>
#include <cstdint>
#include <type_traits>
#include <variant>

namespace modal::ui
{

namespace
{

std::string padded(std::int64_t value, std::size_t digits)
{
    auto text = std::to_string(value);
    return std::string(digits > text.size() ? digits - text.size() : 0, '0') + text;
}

std::string hexBytes(const std::vector<std::uint8_t>& bytes)
{
    constexpr std::string_view kHex = "0123456789ABCDEF";
    std::string text;
    for (const auto byte : bytes)
    {
        text += text.empty() ? "" : " ";
        text += kHex[byte >> 4];
        text += kHex[byte & 0xF];
    }
    return text;
}

// Microseconds as milliseconds, with only the decimals it takes: 500 ms, 594.059 ms.
std::string millisText(std::int64_t micros)
{
    auto text = std::to_string(micros / 1000) + "." + padded(micros % 1000, 3);
    while (text.back() == '0')
    {
        text.pop_back();
    }
    if (text.back() == '.')
    {
        text.pop_back();
    }
    return text + " ms";
}

std::string barsText(std::int64_t bars)
{
    return std::to_string(bars) + (bars == 1 ? " bar" : " bars");
}

const char* textKind(core::MetaText::Kind kind)
{
    using Kind = core::MetaText::Kind;
    switch (kind)
    {
    case Kind::Text:
        return "Text";
    case Kind::Copyright:
        return "Copyright";
    case Kind::InstrumentName:
        return "Instrument";
    case Kind::Lyric:
        return "Lyric";
    case Kind::CuePoint:
        return "Cue";
    }
    return "Text";
}

} // namespace

std::string songTime(std::chrono::nanoseconds time)
{
    const auto millis = std::chrono::duration_cast<std::chrono::milliseconds>(time).count();
    const auto seconds = millis / 1000;
    const auto minutes = seconds / 60;
    const auto hours = minutes / 60;
    const auto rest = padded(seconds % 60, 2) + "." + padded(millis % 1000, 3);
    return hours > 0 ? std::to_string(hours) + ":" + padded(minutes % 60, 2) + ":" + rest
                     : std::to_string(minutes) + ":" + rest;
}

std::string placeText(const core::Song& song, const core::MeterMap& meter, core::Tick tick)
{
    return positionText(meter, tick) + "  " + songTime(song.tempo().toTime(tick));
}

std::string pitchText(std::uint8_t pitch, const core::Key* key)
{
    return core::pitchName(pitch, key) + " (" + std::to_string(pitch) + ")";
}

void addNoteFields(Inspection& inspection, const core::Song& song, const core::MeterMap& meter,
                   core::Tick tick, const core::Note& note, const core::Key* key)
{
    inspection.kind = "Note";
    const auto add = [&](std::string heading, std::string value)
    { inspection.fields.push_back({std::move(heading), std::move(value)}); };
    add("Pitch", pitchText(note.pitch, key));
    add("Velocity", std::to_string(note.velocity));
    add("Length", lengthText(note.duration, song.ppqn(), meter.signatureAt(tick)));
    add("Ends", positionText(meter, tick + note.duration));
    add("Release", std::to_string(note.releaseVelocity));
}

void addDrumField(Inspection& inspection, const core::Track& track, std::uint8_t pitch)
{
    if (!track.drumMap || track.drumMap->notes[pitch].empty())
        return;
    const auto at = std::ranges::find(inspection.fields, "Pitch", &InspectorField::heading);
    inspection.fields.insert(at == inspection.fields.end() ? at : at + 1,
                             {"Drum", track.drumMap->notes[pitch]});
}

void markEditable(Inspection& inspection)
{
    for (auto& field : inspection.fields)
    {
        field.editable = field.heading == "Ends" || inspectorColumn(field.heading).has_value();
        field.freeText = field.heading == "Text";
        if (field.heading == "Controller")
            field.editText = field.value.substr(0, field.value.find(' '));
    }
}

Inspection inspect(const EventList& list, std::size_t row, core::OwnChords own,
                   const core::GuessedKey& guessed)
{
    const auto& song = list.song();
    const auto& meter = list.meter();
    const auto& r = list.rows()[row];
    Inspection result;
    auto& fields = result.fields;
    const auto add = [&](std::string heading, std::string value)
    { fields.push_back({std::move(heading), std::move(value)}); };

    add("Position", positionText(meter, r.tick));

    switch (r.kind)
    {
    case RowKind::Section:
    {
        result.kind = "Section";
        const auto first = meter.toBarBeatTick(song.sectionStart(r.index)).bar;
        const auto last = meter.toBarBeatTick(song.sectionStart(r.index + 1) - 1).bar;
        const auto length = song.tempo().toTime(song.sectionStart(r.index + 1)) -
                            song.tempo().toTime(song.sectionStart(r.index));
        fields.push_back(
            {.heading = "Section", .value = song.sections()[r.index]->name(), .underKind = true});
        add("Bars", std::to_string(first) + "–" + std::to_string(last));
        add("Length", barsText(last - first + 1) + ", " + songTime(length));
        return result;
    }
    case RowKind::Tempo:
    {
        result.kind = "Tempo";
        const auto tempo = song.writtenTempo()[r.index].change.tempo;
        add("Tempo", core::bpmText(tempo) + " BPM");
        add("Per quarter", millisText(tempo.microsPerQuarter));
        return result;
    }
    case RowKind::Meter:
    {
        result.kind = "Meter";
        const auto signature = meter.changes()[r.index].signature;
        add("Meter",
            std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator));
        return result;
    }
    case RowKind::Key:
    {
        result.kind = "Key";
        const auto& key = song.keys()[r.index].key;
        add("Key", key ? key->text() : "none");
        return result;
    }
    case RowKind::Label:
        result.kind = "Label";
        add("Label", song.labels()[r.index].name);
        return result;
    case RowKind::End:
        result.kind = "End";
        add("Song", barsText(meter.toBarBeatTick(std::max<core::Tick>(r.tick - 1, 0)).bar) + ", " +
                        songTime(song.tempo().toTime(r.tick)));
        return result;
    case RowKind::Chord:
    {
        // As the piano roll shows one.
        const auto id = *list.track();
        const auto objects = song.chordObjects(id);
        const auto voicings = core::chordObjectVoicings(objects);
        return chordObjectInspection(
            objects[r.index], voicings[r.index], meter, song.ppqn(),
            core::chordSpellingKey(song, id, r.tick, guessed ? guessed(r.tick) : nullptr),
            core::spellingKey(song, id, r.tick), own);
    }
    case RowKind::Event:
        break;
    }

    const auto id = *list.track();
    const auto& event = song.events(id)[r.index];
    const auto* key = core::spellingKey(song, id, event.tick);
    std::visit(
        [&](const auto& data)
        {
            using T = std::decay_t<decltype(data)>;
            if constexpr (std::is_same_v<T, core::Note>)
            {
                addNoteFields(result, song, meter, event.tick, data, key);
                addDrumField(result, *song.track(id), data.pitch);
            }
            else if constexpr (std::is_same_v<T, core::ControlChange>)
            {
                result.kind = "CC";
                const auto name = core::controllerName(data.controller);
                add("Controller",
                    std::to_string(data.controller) + (name.empty() ? "" : " " + name));
                add("Value", std::to_string(data.value));
            }
            else if constexpr (std::is_same_v<T, core::ProgramChange>)
            {
                result.kind = "Program";
                add("Program", std::to_string(data.program));
            }
            else if constexpr (std::is_same_v<T, core::PitchBend>)
            {
                result.kind = "Bend";
                add("Bend", std::to_string(data.value));
            }
            else if constexpr (std::is_same_v<T, core::ChannelPressure>)
            {
                result.kind = "Pressure";
                add("Pressure", std::to_string(data.value));
            }
            else if constexpr (std::is_same_v<T, core::PolyPressure>)
            {
                result.kind = "Poly pressure";
                add("Pitch", pitchText(data.pitch, key));
                add("Pressure", std::to_string(data.value));
            }
            else if constexpr (std::is_same_v<T, core::SysEx>)
            {
                result.kind = "SysEx";
                add("Bytes", std::to_string(data.bytes->size()));
                add("SysEx", hexBytes(*data.bytes));
            }
            else
            {
                result.kind = textKind(data.kind);
                add("Text", *data.text);
            }
        },
        event.data);
    result.muted = event.muted;
    return result;
}

} // namespace modal::ui
