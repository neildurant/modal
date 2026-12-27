// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/event.hpp>
#include <modal/core/scale.hpp>
#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace modal::core
{

// Notes enough to tell one key from another.
inline constexpr std::size_t kEnoughForKey = 6;

// What the tracks but those with drums sound, chord objects' notes too, from the notes starting
// from one tick to another, each to where it ends or the span does.
std::vector<Sounding> pitchedSoundings(const Song& song, Tick from, Tick to);

// The key a section's notes are in, for setting it (agreed 27 December 2026).
struct SectionKey
{
    // Where the notes are clearly in one key and then in another, about a bar line.
    struct Change
    {
        Key before;
        Key after;
        Tick at = 0;
    };
    std::optional<Key> clear;    // the key, where one matches well and stands out from the rest
    std::vector<Change> changes; // in order; the whole section may still look clear
};
SectionKey findSectionKey(const Song& song, std::size_t section, std::span<const Scale> scales);

// The key each section's notes are most likely in, from the notes of every track but those with
// drums, as suggestKeys finds it: none where they're too few to tell. Chords are spelled by it
// where the song sets no key (agreed 26 December 2026); it's never shown or set as one. Found
// again only when a track's notes or the sections change.
class SectionKeys
{
public:
    const Key* at(const Song& song, Tick tick);

private:
    std::vector<std::shared_ptr<const EventList>> events_;
    std::vector<Tick> starts_;
    std::vector<std::optional<Key>> keys_;
};

// The key guessed at a tick, as SectionKeys gives it, for those spelling chords without the song.
using GuessedKey = std::function<const Key*(Tick)>;

// The key a chord's name is spelled by at a tick: the song's there, or where it sets none the one
// guessed from the notes; none on a percussion track.
const Key* chordSpellingKey(const Song& song, std::optional<TrackId> track, Tick tick,
                            const Key* guessed);

} // namespace modal::core
