// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/piano_roll_panes.hpp>

#include <algorithm>

namespace modal::ui
{

PianoRollView& PianoRollPanes::add()
{
    panes_.push_back(std::make_unique<PianoRollView>(document_, host_));
    layOut();
    return *panes_.back();
}

void PianoRollPanes::focus(std::size_t pane)
{
    focused().keepSelection();
    focus_ = std::min(pane, panes_.size() - 1);
    layOut();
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
    // The song's rows, as many as the height of the whole view allows.
    focused().setPane(shared);
    const int ruler = std::min(focused().songRulerRows() * line, layout_.main.height);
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
        share();
    for (const auto& pane : panes_)
        if (pane.get() != &focused())
            pane->addRegions(frame);
    focused().addRegions(frame); // last, its lists over the others
}

} // namespace modal::ui
