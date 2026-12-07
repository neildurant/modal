// SPDX-License-Identifier: GPL-3.0-or-later

// The piano roll's default note, the length and velocity o adds, beyond what the view sets
// itself: its velocity asked for with the dynamics offered (decided 7 December 2026).

#include <modal/core/note_fraction.hpp>
#include <modal/ui/dynamics.hpp>
#include <modal/ui/workspace.hpp>

#include <string>
#include <string_view>

namespace modal::ui
{

CommandResult Workspace::defaultVelocity(std::string_view text)
{
    const auto id = where() == Where::PianoRoll ? view().cursor().track : std::nullopt;
    const auto* track = id ? document_.song().track(*id) : nullptr;
    if (track == nullptr)
        return CommandResult::error("The default note works only in the piano roll");
    const auto now = std::to_string(track->noteVelocity);
    if (text.find_first_not_of(' ') == std::string_view::npos)
    {
        askFor(
            "Default velocity for " + (track->name.empty() ? "this track" : track->name) + " (" +
                now + "): ",
            [this](const std::string& answer) { report(defaultVelocity(answer)); }, now);
        prompt_.answerChoices = Choices::Velocity;
        suggest();
        return {true};
    }
    const auto velocity = parseVelocity(text);
    if (!velocity)
        return CommandResult::error("Not a velocity: " + std::string{text} +
                                    "; type 1 to 127, or a dynamic from ppp to fff");
    const auto length =
        track->noteLength ? core::toString(*track->noteLength) : std::string{"grid"};
    const auto name = track->name;
    if (*velocity != track->noteVelocity)
    {
        document_.edit("Default velocity " + std::to_string(*velocity) + " in " + name,
                       view().place(),
                       [&](core::Song& song)
                       {
                           song.updateTrack(*id, [&](core::Track& changed)
                                            { changed.noteVelocity = *velocity; });
                       });
        refresh();
    }
    return CommandResult{.changed = true,
                         .message =
                             "Default note: " + length + ", velocity " + std::to_string(*velocity)};
}

} // namespace modal::ui
