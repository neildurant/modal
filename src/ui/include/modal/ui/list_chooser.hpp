// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/choice_list.hpp>
#include <modal/ui/key.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <utility>

namespace modal::ui
{

// A list to choose from, its prompt on the message row and the list above it, which takes the
// keys while it's open (decided 1 December 2026, as the loop label chooser had them): panic
// still goes through, Escape closes it, and Enter closes it and then does what it's for, so a
// question that asks takes the keys after it; moving keys move through the list, and typing
// narrows a narrowing one. The window owns one at a time.
class ListChooser
{
public:
    using Choose = std::function<void(std::size_t)>;

    // The prompt before what's typed ("Loop start: "), the list, and what Enter does with the
    // choice highlighted, by its place in the list.
    ListChooser(std::string prompt, ChoiceList list, Choose choose)
        : prompt_(std::move(prompt))
        , list_(std::move(list))
        , choose_(std::move(choose))
    {
    }

    const std::string& prompt() const { return prompt_; }
    const ChoiceList& list() const { return list_; }

    // What a key does, given the command it's bound to in command-line mode (empty if none).
    enum class Outcome : std::uint8_t
    {
        Kept,    // moved, typed, or nothing: still open
        Panic,   // for the window to panic, still open
        Closed,  // Escape
        Chosen,  // Enter on a choice: close, then choose()
        NoMatch, // Enter with nothing matching what's typed: still open
    };
    Outcome key(std::string_view command, const Key& key);

    // The choice Enter was on, and what to do with it, for the window to call once it's closed
    // the chooser.
    std::pair<std::size_t, Choose> chosen() { return {*list_.chosen(), std::move(choose_)}; }

private:
    std::string prompt_;
    ChoiceList list_;
    Choose choose_;
};

} // namespace modal::ui
