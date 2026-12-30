// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/command_line.hpp>
#include <modal/ui/frame.hpp>

#include <algorithm>
#include <utility>

namespace modal::ui
{

void CommandLine::open()
{
    replaceable_ = false;
    text_.clear();
    cursor_ = 0;
    recalled_ = history_.size();
    draft_.clear();
}

void CommandLine::open(std::u32string text)
{
    open();
    text_ = std::move(text);
    cursor_ = text_.size();
}

void CommandLine::openValue(std::u32string text)
{
    open(std::move(text));
    replaceable_ = true;
}

void CommandLine::insert(char32_t character)
{
    // A chord's root starts another chord, as a digit does another number.
    const auto isRoot = [](char32_t c) { return c >= U'A' && c <= U'G'; };
    const bool starts = !text_.empty() && isRoot(text_.front())
                            ? isRoot(character)
                            : character >= U'0' && character <= U'9';
    if (std::exchange(replaceable_, false) && starts)
    {
        text_.clear();
        cursor_ = 0;
    }
    text_.insert(cursor_++, 1, character);
}

void CommandLine::paste(std::u32string_view text)
{
    if (std::exchange(replaceable_, false))
    {
        text_.clear();
        cursor_ = 0;
    }
    text_.insert(cursor_, text);
    cursor_ += text.size();
}

bool CommandLine::backspace()
{
    replaceable_ = false;
    if (cursor_ == 0)
    {
        return false;
    }
    text_.erase(--cursor_, 1);
    return true;
}

bool CommandLine::erase()
{
    replaceable_ = false;
    if (cursor_ == text_.size())
    {
        return false;
    }
    text_.erase(cursor_, 1);
    return true;
}

void CommandLine::left()
{
    replaceable_ = false;
    cursor_ -= cursor_ > 0 ? 1 : 0;
}

void CommandLine::right()
{
    replaceable_ = false;
    cursor_ += cursor_ < text_.size() ? 1 : 0;
}

void CommandLine::start()
{
    replaceable_ = false;
    cursor_ = 0;
}

void CommandLine::end()
{
    replaceable_ = false;
    cursor_ = text_.size();
}

void CommandLine::clear()
{
    replaceable_ = false;
    text_.clear();
    cursor_ = 0;
}

void CommandLine::show(std::u32string text)
{
    text_ = std::move(text);
    cursor_ = text_.size();
}

bool CommandLine::older()
{
    if (recalled_ == 0)
    {
        return false;
    }
    if (recalled_ == history_.size())
    {
        draft_ = text_;
    }
    show(history_[--recalled_]);
    return true;
}

bool CommandLine::newer()
{
    if (recalled_ >= history_.size())
    {
        return false;
    }
    ++recalled_;
    show(recalled_ == history_.size() ? draft_ : history_[recalled_]);
    return true;
}

std::string CommandLine::take()
{
    auto line = std::exchange(text_, {});
    cursor_ = 0;
    if (!line.empty() && (history_.empty() || history_.back() != line))
    {
        history_.push_back(line);
    }
    recalled_ = history_.size();
    return encodeUtf8(line);
}

void CommandLine::replace(std::size_t from, std::size_t to, std::u32string_view text)
{
    from = std::min(from, text_.size());
    to = std::clamp(to, from, text_.size());
    text_.replace(from, to - from, text);
    cursor_ = from + text.size();
}

std::u32string pastedLine(std::string_view text)
{
    std::u32string line;
    bool broken = false;
    for (const char32_t character : decodeUtf8(text))
    {
        if (character == U'\n' || character == U'\r')
        {
            broken = !line.empty();
            continue;
        }
        const bool control = character < 0x20 || (character >= 0x7f && character < 0xa0);
        if (control && character != U'\t')
        {
            continue;
        }
        if (std::exchange(broken, false))
        {
            line += U' ';
        }
        line += control ? U' ' : character;
    }
    return line;
}

} // namespace modal::ui
