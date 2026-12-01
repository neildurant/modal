// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/frame.hpp>
#include <modal/ui/registers.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>

namespace modal::ui
{

namespace
{

char32_t lowerLetter(char32_t letter)
{
    return letter >= U'A' && letter <= U'Z' ? letter - U'A' + U'a' : letter;
}

std::string text(char32_t character)
{
    return encodeUtf8(std::u32string(1, character));
}

} // namespace

bool Registers::names(char32_t character)
{
    return (character >= U'a' && character <= U'z') || (character >= U'A' && character <= U'Z') ||
           (character >= U'0' && character <= U'9') || character == U'_' || character == U'+' ||
           character == U'*';
}

std::string_view Registers::nameRefusal()
{
    return "Registers are named by letters, \"a to \"z, a capital adding to one; \"1 to \"9 are "
           "the paste history, \"0 the last yank, \"_ the black hole and \"+ the clipboard";
}

std::variant<EventRegister, RegisterRefusal> Registers::forPut(char32_t name) const
{
    if (name == U'_')
        return RegisterRefusal{"\"_ is the black hole, which keeps nothing to put", false};
    if (name == U'0')
    {
        if (yanked_.empty())
            return RegisterRefusal{"Register 0 is empty: it holds the last yank"};
        return yanked_;
    }
    if (name >= U'1' && name <= U'9')
    {
        // The paste history, newest first.
        const auto index = static_cast<std::size_t>(name - U'1');
        if (index >= history_.size())
            return RegisterRefusal{"Register " + text(name) +
                                   " is empty: the paste history holds " +
                                   std::to_string(history_.size())};
        return history_[index];
    }
    const auto letter = lowerLetter(name);
    const auto found = named_.find(letter);
    if (found == named_.end() || found->second.empty())
        return RegisterRefusal{"Register " + text(letter) + " is empty"};
    return found->second;
}

std::optional<RegisterRefusal> Registers::refuseTaking(char32_t name, bool wholeTracks) const
{
    if (name == U'0')
        return RegisterRefusal{
            "\"0 holds the last yank, which every yank fills: name a letter to keep a copy"};
    if (name >= U'1' && name <= U'9')
        return RegisterRefusal{"\"1 to \"9 are the paste history, which every yank and delete "
                               "fills: name a letter to keep a copy"};
    const auto letter = lowerLetter(name);
    if (letter == name || name == U'_')
        return std::nullopt;
    // Added to: of a kind with what's there.
    const auto found = named_.find(letter);
    if (found != named_.end() && !found->second.empty() &&
        wholeTracks != !found->second.wholeTracks.empty())
        return RegisterRefusal{
            "Cannot append whole tracks and other material to the same register"};
    return std::nullopt;
}

Registers::Stored Registers::store(char32_t name)
{
    const auto letter = lowerLetter(name);
    auto& into = named_[letter];
    if (letter == name)
    {
        into = unnamed_;
        return {};
    }
    into = appended(into, unnamed_);
    return {true, registerAbout(into)};
}

void Registers::noteSeen(bool songUnchanged)
{
    // Whatever filled the unnamed register, a yank or delete in any view, by key or at the
    // prompt, seen once the key's done; a named put has put it back as it was by then.
    if (unnamed_ == seen_)
        return;
    seen_ = unnamed_;
    if (!unnamed_.empty() && songUnchanged)
        yanked_ = unnamed_; // a yank, as the song's unchanged
    if (unnamed_.empty() || (!history_.empty() && history_.front() == unnamed_))
        return;
    history_.push_front(unnamed_);
    if (history_.size() > kHistory)
        history_.pop_back();
}

void Registers::takeFromHistory(std::size_t index)
{
    unnamed_ = history_[index];
    seen_ = unnamed_;
}

std::optional<std::size_t> Registers::unnamedInHistory(std::optional<std::size_t> put) const
{
    if (put && *put < history_.size() && history_[*put] == unnamed_)
        return put;
    const auto at = std::ranges::find(history_, unnamed_);
    if (at == history_.end())
        return std::nullopt;
    return static_cast<std::size_t>(at - history_.begin());
}

std::vector<std::pair<std::string, std::string>>
Registers::listing(std::optional<std::size_t> put, const EventRegister* clipboard) const
{
    std::vector<std::pair<std::string, std::string>> lines;
    const auto inHistory = unnamedInHistory(put);
    if (!unnamed_.empty())
    {
        lines.emplace_back(
            "\"\"", registerAbout(unnamed_) +
                        (inHistory ? ", as \"" + std::to_string(*inHistory + 1) : std::string{}));
    }
    if (!yanked_.empty())
    {
        lines.emplace_back("\"0", registerAbout(yanked_));
    }
    for (const auto& [name, reg] : named_)
    {
        if (!reg.empty())
        {
            lines.emplace_back("\"" + text(name), registerAbout(reg));
        }
    }
    for (std::size_t i = 0; i < history_.size(); ++i)
    {
        lines.emplace_back((inHistory == i ? ">\"" : "\"") + std::to_string(i + 1),
                           registerAbout(history_[i]));
    }
    if (clipboard != nullptr)
    {
        lines.emplace_back("\"+", registerAbout(*clipboard));
    }
    return lines;
}

void Registers::restore(Snapshot snapshot)
{
    unnamed_ = std::move(snapshot.unnamed);
    named_ = std::move(snapshot.named);
    beforeNamed_ = std::move(snapshot.beforeNamed);
}

EventRegister appended(EventRegister to, const EventRegister& more)
{
    if (to.empty())
    {
        return more;
    }
    if (!more.wholeTracks.empty() && !to.wholeTracks.empty())
    {
        to.wholeTracks.insert(to.wholeTracks.end(), more.wholeTracks.begin(),
                              more.wholeTracks.end());
        return to;
    }
    if (!more.sections.empty() || !to.sections.empty())
    {
        if (to.sections.empty())
        {
            to.fromSong = more.fromSong;
            to.fromTracks = more.fromTracks;
        }
        to.sections.insert(to.sections.end(), more.sections.begin(), more.sections.end());
        return to;
    }
    core::Tick offset = to.span;
    if (offset == 0)
    {
        for (const auto& events : to.tracks)
        {
            for (const auto& event : events)
            {
                offset = std::max(offset, event.tick);
            }
        }
    }
    to.tracks.resize(std::max(to.tracks.size(), more.tracks.size()));
    for (std::size_t k = 0; k < more.tracks.size(); ++k)
    {
        for (auto event : more.tracks[k])
        {
            event.tick += offset;
            to.tracks[k].push_back(std::move(event));
        }
    }
    to.span = more.span > 0 ? offset + more.span : 0;
    to.bars = to.bars && more.bars;
    to.meters.clear(); // material joined together has no one set of bars to bring
    return to;
}

std::string registerAbout(const EventRegister& reg)
{
    if (!reg.wholeTracks.empty())
        return std::to_string(reg.wholeTracks.size()) + " whole tracks";
    if (!reg.sections.empty())
    {
        std::string names;
        for (const auto& section : reg.sections)
        {
            names += (names.empty() ? "" : ", ") + section->name();
        }
        return std::to_string(reg.sections.size()) +
               (reg.sections.size() == 1 ? " section, " : " sections, ") + names;
    }
    std::size_t events = 0;
    std::size_t tracks = 0;
    for (const auto& list : reg.tracks)
    {
        events += list.size();
        tracks += list.empty() ? 0 : 1;
    }
    return eventCount(events) + " on " + std::to_string(tracks) +
           (tracks == 1 ? " track" : " tracks");
}

} // namespace modal::ui
