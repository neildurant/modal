// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/drum_map.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/metronome_view.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <string>
#include <utility>

namespace modal::ui
{

namespace
{

using Setting = MetronomeView::Setting;
using Field = MetronomeView::Field;
using When = core::MetronomeSettings::When;
using CountInMode = core::CountInSettings::Mode;

constexpr int kLabelWidth = 14;
constexpr int kValueWidth = 24; // room for a port's alias, and "While recording", and an arrow
constexpr int kNoteWidth = 6;   // a click's note, then its drum name, then its velocity
constexpr int kDrumWidth = 19;
constexpr int kVelocityWidth = 5; // a cell more than the digits for the cursor, as for others
constexpr int kVelocityLabel = 4; // Vel, before it
constexpr int kNumberWidth = 6;   // a count-in's or pre-roll's, then whether bars or beats
constexpr int kUnitWidth = 9;
constexpr int kLeadInColumn = 33;

std::string_view label(Setting setting)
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

std::string_view about(Setting setting, Field field, bool playback)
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

bool isClick(Setting setting)
{
    return setting == Setting::Downbeat || setting == Setting::Beat;
}

bool hasUnit(Setting setting)
{
    return setting == Setting::CountIn || setting == Setting::PreRoll;
}

// The fields of a row, left to right.
std::vector<Field> fieldsOf(Setting setting)
{
    if (isClick(setting))
        return {Field::Value, Field::Velocity, Field::Test};
    if (hasUnit(setting))
        return {Field::Value, Field::Unit};
    return {Field::Value};
}

// Whether a field is a number, or a length as 1/32, which a digit starts typing straight away.
bool numeric(Setting setting, Field field)
{
    return (field == Field::Value && setting != Setting::Plays && setting != Setting::Port &&
            setting != Setting::Mode && setting != Setting::LoopLeadIn) ||
           field == Field::Velocity;
}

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

} // namespace

MetronomeView::MetronomeView(core::Document& document, ViewHost& host)
    : document_(document)
    , host_(host)
{
}

std::vector<int> MetronomeView::topHeights(CellSize cell) const
{
    return {cell.height, inspectorHeight(cell)};
}

void MetronomeView::resize(const WindowLayout& layout, int width, CellSize cell)
{
    layout_ = layout;
    width_ = width;
    cell_ = cell;
}

void MetronomeView::showSong()
{
    songCursor_ = {};
    editor_.close();
}

const core::MeterMap& MetronomeView::cursorMeter() const
{
    return songCursor_.track ? document_.song().meter(*songCursor_.track)
                             : document_.song().meter();
}

std::string MetronomeView::position(core::Tick tick) const
{
    return positionText(cursorMeter(), tick);
}

core::EditPlace MetronomeView::place() const
{
    return {.track = songCursor_.track, .tick = songCursor_.tick};
}

void MetronomeView::restore(const core::EditPlace& place)
{
    songCursor_.track = place.track;
    songCursor_.tick = place.tick;
}

std::vector<std::string> MetronomeView::ports() const
{
    std::vector<std::string> result{""}; // the default
    if (const auto* table = host_.portTable())
    {
        for (auto& name : table->offered(PortDirection::Output))
            result.push_back(std::move(name));
    }
    else
    {
        for (auto& name : host_.outputPorts())
            result.push_back(std::move(name));
    }
    return result;
}

std::string MetronomeView::text(Setting setting, Field field, bool playback) const
{
    const auto& song = document_.song();
    const auto& metronome = song.metronome;
    const auto& countIn = playback ? song.playbackLeadIn : song.countIn;
    switch (setting)
    {
    case Setting::Plays:
        return whenWord(metronome.when);
    case Setting::Port:
        return metronome.port.empty() ? "Default" : metronome.port;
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
        return std::string{
            kLoopLeadInChoices[playback ? song.repeatPlaybackLeadIn : song.repeatRecordingLeadIn]};
    }
    return {};
}

InspectorField MetronomeView::editField(Setting setting, Field field, bool playback) const
{
    const auto shown = text(setting, field, playback);
    InspectorField result{.heading = std::string{label(setting)},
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
        for (const auto& port : ports())
            result.choices.push_back(port.empty() ? "Default" : port);
        result.narrowing = true;
    }
    return result;
}

bool MetronomeView::startEditing()
{
    if (field_ == Field::Test)
    {
        host_.auditionClick(setting() == Setting::Downbeat);
        return false;
    }
    if (!editor_.open({.kind = "Metronome", .fields = {editField(setting(), field_, playback_)}}))
        return false;
    host_.startTyping();
    return true;
}

void MetronomeView::change(const std::string& what, const core::Song& changed)
{
    const std::string message =
        setting() >= Setting::Mode && playback_ ? "Before playback: " + what : what;
    const auto& now = document_.song();
    if (changed.metronome == now.metronome && changed.countIn == now.countIn &&
        changed.playbackLeadIn == now.playbackLeadIn &&
        changed.repeatPlaybackLeadIn == now.repeatPlaybackLeadIn &&
        changed.repeatRecordingLeadIn == now.repeatRecordingLeadIn)
    {
        host_.setMessage(message, MessageKind::Information);
        return;
    }
    document_.edit(message, place(),
                   [&](core::Song& song)
                   {
                       song.metronome = changed.metronome;
                       song.countIn = changed.countIn;
                       song.playbackLeadIn = changed.playbackLeadIn;
                       song.repeatPlaybackLeadIn = changed.repeatPlaybackLeadIn;
                       song.repeatRecordingLeadIn = changed.repeatRecordingLeadIn;
                   });
    host_.setMessage(message, MessageKind::Information);
    // Changing a click's sound plays it, to hear what it's become.
    if (isClick(setting()))
        host_.auditionClick(setting() == Setting::Downbeat);
}

std::optional<std::string> MetronomeView::set(const std::string& typed)
{
    auto song = document_.underlying();
    auto& metronome = song.metronome;
    auto& countIn = playback_ ? song.playbackLeadIn : song.countIn;
    const auto text = trimmed(typed);
    const auto word = lower(text);
    const auto startsWith = [&](std::string_view whole)
    { return !word.empty() && lower(std::string{whole}).starts_with(word); };
    switch (setting())
    {
    case Setting::Plays:
        if (startsWith("off"))
            metronome.when = When::Off;
        else if (startsWith("while recording") || startsWith("recording"))
            metronome.when = When::Recording;
        else if (startsWith("always"))
            metronome.when = When::Always;
        else
            return "The metronome plays off, while recording, or always";
        change("Metronome " + whenText(metronome.when), song);
        return std::nullopt;
    case Setting::Port:
    {
        if (word.empty() || startsWith("default"))
        {
            metronome.port.clear();
        }
        else
        {
            // An enabled output by name, or else the start of one.
            const auto all = ports();
            auto match = std::ranges::find_if(all, [&](const std::string& name)
                                              { return !name.empty() && lower(name) == word; });
            if (match == all.end())
                match = std::ranges::find_if(
                    all, [&](const std::string& name)
                    { return !name.empty() && lower(name).starts_with(word); });
            if (match == all.end())
                return "No enabled output is called " + text;
            metronome.port = *match;
        }
        change("Click port: " + (metronome.port.empty() ? "Default" : metronome.port), song);
        return std::nullopt;
    }
    case Setting::Channel:
    {
        const auto channel = number(text);
        if (!channel || *channel < 1 || *channel > 16)
            return "The channel is from 1 to 16";
        metronome.channel = *channel;
        change("Click channel " + text, song);
        return std::nullopt;
    }
    case Setting::Downbeat:
    case Setting::Beat:
    {
        const bool down = setting() == Setting::Downbeat;
        if (field_ == Field::Value)
        {
            // A note by name, or its number.
            auto note = core::parsePitch(text);
            if (const auto n = number(text); !note && n && *n >= 0 && *n <= 127)
                note = static_cast<std::uint8_t>(*n);
            if (!note)
                return "A note by name (E5) or number (76)";
            (down ? metronome.downbeatNote : metronome.beatNote) = *note;
            change(std::string{down ? "Downbeat " : "Beat "} + core::pitchName(*note), song);
        }
        else
        {
            const auto velocity = number(text);
            if (!velocity || *velocity < 1 || *velocity > 127)
                return "The velocity is from 1 to 127";
            (down ? metronome.downbeatVelocity : metronome.beatVelocity) =
                static_cast<std::uint8_t>(*velocity);
            change(std::string{down ? "Downbeat velocity " : "Beat velocity "} + text, song);
        }
        return std::nullopt;
    }
    case Setting::Length:
    {
        const auto length = core::parseNoteFraction(text);
        if (!length)
            return "A note length, as 1/32";
        metronome.length = *length;
        change("Click length " + core::toString(*length), song);
        return std::nullopt;
    }
    case Setting::Mode:
        if (startsWith("nothing") || startsWith("none") || startsWith("off"))
            countIn.mode = CountInMode::None;
        else if (startsWith("count-in") || startsWith("countin"))
            countIn.mode = CountInMode::CountIn;
        else if (startsWith("pre-roll") || startsWith("preroll"))
            countIn.mode = CountInMode::PreRoll;
        else
            return "Choose none, a count-in or a pre-roll";
        change(countInText(countIn), song);
        return std::nullopt;
    case Setting::LoopLeadIn:
    {
        const auto choice = std::ranges::find_if(kLoopLeadInChoices, startsWith);
        if (choice == kLoopLeadInChoices.end())
            return "Choose First pass or Every pass";
        (playback_ ? song.repeatPlaybackLeadIn : song.repeatRecordingLeadIn) =
            choice != kLoopLeadInChoices.begin();
        change("Loop lead-in: " + std::string{*choice}, song);
        return std::nullopt;
    }
    case Setting::CountIn:
    case Setting::PreRoll:
    {
        const bool preRoll = setting() == Setting::PreRoll;
        auto& bars = preRoll ? countIn.preRollBars : countIn.bars;
        auto& beats = preRoll ? countIn.preRollBeats : countIn.beats;
        if (field_ == Field::Unit)
        {
            // In bars or beats, keeping the number.
            const bool toBeats = startsWith("beats");
            if (!toBeats && !startsWith("bars"))
                return "Bars or beats";
            if (toBeats && beats == 0)
                beats = bars;
            else if (!toBeats && beats > 0)
                bars = std::exchange(beats, 0);
        }
        else
        {
            const auto n = number(text);
            if (!n || *n < 1 || *n > 99)
                return "A number from 1 to 99";
            (beats > 0 ? beats : bars) = *n;
        }
        change(std::string{preRoll ? "Pre-roll " : "Count-in "} +
                   (beats > 0 ? count(beats, "beat") : count(bars, "bar")),
               song);
        return std::nullopt;
    }
    }
    return std::nullopt;
}

std::optional<std::string> MetronomeView::step(int steps)
{
    auto song = document_.underlying();
    auto& metronome = song.metronome;
    auto& countIn = playback_ ? song.playbackLeadIn : song.countIn;
    const auto cycle = [&](int at, int size) { return ((at + steps) % size + size) % size; };
    const auto clamp = [&](int value, int low, int high)
    { return std::clamp(value + steps, low, high); };
    switch (setting())
    {
    case Setting::Plays:
        metronome.when = static_cast<When>(cycle(static_cast<int>(metronome.when), 3));
        change("Metronome " + whenText(metronome.when), song);
        break;
    case Setting::Port:
    {
        const auto all = ports();
        const auto at = std::ranges::find(all, metronome.port);
        const int index = at == all.end() ? 0 : static_cast<int>(at - all.begin());
        metronome.port = all[static_cast<std::size_t>(cycle(index, static_cast<int>(all.size())))];
        change("Click port: " + (metronome.port.empty() ? "Default" : metronome.port), song);
        break;
    }
    case Setting::Channel:
        metronome.channel = clamp(metronome.channel, 1, 16);
        change("Click channel " + std::to_string(metronome.channel), song);
        break;
    case Setting::Downbeat:
    case Setting::Beat:
    {
        const bool down = setting() == Setting::Downbeat;
        if (field_ == Field::Test)
            break;
        if (field_ == Field::Value)
        {
            auto& note = down ? metronome.downbeatNote : metronome.beatNote;
            note = static_cast<std::uint8_t>(clamp(note, 0, 127));
            change(std::string{down ? "Downbeat " : "Beat "} + core::pitchName(note), song);
        }
        else
        {
            auto& velocity = down ? metronome.downbeatVelocity : metronome.beatVelocity;
            velocity = static_cast<std::uint8_t>(clamp(velocity, 1, 127));
            change(std::string{down ? "Downbeat velocity " : "Beat velocity "} +
                       std::to_string(velocity),
                   song);
        }
        break;
    }
    case Setting::Length:
    {
        const auto at = std::ranges::find(kLengths, metronome.length);
        const int index = at == kLengths.end() ? 1 : static_cast<int>(at - kLengths.begin());
        // Up makes it longer.
        metronome.length = kLengths[static_cast<std::size_t>(std::clamp(index + steps, 0, 4))];
        change("Click length " + core::toString(metronome.length), song);
        break;
    }
    case Setting::Mode:
        countIn.mode = static_cast<CountInMode>(cycle(static_cast<int>(countIn.mode), 3));
        change(countInText(countIn), song);
        break;
    case Setting::LoopLeadIn:
    {
        auto& repeat = playback_ ? song.repeatPlaybackLeadIn : song.repeatRecordingLeadIn;
        repeat = cycle(repeat, 2) != 0;
        change("Loop lead-in: " + std::string{kLoopLeadInChoices[repeat]}, song);
        break;
    }
    case Setting::CountIn:
    case Setting::PreRoll:
    {
        const bool preRoll = setting() == Setting::PreRoll;
        auto& bars = preRoll ? countIn.preRollBars : countIn.bars;
        auto& beats = preRoll ? countIn.preRollBeats : countIn.beats;
        if (field_ == Field::Unit)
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
        change(std::string{preRoll ? "Pre-roll " : "Count-in "} +
                   (beats > 0 ? count(beats, "beat") : count(bars, "bar")),
               song);
        break;
    }
    }
    return std::nullopt;
}

std::optional<bool> MetronomeView::run(std::string_view command, int count)
{
    const auto n = static_cast<std::size_t>(std::max(count, 1));
    const auto last = kSettings.size() - 1;
    // Keeping the field where the row has it, as from one click to the other.
    const auto settle = [&]
    {
        if (const auto all = fieldsOf(setting()); std::ranges::find(all, field_) == all.end())
            field_ = Field::Value;
    };
    const auto fields = fieldsOf(setting());
    const auto at = static_cast<std::size_t>(std::ranges::find(fields, field_) - fields.begin());
    if (command == "cursor-down")
    {
        row_ = std::min(row_ + n, last);
        settle();
    }
    else if (command == "cursor-up")
    {
        row_ -= std::min(row_, n);
        settle();
    }
    else if (command == "cursor-left" || command == "cursor-right")
    {
        const bool leadIn = setting() >= Setting::Mode;
        const auto index = leadIn && !playback_ ? at + fields.size() : at;
        const auto right = (leadIn ? 2 : 1) * fields.size() - 1;
        const auto next =
            command == "cursor-left" ? index - std::min(index, n) : std::min(index + n, right);
        field_ = fields[next % fields.size()];
        if (leadIn)
            playback_ = next < fields.size();
    }
    else if (command == "cursor-first")
    {
        field_ = Field::Value;
    }
    else if (command == "cursor-last")
    {
        field_ = fields.back();
    }
    else if (command == "go-first")
    {
        row_ = 0;
        settle();
    }
    else if (command == "go-last")
    {
        row_ = last;
        settle();
    }
    else if (command == "field-edit" || command == "inspector-edit")
    {
        startEditing();
    }
    else
    {
        return std::nullopt;
    }
    return true;
}

bool MetronomeView::operate(std::string_view, std::string_view, int)
{
    host_.refuse("There's nothing on the metronome page to operate on");
    return false;
}

std::optional<std::string> MetronomeView::typingHint() const
{
    if (!editor_.active())
        return std::nullopt;
    if (const auto* list = editor_.list())
        return std::string{list->narrowing() ? "Type to narrow the list; " : ""} +
               "Up and Down choose, Enter takes it, Escape leaves it";
    return std::string{about(setting(), field_, playback_)} +
           "; Up and Down step it, Enter sets it";
}

void MetronomeView::type(char32_t character)
{
    editor_.type(character);
}

bool MetronomeView::typeToEdit(char32_t digit)
{
    if (!numeric(setting(), field_) || !startEditing())
        return false;
    editor_.type(digit);
    return true;
}

std::optional<bool> MetronomeView::runTyping(std::string_view command)
{
    return editor_.run(
        command, host_,
        {
            .inspection =
                [this]
            {
                return Inspection{.kind = "Metronome",
                                  .fields = {editField(setting(), field_, playback_)}};
            },
            .set = [this](const std::string&, const std::string& typed) { return set(typed); },
            .step = [this](const std::string&, int steps) { return step(steps); },
        });
}

Inspection MetronomeView::inspection() const
{
    const auto kind = setting() < Setting::Mode ? "Metronome"
                      : playback_               ? "Before playback"
                                                : "Before recording";
    Inspection result{.kind = kind, .fields = {}};
    result.fields.push_back({"About", std::string{about(setting(), field_, playback_)}});
    if (setting() == Setting::Port)
    {
        const auto* table = host_.portTable();
        const auto& port = document_.song().metronome.port;
        if (table != nullptr && !table->resolve(PortDirection::Output, port).port)
        {
            InspectorField nowhere{port.empty() ? "No default output" : "Port not usable",
                                   port.empty() ? "Choose one in the Ports view (gm)"
                                                : "Enable it in the Ports view (gm)"};
            nowhere.warning = true;
            result.fields.push_back(std::move(nowhere));
        }
    }
    return result;
}

void MetronomeView::addRegions(Frame& frame) const
{
    Region page{.bounds = layout_.main,
                .background = Role::Background,
                .text = {},
                .under = {},
                .over = {}};
    const Style plain{Role::Text, Role::Background, kPlain};
    const Style dim{Role::Dim, Role::Background, kPlain};
    const Style cursor{Role::CursorText, Role::Cursor, kPlain};
    int y = 0;
    const auto heading = [&](std::u32string text, int shift = 0)
    {
        page.text.push_back(
            {cell_.width + shift, y, std::move(text), {Role::Accent, Role::Background, kBold}});
    };
    // A field, padded to its width, the cursor's highlighted, or being edited in place; one with
    // choices shows an arrow at its right, and the Test button is a button.
    Rect listAt{};
    const auto field =
        [&](Setting setting, Field which, int x, int width, bool alignRight, bool playback = false)
    {
        const bool here = setting == this->setting() && which == field_ &&
                          (setting < Setting::Mode || playback == playback_);
        const auto edited = editField(setting, which, playback);
        if (here && editor_.active())
        {
            inspectorValue(page, edited, {}, x, y, width, cell_, &editor_, alignRight, &listAt);
            return;
        }
        if (which == Field::Test)
        {
            // A chip, short of the row's top and bottom, so the two buttons don't run together.
            Style button = here ? cursor : Style{Role::Text, Role::Panel, kPlain};
            button.attributes |= kInset;
            page.text.push_back({x, y, U" Test ", button});
            return;
        }
        const bool listed = !edited.choices.empty();
        const int room = listed ? width - 2 : width;
        auto shown = decodeUtf8(edited.value);
        if (shown.size() > static_cast<std::size_t>(room))
        {
            shown.resize(static_cast<std::size_t>(room - 1));
            shown += U'…';
        }
        const auto padding = static_cast<std::size_t>(room) - shown.size();
        if (alignRight)
            shown.insert(0, padding, U' ');
        else
            shown.append(padding, U' ');
        if (listed)
            shown += std::u32string{U' ', ChoiceList::kArrow};
        if (!here)
            addField(page, x, y, width, cell_); // typed into or chosen, so shown as a field
        Style style = plain;
        if (setting == Setting::Port)
        {
            const auto* table = host_.portTable();
            if (table != nullptr &&
                !table->resolve(PortDirection::Output, document_.song().metronome.port).port)
                style.foreground = Role::Warning;
        }
        page.text.push_back({x, y, std::move(shown), here ? cursor : style});
    };
    const auto& song = document_.song();
    const int valueX = (1 + kLabelWidth) * cell_.width;
    const int recordingX = kLeadInColumn * cell_.width;
    // At narrow custom window sizes the active group stays fully on the left.
    const bool both = width_ >= recordingX + valueX + (kNumberWidth + kUnitWidth) * cell_.width;
    const auto leadInRow = [&](Setting setting, bool playback, int shift)
    {
        page.text.push_back({shift + 2 * cell_.width, y, decodeUtf8(label(setting)), dim});
        if (hasUnit(setting))
        {
            field(setting, Field::Value, shift + valueX, kNumberWidth - 1, true, playback);
            field(setting, Field::Unit, shift + valueX + kNumberWidth * cell_.width, kUnitWidth - 1,
                  false, playback);
        }
        else
        {
            field(setting, Field::Value, shift + valueX, kNumberWidth + kUnitWidth - 1, false,
                  playback);
        }
    };
    // Spread out where there's room (decided 12 November 2026, after use): a blank row between
    // the groups of settings, when it plays, where and what, then how recording starts and how
    // long; and half a row between rows. Where there isn't, the half rows go, then the blank ones.
    const auto startsGroup = [](Setting setting)
    {
        return setting == Setting::Port || setting == Setting::Downbeat ||
               setting == Setting::CountIn;
    };
    const auto heightWith = [&](int spread)
    {
        int height = 0;
        for (const auto setting : kSettings)
        {
            if (setting == Setting::Plays || setting == Setting::Mode)
                height += 2 * cell_.height; // a heading
            if (setting == Setting::Mode)
                height += 2 * cell_.height;
            if (spread >= 1 && startsGroup(setting))
                height += cell_.height;
            height += cell_.height + (spread >= 2 ? cell_.height / 2 : 0);
        }
        return height;
    };
    int spread = 2;
    while (spread > 0 && heightWith(spread) > layout_.main.height)
        --spread;
    for (std::size_t i = 0; i < kSettings.size(); ++i)
    {
        const auto setting = kSettings[i];
        if (setting == Setting::Plays)
        {
            heading(U"Metronome");
            y += 2 * cell_.height;
        }
        if (setting == Setting::Mode)
        {
            y += 2 * cell_.height; // two blank lines between the halves
            if (both || playback_)
                heading(U"Before playback");
            if (both || !playback_)
                heading(U"Before recording", both ? recordingX : 0);
            y += 2 * cell_.height;
        }
        if (spread >= 1 && startsGroup(setting))
            y += cell_.height;
        if (setting >= Setting::Mode)
        {
            if (both || playback_)
                leadInRow(setting, true, 0);
            if (both || !playback_)
                leadInRow(setting, false, both ? recordingX : 0);
            y += cell_.height + (spread >= 2 ? cell_.height / 2 : 0);
            continue;
        }
        page.text.push_back({2 * cell_.width, y, decodeUtf8(label(setting)), dim});
        if (isClick(setting))
        {
            const bool down = setting == Setting::Downbeat;
            field(setting, Field::Value, valueX, kNoteWidth - 1, false);
            const auto note = down ? song.metronome.downbeatNote : song.metronome.beatNote;
            page.text.push_back({valueX + kNoteWidth * cell_.width, y,
                                 decodeUtf8(core::generalMidiDrumName(note)), dim});
            const int labelX = valueX + (kNoteWidth + kDrumWidth) * cell_.width;
            page.text.push_back({labelX, y, U"Vel", dim});
            const int velocityX = labelX + kVelocityLabel * cell_.width;
            field(setting, Field::Velocity, velocityX, kVelocityWidth - 1, true);
            field(setting, Field::Test, velocityX + kVelocityWidth * cell_.width, 6, false);
        }
        else
        {
            // The channel's box as wide as the notes' below it, so the column's boxes line up,
            // the number on the right of it as numbers are (decided 12 November 2026).
            const int width = setting == Setting::Channel  ? kNoteWidth - 1
                              : setting == Setting::Length ? 6
                                                           : kValueWidth - 1;
            field(setting, Field::Value, valueX, width, setting == Setting::Channel);
        }
        y += cell_.height + (spread >= 2 ? cell_.height / 2 : 0);
    }
    frame.push_back(std::move(page));
    addChoiceList(frame, &editor_, listAt, layout_.main, cell_);
    if (layout_.top.size() < 2)
    {
        return;
    }
    // What clicks and the lead-in when starting either transport.
    std::vector<BarPair> left{{"Metronome", {}}};
    std::vector<BarPair> right{{"Plays:", whenText(song.metronome.when)},
                               {"Before playback:", countInText(song.playbackLeadIn)},
                               {"Before recording:", countInText(song.countIn)}};
    frame.push_back(labelledBar(left, right, layout_.top[0], width_, cell_));
    frame.push_back(inspectorRegion(inspection(), layout_.top[1], width_, cell_, 9, nullptr));
}

} // namespace modal::ui
