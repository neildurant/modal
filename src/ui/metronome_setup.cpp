// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/metronome_setup.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/view.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <utility>

namespace modal::ui
{

namespace
{

using Setting = MetronomeSetting;
using Field = MetronomeField;
using When = core::MetronomeSettings::When;
using CountInMode = core::CountInSettings::Mode;

std::string lower(std::string text)
{
    for (auto& c : text)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return text;
}

std::string trimmed(const std::string& text)
{
    const auto first = text.find_first_not_of(" \t");
    return first == std::string::npos
               ? std::string{}
               : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

std::optional<int> number(const std::string& text)
{
    int value = 0;
    const auto [end, problem] = std::from_chars(text.data(), text.data() + text.size(), value);
    return problem == std::errc{} && end == text.data() + text.size() ? std::optional{value}
                                                                      : std::nullopt;
}

std::string whenWord(When when)
{
    auto text = whenText(when);
    text[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(text[0])));
    return text;
}

std::string modeWord(CountInMode mode, bool playback)
{
    return mode == CountInMode::None      ? (playback ? "None" : "Nothing")
           : mode == CountInMode::CountIn ? "Count-in"
                                          : "Pre-roll";
}

constexpr std::array<std::string_view, 2> kLoopLeadInChoices{"First pass", "Every pass"};

std::string count(int n, std::string_view one)
{
    return std::to_string(n) + " " + std::string{one} + (n == 1 ? "" : "s");
}

// The lengths a click steps through.
constexpr std::array<core::NoteFraction, 5> kLengths{
    core::NoteFraction{1, 64}, core::NoteFraction{1, 32}, core::NoteFraction{1, 16},
    core::NoteFraction{1, 8}, core::NoteFraction{1, 4}};

std::string portName(const std::string& port)
{
    return port.empty() ? "Default" : port;
}

std::string lengthSaid(bool preRoll, const core::CountInSettings& countIn)
{
    const int beats = preRoll ? countIn.preRollBeats : countIn.beats;
    const int bars = preRoll ? countIn.preRollBars : countIn.bars;
    return std::string{preRoll ? "Pre-roll " : "Count-in "} +
           (beats > 0 ? count(beats, "beat") : count(bars, "bar"));
}

MetronomeChange said(std::string text)
{
    return {.refusal = std::nullopt, .said = std::move(text)};
}

MetronomeChange refused(std::string why)
{
    return {.refusal = std::move(why), .said = {}};
}

} // namespace

MetronomeSetup MetronomeSetup::of(const core::Song& song)
{
    return {.metronome = song.metronome,
            .countIn = song.countIn,
            .playbackLeadIn = song.playbackLeadIn,
            .repeatPlaybackLeadIn = song.repeatPlaybackLeadIn,
            .repeatRecordingLeadIn = song.repeatRecordingLeadIn};
}

void MetronomeSetup::applyTo(core::Song& song) const
{
    song.metronome = metronome;
    song.countIn = countIn;
    song.playbackLeadIn = playbackLeadIn;
    song.repeatPlaybackLeadIn = repeatPlaybackLeadIn;
    song.repeatRecordingLeadIn = repeatRecordingLeadIn;
}

std::string_view metronomeLabel(Setting setting)
{
    switch (setting)
    {
    case Setting::Plays:
        return "Plays";
    case Setting::Port:
        return "Port";
    case Setting::Channel:
        return "Channel";
    case Setting::Downbeat:
        return "Downbeat";
    case Setting::Beat:
        return "Beat";
    case Setting::Length:
        return "Length";
    case Setting::Mode:
        return "Before";
    case Setting::CountIn:
        return "Count-in";
    case Setting::PreRoll:
        return "Pre-roll";
    case Setting::LoopLeadIn:
        return "Loop lead-in";
    }
    return {};
}

std::string_view metronomeAbout(Setting setting, Field field, bool playback)
{
    switch (setting)
    {
    case Setting::Plays:
        return "When the metronome clicks: off, while recording, or always";
    case Setting::Port:
        return "Where the click goes: Default for the default output, or an output by name";
    case Setting::Channel:
        return "The click's MIDI channel, 10 for General MIDI drums";
    case Setting::Downbeat:
        return field == Field::Value      ? "The note clicked on each bar's first beat"
               : field == Field::Velocity ? "How hard the first beat is clicked, 1 to 127"
                                          : "Plays the first beat's click, to hear it";
    case Setting::Beat:
        return field == Field::Value      ? "The note clicked on the other beats"
               : field == Field::Velocity ? "How hard the other beats are clicked, 1 to 127"
                                          : "Plays the other beats' click, to hear it";
    case Setting::Length:
        return "How long each click lasts, cut short where the next comes sooner";
    case Setting::Mode:
        return playback ? "Before playback: none, a count-in of clicks, or a pre-roll of the song"
                        : "Before recording: nothing, a count-in (clicks, the song silent), or a "
                          "pre-roll (the song)";
    case Setting::CountIn:
        return field == Field::Value ? "How long the count-in is, 1 to 99"
                                     : "Whether the count-in is counted in bars or beats";
    case Setting::PreRoll:
        return field == Field::Value ? "How much of the song a pre-roll plays, 1 to 99"
                                     : "Whether the pre-roll is counted in bars or beats";
    case Setting::LoopLeadIn:
        return playback ? "Use the playback lead-in for the first pass of a loop or every pass"
                        : "Use the recording lead-in before the first pass of a loop recording, "
                          "or before every pass";
    }
    return {};
}

std::vector<Field> metronomeFields(Setting setting)
{
    if (isClick(setting))
        return {Field::Value, Field::Velocity, Field::Test};
    if (hasUnit(setting))
        return {Field::Value, Field::Unit};
    return {Field::Value};
}

bool metronomeNumeric(Setting setting, Field field)
{
    return (field == Field::Value && setting != Setting::Plays && setting != Setting::Port &&
            setting != Setting::Mode && setting != Setting::LoopLeadIn) ||
           field == Field::Velocity;
}

std::string metronomeText(const MetronomeSetup& setup, Setting setting, Field field, bool playback)
{
    const auto& metronome = setup.metronome;
    const auto& countIn = playback ? setup.playbackLeadIn : setup.countIn;
    switch (setting)
    {
    case Setting::Plays:
        return whenWord(metronome.when);
    case Setting::Port:
        return portName(metronome.port);
    case Setting::Channel:
        return std::to_string(metronome.channel);
    case Setting::Downbeat:
    case Setting::Beat:
    {
        const bool down = setting == Setting::Downbeat;
        return field == Field::Value
                   ? core::pitchName(down ? metronome.downbeatNote : metronome.beatNote)
                   : std::to_string(down ? metronome.downbeatVelocity : metronome.beatVelocity);
    }
    case Setting::Length:
        return core::toString(metronome.length);
    case Setting::Mode:
        return modeWord(countIn.mode, playback);
    case Setting::CountIn:
        if (field == Field::Unit)
            return countIn.beats > 0 ? "Beats" : "Bars";
        return std::to_string(countIn.beats > 0 ? countIn.beats : countIn.bars);
    case Setting::PreRoll:
        if (field == Field::Unit)
            return countIn.preRollBeats > 0 ? "Beats" : "Bars";
        return std::to_string(countIn.preRollBeats > 0 ? countIn.preRollBeats
                                                       : countIn.preRollBars);
    case Setting::LoopLeadIn:
        return std::string{kLoopLeadInChoices[playback ? setup.repeatPlaybackLeadIn
                                                       : setup.repeatRecordingLeadIn]};
    }
    return {};
}

InspectorField metronomeEditField(const MetronomeSetup& setup, Setting setting, Field field,
                                  bool playback, const std::vector<std::string>& ports)
{
    const auto shown = metronomeText(setup, setting, field, playback);
    InspectorField result{.heading = std::string{metronomeLabel(setting)},
                          .value = shown,
                          .editable = true,
                          .editText = shown};
    if (field == Field::Unit)
    {
        result.choices = {"Bars", "Beats"};
    }
    else if (field == Field::Value && setting == Setting::Plays)
    {
        result.choices = {"Off", "While recording", "Always"};
    }
    else if (field == Field::Value && setting == Setting::Mode)
    {
        result.choices = {modeWord(CountInMode::None, playback), "Count-in", "Pre-roll"};
    }
    else if (setting == Setting::LoopLeadIn)
    {
        result.choices.assign(kLoopLeadInChoices.begin(), kLoopLeadInChoices.end());
    }
    else if (field == Field::Value && setting == Setting::Port)
    {
        // Narrowed by typing, as a track's port is.
        for (const auto& port : ports)
            result.choices.push_back(portName(port));
        result.narrowing = true;
    }
    return result;
}

std::vector<std::string> metronomePorts(const ViewHost& host)
{
    std::vector<std::string> result{""}; // the default
    if (const auto* table = host.portTable())
    {
        for (auto& name : table->offered(PortDirection::Output))
            result.push_back(std::move(name));
    }
    else
    {
        for (auto& name : host.outputPorts())
            result.push_back(std::move(name));
    }
    return result;
}

MetronomeChange setMetronome(MetronomeSetup& setup, Setting setting, Field field, bool playback,
                             const std::string& typed, const std::vector<std::string>& ports)
{
    auto& metronome = setup.metronome;
    auto& countIn = playback ? setup.playbackLeadIn : setup.countIn;
    const auto text = trimmed(typed);
    const auto word = lower(text);
    const auto startsWith = [&](std::string_view whole)
    { return !word.empty() && lower(std::string{whole}).starts_with(word); };
    switch (setting)
    {
    case Setting::Plays:
        if (startsWith("off"))
            metronome.when = When::Off;
        else if (startsWith("while recording") || startsWith("recording"))
            metronome.when = When::Recording;
        else if (startsWith("always"))
            metronome.when = When::Always;
        else
            return refused("The metronome plays off, while recording, or always");
        return said("Metronome " + whenText(metronome.when));
    case Setting::Port:
    {
        if (word.empty() || startsWith("default"))
        {
            metronome.port.clear();
        }
        else
        {
            // An enabled output by name, or else the start of one.
            auto match = std::ranges::find_if(ports, [&](const std::string& name)
                                              { return !name.empty() && lower(name) == word; });
            if (match == ports.end())
                match = std::ranges::find_if(
                    ports, [&](const std::string& name)
                    { return !name.empty() && lower(name).starts_with(word); });
            if (match == ports.end())
                return refused("No enabled output is called " + text);
            metronome.port = *match;
        }
        return said("Click port: " + portName(metronome.port));
    }
    case Setting::Channel:
    {
        const auto channel = number(text);
        if (!channel || *channel < 1 || *channel > 16)
            return refused("The channel is from 1 to 16");
        metronome.channel = *channel;
        return said("Click channel " + text);
    }
    case Setting::Downbeat:
    case Setting::Beat:
    {
        const bool down = setting == Setting::Downbeat;
        if (field == Field::Test)
            return {};
        if (field == Field::Value)
        {
            // A note by name, or its number.
            auto note = core::parsePitch(text);
            if (const auto n = number(text); !note && n && *n >= 0 && *n <= 127)
                note = static_cast<std::uint8_t>(*n);
            if (!note)
                return refused("A note by name (E5) or number (76)");
            (down ? metronome.downbeatNote : metronome.beatNote) = *note;
            return said(std::string{down ? "Downbeat " : "Beat "} + core::pitchName(*note));
        }
        const auto velocity = number(text);
        if (!velocity || *velocity < 1 || *velocity > 127)
            return refused("The velocity is from 1 to 127");
        (down ? metronome.downbeatVelocity : metronome.beatVelocity) =
            static_cast<std::uint8_t>(*velocity);
        return said(std::string{down ? "Downbeat velocity " : "Beat velocity "} + text);
    }
    case Setting::Length:
    {
        const auto length = core::parseNoteFraction(text);
        if (!length)
            return refused("A note length, as 1/32");
        metronome.length = *length;
        return said("Click length " + core::toString(*length));
    }
    case Setting::Mode:
        if (startsWith("nothing") || startsWith("none") || startsWith("off"))
            countIn.mode = CountInMode::None;
        else if (startsWith("count-in") || startsWith("countin"))
            countIn.mode = CountInMode::CountIn;
        else if (startsWith("pre-roll") || startsWith("preroll"))
            countIn.mode = CountInMode::PreRoll;
        else
            return refused("Choose none, a count-in or a pre-roll");
        return said(countInText(countIn));
    case Setting::LoopLeadIn:
    {
        const auto choice = std::ranges::find_if(kLoopLeadInChoices, startsWith);
        if (choice == kLoopLeadInChoices.end())
            return refused("Choose First pass or Every pass");
        (playback ? setup.repeatPlaybackLeadIn : setup.repeatRecordingLeadIn) =
            choice != kLoopLeadInChoices.begin();
        return said("Loop lead-in: " + std::string{*choice});
    }
    case Setting::CountIn:
    case Setting::PreRoll:
    {
        const bool preRoll = setting == Setting::PreRoll;
        auto& bars = preRoll ? countIn.preRollBars : countIn.bars;
        auto& beats = preRoll ? countIn.preRollBeats : countIn.beats;
        if (field == Field::Unit)
        {
            // In bars or beats, keeping the number.
            const bool toBeats = startsWith("beats");
            if (!toBeats && !startsWith("bars"))
                return refused("Bars or beats");
            if (toBeats && beats == 0)
                beats = bars;
            else if (!toBeats && beats > 0)
                bars = std::exchange(beats, 0);
        }
        else
        {
            const auto n = number(text);
            if (!n || *n < 1 || *n > 99)
                return refused("A number from 1 to 99");
            (beats > 0 ? beats : bars) = *n;
        }
        return said(lengthSaid(preRoll, countIn));
    }
    }
    return {};
}

MetronomeChange stepMetronome(MetronomeSetup& setup, Setting setting, Field field, bool playback,
                              int steps, const std::vector<std::string>& ports)
{
    auto& metronome = setup.metronome;
    auto& countIn = playback ? setup.playbackLeadIn : setup.countIn;
    const auto cycle = [&](int at, int size) { return ((at + steps) % size + size) % size; };
    const auto clamp = [&](int value, int low, int high)
    { return std::clamp(value + steps, low, high); };
    switch (setting)
    {
    case Setting::Plays:
        metronome.when = static_cast<When>(cycle(static_cast<int>(metronome.when), 3));
        return said("Metronome " + whenText(metronome.when));
    case Setting::Port:
    {
        if (ports.empty())
            return {};
        const auto at = std::ranges::find(ports, metronome.port);
        const int index = at == ports.end() ? 0 : static_cast<int>(at - ports.begin());
        metronome.port =
            ports[static_cast<std::size_t>(cycle(index, static_cast<int>(ports.size())))];
        return said("Click port: " + portName(metronome.port));
    }
    case Setting::Channel:
        metronome.channel = clamp(metronome.channel, 1, 16);
        return said("Click channel " + std::to_string(metronome.channel));
    case Setting::Downbeat:
    case Setting::Beat:
    {
        const bool down = setting == Setting::Downbeat;
        if (field == Field::Test)
            return {};
        if (field == Field::Value)
        {
            auto& note = down ? metronome.downbeatNote : metronome.beatNote;
            note = static_cast<std::uint8_t>(clamp(note, 0, 127));
            return said(std::string{down ? "Downbeat " : "Beat "} + core::pitchName(note));
        }
        auto& velocity = down ? metronome.downbeatVelocity : metronome.beatVelocity;
        velocity = static_cast<std::uint8_t>(clamp(velocity, 1, 127));
        return said(std::string{down ? "Downbeat velocity " : "Beat velocity "} +
                    std::to_string(velocity));
    }
    case Setting::Length:
    {
        const auto at = std::ranges::find(kLengths, metronome.length);
        const int index = at == kLengths.end() ? 1 : static_cast<int>(at - kLengths.begin());
        // Up makes it longer.
        metronome.length = kLengths[static_cast<std::size_t>(std::clamp(index + steps, 0, 4))];
        return said("Click length " + core::toString(metronome.length));
    }
    case Setting::Mode:
        countIn.mode = static_cast<CountInMode>(cycle(static_cast<int>(countIn.mode), 3));
        return said(countInText(countIn));
    case Setting::LoopLeadIn:
    {
        auto& repeat = playback ? setup.repeatPlaybackLeadIn : setup.repeatRecordingLeadIn;
        repeat = cycle(repeat, 2) != 0;
        return said("Loop lead-in: " + std::string{kLoopLeadInChoices[repeat]});
    }
    case Setting::CountIn:
    case Setting::PreRoll:
    {
        const bool preRoll = setting == Setting::PreRoll;
        auto& bars = preRoll ? countIn.preRollBars : countIn.bars;
        auto& beats = preRoll ? countIn.preRollBeats : countIn.beats;
        if (field == Field::Unit)
        {
            if (beats > 0)
                bars = std::exchange(beats, 0);
            else
                beats = bars;
        }
        else
        {
            auto& n = beats > 0 ? beats : bars;
            n = clamp(n, 1, 99);
        }
        return said(lengthSaid(preRoll, countIn));
    }
    }
    return {};
}

} // namespace modal::ui
