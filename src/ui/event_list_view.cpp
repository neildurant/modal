// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_object.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/cell_grid.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_list_view.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/lane_source.hpp>
#include <modal/ui/musical_time.hpp>
#include <modal/ui/time_motions.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/view_state.hpp>
#include <modal/ui/window_commands.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace modal::ui
{

namespace
{

constexpr Style kPlainText{Role::Text, Role::Background, kPlain};
constexpr Style kDimText{Role::Dim, Role::Background, kPlain};
constexpr Style kHeading{Role::BarText, Role::Bar, kPlain};
constexpr Style kCursor{Role::CursorText, Role::Cursor, kPlain};

// The columns' headings and widths in cells, with two spaces after each, and whether
// they're right-justified, as numbers are.
struct ColumnInfo
{
    const char* heading;
    int width;
    bool right;
};

constexpr std::array<ColumnInfo, kColumnCount> kColumns{{
    {"Position", 0, false}, // as wide as the song's positions need
    {"Event", 13, false},
    {"Data", 18, false},
    {"Vel/Value", 11, true},
    {"Length", 19, false},
    {"Release", 9, true},
}}; // all within the smallest window, 80 cells

// Where text starts in a column: at its left, or right-justified to two cells before the
// next column.
int textX(int x, int width, bool right, std::string_view text)
{
    return right ? x + width - 2 - static_cast<int>(decodeUtf8(text).size()) : x;
}

constexpr int kMargin = 1; // a cell before the first column

// A command that takes a count, and one that works only at the : prompt.
constexpr CommandInfo counted(std::string_view name, std::string_view description)
{
    return {.name = name, .description = description, .count = true};
}

// A motion, which also takes a count.
constexpr CommandInfo motion(std::string_view name, std::string_view description)
{
    return {.name = name, .description = description, .count = true, .motion = true};
}

// A command that reads differently in the event list, saying what it does there.
constexpr CommandInfo inList(CommandInfo info, std::string_view there)
{
    info.here[static_cast<std::size_t>(Where::EventList)] = there;
    return info;
}

constexpr std::array kCommands{
    motion("cursor-left", "Move to the field before, or the bar before"),
    motion("cursor-right", "Move to the next field, or the next bar"),
    motion("cursor-down", "Move down an event"),
    motion("cursor-up", "Move up an event"),
    CommandInfo{.name = "cursor-first",
                .description = "Move to the first field, or the first bar",
                .motion = true},
    CommandInfo{.name = "cursor-last",
                .description = "Move to the last field, or the last bar",
                .motion = true},
    inList(motion("cursor-bar-next", "Move to the same place a bar on"),
           "Move to the event at or after the same place a bar on"),
    inList(motion("cursor-bar-previous", "Move to the same place a bar back"),
           "Move to the event at or after the same place a bar back"),
    inList(motion("cursor-bar-line-next", "Move to the next bar line"),
           "Move to the event at or after the next bar line"),
    inList(motion("cursor-bar-line-previous", "Move to the bar line before"),
           "Move to the event at or after the bar line before"),
    motion("cursor-chord-next", "Move to the next chord, or event"),
    motion("cursor-chord-previous", "Move to the chord, or event, before"),
    motion("cursor-section-next", "Move to the next section's start"),
    motion("cursor-section-previous", "Move to the section's start, or the one before"),
    motion("cursor-label-next", "Move to the next label"),
    motion("cursor-label-previous", "Move to the label before"),
    motion("go-first", "Go to the first event, or bar {count}"),
    motion("go-last", "Go to the end, or bar {count}"),
    inList(counted("cursor-left-scroll", "Move left, scrolling to keep the cursor in place"),
           "Move to the field before, scrolling to keep the cursor in place"),
    inList(counted("cursor-right-scroll", "Move right, scrolling to keep the cursor in place"),
           "Move to the next field, scrolling to keep the cursor in place"),
    counted("cursor-down-scroll", "Move down, scrolling to keep the cursor in place"),
    counted("cursor-up-scroll", "Move up, scrolling to keep the cursor in place"),
    counted("scroll-half-down", "Scroll down half a page"),
    counted("scroll-half-up", "Scroll up half a page"),
    counted("scroll-page-down", "Scroll down a page"),
    counted("scroll-page-up", "Scroll up a page"),
    CommandInfo{.name = "scroll-centre", .description = "Scroll the cursor to the middle"},
    counted("track-next", "Go to the next track, {count} tracks ahead"),
    counted("track-previous", "Go to the previous track, {count} tracks back"),
    CommandInfo{.name = "field-edit",
                .description = "Edit the field under the cursor, typing a value or a change"},
    CommandInfo{.name = "note-add", .description = "Add a note at the cursor"},
    counted("field-increase", "Step the field under the cursor up, {count} steps"),
    counted("field-decrease", "Step the field under the cursor down, {count} steps"),
    counted("field-increase-fine", "Step the field under the cursor up, {count} steps"),
    counted("field-decrease-fine", "Step the field under the cursor down, {count} steps"),
    counted("number-increase", "Step the field under the cursor up, {count} steps"),
    counted("number-decrease", "Step the field under the cursor down, {count} steps"),
    counted("event-delete", "Delete this event, or {count} events from it"),
    CommandInfo{.name = "inspector-edit",
                .description = "Edit the fields in the inspector: Tab and Shift-Tab go between "
                               "them, Enter sets one and Escape leaves it"},
    CommandInfo{.name = "put-merge",
                .description = "Put the yanked or deleted events over what's there, the first at "
                               "the cursor's time"},
};

// Text to show in a cell of a width, without control characters, cut short with an
// ellipsis if it's too long.
std::string fitted(std::string_view text, int width)
{
    auto characters = decodeUtf8(text);
    for (auto& c : characters)
    {
        c = c < U' ' || c == 0x7F ? U'·' : c;
    }
    if (width > 1 && static_cast<int>(characters.size()) > width - 1)
    {
        characters.resize(static_cast<std::size_t>(width - 2));
        characters += U'…';
    }
    return encodeUtf8(characters);
}

} // namespace

std::span<const CommandInfo> EventListView::commands()
{
    return kCommands;
}

EventListView::EventListView(core::Document& document, ViewHost& host)
    : document_(document)
    , host_(host)
    , track_(document.song().tracks().empty() ? 0 : 1)
    , list_(listOf(track_))
{
}

std::vector<int> EventListView::topHeights(CellSize cell) const
{
    // Keep room for exact event fields and coarse/fine note timing without moving the
    // list when the cursor crosses a conductor or non-note row.
    return {cell.height, inspectorHeight(cell) + 2 * cell.height};
}

void EventListView::resize(const WindowLayout& layout, int width, CellSize cell)
{
    layout_ = layout;
    width_ = width;
    cell_ = cell;
    follow();
}

int EventListView::viewRows() const
{
    return std::max(layout_.fullRows - 1, 1); // below the headings
}

Column EventListView::field() const
{
    const auto fields = list_.text(row_, host_.ownChords(), host_.guessed(document_.song())).fields;
    // The field kept to, or the last before it, or the first.
    Column best = fields.front();
    for (const auto f : fields)
    {
        if (f <= wanted_)
        {
            best = f;
        }
    }
    return best;
}

void EventListView::refresh()
{
    // The same time, and as far down the rows at that time as can be.
    const auto tick = list_.rows()[row_].tick;
    const auto below = row_ - list_.rowAt(tick);
    const auto tracks = document_.song().tracks().size();
    showTrack(std::min(track_, tracks), tick);
    const auto rows = list_.rows();
    while (row_ + 1 < rows.size() && rows[row_ + 1].tick == tick &&
           row_ - list_.rowAt(tick) < below)
    {
        ++row_;
    }
    follow();
}

void EventListView::showSong()
{
    top_ = 0;
    showTrack(document_.song().tracks().empty() ? 0 : 1, 0);
}

EventList EventListView::listOf(std::size_t track) const
{
    const auto& song = document_.song();
    return EventList{song,
                     track == 0 ? std::nullopt : std::optional{song.tracks()[track - 1]->id()}};
}

void EventListView::showTrack(std::size_t track, core::Tick tick)
{
    track_ = track;
    list_ = listOf(track);
    row_ = list_.rowAt(tick);
    follow();
}

std::size_t EventListView::rowAtOrBefore(core::Tick tick) const
{
    const auto after = list_.rowAt(tick + 1);
    return after > 0 ? after - 1 : 0;
}

void EventListView::showPlayhead(core::Tick playhead, Follow follow)
{
    const auto row = rowAtOrBefore(playhead);
    playheadRow_ = row;
    if (follow == Follow::Cursor)
    {
        row_ = row;
    }
    if (follow == Follow::None)
    {
        return;
    }
    // The playhead moves down to a third of the way down the view, and then the list
    // scrolls under it, so what's coming next shows, until the list's end comes into view.
    const auto rows = static_cast<std::size_t>(viewRows());
    const auto third = rows / 3;
    if (row < top_ || row > top_ + third)
    {
        const auto count = list_.rows().size();
        top_ = std::min(row > third ? row - third : 0, count > rows ? count - rows : 0);
    }
}

std::size_t EventListView::markRow(const core::Mark& mark) const
{
    // The row at its time; of the events there, its note, or without a pitch the first.
    const auto rows = list_.rows();
    const auto first = list_.rowAt(mark.tick);
    for (auto r = first; r < rows.size() && rows[r].tick == mark.tick; ++r)
    {
        if (rows[r].kind != RowKind::Event || !list_.track())
        {
            continue;
        }
        if (mark.pitch == core::Mark::kNoPitch)
        {
            return r;
        }
        const auto& data = document_.song().events(*list_.track())[rows[r].index].data;
        if (const auto* note = std::get_if<core::Note>(&data); note && note->pitch == mark.pitch)
        {
            return r;
        }
    }
    return first;
}

void EventListView::setCursor(const SongCursor& cursor)
{
    // The cursor's track (the conductor's list for none), at the row at its time; the row of
    // a note there of its pitch, if there's one, so coming back from another view lands on the
    // note it left.
    std::size_t track = 0;
    if (cursor.track)
    {
        const auto tracks = document_.song().tracks();
        const auto it =
            std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == *cursor.track; });
        track = it != tracks.end() ? static_cast<std::size_t>(it - tracks.begin()) + 1 : track_;
    }
    showTrack(track, cursor.tick);
    const auto rows = list_.rows();
    for (auto r = row_; r < rows.size() && rows[r].tick == cursor.tick; ++r)
    {
        if (rows[r].kind != RowKind::Event)
        {
            continue;
        }
        const auto& data = document_.song().events(*list_.track())[rows[r].index].data;
        if (const auto* note = std::get_if<core::Note>(&data); note && note->pitch == cursor.pitch)
        {
            row_ = r;
            break;
        }
    }
    follow();
}

void EventListView::stopPlayhead(std::optional<core::Tick> cursorTo)
{
    playheadRow_.reset();
    if (cursorTo)
    {
        row_ = rowAtOrBefore(*cursorTo);
    }
    follow();
}

const core::MeterMap& EventListView::cursorMeter() const
{
    return list_.meter();
}

SongCursor EventListView::cursor() const
{
    const auto& r = list_.rows()[row_];
    SongCursor cursor{.track = list_.track(), .tick = r.tick, .pitch = std::nullopt};
    // On a chord object, its lowest note, so the piano roll lands on it.
    if (r.kind == RowKind::Chord)
    {
        const auto voicings = document_.song().chordVoicings(*cursor.track);
        if (!voicings[r.index].empty())
            cursor.pitch = static_cast<std::uint8_t>(voicings[r.index].front());
    }
    if (r.kind == RowKind::Event)
    {
        if (const auto* note =
                std::get_if<core::Note>(&document_.song().events(*list_.track())[r.index].data))
        {
            cursor.pitch = note->pitch;
        }
    }
    return cursor;
}

void EventListView::moveRows(std::int64_t by)
{
    const auto last = static_cast<std::int64_t>(list_.rows().size()) - 1;
    row_ = static_cast<std::size_t>(
        std::clamp(static_cast<std::int64_t>(row_) + by, std::int64_t{0}, last));
}

void EventListView::moveFields(int by)
{
    const auto fields = list_.text(row_, host_.ownChords(), host_.guessed(document_.song())).fields;
    const auto at = std::ranges::find(fields, field()) - fields.begin();
    const auto to =
        std::clamp<std::ptrdiff_t>(at + by, 0, static_cast<std::ptrdiff_t>(fields.size()) - 1);
    wanted_ = fields[static_cast<std::size_t>(to)];
}

void EventListView::follow()
{
    const auto rows = static_cast<std::size_t>(viewRows());
    const auto count = list_.rows().size();
    top_ = std::min(top_, count > rows ? count - rows : 0);
    if (row_ < top_)
    {
        top_ = row_;
    }
    else if (row_ >= top_ + rows)
    {
        top_ = row_ - rows + 1;
    }
}

void EventListView::land(core::Tick target, bool forward,
                         const std::function<core::Tick(core::Tick)>& again)
{
    // Going back means earlier in time, not just an earlier row at the same time.
    const auto from = list_.rows()[row_].tick;
    auto row = list_.rowAt(target);
    while (!forward && list_.rows()[row].tick >= from && target > 0)
    {
        target = again(target);
        row = list_.rowAt(target);
    }
    if (forward || list_.rows()[row].tick < from)
    {
        row_ = row;
    }
}

std::vector<std::size_t> EventListView::chordStarts() const
{
    const auto& song = document_.song();
    const auto rows = list_.rows();
    std::vector<std::size_t> starts;
    std::optional<core::Tick> first;
    for (std::size_t i = 0; i + 1 < rows.size(); ++i) // not the end
    {
        if (track_ != 0 && rows[i].kind != RowKind::Event && rows[i].kind != RowKind::Chord)
        {
            continue;
        }
        if (!first || !together(song, *first, rows[i].tick, host_.chordWindow()))
        {
            starts.push_back(i);
            first = rows[i].tick;
        }
    }
    return starts;
}

std::vector<std::size_t> EventListView::matchRows(const core::EventQuery& query) const
{
    std::vector<std::size_t> found;
    const auto id = list_.track();
    if (track_ == 0 || !id)
    {
        return found;
    }
    const auto& song = document_.song();
    const auto& events = song.events(*id);
    const auto rows = list_.rows();
    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        if (rows[r].kind == RowKind::Event &&
            core::matches(query, events[rows[r].index].data, song.ppqn()))
        {
            found.push_back(r);
        }
    }
    return found;
}

std::optional<core::EventQuery> EventListView::queryHere() const
{
    const auto id = list_.track();
    const auto& row = list_.rows()[row_];
    if (track_ == 0 || !id || row.kind != RowKind::Event)
    {
        return std::nullopt;
    }
    return queryFor(document_.song().events(*id)[row.index].data);
}

std::optional<OperatorTarget::Part> EventListView::matchesHere(const core::EventQuery& query) const
{
    const auto id = list_.track();
    const auto& row = list_.rows()[row_];
    const auto& song = document_.song();
    if (track_ == 0 || !id || row.kind != RowKind::Event ||
        !core::matches(query, song.events(*id)[row.index].data, song.ppqn()))
    {
        return std::nullopt;
    }
    return OperatorTarget::Part{core::EditTarget{*id}, {row.index}};
}

std::string EventListView::matchStatus(const core::EventQuery& query) const
{
    return matchCount(matchRows(query), row_);
}

std::optional<bool> EventListView::run(std::string_view command, int count)
{
    const bool keepsBarOffset = command == "cursor-bar-next" || command == "cursor-bar-previous";
    if (!keepsBarOffset)
    {
        barOffset_.reset();
    }
    const int n = std::max(count, 1);
    const auto rows = static_cast<std::int64_t>(viewRows());
    const auto scroll = [&](std::int64_t by)
    {
        const auto last = static_cast<std::int64_t>(list_.rows().size()) - 1;
        const auto maxTop = std::max(last + 1 - rows, std::int64_t{0});
        top_ = static_cast<std::size_t>(
            std::clamp(static_cast<std::int64_t>(top_) + by, std::int64_t{0}, maxTop));
        moveRows(by);
    };
    const auto barRow = [&](int bar) { return list_.rowAt(list_.meter().barStart(bar)); };

    const auto& meter = list_.meter();
    const auto tick = list_.rows()[row_].tick;
    const auto& song = document_.song();

    // A ramp's points are made from it, so aren't edited one by one (decided 17 November 2026).
    const bool pointEdit = command == "event-delete" || command == "field-edit" ||
                           command == "inspector-edit" || command.starts_with("field-increase") ||
                           command.starts_with("field-decrease") || command == "number-increase" ||
                           command == "number-decrease";
    if (pointEdit)
    {
        if (const auto ramp = rampOf(row_))
        {
            return refuseRampPoint(*ramp);
        }
        if (const auto ramp = tempoRampOf(row_))
        {
            return refuseTempoRampChange(*ramp);
        }
    }

    if (command == "cursor-down" || command == "cursor-up")
    {
        moveRows(command == "cursor-down" ? n : -n);
    }
    else if (keepsBarOffset)
    {
        const auto offset = barOffset_.value_or(offsetInBar(meter, tick));
        if (command == "cursor-bar-next")
        {
            land(sameInBar(meter, tick, n, offset), true, {});
        }
        else
        {
            land(sameInBar(meter, tick, -n, offset), false,
                 [&](core::Tick t) { return sameInBar(meter, t, -1, offset); });
        }
        barOffset_ = offset;
    }
    else if (command == "cursor-bar-line-next")
    {
        land(barLineAfter(meter, tick, n), true, {});
    }
    else if (command == "cursor-bar-line-previous")
    {
        land(barLineBefore(meter, tick, n), false,
             [&](core::Tick t) { return barLineBefore(meter, t, 1); });
    }
    else if (command == "cursor-chord-next" || command == "cursor-chord-previous")
    {
        const auto starts = chordStarts();
        // The chord the cursor is in: the last starting at or before its row.
        const auto after = std::ranges::upper_bound(starts, row_);
        auto at = after - starts.begin() - 1;
        if (command == "cursor-chord-next")
        {
            at += n;
        }
        else
        {
            at -= at >= 0 && starts[static_cast<std::size_t>(at)] == row_ ? n : n - 1;
        }
        if (at >= static_cast<std::ptrdiff_t>(starts.size()))
        {
            row_ = list_.rows().size() - 1; // past the last chord, the end
        }
        else if (!starts.empty())
        {
            const auto to = starts[static_cast<std::size_t>(std::max<std::ptrdiff_t>(at, 0))];
            if (command == "cursor-chord-next" || to < row_) // never back to a later row
            {
                row_ = to;
            }
        }
    }
    else if (command == "cursor-mark")
    {
        const auto at = host_.jumpTime();
        if (!at)
        {
            return false;
        }
        row_ = list_.rowAt(*at);
    }
    else if (command.starts_with("cursor-find-") || command.starts_with("cursor-match-"))
    {
        // The row of the next or previous match of a find (fE) or a search (/C1), a search
        // going round past the ends.
        const bool search = command.starts_with("cursor-match-");
        const auto query = search ? host_.searchQuery() : host_.findQuery();
        const bool forward = command.ends_with("-next");
        const auto to =
            query ? nthPlace(matchRows(*query), row_, forward, n, search) : std::nullopt;
        if (!to)
        {
            return false;
        }
        if (to->second)
        {
            host_.searchWrapped(forward);
        }
        row_ = to->first;
    }
    else if (command.starts_with("cursor-section-") || command.starts_with("cursor-label-"))
    {
        const bool sections = command.starts_with("cursor-section-");
        std::vector<core::Tick> ticks;
        if (sections)
        {
            for (std::size_t i = 0; i < song.sections().size(); ++i)
            {
                ticks.push_back(song.sectionStart(i));
            }
        }
        else
        {
            for (const auto& label : song.labels())
            {
                ticks.push_back(label.tick);
            }
        }
        const auto to =
            command.ends_with("-next") ? nextOf(ticks, tick, n) : previousOf(ticks, tick, n);
        if (!to)
        {
            return false;
        }
        // On its row: a section's is the first at its tick; a label's comes after any
        // section, meter or tempo change there.
        row_ = list_.rowAt(*to);
        const auto kind = sections ? RowKind::Section : RowKind::Label;
        while (list_.rows()[row_].kind != kind)
        {
            ++row_;
        }
    }
    else if (command == "cursor-left" || command == "cursor-left-scroll")
    {
        moveFields(-n);
    }
    else if (command == "cursor-right" || command == "cursor-right-scroll")
    {
        moveFields(n);
    }
    else if (command == "cursor-first" || command == "cursor-last")
    {
        const auto fields =
            list_.text(row_, host_.ownChords(), host_.guessed(document_.song())).fields;
        wanted_ = command == "cursor-first" ? fields.front() : fields.back();
    }
    else if (command == "go-first")
    {
        row_ = count > 0 ? barRow(count) : 0;
    }
    else if (command == "go-last")
    {
        row_ = count > 0 ? barRow(count) : list_.rows().size() - 1;
    }
    else if (command == "cursor-down-scroll" || command == "cursor-up-scroll")
    {
        scroll(command == "cursor-down-scroll" ? n : -n);
    }
    else if (command.starts_with("scroll-half-") || command.starts_with("scroll-page-"))
    {
        const bool half = command.starts_with("scroll-half-");
        const auto page = std::max(half ? rows / 2 : rows - 2, std::int64_t{1}); // as in Vim
        scroll(n * page * (command.ends_with("down") ? 1 : -1));
    }
    else if (command == "scroll-centre")
    {
        top_ = row_ > static_cast<std::size_t>(rows / 2) ? row_ - static_cast<std::size_t>(rows / 2)
                                                         : 0;
    }
    else if (command == "track-next" || command == "track-previous")
    {
        const auto tracks = static_cast<std::int64_t>(document_.song().tracks().size()) + 1;
        std::int64_t to = static_cast<std::int64_t>(track_);
        if (command == "track-next")
        {
            to = (to + n) % tracks;
        }
        else
        {
            to = ((to - n) % tracks + tracks) % tracks;
        }
        showTrack(static_cast<std::size_t>(to), list_.rows()[row_].tick);
        return true;
    }
    else if (command == "event-delete")
    {
        return operate("operator-delete", "object-note", count);
    }
    else if (command == "note-mute-toggle" || command == "note-mute" || command == "note-unmute")
    {
        return muteEvents(command);
    }
    else if (command == "put-merge" || command == "put-ending")
    {
        return put(command == "put-ending");
    }
    else if (command == "inspector-edit" &&
             (list_.rows()[row_].kind == RowKind::Event ||
              list_.rows()[row_].kind == RowKind::Chord) &&
             list_.track())
    {
        if (editor_.openPanel(inspection(), document_, place()))
            host_.startTyping();
        return true;
    }
    else if (command == "field-edit" || command == "inspector-edit")
    {
        // On conductor rows e keeps cell editing, as Enter does everywhere.
        return openField();
    }
    else if (command == "note-add")
    {
        return addNote();
    }
    else if (command.starts_with("field-increase") || command.starts_with("field-decrease") ||
             command == "number-increase" || command == "number-decrease")
    {
        return stepFieldBy(command.find("-increase") != std::string_view::npos ? n : -n);
    }
    else
    {
        return std::nullopt;
    }
    follow();
    return true;
}

bool EventListView::operate(std::string_view op, std::string_view motion, int count)
{
    if (motion == "visual")
    {
        if (const auto chord = selectedChord())
        {
            return chord->empty() || operateEvents(op, *chord, selectedRows()->first);
        }
    }
    if (motion == "visual-time")
    {
        refuse("D takes time out, which the event list, being events, doesn't hold; d "
               "deletes the events",
               MessageKind::Information);
        return true;
    }
    if (motion == "object-bar")
    {
        refuse("ab isn't in the event list, which is for events rather than time",
               MessageKind::Information);
        return true;
    }
    // On a chord object's row, ac takes it and ic its notes, as in the piano roll (agreed
    // 15 December 2026).
    if (motion == "object-chord" || motion == "object-chord-object")
    {
        const auto& row = list_.rows()[row_];
        if (row.kind == RowKind::Chord)
        {
            if (motion == "object-chord-object")
                return operateEvents(op, {}, row_, std::nullopt, 0, {row.index});
            const auto& song = document_.song();
            const auto id = *list_.track();
            const auto objects = song.chordObjects(id);
            const auto& object = objects[row.index];
            const auto name = core::chordText(object.chord, host_.chordKey(song, id, row.tick),
                                              host_.ownChords());
            if (op != "operator-yank")
            {
                refuse("The " + name + "'s notes are made by it: " +
                           host_.keysOf("operator-delete") + "ac deletes it",
                       MessageKind::Information);
                return true;
            }
            const auto voicings = song.chordVoicings(id);
            host_.eventRegister() = chordObjectNotes(object, voicings[row.index]);
            host_.took(Taken::Yank);
            setMessage("Yanked the " + name + "'s notes", MessageKind::Information);
            return true;
        }
        if (motion == "object-chord-object")
        {
            refuse("No chord object here", MessageKind::Warning);
            return true;
        }
    }
    if (motion == "object-chord")
    {
        const auto chord = chordHere(count);
        return chord.empty() || operateEvents(op, chord, row_);
    }
    if ((motion == "object-track" || motion == "object-song") && track_ == 0)
    {
        refuse("it isn't on the conductor's list, whose tempo and meter changes the song "
               "needs",
               MessageKind::Information);
        return true;
    }
    const auto rows = rowsFor(motion, count);
    return rows && operateRows(op, rows->from, rows->to, rows->bar, rows->span);
}

std::vector<std::size_t> EventListView::chordHere(int count)
{
    // The chord holding the note on the cursor's row, notes only.
    const auto& row = list_.rows()[row_];
    const auto id = list_.track();
    if (track_ == 0 || !id || row.kind != RowKind::Event ||
        !document_.song().events(*id)[row.index].isNote())
    {
        refuse("No chord here", MessageKind::Warning);
        return {};
    }
    const auto& song = document_.song();
    return chordNotes(song, song.events(*id), row.index, count, host_.chordWindow());
}

bool EventListView::onChordObject() const
{
    return row_ < list_.rows().size() && list_.rows()[row_].kind == RowKind::Chord;
}

std::optional<OperatorTarget> EventListView::target(std::string_view motion, int count)
{
    // The track's events among the rows a range or object takes.
    if (track_ == 0)
    {
        refuse("The conductor's tempo and meter changes aren't changed this way",
               MessageKind::Information);
        return std::nullopt;
    }
    if (motion == "object-bar")
    {
        refuse("ab isn't in the event list, which is for events rather than time",
               MessageKind::Information);
        return std::nullopt;
    }
    const auto id = *list_.track();
    OperatorTarget result{.parts = {{core::EditTarget{id}, {}}}, .what = {}, .notesOnly = false};
    auto& taken = result.parts.front().events;
    // On a chord object's row, ac and ic both give the transforms the object.
    if ((motion == "object-chord" || motion == "object-chord-object") &&
        list_.rows()[row_].kind == RowKind::Chord)
    {
        const auto& song = document_.song();
        const auto index = list_.rows()[row_].index;
        const auto& object = song.chordObjects(id)[index];
        result.parts.front().chords.push_back(index);
        result.what = "the " +
                      core::chordText(object.chord, host_.chordKey(song, id, object.start),
                                      host_.ownChords()) +
                      " in " + trackName();
        return result;
    }
    if (motion == "object-chord-object")
    {
        refuse("No chord object here", MessageKind::Warning);
        return std::nullopt;
    }
    const auto selected = motion == "visual" ? selectedChord() : std::nullopt;
    if (motion == "object-chord" || selected)
    {
        taken = selected ? *selected : chordHere(count);
        if (taken.empty())
        {
            return std::nullopt;
        }
        result.what = eventCount(taken.size()) + " in " + trackName();
        return result;
    }
    const auto rows = rowsFor(motion, count);
    if (!rows)
    {
        return std::nullopt;
    }
    const auto last = std::min(std::max(rows->from, rows->to), list_.rows().size() - 1);
    auto& chords = result.parts.front().chords;
    for (auto r = std::min(rows->from, rows->to); r <= last; ++r)
    {
        if (list_.rows()[r].kind == RowKind::Event)
        {
            taken.push_back(list_.rows()[r].index);
        }
        else if (list_.rows()[r].kind == RowKind::Chord)
        {
            chords.push_back(list_.rows()[r].index);
        }
    }
    if (taken.empty() && chords.empty())
    {
        refuse("None of " + trackName() + "'s own events there", MessageKind::Information);
        return std::nullopt;
    }
    std::ranges::sort(taken);
    std::ranges::sort(chords);
    result.what = putWhat(taken.size(), 0, chords.size()) + " in " + trackName();
    return result;
}

std::optional<std::pair<std::size_t, std::size_t>> EventListView::selectedRows() const
{
    // v: the rows from where it started to the cursor's, both in.
    const auto selection = host_.selection();
    const auto& rows = list_.rows();
    if (!selection || selection->where != Where::EventList || rows.empty())
    {
        return std::nullopt;
    }
    const auto anchor =
        std::min(selection->index.value_or(list_.rowAt(selection->anchor.tick)), rows.size() - 1);
    return std::pair{std::min(anchor, row_), std::max(anchor, row_)};
}

std::optional<std::string> EventListView::selectionStatus() const
{
    const auto selected = selectedRows();
    if (!selected)
    {
        return std::nullopt;
    }
    if (const auto chord = selectedChord())
    {
        return eventCount(chord->size()) + " in " + trackName();
    }
    std::size_t events = 0;
    for (auto r = selected->first; r <= selected->second; ++r)
    {
        events += list_.rows()[r].kind == RowKind::Event ? 1 : 0;
    }
    return eventCount(events) + " in " + trackName();
}

std::optional<std::vector<std::size_t>> EventListView::selectedChord() const
{
    const auto selection = host_.selection();
    const auto rows = selectedRows();
    if (!selection || !rows || !selection->object || selection->object->name != "object-chord" ||
        !list_.track())
    {
        return std::nullopt;
    }
    const auto& first = list_.rows()[rows->first];
    if (first.kind != RowKind::Event)
    {
        return std::vector<std::size_t>{};
    }
    const auto& song = document_.song();
    return chordNotes(song, song.events(*list_.track()), first.index, selection->object->count,
                      host_.chordWindow());
}

std::optional<std::variant<CopySelection, std::string>> EventListView::copySelection() const
{
    // The track's events among the selected rows, or a chord object's notes, as d and y take
    // them; a ramp's points are left out, going with the ramp (decided 1 December 2026). The
    // conductor's list has no takes.
    if (!list_.track())
    {
        return std::string{"Only a track's events go into a take"};
    }
    const auto rows = selectedRows();
    if (!rows)
    {
        return std::nullopt;
    }
    std::vector<std::size_t> taken;
    if (auto chord = selectedChord())
    {
        taken = std::move(*chord);
    }
    else
    {
        for (auto r = rows->first; r <= rows->second; ++r)
        {
            if (list_.rows()[r].kind == RowKind::Event)
            {
                taken.push_back(list_.rows()[r].index);
            }
        }
    }
    const auto& song = document_.song();
    const auto& events = song.events(*list_.track());
    CopySelection copy{core::EditTarget{*list_.track()}, {}, 0};
    for (const auto i : taken)
    {
        copy.events.push_back(events[i]);
    }
    copy.rampsLeft = core::leaveOutRampPoints(copy.events, song.ramps(*list_.track()));
    return copy;
}

std::optional<std::pair<core::Tick, core::Tick>> EventListView::selectionSpan() const
{
    const auto selected = selectedRows();
    if (!selected)
    {
        return std::nullopt;
    }
    return std::pair{list_.rows()[selected->first].tick, list_.rows()[selected->second].tick + 1};
}

void EventListView::selectObject(std::string_view object, int count, Selection& selection)
{
    // The rows the object takes, the cursor on the last; refused as its operators refuse it.
    if (object == "object-bar")
    {
        refuse("ab isn't in the event list, which is for events rather than time",
               MessageKind::Information);
        return;
    }
    if ((object == "object-track" || object == "object-song") && track_ == 0)
    {
        refuse("it isn't on the conductor's list, whose tempo and meter changes the song "
               "needs",
               MessageKind::Information);
        return;
    }
    std::optional<Rows> rows;
    if (object == "object-chord")
    {
        // From the chord's first row to its last.
        const auto chord = chordHere(count);
        if (chord.empty())
        {
            return;
        }
        const auto& all = list_.rows();
        for (std::size_t r = 0; r < all.size(); ++r)
        {
            if (all[r].kind == RowKind::Event &&
                std::ranges::find(chord, all[r].index) != chord.end())
            {
                rows = rows ? Rows{rows->from, r} : Rows{r, r};
            }
        }
    }
    else
    {
        rows = rowsFor(object, count);
    }
    if (!rows)
    {
        return;
    }
    selection.anchor = cursor();
    selection.index = std::min(rows->from, rows->to);
    row_ = std::min(std::max(rows->from, rows->to), list_.rows().size() - 1);
    follow();
}

std::optional<std::pair<core::Tick, core::Tick>> EventListView::timeOf(std::string_view motion,
                                                                       int count)
{
    if (track_ == 0 || motion == "object-chord" || motion == "object-chord-object")
        return std::nullopt;
    const auto end = document_.song().end();
    if (motion == "object-beat")
    {
        const auto [from, to] = beatSpan(list_.meter(), list_.rows()[row_].tick);
        return std::pair{from, std::min(to, end)};
    }
    const auto taken = rowsFor(motion, count);
    if (!taken)
        return std::nullopt;
    if (taken->bar)
        return std::pair{*taken->bar, std::min(*taken->bar + taken->span, end)};
    // Rows rather than bars: from the first's time up to the next event after them.
    const auto rows = list_.rows();
    const auto from = rows[std::min(taken->from, taken->to)].tick;
    auto next = std::min(std::max(taken->from, taken->to), rows.size() - 1);
    const auto last = rows[next].tick;
    while (next < rows.size() && rows[next].tick <= last)
        ++next;
    const auto to = next < rows.size() ? rows[next].tick : end;
    return from < to ? std::optional{std::pair{from, to}} : std::nullopt;
}

std::optional<EventListView::Rows> EventListView::rowsFor(std::string_view motion, int count)
{
    if (motion == "visual")
    {
        const auto selected = selectedRows();
        return selected ? std::optional{Rows{selected->first, selected->second}} : std::nullopt;
    }
    if (motion == "object-visible")
    {
        // The rows shown (, s v).
        const auto last = list_.rows().size() - 1;
        return Rows{std::min(top_, last), std::min(top_ + viewRows() - 1, last)};
    }
    if (motion == "object-note")
    {
        // in, x, Y: the event under the cursor, or as many from it as the count says.
        return Rows{row_, row_ + static_cast<std::size_t>(std::max(count, 1)) - 1};
    }
    if (motion == "object-track" || motion == "object-song")
    {
        // it, and ie, the song as far as this track goes: every row, taken as bars from the start.
        return Rows{0, list_.rows().size() - 1, core::Tick{0}, document_.song().end()};
    }
    if (motion == "operator-line" || motion == "object-bar-contents" || motion == "object-beat" ||
        isSectionObject(motion))
    {
        // dd, ib: the rows of the cursor's bar and as many after it as the count says less one,
        // taken as bars; is the same for sections.
        const auto& meter = list_.meter();
        const auto tick = list_.rows()[row_].tick;
        const auto bar = meter.toBarBeatTick(tick).bar;
        auto from = meter.barStart(bar);
        auto to = meter.barStart(bar + std::max(count, 1));
        if (motion == "object-beat")
            std::tie(from, to) = beatSpan(meter, tick);
        else if (isSectionObject(motion))
        {
            const auto range = sectionsFrom(document_.song(), tick, count);
            from = range.from;
            to = range.to;
        }
        const auto first = list_.rowAt(from);
        auto last = first;
        while (last + 1 < list_.rows().size() && list_.rows()[last + 1].tick < to)
        {
            ++last;
        }
        if (list_.rows()[first].tick >= to)
        {
            return std::nullopt;
        }
        return motion == "object-beat" ? Rows{first, last} : Rows{first, last, from, to - from};
    }
    const auto from = row_;
    run(motion, count);
    const auto to = row_;
    row_ = from;
    // Moving between rows takes them all, the one landed on too, as Vim's line motions do;
    // the others stop before the row they land on.
    const bool whole = motion == "cursor-down" || motion == "cursor-up" || motion == "go-first" ||
                       motion == "go-last";
    if (whole)
    {
        return Rows{from, to};
    }
    // A find takes the note it finds too, as Vim's f does the character (dfE).
    if (motion == "cursor-find-next" && to > from)
    {
        return Rows{from, to};
    }
    if (to == from)
    {
        return std::nullopt;
    }
    return to > from ? Rows{from, to - 1} : Rows{to, from - 1};
}
bool EventListView::operateRows(std::string_view op, std::size_t from, std::size_t to,
                                std::optional<core::Tick> bar, core::Tick span)
{
    if (track_ == 0)
    {
        if (op == "operator-yank")
        {
            refuse("Only a track's events can be yanked", MessageKind::Warning);
            return true;
        }
        return deleteConductor(std::min(from, to), std::max(from, to));
    }
    if (from > to)
    {
        std::swap(from, to);
    }
    to = std::min(to, list_.rows().size() - 1);
    // The track's own events among the rows; the conductor's rows and the end aren't touched.
    std::vector<std::size_t> indices;
    std::vector<std::size_t> chords;
    for (auto r = from; r <= to; ++r)
    {
        if (list_.rows()[r].kind == RowKind::Event)
        {
            indices.push_back(list_.rows()[r].index);
        }
        else if (list_.rows()[r].kind == RowKind::Chord)
        {
            chords.push_back(list_.rows()[r].index);
        }
    }
    if (indices.empty() && chords.empty())
    {
        return false;
    }
    return operateEvents(op, indices, from, bar, span, chords);
}

bool EventListView::operateEvents(std::string_view op, const std::vector<std::size_t>& taken,
                                  std::size_t row, std::optional<core::Tick> bar, core::Tick span,
                                  const std::vector<std::size_t>& chords)
{
    const auto id = *list_.track();
    const auto& events = document_.song().events(id);
    // A ramp's points are left alone, as transforms leave them, and the ramps counted, to say
    // so (decided 17 November 2026).
    const auto ramps = document_.song().ramps(id);
    std::vector<std::size_t> indices;
    std::vector<std::size_t> skipped;
    for (const auto i : taken)
    {
        bool owned = false;
        for (std::size_t r = 0; r < ramps.size() && !owned; ++r)
        {
            if (ramps[r].owns(events[i]))
            {
                owned = true;
                if (std::ranges::find(skipped, r) == skipped.end())
                {
                    skipped.push_back(r);
                }
            }
        }
        if (!owned)
        {
            indices.push_back(i);
        }
    }
    const auto left = skipped.empty() ? std::string{} : rampsLeftAlone(skipped.size());
    if (indices.empty() && chords.empty())
    {
        setMessage("No events but a ramp's points; " + left +
                       " (the piano roll's lane changes ramps)",
                   MessageKind::Information);
        return true;
    }
    const auto objects = document_.song().chordObjects(id);
    // From the first taken, or the bar's start; a chord object, like a ramp, with its start.
    auto first = std::numeric_limits<core::Tick>::max();
    if (!indices.empty())
        first = events[indices.front()].tick;
    if (!chords.empty())
        first = std::min(first, objects[chords.front()].start);
    first = bar.value_or(first);
    auto& reg = host_.eventRegister();
    reg = EventRegister{};
    host_.took(op == "operator-yank" ? Taken::Yank : Taken::Delete);
    reg.bars = bar.has_value();
    reg.span = span;
    reg.tracks.assign(1, {});
    for (const auto i : indices)
    {
        auto event = events[i];
        event.tick -= first;
        reg.tracks.front().push_back(std::move(event));
    }
    if (!chords.empty())
    {
        reg.chords.assign(1, {});
        for (const auto c : chords)
        {
            auto object = objects[c];
            object.start -= first;
            reg.chords.front().push_back(object);
        }
    }
    if (bar && track_ > 0)
        takeBars(reg, document_.song(), track_ - 1, first);
    // A single chord object by its name, as the piano roll says it.
    const auto what = indices.empty() && chords.size() == 1
                          ? "the " + core::chordText(objects[chords[0]].chord,
                                                     host_.chordKey(document_.song(), id,
                                                                    objects[chords[0]].start),
                                                     host_.ownChords())
                          : putWhat(indices.size(), 0, chords.size());
    if (op == "operator-yank")
    {
        setMessage((indices.empty() && chords.size() == 1 ? "Yanked " + what : what + " yanked") +
                       (left.empty() ? "" : "; " + left),
                   MessageKind::Information);
        return true;
    }
    const bool deleted = edit("Delete " + what + " in " + trackName(),
                              [&](core::Song& song)
                              {
                                  // The events by their places among those played, ramps' points
                                  // too, as the rows have them; the chord objects by theirs, last
                                  // first.
                                  if (!indices.empty())
                                      song.updateEvents(id,
                                                        [&](core::EventList& list)
                                                        {
                                                            for (auto it = indices.rbegin();
                                                                 it != indices.rend(); ++it)
                                                                list.erase(*it);
                                                        });
                                  for (auto it = chords.rbegin(); it != chords.rend(); ++it)
                                      song.removeChordObject(id, *it);
                              });
    if (deleted && !left.empty())
    {
        setMessage(what + " deleted; " + left, MessageKind::Information);
    }
    // On what followed, as in Vim.
    row_ = std::min(row, list_.rows().size() - 1);
    follow();
    return true;
}

bool EventListView::put(bool ending)
{
    if (track_ == 0)
    {
        refuse("Only a track's events can be put", MessageKind::Warning);
        return true;
    }
    if (host_.eventRegister().empty())
    {
        refuse("Nothing yanked or deleted to put", MessageKind::Warning);
        return true;
    }
    if (!host_.eventRegister().wholeTracks.empty())
    {
        host_.refuse("Put whole tracks in the tracks view");
        return true;
    }
    if (!host_.eventRegister().sections.empty())
    {
        refuse("The register holds sections: put them on the section strip", MessageKind::Warning);
        return true;
    }
    // At the cursor's time, or taken as bars at the start of the cursor's bar.
    const auto& reg = host_.eventRegister();
    const auto& meter = list_.meter();
    const auto tick = list_.rows()[row_].tick;
    const auto here = reg.bars ? meter.barStart(meter.toBarBeatTick(tick).bar) : tick;
    const auto starts = ending ? startToEnd(reg, here) : std::optional{here};
    if (!starts)
    {
        refuse("Ending at " + putPlace(meter, here, reg.bars) + ", it would start before the song",
               MessageKind::Warning);
        return true;
    }
    const auto at = *starts;
    std::size_t total = 0;
    for (const auto& events : reg.tracks)
    {
        total += events.size();
    }
    std::size_t ramps = 0;
    for (const auto& each : reg.ramps)
        ramps += each.size();
    std::size_t chords = 0;
    for (const auto& each : reg.chords)
        chords += each.size();
    const auto what = putWhat(total, ramps, chords);
    const auto where =
        reg.tracks.size() > 1 ? trackName() + " and the tracks after it" : trackName();
    // Said before the change, which makes the list again.
    const auto said = "Put " + what + " in " + where +
                      (ending ? ", ending at " + putPlace(meter, here, reg.bars)
                              : " at " + putPlace(meter, at, reg.bars)) +
                      keptBarsText(document_.song(), reg, track_ - 1, at) + ", over what's there";
    if (const auto why = contentPutRefusal(document_.song(), reg, track_ - 1, at, false, 0))
    {
        refuse(*why, MessageKind::Warning);
        return true;
    }
    edit("Put " + what + " in " + where,
         [&](core::Song& song) { putRegister(song, reg, track_ - 1, at); });
    setMessage(said, MessageKind::Information);
    return true;
}

namespace
{

// What a field is called in undo titles.
std::string fieldName(Column field, const core::Event& event)
{
    switch (field)
    {
    case Column::Position:
        return "position";
    case Column::Data:
        if (event.isNote() || std::holds_alternative<core::PolyPressure>(event.data))
        {
            return "pitch";
        }
        if (std::holds_alternative<core::ControlChange>(event.data))
        {
            return "controller";
        }
        if (std::holds_alternative<core::ProgramChange>(event.data))
        {
            return "program";
        }
        return "text";
    case Column::Value:
        return event.isNote() ? "velocity" : "value";
    case Column::Length:
        return "length";
    case Column::Release:
        return "release velocity";
    case Column::Event:
        break;
    }
    return "field";
}

// A chord object's field in a column, by its heading in the inspector.
std::string_view chordHeading(Column column)
{
    switch (column)
    {
    case Column::Position:
        return "Start";
    case Column::Data:
        return "Chord";
    case Column::Value:
        return "Velocity";
    case Column::Length:
        return "Length";
    case Column::Event:
    case Column::Release:
        break;
    }
    return "Chord";
}

} // namespace

bool EventListView::openField()
{
    const auto& row = list_.rows()[row_];
    if (row.kind == RowKind::End)
    {
        refuse("Nothing to edit here", MessageKind::Information);
        return true;
    }
    if (row.dim)
    {
        refuse("That's the conductor's: edit it in its list (gc)", MessageKind::Warning);
        return true;
    }
    if (track_ == 0 && field() != Column::Data)
    {
        refuse("Moving the conductor's changes comes later", MessageKind::Warning);
        return true;
    }
    // The value as shown, less any note value or note number after it in brackets.
    const auto column = field();
    auto text = list_.text(row_, host_.ownChords(), host_.guessed(document_.song()))[column];
    text = text.substr(0, text.find(" ("));
    field_ = FieldPrompt{row_, column, true, std::nullopt};
    fieldLine_.open(decodeUtf8(text));
    host_.startTyping();
    return true;
}

bool EventListView::addNote()
{
    if (track_ == 0)
    {
        refuse("The conductor's list has no notes", MessageKind::Warning);
        return true;
    }
    // At the cursor's time, with the velocity and length of the note before, if any.
    const auto tick = list_.rows()[row_].tick;
    core::Note note{60, 100, core::NoteFraction{1, 8}.toTicks(document_.song().ppqn())};
    for (const auto& event : document_.song().events(*list_.track()).all())
    {
        if (event.tick > tick)
        {
            break;
        }
        if (const auto* before = std::get_if<core::Note>(&event.data))
        {
            note = *before;
        }
    }
    field_ = FieldPrompt{row_, Column::Data, false, core::Event{tick, note}};
    fieldLine_.open();
    host_.startTyping();
    // Room for the new row below the cursor's.
    if (row_ + 2 > top_ + static_cast<std::size_t>(viewRows()))
    {
        ++top_;
    }
    return true;
}

bool EventListView::finishField()
{
    const auto prompt = *field_;
    const auto text = fieldLine_.take();
    if (prompt.adding)
    {
        // The new note's pitch: added once it's typed, as one undo step.
        const auto id = *list_.track();
        auto result = setField(*prompt.adding, Column::Data, text, list_.meter());
        std::optional<std::string> error;
        if (text.empty())
        {
            error = "Type the note's pitch, such as C4 or 60";
        }
        else if (const auto* why = std::get_if<std::string>(&result))
        {
            error = *why;
        }
        else
        {
            error = overlap(
                document_.song().events(id), std::nullopt, std::get<core::Event>(result),
                list_.meter(),
                core::spellingKey(document_.song(), id, std::get<core::Event>(result).tick));
        }
        if (error)
        {
            refuse(*error, MessageKind::Warning);
            fieldLine_.open(decodeUtf8(text));
            return true;
        }
        const auto note = std::get<core::Event>(result);
        field_.reset();
        host_.stopTyping();
        edit("Add a note in " + trackName(), [&](core::Song& song)
             { song.updateEvents(id, [&](core::EventList& events) { events.insert(note); }); });
        const auto rows = list_.rows();
        const auto& now = document_.song().events(id);
        for (auto r = list_.rowAt(note.tick); r < rows.size(); ++r)
        {
            if (rows[r].kind == RowKind::Event && now[rows[r].index] == note)
            {
                row_ = r;
                break;
            }
        }
        wanted_ = Column::Data;
        follow();
        return true;
    }
    const auto& row = list_.rows()[prompt.row];
    std::optional<std::string> error;
    if (track_ == 0)
    {
        error = setConductor(prompt.row, text);
    }
    else if (row.kind == RowKind::Chord)
    {
        error = changeChordRow(prompt.row, chordHeading(prompt.column), text, 0);
    }
    else
    {
        const auto& event = document_.song().events(*list_.track())[row.index];
        const auto result = setField(event, prompt.column, text, list_.meter());
        if (const auto* why = std::get_if<std::string>(&result))
        {
            error = *why;
        }
        else
        {
            error = replaceEvent(prompt.row, std::get<core::Event>(result), prompt.column);
        }
    }
    if (error)
    {
        // The prompt stays open, with what was typed, to put right.
        refuse(*error, MessageKind::Warning);
        fieldLine_.open(decodeUtf8(text));
        field_->fresh = false;
        return true;
    }
    field_.reset();
    host_.stopTyping();
    return true;
}

bool EventListView::stepFieldBy(int steps)
{
    const auto& row = list_.rows()[row_];
    if (track_ == 0 && row.kind != RowKind::End)
    {
        if (auto error = stepConductor(row_, steps))
        {
            refuse(*error, MessageKind::Warning);
        }
        return true;
    }
    if (row.kind == RowKind::Chord)
    {
        if (auto error = changeChordRow(row_, chordHeading(field()), {}, steps))
        {
            refuse(*error, MessageKind::Warning);
        }
        return true;
    }
    if (row.kind != RowKind::Event)
    {
        refuse(row.dim ? "That's the conductor's: edit it in its list (gc)"
                       : "Nothing to change here",
               MessageKind::Warning);
        return true;
    }
    const auto column = field();
    const auto& event = document_.song().events(*list_.track())[row.index];
    const auto result = stepField(event, column, steps, list_.meter());
    std::optional<std::string> error;
    if (const auto* why = std::get_if<std::string>(&result))
    {
        error = *why;
    }
    else
    {
        error = replaceEvent(row_, std::get<core::Event>(result), column);
    }
    if (error)
    {
        refuse(*error, MessageKind::Warning);
    }
    return true;
}

std::optional<std::string> EventListView::setConductor(std::size_t row, std::string_view text)
{
    const auto& r = list_.rows()[row];
    const auto tick = r.tick;
    const auto& song = document_.song();
    switch (r.kind)
    {
    case RowKind::Section:
        if (text.empty())
        {
            return "A section needs a name";
        }
        edit("Rename section " + song.sections()[r.index]->name() + " to " + std::string{text},
             [&](core::Song& s) { s.renameSection(r.index, std::string{text}); });
        return std::nullopt;
    case RowKind::Label:
        if (text.empty())
        {
            return "A label needs a name; dd deletes it";
        }
        edit("Rename label " + song.labels()[r.index].name + " to " + std::string{text},
             [&](core::Song& s) { s.setLabel(tick, std::string{text}); });
        return std::nullopt;
    case RowKind::Key:
    {
        const auto scales = host_.scales();
        const auto key = core::parseKey(text, scales);
        if (!key && text != "none")
        {
            return "A key is a tonic and a scale, as D dorian, a tonic alone for major, or none";
        }
        edit("Set the key to " + (key ? key->text() : std::string{"none"}),
             [&](core::Song& s) { s.setKey(tick, key); });
        return std::nullopt;
    }
    case RowKind::Tempo:
    {
        const auto current = song.writtenTempo()[r.index].change.tempo.bpm();
        double bpm = 0;
        auto number = text;
        int sign = 0;
        if (number.size() > 1 && (number.front() == '+' || number.front() == '-'))
        {
            sign = number.front() == '+' ? 1 : -1;
            number.remove_prefix(1);
        }
        const auto [ptr, error] =
            std::from_chars(number.data(), number.data() + number.size(), bpm);
        if (sign != 0)
        {
            bpm = current + sign * bpm;
        }
        if (error != std::errc{} || ptr != number.data() + number.size() || !(bpm >= 1) ||
            bpm > 1000)
        {
            return "A tempo must be from 1 to 1000 BPM, or a change such as +5";
        }
        // A muted change stays muted as it's changed.
        const core::TempoChange change{tick, core::Tempo::fromBpm(bpm),
                                       song.writtenTempo()[r.index].change.muted};
        edit("Set tempo to " + core::bpmText(change.tempo),
             [&](core::Song& s)
             {
                 s.updateTempoChanges([&](std::vector<core::TempoChange>& changes)
                                      { changes.push_back(change); });
             });
        return std::nullopt;
    }
    case RowKind::Meter:
    {
        const auto signature = signatureOf(text, song.ppqn());
        if (!signature)
        {
            return "A meter is a time signature such as 3/4, its bottom a power of two to 64";
        }
        // A meter change soon after, such as a remainder bar, can leave no room for a whole
        // bar of the new meter; then nothing changes, and it says so.
        const auto apply = [&](core::Song& s)
        { s.updateMeter([&](core::MeterMap& m) { m.set(tick, *signature); }); };
        auto trial = song;
        apply(trial);
        if (trial.meter().signatureAt(tick) != *signature)
        {
            const auto changes = song.meter().changes();
            const auto next = std::ranges::upper_bound(changes, tick, {}, &core::MeterChange::tick);
            return "The meter change at " +
                   positionText(song.meter(), next != changes.end() ? next->tick : tick) +
                   " leaves no room for a whole " + std::string{text} +
                   " bar here; change or delete it first";
        }
        edit("Set meter to " + std::string{text}, apply);
        host_.chosenMeter(*signature);
        return std::nullopt;
    }
    default:
        return "Nothing to change here";
    }
}

std::optional<std::string> EventListView::stepConductor(std::size_t row, int steps)
{
    const auto& r = list_.rows()[row];
    const auto& song = document_.song();
    if (field() != Column::Data)
    {
        return "Moving the conductor's changes comes later";
    }
    if (r.kind == RowKind::Tempo)
    {
        // In whole BPM, from the nearest.
        const auto bpm = std::clamp<long>(
            std::lround(song.writtenTempo()[r.index].change.tempo.bpm()) + steps, 1, 1000);
        return setConductor(row, std::to_string(bpm));
    }
    if (r.kind == RowKind::Meter)
    {
        auto signature = song.meter().changes()[r.index].signature;
        signature.numerator =
            std::clamp(signature.numerator + steps, 1, core::TimeSignature::kMaxNumerator);
        return setConductor(row, std::to_string(signature.numerator) + "/" +
                                     std::to_string(signature.denominator));
    }
    return "Only tempos and meters can be stepped";
}

bool EventListView::deleteConductor(std::size_t from, std::size_t to)
{
    const auto& song = document_.song();
    to = std::min(to, list_.rows().size() - 1);
    // Every section keeps its tempo and meter at its start, and sections are joined, not
    // deleted.
    std::vector<core::Tick> starts;
    for (std::size_t i = 0; i < song.sections().size(); ++i)
    {
        starts.push_back(song.sectionStart(i));
    }
    const auto atStart = [&](core::Tick tick)
    { return std::ranges::find(starts, tick) != starts.end(); };
    std::vector<EventRow> doomed;
    bool kept = false;
    bool keyless = false;            // a section's having no key, which isn't a change to delete
    std::optional<std::size_t> ramp; // a tempo ramp's changes stay, made by it
    for (auto r = from; r <= to; ++r)
    {
        const auto& row = list_.rows()[r];
        const bool fixed =
            row.kind == RowKind::Section || row.kind == RowKind::End ||
            ((row.kind == RowKind::Tempo || row.kind == RowKind::Meter) && atStart(row.tick));
        if (row.kind == RowKind::Key && !song.keys()[row.index].key && atStart(row.tick))
        {
            keyless = true;
            continue;
        }
        kept = kept || (fixed && row.kind != RowKind::End);
        if (const auto owner = fixed ? std::nullopt : tempoRampOf(r))
        {
            ramp = ramp ? ramp : owner;
        }
        else if (!fixed)
        {
            doomed.push_back(row);
        }
    }
    if (doomed.empty() && ramp)
    {
        return refuseTempoRampChange(*ramp);
    }
    if (doomed.empty() && keyless && !kept)
    {
        refuse("There's no key here to delete", MessageKind::Information);
        return true;
    }
    if (doomed.empty())
    {
        if (kept)
        {
            refuse("Every section keeps its tempo and meter at its start, and sections are "
                   "joined, not deleted",
                   MessageKind::Warning);
        }
        return kept;
    }
    const auto what =
        doomed.size() == 1 ? std::string{"1 change"} : std::to_string(doomed.size()) + " changes";
    edit("Delete " + what + " in the conductor",
         [&](core::Song& s)
         {
             for (const auto& row : doomed)
             {
                 if (row.kind == RowKind::Label)
                 {
                     s.removeLabel(row.tick);
                 }
                 else if (row.kind == RowKind::Key)
                 {
                     s.removeKey(row.tick);
                 }
                 else if (row.kind == RowKind::Tempo)
                 {
                     s.updateTempoChanges(
                         [&](std::vector<core::TempoChange>& changes)
                         {
                             std::erase_if(changes, [&](const core::TempoChange& c)
                                           { return c.tick == row.tick; });
                         });
                 }
                 else
                 {
                     s.updateMeter([&](core::MeterMap& m) { m.remove(row.tick); });
                 }
             }
         });
    row_ = std::min(from, list_.rows().size() - 1);
    follow();
    return true;
}

std::optional<std::string> EventListView::replaceEvent(std::size_t row, const core::Event& changed,
                                                       Column field)
{
    const auto id = *list_.track();
    const auto index = list_.rows()[row].index;
    const auto& events = document_.song().events(id);
    if (changed == events[index])
    {
        return std::nullopt;
    }
    if (auto why = overlap(events, index, changed, list_.meter(),
                           core::spellingKey(document_.song(), id, changed.tick)))
    {
        return why;
    }
    auto updated = events;
    updated.erase(index);
    updated.insert(changed);
    if (const auto why = rampEventEditRefusal(document_.song(), id, updated))
    {
        return why;
    }
    const auto title = "Set " + fieldName(field, changed) + " in " + trackName();
    edit(title, [&](core::Song& song)
         { song.updateEvents(id, [&](core::EventList& list) { list = updated; }); });
    // The cursor follows the event, as a change of position moves it.
    const auto rows = list_.rows();
    const auto& now = document_.song().events(id);
    for (auto r = list_.rowAt(changed.tick); r < rows.size() && rows[r].tick == changed.tick; ++r)
    {
        if (rows[r].kind == RowKind::Event && now[rows[r].index] == changed)
        {
            row_ = r;
            break;
        }
    }
    follow();
    return std::nullopt;
}

std::optional<std::string> EventListView::changeChordRow(std::size_t row, std::string_view heading,
                                                         std::string_view text, int steps)
{
    const auto id = *list_.track();
    const auto index = list_.rows()[row].index;
    const auto& song = document_.song();
    const auto old = song.chordObjects(id)[index];
    auto object = old;
    if (steps != 0)
    {
        // In time as the list steps a note: its start by a beat, its length by a sixteenth.
        const auto& meter = list_.meter();
        const auto step = heading == "Start"
                              ? meter.signatureAt(old.start).beatLength().toTicks(song.ppqn())
                              : core::NoteFraction{1, 16}.toTicks(song.ppqn());
        const auto stepped = stepChordObjectField(object, heading, steps, step);
        if (const auto* why = std::get_if<std::string>(&stepped))
            return *why;
        if (!std::get<bool>(stepped))
            return std::nullopt;
    }
    else if (auto why =
                 setChordObjectField(object, heading, text, list_.meter(), host_.ownChords()))
    {
        return why;
    }
    if (object == old)
        return std::nullopt;
    if (auto why = leadingRefusal(song.chordObjects(id), index, object))
        return why;
    auto trial = song;
    const auto tried = trial.replaceChordObject(id, index, object);
    if (!tried.done())
        return chordRefusalText(tried);
    const auto name =
        core::chordText(old.chord, host_.chordKey(song, id, old.start), host_.ownChords());
    std::string field{heading};
    std::ranges::transform(field, field.begin(),
                           [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (!edit("Set the " + name + "'s " + field + " in " + trackName(),
              [&](core::Song& s) { s.replaceChordObject(id, index, object); }))
        return std::nullopt;
    // The cursor follows it, as a change of start moves it.
    const auto rows = list_.rows();
    for (std::size_t r = 0; r < rows.size(); ++r)
    {
        if (rows[r].kind == RowKind::Chord && rows[r].index == tried.index)
        {
            row_ = r;
            break;
        }
    }
    follow();
    return std::nullopt;
}

void EventListView::restore(const core::EditPlace& place)
{
    // Back where the change was made: its track, time and scroll.
    const auto tracks = document_.song().tracks();
    if (!place.track)
    {
        track_ = 0;
    }
    else
    {
        const auto it = std::ranges::find_if(tracks, [&](const auto& track)
                                             { return track->id() == *place.track; });
        track_ = it != tracks.end() ? static_cast<std::size_t>(it - tracks.begin()) + 1
                                    : std::min(track_, tracks.size());
    }
    list_ = listOf(track_);
    row_ = list_.rowAt(place.tick);
    if (const auto state = eventListStateOf(place))
    {
        top_ = state->top;
        const auto rows = list_.rows();
        for (std::size_t i = 0;
             i < state->down && row_ + 1 < rows.size() && rows[row_ + 1].tick == place.tick; ++i)
        {
            ++row_;
        }
    }
    follow();
}

bool EventListView::edit(std::string title, const std::function<void(core::Song&)>& change)
{
    if (const auto id = list_.track())
    {
        if (const auto refusal = host_.eventEditRefusal(*id))
        {
            host_.refuse(*refusal);
            return false;
        }
    }
    const bool changed = document_.edit(std::move(title), place(), change);
    refresh();
    return changed;
}

core::EditPlace EventListView::place() const
{
    // The view's state: the top row, and how far down the rows at the cursor's time it is.
    const auto tick = list_.rows()[row_].tick;
    return placeWith(list_.track(), tick,
                     EventListState{.top = top_, .down = row_ - list_.rowAt(tick)});
}

std::string EventListView::trackName() const
{
    if (track_ == 0)
    {
        return "the conductor";
    }
    const auto& name = document_.song().tracks()[track_ - 1]->name;
    return name.empty() ? "track " + std::to_string(track_) : name;
}

void EventListView::type(char32_t character)
{
    if (editor_.active())
    {
        editor_.type(character);
        return;
    }
    if (std::exchange(field_->fresh, false))
    {
        fieldLine_.clear(); // typing replaces the value, as in a spreadsheet
    }
    fieldLine_.insert(character);
}

void EventListView::paste(std::u32string_view text)
{
    if (editor_.active())
    {
        editor_.paste(text);
        return;
    }
    if (std::exchange(field_->fresh, false))
    {
        fieldLine_.clear();
    }
    fieldLine_.paste(text);
}

std::u32string EventListView::typedText() const
{
    return editor_.active() ? editor_.text() : fieldLine_.text();
}

void EventListView::cancelEditing()
{
    if (editor_.panel())
    {
        editor_.abandon();
        host_.stopTyping();
    }
    refresh();
}

std::optional<bool> EventListView::runTyping(std::string_view command)
{
    if (editor_.active())
        return runInspector(command);
    if (command == "command-line-run" ||
        (field_->adding && (command == "command-line-next" || command == "command-line-previous")))
    {
        return finishField();
    }
    if (command == "command-line-next" || command == "command-line-previous")
    {
        // Set, unless nothing was typed, then on to the next field of the row that can be
        // edited, round from the last to the first, as in the inspector; a value that can't be
        // set keeps the field open.
        const auto column = field_->column;
        if (field_->fresh)
        {
            field_.reset();
            host_.stopTyping();
        }
        else if (finishField(); field_)
        {
            return true;
        }
        std::vector<Column> fields;
        for (const auto f :
             list_.text(row_, host_.ownChords(), host_.guessed(document_.song())).fields)
        {
            if (f != Column::Event && (track_ != 0 || f == Column::Data))
            {
                fields.push_back(f);
            }
        }
        if (fields.empty())
        {
            return true;
        }
        const auto here = std::ranges::find(fields, column);
        const auto count = static_cast<std::ptrdiff_t>(fields.size());
        const auto at = here == fields.end() ? 0 : here - fields.begin();
        const auto by = command == "command-line-next" ? 1 : -1;
        wanted_ = fields[static_cast<std::size_t>(((at + by) % count + count) % count)];
        return openField();
    }
    if (!field_->adding && (command == "command-line-older" || command == "command-line-newer"))
    {
        // A step of the value as it is, what was typed left aside, as + and - step it.
        field_.reset();
        host_.stopTyping();
        stepFieldBy(command == "command-line-older" ? 1 : -1);
        return openField();
    }
    if (command == "command-line-cancel") // Backspace on an empty line does nothing
    {
        field_.reset();
        host_.stopTyping();
        return true;
    }
    if (std::exchange(field_->fresh, false) &&
        (command == "command-line-backspace" || command == "command-line-delete"))
    {
        fieldLine_.clear(); // the value is highlighted whole, so these take it whole
        return true;
    }
    return editLine(fieldLine_, command); // other keys that edit the value keep it
}
void EventListView::addRegions(Frame& frame) const
{
    frame.push_back(listRegion());
    frame.push_back(barRegion());
    frame.push_back(inspectorRegion());
}

std::string EventListView::position(core::Tick tick) const
{
    return positionText(list_.meter(), tick);
}

Region EventListView::listRegion() const
{
    const Rect& main = layout_.main;
    const int rows = (main.height + cell_.height - 1) / cell_.height;
    CellGrid grid{layout_.columns, rows};

    // The columns' places: the position as wide as the song's last needs.
    std::array<int, kColumnCount> x{};
    std::array<int, kColumnCount> width{};
    int at = kMargin;
    for (std::size_t c = 0; c < kColumnCount; ++c)
    {
        width[c] = kColumns[c].width;
        if (c == 0)
        {
            const auto end =
                list_.text(list_.rows().size() - 1, host_.ownChords())[Column::Position];
            width[c] = std::max(static_cast<int>(end.size()) + 3, 10);
        }
        x[c] = at;
        at += width[c];
    }

    const auto& song = document_.song();
    const auto track = list_.track();
    const int takeRoom = layout_.columns - at;
    const bool showTake = takeRoom >= 5 && track &&
                          std::ranges::any_of(song.sections(),
                                              [&](const auto& section)
                                              {
                                                  const auto* part = section->content(*track);
                                                  return part && core::hasComping(*part);
                                              });

    // The headings stay put as the list scrolls.
    grid.fill(0, 0, layout_.columns, 1, {U' ', kHeading});
    for (std::size_t c = 0; c < kColumnCount; ++c)
    {
        const auto& column = kColumns[c];
        grid.write(textX(x[c], width[c], column.right, column.heading), 0, column.heading,
                   kHeading);
    }
    if (showTake)
    {
        grid.write(at, 0, "Take", kHeading);
    }

    // A note being added by o shows as a row of its own after the cursor's, being edited.
    const bool adding = field_ && field_->adding;
    RowText added;
    if (adding)
    {
        const auto& note = *field_->adding;
        const auto& data = std::get<core::Note>(note.data);
        added.cells[static_cast<std::size_t>(Column::Position)] =
            positionText(list_.meter(), note.tick);
        added.cells[static_cast<std::size_t>(Column::Event)] = "note";
        added.cells[static_cast<std::size_t>(Column::Value)] = std::to_string(data.velocity);
        added.cells[static_cast<std::size_t>(Column::Length)] = lengthText(
            data.duration, document_.song().ppqn(), list_.meter().signatureAt(note.tick));
        added.cells[static_cast<std::size_t>(Column::Release)] =
            std::to_string(data.releaseVelocity);
    }
    const auto cursorField = field();
    const auto selected = selectedRows();
    const auto chord = selectedChord();
    // A search's matches, their text in a colour of their own, as Vim's are.
    const auto search = host_.searchQuery();
    const auto matched = search ? matchRows(*search) : std::vector<std::size_t>{};
    // A selection of matches (, s S): only their rows.
    const auto selection = host_.selection();
    const auto filtered =
        selection && selection->filter ? matchRows(*selection->filter) : std::vector<std::size_t>{};
    for (int line = 1; line < rows; ++line)
    {
        auto row = top_ + static_cast<std::size_t>(line - 1);
        const bool isAdded = adding && row == field_->row + 1;
        if (adding && row > field_->row + 1)
        {
            --row;
        }
        if (!isAdded && row >= list_.rows().size())
        {
            break;
        }
        const auto text =
            isAdded ? added : list_.text(row, host_.ownChords(), host_.guessed(document_.song()));
        auto style = !isAdded && list_.rows()[row].dim ? kDimText : kPlainText;
        // Muted, dimmed and marked in the margin (decided 7 December 2026).
        const auto& shownRow = list_.rows()[row];
        const bool muted =
            !isAdded &&
            ((track && shownRow.kind == RowKind::Event &&
              song.events(*track)[shownRow.index].muted) ||
             (track && shownRow.kind == RowKind::Chord &&
              song.chordObjects(*track)[shownRow.index].muted) ||
             (shownRow.kind == RowKind::Tempo && song.writtenTempo()[shownRow.index].change.muted));
        if (muted)
        {
            style.foreground = Role::Dim;
        }
        // A ramp's points in the accent colour, as the lane draws them, a tempo ramp's
        // changes too.
        const bool rampPoint = !isAdded && (rampOf(row).has_value() || tempoRampOf(row));
        if (rampPoint)
        {
            style.foreground = Role::Accent;
        }
        // A chord object in the accent colour too, as the piano roll draws its notes, as made
        // rather than played; grey when muted.
        if (!isAdded && !muted && shownRow.kind == RowKind::Chord)
        {
            style.foreground = Role::Accent;
        }
        if (!isAdded && std::ranges::binary_search(matched, row))
        {
            style.foreground = Role::Match;
        }
        if (!isAdded && row == playheadRow_)
        {
            style.background = Role::Playhead;
            grid.fill(0, line, layout_.columns, 1, {U' ', style});
        }
        else if (!isAdded &&
                 (chord ? list_.rows()[row].kind == RowKind::Event &&
                              std::ranges::binary_search(*chord, list_.rows()[row].index)
                        : selected && row >= selected->first && row <= selected->second) &&
                 (filtered.empty() || std::ranges::binary_search(filtered, row)))
        {
            style.background = Role::Selection;
            grid.fill(0, line, layout_.columns, 1, {U' ', style});
        }
        std::string takeText;
        if (showTake && !isAdded && !rampPoint && list_.rows()[row].kind == RowKind::Event)
        {
            // The take playback resolved the event from, rather than working it out again.
            const auto section = song.sectionAt(list_.rows()[row].tick);
            if (const auto* part = song.sections()[section]->content(*track))
            {
                const auto source = song.eventTakes(*track)[list_.rows()[row].index];
                const auto take = std::ranges::find(part->takes, source, &core::Take::id);
                if (take != part->takes.end())
                {
                    takeText = takeLabel(*take);
                    grid.write(at, line, fitted(takeText, takeRoom),
                               {takeColour(*take), style.background, kPlain});
                }
            }
        }
        for (std::size_t c = 0; c < kColumnCount; ++c)
        {
            const auto column = static_cast<Column>(c);
            // The last column with text may run on, such as a name or SysEx bytes.
            const bool runsOn = column == Column::Data && text[Column::Value].empty() &&
                                text[Column::Length].empty();
            const int room =
                runsOn ? (takeText.empty() ? layout_.columns : at - 1) - x[c] : width[c];
            const auto shown = fitted(text.cells[c], room);
            const int start = textX(x[c], width[c], kColumns[c].right, shown);
            const bool inPrompt =
                field_ && column == field_->column && (adding ? isAdded : row == field_->row);
            if (inPrompt)
            {
                // The field being edited, in a box as wide as the column, or to the edge for
                // text that runs on: what's typed, justified as the column is so it stays
                // where it was, with its cursor; longer text scrolls to keep the cursor in it,
                // as at the : prompt.
                const Style editing{Role::Text, Role::Selection, kPlain};
                const auto box =
                    static_cast<std::size_t>(std::max(runsOn ? room : width[c] - 1, 2));
                const auto& typed = fieldLine_.text();
                const auto cursor = fieldLine_.cursor();
                const std::size_t first = cursor + 1 > box ? cursor + 1 - box : 0;
                const auto visible = encodeUtf8(typed.substr(first, box));
                const bool fits = typed.size() + 1 <= box;
                const int from = fits ? textX(x[c], width[c], kColumns[c].right, visible) : x[c];
                grid.fill(x[c] - 1, line, static_cast<int>(box) + 1, 1, {U' ', editing});
                grid.write(from, line, visible, editing);
                if (field_->fresh && !typed.empty())
                {
                    // All of it highlighted: typing replaces it, until a key moves the cursor.
                    grid.write(from, line, visible, kCursor);
                }
                else
                {
                    grid.set(from + static_cast<int>(cursor - first), line,
                             {cursor < typed.size() ? typed[cursor] : U' ', kCursor});
                }
            }
            else if (!adding && row == row_ && column == cursorField)
            {
                grid.fill(start - 1, line,
                          std::max(static_cast<int>(decodeUtf8(shown).size()), 1) + 2, 1,
                          {U' ', kCursor});
                grid.write(start, line, shown, kCursor);
            }
            else
            {
                grid.write(start, line, shown, style);
            }
        }
        // Marks (ma) on this list's track, or the conductor's in its list: the letter, dim,
        // in the position column's room on the right, on the row a jump to it lands on.
        if (!isAdded && row < list_.rows().size())
        {
            for (const auto& mark : document_.song().marks())
            {
                if (mark.track == list_.track() && row == markRow(mark))
                {
                    grid.write(x[0] + width[0] - 2, line, std::string(1, mark.letter),
                               Style{Role::Dim, style.background, kPlain});
                }
            }
        }
        if (muted)
        {
            grid.write(0, line, "M", {Role::TrackMute, style.background, kBold});
        }
        // The play-from marker in the margin, over the cursor's box if it's there.
        if (!isAdded && host_.player() != nullptr && row == rowAtOrBefore(host_.player()->marker()))
        {
            const bool onCursor = !adding && row == row_ && cursorField == Column::Position;
            grid.write(0, line, "▶",
                       onCursor ? kCursor : Style{Role::Accent, style.background, kPlain});
        }
    }
    return ui::gridRegion(grid, main, cell_, Role::Background);
}

std::optional<std::string> EventListView::describeRange(std::string_view op,
                                                        std::string_view motion) const
{
    // Rows of events; the event list has no time to take out.
    if (motion == "operator-line" || motion == "object-bar-contents")
    {
        return "this bar's events";
    }
    if (motion == "object-note")
    {
        return "this event";
    }
    if (motion == "object-chord")
    {
        return "this chord";
    }
    if (motion == "object-chord-object")
    {
        return "this chord object";
    }
    if (motion == "object-track")
    {
        return "this track's events";
    }
    if (motion == "object-song")
    {
        return "the whole song, this track's events";
    }
    if (motion == "object-section-contents")
    {
        return "this section's events";
    }
    if (motion == "object-section")
    {
        return sectionDescription(op);
    }
    if (motion == "cursor-down")
    {
        return "this event and the next";
    }
    if (motion == "cursor-up")
    {
        return "this event and the one before";
    }
    if (motion == "go-last")
    {
        return "to the end";
    }
    if (motion == "go-first")
    {
        return "from the start";
    }
    return describeTimeRange(motion);
}

std::optional<std::size_t> EventListView::rampOf(std::size_t row) const
{
    const auto id = list_.track();
    if (!id || row >= list_.rows().size() || list_.rows()[row].kind != RowKind::Event)
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    const auto& event = song.events(*id)[list_.rows()[row].index];
    const auto ramps = song.ramps(*id);
    for (std::size_t i = 0; i < ramps.size(); ++i)
    {
        if (ramps[i].owns(event))
        {
            return i;
        }
    }
    return std::nullopt;
}

bool EventListView::muteEvents(std::string_view command)
{
    // M on what the cursor is on (decided 7 December 2026): here an event, or those selected;
    // off one it's refused rather than muting the track, which has keys of its own here. A
    // ramp's point mutes its ramp, as a whole, its points being made from it (decided
    // 8 December 2026).
    const auto id = list_.track();
    const bool unmuting = command == "note-unmute";
    if (!id)
    {
        return muteConductor(command);
    }
    const auto& song = document_.song();
    const auto& events = song.events(*id);
    const auto ramps = song.ramps(*id);
    const auto& rows = list_.rows();
    std::vector<std::size_t> taken;
    std::vector<std::size_t> rampsTaken;
    std::vector<std::size_t> chordsTaken;
    const auto chords = song.chordObjects(*id);
    const auto take = [&](std::size_t row)
    {
        if (const auto ramp = rampOf(row))
            rampsTaken.push_back(*ramp);
        else if (rows[row].kind == RowKind::Event)
            taken.push_back(rows[row].index);
        else if (rows[row].kind == RowKind::Chord)
            chordsTaken.push_back(rows[row].index);
    };
    if (auto chord = selectedChord())
    {
        taken = std::move(*chord);
    }
    else if (const auto selected = selectedRows())
    {
        for (auto r = selected->first; r <= selected->second; ++r)
            take(r);
        if (taken.empty() && rampsTaken.empty() && chordsTaken.empty())
        {
            refuse("No events in the selection", MessageKind::Warning);
            return true;
        }
    }
    else if (rows[row_].kind == RowKind::Event || rows[row_].kind == RowKind::Chord)
    {
        take(row_);
    }
    else
    {
        refuse(std::string{"No event here to "} + (unmuting ? "unmute" : "mute") + ": " +
                   host_.keysOf("track-mute-toggle") + " mutes the track",
               MessageKind::Warning);
        return true;
    }
    std::ranges::sort(rampsTaken);
    rampsTaken.erase(std::ranges::unique(rampsTaken).begin(), rampsTaken.end());
    const bool mute =
        command == "note-mute-toggle"
            ? !(std::ranges::all_of(taken, [&](std::size_t i) { return events[i].muted; }) &&
                std::ranges::all_of(rampsTaken, [&](std::size_t r) { return ramps[r].muted; }) &&
                std::ranges::all_of(chordsTaken, [&](std::size_t c) { return chords[c].muted; }))
            : !unmuting;
    std::string what;
    if (taken.empty() && rampsTaken.empty() && chordsTaken.size() == 1)
        what = "the " + core::chordText(chords[chordsTaken[0]].chord,
                                        host_.chordKey(song, id, chords[chordsTaken[0]].start),
                                        host_.ownChords());
    else if (taken.empty() && rampsTaken.size() == 1 && chordsTaken.empty())
        what = "the " + core::toString(ramps[rampsTaken[0]].lane) + " ramp";
    else if (taken.size() == 1 && rampsTaken.empty() && chordsTaken.empty() &&
             events[taken[0]].isNote())
        what = core::pitchName(
            std::get<core::Note>(events[taken[0]].data).pitch,
            core::spellingKey(document_.song(), list_.track(), events[taken[0]].tick));
    else
    {
        what = putWhat(taken.size(), rampsTaken.size(), chordsTaken.size());
    }
    edit(std::string{mute ? "Mute " : "Unmute "} + what + " in " + trackName(),
         [&](core::Song& s)
         {
             s.updateEvents(*id,
                            [&](core::EventList& list)
                            {
                                for (const auto i : taken)
                                    list.setMuted(i, mute);
                            });
             for (const auto r : rampsTaken)
             {
                 auto ramp = s.ramps(*id)[r];
                 ramp.muted = mute;
                 s.replaceRamp(*id, r, ramp);
             }
             for (const auto c : chordsTaken)
             {
                 auto object = s.chordObjects(*id)[c];
                 object.muted = mute;
                 s.replaceChordObject(*id, c, object);
             }
         });
    return true;
}

std::optional<std::size_t> EventListView::tempoRampOf(std::size_t row) const
{
    if (row >= list_.rows().size() || list_.rows()[row].kind != RowKind::Tempo)
    {
        return std::nullopt;
    }
    return document_.song().writtenTempo()[list_.rows()[row].index].ramp;
}

bool EventListView::muteConductor(std::string_view command)
{
    // Tempo changes and ramps, as in the tempo lane (decided 9 December 2026): kept and shown,
    // not played. The song needs its meters and labels, and each section its own tempo.
    const auto& song = document_.song();
    const auto written = song.writtenTempo();
    const auto& rows = list_.rows();
    const auto [first, last] = selectedRows().value_or(std::pair{row_, row_});
    const auto sectionStart = [&](core::Tick tick)
    {
        for (std::size_t s = 0; s < song.sections().size(); ++s)
            if (song.sectionStart(s) == tick)
                return true;
        return false;
    };
    std::vector<core::Tick> ticks;
    std::vector<std::size_t> rampsTaken;
    std::vector<bool> wasMuted;
    bool start = false;
    for (auto r = first; r <= last && r < rows.size(); ++r)
    {
        if (rows[r].kind != RowKind::Tempo)
            continue;
        const auto& w = written[rows[r].index];
        if (w.ramp)
            rampsTaken.push_back(*w.ramp);
        else if (sectionStart(w.change.tick))
            start = true;
        else
        {
            ticks.push_back(w.change.tick);
            wasMuted.push_back(w.change.muted);
        }
    }
    std::ranges::sort(rampsTaken);
    rampsTaken.erase(std::ranges::unique(rampsTaken).begin(), rampsTaken.end());
    if (ticks.empty() && rampsTaken.empty())
    {
        refuse(start ? "A section's own tempo at its start can't be muted, as the section needs "
                       "a tempo there"
                     : "Only tempo changes and tempo ramps can be muted: the song needs its "
                       "meters, and its keys and labels make no sound",
               MessageKind::Information);
        return true;
    }
    const auto ramps = song.tempoRamps();
    const bool mute =
        command == "note-mute-toggle"
            ? !(std::ranges::all_of(wasMuted, [](bool m) { return m; }) &&
                std::ranges::all_of(rampsTaken, [&](std::size_t r) { return ramps[r].muted; }))
            : command != "note-unmute";
    std::string what;
    if (ticks.empty() && rampsTaken.size() == 1)
        what = "the tempo ramp";
    else
    {
        if (!ticks.empty())
            what = std::to_string(ticks.size()) +
                   (ticks.size() == 1 ? " tempo change" : " tempo changes");
        if (!rampsTaken.empty())
            what += (what.empty() ? "" : " and ") + std::to_string(rampsTaken.size()) +
                    (rampsTaken.size() == 1 ? " tempo ramp" : " tempo ramps");
    }
    edit(std::string{mute ? "Mute " : "Unmute "} + what + " in the conductor",
         [&](core::Song& s)
         {
             s.updateTempoChanges(
                 [&](std::vector<core::TempoChange>& changes)
                 {
                     for (auto& change : changes)
                         if (std::ranges::find(ticks, change.tick) != ticks.end())
                             change.muted = mute;
                 });
             for (const auto r : rampsTaken)
             {
                 auto ramp = s.tempoRamps()[r];
                 ramp.muted = mute;
                 s.replaceTempoRamp(r, ramp);
             }
         });
    return true;
}

bool EventListView::refuseTempoRampChange(std::size_t ramp)
{
    refuse("That's a change of the tempo ramp at " +
               positionText(list_.meter(), document_.song().tempoRamps()[ramp].start) +
               ": , a r changes the ramp, and , a R bakes it",
           MessageKind::Information);
    return true;
}

bool EventListView::refuseRampPoint(std::size_t ramp)
{
    const auto& shown = document_.song().ramps(*list_.track())[ramp];
    refuse("That's a point of the " + core::toString(shown.lane) + " ramp at " +
               positionText(list_.meter(), shown.start) +
               ": change the ramp in the piano roll's lane, where , c R makes it events",
           MessageKind::Information);
    return true;
}

Inspection EventListView::inspection() const
{
    // A ramp's point shows its ramp, as the piano roll's lane does on it.
    if (const auto ramp = rampOf(row_))
    {
        return rampInspection(document_.song().ramps(*list_.track())[*ramp], list_.meter());
    }
    if (const auto ramp = tempoRampOf(row_))
    {
        return rampInspection(ConductorLaneSource::laneRamp(document_.song().tempoRamps()[*ramp]),
                              list_.meter());
    }
    auto result = inspect(list_, row_, host_.ownChords(), host_.guessed(document_.song()));
    if (list_.track() && list_.rows()[row_].kind == RowKind::Event)
    {
        const auto id = *list_.track();
        markEditable(result);
        addMusicalTiming(result, document_.song().events(id)[list_.rows()[row_].index],
                         list_.meter(), host_.timingUnit(document_.song().track(id)->grid));
    }
    return result;
}

std::optional<bool> EventListView::runInspector(std::string_view command)
{
    const auto change = [&](const std::string& heading, const std::string& text,
                            int steps) -> std::optional<std::string>
    {
        if (list_.track() && list_.rows()[row_].kind == RowKind::Chord)
            return changeChordRow(row_, heading, text, steps);
        if (!list_.track() || list_.rows()[row_].kind != RowKind::Event)
            return "No event to edit";
        const auto id = *list_.track();
        const auto event = document_.song().events(id)[list_.rows()[row_].index];
        const auto unit = host_.timingUnit(document_.song().track(id)->grid);
        const auto& meter = list_.meter();
        const auto result = isMusicalTimingField(heading)
                                ? (steps ? stepMusicalTiming(event, heading, steps, meter, unit)
                                         : setMusicalTiming(event, heading, text, meter, unit))
                                : (steps ? stepInspectorField(event, heading, steps, meter)
                                         : setInspectorField(event, heading, text, meter));
        if (const auto* why = std::get_if<std::string>(&result))
            return *why;
        const auto column = heading.starts_with("Start") ? Column::Position
                            : heading.starts_with("Length") || heading.starts_with("Ends")
                                ? Column::Length
                                : inspectorColumn(heading).value_or(Column::Data);
        return replaceEvent(row_, std::get<core::Event>(result), column);
    };
    return editor_.run(command, host_,
                       {
                           .inspection = [this] { return inspection(); },
                           .set = [&](const std::string& heading, const std::string& text)
                           { return change(heading, text, 0); },
                           .step = [&](const std::string& heading, int steps)
                           { return change(heading, {}, steps); },
                           .finished = [this](bool) { refresh(); },
                       });
}

Region EventListView::inspectorRegion() const
{
    const int position = static_cast<int>(
        list_.text(list_.rows().size() - 1, host_.ownChords())[Column::Position].size());
    return ui::inspectorRegion(inspection(), layout_.top[1], width_, cell_, position, &editor_,
                               nullptr, true);
}

Region EventListView::barRegion() const
{
    return trackBarRegion(document_.song(), track_, list_.rows()[row_].tick, list_.meter(),
                          layout_.top[0], width_, cell_);
}
} // namespace modal::ui
