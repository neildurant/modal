// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/ui/event_list.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace modal::ui
{

// One of the inspector's fields: a heading, shown above its value; whether e can edit it, and
// the text editing starts from if it isn't the value up to any " (" after it; and whether it
// names the thing itself, shown under the kind with no heading of its own, as a section's name.
struct InspectorField
{
    std::string heading;
    std::string value;
    bool editable = false;
    std::string editText = {};
    bool underKind = false;
    bool warning = false;  // something to put right, in the warning colour
    bool freeText = false; // typed as text, such as a name: an editable one shows as a field
    // A fixed set to choose from, as it's shown, which editing offers as a drop-down list; and
    // whether typing narrows the list, as for ports, rather than choosing by first letter.
    std::vector<std::string> choices = {};
    bool narrowing = false;
    bool suggestions = false; // the list offers values the field also accepts by typing
    // In the settings panel (decided 3 December 2026): what editing knows the field by where
    // its heading isn't unique, as Count-in under both Before playback and Before recording;
    // the column of settings it's in; whether it follows the field before on its row, its
    // heading a short label before it, as a click's Vel; and whether it's a button, which
    // Enter presses, as a click's Test.
    std::string key = {};
    std::string group = {};
    bool sameRow = false;
    bool button = false;
    // Its choices shown as a list down the panel's left, the one chosen lit, the fields
    // beside it following; Up and Down choose at once (decided 4 December 2026, for Remap).
    bool column = false;
    // How many columns its value needs in the settings panel, where the usual 14 are too few,
    // as for Filter's keys (29 December 2026); the panel's fields are all as wide as the widest.
    int columns = 0;

    friend bool operator==(const InspectorField&, const InspectorField&) = default;
};

// What editing knows a field by: its key, or else its heading.
inline const std::string& fieldKey(const InspectorField& field)
{
    return field.key.empty() ? field.heading : field.key;
}

// What the inspector shows for a row (decided in milestone 4): the kind of row, and every
// property of what's there, including what the row can't show: a note's end, a controller's
// name, and text and SysEx whole. The track and channel are in the view's bar, until a view
// shows several tracks at once, and the time from the song's start is in the status line. On a
// row that isn't an event, what the row is: a section's bars and length, a tempo, a meter, a
// label, or at the end the song's length.
struct Inspection
{
    std::string kind; // Note, CC, Section, End and so on
    std::vector<InspectorField> fields;
    int beatDigits = 1; // the widest beat number of a note's meter, so its colons line up
    bool muted = false; // an event muted, said beside its kind
};

Inspection inspect(const EventList& list, std::size_t row, core::OwnChords own = {},
                   const core::GuessedKey& guessed = {});

// A note's fields after its position: its pitch, velocity, length, end and release,
// as the event list's inspector and the piano roll's show them, its pitch spelled by the key.
void addNoteFields(Inspection& inspection, const core::Song& song, const core::MeterMap& meter,
                   core::Tick tick, const core::Note& note, const core::Key* key);

// The full drum name next to the pitch, when the track's map names it. Kept separate from
// the editable pitch so changing a note still takes a pitch name or MIDI number.
void addDrumField(Inspection& inspection, const core::Track& track, std::uint8_t pitch);

// Marks the fields of an event that e can edit: those an event list column holds, and a
// note's end (see setInspectorField).
void markEditable(Inspection& inspection);

// A pitch as its name in a key, or with sharps in none, and number: E1 (28).
std::string pitchText(std::uint8_t pitch, const core::Key* key = nullptr);

// A time from the song's start, as minutes, seconds and milliseconds, 1:02.250, with hours
// before them once there are any, 1:00:02.250.
std::string songTime(std::chrono::nanoseconds time);

// Where a tick is, for the status line: its bar, beat and tick, and its time from the song's start.
std::string placeText(const core::Song& song, const core::MeterMap& meter, core::Tick tick);

} // namespace modal::ui
