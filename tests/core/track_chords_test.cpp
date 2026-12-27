// SPDX-License-Identifier: GPL-3.0-or-later

// The chords of one track, for the chord-name lane.

#include "support/ppqn.hpp"

#include <modal/core/chords.hpp>
#include <modal/core/pedalling.hpp>
#include <modal/core/section_keys.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song.hpp>
#include <modal/core/track_chords.hpp>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <initializer_list>
#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace modal::core;

namespace
{

// Notes within a thirty-second of each other are struck together.
bool together(Tick first, Tick tick, Tick q)
{
    return tick - first <= q / 8;
}

// A song of several tracks in 4/4, its times in beats.
struct Band
{
    explicit Band(Ppqn ppqn)
        : q{ppqn.quarter()}
        , song{ppqn}
    {
    }

    TrackId part(std::initializer_list<int> pitches, Tick beat, Tick beats)
    {
        const auto id = song.addTrack("Part");
        play(id, pitches, beat, beats);
        return id;
    }
    void play(TrackId id, std::initializer_list<int> pitches, Tick beat, Tick beats)
    {
        song.updateEvents(id,
                          [&](EventList& events)
                          {
                              for (const int pitch : pitches)
                              {
                                  events.insert({beat * q, Note{static_cast<std::uint8_t>(pitch),
                                                                80, beats * q}});
                              }
                          });
    }
    // As play, but in ticks, to play a note a little early or late.
    void playTicks(TrackId id, std::initializer_list<int> pitches, Tick start, Tick length)
    {
        song.updateEvents(id,
                          [&](EventList& events)
                          {
                              for (const int pitch : pitches)
                              {
                                  events.insert(
                                      {start, Note{static_cast<std::uint8_t>(pitch), 80, length}});
                              }
                          });
    }
    void write(TrackId id, std::string_view name, Tick beat, Tick beats, bool muted = false)
    {
        ChordObject object;
        object.start = beat * q;
        object.length = beats * q;
        object.chord = parseChord(name).value();
        object.muted = muted;
        song.addChordObject(id, object);
    }

    std::vector<std::string> names(TrackId id) const
    {
        std::vector<std::string> result;
        const auto struck = [this](Tick first, Tick tick) { return together(first, tick, q); };
        for (const auto& chord : trackChords(song, id, struck))
        {
            result.push_back(std::to_string(chord.start / q) + " " +
                             chordText(chord.chord, nullptr) + " " + std::to_string(chord.end / q));
        }
        return result;
    }

    Tick q;
    Song song;
};

using Names = std::vector<std::string>;

bool named(const Track& track, std::string_view list)
{
    while (!list.empty())
    {
        const auto comma = std::min(list.find(','), list.size());
        if (!list.substr(0, comma).empty() &&
            track.name.find(list.substr(0, comma)) != std::string::npos)
        {
            return true;
        }
        list.remove_prefix(std::min(comma + 1, list.size()));
    }
    return false;
}

} // namespace

TEST_CASE("a track's chords are found in its notes")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto keys = band.part({60, 64, 67}, 0, 4);
    band.play(keys, {57, 60, 65}, 4, 4);
    CHECK(band.names(keys) == Names{"0 C 4", "4 F/A 8"});
}

TEST_CASE("a track's chords are its own, whatever other tracks play")
{
    Band band{kPpqn};
    const auto keys = band.part({60, 64, 67}, 0, 4);
    const auto bass = band.part({45}, 0, 4);
    band.part({62, 65, 69}, 0, 4);
    CHECK(band.names(keys) == Names{"0 C 4"});
    // A line of single notes has none.
    CHECK(band.names(bass).empty());
}

TEST_CASE("a tune over a track's own chords isn't taken for part of them")
{
    Band band{kPpqn};
    const auto keys = band.part({53, 57, 60}, 0, 4);
    band.play(keys, {67}, 0, 1);
    band.play(keys, {65}, 1, 1);
    band.play(keys, {69}, 2, 2);
    CHECK(band.names(keys) == Names{"0 F 4"});
}

TEST_CASE("a chord struck again is held in a track's chords")
{
    Band band{kPpqn};
    const auto keys = band.part({60, 64, 67}, 0, 1);
    band.play(keys, {60, 64, 67}, 2, 1);
    band.play(keys, {62, 65, 69}, 4, 2);
    CHECK(band.names(keys) == Names{"0 C 3", "4 Dm 6"});
}

TEST_CASE("a chord struck again over a new bass is a new one in a track's chords")
{
    // Agreed 23 December 2026: a new block says the chord is the same over the bass that moves.
    Band band{kPpqn};
    const auto keys = band.part({53, 65, 68, 73}, 0, 4);
    band.play(keys, {51, 65, 68, 73}, 4, 4);
    band.play(keys, {51, 65, 68, 73}, 8, 4);
    CHECK(band.names(keys) == Names{"0 Db/F 4", "4 Db/F 12"});
}

TEST_CASE("a note played fractionally before the bar line is in the chord it was meant for")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto q = band.q;
    const auto keys = band.part({56, 60, 63}, 0, 3);
    // The G meant for the downbeat, struck a little early: Eb6, not Cm7/Eb without it.
    band.playTicks(keys, {67}, 4 * q - q / 16, 4 * q + q / 16);
    band.play(keys, {63, 70, 72}, 4, 4);
    CHECK(band.names(keys) == Names{"0 Ab 3", "4 Eb6 8"});
}

TEST_CASE("a bar's last chord ends where the next bar's first begins")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto q = band.q;
    const auto keys = band.part({57, 62, 65}, 0, 2);
    // Held a little past the bar line, as a hand often is.
    band.playTicks(keys, {57, 60, 65}, 2 * q, 2 * q + q / 2);
    band.play(keys, {57, 60, 64}, 4, 1);
    band.play(keys, {53, 58, 62}, 6, 2);
    CHECK(band.names(keys) == Names{"0 Dm/A 2", "2 F/A 4", "4 Am 5", "6 Bb/F 8"});
}

TEST_CASE("notes held on from bars before are part of a track's chords, high or low")
{
    // Agreed 27 December 2026: the lane finds three bars at a time, but hears those held into them.
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    SECTION("two struck over one")
    {
        const auto pad = band.part({60}, 0, 24);
        band.play(pad, {64, 67}, 16, 8);
        CHECK(band.names(pad) == Names{"16 C 24"});
    }
    SECTION("two struck under one")
    {
        const auto pad = band.part({72}, 0, 24);
        band.play(pad, {64, 67}, 16, 8);
        CHECK(band.names(pad) == Names{"16 C/E 24"});
    }
    SECTION("one struck over two")
    {
        const auto pad = band.part({66, 71}, 0, 24);
        band.play(pad, {74}, 16, 8);
        CHECK(band.names(pad) == Names{"16 Bm/F# 24"});
    }
    SECTION("but not a short one, as a tune's is")
    {
        const auto pad = band.part({66, 71}, 0, 24);
        band.play(pad, {74}, 16, 1);
        CHECK(band.names(pad).empty());
    }
    SECTION("a chord struck over one held long before")
    {
        const auto pad = band.part({60, 64, 67}, 0, 16);
        band.play(pad, {60}, 16, 16);
        band.play(pad, {62, 65, 69}, 24, 8);
        CHECK(band.names(pad) == Names{"0 C 16", "24 Dm7/C 32"});
    }
}

TEST_CASE("a note of the next chord played early makes no chord of its own")
{
    // Agreed 27 December 2026.
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto q = band.q;
    const auto pad = band.part({66, 70, 75}, 0, 4);
    band.play(pad, {66}, 4, 4);
    SECTION("held on into it")
    {
        band.playTicks(pad, {71}, 4 * q - q / 4, 4 * q + q / 4);
        band.play(pad, {74}, 4, 4);
        CHECK(band.names(pad) == Names{"0 Ebm/Gb 4", "4 Bm/F# 8"});
    }
    SECTION("but a whole chord let go is one")
    {
        band.playTicks(pad, {67, 71, 74}, 4 * q - q / 4, q / 4);
        band.play(pad, {71, 74}, 4, 4);
        CHECK(band.names(pad).size() == 3);
    }
}

TEST_CASE("a chord held for many bars gives way to another struck over it")
{
    // Agreed 27 December 2026: it was taken to last as long as its notes, hiding those after it.
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto pad = band.part({60, 67}, 0, 32);
    band.play(pad, {64}, 0, 16);
    band.play(pad, {62, 65, 69}, 16, 16);
    CHECK(band.names(pad) == Names{"0 C 16", "16 Dm7add11/C 32"});
}

TEST_CASE("a track's chord objects are named as written among its chords")
{
    Band band{kPpqn};
    const auto keys = band.song.addTrack("Keys");
    band.write(keys, "Am7", 0, 4);
    band.write(keys, "G", 8, 4, true); // muted, so not heard
    band.play(keys, {60, 64, 67}, 4, 4);
    CHECK(band.names(keys) == Names{"0 Am7 4", "4 C 8"});
}

TEST_CASE("a percussion track has no chords")
{
    Band band{kPpqn};
    const auto kit = band.part({36, 38, 42}, 0, 4);
    band.song.updateTrack(kit, [](Track& track) { track.setPercussion(true); });
    CHECK(band.names(kit).empty());
}

TEST_CASE("a track's chords are kept until what they're found from changes")
{
    Band band{kPpqn};
    const auto keys = band.part({60, 64, 67}, 0, 4);
    const auto pad = band.part({62, 65, 69}, 0, 4);
    TrackChordCache cache;
    const std::chrono::milliseconds window{30};
    const auto name = [&](const Song& song, TrackId id)
    {
        const auto chords = cache.chords(song, id, window);
        return chords.empty() ? std::string{} : chordText(chords.front().chord, nullptr);
    };
    CHECK(name(band.song, keys) == "C");
    CHECK(name(band.song, pad) == "Dm");
    CHECK(name(band.song, keys) == "C");
    CHECK(cache.found() == 2);

    SECTION("an edit finds only its own track's again, and the song before it none")
    {
        const auto before = band.song;
        band.play(keys, {72}, 0, 4);
        band.play(keys, {70}, 0, 4);
        CHECK(name(band.song, keys) == "C7");
        CHECK(name(band.song, pad) == "Dm");
        CHECK(cache.found() == 3);
        CHECK(name(before, keys) == "C");
        CHECK(cache.found() == 3);
    }
    SECTION("a chord object added finds them again")
    {
        band.write(keys, "G", 8, 4);
        CHECK(cache.chords(band.song, keys, window).size() == 2);
        CHECK(cache.found() == 3);
    }
    SECTION("the track's grid, the chord window and the user's names find them again")
    {
        band.song.updateTrack(keys, [](Track& track) { track.grid = NoteFraction{1, 8}; });
        CHECK(name(band.song, keys) == "C");
        CHECK(cache.found() == 3);
        CHECK(cache.chords(band.song, keys, std::chrono::milliseconds{60}).size() == 1);
        CHECK(cache.found() == 4);
        const std::vector<OwnChord> own{{"Home", {4, 7}}};
        CHECK(chordText(cache.chords(band.song, keys, window, own).front().chord, nullptr, own) ==
              "CHome");
        CHECK(cache.found() == 5);
    }
}

TEST_CASE("after an edit only the bars it could change are searched again")
{
    const auto ppqn = GENERATE(kPpqn, Ppqn{96});
    Band band{ppqn};
    const auto q = band.q;
    const auto keys = band.song.addTrack("Keys");
    // Sixteen bars, a chord to each, some held over the bar line.
    const std::vector<std::vector<int>> progression{{60, 64, 67}, {57, 60, 65}, {55, 59, 62},
                                                    {57, 60, 64}, {53, 57, 60}, {55, 59, 62, 65},
                                                    {52, 55, 60}, {50, 53, 57}};
    for (Tick bar = 0; bar < 16; ++bar)
    {
        const auto& chord = progression[static_cast<std::size_t>(bar) % progression.size()];
        for (const int pitch : chord)
        {
            band.playTicks(keys, {pitch}, 4 * bar * q, bar % 3 == 0 ? 4 * q + q / 2 : 3 * q);
        }
    }
    TrackChordCache cache;
    const std::chrono::milliseconds window{30};
    const auto fresh = [&]
    {
        const auto& tempo = band.song.tempo();
        return trackChords(band.song, keys, [&](Tick first, Tick tick)
                           { return tempo.toTime(tick) - tempo.toTime(first) <= window; });
    };
    const auto same = [&]
    {
        const auto kept = cache.chords(band.song, keys, window);
        const auto again = fresh();
        return std::ranges::equal(kept, again);
    };
    REQUIRE(same());
    REQUIRE(cache.searched() == 16);

    SECTION("a note added in one bar searches it and its neighbours")
    {
        band.play(keys, {71}, 33, 1);
        CHECK(same());
        CHECK(cache.searched() <= 16 + 4);
    }
    SECTION("a chord held on into the next bar searches on while what's found changes")
    {
        band.song.updateEvents(
            keys,
            [&](EventList& events)
            {
                for (const int pitch : {53, 57, 60})
                {
                    events.insert({16 * q, Note{static_cast<std::uint8_t>(pitch), 80, 7 * q}});
                }
            });
        CHECK(same());
        CHECK(cache.searched() <= 16 + 5);
    }
    SECTION("a note held on for many bars, and let go sooner")
    {
        band.playTicks(keys, {48}, q, 30 * q);
        CHECK(same());
        band.song.updateEvents(keys,
                               [&](EventList& events)
                               {
                                   for (std::size_t i = 0; i < events.size(); ++i)
                                   {
                                       if (events[i].tick == q)
                                       {
                                           events.erase(i);
                                           break;
                                       }
                                   }
                               });
        band.playTicks(keys, {48}, q, 14 * q);
        CHECK(same());
    }
    SECTION("a note taken away, and the pedal")
    {
        band.song.updateEvents(keys, [](EventList& events) { events.erase(0); });
        CHECK(same());
        const auto searched = cache.searched();
        band.song.updateEvents(keys,
                               [&](EventList& events)
                               {
                                   events.insert({40 * q, ControlChange{64, 127}});
                                   events.insert({44 * q, ControlChange{64, 0}});
                               });
        CHECK(same());
        // The pedal holds notes on past their bars, so every bar is searched.
        CHECK(cache.searched() == searched + 16);
    }
}

// Prints a track's bars, FROM-TO, as a passage for chord_verdicts_test.cpp: their meters, their
// notes and the sustain pedal, in ticks from the first bar's start at the song's quarter note, a
// note or the pedal from before it starting there.
void printExcerpt(const Song& song, const Track& track, std::string_view range)
{
    const auto dash = range.find('-');
    const auto first = std::atoll(std::string{range.substr(0, dash)}.c_str());
    const auto last = std::atoll(std::string{range.substr(dash + 1)}.c_str());
    const auto& meter = song.meter();
    const auto from = meter.barStart(first);
    const auto to = meter.barStart(last + 1);
    std::cout << "  // " << track.name << ", bars " << first << "-" << last << ", a quarter "
              << song.ppqn().quarter() << " ticks\n  {{";
    for (auto bar = first; bar <= last; ++bar)
    {
        const auto signature = meter.signatureAt(meter.barStart(bar));
        std::cout << (bar == first ? "" : ", ") << "{" << signature.numerator << ", "
                  << signature.denominator << "}";
    }
    std::cout << "},\n   {";
    int pedal = -1;
    bool any = false;
    for (const auto& event : song.events(track.id()).all())
    {
        if (event.muted || event.tick >= to)
        {
            continue;
        }
        if (const auto* change = std::get_if<ControlChange>(&event.data);
            change != nullptr && change->controller == kSustain)
        {
            if (event.tick < from)
            {
                pedal = change->value;
                continue;
            }
            if (pedal >= 0)
            {
                std::cout << (any ? ", " : "") << "{-1, 0, 0, " << pedal << "}";
                any = true;
                pedal = -1;
            }
            std::cout << (any ? ", " : "") << "{-1, " << event.tick - from << ", 0, "
                      << static_cast<int>(change->value) << "}";
            any = true;
        }
        else if (const auto* note = std::get_if<Note>(&event.data); note != nullptr)
        {
            const auto end = event.tick + note->duration;
            if (end <= from)
            {
                continue;
            }
            const auto start = std::max(event.tick, from);
            std::cout << (any ? ",\n    " : "") << "{" << static_cast<int>(note->pitch) << ", "
                      << start - from << ", " << std::min(end, to) - start << ", "
                      << static_cast<int>(note->velocity) << "}";
            any = true;
        }
    }
    std::cout << "}},\n";
}

// Prints each track's chords in a MIDI file bar by bar, to compare with what's heard:
// MODAL_CHORDS_FILE names the file, and MODAL_CHORDS_LEAVE the tracks to leave out besides
// channel 10, by parts of their names, with commas between. MODAL_CHORDS_NOTES names a bar whose
// notes, and those sounding into it, are printed after each track's chords. MODAL_CHORDS_OWN names
// a modalrc whose chordname lines name chords of the user's own, as the lane would, and
// MODAL_CHORDS_EXCERPT TRACK:FROM-TO a track's bars, by its index from 0, to print as a passage for
// chord_verdicts_test.cpp. Chords are spelled as the lane spells them, each section's guessed key
// printed first.
TEST_CASE("a MIDI file's chords, printed bar by bar for each track", "[.chords]")
{
    const char* file = std::getenv("MODAL_CHORDS_FILE");
    REQUIRE(file != nullptr);
    const char* leave = std::getenv("MODAL_CHORDS_LEAVE");
    auto imported = importSmfFile(file);
    REQUIRE(imported.song);
    // Channel 10 as percussion, as the program imports it.
    for (const auto& track :
         std::vector(imported.song->tracks().begin(), imported.song->tracks().end()))
    {
        if (track->channel == 10)
        {
            imported.song->updateTrack(track->id(), [](Track& each) { each.setPercussion(true); });
        }
    }
    const auto& song = *imported.song;
    const auto struck = [&](Tick first, Tick tick)
    {
        const auto& tempo = song.tempo();
        return tempo.toTime(tick) - tempo.toTime(first) <= std::chrono::milliseconds{30};
    };
    std::vector<OwnChord> own;
    if (const char* rc = std::getenv("MODAL_CHORDS_OWN"); rc != nullptr)
    {
        std::ifstream in{rc};
        for (std::string line; std::getline(in, line);)
        {
            if (!line.starts_with("chordname "))
            {
                continue;
            }
            const auto name = line.find_first_not_of(' ', 10);
            const auto space = line.find(' ', name);
            if (name == std::string::npos || space == std::string::npos)
            {
                continue;
            }
            const std::string_view text{line};
            auto parsed = parseOwnChord(text.substr(name, space - name), text.substr(space + 1));
            if (auto* chord = std::get_if<OwnChord>(&parsed))
            {
                own.push_back(std::move(*chord));
            }
        }
    }
    const auto& meter = song.meter();
    // Spelled as the lane spells them, by the key each section's notes suggest where none is set.
    SectionKeys guessed;
    for (std::size_t section = 0; section < song.sections().size(); ++section)
    {
        const auto start = song.sectionStart(section);
        const auto* key = guessed.at(song, start);
        std::cout << "section " << section + 1 << " from bar " << meter.toBarBeatTick(start).bar
                  << ": " << (key != nullptr ? key->text() : std::string{"no key guessed"}) << "\n";
        // What , s k would say of it.
        const auto found = findSectionKey(song, section, builtInScales());
        std::cout << "  " << (found.clear ? "clear" : "not clear") << "\n";
        for (const auto& change : found.changes)
        {
            std::cout << "  " << change.before.text() << ", then " << change.after.text()
                      << " from about bar " << meter.toBarBeatTick(change.at).bar << "\n";
        }
    }
    int index = -1;
    for (const auto& track : song.tracks())
    {
        ++index;
        if (track->channel == 10 || (leave != nullptr && named(*track, leave)))
        {
            continue;
        }
        const auto began = std::chrono::steady_clock::now();
        const auto chords = trackChords(song, track->id(), struck, own);
        const std::chrono::duration<double, std::milli> took =
            std::chrono::steady_clock::now() - began;
        if (const char* range = std::getenv("MODAL_CHORDS_EXCERPT");
            range != nullptr && std::string_view{range}.starts_with(std::to_string(index) + ":"))
        {
            printExcerpt(song, *track, std::string_view{range}.substr(range[1] == ':' ? 2 : 3));
        }
        if (chords.empty())
        {
            continue;
        }
        std::cout << "\n== " << track->name << ": " << chords.size() << " chords in "
                  << took.count() << " ms";
        std::int64_t bar = -1;
        for (const auto& chord : chords)
        {
            const auto at = meter.toBarBeatTick(chord.start);
            if (at.bar != bar)
            {
                bar = at.bar;
                std::cout << "\n" << bar << ":";
            }
            const auto beat = meter.signatureAt(chord.start).beatLength().toTicks(meter.ppqn());
            const auto tenths = [&](Tick ticks) { return (10 * ticks + beat / 2) / beat; };
            const auto from = 10 * (at.beat - 1) + tenths(at.tick);
            const auto length = tenths(chord.end - chord.start);
            std::cout << "  [" << from / 10 + 1 << "." << from % 10 << "] "
                      << chordText(chord.chord,
                                   chordSpellingKey(song, track->id(), chord.start,
                                                    guessed.at(song, chord.start)),
                                   own)
                      << " (" << length / 10 << "." << length % 10 << ")";
        }
        std::cout << "\n";
        if (const char* notesIn = std::getenv("MODAL_CHORDS_NOTES"); notesIn != nullptr)
        {
            const std::int64_t wanted = std::atoll(notesIn);
            const auto signature = meter.signatureAt(meter.barStart(wanted));
            const auto beat = signature.beatLength().toTicks(meter.ppqn());
            const auto beats = [&](Tick ticks)
            { return static_cast<double>(ticks) / static_cast<double>(beat); };
            std::cout << "  bar " << wanted << " in " << signature.numerator << "/"
                      << signature.denominator << ", next bar line after "
                      << beats(meter.barStart(wanted + 1) - meter.barStart(wanted)) << " beats\n";
            const auto from = meter.barStart(wanted);
            for (const auto& event : song.events(track->id()).all())
            {
                const auto* note = std::get_if<Note>(&event.data);
                if (note == nullptr)
                {
                    continue;
                }
                const auto at = meter.toBarBeatTick(event.tick);
                if (at.bar == wanted)
                {
                    std::cout << "  note " << static_cast<int>(note->pitch) << " at beat "
                              << static_cast<double>(at.beat) + beats(at.tick) << " for "
                              << beats(note->duration) << " vel "
                              << static_cast<int>(note->velocity) << "\n";
                }
                else if (event.tick < from && event.tick + note->duration > from)
                {
                    std::cout << "  note " << static_cast<int>(note->pitch) << " from bar "
                              << at.bar << ", sounding for "
                              << beats(event.tick + note->duration - from) << " beats into it\n";
                }
            }
        }
    }
}
