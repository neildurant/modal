// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/punch_song.hpp"

#include <modal/core/document.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/takes.hpp>
#include <modal/ui/demo_song.hpp>
#include <modal/ui/event_list.hpp>
#include <modal/ui/event_list_view.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace modal;
using namespace modal::ui;
using modal::test::punchSong;

namespace
{

constexpr CellSize kCell{10, 20};

struct TakeWorkspace
{
    explicit TakeWorkspace(core::Song song)
        : document(std::move(song))
    {
        registry.add(windowCommands());
        ws.resize(80 * kCell.width, 24 * kCell.height, kCell);
        // Lines from the : prompt run through the registry, as the window runs them.
        ws.setLineHandler(
            [this](const std::string& line)
            {
                const auto result = registry.runLine(line);
                if (!result.message.empty())
                    ws.setMessage(result.message,
                                  result.warning ? MessageKind::Warning : MessageKind::Information);
            });
    }

    void press(const Key& key) { ws.handle(key, 100); }
    void type(std::u32string_view keys)
    {
        for (const char32_t key : keys)
        {
            press(Key::typed(key));
        }
    }

    core::Document document;
    CommandRegistry registry;
    Workspace ws{registry, document};
};

bool contains(const std::u32string& text, std::u32string_view part)
{
    return text.find(part) != std::u32string::npos;
}

// Whether the frame hatches anything, as None is drawn.
bool hatched(const Frame& frame)
{
    return std::ranges::any_of(frame,
                               [](const Region& region)
                               {
                                   return std::ranges::any_of(
                                       region.under, [](const Shape& shape)
                                       { return shape.role == Role::Dim && shape.alpha == 230; });
                               });
}

bool lanesShow(const Frame& frame, std::u32string_view label)
{
    return std::ranges::any_of(frame,
                               [&](const Region& region)
                               {
                                   return std::ranges::any_of(region.text, [&](const TextRun& run)
                                                              { return run.text == label; });
                               });
}

} // namespace

TEST_CASE("discarding takes repeatedly refreshes the event list before drawing")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks()[0]->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto to = bar + 2 * beat;
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // A take of its own after them, which discarding them leaves.
                                core::Take after{3, to, 2 * bar, 0, {}, 2};
                                after.events.insert({to, core::Note{60, 90, beat}});
                                core::Take earlier{1, bar, to, 1, {}, 0};
                                earlier.events.insert({bar, core::Note{71, 90, beat}});
                                core::Take later{2, bar, to, 2, {}, 1};
                                later.events.insert({bar, core::Note{72, 90, beat}});
                                later.events.insert({bar + beat, core::Note{69, 90, beat}});
                                part.takes = {after, earlier, later};
                            }));
    TakeWorkspace p{std::move(song)};
    p.type(U"galge");
    REQUIRE(p.ws.eventList().cursor().tick == bar);
    REQUIRE(p.document.song().events(keys).size() == 3);

    const auto shows = [&](std::u32string_view text)
    {
        const auto frame = p.ws.frame();
        return std::ranges::any_of(frame.front().text,
                                   [&](const TextRun& run) { return contains(run.text, text); });
    };
    p.type(U"[t");
    CHECK(shows(U"B4"));
    CHECK_FALSE(shows(U"C5"));
    CHECK(p.ws.eventList().cursor().tick == bar);
    p.type(U"u");

    p.type(U",kd");
    CHECK(shows(U"B4"));
    CHECK_FALSE(shows(U"C5"));
    CHECK(p.ws.eventList().cursor().tick == bar);
    p.type(U",kd");
    CHECK(p.ws.message() == "Discarded take 1 on Keys in A");
    CHECK_FALSE(shows(U"B4"));
    CHECK(shows(U"C4"));
    CHECK(p.ws.eventList().cursor().tick == bar);

    const auto version = p.document.version();
    p.type(U",kd");
    CHECK(p.ws.message() == "No take playing here to discard on Keys in A");
    CHECK(p.document.version() == version);
    p.type(U"u");
    CHECK(shows(U"B4"));
}

TEST_CASE("musical views show active takes, including a silent punch")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto track = song.tracks()[0]->id();
    const auto bar = ppqn.whole();
    REQUIRE(song.updatePart(0, track,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                part.takes = {first, {2, bar, 2 * bar, 2, {}, 1}};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto shows = [&](std::u32string_view text)
    {
        return std::ranges::any_of(p.ws.frame(),
                                   [&](const Region& region)
                                   {
                                       return std::ranges::any_of(
                                           region.text, [&](const TextRun& run)
                                           { return contains(run.text, text); });
                                   });
    };

    p.type(U"ga4zi");
    CHECK(shows(U"T1"));
    CHECK(shows(U"T2"));

    p.type(U"galgr");
    CHECK(shows(U"T1"));
    CHECK(shows(U"T2"));
    CHECK(shows(U"Editing:"));
    CHECK(shows(U"Take 2"));
    p.type(U",kd");
    // T1 alone is left, with nothing to choose, so the part shows no takes.
    CHECK_FALSE(shows(U"Take 1"));
    CHECK_FALSE(shows(U"T2"));
    p.type(U"u");
    CHECK(shows(U"Take 2"));
    p.ws.resize(80 * kCell.width, 24 * kCell.height, kCell);
    CHECK(shows(U"Edit:"));
    CHECK(shows(U" T2"));

    p.type(U"gazozozozozozozo");
    CHECK_FALSE(shows(U"T2"));
    const auto frame = p.ws.frame();
    const auto& timeline = frame[1];
    CHECK(std::ranges::any_of(timeline.under, [](const Shape& shape)
                              { return shape.role == Role::Take2 && shape.alpha == 165; }));
}

TEST_CASE("the section strip counts local takes and the event list colours their events")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bass = song.tracks().back()->id();
    const auto bar = ppqn.whole();
    core::EventList notes;
    notes.insert({0, core::Note{60, 90, ppqn.quarter()}});
    notes.insert({2 * bar, core::Note{62, 90, ppqn.quarter()}});
    song.addRecordedTake(keys, 0, 3 * bar, 1, notes);
    core::EventList punch;
    punch.insert({0, core::Note{64, 90, ppqn.quarter()}});
    song.addRecordedTake(keys, 0, bar, 2, punch);
    song.addRecordedTake(bass, 0, bar, 3, punch);
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto shows = [&](std::u32string_view needle, Role colour)
    {
        for (const auto& region : p.ws.frame())
        {
            if (std::ranges::any_of(
                    region.text, [&](const TextRun& run)
                    { return contains(run.text, needle) && run.style.foreground == colour; }))
            {
                return true;
            }
        }
        return false;
    };

    p.type(U"ga4zi");
    // Keys has two takes to choose between in A; Bass's one, alone, isn't counted.
    CHECK(shows(U"· 2 takes", Role::Text));
    CHECK_FALSE(shows(U"· 1 take", Role::Text));
    CHECK_FALSE(shows(U"· 3 takes", Role::Text));
    p.type(U"ge");
    CHECK(shows(U"Take", Role::BarText));
    CHECK(shows(U"T2", Role::Take2));
    CHECK(shows(U"T1", Role::Take1));
    p.ws.resize(80 * kCell.width, 24 * kCell.height, kCell);
    CHECK_FALSE(shows(U"Take", Role::BarText));
    CHECK_FALSE(shows(U"T2", Role::Take2));
}

TEST_CASE("a part with one take shows no takes, and only the chooser offers a choice")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bass = song.tracks().back()->id();
    const auto bar = ppqn.whole();
    core::EventList notes;
    notes.insert({0, core::Note{60, 90, ppqn.quarter()}});
    song.addRecordedTake(keys, 0, bar, 1, notes);
    song.addRecordedTake(keys, 0, bar, 2, notes);
    // Bass's notes entered, as one take made for them.
    REQUIRE(song.updateEvents(bass, [&](core::EventList& events)
                              { events.insert({0, core::Note{40, 90, ppqn.quarter()}}); }));
    REQUIRE(song.sections()[0]->content(bass)->takes.size() == 1);
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto labelled = [&](Role colour)
    {
        return std::ranges::count_if(
            p.ws.frame(),
            [&](const Region& region)
            {
                return std::ranges::any_of(
                    region.text, [&](const TextRun& run)
                    { return run.text.starts_with(U"T") && run.style.background == colour; });
            });
    };

    p.type(U"ga");
    // Keys's row carries its takes' labels on their chips; Bass's, with one take, none.
    CHECK(labelled(Role::Take2) == 1);
    CHECK(labelled(Role::Take1) == 0); // Bass's take is in the first colour
    p.type(U"j]t");
    CHECK(p.ws.message() == "No other takes on Bass in A, bar 1");
    // None to choose, so the chooser opens on its take (decided 28 November 2026).
    p.type(U",kk");
    REQUIRE(p.ws.takeChooser() != nullptr);
    const auto lone = p.document.song().sections()[0]->content(bass)->takes[0].id;
    CHECK(p.ws.takeChooser()->candidates == std::vector<std::uint32_t>{0, lone});
    CHECK(p.ws.takeChooser()->selected == 1);
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.takeChooser() == nullptr);
    // K shows its lanes too, its take's and None's (decided 28 November 2026).
    p.type(U"K");
    CHECK(p.ws.message() == "Take lanes shown on Bass");
    CHECK(lanesShow(p.ws.frame(), U"None"));
    p.type(U"K");
    CHECK_FALSE(lanesShow(p.ws.frame(), U"None"));
    p.type(U"gr");
    CHECK_FALSE(std::ranges::any_of(p.ws.frame(),
                                    [](const Region& region)
                                    {
                                        return std::ranges::any_of(
                                            region.text, [](const TextRun& run)
                                            { return contains(run.text, U"Editing:"); });
                                    }));
}

TEST_CASE("None in the take chooser silences the range, hatched, and is undone")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool piano = GENERATE(false, true);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    // Entered by hand: one take over A, a note in each bar.
    REQUIRE(song.updateEvents(keys,
                              [&](core::EventList& events)
                              {
                                  events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                  events.insert({bar, core::Note{62, 90, ppqn.quarter()}});
                              }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(piano ? U"ga4zigr" : U"ga4zi");
    const auto part = [&] { return p.document.song().sections()[0]->content(keys); };
    const auto at = [&](core::Tick tick) { return positionText(p.document.song().meter(), tick); };
    CHECK_FALSE(lanesShow(p.ws.frame(), U"None"));
    CHECK_FALSE(hatched(p.ws.frame()));

    p.type(U",kk");
    REQUIRE(p.ws.takeChooser() != nullptr);
    CHECK(lanesShow(p.ws.frame(), U"None"));
    p.type(U"k"); // None, the first
    CHECK(p.ws.takeChooser()->take() == 0);
    p.type(U"c");
    REQUIRE(p.document.hasPreview());
    CHECK(core::activeSource(*p.document.song().sections()[0]->content(keys), 0) == 0);
    CHECK(core::activeSource(*p.document.underlying().sections()[0]->content(keys), 0) != 0);
    p.press(Key::of(NamedKey::Enter));
    CHECK_FALSE(p.document.hasPreview());
    CHECK(p.ws.message() == "None on Keys, " + at(0) + " to " + at(bar) + ": silent there");
    REQUIRE(part() != nullptr);
    CHECK(core::activeSource(*part(), 0) == 0);
    CHECK(core::activeSource(*part(), bar) != 0);
    CHECK(core::hasNone(*part()));
    const auto heard = p.document.song().events(keys);
    CHECK(heard.size() == 1);
    CHECK(heard.all().front().tick == bar);
    // Shown with its lanes, the None lane among them, and hatched where it's chosen.
    CHECK(hatched(p.ws.frame()));
    p.type(U",kv");
    CHECK(lanesShow(p.ws.frame(), U"None"));
    p.type(U",kv");

    // Kept on saving and reading.
    const auto saved = core::writeSong(p.document.song());
    const auto read = core::readSong(saved, ppqn);
    REQUIRE(read.song);
    CHECK(read.song->sections()[0]->content(keys)->comp == part()->comp);

    p.type(U"u");
    CHECK_FALSE(core::hasNone(*part()));
    CHECK(p.document.song().events(keys).size() == 2);
    CHECK_FALSE(hatched(p.ws.frame()));
}

TEST_CASE("a take covering part of the chooser's range is chosen where it covers")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updateEvents(keys,
                              [&](core::EventList& events)
                              {
                                  for (const auto tick : {core::Tick{0}, 2 * beat, bar})
                                      events.insert({tick, core::Note{60, 90, beat}});
                              }));
    // A punch from beat 3 of bar 1 to beat 1 of bar 2, then the typed take chosen again.
    core::EventList punch;
    punch.insert({2 * beat, core::Note{64, 90, beat}});
    song.addRecordedTake(keys, 2 * beat, bar + beat, 1, punch);
    const auto typed = song.sections()[0]->content(keys)->takes[0].id;
    const auto punched = song.sections()[0]->content(keys)->takes[1].id;
    REQUIRE(song.updatePart(0, keys, [&](core::TrackContent& part)
                            { core::assignTake(part, {0, 2 * bar, typed}); }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"ga");
    const auto part = [&] { return p.document.song().sections()[0]->content(keys); };
    const auto at = [&](core::Tick tick) { return positionText(p.document.song().meter(), tick); };

    p.type(U",kk"); // bar 1, which the punch covers half of
    REQUIRE(p.ws.takeChooser() != nullptr);
    CHECK(p.ws.takeChooser()->candidates == std::vector<std::uint32_t>{0, typed, punched});
    CHECK(p.ws.takeChooser()->take() == typed);
    p.type(U"jc");
    // The preview as Enter will apply it, only where the punch covers.
    CHECK(core::activeSource(*p.document.song().sections()[0]->content(keys), 0) == typed);
    CHECK(core::activeSource(*p.document.song().sections()[0]->content(keys), 2 * beat) == punched);
    CHECK(core::activeSource(*p.document.song().sections()[0]->content(keys), bar) == typed);
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() ==
          "Take " + std::to_string(punched) + " on Keys, " + at(2 * beat) + " to " + at(bar));
    CHECK(core::activeSource(*part(), beat) == typed);
    CHECK(core::activeSource(*part(), 2 * beat) == punched);
    CHECK(core::activeSource(*part(), bar) == typed);
    CHECK_FALSE(core::hasNone(*part()));
    p.type(U"u");
    CHECK(core::activeSource(*part(), 2 * beat) == typed);

    // Where no take has time, None alone is offered.
    REQUIRE(p.document.edit("Shorten", {},
                            [&](core::Song& edited)
                            {
                                edited.updatePart(0, keys, [&](core::TrackContent& content)
                                                  { content.comp = {{bar, 2 * bar, 0}}; });
                            }));
    p.type(U"l,kk");
    REQUIRE(p.ws.takeChooser() != nullptr);
    CHECK(p.ws.takeChooser()->candidates.front() == 0);
    CHECK(p.ws.takeChooser()->take() == 0); // None plays there
    p.press(Key::of(NamedKey::Escape));
}

TEST_CASE("the piano roll's take lanes cover its top rows, keeping the cursor's pitch below them")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto track = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    REQUIRE(song.updatePart(0, track,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                core::Take second{2, 0, 2 * bar, 2, {}, 1};
                                first.events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                second.events.insert({0, core::Note{62, 90, ppqn.quarter()}});
                                part.takes = {first, second};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gagr");
    const auto& roll = p.ws.pianoRoll();
    const auto top = roll.topPitch();
    const auto rows = roll.noteRows();
    REQUIRE(roll.pitch() + 6 < top);

    // Opened and closed, the notes stay where they were.
    p.type(U",kv");
    CHECK(roll.topPitch() == top);
    CHECK(roll.noteRows() == rows);
    p.type(U",kv");
    p.type(U",kk");
    CHECK(roll.topPitch() == top);
    p.press(Key::of(NamedKey::Escape));
    CHECK(roll.topPitch() == top);

    // With the cursor on the top row, the view scrolls just enough to show it below the lanes:
    // None's and the two takes'.
    while (roll.pitch() < top)
        p.type(U"k");
    REQUIRE(roll.topPitch() == top);
    p.type(U",kv");
    CHECK(roll.topPitch() == top + 3);
    CHECK(roll.pitch() == top);
}

TEST_CASE("takes are labelled by their numbers across the song, gaps and all")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto track = song.tracks()[0]->id();
    const auto bar = ppqn.whole();
    REQUIRE(song.updatePart(0, track,
                            [&](core::TrackContent& part)
                            {
                                core::Take early{4, 0, 2 * bar, 1, {}, 0};
                                early.events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                core::Take late{9, 0, 2 * bar, 2, {}, 1};
                                late.events.insert({0, core::Note{64, 90, ppqn.quarter()}});
                                part.takes = {early, late};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto shows = [&](std::u32string_view text, Role colour)
    {
        return std::ranges::any_of(
            p.ws.frame(),
            [&](const Region& region)
            {
                return std::ranges::any_of(
                    region.text, [&](const TextRun& run)
                    { return run.text == text && run.style.foreground == colour; });
            });
    };

    p.type(U"gaK");
    CHECK(shows(U"T4", Role::Take1));
    CHECK(shows(U"T9", Role::Take2));
    p.type(U"[t");
    CHECK(p.ws.message() == "Take 4 on Keys in A, bar 1 (1 of 2)");
    p.type(U"[t");
    CHECK(p.ws.message() == "Take 9 on Keys in A, bar 1 (2 of 2)");
}

TEST_CASE("arrangement take lanes belong to tracks and keep their rows while navigating")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    song.addTrack("Bass");
    song.addTrack("Drums");
    const auto bar = ppqn.whole();
    core::EventList notes;
    notes.insert({0, core::Note{60, 90, ppqn.quarter()}});
    // Two passes on each, so each has a choice to show.
    for (const std::size_t track : {0U, 1U})
    {
        song.addRecordedTake(song.tracks()[track]->id(), 0, bar, 1, notes);
        song.addRecordedTake(song.tracks()[track]->id(), 0, bar, 2, notes);
    }
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gaK");
    const auto laneHeights = [&]
    {
        std::vector<int> y;
        for (const auto& region : p.ws.frame())
        {
            if (std::ranges::any_of(
                    region.text, [](const TextRun& run)
                    { return run.text.starts_with(U"T") && run.style.foreground == Role::Take1; }))
                y.push_back(region.bounds.y);
        }
        return y;
    };
    const auto keys = laneHeights();
    REQUIRE(keys.size() == 1);
    // To the next track, over Keys's lanes.
    p.press(Key::of(NamedKey::PageDown, kCtrl));
    CHECK(laneHeights() == keys);
    p.type(U"K");
    const auto both = laneHeights();
    REQUIRE(both.size() == 2);
    CHECK(both.front() == keys.front());
    p.type(U"jkkj");
    CHECK(laneHeights() == both);
    p.type(U"K");
    CHECK(laneHeights() == keys);
    p.type(U"gr");
    CHECK(laneHeights().empty());
    p.type(U"gakgr");
    CHECK(laneHeights().size() == 1);
}

TEST_CASE("the cursor steps onto open take lanes, and take commands there work on the lane's take")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bar = ppqn.whole();
    core::EventList notes;
    notes.insert({0, core::Note{60, 90, ppqn.quarter()}});
    song.addRecordedTake(keys, 0, bar, 1, notes);
    song.addRecordedTake(keys, 0, bar, 2, notes);
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto lit = [&](std::u32string_view label)
    {
        return std::ranges::any_of(
            p.ws.frame(),
            [&](const Region& region)
            {
                return std::ranges::any_of(
                    region.text, [&](const TextRun& run)
                    { return run.text == label && run.style.background == Role::Cursor; });
            });
    };
    const auto takes = [&]
    {
        std::vector<std::uint32_t> ids;
        for (const auto& take : p.document.song().sections()[0]->content(keys)->takes)
            ids.push_back(take.id);
        return ids;
    };
    // The first pass recorded, with a take after it.
    REQUIRE(takes().size() >= 2);
    const auto first = takes()[takes().size() - 2];
    REQUIRE(first < 10);
    const auto firstLabel = U"T" + std::u32string(1, U'0' + static_cast<char32_t>(first));

    p.type(U"ga");
    // Closed, j goes on to the next track.
    p.type(U"j,kd");
    CHECK(p.ws.message() == "No takes on Bass in A");
    p.type(U"kK");
    CHECK_FALSE(lit(U"None"));
    p.type(U"j");
    CHECK(lit(U"None"));
    CHECK(p.ws.arrangement().cursorTake() == std::uint32_t{0});
    const auto version = p.document.version();
    p.type(U",kd");
    CHECK(p.ws.message() == "Nothing to discard on the None lane");
    CHECK(p.document.version() == version);
    // None, then each take in turn, as the lanes are drawn.
    p.type(U"j");
    REQUIRE(p.ws.arrangement().cursorTake() == takes()[0]);
    while (p.ws.arrangement().cursorTake() != first)
        p.type(U"j");
    CHECK(lit(firstLabel));
    // A take-wide command works on the lane's take, though another plays.
    p.type(U",kd");
    CHECK(p.ws.message() == "Discarded take " + std::to_string(first) + " on Keys in A");
    const auto afterDiscard = takes();
    CHECK(std::ranges::find(afterDiscard, first) == afterDiscard.end());
    // The cursor stays on the lanes, on what's now there.
    CHECK(p.ws.arrangement().cursorTake().has_value());
    p.type(U"u");
    const auto restored = takes();
    CHECK(std::ranges::find(restored, first) != restored.end());
    // Undo goes back to the lane, as to any place.
    CHECK(p.ws.arrangement().cursorTake() == first);
    // gg goes to the first bar, on the lane still, as h and l keep it.
    p.type(U"gg");
    CHECK(p.ws.arrangement().cursorTake() == first);

    // Up past None to the track's row; up from the first track's row goes to the strip, but not
    // from its lanes.
    while (p.ws.arrangement().cursorTake().has_value())
        p.type(U"k");
    p.type(U"jk");
    CHECK_FALSE(p.ws.arrangement().cursorTake().has_value());
    CHECK(p.ws.arrangement().cursor().track == keys);
    // From the next track's row, up goes onto the last lane.
    p.press(Key::of(NamedKey::PageDown, kCtrl));
    p.type(U"k");
    CHECK(p.ws.arrangement().cursorTake() == takes().back());
    // Closing the lanes takes the cursor back to the track's row.
    p.type(U"K");
    CHECK_FALSE(p.ws.arrangement().cursorTake().has_value());
    CHECK(p.ws.arrangement().cursor().track == keys);
    // Into a section without Keys's takes, the cursor leaves the lanes.
    p.type(U"Kj");
    REQUIRE(p.ws.arrangement().cursorTake().has_value());
    p.type(U"]s");
    CHECK_FALSE(p.ws.arrangement().cursorTake().has_value());
}

TEST_CASE("choosing a lane's take for the bar, and the chooser opening and leaving on its lane")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    core::EventList notes;
    notes.insert({0, core::Note{60, 90, ppqn.quarter()}});
    song.addRecordedTake(keys, 0, bar, 1, notes);
    song.addRecordedTake(keys, 0, bar, 2, notes);
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto part = [&] { return p.document.song().sections()[0]->content(keys); };
    const auto at = [&](core::Tick tick) { return positionText(p.document.song().meter(), tick); };
    const auto litLabels = [&]
    {
        int lit = 0;
        for (const auto& region : p.ws.frame())
            lit += static_cast<int>(std::ranges::count_if(
                region.text, [](const TextRun& run)
                { return run.text.starts_with(U"T") && run.style.background == Role::Cursor; }));
        return lit;
    };
    REQUIRE(part()->takes.size() >= 2);
    const auto first = part()->takes[part()->takes.size() - 2].id;
    const auto last = part()->takes.back().id;
    REQUIRE(core::activeSource(*part(), 0) == last);
    const auto number = std::to_string(first);

    p.type(U"ga");
    // On the track's row there's no lane's take to choose.
    p.type(U",kc");
    CHECK(p.ws.message() == "Go onto a take's lane to choose it, or give its number");
    p.type(U"99,kc");
    CHECK(p.ws.message() == "No take 99 on Keys in A");
    // A count chooses from anywhere.
    p.type(std::u32string(number.begin(), number.end()) + U",kc");
    CHECK(p.ws.message() == "Take " + number + " on Keys, " + at(0) + " to " + at(bar));
    CHECK(core::activeSource(*part(), 0) == first);
    p.type(U"u");
    CHECK(core::activeSource(*part(), 0) == last);

    // On None's lane, silence for the bar.
    p.type(U"Kj");
    REQUIRE(p.ws.arrangement().cursorTake() == std::uint32_t{0});
    p.type(U",kc");
    CHECK(p.ws.message() == "None on Keys, " + at(0) + " to " + at(bar) + ": silent there");
    CHECK(core::activeSource(*part(), 0) == 0);
    p.type(U",kc");
    CHECK(p.ws.message() == "None already plays there on Keys in A");
    p.type(U"u");

    // On a take's lane, that take, though another plays.
    while (p.ws.arrangement().cursorTake() != first)
        p.type(U"j");
    p.type(U",kc");
    CHECK(p.ws.message() == "Take " + number + " on Keys, " + at(0) + " to " + at(bar));
    CHECK(core::activeSource(*part(), 0) == first);
    CHECK(p.ws.arrangement().cursorTake() == first);
    p.type(U"u");
    // Where the take has no time.
    p.type(U"l,kc");
    CHECK(p.ws.message() == "Take " + number + " has no time in bar 2 on Keys in A");
    // Over a Visual selection, where the take covers it.
    p.type(U"hvl,kc");
    CHECK(p.ws.message() == "Take " + number + " on Keys, " + at(0) + " to " + at(bar));
    CHECK(p.ws.mode() == Mode::Normal);
    p.type(U"uh");

    // The chooser opens on the lane's take, its highlight the one cursor, and leaves the
    // cursor on the lane it ends on.
    p.type(U"h");
    CHECK(litLabels() == 1);
    p.type(U",kk");
    REQUIRE(p.ws.takeChooser() != nullptr);
    CHECK(p.ws.takeChooser()->take() == first);
    CHECK(litLabels() == 1);
    p.type(U"j");
    CHECK(p.ws.takeChooser()->take() == last);
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.arrangement().cursorTake() == last);
    CHECK(litLabels() == 1);
    CHECK(core::activeSource(*part(), 0) == last);
    // From the track's row, on what plays; the lanes opened for it close after, the cursor on
    // the track's row.
    p.type(U"Kgg,kk");
    REQUIRE(p.ws.takeChooser() != nullptr);
    CHECK(p.ws.takeChooser()->take() == last);
    p.type(U"k");
    p.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(p.ws.arrangement().cursorTake().has_value());
}

TEST_CASE("the piano roll reuses its take read until the source or section start changes")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    REQUIRE(song.updatePart(1, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take take{1, 0, 3 * bar, 0, {}, 0};
                                take.events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                part.takes.push_back(std::move(take));
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"ga]sKjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    const auto& roll = p.ws.pianoRoll();
    const auto target = roll.editTarget();
    REQUIRE(target);
    REQUIRE(target->take);

    const auto original = roll.targetEvents();
    REQUIRE(original->size() == 1);
    CHECK((*original)[0].tick == 2 * bar);
    CHECK(roll.targetEvents() == original);

    REQUIRE(
        p.document.edit("Edit take", roll.place(),
                        [&](core::Song& edited)
                        {
                            core::updateTargetEvents(
                                edited, *target, [&](core::EventList& list)
                                { list.insert({3 * bar, core::Note{64, 90, ppqn.quarter()}}); });
                        }));
    const auto changed = roll.targetEvents();
    REQUIRE(changed->size() == 2);
    CHECK((*changed)[1].tick == 3 * bar);
    CHECK(roll.targetEvents() == changed);

    REQUIRE(p.document.edit("Move section", roll.place(),
                            [](core::Song& edited) { edited.moveSection(1, -1); }));
    const auto moved = roll.targetEvents();
    REQUIRE(moved->size() == 2);
    CHECK((*moved)[0].tick == 0);
    CHECK((*changed)[0].tick == 2 * bar);
    CHECK(original->size() == 1);
}

TEST_CASE("a phrase goes into the take being edited, within its span")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    REQUIRE(
        song.updatePart(0, keys, [&](core::TrackContent& part)
                        { part.takes = {{1, 0, 2 * bar, 0, {}, 0}, {2, 0, 2 * bar, 0, {}, 1}}; }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    const auto target = p.ws.pianoRoll().editTarget();
    REQUIRE(target);
    REQUIRE(target->take == core::TakeRef{p.document.song().sections()[0]->id(), 1});

    p.type(U",pc1 d e");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Outside take 1, bars 1–2");
    CHECK_FALSE(p.document.canUndo());

    p.type(U",pc1 d");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Entered 2 notes in take 1 at bar 1");
    const auto* take = p.document.song().sections()[0]->content(keys)->take(1);
    REQUIRE(take != nullptr);
    CHECK(take->events.size() == 2);
}

TEST_CASE("take commands keep the edited section when the cursor moves into another")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool sameNumber = GENERATE(false, true);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    REQUIRE(
        song.updatePart(0, keys, [&](core::TrackContent& part)
                        { part.takes = {{1, 0, 2 * bar, 0, {}, 0}, {2, 0, 2 * bar, 0, {}, 1}}; }));
    REQUIRE(song.updatePart(1, keys,
                            [&](core::TrackContent& part)
                            {
                                if (sameNumber)
                                    part.takes.push_back({1, 0, 3 * bar, 0, {}, 0});
                                part.takes.push_back({3, 0, 3 * bar, 0, {}, 1});
                            }));
    const auto secondPart = *song.sections()[1]->content(keys);
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto part = [&](std::size_t section)
    { return p.document.song().sections()[section]->content(keys); };

    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    p.type(U"]b]b");
    REQUIRE(p.document.song().sectionAt(p.ws.pianoRoll().cursor().tick) == 1);
    const auto target = p.ws.pianoRoll().editTarget();
    REQUIRE(target);
    REQUIRE(target->take == core::TakeRef{p.document.song().sections()[0]->id(), 1});

    p.type(U",kc");
    CHECK(p.ws.message() == "Take 1 has no time in bar 3 on Keys in B");
    p.type(U"99,kd");
    CHECK(p.ws.message() == "No take 99 on Keys in B");
    CHECK_FALSE(p.document.canUndo());

    p.type(U",kr");
    CHECK(p.ws.message().starts_with("Restored take 1 on Keys in A"));
    CHECK(core::activeSource(*part(0), 0) == 1);
    p.type(U",kN");
    CHECK(p.ws.message().starts_with("Duplicated take 1 as take 4 on Keys in A"));
    CHECK(part(0)->take(4) != nullptr);
    p.type(U",kd");
    CHECK(part(0)->take(1) == nullptr);
    REQUIRE(part(1));
    CHECK(*part(1) == secondPart);

    p.type(U"3,kd");
    CHECK(p.ws.message().starts_with("Discarded take 3 on Keys in B"));
}

TEST_CASE("new takes by hand: empty, duplicated and created from the comp, each undone")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool piano = GENERATE(false, true);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bar = ppqn.whole();
    // Entered by hand: one take over A, a note in each of its two bars.
    REQUIRE(song.updateEvents(keys,
                              [&](core::EventList& events)
                              {
                                  events.insert({0, core::Note{60, 90, ppqn.quarter()}});
                                  events.insert({bar, core::Note{62, 90, ppqn.quarter()}});
                              }));
    const auto typed = song.sections()[0]->content(keys)->takes[0].id;
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(piano ? U"ga4zigr" : U"ga4zi");
    const auto part = [&] { return p.document.song().sections()[0]->content(keys); };
    const auto heard = [&] { return p.document.song().events(keys).startingIn(0, 2 * bar).size(); };
    const auto number = [](std::uint32_t id) { return std::to_string(id); };

    SECTION("a new take over the section, empty, not chosen, its lane ready to write into")
    {
        const auto next = p.document.song().nextTakeId();
        p.type(U",kn");
        CHECK(p.ws.message() == "New take " + number(next) + " on Keys in A, bars 1–2, empty: " +
                                    (piano ? "Enter on its lane in the arrangement to write into it"
                                           : "Enter on its lane to write into it"));
        REQUIRE(part()->takes.size() == 2);
        // What played plays on (decided 1 December 2026).
        CHECK(core::activeSource(*part(), 0) == typed);
        CHECK(core::activeSource(*part(), bar) == typed);
        CHECK(heard() == 2);
        if (!piano)
        {
            // The lanes open with the cursor on it, and Enter opens it to write into.
            CHECK(p.ws.arrangement().cursorTake() == next);
            p.press(Key::of(NamedKey::Enter));
            REQUIRE(p.ws.pianoRoll().editTarget()->take);
            CHECK(p.ws.pianoRoll().editTarget()->take->take == next);
            p.press(Key::of(NamedKey::Backspace));
        }
        p.type(U"u");
        CHECK(part()->takes.size() == 1);
        CHECK(heard() == 2);
    }
    SECTION("a new take over the selected time")
    {
        if (piano)
            return; // the arrangement's Visual selection is of whole bars
        const auto next = p.document.song().nextTakeId();
        p.type(U"v,kn");
        CHECK(p.ws.message() ==
              "New take " + number(next) +
                  " on Keys in A, bar 1, empty: Enter on its lane to write into it");
        CHECK(part()->take(next)->to == bar);
        CHECK(core::activeSource(*part(), 0) == typed);
        CHECK(heard() == 2);
    }
    SECTION("duplicating the take playing, or one a count names")
    {
        const auto next = p.document.song().nextTakeId();
        p.type(U",kN");
        CHECK(p.ws.message() == "Duplicated take " + number(typed) + " as take " + number(next) +
                                    " on Keys in A, bars 1–2");
        REQUIRE(part()->takes.size() == 2);
        CHECK(part()->takes[1].events == part()->takes[0].events);
        CHECK(core::activeSource(*part(), 0) == next);
        CHECK(heard() == 2);
        p.type(U"u");
        CHECK(part()->takes.size() == 1);
        p.type(U"9,kN");
        CHECK(p.ws.message() == "No take 9 on Keys in A");
        const auto count = number(typed);
        p.type(std::u32string(count.begin(), count.end()) + U",kN");
        CHECK(p.ws.message().starts_with("Duplicated take " + number(typed)));
    }
    SECTION("a take created from the comp, a silent bar and all")
    {
        p.type(U",kk");
        REQUIRE(p.ws.takeChooser() != nullptr);
        p.type(U"kc"); // None, for bar 1
        p.press(Key::of(NamedKey::Enter));
        REQUIRE(core::hasNone(*part()));
        REQUIRE(heard() == 1);
        const auto next = p.document.song().nextTakeId();
        p.type(U",kC");
        CHECK(p.ws.message() ==
              "Created take " + number(next) + " from the comp on Keys in A, bars 1–2");
        REQUIRE(part()->takes.size() == 2);
        CHECK(part()->takes[1].events.size() == 1);
        CHECK(core::activeSource(*part(), 0) == next);
        CHECK_FALSE(core::hasNone(*part()));
        CHECK(heard() == 1);
        CHECK(part()->take(typed)->events.size() == 2); // its source kept
        p.type(U"u");
        CHECK(core::hasNone(*part()));
    }
    SECTION("on a part without takes")
    {
        if (piano)
            p.type(U"ga");
        p.type(U"j,kN");
        CHECK(p.ws.message() == "No takes on Bass in A");
        p.type(U",kC");
        CHECK(p.ws.message() == "No takes here to make a comp of");
        // New take works on an empty part, to write into.
        p.type(U",kn");
        CHECK(p.ws.message().starts_with("New take "));
        const auto* bass =
            p.document.song().sections()[0]->content(p.document.song().tracks()[1]->id());
        REQUIRE(bass);
        CHECK(bass->takes.size() == 1);
        // Its lanes were opened for it.
        p.type(U"K");
        CHECK(p.ws.message() == "Take lanes hidden on Bass");
    }
}

TEST_CASE("bars yanked from the comp or the arrangement are put into a take")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool fromArrangement = GENERATE(false, true);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                first.events.insert({bar, core::Note{64, 90, beat}});
                                core::Take second{2, 0, bar, 2, {}, 1};
                                second.events.insert({0, core::Note{62, 90, beat}});
                                part.takes = {first, second};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto part = [&] { return p.document.song().sections()[0]->content(keys); };
    // Bar 1 as heard, take 2's note, yanked from the arrangement or the comp's piano roll.
    if (fromArrangement)
        p.type(U"gayab");
    else
    {
        p.type(U"ga");
        p.press(Key::of(NamedKey::Enter));
        p.type(U"yab");
        p.press(Key::of(NamedKey::Backspace));
    }
    p.type(U"Kjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take);
    p.type(U"p");
    CHECK(p.ws.message() == "Put 1 event in take 1 at bar 1, over what's there");
    REQUIRE(part()->take(1)->events.size() == 3);
    CHECK(std::get<core::Note>(part()->take(1)->events[1].data).pitch == 62);
    p.type(U"u");
    CHECK(part()->take(1)->events.size() == 2);
}

TEST_CASE("whole tracks don't go into a take, though , t p still puts them as new tracks")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    // p and P, Alt-p at the cursor's pitch, at the prompt, and from the palette.
    const auto put = GENERATE(as<std::string>{}, "p", "P", "alt-p", ":put-merge", ":put-insert",
                              ":put-ending", "palette");
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    REQUIRE(
        song.updatePart(0, keys, [&](core::TrackContent& part)
                        { part.takes = {{1, 0, 2 * bar, 0, {}, 0}, {2, 0, 2 * bar, 0, {}, 1}}; }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto tracks = [&] { return p.document.song().tracks().size(); };
    const auto before = tracks();
    const auto run = [&]
    {
        if (put == "palette")
        {
            p.press(Key::typed(U'p', kCtrl));
            p.type(U"put-merge");
            p.press(Key::of(NamedKey::Enter));
        }
        else if (put == "alt-p")
            p.press(Key::typed(U'p', kAlt));
        else if (put.starts_with(':'))
        {
            p.type(std::u32string(put.begin(), put.end()));
            p.press(Key::of(NamedKey::Enter));
        }
        else
            p.press(Key::typed(static_cast<char32_t>(put.front())));
    };

    p.type(U"ga,ty");
    p.type(U"Kjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take);
    const auto version = p.document.version();
    run();
    INFO(put + ": " + p.ws.message());
    CHECK(tracks() == before);
    CHECK(p.document.version() == version);
    CHECK(p.ws.message() ==
          "Only one track's events, without ramps or chord objects, go into a take");

    // Asked for by name, new tracks don't touch the take (agreed 30 November 2026).
    p.type(U",tp");
    CHECK(tracks() == before + 1);
    p.type(U"u");

    // Away from a take, p in the piano roll puts them as new tracks, as before.
    p.press(Key::of(NamedKey::Backspace));
    p.type(U"gr");
    REQUIRE_FALSE(p.ws.pianoRoll().editTarget()->take);
    run();
    CHECK(tracks() == before + 1);
}

TEST_CASE("events yanked from one take are put into another, within its span, as one step")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto offGrid = beat + beat / 3; // between grid lines
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // Take 1 over bars 1 and 2: C4 in bar 1; in bar 2, E4 off the
                                // grid and a controller.
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                first.events.insert({bar + offGrid, core::Note{64, 90, beat}});
                                first.events.insert({bar + beat, core::ControlChange{74, 50}});
                                // Take 2 over bar 1 alone, playing: D4.
                                core::Take second{2, 0, bar, 2, {}, 1};
                                second.events.insert({0, core::Note{62, 90, beat}});
                                part.takes = {first, second};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    int heard = 0;
    p.document.setListener([&](const core::Song&) { ++heard; });
    const auto take = [&](std::uint32_t number)
    { return p.document.song().sections()[0]->content(keys)->take(number)->events; };
    const auto first = take(1);
    const auto lane = [&](std::u32string_view down)
    {
        p.type(U"ga");
        p.type(down);
        p.press(Key::of(NamedKey::Enter));
        REQUIRE(p.ws.pianoRoll().editTarget()->take);
    };

    // Bar 2 of take 1, as bars, into bar 1 of take 2: the off-grid note and the controller
    // where they were in their bar.
    p.type(U"gaK");
    lane(U"jj");
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 1);
    p.type(U"]byab");
    p.press(Key::of(NamedKey::Backspace));
    lane(U"j");
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 2);
    p.type(U"gg"); // the cursor followed into bar 2
    heard = 0;
    p.type(U"p");
    CHECK(p.ws.message() == "Put 2 events in take 2 at bar 1, over what's there");
    CHECK(heard == 1);
    const auto second = take(2);
    REQUIRE(second.size() == 3);
    CHECK(second[0].tick == 0); // D4 as it was
    CHECK(std::ranges::any_of(second.all(),
                              [&](const core::Event& event)
                              {
                                  return event.tick == offGrid &&
                                         event.data == core::EventData{core::Note{64, 90, beat}};
                              }));
    CHECK(std::ranges::any_of(second.all(),
                              [&](const core::Event& event)
                              {
                                  return event.tick == beat &&
                                         event.data == core::EventData{core::ControlChange{74, 50}};
                              }));
    CHECK(take(1) == first); // the take yanked from as it was

    // Past take 2's span, refused, unheard.
    heard = 0;
    p.type(U"]bp");
    CHECK(p.ws.message().starts_with("Outside take 2"));
    CHECK(heard == 0);
    CHECK(take(2) == second);

    // One step: undone, take 2 as it was.
    p.type(U"u");
    CHECK(take(2).size() == 1);
    CHECK(take(1) == first);
}

TEST_CASE("a note yanked from a take is put into a take in another section")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({beat, core::Note{60, 90, beat}});
                                part.takes = {first, {2, 0, 2 * bar, 2, {}, 1}};
                            }));
    // In B, from bar 3: take 3 over its first bar, playing.
    REQUIRE(song.updatePart(1, keys, [&](core::TrackContent& part)
                            { part.takes = {{3, 0, 3 * bar, 0, {}, 0}, {4, 0, bar, 0, {}, 1}}; }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto inB = [&](std::uint32_t number)
    { return p.document.song().sections()[1]->content(keys)->take(number)->events; };

    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 1);
    p.ws.pianoRoll().setCursor({.track = keys, .tick = beat, .pitch = 60});
    p.type(U"Y");
    p.press(Key::of(NamedKey::Backspace));
    p.type(U"gg2l");
    // Down the lanes to take 4's.
    for (int i = 0;
         i < 4 && !(p.ws.arrangement().editTarget() && p.ws.arrangement().editTarget()->take &&
                    p.ws.arrangement().editTarget()->take->take == 4);
         ++i)
        p.type(U"j");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take);
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 4);
    p.type(U"l"); // a step in
    const auto at = p.ws.pianoRoll().cursor().tick;
    p.type(U"p");
    CHECK(p.ws.message().starts_with("Put 1 event in take 4"));
    REQUIRE(inB(4).size() == 1);
    CHECK(inB(4)[0].tick == at - 2 * bar); // from the section's start
    CHECK(inB(4)[0].data == core::EventData{core::Note{60, 90, beat}});
    CHECK(inB(3).size() == 0);
}

TEST_CASE("Copy to take sends the selection to a take by number or chosen, at the same times")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto offGrid = bar + beat + beat / 3;
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // Take 1 over bars 1 and 2: C4 at the start, E4 off the grid
                                // in bar 2. Take 2 over bar 1, playing: D4. Take 3 over both,
                                // empty.
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                first.events.insert({offGrid, core::Note{64, 90, beat}});
                                core::Take second{2, 0, bar, 2, {}, 1};
                                second.events.insert({0, core::Note{62, 90, beat}});
                                part.takes = {first, second, {3, 0, 2 * bar, 3, {}, 2}};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto take = [&](std::uint32_t number)
    { return p.document.song().sections()[0]->content(keys)->take(number)->events; };
    const auto has = [&](std::uint32_t number, core::Tick tick, std::uint8_t pitch)
    {
        return std::ranges::any_of(
            take(number).all(), [&](const core::Event& event)
            { return event.tick == tick && std::get<core::Note>(event.data).pitch == pitch; });
    };
    const auto select = [&](core::Tick tick, std::uint8_t pitch)
    {
        p.ws.pianoRoll().setCursor({.track = keys, .tick = tick, .pitch = pitch});
        p.type(U"vin");
    };
    const auto first = take(1);

    // Editing take 1: nothing selected is refused.
    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 1);
    p.type(U",kt");
    CHECK(p.ws.message() == "Select what to copy first");

    // By number: C4 into take 2, one step, the originals kept.
    select(0, 60);
    p.type(U"2,kt");
    CHECK(p.ws.message() == "Copied 1 event to take 2 on Keys in A");
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(has(2, 0, 60));
    CHECK(take(1) == first);
    p.type(U"u");
    CHECK_FALSE(has(2, 0, 60));

    // Chosen: takes 2 and 3 take in C4's time; take 3 is chosen.
    select(0, 60);
    p.type(U",kt");
    p.press(Key::of(NamedKey::Down));
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Copied 1 event to take 3 on Keys in A");
    CHECK(has(3, 0, 60));

    // . copies the next selection to the same take: E4, exactly off the grid.
    select(offGrid, 64);
    p.type(U".");
    CHECK(p.ws.message() == "Copied 1 event to take 3 on Keys in A");
    CHECK(has(3, offGrid, 64));

    // Refused: outside a take, over a note of its pitch, or into the take being edited.
    select(offGrid, 64);
    p.type(U"2,kt");
    CHECK(p.ws.message().starts_with("Outside take 2"));
    p.press(Key::of(NamedKey::Escape));
    select(0, 60);
    p.type(U"3,kt");
    CHECK(p.ws.message().starts_with("Would overlap the C4"));
    p.press(Key::of(NamedKey::Escape));
    select(0, 60);
    p.type(U"1,kt");
    CHECK(p.ws.message() == "That's the take they're copied from");
    p.press(Key::of(NamedKey::Escape));
    select(0, 60);
    p.type(U"9,kt");
    CHECK(p.ws.message() == "No take 9 on Keys in A");
    p.press(Key::of(NamedKey::Escape));

    // From the comp, which plays take 3 in bar 1, the newest there: its C4 into take 2.
    p.press(Key::of(NamedKey::Backspace));
    p.type(U"gr");
    REQUIRE_FALSE(p.ws.pianoRoll().editTarget()->take);
    select(0, 60);
    p.type(U"2,kt");
    CHECK(p.ws.message() == "Copied 1 event to take 2 on Keys in A");
    CHECK(has(2, 0, 60));
}

TEST_CASE("Copy to take sends a controller lane's selected events")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({beat, core::ControlChange{74, 40}});
                                first.events.insert({2 * beat, core::ControlChange{74, 80}});
                                part.takes = {first, {2, 0, 2 * bar, 2, {}, 1}};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take->take == 1);
    p.type(U":lane cc74");
    p.press(Key::of(NamedKey::Enter));
    p.type(U"gl");
    REQUIRE(p.ws.where() == Where::Lane);
    p.type(U"v$"); // the bar's events
    p.type(U"2,kt");
    CHECK(p.ws.message() == "Copied 2 events to take 2 on Keys in A");
    const auto copied = p.document.song().sections()[0]->content(keys)->take(2)->events;
    REQUIRE(copied.size() == 2);
    CHECK(copied[0].tick == beat);
    CHECK(copied[1].data == core::EventData{core::ControlChange{74, 80}});
}

TEST_CASE("Copy to take sends the event list's selected rows or chord to a take")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto offGrid = bar + beat + beat / 3;
    // A note in B, so a selection can run across sections.
    song.updateEvents(keys, [&](core::EventList& events)
                      { events.insert({2 * bar, core::Note{62, 90, beat}}); });
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // Take 1 over bar 1 and take 2 over bars 1 and 2, both empty;
                                // take 3 over both, newest, playing: a chord of C4 and G4, a
                                // cc74 value and E4 off the grid in bar 2.
                                core::Take third{3, 0, 2 * bar, 3, {}, 2};
                                third.events.insert({0, core::Note{60, 90, beat}});
                                third.events.insert({0, core::Note{67, 90, beat}});
                                third.events.insert({beat, core::ControlChange{74, 40}});
                                third.events.insert({offGrid, core::Note{64, 90, beat}});
                                part.takes = {
                                    {1, 0, bar, 1, {}, 0}, {2, 0, 2 * bar, 2, {}, 1}, third};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto take = [&](std::uint32_t number)
    { return p.document.song().sections()[0]->content(keys)->take(number)->events; };
    const auto has = [&](std::uint32_t number, core::Tick tick, std::uint8_t pitch)
    {
        return std::ranges::any_of(take(number).all(),
                                   [&](const core::Event& event)
                                   {
                                       const auto* note = std::get_if<core::Note>(&event.data);
                                       return event.tick == tick && note && note->pitch == pitch;
                                   });
    };
    // Moves to the first row of the track's events at a tick.
    const auto toRow = [&](core::Tick tick)
    {
        const auto& rows = p.ws.eventList().list().rows();
        const auto row = std::ranges::find_if(
            rows, [&](const auto& r) { return r.kind == RowKind::Event && r.tick == tick; });
        REQUIRE(row != rows.end());
        p.type(U"gg");
        const auto down = std::to_string(row - rows.begin());
        p.type(std::u32string(down.begin(), down.end()) + U"j");
    };
    const auto third = take(3);

    p.type(U"ge");
    REQUIRE(p.ws.where() == Where::EventList);
    p.type(U",kt");
    CHECK(p.ws.message() == "Select what to copy first");

    // By number: the rows from the chord to E4, all four events, into take 2 at their times.
    toRow(0);
    p.type(U"v");
    toRow(offGrid);
    p.type(U"2,kt");
    CHECK(p.ws.message() == "Copied 4 events to take 2 on Keys in A");
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(take(2).size() == 4);
    CHECK(has(2, offGrid, 64));
    CHECK(take(3) == third);
    p.type(U"u");
    CHECK(take(2).empty());

    // A chord object: its notes alone, chosen from the takes they fit in, 1 and 2.
    toRow(0);
    p.type(U"vic,kt");
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Copied 2 events to take 1 on Keys in A");
    CHECK(has(1, 0, 60));
    CHECK(has(1, 0, 67));

    // . copies the next selection to the same take; E4 falls outside it.
    toRow(beat);
    p.type(U"v.");
    CHECK(p.ws.message() == "Copied 1 event to take 1 on Keys in A");
    CHECK(take(1).size() == 3);
    toRow(offGrid);
    p.type(U"v1,kt");
    CHECK(p.ws.message().starts_with("Outside take 1"));
    p.press(Key::of(NamedKey::Escape));

    // Refused across sections.
    toRow(offGrid);
    p.type(U"v");
    toRow(2 * bar);
    p.type(U"2,kt");
    CHECK(p.ws.message() == "Select within one section: a take belongs to one section");
    p.press(Key::of(NamedKey::Escape));

    // The conductor's list has no takes.
    p.press(Key::of(NamedKey::PageUp, kCtrl));
    REQUIRE(p.ws.eventList().track() == 0);
    p.type(U"v,kt");
    CHECK(p.ws.message() == "Only a track's events go into a take");
}

TEST_CASE("Copy to take from the event list leaves out a ramp's points")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto beat = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Synth");
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{60, 90, beat}});
                          events.insert({beat, core::ControlChange{1, 40}});
                          events.insert({5 * beat, core::ControlChange{11, 100}});
                      });
    song.fitToContent();
    const core::ControllerRamp ramp{.lane = {.kind = core::Lane::Kind::Controller, .controller = 1},
                                    .start = 0,
                                    .length = 4 * beat - 1,
                                    .from = 10,
                                    .to = 80};
    REQUIRE(song.addRamp(id, ramp).done());
    // An empty take under what plays, to copy into.
    REQUIRE(song.updatePart(
        0, id, [&](core::TrackContent& part)
        { part.takes.insert(part.takes.begin(), core::Take{9, 0, 2 * ppqn.whole(), 9, {}, 3}); }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto take = [&] { return p.document.song().sections()[0]->content(id)->take(9)->events; };
    p.type(U"ge");
    REQUIRE(p.ws.where() == Where::EventList);

    // Every row: the note and cc11 go, the ramp's points stay with the ramp.
    p.type(U"ggvG9,kt");
    CHECK(p.ws.message() == "Copied 2 events to take 9 on Synth in Section 1; a ramp left alone");
    REQUIRE(take().size() == 2);
    CHECK(std::holds_alternative<core::Note>(take()[0].data));
    CHECK(take()[1].data == core::EventData{core::ControlChange{11, 100}});

    // Only a ramp's point: nothing to copy.
    const auto& rows = p.ws.eventList().list().rows();
    const auto& events = p.document.song().events(id);
    const auto point =
        std::ranges::find_if(rows,
                             [&](const auto& r)
                             {
                                 const auto* value =
                                     std::get_if<core::ControlChange>(&events[r.index].data);
                                 return r.kind == RowKind::Event && value && value->controller == 1;
                             });
    REQUIRE(point != rows.end());
    p.type(U"gg");
    const auto down = std::to_string(point - rows.begin());
    p.type(std::u32string(down.begin(), down.end()) + U"jv9,kt");
    CHECK(p.ws.message() == "No events but a ramp's points; a ramp left alone");
    p.press(Key::of(NamedKey::Escape));

    // In the arrangement, v takes the song's one track, and says the same.
    p.type(U"u");
    REQUIRE(take().empty());
    p.type(U"gaggvl9,kt");
    CHECK(p.ws.message() == "Copied 2 events to take 9 on Synth in Section 1; a ramp left alone");
}

TEST_CASE("Copy to take from a controller lane on the comp says it left a ramp alone")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto beat = ppqn.quarter();
    core::Song song{ppqn};
    const auto id = song.addTrack("Synth");
    song.updateEvents(id,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{60, 90, beat}});
                          events.insert({3 * beat, core::ControlChange{1, 50}});
                      });
    song.fitToContent();
    // A ramp over the first half of bar 1, the value at beat 4 outside it.
    const core::ControllerRamp ramp{.lane = {.kind = core::Lane::Kind::Controller, .controller = 1},
                                    .start = 0,
                                    .length = 2 * beat - 1,
                                    .from = 10,
                                    .to = 80};
    REQUIRE(song.addRamp(id, ramp).done());
    REQUIRE(song.updatePart(
        0, id, [&](core::TrackContent& part)
        { part.takes.insert(part.takes.begin(), core::Take{9, 0, ppqn.whole(), 9, {}, 3}); }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gr:lane cc1");
    p.press(Key::of(NamedKey::Enter));
    p.type(U"gl");
    REQUIRE(p.ws.where() == Where::Lane);
    p.type(U"v$9,kt"); // the bar's events, the ramp's points among them
    CHECK(p.ws.message() == "Copied 1 event to take 9 on Synth in Section 1; a ramp left alone");
    const auto copied = p.document.song().sections()[0]->content(id)->take(9)->events;
    REQUIRE(copied.size() == 1);
    CHECK(copied[0].data == core::EventData{core::ControlChange{1, 50}});
}

TEST_CASE("Copy to take in the arrangement takes one track's bars, from the comp or a lane's take")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    song.addTrack("Bass");
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto offGrid = bar + beat + beat / 3;
    // A note in B, so a selection can run across sections.
    song.updateEvents(keys, [&](core::EventList& events)
                      { events.insert({2 * bar, core::Note{62, 90, beat}}); });
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // Take 1 over bar 1, unheard: A4. Take 2 over bars 1 and 2,
                                // empty. Take 3 over both, newest, playing: C4, and E4 off the
                                // grid in bar 2.
                                core::Take first{1, 0, bar, 1, {}, 0};
                                first.events.insert({0, core::Note{69, 90, beat}});
                                core::Take third{3, 0, 2 * bar, 3, {}, 2};
                                third.events.insert({0, core::Note{60, 90, beat}});
                                third.events.insert({offGrid, core::Note{64, 90, beat}});
                                part.takes = {first, {2, 0, 2 * bar, 2, {}, 1}, third};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    const auto take = [&](std::uint32_t number)
    { return p.document.song().sections()[0]->content(keys)->take(number)->events; };
    const auto has = [&](std::uint32_t number, core::Tick tick, std::uint8_t pitch)
    {
        return std::ranges::any_of(take(number).all(),
                                   [&](const core::Event& event)
                                   {
                                       const auto* note = std::get_if<core::Note>(&event.data);
                                       return event.tick == tick && note && note->pitch == pitch;
                                   });
    };
    const auto box = [&] { p.press(Key::typed(U'v', kCtrl)); };
    const auto at = [&](core::Tick tick)
    { p.ws.arrangement().setCursor({.track = keys, .tick = tick, .pitch = std::nullopt}); };
    const auto third = take(3);

    p.type(U"ga");
    REQUIRE(p.ws.where() == Where::Tracks);
    p.type(U",kt");
    CHECK(p.ws.message() == "Select what to copy first");

    // v takes every track, Bass too: refused.
    p.type(U"v,kt");
    CHECK(p.ws.message() == "Select within one track: a take belongs to one track");
    p.press(Key::of(NamedKey::Escape));

    // A box over Keys's bars 1 and 2: what plays there, C4 and E4, into take 2 at their times.
    at(0);
    box();
    p.type(U"l2,kt");
    CHECK(p.ws.message() == "Copied 2 events to take 2 on Keys in A");
    CHECK(p.ws.mode() == Mode::Normal);
    CHECK(has(2, 0, 60));
    CHECK(has(2, offGrid, 64));
    CHECK(take(3) == third);
    p.type(U"u");
    CHECK(take(2).empty());

    // Chosen from the list, then . with bar 1 copies C4 to the same take.
    at(bar);
    box();
    p.type(U",kt"); // takes 2 and 3 cover E4; take 2 is first
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Copied 1 event to take 2 on Keys in A");
    CHECK(has(2, offGrid, 64));
    at(0);
    box();
    p.type(U".");
    CHECK(p.ws.message() == "Copied 1 event to take 2 on Keys in A");
    CHECK(has(2, 0, 60));

    // Across sections, from E4 in bar 2 to D4 in bar 3: refused.
    at(bar);
    box();
    p.type(U"l2,kt");
    CHECK(p.ws.message() == "Select within one section: a take belongs to one section");
    p.press(Key::of(NamedKey::Escape));

    // From take 1's lane, though take 3 plays over it: A4, into take 2.
    at(0);
    p.type(U"Kj");
    box();
    p.type(U",kt");
    CHECK(p.ws.message() == "Nothing to copy from the None lane");
    p.press(Key::of(NamedKey::Escape));
    p.type(U"j");
    REQUIRE(p.ws.arrangement().cursorTake() == 1u);
    box();
    // The selection is drawn on the lane, below None's, and moves with the cursor's lane.
    const auto laneSelection = [&]() -> std::optional<int>
    {
        for (const auto& region : p.ws.frame())
        {
            if (!lanesShow({region}, U"None"))
                continue;
            for (const auto& shape : region.under)
            {
                if (shape.role == Role::Selection)
                    return shape.rect.y;
            }
        }
        return std::nullopt;
    };
    CHECK(laneSelection() == kCell.height);
    p.type(U"j");
    CHECK(laneSelection() == 2 * kCell.height);
    p.type(U"k");
    REQUIRE(p.ws.arrangement().cursorTake() == 1u);
    p.type(U"1,kt");
    CHECK(p.ws.message() == "That's the take they're copied from");
    p.press(Key::of(NamedKey::Escape));
    box();
    p.type(U",kt"); // takes 2 and 3 cover bar 1; take 1 isn't offered
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.message() == "Copied 1 event to take 2 on Keys in A");
    CHECK(has(2, 0, 69));
    CHECK(take(3) == third);
}

TEST_CASE("the arrangement's cursor column runs through open take lanes")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bass = song.addTrack("Bass");
    const auto bar = ppqn.whole();
    REQUIRE(song.updatePart(0, keys, [&](core::TrackContent& part)
                            { part.takes = {{1, 0, 2 * bar, 1, {}, 0}, {2, 0, bar, 2, {}, 1}}; }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(140 * kCell.width, 32 * kCell.height, kCell);
    // The column's shapes on the lanes, by the row they're on, of a strength.
    const auto laneColumn = [&](std::uint8_t alpha = kCursorColumnAlpha)
    {
        std::vector<int> rows;
        for (const auto& region : p.ws.frame())
        {
            if (!lanesShow({region}, U"None"))
                continue;
            for (const auto& shape : region.under)
            {
                if (shape.role == Role::Selection && shape.alpha == alpha)
                    rows.push_back(shape.rect.y);
            }
        }
        return rows;
    };

    p.type(U"gaK");
    // None's lane and two takes' lanes, each crossed by the cursor's bar, the cursor on Keys's row.
    CHECK(laneColumn() == std::vector<int>{0, kCell.height, 2 * kCell.height});

    // On Bass, below, Keys's lanes still carry it, so the column doesn't break.
    p.ws.arrangement().setCursor({.track = bass, .tick = bar, .pitch = std::nullopt});
    CHECK(laneColumn().size() == 3);

    // A box on Bass alone leaves Keys's lanes clear.
    p.press(Key::typed(U'v', kCtrl));
    CHECK(laneColumn().empty());
    CHECK(laneColumn(255).empty());

    // A selection over both is drawn in full through the lanes, the cursor's bar only faintly
    // (decided 1 December 2026, after use).
    p.press(Key::of(NamedKey::Escape));
    p.type(U"v");
    CHECK(laneColumn(255).size() == 3);
    CHECK(laneColumn().empty());
    static_assert(kCursorColumnAlpha < 128);
}

TEST_CASE("]t and [t step through the takes over the cursor's bar or the selected time")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                // Take 1 over bars 1 and 2: C4 in each. Take 2 the same: D4.
                                // Take 3, newest, a punch over the second half of bar 1: E4.
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                first.events.insert({bar, core::Note{60, 90, beat}});
                                core::Take second{2, 0, 2 * bar, 2, {}, 1};
                                second.events.insert({0, core::Note{62, 90, beat}});
                                second.events.insert({bar, core::Note{62, 90, beat}});
                                core::Take punch{3, 2 * beat, bar, 3, {}, 2};
                                punch.events.insert({2 * beat, core::Note{64, 90, beat}});
                                part.takes = {first, second, punch};
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto heard = [&]
    {
        std::vector<std::pair<core::Tick, int>> notes;
        for (const auto& event : p.document.song().events(keys).all())
            notes.emplace_back(event.tick, std::get<core::Note>(event.data).pitch);
        return notes;
    };
    using Heard = std::vector<std::pair<core::Tick, int>>;
    const auto first = heard();
    REQUIRE(first == Heard{{0, 62}, {2 * beat, 64}, {bar, 62}});

    // Bar 1 is take 2 then the punch: as it was, then takes 1 and 2, each over all of bar 1;
    // the punch plays where it covers already, so isn't among them. Bar 2 is left alone.
    p.type(U"ga]t");
    CHECK(p.ws.message() == "Take 1 on Keys in A, bar 1 (2 of 3)");
    CHECK(heard() == Heard{{0, 60}, {bar, 62}});
    p.type(U"]t");
    CHECK(p.ws.message() == "Take 2 on Keys in A, bar 1 (3 of 3)");
    CHECK(heard() == Heard{{0, 62}, {bar, 62}});
    p.type(U"]t"); // round to how it was, the punch back
    CHECK(p.ws.message() == "As it was on Keys in A, bar 1 (1 of 3)");
    CHECK(heard() == first);
    CHECK_FALSE(p.document.canUndo());

    // Steps one after another are one undo step.
    p.type(U"2[t");
    CHECK(p.ws.message() == "Take 1 on Keys in A, bar 1 (2 of 3)");
    p.type(U"u");
    CHECK(heard() == first);
    CHECK_FALSE(p.document.canUndo());

    // Moving starts afresh: bar 2 is take 2 alone, so take 1 is the other.
    p.type(U"]t");
    p.type(U"l]t");
    CHECK(p.ws.message() == "Take 1 on Keys in A, bar 2 (1 of 2)");
    CHECK(heard() == Heard{{0, 60}, {bar, 60}});
    p.type(U"u");
    CHECK(heard() == Heard{{0, 60}, {bar, 62}});
    p.type(U"u");
    CHECK(heard() == first);

    // Over a selection: bars 1 and 2, take 1 then take 2 over both.
    p.type(U"hvl]t");
    CHECK(p.ws.message() == "Take 1 on Keys in A, bars 1–2 (2 of 3)");
    CHECK(heard() == Heard{{0, 60}, {bar, 60}});
    CHECK(p.ws.mode() == Mode::Visual);
    p.press(Key::of(NamedKey::Escape));
    p.type(U"u");
    CHECK(heard() == first);

    // From the event list too; not in a take's piano roll.
    p.type(U"gegg]t");
    CHECK(p.ws.message() == "Take 1 on Keys in A, bar 1 (2 of 3)");
    p.type(U"u");
    p.type(U"gaKjj");
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().editTarget()->take);
    p.type(U"]t");
    CHECK(p.ws.message() == "Takes are chosen in the comp, not in a take");
}

TEST_CASE("the piano roll draws a note a join retriggers as played, the rest of it dashed")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const bool meets = GENERATE(true, false);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    // In A: take 1 holds C4 across bar 2's start, where take 2, playing from there, plays C4
    // again half a beat in, or D4.
    REQUIRE(song.updatePart(
        0, keys,
        [&](core::TrackContent& part)
        {
            core::Take first{1, 0, 2 * bar, 1, {}, 0};
            first.events.insert({bar - beat, core::Note{60, 90, 2 * beat}});
            core::Take second{2, bar, 2 * bar, 2, {}, 1};
            second.events.insert(
                {bar + beat / 2,
                 core::Note{meets ? std::uint8_t{60} : std::uint8_t{62}, 90, beat}});
            part.takes = {first, second};
        }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    p.type(U"gr");
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    std::size_t dashes = 0;
    for (const auto& region : p.ws.frame())
    {
        for (const auto& shape : region.under)
        {
            if ((shape.role == Role::Note || shape.role == Role::NoteSelected) &&
                shape.alpha == 160)
                ++dashes;
        }
    }
    CHECK((dashes > 0) == meets);
    // Stored as it was.
    CHECK(std::get<core::Note>(p.document.song().events(keys)[0].data).duration == 2 * beat);
}

TEST_CASE("the piano roll draws a tied note to where it's held, and a note not played dashed")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    // Take 1 holds C4 across bar 2's start, where take 2 plays C4 again half a beat in, to a
    // beat and a half after the join.
    const auto drawn = [&](core::JoinRule rule)
    {
        auto changed = song;
        REQUIRE(changed.updatePart(
            0, keys,
            [&](core::TrackContent& part)
            {
                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                first.events.insert({bar - beat, core::Note{60, 90, 2 * beat}});
                core::Take second{2, bar, 2 * bar, 2, {}, 1};
                second.events.insert({bar + beat / 2, core::Note{60, 90, beat}});
                part.takes = {first, second};
                if (rule != core::JoinRule::Retrigger)
                {
                    part.joins = {{bar, 1, 2, {core::JoinStream::Kind::Note, 60}, rule}};
                }
            }));
        TakeWorkspace p{std::move(changed)};
        p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
        p.type(U"gr");
        REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
        // The right edge of the notes' bodies, and how many dashes.
        int right = 0;
        std::size_t dashes = 0;
        for (const auto& region : p.ws.frame())
        {
            for (const auto& shape : region.under)
            {
                if (shape.role != Role::Note && shape.role != Role::NoteSelected)
                {
                    continue;
                }
                if (shape.alpha == 160)
                {
                    ++dashes;
                }
                else if (shape.alpha > 90)
                {
                    right = std::max(right, shape.rect.x + shape.rect.width);
                }
            }
        }
        return std::pair{right, dashes};
    };
    const auto [retriggered, retriggerDashes] = drawn(core::JoinRule::Retrigger);
    const auto [tied, tieDashes] = drawn(core::JoinRule::Tie);
    const auto [kept, keptDashes] = drawn(core::JoinRule::KeepOutgoing);
    // Retriggered, take 2's note ends furthest, the rest of take 1's dashed; tied, take 1's runs
    // as far, take 2's not played; kept, take 1's to its own end, take 2's not played.
    CHECK(tied == retriggered);
    CHECK(kept < tied);
    CHECK(retriggerDashes > 0);
    CHECK(tieDashes > 0);
    CHECK(keptDashes > 0);
}

TEST_CASE("the pedal lane shows the pedalling as a join between takes plays it")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    // Take 1's press held across the join lifted by its own release there, or take 2's press
    // from before the join added at it.
    const bool added = GENERATE(false, true);
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    const auto pedal = [](core::Tick tick, int value)
    { return core::Event{tick, core::ControlChange{64, static_cast<std::uint8_t>(value)}}; };
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                core::Take second{2, 0, 2 * bar, 2, {}, 1};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                if (added)
                                {
                                    second.events.insert(pedal(beat, 127));
                                    second.events.insert(pedal(bar + beat, 0));
                                }
                                else
                                {
                                    first.events.insert(pedal(bar - beat, 127));
                                    first.events.insert(pedal(bar + beat, 0));
                                }
                                part.takes = {first, second};
                                core::assignTake(part, {0, bar, 1});
                            }));
    TakeWorkspace p{std::move(song)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    p.type(U"gr:lane cc64");
    p.press(Key::of(NamedKey::Enter));
    std::size_t dashes = 0;
    std::size_t outlines = 0;
    for (const auto& region : p.ws.frame())
    {
        for (const auto& shape : region.under)
        {
            dashes += shape.role == Role::Note && shape.alpha == 160 ? 1 : 0;
            outlines += shape.role == Role::Note && shape.alpha == 200 ? 1 : 0;
        }
    }
    // Lifted: dashed from the release to where the comp as stored lifts it, the section's end.
    CHECK((dashes > 0) == !added);
    // Added: its four sides.
    CHECK(outlines == (added ? 4U : 0U));
}

namespace
{

// Keys in A, with take 1 over bars 1 and 2 and take 2, newer, over bar 2, take 1 chosen from
// bar 2's third beat: joins into take 2 at bar 2 and back to take 1 two beats later.
core::Song joinsSong(core::Ppqn ppqn)
{
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                core::Take first{1, 0, 2 * bar, 1, {}, 0};
                                first.events.insert({0, core::Note{60, 90, beat}});
                                core::Take second{2, bar, 2 * bar, 2, {}, 1};
                                second.events.insert({bar, core::Note{62, 90, beat}});
                                part.takes = {first, second};
                                core::assignTake(part, {bar + 2 * beat, 2 * bar, 1});
                            }));
    return song;
}

} // namespace

TEST_CASE("]j and [j go to the joins between takes on the cursor's track")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    TakeWorkspace p{joinsSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    SECTION("in the piano roll, to the join's time")
    {
        p.type(U"gr");
        REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
        p.type(U"]j");
        CHECK(p.ws.pianoRoll().time() == bar);
        p.type(U"]j");
        CHECK(p.ws.pianoRoll().time() == bar + 2 * beat);
        // No further join: it stays.
        p.type(U"]j");
        CHECK(p.ws.pianoRoll().time() == bar + 2 * beat);
        p.type(U"[j");
        CHECK(p.ws.pianoRoll().time() == bar);
        // A count goes that many, and '' goes back, a join being a jump.
        p.type(U"gg2]j");
        CHECK(p.ws.pianoRoll().time() == bar + 2 * beat);
        p.type(U"''");
        CHECK(p.ws.pianoRoll().time() == 0);
    }
    SECTION("in the arrangement, to the join's bar")
    {
        p.type(U"ga]j");
        CHECK(p.ws.arrangement().cursor().tick >= bar);
        CHECK(p.ws.arrangement().cursor().tick < 2 * bar);
        // Back from the song's last bar to the join before, in bar 2 too.
        p.type(U"G");
        REQUIRE(p.ws.arrangement().cursor().tick >= 2 * bar);
        p.type(U"[j");
        CHECK(p.ws.arrangement().cursor().tick >= bar);
        CHECK(p.ws.arrangement().cursor().tick < 2 * bar);
    }
}

TEST_CASE("the piano roll draws each join down through the notes, in the incoming take's colour")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    TakeWorkspace p{joinsSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    p.type(U"gr");
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    // A line into take 2, in its colour, and back into take 1, in its; each through the notes
    // and the lane.
    std::size_t intoSecond = 0;
    std::size_t intoFirst = 0;
    for (const auto& region : p.ws.frame())
    {
        for (const auto& shape : region.under)
        {
            if (shape.alpha == 200 && shape.rect.width <= 2)
            {
                intoSecond += shape.role == Role::Take2 ? 1 : 0;
                intoFirst += shape.role == Role::Take1 ? 1 : 0;
            }
        }
    }
    CHECK(intoSecond == 2);
    CHECK(intoFirst == 2);
}

TEST_CASE("a join where a rule is chosen is marked on its track in the arrangement")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    TakeWorkspace p{joinsSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto marks = [&]
    {
        std::size_t found = 0;
        for (const auto& region : p.ws.frame())
        {
            for (const auto& shape : region.over)
            {
                found += shape.role == Role::Accent && shape.rect.height == shape.rect.width &&
                                 shape.rect.width < kCell.height / 2
                             ? 1
                             : 0;
            }
        }
        return found;
    };
    p.type(U"ga");
    REQUIRE(p.ws.shown() == ViewKind::Arrangement);
    CHECK(marks() == 0);
    // Nothing sets a choice from the keys yet: made away from the arrangement, which sees it
    // when shown again.
    p.type(U"ge");
    const auto keys = p.document.song().tracks().front()->id();
    p.document.edit("Choose", {},
                    [&](core::Song& song)
                    {
                        song.updatePart(0, keys,
                                        [&](core::TrackContent& part)
                                        {
                                            core::chooseJoinRule(
                                                part, core::Join{ppqn.whole(), 1, 2},
                                                {core::JoinStream::Kind::PitchBend, 0},
                                                core::JoinRule::Carry);
                                        });
                    });
    p.type(U"ga");
    CHECK(marks() == 1);
}

namespace
{

// joinsSong with a C4 in take 1 held across the join into take 2 at bar 2, which plays C4
// again a beat into the bar: something to choose there.
core::Song overlapSong(core::Ppqn ppqn)
{
    auto song = joinsSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    REQUIRE(song.updatePart(0, keys,
                            [&](core::TrackContent& part)
                            {
                                part.takes[0].events.insert(
                                    {bar - beat, core::Note{60, 90, beat * 3}});
                                part.takes[1].events.insert({bar + beat, core::Note{60, 90, beat}});
                            }));
    return song;
}

// The style of the run of text containing some, wherever it is in the frame (below).
std::optional<Style> drawn(const Frame& frame, std::u32string_view text);

} // namespace

TEST_CASE("the join inspector opens from the arrangement in the piano roll, heard as rules change")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    TakeWorkspace p{overlapSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto keys = p.document.song().tracks().front()->id();
    const auto joins = [&] { return p.document.underlying().sections()[0]->content(keys)->joins; };
    p.type(U"gal"); // bar 2 of Keys, the join at its start
    REQUIRE(p.ws.shown() == ViewKind::Arrangement);
    p.type(U",kj");
    REQUIRE(p.ws.shown() == ViewKind::PianoRoll);
    const auto* inspector = p.ws.pianoRoll().joinInspector();
    REQUIRE(inspector != nullptr);
    CHECK(inspector->place().join == core::Join{bar, 1, 2});
    // At the join, on the overlapping note's pitch.
    CHECK(p.ws.pianoRoll().time() == bar);
    CHECK(p.ws.pianoRoll().cursor().pitch == 60);
    CHECK(p.ws.pianoRoll().typingHint() == std::string{PianoRollView::kJoinInspectorHint});
    // l steps the rule to Tie, heard at once but not yet kept.
    p.type(U"l");
    CHECK(inspector->focused()->rule == core::JoinRule::Tie);
    CHECK(p.document.hasPreview());
    CHECK(joins().empty());
    // A rule that isn't there is refused.
    p.type(U"4");
    CHECK(p.ws.message() == "C4 overlap has 3 choices");
    // Escape leaves the song as it was.
    p.press(Key::of(NamedKey::Escape));
    CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    CHECK_FALSE(p.ws.pianoRoll().typing());
    CHECK(p.ws.message() == "Join inspector cancelled");
    CHECK_FALSE(p.document.hasPreview());
    CHECK_FALSE(p.document.canUndo());
    CHECK(joins().empty());
}

TEST_CASE("the join inspector's rules are kept with Ctrl-Enter or its Keep button, and undone")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    TakeWorkspace p{overlapSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    const auto keys = p.document.song().tracks().front()->id();
    const auto joins = [&] { return p.document.underlying().sections()[0]->content(keys)->joins; };
    p.type(U"gr");
    // From later in the bar, the join at its start.
    p.ws.pianoRoll().setCursor({.track = keys, .tick = bar + ppqn.quarter() / 2, .pitch = 48});
    SECTION("Ctrl-Enter")
    {
        p.type(U",kj2");
        p.press(Key::of(NamedKey::Enter, kCtrl));
    }
    SECTION("Tab to Keep, then Enter")
    {
        p.type(U",kj2");
        p.press(Key::of(NamedKey::Tab));
        p.press(Key::of(NamedKey::Enter));
    }
    CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    CHECK(p.ws.message() == "Rules kept at the join at 2:1 on Keys in A");
    REQUIRE(joins().size() == 1);
    CHECK(joins().front().rule == core::JoinRule::Tie);
    p.type(U"u");
    CHECK(joins().empty());
}

TEST_CASE("the join inspector's Cancel button, and Enter on an item, keep nothing")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    TakeWorkspace p{overlapSong(ppqn)};
    p.ws.resize(112 * kCell.width, 28 * kCell.height, kCell);
    p.type(U"gal,kjl");
    // Enter on the item: the rule's already chosen, and the inspector stays.
    p.press(Key::of(NamedKey::Enter));
    REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
    p.press(Key::of(NamedKey::Tab));
    p.press(Key::of(NamedKey::Tab));
    CHECK(p.ws.pianoRoll().joinInspector()->button() == JoinInspector::Button::Cancel);
    p.press(Key::of(NamedKey::Enter));
    CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    CHECK_FALSE(p.document.canUndo());
}

TEST_CASE("the join inspector is refused where there's no join, and opens with nothing to choose")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    SECTION("no join in the bar")
    {
        TakeWorkspace p{overlapSong(ppqn)};
        p.type(U"gr,kj");
        CHECK(p.ws.message() == "No join in this bar: ]j goes to the next");
        CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    }
    SECTION("a join with nothing to choose")
    {
        TakeWorkspace p{joinsSong(ppqn)};
        p.type(U"gal,kj");
        REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
        CHECK(p.ws.pianoRoll().joinInspector()->items().empty());
        CHECK(drawn(p.ws.frame(), U"Nothing to choose: no overlaps or changed values"));
        CHECK(drawn(p.ws.frame(), U"[ Keep ]"));
    }
    SECTION("a take's own piano roll")
    {
        TakeWorkspace p{overlapSong(ppqn)};
        p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
        p.type(U"ga,kvjj");
        p.press(Key::of(NamedKey::Enter));
        REQUIRE(p.ws.pianoRoll().editTarget()->take);
        p.type(U",kj");
        CHECK(p.ws.message() == "Joins are in the comp: Backspace to leave the take");
        CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    }
    SECTION("the event list")
    {
        TakeWorkspace p{overlapSong(ppqn)};
        p.type(U"ge");
        p.ws.run("join-inspect", 0);
        CHECK(p.ws.shown() == ViewKind::EventList);
        CHECK(p.ws.pianoRoll().joinInspector() == nullptr);
    }
}

namespace
{

// The join trial song, a case of each rule on a track of its own.
core::Song trialSong()
{
    auto read = core::readSongFile(std::string{MODAL_FIXTURE_DIR} + "/joins.modal");
    REQUIRE(read.song);
    return std::move(*read.song);
}

// The text drawn in the frame that reads so, and its style.
std::optional<Style> drawn(const Frame& frame, std::u32string_view text)
{
    for (const auto& region : frame)
    {
        for (const auto& run : region.text)
        {
            if (contains(run.text, text))
                return run.style;
        }
    }
    return std::nullopt;
}

} // namespace

TEST_CASE("the join inspector labels what its rule doesn't play on the notes")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gagg]j,kj"); // the Retrigger track's G4s
    REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
    CHECK(drawn(p.ws.frame(), U"Take 1 G4, released early"));
    p.type(U"l");
    CHECK_FALSE(drawn(p.ws.frame(), U"released early"));
    CHECK(drawn(p.ws.frame(), U"Take 2 G4, tied over"));
    p.type(U"l");
    CHECK(drawn(p.ws.frame(), U"Take 2 G4, skipped"));
    p.press(Key::of(NamedKey::Escape));
    CHECK_FALSE(drawn(p.ws.frame(), U"Take 2 G4"));
}

TEST_CASE("the join inspector labels a pedal's lane where the join lifts or adds a press")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto inspect = [&](std::u32string_view track)
    {
        p.type(U"gagg");
        p.type(track);
        p.type(U"gr:lane cc64");
        p.press(Key::of(NamedKey::Enter));
        p.type(U"]j,kj");
        REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
    };
    SECTION("lifted: take 1's own release, after the join")
    {
        inspect(U"j");
        CHECK(drawn(p.ws.frame(), U"Sustain lifted at 3:3"));
        // Incoming only lifts it at the join.
        p.type(U"3");
        CHECK(drawn(p.ws.frame(), U"Sustain lifted at 3:1"));
    }
    SECTION("added: take 2's press from before the join")
    {
        inspect(U"jjj");
        CHECK(drawn(p.ws.frame(), U"Sustain held by the join"));
    }
}

TEST_CASE("the join inspector labels a controller's values at the join, and the program's")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    p.type(U"gaggjjjjgr:lane cc7");
    p.press(Key::of(NamedKey::Enter));
    p.type(U"]j,kj");
    REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
    // CC 7 carried, the default, lit; the others dim.
    const auto carried = drawn(p.ws.frame(), U"100 carried");
    REQUIRE(carried);
    CHECK(carried->foreground == Role::Accent);
    const auto entry = drawn(p.ws.frame(), U"60 at Take 2 entry");
    REQUIRE(entry);
    CHECK(entry->foreground == Role::Dim);
    CHECK(drawn(p.ws.frame(), U"80 first Take 2 event"));
    p.type(U"l");
    CHECK(drawn(p.ws.frame(), U"60 at Take 2 entry")->foreground == Role::Accent);
    // The program, in the ruler, as its rule makes it: carried, in brackets and dim, as the
    // join sends none; next, lit, and take 2's own at 3:3 dim, as it's moved to the join.
    p.type(U"j");
    CHECK_FALSE(drawn(p.ws.frame(), U"100 carried"));
    const auto kept = drawn(p.ws.frame(), U"(5 carried)");
    REQUIRE(kept);
    CHECK(kept->foreground == Role::Dim);
    // Take 2's own program at 3:3, by its label alone.
    const auto own = [&]() -> std::optional<Role>
    {
        for (const auto& region : p.ws.frame())
        {
            for (const auto& run : region.text)
            {
                if (run.text == U"14")
                    return run.style.foreground;
            }
        }
        return std::nullopt;
    };
    CHECK(own() == Role::EventSign);
    p.type(U"3");
    const auto next = drawn(p.ws.frame(), U"14 next");
    REQUIRE(next);
    CHECK(next->foreground == Role::Accent);
    CHECK_FALSE(drawn(p.ws.frame(), U"(14 next)"));
    CHECK(own() == Role::Dim);
}

TEST_CASE("the join inspector shows a focused controller's lane for the view alone")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto values = p.document.song().tracks()[4]->id();
    const auto trackLane = [&] { return p.document.song().track(values)->lane; };
    p.type(U"gaggjjjj]j,kj");
    REQUIRE(p.ws.pianoRoll().joinInspector() != nullptr);
    // CC 7's lane, labelled, though the track's lane is velocity still, and nothing to undo.
    CHECK(p.ws.pianoRoll().lane() == core::Lane{core::Lane::Kind::Controller, 7});
    CHECK(drawn(p.ws.frame(), U"100 carried"));
    CHECK(trackLane() == core::Lane{});
    CHECK_FALSE(p.document.canUndo());
    // The program has no lane: the track's shows again.
    p.type(U"j");
    CHECK(p.ws.pianoRoll().lane() == core::Lane{});
    p.type(U"k");
    CHECK(p.ws.pianoRoll().lane() == core::Lane{core::Lane::Kind::Controller, 7});
    // Leaving, by Keep or Cancel, shows the track's lane again.
    SECTION("cancelled")
    {
        p.press(Key::of(NamedKey::Escape));
    }
    SECTION("kept")
    {
        p.type(U"l");
        p.press(Key::of(NamedKey::Enter, kCtrl));
        REQUIRE(p.document.canUndo());
    }
    CHECK(p.ws.pianoRoll().lane() == core::Lane{});
    CHECK(trackLane() == core::Lane{});
}

TEST_CASE("a join the cursor stands on is shown in the inspector, and e or Enter changes it")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto bend = p.document.song().tracks()[2]->id();
    const auto at = 2 * p.document.song().ppqn().whole(); // 3:1, where take 2's C4 starts
    p.type(U"gaggjjgr");
    auto& roll = p.ws.pianoRoll();
    roll.setCursor({.track = bend, .tick = at, .pitch = 62});
    REQUIRE(roll.currentJoin());
    CHECK(roll.currentJoin()->join.at == at);
    // Shown, not being edited: no Keep or Cancel, and the status line says how.
    CHECK(drawn(p.ws.frame(), U"Take join"));
    CHECK(drawn(p.ws.frame(), U"Pitch bend"));
    CHECK(drawn(p.ws.frame(), U"A take join: e or Enter changes it"));
    CHECK_FALSE(drawn(p.ws.frame(), U"[ Keep ]"));
    CHECK(roll.joinInspector() == nullptr);
    SECTION("e opens it")
    {
        p.type(U"e");
        REQUIRE(roll.joinInspector() != nullptr);
        CHECK(drawn(p.ws.frame(), U"[ Keep ]"));
    }
    SECTION("Enter opens it")
    {
        p.press(Key::of(NamedKey::Enter));
        CHECK(roll.joinInspector() != nullptr);
    }
    SECTION("on a note starting at the join, the note is current")
    {
        roll.setCursor({.track = bend, .tick = at, .pitch = 60});
        CHECK_FALSE(roll.currentJoin());
        CHECK_FALSE(drawn(p.ws.frame(), U"Take join"));
        p.press(Key::of(NamedKey::Enter));
        CHECK(roll.joinInspector() == nullptr);
        CHECK(p.ws.message() == "Enter edits a join the cursor is on: ]j goes to the next");
    }
    SECTION("a step off it, it isn't")
    {
        p.type(U"l");
        CHECK_FALSE(roll.currentJoin());
        CHECK_FALSE(drawn(p.ws.frame(), U"Take join"));
    }
    SECTION("in a lane, off an event, Enter opens it too")
    {
        p.type(U"gl:lane bend");
        p.press(Key::of(NamedKey::Enter));
        REQUIRE(roll.currentJoin());
        p.press(Key::of(NamedKey::Enter));
        CHECK(roll.joinInspector() != nullptr);
    }
}

TEST_CASE("the join inspector moves its join a grid step or a nudge, kept or cancelled with it")
{
    TakeWorkspace p{trialSong()};
    p.ws.resize(112 * kCell.width, 32 * kCell.height, kCell);
    const auto& song = [&]() -> const core::Song& { return p.document.song(); };
    const auto retrigger = song().tracks()[0]->id();
    const auto bar = song().ppqn().whole();
    const auto eighth = song().ppqn().quarter() / 2;
    const auto joins = [&] { return core::partJoins(*song().sections()[0]->content(retrigger)); };
    p.type(U"gagg]j,kj"); // the Retrigger track's join at 3:1, take 2 starting at 2:1
    auto& roll = p.ws.pianoRoll();
    REQUIRE(roll.joinInspector() != nullptr);
    const auto alt = [&](char32_t key) { p.press(Key::typed(key, kAlt)); };
    alt(U'h');
    // Moved in the inspector and heard, with the cursor; the song as it was until it's kept.
    CHECK(roll.joinInspector()->place().join.at == 2 * bar - eighth);
    CHECK(roll.cursor().tick == 2 * bar - eighth);
    CHECK(drawn(p.ws.frame(), U"Take join · 2:4:480"));
    CHECK(core::partJoins(*p.document.underlying().sections()[0]->content(retrigger)) ==
          std::vector<core::Join>{{2 * bar, 1, 2}});
    CHECK(joins() == std::vector<core::Join>{{2 * bar - eighth, 1, 2}});
    SECTION("Escape puts it back, the cursor on it")
    {
        p.press(Key::of(NamedKey::Escape));
        CHECK(joins() == std::vector<core::Join>{{2 * bar, 1, 2}});
        CHECK(roll.cursor().tick == 2 * bar);
        CHECK_FALSE(p.document.canUndo());
    }
    SECTION("Ctrl-Enter keeps the move and a rule as one step")
    {
        p.type(U"l");
        p.press(Key::of(NamedKey::Enter, kCtrl));
        CHECK(joins() == std::vector<core::Join>{{2 * bar - eighth, 1, 2}});
        CHECK(p.ws.message() == "Join moved from 3:1 to 2:4:480 on Retrigger in Verse");
        const auto& part = *song().sections()[0]->content(retrigger);
        REQUIRE(part.joins.size() == 1);
        CHECK(part.joins[0].at == 2 * bar - eighth);
        p.type(U"u");
        CHECK(joins() == std::vector<core::Join>{{2 * bar, 1, 2}});
        CHECK(song().sections()[0]->content(retrigger)->joins.empty());
    }
    SECTION("later, and a nudge")
    {
        alt(U'l');
        alt(U'l');
        CHECK(roll.joinInspector()->place().join.at == 2 * bar + eighth);
        p.press(Key::typed(U'l', kAlt | kShift));
        CHECK(roll.joinInspector()->place().join.at > 2 * bar + eighth);
        CHECK(roll.joinInspector()->place().join.at < 2 * bar + 2 * eighth);
    }
    SECTION("to take 2's start, then refused there")
    {
        for (int i = 1; i < 8; ++i)
            alt(U'h');
        CHECK(roll.joinInspector()->place().join.at == bar);
        alt(U'h');
        CHECK(p.ws.message() == "Take 2 starts at 2:1:000");
        CHECK(roll.joinInspector()->place().join.at == bar);
    }
}

namespace
{

// Keys with a note at the start of each of bars 1 to 4, and Bass in bars 1 and 3; the song's
// sections are A (bars 1 and 2), B (3 to 5) and C.
core::Song putSong(core::Ppqn ppqn)
{
    auto song = punchSong(ppqn);
    const auto keys = song.tracks().front()->id();
    const auto bass = song.addTrack("Bass");
    const auto bar = ppqn.whole();
    const auto beat = ppqn.quarter();
    song.updateEvents(keys,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{60, 90, beat}});
                          events.insert({bar, core::Note{62, 90, beat}});
                          events.insert({2 * bar, core::Note{64, 90, beat}});
                          events.insert({3 * bar, core::Note{65, 90, beat}});
                      });
    song.updateEvents(bass,
                      [&](core::EventList& events)
                      {
                          events.insert({0, core::Note{36, 90, beat}});
                          events.insert({2 * bar, core::Note{40, 90, beat}});
                      });
    return song;
}

std::vector<std::uint8_t> pitchesIn(const core::Song& song, core::TrackId id, core::Tick from,
                                    core::Tick to)
{
    std::vector<std::uint8_t> pitches;
    for (const auto& event : song.events(id).startingIn(from, to))
    {
        if (const auto* note = std::get_if<core::Note>(&event.data))
            pitches.push_back(note->pitch);
    }
    return pitches;
}

} // namespace

TEST_CASE("put as a take puts the register as a new take on each track, chosen over its time")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    TakeWorkspace p{putSong(ppqn)};
    const auto keys = p.document.song().tracks()[0]->id();
    const auto bass = p.document.song().tracks()[1]->id();
    p.type(U"ga");

    SECTION("nothing to put")
    {
        p.type(U",kp");
        CHECK(p.ws.message() == "Nothing yanked or deleted to put");
    }
    SECTION("two tracks' bar, over bar 3: what was there kept as an alternative")
    {
        p.type(U"yj");
        p.type(U"2l");
        const auto first = p.document.song().nextTakeId();
        p.type(U",kp");
        CHECK(p.ws.message() == "Put 2 events as takes " + std::to_string(first) + "–" +
                                    std::to_string(first + 1) + " on 2 tracks, bar 3");
        const auto& song = p.document.song();
        CHECK(pitchesIn(song, keys, 2 * bar, 3 * bar) == std::vector<std::uint8_t>{60});
        CHECK(pitchesIn(song, bass, 2 * bar, 3 * bar) == std::vector<std::uint8_t>{36});
        CHECK(pitchesIn(song, keys, 3 * bar, 4 * bar) == std::vector<std::uint8_t>{65});
        const auto* part = song.sections()[1]->content(keys);
        REQUIRE(part != nullptr);
        CHECK(part->take(first) != nullptr);
        CHECK(part->takes.size() >= 2);
        CHECK(core::partJoins(*part).size() == 1); // at its end; its start is the section's
        p.type(U"u");
        CHECK(p.ws.message() == "Undid: Put as a take");
        CHECK(pitchesIn(p.document.song(), keys, 2 * bar, 3 * bar) ==
              std::vector<std::uint8_t>{64});
    }
    SECTION("across a section's start, a piece in each section with one number; a rest too")
    {
        p.type(U"vly"); // bars 1 and 2 of both tracks, the cursor left on bar 2
        REQUIRE(p.ws.registerArea().span == 2 * bar);
        const auto made = p.document.song().nextTakeId();
        p.type(U",kp");
        CHECK(p.ws.message() == "Put 3 events as takes " + std::to_string(made) + "–" +
                                    std::to_string(made + 1) + " on 2 tracks, bars 2–3");
        const auto& song = p.document.song();
        CHECK(pitchesIn(song, keys, 0, 4 * bar) == std::vector<std::uint8_t>{60, 60, 62, 65});
        // Bass's bar 2 was empty, so its bar 3 is silent now.
        CHECK(pitchesIn(song, bass, 0, 4 * bar) == std::vector<std::uint8_t>{36, 36});
        CHECK(song.sections()[0]->content(keys)->take(made) != nullptr);
        CHECK(song.sections()[1]->content(keys)->take(made) != nullptr);
    }
}

TEST_CASE("put as a take on the demo song, from each track")
{
    // It had read the tracks' names from the song the edit replaced (found on trial).
    for (const auto* keys : {U"yyll", U"yjll"})
    {
        TakeWorkspace p{demoSong()};
        p.type(U"ga");
        p.type(keys);
        p.type(U",kp");
        CHECK(p.ws.message().starts_with("Put "));
    }
}

TEST_CASE("bake comp to track writes what a track plays to a new track, or over another's")
{
    const auto ppqn = GENERATE(core::kPpqn, core::Ppqn{96});
    const auto bar = ppqn.whole();
    TakeWorkspace p{putSong(ppqn)};
    const auto keys = p.document.song().tracks()[0]->id();
    const auto bass = p.document.song().tracks()[1]->id();
    p.type(U"ga");

    SECTION("to a new track below, muting this one, as one step")
    {
        const auto played = p.document.song().performedEvents(keys);
        p.type(U",kB");
        p.press(Key::of(NamedKey::Enter));
        const auto& song = p.document.song();
        const auto message = p.ws.message();
        CHECK(message.starts_with("Baked the comp of Keys to Keys comp, bars 1–"));
        CHECK(message.ends_with("; Keys muted"));
        REQUIRE(song.tracks().size() == 3);
        const auto& made = *song.tracks()[1];
        CHECK(made.name == "Keys comp");
        CHECK_FALSE(made.mute);
        CHECK(song.track(keys)->mute);
        CHECK(song.performedEvents(made.id()) == played);
        CHECK(song.tracks()[2]->id() == bass);
        p.type(U"u");
        CHECK(p.ws.message() == "Undid: Bake comp to track");
        CHECK(p.document.song().tracks().size() == 2);
        CHECK_FALSE(p.document.song().track(keys)->mute);
    }
    SECTION("over the selection's time on another track, replacing what it had there")
    {
        p.type(U"vl,kB");
        p.press(Key::of(NamedKey::Down));
        p.press(Key::of(NamedKey::Enter));
        CHECK(p.ws.message() ==
              "Baked the comp of Keys to Bass, bars 1–2, replacing what it had there");
        CHECK(p.ws.mode() == Mode::Normal);
        const auto& song = p.document.song();
        CHECK(pitchesIn(song, bass, 0, 2 * bar) == std::vector<std::uint8_t>{60, 62});
        CHECK(pitchesIn(song, bass, 2 * bar, 4 * bar) == std::vector<std::uint8_t>{40});
        CHECK_FALSE(song.track(keys)->mute);
        CHECK(song.tracks().size() == 2);
    }
    SECTION("Escape leaves it; nothing playing is refused")
    {
        const auto before = p.document.song().performedEvents(bass);
        p.type(U",kB");
        p.press(Key::of(NamedKey::Escape));
        CHECK(p.document.song().tracks().size() == 2);
        CHECK(p.document.song().performedEvents(bass) == before);
        p.type(U"jlv,kB");
        CHECK(p.ws.message() == "Nothing plays on Bass there to bake");
    }
}
