// SPDX-License-Identifier: GPL-3.0-or-later

// Filter's settings panel (agreed 29 December 2026): what kind of event, and a field for each
// thing a query can say of one, what they'd delete counted, and notes shown as ghosts, before
// it's kept.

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

constexpr std::string_view kType = "Type";
constexpr std::string_view kNumber = "Number";
constexpr std::string_view kValue = "Value";
constexpr std::string_view kPitch = "Pitch";
constexpr std::string_view kVelocity = "Velocity";
constexpr std::string_view kLength = "Length";
constexpr std::string_view kKey = "Key";
constexpr std::string_view kDeletes = "Deletes";
constexpr std::string_view kAny = "any"; // what a field that asks nothing shows
// Every pitch bend, said outright, as any deletes nothing.
constexpr std::string_view kAll = "all";

using Kind = core::EventQuery::Kind;
// The types as the panel lists them, in Kind's order.
const std::vector<std::string> kTypes{"notes", "controller", "pitch bend"};

// The fields as a query's terms are written, without vel and len, which the headings say; empty
// where a field asks nothing. Each type keeps its own while another's chosen.
struct FilterTerms
{
    Kind kind = Kind::Note;
    std::string pitch = {};
    std::string velocity = {};
    std::string length = {};
    std::string key = {};
    std::string number = {}; // the controller, as cc1
    std::string value = {};  // its value
    std::string bend = {};

    // The headings of the type's fields.
    std::vector<std::string_view> headings() const
    {
        if (kind == Kind::Controller)
            return {kNumber, kValue};
        if (kind == Kind::Bend)
            return {kValue};
        return {kPitch, kVelocity, kLength, kKey};
    }
    // The query they make, as / and :filter read it, or nothing where they ask nothing: a
    // controller's value needs its number. A value or range alone is one to equal.
    std::string text() const
    {
        std::string all;
        const auto add = [&](std::string_view word, const std::string& term)
        {
            if (term.empty())
                return;
            const bool alone = !word.empty() && std::string_view{"-0123456789"}.find(
                                                    term.front()) != std::string_view::npos;
            all += (all.empty() ? "" : " ") + std::string{word} + (alone ? "=" : "") + term;
        };
        if (kind == Kind::Controller)
        {
            if (value.empty() || number.empty())
                return number;
            add(number, value);
        }
        else if (kind == Kind::Bend)
        {
            if (bend == kAll)
                return "bend";
            add("bend", bend);
        }
        else
        {
            add("", pitch);
            add("vel", velocity);
            add("len", length);
            add("", key);
        }
        return all;
    }
    std::string& at(std::string_view heading)
    {
        return heading == kPitch      ? pitch
               : heading == kVelocity ? velocity
               : heading == kLength   ? length
               : heading == kKey      ? key
               : heading == kNumber   ? number
               : kind == Kind::Bend   ? bend
                                      : value;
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

// A query's text, which reads as one, as the panel's fields.
FilterTerms termsOf(std::string_view text, std::span<const core::Scale> scales)
{
    FilterTerms terms;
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
        else if (word.starts_with("cc"))
        {
            terms.kind = Kind::Controller;
            const auto end = std::min(word.find_first_not_of("0123456789", 2), word.size());
            terms.number = word.substr(0, end);
            terms.value = bareTerm(std::string_view{word}.substr(end), "");
        }
        else if (word.starts_with("bend"))
        {
            terms.kind = Kind::Bend;
            const auto value = bareTerm(word, "bend");
            terms.bend = value.empty() ? std::string{kAll} : value;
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
    // In a controller's lane, that controller is the first offered.
    FilterDraft(Workspace& workspace, OperatorTarget target, FilterTerms terms,
                std::optional<int> lane, std::size_t openingKeys)
        : workspace_(workspace)
        , target_(std::move(target))
        , terms_(std::move(terms))
        , lane_(lane)
        , version_(workspace.document_.version())
        , openingKeys_(openingKeys)
    {
    }

    // The field to start on: the first that asks something, or else the first after the type.
    std::string_view first()
    {
        const auto headings = terms_.headings();
        for (const auto heading : headings)
            if (!terms_.at(heading).empty())
                return heading;
        return headings.front();
    }

    // Shows the song without what matches; why not, where it can't be changed.
    std::optional<std::string> show()
    {
        auto& ws = workspace_;
        auto& document = ws.document_;
        ws.message_.clear();
        ws.refused_ = false;
        std::vector<std::pair<core::EditTarget, std::pair<std::size_t, std::size_t>>> counted;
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
                                std::pair<std::size_t, std::size_t> count{0, 0};
                                for (const auto i : part.events)
                                {
                                    count.first += ofType(events[i].data) ? 1U : 0U;
                                    count.second += takes(events[i]) ? 1U : 0U;
                                }
                                // Asked of each ramp's points first, which are left alone, then
                                // of the rest, which is the one that counts.
                                if (counted.empty() || counted.back().first != part.target)
                                    counted.emplace_back(part.target, count);
                                else
                                    counted.back().second = count;
                                return core::removed(events, part.events, takes);
                            });
        }
        there_ = matching_ = 0;
        for (const auto& [part, count] : counted)
        {
            there_ += count.first;
            matching_ += count.second;
        }
        std::optional<std::string> why;
        if (ws.refused_)
            why = ws.message_;
        // Where only a ramp's points match, which stay, that's worth saying at Keep.
        rampsLeft_ = matching_ == 0 && ws.message_.find("left alone") != std::string::npos
                         ? ws.message_
                         : std::string{};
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
        result.fields.push_back({.heading = std::string{kType},
                                 .value = kTypes[static_cast<std::size_t>(terms_.kind)],
                                 .editable = true,
                                 .choices = kTypes,
                                 .column = true});
        if (terms_.kind == Kind::Controller)
        {
            add(kNumber, terms_.number, controllers());
            add(kValue, terms_.value, {});
        }
        else if (terms_.kind == Kind::Bend)
            add(kValue, terms_.bend, {std::string{kAny}, std::string{kAll}});
        else
        {
            add(kPitch, terms_.pitch, pitches());
            add(kVelocity, terms_.velocity, {});
            add(kLength, terms_.length, lengths());
            add(kKey, terms_.key, keys());
        }
        result.fields.back().columns = 28; // outside F# harmonic-minor, and the same for each
        result.fields.push_back(
            {.heading = std::string{kDeletes},
             .value = std::to_string(matching_) + " of " + std::to_string(there_)});
        return result;
    }

    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        if (heading == kType)
        {
            const auto type = std::ranges::find(kTypes, text);
            if (type != kTypes.end())
                terms_.kind = static_cast<Kind>(type - kTypes.begin());
            return show();
        }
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
                    : heading == kNumber   ? steppedController(term, steps)
                    : heading == kValue    ? steppedValue(term, steps)
                                           : steppedKey(term, steps);
        if (next == term)
            return std::nullopt;
        terms_.at(heading) = std::move(next);
        return show();
    }

    bool commit() override
    {
        auto& ws = workspace_;
        if (terms_.text().empty())
        {
            ws.refuse(terms_.kind == Kind::Controller
                          ? "Say which controller to delete first, as cc1"
                      : terms_.kind == Kind::Bend
                          ? "Say what to delete first: a value, as >0, or all"
                          : "Say what to delete first: a pitch, a velocity, a length or a key",
                      MessageKind::Warning);
            return false;
        }
        if (matching_ == 0)
        {
            ws.refuse(!rampsLeft_.empty()               ? rampsLeft_
                      : terms_.kind == Kind::Controller ? "No controller events match, so there's "
                                                          "nothing to delete"
                      : terms_.kind == Kind::Bend ? "No pitch bend matches, so there's nothing to "
                                                    "delete"
                                                  : "No notes match, so there's nothing to delete",
                      MessageKind::Warning);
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
            FilterTerms alone{.velocity = bareTerm(term, "vel")};
            if (!oneWord || !core::parseQuery(alone.text(), scales).query)
                return "Velocity takes a comparison, a value or a range, as <20, 64 or 60-90";
            term = std::move(alone.velocity);
            return std::nullopt;
        }
        if (heading == kLength)
        {
            FilterTerms alone{.length = bareTerm(term, "len")};
            if (!oneWord || !core::parseQuery(alone.text(), scales).query)
                return "Length takes a comparison or a length, as <1/32 or 1/8";
            term = std::move(alone.length);
            return std::nullopt;
        }
        if (heading == kNumber)
        {
            const auto number = wholeNumber(bareTerm(term, "cc"));
            if (!number || *number < 0 || *number > 127)
                return "Number takes a controller, 0 to 127, as cc1 or 1";
            term = "cc" + std::to_string(*number);
            return std::nullopt;
        }
        if (heading == kValue)
        {
            const bool bend = terms_.kind == Kind::Bend;
            if (bend && lowered(term) == kAll)
            {
                term = kAll;
                return std::nullopt;
            }
            FilterTerms alone{.kind = terms_.kind, .number = "cc0"};
            alone.at(kValue) = bareTerm(term, "");
            if (!oneWord || !core::parseQuery(alone.text(), scales).query)
                return bend ? "Value takes a comparison, a value or a range, as >0 or -100-100, or "
                              "all"
                            : "Value takes a comparison, a value or a range, as <10, 64 or 20-40";
            term = alone.at(kValue);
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

    // Whether an event is of the type chosen.
    bool ofType(const core::EventData& data) const
    {
        return terms_.kind == Kind::Controller ? std::holds_alternative<core::ControlChange>(data)
               : terms_.kind == Kind::Bend     ? std::holds_alternative<core::PitchBend>(data)
                                               : std::holds_alternative<core::Note>(data);
    }

    // Each event of a type there, for the lists and for the least to step from.
    template <typename Event, typename Use>
    void each(Use use) const
    {
        const auto& song = workspace_.document_.underlying();
        for (const auto& part : target_.parts)
        {
            const auto events = core::targetEvents(song, part.target);
            for (const auto i : part.events)
                if (const auto* event = std::get_if<Event>(&(*events)[i].data))
                    use(*event);
        }
    }

    std::vector<std::string> pitches() const
    {
        std::array<bool, 128> there{};
        each<core::Note>([&](const core::Note& note) { there[note.pitch] = true; });
        std::vector<std::string> found{std::string{kAny}};
        for (int pitch = 0; pitch < 128; ++pitch)
            if (there[static_cast<std::size_t>(pitch)])
                found.push_back(workspace_.targetPitchName(target_, pitch));
        return found;
    }

    // The controllers there, the lane's first.
    std::vector<std::string> controllers() const
    {
        std::array<bool, 128> there{};
        each<core::ControlChange>([&](const core::ControlChange& change)
                                  { there[change.controller] = true; });
        std::vector<std::string> found{std::string{kAny}};
        if (lane_)
            found.push_back("cc" + std::to_string(*lane_));
        for (int number = 0; number < 128; ++number)
            if (there[static_cast<std::size_t>(number)] && number != lane_)
                found.push_back("cc" + std::to_string(number));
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
        int softest = 127;
        each<core::Note>([&](const core::Note& note)
                         { softest = std::min(softest, int{note.velocity}); });
        return steppedAmount(term, steps, softest, 0, 127);
    }

    // A controller's or pitch bend's value, a bend's by enough to see.
    std::string steppedValue(std::string_view term, int steps) const
    {
        if (terms_.kind == Kind::Bend)
        {
            int least = core::PitchBend::kMax;
            each<core::PitchBend>([&](const core::PitchBend& bend)
                                  { least = std::min(least, int{bend.value}); });
            return steppedAmount(term == kAll ? std::string_view{} : term, steps * 128, least,
                                 core::PitchBend::kMin, core::PitchBend::kMax);
        }
        int least = 127;
        each<core::ControlChange>(
            [&](const core::ControlChange& change)
            {
                if ("cc" + std::to_string(change.controller) == terms_.number)
                    least = std::min(least, int{change.value});
            });
        return steppedAmount(term, steps, least, 0, 127);
    }

    // From any to just at the least there, taking none, so each step up takes a little more.
    static std::string steppedAmount(std::string_view term, int by, int least, int lowest,
                                     int highest)
    {
        if (term.empty())
            return "<" + std::to_string(least);
        const auto [compare, rest] = splitCompare(term);
        if (const auto dash = rest.find('-', 1); dash != std::string_view::npos)
        {
            const auto from = wholeNumber(rest.substr(0, dash));
            const auto to = wholeNumber(rest.substr(dash + 1));
            if (!from || !to)
                return std::string{term};
            const int both =
                std::clamp(by, lowest - std::min(*from, *to), highest - std::max(*from, *to));
            return std::string{compare} + std::to_string(*from + both) + "-" +
                   std::to_string(*to + both);
        }
        const auto value = wholeNumber(rest);
        return value
                   ? std::string{compare} + std::to_string(std::clamp(*value + by, lowest, highest))
                   : std::string{term};
    }

    // Through the controllers there: the lane's from any, or else the lowest, then by number.
    std::string steppedController(const std::string& term, int steps) const
    {
        const auto there = controllers();
        if (term.empty())
            return there.size() > 1 ? there[1] : term;
        const auto now = wholeNumber(bareTerm(term, "cc")).value_or(0);
        std::optional<int> next;
        for (std::size_t i = 1; i < there.size(); ++i)
        {
            const auto number = *wholeNumber(bareTerm(there[i], "cc"));
            if (steps > 0 ? number > now && (!next || number < *next)
                          : number < now && (!next || number > *next))
                next = number;
        }
        return next ? "cc" + std::to_string(*next) : term;
    }

    std::string steppedPitch(std::string_view term, int steps) const
    {
        const auto name = [&](int pitch) { return workspace_.targetPitchName(target_, pitch); };
        if (term.empty())
        {
            int lowest = 127;
            each<core::Note>([&](const core::Note& note)
                             { lowest = std::min(lowest, int{note.pitch}); });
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
    FilterTerms terms_;
    std::optional<int> lane_;
    std::uint64_t version_;
    std::size_t openingKeys_;
    std::size_t there_ = 0;    // how many of the type there are
    std::size_t matching_ = 0; // and how many the fields match
    std::string rampsLeft_;    // said where only ramps' points match, which stay
    core::Document::PreviewHold preview_;
};

void Workspace::openFilter(const OperatorTarget& target)
{
    if (repeat_.playbackSettings && repeat_.playbackSettings->command == "transform-filter")
    {
        const auto repeated = *std::exchange(repeat_.playbackSettings, std::nullopt);
        applyFilter({}, target, repeated.arguments);
        return;
    }
    if (document_.hasPreview())
    {
        refuse("Not while another preview is shown");
        return;
    }
    // The search's fields, one for a drum by name as its note; without one, nothing to delete.
    FilterTerms terms;
    const auto& search = searching_.query;
    if (search && core::parseQuery(searching_.text, scales()).query)
        terms = termsOf(searching_.text, scales());
    else if (search && search->pitch)
        terms.pitch = targetPitchName(target, *search->pitch);
    // Without one, the type of the lane the cursor's in, whose controller is offered first.
    std::optional<int> controller;
    std::optional<Kind> laneKind;
    if (shown() == ViewKind::PianoRoll && pianoRoll_->inLane())
    {
        const auto& lane = pianoRoll_->lane();
        if (lane.kind == core::Lane::Kind::Controller)
        {
            laneKind = Kind::Controller;
            controller = lane.controller;
        }
        else if (lane.kind == core::Lane::Kind::PitchBend)
            laneKind = Kind::Bend;
    }
    if (!search && laneKind)
        terms.kind = *laneKind;
    else if (!search)
    {
        // Notes, or where there are none, what there is.
        std::array<bool, 3> there{};
        for (const auto& part : target.parts)
        {
            const auto events = core::targetEvents(songToChange(), part.target);
            for (const auto i : part.events)
            {
                const auto& data = (*events)[i].data;
                there[0] = there[0] || std::holds_alternative<core::Note>(data);
                there[1] = there[1] || std::holds_alternative<core::ControlChange>(data);
                there[2] = there[2] || std::holds_alternative<core::PitchBend>(data);
            }
        }
        if (!there[0] && (there[1] || there[2]))
            terms.kind = there[1] ? Kind::Controller : Kind::Bend;
    }
    auto draft = std::make_unique<FilterDraft>(*this, target, std::move(terms), controller,
                                               repeat_.changeKeys.size());
    const auto why = draft->show();
    const auto first = draft->first();
    openSettingsDraft(std::move(draft), first);
    if (why)
        refuse(*why, MessageKind::Warning);
}

} // namespace modal::ui
