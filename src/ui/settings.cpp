// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/ui/keymap.hpp>
#include <modal/ui/settings.hpp>
#include <modal/ui/themes.hpp>

#include <algorithm>
#include <cassert>
#include <charconv>
#include <cmath>
#include <optional>
#include <system_error>

namespace modal::ui
{

namespace
{

std::string numberText(double value)
{
    char text[32];
    const auto result = std::to_chars(std::begin(text), std::end(text), value);
    return {std::begin(text), result.ptr};
}

template <typename T>
std::optional<T> parse(std::string_view text)
{
    T value{};
    const auto* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, value);
    if (result.ec != std::errc{} || result.ptr != end)
    {
        return std::nullopt;
    }
    return value;
}

Setting setting(std::string_view name, std::string_view description, SettingValue value,
                double minimum = 0, double maximum = 0)
{
    return {name, description, value, value, minimum, maximum};
}

} // namespace

std::string formatValue(const SettingValue& value)
{
    if (const auto* integer = std::get_if<std::int64_t>(&value))
    {
        return std::to_string(*integer);
    }
    if (const auto* real = std::get_if<double>(&value))
    {
        return numberText(*real);
    }
    if (const auto* cells = std::get_if<CellCount>(&value))
    {
        return std::to_string(cells->columns) + "x" + std::to_string(cells->rows);
    }
    if (const auto* on = std::get_if<bool>(&value))
    {
        return *on ? "on" : "off";
    }
    return std::get<std::string>(value);
}

Settings::Settings()
    : settings_{
          setting("theme",
                  "The colour theme: themes/NAME, or a base16 scheme themes/NAME.yaml, in the "
                  "config directory, or a built-in theme: darker, dark, light or a base16 scheme",
                  std::string{kDefaultTheme}),
          setting("font",
                  "A TrueType or OpenType font file for the grid, or empty for the "
                  "built-in JetBrains Mono",
                  std::string{}),
          setting("fontsize", "The font's size in points, before the display's scaling", 12.0, 4,
                  72),
          setting("backups",
                  "How many earlier versions of each song file saving keeps, in the state "
                  "directory (, f b lists them); 0 keeps none",
                  std::int64_t{5}, 0, 100),
          setting("recentsongs",
                  "How many song files opened or saved the recent list (, f r) keeps; 0 keeps none",
                  std::int64_t{12}, 0, 100),
          setting("showtabline",
                  "When to show the open-song strip: auto with several songs, always, or off",
                  std::string{"auto"}),
          setting("songfolder",
                  "The folder songs are usually kept in, where the file picker starts for a new "
                  "song and which Places offers as Songs; empty for the home folder",
                  std::string{}),
          setting("minsize", "The smallest the window can be made, in cells", CellCount{120, 30},
                  20, 1000),
          setting("timeoutlen",
                  "How long to wait, in milliseconds, after keys that are a binding and also "
                  "start a longer one, before running the shorter",
                  kDefaultTimeout, 0, 10000),
          setting("leader",
                  "The leader key, which <leader> stands for in key bindings: one key, such as , "
                  "or <Space>",
                  std::string{","}),
          setting("hints",
                  "Whether the hint menu shows, after a pause, the keys that can follow those "
                  "typed",
                  true),
          setting("palettelines",
                  "How many matches the command palette (Ctrl-p) shows below what's typed",
                  std::int64_t{10}, 3, 40),
          setting("hintdelay",
                  "How long to wait, in milliseconds, after keys that start longer bindings, "
                  "before the hint menu shows what can follow",
                  std::int64_t{400}, 0, 10000),
          setting("timingunit",
                  "The note inspector's coarse timing unit: grid, or a note fraction such as 1/16",
                  std::string{"grid"}),
          setting("chordwindow",
                  "How far apart, in milliseconds, events can start and still be one chord, "
                  "as a chord's notes played a little apart are",
                  std::int64_t{30}, 0, 1000),
          setting("gridadvance",
                  "Whether O in the piano roll moves the cursor on by the grid step (on) or by "
                  "the note's length (off)",
                  false),
          setting("audition",
                  "Whether the piano roll plays a note as the cursor lands on it, and as one is "
                  "added or moved to a new pitch",
                  true),
          setting("nudge",
                  "How far, in milliseconds, a nudge moves a note in the piano roll, or "
                  "lengthens or shortens it",
                  std::int64_t{5}, 1, 1000),
          setting("humanizetime",
                  "How far, in milliseconds, ~ moves a note in time at most, either way",
                  std::int64_t{10}, 0, 1000),
          setting("humanizevel", "How far ~ changes a note's velocity at most, either way",
                  std::int64_t{8}, 0, 127),
          setting("velclip",
                  "How velocity changes keep within their limits: soft, easing off near them, "
                  "or hard, clipping",
                  std::string{"soft"}),
          setting("quantizepedal",
                  "What q does with the pedalling of the notes it quantises: follow, moving it "
                  "with them; keep, leaving it where it is; or ask",
                  std::string{"follow"}),
          setting("velfloor", "The lowest velocity a change makes a note", std::int64_t{1}, 1, 127),
          setting("pedallift",
                  "When the pedalling tools lift the sustain pedal, in milliseconds from a "
                  "change: negative before it, positive held into it",
                  std::int64_t{-10}, -1000, 1000),
          setting("pedaldown",
                  "When the pedalling tools press the sustain pedal again, in milliseconds from "
                  "a change, after the lift",
                  std::int64_t{60}, -1000, 1000),
          setting("undolevels", "How many changes can be undone",
                  std::int64_t{core::Document::kDefaultUndoLevels}, 0, 100000),
          setting("ownports",
                  "How many MIDI output ports of its own Modal makes, for other programs to "
                  "connect to (where the system lets it: Linux, not Windows)",
                  std::int64_t{1}, 0, 16),
          setting("ownportname", "The name of Modal's own ports; several are numbered after it",
                  std::string{"Modal"}),
          setting("importch10asdrums",
                  "Whether tracks on channel 10 of an imported MIDI file are made percussion "
                  "tracks; nothing else goes by the channel",
                  true),
          setting("thru", "Send MIDI input through to armed tracks with Thru enabled", true),
          setting("quantizemarks",
                  "Whether the piano roll marks where a note of a track quantised as it plays "
                  "will be heard, when that's far from where it's stored",
                  true),
          setting("sustaintails",
                  "Whether the piano roll draws a tail after each note the sustain pedal holds "
                  "past its end, to where the pedal lifts",
                  true),
          setting("sustaintint",
                  "Whether the piano roll tints its notes faintly wherever the sustain pedal is "
                  "down",
                  false),
          setting("ownmeter",
                  "Whether the arrangement tints a track's bars where it has a meter of its own, "
                  "rather than following the song's",
                  true),
          setting("notenames", "Whether wide piano-roll notes show their names", true),
          setting("scalerows",
                  "Whether the piano roll tints the rows in the key's scale, its tonic's more, "
                  "rather than shading the black keys'",
                  false),
          setting("ghosts", "Whether the piano roll shows the ghosts chosen for each track", true),
          setting("ghostdrums",
                  "The most drums shown in the band percussion ghosts have in the piano roll, "
                  "those played most first",
                  std::int64_t{6}, 1, 24),
          setting("chordnames",
                  "Whether the piano roll's and arrangement's rulers name the chords of the "
                  "cursor's track",
                  false),
          setting("rewind",
                  "Whether the play-from marker, which Space plays from, stays put when "
                  "playback stops (on), or moves to where it stopped (off)",
                  true),
      }
{
}

const Setting* Settings::find(std::string_view name) const
{
    const auto it = std::ranges::find(settings_, name, &Setting::name);
    return it != settings_.end() ? &*it : nullptr;
}

Setting* Settings::findSetting(std::string_view name)
{
    const auto it = std::ranges::find(settings_, name, &Setting::name);
    return it != settings_.end() ? &*it : nullptr;
}

std::string Settings::set(std::string_view name, std::string_view text)
{
    Setting* setting = findSetting(name);
    if (setting == nullptr)
    {
        return "unknown setting \"" + std::string{name} + "\"";
    }
    if (name == "timingunit" && text != "grid")
    {
        const auto fraction = core::parseNoteFraction(text);
        if (!fraction || *fraction < core::NoteFraction{1, 128} ||
            *fraction > core::NoteFraction{8, 1})
            return "timingunit must be grid or a note fraction from 1/128 to 8/1";
    }
    if (name == "showtabline" && text != "auto" && text != "always" && text != "off")
        return "showtabline must be auto, always or off";
    const std::string range = numberText(setting->minimum) + " to " + numberText(setting->maximum);
    const auto inRange = [&](double value)
    { return value >= setting->minimum && value <= setting->maximum; };

    if (std::holds_alternative<std::int64_t>(setting->value))
    {
        const auto value = parse<std::int64_t>(text);
        if (!value || !inRange(static_cast<double>(*value)))
        {
            return std::string{name} + " must be a whole number from " + range;
        }
        setting->value = *value;
    }
    else if (std::holds_alternative<double>(setting->value))
    {
        const auto value = parse<double>(text);
        if (!value || !std::isfinite(*value) || !inRange(*value))
        {
            return std::string{name} + " must be a number from " + range;
        }
        setting->value = *value;
    }
    else if (std::holds_alternative<CellCount>(setting->value))
    {
        const auto x = text.find('x');
        const auto columns = parse<int>(text.substr(0, x));
        const auto rows =
            x == std::string_view::npos ? std::nullopt : parse<int>(text.substr(x + 1));
        if (!columns || !rows || !inRange(*columns) || !inRange(*rows))
        {
            return std::string{name} + " must be columns x rows, such as 80x24, each from " + range;
        }
        setting->value = CellCount{*columns, *rows};
    }
    else if (std::holds_alternative<bool>(setting->value))
    {
        if (text != "on" && text != "off")
        {
            return std::string{name} + " must be on or off";
        }
        setting->value = text == "on";
    }
    else
    {
        setting->value = std::string{text};
    }
    return {};
}

std::string Settings::setFlag(std::string_view word)
{
    const bool toggle = word.ends_with('!');
    auto name = word.substr(0, word.size() - (toggle ? 1 : 0));
    const bool off = !toggle && findSetting(name) == nullptr && name.starts_with("no");
    name.remove_prefix(off ? 2 : 0);
    Setting* setting = findSetting(name);
    if (setting == nullptr)
    {
        return "unknown setting \"" + std::string{name} + "\"";
    }
    auto* on = std::get_if<bool>(&setting->value);
    if (on == nullptr)
    {
        return "set needs NAME=VALUE, not " + std::string{word};
    }
    *on = toggle ? !*on : !off;
    return {};
}

std::int64_t Settings::integer(std::string_view name) const
{
    assert(find(name) != nullptr);
    return std::get<std::int64_t>(find(name)->value);
}

double Settings::number(std::string_view name) const
{
    assert(find(name) != nullptr);
    return std::get<double>(find(name)->value);
}

const std::string& Settings::text(std::string_view name) const
{
    assert(find(name) != nullptr);
    return std::get<std::string>(find(name)->value);
}

CellCount Settings::cells(std::string_view name) const
{
    assert(find(name) != nullptr);
    return std::get<CellCount>(find(name)->value);
}

std::vector<std::string> ownPortNames(const Settings& settings)
{
    const auto count = settings.integer("ownports");
    const auto& name = settings.text("ownportname");
    std::vector<std::string> names;
    for (std::int64_t i = 1; i <= count && !name.empty(); ++i)
    {
        names.push_back(count == 1 ? name : name + " " + std::to_string(i));
    }
    return names;
}

bool Settings::flag(std::string_view name) const
{
    assert(find(name) != nullptr);
    return std::get<bool>(find(name)->value);
}

} // namespace modal::ui
