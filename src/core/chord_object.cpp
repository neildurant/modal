// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_object.hpp>
#include <modal/core/transforms.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <string>
#include <utility>
#include <variant>

namespace modal::core
{

namespace
{

constexpr int kOctave = 12;
constexpr int kHighest = 127;

constexpr std::array<std::pair<ChordObject::Shape, std::string_view>, 5> kShapeNames{{
    {ChordObject::Shape::None, "none"},
    {ChordObject::Shape::Close, "close"},
    {ChordObject::Shape::Spread, "spread"},
    {ChordObject::Shape::Drop2, "drop-2"},
    {ChordObject::Shape::Drop3, "drop-3"},
}};

int pitchClass(int pitch)
{
    return ((pitch % kOctave) + kOctave) % kOctave;
}

// The shape as voicing steps, none for none.
std::vector<VoicingStep> shapeSteps(ChordObject::Shape shape)
{
    switch (shape)
    {
    case ChordObject::Shape::None:
        return {};
    case ChordObject::Shape::Close:
        return {{Voicing::Close, 1}};
    case ChordObject::Shape::Spread:
        return {{Voicing::Spread, 1}};
    case ChordObject::Shape::Drop2:
        return {{Voicing::Drop, 2}};
    case ChordObject::Shape::Drop3:
        return {{Voicing::Drop, 3}};
    }
    return {};
}

} // namespace

bool ChordObject::valid() const
{
    return length > 0 && registerPitch >= 0 && registerPitch <= kHighest &&
           std::abs(inversion) <= kMaxInversion && velocity >= 1 && velocity <= kHighest;
}

std::vector<int> baseVoicing(const Chord& chord, int registerPitch)
{
    auto pitches = stackedChord(chord);
    // The bass to the octave nearest the register, the lower where two are as near.
    const int bass = pitches.front();
    const int below = registerPitch - pitchClass(registerPitch - bass);
    int to = registerPitch - below <= below + kOctave - registerPitch ? below : below + kOctave;
    // Within 0-127 where an octave lower or higher fits.
    while (to - bass + pitches.back() > kHighest && to - kOctave >= 0)
    {
        to -= kOctave;
    }
    while (to < 0)
    {
        to += kOctave;
    }
    for (auto& pitch : pitches)
    {
        pitch += to - bass;
    }
    std::erase_if(pitches, [](int pitch) { return pitch < 0 || pitch > kHighest; });
    return pitches;
}

namespace
{

// A chord with an 8 inverted and then shaped, from its base voicing: the 8 left out as it's
// inverted, and put back an octave over whichever note is then lowest (agreed 16 December 2026).
std::optional<std::vector<int>> invertedWithOctave(std::span<const int> base, int inversions,
                                                   std::span<const VoicingStep> shape)
{
    std::vector<int> notes(base.begin(), base.end());
    const int own = notes.front() + kOctave;
    std::erase(notes, own);
    if (inversions != 0)
    {
        auto moved = voiced(notes, inversions > 0 ? Voicing::InvertUp : Voicing::InvertDown,
                            std::abs(inversions));
        if (!moved)
        {
            return std::nullopt;
        }
        notes = std::move(*moved);
        std::ranges::sort(notes);
    }
    const int eighth = notes.front() + kOctave;
    if (eighth > kHighest)
    {
        return std::nullopt;
    }
    if (std::ranges::find(notes, eighth) == notes.end())
    {
        notes.insert(std::ranges::lower_bound(notes, eighth), eighth);
    }
    return voiced(notes, shape);
}

} // namespace

std::vector<int> chordObjectPitches(const ChordObject& object, std::span<const int> before,
                                    PitchRange within)
{
    const auto base = baseVoicing(object.chord, object.registerPitch);
    const auto shape = shapeSteps(object.shape);
    // An 8 over the lowest note, which it isn't over a bass that's none of the chord's.
    const bool octave = hasOctave(object.chord) && base.size() > 2 &&
                        std::ranges::find(base, base.front() + kOctave) != base.end();
    std::optional<std::vector<int>> pitches;
    if (object.nearest && !before.empty())
    {
        pitches = octave ? nearestVoicing(
                               base, before, static_cast<int>(base.size()) - 2, [&](int inversions)
                               { return invertedWithOctave(base, inversions, shape); }, within)
                         : nearestVoicing(base, before, shape, within);
    }
    else if (octave)
    {
        pitches = invertedWithOctave(base, object.nearest ? 0 : object.inversion, shape);
    }
    else
    {
        std::vector<VoicingStep> steps;
        if (object.inversion != 0 && !object.nearest)
        {
            steps.push_back({object.inversion > 0 ? Voicing::InvertUp : Voicing::InvertDown,
                             std::abs(object.inversion)});
        }
        steps.insert(steps.end(), shape.begin(), shape.end());
        pitches = voiced(base, steps);
    }
    if (!pitches)
    {
        return base;
    }
    std::ranges::sort(*pitches);
    return *pitches;
}

std::optional<Chord> nearestTensions(const ChordObject& object, std::span<const int> before,
                                     PitchRange within)
{
    if (!object.chord.altered || before.empty())
    {
        return std::nullopt;
    }
    std::optional<Chord> best;
    int least = 0;
    for (const auto tensions : usualTensions())
    {
        auto tried = object;
        tried.chord = withTensions(object.chord, tensions).value();
        const int distance = voicingDistance(before, chordObjectPitches(tried, before, within));
        if (!best || distance < least)
        {
            least = distance;
            best = std::move(tried.chord);
        }
    }
    return best;
}

std::vector<std::vector<int>> chordObjectVoicings(std::span<const ChordObject> objects,
                                                  PitchRange within)
{
    std::vector<std::vector<int>> voicings;
    voicings.reserve(objects.size());
    std::vector<int> before;
    for (const auto& object : objects)
    {
        voicings.push_back(chordObjectPitches(object, before, within));
        if (!object.muted)
        {
            before = voicings.back();
        }
    }
    return voicings;
}

std::size_t ledOutside(std::span<const ChordObject> objects, PitchRange within)
{
    const auto voicings = chordObjectVoicings(objects, within);
    std::size_t outside = 0;
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].nearest && hasChordBefore(objects, i) && !voicings[i].empty() &&
            within.outside(voicings[i].front(), voicings[i].back()) > 0)
        {
            ++outside;
        }
    }
    return outside;
}

std::vector<Event> chordObjectNotes(std::span<const ChordObject> objects, PitchRange within)
{
    std::vector<Event> notes;
    const auto voicings = chordObjectVoicings(objects, within);
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        const auto& object = objects[i];
        if (object.muted)
        {
            continue;
        }
        for (const int pitch : voicings[i])
        {
            notes.push_back(
                {object.start, Note{static_cast<std::uint8_t>(pitch),
                                    static_cast<std::uint8_t>(object.velocity), object.length}});
        }
    }
    return notes;
}

namespace
{

Tick endOf(const Event& event)
{
    const auto* note = std::get_if<Note>(&event.data);
    return event.tick + (note != nullptr ? note->duration : 0);
}

} // namespace

bool hasChordBefore(std::span<const ChordObject> objects, std::size_t index)
{
    return std::ranges::any_of(objects.first(index),
                               [](const ChordObject& object) { return !object.muted; });
}

std::vector<ChordLinks> chordLinks(std::span<const ChordObject> objects)
{
    std::vector<ChordLinks> links(objects.size());
    std::optional<std::size_t> before; // the last one heard, which the next is led from
    for (std::size_t i = 0; i < objects.size(); ++i)
    {
        if (objects[i].nearest && before)
        {
            links[i].led = true;
            links[*before].leads = true;
        }
        if (!objects[i].muted)
        {
            before = i;
        }
    }
    return links;
}

std::optional<ChordObject> unledAs(ChordObject object, std::span<const int> pitches)
{
    object.nearest = false;
    for (const int inversion : {0, 1, -1, 2, -2, 3, -3})
    {
        object.inversion = inversion;
        const auto plays = [&](int registerPitch)
        {
            object.registerPitch = registerPitch;
            return std::ranges::equal(chordObjectPitches(object, {}), pitches);
        };
        // Its own register where that does, and otherwise its bass's pitch.
        if (plays(object.registerPitch))
        {
            return object;
        }
        const int own = object.registerPitch;
        for (int at = 0; at < 128; ++at)
        {
            const auto base = baseVoicing(object.chord, at);
            if (!base.empty() && base.front() == at && plays(at))
            {
                return object;
            }
        }
        object.registerPitch = own;
    }
    return std::nullopt;
}

BakedNotes insertBaked(EventList& own, std::vector<Event> baked)
{
    std::vector<Event> kept{own.all().begin(), own.all().end()};
    std::vector<bool> gone(kept.size(), false);
    std::vector<Event> added;
    BakedNotes done;
    const auto until = [](Event& event, Tick tick)
    { std::get<Note>(event.data).duration = tick - event.tick; };
    for (auto& event : baked)
    {
        const int pitch = std::get<Note>(event.data).pitch;
        std::vector<std::size_t> over;
        for (std::size_t i = 0; i < kept.size() && kept[i].tick < endOf(event); ++i)
        {
            const auto* note = std::get_if<Note>(&kept[i].data);
            if (note != nullptr && !gone[i] && note->pitch == pitch &&
                (kept[i].tick == event.tick || endOf(kept[i]) > event.tick))
            {
                over.push_back(i);
            }
        }
        if (over.empty())
        {
            added.push_back(std::move(event));
            continue;
        }
        ++done.fitted;
        // Left out before anything is cut to make room for it.
        const bool dropped =
            std::ranges::any_of(over,
                                [&](std::size_t i)
                                {
                                    const bool sameHearing = kept[i].muted == event.muted;
                                    return sameHearing ? kept[i].tick == event.tick
                                                       : event.muted && kept[i].tick <= event.tick;
                                });
        if (dropped)
        {
            continue;
        }
        for (const auto i : over)
        {
            auto& other = kept[i];
            if (other.tick < event.tick)
            {
                until(other, event.tick);
            }
            else if (other.muted && !event.muted)
            {
                gone[i] = true;
            }
            else if (other.tick < endOf(event))
            {
                until(event, other.tick);
            }
        }
        added.push_back(std::move(event));
    }
    EventList result;
    for (std::size_t i = 0; i < kept.size(); ++i)
    {
        if (!gone[i])
        {
            result.insert(std::move(kept[i]));
        }
    }
    for (auto& event : added)
    {
        ++done.notes;
        done.muted += event.muted ? 1 : 0;
        result.insert(std::move(event));
    }
    own = std::move(result);
    return done;
}

bool transposeChordObject(ChordObject& object, int semitones)
{
    const int to = object.registerPitch + semitones;
    if (to < 0 || to > 127)
        return false;
    object.registerPitch = to;
    object.chord = transposedChord(object.chord, semitones);
    return true;
}

bool transposeChordObjectInKey(ChordObject& object, const Key& key, int degrees, OwnChords own)
{
    const auto place = key.place(object.registerPitch);
    const int to = key.pitchOf(place.degree + degrees) + place.above;
    if (to < 0 || to > 127)
        return false;
    object.registerPitch = to;
    object.chord = transposedChordInKey(object.chord, key, degrees, own);
    return true;
}

bool changeChordObjectMode(ChordObject& object, const Key& from, const Key& to, OwnChords own)
{
    const int moved = pitchInMode(object.registerPitch, from, to);
    if (moved < 0 || moved > 127)
        return false;
    object.registerPitch = moved;
    object.chord = chordInMode(object.chord, from, to, own);
    return true;
}

std::string_view toString(ChordObject::Shape shape)
{
    for (const auto& [which, name] : kShapeNames)
    {
        if (which == shape)
        {
            return name;
        }
    }
    return "none";
}

std::optional<ChordObject::Shape> parseChordShape(std::string_view text)
{
    std::string lower;
    for (const char c : text)
    {
        lower += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    for (const auto& [which, name] : kShapeNames)
    {
        if (name == lower)
        {
            return which;
        }
    }
    return std::nullopt;
}

} // namespace modal::core
