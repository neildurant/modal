// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/pitch.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

namespace
{

// A number as a setting writes it, with what follows (50%, 20ms, 16, +10), stepped by an amount
// that suits its unit: five for a percentage or milliseconds, else one, and kept within what the
// setting takes, so stepping never makes a value it refuses (found on trial, 4 December 2026).
// Nothing for what isn't such a number, as a range (30-110) or a length.
std::optional<std::string> steppedNumber(std::string_view text, int steps,
                                         const TransformSetting& setting)
{
    const bool plus = text.starts_with('+');
    const auto digits = plus ? text.substr(1) : text;
    int value = 0;
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
    if (error != std::errc{} || end == digits.data())
        return std::nullopt;
    const std::string_view unit{end, static_cast<std::size_t>(digits.data() + digits.size() - end)};
    if (!unit.empty() && unit != "%" && unit != "ms")
        return std::nullopt;
    const auto stepped = static_cast<std::int64_t>(value) +
                         static_cast<std::int64_t>(steps) * (unit.empty() ? 1 : 5);
    value = static_cast<int>(std::clamp<std::int64_t>(stepped, setting.least, setting.most));
    return (plus && value >= 0 ? "+" : "") + std::to_string(value) + std::string{unit};
}

// A note stepped by semitones, within MIDI's: C4 to C#4. Nothing for what isn't a note.
std::optional<int> steppedPitch(std::string_view text, int steps)
{
    const auto pitch = core::parsePitch(text);
    if (!pitch)
        return std::nullopt;
    return std::clamp(*pitch + steps, 0, 127);
}

// A controller stepped by one, within MIDI's: cc1 to cc2, in any case. Nothing for what isn't.
std::optional<std::string> steppedController(std::string_view text, int steps)
{
    if (text.size() < 3 || (text[0] | 0x20) != 'c' || (text[1] | 0x20) != 'c')
        return std::nullopt;
    int value = 0;
    const auto digits = text.substr(2);
    const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value);
    if (error != std::errc{} || end != digits.data() + digits.size())
        return std::nullopt;
    return "cc" + std::to_string(std::clamp(value + steps, 0, 127));
}

} // namespace

// The settings of a transform that asks them in turn, as a draft in the settings panel
// (decided 4 December 2026): a field for each, in place from opening and following each change,
// worked out from the events as they were when it opened, kept as one undo step and its rules
// remembered for next time.
class TransformDraft final : public SettingsDraft
{
public:
    TransformDraft(Workspace& workspace, std::string op, OperatorTarget target,
                   Workspace::Answers answers, std::size_t openingKeys)
        : workspace_(workspace)
        , op_(std::move(op))
        , target_(std::move(target))
        , answers_(std::move(answers))
        , version_(workspace.document_.version())
        , openingKeys_(openingKeys)
    {
    }

    // Shows the draft; why not, where the transform refused it.
    std::optional<std::string> show()
    {
        accepted_ = use(false);
        return accepted_ ? std::nullopt : refusal();
    }
    Inspection inspection() const override;
    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        const auto setting = settingOf(heading);
        if (!setting)
            return std::nullopt;
        if (transformSettings(op_)[*setting].listed)
            choose(*setting, text);
        else
            answerOf(*setting) = text;
        // Kept, with why the transform refuses it, so another setting can be changed to suit
        // it, as Split's side for its note (found on trial, 4 December 2026); Keep refuses until
        // it's taken.
        if (auto why = show())
            workspace_.refuse(std::move(*why), MessageKind::Warning);
        return std::nullopt;
    }
    std::optional<std::string> step(const std::string& heading, int steps) override;
    bool commit() override { return use(true); }
    std::string hint() const override
    {
        return "Tab moves · Space plays the song with it · Ctrl-Enter keeps · Esc cancels";
    }
    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while " + title() + " was open; select it again";
    }

private:
    std::string title() const
    {
        auto label = std::string{Workspace::findTransform(op_)->label};
        if (const auto at = label.find(" {}"); at != std::string::npos)
            label.erase(at);
        if (const auto at = label.find(" of"); at != std::string::npos && at + 3 == label.size())
            label.erase(at);
        return label;
    }
    std::optional<std::size_t> settingOf(std::string_view heading) const
    {
        const auto settings = transformSettings(op_);
        const auto found = std::ranges::find(settings, heading, &TransformSetting::heading);
        if (found == settings.end())
            return std::nullopt;
        return static_cast<std::size_t>(found - settings.begin());
    }
    std::string& answerOf(std::size_t setting)
    {
        const std::string name{transformSettings(op_)[setting].name};
        const auto found =
            std::ranges::find(answers_, name, &Workspace::Answers::value_type::first);
        if (found != answers_.end())
            return found->second;
        return answers_.emplace_back(name, std::string{}).second;
    }
    const std::string* answerOf(std::size_t setting) const
    {
        const std::string name{transformSettings(op_)[setting].name};
        const auto found =
            std::ranges::find(answers_, name, &Workspace::Answers::value_type::first);
        return found == answers_.end() ? nullptr : &found->second;
    }
    // The first setting with nothing given, which the transform can't do without.
    std::optional<std::string_view> unanswered() const
    {
        const auto settings = transformSettings(op_);
        for (std::size_t i = 0; i < settings.size(); ++i)
        {
            const auto* given = answerOf(i);
            if ((given == nullptr || given->empty()) && !settingSetAside(settings[i], answers_))
                return settings[i].heading;
        }
        return std::nullopt;
    }
    // A choice in a listed setting, as Remap's type: the settings after it as they were last
    // with that choice while the panel's been open, or as they'd start with it, so going to
    // another and back loses nothing.
    void choose(std::size_t setting, const std::string& choice)
    {
        const auto settings = transformSettings(op_);
        const auto was = answerOf(setting);
        if (was == choice)
            return;
        std::vector<std::string> leaving;
        for (std::size_t i = setting + 1; i < settings.size(); ++i)
            leaving.push_back(answerOf(i));
        byChoice_[was] = std::move(leaving);
        answerOf(setting) = choice;
        const auto kept = byChoice_.find(choice);
        for (std::size_t i = setting + 1; i < settings.size(); ++i)
        {
            if (kept != byChoice_.end())
                answerOf(i) = kept->second[i - setting - 1];
            else
            {
                auto value = workspace_.settingDefault(op_, i, target_, answers_);
                answerOf(i) = std::move(value);
            }
        }
    }
    // Shows the draft, or keeps it; whether it could.
    bool use(bool keep);
    std::optional<std::string> refusal() const
    {
        return workspace_.message_.empty() ? std::nullopt
                                           : std::optional<std::string>{workspace_.message_};
    }

    Workspace& workspace_;
    std::string op_;
    OperatorTarget target_;
    Workspace::Answers answers_;
    std::uint64_t version_;
    std::size_t openingKeys_;
    bool accepted_ = false; // whether the transform took the draft as it's shown
    std::map<std::string, std::vector<std::string>> byChoice_;
    core::Document::PreviewHold preview_;
};

Inspection TransformDraft::inspection() const
{
    Inspection result{.kind = title() + " · " + target_.what, .fields = {}};
    const auto settings = transformSettings(op_);
    for (std::size_t i = 0; i < settings.size(); ++i)
    {
        const auto* given = answerOf(i);
        if (settingSetAside(settings[i], answers_))
        {
            // Dimmed, Tab passing it by, its own value kept for when it's used again.
            result.fields.push_back({.heading = std::string{settings[i].heading},
                                     .value = std::string{settings[i].asideText}});
            continue;
        }
        auto values = workspace_.settingValues(op_, i, &target_, answers_);
        const bool offers = !values.empty();
        const bool listed = settings[i].listed;
        result.fields.push_back({.heading = std::string{settings[i].heading},
                                 .value = given != nullptr ? *given : std::string{},
                                 .editable = true,
                                 .freeText = !listed,
                                 .choices = std::move(values),
                                 .suggestions = offers && !listed,
                                 .column = listed});
    }
    return result;
}

std::optional<std::string> TransformDraft::step(const std::string& heading, int steps)
{
    // Through what it offers, or else the number by its unit.
    const auto setting = settingOf(heading);
    if (!setting)
        return std::nullopt;
    const auto& wanted = transformSettings(op_)[*setting];
    const auto before = answerOf(*setting);
    const bool wasAccepted = accepted_;
    const auto values = workspace_.settingValues(op_, *setting, &target_, answers_);
    // Remap's To steps by number, any of its type rather than those the range holds, and
    // empty, on from its From: cc1 to cc2 (found on trial, 4 December 2026, where Up and Down
    // did nothing there).
    const bool remapTo = op_ == "transform-remap" && wanted.name == "to";
    auto from = before;
    if (from.empty() && remapTo)
        from = answerOf(*setting - 1);
    std::string next;
    bool numbered = true; // a number, note or controller rather than one of a list
    if (const auto at = remapTo ? values.end() : std::ranges::find(values, from);
        at != values.end())
    {
        const auto index =
            std::clamp<std::ptrdiff_t>((at - values.begin()) + steps, 0, std::ssize(values) - 1);
        next = values[static_cast<std::size_t>(index)];
        numbered = false;
    }
    else if (auto number = steppedNumber(from, steps, wanted))
        next = std::move(*number);
    else if (const auto pitch = steppedPitch(from, steps))
        next = workspace_.targetPitchName(target_, *pitch);
    else if (auto controller = steppedController(from, steps))
        next = std::move(*controller);
    else if (!values.empty())
    {
        // What isn't one it offers, as a new track's name, goes to the first it does.
        next = values.front();
        numbered = false;
    }
    else
        return std::nullopt;
    answerOf(*setting) = std::move(next);
    // A number the transform refuses, as a lift past its press, isn't taken where the draft
    // was taken before it: stepping stops at the last value it takes, without a word, as at a
    // setting's own limits (decided after trial, 4 December 2026). A choice from a list is
    // shown with why it's refused, rather than seeming not to move (found on trial).
    auto why = show();
    if (why && wasAccepted && numbered)
    {
        answerOf(*setting) = before;
        show();
        return std::nullopt;
    }
    return why;
}

bool TransformDraft::use(bool keep)
{
    auto& ws = workspace_;
    auto& document = ws.document_;
    ws.message_.clear();
    ws.refused_ = false;
    const auto* spec = Workspace::findTransform(op_);
    const auto text = Workspace::settingsText(op_, answers_);
    if (const auto missing = unanswered())
    {
        // Nothing to show until it's answered: the song as it is.
        if (keep)
        {
            ws.refuse(std::string{*missing} + " needs a value", MessageKind::Warning);
            return false;
        }
        if (!preview_)
            preview_ = document.holdPreview(core::Document::PreviewKind::Audition,
                                            [](const core::Song& song) { return song; });
        else
            preview_.change([](const core::Song& song) { return song; });
        ws.refresh();
        return true;
    }
    if (!keep)
    {
        auto result = document.underlying();
        {
            const Workspace::EditsInto into{ws, result};
            (ws.*spec->apply)(op_, target_, text);
        }
        if (ws.refused_)
            result = document.underlying();
        auto shown = [document = &document, version = version_,
                      result = std::move(result)](const core::Song& song)
        { return document->version() == version ? result : song; };
        if (preview_)
            preview_.change(std::move(shown));
        else
            preview_ =
                document.holdPreview(core::Document::PreviewKind::Audition, std::move(shown));
        ws.refresh();
        return !ws.refused_;
    }
    (ws.*spec->apply)(op_, target_, text);
    if (ws.refused_)
        return false;
    ws.rememberAnswers(op_, answers_);
    if (!ws.repeat_.replaying && openingKeys_ > 0)
    {
        // Replay takes the target again and applies the kept settings directly.
        ws.repeat_.changeKeys.resize(openingKeys_);
        ws.repeat_.changeSettings = Workspace::SettingsRepeat{op_, text};
    }
    return true;
}

void Workspace::openTransformSettings(const std::string& op, const OperatorTarget& target,
                                      const Answers& answers)
{
    if (document_.hasPreview())
    {
        refuse("Not while another preview is shown");
        return;
    }
    // Each setting as given, else as remembered or worked out where it's asked; the first
    // question not given is where editing starts.
    const auto settings = transformSettings(op);
    Answers filled = answers;
    std::string_view first;
    for (std::size_t i = 0; i < settings.size(); ++i)
    {
        const std::string name{settings[i].name};
        if (std::ranges::find(answers, name, &Answers::value_type::first) != answers.end())
            continue;
        auto value = settingDefault(op, i, target, filled);
        // What it acts on, known from where it's used, isn't a question to start on.
        if (first.empty() && !(settings[i].target && !value.empty()) && !knownHere(op, i))
            first = settings[i].heading;
        filled.emplace_back(name, std::move(value));
    }
    auto draft =
        std::make_unique<TransformDraft>(*this, op, target, filled, repeat_.changeKeys.size());
    const auto why = draft->show();
    openSettingsDraft(std::move(draft), first);
    if (why)
        refuse(*why, MessageKind::Warning);
}

} // namespace modal::ui
