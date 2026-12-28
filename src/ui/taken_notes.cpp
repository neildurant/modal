// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/taken_notes.hpp>

#include <cstdint>
#include <map>
#include <utility>
#include <variant>

namespace modal::ui
{

std::vector<core::Event> takenNotes(const core::EventList& before, const core::EventList& after)
{
    // How many are left at each start and pitch, as an imported file can have two at one.
    std::map<std::pair<core::Tick, std::uint8_t>, std::size_t> left;
    for (const auto& event : after.all())
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
            ++left[{event.tick, note->pitch}];
    }
    std::vector<core::Event> taken;
    for (const auto& event : before.all())
    {
        const auto* note = std::get_if<core::Note>(&event.data);
        if (note == nullptr)
            continue;
        const auto found = left.find({event.tick, note->pitch});
        if (found == left.end())
            taken.push_back(event);
        else if (--found->second == 0)
            left.erase(found);
    }
    // Any over weren't there before.
    if (!left.empty())
        return {};
    return taken;
}

} // namespace modal::ui
