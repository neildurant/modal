// SPDX-License-Identifier: GPL-3.0-or-later

// The operators other than d and y (decided for milestone 6): each view says what a range or
// object takes, and the workspace changes those events the same way in every view.

#include <modal/core/controllers.hpp>
#include <modal/core/event_query.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/core/transforms.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <numeric>
#include <random>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

// An event as words, for messages: "the C4 at 3:1:000", "the Sustain at 3:1:120".
std::string eventText(const core::Event& event, const core::Song& song, core::TrackId track)
{
    std::string what = "event";
    if (const auto* note = std::get_if<core::Note>(&event.data))
    {
        what = core::pitchName(note->pitch, core::spellingKey(song, track, event.tick));
    }
    else if (const auto* change = std::get_if<core::ControlChange>(&event.data))
    {
        const auto name = core::controllerName(change->controller);
        what = name.empty() ? "controller " + std::to_string(change->controller) : name;
    }
    return "the " + what + " at " + positionText(song.meter(track), event.tick);
}

std::string refusalText(const core::Refusal& refusal, const core::Song& song, core::TrackId track)
{
    using enum core::Refusal::Reason;
    const auto& meter = song.meter(track);
    auto text = eventText(refusal.event, song, track);
    text[0] = 'T';
    const auto other = refusal.other ? eventText(*refusal.other, song, track) : std::string{};
    switch (refusal.reason)
    {
    case AboveHighest:
        return text + " would go above G9, the highest note";
    case BelowLowest:
        return text + " would go below C-1, the lowest note";
    case BeforeStart:
        return text + " would go before the song's start";
    case PastEnd:
        return text + " would go past the song's end";
    case Overlap:
        return text + " would overlap " + other;
    case Order:
        return text + " would move past " + other;
    case UnknownControlValue:
        return "No held controller value is known at " + positionText(meter, refusal.event.tick) +
               "; set one there before retrograde";
    case PartialControlContour:
        return "Retrograde needs every lane message inside the span; use a complete time selection";
    case ControlStateChange:
        return "Retrograde cannot cross a reset, program change or SysEx at " +
               positionText(meter, refusal.event.tick);
    }
    return text;
}

std::string times(int count, std::string_view one, std::string_view many)
{
    return count == 1 ? std::string{one} : std::to_string(count) + " " + std::string{many};
}

// What a transform's told: its amount, the first word not NAME=VALUE (or its default), and
// its options. to= takes the rest of the line, as a track's name may have spaces, whether typed
// on the command line or in answer to a question.
struct Told
{
    std::string amount;
    std::vector<std::pair<std::string, std::string>> options;
};

Told told(std::string_view text, std::string_view name)
{
    Told result;
    std::size_t at = 0;
    while (at < text.size())
    {
        const auto start = text.find_first_not_of(" \t,", at);
        if (start == std::string_view::npos)
        {
            break;
        }
        if (text.substr(start).starts_with("to="))
        {
            auto track = text.substr(start + 3);
            track.remove_suffix(track.size() -
                                std::min(track.find_last_not_of(" \t") + 1, track.size()));
            result.options.emplace_back("to", track);
            break;
        }
        auto end = std::min(text.find_first_of(" \t,", start), text.size());
        // A polyrhythm's each bar and each beat, the values of two words.
        if (text.substr(start, end - start).ends_with("=each"))
        {
            const auto second = text.find_first_not_of(' ', end);
            if (second != std::string_view::npos && second > end)
                end = std::min(text.find_first_of(" \t,", second), text.size());
        }
        const auto word = text.substr(start, end - start);
        if (const auto equals = word.find('='); equals != std::string_view::npos && equals > 0)
        {
            result.options.emplace_back(word.substr(0, equals), word.substr(equals + 1));
        }
        else if (result.amount.empty())
        {
            result.amount = word;
        }
        else
        {
            result.amount += " " + std::string{word};
        }
        at = end;
    }
    if (result.amount.empty() && !name.empty())
    {
        // Its default: the first setting's, or its question's.
        if (const auto* spec = Workspace::findTransform(name))
        {
            result.amount = spec->settings.empty() ? spec->answer : spec->settings.front().answer;
        }
    }
    return result;
}

// A whole number, with or without a % after it, from 0 to most.
std::optional<int> percentUpTo(std::string_view text, int most)
{
    if (text.ends_with('%'))
    {
        text.remove_suffix(1);
    }
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size() || value < 0 ||
        value > most)
    {
        return std::nullopt;
    }
    return value;
}

std::string_view trimmed(std::string_view text)
{
    const auto start = text.find_first_not_of(" \t");
    if (start == std::string_view::npos)
    {
        return {};
    }
    return text.substr(start, text.find_last_not_of(" \t") - start + 1);
}

// Words as Modal reads them, in any case: CC1 as cc1, Program as program (found on trial,
// 4 December 2026).
std::string lowerAscii(std::string_view text)
{
    std::string lower{text};
    for (auto& c : lower)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return lower;
}

// A continuous stream shared by the controller shaping commands.
std::optional<core::ControlStreams> controlStream(std::string_view given, bool all = false)
{
    using Kind = core::ControlStreams::Kind;
    const auto lower = lowerAscii(given);
    const std::string_view text = lower;
    if (all && text == "all")
    {
        return core::ControlStreams{};
    }
    if (text == "bend")
    {
        return core::ControlStreams{Kind::Bend};
    }
    if (text == "aftertouch")
    {
        return core::ControlStreams{Kind::Aftertouch};
    }
    if (text.starts_with("cc") && !text.ends_with('%'))
    {
        if (const auto cc = percentUpTo(text.substr(2), 127); cc && core::isThinnable(*cc))
        {
            return core::ControlStreams{Kind::Controller, *cc};
        }
    }
    return std::nullopt;
}

// The type a remapping's from says when typed in full: cc1, program 5 or C1; or nothing.
std::string remapType(std::string_view given)
{
    const auto lower = lowerAscii(trimmed(given));
    const std::string_view from = lower;
    if (from.size() > 2 && from.starts_with("cc") &&
        std::isdigit(static_cast<unsigned char>(from[2])) != 0)
    {
        return "controller";
    }
    if (from.starts_with("program"))
    {
        return "program";
    }
    return core::parsePitch(from) ? "note" : "";
}

} // namespace

bool isOperator(std::string_view command)
{
    // The transforms are operators too, each in the transform menu (decided November 2026).
    constexpr std::array<std::string_view, 10> kOperators{
        "operator-delete",         "operator-yank",        "operator-transpose-up",
        "operator-transpose-down", "operator-shift-later", "operator-shift-earlier",
        "operator-quantize",       "operator-velocity",    "operator-humanize",
        "operator-transform"};
    return command.starts_with("transform-") ||
           std::ranges::find(kOperators, command) != kOperators.end();
}

void Workspace::askSettings(const std::string& op, const OperatorTarget& target, Answers answers)
{
    // The first setting not yet given asked for, its default at Enter; an answer may give
    // others as NAME=VALUE, which aren't then asked for. Once all are given, done.
    const auto settings = transformSettings(op);
    // A setting another sets aside, given all the same, would be quietly passed by.
    for (const auto& setting : settings)
    {
        const auto given =
            std::ranges::find(answers, std::string{setting.name}, &Answers::value_type::first);
        if (given != answers.end() && given->second != setting.answer &&
            settingSetAside(setting, answers))
        {
            refuse(std::string{setting.heading} + " isn't used with " +
                       std::string{setting.asideWhen} + "; leave it out",
                   MessageKind::Warning);
            return;
        }
    }
    // With more than one still to answer, the settings panel shows them together (decided
    // 3 December 2026 for Quantise, 4 December 2026 for the rest), unless . is repeating what
    // one kept, which applies it again.
    // What it acts on, where it's known from where it's used (a lane's controller), isn't
    // counted, so the lane's quick keys keep their one question.
    std::ptrdiff_t missing = 0;
    for (const auto& setting : settings)
    {
        if (std::ranges::find(answers, setting.name, &Answers::value_type::first) != answers.end())
            continue;
        if (!setting.prompted || settingSetAside(setting, answers))
            continue;
        if (setting.target && !defaultAnswer(setting.answer, target, answers).empty())
            continue;
        ++missing;
    }
    const bool known =
        std::ranges::all_of(answers,
                            [&](const auto& answer)
                            {
                                return std::ranges::find(settings, std::string_view{answer.first},
                                                         &TransformSetting::name) != settings.end();
                            });
    if (missing > 1 && known)
    {
        if (repeat_.playbackSettings && repeat_.playbackSettings->command == op)
        {
            const auto repeated = *std::exchange(repeat_.playbackSettings, std::nullopt);
            (this->*findTransform(op)->apply)(op, target, repeated.arguments);
            return;
        }
        if (op == "transform-quantize")
            openQuantizeSettings(target, answers);
        else
            openTransformSettings(op, target, answers);
        return;
    }
    for (std::size_t i = 0; i < settings.size(); ++i)
    {
        const std::string name{settings[i].name};
        if (std::ranges::find(answers, name, &Answers::value_type::first) != answers.end() ||
            !settings[i].prompted || settingSetAside(settings[i], answers))
        {
            continue;
        }
        auto label = std::string{findTransform(op)->label};
        label.replace(label.find("{}"), 2, target.what);
        const auto answer = settingDefault(op, i, target, answers);
        std::string question{settings[i].question};
        if (const auto at = question.find("{centre}"); at != std::string::npos)
        {
            const auto which =
                std::ranges::find(answers, std::string{}, &Answers::value_type::first);
            const auto stream =
                which == answers.end() ? std::nullopt : controlStream(which->second);
            question.replace(at, 8, stream ? std::to_string(core::controlCentre(*stream)) : "0");
        }
        if (const auto at = question.find("{type}"); at != std::string::npos)
        {
            question.replace(at, 6, givenAnswer(answers, "type"));
        }
        // One of a fixed few, as which pedal to clear: chosen from a list open under the
        // question, the default lit (decided 4 December 2026).
        const auto& asked = settings[i];
        std::vector<std::string> values{asked.values.begin(), asked.values.end()};
        std::string written;
        for (const auto& value : values)
            written += (written.empty() ? "" : "|") + value;
        if (!values.empty() && asked.form == written && !asked.lengths && !asked.controls &&
            !asked.tracks && !asked.listed)
        {
            const auto lit = std::ranges::find(values, answer);
            const auto at =
                lit == values.end() ? 0 : static_cast<std::size_t>(lit - values.begin());
            askChoice(
                label + ", " + question + ": ", values,
                [this, op, target, answers, name, values](std::size_t chosen) mutable
                {
                    if (selection_)
                        endVisual(); // a selection the question was about, as answered
                    answers.emplace_back(name, values[chosen]);
                    askSettings(op, target, std::move(answers));
                },
                at);
            return;
        }
        label += ", " + question + " (" + (answer.empty() ? settingForm(op, i, answers) : answer) +
                 "): ";
        askFor(
            std::move(label),
            [this, op, target, answers, name](const std::string& text) mutable
            {
                for (const auto& [option, given] : told(text, {}).options)
                {
                    answers.emplace_back(option, given);
                }
                auto amount = told(text, {}).amount;
                if (op == "transform-remap" && name == "type")
                    amount = lowerAscii(amount);
                if (op == "transform-remap" && name == "type" && amount != "program" &&
                    amount != "controller" && amount != "note" && !remapType(amount).empty())
                {
                    // What to remap from typed in full, cc1, program 5 or C1, says the type.
                    answers.emplace_back("type", remapType(amount));
                    answers.emplace_back("", amount);
                }
                else if (op == "transform-remap" && name == "type" && amount != "program" &&
                         amount != "controller" && amount != "note")
                {
                    refuse("Not a type to remap: " + amount + "; type program, controller or note",
                           MessageKind::Warning);
                    return;
                }
                else
                {
                    answers.emplace_back(name, amount);
                }
                askSettings(op, target, std::move(answers));
            },
            answer);
        prompt_.answerCommand = op;
        prompt_.answerSetting = i;
        prompt_.answerTarget = target;
        prompt_.answerGiven = answers;
        suggest();
        return;
    }
    (this->*findTransform(op)->apply)(op, target, settingsText(op, answers));
}

std::string Workspace::settingsText(std::string_view op, const Answers& answers)
{
    // In the settings' order, so the last (a track's name, which may have spaces) comes last;
    // then any others given.
    const auto settings = transformSettings(op);
    std::string text;
    for (const auto& setting : settings)
    {
        const auto given =
            std::ranges::find(answers, std::string{setting.name}, &Answers::value_type::first);
        if (given == answers.end() || settingSetAside(setting, answers))
            continue;
        // One of its values in any case, as that value: Above as above.
        auto value = given->second;
        const auto lower = lowerAscii(value);
        if (const auto same = std::ranges::find(setting.values, std::string_view{lower});
            same != setting.values.end())
            value = std::string{*same};
        text += (setting.name.empty() ? value : std::string{setting.name} + "=" + value) + " ";
    }
    for (const auto& [name, value] : answers)
    {
        if (std::ranges::find(settings, std::string_view{name}, &TransformSetting::name) ==
            settings.end())
        {
            text += name + "=" + value + " ";
        }
    }
    if (!text.empty())
        text.pop_back();
    return text;
}

Workspace::Answers Workspace::rememberedAnswers(std::string_view op) const
{
    const auto said = told(remembered_.transformArguments(op), {});
    Answers answers;
    if (!said.amount.empty())
        answers.emplace_back(std::string{}, said.amount);
    for (const auto& [name, value] : said.options)
        answers.emplace_back(name, value);
    return answers;
}

void Workspace::rememberAnswers(std::string_view op, const Answers& answers)
{
    // The rules, without what the transform acted on or what was known from where it was used.
    Answers rules;
    const auto settings = transformSettings(op);
    for (std::size_t i = 0; i < settings.size(); ++i)
    {
        const auto& setting = settings[i];
        const auto given =
            std::ranges::find(answers, std::string{setting.name}, &Answers::value_type::first);
        if (!setting.target && setting.remembered && !knownHere(op, i) && given != answers.end() &&
            !given->second.empty())
            rules.push_back(*given);
    }
    auto text = settingsText(op, rules);
    if (text != remembered_.transformArguments(op))
    {
        remembered_.setTransformArguments(std::string{op}, std::move(text));
        rememberedChanged();
    }
}

bool Workspace::knownHere(std::string_view op, std::size_t setting) const
{
    return op == "transform-remap" && transformSettings(op)[setting].name == "type" &&
           shown() == ViewKind::PianoRoll && pianoRoll().inLane() && !pianoRoll().velocityLane() &&
           pianoRoll().lane().kind == core::Lane::Kind::Controller;
}

std::optional<core::ChordObject> Workspace::sharedVoicing(const OperatorTarget& target) const
{
    // The first chord object taken, where the target takes chord objects alone and they all
    // have its inversion, shape and leading.
    const auto& song = songToChange();
    std::optional<core::ChordObject> shared;
    for (const auto& part : target.parts)
    {
        const auto events = core::targetEvents(song, part.target);
        if (std::ranges::any_of(part.events, [&](std::size_t i) { return (*events)[i].isNote(); }))
            return std::nullopt;
        if (part.target.take)
            continue;
        const auto objects = song.chordObjects(part.target.track);
        for (const auto i : part.chords)
        {
            const auto& object = objects[i];
            if (!shared)
                shared = object;
            else if (shared->inversion != object.inversion || shared->shape != object.shape ||
                     shared->nearest != object.nearest)
                return std::nullopt;
        }
    }
    return shared;
}

std::string Workspace::settingDefault(std::string_view op, std::size_t setting,
                                      const OperatorTarget& target, const Answers& answers) const
{
    const auto& wanted = transformSettings(op)[setting];
    if (op == "transform-voice")
    {
        // Voicing only chord objects, the panel starts from the settings they share, so
        // opening it changes nothing until a setting is.
        if (const auto shared = sharedVoicing(target))
        {
            if (wanted.name == "shape")
                return std::string{core::toString(shared->shape)};
            if (wanted.name == "leading")
                return shared->nearest ? "nearest" : "off";
            return std::to_string(shared->nearest ? 0 : shared->inversion);
        }
    }
    if (!wanted.target && wanted.remembered && !knownHere(op, setting))
    {
        const auto remembered = rememberedAnswers(op);
        const auto found =
            std::ranges::find(remembered, std::string{wanted.name}, &Answers::value_type::first);
        // Remap's type as remembered only where the range holds that type.
        if (found != remembered.end() &&
            (wanted.answer != "{remap-type}" || !remapChoices(found->second, target).empty()))
            return found->second;
    }
    return defaultAnswer(wanted.answer, target, answers);
}

std::string Workspace::defaultAnswer(std::string_view answer, const OperatorTarget& target,
                                     const Answers& answers) const
{
    // A default worked out as it's asked: the tracks' grid, the pedalling settings, a new track
    // named after the first's and the side moved, the range's first note or the search's query.
    if (answer == "{lane}" || answer == "{lane-all}")
    {
        const auto fallback = answer == "{lane-all}" ? "all" : "";
        if (shown() != ViewKind::PianoRoll || !pianoRoll().inLane())
        {
            return fallback;
        }
        const auto lane = pianoRoll().lane();
        if (!core::rampable(lane))
        {
            return fallback;
        }
        if (lane.kind == core::Lane::Kind::PitchBend)
        {
            return "bend";
        }
        if (lane.kind == core::Lane::Kind::Pressure)
        {
            return "aftertouch";
        }
        return "cc" + std::to_string(lane.controller);
    }
    if (answer == "{grid}")
    {
        return gridOf(target);
    }
    if (answer == "{lift}" || answer == "{press}")
    {
        return std::to_string((answer == "{lift}" ? pedalLift_ : pedalPress_).count()) + "ms";
    }
    if (answer == "{track}")
    {
        const auto side =
            std::ranges::find(answers, std::string{"side"}, &Answers::value_type::first);
        const auto* first =
            target.parts.empty() ? nullptr : songToChange().track(target.parts[0].target.track);
        return (first != nullptr ? first->name : std::string{"Track"}) +
               (side != answers.end() && side->second == "below" ? " low" : " high");
    }
    if (answer == "{first}")
    {
        return firstPitch(target);
    }
    if (answer == "{split-at}")
    {
        // The middle of the notes' pitches, so a split shows its effect without taking them
        // all; with one pitch, just past it on the side that leaves it where it is (decided
        // after trial, 4 December 2026).
        std::optional<std::pair<int, int>> range;
        for (const auto& part : target.parts)
        {
            const auto eventRead = core::targetEvents(songToChange(), part.target);
            const auto& events = *eventRead;
            for (const auto i : part.events)
                if (const auto* note = std::get_if<core::Note>(&events[i].data))
                    range = std::pair{std::min(range ? range->first : 127, int{note->pitch}),
                                      std::max(range ? range->second : 0, int{note->pitch})};
        }
        if (!range)
            return "C4";
        auto side = givenAnswer(answers, "side");
        if (side.empty())
            side = givenAnswer(rememberedAnswers("transform-split"), "side");
        const bool below = side == "below";
        const int at = range->first == range->second
                           ? (below ? range->first : std::min(range->first + 1, 127))
                           : (range->first + range->second + 1) / 2;
        return targetPitchName(target, at);
    }
    if (answer == "{search}")
    {
        return searching_.query ? searching_.text : std::string{};
    }
    if (answer == "{remap-type}")
    {
        // A controller's in its lane, a note's elsewhere (decided 19 November 2026), or where
        // the range holds none, the first type it does hold (decided 4 December 2026).
        const bool controllerLane = shown() == ViewKind::PianoRoll && pianoRoll().inLane() &&
                                    !pianoRoll().velocityLane() &&
                                    pianoRoll().lane().kind == core::Lane::Kind::Controller;
        if (controllerLane)
            return "controller";
        for (const auto* type : {"note", "controller", "program"})
            if (!remapChoices(type, target).empty())
                return type;
        return "note";
    }
    if (answer == "{remap-from}")
    {
        // The lane's controller, or the first of the type in the range.
        const auto type = givenAnswer(answers, "type");
        if (type == "controller" && shown() == ViewKind::PianoRoll && pianoRoll().inLane() &&
            !pianoRoll().velocityLane() && pianoRoll().lane().kind == core::Lane::Kind::Controller)
        {
            return "cc" + std::to_string(pianoRoll().lane().controller);
        }
        const auto present = remapChoices(type, target);
        if (type == "note")
        {
            return present.empty() ? std::string{} : firstPitch(target);
        }
        return present.empty() ? std::string{} : firstOfType(type, target);
    }
    return std::string{answer};
}

std::string Workspace::givenAnswer(const Answers& answers, std::string_view name)
{
    const auto given = std::ranges::find(answers, std::string{name}, &Answers::value_type::first);
    return given == answers.end() ? std::string{} : given->second;
}

std::string Workspace::settingForm(std::string_view op, std::size_t setting,
                                   const Answers& answers) const
{
    // How a setting is written; remapping's from and to as its type writes them.
    const auto settings = transformSettings(op);
    if (setting >= settings.size())
    {
        return {};
    }
    if (op == "transform-remap" && setting > 0)
    {
        const auto type = givenAnswer(answers, "type");
        if (type == "controller")
        {
            return setting == 1 ? "0 to 127, or cc1" : "0 to 127, or cc11";
        }
        if (type == "program")
        {
            return "0 to 127";
        }
        if (type == "note")
        {
            return setting == 1 ? "a note, as C1" : "a note, as D1";
        }
    }
    return std::string{settings[setting].form};
}

std::vector<std::string> Workspace::remapChoices(std::string_view type,
                                                 const OperatorTarget& target) const
{
    // What of a type the range holds, in order: controllers as cc1, notes by pitch, programs.
    std::vector<int> numbers;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(songToChange(), part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            const auto& data = events[i].data;
            if (const auto* cc = std::get_if<core::ControlChange>(&data);
                cc && type == "controller")
            {
                numbers.push_back(cc->controller);
            }
            else if (const auto* note = std::get_if<core::Note>(&data); note && type == "note")
            {
                numbers.push_back(note->pitch);
            }
            else if (const auto* program = std::get_if<core::ProgramChange>(&data);
                     program && type == "program")
            {
                numbers.push_back(program->program);
            }
        }
    }
    std::ranges::sort(numbers);
    numbers.erase(std::unique(numbers.begin(), numbers.end()), numbers.end());
    std::vector<std::string> result;
    for (const auto number : numbers)
    {
        result.push_back(type == "controller" ? "cc" + std::to_string(number)
                         : type == "note"     ? targetPitchName(target, number)
                                              : std::to_string(number));
    }
    return result;
}

std::string Workspace::firstOfType(std::string_view type, const OperatorTarget& target) const
{
    // The earliest controller or program change the range holds, as remapping writes it.
    std::optional<std::pair<core::Tick, int>> first;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(songToChange(), part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            std::optional<int> number;
            if (const auto* cc = std::get_if<core::ControlChange>(&events[i].data);
                cc && type == "controller")
            {
                number = cc->controller;
            }
            else if (const auto* program = std::get_if<core::ProgramChange>(&events[i].data);
                     program && type == "program")
            {
                number = program->program;
            }
            if (number)
            {
                first = std::min(first.value_or(std::pair{events[i].tick, *number}),
                                 std::pair{events[i].tick, *number});
            }
        }
    }
    if (!first)
    {
        return {};
    }
    return (type == "controller" ? "cc" : "") + std::to_string(first->second);
}

namespace
{
// What a transform in a key is doing, to start a refusal.
std::string_view keyedName(std::string_view op)
{
    return op == "transform-mode"         ? "Changing mode"
           : op == "transform-invert-key" ? "Inverting in a key"
                                          : "Transposing in a key";
}
} // namespace

bool Workspace::askTransform(const TransformSpec& spec, const OperatorTarget& target)
{
    // As it asks: nothing, a key and then the rest, its settings in turn, or one question.
    switch (spec.asks)
    {
    case TransformSpec::Asks::Nothing:
        return (this->*spec.apply)(spec.name, target, {});
    case TransformSpec::Asks::Key:
        if (const auto pitched = pitchedPart(target, keyedName(spec.name)))
        {
            askKey(*pitched, [this, op = std::string{spec.name}, pitched = *pitched](
                                 const core::Key& key) { askKeyed(op, pitched, key); });
        }
        return true;
    case TransformSpec::Asks::InTurn:
        askSettings(std::string{spec.name}, target, {});
        return true;
    case TransformSpec::Asks::Once:
        if (spec.name == "transform-filter")
        {
            openFilter(target);
            return true;
        }
        break;
    }
    const auto answer = defaultAnswer(spec.answer, target, {});
    auto label = std::string{spec.label};
    label.replace(label.find("{}"), 2, target.what);
    label += " (" + (answer.empty() ? std::string{spec.examples} : answer) + "): ";
    askFor(
        std::move(label), [this, name = std::string{spec.name}, target](const std::string& text)
        { applyTransform(name, target, text); }, answer);
    prompt_.answerCommand = spec.name;
    suggest();
    return true;
}

std::string Workspace::optionsCommand() const
{
    // The transform asking, or the one on the : line, for its settings.
    if (prompt_.answer)
    {
        return prompt_.answerCommand;
    }
    const auto text = encodeUtf8(prompt_.line.text());
    const auto start = text.find_first_not_of(' ');
    if (start == std::string::npos)
    {
        return {};
    }
    const auto* info = commands_.find(text.substr(start, text.find(' ', start) - start));
    return info != nullptr ? std::string{info->name} : std::string{};
}

std::vector<Key> Workspace::transformKeys() const
{
    // The keys the transforms' bindings start with, the menu's (<leader>x at first), so a
    // user's own bindings make the menu theirs: the longest that every transform can be
    // reached from, as some are bound elsewhere too, the pedalling tools under , c P.
    std::vector<std::pair<std::vector<Key>, std::string>> bound;
    std::vector<std::string> commands;
    for (const auto& [keys, binding] : keymap_.bindings(Mode::Normal))
    {
        if (binding.command.starts_with("transform-") && keys.size() >= 2)
        {
            bound.emplace_back(keys, binding.command);
            if (std::ranges::find(commands, binding.command) == commands.end())
            {
                commands.push_back(binding.command);
            }
        }
    }
    std::vector<Key> best;
    for (const auto& [keys, command] : bound)
    {
        for (std::size_t length = keys.size() - 1; length > best.size(); --length)
        {
            const std::span<const Key> prefix{keys.data(), length};
            const bool all = std::ranges::all_of(
                commands,
                [&](const std::string& each)
                {
                    return std::ranges::any_of(
                        bound,
                        [&](const auto& other)
                        {
                            return other.second == each && other.first.size() > length &&
                                   std::ranges::equal(prefix, std::span{other.first}.first(length));
                        });
                });
            if (all)
            {
                best.assign(prefix.begin(), prefix.end());
                break;
            }
        }
    }
    return best;
}

bool Workspace::openTransformMenu(OperatorTarget target)
{
    // ! and a range: the range kept and the menu's keys typed, so the hint menu shows the
    // transforms at once and the next key picks one, as the same keys before a range would
    // (decided November 2026).
    const auto keys = transformKeys();
    if (keys.empty())
    {
        refuse("No keys start the transforms, for a menu of them", MessageKind::Warning);
        return true;
    }
    transformTarget_ = std::move(target);
    for (const auto& key : keys)
    {
        keys_.key(keymapHere(), Mode::Normal, keys_.typed(key), lastTime_);
    }
    return true;
}

namespace
{

// A transform's arguments with each of a setting's own values as it writes them, whatever the
// case typed (side=ABOVE as side=above), the rest as typed; to= and what follows, a track's
// name, left as it is.
std::string ownValues(std::string_view op, std::string_view arguments)
{
    const auto settings = transformSettings(op);
    // A word as the setting it gives writes it, where it's one of that setting's values.
    const auto own = [&](std::string_view name,
                         std::string_view value) -> std::optional<std::string>
    {
        const auto wanted = std::ranges::find(settings, name, &TransformSetting::name);
        if (wanted == settings.end())
            return std::nullopt;
        const auto lower = lowerAscii(value);
        const auto same = std::ranges::find(wanted->values, std::string_view{lower});
        if (same == wanted->values.end())
            return std::nullopt;
        return std::string{*same};
    };
    std::string result;
    std::size_t at = 0;
    bool amountSeen = false;
    while (at < arguments.size())
    {
        const auto start = arguments.find_first_not_of(" \t,", at);
        if (start == std::string_view::npos || arguments.substr(start).starts_with("to="))
        {
            result += arguments.substr(at);
            break;
        }
        const auto end = std::min(arguments.find_first_of(" \t,", start), arguments.size());
        result += arguments.substr(at, start - at);
        const auto word = arguments.substr(start, end - start);
        std::optional<std::string> changed;
        if (const auto equals = word.find('='); equals != std::string_view::npos)
        {
            if (auto value = own(word.substr(0, equals), word.substr(equals + 1)))
                changed = std::string{word.substr(0, equals + 1)} + *value;
        }
        else if (!std::exchange(amountSeen, true))
            changed = own({}, word);
        result += changed ? *changed : std::string{word};
        at = end;
    }
    return result;
}

} // namespace

CommandResult Workspace::transformLine(std::string_view name, std::string_view arguments)
{
    // At the : prompt, the selection's events, or else the cursor's bar's, as a doubled
    // operator takes it; asking, as the keys do, when it's given nothing.
    const auto [motion, count] =
        selection_ ? selectionRange(name) : std::pair{std::string{"operator-line"}, 0};
    auto target = name == kPolyrhythm ? timeTarget(motion, count) : view().target(motion, count);
    if (!target || refusedEmpty(name, *target))
    {
        return {true};
    }
    if (!target->keySpan)
    {
        target->keySpan = keySpanOf(motion, count);
    }
    if (const auto range = view().cutRange(motion, count))
    {
        target->span = std::pair{range->from, range->to};
    }
    if (selection_ && selection_->filter && !onlyMatches(*target))
    {
        return {true};
    }
    if (!prepareLaneTimingTarget(name, *target))
    {
        return {true};
    }
    if (trimmed(arguments).empty())
    {
        presetTarget_ = std::move(target);
        transform(name, 1, "preset", 0);
        presetTarget_.reset();
        return {true};
    }
    applyTransform(name, *target, ownValues(name, arguments));
    return {true};
}

bool Workspace::velocityOverTime(std::string_view name, const OperatorTarget& target,
                                 const std::string& text)
{
    using Kind = core::VelocityDynamics::Kind;
    using Centre = core::VelocityDynamics::Centre;
    const auto kind = name.ends_with("compress") ? Kind::Compress
                      : name.ends_with("expand") ? Kind::Expand
                                                 : Kind::Shape;
    const auto word = kind == Kind::Compress ? std::string{"Compress"}
                      : kind == Kind::Expand ? std::string{"Expand"}
                                             : std::string{"Phrase"};
    const auto said = told(text, name);
    const auto percent = percentUpTo(said.amount, kind == Kind::Compress ? 100 : 1000);
    if (!percent)
    {
        refuse("Not a percentage: " + said.amount +
                   (kind == Kind::Compress ? "; type 0% to 100%, as 50%"
                                           : "; type one up to 1000%, as 50%"),
               MessageKind::Warning);
        return true;
    }
    core::VelocityDynamics dynamics{.kind = kind, .percent = *percent};
    // The window: bars (1bar, 2bars) at the note's meter, or a note length (1/2).
    std::string window = "1bar";
    for (const auto& [option, value] : said.options)
    {
        if (option == "window")
        {
            window = value;
        }
        else if (option == "centre" || option == "center")
        {
            const auto fixed = percentUpTo(value, 127);
            if (value == "local" || value == "average" || (fixed && *fixed > 0))
            {
                dynamics.centre = value == "local"     ? Centre::Local
                                  : value == "average" ? Centre::Average
                                                       : Centre::Fixed;
                dynamics.fixed = fixed.value_or(64);
                continue;
            }
            refuse("Not a centre: " + value + "; type local, average or a velocity",
                   MessageKind::Warning);
            return true;
        }
        else if (option == "threshold" && value == "all")
        {
            continue;
        }
        else if (option == "threshold")
        {
            const auto level = value.size() > 1 ? percentUpTo(value.substr(1), 127) : std::nullopt;
            if (!level || (value[0] != '>' && value[0] != '<'))
            {
                refuse("Not a threshold: " + value + "; type all, >90 or <30",
                       MessageKind::Warning);
                return true;
            }
            (value[0] == '>' ? dynamics.above : dynamics.below) = *level;
        }
        else
        {
            refuse(word + " takes window=, centre= and threshold=, not " + option + "=",
                   MessageKind::Warning);
            return true;
        }
    }
    std::optional<std::int64_t> bars;
    std::optional<core::NoteFraction> length;
    if (window.ends_with("bars") || window.ends_with("bar"))
    {
        const auto count = window.substr(0, window.find("bar"));
        bars = count.empty() ? 1 : percentUpTo(count, 64).value_or(0);
    }
    else
    {
        length = core::parseNoteFraction(window);
    }
    if ((bars && *bars < 1) || (!bars && !length))
    {
        refuse("Not a window: " + window + "; type 1bar, 2bars or a note length, as 1/2",
               MessageKind::Warning);
        return true;
    }
    const auto& song = songToChange();
    const auto limits = velocityLimits_;
    return changeEvents((kind == Kind::Shape ? "Scale the phrase dynamics of " + target.what
                                             : word + " the velocities of " + target.what) +
                            " by " + std::to_string(*percent) + "%",
                        target,
                        [&](const core::EventList& events, const auto& part)
                        {
                            auto those = dynamics;
                            const auto& meter = song.meter(part.target.track);
                            those.window = [&](core::Tick tick)
                            {
                                return bars ? *bars * meter.signatureAt(tick).barLength().toTicks(
                                                          song.ppqn())
                                            : length->toTicks(song.ppqn());
                            };
                            return core::velocityDynamics(events, part.events, those, limits);
                        });
}

bool Workspace::velocityInChords(std::string_view name, const OperatorTarget& target,
                                 const std::string& text)
{
    const auto said = told(text, name);
    if (!said.options.empty())
    {
        refuse("The chord tools take no options, as " + said.options.front().first + "=",
               MessageKind::Warning);
        return true;
    }
    const auto how = name.ends_with("accent")     ? core::ChordVelocity::Accent
                     : name.ends_with("balance")  ? core::ChordVelocity::Balance
                     : name.ends_with("compress") ? core::ChordVelocity::Compress
                                                  : core::ChordVelocity::Expand;
    core::VelocityRamp amount;
    std::string title;
    if (how == core::ChordVelocity::Balance)
    {
        const auto range = core::parseVelocityRange(said.amount, false);
        if (!range)
        {
            refuse("Not a range of velocities: " + said.amount +
                       "; type the bottom's and the top's, as 70-95",
                   MessageKind::Warning);
            return true;
        }
        amount = *range;
        title = "Balance the chords in " + target.what + " from " + std::to_string(range->from) +
                " to " + std::to_string(range->to);
    }
    else
    {
        const bool accent = how == core::ChordVelocity::Accent;
        const auto value = accent ? semitones(said.amount) : percentUpTo(said.amount, 100);
        if (!value || *value < 0)
        {
            refuse(accent ? "Not an amount: " + said.amount + "; type one up to 127, as 10"
                          : "Not a percentage: " + said.amount + "; type 0% to 100%, as 50%",
                   MessageKind::Warning);
            return true;
        }
        amount.from = *value;
        title =
            accent ? "Accent the top notes of the chords in " + target.what + " by " +
                         std::to_string(*value)
            : how == core::ChordVelocity::Compress
                ? "Compress the chords in " + target.what + " by " + std::to_string(*value) + "%"
                : "Expand the chords in " + target.what + " by " + std::to_string(*value) + "%";
    }
    const auto& song = songToChange();
    const auto window = chordWindow_;
    const auto together = [&](core::Tick first, core::Tick tick)
    {
        const auto& tempo = song.tempo();
        return tempo.toTime(tick) - tempo.toTime(first) <= window;
    };
    const auto limits = velocityLimits_;
    return changeEvents(
        title, target, [&](const core::EventList& events, const auto& part)
        { return core::chordVelocity(events, part.events, together, how, amount, limits); });
}

bool Workspace::applyVoicing(std::string_view name, const OperatorTarget& given,
                             const std::string& text)
{
    const auto said = told(text, name);
    const bool combined = name == "transform-voice";
    for (const auto& [option, value] : said.options)
    {
        if (!combined || (option != "shape" && option != "leading"))
        {
            refuse("Voicing takes no option " + option + "=" +
                       (combined ? ", only shape= and leading=" : std::string{}),
                   MessageKind::Warning);
            return true;
        }
    }
    const auto pitched = pitchedPart(given, "Voicing");
    if (!pitched)
    {
        return true;
    }
    const auto& target = *pitched;
    const auto& song = songToChange();
    // Read once into plain values: GCC's Release build took the optional's value as perhaps
    // unset in the branches below.
    bool typed = false;
    bool unreadable = false;
    int number = 0;
    if (!said.amount.empty())
    {
        if (const auto read = semitones(said.amount))
        {
            typed = true;
            number = *read;
        }
        else
        {
            unreadable = true;
        }
    }
    core::Voicing how = core::Voicing::Close;
    int by = 1;
    std::string title;
    std::vector<core::VoicingStep> steps;
    // Each chord led nearest the one before, its inversion chosen for it (decided 14 December
    // 2026), rather than inverted as asked.
    bool nearest = false;
    if (combined)
    {
        // Inverted, then shaped, as the settings panel asks them.
        const int inversions = number;
        if (unreadable)
        {
            refuse("Not a number of inversions: " + said.amount +
                       "; type one, as 1, or -1 for down",
                   MessageKind::Warning);
            return true;
        }
        const auto option = [&](const std::string& wanted, std::string otherwise)
        {
            const auto given = std::ranges::find(said.options, wanted,
                                                 &std::pair<std::string, std::string>::first);
            return given != said.options.end() ? lowerAscii(given->second) : otherwise;
        };
        const auto shape = option("shape", "none");
        const auto leading = option("leading", "off");
        if (leading != "off" && leading != "nearest")
        {
            refuse("Not a leading: " + leading + "; type off or nearest", MessageKind::Warning);
            return true;
        }
        nearest = leading == "nearest";
        if (nearest && inversions != 0)
        {
            refuse("Inversion isn't used with leading=nearest; leave it out", MessageKind::Warning);
            return true;
        }
        std::vector<std::string> done;
        if (inversions != 0)
        {
            const int times = std::abs(inversions);
            steps.push_back(
                {.how = inversions > 0 ? core::Voicing::InvertUp : core::Voicing::InvertDown,
                 .amount = times});
            done.push_back(std::string{"inverted "} + (inversions > 0 ? "up" : "down") +
                           (times > 1 ? " " + std::to_string(times) + " times" : ""));
        }
        if (shape == "close")
            steps.push_back({.how = core::Voicing::Close, .amount = 1});
        else if (shape == "spread")
            steps.push_back({.how = core::Voicing::Spread, .amount = 1});
        else if (shape == "drop-2" || shape == "drop-3")
            steps.push_back({.how = core::Voicing::Drop, .amount = shape == "drop-2" ? 2 : 3});
        else if (shape != "none")
        {
            refuse("Not a shape: " + shape + "; type none, close, spread, drop-2 or drop-3",
                   MessageKind::Warning);
            return true;
        }
        if (shape == "close")
            done.emplace_back("closed");
        else if (shape != "none")
            done.push_back(shape);
        if (nearest)
            done.emplace_back("each nearest the one before");
        title = "Voice the chords in " + target.what;
        for (std::size_t n = 0; n < done.size(); ++n)
            title += (n == 0 ? ", " : " and ") + done[n];
        if (done.empty())
            title += ", as played";
    }
    else if (name.starts_with("transform-voice-invert"))
    {
        by = (typed ? number : 1) * (name.ends_with("down") ? -1 : 1);
        if (unreadable || by == 0)
        {
            refuse("Not a number of times: " + said.amount + "; type one, as 2, or -1 for down",
                   MessageKind::Warning);
            return true;
        }
        how = by > 0 ? core::Voicing::InvertUp : core::Voicing::InvertDown;
        by = std::abs(by);
        title = std::string{how == core::Voicing::InvertUp ? "Invert up" : "Invert down"} +
                " the chords in " + target.what;
        if (by > 1)
        {
            title += ", " + std::to_string(by) + " times";
        }
    }
    else if (name.starts_with("transform-voice-drop"))
    {
        how = core::Voicing::Drop;
        by = typed ? number : (name.ends_with("3") ? 3 : 2);
        if (unreadable || (by != 2 && by != 3))
        {
            refuse("Not a note to drop: " + said.amount + "; type 2 or 3", MessageKind::Warning);
            return true;
        }
        title = "Drop-" + std::to_string(by) + " the chords in " + target.what;
    }
    else if (name == "transform-voice-nearest")
    {
        if (!said.amount.empty())
        {
            refuse("Voicing takes nothing more, not " + said.amount, MessageKind::Warning);
            return true;
        }
        nearest = true;
        title = "Voice each chord in " + target.what + " nearest the one before";
    }
    else
    {
        if (!said.amount.empty())
        {
            refuse("Voicing takes nothing more, not " + said.amount, MessageKind::Warning);
            return true;
        }
        how = name.ends_with("spread") ? core::Voicing::Spread : core::Voicing::Close;
        title = (how == core::Voicing::Spread ? "Spread the chords in " : "Close the chords in ") +
                target.what;
    }
    if (!combined && !nearest)
        steps.push_back({.how = how, .amount = by});
    const auto window = chordWindow_;
    const auto together = [&](core::Tick first, core::Tick tick)
    {
        const auto& tempo = song.tempo();
        return tempo.toTime(tick) - tempo.toTime(first) <= window;
    };
    std::size_t left = 0;
    // A chord object's settings are changed instead of its notes moved (agreed 15 December
    // 2026), as its panel would change them: the panel's three exactly, inverting from where it
    // is, as far as an inversion goes, and leaving a led one, as Alt-k does, and a shape or
    // leading set. Those left are counted.
    std::size_t objectsLeft = 0;
    std::size_t outside = 0; // those led that their track's leading range hasn't room for
    // One with none before it to lead from isn't led, keeping its inversion (decided 15 December
    // 2026).
    std::size_t unled = 0;
    const auto voiceObjects =
        [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
    {
        for (const auto i : part.chords)
        {
            auto& object = objects[i];
            const bool first = nearest && !object.nearest && !core::hasChordBefore(objects, i);
            unled += first ? 1 : 0;
            if (combined)
            {
                if (!first)
                    object.inversion = 0;
                object.shape = core::ChordObject::Shape::None;
                for (const auto& step : steps)
                {
                    if (step.how == core::Voicing::InvertUp)
                        object.inversion = step.amount;
                    else if (step.how == core::Voicing::InvertDown)
                        object.inversion = -step.amount;
                    else if (step.how == core::Voicing::Close)
                        object.shape = core::ChordObject::Shape::Close;
                    else if (step.how == core::Voicing::Spread)
                        object.shape = core::ChordObject::Shape::Spread;
                    else if (step.how == core::Voicing::Drop)
                        object.shape = step.amount == 3 ? core::ChordObject::Shape::Drop3
                                                        : core::ChordObject::Shape::Drop2;
                }
                object.nearest = nearest && !first;
            }
            else if (first)
            {
                continue;
            }
            else if (nearest)
            {
                object.nearest = true;
                object.inversion = 0;
            }
            else if (how == core::Voicing::InvertUp || how == core::Voicing::InvertDown)
            {
                const int to = object.inversion + (how == core::Voicing::InvertUp ? by : -by);
                if (object.nearest || std::abs(to) > core::ChordObject::kMaxInversion)
                    ++objectsLeft;
                else
                    object.inversion = to;
            }
            else
            {
                object.shape = how == core::Voicing::Close    ? core::ChordObject::Shape::Close
                               : how == core::Voicing::Spread ? core::ChordObject::Shape::Spread
                               : by == 3                      ? core::ChordObject::Shape::Drop3
                                                              : core::ChordObject::Shape::Drop2;
            }
        }
        return true;
    };
    const auto version = document_.version();
    changeEvents(
        title, target,
        [&](const core::EventList& events, const auto& part)
        {
            auto voiced =
                nearest ? core::voiceChordsNearest(events, part.events, together, steps,
                                                   song.track(part.target.track)->leadingRange)
                        : core::voiceChords(events, part.events, together, steps);
            left += voiced.left;
            outside += voiced.outside;
            return std::move(voiced.events);
        },
        voiceObjects);
    // And the chord objects taken, as they're now led.
    for (const auto& part : target.parts)
    {
        if (!nearest || part.target.take)
            continue;
        const auto& now = songToChange();
        const auto objects = now.chordObjects(part.target.track);
        const auto voicings = now.chordVoicings(part.target.track);
        const auto range = now.track(part.target.track)->leadingRange;
        for (const auto i : part.chords)
        {
            if (i < objects.size() && objects[i].nearest && core::hasChordBefore(objects, i) &&
                range.outside(voicings[i].front(), voicings[i].back()) > 0)
                ++outside;
        }
    }
    if ((left > 0 || objectsLeft > 0 || unled > 0 || outside > 0) &&
        messageKind() != MessageKind::Warning)
    {
        auto message = document_.version() != version ? title : "Nothing changed in " + target.what;
        if (left > 0)
        {
            const auto chords =
                left == 1 ? std::string{"a chord"} : std::to_string(left) + " chords";
            message += "; " + chords + " left as " + (left == 1 ? "it was" : "they were") +
                       ", as a note would go below C-1 or above G9, or onto another";
        }
        if (objectsLeft > 0)
        {
            const auto objects = objectsLeft == 1 ? std::string{"a chord object"}
                                                  : std::to_string(objectsLeft) + " chord objects";
            message += "; " + objects + " left as " + (objectsLeft == 1 ? "it was" : "they were") +
                       ", led nearest the one before or inverted as far as an inversion goes (" +
                       std::to_string(core::ChordObject::kMaxInversion) + ")";
        }
        if (unled > 0)
            message += unled == 1
                           ? std::string{"; no chord object before the first to lead it from"}
                           : "; " + std::to_string(unled) +
                                 " chord objects have none before them to lead them from";
        if (outside > 0)
            message += "; " + std::to_string(outside) +
                       (outside == 1 ? " chord doesn't" : " chords don't") +
                       " fit the track's voice-leading range";
        setMessage(message, MessageKind::Information);
    }
    return true;
}

bool Workspace::applyTensions(std::string_view name, const OperatorTarget& target,
                              const std::string& text)
{
    const auto said = told(text, name);
    if (!said.amount.empty() || !said.options.empty())
    {
        refuse("Choosing tensions takes nothing more; the Tensions field sets them",
               MessageKind::Warning);
        return true;
    }
    const auto& song = songToChange();
    std::size_t altered = 0;
    std::size_t first = 0; // those with no chord object before, left as they are
    std::string one;       // what was chosen, where there's only one
    const auto choose =
        [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
    {
        auto chords = part.chords;
        std::ranges::sort(chords);
        for (const auto i : chords)
        {
            auto& object = objects[i];
            if (!object.chord.altered)
                continue;
            ++altered;
            const auto heard = [](const core::ChordObject& each) { return !each.muted; };
            std::size_t before = i;
            while (before > 0 && !heard(objects[before - 1]))
                --before;
            if (before == 0)
            {
                ++first;
                continue;
            }
            --before;
            // As voiced now, those chosen already in this included.
            const auto within = song.track(part.target.track)->leadingRange;
            const auto voicings = core::chordObjectVoicings(objects, within);
            if (const auto chosen = core::nearestTensions(object, voicings[before], within))
                object.chord = *chosen;
            const auto name = [&](const core::ChordObject& each)
            {
                return core::chordText(each.chord, chordKey(song, part.target.track, each.start),
                                       ownChords());
            };
            one = name(object) + ": " + core::tensionsText(object.chord) + ", closest to " +
                  name(objects[before]);
        }
        return true;
    };
    const bool any =
        std::ranges::any_of(target.parts,
                            [&](const OperatorTarget::Part& part)
                            {
                                if (part.target.take)
                                    return false;
                                const auto objects = song.chordObjects(part.target.track);
                                return std::ranges::any_of(part.chords, [&](std::size_t i)
                                                           { return objects[i].chord.altered; });
                            });
    if (!any)
    {
        refuse("No altered dominants in " + target.what + ", chord objects such as G7alt",
               MessageKind::Information);
        return true;
    }
    changeEvents(
        "Choose the tensions of " + target.what, target,
        [](const core::EventList& events, const auto&) { return events; }, choose);
    if (messageKind() == MessageKind::Warning)
        return true;
    const auto chosen = altered - first;
    std::string message = chosen == 0   ? "No chord object before it to choose its tensions by"
                          : chosen == 1 ? one
                                        : "Tensions chosen for " + std::to_string(chosen) +
                                              " chords, each closest to the one before";
    if (chosen > 0 && first > 0)
        message += "; the first has no chord object before it";
    if (chosen == 0)
        refuse(message, MessageKind::Information);
    else
        setMessage(message, MessageKind::Information);
    return true;
}

std::vector<core::Scale> Workspace::scales() const
{
    std::vector<core::Scale> all{core::builtInScales().begin(), core::builtInScales().end()};
    all.insert(all.end(), userScales_.begin(), userScales_.end());
    return all;
}

std::string Workspace::targetPitchName(const OperatorTarget& target, int pitch) const
{
    const auto& song = songToChange();
    std::optional<std::pair<core::Tick, core::TrackId>> first;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(song, part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            if (events[i].isNote() && (!first || events[i].tick < first->first))
            {
                first = {events[i].tick, part.target.track};
            }
        }
    }
    return core::pitchName(static_cast<std::uint8_t>(pitch),
                           first ? core::spellingKey(song, first->second, first->first) : nullptr);
}

std::string Workspace::firstPitch(const OperatorTarget& target) const
{
    // The earliest note's, the lowest of a chord, for inverting about by default.
    std::optional<std::pair<core::Tick, int>> first;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(songToChange(), part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            if (const auto* note = std::get_if<core::Note>(&events[i].data))
            {
                first = std::min(first.value_or(std::pair{events[i].tick, int{note->pitch}}),
                                 std::pair{events[i].tick, int{note->pitch}});
            }
        }
    }
    return targetPitchName(target, first ? first->second : 60);
}

void Workspace::askKey(const OperatorTarget& target, std::function<void(const core::Key&)> then)
{
    const auto& song = songToChange();
    std::vector<core::Sounding> notes;
    std::vector<core::Tick> times;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(song, part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            if (const auto* note = std::get_if<core::Note>(&events[i].data))
            {
                notes.push_back({note->pitch, note->duration});
                times.push_back(events[i].tick);
            }
        }
    }
    // The song's key where the notes start, if it has one there, saying where they don't all have
    // it (decided 10 December 2026).
    const auto* here = times.empty() ? nullptr : song.keyAt(std::ranges::min(times));
    const bool changes = here && std::ranges::any_of(times,
                                                     [&](core::Tick tick)
                                                     {
                                                         const auto* key = song.keyAt(tick);
                                                         return !key || *key != *here;
                                                     });
    askKeyText("Key for " + target.what + (changes ? ", where the key changes" : ""), notes,
               here ? std::optional{here->text()} : std::nullopt, lastKey_,
               [this, then = std::move(then)](const std::string& text)
               {
                   const auto key = core::parseKey(text, scales());
                   if (!key)
                   {
                       refuse("Not a key: " + text +
                                  "; type a tonic and a scale, as D dorian, or a tonic alone for "
                                  "major, as Eb",
                              MessageKind::Warning);
                       return;
                   }
                   lastKey_ = key->text();
                   then(*key);
               });
}

void Workspace::askKeyText(const std::string& question, std::span<const core::Sounding> notes,
                           const std::optional<std::string>& offered, const std::string& fallback,
                           std::function<void(const std::string&)> then)
{
    // In a line of its own, so Up and Down go through the keys used before. The key the notes
    // fit best offered at Enter, unless they're too few to tell; Tab at the start lists the best
    // few (decided November 2026).
    keySuggestions_.clear();
    if (notes.size() >= core::kEnoughForKey)
    {
        for (const auto& key : core::suggestKeys(notes, scales()))
        {
            keySuggestions_.push_back(key.text());
        }
    }
    // What Enter takes is first of those listed.
    if (offered && !keySuggestions_.empty())
    {
        std::erase(keySuggestions_, *offered);
        keySuggestions_.insert(keySuggestions_.begin(), *offered);
    }
    const auto taken = offered                   ? *offered
                       : keySuggestions_.empty() ? fallback
                                                 : keySuggestions_.front();
    std::swap(prompt_.line, prompt_.keyLine);
    askFor(question + " (" + taken + "): ", std::move(then), taken);
    prompt_.keyPrompt = true;
    suggest();
}

void Workspace::askKeyed(const std::string& op, const OperatorTarget& target, const core::Key& key)
{
    if (op == "transform-mode")
    {
        // The scale last changed to, or else the major's or minor's opposite.
        const auto offered = !lastMode_.empty() && lastMode_ != key.scale.name ? lastMode_
                             : key.scale.name == "major"                       ? "minor"
                                                                               : "major";
        askFor(
            "Change " + target.what + " from " + key.text() + " to (" + offered + "): ",
            [this, op, target, key](const std::string& text) { applyKeyed(op, target, key, text); },
            offered);
        prompt_.answerChoices = Choices::Scale;
        suggest();
        return;
    }
    const bool invert = op == "transform-invert-key";
    const auto first = firstPitch(target);
    askFor((invert ? "Invert " : "Transpose ") + target.what + " in " + key.text() +
               (invert ? " about (" + first + "): " : " by how many degrees (+2, -3): "),
           [this, op, target, key](const std::string& text) { applyKeyed(op, target, key, text); },
           invert ? first : std::string{});
}

bool Workspace::applyKeyed(std::string_view op, const OperatorTarget& target, const core::Key& key,
                           const std::string& text)
{
    if (op == "transform-mode")
    {
        const auto said = told(text, {});
        auto keys = KeysToo::Ask;
        for (const auto& [option, value] : said.options)
        {
            if (option != "harmony" || (value != "yes" && value != "no"))
            {
                refuse("Not an option: " + option + "=" + value +
                           "; it takes harmony=yes or harmony=no",
                       MessageKind::Warning);
                return true;
            }
            keys = value == "yes" ? KeysToo::Yes : KeysToo::No;
        }
        const auto name = std::string{trimmed(said.amount)};
        const auto all = scales();
        const auto* scale = core::findScale(name, all);
        if (scale == nullptr)
        {
            refuse("Not a scale: " + name + "; type one such as dorian, or Tab to list them",
                   MessageKind::Warning);
            return true;
        }
        // Degree for degree only between scales of as many notes (agreed 17 December 2026).
        if (scale->steps.size() != key.scale.steps.size())
        {
            refuse(key.scale.name + " has " + std::to_string(key.scale.steps.size()) +
                       " notes and " + scale->name + " " + std::to_string(scale->steps.size()) +
                       "; the mode can change only between scales with as many notes",
                   MessageKind::Warning);
            return true;
        }
        lastMode_ = scale->name;
        const core::Key to{.tonic = key.tonic, .tonicName = key.tonicName, .scale = *scale};
        if (scale->steps == key.scale.steps)
        {
            setMessage(key.text() + " and " + to.text() + " have the same notes; nothing changed",
                       MessageKind::Information);
            return true;
        }
        return changeModeTo(target, key, to, keys);
    }
    if (op == "transform-invert-key")
    {
        const auto pivot = core::parsePitch(trimmed(text));
        if (!pivot)
        {
            refuse("Not a note: " + text + "; type one to invert about, as E4",
                   MessageKind::Warning);
            return true;
        }
        return changeEvents("Invert " + target.what + " about " + targetPitchName(target, *pivot) +
                                " in " + key.text(),
                            target, [&](const core::EventList& events, const auto& part)
                            { return core::invertInKey(events, part.events, key, *pivot); });
    }
    const auto by = semitones(text);
    if (!by)
    {
        refuse("Not a number of degrees: " + text + "; type +2, -3 or 7", MessageKind::Warning);
        return true;
    }
    // A chord object's notes each move along the scale, and it's named again, so it stays in
    // the key: C up two degrees in C major is Em (agreed 15 December 2026).
    return changeEvents(
        "Transpose " + target.what + (*by >= 0 ? " up " : " down ") +
            times(std::abs(*by), "a degree", "degrees") + " in " + key.text(),
        target, [&](const core::EventList& events, const auto& part)
        { return core::transposeInKey(events, part.events, key, *by); },
        [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
        {
            for (const auto i : part.chords)
            {
                if (!core::transposeChordObjectInKey(objects[i], key, *by, ownChords()))
                {
                    refuse("That would take a chord object's register outside 0-127",
                           MessageKind::Warning);
                    return false;
                }
            }
            return true;
        });
}

bool Workspace::applyTransform(std::string_view name, const OperatorTarget& target,
                               const std::string& text)
{
    // A transform with what it's been told, the answer to its question or what follows its
    // name at the : prompt: those asking in turn asked for the rest; the others done.
    const auto* spec = findTransform(name);
    if (spec == nullptr)
    {
        return false;
    }
    if (spec->asks == TransformSpec::Asks::InTurn)
    {
        // A track's name, which may have spaces, is the rest of the line after its NAME= (found
        // in a code review, November 2026).
        Answers answers;
        auto rest = text;
        for (const auto& setting : spec->settings)
        {
            const auto at =
                setting.tracks ? rest.find(std::string{setting.name} + "=") : std::string::npos;
            if (at != std::string::npos)
            {
                answers.emplace_back(setting.name, trimmed(std::string_view{rest}.substr(
                                                       at + setting.name.size() + 1)));
                rest.erase(at);
            }
        }
        auto said = told(rest, {});
        if (name == "transform-controller-scale" || name == "transform-controller-limit")
        {
            if (const auto space = said.amount.find(' '); space != std::string::npos)
            {
                answers.emplace_back(name == "transform-controller-scale" ? "by" : "range",
                                     trimmed(std::string_view{said.amount}.substr(space + 1)));
                said.amount.erase(space);
            }
        }
        for (const auto& option : said.options)
        {
            answers.push_back(option);
        }
        if (!said.amount.empty())
        {
            answers.emplace_back("", said.amount);
        }
        if (name == "transform-pedal-repedal" && givenAnswer(answers, "follow").empty() &&
            !givenAnswer(answers, "lift").empty() && !givenAnswer(answers, "down").empty())
        {
            // Both times said everything before there was a choice of what to follow, so maps
            // and macros giving them still run without being asked.
            answers.emplace_back("follow", "struck");
        }
        if (name == "transform-remap" && givenAnswer(answers, "type").empty())
        {
            // cc1, program 5 or C1 says which type it is, which isn't then asked.
            if (const auto type = remapType(said.amount); !type.empty())
            {
                answers.emplace_back("type", type);
            }
        }
        askSettings(std::string{name}, target, std::move(answers));
        return true;
    }
    return (this->*spec->apply)(name, target, text);
}

bool Workspace::applyKeyLine(std::string_view name, const OperatorTarget& given,
                             const std::string& text)
{
    const auto pitched = pitchedPart(given, keyedName(name));
    if (!pitched)
    {
        return true;
    }
    const auto& target = *pitched;
    // key= with a tonic, and a scale if the next word names one; asking for it if not
    // given, and then for the amount if that isn't either.
    std::string rest = text;
    std::optional<core::Key> key;
    if (const auto at = rest.find("key="); at != std::string::npos)
    {
        const auto tonicEnd = std::min(rest.find(' ', at), rest.size());
        auto keyText = rest.substr(at + 4, tonicEnd - at - 4);
        auto end = tonicEnd;
        const auto scaleStart = rest.find_first_not_of(' ', tonicEnd);
        if (scaleStart != std::string::npos)
        {
            const auto scaleEnd = std::min(rest.find(' ', scaleStart), rest.size());
            const auto scale = rest.substr(scaleStart, scaleEnd - scaleStart);
            const auto all = scales();
            if (core::findScale(scale, all) != nullptr)
            {
                keyText += " " + scale;
                end = scaleEnd;
            }
        }
        key = core::parseKey(keyText, scales());
        if (!key)
        {
            refuse("Not a key: " + keyText +
                       "; type key= and a tonic and a scale, as "
                       "key=D dorian",
                   MessageKind::Warning);
            return true;
        }
        lastKey_ = key->text();
        rest.erase(at, end - at);
    }
    const auto amount = std::string{trimmed(rest)};
    const auto then = [this, op = std::string{name}, target, amount](const core::Key& k)
    {
        if (amount.empty())
        {
            askKeyed(op, target, k);
            return;
        }
        applyKeyed(op, target, k, amount);
    };
    if (key)
    {
        then(*key);
        return true;
    }
    askKey(target, then);
    return true;
}

bool Workspace::applyInvert(std::string_view /*name*/, const OperatorTarget& target,
                            const std::string& text)
{
    const auto pivot = core::parsePitch(trimmed(text));
    if (!pivot)
    {
        refuse("Not a note: " + text + "; type one to invert about, as E4", MessageKind::Warning);
        return true;
    }
    return changeEvents("Invert " + target.what + " about " + targetPitchName(target, *pivot),
                        target, [&](const core::EventList& events, const auto& part)
                        { return core::invert(events, part.events, *pivot); });
}

bool Workspace::applyStretch(std::string_view /*name*/, const OperatorTarget& target,
                             const std::string& text)
{
    // A ratio: 2, 1/2, 3/2 or 150%.
    auto ratio = std::string{trimmed(text)};
    std::int64_t numerator = 0;
    std::int64_t denominator = 1;
    const auto whole = [](std::string_view digits, std::int64_t& value)
    {
        const auto [end, error] =
            std::from_chars(digits.data(), digits.data() + digits.size(), value);
        return !digits.empty() && error == std::errc{} && end == digits.data() + digits.size();
    };
    bool read = false;
    if (ratio.ends_with('%'))
    {
        denominator = 100;
        read = whole(std::string_view{ratio}.substr(0, ratio.size() - 1), numerator);
    }
    else if (const auto slash = ratio.find('/'); slash != std::string::npos)
    {
        read = whole(std::string_view{ratio}.substr(0, slash), numerator) &&
               whole(std::string_view{ratio}.substr(slash + 1), denominator);
    }
    else
    {
        read = whole(ratio, numerator);
    }
    // In its lowest terms, checked before anything's multiplied (found overflowing in a code
    // review, November 2026).
    if (read && numerator >= 1 && denominator >= 1)
    {
        const auto divisor = std::gcd(numerator, denominator);
        numerator /= divisor;
        denominator /= divisor;
    }
    if (!read || numerator < 1 || denominator < 1 || numerator > core::kMaxStretchTerm ||
        denominator > core::kMaxStretchTerm || numerator > core::kMaxStretch * denominator ||
        denominator > core::kMaxStretch * numerator)
    {
        refuse("Not a ratio: " + text +
                   "; type 2 for half time, 1/2 for double time, or a percentage, as "
                   "150%",
               MessageKind::Warning);
        return true;
    }
    // About the range's first event, on every track alike, so the tracks keep in time with
    // each other (found in a code review, November 2026).
    const auto& song = songToChange();
    std::optional<core::Tick> about;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(song, part.target);
        const auto& events = *eventRead;
        for (const auto i : part.events)
        {
            if (!target.notesOnly || events[i].isNote())
            {
                about = std::min(about.value_or(events[i].tick), events[i].tick);
            }
        }
        if (!part.target.take)
        {
            const auto objects = song.chordObjects(part.target.track);
            for (const auto i : part.chords)
            {
                about = std::min(about.value_or(objects[i].start), objects[i].start);
            }
        }
    }
    if (!about)
    {
        refuse("Nothing to stretch in " + target.what, MessageKind::Information);
        return true;
    }
    const auto end = song.end();
    return changeEvents(
        "Stretch " + target.what + " by " + ratio, target,
        [&](const core::EventList& events, const auto& part)
        {
            return core::stretch(events, part.events, numerator, denominator, *about, end,
                                 target.notesOnly);
        },
        [&](std::vector<core::ChordObject>& objects, const auto& part)
        {
            objects =
                core::stretchChordObjects(objects, part.chords, numerator, denominator, *about);
            return true;
        });
}

bool Workspace::applyLength(std::string_view name, const OperatorTarget& target,
                            const std::string& text)
{
    // legato, a length (1/8) or a percentage (80%).
    const auto said =
        name == "transform-legato" ? std::string{"legato"} : std::string{trimmed(text)};
    const auto& song = songToChange();
    auto how = core::LengthChange::Legato;
    core::Tick amount = 0;
    std::string title = "Make " + target.what + " legato";
    if (said.ends_with('%'))
    {
        const auto percent = percentUpTo(said, 1000);
        if (!percent || *percent < 1)
        {
            refuse("Not a percentage: " + said + "; type one from 1% up, as 80%",
                   MessageKind::Warning);
            return true;
        }
        how = core::LengthChange::Percent;
        amount = *percent;
        title = "Scale the lengths of " + target.what + " to " + said;
    }
    else if (said != "legato")
    {
        const auto length = core::parseNoteFraction(said);
        if (!length)
        {
            refuse("Not a length: " + said +
                       "; type legato, a length, as 1/8, or a "
                       "percentage, as 80%",
                   MessageKind::Warning);
            return true;
        }
        how = core::LengthChange::Fixed;
        amount = length->toTicks(song.ppqn());
        title = "Set the lengths of " + target.what + " to " + core::toString(*length);
    }
    const auto window = chordWindow_;
    const auto together = [&](core::Tick first, core::Tick tick)
    {
        const auto& tempo = song.tempo();
        return tempo.toTime(tick) - tempo.toTime(first) <= window;
    };
    return changeEvents(
        title, target, [&](const core::EventList& events, const auto& part)
        { return core::changeLengths(events, part.events, how, amount, together); },
        [&](std::vector<core::ChordObject>& objects, const auto& part)
        {
            objects = core::changeChordObjectLengths(
                objects, part.chords, how, amount,
                [&](core::Tick tick) { return song.sectionStart(song.sectionAt(tick) + 1); });
            return true;
        });
}

bool Workspace::applyFilter(std::string_view /*name*/, const OperatorTarget& target,
                            const std::string& text)
{
    const auto parsed = core::parseQuery(text, scales());
    if (!parsed.query)
    {
        refuse(parsed.error, MessageKind::Warning);
        return true;
    }
    const auto ppqn = songToChange().ppqn();
    return changeEvents(
        "Delete the events of " + target.what + " matching " + std::string{trimmed(text)}, target,
        [&](const core::EventList& events, const auto& part)
        {
            return core::removed(events, part.events, [&](const core::Event& event)
                                 { return core::matches(*parsed.query, event.data, ppqn); });
        });
}

bool Workspace::prepareLaneTimingTarget(std::string_view command, OperatorTarget& target)
{
    const bool timing = command == "transform-retrograde" || command == "transform-stretch" ||
                        command == "operator-shift-later" || command == "operator-shift-earlier";
    if (target.controlLane)
    {
        target.notesOnly = false;
        target.cut.reset();
        return true;
    }
    if (!timing || shown() != ViewKind::PianoRoll || !pianoRoll().inLane() ||
        pianoRoll().velocityLane())
    {
        return true;
    }
    const auto lane = pianoRoll().lane();
    if (!core::rampable(lane))
    {
        refuse("These timing transforms need a continuous controller lane", MessageKind::Warning);
        return false;
    }
    for (auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(songToChange(), part.target);
        const auto& events = *eventRead;
        std::erase_if(part.events,
                      [&](std::size_t index) { return !lane.shows(events[index].data); });
    }
    target.notesOnly = false;
    target.cut.reset(); // Controller points have no note lengths to cut at the edges.
    target.controlLane = lane;
    target.what = "the " + laneTitle(lane) + " lane";
    return true;
}

bool Workspace::applyRetrograde(std::string_view /*name*/, const OperatorTarget& target,
                                const std::string& /*text*/)
{
    if (target.controlLane)
    {
        if (!target.span)
        {
            refuse("Controller retrograde needs a time span", MessageKind::Warning);
            return true;
        }
        const auto from = target.span->first;
        const auto to = target.heldEnd.value_or(target.span->second);
        for (const auto& part : target.parts)
        {
            for (const auto& ramp : songToChange().ramps(part.target.track))
            {
                const bool same = ramp.lane.kind == target.controlLane->kind &&
                                  (ramp.lane.kind != core::Lane::Kind::Controller ||
                                   ramp.lane.controller == target.controlLane->controller);
                if (same && ramp.end() >= from && ramp.start < to)
                {
                    refuse("Retrograde would cross a protected " + laneTitle(ramp.lane) +
                               " ramp; , c R makes it ordinary events first",
                           MessageKind::Warning);
                    return true;
                }
            }
        }
        return changeEvents("Retrograde " + target.what, target,
                            [&](const core::EventList& events, const auto& part)
                            {
                                return core::retrogradeControls(events, part.events,
                                                                *target.controlLane, from, to);
                            });
    }
    // Notes and chord objects mirrored together in the time they cover between them.
    const auto& song = songToChange();
    const auto around = [&](const OperatorTarget::Part& part)
    {
        std::optional<std::pair<core::Tick, core::Tick>> span;
        const auto widen = [&](core::Tick from, core::Tick to)
        {
            span = span ? std::pair{std::min(span->first, from), std::max(span->second, to)}
                        : std::pair{from, to};
        };
        if (!part.chords.empty() && !part.target.take)
        {
            const auto objects = song.chordObjects(part.target.track);
            for (const auto i : part.chords)
                widen(objects[i].start, objects[i].start + objects[i].length);
            const auto events = core::targetEvents(song, part.target);
            for (const auto i : part.events)
            {
                if (const auto* note = std::get_if<core::Note>(&(*events)[i].data))
                    widen((*events)[i].tick, (*events)[i].tick + note->duration);
            }
        }
        return span;
    };
    return changeEvents(
        "Retrograde " + target.what, target, [&](const core::EventList& events, const auto& part)
        { return core::retrograde(events, part.events, around(part)); },
        [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
        {
            const auto span = *around(part);
            for (const auto i : part.chords)
                objects[i].start = span.first + span.second - objects[i].start - objects[i].length;
            return true;
        });
}

std::optional<int> Workspace::semitones(std::string_view text)
{
    text = trimmed(text);
    if (text.starts_with('+'))
    {
        text.remove_prefix(1);
    }
    int value = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || error != std::errc{} || end != text.data() + text.size() ||
        std::abs(value) > 127)
    {
        return std::nullopt;
    }
    return value;
}

bool Workspace::applyTranspose(std::string_view /*name*/, const OperatorTarget& target,
                               const std::string& text)
{
    const auto said = told(text, {});
    auto keys = KeysToo::Ask;
    for (const auto& [option, value] : said.options)
    {
        if (option != "harmony" || (value != "yes" && value != "no"))
        {
            refuse("Not an option: " + option + "=" + value +
                       "; it takes harmony=yes or harmony=no",
                   MessageKind::Warning);
            return true;
        }
        keys = value == "yes" ? KeysToo::Yes : KeysToo::No;
    }
    const auto by = semitones(said.amount);
    if (!by)
    {
        refuse("Not a number of semitones: " + said.amount + "; type +12, -3 or 7",
               MessageKind::Warning);
        return true;
    }
    if (*by == 0)
    {
        setMessage("Transposing by 0 semitones changes nothing", MessageKind::Information);
        return true;
    }
    return transposeBy(target, *by, keys);
}

std::optional<std::pair<core::Tick, core::Tick>> Workspace::keySpanOf(std::string_view motion,
                                                                      int count)
{
    if (motion == "object-note" || motion == "object-chord" || motion == "object-chord-object")
    {
        return std::nullopt;
    }
    if (motion == "visual")
    {
        return harmonySelection();
    }
    if (const auto range = view().cutRange(motion, count))
    {
        return std::pair{range->from, range->to};
    }
    if (where() != Where::EventList)
    {
        return view().objectSpan(motion, count);
    }
    // The event list's ranges are of rows, but these are of time.
    const auto& song = songToChange();
    const auto tick = view().cursor().tick;
    if (motion == "object-track" || motion == "object-song")
    {
        return std::pair{core::Tick{0}, song.end()};
    }
    if (motion == "operator-line" || motion == "object-bar-contents")
    {
        const auto& meter = meterHere();
        const auto bar = meter.toBarBeatTick(tick).bar;
        return std::pair{meter.barStart(bar),
                         std::min(meter.barStart(bar + std::max(count, 1)), song.end())};
    }
    if (isSectionObject(motion))
    {
        const auto range = sectionsFrom(song, tick, count);
        return std::pair{range.from, range.to};
    }
    return std::nullopt;
}

Workspace::PitchedTaken Workspace::pitchedTaken(const OperatorTarget& target) const
{
    const auto [from, to] = *target.keySpan;
    const auto& song = songToChange();
    PitchedTaken taken;
    for (const auto& track : song.tracks())
    {
        if (track->percussion)
        {
            continue;
        }
        const auto id = track->id();
        const auto part =
            std::ranges::find(target.parts, core::EditTarget{id}, &OperatorTarget::Part::target);
        // Cut at its edges first, a range of every pitch takes all that's left inside.
        const bool whole = target.cut && !target.cut->pitches && !target.cut->displayed &&
                           std::ranges::find(target.cut->targets, core::EditTarget{id}) !=
                               target.cut->targets.end();
        const auto count = [&](bool in)
        {
            in = whole || in;
            taken.all = taken.all && in;
            taken.any = taken.any || in;
            taken.otherTracks = taken.otherTracks || (!in && part == target.parts.end());
        };
        std::vector<std::size_t> inPart;
        if (part != target.parts.end())
        {
            inPart = part->events;
            std::ranges::sort(inPart);
        }
        const auto& events = song.events(id);
        for (std::size_t i = 0; i < events.size(); ++i)
        {
            if (events[i].isNote() && events[i].tick >= from && events[i].tick < to)
            {
                count(std::ranges::binary_search(inPart, i));
            }
        }
        const auto objects = song.chordObjects(id);
        for (std::size_t i = 0; i < objects.size(); ++i)
        {
            if (objects[i].start >= from && objects[i].start < to)
            {
                count(part != target.parts.end() &&
                      std::ranges::find(part->chords, i) != part->chords.end());
            }
        }
    }
    return taken;
}

bool Workspace::transposeBy(const OperatorTarget& given, int semitones, KeysToo keys)
{
    // Percussion stays as it is where pitched tracks are transposed with it, and by itself moves,
    // as that takes a part to another drum (decided 20 December 2026).
    const auto split = withoutPercussion(given);
    const auto& target = split.any ? split.pitched : given;
    const auto left = split.any && !split.left.empty()
                          ? trackNames(songToChange(), split.left) + " left as " +
                                (split.left.size() == 1 ? "it is, being" : "they are, being") +
                                " percussion"
                          : std::string{};
    const auto title = "Transpose " + target.what + (semitones > 0 ? " up " : " down ") +
                       times(std::abs(semitones), "a semitone", "semitones");
    const auto change = [this, target, title, semitones, left]
    {
        const auto before = songToChange();
        changeEvents(
            title, target, [&](const core::EventList& events, const auto& part)
            { return core::transpose(events, part.events, semitones); },
            [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
            {
                for (const auto i : part.chords)
                {
                    if (!core::transposeChordObject(objects[i], semitones))
                    {
                        refuse("That would take a chord object's register outside 0-127",
                               MessageKind::Warning);
                        return false;
                    }
                }
                return true;
            });
        if (!left.empty() && songToChange() != before)
        {
            setMessage(left, MessageKind::Information);
        }
        return true;
    };
    // Octaves leave the key as it is, and there may be none.
    const auto stretches =
        target.keySpan && semitones % 12 != 0
            ? songToChange().keyStretches(target.keySpan->first, target.keySpan->second)
            : std::vector<core::Song::KeyStretch>{};
    KeysFollow follow{
        .named = {},
        .change = [span = target.keySpan, semitones](core::Song& song)
        { song.transposeKeys(span->first, span->second, semitones); },
        .question = {},
        .done = "transposed",
        .command = "key-transpose",
        .does = "moves",
        .left = left,
    };
    for (const auto& stretch : stretches)
    {
        if (std::ranges::find(follow.named, stretch.key) == follow.named.end())
        {
            follow.named.push_back(stretch.key);
        }
    }
    std::string moves;
    for (const auto& key : follow.named)
    {
        moves += (moves.empty() ? "" : ", ") + key.text() + " to " +
                 core::transposedKey(key, semitones).text();
    }
    follow.question =
        follow.named.size() == 1 ? "Move the song's key too (" + moves + ")?"
        : follow.named.size() == 2
            ? "Move the song's keys too (" + moves + ")?"
            : "Move the song's " + std::to_string(follow.named.size()) + " keys there too?";
    return changeWithKeys(target, title, change, follow, keys);
}

bool Workspace::changeWithKeys(const OperatorTarget& target, const std::string& title,
                               const std::function<bool()>& change, const KeysFollow& keys,
                               KeysToo too)
{
    const auto before = songToChange();
    if (keys.named.empty() || too == KeysToo::No)
    {
        return change();
    }
    const auto withKeys = [this, title, change, keys]
    {
        // The notes' change made first on a copy, so both are one step.
        auto changed = songToChange();
        {
            const EditsInto into{*this, changed};
            change();
        }
        if (changed == songToChange())
        {
            return true; // refused, having said why
        }
        keys.change(changed);
        editSong(title + ", and the key", [&](core::Song& song) { song = changed; });
        return true;
    };
    if (too == KeysToo::Yes)
    {
        return withKeys();
    }
    const auto taken = pitchedTaken(target);
    // A repeat does as was answered, rather than asking again.
    const bool asks = too == KeysToo::Ask && taken.any && taken.all;
    if (asks && repeat_.replaying && repeat_.lastKeysToo)
    {
        return *repeat_.lastKeysToo ? withKeys() : change();
    }
    if (asks && !repeat_.replaying)
    {
        // Tried first, so it isn't asked about notes that can't move.
        auto tried = before;
        {
            const EditsInto into{*this, tried};
            change();
        }
        if (tried == before)
        {
            return true;
        }
        const auto answered = [this](bool yes)
        {
            repeat_.changeKeysToo = yes;
            if (!repeat_.changeKeys.empty())
            {
                repeat_.changeKeys.pop_back(); // the answer's key, kept as the answer
            }
        };
        ask(
            keys.question,
            [answered, withKeys]
            {
                answered(true);
                withKeys();
            },
            [answered, change]
            {
                answered(false);
                change();
            });
        return true;
    }
    const auto version = document_.version();
    change();
    if (taken.any && document_.version() != version)
    {
        // Why it wasn't asked, where it might have been (decided 15 December 2026, after use).
        const std::string why = too != KeysToo::Ask || taken.all ? ""
                                : taken.otherTracks ? ", as other tracks weren't " + keys.done
                                                    : ", as other notes there weren't " + keys.done;
        const bool one = keys.named.size() == 1;
        setMessage(
            (one ? keys.named.front().text() + " left as it is" : "The keys left as they are") +
                why + "; " + keysOf(keys.command) + " " + keys.does + (one ? " it" : " them") +
                (keys.left.empty() ? "" : "; " + keys.left),
            MessageKind::Information);
    }
    return true;
}

bool Workspace::changeModeTo(const OperatorTarget& target, const core::Key& from,
                             const core::Key& to, KeysToo keys)
{
    const auto title = "Change " + target.what + " from " + from.text() + " to " + to.text();
    const auto change = [this, target, from, to, title]
    {
        return changeEvents(
            title, target, [&](const core::EventList& events, const auto& part)
            { return core::changeMode(events, part.events, from, to); },
            [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
            {
                for (const auto i : part.chords)
                {
                    if (!core::changeChordObjectMode(objects[i], from, to, ownChords()))
                    {
                        refuse("That would take a chord object's register outside 0-127",
                               MessageKind::Warning);
                        return false;
                    }
                }
                return true;
            });
    };
    // Only the song's keys there in the key the notes were changed from follow them, each
    // stretch of it set to the new one (decided 17 December 2026, while building).
    std::vector<core::Song::KeyStretch> stretches;
    if (target.keySpan)
    {
        for (const auto& stretch :
             songToChange().keyStretches(target.keySpan->first, target.keySpan->second))
        {
            // By its notes, as a key typed has its scale's aliases, and the song's may not.
            if (stretch.key.tonic == from.tonic && stretch.key.scale.steps == from.scale.steps)
            {
                stretches.push_back(stretch);
            }
        }
    }
    const KeysFollow follow{
        .named = stretches.empty() ? std::vector<core::Key>{} : std::vector{from},
        .change =
            [stretches, to](core::Song& song)
        {
            for (const auto& stretch : stretches)
            {
                song.setKey(stretch.from, stretch.to, to);
            }
        },
        .question = "Set the song's key to " + to.text() + " here too?",
        .done = "changed",
        .command = "key",
        .does = "sets",
    };
    return changeWithKeys(target, title, change, follow, keys);
}

Workspace::WithoutPercussion Workspace::withoutPercussion(const OperatorTarget& target) const
{
    const auto& song = songToChange();
    const auto isPercussion = [&](const core::EditTarget& each)
    {
        const auto* track = song.track(each.track);
        return track != nullptr && track->percussion;
    };
    WithoutPercussion result{.pitched = target, .left = {}};
    std::erase_if(result.pitched.parts,
                  [&](const OperatorTarget::Part& part)
                  {
                      if (!isPercussion(part.target))
                      {
                          return false;
                      }
                      if (!part.events.empty())
                      {
                          result.left.push_back(part.target.track);
                      }
                      return true;
                  });
    if (result.pitched.cut)
    {
        std::erase_if(result.pitched.cut->targets, isPercussion);
    }
    result.any = std::ranges::any_of(result.pitched.parts, [](const OperatorTarget::Part& part)
                                     { return !part.events.empty() || !part.chords.empty(); });
    return result;
}

std::optional<OperatorTarget> Workspace::pitchedPart(const OperatorTarget& target,
                                                     std::string_view doing)
{
    auto split = withoutPercussion(target);
    if (!split.any && !split.left.empty())
    {
        refuse(std::string{doing} + " is for pitched notes, and " +
                   trackNames(songToChange(), split.left) +
                   (split.left.size() == 1 ? " is a percussion track" : " are percussion tracks"),
               MessageKind::Warning);
        return std::nullopt;
    }
    return std::move(split.pitched);
}

bool Workspace::applyLift(std::string_view name, const OperatorTarget& target,
                          const std::string& text)
{
    const auto limits = velocityLimits_;
    const bool lift = name == "transform-velocity-lift";
    const auto percent = core::parsePercent(text);
    if (!percent)
    {
        refuse("Not a percentage: " + text + "; type 0% to 100%, as 25%", MessageKind::Warning);
        return true;
    }
    return changeEvents((lift ? "Lift the velocities of " : "Lower the velocities of ") +
                            target.what + " by " + std::to_string(*percent) + "%",
                        target,
                        [&](const core::EventList& events, const auto& part)
                        {
                            return lift
                                       ? core::liftVelocity(events, part.events, *percent, limits)
                                       : core::lowerVelocity(events, part.events, *percent, limits);
                        });
}

bool Workspace::applyLimit(std::string_view /*name*/, const OperatorTarget& target,
                           const std::string& text)
{
    const auto limits = velocityLimits_;
    const auto range = core::parseVelocityRange(text, false);
    if (!range || range->from > range->to)
    {
        refuse("Not a range of velocities: " + text +
                   "; type the lowest and the "
                   "highest, as 20-110",
               MessageKind::Warning);
        return true;
    }
    return changeEvents(
        "Keep the velocities of " + target.what + " between " + std::to_string(range->from) +
            " and " + std::to_string(range->to),
        target, [&](const core::EventList& events, const auto& part)
        { return core::limitVelocity(events, part.events, range->from, range->to, limits); });
}

bool Workspace::applyRamp(std::string_view /*name*/, const OperatorTarget& target,
                          const std::string& text)
{
    const auto limits = velocityLimits_;
    const auto ramp = core::parseVelocityRange(text, true);
    if (!ramp)
    {
        refuse("Not a ramp: " + text +
                   "; type the velocities at its start and end, as "
                   "60-100, or percentages, as 80%-120%",
               MessageKind::Warning);
        return true;
    }
    const auto unit = ramp->percent ? std::string{"%"} : std::string{};
    return changeEvents("Ramp the velocities of " + target.what + " from " +
                            std::to_string(ramp->from) + unit + " to " + std::to_string(ramp->to) +
                            unit,
                        target, [&](const core::EventList& events, const auto& part)
                        { return core::rampVelocity(events, part.events, *ramp, limits); });
}

bool Workspace::transform(std::string_view op, int amount, std::string_view motion, int count)
{
    std::optional<OperatorTarget> target;
    if (presetTarget_)
    {
        target = std::exchange(presetTarget_, std::nullopt);
        // From the transform menu, or the : prompt.
        if (op == kPolyrhythm)
            target = toFill(*target);
    }
    else if (op == kPolyrhythm)
    {
        target = timeTarget(motion, count);
    }
    else if (op == "operator-transform")
    {
        // The menu opens on an empty range too, which a polyrhythm can fill.
        const auto time = view().timeOf(motion, count);
        target =
            time && nothingIn(*time) ? std::optional{emptyTarget()} : view().target(motion, count);
        if (target)
            target->time = time;
    }
    else
    {
        target = view().target(motion, count);
    }
    if (!target)
    {
        return true;
    }
    if (motion == "visual" && selection_ && selection_->filter && !onlyMatches(*target))
    {
        return true;
    }
    target->cut = cutting_;
    if (!target->keySpan && motion != "preset")
    {
        target->keySpan = keySpanOf(motion, count);
    }
    if (!target->span && motion != "preset")
    {
        if (const auto range = view().cutRange(motion, count))
        {
            target->span = std::pair{range->from, range->to};
        }
    }
    if (op == "operator-transform")
    {
        return openTransformMenu(std::move(*target));
    }
    if (refusedEmpty(op, *target))
    {
        return true;
    }
    if (!prepareLaneTimingTarget(op, *target))
    {
        return true;
    }
    if (const auto* spec = findTransform(op))
    {
        return askTransform(*spec, *target);
    }
    const auto& song = songToChange();
    if (op == "operator-transpose-up" || op == "operator-transpose-down")
    {
        const bool up = op == "operator-transpose-up";
        // Quick to use, so they don't stop to ask about the key (decided 15 December 2026).
        return transposeBy(*target, up ? amount : -amount, KeysToo::Say);
    }
    if (op == "operator-shift-later" || op == "operator-shift-earlier")
    {
        // By each track's grid step.
        const bool later = op == "operator-shift-later";
        return changeEvents("Shift " + target->what + (later ? " later" : " earlier") + " by " +
                                times(amount, "a grid step", "grid steps"),
                            *target,
                            [&](const core::EventList& events, const auto& part)
                            {
                                const auto step = std::max<core::Tick>(
                                    song.track(part.target.track)->grid.toTicks(song.ppqn()), 1);
                                return core::shift(events, part.events,
                                                   (later ? amount : -amount) * step, song.end(),
                                                   target->notesOnly);
                            });
    }
    if (op == "operator-velocity")
    {
        askFor("Velocity of " + target->what + " (80, +10, 80%): ",
               [this, target = *target](const std::string& text)
               {
                   const auto change = core::parseVelocityChange(text);
                   if (!change)
                   {
                       refuse("Not a velocity: " + text +
                                  "; type a value (80), a change (+10, -10) or a "
                                  "percentage (80%)",
                              MessageKind::Warning);
                       return;
                   }
                   using enum core::VelocityChange::Kind;
                   const auto amount = std::to_string(change->amount);
                   const auto title =
                       change->kind == Set ? "Set the velocity of " + target.what + " to " + amount
                       : change->kind == Add
                           ? "Change the velocity of " + target.what + " by " +
                                 (change->amount > 0 ? "+" : "") + amount
                           : "Scale the velocity of " + target.what + " to " + amount + "%";
                   changeEvents(title, target,
                                [c = *change, limits = velocityLimits_](
                                    const core::EventList& events, const auto& part)
                                { return core::changeVelocity(events, part.events, c, limits); });
               });
        return true;
    }
    if (op == "operator-humanize")
    {
        // Up to humanizetime either way at each note's own tempo.
        const auto& tempo = song.tempo();
        const auto most = [&](core::Tick tick)
        { return tempo.toTickExtended(tempo.toTime(tick) + humanizeTime_) - tick; };
        const auto random = [this](std::int64_t low, std::int64_t high)
        { return std::uniform_int_distribution<std::int64_t>{low, high}(random_); };
        return changeEvents("Humanise " + target->what, *target,
                            [&](const core::EventList& events, const auto& part)
                            {
                                return core::humanize(events, part.events, most, humanizeVelocity_,
                                                      song.end(), random);
                            });
    }
    if (op == "operator-quantize")
    {
        // With pedals there, as quantizepedal says: going with their notes, staying where they
        // are, or asking (decided October 2026; the setting November 2026).
        const bool pedalled = std::ranges::any_of(
            target->parts, [&](const OperatorTarget::Part& part)
            { return core::hasPedals(*core::targetEvents(song, part.target), part.events); });
        if (!pedalled || quantizePedal_ != QuantizePedal::Ask)
        {
            return quantize(*target, pedalled && quantizePedal_ == QuantizePedal::Follow);
        }
        ask(
            "Move the pedalling with its notes?", [this, target = *target]
            { quantize(target, true); }, [this, target = *target] { quantize(target, false); });
        return true;
    }
    return false;
}

bool Workspace::quantize(const OperatorTarget& target, bool pedals, const Quantizing& how)
{
    using Move = core::QuantizeHow::Move;
    const auto& song = songToChange();
    std::string title = "Quantise " + target.what;
    if (how.grid)
    {
        title += " to " + core::toString(*how.grid);
    }
    if (how.move != Move::Starts)
    {
        title += how.move == Move::Ends   ? ", their ends"
                 : how.move == Move::Both ? ", their starts and ends"
                                          : ", their lengths";
    }
    if (how.strength != 100)
    {
        title += ", " + std::to_string(how.strength) + "% of the way";
    }
    if (how.swing != 50)
    {
        title += ", swung " + std::to_string(how.swing) + "%";
    }
    title += pedals ? ", with its pedalling" : "";
    const auto stepOf = [&](core::TrackId track)
    {
        return std::max<core::Tick>(how.grid.value_or(song.track(track)->grid).toTicks(song.ppqn()),
                                    1);
    };
    // An end may go onto the song's end, as a note can end there; a start may not, whatever
    // moves (found in a code review, November 2026).
    const auto nearestEnd = [&](core::TrackId track, core::Tick tick)
    { return core::nearestGridLine(song.meter(track), tick, stepOf(track), how.swing); };
    const auto nearest = [&](core::TrackId track)
    {
        return [&, track](core::Tick tick)
        {
            const auto to = nearestEnd(track, tick);
            return to < song.end() ? to : tick;
        };
    };
    const auto settings = [&](core::TrackId track)
    {
        return core::QuantizeHow{.strength = how.strength,
                                 .move = how.move,
                                 .step = [step = stepOf(track)](core::Tick) { return step; },
                                 .nearestEnd = [&, track](core::Tick tick)
                                 { return nearestEnd(track, tick); }};
    };
    // Chord objects move as notes do (agreed 28 December 2026), the pedalling with them.
    const auto chordsOf = [&](const OperatorTarget::Part& part)
    {
        const auto track = part.target.track;
        return core::quantizeChordObjects(song.chordObjects(track), part.chords, nearest(track),
                                          settings(track), [&](core::Tick tick)
                                          { return song.sectionStart(song.sectionAt(tick) + 1); });
    };
    std::size_t left = 0;
    const bool done = changeEvents(
        title, target,
        [&](const core::EventList& events, const auto& part)
        {
            auto with = settings(part.target.track);
            if (pedals && !part.chords.empty() && !part.target.take)
                with.alsoMoved = chordsOf(part).moved;
            return core::quantize(events, part.events, nearest(part.target.track), pedals, with);
        },
        [&](std::vector<core::ChordObject>& objects, const OperatorTarget::Part& part)
        {
            auto quantized = chordsOf(part);
            objects = std::move(quantized.objects);
            left += quantized.leftInPlace;
            return true;
        });
    if (left > 0)
        setMessage(left == 1 ? std::string{"1 chord object left where it was, as another is "
                                           "nearer its grid line"}
                             : std::to_string(left) + " chord objects left where they were, as "
                                                      "others are nearer their grid lines",
                   MessageKind::Information);
    return done;
}

bool Workspace::cleanControlsAsked(std::string_view name, const OperatorTarget& target,
                                   const std::string& text)
{
    const auto said = told(text, {});
    const auto what = controlStream(said.amount, true);
    if (!what)
    {
        refuse("Not continuous data: " + said.amount +
                   "; type all, cc1, bend or aftertouch; switches and bank select are left alone",
               MessageKind::Warning);
        return true;
    }
    const bool smooth = name == "transform-controller-smooth";
    if (!smooth)
    {
        if (!said.options.empty())
        {
            refuse("Remove repeats takes no settings after the stream, not " +
                       said.options.front().first + "=",
                   MessageKind::Warning);
            return true;
        }
        return changeEvents("Remove repeated " + said.amount + " values from " + target.what,
                            target, [&](const core::EventList& events, const auto& part)
                            { return core::dedupeControls(events, part.events, *what); });
    }
    int strength = 50;
    std::string window = "1/16";
    for (const auto& [option, value] : said.options)
    {
        if (option == "strength")
        {
            const auto percent = core::parsePercent(value);
            if (!percent)
            {
                refuse("Not a strength: " + value + "; type 0% to 100%", MessageKind::Warning);
                return true;
            }
            strength = *percent;
        }
        else if (option == "window")
        {
            window = value;
        }
        else
        {
            refuse("Smooth takes strength= and window=, not " + option + "=", MessageKind::Warning);
            return true;
        }
    }
    std::optional<std::int64_t> bars;
    std::optional<core::NoteFraction> length;
    if (window.ends_with("bars") || window.ends_with("bar"))
    {
        const auto count = window.substr(0, window.find("bar"));
        bars = count.empty() ? 1 : percentUpTo(count, 64).value_or(0);
        if (count.ends_with('%'))
        {
            bars = 0;
        }
    }
    else
    {
        length = core::parseNoteFraction(window);
    }
    if ((bars && *bars < 1) || (!bars && !length))
    {
        refuse("Not a window: " + window + "; type 1/16, 1bar or 2bars", MessageKind::Warning);
        return true;
    }
    const auto& song = songToChange();
    return changeEvents(
        "Smooth " + said.amount + " of " + target.what + " by " + std::to_string(strength) + "%",
        target,
        [&](const core::EventList& events, const auto& part)
        {
            const auto& meter = song.meter(part.target.track);
            const auto width = [&](core::Tick tick)
            {
                return bars ? *bars * meter.signatureAt(tick).barLength().toTicks(song.ppqn())
                            : length->toTicks(song.ppqn());
            };
            return core::smoothControls(events, part.events, *what, width, strength,
                                        song.ppqn().quarter());
        });
}

bool Workspace::shapeControlsAsked(std::string_view name, const OperatorTarget& target,
                                   const std::string& text)
{
    const auto said = told(text, {});
    const auto what = controlStream(said.amount);
    if (!what)
    {
        refuse("Not a continuous controller: " + said.amount +
                   "; type cc1, bend or aftertouch; switches and bank select are left alone",
               MessageKind::Warning);
        return true;
    }
    const bool scale = name == "transform-controller-scale";
    const bool invert = name == "transform-controller-invert";
    const std::string option = scale ? "by" : "range";
    std::string amount;
    for (const auto& [key, value] : said.options)
    {
        if (invert || key != option || !amount.empty())
        {
            refuse("Unexpected controller setting: " + key + "=", MessageKind::Warning);
            return true;
        }
        amount = value;
    }
    std::optional<core::ControlScale> how;
    if (!invert)
    {
        how =
            scale ? core::parseControlScale(amount, *what) : core::parseControlRange(amount, *what);
        if (!how)
        {
            refuse("Not a controller " + std::string{scale ? "scale: " : "range: "} + amount +
                       (scale ? "; type 80%, +10 or 20-100 (signed values for bend)"
                              : "; type low-high, within 0-127 or -8192-8191 for bend"),
                   MessageKind::Warning);
            return true;
        }
    }
    return changeEvents(std::string{invert  ? "Invert "
                                    : scale ? "Scale "
                                            : "Limit "} +
                            said.amount + " of " + target.what,
                        target,
                        [&](const core::EventList& events, const auto& part) -> core::Transformed
                        {
                            if (invert)
                            {
                                return core::invertControls(events, part.events, *what);
                            }
                            if (scale)
                            {
                                return core::scaleControls(events, part.events, *what, *how);
                            }
                            return core::limitControls(events, part.events, *what, how->first,
                                                       how->second);
                        });
}

bool Workspace::thinAsked(std::string_view /*name*/, const OperatorTarget& target,
                          const std::string& text)
{
    const auto said = told(text, {});
    core::ControlStreams what;
    const auto which = lowerAscii(said.amount);
    if (which == "bend")
    {
        what.kind = core::ControlStreams::Kind::Bend;
    }
    else if (which == "aftertouch")
    {
        what.kind = core::ControlStreams::Kind::Aftertouch;
    }
    else if (which.starts_with("cc"))
    {
        const auto controller = percentUpTo(std::string_view{which}.substr(2), 127);
        if (!controller || which.ends_with('%'))
        {
            refuse("Not a controller: " + which + "; type cc and its number, as cc1",
                   MessageKind::Warning);
            return true;
        }
        if (core::isSwitchController(*controller))
        {
            refuse(which + " is a switch, as the pedals are, which thinning leaves alone; "
                           "the pedalling tools clean them up",
                   MessageKind::Warning);
            return true;
        }
        what = {core::ControlStreams::Kind::Controller, *controller};
    }
    else if (which != "all")
    {
        refuse("Not what to thin: " + which + "; type all, bend, aftertouch or cc1",
               MessageKind::Warning);
        return true;
    }
    int per = 16;
    int step = 2;
    for (const auto& [option, value] : said.options)
    {
        const auto number = percentUpTo(value, option == "per" ? 96 : 64);
        if ((option != "per" && option != "step") || !number || value.ends_with('%') ||
            (option == "per" && *number < 1))
        {
            refuse(option == "per"    ? "Not how many a quarter note: " + value + "; type 1 to 96"
                   : option == "step" ? "Not a change: " + value + "; type 0 to 64"
                                      : "Thin takes per= and step=, not " + option + "=",
                   MessageKind::Warning);
            return true;
        }
        (option == "per" ? per : step) = *number;
    }
    const auto q = songToChange().ppqn().quarter();
    return changeEvents("Thin the " + (which == "all" ? std::string{"controllers"} : which) +
                            " of " + target.what + " to " + std::to_string(per) + " a quarter note",
                        target,
                        [&](const core::EventList& events, const auto& part)
                        {
                            return core::thin(events, part.events, what,
                                              std::max<core::Tick>(q / per, 1), step, q);
                        });
}

bool Workspace::splitAsked(std::string_view /*name*/, const OperatorTarget& target,
                           const std::string& given)
{
    const auto said = told(given, {});
    std::string to;
    const auto at = core::parsePitch(trimmed(said.amount));
    if (!at)
    {
        refuse("Not a note: " + said.amount + "; type one to split at, as C4",
               MessageKind::Warning);
        return true;
    }
    bool up = true;
    for (const auto& [option, value] : said.options)
    {
        if (option == "side" && (value == "above" || value == "below"))
        {
            up = value == "above";
        }
        else if (option == "to")
        {
            to = value;
        }
        else
        {
            refuse(option == "side" ? "Not a side: " + value + "; type above or below"
                                    : "Split takes side= and to=, not " + option + "=",
                   MessageKind::Warning);
            return true;
        }
    }
    if (to.empty())
    {
        refuse("Split needs a track to move the notes to", MessageKind::Warning);
        return true;
    }
    // The track of that name, ignoring case, or a new one after the first's, playing as it does.
    const auto& song = songToChange();
    const auto lower = [](std::string text)
    {
        std::ranges::transform(text, text.begin(),
                               [](char c) { return static_cast<char>(std::tolower(c)); });
        return text;
    };
    std::optional<core::TrackId> existing;
    std::size_t position = 0;
    for (std::size_t i = 0; i < song.tracks().size(); ++i)
    {
        const auto& track = *song.tracks()[i];
        if (lower(track.name) == lower(to))
        {
            existing = track.id();
        }
        if (!target.parts.empty() && track.id() == target.parts[0].target.track)
        {
            position = i + 1;
        }
    }
    if (existing && std::ranges::any_of(target.parts, [&](const OperatorTarget::Part& part)
                                        { return part.target.track == *existing; }))
    {
        refuse("The notes are on " + to + " already: split them to another track",
               MessageKind::Warning);
        return true;
    }
    const auto moves = [&](const core::Event& event)
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        return note != nullptr && (up ? note->pitch >= *at : note->pitch < *at);
    };
    std::size_t count = 0;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(song, part.target);
        const auto& events = *eventRead;
        count += static_cast<std::size_t>(
            std::ranges::count_if(part.events, [&](std::size_t i) { return moves(events[i]); }));
    }
    if (count == 0)
    {
        refuse(std::string{"No notes "} + (up ? "at or above " : "below ") +
                   targetPitchName(target, *at) + " to move",
               MessageKind::Information);
        return true;
    }
    const auto what = count == 1 ? std::string{"1 note"} : std::to_string(count) + " notes";
    const auto title = "Move " + what + (up ? " at or above " : " below ") +
                       targetPitchName(target, *at) + " to " +
                       (existing ? song.track(*existing)->name : to);
    const bool done =
        editSong(title,
                 [&](core::Song& edited)
                 {
                     auto into = existing;
                     if (!into)
                     {
                         into = edited.addTrack(position, to);
                         const auto* first = song.track(target.parts[0].target.track);
                         edited.updateTrack(*into,
                                            [&](core::Track& track)
                                            {
                                                track.port = first->port;
                                                track.channel = first->channel;
                                                track.grid = first->grid;
                                            });
                     }
                     std::vector<core::Event> moving;
                     for (const auto& part : target.parts)
                     {
                         core::updateTargetEvents(edited, part.target,
                                                  [&](core::EventList& events)
                                                  {
                                                      for (auto it = part.events.rbegin();
                                                           it != part.events.rend(); ++it)
                                                      {
                                                          if (moves(events[*it]))
                                                          {
                                                              moving.push_back(events[*it]);
                                                              events.erase(*it);
                                                          }
                                                      }
                                                  });
                     }
                     edited.updateEvents(*into, [&](core::EventList& events)
                                         { events = core::merged(events, std::move(moving)); });
                 });
    if (done && editInto_ == nullptr)
        setMessage(title, MessageKind::Information);
    return true;
}

bool Workspace::remapAsked(std::string_view /*name*/, const OperatorTarget& target,
                           const std::string& text)
{
    // The type asked for or said by the form typed; from and to then each in that type's form,
    // its prefix (cc, program) optional. Mapping stays within the type (decided 18 November 2026).
    const auto said = told(text, {});
    std::string to;
    std::string type;
    for (const auto& [option, value] : said.options)
    {
        if (option == "to")
        {
            to = lowerAscii(value);
        }
        else if (option == "type")
        {
            type = lowerAscii(value);
        }
        else
        {
            refuse("Remap takes type= and to=, not " + option + "=", MessageKind::Warning);
            return true;
        }
    }
    const auto from = lowerAscii(said.amount);
    if (type.empty())
    {
        type = remapType(from);
    }
    const auto number = [](std::string_view word, std::string_view prefix) -> std::optional<int>
    {
        word = trimmed(word);
        if (word.starts_with(prefix))
        {
            word = trimmed(word.substr(prefix.size()));
        }
        if (word.ends_with('%'))
        {
            return std::nullopt;
        }
        return percentUpTo(word, 127);
    };
    if (type == "controller")
    {
        const auto a = number(from, "cc");
        const auto b = number(to, "cc");
        if (!a || !b)
        {
            refuse("Not a controller: " + (!a ? from : to) + "; type 0 to 127, or cc11",
                   MessageKind::Warning);
            return true;
        }
        return changeEvents("Remap cc" + std::to_string(*a) + " of " + target.what + " to cc" +
                                std::to_string(*b),
                            target, [&](const core::EventList& events, const auto& part)
                            { return core::remapController(events, part.events, *a, *b); });
    }
    if (type == "program")
    {
        const auto a = number(from, "program");
        const auto b = number(to, "program");
        if (!a || !b)
        {
            refuse("Not a program: " + (!a ? from : to) + "; type 0 to 127", MessageKind::Warning);
            return true;
        }
        return changeEvents("Remap program " + std::to_string(*a) + " of " + target.what +
                                " to program " + std::to_string(*b),
                            target, [&](const core::EventList& events, const auto& part)
                            { return core::remapProgram(events, part.events, *a, *b); });
    }
    if (type != "note")
    {
        refuse("Not a type to remap: " + (type.empty() ? from : type) +
                   "; type program, controller or note",
               MessageKind::Warning);
        return true;
    }
    const auto a = core::parsePitch(trimmed(from));
    const auto b = core::parsePitch(trimmed(to));
    if (!a || !b)
    {
        refuse("Not a note: " + (!a ? from : to) + "; type a note, as D1", MessageKind::Warning);
        return true;
    }
    return changeEvents("Remap the " + targetPitchName(target, *a) + "s of " + target.what +
                            " to " + targetPitchName(target, *b),
                        target, [&](const core::EventList& events, const auto& part)
                        { return core::remapPitch(events, part.events, *a, *b); });
}

bool Workspace::pedalAsked(std::string_view op, const OperatorTarget& target,
                           const std::string& text)
{
    // Milliseconds, as typed: 10ms, 10, -20ms.
    const auto ms = [](std::string_view word) -> std::optional<std::chrono::milliseconds>
    {
        if (word.ends_with("ms"))
        {
            word.remove_suffix(2);
        }
        int value = 0;
        const auto [end, error] = std::from_chars(word.data(), word.data() + word.size(), value);
        if (word.empty() || error != std::errc{} || end != word.data() + word.size() ||
            std::abs(value) > 10000)
        {
            return std::nullopt;
        }
        return std::chrono::milliseconds{value};
    };
    const auto said = told(text, {});
    // When the pedal lifts and presses again, each from the change, earlier being negative
    // (decided 4 December 2026, after trial, from a lift before and a press after).
    auto liftAt = pedalLift_;
    auto pressAt = pedalPress_;
    std::chrono::milliseconds near{200};
    std::chrono::milliseconds flicker{30};
    bool harmony = false; // re-pedalling where the harmony changes, not at everything struck
    for (const auto& [option, value] : said.options)
    {
        if (option == "follow" && op == "transform-pedal-repedal")
        {
            if (value != "struck" && value != "harmony")
            {
                refuse("Not something to follow: " + value + "; type struck or harmony",
                       MessageKind::Warning);
                return true;
            }
            harmony = value == "harmony";
            continue;
        }
        const auto time = ms(value);
        const bool signedTime = option == "lift" || option == "down";
        if (!time || (!signedTime && (*time).count() < 0))
        {
            refuse("Not a time: " + value +
                       (signedTime ? "; type milliseconds from the change, as -10ms or 60ms"
                                   : "; type milliseconds, as 30ms"),
                   MessageKind::Warning);
            return true;
        }
        if (option == "lift")
        {
            liftAt = *time;
        }
        else if (option == "down")
        {
            pressAt = *time;
        }
        else if (option == "near")
        {
            near = *time;
        }
        else if (option == "flicker")
        {
            flicker = *time;
        }
        else
        {
            refuse("The pedalling tools don't take " + option + "=", MessageKind::Warning);
            return true;
        }
    }
    const auto& song = songToChange();
    const auto& tempo = song.tempo();
    const auto shifted = [&](core::Tick tick, std::chrono::milliseconds by)
    {
        const auto time = tempo.toTime(tick) + by;
        return time.count() < 0 ? core::Tick{0} : tempo.toTickExtended(time);
    };
    // The pedal goes up before it goes down again, or it would be down across the change.
    if (liftAt >= pressAt)
    {
        refuse("Lift at " + std::to_string(liftAt.count()) + "ms must come before Press at " +
                   std::to_string(pressAt.count()) + "ms",
               MessageKind::Warning);
        return true;
    }
    const core::PedalTiming timing{[&](core::Tick tick) { return shifted(tick, liftAt); },
                                   [&](core::Tick tick) { return shifted(tick, pressAt); }};
    const auto window = chordWindow_;
    const auto together = [&](core::Tick first, core::Tick tick)
    { return tempo.toTime(tick) - tempo.toTime(first) <= window; };
    // The stretch: the range's time, or else from its first event to its last note's end.
    const auto stretchOf = [&](const core::EventList& events, const OperatorTarget::Part& part)
    {
        if (target.span)
        {
            return *target.span;
        }
        core::Tick from = song.end();
        core::Tick to = 0;
        for (const auto i : part.events)
        {
            const auto* note = std::get_if<core::Note>(&events[i].data);
            from = std::min(from, events[i].tick);
            to = std::max(to, events[i].tick + (note != nullptr ? note->duration : 0) + 1);
        }
        return std::pair{from, std::max(from, to)};
    };
    // The notes the chord changes come from: those taken, or, where none are, as from a
    // controller lane, whose selection holds only its events, every note sounding in the
    // stretch's time, the chord already sounding as it starts among them (decided 4 December
    // 2026, after re-pedalling from the sustain lane cleared the pedal); and where the last
    // ends.
    const auto chordNotes = [&](const core::EventList& events, const OperatorTarget::Part& part,
                                core::Tick from, core::Tick to)
    {
        std::vector<std::size_t> notes;
        for (const auto i : part.events)
            if (events[i].isNote() && !events[i].muted)
                notes.push_back(i);
        if (notes.empty())
        {
            for (std::size_t i = 0; i < events.size(); ++i)
            {
                const auto* note = std::get_if<core::Note>(&events[i].data);
                if (note != nullptr && !events[i].muted && events[i].tick < to &&
                    events[i].tick + note->duration > from)
                    notes.push_back(i);
            }
        }
        return notes;
    };
    // Re-pedalling's and re-timing's stretch: as taken, but where no notes are, as for
    // selected pedal regions, on to the lift of a pedal down as it ends, each region being
    // down until it lifts (decided 4 December 2026).
    const auto chordStretch = [&](const core::EventList& events, const OperatorTarget::Part& part)
    {
        auto [from, to] = stretchOf(events, part);
        const bool notesTaken =
            std::ranges::any_of(part.events, [&](std::size_t i) { return events[i].isNote(); });
        if (!notesTaken && core::pedalDown(events, core::kSustain, to))
        {
            for (const auto& event : events.all())
            {
                const auto* cc = std::get_if<core::ControlChange>(&event.data);
                if (event.tick >= to && cc != nullptr && cc->controller == core::kSustain &&
                    cc->value < 64)
                {
                    to = std::min(event.tick + 1, song.end());
                    break;
                }
            }
        }
        return std::pair{from, to};
    };
    // Where the harmony changes in a stretch, found in all the track's notes and chord objects,
    // so that what's around the stretch is heard too; none on a percussion track.
    std::vector<core::Tick> sections;
    for (std::size_t s = 0; s <= song.sections().size(); ++s)
    {
        sections.push_back(song.sectionStart(s));
    }
    const auto harmonyChanges = [&](const core::EventList& events, const OperatorTarget::Part& part,
                                    core::Tick from, core::Tick to)
    {
        const auto track = song.track(part.target.track);
        if (!track || track->percussion || to <= from)
        {
            return std::vector<core::Tick>{};
        }
        return core::harmonyChanges(
            {.events = events,
             .objects = song.chordObjects(track->id()),
             .meter = song.meter(track->id()),
             .grid = std::max<core::Tick>(track->grid.toTicks(song.ppqn()), 1),
             .sections = sections},
            from, to, together);
    };
    // What it does, for the undo step, and to each track's events.
    std::string title;
    std::function<core::Transformed(const core::EventList&, const OperatorTarget::Part&)> change;
    if (op == "transform-pedal-repedal" || op == "transform-pedal-each")
    {
        const bool each = op == "transform-pedal-each";
        const bool beats = each && said.amount == "beat";
        if (each && said.amount != "bar" && !beats)
        {
            refuse("Not bar or beat: " + said.amount, MessageKind::Warning);
            return true;
        }
        title = each ? "Pedal " + target.what + " afresh on each " + (beats ? "beat" : "bar")
                     : "Re-pedal " + target.what +
                           (harmony ? " where its harmony changes" : " at its chord changes");
        change = [&, each, beats](const core::EventList& events, const OperatorTarget::Part& taken)
        {
            // Pedalling follows what plays, so not muted notes (decided 7 December 2026).
            auto part = taken;
            std::erase_if(part.events, [&](std::size_t i) { return events[i].muted; });
            const auto [from, to] = each ? stretchOf(events, part) : chordStretch(events, part);
            std::vector<core::Tick> changes;
            core::Tick end = to;
            if (each)
            {
                const auto& meter = song.meter(part.target.track);
                auto line = beats ? meter.beatAtOrAfter(from)
                                  : meter.barStart(meter.toBarBeatTick(from).bar);
                if (line < from)
                {
                    line = meter.barStart(meter.toBarBeatTick(from).bar + 1);
                }
                while (line < to)
                {
                    changes.push_back(line);
                    line = beats ? meter.beatAtOrAfter(line + 1)
                                 : meter.barStart(meter.toBarBeatTick(line).bar + 1);
                }
                end = timing.lift(to);
            }
            else
            {
                const auto notes = chordNotes(events, part, from, to);
                end = from;
                for (const auto i : notes)
                    end = std::max(end,
                                   events[i].tick + std::get<core::Note>(events[i].data).duration);
                if (harmony)
                {
                    changes = harmonyChanges(events, part, from, to);
                    if (changes.empty())
                    {
                        return core::Transformed{events}; // its pedalling left as it is
                    }
                    for (const auto& object : song.chordObjects(part.target.track))
                    {
                        if (!object.muted && object.start < to)
                        {
                            end = std::max(end, object.end());
                        }
                    }
                    return core::repedal(events, from, to, changes, end, timing);
                }
                for (const auto& chord : core::chordsOf(events, notes, together))
                {
                    changes.push_back(core::chordStart(events, chord));
                }
            }
            return core::repedal(events, from, to, changes, end, timing);
        };
    }
    else if (op == "transform-pedal-retime")
    {
        title = "Re-time the pedalling of " + target.what;
        change = [&](const core::EventList& events, const OperatorTarget::Part& part)
        {
            const auto [from, to] = chordStretch(events, part);
            const auto notes = chordNotes(events, part, from, to);
            std::vector<core::Tick> changes;
            for (const auto& chord : core::chordsOf(events, notes, together))
            {
                changes.push_back(core::chordStart(events, chord));
            }
            return core::retimePedal(events, from, to, changes, timing,
                                     [&](core::Tick tick) { return shifted(tick, near) - tick; });
        };
    }
    else if (op == "transform-pedal-clean")
    {
        title = "Clean up the pedalling of " + target.what;
        change = [&](const core::EventList& events, const OperatorTarget::Part& part)
        {
            const auto [from, to] = stretchOf(events, part);
            return core::cleanPedals(events, from, to, [&](core::Tick tick)
                                     { return shifted(tick, flicker) - tick; });
        };
    }
    else if (op == "transform-pedal-clear")
    {
        const std::array<std::pair<std::string_view, int>, 3> kNames{
            {{"sustain", 64}, {"sostenuto", 66}, {"soft", 67}}};
        std::vector<int> controllers;
        for (const auto& [name, controller] : kNames)
        {
            if (said.amount == name || said.amount == "all")
            {
                controllers.push_back(controller);
            }
        }
        if (controllers.empty())
        {
            refuse("Not a pedal: " + said.amount + "; type sustain, sostenuto, soft or all",
                   MessageKind::Warning);
            return true;
        }
        title = "Clear the " + (said.amount == "all" ? std::string{"pedalling"} : said.amount) +
                " of " + target.what;
        change = [&, controllers](const core::EventList& events, const OperatorTarget::Part& part)
        {
            const auto [from, to] = stretchOf(events, part);
            return core::clearPedals(events, from, to, controllers);
        };
    }
    else if (op == "transform-pedal-offset")
    {
        const auto by = ms(said.amount);
        if (!by)
        {
            refuse("Not a time: " + said.amount + "; type milliseconds, as 20ms or -20ms",
                   MessageKind::Warning);
            return true;
        }
        title =
            "Offset the pedalling of " + target.what + " by " + std::to_string(by->count()) + "ms";
        change = [&, by](const core::EventList& events, const OperatorTarget::Part& part)
        {
            const auto [from, to] = stretchOf(events, part);
            return core::offsetPedals(
                events, from, to,
                [&](core::Tick tick)
                {
                    // Before the song's start, as far before it as to be refused, not put at it
                    // (found in a code review, November 2026).
                    const auto time = tempo.toTime(tick) + *by;
                    return time.count() < 0 ? -tick - 1 : tempo.toTickExtended(time) - tick;
                },
                song.end());
        };
    }
    else
    {
        title = "Bake the sustain of " + target.what + " into its notes";
        change = [&](const core::EventList& events, const OperatorTarget::Part& part)
        {
            const auto [from, to] = stretchOf(events, part);
            return core::bakePedal(events, from, to);
        };
    }
    // Chords to pedal for, or saying there are none, rather than clearing the pedal.
    if (op == "transform-pedal-repedal" || op == "transform-pedal-retime")
    {
        const bool any =
            std::ranges::any_of(target.parts,
                                [&](const OperatorTarget::Part& part)
                                {
                                    const auto eventRead = core::targetEvents(song, part.target);
                                    const auto& events = *eventRead;
                                    const auto [from, to] = chordStretch(events, part);
                                    if (harmony)
                                    {
                                        return !harmonyChanges(events, part, from, to).empty();
                                    }
                                    return !chordNotes(events, part, from, to).empty();
                                });
        if (!any)
        {
            refuse(harmony
                       ? "No chords found in " + target.what + "; Follow struck pedals each note"
                       : "No chords in " + target.what + " to pedal",
                   MessageKind::Warning);
            return true;
        }
    }
    return changeEvents(title, target, change);
}

std::string Workspace::gridOf(const OperatorTarget& target) const
{
    // The tracks' grid, if they share one, or else each its own.
    const auto& song = songToChange();
    std::optional<core::NoteFraction> shared;
    for (const auto& part : target.parts)
    {
        const auto* track = song.track(part.target.track);
        if (!track)
            return "grid";
        const auto grid = track->grid;
        if (shared && *shared != grid)
        {
            return "grid";
        }
        shared = grid;
    }
    return shared ? core::toString(*shared) : std::string{"grid"};
}

namespace
{

constexpr std::array kQuantizeFields{
    std::pair{std::string_view{"Grid"}, std::string_view{}},
    std::pair{std::string_view{"Strength"}, std::string_view{"strength"}},
    std::pair{std::string_view{"Swing"}, std::string_view{"swing"}},
    std::pair{std::string_view{"Move"}, std::string_view{"move"}},
    std::pair{std::string_view{"Pedals"}, std::string_view{"pedals"}},
};
using QuantizeMove = core::QuantizeHow::Move;
constexpr std::array kQuantizeMoves{
    std::pair{std::string_view{"starts"}, QuantizeMove::Starts},
    std::pair{std::string_view{"ends"}, QuantizeMove::Ends},
    std::pair{std::string_view{"both"}, QuantizeMove::Both},
    std::pair{std::string_view{"lengths"}, QuantizeMove::Lengths},
};

std::optional<std::string> setQuantizeSetting(Quantizing& how, std::string_view name,
                                              std::string_view value)
{
    value = trimmed(value);
    if (name.empty())
    {
        const auto grid = core::parseNoteFraction(value);
        if (value != "grid" && !grid)
            return "Not a grid: " + std::string{value} + "; type a note length, as 1/16, or grid";
        how.grid = grid;
        return {};
    }
    if (name == "strength" || name == "swing")
    {
        const bool strength = name == "strength";
        const auto percent = percentUpTo(value, 100);
        if (!percent || (!strength && (*percent < core::PlaybackQuantize::kMinSwing ||
                                       *percent > core::PlaybackQuantize::kMaxSwing)))
        {
            return strength
                       ? "Not a strength: " + std::string{value} + "; type 0% to 100%"
                       : "Not a swing: " + std::string{value} + "; type 25% to 75%, 50% straight";
        }
        (strength ? how.strength : how.swing) = *percent;
        return {};
    }
    if (name == "move")
    {
        const auto found =
            std::ranges::find(kQuantizeMoves, value, &decltype(kQuantizeMoves)::value_type::first);
        if (found == kQuantizeMoves.end())
            return "Not what to move: " + std::string{value} +
                   "; type starts, ends, both or lengths";
        how.move = found->second;
        return {};
    }
    if (name == "pedals")
    {
        if (value != "follow" && value != "stay")
            return "Not what the pedalling does: " + std::string{value} + "; type follow or stay";
        how.pedals = value == "follow";
        return {};
    }
    return "Quantise takes strength=, swing=, move= and pedals=, not " + std::string{name} + "=";
}

std::optional<Quantizing> readQuantizeArguments(std::string_view arguments)
{
    const auto said = told(arguments, {});
    Quantizing how;
    if (setQuantizeSetting(how, {}, said.amount))
        return std::nullopt;
    for (const auto& [name, value] : said.options)
        if (setQuantizeSetting(how, name, value))
            return std::nullopt;
    return how;
}

std::string quantizeArguments(const Quantizing& how)
{
    const auto move =
        std::ranges::find(kQuantizeMoves, how.move, &decltype(kQuantizeMoves)::value_type::second);
    return (how.grid ? core::toString(*how.grid) : "grid") +
           " strength=" + std::to_string(how.strength) + " swing=" + std::to_string(how.swing) +
           " move=" + std::string{move->first} +
           (how.pedals ? std::string{" pedals="} + (*how.pedals ? "follow" : "stay") : "");
}

} // namespace

// Quantise's settings as a draft (decided 3 December 2026), in place from opening and following
// each change (decided 4 December 2026, replacing a Preview button), calculated from the notes
// as they were when it opened, and kept as one undo step, remembered for next time. Where the
// notes have pedalling, whether it moves with them is a field, not a question.
class QuantizeDraft final : public SettingsDraft
{
public:
    QuantizeDraft(Workspace& workspace, OperatorTarget target, Quantizing how,
                  std::size_t openingKeys)
        : workspace_(workspace)
        , target_(std::move(target))
        , how_(how)
        , version_(workspace.document_.version())
        , openingKeys_(openingKeys)
    {
    }

    // Shows the draft; why not, where Quantise refused it.
    std::optional<std::string> show() { return use(false) ? std::nullopt : refusal(); }
    Inspection inspection() const override;
    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        const auto field = std::ranges::find(kQuantizeFields, heading,
                                             &decltype(kQuantizeFields)::value_type::first);
        if (auto why = setQuantizeSetting(how_, field->second, text))
            return why;
        return show();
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
        return "The song changed while Quantise was open; select the notes again";
    }

private:
    // Shows the draft, or keeps it; whether it could.
    bool use(bool keep);
    std::optional<std::string> refusal() const
    {
        return workspace_.message_.empty() ? std::nullopt
                                           : std::optional<std::string>{workspace_.message_};
    }
    bool pedalled() const { return workspace_.quantizeHasPedals(target_, how_); }

    Workspace& workspace_;
    OperatorTarget target_;
    Quantizing how_;
    std::uint64_t version_;
    std::size_t openingKeys_;
    core::Document::PreviewHold preview_;
};

Inspection QuantizeDraft::inspection() const
{
    const auto move =
        std::ranges::find(kQuantizeMoves, how_.move, &decltype(kQuantizeMoves)::value_type::second);
    auto grid = how_.grid ? core::toString(*how_.grid) : std::string{"grid"};
    if (!how_.grid)
    {
        const auto trackGrid = workspace_.gridOf(target_);
        if (trackGrid != "grid")
            grid += " (" + trackGrid + ")";
    }
    auto lengths = workspace_.choices(Choices::Length, {});
    std::vector<std::string> moves;
    for (const auto& [name, value] : kQuantizeMoves)
        moves.emplace_back(name);
    Inspection result{.kind = "Quantise · " + target_.what,
                      .fields = {
                          {.heading = std::string{kQuantizeFields[0].first},
                           .value = std::move(grid),
                           .editable = true,
                           .freeText = true,
                           .choices = std::move(lengths),
                           .suggestions = true},
                          {.heading = std::string{kQuantizeFields[1].first},
                           .value = std::to_string(how_.strength) + "%",
                           .editable = true,
                           .freeText = true},
                          {.heading = std::string{kQuantizeFields[2].first},
                           .value = std::to_string(how_.swing) + "%",
                           .editable = true,
                           .freeText = true},
                          {.heading = std::string{kQuantizeFields[3].first},
                           .value = std::string{move->first},
                           .editable = true,
                           .choices = std::move(moves)},
                      }};
    if (pedalled())
        result.fields.push_back({.heading = std::string{kQuantizeFields[4].first},
                                 .value = how_.pedals.value_or(false) ? "follow" : "stay",
                                 .editable = true,
                                 .choices = {"follow", "stay"}});
    return result;
}

std::optional<std::string> QuantizeDraft::step(const std::string& heading, int steps)
{
    if (heading == kQuantizeFields[0].first)
    {
        const auto current = how_.grid.value_or(core::parseNoteFraction(workspace_.gridOf(target_))
                                                    .value_or(core::Track::kDefaultGrid));
        how_.grid = stepQuantizeGrid(current, steps);
    }
    else if (heading == kQuantizeFields[1].first)
        how_.strength = std::clamp(how_.strength + 5 * steps, 0, 100);
    else if (heading == kQuantizeFields[2].first)
        how_.swing = std::clamp(how_.swing + steps, core::PlaybackQuantize::kMinSwing,
                                core::PlaybackQuantize::kMaxSwing);
    else
        return {};
    return show();
}

bool QuantizeDraft::use(bool keep)
{
    auto& ws = workspace_;
    auto& document = ws.document_;
    ws.message_.clear();
    ws.refused_ = false;
    const bool pedals = how_.pedals.value_or(false) && pedalled();
    if (!keep)
    {
        auto result = document.underlying();
        {
            const Workspace::EditsInto into{ws, result};
            ws.quantize(target_, pedals, how_);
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
    ws.quantize(target_, pedals, how_);
    if (ws.refused_)
        return false;
    auto kept = how_;
    if (!pedalled())
        kept.pedals.reset();
    auto arguments = quantizeArguments(kept);
    if (arguments != ws.remembered_.quantizeArguments())
    {
        ws.remembered_.setTransformArguments("transform-quantize", arguments);
        ws.rememberedChanged();
    }
    if (!ws.repeat_.replaying && openingKeys_ > 0)
    {
        // Replay takes the target again and applies the accepted values directly.
        auto repeated = how_;
        repeated.pedals = pedals;
        ws.repeat_.changeKeys.resize(openingKeys_);
        ws.repeat_.changeSettings =
            Workspace::SettingsRepeat{"transform-quantize", quantizeArguments(repeated)};
    }
    return true;
}

void Workspace::openQuantizeSettings(const OperatorTarget& target, const Answers& answers)
{
    if (document_.hasPreview())
    {
        refuse("Quantise cannot open while another preview is shown");
        return;
    }
    Quantizing how = readQuantizeArguments(remembered_.quantizeArguments()).value_or(Quantizing{});
    std::string_view first;
    for (const auto& [heading, name] : kQuantizeFields)
    {
        const auto given = std::ranges::find(answers, name, &Answers::value_type::first);
        if (given == answers.end())
        {
            if (first.empty())
                first = heading;
        }
        else if (auto why = setQuantizeSetting(how, name, given->second))
        {
            refuse(std::move(*why), MessageKind::Warning);
            return;
        }
    }
    for (const auto& [name, value] : answers)
    {
        if (std::ranges::find(kQuantizeFields, name,
                              &decltype(kQuantizeFields)::value_type::second) ==
            kQuantizeFields.end())
        {
            refuse("Quantise takes strength=, swing=, move= and pedals=, not " + name + "=",
                   MessageKind::Warning);
            return;
        }
    }
    // The pedalling follows its notes, or stays, as quantizepedal says, until a draft is kept.
    if (!how.pedals)
        how.pedals = quantizePedal_ != QuantizePedal::Keep;
    auto draft = std::make_unique<QuantizeDraft>(*this, target, how, repeat_.changeKeys.size());
    const auto why = draft->show();
    openSettingsDraft(std::move(draft), first);
    if (why)
        refuse(*why, MessageKind::Warning);
}

void Workspace::openSettingsDraft(std::unique_ptr<SettingsDraft> draft, std::string_view first)
{
    settingsDraft_ = std::move(draft);
    settingsEditor_.openDraft(settingsDraft_->inspection(), first);
    startTyping();
    layOut();
}

std::optional<bool> Workspace::runSettingsDraft(std::string_view command)
{
    if (!settingsDraft_)
        return std::nullopt;
    if (auto why = settingsDraft_->stale())
    {
        closeSettingsDraft();
        layOut();
        refuse(std::move(*why), MessageKind::Warning);
        return true;
    }
    InspectorEditor::Hooks hooks{
        .inspection = [this] { return settingsDraft_->inspection(); },
        .set = [this](const std::string& heading, const std::string& text)
        { return settingsDraft_->set(heading, text); },
        .step = [this](const std::string& heading, int steps)
        { return settingsDraft_->step(heading, steps); },
        .finished =
            [this](bool)
        {
            closeSettingsDraft();
            layOut();
            refresh();
        },
        .commit = [this] { return settingsDraft_->commit(); },
        .press = [this](const std::string& key) { settingsDraft_->press(key); },
    };
    return settingsEditor_.run(command, *this, hooks);
}

void Workspace::closeSettingsDraft()
{
    if (!settingsDraft_)
        return;
    settingsDraft_.reset();
    question_.reset();
    settingsEditor_.close();
    stopTyping();
    endVisual();
}

bool Workspace::quantizeAsked(std::string_view /*name*/, const OperatorTarget& target,
                              const std::string& text)
{
    const auto said = told(text, {});
    Quantizing how;
    if (auto why = setQuantizeSetting(how, {}, said.amount))
    {
        refuse(std::move(*why), MessageKind::Warning);
        return true;
    }
    for (const auto& [name, value] : said.options)
    {
        if (auto why = setQuantizeSetting(how, name, value))
        {
            refuse(std::move(*why), MessageKind::Warning);
            return true;
        }
    }
    return applyQuantize(target, how);
}

bool Workspace::quantizeHasPedals(const OperatorTarget& target, const Quantizing& how) const
{
    using Move = core::QuantizeHow::Move;
    const auto& song = songToChange();
    return (how.move == Move::Starts || how.move == Move::Both) &&
           std::ranges::any_of(
               target.parts, [&](const OperatorTarget::Part& part)
               { return core::hasPedals(*core::targetEvents(song, part.target), part.events); });
}

bool Workspace::applyQuantize(const OperatorTarget& target, const Quantizing& how)
{
    // With pedals there and starts moving, asking whether they go with their notes, as q does,
    // unless pedals= said.
    if (!quantizeHasPedals(target, how))
    {
        return quantize(target, false, how);
    }
    if (how.pedals)
        return quantize(target, *how.pedals, how);
    ask(
        "Move the pedalling with its notes?", [this, target, how] { quantize(target, true, how); },
        [this, target, how] { quantize(target, false, how); });
    return true;
}

const core::Song& Workspace::songToChange() const
{
    return settingsDraft_ ? document_.underlying() : document_.song();
}

bool Workspace::editSong(std::string title, const std::function<void(core::Song&)>& apply)
{
    if (editInto_ != nullptr)
    {
        apply(*editInto_);
        return true;
    }
    if (!document_.edit(std::move(title), view().place(), apply))
    {
        if (auto why = document_.takeRefusal())
        {
            refuse(std::move(*why));
            return false;
        }
    }
    refresh();
    return true;
}

bool Workspace::changeEvents(std::string title, const OperatorTarget& target,
                             const EventsChange& change, const ChordsChange& chords)
{
    for (const auto& part : target.parts)
    {
        if (const auto refusal = recording_.eventEditRefusal(part.target.track))
        {
            refuse(*refusal);
            return true;
        }
    }
    // Each track's events as changed, or the first refusal; then all of them as one change.
    const auto& song = songToChange();
    std::vector<core::EventList> changed;
    // A ramp's points are left alone, being made from it, and the ramps counted, to say so
    // (decided 17 November 2026): only those the change would have changed, so remapping a
    // note doesn't mention a controller's ramp (corrected 19 November 2026, after trial).
    std::size_t skipped = 0;
    const auto withoutRamps = [&](const core::EventList& events, OperatorTarget::Part part)
    {
        const auto ramps = song.ramps(part.target.track);
        std::vector<std::vector<std::size_t>> owned(ramps.size());
        std::erase_if(part.events,
                      [&](std::size_t i)
                      {
                          for (std::size_t r = 0; r < ramps.size(); ++r)
                          {
                              if (ramps[r].owns(events[i]))
                              {
                                  owned[r].push_back(i);
                                  return true;
                              }
                          }
                          return false;
                      });
        for (auto& points : owned)
        {
            if (points.empty())
            {
                continue;
            }
            const auto alone = change(events, OperatorTarget::Part{part.target, std::move(points)});
            const auto* same = std::get_if<core::EventList>(&alone);
            if (same == nullptr || *same != events)
            {
                ++skipped;
            }
        }
        return part;
    };
    for (const auto& part : target.parts)
    {
        // Cutting at the edges, the notes crossing them cut first, and what's inside taken.
        const auto& range = target.cut;
        if (range && std::ranges::find(range->targets, part.target) != range->targets.end())
        {
            const auto which = [&](const core::Note& note) { return range->takes(note); };
            const auto cut =
                core::cutAt(core::cutAt(*core::targetEvents(song, part.target), range->from, which),
                            range->to, which);
            OperatorTarget::Part inside{part.target, {}};
            for (std::size_t i = 0; i < cut.size(); ++i)
            {
                const auto* note = std::get_if<core::Note>(&cut[i].data);
                if (cut[i].tick >= range->from && cut[i].tick < range->to &&
                    (note != nullptr ? range->takes(*note) : !range->pitches))
                {
                    inside.events.push_back(i);
                }
            }
            auto result = change(cut, withoutRamps(cut, inside));
            if (const auto* refusal = std::get_if<core::Refusal>(&result))
            {
                refuse(refusalText(*refusal, song, part.target.track), MessageKind::Warning);
                return true;
            }
            changed.push_back(std::move(std::get<core::EventList>(result)));
            continue;
        }
        const auto events = core::targetEvents(song, part.target);
        auto result = change(*events, withoutRamps(*events, part));
        if (const auto* refusal = std::get_if<core::Refusal>(&result))
        {
            refuse(refusalText(*refusal, song, part.target.track), MessageKind::Warning);
            return true;
        }
        changed.push_back(std::move(std::get<core::EventList>(result)));
    }
    bool any = false;
    for (std::size_t i = 0; i < changed.size(); ++i)
    {
        if (const auto why = targetEditRefusal(song, target.parts[i].target, changed[i]))
        {
            refuse(*why, MessageKind::Warning);
            return true;
        }
        any = any || changed[i] != *core::targetEvents(song, target.parts[i].target);
    }
    // The chord objects the parts take, changed with them, where the transform changes them.
    std::vector<std::optional<std::vector<core::ChordObject>>> changedChords(target.parts.size());
    for (std::size_t i = 0; chords && i < target.parts.size(); ++i)
    {
        const auto& part = target.parts[i];
        if (part.chords.empty() || part.target.take)
            continue;
        const auto before = song.chordObjects(part.target.track);
        std::vector<core::ChordObject> objects(before.begin(), before.end());
        if (!chords(objects, part))
            return true;
        std::ranges::stable_sort(objects, {}, &core::ChordObject::start);
        if (!std::ranges::equal(objects, before))
        {
            any = true;
            changedChords[i] = std::move(objects);
        }
    }
    const auto putChords = [&](core::Song& into) -> core::Song::RampEdit
    {
        for (std::size_t i = 0; i < changedChords.size(); ++i)
        {
            if (!changedChords[i])
                continue;
            const auto done = into.updateTrackContent(
                target.parts[i].target.track,
                [&](core::EventList&, std::vector<core::ControllerRamp>&,
                    std::vector<core::ChordObject>& objects) { objects = *changedChords[i]; });
            if (!done.done())
                return {done.refusal, done.index};
        }
        return {};
    };
    if (std::ranges::any_of(changedChords, [](const auto& each) { return each.has_value(); }))
    {
        // Moved, one could reach into the next section, or another chord object.
        auto trial = song;
        if (const auto refused = putChords(trial); !refused.done())
        {
            refuse(chordRefusalText(refused), MessageKind::Warning);
            return true;
        }
    }
    const auto ramps = skipped == 1 ? std::string{"a ramp"} : std::to_string(skipped) + " ramps";
    if (!any)
    {
        setMessage(skipped > 0 ? "Nothing changed in " + target.what + "; " + ramps +
                                     " left alone (, c R makes one events)"
                               : "Nothing changed in " + target.what,
                   MessageKind::Information);
        return true;
    }
    const auto apply = [&](core::Song& edited)
    {
        for (std::size_t i = 0; i < changed.size(); ++i)
        {
            core::updateTargetEvents(edited, target.parts[i].target,
                                     [&](core::EventList& events) { events = changed[i]; });
        }
        putChords(edited);
    };
    if (!editSong(std::move(title), apply))
        return true;
    if (skipped > 0)
    {
        auto said = ramps + " left alone (, c R makes one events)";
        said[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(said[0])));
        setMessage(said, MessageKind::Information);
    }
    return true;
}

} // namespace modal::ui
