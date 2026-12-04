// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/inspector.hpp>

#include <optional>
#include <string>

namespace modal::ui
{

// Settings offered together as an editable draft in the settings panel at the bottom of the
// window (decided 3 December 2026; named so 4 December 2026, keeping "inspector" for the panel
// at the top, which edits what's selected): Quantise's from the transform menu, and the
// metronome's. The Workspace holds at most one, edits its fields through an InspectorEditor and
// closes it on Cancel, on Keep once committed, and when the song changes under it.
class SettingsDraft
{
public:
    SettingsDraft() = default;
    SettingsDraft(const SettingsDraft&) = delete;
    SettingsDraft& operator=(const SettingsDraft&) = delete;
    virtual ~SettingsDraft() = default;

    // The fields as the draft has them, under its title.
    virtual Inspection inspection() const = 0;
    // Sets a field from what's typed, or steps it; why not, if it can't be.
    virtual std::optional<std::string> set(const std::string& heading, const std::string& text) = 0;
    virtual std::optional<std::string> step(const std::string& heading, int steps) = 0;
    // Enter on a field that's a button, by its key.
    virtual void press(const std::string& /*key*/) {}
    // Whether the draft has a Preview button, and showing what it would do without changing the
    // song.
    virtual bool previews() const { return false; }
    virtual void preview() {}
    // Puts the draft into the song, as one undo step; false if that hasn't happened yet, as
    // when a question is asked first, or was refused.
    virtual bool commit() = 0;
    // What the message row says while it's open.
    virtual std::string hint() const = 0;
    // Why it closed, where the song changed while it was open; nothing while it can go on.
    virtual std::optional<std::string> stale() const = 0;
};

} // namespace modal::ui
