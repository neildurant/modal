// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_object.hpp>
#include <modal/core/event.hpp>
#include <modal/core/meter_map.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/arrange_page.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/bar_lines.hpp>
#include <modal/ui/cell_grid.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

constexpr Style kDim{Role::Dim, Role::Background, kPlain};
constexpr std::uint8_t kOwnMeterAlpha = 90;
constexpr std::uint8_t kFaint = 96; // the opacity of label lines
// A muted bar's grey at each density, from faint to full, as the green's shades go.
constexpr std::array<std::uint8_t, 4> kMutedDensity{70, 120, 180, 240};

std::string signatureText(core::TimeSignature signature)
{
    return std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator);
}

// Text placed at pixel positions along a row, left to right, leaving out any that would
// overlap the one before.
class Captions
{
public:
    Captions(Region& region, int y, CellSize cell)
        : region_(region)
        , y_(y)
        , cell_(cell)
    {
    }

    void add(int x, const std::string& text, Style style)
    {
        if (x < next_)
        {
            return;
        }
        auto characters = decodeUtf8(text);
        next_ = x + static_cast<int>(characters.size() + 1) * cell_.width;
        region_.text.push_back({x, y_, std::move(characters), style});
    }

private:
    Region& region_;
    int y_;
    CellSize cell_;
    int next_ = -1'000'000;
};

} // namespace

ArrangePage::ArrangePage(core::Song song)
    : song_(std::move(song))
    , end_(song_.end())
{
    findTakeTracks();
}

void ArrangePage::setSong(core::Song song)
{
    song_ = std::move(song);
    findTakeTracks();
    end_ = song_.end();
    track_ = song_.tracks().empty() ? 0 : std::min(track_, song_.tracks().size() - 1);
    time_ = std::clamp<core::Tick>(time_, 0, std::max<core::Tick>(end_ - 1, 0));
    if (stripCursor_)
    {
        stripCursor_ = std::min(*stripCursor_, song_.sections().size() - 1);
    }
    follow();
}

void ArrangePage::findTakeTracks()
{
    takeTracks_.clear();
    for (const auto& track : song_.tracks())
    {
        if (std::ranges::any_of(song_.sections(),
                                [&](const auto& section)
                                {
                                    // Any take can be compared with None, so any track
                                    // with one can show its lanes (decided 28 November 2026).
                                    const auto* part = section->content(track->id());
                                    return part && !part->takes.empty();
                                }))
            takeTracks_.push_back(track->id());
    }
}

void ArrangePage::setTakeLanes(std::span<const core::TrackId> expanded, const TakeChoice* choice)
{
    expandedTakeTracks_.assign(expanded.begin(), expanded.end());
    choosingTake_ =
        choice ? std::optional{std::pair{choice->track, choice->section}} : std::nullopt;
    follow();
}

const core::TrackContent* ArrangePage::lanePart(std::size_t track) const
{
    if (track >= song_.tracks().size() || takeRows(track) == 0)
        return nullptr;
    const auto id = song_.tracks()[track]->id();
    const bool choosing = choosingTake_ && choosingTake_->first == id;
    const auto section = choosing ? choosingTake_->second : song_.sectionAt(time_);
    return song_.sections()[section]->content(id);
}

int ArrangePage::laneCount(std::size_t track) const
{
    const auto* part = lanePart(track);
    return part ? takeLaneCount(*part) : 0;
}

std::optional<std::uint32_t> ArrangePage::laneTake() const
{
    const auto* part = lane_ ? lanePart(track_) : nullptr;
    if (!part)
        return std::nullopt;
    return *lane_ == 0 ? 0 : part->takes[*lane_ - 1].id;
}

void ArrangePage::setLaneTake(std::uint32_t take)
{
    const auto* part = stripCursor_ ? nullptr : lanePart(track_);
    lane_.reset();
    if (part && take == 0)
        lane_ = 0;
    else if (part)
    {
        const auto found = std::ranges::find(part->takes, take, &core::Take::id);
        if (found != part->takes.end())
            lane_ = static_cast<std::size_t>(found - part->takes.begin()) + 1;
    }
    follow();
}

// A lane that's gone, as the lanes close or the cursor moves to a part with fewer, leaves the
// cursor on the last there is, or on the track's own row.
void ArrangePage::fixLane()
{
    if (!lane_)
        return;
    const auto count = stripCursor_ ? 0 : laneCount(track_);
    if (count == 0)
        lane_.reset();
    else
        lane_ = std::min(*lane_, static_cast<std::size_t>(count - 1));
}

int ArrangePage::takeRows(std::size_t track) const
{
    const auto id = song_.tracks()[track]->id();
    const bool choosing = choosingTake_ && choosingTake_->first == id;
    if (!choosing && std::ranges::find(expandedTakeTracks_, id) == expandedTakeTracks_.end())
        return 0;
    const auto section = choosing ? choosingTake_->second : song_.sectionAt(time_);
    if (section >= song_.sections().size())
        return 0;
    const auto* part = song_.sections()[section]->content(id);
    return part && !part->takes.empty() ? std::min(trackRowsInView() / 2, takeLaneCount(*part)) : 0;
}

void ArrangePage::setCursor(std::size_t track, core::Tick time)
{
    // On the same track, on the same lane, as returning from a take's piano roll is.
    const auto to = song_.tracks().empty() ? 0 : std::min(track, song_.tracks().size() - 1);
    if (to != track_)
        lane_.reset();
    track_ = to;
    time_ = std::clamp<core::Tick>(time, 0, std::max<core::Tick>(end_ - 1, 0));
    follow();
}

void ArrangePage::showTime(core::Tick time, bool smooth)
{
    const core::Tick column = columnTicks();
    const core::Tick visible = viewColumns() * column;
    if (time >= leftTick_ && time <= leftTick_ + visible / 3)
    {
        return;
    }
    const core::Tick endColumns = (end_ + column - 1) / column;
    const core::Tick lastLeft = std::max<core::Tick>(endColumns - viewColumns(), 0) * column;
    const auto left = std::max<core::Tick>(time - visible / 3, 0);
    leftTick_ = std::clamp<core::Tick>(smooth ? left : left / column * column, 0, lastLeft);
}

void ArrangePage::setStripCursor(std::optional<std::size_t> section)
{
    stripCursor_ = section;
    if (section)
    {
        lane_.reset();
        stripCursor_ = std::min(*section, song_.sections().size() - 1);
        time_ = song_.sectionStart(*stripCursor_);
        showTime(time_);
    }
}

void ArrangePage::setView(std::size_t topTrack, core::Tick leftTick, std::size_t zoom)
{
    zoom_ = std::min(zoom, kZooms.size() - 1);
    topTrack_ = topTrack;
    leftTick_ = std::max<core::Tick>(leftTick, 0);
    follow();
}

int ArrangePage::density(std::size_t notes, core::Tick length, core::Ppqn ppqn)
{
    if (notes == 0 || length <= 0)
    {
        return 0;
    }
    // In notes to a quarter note, times four, against the thresholds times four.
    const core::Tick perQuarter = static_cast<core::Tick>(notes) * ppqn.quarter() * 4;
    return perQuarter < 3 * length    ? 1
           : perQuarter < 6 * length  ? 2
           : perQuarter < 12 * length ? 3
                                      : 4;
}

void ArrangePage::resize(Rect main, CellSize cell)
{
    main_ = main;
    cell_ = {std::max(cell.width, 1), std::max(cell.height, 1)};
    follow();
}

const core::Track& ArrangePage::currentTrack() const
{
    return *song_.tracks()[track_];
}

const core::MeterMap& ArrangePage::meterOf(const core::Track& track) const
{
    return song_.meter(track.id());
}

std::int64_t ArrangePage::bar() const
{
    return meterOf(currentTrack()).toBarBeatTick(time_).bar;
}

std::int64_t ArrangePage::lastBar(const core::Track& track) const
{
    return meterOf(track).toBarBeatTick(end_ - 1).bar;
}

core::Tick ArrangePage::columnTicks() const
{
    return std::max<core::Tick>(kZooms[zoom_].toTicks(song_.ppqn()), 1);
}

int ArrangePage::tempoRows() const
{
    // Large only where it leaves room for two tracks below the ruler.
    const auto strip = shownTempoStrip(song_, song_.arrangeTempoStrip);
    if (strip == core::TempoStrip::Large &&
        main_.height < (5 + kLargeTempoStripRows + 2) * cell_.height)
        return tempoStripRows(core::TempoStrip::Small);
    return tempoStripRows(strip);
}

int ArrangePage::keyRows() const
{
    // Where it leaves room for two tracks below the ruler.
    return !song_.keys().empty() && main_.height >= (5 + tempoRows() + 1 + 2) * cell_.height ? 1
                                                                                             : 0;
}

int ArrangePage::chordRows() const
{
    // Where it leaves room for two tracks below the ruler, as the key strip does.
    return chordLane_ && main_.height >= (5 + tempoRows() + keyRows() + 1 + 2) * cell_.height ? 1
                                                                                              : 0;
}

void ArrangePage::setChordLane(bool shown)
{
    chordLane_ = shown;
    follow();
}

int ArrangePage::trackRowsInView() const
{
    return std::max(main_.height / cell_.height - rulerRows(), 1);
}

int ArrangePage::viewTracks() const
{
    const int room = trackRowsInView();
    if (expandedTakeTracks_.empty() && !choosingTake_)
        return room;
    int rows = 0;
    int visible = 0;
    for (auto i = topTrack_; i < song_.tracks().size() && rows < room; ++i)
    {
        ++visible;
        rows += 1 + takeRows(i);
    }
    return std::max(visible, 1);
}

int ArrangePage::headerColumns() const
{
    // The number and a space, the name and a space, then the buttons, each with a space after.
    int columns = 4 + nameColumns_ + 1 + 1;
    for (const auto field : columns_)
    {
        columns += trackColumn(field).width;
    }
    return columns + (takeTracks_.empty() ? 0 : kTrackButtonColumns + 1);
}

int ArrangePage::viewColumns() const
{
    return std::max(main_.width / cell_.width - headerColumns(), 1);
}

void ArrangePage::goToBar(std::int64_t bar)
{
    if (song_.tracks().empty())
    {
        return;
    }
    time_ =
        meterOf(currentTrack()).barStart(std::clamp<std::int64_t>(bar, 1, lastBar(currentTrack())));
    follow();
}

void ArrangePage::moveTracks(std::int64_t by, bool overLanes)
{
    if (song_.tracks().empty())
    {
        return;
    }
    if (overLanes)
    {
        const auto last = static_cast<std::int64_t>(song_.tracks().size()) - 1;
        track_ = static_cast<std::size_t>(
            std::clamp<std::int64_t>(static_cast<std::int64_t>(track_) + by, 0, last));
        lane_.reset();
        follow();
        return;
    }
    // A row at a time: a track's own row, then its lanes where they're open.
    const auto last = song_.tracks().size() - 1;
    for (; by > 0; --by)
    {
        const auto count = static_cast<std::size_t>(laneCount(track_));
        const auto next = lane_ ? *lane_ + 1 : 0;
        if (next < count)
            lane_ = next;
        else if (track_ < last)
        {
            ++track_;
            lane_.reset();
        }
        else
            break;
    }
    for (; by < 0; ++by)
    {
        if (lane_)
            lane_ = *lane_ == 0 ? std::nullopt : std::optional{*lane_ - 1};
        else if (track_ > 0)
        {
            --track_;
            const auto count = laneCount(track_);
            lane_ = count > 0 ? std::optional{static_cast<std::size_t>(count - 1)} : std::nullopt;
        }
        else
            break;
    }
    follow();
}

void ArrangePage::moveBars(std::int64_t by)
{
    if (!song_.tracks().empty())
    {
        goToBar(bar() + by);
    }
}

void ArrangePage::goToLastBar()
{
    if (!song_.tracks().empty())
    {
        goToBar(lastBar(currentTrack()));
    }
}

void ArrangePage::scrollTracks(std::int64_t by)
{
    topTrack_ = static_cast<std::size_t>(
        std::max<std::int64_t>(static_cast<std::int64_t>(topTrack_) + by, 0));
    moveTracks(by);
}

void ArrangePage::zoomBy(int steps)
{
    const auto last = static_cast<std::int64_t>(kZooms.size()) - 1;
    zoom_ = static_cast<std::size_t>(
        std::clamp<std::int64_t>(static_cast<std::int64_t>(zoom_) + steps, 0, last));
    leftTick_ = leftTick_ / columnTicks() * columnTicks(); // to a column of the new zoom
    follow();
}

void ArrangePage::resetZoom()
{
    zoomBy(static_cast<int>(kDefaultZoom) - static_cast<int>(zoom_));
}

void ArrangePage::scrollBars(std::int64_t by)
{
    if (song_.tracks().empty())
    {
        return;
    }
    const auto& meter = meterOf(currentTrack());
    const core::Tick from = meter.barStart(bar());
    const core::Tick to =
        meter.barStart(std::clamp<std::int64_t>(bar() + by, 1, lastBar(currentTrack())));
    time_ = to;
    leftTick_ = std::max<core::Tick>(leftTick_ + (to - from), 0);
    follow();
}

std::int64_t ArrangePage::barsInView() const
{
    if (song_.tracks().empty())
    {
        return 1;
    }
    const auto& meter = meterOf(currentTrack());
    const core::Tick right = leftTick_ + viewColumns() * columnTicks();
    std::int64_t bars = 0;
    for (auto bar = meter.toBarBeatTick(leftTick_).bar; meter.barStart(bar + 1) <= right; ++bar)
    {
        bars += meter.barStart(bar) >= leftTick_ ? 1 : 0;
    }
    return std::max<std::int64_t>(bars, 1);
}

void ArrangePage::centre()
{
    if (song_.tracks().empty())
    {
        return;
    }
    topTrack_ = static_cast<std::size_t>(
        std::max<std::int64_t>(static_cast<std::int64_t>(track_) - viewTracks() / 2, 0));
    const auto& meter = meterOf(currentTrack());
    const auto barNumber = meter.toBarBeatTick(time_).bar;
    const core::Tick middle =
        (meter.barStart(barNumber) + std::min(meter.barStart(barNumber + 1), end_)) / 2;
    const core::Tick column = columnTicks();
    const core::Tick left = std::max<core::Tick>(middle - viewColumns() * column / 2, 0);
    leftTick_ = left / column * column;
    follow(); // and back from past the song's end
}

void ArrangePage::follow()
{
    if (song_.tracks().empty())
    {
        return;
    }
    fixLane();
    // Tracks: scroll only as far as needed to keep the cursor's track in view, and no
    // further than the last track, with its lanes when the cursor's on one.
    const int rows = trackRowsInView();
    auto lastTop = song_.tracks().size() - 1;
    int used = 1 + takeRows(lastTop);
    while (lastTop > 0)
    {
        const int height = 1 + takeRows(lastTop - 1);
        if (used + height > rows)
            break;
        used += height;
        --lastTop;
    }
    auto top = std::min({topTrack_, track_, lastTop});
    const int cursorRows = 1 + (choosingTake_ || lane_ ? takeRows(track_) : 0);
    used = cursorRows;
    for (auto i = top; i < track_ && used <= rows; ++i)
        used += 1 + takeRows(i);
    if (used > rows)
    {
        // Walk back from the cursor to keep as many complete preceding rows as will fit.
        top = track_;
        used = cursorRows;
        while (top > 0)
        {
            const int height = 1 + takeRows(top - 1);
            if (used + height > rows)
                break;
            used += height;
            --top;
        }
    }
    topTrack_ = top;

    // Time, in whole columns: keep the cursor's bar fully in view, or its start if it's
    // longer than the view, and don't show more than needed after the end.
    const core::Tick column = columnTicks();
    const core::Tick visible = viewColumns() * column;
    const auto& meter = meterOf(currentTrack());
    const auto barNumber = meter.toBarBeatTick(time_).bar;
    const core::Tick start = meter.barStart(barNumber);
    const core::Tick barEnd = std::min(meter.barStart(barNumber + 1), end_);
    // The view may start anywhere, as scrollBars leaves it; when it must move to show the
    // cursor's bar, it moves to a column.
    const core::Tick endColumns = (end_ + column - 1) / column;
    const core::Tick lastLeft = std::max<core::Tick>(endColumns - viewColumns(), 0) * column;
    core::Tick left = std::clamp<core::Tick>(leftTick_, 0, lastLeft);
    if (barEnd > left + visible)
    {
        left = (barEnd - visible + column - 1) / column * column;
    }
    if (start < left)
    {
        left = start / column * column;
    }
    leftTick_ = left;
}

void ArrangePage::addRegions(Frame& frame, std::optional<core::Tick> playFrom,
                             std::optional<Selected> selected,
                             const std::vector<core::TrackId>& moving, bool ownMeters,
                             bool recording, const core::ArmedSpans& ranges,
                             const TakeChoice* choice, std::span<const core::LaneChord> laneChords,
                             core::OwnChords own, const core::GuessedKey& guessed) const
{
    const int columns = (main_.width + cell_.width - 1) / cell_.width;
    const int rows = (main_.height + cell_.height - 1) / cell_.height;
    const auto tracks = song_.tracks();
    const auto topTrack = topTrack_;
    std::vector<int> lines{rulerRows()};
    for (auto i = topTrack; i < tracks.size() && lines.back() < rows; ++i)
        lines.push_back(std::min(lines.back() + 1 + takeRows(i), rows));
    const int shownTracks = static_cast<int>(lines.size() - 1);
    const auto trackLine = [&](int line) { return lines[static_cast<std::size_t>(line)]; };
    // A selection on the cursor's track alone, the cursor on one of its lanes: the selection is
    // that lane's, drawn on it (decided 1 December 2026), as Copy to take copies that take.
    const bool onLane = selected && lane_ && !stripCursor_ && !selected->sections &&
                        selected->top == track_ && selected->bottom == track_;

    // The track headers, in text cells.
    CellGrid headers{columns, rows};
    // No title: the window's title bar and the song tabline show it (decided 9 December 2026).
    headers.write(0, kSectionRow, "Sections",
                  stripCursor_ ? Style{Role::CursorText, Role::Cursor, kBold} : kDim);
    headers.write(0, numberRow(), "Trk Name", kDim);
    // The track rows on a shade of their own, across the names, buttons and bars, which ties
    // each name to its bars, with no line between them, and so no look of a separate pane
    // (decided 13 November 2026, after use).
    const Style onRows{Role::Text, Role::TrackRows, kPlain};
    const Style dimOnRows{Role::Dim, Role::TrackRows, kPlain};
    for (int line = 0; line < shownTracks; ++line)
    {
        const auto index = topTrack + static_cast<std::size_t>(line);
        if (index >= tracks.size())
        {
            break;
        }
        const auto& track = *tracks[index];
        const int row = trackLine(line);
        headers.fill(0, row, headerColumns(), 1, {U' ', onRows});
        auto number = std::to_string(index + 1);
        number.insert(0, 3 - std::min<std::size_t>(number.size(), 3), ' ');
        headers.write(0, row, number,
                      index == track_ ? Style{Role::CursorText, Role::Cursor, kBold} : onRows);
        const bool isMoving = std::ranges::find(moving, track.id()) != moving.end();
        const Style moved{Role::Text, Role::Selection, kPlain};
        if (track.name.empty())
        {
            headers.write(4, row, std::string(static_cast<std::size_t>(nameColumns_), '-'),
                          isMoving ? moved : dimOnRows);
        }
        else
        {
            auto name = track.name.substr(0, static_cast<std::size_t>(nameColumns_));
            if (isMoving) // the whole of its column, as a band
            {
                name.resize(static_cast<std::size_t>(nameColumns_), ' ');
            }
            headers.write(4, row, name, isMoving ? moved : onRows);
        }
    }
    frame.push_back(gridRegion(headers, main_, cell_, Role::Background));
    // The buttons after the names, drawn as the Tracks view draws them, so they look and mean
    // the same; the cursor stays on the bars, the keys switching them for its track.
    for (int line = 0; line < shownTracks; ++line)
    {
        const auto index = topTrack + static_cast<std::size_t>(line);
        if (index >= tracks.size())
        {
            break;
        }
        int x = (4 + nameColumns_ + 1) * cell_.width;
        const int y = trackLine(line) * cell_.height;
        for (const auto field : columns_)
        {
            addTrackButton(frame.back(), x, y, cell_, field, *tracks[index], Role::TrackRows, false,
                           recording);
            x += trackColumn(field).width * cell_.width;
        }
        const auto id = tracks[index]->id();
        if (std::ranges::find(takeTracks_, id) != takeTracks_.end())
        {
            const bool expanded =
                std::ranges::find(expandedTakeTracks_, id) != expandedTakeTracks_.end() ||
                (choice && choice->track == id);
            const int edge = hairline(cell_);
            frame.back().under.push_back({{x, y + edge, kTrackButtonColumns * cell_.width,
                                           std::max(1, cell_.height - 2 * edge)},
                                          expanded ? Role::Selection : Role::Panel});
            frame.back().text.push_back(
                {x, y, U" K ", {expanded ? Role::Text : Role::Dim, Role::TrackRows, kBold}});
        }
    }

    // The timeline, in pixels.
    const int timelineX = headerColumns() * cell_.width;
    Region timeline{.bounds = {main_.x + timelineX, main_.y, std::max(main_.width - timelineX, 0),
                               main_.height},
                    .background = Role::Background,
                    .text = {},
                    .under = {},
                    .over = {}};
    if (tracks.empty())
    {
        frame.push_back(std::move(timeline));
        return;
    }
    const core::Tick column = columnTicks();
    const TimeScale scale{.start = leftTick_, .length = column, .x = 0, .width = cell_.width};
    const core::Tick right = leftTick_ + (timeline.bounds.width / cell_.width + 1) * column;
    const core::Tick shownEnd = std::min(right, end_);
    const int tracksTop = rulerRows() * cell_.height;
    const int tracksBottom = trackLine(shownTracks) * cell_.height;
    timeline.under.push_back(
        {{0, tracksTop, timeline.bounds.width, tracksBottom - tracksTop}, Role::TrackRows, 255});
    const int lineWidth = hairline(cell_); // also the space beside a line
    const core::Tick whole = core::NoteFraction{1, 1}.toTicks(song_.ppqn());
    // Gaps between bars while a column holds no more than a whole note; past that, bars are
    // too narrow for gaps, and the overall shape matters more than single bars.
    const int gap = column <= whole ? lineWidth : 0;
    const auto spaced = [&](core::Tick ticks)
    { return ticks * cell_.width >= minLineSpacing(cell_) * column; };

    // Where a track has a meter of its own, its whole section, which is tinted over its bars
    // below: by having one, not by its differing from the song's, since it won't follow the
    // song's either way (decided 13 November 2026).
    std::vector<Rect> ownRects;
    if (ownMeters)
    {
        for (int line = 0; line < shownTracks; ++line)
        {
            const auto id = tracks[topTrack + static_cast<std::size_t>(line)]->id();
            const int y = trackLine(line) * cell_.height;
            for (std::size_t s = 0; s < song_.sections().size(); ++s)
            {
                const auto from = std::max(song_.sectionStart(s), leftTick_);
                const auto to = std::min(song_.sectionStart(s + 1), shownEnd);
                const auto* content = song_.sections()[s]->content(id);
                if (from < to && content != nullptr && content->meter)
                {
                    const int x0 = scale.toX(from);
                    ownRects.push_back({x0, y, scale.toX(to) - x0, cell_.height});
                }
            }
        }
    }

    // The cursor's bar, as a span of time across every track, or a Visual selection in its
    // place, and the cursor's bar boxed on its own track: its sides in the gaps either side of
    // the bar's block, its top and bottom above and below it.
    int cursorX0 = 0;
    int cursorX1 = 0;
    int fillTop = tracksTop;
    int fillBottom = tracksBottom;
    // The cursor's bar across the tracks is a faint guide; a selection is shown in full, so
    // the two don't look alike (decided 1 December 2026, after use).
    const std::uint8_t columnAlpha = selected ? 255 : kCursorColumnAlpha;
    {
        const auto& meter = meterOf(currentTrack());
        const auto barNumber = meter.toBarBeatTick(time_).bar;
        const int x0 = scale.toX(meter.barStart(barNumber));
        const int x1 = scale.toX(std::min(meter.barStart(barNumber + 1), end_)) + gap;
        cursorX0 = x0;
        cursorX1 = x1;
        // While choosing a take, its range, the chooser's highlight the only cursor.
        if (choice)
        {
            cursorX0 = scale.toX(choice->from);
            cursorX1 = scale.toX(choice->to) + gap;
        }
        if (selected)
        {
            cursorX0 = scale.toX(selected->from);
            cursorX1 = scale.toX(selected->to) + gap;
            const auto row = [&](std::size_t track)
            {
                const auto shown = std::clamp<std::int64_t>(static_cast<std::int64_t>(track) -
                                                                static_cast<std::int64_t>(topTrack),
                                                            0, shownTracks);
                return trackLine(static_cast<int>(shown)) * cell_.height;
            };
            fillTop = row(selected->top);
            fillBottom = row(selected->bottom + 1);
            // On one track with the cursor on a lane, the selection's on that lane, drawn there.
            if (onLane)
                fillBottom = fillTop;
        }
        if (fillBottom > fillTop)
        {
            timeline.under.push_back(
                {{cursorX0, fillTop, cursorX1 - cursorX0, fillBottom - fillTop},
                 Role::Selection,
                 columnAlpha});
        }
        if (!stripCursor_ && !choice && (!lane_ || (selected && !onLane)) && track_ >= topTrack &&
            track_ < topTrack + static_cast<std::size_t>(shownTracks))
        {
            const int y = trackLine(static_cast<int>(track_ - topTrack)) * cell_.height;
            const int side = std::max(gap, 1);
            const int edge = std::max(cell_.height / 10, 1);
            const int width = std::max(x1 - x0, 2 * side);
            timeline.over.push_back({{x0, y, width, edge}, Role::Cursor, 255});
            timeline.over.push_back(
                {{x0, y + cell_.height - edge, width, edge}, Role::Cursor, 255});
            timeline.over.push_back({{x0, y, side, cell_.height}, Role::Cursor, 255});
            timeline.over.push_back(
                {{x0 + width - side, y, side, cell_.height}, Role::Cursor, 255});
        }
    }

    // Each track's bars.
    const int inset = cell_.height / 5;
    for (int line = 0; line < shownTracks; ++line)
    {
        const auto& track = *tracks[topTrack + static_cast<std::size_t>(line)];
        const int y = trackLine(line) * cell_.height;
        const auto& events = song_.events(track.id());
        // Chord objects count as the notes they play, starting where they start (agreed
        // 15 December 2026), as a held note counts only in the bar where it starts.
        const auto chords = song_.chordObjects(track.id());
        const auto voicings = core::chordObjectVoicings(chords);
        const bool empty = events.empty() && chords.empty();
        const auto& meter = meterOf(track);
        for (auto bar = meter.toBarBeatTick(leftTick_).bar;; ++bar)
        {
            const core::Tick start = meter.barStart(bar);
            if (start >= shownEnd)
            {
                break;
            }
            const core::Tick barEnd = std::min(meter.barStart(bar + 1), end_);
            const int x0 = scale.toX(start) + gap;
            const int width = std::max(scale.toX(barEnd) - x0, 1);
            if (empty)
            {
                if (spaced(barEnd - start))
                {
                    // On the bar line, where the label lines are.
                    const int dot = 2 * lineWidth;
                    timeline.under.push_back(
                        {{scale.toX(start), y + (cell_.height - dot) / 2, dot, dot},
                         Role::Dim,
                         255});
                }
                continue;
            }
            // The shade counts what plays; a bar that's all muted, or on a muted track, is grey,
            // shaded by what it holds, so grey is silent but not empty; one partly muted has a
            // grey band along its foot (decided 7 December 2026).
            const auto inBar = events.startingIn(start, barEnd);
            auto held = inBar.size();
            auto muted = static_cast<std::size_t>(
                std::ranges::count_if(inBar, [](const core::Event& e) { return e.muted; }));
            for (std::size_t c = 0; c < chords.size(); ++c)
            {
                if (chords[c].start >= start && chords[c].start < barEnd)
                {
                    held += voicings[c].size();
                    muted += chords[c].muted ? voicings[c].size() : 0;
                }
            }
            const bool silent = track.mute || muted == held;
            const auto level = density(silent ? held : held - muted, barEnd - start, song_.ppqn());
            if (level == 0)
            {
                // Dim where it crosses the cursor's bar, as the empty tracks' dots are, since
                // beat-line is close to the selection's colour; only on the rows a selection
                // takes, so it doesn't run above and below a box (found 14 November 2026).
                const int thickness = std::max(cell_.height / 16, 1);
                const int lineY = y + (cell_.height - thickness) / 2;
                timeline.under.push_back({{x0, lineY, width, thickness}, Role::BeatLine, 255});
                const int from = std::max(x0, cursorX0);
                const int to = std::min(x0 + width, cursorX1);
                if (from < to && y >= fillTop && y < fillBottom)
                {
                    timeline.under.push_back({{from, lineY, to - from, thickness}, Role::Dim, 255});
                }
            }
            else if (silent)
            {
                timeline.under.push_back({{x0, y + inset, width, cell_.height - 2 * inset},
                                          Role::Dim,
                                          kMutedDensity[static_cast<std::size_t>(level - 1)]});
            }
            else
            {
                const auto role = static_cast<Role>(static_cast<int>(Role::Density1) + level - 1);
                timeline.under.push_back(
                    {{x0, y + inset, width, cell_.height - 2 * inset}, role, 255});
                if (muted > 0)
                {
                    // Below the bar, on the row's own shade, which the theme's grey is made to
                    // stand out from, where on the green it faded into the light shades or the
                    // full ones by theme (decided on trial, 8 December 2026).
                    const int band = std::max(inset - 1, 2);
                    timeline.under.push_back(
                        {{x0, y + cell_.height - band, width, band}, Role::Dim, 255});
                }
            }
        }
    }

    // Over the bars, so they change colour, which a tint behind them barely showed (decided
    // 13 November 2026, after use), their density still showing through.
    for (const auto& rect : ownRects)
    {
        timeline.under.push_back({rect, Role::OwnMeter, kOwnMeterAlpha});
    }
    for (int line = 0; line < shownTracks; ++line)
    {
        const auto id = tracks[topTrack + static_cast<std::size_t>(line)]->id();
        addTakeBands(timeline, song_, id, scale, leftTick_, shownEnd,
                     trackLine(line) * cell_.height, cell_);
    }

    // The ruler (its rows in ArrangePage): the section strip, labels by name, marks, the
    // conductor's meters, the tempo strip, the keys, and its bars, numbered where there's room.
    // Section starts and labels: faint lines under the text and bars, so as not to distract,
    // through the ruler and across the tracks. Labels are named up to the next line, cut
    // short with an ellipsis or left out if there's no room; sections are named on the strip.
    // A label at a section's start is named too, its line the section's.
    std::vector<core::Label> labels;
    for (std::size_t i = 0; i < song_.sections().size(); ++i)
    {
        labels.push_back({song_.sectionStart(i), {}}); // named on the strip
    }
    for (const auto& label : song_.labels())
    {
        if (const auto at = std::ranges::find(labels, label.tick, &core::Label::tick);
            at != labels.end())
        {
            at->name = label.name;
        }
        else
        {
            labels.push_back(label);
        }
    }
    std::ranges::stable_sort(labels, {}, &core::Label::tick);
    std::vector<int> labelLines; // drawn through the ruler once its text is placed
    for (std::size_t i = 0; i < labels.size(); ++i)
    {
        const auto tick = labels[i].tick;
        if (tick < leftTick_ || tick >= shownEnd)
        {
            continue;
        }
        const int x = scale.toX(tick);
        labelLines.push_back(x);
        timeline.under.push_back(
            {{x, tracksTop, lineWidth, tracksBottom - tracksTop}, Role::Label, kFaint});
        if (labels[i].name.empty())
        {
            continue; // a section's start
        }
        const int textX = x + 2 * lineWidth;
        // Characters, to the next label, or past the edge.
        int roomEnd = textX + timeline.bounds.width * cell_.width;
        if (i + 1 < labels.size())
        {
            roomEnd = scale.toX(labels[i + 1].tick) - lineWidth;
        }
        const int room = (roomEnd - textX) / cell_.width;
        auto name = decodeUtf8(labels[i].name);
        if (static_cast<int>(name.size()) > room)
        {
            if (room < kMinSegmentCharacters + 1)
            {
                continue;
            }
            name.resize(static_cast<std::size_t>(room - 1));
            name += U'\u2026';
        }
        timeline.text.push_back({textX,
                                 kLabelRow * cell_.height,
                                 std::move(name),
                                 {Role::Label, Role::Background, kPlain}});
    }
    // The conductor's meter changes, each named if the name fits before the next
    // change, or else shown by a tick, so a short change, such as a single bar, never hides
    // the one after it.
    const auto& reference = song_.meter();
    const auto changes = reference.changes();
    for (std::size_t i = 0; i < changes.size(); ++i)
    {
        const auto tick = changes[i].tick;
        if (tick < leftTick_ || tick >= shownEnd)
        {
            continue;
        }
        const int x = scale.toX(tick);
        auto text = signatureText(changes[i].signature);
        const int room = i + 1 < changes.size() ? scale.toX(changes[i + 1].tick) - x - 4 * lineWidth
                                                : timeline.bounds.width;
        if (static_cast<int>(text.size()) * cell_.width <= room)
        {
            timeline.text.push_back(
                {x + 2 * lineWidth, kMeterRow * cell_.height, decodeUtf8(text), kDim});
        }
        else
        {
            const int height = cell_.height / 3;
            timeline.under.push_back(
                {{x, kMeterRow * cell_.height + height, lineWidth, height}, Role::Dim, 255});
        }
    }
    // Bar numbers, counted in sections: bar 1 and the bar of each section start and label
    // start one. Each
    // section's first bar is numbered, then every n bars into it, for n of 1, 2, 4, 8..., as
    // few as fit the widest number and a space into n of the shortest bar. A number shows
    // only if it fits before the next section's, so the sections' numbers come first.
    core::Tick shortest = reference.barStart(2);
    for (const auto& change : reference.changes())
    {
        shortest = std::min(shortest, change.signature.barLength().toTicks(song_.ppqn()));
    }
    const auto lastNumber = std::to_string(reference.toBarBeatTick(end_ - 1).bar);
    const core::Tick numberWidth = static_cast<core::Tick>(lastNumber.size() + 1) * cell_.width;
    std::int64_t every = 1;
    while (every < 1024 && every * shortest * cell_.width < numberWidth * column)
    {
        every *= 2;
    }
    std::vector<std::int64_t> sections{1};
    for (const auto& label : labels)
    {
        sections.push_back(reference.toBarBeatTick(label.tick).bar);
    }
    std::ranges::sort(sections);
    const auto [last, unique] = std::ranges::unique(sections);
    sections.erase(last, unique);

    Captions numbers{timeline, numberRow() * cell_.height, cell_};
    for (auto bar = reference.toBarBeatTick(leftTick_).bar;; ++bar)
    {
        const core::Tick start = reference.barStart(bar);
        if (start >= shownEnd)
        {
            break;
        }
        const auto next = std::ranges::upper_bound(sections, bar);
        const auto section = *std::prev(next);
        if ((bar - section) % every != 0)
        {
            continue;
        }
        const auto text = std::to_string(bar);
        const int x = scale.toX(start) + 2 * lineWidth;
        const bool fits =
            next == sections.end() ||
            x + static_cast<int>(text.size()) * cell_.width < scale.toX(reference.barStart(*next));
        if (fits)
        {
            numbers.add(x, text, {});
        }
    }
    // The section strip: each section a block across its span, neighbours in two shades, named
    // as far as there's room, in the colour of the sections' lines; the cursor's section boxed when
    // the cursor is on the strip.
    {
        const int y = kSectionRow * cell_.height;
        const int stripInset = std::max(cell_.height / 10, 1);
        for (std::size_t i = 0; i < song_.sections().size(); ++i)
        {
            const core::Tick start = song_.sectionStart(i);
            const core::Tick finish = song_.sectionStart(i + 1);
            if (finish <= leftTick_ || start >= right)
            {
                continue;
            }
            const int x0 = std::max(scale.toX(start), 0) + gap;
            const int x1 = scale.toX(std::min(finish, right));
            if (x1 <= x0)
            {
                continue;
            }
            const bool picked =
                selected && selected->sections && start >= selected->from && start < selected->to;
            timeline.under.push_back({{x0, y + stripInset, x1 - x0, cell_.height - 2 * stripInset},
                                      picked       ? Role::Selection
                                      : i % 2 == 0 ? Role::Panel
                                                   : Role::Bar,
                                      255});
            const int room = (x1 - x0 - 2 * lineWidth) / cell_.width;
            const auto& section = *song_.sections()[i];
            auto name = decodeUtf8(section.name());
            if (room - static_cast<int>(name.size()) >= 9) // room for at least " · 1 take"
            {
                std::size_t count = 0;
                for (const auto& track : song_.tracks())
                {
                    if (const auto* part = section.content(track->id());
                        part && core::hasComping(*part))
                    {
                        count += part->takes.size();
                    }
                }
                if (count > 0)
                {
                    auto caption = decodeUtf8(" · " + std::to_string(count) +
                                              (count == 1 ? " take" : " takes"));
                    if (static_cast<int>(name.size() + caption.size()) <= room)
                    {
                        const int x = x0 + lineWidth + static_cast<int>(name.size()) * cell_.width;
                        timeline.text.push_back(
                            {x, y, std::move(caption), {Role::Text, Role::Background, kPlain}});
                    }
                }
            }
            if (static_cast<int>(name.size()) > room)
            {
                if (room < kMinSegmentCharacters + 1)
                {
                    name.clear();
                }
                else
                {
                    name.resize(static_cast<std::size_t>(room - 1));
                    name += U'…';
                }
            }
            if (!name.empty())
            {
                timeline.text.push_back(
                    {x0 + lineWidth, y, std::move(name), {Role::Label, Role::Background, kBold}});
            }
            if (stripCursor_ == i)
            {
                const int edge = std::max(cell_.height / 10, 1);
                const int side = std::max(gap, 1);
                timeline.over.push_back({{x0, y, x1 - x0, edge}, Role::Cursor, 255});
                timeline.over.push_back(
                    {{x0, y + cell_.height - edge, x1 - x0, edge}, Role::Cursor, 255});
                timeline.over.push_back({{x0, y, side, cell_.height}, Role::Cursor, 255});
                timeline.over.push_back({{x1 - side, y, side, cell_.height}, Role::Cursor, 255});
            }
        }
    }
    if (keyRows() > 0)
    {
        addKeyStrip(
            timeline, song_, leftTick_, shownEnd, (kTempoRow + tempoRows()) * cell_.height,
            [&](core::Tick tick) { return scale.toX(tick); }, cell_);
    }
    if (chordRows() > 0 && track_ < tracks.size())
    {
        addChordStrip(
            timeline, laneChords, song_, tracks[track_]->id(), leftTick_, shownEnd,
            (kTempoRow + tempoRows() + keyRows()) * cell_.height,
            [&](core::Tick tick) { return scale.toX(tick); }, cell_, own, true, guessed);
    }
    // The labels' lines through the ruler and the section strip, over its blocks, a row at a
    // time, broken only where a caption of the row sits across a line, so the line never runs
    // through text.
    for (const int x : labelLines)
    {
        for (int row = 0; row < rulerRows(); ++row)
        {
            const int y = row * cell_.height;
            const bool covered =
                std::ranges::any_of(timeline.text,
                                    [&](const TextRun& run)
                                    {
                                        const int right =
                                            run.x + static_cast<int>(run.text.size()) * cell_.width;
                                        return run.y == y && run.x < x + lineWidth && right > x;
                                    });
            if (!covered)
            {
                timeline.under.push_back({{x, y, lineWidth, cell_.height}, Role::Label, kFaint});
            }
        }
    }
    // The end of the song.
    if (end_ < right)
    {
        timeline.under.push_back({{scale.toX(end_), tracksTop, lineWidth, tracksBottom - tracksTop},
                                  Role::BarLine,
                                  255});
    }
    // The punch and loop ranges armed, along the ruler's foot.
    addRangeBrackets(
        timeline, ranges, leftTick_, right, [&](core::Tick tick) { return scale.toX(tick); },
        timeline.bounds.width, tracksTop, cell_);
    // In a row of their own (decided November 2026, as they and the labels' names ran into each
    // other in one): the play-from marker, and the marks (ma), each its letter at its time. A
    // track's mark is a dot in the track's row too, if it's shown. Marks at one time go in the
    // order of their rows from the top, the conductor's first, so the letters read as the dots
    // below them do (decided November 2026).
    std::vector<RowSign> signs;
    if (playFrom && *playFrom >= leftTick_ && *playFrom < right)
    {
        signs.push_back(
            {scale.toX(*playFrom), kSignRow * cell_.height, U'▶', Role::Accent, {}, false});
    }
    std::vector<std::pair<std::size_t, const core::Mark*>> marks; // with its row, the conductor 0
    for (const auto& mark : song_.marks())
    {
        if (mark.tick < leftTick_ || mark.tick >= shownEnd)
        {
            continue;
        }
        std::size_t row = 0;
        if (mark.track)
        {
            const auto it =
                std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == *mark.track; });
            row = static_cast<std::size_t>(it - tracks.begin()) + 1;
        }
        marks.emplace_back(row, &mark);
    }
    std::ranges::sort(
        marks, [](const auto& a, const auto& b)
        { return std::pair{a.second->tick, a.first} < std::pair{b.second->tick, b.first}; });
    for (const auto& [row, mark] : marks)
    {
        const int x = scale.toX(mark->tick) + 2 * lineWidth;
        signs.push_back({x,
                         kSignRow * cell_.height,
                         static_cast<char32_t>(mark->letter),
                         Role::Text,
                         {},
                         true,
                         {},
                         true});
        if (row > topTrack && row <= tracks.size() &&
            row <= topTrack + static_cast<std::size_t>(shownTracks))
        {
            addMarkDot(timeline, x, trackLine(static_cast<int>(row - 1 - topTrack)) * cell_.height,
                       cell_);
        }
    }
    addRowSigns(timeline, std::move(signs), cell_);
    if (const int tempo = tempoRows(); tempo > 0)
    {
        addTempoStrip(
            timeline, song_.tempo(), song_.tempoRamps(), leftTick_, shownEnd,
            kTempoRow * cell_.height, tempo, [&](core::Tick tick) { return scale.toX(tick); },
            cell_);
    }
    // The playhead, a line through the ruler and the tracks.
    if (playhead_ && *playhead_ >= leftTick_ && *playhead_ < right)
    {
        timeline.over.push_back(
            {{scale.toX(*playhead_), 0, 2 * lineWidth, tracksBottom}, Role::Accent, 255});
    }
    frame.push_back(std::move(timeline));
    auto takeScale = scale;
    takeScale.x = timelineX;
    for (int line = 0; line < shownTracks; ++line)
    {
        const int start = trackLine(line) + 1;
        const int count = trackLine(line + 1) - start;
        if (count <= 0)
            continue;
        const auto index = topTrack + static_cast<std::size_t>(line);
        const auto id = tracks[index]->id();
        const auto lanes = takeLaneDisplay(song_, {id, time_, std::nullopt},
                                           choice && choice->track == id ? choice : nullptr);
        std::optional<TakeLaneCursor> laneCursor;
        if (lane_ && index == track_ && (!selected || onLane) && !stripCursor_ && !choice)
        {
            const auto& meter = meterOf(currentTrack());
            const auto barNumber = meter.toBarBeatTick(time_).bar;
            laneCursor = TakeLaneCursor{
                *lane_, meter.barStart(barNumber), std::min(meter.barStart(barNumber + 1), end_),
                onLane ? std::optional{std::pair{selected->from, selected->to}} : std::nullopt};
        }
        // The cursor's bar, or the selection, through the lanes of the tracks it covers.
        const int rowTop = trackLine(line) * cell_.height;
        const auto highlight = rowTop >= fillTop && rowTop < fillBottom
                                   ? std::optional{TakeLaneColumn{
                                         timelineX + cursorX0, timelineX + cursorX1, columnAlpha}}
                                   : std::nullopt;
        frame.push_back(takeLanes(
            lanes, {main_.x, main_.y + start * cell_.height, main_.width, count * cell_.height},
            takeScale, cell_, true, laneCursor, highlight));
    }
}

std::string ArrangePage::status() const
{
    if (song_.tracks().empty())
    {
        return "no tracks";
    }
    const auto& track = currentTrack();
    return "track " + std::to_string(track_ + 1) + "  bar " + std::to_string(bar()) + "/" +
           std::to_string(lastBar(track)) + "  " +
           signatureText(meterOf(track).signatureAt(time_)) + "  zoom " +
           core::toString(kZooms[zoom_]);
}

} // namespace modal::ui
