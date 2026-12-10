// SPDX-License-Identifier: GPL-3.0-or-later

// The Tempo group's edits of the tempo over a range (decided 9 December 2026): , a s scales or
// shifts it, , a t thins its changes and , a d removes repeated ones.

#include <modal/core/tempo_shaping.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/ramp_fields.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace modal::ui
{

namespace
{

using core::TempoScale;

constexpr const char* kScaleForm = "Scale the tempo by a percentage, as 95%, or change it by BPM "
                                   "with a sign, as +4";

// Hundredths as a decimal, without the places it doesn't need: 9650 as 96.5.
std::string hundredthsText(long long hundredths)
{
    auto text = std::to_string(hundredths);
    if (text.size() < 3)
        text.insert(0, 3 - text.size(), '0');
    text.insert(text.size() - 2, ".");
    while (text.ends_with('0'))
        text.pop_back();
    if (text.ends_with('.'))
        text.pop_back();
    return text;
}

// A tempo to read rather than to edit, to two decimals.
std::string shortBpm(core::Tempo tempo)
{
    return hundredthsText(std::llround(tempo.bpm() * 100));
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

// An edit of the tempo over a range as a draft: in place while it's open, so the tempo strip
// shows it and Space plays the song with it.
class TempoEditDraft : public SettingsDraft
{
public:
    std::string hint() const override
    {
        return "Space plays the song with it · Ctrl-Enter keeps · Esc cancels";
    }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while the tempo's settings were open";
    }

protected:
    using Edit = std::function<void(core::Song&)>;

    TempoEditDraft(Workspace& workspace, std::pair<core::Tick, core::Tick> span, Edit edit)
        : workspace_(workspace)
        , span_(span)
        , place_(positionText(workspace.meterHere(), span.first) + " to " +
                 positionText(workspace.meterHere(), span.second - 1))
        , version_(workspace.document_.version())
        , preview_(workspace.document_.holdPreview(core::Document::PreviewKind::Audition,
                                                   previewed(std::move(edit))))
    {
    }

    // The song with the edit, in place of the one shown before.
    void show(Edit edit)
    {
        preview_.change(previewed(std::move(edit)));
        // The tempo strip comes and goes with the tempo's changes, where it hasn't been chosen.
        workspace_.layOut();
        workspace_.refresh();
    }
    // Takes the draft off the song, to be kept.
    void finish() { preview_.reset(); }

    // The song without the draft, and with it.
    const core::Song& before() const { return workspace_.document_.underlying(); }
    const core::Song& after() const { return workspace_.document_.song(); }

    Workspace& workspace_;
    std::pair<core::Tick, core::Tick> span_;
    std::string place_;

private:
    static core::Document::Preview previewed(Edit edit)
    {
        return [edit = std::move(edit)](const core::Song& song)
        {
            auto shown = song;
            edit(shown);
            return shown;
        };
    }

    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

// Scaling or shifting the tempo: By, with the tempos in the range as they were and become in the
// title, which has room for them, a field's width being fixed.
class TempoScaleDraft final : public TempoEditDraft
{
public:
    TempoScaleDraft(Workspace& workspace, std::pair<core::Tick, core::Tick> span)
        : TempoEditDraft(workspace, span, edit(span, {}))
    {
    }

    Inspection inspection() const override
    {
        const auto was = temposIn(before(), span_.first, span_.second);
        const auto becomes = temposIn(after(), span_.first, span_.second);
        Inspection result{.kind = "Scale the tempo · " + place_ + " · " + temposText(was) +
                                  (becomes == was ? "" : " → " + temposText(becomes)) + " BPM",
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
        scale.amount = std::round((scale.amount + steps) * 100) / 100;
        if (scale.kind == TempoScale::Kind::Percent && scale.amount <= 0)
            return std::nullopt;
        return use(scale);
    }
    bool commit() override
    {
        finish();
        workspace_.keepTempoScale(span_, scale_);
        return true;
    }
    std::string hint() const override { return "95% or +4 · " + TempoEditDraft::hint(); }

private:
    static Edit edit(std::pair<core::Tick, core::Tick> span, TempoScale scale)
    {
        return [span, scale](core::Song& song)
        { core::scaleTempo(song, span.first, span.second, scale); };
    }
    // Shows the song with a scale; why not, if the song refuses it.
    std::optional<std::string> use(TempoScale scale)
    {
        auto tried = before();
        if (const auto result = core::scaleTempo(tried, span_.first, span_.second, scale);
            !result.done())
            return workspace_.tempoScaleRefusal(result);
        scale_ = scale;
        show(edit(span_, scale));
        return std::nullopt;
    }

    TempoScale scale_;
};

// Thinning tempo changes: the most a quarter note and the smallest change, with how many are
// left in the title.
class TempoThinDraft final : public TempoEditDraft
{
public:
    TempoThinDraft(Workspace& workspace, std::pair<core::Tick, core::Tick> span, TempoThinning how)
        : TempoEditDraft(workspace, span, edit(span, how))
        , how_(how)
    {
    }

    Inspection inspection() const override
    {
        const auto was = core::plainTempoChanges(before(), span_.first, span_.second);
        const auto left = core::plainTempoChanges(after(), span_.first, span_.second);
        Inspection result{.kind = "Thin the tempo changes · " + place_ + " · " +
                                  std::to_string(was) +
                                  (left == was ? "" : " → " + std::to_string(left)),
                          .fields = {}};
        result.fields.push_back({.heading = "Per quarter",
                                 .value = std::to_string(how_.per),
                                 .editable = true,
                                 .freeText = true});
        result.fields.push_back({.heading = "Least change",
                                 .value = how_.stepText(),
                                 .editable = true,
                                 .freeText = true});
        return result;
    }
    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        auto how = how_;
        if (auto why = how.set(heading == "Per quarter" ? "per" : "step", text))
            return why;
        use(how);
        return std::nullopt;
    }
    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        auto how = how_;
        if (heading == "Per quarter")
            how.per = std::clamp(how.per + steps, 1, TempoThinning::kMostPer);
        else // by half a BPM
            how.hundredths = std::clamp(how.hundredths + steps * 50, 0, TempoThinning::kMostStep);
        use(how);
        return std::nullopt;
    }
    bool commit() override
    {
        finish();
        workspace_.keepTempoThinning(span_, how_);
        return true;
    }
    std::string hint() const override { return "Tab moves · " + TempoEditDraft::hint(); }

private:
    static Edit edit(std::pair<core::Tick, core::Tick> span, TempoThinning how)
    {
        return [span, how](core::Song& song) { how.apply(song, span); };
    }
    void use(TempoThinning how)
    {
        how_ = how;
        show(edit(span_, how));
    }

    TempoThinning how_;
};

std::optional<std::string> TempoThinning::set(std::string_view name, std::string_view text)
{
    while (text.starts_with(' '))
        text.remove_prefix(1);
    while (text.ends_with(' '))
        text.remove_suffix(1);
    const auto number =
        text.empty() || text.front() == '+' || text.front() == '-' || text.back() == '%'
            ? std::nullopt
            : valueChange(text, 0, name == "per" ? kMostPer : kMostStep, name == "per" ? 1 : 100);
    const int value = number ? (*number)(0) : -1;
    if (name == "per")
    {
        if (value < 1)
            return "Keep from 1 to 96 tempo changes a quarter note";
        per = value;
        return std::nullopt;
    }
    if (value < 0)
        return "The smallest change of tempo kept is from 0 to 100 BPM, as 0.5";
    hundredths = value;
    return std::nullopt;
}

std::string TempoThinning::stepText() const
{
    return hundredthsText(hundredths);
}

std::size_t TempoThinning::apply(core::Song& song, std::pair<core::Tick, core::Tick> span) const
{
    // A run ends at a gap longer than a quarter note, as a controller's gesture does.
    const auto quarter = song.ppqn().quarter();
    return core::thinTempo(song, span.first, span.second, quarter / per, hundredths / 100.0,
                           quarter);
}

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

void Workspace::keepTempoThinning(std::pair<core::Tick, core::Tick> span, TempoThinning how)
{
    removeTempoChanges(
        "Thin the tempo changes", [&](core::Song& song) { return how.apply(song, span); },
        "With those settings there's nothing to thin");
}

void Workspace::removeTempoChanges(const std::string& name,
                                   const std::function<std::size_t(core::Song&)>& edit,
                                   const std::string& none)
{
    // Tried first, so nothing to remove isn't an undo step.
    auto tried = document_.song();
    const auto removed = edit(tried);
    if (removed == 0)
    {
        setMessage(none, MessageKind::Information);
        return;
    }
    document_.edit(name, view().place(), [&](core::Song& song) { edit(song); });
    if (auto why = document_.takeRefusal())
    {
        refuse(std::move(*why), MessageKind::Warning);
        return;
    }
    refresh();
    setMessage("Removed " + std::to_string(removed) +
                   (removed == 1 ? " tempo change" : " tempo changes"),
               MessageKind::Information);
}

CommandResult Workspace::thinTempo(std::string_view arguments)
{
    if (settingsDraft_)
        return {};
    // per= and step=, the panel asking for what isn't given.
    TempoThinning how;
    bool per = false;
    bool step = false;
    while (true)
    {
        const auto start = arguments.find_first_not_of(' ');
        if (start == std::string_view::npos)
            break;
        arguments.remove_prefix(start);
        const auto word = arguments.substr(0, arguments.find(' '));
        arguments.remove_prefix(word.size());
        const auto equals = word.find('=');
        const auto name = word.substr(0, equals);
        if (equals == std::string_view::npos || (name != "per" && name != "step"))
            return CommandResult::error("Use :tempo-thin, or with per= and step=, as "
                                        ":tempo-thin per=4 step=1");
        if (auto why = how.set(name, word.substr(equals + 1)))
            return CommandResult::error(std::move(*why));
        (name == "per" ? per : step) = true;
    }
    if (document_.hasPreview())
        return {false, "The tempo can't be thinned while another preview is shown", false, true};
    const auto span = tempoEditSpan();
    const auto& song = document_.song();
    // The first and last are always kept.
    if (!span || core::plainTempoChanges(song, span->first, span->second) < 3)
    {
        const bool ramp =
            span &&
            std::ranges::any_of(song.tempoRamps(), [&](const core::TempoRamp& each)
                                { return each.start < span->second && each.end() >= span->first; });
        return {false,
                ramp ? "A tempo ramp isn't thinned: change its Density with " +
                           keysOf("tempo-ramp") + ", or bake it with " + keysOf("tempo-ramp-bake") +
                           " first"
                     : std::string{"There are too few tempo changes here to thin"},
                false, true};
    }
    if (!per || !step)
    {
        openSettingsDraft(std::make_unique<TempoThinDraft>(*this, *span, how),
                          per ? "Least change" : "Per quarter");
        return {true};
    }
    keepTempoThinning(*span, how);
    endVisual();
    layOut();
    return {true, message_};
}

CommandResult Workspace::dedupeTempo()
{
    if (settingsDraft_)
        return {};
    if (document_.hasPreview())
        return {false, "The tempo can't be changed while another preview is shown", false, true};
    if (const auto span = tempoEditSpan())
        removeTempoChanges(
            "Remove repeated tempo changes", [&](core::Song& song)
            { return core::removeRepeatedTempo(song, span->first, span->second); },
            "No tempo change here repeats the one before it");
    endVisual();
    layOut();
    return {true, message_};
}

} // namespace modal::ui
