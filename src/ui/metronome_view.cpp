// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/drum_map.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/metronome_setup.hpp>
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

constexpr int kLabelWidth = 14;
constexpr int kValueWidth = 24; // room for a port's alias, and "While recording", and an arrow
constexpr int kNoteWidth = 6;   // a click's note, then its drum name, then its velocity
constexpr int kDrumWidth = 19;
constexpr int kVelocityWidth = 5; // a cell more than the digits for the cursor, as for others
constexpr int kVelocityLabel = 4; // Vel, before it
constexpr int kNumberWidth = 6;   // a count-in's or pre-roll's, then whether bars or beats
constexpr int kUnitWidth = 9;
constexpr int kLeadInColumn = 33;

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
    return metronomeText(MetronomeSetup::of(document_.song()), setting, field, playback);
}

InspectorField MetronomeView::editField(Setting setting, Field field, bool playback) const
{
    return metronomeEditField(MetronomeSetup::of(document_.song()), setting, field, playback,
                              ports());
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

std::optional<std::string> MetronomeView::change(const MetronomeChange& changed,
                                                 const MetronomeSetup& setup)
{
    if (changed.refusal)
        return changed.refusal;
    if (changed.said.empty())
        return std::nullopt;
    const std::string message =
        isLeadIn(setting()) && playback_ ? "Before playback: " + changed.said : changed.said;
    if (setup == MetronomeSetup::of(document_.song()))
    {
        host_.setMessage(message, MessageKind::Information);
        return std::nullopt;
    }
    document_.edit(message, place(), [&](core::Song& song) { setup.applyTo(song); });
    host_.setMessage(message, MessageKind::Information);
    // Changing a click's sound plays it, to hear what it's become.
    if (isClick(setting()))
        host_.auditionClick(setting() == Setting::Downbeat);
    return std::nullopt;
}

std::optional<std::string> MetronomeView::set(const std::string& typed)
{
    auto setup = MetronomeSetup::of(document_.underlying());
    const auto changed = setMetronome(setup, setting(), field_, playback_, typed, ports());
    return change(changed, setup);
}

std::optional<std::string> MetronomeView::step(int steps)
{
    auto setup = MetronomeSetup::of(document_.underlying());
    const auto changed = stepMetronome(setup, setting(), field_, playback_, steps, ports());
    return change(changed, setup);
}

std::optional<bool> MetronomeView::run(std::string_view command, int count)
{
    const auto n = static_cast<std::size_t>(std::max(count, 1));
    const auto last = kSettings.size() - 1;
    // Keeping the field where the row has it, as from one click to the other.
    const auto settle = [&]
    {
        if (const auto all = metronomeFields(setting());
            std::ranges::find(all, field_) == all.end())
            field_ = Field::Value;
    };
    const auto fields = metronomeFields(setting());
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
        const bool leadIn = isLeadIn(setting());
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
    return std::string{metronomeAbout(setting(), field_, playback_)} +
           "; Up and Down step it, Enter sets it";
}

void MetronomeView::type(char32_t character)
{
    editor_.type(character);
}

bool MetronomeView::typeToEdit(char32_t digit)
{
    if (!metronomeNumeric(setting(), field_) || !startEditing())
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
    result.fields.push_back({"About", std::string{metronomeAbout(setting(), field_, playback_)}});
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
        page.text.push_back({shift + 2 * cell_.width, y, decodeUtf8(metronomeLabel(setting)), dim});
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
        page.text.push_back({2 * cell_.width, y, decodeUtf8(metronomeLabel(setting)), dim});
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
