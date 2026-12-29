// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/ui/piano_roll_view.hpp>

#include <cstddef>
#include <memory>
#include <span>
#include <vector>

namespace modal::ui
{

// The piano roll's panes, from the top down, each a view of a track of its own (agreed 29
// December 2026). There's always at least one, and one of them has the focus: the piano roll
// that commands act on. Each stays at its address for as long as its pane is open.
class PianoRollPanes
{
public:
    PianoRollPanes(core::Document& document, ViewHost& host)
        : document_(document)
        , host_(host)
    {
        panes_.push_back(std::make_unique<PianoRollView>(document, host));
    }

    PianoRollView& focused() const { return *panes_[focus_]; }

    std::span<const std::unique_ptr<PianoRollView>> all() const { return panes_; }

    void refresh()
    {
        for (const auto& pane : panes_)
            pane->refresh();
        layOut();
    }

    // Adds a pane at the bottom, and moves the focus.
    PianoRollView& add();
    void focus(std::size_t pane);

    void resize(const WindowLayout& layout, int width, CellSize cell);
    void addRegions(Frame& frame) const;

    // A song new to the window starts with one pane.
    void showSong()
    {
        panes_.front()->showSong();
        panes_.resize(1);
        focus_ = 0;
    }

private:
    void layOut();
    // Tells the panes without the focus the page and times to show.
    void share() const;

    core::Document& document_;
    ViewHost& host_;
    std::vector<std::unique_ptr<PianoRollView>> panes_;
    std::size_t focus_ = 0;
    WindowLayout layout_;
    int width_ = 0;
    CellSize cell_{1, 1};
};

} // namespace modal::ui
