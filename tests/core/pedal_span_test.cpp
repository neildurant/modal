// SPDX-License-Identifier: GPL-3.0-or-later

#include "support/ppqn.hpp"

#include <modal/core/pedal_span.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <iostream>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::core;
using namespace std::chrono_literals;

namespace
{

Event note(Tick tick, int pitch, Tick length)
{
    return {tick, Note{static_cast<std::uint8_t>(pitch), 100, length}};
}

Event sustain(Tick tick, bool down)
{
    return {tick, ControlChange{64, static_cast<std::uint8_t>(down ? 127 : 0)}};
}

using Changes = std::vector<std::pair<Tick, bool>>;

Changes sustainOf(const EventList& events)
{
    Changes found;
    for (const auto& event : events.all())
    {
        if (const auto* change = std::get_if<ControlChange>(&event.data);
            change != nullptr && change->controller == 64)
        {
            found.emplace_back(event.tick, change->value >= 64);
        }
    }
    return found;
}

// Eight bars of 4/4 at 120, a quarter being 500 ms, so that 125 ms is a sixteenth.
struct Fixture
{
    Ppqn ppqn;
    Tick q = ppqn.quarter();
    MeterMap meter{ppqn};
    TempoMap tempo{ppqn};
    std::vector<Tick> sections{0, 32 * q};
    EventList events{};
    std::vector<ChordObject> objects{};

    void add(std::initializer_list<Event> added)
    {
        for (const auto& event : added)
        {
            events.insert(event);
        }
    }
    void chord(Tick tick, std::initializer_list<int> pitches, Tick length)
    {
        for (const auto pitch : pitches)
        {
            events.insert(note(tick, pitch, length));
        }
    }
    PedalMusic music() const { return {events, objects, meter, q / 4, sections, tempo}; }
    // From a tick to another, lifting on each change and pressing a sixteenth after it.
    PedalSpan span(Tick from, Tick to, PedalSpan::Follow follow) const
    {
        PedalSpan made{.start = from, .length = to - from, .follow = follow};
        made.lift = 0ms;
        made.press = 125ms;
        return made;
    }
    Changes pedalled(std::vector<PedalSpan> spans) const
    {
        return sustainOf(withPedalSpans(music(), spans));
    }
};

constexpr auto kHarmony = PedalSpan::Follow::Harmony;
constexpr auto kStruck = PedalSpan::Follow::Struck;

} // namespace

TEST_CASE("followed pedalling holds through a chord struck again and a tune over it")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 2 * q); // C, struck twice under a tune
    f.chord(2 * q, {48, 52, 55}, 2 * q);
    f.add({note(q, 76, q), note(3 * q, 79, q)});
    f.chord(4 * q, {48, 53, 57}, 4 * q); // F/C

    CHECK(f.pedalled({f.span(0, 8 * q, kHarmony)}) ==
          Changes{{q / 4, true}, {4 * q, false}, {4 * q + q / 4, true}, {8 * q, false}});
    // Each strike is a change for the other.
    CHECK(pedalChanges(f.span(0, 8 * q, kStruck), f.music()) ==
          std::vector<Tick>{0, q, 2 * q, 3 * q, 4 * q});
}

TEST_CASE("followed pedalling goes by when a chord is played, not its grid line")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    const auto late = q / 16;
    f.chord(0, {48, 52, 55}, 4 * q);
    f.chord(4 * q - late, {53, 57, 60}, 4 * q);
    CHECK(pedalChanges(f.span(0, 8 * q, kHarmony), f.music()) ==
          std::vector<Tick>{0, 4 * q - late});
}

TEST_CASE("followed pedalling hides the sustain beneath it and leaves what's around it")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(4 * q, {48, 52, 55}, 4 * q);
    f.add({sustain(q, true), sustain(5 * q, false), sustain(6 * q, true), sustain(10 * q, false)});
    const auto follow = GENERATE(kHarmony, kStruck);
    const auto span = f.span(4 * q, 8 * q, follow);
    // Lifted where the span starts and pressed again where it ends, as what's around it had it.
    CHECK(
        f.pedalled({span}) ==
        Changes{{q, true}, {4 * q, false}, {4 * q + q / 4, true}, {8 * q, true}, {10 * q, false}});
    auto muted = span;
    muted.muted = true;
    CHECK(withPedalSpans(f.music(), std::vector{muted}) == f.events);
}

TEST_CASE("a muted pedal event is not taken for the pedal being down around a span")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(4 * q, {48, 52, 55}, 2 * q);
    auto press = sustain(q, true);
    press.muted = true;
    f.add({press});
    CHECK(f.pedalled({f.span(4 * q, 8 * q, kStruck)}) ==
          Changes{{q, true}, {4 * q + q / 4, true}, {6 * q, false}});
}

TEST_CASE("touching pedal spans run on, each change by its own span's settings")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 2 * q);
    f.chord(4 * q, {53, 57, 60}, 2 * q);
    auto second = f.span(4 * q, 8 * q, kStruck);
    second.lift = -125ms;
    second.press = 250ms;
    CHECK(f.pedalled({f.span(0, 4 * q, kStruck), second}) ==
          Changes{{q / 4, true}, {4 * q - q / 4, false}, {4 * q + q / 2, true}, {6 * q, false}});
}

TEST_CASE("followed pedalling takes a chord still sounding as it starts, and chord objects")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 4 * q);
    ChordObject object;
    object.start = 4 * q;
    object.length = 4 * q;
    object.chord = *parseChord("F");
    f.objects.push_back(object);
    const auto follow = GENERATE(kHarmony, kStruck);
    CHECK(f.pedalled({f.span(2 * q, 8 * q, follow)}) ==
          Changes{{2 * q, true}, {4 * q, false}, {4 * q + q / 4, true}, {8 * q, false}});
    f.objects.front().muted = true;
    CHECK(pedalChanges(f.span(4 * q, 8 * q, follow), f.music()).empty());
}

TEST_CASE("followed pedalling keeps its milliseconds when the tempo changes")
{
    Fixture f{MODAL_ANY_PPQN()};
    const auto q = f.q;
    f.chord(0, {48, 52, 55}, 4 * q);
    const auto span = f.span(0, 4 * q, kStruck);
    CHECK(f.pedalled({span}).front() == std::pair{q / 4, true});
    f.tempo = TempoMap{f.ppqn, Tempo{1'000'000}};
    CHECK(f.pedalled({span}).front() == std::pair{q / 8, true});
}

TEST_CASE("a pedal span's settings are checked")
{
    PedalSpan span{.start = 0, .length = 10};
    CHECK(span.valid());
    span.lift = span.press;
    CHECK_FALSE(span.valid());
    span.lift = -1001ms;
    CHECK_FALSE(span.valid());
    CHECK_FALSE(PedalSpan{.start = 0, .length = 0}.valid());
    CHECK_FALSE(PedalSpan{.start = 0, .length = 4}.overlaps({.start = 4, .length = 4}));
    CHECK(PedalSpan{.start = 0, .length = 5}.overlaps({.start = 4, .length = 4}));
}

// Compares followed pedalling with the pedalling played, for each track of a MIDI file that has
// some: MODAL_PEDAL_FILE names the file. The span covers the whole track. A pedal change played,
// a lift with a press soon after, matches a change it comes from MODAL_PEDAL_FROM to MODAL_PEDAL_TO
// milliseconds after (-250 to 50 unless given).
TEST_CASE("a MIDI file's pedalling as played beside followed pedalling", "[.pedalling]")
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
        const PedalMusic music{
            events, {}, song.meter(track->id()), track->grid.toTicks(song.ppqn()), sections, tempo};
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
        for (const auto follow : {kHarmony, kStruck})
        {
            const PedalSpan span{.start = 0, .length = song.end(), .follow = follow};
            const auto changes = pedalChanges(span, music);
            const auto began = std::chrono::steady_clock::now();
            const auto made = withPedalSpans(music, std::vector{span});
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
            std::cout << "  " << (follow == kHarmony ? "harmony" : "struck ") << ": "
                      << changes.size() << " changes in " << took.count() << " ms; " << matched
                      << " of " << changed.size() << " pedal changes played matched; "
                      << std::lround(lucky) << " by luck; " << through << " of " << during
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
            if (follow == kHarmony)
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
            CHECK(made.size() > 0);
        }
    }
}
