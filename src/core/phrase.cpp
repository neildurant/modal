// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/phrase.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <numeric>
#include <optional>
#include <utility>

namespace modal::core
{

namespace
{

constexpr std::array<int, 7> kNaturals{0, 2, 4, 5, 7, 9, 11}; // C D E F G A B
constexpr std::array<int, 12> kLetterOf{0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6};
constexpr std::array<int, 7> kLengths{1, 2, 4, 8, 16, 32, 64};
constexpr int kOctaveSteps = 7;

std::string ordinal(std::size_t n)
{
    const auto tens = n % 100;
    const char* suffix = tens >= 11 && tens <= 13 ? "th"
                         : n % 10 == 1            ? "st"
                         : n % 10 == 2            ? "nd"
                         : n % 10 == 3            ? "rd"
                                                  : "th";
    return std::to_string(n) + suffix;
}

std::optional<int> letterIndex(char c)
{
    static constexpr std::string_view kLetters = "cdefgab";
    const auto at = kLetters.find(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    if (at == std::string_view::npos)
    {
        return std::nullopt;
    }
    return static_cast<int>(at);
}

int floorDivide(int a, int b)
{
    return a / b - (a % b != 0 && (a < 0) != (b < 0) ? 1 : 0);
}

// Whether two chords have the same notes, however their roots and basses are spelled, as a tie
// joins them.
bool sameChord(const Chord& a, const Chord& b)
{
    return a.root == b.root && a.above == b.above && a.bass == b.bass && a.altered == b.altered;
}

// A note's place on the staff, by letter: its octave times seven and its letter.
int stepOf(int pitch)
{
    return (pitch / 12 - 1) * kOctaveSteps + kLetterOf[static_cast<std::size_t>(pitch % 12)];
}

// Time since the phrase's start, as a fraction of a whole note, so triplets don't drift.
struct Elapsed
{
    std::int64_t numerator = 0;
    std::int64_t denominator = 1;

    void add(NoteFraction length)
    {
        numerator = numerator * length.denominator() + length.numerator() * denominator;
        denominator *= length.denominator();
        const auto divisor = std::gcd(numerator, denominator);
        numerator /= divisor;
        denominator /= divisor;
    }
    Tick ticks(Ppqn ppqn) const
    {
        const Tick scaled = ppqn.whole() * numerator;
        return (2 * scaled + denominator) / (2 * denominator);
    }
};

class Reader
{
public:
    Reader(std::string_view text, const PhraseStart& start)
        : text_(text)
        , start_(start)
        , length_(start.length)
        , step_(stepOf(start.nearest))
        , quoted_(text.size(), false)
    {
        phrase_.end = start.at;
        phrase_.last = start.nearest;
        // A chord's name, quotes and all, is one word, spaces and all.
        for (auto open = text.find('"'); open != std::string_view::npos;)
        {
            const auto close = text.find('"', open + 1);
            const auto to = close == std::string_view::npos ? text.size() : close + 1;
            std::fill(quoted_.begin() + static_cast<std::ptrdiff_t>(open),
                      quoted_.begin() + static_cast<std::ptrdiff_t>(to), true);
            open = close == std::string_view::npos ? close : text.find('"', close + 1);
        }
    }

    std::variant<Phrase, PhraseError> read()
    {
        auto result = readAll();
        tail_.struck = tiedNotes_;
        tail_.chord = struckChord_;
        if (auto* error = std::get_if<PhraseError>(&result))
        {
            tail_.open = start_.unfinished && mendable_;
            error->tail = tail_;
        }
        else
        {
            std::get<Phrase>(result).tail = tail_;
        }
        return result;
    }

private:
    std::variant<Phrase, PhraseError> readAll()
    {
        if (!start_.unfinished && std::ranges::all_of(text_, [](char c) { return c == ' '; }))
        {
            return fail(0, "Nothing to enter: type notes, as c4 d e f");
        }
        while (skipSpaces())
        {
            const char c = text_[at_];
            if (letterIndex(c) || c == 'r' || c == '<' || c == '"')
            {
                tail_ = {.from = at_};
            }
            if (letterIndex(c))
            {
                if (auto error = note())
                {
                    return *error;
                }
            }
            else if (c == 'r')
            {
                if (auto error = rest())
                {
                    return *error;
                }
            }
            else if (c == '<')
            {
                if (auto error = chord())
                {
                    return *error;
                }
            }
            else if (c == '"')
            {
                if (auto error = named())
                {
                    return *error;
                }
            }
            else if (c == '|')
            {
                if (auto error = barCheck())
                {
                    return *error;
                }
            }
            else if (c == '>')
            {
                return fail(at_, quoted(at_) + " closes a chord that wasn't opened with <");
            }
            else
            {
                return unreadable(at_);
            }
            tail_.open = atEnd() && !tied_ && c != '|';
        }
        if (tied_ && !start_.unfinished)
        {
            return fail(tiedAt_, quoted(tiedAt_) + " is tied to nothing after it");
        }
        return std::move(phrase_);
    }

    struct Head
    {
        int pitch = 0;
        int step = 0;
    };

    bool skipSpaces()
    {
        while (at_ < text_.size() && text_[at_] == ' ')
        {
            ++at_;
        }
        return at_ < text_.size();
    }
    bool atEnd() const { return at_ == text_.size(); }
    bool peek(char c) const { return at_ < text_.size() && text_[at_] == c; }
    bool separates(std::size_t place) const { return text_[place] == ' ' && !quoted_[place]; }

    // The space-separated word holding a place in the text, as a mistake is quoted.
    std::string word(std::size_t place) const
    {
        auto from = place;
        while (from > 0 && !separates(from - 1))
        {
            --from;
        }
        auto to = place;
        while (to < text_.size() && !separates(to))
        {
            ++to;
        }
        return std::string{text_.substr(from, to - from)};
    }
    // The word in quotes, as a mistake is quoted, unless it's a chord's name, already in them.
    std::string quoted(std::size_t place) const
    {
        auto said = word(place);
        return said.starts_with('"') ? said : "\"" + said + "\"";
    }
    std::size_t wordNumber(std::size_t place) const
    {
        std::size_t count = 0;
        bool inWord = false;
        for (std::size_t i = 0; i <= place && i < text_.size(); ++i)
        {
            const bool space = separates(i);
            if (!space && !inWord)
            {
                ++count;
            }
            inWord = !space;
        }
        return count;
    }
    static PhraseError fail(std::size_t place, std::string message)
    {
        return {.message = std::move(message), .at = place};
    }
    PhraseError unreadable(std::size_t place) const
    {
        return fail(place, "Can't read " + quoted(place) + ", the " + ordinal(wordNumber(place)) +
                               " in the phrase");
    }

    // A letter, a sharp or flat, and octave marks, placed nearest the note before.
    std::variant<Head, PhraseError> head()
    {
        const auto begins = at_;
        const int letter = *letterIndex(text_[at_++]);
        int accidental = 0;
        if (peek('#'))
        {
            accidental = 1;
            ++at_;
        }
        else if (peek('b'))
        {
            accidental = -1;
            ++at_;
        }
        const int up =
            ((letter - step_ % kOctaveSteps) % kOctaveSteps + kOctaveSteps) % kOctaveSteps;
        int step = step_ + (up <= 3 ? up : up - kOctaveSteps);
        while (peek('\'') || peek(','))
        {
            step += text_[at_++] == '\'' ? kOctaveSteps : -kOctaveSteps;
        }
        const int octave = floorDivide(step, kOctaveSteps);
        const int pitch = (octave + 1) * 12 +
                          kNaturals[static_cast<std::size_t>(step - octave * kOctaveSteps)] +
                          accidental;
        if (pitch < 0 || pitch > 127)
        {
            mendable_ = atEnd(); // by an octave mark, or a sharp or flat
            return fail(begins, quoted(begins) + " is " +
                                    (pitch < 0 ? "below the lowest note, C-1"
                                               : "above the highest note, G9"));
        }
        return Head{.pitch = pitch, .step = step};
    }

    // A length after a note, a rest or a chord, if one's given, which then lasts.
    std::optional<PhraseError> length()
    {
        const auto begins = at_;
        int denominator = 0;
        while (at_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[at_])) != 0)
        {
            denominator = std::min(denominator * 10 + (text_[at_++] - '0'), 1000);
        }
        const bool given = at_ > begins;
        lengthGiven_ = given;
        if (given && std::ranges::find(kLengths, denominator) == kLengths.end())
        {
            mendable_ = atEnd() && (denominator == 3 || denominator == 6); // 32 or 64
            return fail(begins, quoted(begins) + ": a length is 1, 2, 4, 8, 16, 32 or 64");
        }
        int dots = 0;
        while (peek('.'))
        {
            ++dots;
            ++at_;
        }
        const bool triplet = peek('t');
        if (triplet)
        {
            ++at_;
        }
        if (!given && (dots > 0 || triplet))
        {
            return fail(begins, quoted(begins) + ": a " + (triplet ? "t" : "dot") +
                                    " goes after a length, as 8" + (triplet ? "t" : "."));
        }
        if (dots > 2 || (dots > 0 && triplet))
        {
            return fail(begins, quoted(begins) + ": dotted once or twice, or a triplet");
        }
        if (given)
        {
            length_ = NoteFraction{1, denominator};
            for (int dot = 0; dot < dots; ++dot)
            {
                length_ = NoteFraction{length_.numerator() * 2 + 1, length_.denominator() * 2};
            }
            if (triplet)
            {
                length_ = length_.triplet();
            }
        }
        return std::nullopt;
    }

    // Where the next note goes.
    Tick now() const { return start_.at + elapsed_.ticks(start_.meter.ppqn()); }

    // Puts in the notes struck together, or lengthens those tied to them.
    std::optional<PhraseError> strike(const std::vector<int>& pitches, std::size_t begins,
                                      bool open = false)
    {
        const auto at = now();
        auto after = elapsed_;
        after.add(length_);
        const auto ends = start_.at + after.ticks(start_.meter.ppqn());
        if (tied_ && tiedChord_)
        {
            return fail(begins, quoted(begins) + " after a tie isn't the same chord");
        }
        if (tied_)
        {
            auto sorted = pitches;
            std::ranges::sort(sorted);
            if (sorted != tiedPitches_)
            {
                mendable_ = open || (atEnd() && !lengthGiven_ && text_.back() != '>');
                return fail(begins, quoted(begins) + " after a tie isn't the same note");
            }
            for (const auto i : tiedNotes_)
            {
                auto& event = phrase_.notes[i];
                std::get<Note>(event.data).duration = ends - event.tick;
            }
        }
        else
        {
            tiedNotes_.clear();
            for (const int pitch : pitches)
            {
                tiedNotes_.push_back(phrase_.notes.size());
                phrase_.notes.push_back({.tick = at,
                                         .data = Note{.pitch = static_cast<std::uint8_t>(pitch),
                                                      .velocity = start_.velocity,
                                                      .duration = ends - at}});
            }
        }
        tied_ = false;
        chordRegister_.reset();
        struckChord_.reset();
        if (open)
        {
            return std::nullopt; // an unfinished chord stays where it starts
        }
        elapsed_ = after;
        phrase_.end = ends;
        if (peek('~'))
        {
            tied_ = true;
            tiedAt_ = at_++;
            tiedChord_.reset();
            tiedPitches_ = pitches;
            std::ranges::sort(tiedPitches_);
        }
        return std::nullopt;
    }

    std::optional<PhraseError> note()
    {
        const auto begins = at_;
        auto placed = head();
        if (auto* error = std::get_if<PhraseError>(&placed))
        {
            return *error;
        }
        const auto [pitch, step] = std::get<Head>(placed);
        if (auto error = length())
        {
            return error;
        }
        step_ = step;
        phrase_.last = pitch;
        return strike({pitch}, begins);
    }

    std::optional<PhraseError> rest()
    {
        const auto begins = at_++;
        if (tied_)
        {
            return fail(begins, quoted(begins) + " after a tie isn't the same " +
                                    (tiedChord_ ? "chord" : "note"));
        }
        if (auto error = length())
        {
            return error;
        }
        elapsed_.add(length_);
        phrase_.end = now();
        tiedNotes_.clear();
        struckChord_.reset();
        return std::nullopt;
    }

    std::optional<PhraseError> chord()
    {
        const auto begins = at_++;
        std::vector<int> pitches;
        std::optional<int> firstStep;
        while (skipSpaces() && !peek('>'))
        {
            const char c = text_[at_];
            if (!letterIndex(c))
            {
                const std::string what = c == '<'   ? "A chord can't hold another"
                                         : c == 'r' ? "A chord holds notes, not rests"
                                         : c == '"' ? "A chord's name can't go inside < >"
                                                    : "";
                if (what.empty())
                {
                    if (std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '~')
                    {
                        return fail(at_, "A chord's length and tie go after its >, as <c e g>2~");
                    }
                    return unreadable(at_);
                }
                return fail(at_, what + ": " + quoted(at_));
            }
            auto placed = head();
            if (auto* error = std::get_if<PhraseError>(&placed))
            {
                return *error;
            }
            const auto [pitch, step] = std::get<Head>(placed);
            if (std::ranges::find(pitches, pitch) != pitches.end())
            {
                mendable_ = atEnd();
                return fail(at_ - 1, "A chord has " + quoted(at_ - 1) + "'s note twice");
            }
            pitches.push_back(pitch);
            step_ = step;
            if (!firstStep)
            {
                firstStep = step;
                phrase_.last = pitch;
            }
        }
        if (!peek('>'))
        {
            if (start_.unfinished)
            {
                tail_.unclosed = true;
                if (firstStep)
                {
                    step_ = *firstStep;
                }
                return pitches.empty() ? std::nullopt : strike(pitches, begins, true);
            }
            return fail(begins, "The chord \"" + std::string{text_.substr(begins)} +
                                    "\" isn't closed with >");
        }
        ++at_;
        if (pitches.empty())
        {
            return fail(begins, "A chord needs notes: " + quoted(begins));
        }
        // The note after a chord goes from its first.
        step_ = *firstStep;
        if (auto error = length())
        {
            return error;
        }
        return strike(pitches, begins);
    }

    // A chord's name in quotes, made a chord object, with octave marks moving its register and a
    // length, as after a note.
    std::optional<PhraseError> named()
    {
        const auto begins = at_++;
        const auto closes = text_.find('"', at_);
        if (closes == std::string_view::npos)
        {
            if (start_.unfinished)
            {
                tail_.naming = true; // nothing yet: it's heard once it's closed
                tiedNotes_.clear();
                struckChord_.reset();
                at_ = text_.size();
                return std::nullopt;
            }
            return fail(begins, "The chord's name " + std::string{text_.substr(begins)} +
                                    " isn't closed with \"");
        }
        auto name = text_.substr(at_, closes - at_);
        at_ = closes + 1;
        while (!name.empty() && name.front() == ' ')
        {
            name.remove_prefix(1);
        }
        while (!name.empty() && name.back() == ' ')
        {
            name.remove_suffix(1);
        }
        if (name.empty())
        {
            return fail(begins, "A chord's name goes between the quotes, as \"Am7\"");
        }
        const auto chord = parseChord(name, start_.own);
        if (!chord)
        {
            return fail(begins, "Can't read \"" + std::string{name} + "\" as a chord, the " +
                                    ordinal(wordNumber(begins)) + " in the phrase");
        }
        // After a chord, its register, so a progression doesn't climb; otherwise the note before.
        int registerPitch = chordRegister_.value_or(phrase_.last);
        while (peek('\'') || peek(','))
        {
            registerPitch += text_[at_++] == '\'' ? 12 : -12;
        }
        if (registerPitch < 0 || registerPitch > 127)
        {
            mendable_ = atEnd(); // by an octave mark the other way
            return fail(begins, quoted(begins) + " is " +
                                    (registerPitch < 0 ? "below the lowest note, C-1"
                                                       : "above the highest note, G9"));
        }
        if (auto error = length())
        {
            return error;
        }

        const auto at = now();
        auto after = elapsed_;
        after.add(length_);
        const auto ends = start_.at + after.ticks(start_.meter.ppqn());
        std::size_t index = phrase_.chords.size();
        if (tied_)
        {
            if (!tiedChord_ || !sameChord(phrase_.chords[*tiedChord_].chord, *chord))
            {
                return fail(begins, quoted(begins) + " after a tie isn't the same " +
                                        (tiedChord_ ? "chord" : "note"));
            }
            index = *tiedChord_;
            auto& object = phrase_.chords[index];
            object.length = ends - object.start;
            registerPitch = object.registerPitch;
        }
        else
        {
            phrase_.chords.push_back({.start = at,
                                      .length = ends - at,
                                      .chord = *chord,
                                      .registerPitch = registerPitch,
                                      .velocity = start_.velocity});
        }
        tied_ = false;
        tiedNotes_.clear();
        struckChord_ = index;
        chordRegister_ = registerPitch;
        elapsed_ = after;
        phrase_.end = ends;
        // A note after it goes from its lowest note.
        const auto voicing = baseVoicing(phrase_.chords[index].chord, registerPitch);
        const int lowest = voicing.empty() ? registerPitch : voicing.front();
        step_ = stepOf(lowest);
        phrase_.last = lowest;
        if (peek('~'))
        {
            tied_ = true;
            tiedAt_ = at_++;
            tiedChord_ = index;
            tiedPitches_.clear();
        }
        return std::nullopt;
    }

    std::optional<PhraseError> barCheck()
    {
        const auto begins = at_++;
        ++barChecks_;
        const auto tick = now();
        const auto& meter = start_.meter;
        const auto bar = meter.toBarBeatTick(tick).bar;
        const auto from = meter.barStart(bar);
        if (tick == from)
        {
            return std::nullopt;
        }
        const auto next = meter.barStart(bar + 1);
        const bool into = tick - from <= next - tick;
        const auto off = into ? tick - from : next - tick;
        return fail(begins, "The " + ordinal(barChecks_) + " | is " +
                                toString(NoteFraction{off, meter.ppqn().whole()}) +
                                (into ? " into bar " + std::to_string(bar)
                                      : " short of bar " + std::to_string(bar + 1)));
    }

    std::string_view text_;
    const PhraseStart& start_;
    Phrase phrase_;
    std::size_t at_ = 0;
    NoteFraction length_;
    int step_; // the note before's place on the staff
    Elapsed elapsed_;
    bool tied_ = false;
    std::size_t tiedAt_ = 0;
    std::vector<int> tiedPitches_;           // rising
    std::vector<std::size_t> tiedNotes_;     // the last notes struck, lengthened by a tie
    std::optional<std::size_t> tiedChord_;   // a named chord a tie goes on from
    std::optional<std::size_t> struckChord_; // the last thing struck, if a named chord
    std::optional<int> chordRegister_;       // a named chord's, while it was the last pitched
    std::size_t barChecks_ = 0;
    PhraseTail tail_;
    bool lengthGiven_ = false; // on the note being read
    bool mendable_ = false;    // the mistake found could be put right by typing on
    std::vector<bool> quoted_; // within a chord's name, quotes and all
};

} // namespace

std::variant<Phrase, PhraseError> readPhrase(std::string_view text, const PhraseStart& start)
{
    return Reader{text, start}.read();
}

} // namespace modal::core
