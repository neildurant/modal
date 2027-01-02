// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/controllers.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/bar_lines.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/lane_drawing.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <ranges>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

Role takeColour(const core::Take& take)
{
    constexpr std::array colours{Role::Take1, Role::Take2, Role::Take3, Role::Take4};
    static_assert(colours.size() == core::kTakeColours);
    return colours[take.colour % colours.size()];
}

std::string takeLabel(const core::Take& take)
{
    return "T" + std::to_string(take.id);
}

void addHatch(std::vector<Shape>& shapes, Rect area, Role role, std::uint8_t alpha, CellSize cell)
{
    // Lines rising to the right, a hairline thick, stepped a hairline at a time, and placed by
    // the region's coordinates rather than the area's, so hatched areas side by side line up.
    const int step = hairline(cell);
    const int spacing = std::max(cell.width * 3 / 4, 3 * step);
    const auto wrap = [&](int value) { return ((value % spacing) + spacing) % spacing; };
    for (int y = area.y; y < area.bottom(); y += step)
    {
        const int height = std::min(step, area.bottom() - y);
        for (int x = area.x + wrap(-(area.x + y)); x < area.right(); x += spacing)
            shapes.push_back({{x, y, std::min(step, area.right() - x), height}, role, alpha});
    }
}

int takeLaneCount(const core::TrackContent& part)
{
    return static_cast<int>(part.takes.size()) + 1;
}

int TakeLaneDisplay::rows(int available) const
{
    return part && available > 0 && !part->takes.empty() ? std::min(available, takeLaneCount(*part))
                                                         : 0;
}

TakeLaneDisplay takeLaneDisplay(const core::Song& song, SongCursor cursor, const TakeChoice* choice)
{
    if (!cursor.track)
        return {};
    const auto section = choice ? choice->section : song.sectionAt(cursor.tick);
    if (section >= song.sections().size())
        return {};
    const auto& source = *song.sections()[section];
    return {source.content(*cursor.track), song.sectionStart(section), source.length(), choice};
}

Region takeLanes(const TakeLaneDisplay& display, Rect bounds, TimeScale scale, CellSize cell,
                 bool indent, std::optional<TakeLaneCursor> cursor,
                 std::optional<TakeLaneColumn> column)
{
    Region panel{
        .bounds = bounds, .background = Role::Background, .text = {}, .under = {}, .over = {}};
    const auto& part = *display.part;
    const auto* choice = display.choice;
    const auto selected = choice ? choice->take() : 0;
    const auto start = display.sectionStart;
    // None's lane first, as what plays before any take, under the comp row, then a lane for
    // each take, newest last (decided 28 November 2026).
    const auto lanes = static_cast<std::size_t>(takeLaneCount(part));
    constexpr std::size_t noneLane = 0;
    const auto shown = std::min(static_cast<std::size_t>(bounds.height / cell.height), lanes);
    const auto focused = std::ranges::find(part.takes, selected, &core::Take::id);
    auto index = !choice || selected == 0 || focused == part.takes.end()
                     ? noneLane
                     : static_cast<std::size_t>(focused - part.takes.begin()) + 1;
    if (!choice && cursor)
        index = std::min(cursor->lane, lanes - 1);
    const auto first = std::min(index >= shown ? index - shown + 1 : 0, lanes - shown);
    const auto active = core::activeTakeRanges(part, 0, display.sectionLength);

    const int left = std::clamp(scale.x, 0, bounds.width);
    const auto xAt = [&](core::Tick tick)
    { return std::clamp(scale.toX(tick), left, bounds.width); };
    const int inset = std::max(cell.height / 7, 1);
    for (std::size_t i = first; i < first + shown; ++i)
    {
        const int y = static_cast<int>(i - first) * cell.height;
        const int top = y + inset;
        const int height = cell.height - 2 * inset;
        panel.under.push_back(
            {{0, y, bounds.width, cell.height}, i % 2 == 0 ? Role::Panel : Role::Background, 110});
        // The highlight through the lanes as on the tracks' rows (decided 1 December 2026).
        if (column && column->to > column->from)
            panel.under.push_back({{column->from, y, column->to - column->from, cell.height},
                                   Role::Selection,
                                   column->alpha});
        const auto band = [&](core::Tick from, core::Tick to, Role role, std::uint8_t alpha)
        {
            const int x = xAt(start + from);
            const int right = xAt(start + to);
            if (right > x)
                panel.under.push_back({{x, top, right - x, height}, role, alpha});
        };
        // The cursor's span boxed as the cursor's bar is on a track's own row, the chooser's
        // highlight drawn as the cursor is, so the two read as one (agreed 29 November 2026).
        const auto box = [&](core::Tick from, core::Tick to)
        {
            const int x = xAt(from);
            const int w = std::max(xAt(to) - x, 2);
            const int edge = std::max(cell.height / 10, 1);
            panel.over.push_back({{x, y, w, edge}, Role::Cursor, 255});
            panel.over.push_back({{x, y + cell.height - edge, w, edge}, Role::Cursor, 255});
            panel.over.push_back({{x, y, edge, cell.height}, Role::Cursor, 255});
            panel.over.push_back({{x + w - edge, y, edge, cell.height}, Role::Cursor, 255});
        };
        // The chosen range, or where in it the highlighted take covers.
        const auto outline = [&](core::Tick from, core::Tick to)
        {
            const auto boxFrom = std::max(choice->from, start + from);
            const auto boxTo = std::min(choice->to, start + to);
            if (boxTo > boxFrom)
                box(boxFrom, boxTo);
        };
        const int labelX = (indent ? 4 : 1) * cell.width;
        const bool laneCursor = cursor && !choice && cursor->lane == i;
        const bool onCursor = laneCursor || (choice && i == index);
        if (laneCursor && cursor->selection)
        {
            const int x = xAt(cursor->selection->first);
            const int right = xAt(cursor->selection->second);
            if (right > x)
                panel.under.push_back({{x, y, right - x, cell.height}, Role::Selection, 255});
        }
        if (laneCursor && cursor->to > cursor->from)
            box(cursor->from, cursor->to);
        const auto labelStyle = [&](Role colour)
        {
            return onCursor ? Style{Role::CursorText, Role::Cursor, kBold}
                            : Style{colour, Role::Background, kBold};
        };
        if (i == noneLane)
        {
            // Hatched, as nothing rather than unused (agreed 28 November 2026): faintly over the
            // section, as None could be chosen anywhere, and plainly where it's chosen.
            const auto hatch = [&](core::Tick from, core::Tick to, std::uint8_t alpha)
            {
                const int x = xAt(start + from);
                const int right = xAt(start + to);
                if (right > x)
                    addHatch(panel.under, {x, top, right - x, height}, Role::Dim, alpha, cell);
            };
            hatch(0, display.sectionLength, 60);
            for (const auto& range : part.comp)
            {
                if (range.take == 0)
                    hatch(range.from, range.to, 230);
            }
            if (choice && selected == 0)
                outline(0, display.sectionLength);
            panel.text.push_back({labelX, y, U"None", labelStyle(Role::Dim)});
            continue;
        }
        const auto& take = part.takes[i - 1];
        const auto colour = takeColour(take);
        auto inactiveFrom = take.from;
        for (const auto& range : active)
        {
            if (range.take == take.id)
            {
                band(inactiveFrom, range.from, Role::Dim, 56);
                band(range.from, range.to, colour, 100);
                inactiveFrom = range.to;
            }
        }
        band(inactiveFrom, take.to, Role::Dim, 56);
        if (choice && take.id == selected)
            outline(take.from, take.to);
        for (const auto& event : take.events.all())
        {
            const auto tick = start + event.tick;
            const int x = xAt(tick);
            if (tick < scale.start || x >= bounds.width)
                continue;
            const auto* note = std::get_if<core::Note>(&event.data);
            const int width = note ? std::max(xAt(tick + note->duration) - x, 1) : 2;
            panel.over.push_back({{x, y + cell.height / 2, width, 2}, Role::BarText, 150});
        }
        panel.text.push_back({labelX, y, decodeUtf8(takeLabel(take)), labelStyle(colour)});
    }
    if (indent)
    {
        const int x = 2 * cell.width;
        const int edge = hairline(cell);
        const int end = bounds.height - cell.height / 2;
        panel.under.push_back({{x, 0, edge, end}, Role::BarLine, 255});
        panel.under.push_back({{x, end - edge, cell.width, edge}, Role::BarLine, 255});
    }
    return panel;
}

void addTakeBands(Region& region, const core::Song& song, core::TrackId track,
                  const TimeScale& scale, core::Tick from, core::Tick to, int y, CellSize cell)
{
    const int stroke = hairline(cell);
    const int inset = std::max(cell.height / 7, 1);
    const int height = cell.height - 2 * inset;
    for (auto section = song.sectionAt(from); section < song.sections().size(); ++section)
    {
        const auto start = song.sectionStart(section);
        if (start >= to)
        {
            break;
        }
        const auto* part = song.sections()[section]->content(track);
        if (!part || !core::hasComping(*part))
        {
            continue;
        }
        const auto end = std::min(to, song.sectionStart(section + 1));
        // Chosen silent: hatched, as nothing is there (agreed 28 November 2026). A gap no take
        // covers, which the comp doesn't choose, is left plain.
        for (const auto& range : part->comp)
        {
            const int first = std::max(scale.toX(start + range.from), 0);
            const int last = std::min(scale.toX(start + range.to), region.bounds.width);
            if (range.take == 0 && start + range.to > from && start + range.from < end &&
                last > first)
            {
                addHatch(region.under, {first, y + inset, last - first, height}, Role::Dim, 230,
                         cell);
            }
        }
        for (const auto& span :
             core::activeTakeRanges(*part, std::max(from, start) - start, end - start))
        {
            const int first = std::max(scale.toX(start + span.from), 0);
            if (first >= region.bounds.width)
            {
                continue;
            }
            const int last = std::clamp(scale.toX(start + span.to), first + 1, region.bounds.width);
            const int width = last - first;
            const int left = first + (width > stroke ? stroke : 0);
            const auto take = std::ranges::find(part->takes, span.take, &core::Take::id);
            if (take == part->takes.end())
            {
                continue;
            }
            const auto colour = takeColour(*take);
            region.under.push_back({{left, y + inset, last - left, height}, colour, 100});

            const auto text = decodeUtf8(takeLabel(*take));
            const int labelWidth = static_cast<int>(text.size()) * cell.width + 2 * stroke;
            if (last - left >= labelWidth)
            {
                // A solid chip of the take's colour under the label, the text in the background's
                // colour, as text on the tinted band was hard to read (found on trial, 27
                // November 2026).
                region.under.push_back({{left, y + inset, labelWidth, height}, colour, 255});
                region.text.push_back({left + stroke, y, text, {Role::Background, colour, kBold}});
            }
            else
            {
                region.under.push_back(
                    {{left, y + inset, std::min(stroke, last - left), height}, colour, 165});
            }
        }
        // A join where a rule is chosen, rather than all the defaults, marked by a square in the
        // accent colour on the band's top edge, ringed in the background's as a mark's dot is,
        // so choices made can be found again (decided 2 December 2026, after renders: a line
        // across the band read as a take's edge).
        for (const auto& join : core::partJoins(*part))
        {
            const auto at = start + join.at;
            if (at < from || at >= end || !core::hasChoices(*part, join))
            {
                continue;
            }
            const int x = scale.toX(at);
            const int dot = std::max(cell.height / 3, 4);
            const int ring = std::max(stroke, 1);
            const Rect square{x - dot / 2, y + inset - dot / 2, dot, dot};
            region.over.push_back(
                {{square.x - ring, square.y - ring, dot + 2 * ring, dot + 2 * ring},
                 Role::Background,
                 255});
            region.over.push_back({square, Role::Accent, 255});
        }
    }
}

namespace
{

constexpr Style kBarText{Role::BarText, Role::Bar, kPlain};

Region noteInspectorRegion(const Inspection& inspection, Rect bounds, int width, CellSize cell,
                           int positionWidth, const InspectorEditor* editor)
{
    struct Slot
    {
        std::string_view field;
        std::string_view label;
        int row;
        int labelColumn;
        int valueColumn;
        int width;
    };
    const int exactWidth = std::max(positionWidth, 9) + inspection.beatDigits - 1;
    constexpr int kExactColumn = 48;
    const auto drum = std::ranges::find(inspection.fields, "Drum", &InspectorField::heading);
    const std::array slots{
        Slot{"Pitch", "Pitch:", 1, 0, 10, 9},
        Slot{"Velocity", "Velocity:", 2, 0, 10, 9},
        Slot{"Release", "Off Vel:", 3, 0, 10, 9},
        Slot{"Units", "Units:", 0, 22, 30, 6},
        Slot{"Start step", "Start:", 1, 22, 30, 6},
        Slot{"Start fine", "", 1, 38, 38, 8},
        Slot{"Position", "", 1, kExactColumn, kExactColumn, exactWidth},
        Slot{"Length steps", "Length:", 2, 22, 30, 6},
        Slot{"Length fine", "", 2, 38, 38, 8},
        Slot{"Length", "", 2, kExactColumn, kExactColumn, exactWidth},
        Slot{"Ends step", "Ends:", 3, 22, 30, 6},
        Slot{"Ends fine", "", 3, 38, 38, 8},
        Slot{"Ends", "", 3, kExactColumn, kExactColumn, exactWidth},
    };
    Region region{.bounds = bounds, .background = Role::Panel, .text = {}, .under = {}, .over = {}};
    const int margin = BarSpacing::forCell(cell).margin;
    const int columns = std::max(1, (width - 2 * margin) / cell.width);
    int left = 0;
    if (editor && editor->active())
        for (const auto& slot : slots)
            if (slot.field == editor->heading())
                left = std::max(0, slot.valueColumn + slot.width - columns);
    const auto x = [&](int col) { return margin + (col - left) * cell.width; };
    const auto y = [&](int row) { return cell.height / 4 + row * cell.height; };
    const Style label{Role::Dim, Role::Panel, kPlain};
    // A bar, beat and tick, with room for the widest beat, so the colons line up whatever's
    // in them; the bars and ticks line up by being on the right.
    const auto aligned = [&](std::string text)
    {
        const auto first = text.find(':');
        const auto second = text.find(':', first + 1);
        if (second != std::string::npos)
        {
            const auto digits = static_cast<std::size_t>(inspection.beatDigits);
            const auto beat = second - first - 1;
            text.insert(first + 1, digits > beat ? digits - beat : 0, ' ');
        }
        return text;
    };

    region.text.push_back(
        {x(0), y(0), decodeUtf8(inspection.kind), {Role::Accent, Role::Panel, kBold}});
    if (inspection.muted)
    {
        // In a muted track's colour.
        region.text.push_back({x(static_cast<int>(inspection.kind.size()) + 1),
                               y(0),
                               U"muted",
                               {Role::TrackMute, Role::Panel, kBold}});
    }
    const std::u32string fine = U"Fine(t)";
    region.text.push_back({x(38 + 8 - static_cast<int>(fine.size())), y(0), fine, label});
    // Over the exact values, each letter above its part: the T above the ticks' first digit.
    const auto position =
        std::ranges::find(inspection.fields, "Position", &InspectorField::heading);
    if (position != inspection.fields.end())
    {
        const auto digits = position->value.size() - position->value.rfind(':') - 1;
        const auto heading =
            decodeUtf8(aligned("B:B:T")) + std::u32string(digits > 0 ? digits - 1 : 0, U' ');
        region.text.push_back({x(kExactColumn + exactWidth - static_cast<int>(heading.size())),
                               y(0), heading, label});
    }
    const bool editing = editor != nullptr && editor->active();
    for (const auto& slot : slots)
    {
        auto it = std::ranges::find(inspection.fields, slot.field, &InspectorField::heading);
        if (it == inspection.fields.end())
            continue;
        auto shown = *it;
        shown.editable = it->editable && editing;
        if (!slot.label.empty())
            region.text.push_back(
                {x(slot.labelColumn), y(slot.row), decodeUtf8(slot.label), label});
        auto value = it->value;
        if (slot.field.ends_with(" fine"))
        {
            if (value.ends_with('t'))
                value.pop_back();
        }
        if (slot.field == "Length" || slot.field == "Units")
        {
            if (slot.field == "Units" && value.find("(rounded)") != std::string::npos)
                region.text.push_back(
                    {x(kExactColumn + exactWidth + 2 + (drum == inspection.fields.end() ? 0 : 8)),
                     y(0), U"Unit rounded to ticks", label});
            value = value.substr(0, value.find(" ("));
        }
        if (slot.field == "Position" || slot.field == "Length" || slot.field == "Ends")
            value = aligned(std::move(value));
        inspectorValue(region, shown, decodeUtf8(value), x(slot.valueColumn), y(slot.row),
                       slot.width, cell, editor, true);
    }
    // Keep the timing fields fixed while giving a drum articulation its full name in the
    // space beside them. Two rows leave the panel's Keep/Cancel row clear while editing.
    if (drum != inspection.fields.end())
    {
        const int column = kExactColumn + exactWidth + 3;
        const int room = std::max(columns - (column - left), 0);
        if (room > 0)
        {
            region.text.push_back({x(column), y(0), U"Drum:", label});
            const auto name = decodeUtf8(drum->value);
            for (std::size_t row = 0; row < 2; ++row)
            {
                const auto first = row * static_cast<std::size_t>(room);
                if (first >= name.size())
                    break;
                auto part = name.substr(first, static_cast<std::size_t>(room));
                if (row == 1 && first + part.size() < name.size())
                    part.back() = U'…';
                region.text.push_back({x(column),
                                       y(static_cast<int>(row) + 1),
                                       std::move(part),
                                       {Role::Text, Role::Panel, kPlain}});
            }
        }
    }
    return region;
}

} // namespace

int inspectorHeight(CellSize cell)
{
    return 2 * cell.height + (cell.height / 4) * 2;
}

void addField(Region& region, int x, int y, int columns, CellSize cell)
{
    const auto edge = hairline(cell);
    region.under.push_back(
        {{x, y + edge, columns * cell.width, std::max(1, cell.height - 2 * edge)}, Role::Field});
}

void addTrackButton(Region& region, int x, int y, CellSize cell, TrackField field,
                    const core::Track& track, Role background, bool cursor, bool recording)
{
    const bool on = trackButtonOn(field, track);
    const bool filled = on && (field != TrackField::Thru || track.arm);
    const auto colour = field == TrackField::Mute         ? Role::TrackMute
                        : field == TrackField::Solo       ? Role::TrackSolo
                        : field == TrackField::Arm        ? Role::TrackArm
                        : field == TrackField::Thru       ? Role::TrackThru
                        : field == TrackField::ChaseNotes ? Role::TrackChase
                        : field == TrackField::Percussion ? Role::TrackPercussion
                                                          : Role::TrackQuantize;
    const auto letter = field == TrackField::Arm && track.arm && recording
                            ? std::u32string{U"R"}
                            : decodeUtf8(toggleLetter(field));
    const auto badge = U" " + letter + U" ";
    const auto edge = hairline(cell);
    const int w = kTrackButtonColumns * cell.width;
    // Text backgrounds are painted before shapes; only the badge carries a glyph.
    region.under.push_back(
        {{x, y + edge, w, std::max(1, cell.height - 2 * edge)}, filled ? colour : Role::Panel});
    region.text.push_back({x,
                           y,
                           badge,
                           {filled ? Role::ToggleText
                            : on   ? colour
                                   : Role::Dim,
                            background, kBold}});
    if (cursor)
    {
        region.over.push_back({{x, y, w, edge}, Role::Cursor});
        region.over.push_back({{x, y + cell.height - edge, w, edge}, Role::Cursor});
        region.over.push_back({{x, y, edge, cell.height}, Role::Cursor});
        region.over.push_back({{x + w - edge, y, edge, cell.height}, Role::Cursor});
    }
}

void inspectorValue(Region& region, const InspectorField& field, std::u32string text, int x, int y,
                    int columns, CellSize cell, const InspectorEditor* editor, bool rightAligned,
                    Rect* listAt)
{
    if (columns < 1)
        return;
    const bool edited = editor && editor->active() && editor->heading() == fieldKey(field);
    const auto box = static_cast<std::size_t>(columns);
    if (field.button)
    {
        // A chip, short of the row's top and bottom, lit as the cursor while Tab is on it.
        Style style = edited ? Style{Role::CursorText, Role::Cursor, kPlain}
                             : Style{Role::Text, Role::Background, kPlain};
        style.attributes |= kInset;
        region.text.push_back({x, y, U" " + decodeUtf8(field.heading) + U" ", style});
        return;
    }
    if (edited && field.suggestions && editor->list() == nullptr && columns >= 3)
    {
        auto typed = field;
        typed.choices.clear();
        typed.suggestions = false;
        inspectorValue(region, typed, std::move(text), x, y, columns - 2, cell, editor,
                       rightAligned);
        region.text.push_back({x + (columns - 2) * cell.width,
                               y,
                               std::u32string{U' ', ChoiceList::kArrow},
                               {Role::Text, Role::Selection, kPlain}});
        return;
    }
    // A field chosen from a list: its value, then an arrow at its right.
    const bool listed = !field.choices.empty() || (edited && editor->list() != nullptr);
    if (listed && box >= 3)
    {
        if (edited)
        {
            text = decodeUtf8(editor->shown());
            if (listAt != nullptr)
                *listAt = {region.bounds.x + x, region.bounds.y + y, columns * cell.width,
                           cell.height};
        }
        if (text.size() > box - 2)
            text = text.substr(0, box - 3) + U'…';
        if (rightAligned)
            text.insert(0, box - 2 - text.size(), U' ');
        else
            text.resize(box - 2, U' ');
        text += std::u32string{U' ', ChoiceList::kArrow};
        // A control, as a typed field is: its value and arrow on one field.
        if (!edited && field.editable)
            addField(region, x, y, columns, cell);
        // The one being edited lit as the cursor while its list is closed, as a typed field's
        // value is, so it stands out from the others' fields (decided on trial, 14 December
        // 2026, as the selection's tint read as less than an unfocused field); with its list
        // open, the list shows where it is.
        const bool open = edited && editor->list() != nullptr;
        region.text.push_back({x, y, std::move(text),
                               open             ? Style{Role::Text, Role::Selection, kPlain}
                               : edited         ? Style{Role::CursorText, Role::Cursor, kPlain}
                               : field.warning  ? Style{Role::Warning, Role::Panel, kPlain}
                               : field.editable ? Style{Role::Text, Role::Panel, kPlain}
                                                : Style{Role::Dim, Role::Panel, kPlain}});
        return;
    }
    if (edited)
    {
        text = editor->line().text();
        const auto typed = editor->line().cursor();
        const bool whole = editor->replacing() && !text.empty();
        // A value keeps its place as editing starts: only a cursor past its end takes a cell,
        // moving a right-aligned value along by one then.
        const auto used = text.size() + (!whole && typed == text.size() ? 1 : 0);
        const auto upTo = whole ? text.size() : typed + 1;
        const std::size_t first = upTo > box ? upTo - box : 0;
        const auto pad = rightAligned && first == 0 && used <= box ? box - used : 0;
        auto visible = std::u32string(pad, U' ') + text.substr(first, box - pad);
        visible.resize(box, U' ');
        region.text.push_back({x, y, visible, {Role::Text, Role::Selection, kPlain}});
        const Style cursor{Role::CursorText, Role::Cursor, kPlain};
        if (whole)
        {
            // All of it highlighted: typing replaces it, until a key moves the cursor.
            region.text.push_back({x + static_cast<int>(pad) * cell.width, y,
                                   visible.substr(pad, std::min(text.size() - first, box - pad)),
                                   cursor});
        }
        else
        {
            region.text.push_back({x + static_cast<int>(pad + typed - first) * cell.width, y,
                                   std::u32string(1, typed < text.size() ? text[typed] : U' '),
                                   cursor});
        }
    }
    else
    {
        if (text.size() > box)
            text = text.substr(0, box - 1) + U'…';
        // Free text to type shows as a field, across its room, even when empty.
        const bool asField = field.freeText && field.editable;
        if (asField)
        {
            if (rightAligned)
                text.insert(0, box - text.size(), U' ');
            else
                text.resize(box, U' ');
            addField(region, x, y, columns, cell);
        }
        if (rightAligned)
            x += static_cast<int>(box - text.size()) * cell.width;
        region.text.push_back({x,
                               y,
                               std::move(text),
                               {field.warning    ? Role::Warning
                                : field.editable ? Role::Text
                                                 : Role::Dim,
                                Role::Panel, kPlain}});
    }
}

void addChoiceList(Frame& frame, const InspectorEditor* editor, Rect listAt, Rect within,
                   CellSize cell)
{
    if (editor != nullptr && editor->active() && editor->list() != nullptr)
        frame.push_back(editor->list()->region(listAt, within, cell));
}

int panelButtonsY(Rect bounds, CellSize cell)
{
    return bounds.height - cell.height - cell.height / 4;
}

namespace
{

// A panel's Keep and Cancel buttons, at its bottom right while editing, the one Tab is on lit as
// the cursor is.
void addPanelButtons(Region& region, const InspectorEditor* editor, CellSize cell)
{
    // Only while editing (decided 17 November 2026, after use): browsing, the corner is the
    // view's own, as the piano roll's New note is.
    const bool editing = editor != nullptr && editor->panel();
    if (!editing)
        return;
    const int margin = BarSpacing::forCell(cell).margin;
    const auto confirm = editor->confirmButton();
    const int columns =
        kPanelButtonColumns + static_cast<int>(confirm.size() - InspectorEditor::kKeep.size());
    int x = std::max(margin, region.bounds.width - margin - columns * cell.width);
    const int y = panelButtonsY(region.bounds, cell);
    for (const auto button : {confirm, InspectorEditor::kCancel})
    {
        const bool on = editing && editor->heading() == button;
        auto text = U"[ " + decodeUtf8(button) + U" ]";
        const Style style = on        ? Style{Role::CursorText, Role::Cursor, kBold}
                            : editing ? Style{Role::Text, Role::Panel, kPlain}
                                      : Style{Role::Dim, Role::Panel, kPlain};
        const auto width = static_cast<int>(text.size());
        region.text.push_back({x, y, std::move(text), style});
        x += (width + 2) * cell.width;
    }
}

// The panel tinted while a field in it is being edited, as the controller lane is while the
// cursor's in it, so where the keys go shows (asked for 17 November 2026, after use).
constexpr std::uint8_t kEditingTint = 80;

Region tintedWhileEditing(Region region, const InspectorEditor* editor)
{
    if (editor != nullptr && editor->active())
        region.under.insert(region.under.begin(),
                            Shape{{0, 0, region.bounds.width, region.bounds.height},
                                  Role::Selection,
                                  kEditingTint});
    return region;
}

} // namespace

Region inspectorRegion(const Inspection& inspection, Rect bounds, int width, CellSize cell,
                       int positionWidth, const InspectorEditor* editor, Rect* listAt, bool panel)
{
    const bool buttons = panel && std::ranges::any_of(inspection.fields, &InspectorField::editable);
    if (inspection.kind == "Note" &&
        std::ranges::find(inspection.fields, "Units", &InspectorField::heading) !=
            inspection.fields.end())
    {
        auto region = noteInspectorRegion(inspection, bounds, width, cell, positionWidth, editor);
        if (buttons)
            addPanelButtons(region, editor, cell);
        return tintedWhileEditing(std::move(region), editor);
    }
    // On a panel of its own: the kind of row, then headings above their values. Each column
    // is as wide as its longest value can be, so the columns stay put as the cursor moves;
    // a value that doesn't fit is cut short, and those after it left out.
    Region region{.bounds = bounds, .background = Role::Panel, .text = {}, .under = {}, .over = {}};
    const int margin = BarSpacing::forCell(cell).margin;
    // Clear of the buttons, where they share the values' row, as in an inspector of two rows.
    const bool sharing = buttons && panelButtonsY(bounds, cell) <= cell.height / 4 + cell.height;
    const int columns =
        std::max((width - 2 * margin) / cell.width - (sharing ? kPanelButtonColumns + 3 : 0), 0);
    const bool editing = editor != nullptr && editor->active();
    const Style kind{Role::Accent, Role::Panel, kBold};
    const Style heading{Role::Dim, Role::Panel, kPlain};
    const auto x = [&](int column) { return margin + column * cell.width; };
    const auto widthOf = [&](std::string_view name)
    {
        constexpr std::array<std::pair<std::string_view, int>, 22> kWidths{{
            {"Bar", 10},
            {"Pitch", 9},
            {"Velocity", 8},
            {"Length", 15},
            {"Release", 7},
            {"Controller", 25},
            {"Value", 5},
            {"Program", 7},
            {"Bend", 6},
            {"Pressure", 8},
            {"Bytes", 5},
            {"Tempo", 12},
            {"Per quarter", 12},
            {"Meter", 6},
            {"Bars", 10}, // as wide as Bar, so what comes after is in the same place
            {"Kind", 13},
            // A ramp's, each as wide as its widest value, so none moves another as it
            // changes or is edited (decided 17 November 2026, after use).
            {"From", 6},
            {"To", 6},
            {"Shape", 13}, // Equal power, and the list's arrow
            {"Amount", 6},
            {"Density", 12},
            {"Leading", 9}, // nearest, and the list's arrow
        }};
        if (name == "Position" || name == "Ends" || name == "Start" || name == "End")
        {
            return std::max(positionWidth, 8);
        }
        const auto it = std::ranges::find(kWidths, name, &std::pair<std::string_view, int>::first);
        return it == kWidths.end() ? 0 : it->second;
    };

    const int top = cell.height / 4;
    region.text.push_back({x(0), top, decodeUtf8(inspection.kind), kind});
    if (inspection.muted)
    {
        // Under the kind, in a muted track's colour, where no event has a value.
        region.text.push_back(
            {x(0), top + cell.height, U"muted", {Role::TrackMute, Role::Panel, kBold}});
    }

    int at = widthOf("Kind") + 3;
    for (const auto& field : inspection.fields)
    {
        auto shown = field;
        shown.editable = field.editable && editing;
        if (field.underKind)
        {
            inspectorValue(region, shown, decodeUtf8(field.value), x(0), top + cell.height,
                           widthOf("Kind"), cell, editor);
            continue;
        }
        auto title = decodeUtf8(field.heading);
        auto text = decodeUtf8(field.value);
        const bool edited =
            editor != nullptr && editor->active() && editor->heading() == fieldKey(field);
        if (edited && editor->list() == nullptr)
        {
            text = editor->line().text();
        }
        const int room = columns - at;
        if (room < kMinSegmentCharacters + 1)
        {
            break;
        }
        const auto cut = [&](std::u32string& line)
        {
            if (static_cast<int>(line.size()) > room)
            {
                line.resize(static_cast<std::size_t>(room - 1));
                line += U'…';
            }
        };
        cut(title);
        region.text.push_back({x(at), top, title, heading});
        // Room for a list's arrow. While it's edited, the cursor's cell comes out of the gap
        // after it, and something shorter typed leaves its width, so the fields after it keep
        // their places (asked for on trial, 15 December 2026); only a longer value moves them.
        const int arrow = !field.choices.empty() ? 2 : 0;
        const int value = static_cast<int>(decodeUtf8(field.value).size());
        const int typed = static_cast<int>(text.size());
        const int least =
            std::max({static_cast<int>(title.size()), value + arrow, widthOf(field.heading)});
        const int box = edited ? std::max(least, typed + arrow + 1) : least;
        inspectorValue(region, shown, std::move(text), x(at), top + cell.height,
                       std::min(box, room), cell, editor, false, listAt);
        at += std::max(least, box - 1) + 3;
    }
    if (buttons)
        addPanelButtons(region, editor, cell);
    return tintedWhileEditing(std::move(region), editor);
}

namespace
{

// Where the settings panel puts each field of an inspection whose fields are in groups: a
// column for each group, a row for each field that starts one, and on it the fields that
// follow, each slot as wide as its widest in the group, so Vel lines up from row to row.
struct CommandPlace
{
    std::size_t field;
    int x;         // in cells, from the margin
    int row;       // from the first row of fields
    int width;     // the value's box
    bool labelled; // its heading before it, on a row it doesn't start
};
struct CommandGroup
{
    std::string name;
    int x;
};
struct CommandLayout
{
    std::vector<CommandGroup> groups;
    std::vector<CommandPlace> places;
    int rows = 0;
};

int valueWidth(const InspectorField& field)
{
    if (field.button)
        return static_cast<int>(decodeUtf8(field.heading).size()) + 2;
    auto width = static_cast<int>(decodeUtf8(field.value).size());
    for (const auto& choice : field.choices)
        width = std::max(width, static_cast<int>(decodeUtf8(choice).size()));
    width += field.choices.empty() ? 1 : 2; // a cell for the cursor, or the arrow
    return std::clamp(width, 4, 22);
}

CommandLayout layOutGroups(const Inspection& inspection, int room, std::string_view editing)
{
    constexpr int kGap = 3;
    struct Group
    {
        std::string name;
        std::vector<std::vector<std::size_t>> rows;
    };
    std::vector<Group> groups;
    for (std::size_t i = 0; i < inspection.fields.size(); ++i)
    {
        const auto& field = inspection.fields[i];
        if (groups.empty() || groups.back().name != field.group)
            groups.push_back({field.group, {}});
        auto& rows = groups.back().rows;
        if (rows.empty() || !field.sameRow)
            rows.emplace_back();
        rows.back().push_back(i);
    }
    // Each group's label column, then its slots' widths, labels included, alike for rows of
    // the same number of fields, so a click's Vel lines up with the other's; a row of one field
    // is as wide as its own value needs.
    struct Sized
    {
        int label = 0;
        std::map<std::size_t, std::vector<int>> slots; // by the row's number of fields
        int width = 0;
    };
    const auto labelOf = [&](std::size_t slot, const InspectorField& field)
    {
        const bool labelled = slot > 0 && !field.button && !field.heading.empty();
        return labelled ? static_cast<int>(decodeUtf8(field.heading).size()) + 1 : 0;
    };
    std::vector<Sized> sizes;
    for (const auto& group : groups)
    {
        Sized sized;
        for (const auto& row : group.rows)
        {
            const auto& first = inspection.fields[row.front()];
            sized.label = std::max(sized.label, static_cast<int>(decodeUtf8(first.heading).size()));
            auto& slots = sized.slots[row.size()];
            slots.resize(row.size());
            for (std::size_t slot = 0; slot < row.size(); ++slot)
            {
                const auto& field = inspection.fields[row[slot]];
                slots[slot] = std::max(slots[slot], valueWidth(field) + labelOf(slot, field));
            }
        }
        sized.label += 3; // indented a cell under the group's name, then two before the values
        int widest = 0;
        for (const auto& [count, slots] : sized.slots)
        {
            int width = 0;
            for (const auto slot : slots)
                width += slot + 1;
            widest = std::max(widest, width);
        }
        sized.width =
            std::max(sized.label + widest, static_cast<int>(decodeUtf8(group.name).size()));
        sizes.push_back(std::move(sized));
    }
    // Every group where there's room (decided 3 December 2026). Where there isn't, the first
    // and the one being edited, or the second, as the Metronome page keeps the focused lead-in
    // group; and where those two don't fit, the one being edited alone.
    std::optional<std::size_t> editedGroup;
    for (std::size_t g = 0; g < groups.size(); ++g)
        for (const auto& row : groups[g].rows)
            for (const auto i : row)
                if (fieldKey(inspection.fields[i]) == editing)
                    editedGroup = g;
    std::vector<std::size_t> shown(groups.size());
    for (std::size_t g = 0; g < groups.size(); ++g)
        shown[g] = g;
    const auto widthOf = [&](const std::vector<std::size_t>& these)
    {
        int width = -kGap;
        for (const auto g : these)
            width += sizes[g].width + kGap;
        return width;
    };
    if (widthOf(shown) > room && groups.size() > 2)
        shown = {0, editedGroup.value_or(0) == 0 ? 1 : *editedGroup};
    if (widthOf(shown) > room && groups.size() > 1)
        shown = {editedGroup.value_or(0)};
    CommandLayout layout;
    int x = 0;
    for (const auto g : shown)
    {
        const auto& sized = sizes[g];
        layout.groups.push_back({groups[g].name, x});
        const auto& rows = groups[g].rows;
        layout.rows = std::max(layout.rows, static_cast<int>(rows.size()));
        for (std::size_t r = 0; r < rows.size(); ++r)
        {
            auto slots = sized.slots.at(rows[r].size());
            if (rows[r].size() == 1)
                slots = {valueWidth(inspection.fields[rows[r].front()])};
            int at = x + sized.label;
            for (std::size_t slot = 0; slot < rows[r].size(); ++slot)
            {
                const auto i = rows[r][slot];
                const int label = labelOf(slot, inspection.fields[i]);
                layout.places.push_back(
                    {i, at + label, static_cast<int>(r), slots[slot] - label, label > 0});
                at += slots[slot] + 1;
            }
        }
        x += sized.width + kGap;
    }
    return layout;
}

bool grouped(const Inspection& inspection)
{
    return std::ranges::any_of(inspection.fields,
                               [](const InspectorField& field) { return !field.group.empty(); });
}

// Fields without groups: a label column as wide as the longest heading and two cells more,
// ten at the least, so a heading never meets its value (found on trial, 4 December 2026, with
// Controller), and a column of fields as wide as that and its value; two columns where they fit.
struct UngroupedWidths
{
    int label;
    int group;
};
UngroupedWidths ungroupedWidths(const Inspection& inspection)
{
    int label = 10;
    int value = 14;
    for (const auto& field : inspection.fields)
    {
        value = std::max(value, field.columns);
        if (!field.column) // whose heading is over its list
            label = std::max(label, static_cast<int>(decodeUtf8(field.heading).size()) + 2);
    }
    return {.label = label, .group = label + value + 3};
}

// A field shown as a list down the left, and how many columns it takes, its widest choice or
// heading with a cell for the mark before and room after; none where there isn't one.
const InspectorField* listedField(const Inspection& inspection)
{
    const auto found = std::ranges::find_if(inspection.fields, &InspectorField::column);
    return found == inspection.fields.end() ? nullptr : &*found;
}
// How many of its choices show at once, the others scrolled to, so a long list, as a chord's
// substitutes, leaves room for the view above the panel.
constexpr int kMostListed = 9;
int listedRows(const InspectorField& field)
{
    return std::min(static_cast<int>(field.choices.size()), kMostListed);
}
int listedWidth(const Inspection& inspection)
{
    const auto* field = listedField(inspection);
    if (field == nullptr)
        return 0;
    auto widest = decodeUtf8(field->heading).size();
    for (const auto& choice : field->choices)
        widest = std::max(widest, decodeUtf8(choice).size());
    return static_cast<int>(widest) + 4;
}

int ungroupedColumns(const Inspection& inspection, int width, CellSize cell)
{
    return width / std::max(cell.width, 1) - listedWidth(inspection) >=
                   2 * ungroupedWidths(inspection).group + 2
               ? 2
               : 1;
}

} // namespace

int settingsPanelRows(const Inspection& inspection, int width, CellSize cell)
{
    // The title, the fields, and the buttons' row; and in groups, the groups' names.
    if (grouped(inspection))
    {
        const int room = std::max((width - 2 * BarSpacing::forCell(cell).margin) / cell.width, 1);
        return 3 + layOutGroups(inspection, room, {}).rows;
    }
    const int columns = ungroupedColumns(inspection, width, cell);
    const auto* listed = listedField(inspection);
    const int others = static_cast<int>(inspection.fields.size()) - (listed != nullptr ? 1 : 0);
    const int listRows = listed != nullptr ? 1 + listedRows(*listed) : 0;
    return 2 + std::max((others + columns - 1) / columns, listRows);
}

void addSettingsPanelRegion(Frame& frame, const Inspection& inspection, Rect bounds, CellSize cell,
                            const InspectorEditor& editor)
{
    Region region{.bounds = bounds, .background = Role::Panel, .text = {}, .under = {}, .over = {}};
    const int margin = BarSpacing::forCell(cell).margin;
    const int room = std::max((bounds.width - 2 * margin) / cell.width, 1);
    const int top = cell.height / 4;
    auto title = decodeUtf8(inspection.kind);
    const auto titleRoom = static_cast<std::size_t>(room);
    if (title.size() > titleRoom)
        title = title.substr(0, titleRoom - 1) + U"…";
    region.text.push_back({margin, top, std::move(title), {Role::Accent, Role::Panel, kBold}});
    Rect listAt{};
    if (grouped(inspection))
    {
        const auto layout =
            layOutGroups(inspection, room, editor.active() ? editor.heading() : std::string{});
        for (const auto& group : layout.groups)
            region.text.push_back({margin + group.x * cell.width,
                                   top + cell.height,
                                   decodeUtf8(group.name),
                                   {Role::Text, Role::Panel, kBold}});
        for (const auto& place : layout.places)
        {
            const auto& field = inspection.fields[place.field];
            const int y = top + (2 + place.row) * cell.height;
            if (place.labelled)
            {
                auto label = decodeUtf8(field.heading);
                const int x = margin + (place.x - static_cast<int>(label.size()) - 1) * cell.width;
                region.text.push_back({x, y, std::move(label), {Role::Dim, Role::Panel, kPlain}});
            }
            else if (!field.sameRow)
            {
                // The row's own heading, in the group's label column.
                const auto group = std::ranges::find_if(layout.groups, [&](const CommandGroup& g)
                                                        { return g.name == field.group; });
                region.text.push_back({margin + (group->x + 1) * cell.width,
                                       y,
                                       decodeUtf8(field.heading),
                                       {Role::Dim, Role::Panel, kPlain}});
            }
            const bool numeric = field.choices.empty() && !field.button && !field.value.empty() &&
                                 std::isdigit(static_cast<unsigned char>(field.value[0])) != 0 &&
                                 field.value.find_first_not_of("0123456789") == std::string::npos;
            inspectorValue(region, field, decodeUtf8(field.value), margin + place.x * cell.width, y,
                           place.width, cell, &editor, numeric, &listAt);
        }
    }
    else
    {
        const auto [labelWidth, groupWidth] = ungroupedWidths(inspection);
        const int columns = ungroupedColumns(inspection, bounds.width, cell);
        // A listed field down the left, under its heading, the choice made lit, as the
        // cursor while it's being chosen; the others beside it.
        const int left = listedWidth(inspection);
        if (const auto* listed = listedField(inspection))
        {
            const bool choosing = editor.active() && editor.heading() == fieldKey(*listed);
            region.text.push_back({margin,
                                   top + cell.height,
                                   decodeUtf8(listed->heading),
                                   {Role::Dim, Role::Panel, kPlain}});
            // Scrolled to have the one chosen in the middle, short of either end.
            const int count = static_cast<int>(listed->choices.size());
            const int rows = listedRows(*listed);
            const auto at = static_cast<int>(std::ranges::find(listed->choices, listed->value) -
                                             listed->choices.begin());
            const int first = std::clamp(at - rows / 2, 0, count - rows);
            for (int row = 0; row < rows; ++row)
            {
                const auto& choice = listed->choices[static_cast<std::size_t>(first + row)];
                const bool chosen = choice == listed->value;
                const Style style = !chosen    ? Style{Role::Text, Role::Panel, kPlain}
                                    : choosing ? Style{Role::CursorText, Role::Cursor, kBold}
                                               : Style{Role::Accent, Role::Panel, kBold};
                region.text.push_back({margin, top + (2 + row) * cell.height,
                                       (chosen ? U"▸" : U" ") + decodeUtf8(choice) + U" ", style});
            }
        }
        int placed = 0;
        for (std::size_t i = 0; i < inspection.fields.size(); ++i)
        {
            const auto& field = inspection.fields[i];
            if (field.column)
                continue;
            const int index = placed++;
            const int start = left + (index % columns) * groupWidth;
            const int x = margin + start * cell.width;
            const int y = top + (1 + index / columns) * cell.height;
            region.text.push_back(
                {x, y, decodeUtf8(field.heading), {Role::Dim, Role::Panel, kPlain}});
            inspectorValue(region, field, decodeUtf8(field.value), x + labelWidth * cell.width, y,
                           std::min(groupWidth - labelWidth - 3, room - start - labelWidth), cell,
                           &editor, false, &listAt);
        }
    }
    addPanelButtons(region, &editor, cell);
    frame.push_back(tintedWhileEditing(std::move(region), &editor));
    addChoiceList(frame, &editor, listAt, {0, 0, bounds.width, bounds.bottom()}, cell);
}

void addRowSigns(Region& region, std::vector<RowSign> signs, CellSize cell)
{
    std::ranges::stable_sort(
        signs, [](const RowSign& a, const RowSign& b)
        { return std::tuple{a.y, a.x, !a.text.empty()} < std::tuple{b.y, b.x, !b.text.empty()}; });
    int right = 0; // the last's in the row
    for (std::size_t i = 0; i < signs.size(); ++i)
    {
        auto x = signs[i].x;
        if (i > 0 && signs[i - 1].y == signs[i].y && signs[i].moves)
        {
            x = std::max(x, right);
        }
        const bool next = i + 1 < signs.size() && signs[i + 1].y == signs[i].y;
        if (const auto& text = signs[i].text; !text.empty())
        {
            // Half a space after what it follows, so a tempo and a meter don't read as one
            // number, while a mark a beat on leaves room.
            if (i > 0 && signs[i - 1].y == signs[i].y && right >= signs[i].x)
            {
                x = right + cell.width / 2;
            }
            const int end = x + static_cast<int>(text.size()) * cell.width;
            if (!next || signs[i + 1].x >= end)
            {
                region.under.push_back(
                    {{x, signs[i].y, end - x, cell.height}, Role::Background, 255});
                region.text.push_back(
                    {x, signs[i].y, text, {signs[i].role, Role::Background, kPlain}});
                right = end;
            }
            else
            {
                // A tick in the lower part of the row, so the next sign can still be read.
                const int line = std::max(hairline(cell), 1);
                const int height = cell.height / 3;
                region.under.push_back(
                    {{x, signs[i].y + cell.height - height, line, height}, signs[i].role, 255});
                right = x + 2 * line;
            }
            continue;
        }
        if (signs[i].tile)
        {
            const int line = std::max(hairline(cell), 1);
            region.under.push_back(
                {{x, signs[i].y, cell.width + 3 * line, cell.height}, Role::Background, 255});
            region.under.push_back(
                {{x, signs[i].y + line, cell.width + 2 * line, cell.height - 2 * line},
                 signs[i].role,
                 255});
            region.text.push_back({x + line,
                                   signs[i].y,
                                   std::u32string(1, signs[i].character),
                                   {Role::Background, Role::Background, kPlain}});
            right = x + cell.width + 3 * line;
            continue;
        }
        right = x + cell.width;
        if (const auto& label = signs[i].label; !label.empty())
        {
            const int end = right + static_cast<int>(label.size()) * cell.width;
            // A text, a meter, goes after the label rather than hiding it.
            const bool room = !next || signs[i + 1].x >= end || !signs[i + 1].text.empty();
            if (room)
            {
                region.text.push_back(
                    {right, signs[i].y, label, {signs[i].role, Role::Background, kPlain}});
                right = end;
            }
        }
        region.under.push_back({{x, signs[i].y, cell.width, cell.height}, Role::Background, 255});
        region.text.push_back({x,
                               signs[i].y,
                               std::u32string(1, signs[i].character),
                               {signs[i].role, Role::Background, kPlain}});
    }
}

void addMarkDot(Region& region, int x, int y, CellSize cell)
{
    const int side = std::max(cell.height / 4, 3);
    const int ring = std::max(hairline(cell), 1);
    const int top = y + (cell.height - side) / 2;
    region.under.push_back(
        {{x, top - ring, side + 2 * ring, side + 2 * ring}, Role::Background, 255});
    region.under.push_back({{x + ring, top, side, side}, Role::Text, 255});
}

core::TempoStrip shownTempoStrip(const core::Song& song, std::optional<core::TempoStrip> chosen)
{
    if (chosen)
        return *chosen;
    return tempoChanges(song.tempo()) ? core::TempoStrip::Small : core::TempoStrip::Hidden;
}

int tempoStripRows(core::TempoStrip strip)
{
    return strip == core::TempoStrip::Hidden  ? 0
           : strip == core::TempoStrip::Small ? 1
                                              : kLargeTempoStripRows;
}

bool tempoChanges(const core::TempoMap& tempo)
{
    const auto changes = tempo.changes();
    return std::ranges::adjacent_find(changes, std::not_equal_to{}, &core::TempoChange::tempo) !=
           changes.end();
}

void addTempoStrip(Region& region, const core::TempoMap& tempo,
                   std::span<const core::TempoRamp> ramps, core::Tick from, core::Tick to, int y,
                   int rows, const std::function<int(core::Tick)>& toX, CellSize cell)
{
    // In hundredths of a BPM, as the tempo lane's values are.
    const auto value = [](core::Tempo t) { return static_cast<int>(std::lround(t.bpm() * 100)); };
    const auto changes = tempo.changes();
    if (changes.empty())
        return;
    int low = value(changes.front().tempo);
    int high = low;
    for (const auto& change : changes)
    {
        low = std::min(low, value(change.tempo));
        high = std::max(high, value(change.tempo));
    }
    constexpr int kLeast = 2000; // 20 BPM
    if (high - low < kLeast)
    {
        const int middle = (low + high) / 2;
        low = middle - kLeast / 2;
        high = low + kLeast;
    }
    const int line = std::max(hairline(cell), 1);
    const int base = y + rows * cell.height - line; // a hairline clear of the row below
    LaneValues values{.area = {.width = toX(to),
                               .lineWidth = line,
                               .low = low,
                               .high = high,
                               .top = rows > 1 ? y + cell.height : y + 2 * line,
                               .floor = base - 2 * line},
                      .base = base,
                      .stemWidth = line,
                      .held = std::nullopt,
                      .lineRole = Role::EventSign,
                      .lineAlpha = 255,
                      .marks = {},
                      .fill = LaneFill{.role = Role::EventSign, .alpha = 60},
                      .stemGap = 3 * line};
    // A ramp's colour runs from its start to its end, where its last tempo is held as any is.
    const auto lineFrom = [&](core::Tick tick) -> std::optional<Role>
    {
        const bool ramp =
            std::ranges::any_of(ramps, [&](const core::TempoRamp& r)
                                { return !r.muted && r.start <= tick && tick < r.end(); });
        return ramp ? std::optional{Role::Accent} : std::nullopt;
    };
    const auto mark = [&](core::Tick tick, core::Tempo at, bool stem)
    {
        const auto line = lineFrom(tick);
        return LaneMark{.x = toX(tick),
                        .value = value(at),
                        .holds = true,
                        .stem = stem,
                        .role = line.value_or(Role::EventSign),
                        .stemAlpha = 150,
                        .dot = LaneDot::None,
                        .dotSize = 0,
                        .line = line};
    };
    std::map<core::Tick, LaneMark> marks;
    for (std::size_t i = 0; i < changes.size() && changes[i].tick < to; ++i)
    {
        const auto& change = changes[i];
        if (change.tick < from)
        {
            values.held = value(change.tempo);
            continue;
        }
        if (i > 0 && change.tempo == changes[i - 1].tempo)
            continue;
        marks.emplace(change.tick, mark(change.tick, change.tempo, i > 0));
    }
    values.heldLine = lineFrom(from);
    // Where a ramp starts or ends without changing the tempo, the colour changes all the same.
    for (const auto& ramp : ramps)
        for (const auto edge : {ramp.start, ramp.end()})
            if (!ramp.muted && edge >= from && edge < to)
                marks.try_emplace(edge, mark(edge, tempo.tempoAt(edge), false));
    for (const auto& [tick, each] : marks)
        values.marks.push_back(each);
    addLaneValues(region, values);
    if (rows < 2)
        return;
    // As far as the strip shows: to its end, or the region's edge where it has one.
    const int edge = region.bounds.width > 0 ? std::min(toX(to), region.bounds.width) : toX(to);
    for (std::size_t i = 0; i < changes.size() && changes[i].tick < to; ++i)
    {
        // A stretch runs on through repeats of its tempo, to the next change of it.
        if (i > 0 && changes[i].tempo == changes[i - 1].tempo)
            continue;
        auto next = i + 1;
        while (next < changes.size() && changes[next].tempo == changes[i].tempo)
            ++next;
        const auto end = next < changes.size() ? std::min(changes[next].tick, to) : to;
        if (end <= from)
            continue;
        const int x0 = toX(std::max(changes[i].tick, from)) + 2 * line;
        const int x1 = std::min(toX(end), edge);
        auto text = decodeUtf8(ConductorLaneSource::bpmText(value(changes[i].tempo)));
        const int width = static_cast<int>(text.size()) * cell.width;
        if (x1 - x0 < width + cell.width)
            continue;
        region.text.push_back({x0,
                               values.area.y(value(changes[i].tempo)) - cell.height,
                               std::move(text),
                               {Role::Dim, Role::Background, kPlain}});
    }
}

void addKeyStrip(Region& region, const core::Song& song, core::Tick from, core::Tick to, int y,
                 const std::function<int(core::Tick)>& toX, CellSize cell)
{
    constexpr std::uint8_t kBlock = 40;
    const int line = std::max(hairline(cell), 1);
    const int edge = region.bounds.width > 0 ? std::min(toX(to), region.bounds.width) : toX(to);
    const auto keys = song.keys();
    for (std::size_t i = 0; i < keys.size();)
    {
        auto next = i + 1;
        const auto& [start, key] = keys[i];
        const auto sectionEnd = song.sectionStart(song.sectionAt(start) + 1);
        while (next < keys.size() && keys[next].tick < sectionEnd && keys[next].key == key)
            ++next;
        const auto end = next < keys.size() ? std::min(keys[next].tick, sectionEnd) : sectionEnd;
        i = next;
        if (!key || end <= from || start >= to)
            continue;
        // A hairline after the line at its start, and one before the next block.
        const int x0 = toX(std::max(start, from)) + line;
        const int x1 = std::min(toX(std::min(end, to)), edge);
        if (x1 <= x0)
            continue;
        region.under.push_back(
            {{x0, y + 2 * line, x1 - x0, cell.height - 3 * line}, Role::Note, kBlock});
        auto name = decodeUtf8(key->text());
        const auto room = static_cast<std::size_t>(std::max(x1 - x0 - line, 0) / cell.width);
        if (name.size() > room)
        {
            if (room < key->tonicName.size() + 1)
                continue;
            name.resize(room - 1);
            name += U'\u2026';
        }
        region.text.push_back(
            {x0 + line, y, std::move(name), {Role::Note, Role::Background, kBold}});
    }
}

namespace
{

// A chord's name as the lane shows it.
std::u32string laneName(const core::LaneChord& chord, const core::Song& song,
                        std::optional<core::TrackId> track, core::OwnChords own,
                        const core::GuessedKey& guessed)
{
    const auto* key =
        core::chordSpellingKey(song, track, chord.start, guessed ? guessed(chord.start) : nullptr);
    return decodeUtf8(core::chordText(chord.chord, key, own));
}

// The chords as shown where a bar's are too close to name: in each bar where a chord starts with
// no room for its name, the one heard for half the bar or more over the whole bar, or none.
std::vector<core::LaneChord> byBar(std::span<const core::LaneChord> chords,
                                   const core::MeterMap& meter, core::Tick from, core::Tick to,
                                   const std::function<bool(const core::LaneChord&)>& fits)
{
    std::vector<core::LaneChord> shown;
    auto next = std::ranges::find_if(chords, [&](const auto& c) { return c.end > from; });
    if (next == chords.end())
        return shown;
    for (auto bar = meter.toBarBeatTick(std::max(next->start, from)).bar;
         meter.barStart(bar) < to && next != chords.end(); ++bar)
    {
        const auto start = meter.barStart(bar);
        const auto end = meter.barStart(bar + 1);
        auto after = next;
        while (after != chords.end() && after->start < end)
            ++after;
        const bool crowded =
            std::any_of(next, after, [&](const auto& c) { return c.start >= start && !fits(c); });
        if (!crowded)
        {
            for (auto c = next; c != after; ++c)
            {
                if (c->start >= start)
                    shown.push_back(*c);
                // One carried in, where the bar before didn't show it.
                else if (shown.empty() || shown.back().end <= start)
                    shown.push_back({start, c->end, c->chord});
            }
        }
        else
        {
            // What's carried in from before stops at the bar.
            if (!shown.empty() && shown.back().end > start)
                shown.back().end = start;
            const core::LaneChord* most = nullptr;
            core::Tick longest = 0;
            for (auto c = next; c != after; ++c)
            {
                const auto heard = std::min(c->end, end) - std::max(c->start, start);
                if (heard > longest)
                {
                    longest = heard;
                    most = &*c;
                }
            }
            if (most != nullptr && 2 * longest >= end - start)
                shown.push_back({start, end, most->chord});
        }
        // The last may carry on into the next bar.
        next = after;
        if (next != chords.begin() && std::prev(next)->end > end)
            --next;
    }
    // One held across bars is one.
    std::vector<core::LaneChord> joined;
    for (auto& chord : shown)
    {
        if (chord.end <= chord.start)
            continue;
        if (!joined.empty() && joined.back().end == chord.start &&
            joined.back().chord == chord.chord)
            joined.back().end = chord.end;
        else
            joined.push_back(std::move(chord));
    }
    return joined;
}

} // namespace

void addChordStrip(Region& region, std::span<const core::LaneChord> chords, const core::Song& song,
                   std::optional<core::TrackId> track, core::Tick from, core::Tick to, int y,
                   const std::function<int(core::Tick)>& toX, CellSize cell, core::OwnChords own,
                   bool bars, const core::GuessedKey& guessed)
{
    constexpr std::uint8_t kBlock = 120;
    const int line = std::max(hairline(cell), 1);
    const int edge = region.bounds.width > 0 ? std::min(toX(to), region.bounds.width) : toX(to);
    // The cells a chord's name has, from where it starts or comes into view to where it ends.
    const auto room = [&](const core::LaneChord& chord)
    {
        const int x0 = toX(std::max(chord.start, from)) + line;
        const int x1 = std::min(toX(std::min(chord.end, to)), edge);
        return static_cast<std::size_t>(std::max(x1 - x0 - line, 0) / cell.width);
    };
    std::vector<core::LaneChord> barred;
    if (bars)
    {
        barred =
            byBar(chords, track ? song.meter(*track) : song.meter(), from, to,
                  [&](const core::LaneChord& chord)
                  { return laneName(chord, song, track, own, guessed).size() <= room(chord); });
        chords = barred;
    }
    // Where a chord starts as the one before ends, a gap a third of a cell wide shows the change
    // (asked for on trial, 24 December 2026): a hairline's was too thin to see.
    const int gap = std::max(2 * line, cell.width / 3);
    for (std::size_t i = 0; i < chords.size(); ++i)
    {
        const auto& chord = chords[i];
        if (chord.end <= from || chord.start >= to)
            continue;
        const int x0 = toX(std::max(chord.start, from)) + line;
        int x1 = std::min(toX(std::min(chord.end, to)), edge);
        if (i + 1 < chords.size() && chords[i + 1].start <= chord.end && chords[i + 1].start < to)
            x1 = std::min(x1, toX(chords[i + 1].start) + line - gap);
        if (x1 <= x0)
            continue;
        region.under.push_back(
            {{x0, y + 2 * line, x1 - x0, cell.height - 3 * line}, Role::Density2, kBlock});
        auto name = laneName(chord, song, track, own, guessed);
        const auto cells = room(chord);
        if (name.size() > cells)
        {
            // Its root: a letter, and a sharp or flat after it.
            const std::size_t root =
                name.size() > 1 && (name[1] == U'#' || name[1] == U'b' || name[1] == U'\u266F' ||
                                    name[1] == U'\u266D')
                    ? 2
                    : 1;
            if (cells < root + 1)
                continue;
            name.resize(cells - 1);
            name += U'\u2026';
        }
        region.text.push_back(
            {x0 + line, y, std::move(name), {Role::Density4, Role::Background, kBold}});
    }
}

void addRangeBracket(Region& region, const RangeBracket& bracket, int bottom, CellSize cell)
{
    if (bracket.x1 <= bracket.x0)
        return;
    const int thick = std::max(hairline(cell), 2);
    if (bracket.lifted)
        bottom -= 2 * thick;
    const int y = bottom - thick;
    if (bracket.dashed)
    {
        // Dashes from its start, half a cell long with a quarter between.
        const int dash = std::max(cell.width / 2, 2);
        const int gap = std::max(cell.width / 4, 1);
        for (int x = bracket.x0; x < bracket.x1; x += dash + gap)
            region.over.push_back(
                {{x, y, std::min(dash, bracket.x1 - x), thick}, bracket.role, 255});
    }
    else
        region.over.push_back({{bracket.x0, y, bracket.x1 - bracket.x0, thick}, bracket.role, 255});
    const int cap = std::max(cell.height / 3, thick);
    if (bracket.startShown)
        region.over.push_back({{bracket.x0, bottom - cap, thick, cap}, bracket.role, 255});
    if (bracket.endShown)
        region.over.push_back({{bracket.x1 - thick, bottom - cap, thick, cap}, bracket.role, 255});
}

void addRangeBrackets(Region& region, const core::ArmedSpans& ranges, core::Tick left,
                      core::Tick right, const std::function<int(core::Tick)>& toX, int width,
                      int bottom, CellSize cell)
{
    const auto bracket = [&](core::ArmedSpan span) -> std::optional<RangeBracket>
    {
        if (span.to <= left || span.from >= right)
            return std::nullopt;
        return RangeBracket{span.from >= left ? toX(span.from) : 0,
                            span.to <= right ? toX(span.to) : width, span.from >= left,
                            span.to <= right};
    };
    if (ranges.punch)
    {
        if (auto punch = bracket(*ranges.punch))
        {
            punch->role = ranges.punchOn ? Role::IndicatorArm : Role::Dim;
            addRangeBracket(region, *punch, bottom, cell);
        }
    }
    if (ranges.loop)
    {
        if (auto loop = bracket(*ranges.loop))
        {
            loop->role = ranges.loopOn ? Role::Accent : Role::Dim;
            loop->dashed = false;
            loop->lifted = ranges.punch && ranges.punch->from < ranges.loop->to &&
                           ranges.loop->from < ranges.punch->to;
            addRangeBracket(region, *loop, bottom, cell);
        }
    }
}

std::string padText(std::string text, std::size_t width, bool alignRight)
{
    const auto length = decodeUtf8(text).size();
    if (length >= width)
    {
        return text;
    }
    const std::string padding(width - length, ' ');
    return alignRight ? padding + text : text + padding;
}

namespace
{

std::string meterText(core::TimeSignature signature)
{
    return std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator);
}

// Text cut short with an ellipsis at a number of characters.
std::string cutText(const std::string& text, std::size_t most)
{
    auto characters = decodeUtf8(text);
    if (characters.size() <= most)
    {
        return text;
    }
    characters.resize(most - 1);
    characters += U'…';
    return encodeUtf8(characters);
}

constexpr std::size_t kSectionNameWidth = 16;
constexpr std::size_t kTrackNameWidth = 32; // as the Tracks view's Name column
constexpr std::size_t kPortNameWidth = 24;  // as its Output column
constexpr std::size_t kMeterWidth = 5;      // up to 12/16

} // namespace

std::string whenText(core::MetronomeSettings::When when)
{
    using enum core::MetronomeSettings::When;
    return when == Off ? "off" : when == Recording ? "while recording" : "always";
}

std::string countInText(const core::CountInSettings& countIn)
{
    const auto count = [](int n, std::string_view one)
    { return std::to_string(n) + " " + std::string{one} + (n == 1 ? "" : "s"); };
    switch (countIn.mode)
    {
    case core::CountInSettings::Mode::None:
        break;
    case core::CountInSettings::Mode::CountIn:
        return "Count-in " +
               (countIn.beats > 0 ? count(countIn.beats, "beat") : count(countIn.bars, "bar"));
    case core::CountInSettings::Mode::PreRoll:
        return "Pre-roll " + (countIn.preRollBeats > 0 ? count(countIn.preRollBeats, "beat")
                                                       : count(countIn.preRollBars, "bar"));
    }
    return "No count-in";
}

PlaceParts placeParts(const core::Song& song, const core::MeterMap& meter, core::Tick tick)
{
    // The song's last place is the widest a place in it needs; a time past it, its own.
    const auto last = std::max(song.end(), tick);
    const auto time = [&](core::Tick at) { return songTime(song.tempo().toTime(at)); };
    auto position = positionText(meter, tick);
    auto clock = time(tick);
    const auto positionWidth = decodeUtf8(positionText(meter, last)).size();
    const auto timeWidth = decodeUtf8(time(last)).size();
    return {padText(std::move(position), positionWidth, true),
            padText(std::move(clock), timeWidth, true),
            padText(meterText(meter.signatureAt(tick)), kMeterWidth, false)};
}

std::string tempoText(const core::Song& song, core::Tick tick)
{
    std::size_t widest = 0;
    for (const auto& change : song.tempo().changes())
    {
        widest = std::max(widest, core::bpmText(change.tempo).size());
    }
    return padText(core::bpmText(song.tempo().tempoAt(tick)), widest, true) + " BPM";
}

std::string sectionText(const core::Song& song, core::Tick tick, std::size_t most)
{
    most = std::clamp<std::size_t>(most, 2, kSectionNameWidth);
    std::size_t longest = 0;
    for (const auto& section : song.sections())
    {
        longest = std::max(longest, decodeUtf8(section->name()).size());
    }
    longest = std::min(longest, most);
    return padText(cutText(song.sections()[song.sectionAt(tick)]->name(), most), longest, false);
}

Region labelledBar(const std::vector<BarPair>& left, const std::vector<BarPair>& right, Rect bounds,
                   int width, CellSize cell)
{
    constexpr std::size_t kBetween = 3; // spaces between one pair and the next
    const auto spacing = BarSpacing::forCell(cell);
    const auto room =
        cell.width > 0 ? static_cast<std::size_t>(
                             std::max((width - 2 * spacing.margin - spacing.gap) / cell.width, 0))
                       : std::size_t{0};
    const auto length = [](const BarPair& pair)
    {
        return decodeUtf8(pair.label).size() +
               (pair.value.empty() ? 0 : 1 + decodeUtf8(pair.value).size());
    };
    // Shown unless it's among those left out: those dropped at `dropped` or higher.
    const auto shown = [](const BarPair& pair, int dropped)
    { return pair.drop == 0 || pair.drop < dropped; };
    const auto needs = [&](int dropped)
    {
        std::size_t total = 0;
        for (const auto* group : {&left, &right})
        {
            std::size_t count = 0;
            for (const auto& pair : *group)
            {
                if (shown(pair, dropped))
                {
                    total += length(pair) + (count++ > 0 ? kBetween : 0);
                }
            }
        }
        return total;
    };
    // Leaving out the first to go, then the next, until it fits or only what stays is left.
    int highest = 0;
    for (const auto* group : {&left, &right})
    {
        for (const auto& pair : *group)
        {
            highest = std::max(highest, pair.drop);
        }
    }
    int dropped = highest + 1; // nothing left out
    while (dropped > 1 && needs(dropped) > room)
    {
        --dropped;
    }
    const Style label{Role::Dim, Role::Bar, kPlain};
    Bar bar;
    const auto add = [&](std::vector<Segment>& segments, const std::vector<BarPair>& pairs)
    {
        for (const auto& pair : pairs)
        {
            if (!shown(pair, dropped))
            {
                continue;
            }
            if (!segments.empty())
            {
                segments.push_back({std::string(kBetween, ' '), kBarText});
            }
            segments.push_back({pair.label, label});
            if (!pair.value.empty())
            {
                segments.push_back({" " + pair.value, kBarText});
            }
        }
    };
    add(bar.left, left);
    add(bar.right, right);
    auto region = layoutBar(bar, width, cell, spacing);
    region.bounds = bounds;
    return region;
}

std::vector<BarPair> trackPairs(const core::Song& song, std::size_t track)
{
    const auto tracks = song.tracks();
    std::size_t longestName = 0;
    std::size_t longestPort = 0;
    for (const auto& each : tracks)
    {
        longestName = std::max(longestName, decodeUtf8(each->name).size());
        longestPort =
            std::max(longestPort, decodeUtf8(each->port.empty() ? "Default" : each->port).size());
    }
    const auto numberWidth = std::string{"Track :"}.size() + std::to_string(tracks.size()).size();
    if (track == 0 || track > tracks.size())
    {
        return {{padText("Track 0:", numberWidth, false), "Conductor"}};
    }
    const auto& shown = *tracks[track - 1];
    std::vector<BarPair> pairs{{padText("Track " + std::to_string(track) + ":", numberWidth, false),
                                padText(shown.name, std::min(longestName, kTrackNameWidth), false)},
                               {"Channel:", padText(std::to_string(shown.channel), 2, true)},
                               {"Output:", padText(shown.port.empty() ? "Default" : shown.port,
                                                   std::min(longestPort, kPortNameWidth), false)}};
    // Last, as they come and go from track to track.
    if (shown.quantize.on)
    {
        pairs.push_back({"Quantise:", quantizeSummary(shown), kDropQuantise});
    }
    const auto& setup = shown.programSetup;
    if (setup.program)
    {
        pairs.push_back({"Program:", std::to_string(*setup.program), kDropProgram});
    }
    if (setup.bankMsb || setup.bankLsb)
    {
        const auto part = [](std::optional<std::uint8_t> value)
        { return value ? std::to_string(*value) : std::string{"-"}; };
        pairs.push_back({"Bank:", part(setup.bankMsb) + "/" + part(setup.bankLsb), kDropBank});
    }
    return pairs;
}

std::vector<BarPair> cursorPlacePairs(const core::Song& song, const core::MeterMap& meter,
                                      core::Tick tick, std::optional<core::TrackId> track)
{
    auto parts = placeParts(song, meter, tick);
    const auto ownIn = [&](std::size_t section)
    {
        const auto* content = song.sections()[section]->content(*track);
        return content != nullptr && content->meter.has_value();
    };
    // Only for a track with a meter of its own somewhere, so other songs lose no room; as wide
    // in every section, so nothing moves going from one to the next.
    if (track &&
        std::ranges::any_of(std::views::iota(std::size_t{0}, song.sections().size()), ownIn))
    {
        parts.meter = padText(meterText(meter.signatureAt(tick)) +
                                  (ownIn(song.sectionAt(tick)) ? " own" : ""),
                              kMeterWidth + 4, false);
    }
    return {{"Position:", std::move(parts.position)},
            {"Time:", std::move(parts.time)},
            {"Meter:", std::move(parts.meter)}};
}

Region trackBarRegion(const core::Song& song, std::size_t track, std::optional<core::Tick> tick,
                      const core::MeterMap& meter, Rect bounds, int width, CellSize cell)
{
    std::vector<BarPair> right;
    if (tick)
    {
        // The section and its bars, which vary, before the cursor's place, whose widths are
        // fixed, so nothing to their right moves.
        const auto section = song.sectionAt(*tick);
        const auto first = meter.toBarBeatTick(song.sectionStart(section)).bar;
        const auto last = meter.toBarBeatTick(song.sectionStart(section + 1) - 1).bar;
        right.push_back({"Section:", song.sections()[section]->name(), kDropSection});
        right.push_back({"Bars:", std::to_string(first) + "–" + std::to_string(last), kDropBars});
        const auto id = track > 0 && track <= song.tracks().size()
                            ? std::optional{song.tracks()[track - 1]->id()}
                            : std::nullopt;
        std::ranges::move(cursorPlacePairs(song, meter, *tick, id), std::back_inserter(right));
    }
    return labelledBar(trackPairs(song, track), right, bounds, width, cell);
}

std::optional<std::string> rampEventEditRefusal(const core::Song& song, core::TrackId track,
                                                const core::EventList& changed)
{
    const auto ramps = song.ramps(track);
    if (const auto index = core::changedRampPoints(song.events(track), changed, ramps))
    {
        return "That would change the protected " + laneTitle(ramps[*index].lane) + " ramp in " +
               song.track(track)->name + "; , c R makes it ordinary events first";
    }
    return std::nullopt;
}

std::optional<std::string> targetEditRefusal(const core::Song& song, const core::EditTarget& target,
                                             const core::EventList& changed)
{
    const auto span = core::targetSpan(song, target);
    if (!target.take)
        return rampEventEditRefusal(song, target.track, changed);
    if (!span)
        return "That take is gone";
    const auto [from, to] = *span;
    if (std::ranges::all_of(changed.all(), [&](const core::Event& event)
                            { return event.tick >= from && event.tick < to; }))
        return std::nullopt;
    const auto& meter = song.meter(target.track);
    const auto first = meter.toBarBeatTick(from).bar;
    const auto last = meter.toBarBeatTick(to - 1).bar;
    return "Outside take " + std::to_string(target.take->take) + ", " +
           (first == last ? "bar " + std::to_string(first)
                          : "bars " + std::to_string(first) + "–" + std::to_string(last));
}

int pitchBefore(const core::EventList& events, core::Tick at)
{
    constexpr int kMiddleC = 60;
    std::optional<std::pair<core::Tick, int>> last;
    for (const auto& event : events.all())
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        if (note == nullptr || event.tick >= at)
            continue;
        if (!last || event.tick > last->first ||
            (event.tick == last->first && note->pitch < last->second))
            last = {event.tick, note->pitch};
    }
    return last ? last->second : kMiddleC;
}

std::variant<core::EventList, std::string>
addedToTake(const core::Song& song, const core::EditTarget& take, std::vector<core::Event> added)
{
    const auto events = core::targetEvents(song, take);
    const auto& meter = song.meter(take.track);
    for (const auto& event : added)
    {
        if (auto why = overlap(*events, std::nullopt, event, meter,
                               core::spellingKey(song, take.track, event.tick)))
            return std::move(*why);
    }
    auto merged = core::merged(*events, std::move(added));
    if (auto why = targetEditRefusal(song, take, merged))
        return std::move(*why);
    return merged;
}

std::string takeEditRefusal(const core::Song&, const core::EditTarget&)
{
    return "Not while editing a take";
}

std::string laneTitle(const core::Lane& lane)
{
    switch (lane.kind)
    {
    case core::Lane::Kind::Controller:
    {
        const auto name = core::controllerName(lane.controller);
        return std::to_string(lane.controller) + (name.empty() ? "" : " " + name);
    }
    case core::Lane::Kind::PitchBend:
        return "Pitch bend";
    case core::Lane::Kind::Pressure:
        return "Aftertouch";
    case core::Lane::Kind::Tempo:
        return "Tempo";
    case core::Lane::Kind::Velocity:
        break;
    }
    return "Velocity";
}

std::string shapeName(core::ControllerRamp::Shape shape)
{
    for (const auto& [each, name] : kRampShapes)
    {
        if (each == shape)
        {
            return std::string{name};
        }
    }
    return "Linear";
}

Inspection rampInspection(const core::ControllerRamp& ramp, const core::MeterMap& meter)
{
    Inspection result;
    result.kind = "Ramp";
    // Dim but while its draft is open, as every inspector's values are (decided 17 November
    // 2026, after use), which the drawing sees to.
    const auto add =
        [&](std::string heading, std::string value, std::string editText = {}, bool editable = true)
    {
        result.fields.push_back({.heading = std::move(heading),
                                 .value = std::move(value),
                                 .editable = editable,
                                 .editText = std::move(editText)});
    };
    const bool tempo = ramp.lane.kind == core::Lane::Kind::Tempo;
    if (tempo)
    {
        result.kind = "Tempo ramp";
    }
    const auto value = [&](int v)
    { return tempo ? ConductorLaneSource::bpmText(v) : std::to_string(v); };
    add("Start", positionText(meter, ramp.start));
    add("End", positionText(meter, ramp.end()));
    add("From", value(ramp.from));
    add("To", value(ramp.to));
    add("Shape", shapeName(ramp.shape));
    auto& shape = result.fields.back();
    for (const auto& [each, name] : rampShapes(ramp.lane))
    {
        shape.choices.emplace_back(name);
    }
    // The curve's amount always in its place, so the fields after it don't move as the shape
    // changes (decided 17 November 2026, after use); a dash, and passed over, for another shape.
    if (ramp.shape == core::ControllerRamp::Shape::Curve)
    {
        add("Amount", (ramp.amount > 0 ? "+" : "") + std::to_string(ramp.amount),
            std::to_string(ramp.amount));
    }
    else
    {
        add("Amount", "-", {}, false);
    }
    add("Density", std::to_string(ramp.density) + " a quarter", std::to_string(ramp.density));
    if (!tempo)
    {
        result.fields.push_back({"Controller", laneTitle(ramp.lane)});
    }
    return result;
}

std::span<const std::pair<core::ControllerRamp::Shape, std::string_view>>
rampShapes(const core::Lane& lane)
{
    const std::span all{kRampShapes};
    return lane.kind == core::Lane::Kind::Tempo ? all.first(3) : all;
}

std::optional<std::string> shorteningCuts(const core::Song& song, std::size_t section,
                                          std::int64_t bars)
{
    if (bars >= 0 || section >= song.sections().size())
    {
        return std::nullopt;
    }
    const auto& meter = song.sections()[section]->meter();
    const auto last = meter.toBarBeatTick(song.sections()[section]->length() - 1).bar;
    if (last + bars < 1)
    {
        return std::nullopt;
    }
    const auto end = song.sectionStart(section) + meter.barStart(last + bars + 1);
    if (const auto ramp = song.rampAcross(end))
    {
        return rampCutText(song, *ramp);
    }
    return std::nullopt;
}

SectionRange sectionsFrom(const core::Song& song, core::Tick tick, int count)
{
    SectionRange range;
    range.first = song.sectionAt(tick);
    range.count = std::min(static_cast<std::size_t>(std::max(count, 1)),
                           song.sections().size() - range.first);
    range.from = song.sectionStart(range.first);
    range.to = song.sectionStart(range.first + range.count);
    return range;
}

std::optional<std::string> sectionDescription(std::string_view op)
{
    if (op == "operator-delete")
    {
        return "this section, taken out of the song";
    }
    if (op == "operator-yank")
    {
        return "this section, as a section";
    }
    return std::nullopt;
}

std::string sectionsText(const core::Song& song, const SectionRange& range)
{
    const auto& name = song.sections()[range.first]->name();
    return range.count == 1 ? name : std::to_string(range.count) + " sections from " + name;
}

std::string barsText(const core::MeterMap& meter, core::Tick from, core::Tick to)
{
    const auto first = meter.toBarBeatTick(from).bar;
    const auto last = meter.toBarBeatTick(std::max(to - 1, from)).bar;
    return first == last ? "bar " + std::to_string(first)
                         : "bars " + std::to_string(first) + "–" + std::to_string(last);
}

std::pair<core::Tick, core::Tick> beatSpan(const core::MeterMap& meter, core::Tick at)
{
    auto beat = meter.toBarBeatTick(at);
    beat.tick = 0;
    const auto from = meter.toTick(beat).value();
    return {from, meter.beatAtOrAfter(from + 1)};
}

std::optional<core::EventQuery> queryFor(const core::EventData& data)
{
    core::EventQuery query;
    if (const auto* note = std::get_if<core::Note>(&data))
    {
        query.pitch = note->pitch;
    }
    else if (const auto* change = std::get_if<core::ControlChange>(&data))
    {
        query.kind = core::EventQuery::Kind::Controller;
        query.controller = change->controller;
    }
    else if (std::holds_alternative<core::PitchBend>(data))
    {
        query.kind = core::EventQuery::Kind::Bend;
    }
    else
    {
        return std::nullopt;
    }
    return query;
}

std::optional<std::string> describeTimeRange(std::string_view motion)
{
    constexpr std::array<std::pair<std::string_view, std::string_view>, 22> kRanges{{
        {"cursor-match-next", "to the next match"},
        {"object-match", "the next match"},
        {"cursor-match-previous", "from the match before"},
        {"search-next", "to the next match"},
        {"search-previous", "from the match before"},
        {"cursor-mark", "to the mark"},
        {"find-next", "through the next note named"},
        {"find-previous", "from the note named before"},
        {"find-repeat", "to the note found again"},
        {"find-repeat-back", "to the note found again, the other way"},
        {"cursor-find-next", "to the note found"},
        {"cursor-find-previous", "from the note found"},
        {"cursor-bar-line-next", "to the next bar line"},
        {"cursor-bar-line-previous", "from the bar line before"},
        {"cursor-section-next", "to the next section"},
        {"cursor-section-previous", "from the section's start"},
        {"cursor-label-next", "to the next label"},
        {"cursor-label-previous", "from the label before"},
        {"cursor-join-next", "to the next join"},
        {"cursor-join-previous", "from the join before"},
        {"go-last", "to the end of the song"},
        {"go-first", "from the start of the song"},
    }};
    const auto it =
        std::ranges::find(kRanges, motion, &std::pair<std::string_view, std::string_view>::first);
    return it == kRanges.end() ? std::nullopt : std::optional{std::string{it->second}};
}

std::string eventCount(std::size_t events)
{
    return events == 1 ? std::string{"1 event"} : std::to_string(events) + " events";
}

std::string putWhat(std::size_t events, std::size_t ramps, std::size_t chords)
{
    const auto counted = [](std::size_t n, std::string_view one, std::string_view many)
    { return n == 1 ? "a " + std::string{one} : std::to_string(n) + " " + std::string{many}; };
    std::vector<std::string> parts;
    if (events > 0 || (ramps == 0 && chords == 0))
        parts.push_back(eventCount(events));
    if (ramps > 0)
        parts.push_back(counted(ramps, "ramp", "ramps"));
    if (chords > 0)
        parts.push_back(counted(chords, "chord object", "chord objects"));
    std::string text;
    for (std::size_t i = 0; i < parts.size(); ++i)
        text += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
    return text;
}

std::string rampsLeftAlone(std::size_t ramps)
{
    return ramps == 1 ? std::string{"a ramp left alone"}
                      : std::to_string(ramps) + " ramps left alone";
}

} // namespace modal::ui
