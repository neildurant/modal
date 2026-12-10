// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/controllers.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/join_inspector.hpp>
#include <modal/ui/view_parts.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace modal::ui
{

namespace
{

using Kind = core::JoinStream::Kind;
using Rule = core::JoinRule;

std::string trackName(const core::Song& song, core::TrackId id)
{
    const auto tracks = song.tracks();
    for (std::size_t i = 0; i < tracks.size(); ++i)
    {
        if (tracks[i]->id() == id)
            return tracks[i]->name.empty() ? "track " + std::to_string(i + 1) : tracks[i]->name;
    }
    return "the track";
}

std::string takeName(std::uint32_t take)
{
    return take == 0 ? std::string{"None"} : "Take " + std::to_string(take);
}

std::string pedalName(std::uint8_t controller)
{
    switch (controller)
    {
    case 64:
        return "Sustain";
    case 66:
        return "Sostenuto";
    case 67:
        return "Soft";
    default:
        return {};
    }
}

bool isPedal(const core::JoinStream& stream)
{
    return stream.kind == Kind::Controller && !pedalName(stream.number).empty();
}

// What a stream's values are of, in a sentence: "bend", "aftertouch", "program", "CC 7".
std::string streamNoun(const core::JoinStream& stream)
{
    switch (stream.kind)
    {
    case Kind::PitchBend:
        return "bend";
    case Kind::Pressure:
        return "aftertouch";
    case Kind::Program:
        return "program";
    case Kind::Controller:
        if (isPedal(stream))
        {
            auto name = pedalName(stream.number);
            name.front() = static_cast<char>(name.front() - 'A' + 'a');
            return name;
        }
        return "CC " + std::to_string(stream.number);
    case Kind::Note:
        break;
    }
    return core::pitchName(stream.number);
}

// A value as the inspector shows it: a bend signed from centre, +4096, others as they are.
std::string valueText(const core::JoinStream& stream, int value)
{
    if (stream.kind == Kind::PitchBend && value > 0)
    {
        return "+" + std::to_string(value);
    }
    return std::to_string(value);
}

} // namespace

std::variant<JoinPlace, std::string> joinAt(const core::Song& song, core::TrackId track,
                                            core::Tick at)
{
    const auto& meter = song.meter(track);
    const auto bar = meter.toBarBeatTick(at).bar;
    const auto from = meter.barStart(bar);
    const auto to = meter.barStart(bar + 1);
    std::optional<core::Tick> nearest;
    for (const auto time : core::joinTimes(song, track))
    {
        if (time >= from && time < to &&
            (!nearest || std::abs(time - at) < std::abs(*nearest - at)))
        {
            nearest = time;
        }
    }
    if (!nearest)
    {
        return std::string{"No join in this bar: ]j goes to the next"};
    }
    const auto section = song.sectionAt(*nearest);
    const auto* part = song.sections()[section]->content(track);
    const auto start = song.sectionStart(section);
    for (const auto& join : core::partJoins(*part))
    {
        if (join.at + start == *nearest)
        {
            return JoinPlace{track, section, join};
        }
    }
    return std::string{"No join in this bar: ]j goes to the next"};
}

const core::Key* joinKey(const core::Song& song, const JoinPlace& place)
{
    return core::spellingKey(song, place.track, song.sectionStart(place.section) + place.join.at);
}

std::string joinItemName(const core::JoinItem& item, const core::Key* key)
{
    const auto& stream = item.stream;
    switch (stream.kind)
    {
    case Kind::Note:
        return core::pitchName(stream.number, key) + " overlap";
    case Kind::Controller:
        if (isPedal(stream))
        {
            return pedalName(stream.number);
        }
        else
        {
            const auto name = core::controllerName(stream.number);
            return "CC " + std::to_string(stream.number) + (name.empty() ? "" : " " + name);
        }
    case Kind::Program:
        return "Program";
    case Kind::PitchBend:
        return "Pitch bend";
    case Kind::Pressure:
        return "Aftertouch";
    }
    return {};
}

std::string joinRuleName(core::JoinRule rule)
{
    switch (rule)
    {
    case Rule::Retrigger:
        return "Retrigger";
    case Rule::Tie:
        return "Tie";
    case Rule::KeepOutgoing:
        return "Keep outgoing";
    case Rule::Held:
        return "Held";
    case Rule::OutgoingRelease:
        return "Outgoing release";
    case Rule::IncomingOnly:
        return "Incoming only";
    case Rule::Carry:
        return "Carry previous";
    case Rule::AtEntry:
        return "Value at entry";
    case Rule::Next:
        return "Next value";
    }
    return {};
}

std::string joinRuleButton(const core::JoinItem& item, core::JoinRule rule)
{
    const auto with = [&](std::string name, const std::optional<int>& value)
    { return value ? name + " " + valueText(item.stream, *value) : name; };
    switch (rule)
    {
    case Rule::Carry:
        return with("Carry", item.carried);
    case Rule::AtEntry:
        return with("Entry", item.entry);
    case Rule::Next:
        return with("Next", item.next);
    default:
        return joinRuleName(rule);
    }
}

std::optional<std::string> joinRuleRefusal(const core::JoinItem& item, core::JoinRule rule,
                                           const core::Join& join)
{
    const auto noun = streamNoun(item.stream);
    if (rule == Rule::AtEntry && !item.entry)
    {
        return takeName(join.incoming) + " has no " + noun + " before the join";
    }
    if (rule == Rule::Next && !item.next)
    {
        return takeName(join.incoming) + " has no " + noun + " after the join";
    }
    return std::nullopt;
}

std::string joinPlaceText(const core::MeterMap& meter, core::Tick tick)
{
    const auto place = meter.toBarBeatTick(tick);
    if (place.tick == 0)
    {
        return std::to_string(place.bar) + ":" + std::to_string(place.beat);
    }
    return positionText(meter, tick);
}

std::optional<JoinNoteMark> joinNoteMark(const core::JoinItem& item, core::JoinRule rule,
                                         const core::Join& join, const core::Key* key)
{
    if (item.stream.kind != Kind::Note)
        return std::nullopt;
    const auto pitch = core::pitchName(item.stream.number, key);
    switch (rule)
    {
    case Rule::Retrigger:
        if (item.outgoingEnd <= item.incomingStart)
            return std::nullopt;
        return JoinNoteMark{item.incomingStart, item.outgoingEnd,
                            takeName(join.outgoing) + " " + pitch + ", released early"};
    case Rule::Tie:
        return JoinNoteMark{item.incomingStart, item.incomingEnd,
                            takeName(join.incoming) + " " + pitch + ", tied over"};
    case Rule::KeepOutgoing:
        return JoinNoteMark{item.incomingStart, item.incomingEnd,
                            takeName(join.incoming) + " " + pitch + ", skipped"};
    default:
        return std::nullopt;
    }
}

std::optional<std::string> joinValueLabel(const core::JoinItem& item, core::JoinRule rule,
                                          const core::Join& join)
{
    const auto value = [&](const std::optional<int>& v, const std::string& words)
    { return v ? std::optional{valueText(item.stream, *v) + " " + words} : std::nullopt; };
    switch (rule)
    {
    case Rule::Carry:
        return value(item.carried, "carried");
    case Rule::AtEntry:
        return value(item.entry, "at " + takeName(join.incoming) + " entry");
    case Rule::Next:
        return value(item.next, "first " + takeName(join.incoming) + " event");
    default:
        return std::nullopt;
    }
}

std::optional<core::JoinStream> laneStream(const core::Lane& lane)
{
    switch (lane.kind)
    {
    case core::Lane::Kind::Controller:
        return core::JoinStream{Kind::Controller, lane.controller};
    case core::Lane::Kind::PitchBend:
        return core::JoinStream{Kind::PitchBend, 0};
    case core::Lane::Kind::Pressure:
        return core::JoinStream{Kind::Pressure, 0};
    case core::Lane::Kind::Velocity:
    case core::Lane::Kind::Tempo:
        break;
    }
    return std::nullopt;
}

std::optional<core::Lane> streamLane(const core::JoinStream& stream)
{
    switch (stream.kind)
    {
    case Kind::Controller:
        return core::Lane{core::Lane::Kind::Controller, stream.number};
    case Kind::PitchBend:
        return core::Lane{core::Lane::Kind::PitchBend, 0};
    case Kind::Pressure:
        return core::Lane{core::Lane::Kind::Pressure, 0};
    case Kind::Note:
    case Kind::Program:
        break;
    }
    return std::nullopt;
}

std::string joinHeading(const core::JoinItem& item, const core::Join& join,
                        const core::MeterMap& meter, core::Tick sectionStart, const core::Key* key)
{
    if (item.stream.kind != Kind::Note)
    {
        return joinItemName(item);
    }
    const auto at = [&](core::Tick tick) { return joinPlaceText(meter, sectionStart + tick); };
    return core::pitchName(item.stream.number, key) + " · " + takeName(join.outgoing) + " (" +
           at(item.outgoingStart) + " to " + at(item.outgoingEnd) + ") · " +
           takeName(join.incoming) + " (" + at(item.incomingStart) + " to " + at(item.incomingEnd) +
           ")";
}

std::string joinSentence(const core::JoinItem& item, core::JoinRule rule, const core::Join& join,
                         const core::MeterMap& meter, core::Tick sectionStart)
{
    const auto at = [&](core::Tick tick) { return joinPlaceText(meter, sectionStart + tick); };
    const auto outgoing = takeName(join.outgoing);
    const auto incoming = takeName(join.incoming);
    const auto noun = streamNoun(item.stream);
    const auto value = [&](const std::optional<int>& v)
    { return v ? valueText(item.stream, *v) : std::string{"?"}; };
    switch (rule)
    {
    case Rule::Retrigger:
        return "Release " + outgoing + " at " + at(item.incomingStart) + ", then play " + incoming +
               " to " + at(item.incomingEnd) + ".";
    case Rule::Tie:
        return "Keep the first attack and hold one note to " +
               at(std::max(item.outgoingEnd, item.incomingEnd)) + ".";
    case Rule::KeepOutgoing:
        return "Hold " + outgoing + " to " + at(item.outgoingEnd) + " and skip the " + incoming +
               " note.";
    case Rule::Held:
        return "Hold the " + noun + " while either take holds it, then follow " + incoming + ".";
    case Rule::OutgoingRelease:
        return "Release the " + noun + " where " + outgoing + " does, whatever " + incoming +
               " does.";
    case Rule::IncomingOnly:
        return "Follow " + incoming + "'s own " + noun + " from " + at(join.at) + ".";
    case Rule::Carry:
        if (item.nextAt)
        {
            return "Hold " + value(item.carried) + " until the first " + incoming + " " + noun +
                   " at " + at(*item.nextAt) + ".";
        }
        return "Hold " + value(item.carried) + " through " + incoming + ".";
    case Rule::AtEntry:
        return "Set " + value(item.entry) + " at " + at(join.at) + ", as " + incoming +
               " leaves it there" + (item.stream.kind == Kind::Program ? ", with its bank." : ".");
    case Rule::Next:
        return "Set " + value(item.next) + " at " + at(join.at) + ", " + incoming + "'s first " +
               noun + " after it" + (item.stream.kind == Kind::Program ? ", with its bank." : ".");
    }
    return {};
}

std::variant<JoinInspector, std::string> JoinInspector::open(core::Document& document,
                                                             const JoinPlace& place)
{
    const auto& song = document.underlying();
    const auto& meter = song.meter(place.track);
    const auto where = joinPlaceText(meter, song.sectionStart(place.section) + place.join.at);
    const auto* part = song.sections()[place.section]->content(place.track);
    if (part == nullptr || !core::joinLimits(*part, place.join))
    {
        return "No join at " + where;
    }
    if (document.hasPreview())
    {
        return std::string{"Not while another preview is shown"};
    }
    JoinInspector inspector{document, place, *part};
    inspector.audition();
    if (!inspector.audition_)
    {
        return std::string{"Not while another preview is shown"};
    }
    return inspector;
}

JoinInspector::JoinInspector(core::Document& document, const JoinPlace& place,
                             core::TrackContent part)
    : document_(&document)
    , place_(place)
    , part_(std::move(part))
    , original_(part_.joins)
    , originalComp_(part_.comp)
    , openedAt_(place.join.at)
    , items_(core::joinItems(part_, place.join))
{
}

bool JoinInspector::changed() const
{
    return part_.joins != original_ || part_.comp != originalComp_;
}

std::optional<core::JoinLimits> JoinInspector::limits() const
{
    return core::joinLimits(part_, place_.join);
}

bool JoinInspector::moveTo(core::Tick at)
{
    if (!core::moveJoin(part_, place_.join, at))
    {
        return false;
    }
    const auto stream = focused() ? std::optional{focused()->stream} : std::nullopt;
    place_.join.at = at;
    items_ = core::joinItems(part_, place_.join);
    focus_ = 0;
    if (stream)
    {
        if (const auto found = std::ranges::find(items_, *stream, &core::JoinItem::stream);
            found != items_.end())
        {
            focus_ = static_cast<std::size_t>(found - items_.begin());
        }
    }
    button_ = Button::None;
    audition();
    return true;
}

bool JoinInspector::moveItem(int by)
{
    if (items_.empty())
    {
        return false;
    }
    const auto to = static_cast<std::ptrdiff_t>(focus_) + by;
    const auto clamped =
        std::clamp<std::ptrdiff_t>(to, 0, static_cast<std::ptrdiff_t>(items_.size()) - 1);
    button_ = Button::None;
    if (static_cast<std::size_t>(clamped) == focus_)
    {
        return false;
    }
    focus_ = static_cast<std::size_t>(clamped);
    return true;
}

std::optional<std::string> JoinInspector::stepRule(int by)
{
    if (!focused())
    {
        return std::string{kNothingToChoose};
    }
    const auto& item = *focused();
    const auto rules = core::joinRules(item.stream);
    const auto here = std::ranges::find(rules, item.rule) - rules.begin();
    for (auto i = here + by; i >= 0 && i < static_cast<std::ptrdiff_t>(rules.size()); i += by)
    {
        if (!joinRuleRefusal(item, rules[static_cast<std::size_t>(i)], place_.join))
        {
            return choose(rules[static_cast<std::size_t>(i)]);
        }
    }
    return std::nullopt; // at the end, as a field's steps stop
}

std::optional<std::string> JoinInspector::chooseRule(std::size_t index)
{
    if (!focused())
    {
        return std::string{kNothingToChoose};
    }
    const auto& item = *focused();
    const auto rules = core::joinRules(item.stream);
    if (index >= rules.size())
    {
        return joinItemName(item, joinKey(document_->underlying(), place_)) + " has " +
               std::to_string(rules.size()) + " choices";
    }
    if (auto why = joinRuleRefusal(item, rules[index], place_.join))
    {
        return why;
    }
    return choose(rules[index]);
}

std::optional<std::string> JoinInspector::choose(core::JoinRule rule)
{
    button_ = Button::None;
    const auto stream = focused()->stream;
    if (!core::chooseJoinRule(part_, place_.join, stream, rule))
    {
        return std::nullopt;
    }
    // The items as listed when it opened, each with its rule now, so the list stays put even
    // where going back to a default would leave an item out.
    const auto now = core::joinItems(part_, place_.join);
    for (auto& item : items_)
    {
        const auto found = std::ranges::find(now, item.stream, &core::JoinItem::stream);
        if (found != now.end())
        {
            item = *found;
        }
        else
        {
            item.rule = core::defaultJoinRule(item.stream);
            item.chosen = false;
        }
    }
    audition();
    return std::nullopt;
}

void JoinInspector::tab(int by)
{
    // Round the item, Keep and Cancel.
    constexpr Button order[] = {Button::None, Button::Keep, Button::Cancel};
    const auto here = std::ranges::find(order, button_) - std::begin(order);
    button_ = order[static_cast<std::size_t>((here + by + 3) % 3)];
}

void JoinInspector::audition()
{
    auto preview = [section = place_.section, track = place_.track, joins = part_.joins,
                    comp = part_.comp](const core::Song& song)
    {
        auto shown = song;
        shown.updatePart(section, track,
                         [&](core::TrackContent& part)
                         {
                             part.comp = comp;
                             part.joins = joins;
                         });
        return shown;
    };
    if (audition_)
    {
        audition_.change(std::move(preview));
    }
    else
    {
        audition_ =
            document_->holdPreview(core::Document::PreviewKind::Audition, std::move(preview));
    }
}

std::string JoinInspector::keep(const core::EditPlace& editPlace)
{
    const auto& song = document_->underlying();
    const auto where = "the join at " +
                       joinPlaceText(song.meter(place_.track),
                                     song.sectionStart(place_.section) + place_.join.at) +
                       " on " + trackName(song, place_.track) + " in " +
                       song.sections()[place_.section]->name();
    if (!changed())
    {
        audition_.reset();
        return "No change at " + where;
    }
    // Kept before the audition ends, so playback hears the rules once (as the take chooser
    // does).
    const bool moved = place_.join.at != openedAt_;
    document_->edit(moved ? "Move a join" : "Choose rules at a join", editPlace,
                    [&](core::Song& edited)
                    {
                        edited.updatePart(place_.section, place_.track,
                                          [&](core::TrackContent& part)
                                          {
                                              part.comp = part_.comp;
                                              part.joins = part_.joins;
                                          });
                    });
    audition_.reset();
    if (moved)
    {
        return "Join moved from " +
               joinPlaceText(song.meter(place_.track),
                             song.sectionStart(place_.section) + openedAt_) +
               " to " + where.substr(std::string_view{"the join at "}.size());
    }
    return "Rules kept at " + where;
}

void JoinInspector::cancel()
{
    audition_.reset();
}

namespace
{

// The panel, being edited or not: being edited, the focus lit, with Keep and Cancel.
Region joinPanel(const JoinPlace& place, std::span<const core::JoinItem> items, std::size_t focus,
                 JoinInspector::Button button, bool editing, const core::Song& song, Rect bounds,
                 CellSize cell)
{
    Region region{.bounds = bounds, .background = Role::Panel, .text = {}, .under = {}, .over = {}};
    const auto& meter = song.meter(place.track);
    const auto start = song.sectionStart(place.section);
    const auto* key = joinKey(song, place);
    const int margin = BarSpacing::forCell(cell).margin;
    const int top = cell.height / 4;
    const auto row = [&](int n) { return top + n * cell.height; };
    const auto x = [&](int column) { return margin + column * cell.width; };
    const int columns = std::max((bounds.width - 2 * margin) / cell.width, 0);
    // Text cut short to fit some columns, an ellipsis saying so.
    const auto fit = [](std::string_view text, int room)
    {
        auto line = decodeUtf8(text);
        if (room <= 0)
            return std::u32string{};
        if (static_cast<int>(line.size()) > room)
        {
            line.resize(static_cast<std::size_t>(room - 1));
            line += U'…';
        }
        return line;
    };
    const Style title{Role::Accent, Role::Panel, kBold};
    const Style text{Role::Text, Role::Panel, kPlain};
    const Style dim{Role::Dim, Role::Panel, kPlain};
    const Style lit{Role::CursorText, Role::Cursor, kBold};
    const bool onItems = button == JoinInspector::Button::None;

    // The columns as wide as the longest name and rule any item can have, so they stay put as
    // rules are chosen.
    std::size_t names = 0;
    std::size_t rules = 0;
    for (const auto& item : items)
    {
        names = std::max(names, decodeUtf8(joinItemName(item, key)).size());
        for (const auto rule : core::joinRules(item.stream))
            rules = std::max(rules, decodeUtf8(joinRuleName(rule)).size());
    }
    const int nameWide = static_cast<int>(names) + 2; // a cell each side, as it's lit
    const int ruleAt = nameWide + 1;
    const int dividerAt = ruleAt + static_cast<int>(rules) + 2;
    const int rightAt = dividerAt + 2;

    region.text.push_back(
        {x(0), row(0),
         fit("Take join · " + positionText(meter, start + place.join.at), dividerAt - 1), title});
    // As many items as there are rows under the title, scrolled to keep the focus in sight.
    const auto shown =
        static_cast<std::size_t>(std::max(1, (bounds.height - top) / cell.height - 1));
    const std::size_t first = focus >= shown ? focus - shown + 1 : 0;
    for (std::size_t i = first; i < std::min(items.size(), first + shown); ++i)
    {
        const bool focused = editing && i == focus;
        const int y = row(static_cast<int>(i - first) + 1);
        auto name = U" " + decodeUtf8(joinItemName(items[i], key)) + U" ";
        name.resize(static_cast<std::size_t>(nameWide), U' ');
        region.text.push_back({x(0), y, std::move(name),
                               !focused  ? text
                               : onItems ? lit
                                         : Style{Role::Text, Role::Selection, kPlain}});
        region.text.push_back({x(ruleAt), y, decodeUtf8(joinRuleName(items[i].rule)),
                               focused || !editing ? text : dim});
    }
    region.under.push_back(
        {{x(dividerAt) + cell.width / 2, top, 1, bounds.height - 2 * top}, Role::Dim, 120});
    // The focused item's detail.
    if (items.empty())
    {
        region.text.push_back(
            {x(rightAt), row(0), fit(std::string{kNothingToChoose}, columns - rightAt), dim});
    }
    else
    {
        const auto& item = items[focus];
        const int room = columns - rightAt;
        region.text.push_back({x(rightAt), row(0),
                               fit(joinHeading(item, place.join, meter, start, key), room), title});
        int at = rightAt;
        for (const auto rule : core::joinRules(item.stream))
        {
            auto label = U" " + decodeUtf8(joinRuleButton(item, rule)) + U" ";
            const auto wide = static_cast<int>(label.size());
            if (at + wide > columns)
                break;
            const Style style =
                rule == item.rule ? (editing ? Style{Role::CursorText, Role::Cursor, kBold | kInset}
                                             : Style{Role::Text, Role::Selection, kBold | kInset})
                : joinRuleRefusal(item, rule, place.join) ? Style{Role::Dim, Role::Bar, kInset}
                                                          : Style{Role::Text, Role::Bar, kInset};
            region.text.push_back({x(at), row(1), std::move(label), style});
            at += wide + 1;
        }
        region.text.push_back({x(rightAt), row(2),
                               fit(joinSentence(item, item.rule, place.join, meter, start), room),
                               text});
    }

    // Keep and Cancel, where any panel being edited has them.
    if (!editing)
        return region;
    int buttonX = bounds.width - margin - kPanelButtonColumns * cell.width;
    for (const auto& [which, name] :
         {std::pair{JoinInspector::Button::Keep, InspectorEditor::kKeep},
          std::pair{JoinInspector::Button::Cancel, InspectorEditor::kCancel}})
    {
        auto label = U"[ " + decodeUtf8(name) + U" ]";
        const auto wide = static_cast<int>(label.size());
        region.text.push_back(
            {buttonX, panelButtonsY(bounds, cell), std::move(label), button == which ? lit : text});
        buttonX += (wide + 2) * cell.width;
    }
    return region;
}

} // namespace

Region joinInspectorRegion(const JoinInspector& inspector, const core::Song& song, Rect bounds,
                           CellSize cell)
{
    return joinPanel(inspector.place(), inspector.items(), inspector.focus(), inspector.button(),
                     true, song, bounds, cell);
}

Region joinPanelRegion(const JoinPlace& place, std::span<const core::JoinItem> items,
                       const core::Song& song, Rect bounds, CellSize cell)
{
    return joinPanel(place, items, 0, JoinInspector::Button::None, false, song, bounds, cell);
}

} // namespace modal::ui
