// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/chord_substitutes.hpp>

#include <algorithm>
#include <array>
#include <bitset>
#include <cstddef>
#include <cstdlib>
#include <string_view>
#include <utility>

namespace modal::core
{

namespace
{

using Kind = ChordSubstitute::Kind;
using Classes = std::bitset<12>;

constexpr std::size_t kMostColours = 6;

int pitchClass(int pitch)
{
    return (pitch % 12 + 12) % 12;
}

// A chord's pitch classes counted from a note, its bass left out.
Classes classesFrom(const Chord& chord, int note)
{
    Classes classes;
    classes.set(static_cast<std::size_t>(pitchClass(chord.root - note)));
    for (const int above : chord.above)
    {
        classes.set(static_cast<std::size_t>(pitchClass(chord.root + above - note)));
    }
    return classes;
}

bool has(const Chord& chord, int semitones)
{
    return classesFrom(chord, chord.root)[static_cast<std::size_t>(semitones)];
}

bool sameChord(const Chord& a, const Chord& b)
{
    return a.root == b.root && a.bass == b.bass && classesFrom(a, 0) == classesFrom(b, 0);
}

bool hasSeventh(const Chord& chord)
{
    return has(chord, 10) || has(chord, 11);
}

// Whether the key's own chord on a note has a minor third.
bool minorOn(const Key& key, int note)
{
    return key.holds(60 + note + 3) && !key.holds(60 + note + 4);
}

// What a chord does, which says what can stand in for it.
enum class Family : std::uint8_t
{
    Major,
    Minor,
    Dominant,
    HalfDiminished,
    Diminished,
};

Family familyOf(const Chord& chord, const Key* key)
{
    if (has(chord, 4))
    {
        // A plain major chord on the key's fifth is its dominant as much as one with its seventh.
        const bool fifth = key && chord.root == pitchClass(key->tonic + 7) &&
                           key->holds(60 + chord.root + 10) && !has(chord, 11);
        return has(chord, 10) || fifth ? Family::Dominant : Family::Major;
    }
    if (has(chord, 3))
    {
        return !has(chord, 6) || has(chord, 7) ? Family::Minor
               : has(chord, 10)                ? Family::HalfDiminished
                                               : Family::Diminished;
    }
    // With no third, as a sus chord, the one the key has there.
    return key && minorOn(*key, chord.root) ? Family::Minor
           : has(chord, 10)                 ? Family::Dominant
                                            : Family::Major;
}

// A chord by its root's letter and semitones above another's: a third above C as 2 and 4. Where
// that would be E#, Cb or a double sharp or flat, or the note is in the key, as usually spelled.
Chord chordAt(const Chord& from, int letters, int semitones, std::string_view quality,
              const Key* key)
{
    constexpr std::string_view kLetters = "CDEFGAB";
    constexpr std::array<int, 7> kNaturals{0, 2, 4, 5, 7, 9, 11};
    constexpr std::array<std::string_view, 12> kUsual{"C",  "Db", "D",  "Eb", "E",  "F",
                                                      "F#", "G",  "Ab", "A",  "Bb", "B"};
    const int note = pitchClass(from.root + semitones);
    std::string name{kUsual[static_cast<std::size_t>(note)]};
    if (key && key->holds(60 + note))
    {
        name = pitchClassName(note, key);
    }
    else if (std::ranges::find(kNaturals, note) == kNaturals.end())
    {
        const auto letter =
            (kLetters.find(from.rootName[0]) + static_cast<std::size_t>(letters)) % 7;
        const int accidental = pitchClass(note - kNaturals[letter] + 6) - 6;
        if (std::abs(accidental) == 1)
        {
            name = std::string{kLetters[letter]} + (accidental > 0 ? "#" : "b");
        }
    }
    return parseChord(name + std::string{quality}).value();
}

// How far a chord's notes are from another's, on average, each to the nearest, both ways.
double distance(const Chord& a, const Chord& b)
{
    const auto oneWay = [](const Classes& from, const Classes& to)
    {
        int total = 0;
        for (int note = 0; note < 12; ++note)
        {
            if (!from[static_cast<std::size_t>(note)])
            {
                continue;
            }
            int away = 0;
            while (!to[static_cast<std::size_t>(pitchClass(note + away))] &&
                   !to[static_cast<std::size_t>(pitchClass(note - away))])
            {
                ++away;
            }
            total += away;
        }
        return static_cast<double>(total) / static_cast<double>(from.count());
    };
    const auto ofA = classesFrom(a, 0);
    const auto ofB = classesFrom(b, 0);
    return oneWay(ofA, ofB) + oneWay(ofB, ofA);
}

class Finder
{
public:
    Finder(const Chord& chord, const ChordSurroundings& around)
        : chord_{chord}
        , around_{around}
        , key_{around.key}
        , family_{familyOf(chord, around.key)}
    {
    }

    std::vector<ChordSubstitute> find()
    {
        colours();
        sharing();
        if (family_ == Family::Dominant)
        {
            add(Kind::Tritone, chordAt(chord_, 4, 6, "7", key_), "tritone sub of " + name(chord_));
        }
        borrowed();
        following();
        leading();
        const auto move = [&](const ChordSubstitute& each)
        {
            return (around_.before ? distance(*around_.before, each.chord) : 0.0) +
                   (around_.after ? distance(each.chord, *around_.after) : 0.0);
        };
        std::ranges::stable_sort(
            found_, [&](const ChordSubstitute& a, const ChordSubstitute& b)
            { return a.kind != b.kind ? a.kind < b.kind : move(a) < move(b); });
        return std::move(found_);
    }

private:
    std::string name(const Chord& chord) const { return chordText(chord, key_, around_.own); }

    bool add(Kind kind, Chord chord, std::string reason)
    {
        const auto same = [&](const Chord* other) { return other && sameChord(*other, chord); };
        if (same(&chord_) || same(around_.before) || same(around_.after) ||
            std::ranges::any_of(found_, [&](const ChordSubstitute& each)
                                { return sameChord(each.chord, chord); }))
        {
            return false;
        }
        ChordSubstitute substitute{std::move(chord), kind, std::move(reason), std::nullopt,
                                   std::nullopt};
        if (around_.before)
        {
            substitute.before = chordMove(*around_.before, substitute.chord);
        }
        if (around_.after)
        {
            substitute.after = chordMove(substitute.chord, *around_.after);
        }
        found_.push_back(std::move(substitute));
        return true;
    }

    bool rootInKey() const { return key_ && key_->holds(60 + chord_.root); }

    // Whether a colour adds only the key's notes to the chord.
    bool staysInKey(const Chord& colour) const
    {
        if (!rootInKey())
        {
            return true;
        }
        const auto added = classesFrom(colour, 0) & ~classesFrom(chord_, 0);
        for (int note = 0; note < 12; ++note)
        {
            if (added[static_cast<std::size_t>(note)] && !key_->holds(60 + note))
            {
                return false;
            }
        }
        return true;
    }

    // The likeliest first, as only so many are offered.
    std::vector<std::string_view> colourNames() const
    {
        switch (family_)
        {
        case Family::Major:
        {
            if (has(chord_, 8) && !has(chord_, 7))
            {
                return {"", "aug", "Maj7#5", "7#5", "Maj7"};
            }
            std::vector<std::string_view> names{"", "Maj7", "add9", "6"};
            if (rootInKey())
            {
                names.insert(names.end(), {"7", "9"}); // left out again where not in the key
            }
            names.insert(names.end(), {"sus2", "sus4", "Maj9", "69"});
            return names;
        }
        case Family::Minor:
        {
            std::vector<std::string_view> names{"m",     "m7", "m9",   "m11",
                                                "7sus4", "m6", "sus4", "madd9"};
            if (rootInKey())
            {
                names.push_back("mMaj7");
            }
            return names;
        }
        case Family::Dominant:
            // Into a minor chord, the tensions of its own key.
            if (resolvesToMinor())
            {
                return {"7", "7b9", "7alt", "7b13", "7#9", "7sus4", ""};
            }
            return {"7", "9", "13", "7sus4", "7b9", "7alt", ""};
        case Family::HalfDiminished:
        case Family::Diminished:
            return {"m7b5", "dim7", "dim"};
        }
        return {};
    }

    // Whether a dominant's chord to come home to, a fourth above it, is minor: as the next one
    // is, if it's that, or the key's own.
    bool resolvesToMinor() const
    {
        if (around_.after && around_.after->root == pitchClass(chord_.root + 5))
        {
            return familyOf(*around_.after, key_) == Family::Minor;
        }
        return key_ && minorOn(*key_, pitchClass(chord_.root + 5));
    }

    void colours()
    {
        const bool slash = chord_.bass != chord_.root;
        const bool inverted = has(chord_, pitchClass(chord_.bass - chord_.root));
        const bool anyNotes = family_ == Family::Dominant || family_ == Family::HalfDiminished ||
                              family_ == Family::Diminished;
        std::size_t count = 0;
        for (const auto quality : colourNames())
        {
            auto colour = parseChord(chord_.rootName + std::string{quality} +
                                     (slash ? "/" + chord_.bassName : std::string{}))
                              .value();
            // Not over a bass that was one of the chord's notes and isn't one of these, as
            // Csus4/E is no inversion.
            if ((inverted && !has(colour, pitchClass(colour.bass - colour.root))) ||
                (!anyNotes && !staysInKey(colour)))
            {
                continue;
            }
            if (add(Kind::Colour, std::move(colour), "same root") && ++count == kMostColours)
            {
                return;
            }
        }
    }

    // Whether every note of the chord is in the key, and the key has seven, so that two of its
    // degrees are a third.
    bool inKey() const
    {
        return rootInKey() && key_->scale.steps.size() == 7 &&
               std::ranges::all_of(chord_.above, [&](int above)
                                   { return key_->holds(60 + chord_.root + above); });
    }

    // The chord's own third-stacked triad or seventh, without its tensions.
    std::string_view plainQuality() const
    {
        const bool seventh = hasSeventh(chord_);
        switch (family_)
        {
        case Family::Major:
            return seventh ? "Maj7" : "";
        case Family::Minor:
            return seventh ? "m7" : "m";
        case Family::Dominant:
            return seventh ? "7" : "";
        case Family::HalfDiminished:
            return "m7b5";
        case Family::Diminished:
            break;
        }
        return "dim";
    }

    void sharing()
    {
        const bool seventh = hasSeventh(chord_);
        const std::string_view minor = seventh ? "m7" : "m";
        const std::string_view major = seventh ? "Maj7" : "";
        std::optional<Chord> above;
        std::optional<Chord> below;
        if (family_ == Family::Diminished)
        {
            below = chordAt(chord_, 5, -4, "7", key_); // the dominant it's the top of
        }
        else if (inKey())
        {
            const auto plain = parseChord(chord_.rootName + std::string{plainQuality()}).value();
            above = transposedChordInKey(plain, *key_, 2);
            below = transposedChordInKey(plain, *key_, -2);
        }
        else if (family_ == Family::Major)
        {
            above = chordAt(chord_, 2, 4, minor, key_);
            below = chordAt(chord_, 5, -3, minor, key_);
        }
        else if (family_ == Family::Minor)
        {
            above = chordAt(chord_, 2, 3, major, key_);
            below = chordAt(chord_, 5, -4, major, key_);
        }
        else if (family_ == Family::Dominant)
        {
            above = chordAt(chord_, 2, 4, seventh ? "m7b5" : "dim", key_);
        }
        else
        {
            above = chordAt(chord_, 2, 3, "m7", key_);
            below = chordAt(chord_, 5, -4, "7", key_);
        }
        if (above)
        {
            const bool relative = family_ == Family::Minor && has(*above, 4) &&
                                  above->root == pitchClass(chord_.root + 3);
            add(Kind::Shares, std::move(*above), relative ? "relative major" : "a third above");
        }
        // A dominant's third below hasn't its leading note's pull, so isn't offered.
        if (below && family_ != Family::Dominant)
        {
            const bool relative = family_ == Family::Major && has(*below, 3) &&
                                  below->root == pitchClass(chord_.root - 3);
            add(Kind::Shares, std::move(*below), relative ? "relative minor" : "a third below");
        }
    }

    void borrowed()
    {
        if (!inKey())
        {
            return;
        }
        const auto parallel = parseKey(
            key_->tonicName + (minorOn(*key_, key_->tonic) ? " major" : " minor"), builtInScales());
        if (parallel)
        {
            add(Kind::Borrowed, chordInMode(chord_, *key_, *parallel, around_.own),
                "from " + parallel->text());
        }
    }

    void following()
    {
        if (!around_.before)
        {
            return;
        }
        const Chord& before = *around_.before;
        const auto family = familyOf(before, key_);
        const auto from = name(before);
        const bool seventh = hasSeventh(chord_);
        const std::string_view minor = seventh ? "m7" : "m";
        const std::string_view major = seventh ? "Maj7" : "";
        if (family == Family::Dominant || family == Family::Diminished)
        {
            // Home from a dominant is a fourth up, and from a diminished chord a semitone.
            const bool dominant = family == Family::Dominant;
            const auto fromHome = [&](int letters, int semitones, std::string_view quality)
            {
                return chordAt(before, letters + (dominant ? 3 : 1), semitones + (dominant ? 5 : 1),
                               quality, key_);
            };
            const int home = fromHome(0, 0, "").root;
            const bool toMinor =
                key_ ? minorOn(*key_, home) : chord_.root == home && family_ == Family::Minor;
            add(Kind::Follows, fromHome(0, 0, toMinor ? minor : major),
                "where " + from + " resolves");
            add(Kind::Follows, fromHome(0, 0, toMinor ? major : minor),
                "where " + from + " resolves, but " + (toMinor ? "major" : "minor"));
            add(Kind::Follows, toMinor ? fromHome(5, 8, major) : fromHome(5, 9, minor),
                "deceptive, after " + from);
        }
        else if (family == Family::Minor || family == Family::HalfDiminished)
        {
            // A ii goes to its V where that's the key's own, or the next chord is their I.
            auto fifth = chordAt(before, 3, 5, "7", key_);
            const bool resolves =
                around_.after && around_.after->root == pitchClass(before.root + 10);
            const bool ofKey = key_ && fifth.root == pitchClass(key_->tonic + 7);
            if (resolves || ofKey)
            {
                add(Kind::Follows, std::move(fifth), "ii\xE2\x80\x93V after " + from);
            }
        }
        if (around_.after && around_.after->root == pitchClass(before.root - 2))
        {
            add(Kind::Follows, chordAt(before, 0, -1, "dim7", key_),
                "passing from " + from + " to " + name(*around_.after));
        }
    }

    void leading()
    {
        if (!around_.after)
        {
            return;
        }
        const Chord& after = *around_.after;
        const auto family = familyOf(after, key_);
        if (family == Family::Diminished || family == Family::HalfDiminished)
        {
            return; // not a chord to come home to
        }
        const auto to = name(after);
        const auto dominant = chordAt(after, 4, 7, "7", key_);
        add(Kind::Leads, dominant, "dominant of " + to);
        add(Kind::Leads, chordAt(after, 1, 1, "7", key_), "tritone sub of " + name(dominant));
        add(Kind::Leads, chordAt(after, 6, -1, "dim7", key_), "a semitone below " + to);
        if (family == Family::Dominant)
        {
            const bool toMinor = key_ && minorOn(*key_, pitchClass(after.root + 5));
            add(Kind::Leads, chordAt(after, 4, 7, toMinor ? "m7b5" : "m7", key_),
                "ii\xE2\x80\x93V into " + to);
        }
    }

    const Chord& chord_;
    const ChordSurroundings& around_;
    const Key* key_;
    Family family_;
    std::vector<ChordSubstitute> found_;
};

} // namespace

ChordMove chordMove(const Chord& from, const Chord& to)
{
    const int up = pitchClass(to.root - from.root);
    return {static_cast<int>((classesFrom(from, 0) & classesFrom(to, 0)).count()),
            up > 6 ? up - 12 : up};
}

std::vector<ChordSubstitute> chordSubstitutes(const Chord& chord, const ChordSurroundings& around)
{
    return Finder{chord, around}.find();
}

} // namespace modal::core
