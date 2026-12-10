// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/core/song.hpp>
#include <modal/core/takes.hpp>
#include <modal/core/tick.hpp>
#include <modal/ui/frame.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace modal::ui
{

// A join between takes on a track: the section its part is in, and the join, in the part's
// time.
// What the inspector says at a join where the takes meet cleanly.
inline constexpr std::string_view kNothingToChoose =
    "Nothing to choose: no overlaps or changed values";

struct JoinPlace
{
    core::TrackId track;
    std::size_t section = 0;
    core::Join join;
};

// The join , k j opens on from a time on a track: one there, or else the nearest in its bar
// (decided 2 December 2026); or why not.
std::variant<JoinPlace, std::string> joinAt(const core::Song& song, core::TrackId track,
                                            core::Tick at);

// What the inspector calls things: an item ("C5 overlap", "Sustain", "Pitch bend"), a rule
// ("Retrigger", "Carry previous"), and a rule's button, with the value it gives a controller
// ("Carry +4096", "Entry 0", "Next -2048"). Notes are named here and below in the key at the join.
std::string joinItemName(const core::JoinItem& item, const core::Key* key = nullptr);
std::string joinRuleName(core::JoinRule rule);
std::string joinRuleButton(const core::JoinItem& item, core::JoinRule rule);
// Why a rule can't be chosen for an item: the value it would take isn't known.
std::optional<std::string> joinRuleRefusal(const core::JoinItem& item, core::JoinRule rule,
                                           const core::Join& join);
// What a rule does to an item, as a sentence: "Release Take 1 at 3:2, then play Take 2 to
// 3:4." Times are in the part's, from the section's start at sectionStart.
std::string joinSentence(const core::JoinItem& item, core::JoinRule rule, const core::Join& join,
                         const core::MeterMap& meter, core::Tick sectionStart);
// A place in a meter, as a sentence gives it: bar and beat on a beat, 3:2, or else in full,
// 3:2:240.
std::string joinPlaceText(const core::MeterMap& meter, core::Tick tick);
// While the inspector is open, what the piano roll labels (decided 2 December 2026). A note
// overlap's dashes, what the rule doesn't play, in the part's time, with what happens to it:
// "Take 1 C5, released early", "Take 2 C5, tied over", "Take 2 C5, skipped"; nothing where the
// rule plays both whole.
struct JoinNoteMark
{
    core::Tick from = 0;
    core::Tick to = 0;
    std::string text;
};
std::optional<JoinNoteMark> joinNoteMark(const core::JoinItem& item, core::JoinRule rule,
                                         const core::Join& join, const core::Key* key = nullptr);
// A value a rule gives a controller, the program, bend or aftertouch at the join, as its lane
// or the ruler labels it: "+4096 carried", "0 at Take 2 entry", "-2048 first Take 2 event";
// nothing where it isn't known.
std::optional<std::string> joinValueLabel(const core::JoinItem& item, core::JoinRule rule,
                                          const core::Join& join);
// The stream a lane shows, for matching it with an item; none for velocity.
std::optional<core::JoinStream> laneStream(const core::Lane& lane);
// The lane that shows a stream, for showing an item's; none for notes and the program.
std::optional<core::Lane> streamLane(const core::JoinStream& stream);

// What the detail of an item is headed: a note's pitch and the two takes' notes, "C5 · Take 1
// (2:3 to 3:3) · Take 2 (3:2 to 3:4)", or else the item's name.
std::string joinHeading(const core::JoinItem& item, const core::Join& join,
                        const core::MeterMap& meter, core::Tick sectionStart,
                        const core::Key* key = nullptr);
// The key a join's notes are named in.
const core::Key* joinKey(const core::Song& song, const JoinPlace& place);

// The join inspector (settled 1 December 2026, as in the mock-ups in docs/mockups/joins): what
// can be chosen at one join, each item's rule changed and heard at once through an audition of
// the song, then kept as one undo step or cancelled, leaving the song as it was.
class JoinInspector
{
public:
    // Opens on a join, holding the audition; or why not: another preview being shown. A join
    // with nothing to choose opens too, to be moved (decided 2 December 2026).
    static std::variant<JoinInspector, std::string> open(core::Document& document,
                                                         const JoinPlace& place);

    const JoinPlace& place() const { return place_; }
    // What can be chosen, with the rules chosen so far.
    std::span<const core::JoinItem> items() const { return items_; }
    std::size_t focus() const { return focus_; }
    // None where there's nothing to choose.
    const core::JoinItem* focused() const { return items_.empty() ? nullptr : &items_[focus_]; }

    // Where the join can go, and moving it there, heard at once; false if it can't. Its items
    // are listed again, the focus staying on its stream where it's still there.
    std::optional<core::JoinLimits> limits() const;
    bool moveTo(core::Tick at);
    // Where it was when the inspector opened.
    core::Tick openedAt() const { return openedAt_; }

    // Tab and Shift-Tab go round the items' focus and the Keep and Cancel buttons.
    enum class Button : std::uint8_t
    {
        None,
        Keep,
        Cancel,
    };
    Button button() const { return button_; }

    // Whether the rules or the join's place differ from when it opened.
    bool changed() const;

    // Moves among the items, stopping at the ends; false if there's nowhere to go.
    bool moveItem(int by);
    // Steps the focused item's rule among those that can be chosen, stopping at the ends, or
    // chooses one by its place among the rules, from 0; heard at once. Why not, if it can't.
    std::optional<std::string> stepRule(int by);
    std::optional<std::string> chooseRule(std::size_t index);
    void tab(int by);

    // Keeps the rules and the join's place as one undo step, if they changed, and ends the
    // audition; says what it did. Cancelling ends the audition, the song as it was.
    std::string keep(const core::EditPlace& editPlace);
    void cancel();

private:
    JoinInspector(core::Document& document, const JoinPlace& place, core::TrackContent part);
    std::optional<std::string> choose(core::JoinRule rule);
    void audition();

    core::Document* document_;
    JoinPlace place_;
    core::TrackContent part_; // the part with the rules chosen so far
    std::vector<core::JoinChoice> original_;
    std::vector<core::TakeRange> originalComp_;
    core::Tick openedAt_ = 0;
    std::vector<core::JoinItem> items_;
    std::size_t focus_ = 0;
    Button button_ = Button::None;
    core::Document::PreviewHold audition_;
};

// The inspector on the view's panel, as in the mock-ups: on the left "Take join" and where,
// above the items, each with its rule, the focused one lit, the list scrolled to keep it in
// sight; then on the right its detail: a heading, a button for each of its rules, the one
// chosen lit and those that can't be chosen dim, and what the rule does, as a sentence. Keep
// and Cancel are at the bottom right, as on any panel being edited.
Region joinInspectorRegion(const JoinInspector& inspector, const core::Song& song, Rect bounds,
                           CellSize cell);
// The same panel for a join the cursor is on, not being edited, as a ramp's inspector shows it
// (decided 2 December 2026): the items and their rules and the first's detail, nothing lit and
// no Keep or Cancel; with no items, that there's nothing to choose.
Region joinPanelRegion(const JoinPlace& place, std::span<const core::JoinItem> items,
                       const core::Song& song, Rect bounds, CellSize cell);

} // namespace modal::ui
