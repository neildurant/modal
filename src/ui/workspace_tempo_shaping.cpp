// SPDX-License-Identifier: GPL-3.0-or-later

// The Tempo group's edits of the tempo over a range (decided 9 December 2026): , a s scales or
// shifts it.

#include <modal/core/tempo_shaping.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace modal::ui
{

namespace
{

using core::TempoScale;

constexpr const char* kScaleForm = "Scale the tempo by a percentage, as 95%, or change it by BPM "
                                   "with a sign, as +4";

// A tempo to read rather than to edit: to two decimals, without those it doesn't need.
std::string shortBpm(core::Tempo tempo)
{
    auto text = std::to_string(std::llround(tempo.bpm() * 100));
    if (text.size() < 3)
        text.insert(0, 3 - text.size(), '0');
    text.insert(text.size() - 2, ".");
    while (text.ends_with('0'))
        text.pop_back();
    if (text.ends_with('.'))
        text.pop_back();
    return text;
}

// The slowest and fastest tempos played in a range.
std::pair<core::Tempo, core::Tempo> temposIn(const core::Song& song, core::Tick from, core::Tick to)
{
    auto slowest = song.tempo().tempoAt(from);
    auto fastest = slowest;
    for (const auto& change : song.tempo().changes())
    {
        if (change.tick <= from || change.tick >= to)
            continue;
        if (change.tempo.bpm() < slowest.bpm())
            slowest = change.tempo;
        if (change.tempo.bpm() > fastest.bpm())
            fastest = change.tempo;
    }
    return {slowest, fastest};
}

std::string temposText(std::pair<core::Tempo, core::Tempo> tempos)
{
    const auto slowest = shortBpm(tempos.first);
    const auto fastest = shortBpm(tempos.second);
    return slowest == fastest ? slowest : slowest + "–" + fastest;
}

} // namespace

// Scaling or shifting the tempo as a draft: By, with the tempos in the range as they
// were and become in the title. In
// place while it's open, so the tempo strip shows it and Space plays the song with it, and kept
// as one undo step.
class TempoScaleDraft final : public SettingsDraft
{
public:
    TempoScaleDraft(Workspace& workspace, std::pair<core::Tick, core::Tick> span)
        : workspace_(workspace)
        , span_(span)
        , place_(positionText(workspace.meterHere(), span.first) + " to " +
                 positionText(workspace.meterHere(), span.second - 1))
        , before_(temposIn(workspace.document_.song(), span.first, span.second))
        , version_(workspace.document_.version())
        , preview_(
              workspace.document_.holdPreview(core::Document::PreviewKind::Audition, previewed()))
    {
    }

    Inspection inspection() const override
    {
        // The tempos in the title, which has room for them, a field's width being fixed.
        const auto after = temposIn(workspace_.document_.song(), span_.first, span_.second);
        Inspection result{.kind = "Scale the tempo · " + place_ + " · " + temposText(before_) +
                                  (after == before_ ? "" : " → " + temposText(after)) + " BPM",
                          .fields = {}};
        result.fields.push_back(
            {.heading = "By", .value = scale_.text(), .editable = true, .freeText = true});
        return result;
    }
    std::optional<std::string> set(const std::string& /*heading*/, const std::string& text) override
    {
        const auto scale = core::parseTempoScale(text);
        return scale ? use(*scale) : std::optional<std::string>{kScaleForm};
    }
    std::optional<std::string> step(const std::string& /*heading*/, int steps) override
    {
        // By 1% or 1 BPM, whichever it's in.
        auto scale = scale_;
        scale.amount += steps;
        if (scale.kind == TempoScale::Kind::Percent && scale.amount <= 0)
            return std::nullopt;
        return use(scale);
    }
    bool commit() override
    {
        preview_.reset();
        workspace_.keepTempoScale(span_, scale_);
        return true;
    }
    std::string hint() const override
    {
        return "95% or +4 · Space plays the song with it · Ctrl-Enter keeps · Esc cancels";
    }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while the tempo's scaling was open";
    }

private:
    // Shows the song with a scale; why not, if the song refuses it.
    std::optional<std::string> use(TempoScale scale)
    {
        scale.amount = std::round(scale.amount * 100) / 100;
        auto tried = workspace_.document_.underlying();
        if (const auto result = core::scaleTempo(tried, span_.first, span_.second, scale);
            !result.done())
            return workspace_.tempoScaleRefusal(result);
        scale_ = scale;
        preview_.change(previewed());
        workspace_.layOut();
        workspace_.refresh();
        return std::nullopt;
    }
    core::Document::Preview previewed() const
    {
        return [span = span_, scale = scale_](const core::Song& song)
        {
            auto shown = song;
            core::scaleTempo(shown, span.first, span.second, scale);
            return shown;
        };
    }

    Workspace& workspace_;
    std::pair<core::Tick, core::Tick> span_;
    TempoScale scale_;
    std::string place_;
    std::pair<core::Tempo, core::Tempo> before_;
    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

std::optional<std::pair<core::Tick, core::Tick>> Workspace::tempoEditSpan() const
{
    if (!selection_)
        return tempoRampSpan();
    auto span = view().selectionSpan();
    const auto& song = document_.song();
    const bool lane = where() == Where::Lane;
    if (!span || (!lane && where() != Where::EventList) || (lane && selection_->span))
        return span;
    // Events selected one by one, rather than time, end at the last one's start.
    const auto last = span->second - 1;
    const bool tempos = lane ? pianoRoll_->tempoLane() : !view().cursor().track;
    if (tempos)
    {
        // Tempo changes: as long as the last of them holds.
        span->second = std::min(song.sectionStart(song.sectionAt(last) + 1), song.end());
        for (const auto& change : song.tempo().changes())
        {
            if (change.tick > last)
            {
                span->second = std::min(span->second, change.tick);
                break;
            }
        }
        return span;
    }
    // A track's: the bars they're in.
    const auto& meter = meterHere();
    return std::pair{meter.barStart(meter.toBarBeatTick(span->first).bar),
                     std::min(meter.barStart(meter.toBarBeatTick(last).bar + 1), song.end())};
}

std::string Workspace::tempoScaleRefusal(const core::TempoScaleResult& result) const
{
    if (result.refusal == core::TempoScaleRefusal::PartOfRamp)
    {
        const auto& ramp = document_.song().tempoRamps()[result.ramp];
        const auto& meter = meterHere();
        return "The tempo ramp from " + positionText(meter, ramp.start) + " to " +
               positionText(meter, ramp.end()) +
               " is only partly in this range: select all of it, or bake it with " +
               keysOf("tempo-ramp-bake") + " first";
    }
    return "That would take " + shortBpm(result.tempo) + " BPM outside 1 to 1000 BPM";
}

void Workspace::keepTempoScale(std::pair<core::Tick, core::Tick> span, core::TempoScale scale)
{
    if (scale.unchanged())
    {
        setMessage("The tempo is as it was", MessageKind::Information);
        return;
    }
    document_.edit("Scale the tempo", view().place(), [&](core::Song& song)
                   { core::scaleTempo(song, span.first, span.second, scale); });
    if (auto why = document_.takeRefusal())
    {
        refuse(std::move(*why), MessageKind::Warning);
        return;
    }
    refresh();
    setMessage((scale.kind == TempoScale::Kind::Percent ? "Scaled the tempo to "
                                                        : "Changed the tempo by ") +
                   scale.text() + (scale.kind == TempoScale::Kind::Percent ? "" : " BPM"),
               MessageKind::Information);
}

CommandResult Workspace::scaleTempo(std::string_view arguments)
{
    if (settingsDraft_)
        return {};
    std::optional<TempoScale> given;
    if (arguments.find_first_not_of(' ') != std::string_view::npos)
    {
        given = core::parseTempoScale(arguments);
        if (!given)
            return CommandResult::error(kScaleForm);
    }
    if (document_.hasPreview())
        return {false, "The tempo can't be scaled while another preview is shown", false, true};
    const auto span = tempoEditSpan();
    if (!span || span->second <= span->first)
        return {false, "There's no time here to scale the tempo of", false, true};
    auto tried = document_.song();
    if (const auto result =
            core::scaleTempo(tried, span->first, span->second, given.value_or(TempoScale{}));
        !result.done())
        return CommandResult::error(tempoScaleRefusal(result));
    if (!given)
    {
        openSettingsDraft(std::make_unique<TempoScaleDraft>(*this, *span), "By");
        return {true};
    }
    keepTempoScale(*span, *given);
    endVisual();
    layOut();
    return {true, message_};
}

} // namespace modal::ui
