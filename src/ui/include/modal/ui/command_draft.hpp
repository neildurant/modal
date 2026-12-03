// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/inspector.hpp>

#include <optional>
#include <string>

namespace modal::ui
{

// A command's settings offered together as an editable draft in the bottom strip, the command
// inspector (decided 3 December 2026): Quantise from the transform menu, and the Metronome
// settings. The Workspace holds at most one, edits its fields through an InspectorEditor and
// closes it on Cancel, on Keep or Apply once committed, and when the song changes under it.
class CommandDraft
{
public:
    CommandDraft() = default;
    CommandDraft(const CommandDraft&) = delete;
    CommandDraft& operator=(const CommandDraft&) = delete;
    virtual ~CommandDraft() = default;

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
