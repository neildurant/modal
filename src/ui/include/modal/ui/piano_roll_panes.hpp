// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/ui/piano_roll_view.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <utility>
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
    {
        panes_.push_back(std::make_unique<PianoRollView>(document, host));
    }

    // The least a pane is any use at, in rows: its title, eight of notes and three of lane.
    static constexpr int kLeastRows = 12;
    static constexpr int kResizeRows = 3; // a step taller or shorter

    PianoRollView& focused() const { return *panes_[focus_]; }
    std::size_t focus() const { return focus_; } // counting from 0 at the top

    std::span<const std::unique_ptr<PianoRollView>> all() const { return panes_; }

    void refresh()
    {
        for (const auto& pane : panes_)
            pane->refresh();
        version_ = document_.version();
        layOut();
    }

    // Whether so many panes would each have the least height.
    bool roomFor(std::size_t count) const;
    // Splits the focused pane, the new one below it like it and taking the focus; moves the
    // focus, the time and page going with it; and closes the focused pane, the one above taking
    // the focus, or below from the top one, or every other. The last pane stays.
    PianoRollView& split();
    void focus(std::size_t pane);
    void close();
    void closeOthers();

    // Makes the focused pane taller by so many rows, or shorter if negative, the panes below
    // giving or taking them and then those above, as far as each keeps the least height;
    // whether it changed. And makes them all the same height, as opening or closing one does.
    bool resizeFocused(int rows);
    void even();
    // Whether the window's too short for them all: as many show as have the least height, the
    // focused one always among them, and the others come back once there's room.
    bool someHidden() const { return shown().second < panes_.size(); }

    // The pane showing a track, the focused one before any other.
    std::optional<std::size_t> showing(core::TrackId track);

    void resize(const WindowLayout& layout, int width, CellSize cell);
    void addRegions(Frame& frame) const;

    // A song new to the window starts with one pane.
    void showSong()
    {
        panes_.resize(1);
        panes_.front()->showSong();
        focus_ = 0;
        heights_.clear();
    }

private:
    void layOut();
    // The song's ruler's height, above the panes.
    int rulerHeight() const;
    int rows() const; // whole ones, for the panes to share
    // The first pane showing, and how many do.
    std::pair<std::size_t, std::size_t> shown() const;
    // Their heights in rows, adding up to all there are.
    std::vector<int> heights() const;
    // The panes without the focus don't hear of changes made in the focused one, so they're
    // brought up to date before they're drawn or gone to.
    void catchUp() const;
    // Tells the panes without the focus the page and times to show.
    void share() const;

    core::Document& document_;
    std::vector<std::unique_ptr<PianoRollView>> panes_;
    std::size_t focus_ = 0;
    std::size_t first_ = 0; // the first showing, while some are hidden
    // Each pane's height in rows as last set, which a window of another height keeps in
    // proportion; none while they're even.
    std::vector<int> heights_;
    mutable std::uint64_t version_ = 0; // of the song, when they were last up to date
    WindowLayout layout_;
    int width_ = 0;
    CellSize cell_{1, 1};
};

} // namespace modal::ui
