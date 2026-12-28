// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/taken_notes.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <initializer_list>
#include <utility>
#include <vector>

using namespace modal;
using ui::takenNotes;

namespace
{

core::EventList notes(std::initializer_list<std::pair<core::Tick, std::uint8_t>> places,
                      std::uint8_t velocity = 90)
{
    core::EventList events;
    for (const auto& [tick, pitch] : places)
        events.insert({tick, core::Note{pitch, velocity, 10}});
    return events;
}

std::vector<std::pair<core::Tick, int>> taken(const core::EventList& before,
                                              const core::EventList& after)
{
    std::vector<std::pair<core::Tick, int>> found;
    for (const auto& event : takenNotes(before, after))
        found.emplace_back(event.tick, std::get<core::Note>(event.data).pitch);
    return found;
}

using Places = std::vector<std::pair<core::Tick, int>>;

} // namespace

TEST_CASE("the notes a change takes away are those gone from their places")
{
    const auto before = notes({{0, 60}, {0, 64}, {20, 60}, {40, 67}});
    CHECK(taken(before, notes({{0, 60}, {40, 67}})) == Places{{0, 64}, {20, 60}});
    CHECK(taken(before, {}) == Places{{0, 60}, {0, 64}, {20, 60}, {40, 67}});
    CHECK(taken(before, before).empty());
    // Notes changed where they are aren't gone.
    CHECK(taken(before, notes({{0, 60}, {0, 64}, {20, 60}, {40, 67}}, 30)).empty());
    // One of two in the same place.
    CHECK(taken(notes({{0, 60}, {0, 60}}), notes({{0, 60}})) == Places{{0, 60}});
}

TEST_CASE("a change that moves or makes notes takes none away")
{
    const auto before = notes({{0, 60}, {20, 64}});
    CHECK(taken(before, notes({{0, 62}, {20, 66}})).empty()); // transposed
    CHECK(taken(before, notes({{0, 60}, {25, 64}})).empty()); // moved later
    CHECK(taken(before, notes({{0, 60}, {10, 62}})).empty()); // one gone, another made
}
