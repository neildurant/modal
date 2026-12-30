// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace modal::ui
{

// The line typed at the : prompt, with a cursor in it, and the lines run before, to recall,
// as in Vim's command line. History lasts the session.
class CommandLine
{
public:
    // The text, and the cursor's place in it, in characters from 0 to the text's length.
    const std::u32string& text() const { return text_; }
    std::size_t cursor() const { return cursor_; }

    // Starts a new, empty line, or one with text in it and the cursor at its end.
    void open();
    void open(std::u32string text);
    // Starts with a value in it, as a reference: a digit typed first takes its place, and
    // anything else, as +10 after it, goes on after it (decided 15 November 2026, after use).
    // After a chord it's a root that takes its place, and m7 or /E that goes on.
    void openValue(std::u32string text);
    bool replaceable() const { return replaceable_; }

    void insert(char32_t character);
    // Puts text in at the cursor, in place of a value the line was opened with.
    void paste(std::u32string_view text);
    // Deletes the character before the cursor, or after it; false if there's none.
    bool backspace();
    bool erase();
    void left();
    void right();
    void start();
    void end();
    void clear();
    // Replaces the text from one place to another with other text, the cursor after it.
    void replace(std::size_t from, std::size_t to, std::u32string_view text);

    // Recalls the line run before the one shown, or after it, returning to the line being
    // typed after the newest. False if there's none further.
    bool older();
    bool newer();

    // The line, as UTF-8, to run; it's added to the history, unless empty or the same as the
    // newest line there.
    std::string take();

private:
    void show(std::u32string text);

    std::u32string text_;
    std::size_t cursor_ = 0;
    std::vector<std::u32string> history_;
    std::size_t recalled_ = 0; // the history line shown, or history_.size() if none
    std::u32string draft_;     // the line being typed, kept while recalling others
    bool replaceable_ = false; // the value it was opened with, until something's typed
};

// Text from another program as a line takes it: each run of line breaks a space, but for those
// at its ends, which go, so that pasting never runs the line; a tab a space; and no other
// control characters.
std::u32string pastedLine(std::string_view text);

} // namespace modal::ui
