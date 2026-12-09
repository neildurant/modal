// SPDX-License-Identifier: GPL-3.0-or-later

// The Tempo group's ramps (decided 9 December 2026): , a r makes or changes a tempo ramp from any
// view with time, its settings in the settings panel, or in the tempo lane itself the lane's
// inspector; , a R bakes one.

#include <modal/ui/event_text.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/ramp_fields.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace modal::ui
{

namespace
{

// The song with a ramp in place: a new one, or one it has, changed.
core::Song::RampEdit putRamp(core::Song& song, std::optional<std::size_t> index,
                             const core::TempoRamp& ramp)
{
    return index ? song.replaceTempoRamp(*index, ramp) : song.addTempoRamp(ramp);
}

} // namespace

// A tempo ramp as a draft: From, To, Shape, Amount and Density, by the tempo lane's rules, where
// it is in the title, as moving and resizing it are the lane's. In place while it's open, so the
// tempo strip shows it and Space plays the song with it, and kept as one undo step.
class TempoRampDraft final : public SettingsDraft
{
public:
    // The meter is the one positions are read in: the cursor's track's, or the conductor's.
    TempoRampDraft(Workspace& workspace, std::optional<std::size_t> index,
                   const core::TempoRamp& ramp, const core::MeterMap& meter)
        : workspace_(workspace)
        , index_(index)
        , ramp_(ramp)
        , place_(positionText(meter, ramp.start) + " to " + positionText(meter, ramp.end()))
        , meter_(meter)
        , version_(workspace.document_.version())
        , preview_(
              workspace.document_.holdPreview(core::Document::PreviewKind::Audition, previewed()))
    {
    }

    Inspection inspection() const override
    {
        auto result = rampInspection(ConductorLaneSource::laneRamp(ramp_), meter_);
        std::erase_if(result.fields, [](const InspectorField& field)
                      { return field.heading == "Start" || field.heading == "End"; });
        // Typed values show as fields, as the shape chosen from a list does.
        for (auto& field : result.fields)
            field.freeText = field.editable && field.choices.empty();
        result.kind = (index_ ? "Tempo ramp · " : "New tempo ramp · ") + place_ +
                      (ramp_.muted ? " · muted" : "");
        return result;
    }
    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        auto ramp = ConductorLaneSource::laneRamp(ramp_);
        if (auto why = setRampField(ramp, heading, text))
            return why;
        show(ramp);
        return std::nullopt;
    }
    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        auto ramp = ConductorLaneSource::laneRamp(ramp_);
        if (stepRampField(ramp, heading, steps))
            show(ramp);
        return std::nullopt;
    }
    bool commit() override
    {
        preview_.reset();
        auto& document = workspace_.document_;
        if (index_ && document.underlying().tempoRamps()[*index_] == ramp_)
        {
            workspace_.setMessage("The tempo ramp is as it was", MessageKind::Information);
            return true;
        }
        document.edit(index_ ? "Change the tempo ramp" : "Make a tempo ramp",
                      workspace_.view().place(),
                      [&](core::Song& song) { putRamp(song, index_, ramp_); });
        if (auto why = document.takeRefusal())
        {
            workspace_.refuse(std::move(*why), MessageKind::Warning);
            return true;
        }
        workspace_.setMessage(index_ ? "Kept the tempo ramp's changes" : "Made the tempo ramp",
                              MessageKind::Information);
        return true;
    }
    std::string hint() const override
    {
        return "Tab moves · Space plays the song with it · Ctrl-Enter keeps · Esc cancels";
    }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while the tempo ramp's settings were open";
    }

private:
    void show(const core::ControllerRamp& ramp)
    {
        ramp_ = ConductorLaneSource::tempoRamp(ramp, &ramp_);
        preview_.change(previewed());
        // The tempo strip comes and goes with the tempo's changes, where it hasn't been chosen.
        workspace_.layOut();
        workspace_.refresh();
    }
    core::Document::Preview previewed() const
    {
        return [index = index_, ramp = ramp_](const core::Song& song)
        {
            auto shown = song;
            putRamp(shown, index, ramp);
            return shown;
        };
    }

    Workspace& workspace_;
    std::optional<std::size_t> index_; // the ramp's in tempoRamps(), or none for a new one
    core::TempoRamp ramp_;
    std::string place_;
    core::MeterMap meter_;
    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

const core::MeterMap& Workspace::meterHere() const
{
    // The section strip is the conductor's, as its bars are.
    const auto& song = document_.song();
    const auto track = view().cursor().track;
    return where() != Where::Strip && track && song.track(*track) != nullptr ? song.meter(*track)
                                                                             : song.meter();
}

std::pair<core::Tick, core::Tick> Workspace::tempoRampSpan() const
{
    // The cursor's bar, or its section on the strip, where the section is what it's on.
    const auto& song = document_.song();
    const auto tick = view().cursor().tick;
    if (where() == Where::Strip)
    {
        const auto section = song.sectionAt(tick);
        return {song.sectionStart(section), song.sectionStart(section + 1)};
    }
    const auto& meter = meterHere();
    const auto bar = meter.toBarBeatTick(tick).bar;
    return {meter.barStart(bar), std::min(meter.barStart(bar + 1), song.end())};
}

std::optional<std::size_t> Workspace::tempoRampHere() const
{
    // In the arrangement the cursor is a whole bar, or a section, so the first ramp with any of
    // its time there; elsewhere the cursor is a place in time, in a ramp or not.
    const auto ramps = document_.song().tempoRamps();
    const bool arrangement = where() == Where::Tracks || where() == Where::Strip;
    const auto tick = view().cursor().tick;
    const auto [from, to] = arrangement ? tempoRampSpan() : std::pair{tick, tick + 1};
    const auto it = std::ranges::find_if(ramps, [&](const core::TempoRamp& ramp)
                                         { return ramp.start < to && ramp.end() >= from; });
    return it == ramps.end() ? std::nullopt
                             : std::optional{static_cast<std::size_t>(it - ramps.begin())};
}

std::optional<std::size_t> Workspace::tempoRampAcrossSelection() const
{
    // A selection wholly inside a ramp means the ramp, as no other could go there (decided
    // 9 December 2026, after use).
    const auto span = view().selectionSpan();
    const auto ramps = document_.song().tempoRamps();
    const auto it = std::ranges::find_if(
        ramps, [&](const core::TempoRamp& ramp)
        { return span && ramp.start <= span->first && span->second - 1 <= ramp.end(); });
    return it == ramps.end() ? std::nullopt
                             : std::optional{static_cast<std::size_t>(it - ramps.begin())};
}

void Workspace::openTempoRamp()
{
    if (settingsDraft_)
        return;
    const auto here = selection_ ? tempoRampAcrossSelection() : tempoRampHere();
    if (where() == Where::Lane && pianoRoll_->tempoLane())
    {
        if (here)
            endVisual();
        // The lane's own inspector, which can move the ramp's ends too.
        pianoRoll_->run(here ? "inspector-edit" : "lane-ramp", 0);
        return;
    }
    if (document_.hasPreview())
    {
        refuse("A tempo ramp's settings can't open while another preview is shown");
        return;
    }
    const auto& song = document_.song();
    const auto& meter = meterHere();
    if (here)
    {
        openSettingsDraft(
            std::make_unique<TempoRampDraft>(*this, here, song.tempoRamps()[*here], meter), "To");
        return;
    }
    const auto span = selection_ ? view().selectionSpan() : std::optional{tempoRampSpan()};
    // Ending on the last tick, so ramps on bars one after another don't touch.
    const auto end = span ? std::min(span->second, song.end()) - 1 : core::Tick{0};
    if (!span || end <= span->first)
    {
        refuse("A tempo ramp needs time to go from one tempo to another: select more than one "
               "place",
               MessageKind::Information);
        return;
    }
    const core::TempoRamp ramp{.start = span->first,
                               .length = end - span->first,
                               .from = song.tempo().tempoAt(span->first),
                               .to = song.tempo().tempoAt(end)};
    auto tried = song;
    if (const auto made = tried.addTempoRamp(ramp); !made.done())
    {
        refuse(
            rampRefusal(made, song, ConductorLaneSource::laneRamp(ramp).lane, std::nullopt, meter),
            MessageKind::Warning);
        return;
    }
    // On To, as it starts at the tempo there, and where it goes is what's set.
    openSettingsDraft(std::make_unique<TempoRampDraft>(*this, std::nullopt, ramp, meter), "To");
}

void Workspace::bakeTempoRamp()
{
    const auto here = tempoRampHere();
    if (!here)
    {
        refuse(keysOf("tempo-ramp-bake") +
                   " bakes a tempo ramp into tempo changes: put the cursor in one first",
               MessageKind::Information);
        return;
    }
    // Where it was, as the arrangement's bar can hold more than one.
    const auto at = positionText(meterHere(), document_.song().tempoRamps()[*here].start);
    document_.edit("Bake the tempo ramp", view().place(),
                   [&](core::Song& song) { song.convertTempoRamp(*here); });
    if (auto why = document_.takeRefusal())
    {
        refuse(std::move(*why), MessageKind::Warning);
        return;
    }
    refresh();
    setMessage("The tempo ramp at " + at + " is tempo changes now, to edit one by one",
               MessageKind::Information);
}

} // namespace modal::ui
