// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/playback.hpp"

#include <modal/core/document.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using namespace modal;
using namespace modal::ui;

namespace
{

core::Event note(core::Tick tick, int pitch, core::Tick length)
{
    return {tick, core::Note{static_cast<std::uint8_t>(pitch), 100, length}};
}

// Keys, Bass and Pad, each with a note a bar of its own.
core::Song mergeSong(core::Ppqn ppqn)
{
    core::Song song = test::songAt(ppqn);
    const auto bar = ppqn.whole();
    int index = 0;
    for (const auto* name : {"Keys", "Bass", "Pad"})
    {
        const auto id = song.addTrack(name);
        song.updateEvents(id, [&](core::EventList& events)
                          { events.insert(note(index * bar, 60 + index, ppqn.quarter())); });
        ++index;
    }
    return song;
}

struct Merging
{
    explicit Merging(core::Ppqn ppqn)
        : document{mergeSong(ppqn)}
    {
        registry.add(windowCommands());
        ws.setLineHandler([&](const std::string& line) { ws.report(registry.runLine(line)); });
        ws.resize(1200, 600, {10, 20});
        ws.show(ViewKind::Arrangement);
    }
    void type(std::u32string_view keys)
    {
        for (auto key : keys)
            ws.handle(Key::typed(key), 0);
    }
    void press(NamedKey key, Modifiers modifiers = kNoModifiers)
    {
        ws.handle(Key::of(key, modifiers), 0);
    }
    // Whether the frame shows text starting so, as a chooser's prompt or a choice.
    bool shows(std::u32string_view text) const
    {
        for (const auto& region : ws.frame())
            for (const auto& run : region.text)
                if (run.text.starts_with(text))
                    return true;
        return false;
    }
    // Whether a chooser offers a choice, drawn after a space.
    bool offers(std::u32string_view text) const { return shows(U" " + std::u32string{text}); }
    core::TrackId id(std::size_t i) const { return document.song().tracks()[i]->id(); }
    std::vector<std::uint8_t> pitches(std::size_t i) const
    {
        std::vector<std::uint8_t> result;
        for (const auto& event : document.song().events(id(i)).all())
            if (const auto* n = std::get_if<core::Note>(&event.data))
                result.push_back(n->pitch);
        return result;
    }

    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

} // namespace

TEST_CASE("The leader then t and g merges this track into one chosen from a list")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Merging m{ppqn};
    const auto original = m.document.song();
    m.type(U"ggj,tg");
    // The other tracks, in song order, numbered.
    CHECK(m.shows(U"Merge Bass into: "));
    CHECK(m.offers(U"1  Keys"));
    CHECK(m.offers(U"3  Pad"));
    CHECK_FALSE(m.offers(U"2  Bass"));
    m.press(NamedKey::Down);
    m.press(NamedKey::Enter);
    CHECK(m.ws.message() == "Merged Bass into Pad: 1 event");
    CHECK(m.pitches(2) == std::vector<std::uint8_t>{61, 62});
    // The source as it was.
    CHECK(m.document.song().events(m.id(1)) == original.events(m.id(1)));
    m.type(U"u");
    CHECK(m.ws.message() == "Undid: Merge Bass into Pad");
    CHECK(m.document.song() == original);

    SECTION("typing a track's number finds it")
    {
        m.type(U",tg3");
        m.press(NamedKey::Enter);
        CHECK(m.pitches(2) == std::vector<std::uint8_t>{61, 62});
    }
    SECTION("from the piano roll and the event list too")
    {
        m.type(U"gr,tg");
        CHECK(m.shows(U"Merge Bass into: "));
        m.press(NamedKey::Enter);
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 61});
        m.type(U"ge,tg");
        CHECK(m.shows(U"Merge Bass into: "));
        m.press(NamedKey::Escape);
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 61});
    }
}

TEST_CASE("Tracks selected with V merge into the one chosen, above or below them")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Merging m{ppqn};

    SECTION("below")
    {
        m.type(U"ggVj,tg");
        CHECK(m.shows(U"Merge Keys and Bass into: "));
        m.press(NamedKey::Enter);
        CHECK(m.ws.message() == "Merged Keys and Bass into Pad: 2 events");
        CHECK(m.pitches(2) == std::vector<std::uint8_t>{60, 61, 62});
        CHECK(m.ws.mode() == Mode::Normal);
    }
    SECTION("above, in the Tracks view")
    {
        m.ws.show(ViewKind::Tracks);
        m.type(U"ggjVj,tg");
        CHECK(m.shows(U"Merge Bass and Pad into: "));
        m.press(NamedKey::Enter);
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 61, 62});
    }
}

TEST_CASE("Merging takes whole tracks, refusing a v range, a box of bars or nothing to merge")
{
    Merging m{core::kPpqn};
    const auto original = m.document.song();
    m.type(U"ggv,tg");
    CHECK(m.ws.message() == "Merging takes whole tracks: V selects them");
    m.press(NamedKey::Escape);
    m.ws.handle(Key::typed(U'v', kCtrl), 0);
    m.type(U"j,tg");
    CHECK(m.ws.message() == "Merging takes whole tracks: V selects them");
    m.press(NamedKey::Escape);
    // V in the piano roll selects pitches, not tracks.
    m.type(U"grV,tg");
    CHECK(m.ws.message() == "Merging takes whole tracks: V selects them");
    m.press(NamedKey::Escape);
    CHECK(m.document.song() == original);

    // A track with nothing playing.
    m.type(U"ga");
    m.type(U",ta");
    m.press(NamedKey::Enter);
    m.type(U",tg");
    CHECK(m.ws.message().starts_with("Nothing plays on "));
}

TEST_CASE("A merge asks how where settings differ, and warns of differing drum maps")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    Merging m{ppqn};
    m.document.edit(
        "Transpose", {}, [&](core::Song& song)
        { song.updateTrack(m.id(1), [](core::Track& track) { track.transpose = 2; }); });
    const auto original = m.document.song();
    m.type(U"ggj,tg");
    m.press(NamedKey::Enter);
    CHECK(m.shows(U"Bass differs from Keys in transpose: "));
    CHECK(m.offers(U"Merge, disregarding Bass's track settings"));
    CHECK(m.offers(U"Process Bass's track settings before merging"));
    CHECK(m.offers(U"Cancel"));

    SECTION("disregarding them, the events as stored")
    {
        m.press(NamedKey::Enter);
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 61});
    }
    SECTION("sounding as on the source, transposed")
    {
        m.press(NamedKey::Down);
        m.press(NamedKey::Enter);
        CHECK(m.ws.message() == "Merged Bass into Keys: 1 event, track settings processed");
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 63});
    }
    SECTION("Cancel or Escape, nothing merged")
    {
        m.press(NamedKey::Down);
        m.press(NamedKey::Down);
        m.press(NamedKey::Enter);
        CHECK(m.document.song() == original);
        m.type(U",tg");
        m.press(NamedKey::Enter);
        m.press(NamedKey::Escape);
        CHECK(m.document.song() == original);
    }
    SECTION("differing drum maps, both having one, warned of alone")
    {
        m.press(NamedKey::Escape);
        m.document.edit("Maps", {},
                        [&](core::Song& song)
                        {
                            song.updateTrack(m.id(1),
                                             [](core::Track& track)
                                             {
                                                 track.transpose = 0;
                                                 track.drumMap = core::generalMidiDrumMap();
                                             });
                            song.updateTrack(m.id(0),
                                             [](core::Track& track)
                                             {
                                                 track.drumMap = core::generalMidiDrumMap();
                                                 track.drumMap->name = "Studio kit";
                                             });
                        });
        m.type(U",tg");
        m.press(NamedKey::Enter);
        CHECK(m.shows(U"Bass differs from Keys in drum map: "));
        CHECK(m.offers(U"Merge anyway"));
        m.press(NamedKey::Enter);
        CHECK(m.pitches(0) == std::vector<std::uint8_t>{60, 61});
    }
}
