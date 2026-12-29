// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/ui/piano_roll_view.hpp>

#include <cstddef>
#include <memory>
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
    {
        panes_.push_back(std::make_unique<PianoRollView>(document, host));
    }

    PianoRollView& focused() const { return *panes_[focus_]; }

    void refresh()
    {
        for (const auto& pane : panes_)
            pane->refresh();
    }

    // A song new to the window starts with one pane.
    void showSong()
    {
        panes_.front()->showSong();
        panes_.resize(1);
        focus_ = 0;
    }

private:
    std::vector<std::unique_ptr<PianoRollView>> panes_;
    std::size_t focus_ = 0;
};

} // namespace modal::ui
