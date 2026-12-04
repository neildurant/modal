// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/drum_map.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/metronome_setup.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/workspace.hpp>

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace modal::ui
{

namespace
{

constexpr std::string_view kMetronomeGroup = "Metronome";
constexpr std::string_view kPlaybackGroup = "Before playback";
constexpr std::string_view kRecordingGroup = "Before recording";

std::string_view groupOf(MetronomeSetting setting, bool playback)
{
    return !isLeadIn(setting) ? kMetronomeGroup : playback ? kPlaybackGroup : kRecordingGroup;
}

// What editing knows a field by, as the lead-in groups have the same headings.
std::string keyOf(MetronomeSetting setting, MetronomeField field, bool playback)
{
    auto key = std::string{groupOf(setting, playback)} + "/" + std::string{metronomeLabel(setting)};
    switch (field)
    {
    case MetronomeField::Value:
        return key;
    case MetronomeField::Velocity:
        return key + " Vel";
    case MetronomeField::Test:
        return key + " Test";
    case MetronomeField::Unit:
        return key + " unit";
    }
    return key;
}

struct Place
{
    MetronomeSetting setting;
    MetronomeField field;
    bool playback;
};

// The field a key names, of the metronome's or either lead-in group.
std::optional<Place> placeOf(std::string_view key)
{
    for (const auto setting : kMetronomeSettings)
        for (const auto field : metronomeFields(setting))
            for (const bool playback : {true, false})
            {
                if (!isLeadIn(setting) && !playback)
                    continue;
                if (keyOf(setting, field, playback) == key)
                    return Place{setting, field, playback};
            }
    return std::nullopt;
}

} // namespace

// The metronome and lead-in settings as a draft (decided 3 December 2026), over the current
// view: the Metronome page's fields and rules, each click's Test playing the draft's click,
// Preview putting the draft in place so Space plays the song with it, and Keep making every
// change one undo step.
class MetronomeDraft final : public SettingsDraft
{
public:
    explicit MetronomeDraft(Workspace& workspace)
        : workspace_(workspace)
        , setup_(MetronomeSetup::of(workspace.document_.underlying()))
        , version_(workspace.document_.version())
    {
    }

    Inspection inspection() const override;
    std::optional<std::string> set(const std::string& key, const std::string& text) override
    {
        const auto place = placeOf(key);
        if (!place)
            return std::nullopt;
        return changed(setMetronome(setup_, place->setting, place->field, place->playback, text,
                                    metronomePorts(workspace_)),
                       *place);
    }
    std::optional<std::string> step(const std::string& key, int steps) override
    {
        const auto place = placeOf(key);
        if (!place)
            return std::nullopt;
        return changed(stepMetronome(setup_, place->setting, place->field, place->playback, steps,
                                     metronomePorts(workspace_)),
                       *place);
    }
    void press(const std::string& key) override
    {
        if (const auto place = placeOf(key); place && isClick(place->setting))
            audition(place->setting == MetronomeSetting::Downbeat);
    }
    bool previews() const override { return true; }
    void preview() override;
    bool commit() override;
    std::string hint() const override
    {
        return preview_ ? "Preview shown · Space plays · Ctrl-Enter keeps · Esc cancels"
                        : "Tab moves · Preview to hear it with the song · Ctrl-Enter keeps · "
                          "Esc cancels";
    }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while the metronome's settings were open";
    }

private:
    // After a field's set or stepped: why not, or else the preview following it, and a click
    // whose sound changed played, to hear what it's become, as on the page.
    std::optional<std::string> changed(const MetronomeChange& change, const Place& place)
    {
        if (change.refusal)
            return change.refusal;
        if (preview_)
            preview_.change(previewed());
        if (isClick(place.setting) && place.field != MetronomeField::Test)
            audition(place.setting == MetronomeSetting::Downbeat);
        return std::nullopt;
    }
    void audition(bool downbeat)
    {
        auto song = workspace_.document_.underlying();
        setup_.applyTo(song);
        workspace_.auditionClick(song, downbeat);
    }
    // The song with the draft in place, clicking through plain playback where the draft clicks
    // only while recording, so the click is heard against the music.
    core::Document::Preview previewed() const
    {
        return [setup = setup_](const core::Song& song)
        {
            auto shown = song;
            setup.applyTo(shown);
            if (shown.metronome.when == core::MetronomeSettings::When::Recording)
                shown.metronome.when = core::MetronomeSettings::When::Always;
            return shown;
        };
    }

    Workspace& workspace_;
    MetronomeSetup setup_;
    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

Inspection MetronomeDraft::inspection() const
{
    const auto ports = metronomePorts(workspace_);
    const auto* table = workspace_.portTable();
    const bool nowhere =
        table != nullptr && !table->resolve(PortDirection::Output, setup_.metronome.port).port;
    Inspection result{.kind = "Metronome settings", .fields = {}};
    const auto add = [&](MetronomeSetting setting, bool playback)
    {
        const auto fields = metronomeFields(setting);
        for (std::size_t i = 0; i < fields.size(); ++i)
        {
            const auto which = fields[i];
            auto field = which == MetronomeField::Test
                             ? InspectorField{.heading = "Test", .value = {}, .editable = true}
                             : metronomeEditField(setup_, setting, which, playback, ports);
            field.key = keyOf(setting, which, playback);
            field.group = std::string{groupOf(setting, playback)};
            field.sameRow = i > 0;
            field.button = which == MetronomeField::Test;
            if (which == MetronomeField::Velocity)
                field.heading = "Vel";
            else if (which == MetronomeField::Unit)
                field.heading.clear();
            // Typed values show as fields, as those chosen from a list do.
            field.freeText = !field.button && field.choices.empty();
            if (setting == MetronomeSetting::Port)
                field.warning = nowhere;
            result.fields.push_back(std::move(field));
            if (which == MetronomeField::Value && isClick(setting))
            {
                // The note's General MIDI drum name after it, as on the page.
                const auto note = setting == MetronomeSetting::Downbeat
                                      ? setup_.metronome.downbeatNote
                                      : setup_.metronome.beatNote;
                result.fields.push_back({.heading = {},
                                         .value = std::string{core::generalMidiDrumName(note)},
                                         .key = keyOf(setting, which, playback) + " name",
                                         .group = std::string{groupOf(setting, playback)},
                                         .sameRow = true});
            }
        }
    };
    // The metronome's own settings, then Before playback's and Before recording's, as on the
    // page.
    for (const auto setting : kMetronomeSettings)
        if (!isLeadIn(setting))
            add(setting, true);
    for (const bool playback : {true, false})
        for (const auto setting : kMetronomeSettings)
            if (isLeadIn(setting))
                add(setting, playback);
    return result;
}

void MetronomeDraft::preview()
{
    auto& document = workspace_.document_;
    if (document.hasPreview() && !preview_)
    {
        workspace_.refuse("The metronome can't be previewed while another preview is shown");
        return;
    }
    if (preview_)
        preview_.change(previewed());
    else
        preview_ = document.holdPreview(core::Document::PreviewKind::Audition, previewed());
    workspace_.refresh();
}

bool MetronomeDraft::commit()
{
    preview_.reset();
    auto& document = workspace_.document_;
    if (setup_ == MetronomeSetup::of(document.underlying()))
    {
        workspace_.setMessage("The metronome's settings are as they were",
                              MessageKind::Information);
        return true;
    }
    const auto setup = setup_;
    document.edit("Metronome settings", workspace_.view().place(),
                  [&](core::Song& song) { setup.applyTo(song); });
    workspace_.setMessage("Metronome settings kept", MessageKind::Information);
    return true;
}

void Workspace::openMetronomeSettings()
{
    if (settingsDraft_)
        return;
    openSettingsDraft(std::make_unique<MetronomeDraft>(*this),
                      keyOf(MetronomeSetting::Plays, MetronomeField::Value, true));
}

} // namespace modal::ui
