// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/pedalling.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/track_chords.hpp>
#include <modal/core/transforms.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <iostream>
#include <iterator>
#include <numeric>
#include <vector>

using namespace modal::core;
using namespace std::chrono_literals;

namespace
{

// Eight bars of 4/4, notes a sixty-fourth apart counting as struck together.
struct Fixture
{
    Ppqn ppqn;
    Tick q = ppqn.quarter();
    MeterMap meter{ppqn};
    std::vector<Tick> sections{0, 32 * q};
    EventList events{};
    std::vector<ChordObject> objects{};

    void note(Tick tick, int pitch, Tick length)
    {
        events.insert({tick, Note{static_cast<std::uint8_t>(pitch), 100, length}});
    }
    void chord(Tick tick, std::initializer_list<int> pitches, Tick length)
    {
        for (const auto pitch : pitches)
        {
            note(tick, pitch, length);
        }
    }
    std::vector<Tick> changes(Tick from, Tick to) const
    {
        return harmonyChanges({.events = events,
                               .objects = objects,
                               .meter = meter,
                               .grid = q / 4,
                               .sections = sections},
                              from, to,
                              [&](Tick first, Tick tick) { return tick - first <= q / 16; });
    }
};

using Ticks = std::vector<Tick>;

} // namespace

TEST_CASE("the harmony doesn't change for a chord struck again or a tune over it")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 2 * q); // C, struck twice under a tune
    f.chord(2 * q, {48, 52, 55}, 2 * q);
    f.note(q, 76, q);
    f.note(3 * q, 79, q);
    f.chord(4 * q, {48, 53, 57}, 4 * q); // F/C
    CHECK(f.changes(0, 8 * q) == Ticks{0, 4 * q});
}

TEST_CASE("a change of harmony is where its chord is played, not its grid line")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 4 * q);
    f.chord(4 * q - q / 16, {53, 57, 60}, 4 * q);
    CHECK(f.changes(0, 8 * q) == Ticks{0, 4 * q - q / 16});
}

TEST_CASE("changes of harmony take a chord still sounding as they start, and chord objects")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 4 * q);
    ChordObject object;
    object.start = 4 * q;
    object.length = 4 * q;
    object.chord = *parseChord("F");
    f.objects.push_back(object);
    CHECK(f.changes(2 * q, 8 * q) == Ticks{0, 4 * q});
    CHECK(f.changes(4 * q, 8 * q) == Ticks{4 * q}); // the C has ended
    f.objects.front().muted = true;
    CHECK(f.changes(4 * q, 8 * q).empty());
}

TEST_CASE("changes of harmony are the same whatever the sustain already there")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, q);
    f.chord(4 * q, {53, 57, 60}, q);
    const auto without = f.changes(0, 8 * q);
    CHECK(without == Ticks{0, 4 * q});
    f.events.insert({0, ControlChange{64, 127}});
    CHECK(f.changes(0, 8 * q) == without);
}

// Compares the changes re-pedalling follows, the harmony's or everything struck, with the
// pedalling played on each track of a MIDI file: MODAL_PEDAL_FILE names it. A pedal change played,
// a lift with a press soon after, matches a change it comes from MODAL_PEDAL_FROM to MODAL_PEDAL_TO
// milliseconds after (-250 to 50 unless given).
TEST_CASE("a MIDI file's pedalling as played beside what re-pedalling follows", "[.pedalling]")
{
    const char* file = std::getenv("MODAL_PEDAL_FILE");
    REQUIRE(file != nullptr);
    const auto window = [](const char* name, int otherwise)
    {
        const char* given = std::getenv(name);
        return std::chrono::milliseconds{given != nullptr ? std::atoi(given) : otherwise};
    };
    const auto earliest = window("MODAL_PEDAL_FROM", -250);
    const auto latest = window("MODAL_PEDAL_TO", 50);
    const auto imported = importSmfFile(file);
    REQUIRE(imported.song);
    const auto& song = *imported.song;
    const auto& tempo = song.tempo();
    std::vector<Tick> sections;
    for (std::size_t s = 0; s <= song.sections().size(); ++s)
    {
        sections.push_back(song.sectionStart(s));
    }
    for (const auto& track : song.tracks())
    {
        const auto& events = song.events(track->id());
        if (track->channel == 10 || events.empty())
        {
            continue;
        }
        const auto regions = pedalRegions(events, kSustain, song.end());
        const auto notes = std::ranges::count_if(events.all(), &Event::isNote);
        if (notes == 0)
        {
            continue;
        }
        const auto together = [&](Tick first, Tick tick)
        { return tempo.toTime(tick) - tempo.toTime(first) <= 30ms; };
        const auto harmony = [&]
        {
            return harmonyChanges({.events = events,
                                   .objects = {},
                                   .meter = song.meter(track->id()),
                                   .grid = track->grid.toTicks(song.ppqn()),
                                   .sections = sections},
                                  0, song.end(), together);
        };
        const auto struck = [&]
        {
            std::vector<std::size_t> every(events.size());
            std::iota(every.begin(), every.end(), std::size_t{0});
            std::vector<Tick> starts;
            for (const auto& chord : chordsOf(events, every, together))
            {
                starts.push_back(chordStart(events, chord));
            }
            return starts;
        };
        std::cout << "\n== " << track->name << ": " << notes << " notes, pedal down "
                  << regions.size() << " times\n";
        // Where the pedal was changed: pressed again within a second of its lift.
        std::vector<Tick> changed;
        for (std::size_t i = 1; i < regions.size(); ++i)
        {
            if (tempo.toTime(regions[i].start) - tempo.toTime(regions[i - 1].end) <= 1s)
            {
                changed.push_back(regions[i - 1].end);
            }
        }
        for (const bool byHarmony : {true, false})
        {
            const auto began = std::chrono::steady_clock::now();
            const auto changes = byHarmony ? harmony() : struck();
            const std::chrono::duration<double, std::milli> took =
                std::chrono::steady_clock::now() - began;
            // Whether the pedal lifted at a time goes with a change, a player often lifting before
            // the chord is struck, or just after.
            const auto isNear = [&](std::chrono::nanoseconds lifted, Tick change)
            {
                const auto after = lifted - tempo.toTime(change);
                return after >= earliest && after <= latest;
            };
            // How many would match by luck: the same lifts, moved by a few odd amounts of time,
            // so that only their timing against the chords is lost.
            constexpr int kMoves = 20;
            double lucky = 0;
            for (int move = 1; move <= kMoves; ++move)
            {
                const auto by = std::chrono::milliseconds{3000 + 370 * move};
                lucky +=
                    static_cast<double>(std::ranges::count_if(
                        changed,
                        [&](Tick at)
                        {
                            return std::ranges::any_of(
                                changes, [&](Tick c) { return isNear(tempo.toTime(at) + by, c); });
                        })) /
                    kMoves;
            }
            const auto matched = std::ranges::count_if(
                changed,
                [&](Tick at)
                {
                    return std::ranges::any_of(changes,
                                               [&](Tick c) { return isNear(tempo.toTime(at), c); });
                });
            // Changes while the pedal was in use there: held down through, or changed with it.
            std::size_t during = 0;
            std::size_t through = 0;
            std::vector<Tick> extra;
            for (const auto change : changes)
            {
                const bool with = std::ranges::any_of(changed, [&](Tick at)
                                                      { return isNear(tempo.toTime(at), change); });
                const bool held =
                    std::ranges::any_of(regions, [&](const PedalRegion& region)
                                        { return region.start < change && change < region.end; });
                during += with || held ? 1U : 0U;
                if (held && !with)
                {
                    ++through;
                    extra.push_back(change);
                }
            }
            std::cout << "  " << (byHarmony ? "harmony" : "struck ") << ": " << changes.size()
                      << " changes in " << took.count() << " ms; " << matched << " of "
                      << changed.size() << " pedal changes played matched; " << std::lround(lucky)
                      << " by luck; " << through << " of " << during
                      << " changes where the pedal was held\n";
            // Where the lifts and presses played fall from the nearest change.
            const auto spread = [&](const char* what, const std::vector<Tick>& ticks)
            {
                if (ticks.empty() || changes.empty())
                {
                    return;
                }
                std::vector<double> offsets;
                for (const auto tick : ticks)
                {
                    double nearest = 1e9;
                    for (const auto change : changes)
                    {
                        const std::chrono::duration<double, std::milli> by =
                            tempo.toTime(tick) - tempo.toTime(change);
                        nearest = std::abs(by.count()) < std::abs(nearest) ? by.count() : nearest;
                    }
                    offsets.push_back(nearest);
                }
                std::ranges::sort(offsets);
                std::cout << "    " << what << " from the nearest change, by tenths:";
                for (std::size_t tenth = 1; tenth < 10; ++tenth)
                {
                    std::cout << " " << std::lround(offsets[offsets.size() * tenth / 10]);
                }
                std::cout << " ms\n";
            };
            std::vector<Tick> presses;
            for (const auto& region : regions)
            {
                presses.push_back(region.start);
            }
            spread("lifts", changed);
            spread("presses", presses);
            if (byHarmony)
            {
                const auto bars = [&](const char* what, const std::vector<Tick>& ticks)
                {
                    std::cout << "    " << what << ":";
                    for (const auto tick : ticks)
                    {
                        const auto at = song.meter(track->id()).toBarBeatTick(tick);
                        std::cout << " " << at.bar << ":" << at.beat;
                    }
                    std::cout << "\n";
                };
                std::vector<Tick> missed;
                std::ranges::copy_if(changed, std::back_inserter(missed),
                                     [&](Tick at)
                                     {
                                         return std::ranges::none_of(
                                             changes,
                                             [&](Tick c) { return isNear(tempo.toTime(at), c); });
                                     });
                bars("played but not followed", missed);
                bars("followed but held through", extra);
            }
        }
    }
}
