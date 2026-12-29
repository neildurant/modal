// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/piano_roll_panes.hpp>

#include <algorithm>
#include <numeric>
#include <string>

namespace modal::ui
{

int PianoRollPanes::rulerHeight() const
{
    // As many rows as the height of the whole view allows.
    return std::min(focused().songRulerRows() * std::max(cell_.height, 1), layout_.main.height);
}

bool PianoRollPanes::roomFor(std::size_t count) const
{
    return rows() / static_cast<int>(count) >= kLeastRows;
}

int PianoRollPanes::rows() const
{
    return (layout_.main.height - rulerHeight()) / std::max(cell_.height, 1);
}

std::pair<std::size_t, std::size_t> PianoRollPanes::shown() const
{
    const auto most = static_cast<std::size_t>(std::max(rows() / kLeastRows, 1));
    const auto count = std::min(most, panes_.size());
    // Those showing already, moved on only as far as brings the focused one in.
    const auto least = focus_ + 1 > count ? focus_ + 1 - count : 0;
    return {std::clamp(first_, least, std::min(focus_, panes_.size() - count)), count};
}

std::vector<int> PianoRollPanes::heights() const
{
    const auto [first, count] = shown();
    const int all = rows();
    const int number = static_cast<int>(count);
    std::vector<int> heights(count, all / number);
    if (heights_.size() == panes_.size())
    {
        const auto from = heights_.begin() + static_cast<std::ptrdiff_t>(first);
        const int were = std::accumulate(from, from + number, 0);
        for (std::size_t i = 0; i < count; ++i)
            heights[i] = std::max(heights_[first + i] * all / were, std::min(kLeastRows, all));
    }
    // What rounding left goes to the last, and what the least heights took comes off the tallest.
    int over = all - std::accumulate(heights.begin(), heights.end(), 0);
    if (over > 0)
        heights.back() += over;
    for (; over < 0; ++over)
        --*std::ranges::max_element(heights);
    return heights;
}

bool PianoRollPanes::resizeFocused(int by)
{
    if (panes_.size() == 1 || someHidden())
        return false;
    auto heights = this->heights();
    // The others in the order they give or take: those below, nearest first, then above.
    std::vector<std::size_t> others;
    for (auto i = focus_ + 1; i < heights.size(); ++i)
        others.push_back(i);
    for (auto i = focus_; i-- > 0;)
        others.push_back(i);
    int moved = 0;
    if (by < 0)
    {
        moved = std::min(-by, heights[focus_] - kLeastRows);
        heights[focus_] -= moved;
        heights[others.front()] += moved;
    }
    for (std::size_t i = 0; by > 0 && i < others.size(); ++i)
    {
        const int given = std::min(by - moved, heights[others[i]] - kLeastRows);
        heights[others[i]] -= given;
        heights[focus_] += given;
        moved += given;
    }
    if (moved == 0)
        return false;
    heights_ = std::move(heights);
    layOut();
    return true;
}

void PianoRollPanes::even()
{
    heights_.clear();
    layOut();
}

PianoRollView& PianoRollPanes::split()
{
    auto added = focused().split();
    heights_.clear();
    panes_.insert(panes_.begin() + static_cast<std::ptrdiff_t>(focus_) + 1, std::move(added));
    focus(focus_ + 1);
    return focused();
}

void PianoRollPanes::focus(std::size_t pane)
{
    catchUp();
    auto& from = focused();
    focus_ = std::min(pane, panes_.size() - 1);
    if (&focused() != &from)
        focused().takeView(from);
    layOut();
}

void PianoRollPanes::close()
{
    if (panes_.size() == 1)
        return;
    heights_.clear();
    const auto closed = focus_;
    focus(closed == 0 ? 1 : closed - 1);
    panes_.erase(panes_.begin() + static_cast<std::ptrdiff_t>(closed));
    if (focus_ > closed)
        --focus_;
    layOut();
}

void PianoRollPanes::closeOthers()
{
    auto kept = std::move(panes_[focus_]);
    panes_.clear();
    panes_.push_back(std::move(kept));
    focus_ = 0;
    heights_.clear();
    layOut();
}

std::optional<std::size_t> PianoRollPanes::showing(core::TrackId track)
{
    refresh(); // the song may just have changed
    if (focused().cursor().track == track)
        return focus_;
    const auto found = std::ranges::find_if(panes_, [&](const auto& pane)
                                            { return pane->cursor().track == track; });
    return found != panes_.end() ? std::optional{static_cast<std::size_t>(found - panes_.begin())}
                                 : std::nullopt;
}

void PianoRollPanes::catchUp() const
{
    if (version_ == document_.version())
        return;
    version_ = document_.version();
    for (const auto& pane : panes_)
        if (pane.get() != &focused())
            pane->refresh();
}

void PianoRollPanes::resize(const WindowLayout& layout, int width, CellSize cell)
{
    layout_ = layout;
    width_ = width;
    cell_ = cell;
    layOut();
}

void PianoRollPanes::layOut()
{
    if (width_ == 0)
        return;
    if (panes_.size() == 1)
    {
        panes_.front()->setPane(std::nullopt);
        panes_.front()->resize(layout_, width_, cell_);
        return;
    }
    PianoRollView::Pane shared;
    shared.viewHeight = layout_.main.height;
    focused().setPane(shared);
    const auto [first, count] = shown();
    first_ = first;
    for (std::size_t i = first; i < first + count; ++i)
        shared.keyColumns = std::max(shared.keyColumns, panes_[i]->keyColumnsNeeded());
    const int ruler = rulerHeight();
    shared.songRuler = {layout_.main.x, layout_.main.y, layout_.main.width, ruler};
    if (count < panes_.size())
        shared.number = std::to_string(focus_ + 1) + " of " + std::to_string(panes_.size());
    // The rest between those showing in whole lines, the last having what's over.
    const auto heights = this->heights();
    const int bottom = layout_.main.y + layout_.main.height;
    int y = layout_.main.y + ruler;
    for (std::size_t i = 0; i < panes_.size(); ++i)
    {
        shared.focused = i == focus_;
        panes_[i]->setPane(shared);
        if (i < first || i >= first + count)
            continue;
        auto own = layout_;
        own.main.y = y;
        own.main.height =
            i + 1 == first + count ? bottom - y : heights[i - first] * std::max(cell_.height, 1);
        y += own.main.height;
        panes_[i]->resize(own, width_, cell_);
    }
    share();
}

void PianoRollPanes::share() const
{
    const auto& from = focused();
    for (const auto& pane : panes_)
        if (pane.get() != &from)
            pane->showWith(from.pageFrom(), from.pageTo(), from.time(), from.playhead());
}

void PianoRollPanes::addRegions(Frame& frame) const
{
    if (panes_.size() > 1)
    {
        catchUp();
        share();
    }
    const auto [first, count] = shown();
    for (std::size_t i = first; i < first + count; ++i)
        if (i != focus_)
            panes_[i]->addRegions(frame);
    focused().addRegions(frame); // last, its lists over the others
}

} // namespace modal::ui
