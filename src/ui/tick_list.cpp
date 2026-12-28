// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/tick_list.hpp>

#include <algorithm>
#include <utility>

namespace modal::ui
{

TickList::TickList(std::vector<std::u32string> rows, std::string noun, std::vector<bool> ticked,
                   std::size_t current)
    : list_{std::vector<std::string>(rows.size()), current, false}
    , rows_{std::move(rows)}
    , ticked_{std::move(ticked)}
{
    ticked_.resize(rows_.size(), false);
    list_.name(std::move(noun));
}

void TickList::key(const Key& key, std::string_view command)
{
    if (key.named != NamedKey::None || (key.modifiers & (kCtrl | kAlt)) != 0)
    {
        list_.run(command);
        return;
    }
    if (key.character == U' ')
    {
        if (const auto row = list_.chosen())
            ticked_[*row] = !ticked_[*row];
    }
    else if (key.character == U'a')
    {
        const bool every = std::ranges::all_of(ticked_, [](bool on) { return on; });
        std::fill(ticked_.begin(), ticked_.end(), !every);
    }
    else if (key.character == U'j' || key.character == U'k')
        list_.run(key.character == U'j' ? "command-line-newer" : "command-line-older");
}

std::vector<std::size_t> TickList::ticked() const
{
    std::vector<std::size_t> chosen;
    for (std::size_t i = 0; i < ticked_.size(); ++i)
    {
        if (ticked_[i])
            chosen.push_back(i);
    }
    return chosen;
}

Region TickList::region(Rect field, Rect within, CellSize cell) const
{
    std::vector<std::u32string> labels;
    for (std::size_t i = 0; i < rows_.size(); ++i)
        labels.push_back((ticked_[i] ? U"[x] " : U"[ ] ") + rows_[i]);
    return list_.region(field, within, cell, labels);
}

std::vector<std::u32string> numberedNames(std::span<const NumberedName> tracks)
{
    constexpr std::size_t kWidest = 24;
    std::size_t nameWidth = 0;
    std::size_t numberWidth = 0;
    for (const auto& track : tracks)
    {
        nameWidth = std::max(nameWidth, decodeUtf8(track.name).size());
        numberWidth = std::max(numberWidth, std::to_string(track.number).size());
    }
    nameWidth = std::min(nameWidth, kWidest);
    std::vector<std::u32string> rows;
    for (const auto& track : tracks)
    {
        auto number = std::to_string(track.number);
        number.insert(0, numberWidth - number.size(), ' ');
        auto name = decodeUtf8(track.name);
        if (name.size() > nameWidth)
        {
            name.resize(nameWidth);
            name.back() = U'…';
        }
        name.resize(nameWidth, U' ');
        rows.push_back(decodeUtf8(number + "  ") + name);
    }
    return rows;
}

std::string noteCountText(std::size_t notes)
{
    auto count = std::to_string(notes);
    count.insert(0, 5 - std::min<std::size_t>(count.size(), 5), ' ');
    return count + (notes == 1 ? " note " : " notes");
}

} // namespace modal::ui
