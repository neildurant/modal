// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/piano_roll_panes.hpp>

#include <algorithm>

namespace modal::ui
{

int PianoRollPanes::rulerHeight() const
{
    // As many rows as the height of the whole view allows.
    return std::min(focused().songRulerRows() * std::max(cell_.height, 1), layout_.main.height);
}

bool PianoRollPanes::roomFor(std::size_t count) const
{
    const int rows = (layout_.main.height - rulerHeight()) / std::max(cell_.height, 1);
    return rows / static_cast<int>(count) >= kLeastRows;
}

PianoRollView& PianoRollPanes::split()
{
    auto added = focused().split();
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
    int keyColumns = 0;
    for (const auto& pane : panes_)
        keyColumns = std::max(keyColumns, pane->keyColumnsNeeded());
    PianoRollView::Pane shared;
    shared.viewHeight = layout_.main.height;
    shared.keyColumns = keyColumns;
    const int line = std::max(cell_.height, 1);
    focused().setPane(shared);
    const int ruler = rulerHeight();
    shared.songRuler = {layout_.main.x, layout_.main.y, layout_.main.width, ruler};
    // The rest between the panes in whole lines, the last having what's over.
    const int count = static_cast<int>(panes_.size());
    const int each = (layout_.main.height - ruler) / line / count * line;
    int y = layout_.main.y + ruler;
    for (std::size_t i = 0; i < panes_.size(); ++i)
    {
        auto own = layout_;
        const bool last = i + 1 == panes_.size();
        own.main.y = y;
        own.main.height = last ? layout_.main.y + layout_.main.height - y : each;
        y += own.main.height;
        shared.focused = i == focus_;
        panes_[i]->setPane(shared);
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
    for (const auto& pane : panes_)
        if (pane.get() != &focused())
            pane->addRegions(frame);
    focused().addRegions(frame); // last, its lists over the others
}

} // namespace modal::ui
