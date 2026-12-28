// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/choice_list.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/key.hpp>

#include <cstddef>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace modal::ui
{

// A list to tick any number of, as importing tracks and choosing ghosts use: j and k or the
// arrows move, Space ticks and a ticks every one, or none once every one is ticked. What Enter
// and Escape do is up to its owner.
class TickList
{
public:
    // The rows as they're shown, what they're called for "No track matches", which are ticked
    // and the one highlighted first.
    TickList(std::vector<std::u32string> rows, std::string noun, std::vector<bool> ticked,
             std::size_t current = 0);

    // Takes a key, with the command-line command it's bound to, if any.
    void key(const Key& key, std::string_view command);

    // The ticked rows, by their places in the list, in order.
    std::vector<std::size_t> ticked() const;
    std::size_t size() const { return ticked_.size(); }
    std::optional<std::size_t> highlighted() const { return list_.chosen(); }

    // As ChoiceList's, a box before each row.
    Region region(Rect field, Rect within, CellSize cell) const;

private:
    ChoiceList list_;
    std::vector<std::u32string> rows_;
    std::vector<bool> ticked_;
};

// Tracks' numbers and names in columns, for the start of such a list's rows: the names cut
// short where they're long, and every one as wide.
struct NumberedName
{
    std::size_t number;
    std::string name;
};
std::vector<std::u32string> numberedNames(std::span<const NumberedName> tracks);

// How many notes, in a column: "    1 note " or "  120 notes".
std::string noteCountText(std::size_t notes);

} // namespace modal::ui
