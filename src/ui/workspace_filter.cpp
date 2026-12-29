// SPDX-License-Identifier: GPL-3.0-or-later

// Filter's settings panel (agreed 29 December 2026): a field for each thing a query can say of a
// note, what they'd delete shown as ghosts and counted before it's kept.

#include <modal/core/event_query.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/transforms.hpp>
#include <modal/ui/drum_maps.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

namespace
{

constexpr std::string_view kPitch = "Pitch";
constexpr std::string_view kVelocity = "Velocity";
constexpr std::string_view kLength = "Length";
constexpr std::string_view kKey = "Key";
constexpr std::string_view kDeletes = "Deletes";
constexpr std::string_view kAny = "any"; // what a field that asks nothing shows

// The fields as a query's terms are written, without vel and len, which the headings say; empty
// where a field asks nothing.
struct NoteTerms
{
    std::string pitch = {};
    std::string velocity = {};
    std::string length = {};
    std::string key = {};

    bool empty() const
    {
        return pitch.empty() && velocity.empty() && length.empty() && key.empty();
    }
    // The query they make, as / and :filter read it. A value or range alone is one to equal.
    std::string text() const
    {
        std::string all;
        const auto add = [&](std::string_view word, const std::string& term)
        {
            if (term.empty())
                return;
            const bool alone = !word.empty() && term.front() >= '0' && term.front() <= '9';
            all += (all.empty() ? "" : " ") + std::string{word} + (alone ? "=" : "") + term;
        };
        add("", pitch);
        add("vel", velocity);
        add("len", length);
        add("", key);
        return all;
    }
    std::string& at(std::string_view heading)
    {
        return heading == kPitch      ? pitch
               : heading == kVelocity ? velocity
               : heading == kLength   ? length
                                      : key;
    }
};

std::string lowered(std::string_view text)
{
    std::string lower{text};
    for (auto& c : lower)
        if (c >= 'A' && c <= 'Z')
            c = static_cast<char>(c - 'A' + 'a');
    return lower;
}

std::vector<std::string> words(std::string_view text)
{
    std::vector<std::string> found;
    while (true)
    {
        text.remove_prefix(std::min(text.find_first_not_of(' '), text.size()));
        if (text.empty())
            return found;
        const auto end = std::min(text.find(' '), text.size());
        found.emplace_back(text.substr(0, end));
        text.remove_prefix(end);
    }
}

// A term's comparison, as it's written, and what follows it.
std::pair<std::string_view, std::string_view> splitCompare(std::string_view term)
{
    const auto end = std::min(term.find_first_not_of("<>="), term.size());
    return {term.substr(0, end), term.substr(end)};
}

// A term without vel or len before it, nor an = that a value alone means as well.
std::string bareTerm(std::string_view term, std::string_view word)
{
    if (lowered(term).starts_with(word))
        term.remove_prefix(word.size());
    if (term.starts_with('='))
        term.remove_prefix(1);
    return std::string{term};
}

// A note query's text, which reads as one, as the panel's fields.
NoteTerms termsOf(std::string_view text, std::span<const core::Scale> scales)
{
    NoteTerms terms;
    const auto all = words(text);
    for (std::size_t i = 0; i < all.size(); ++i)
    {
        const auto word = lowered(all[i]);
        if (word == "inside" || word == "outside")
        {
            terms.key = word;
            if (i + 1 < all.size())
                terms.key += " " + all[++i];
            if (i + 1 < all.size() && core::findScale(all[i + 1], scales) != nullptr)
                terms.key += " " + all[++i];
        }
        else if (word.starts_with("vel"))
            terms.velocity = bareTerm(word, "vel");
        else if (word.starts_with("len"))
            terms.length = bareTerm(word, "len");
        else
            terms.pitch = all[i];
    }
    return terms;
}

std::optional<int> wholeNumber(std::string_view text)
{
    int value = 0;
    const auto* const end = text.data() + text.size();
    const auto [after, error] = std::from_chars(text.data(), end, value);
    if (text.empty() || error != std::errc{} || after != end)
        return std::nullopt;
    return value;
}

} // namespace

class FilterDraft final : public SettingsDraft
{
public:
    FilterDraft(Workspace& workspace, OperatorTarget target, NoteTerms terms,
                std::size_t openingKeys)
        : workspace_(workspace)
        , target_(std::move(target))
        , terms_(std::move(terms))
        , version_(workspace.document_.version())
        , openingKeys_(openingKeys)
    {
    }

    // The field to start on: the first that asks something, or else the first.
    std::string_view first()
    {
        for (const auto heading : {kPitch, kVelocity, kLength, kKey})
            if (!terms_.at(heading).empty())
                return heading;
        return kPitch;
    }

    // Shows the song without what matches; why not, where it can't be changed.
    std::optional<std::string> show()
    {
        auto& ws = workspace_;
        auto& document = ws.document_;
        ws.message_.clear();
        ws.refused_ = false;
        notes_ = matching_ = 0;
        const auto query = core::parseQuery(terms_.text(), ws.scales()).query;
        const auto ppqn = document.underlying().ppqn();
        auto result = document.underlying();
        {
            const Workspace::EditsInto into{ws, result};
            ws.changeEvents("Filter", target_,
                            [&](const core::EventList& events, const auto& part)
                            {
                                const auto takes = [&](const core::Event& event)
                                { return query && core::matches(*query, event.data, ppqn); };
                                for (const auto i : part.events)
                                {
                                    notes_ += events[i].isNote() ? 1U : 0U;
                                    matching_ += takes(events[i]) ? 1U : 0U;
                                }
                                return core::removed(events, part.events, takes);
                            });
        }
        std::optional<std::string> why;
        if (ws.refused_)
            why = ws.message_;
        ws.message_.clear();
        ws.refused_ = false;
        // Nothing matching, the song as it is, not even cut at the range's edges.
        if (why || matching_ == 0)
            result = document.underlying();
        auto shown = [document = &document, version = version_,
                      result = std::move(result)](const core::Song& song)
        { return document->version() == version ? result : song; };
        if (preview_)
            preview_.change(std::move(shown));
        else
            preview_ =
                document.holdPreview(core::Document::PreviewKind::Audition, std::move(shown));
        ws.refresh();
        return why;
    }

    Inspection inspection() const override
    {
        Inspection result{.kind = "Filter · " + target_.what, .fields = {}};
        const auto add =
            [&](std::string_view heading, const std::string& term, std::vector<std::string> choices)
        {
            const bool offers = !choices.empty();
            result.fields.push_back({.heading = std::string{heading},
                                     .value = term.empty() ? std::string{kAny} : term,
                                     .editable = true,
                                     .freeText = true,
                                     .choices = std::move(choices),
                                     .suggestions = offers});
        };
        add(kPitch, terms_.pitch, pitches());
        add(kVelocity, terms_.velocity, {});
        add(kLength, terms_.length, lengths());
        add(kKey, terms_.key, keys());
        result.fields.back().columns = 28; // outside F# harmonic-minor
        result.fields.push_back(
            {.heading = std::string{kDeletes},
             .value = std::to_string(matching_) + " of " + std::to_string(notes_)});
        return result;
    }

    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        const auto given = words(text);
        std::string term;
        for (const auto& word : given)
            term += (term.empty() ? "" : " ") + word;
        if (lowered(term) == kAny)
            term.clear();
        if (!term.empty())
        {
            if (auto why = read(heading, term))
                return why;
        }
        terms_.at(heading) = std::move(term);
        return show();
    }

    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        const auto& term = terms_.at(heading);
        auto next = heading == kPitch      ? steppedPitch(term, steps)
                    : heading == kVelocity ? steppedVelocity(term, steps)
                    : heading == kLength   ? steppedLength(term, steps)
                                           : steppedKey(term, steps);
        if (next == term)
            return std::nullopt;
        terms_.at(heading) = std::move(next);
        return show();
    }

    bool commit() override
    {
        auto& ws = workspace_;
        if (terms_.empty())
        {
            ws.refuse("Say what to delete first: a pitch, a velocity, a length or a key",
                      MessageKind::Warning);
            return false;
        }
        if (matching_ == 0)
        {
            ws.refuse("No notes match, so there's nothing to delete", MessageKind::Warning);
            return false;
        }
        const auto text = terms_.text();
        ws.message_.clear();
        ws.refused_ = false;
        ws.applyFilter({}, target_, text);
        if (ws.refused_)
            return false;
        if (!ws.repeat_.replaying && openingKeys_ > 0)
        {
            // Repeating takes the target again and applies the same query directly.
            ws.repeat_.changeKeys.resize(openingKeys_);
            ws.repeat_.changeSettings = Workspace::SettingsRepeat{"transform-filter", text};
        }
        return true;
    }

    std::string hint() const override
    {
        return "Tab moves · Space plays the song with it · Ctrl-Enter keeps · Esc cancels";
    }

    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while Filter was open; select it again";
    }

private:
    // What's typed in a field as its term; why not, where it isn't one.
    std::optional<std::string> read(std::string_view heading, std::string& term) const
    {
        const auto scales = workspace_.scales();
        const bool oneWord = term.find(' ') == std::string::npos;
        if (heading == kPitch)
        {
            const auto query = core::parseQuery(term, scales).query;
            if (oneWord && query && (query->pitch || query->pitchClass || query->pitches))
                return std::nullopt;
            // A MIDI number, or a drum's name, as / takes them.
            if (const auto number = wholeNumber(term); number && *number >= 0 && *number <= 127)
            {
                term = workspace_.targetPitchName(target_, *number);
                return std::nullopt;
            }
            if (const auto* map = workspace_.currentDrumMap())
            {
                const auto drums = matchingDrumPitches(*map, term);
                if (drums.size() == 1)
                {
                    term = workspace_.targetPitchName(target_, drums.front());
                    return std::nullopt;
                }
                if (drums.size() > 1)
                    return "More than one drum is called that: type more of its name, or its note";
            }
            return "Pitch takes a note, as C1, any octave of one, as C, or >A3 or A3-A5";
        }
        if (heading == kVelocity)
        {
            NoteTerms alone{.velocity = bareTerm(term, "vel")};
            if (!oneWord || !core::parseQuery(alone.text(), scales).query)
                return "Velocity takes a comparison, a value or a range, as <20, 64 or 60-90";
            term = std::move(alone.velocity);
            return std::nullopt;
        }
        if (heading == kLength)
        {
            NoteTerms alone{.length = bareTerm(term, "len")};
            if (!oneWord || !core::parseQuery(alone.text(), scales).query)
                return "Length takes a comparison or a length, as <1/32 or 1/8";
            term = std::move(alone.length);
            return std::nullopt;
        }
        const auto query = core::parseQuery(term, scales).query;
        const auto terms = termsOf(term, scales);
        if (!query || terms.key.empty() || !terms.pitch.empty() || !terms.velocity.empty() ||
            !terms.length.empty())
            return "Key takes inside or outside and a key, as outside D dorian";
        term = terms.key;
        return std::nullopt;
    }

    // Each note there, for the pitches' list and the lowest and the softest to step from.
    template <typename Use>
    void eachNote(Use use) const
    {
        const auto& song = workspace_.document_.underlying();
        for (const auto& part : target_.parts)
        {
            const auto events = core::targetEvents(song, part.target);
            for (const auto i : part.events)
                if (const auto* note = std::get_if<core::Note>(&(*events)[i].data))
                    use(*note);
        }
    }

    std::vector<std::string> pitches() const
    {
        std::array<bool, 128> there{};
        eachNote([&](const core::Note& note) { there[note.pitch] = true; });
        std::vector<std::string> found{std::string{kAny}};
        for (int pitch = 0; pitch < 128; ++pitch)
            if (there[static_cast<std::size_t>(pitch)])
                found.push_back(workspace_.targetPitchName(target_, pitch));
        return found;
    }

    static std::vector<std::string> lengths()
    {
        return {std::string{kAny}, "<1/64", "<1/32", "<1/16", "<1/8", "<1/4", "<1/2", "<1/1"};
    }

    // In and out of the key where the notes are, if the song says it.
    std::vector<std::string> keys() const
    {
        const auto& song = workspace_.document_.underlying();
        for (const auto& part : target_.parts)
        {
            if (part.events.empty())
                continue;
            const auto events = core::targetEvents(song, part.target);
            if (const auto* key =
                    core::spellingKey(song, part.target.track, (*events)[part.events.front()].tick))
                return {std::string{kAny}, "outside " + key->text(), "inside " + key->text()};
        }
        return {};
    }

    // Each step keeps the comparison, both ends of a range moving together; from any, to where
    // the notes there start.
    std::string steppedVelocity(std::string_view term, int steps) const
    {
        const auto step = [](int value, int by) { return std::clamp(value + by, 0, 127); };
        if (term.empty())
        {
            // Just at the softest, so each step up takes a little more.
            int softest = 127;
            eachNote([&](const core::Note& note)
                     { softest = std::min(softest, int{note.velocity}); });
            return "<" + std::to_string(softest);
        }
        const auto [compare, rest] = splitCompare(term);
        if (const auto dash = rest.find('-'); dash != std::string_view::npos)
        {
            const auto from = wholeNumber(rest.substr(0, dash));
            const auto to = wholeNumber(rest.substr(dash + 1));
            if (!from || !to)
                return std::string{term};
            const int by = std::clamp(steps, -std::min(*from, *to), 127 - std::max(*from, *to));
            return std::string{compare} + std::to_string(*from + by) + "-" +
                   std::to_string(*to + by);
        }
        const auto value = wholeNumber(rest);
        return value ? std::string{compare} + std::to_string(step(*value, steps))
                     : std::string{term};
    }

    std::string steppedPitch(std::string_view term, int steps) const
    {
        const auto name = [&](int pitch) { return workspace_.targetPitchName(target_, pitch); };
        if (term.empty())
        {
            int lowest = 127;
            eachNote([&](const core::Note& note) { lowest = std::min(lowest, int{note.pitch}); });
            return name(lowest);
        }
        const auto [compare, rest] = splitCompare(term);
        if (const auto pitch = core::parsePitch(rest))
            return std::string{compare} + name(std::clamp(*pitch + steps, 0, 127));
        if (const auto pitchClass = core::parsePitchClass(rest))
        {
            // As its name an octave from the middle is written, without the octave.
            const auto written = name(60 + ((*pitchClass + steps) % 12 + 12) % 12);
            return written.substr(0, written.find_first_of("-0123456789"));
        }
        // A range: a - before a letter, as C-1 is a note.
        for (std::size_t i = 1; i + 1 < rest.size(); ++i)
        {
            const auto from = rest[i] == '-' ? core::parsePitch(rest.substr(0, i)) : std::nullopt;
            const auto to = from ? core::parsePitch(rest.substr(i + 1)) : std::nullopt;
            if (!to)
                continue;
            const int by =
                std::clamp(steps, -int{std::min(*from, *to)}, 127 - int{std::max(*from, *to)});
            return name(*from + by) + "-" + name(*to + by);
        }
        return std::string{term};
    }

    std::string steppedLength(std::string_view term, int steps) const
    {
        const auto ppqn = workspace_.document_.underlying().ppqn();
        const auto [compare, rest] = splitCompare(term.empty() ? "<1/64" : term);
        if (term.empty())
            return "<1/64";
        const auto now = core::parseNoteFraction(rest);
        if (!now)
            return std::string{term};
        // To the next longer or shorter of the usual lengths.
        std::vector<std::pair<core::Tick, std::string>> usual;
        for (const auto* length : {"1/64", "1/32", "1/16t", "1/16", "1/8t", "1/16.", "1/8", "1/4t",
                                   "1/8.", "1/4", "1/4.", "1/2", "1/2.", "1/1"})
            usual.emplace_back(core::parseNoteFraction(length)->toTicks(ppqn), length);
        std::ranges::sort(usual);
        const auto ticks = now->toTicks(ppqn);
        std::string next{rest};
        if (steps > 0)
        {
            const auto longer = std::ranges::find_if(usual, [&](const auto& length)
                                                     { return length.first > ticks; });
            if (longer != usual.end())
                next = longer->second;
        }
        else
        {
            for (const auto& [length, written] : usual)
                if (length < ticks)
                    next = written;
        }
        return std::string{compare} + next;
    }

    std::string steppedKey(const std::string& term, int steps) const
    {
        const auto choices = keys();
        if (choices.empty())
            return term;
        const auto here = std::ranges::find(choices, term.empty() ? std::string{kAny} : term);
        const auto at = here == choices.end() ? 0 : here - choices.begin();
        const auto next = std::clamp<std::ptrdiff_t>(at - steps, 0, std::ssize(choices) - 1);
        return next == 0 ? std::string{} : choices[static_cast<std::size_t>(next)];
    }

    Workspace& workspace_;
    OperatorTarget target_;
    NoteTerms terms_;
    std::uint64_t version_;
    std::size_t openingKeys_;
    std::size_t notes_ = 0;    // how many there are
    std::size_t matching_ = 0; // and how many the fields match
    core::Document::PreviewHold preview_;
};

bool Workspace::openFilter(const OperatorTarget& target)
{
    if (repeat_.playbackSettings && repeat_.playbackSettings->command == "transform-filter")
    {
        const auto repeated = *std::exchange(repeat_.playbackSettings, std::nullopt);
        applyFilter({}, target, repeated.arguments);
        return true;
    }
    // Controllers and pitch bend are still asked for at the prompt: in their lane, where the
    // search is for them, or where there are no notes.
    const bool lane =
        shown() == ViewKind::PianoRoll && pianoRoll_->inLane() && !pianoRoll_->velocityLane();
    const auto& search = searching_.query;
    const bool notes =
        std::ranges::any_of(target.parts,
                            [&](const OperatorTarget::Part& part)
                            {
                                const auto events = core::targetEvents(songToChange(), part.target);
                                return std::ranges::any_of(part.events, [&](std::size_t i)
                                                           { return (*events)[i].isNote(); });
                            });
    if (lane || !notes || (search && search->kind != core::EventQuery::Kind::Note))
        return false;
    if (document_.hasPreview())
    {
        refuse("Not while another preview is shown");
        return true;
    }
    // The search's fields, one for a drum by name as its note; without one, nothing to delete.
    NoteTerms terms;
    if (search)
    {
        if (core::parseQuery(searching_.text, scales()).query)
            terms = termsOf(searching_.text, scales());
        else if (search->pitch)
            terms.pitch = targetPitchName(target, *search->pitch);
    }
    auto draft =
        std::make_unique<FilterDraft>(*this, target, std::move(terms), repeat_.changeKeys.size());
    const auto why = draft->show();
    const auto first = draft->first();
    openSettingsDraft(std::move(draft), first);
    if (why)
        refuse(*why, MessageKind::Warning);
    return true;
}

} // namespace modal::ui
