// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/ui/list_chooser.hpp>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

using namespace modal::ui;

TEST_CASE("A list chooser moves and narrows, closes on Escape and chooses on Enter")
{
    using Outcome = ListChooser::Outcome;
    std::optional<std::size_t> chosen;
    ListChooser chooser{
        "Copy to: ", ChoiceList{std::vector<std::string>{"Take 2", "Take 5", "Take 7"}, 0, true},
        [&](std::size_t index) { chosen = index; }};
    CHECK(chooser.prompt() == "Copy to: ");

    // Keys bound to nothing type; moving keys move; panic is the window's.
    CHECK(chooser.key("", Key::typed(U'7')) == Outcome::Kept);
    CHECK(chooser.list().typed() == U"7");
    CHECK(chooser.key("command-line-backspace", Key::of(NamedKey::Backspace)) == Outcome::Kept);
    CHECK(chooser.key("command-line-newer", Key::of(NamedKey::Down)) == Outcome::Kept);
    CHECK(chooser.list().chosen() == 1);
    CHECK(chooser.key("panic", Key::typed(U'.', kCtrl)) == Outcome::Panic);
    CHECK(chooser.key("", Key::typed(U'x', kCtrl)) == Outcome::Kept); // not typed
    CHECK(chooser.list().typed().empty());

    // Enter on nothing matching keeps it open; on a choice, chooses it once closed.
    chooser.key("", Key::typed(U'9'));
    CHECK(chooser.key("command-line-run", Key::of(NamedKey::Enter)) == Outcome::NoMatch);
    chooser.key("command-line-backspace", Key::of(NamedKey::Backspace));
    REQUIRE(chooser.key("command-line-run", Key::of(NamedKey::Enter)) == Outcome::Chosen);
    auto [index, choose] = chooser.chosen();
    CHECK_FALSE(chosen);
    choose(index);
    CHECK(chosen == 0);

    CHECK(chooser.key("command-line-cancel", Key::of(NamedKey::Escape)) == Outcome::Closed);
}
