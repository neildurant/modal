// SPDX-License-Identifier: GPL-3.0-or-later

// The piano roll's default note, the length and velocity o adds, beyond what the view sets
// itself: its velocity asked for with the dynamics offered, and both together in the settings
// panel (decided 7 December 2026).

#include <modal/core/note_fraction.hpp>
#include <modal/ui/dynamics.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace modal::ui
{

namespace
{

constexpr std::string_view kLength = "Length";
constexpr std::string_view kVelocity = "Velocity";

} // namespace

// The track's default note as a draft: Length, typed or chosen from the lengths, grid following
// the grid, and Velocity, typed or chosen from the dynamics; in place while it's open, so the
// inspector's New note follows it, and kept as one undo step.
class DefaultNoteDraft final : public SettingsDraft
{
public:
    DefaultNoteDraft(Workspace& workspace, core::TrackId id)
        : workspace_(workspace)
        , id_(id)
        , length_(track().noteLength)
        , velocity_(track().noteVelocity)
        , version_(workspace.document_.version())
        , preview_(
              workspace.document_.holdPreview(core::Document::PreviewKind::Audition, previewed()))
    {
    }

    Inspection inspection() const override
    {
        auto length = length_ ? core::toString(*length_) : std::string{"grid"};
        if (!length_)
            length += " (" + core::toString(track().grid) + ")";
        const auto& name = track().name;
        return {.kind = "Default note · " + (name.empty() ? std::string{"this track"} : name),
                .fields = {
                    {.heading = std::string{kLength},
                     .value = std::move(length),
                     .editable = true,
                     .freeText = true,
                     .choices = workspace_.choices(Choices::Length, {}),
                     .suggestions = true},
                    {.heading = std::string{kVelocity},
                     .value = std::to_string(velocity_),
                     .editable = true,
                     .freeText = true,
                     .choices = dynamicChoices(),
                     .suggestions = true},
                }};
    }
    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        const auto trimmed = text.substr(0, text.find_last_not_of(' ') + 1);
        if (heading == kLength)
        {
            const auto typed =
                trimmed.substr(std::min(trimmed.find_first_not_of(' '), trimmed.size()));
            const auto length = core::parseNoteFraction(typed);
            if (typed != "grid" && !length)
                return "Not a length: " + typed + "; type a note length, as 1/8, or grid";
            length_ = length;
        }
        else if (heading == kVelocity)
        {
            const auto velocity = parseVelocity(trimmed);
            if (!velocity)
                return "Not a velocity: " + trimmed +
                       "; type 1 to 127, or a dynamic from ppp to fff";
            velocity_ = *velocity;
        }
        else
            return std::nullopt;
        preview_.change(previewed());
        return std::nullopt;
    }
    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        if (heading == kLength)
            length_ = stepQuantizeGrid(length_.value_or(track().grid), steps);
        else if (heading == kVelocity)
            velocity_ = static_cast<std::uint8_t>(std::clamp(velocity_ + steps, 1, 127));
        else
            return std::nullopt;
        preview_.change(previewed());
        return std::nullopt;
    }
    bool commit() override
    {
        preview_.reset();
        const auto length = length_ ? core::toString(*length_) : std::string{"grid"};
        const auto said = "Default note: " + length + ", velocity " + std::to_string(velocity_);
        const auto& now = track();
        if (now.noteLength == length_ && now.noteVelocity == velocity_)
        {
            workspace_.setMessage(said, MessageKind::Information);
            return true;
        }
        workspace_.document_.edit("Default note " + length + " v" + std::to_string(velocity_) +
                                      " in " + now.name,
                                  workspace_.view().place(),
                                  [&](core::Song& song) { apply(song, id_, length_, velocity_); });
        workspace_.setMessage(said, MessageKind::Information);
        return true;
    }
    std::string hint() const override { return "Tab moves · Ctrl-Enter keeps · Esc cancels"; }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_ &&
            workspace_.document_.underlying().track(id_) != nullptr)
            return std::nullopt;
        return "The song changed while the default note's settings were open";
    }

private:
    const core::Track& track() const { return *workspace_.document_.underlying().track(id_); }
    static void apply(core::Song& song, core::TrackId id, std::optional<core::NoteFraction> length,
                      std::uint8_t velocity)
    {
        song.updateTrack(id,
                         [&](core::Track& track)
                         {
                             track.noteLength = length;
                             track.noteVelocity = velocity;
                         });
    }
    core::Document::Preview previewed() const
    {
        return [id = id_, length = length_, velocity = velocity_](const core::Song& song)
        {
            auto shown = song;
            apply(shown, id, length, velocity);
            return shown;
        };
    }

    Workspace& workspace_;
    core::TrackId id_;
    std::optional<core::NoteFraction> length_;
    std::uint8_t velocity_;
    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

void Workspace::openDefaultNoteSettings()
{
    if (settingsDraft_)
        return;
    const auto id = where() == Where::PianoRoll ? view().cursor().track : std::nullopt;
    if (!id || document_.song().track(*id) == nullptr)
    {
        refuse("The default note works only in the piano roll");
        return;
    }
    if (document_.hasPreview())
    {
        refuse("The default note's settings can't open while another preview is shown");
        return;
    }
    openSettingsDraft(std::make_unique<DefaultNoteDraft>(*this, *id), kLength);
}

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
