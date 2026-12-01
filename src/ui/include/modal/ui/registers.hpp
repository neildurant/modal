// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/ui/event_register.hpp>

#include <cstddef>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

// Why a register can't be used as asked, and whether to say so as a warning rather than as
// information.
struct RegisterRefusal
{
    std::string why;
    bool warning = true;

    friend bool operator==(const RegisterRefusal&, const RegisterRefusal&) = default;
};

// The registers, the window's, shared by its songs: the unnamed register, which every yank and
// delete fills and p puts (decided for milestone 5); the named registers, a to z, a capital
// adding to one; "0, the last yank; "1 to "9, the paste history, newest first; and "_, the
// black hole, which keeps nothing (decided 23 November 2026). The clipboard's "+ and "* are
// read and written by the window, which has the song to read and write them with.
class Registers
{
public:
    static constexpr std::size_t kHistory = 9;

    // Whether a character names a register after ", and what to say when it doesn't.
    static bool names(char32_t character);
    static std::string_view nameRefusal();

    EventRegister& unnamed() { return unnamed_; }
    const EventRegister& unnamed() const { return unnamed_; }
    const EventRegister& yanked() const { return yanked_; }
    const std::deque<EventRegister>& history() const { return history_; }

    // A register named for the next command: the unnamed register as it is, to tell whether
    // the command took something into it.
    void beginNamed() { beforeNamed_ = unnamed_; }
    bool changedSinceNamed() const { return !(unnamed_ == beforeNamed_); }

    // What a put from a register puts, or why it can't: "0, "1 to "9, a letter, or "_. Not "+
    // or "*, which the window reads.
    std::variant<EventRegister, RegisterRefusal> forPut(char32_t name) const;

    // Why a yank or delete can't go into a register, if it can't: "0 to "9 are filled by every
    // yank or delete, and whole tracks and other material don't go into one register together.
    std::optional<RegisterRefusal> refuseTaking(char32_t name, bool wholeTracks) const;

    // Copies what the unnamed register took into a letter's register, or for a capital, adds
    // it to what's there, returning what it then holds when added to.
    struct Stored
    {
        bool added = false;
        std::string holds;
    };
    Stored store(char32_t name);

    // A yank or delete has filled the unnamed register, which may yet be finished, as with an
    // operator's bars; a delete if either was. settle() keeps it once the key's done: "0 a
    // yank, the history either, unless it's the newest there already. forgetTake() is for
    // what's put back as it was, as the black hole and a put over a selection do.
    void took(Taken taken);
    void forgetTake() { taken_.reset(); }
    void settle();

    // Puts a copy from the history in the unnamed register, as swapping a put does: put
    // rather than taken.
    void takeFromHistory(std::size_t index) { unnamed_ = history_[index]; }

    // Which copy in the history the unnamed register is, if it is one: the one a put came
    // from, if given and still the same, or else the newest that is.
    std::optional<std::size_t> unnamedInHistory(std::optional<std::size_t> put) const;

    // :registers: each holding something, one a line, the unnamed first, saying which copy in
    // the history it is, that one marked with > there (decided 23 November 2026); and the
    // clipboard's copy from Modal, if given, last.
    std::vector<std::pair<std::string, std::string>> listing(std::optional<std::size_t> put,
                                                             const EventRegister* clipboard) const;

    // What an operator done again with a sharp or flat puts back before it does: the unnamed
    // and named registers, and the unnamed as it was when one was named.
    struct Snapshot
    {
        EventRegister unnamed;
        std::map<char32_t, EventRegister> named;
        EventRegister beforeNamed;
    };
    Snapshot snapshot() const { return {unnamed_, named_, beforeNamed_}; }
    void restore(Snapshot snapshot);

private:
    EventRegister unnamed_;
    std::map<char32_t, EventRegister> named_;
    EventRegister yanked_;
    std::deque<EventRegister> history_;
    std::optional<Taken> taken_; // what filled the unnamed register in this key, to settle
    EventRegister beforeNamed_;  // the unnamed register as a register was named
};

// Laid end to end (decided October 2026): after the span what's there took, its rests kept, or
// without one, as from the event list's rows, at its last event's time; sections after
// sections, whole tracks after whole tracks.
EventRegister appended(EventRegister to, const EventRegister& more);

// What a register holds: "12 events on 2 tracks", "2 sections, Verse, Chorus".
std::string registerAbout(const EventRegister& reg);

} // namespace modal::ui
