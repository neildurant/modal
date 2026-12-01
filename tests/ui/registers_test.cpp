// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/song.hpp>
#include <modal/ui/registers.hpp>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

// One track's note of a pitch, as a yank or delete takes it.
EventRegister note(std::uint8_t pitch)
{
    EventRegister reg;
    reg.tracks.push_back({{0, core::Note{pitch, 100, 120}}});
    reg.span = 480;
    return reg;
}

// Fills the unnamed register as a yank or delete does, saying which, then settles it as the
// key ends.
void take(Registers& registers, const EventRegister& reg, bool yank)
{
    registers.unnamed() = reg;
    registers.took(yank ? Taken::Yank : Taken::Delete);
    registers.settle();
}

std::variant<EventRegister, RegisterRefusal> refused(std::string why, bool warning = true)
{
    return RegisterRefusal{std::move(why), warning};
}

} // namespace

TEST_CASE("Registers are named by letters, digits, \"_ and the clipboard's \"+ and \"*")
{
    for (const char32_t name : {U'a', U'z', U'A', U'Z', U'0', U'9', U'_', U'+', U'*'})
        CHECK(Registers::names(name));
    for (const char32_t name : {U'!', U'"', U' ', U'é'})
        CHECK_FALSE(Registers::names(name));
}

TEST_CASE("Yanks and deletes fill the paste history newest first, and yanks fill \"0")
{
    Registers registers;
    CHECK(registers.forPut(U'0') == refused("Register 0 is empty: it holds the last yank"));
    take(registers, note(40), true);
    take(registers, note(41), false);
    CHECK(registers.forPut(U'0') == std::variant<EventRegister, RegisterRefusal>{note(40)});
    CHECK(registers.forPut(U'1') == std::variant<EventRegister, RegisterRefusal>{note(41)});
    CHECK(registers.forPut(U'2') == std::variant<EventRegister, RegisterRefusal>{note(40)});
    CHECK(registers.forPut(U'3') == refused("Register 3 is empty: the paste history holds 2"));

    // Settled with nothing taken, or taken again straight after, it isn't added; nine at most,
    // the oldest going.
    registers.settle();
    take(registers, note(41), false);
    CHECK(registers.history().size() == 2);
    for (std::uint8_t pitch = 50; pitch < 60; ++pitch)
        take(registers, note(pitch), false);
    REQUIRE(registers.history().size() == Registers::kHistory);
    CHECK(registers.history().front() == note(59));
    CHECK(registers.history().back() == note(51));
    CHECK(registers.yanked() == note(40)); // deletes leave "0 alone
}

TEST_CASE("A letter's register holds a take, a capital adding to it laid end to end")
{
    Registers registers;
    CHECK(registers.forPut(U'a') == refused("Register a is empty"));
    registers.beginNamed();
    CHECK_FALSE(registers.changedSinceNamed());
    take(registers, note(40), true);
    CHECK(registers.changedSinceNamed());
    CHECK_FALSE(registers.store(U'a').added);
    take(registers, note(42), true);
    const auto stored = registers.store(U'A');
    CHECK(stored.added);
    CHECK(stored.holds == "2 events on 1 track");
    const auto held = std::get<EventRegister>(registers.forPut(U'A'));
    REQUIRE(held.tracks.front().size() == 2);
    CHECK(held.tracks.front()[1].tick == 480); // after the first's span
    CHECK(registers.forPut(U'a') == registers.forPut(U'A'));
}

TEST_CASE("Takes into \"0 to \"9 are refused, as is mixing whole tracks with other material")
{
    Registers registers;
    CHECK(registers.refuseTaking(U'0', false)->why.starts_with("\"0 holds the last yank"));
    CHECK(registers.refuseTaking(U'5', false)->why.starts_with("\"1 to \"9 are the paste history"));
    CHECK_FALSE(registers.refuseTaking(U'a', true));
    CHECK_FALSE(registers.refuseTaking(U'_', false));
    CHECK_FALSE(registers.refuseTaking(U'+', false));

    take(registers, note(40), true);
    registers.store(U'a');
    // Adding whole tracks to events is refused; replacing them isn't.
    CHECK(registers.refuseTaking(U'A', true) ==
          RegisterRefusal{"Cannot append whole tracks and other material to the same register"});
    CHECK_FALSE(registers.refuseTaking(U'A', false));
    CHECK_FALSE(registers.refuseTaking(U'a', true));

    // "_ keeps nothing to put.
    CHECK(registers.forPut(U'_') ==
          refused("\"_ is the black hole, which keeps nothing to put", false));
}

TEST_CASE("A copy from the history put in a put's place isn't a take, and :registers marks it")
{
    Registers registers;
    take(registers, note(40), true);
    take(registers, note(41), true);
    registers.takeFromHistory(1);
    registers.settle();
    CHECK(registers.history().size() == 2); // not taken again
    CHECK(registers.unnamed() == note(40));
    CHECK(registers.unnamedInHistory(std::nullopt) == 1);

    // The copy a put came from, though another the same is newer.
    take(registers, note(42), true);
    take(registers, note(40), true);
    REQUIRE(registers.history().size() == 4);
    CHECK(registers.unnamedInHistory(std::nullopt) == 0);
    CHECK(registers.unnamedInHistory(3) == 3);
    CHECK(registers.unnamedInHistory(1) == 0); // that one's not the same

    using Lines = std::vector<std::pair<std::string, std::string>>;
    const auto clip = note(60);
    CHECK(registers.listing(3, &clip) == Lines{{"\"\"", "1 event on 1 track, as \"4"},
                                               {"\"0", "1 event on 1 track"},
                                               {"\"1", "1 event on 1 track"},
                                               {"\"2", "1 event on 1 track"},
                                               {"\"3", "1 event on 1 track"},
                                               {">\"4", "1 event on 1 track"},
                                               {"\"+", "1 event on 1 track"}});
    CHECK(Registers{}.listing(std::nullopt, nullptr).empty());
}

TEST_CASE("A snapshot puts back the unnamed and named registers, leaving the history")
{
    Registers registers;
    take(registers, note(40), true);
    registers.store(U'a');
    const auto snapshot = registers.snapshot();
    take(registers, note(41), false);
    registers.store(U'a');
    registers.restore(snapshot);
    CHECK(registers.unnamed() == note(40));
    CHECK(registers.forPut(U'a') == std::variant<EventRegister, RegisterRefusal>{note(40)});
    CHECK(registers.history().size() == 2);
}

TEST_CASE("A take is kept as the key ends, a delete if either was, or not if forgotten")
{
    Registers registers;
    // Filled, then finished, as an operator's bars are, before the key ends.
    registers.unnamed() = note(40);
    registers.took(Taken::Delete);
    registers.unnamed().bars = true;
    registers.took(Taken::Yank);
    CHECK(registers.history().empty());
    registers.settle();
    REQUIRE(registers.history().size() == 1);
    CHECK(registers.history().front().bars);
    CHECK(registers.forPut(U'0') == refused("Register 0 is empty: it holds the last yank"));

    // Put back as it was, as the black hole does: nothing kept.
    registers.unnamed() = note(41);
    registers.took(Taken::Yank);
    registers.unnamed() = note(40);
    registers.forgetTake();
    registers.settle();
    CHECK(registers.history().size() == 1);

    // Nothing taken, nothing kept.
    registers.unnamed() = EventRegister{};
    registers.took(Taken::Yank);
    registers.settle();
    CHECK(registers.history().size() == 1);
}
