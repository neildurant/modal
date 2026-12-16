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
    {
        phrase_.end = start.at;
        phrase_.last = start.nearest;
    }

    std::variant<Phrase, PhraseError> read()
    {
        auto result = readAll();
        tail_.struck = tiedNotes_;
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
            if (letterIndex(c) || c == 'r' || c == '<')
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
            else if (c == '|')
            {
                if (auto error = barCheck())
                {
                    return *error;
                }
            }
            else if (c == '>')
            {
                return fail(at_, "\"" + word(at_) + "\" closes a chord that wasn't opened with <");
            }
            else
            {
                return unreadable(at_);
            }
            tail_.open = atEnd() && !tied_ && c != '|';
        }
        if (tied_ && !start_.unfinished)
        {
            return fail(tiedAt_, "\"" + word(tiedAt_) + "\" is tied to nothing after it");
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

    // The space-separated word holding a place in the text, as a mistake is quoted.
    std::string word(std::size_t place) const
    {
        auto from = place;
        while (from > 0 && text_[from - 1] != ' ')
        {
            --from;
        }
        auto to = place;
        while (to < text_.size() && text_[to] != ' ')
        {
            ++to;
        }
        return std::string{text_.substr(from, to - from)};
    }
    std::size_t wordNumber(std::size_t place) const
    {
        std::size_t count = 0;
        bool inWord = false;
        for (std::size_t i = 0; i <= place && i < text_.size(); ++i)
        {
            const bool space = text_[i] == ' ';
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
        return fail(place, "Can't read \"" + word(place) + "\", the " + ordinal(wordNumber(place)) +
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
            return fail(begins, "\"" + word(begins) + "\" is " +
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
            return fail(begins, "\"" + word(begins) + "\": a length is 1, 2, 4, 8, 16, 32 or 64");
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
            return fail(begins, "\"" + word(begins) + "\": a " + (triplet ? "t" : "dot") +
                                    " goes after a length, as 8" + (triplet ? "t" : "."));
        }
        if (dots > 2 || (dots > 0 && triplet))
        {
            return fail(begins, "\"" + word(begins) + "\": dotted once or twice, or a triplet");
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
        if (tied_)
        {
            auto sorted = pitches;
            std::ranges::sort(sorted);
            if (sorted != tiedPitches_)
            {
                mendable_ = open || (atEnd() && !lengthGiven_ && text_.back() != '>');
                return fail(begins, "\"" + word(begins) + "\" after a tie isn't the same note");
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
            return fail(begins, "\"" + word(begins) + "\" after a tie isn't the same note");
        }
        if (auto error = length())
        {
            return error;
        }
        elapsed_.add(length_);
        phrase_.end = now();
        tiedNotes_.clear();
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
                                                    : "";
                if (what.empty())
                {
                    if (std::isdigit(static_cast<unsigned char>(c)) != 0 || c == '~')
                    {
                        return fail(at_, "A chord's length and tie go after its >, as <c e g>2~");
                    }
                    return unreadable(at_);
                }
                return fail(at_, what + ": \"" + word(at_) + "\"");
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
                return fail(at_ - 1, "A chord has \"" + word(at_ - 1) + "\"'s note twice");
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
            return fail(begins, "A chord needs notes: \"" + word(begins) + "\"");
        }
        // The note after a chord goes from its first.
        step_ = *firstStep;
        if (auto error = length())
        {
            return error;
        }
        return strike(pitches, begins);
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
    std::vector<int> tiedPitches_;       // rising
    std::vector<std::size_t> tiedNotes_; // the last notes struck, lengthened by a tie
    std::size_t barChecks_ = 0;
    PhraseTail tail_;
    bool lengthGiven_ = false; // on the note being read
    bool mendable_ = false;    // the mistake found could be put right by typing on
};

} // namespace

std::variant<Phrase, PhraseError> readPhrase(std::string_view text, const PhraseStart& start)
{
    return Reader{text, start}.read();
}

} // namespace modal::core
