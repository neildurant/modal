// SPDX-License-Identifier: GPL-3.0-or-later

// Filling a range with evenly spaced notes, with , x p and :polyrhythm.

#include "support/ppqn.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

constexpr CellSize kCell{10, 20};

// Four bars of 4/4 and a Lead track, its grid a 1/4 and its notes at velocity 90, with a C4 on
// bar 4's first beat, a 1/4 long, at velocity 70.
core::Song lead(core::Ppqn ppqn)
{
    const auto q = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Lead");
    song.updateTrack(id,
                     [](core::Track& track)
                     {
                         track.grid = core::NoteFraction{1, 4};
                         track.noteVelocity = 90;
                     });
    song.updateEvents(id, [&](core::EventList& events)
                      { events.insert({12 * q, core::Note{60, 70, q}}); });
    return song;
}

struct Rhythms
{
    explicit Rhythms(core::Ppqn ppqn = core::kPpqn)
        : q{ppqn.quarter()}
        , document{lead(ppqn)}
        , track{document.song().tracks()[0]->id()}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { registry.runLine(line); });
        ws.resize(140 * kCell.width, 35 * kCell.height, kCell);
        ws.show(ViewKind::PianoRoll);
        goTo(0);
        REQUIRE(ws.pianoRoll().cursor().pitch == 60);
    }

    void goTo(core::Tick tick)
    {
        for (int i = 0; i < 64 && ws.pianoRoll().cursor().tick != tick; ++i)
            type(ws.pianoRoll().cursor().tick < tick ? U"l" : U"h");
        REQUIRE(ws.pianoRoll().cursor().tick == tick);
    }
    void press(NamedKey key, Modifiers modifiers = kNoModifiers)
    {
        ws.handle(Key::of(key, modifiers), 0);
    }
    void type(std::u32string_view keys)
    {
        for (const char32_t each : keys)
            ws.handle(each == U'\n'     ? Key::of(NamedKey::Enter)
                      : each == U'\x1b' ? Key::of(NamedKey::Escape)
                                        : Key::typed(each),
                      0);
    }
    bool shows(std::u32string_view text) const
    {
        return std::ranges::any_of(ws.frame(),
                                   [&](const Region& region)
                                   {
                                       return std::ranges::any_of(
                                           region.text, [&](const auto& run)
                                           { return run.text.find(text) != std::u32string::npos; });
                                   });
    }
    void keep() { press(NamedKey::Enter, kCtrl); }

    struct Made
    {
        core::Tick at;
        int pitch;
        core::Tick length;

        friend bool operator==(const Made&, const Made&) = default;
    };
    // The notes of a song's track but the one it began with.
    std::vector<Made> notes(const core::Song& song) const
    {
        std::vector<Made> found;
        for (const auto& event : song.events(track).all())
            if (const auto* note = std::get_if<core::Note>(&event.data);
                note && note->velocity != 70)
            {
                CHECK(note->velocity == 90);
                found.push_back({event.tick, note->pitch, note->duration});
            }
        return found;
    }
    std::vector<Made> notes() const { return notes(document.underlying()); }

    core::Tick q;
    CommandRegistry registry;
    core::Document document;
    core::TrackId track;
    Workspace ws{registry, document};
};

using Notes = std::vector<Rhythms::Made>;

} // namespace

TEST_CASE("a polyrhythm fills an empty bar from the settings panel", "[ui][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Rhythms r{ppqn};
    const auto q = r.q;

    r.type(U",xpib");
    // Shown from opening, and nothing in the song until it's kept.
    CHECK(r.notes(r.document.song()).size() == 5);
    CHECK(r.notes().empty());
    CHECK(r.shows(U"Polyrhythm · bar 1 in Lead"));
    // Five stepped down to four.
    r.press(NamedKey::Down);
    CHECK(r.notes(r.document.song()).size() == 4);
    r.keep();
    CHECK(r.notes() == Notes{{0, 60, q}, {q, 60, q}, {2 * q, 60, q}, {3 * q, 60, q}});
    CHECK(r.ws.message() == "Added 4 notes over bar 1 in Lead");

    r.type(U"u");
    CHECK(r.notes().empty());
}

TEST_CASE("a polyrhythm is reached from the transform menu on an empty range", "[ui][polyrhythm]")
{
    Rhythms r;
    r.type(U"!ibp");
    CHECK(r.notes(r.document.song()).size() == 5);
    r.keep();
    CHECK(r.notes().size() == 5);

    // The others still find nothing there.
    Rhythms other;
    other.type(U"!ibx");
    CHECK(other.ws.message() == "No notes there");
}

TEST_CASE("a polyrhythm over each bar or beat of a selection", "[ui][polyrhythm]")
{
    const auto ppqn = MODAL_ANY_PPQN();
    Rhythms r{ppqn};
    const auto q = r.q;

    // From beat 3 of bar 1 to the end of bar 2: bar 1's notes only from beat 3.
    r.goTo(2 * q);
    r.type(U"vlllll");
    r.type(U":polyrhythm 4 over=each bar length=1/16\n");
    CHECK(r.notes() == Notes{{2 * q, 60, q / 4},
                             {3 * q, 60, q / 4},
                             {4 * q, 60, q / 4},
                             {5 * q, 60, q / 4},
                             {6 * q, 60, q / 4},
                             {7 * q, 60, q / 4}});

    Rhythms beats{ppqn};
    beats.type(U":polyrhythm 2 over=each beat length=full\n");
    CHECK(beats.notes().size() == 8);
    CHECK(beats.notes()[1] == Rhythms::Made{q / 2, 60, q / 2});
}

TEST_CASE("each bar is chosen in the settings panel, remembered and repeated", "[ui][polyrhythm]")
{
    Rhythms r;
    const auto q = r.q;
    r.type(U",xp2ib");
    r.type(U"3\n");
    r.press(NamedKey::Tab);
    r.press(NamedKey::Up);
    r.keep();
    CHECK(r.notes().size() == 6);

    // . at another place and pitch, with the same settings.
    r.goTo(4 * q);
    r.type(U"k.");
    const auto made = r.notes();
    REQUIRE(made.size() == 12);
    CHECK(std::ranges::count(made, 61, &Rhythms::Made::pitch) == 6);

    // The next starts from those kept.
    CHECK(r.ws.remembered().transformArguments("transform-polyrhythm") ==
          "3 over=each bar length=full");
    r.goTo(12 * q);
    r.type(U",xpib");
    CHECK(r.notes(r.document.song()).size() == 15);
    r.type(U"\x1b");
    CHECK(r.notes().size() == 12);
}

TEST_CASE("a polyrhythm keeps what's there, and is refused whole over its own pitch",
          "[ui][polyrhythm]")
{
    Rhythms r;
    r.goTo(12 * r.q);
    r.type(U":polyrhythm 5 over=range length=full\n");
    CHECK(r.notes().empty());
    CHECK(r.ws.message().starts_with("Would overlap the C4"));

    r.type(U"k");
    r.type(U":polyrhythm 5 over=range length=full\n");
    CHECK(r.notes().size() == 5);
    CHECK(r.document.song().events(r.track).size() == 6);
}

TEST_CASE("a polyrhythm in the event list takes the pitch before it", "[ui][polyrhythm]")
{
    Rhythms r;
    r.goTo(12 * r.q);
    r.ws.show(ViewKind::EventList);
    r.type(U":polyrhythm 3 over=range length=full\n");
    // Nothing before bar 4, so middle C, which is there already.
    CHECK(r.ws.message().starts_with("Would overlap the C4"));

    r.document.edit("Move it", {},
                    [&](core::Song& song)
                    {
                        song.updateEvents(r.track, [&](core::EventList& events)
                                          { events.insert({0, core::Note{64, 70, r.q}}); });
                    });
    r.type(U":polyrhythm 3 over=range length=full\n");
    const auto made = r.notes();
    REQUIRE(made.size() == 3);
    CHECK(made[0].pitch == 64);
    CHECK(made[0].at == 12 * r.q);
}

TEST_CASE("a polyrhythm says what it can't do", "[ui][polyrhythm]")
{
    Rhythms r;
    r.type(U":polyrhythm 0 over=range length=full\n");
    CHECK(r.ws.message() == "Not a number of notes: 0; type 1 to 128");
    r.type(U":polyrhythm 5 over=song length=full\n");
    CHECK(r.ws.message() ==
          "Not what to spread them over: song; type range, each bar or each beat");
    r.type(U":polyrhythm 5 over=range length=long\n");
    CHECK(r.ws.message() == "Not a length: long; type full or a note length, as 1/16");
    r.ws.show(ViewKind::Arrangement);
    r.type(U":polyrhythm 5 over=range length=full\n");
    CHECK(r.ws.message() == "A polyrhythm goes on a track, in the piano roll or event list");
    CHECK(r.notes().empty());
}

TEST_CASE("a polyrhythm says where playback quantise will move it", "[ui][polyrhythm]")
{
    Rhythms r;
    r.document.edit(
        "Quantise", {}, [&](core::Song& song)
        { song.updateTrack(r.track, [](core::Track& track) { track.quantize.on = true; }); });
    r.type(U":polyrhythm 5 over=range length=full\n");
    CHECK(r.ws.message() == "Added 5 notes over bar 1 in Lead; playback quantise moves them to "
                            "its grid (,tq turns it off)");
}
