// SPDX-License-Identifier: GPL-3.0-or-later

// , h s and :chord-substitute (agreed 18 December 2026): chords to try in place of the chord
// object at the cursor, listed in the settings panel with its voicing beside them, each shown and
// heard in its place as it's chosen.

#include <modal/core/chord_object.hpp>
#include <modal/core/chord_substitutes.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/pitch.hpp>
#include <modal/ui/chord_object_fields.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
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

constexpr std::string_view kChord = "Chord";
// The chord object's fields offered beside the list, as its inspector has them.
constexpr std::array<std::string_view, 4> kVoicing{"Register", "Inversion", "Shape", "Leading"};
constexpr int kVoicingCells = 30; // what they need beside the list

// How one chord moves to the next, as "2 shared, up 4th".
std::string moveText(const core::ChordMove& move)
{
    constexpr std::array<std::string_view, 7> kIntervals{"", "m2", "M2", "m3", "M3", "4th", ""};
    const auto root =
        move.root == 0 ? std::string{"same root"}
        : move.root == 6
            ? std::string{"tritone"}
            : std::string{move.root > 0 ? "up " : "down "} +
                  std::string{kIntervals[static_cast<std::size_t>(std::abs(move.root))]};
    return std::to_string(move.shared) + " shared, " + root;
}

// Columns of text, each as wide as its widest with two spaces after it.
class Columns
{
public:
    void widen(const std::vector<std::string>& row)
    {
        widths_.resize(std::max(widths_.size(), row.size()));
        for (std::size_t i = 0; i < row.size(); ++i)
            widths_[i] = std::max(widths_[i], decodeUtf8(row[i]).size());
    }
    std::string text(const std::vector<std::string>& row) const
    {
        std::string line;
        for (std::size_t i = 0; i < row.size(); ++i)
        {
            line += row[i];
            if (i + 1 < row.size())
                line.append(widths_[i] + 2 - decodeUtf8(row[i]).size(), ' ');
        }
        return line;
    }
    std::size_t width() const
    {
        std::size_t all = 0;
        for (const auto each : widths_)
            all += each + 2;
        return all;
    }

private:
    std::vector<std::size_t> widths_;
};

} // namespace

class ChordSubstituteDraft final : public SettingsDraft
{
public:
    ChordSubstituteDraft(Workspace& workspace, core::TrackId track, std::size_t index,
                         std::size_t openingKeys)
        : workspace_(workspace)
        , track_(track)
        , index_(index)
        , original_(workspace.document_.underlying().chordObjects(track)[index])
        , object_(original_)
        , version_(workspace.document_.version())
        , openingKeys_(openingKeys)
    {
        const auto& song = workspace.document_.underlying();
        const auto objects = song.chordObjects(track);
        if (const auto* key = core::spellingKey(song, track, original_.start))
            key_ = *key;
        // Its names spelled as the chord-name lane spells them, by the key its section's notes
        // suggest where the song sets none; the substitutes themselves still go by the song's.
        if (const auto* key = workspace.chordKey(song, track, original_.start))
            spelling_ = *key;
        // The chords heard either side: past any that are muted.
        for (std::size_t i = index; i-- > 0 && !before_;)
            if (!objects[i].muted)
                before_ = objects[i].chord;
        for (std::size_t i = index + 1; i < objects.size() && !after_; ++i)
            if (!objects[i].muted)
                after_ = objects[i].chord;
        const core::ChordSurroundings around{before_ ? &*before_ : nullptr,
                                             after_ ? &*after_ : nullptr, key_ ? &*key_ : nullptr,
                                             workspace.ownChords()};
        add(original_.chord, "as it is",
            before_ ? std::optional{core::chordMove(*before_, original_.chord)} : std::nullopt,
            after_ ? std::optional{core::chordMove(original_.chord, *after_)} : std::nullopt);
        for (auto& each : core::chordSubstitutes(original_.chord, around))
            add(std::move(each.chord), std::move(each.reason), each.before, each.after);
        preview_ =
            workspace.document_.holdPreview(core::Document::PreviewKind::Audition, previewed());
    }

    Inspection inspection() const override
    {
        Inspection result;
        result.kind = "Substitute for " + name(original_.chord);
        const bool moves = roomForMoves();
        const auto columns = columnsOf(moves);
        std::vector<std::string> rows;
        for (const auto& each : offered_)
            rows.push_back(columns.text(rowOf(each, moves)));
        result.fields.push_back({.heading = " " + columns.text(headings(moves)),
                                 .value = rows[chosen_],
                                 .editable = true,
                                 .choices = std::move(rows),
                                 .key = std::string{kChord},
                                 .column = true});
        // The voicing as the chord object's own inspector has it.
        const auto& song = workspace_.document_.underlying();
        const auto all = chordObjectInspection(
            object_, {}, song.meter(track_), song.ppqn(), spelling_ ? &*spelling_ : nullptr,
            core::spellingKey(song, track_, object_.start), workspace_.ownChords());
        for (const auto& field : all.fields)
            if (std::ranges::find(kVoicing, field.heading) != kVoicing.end())
                result.fields.push_back(field);
        return result;
    }

    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        if (heading == kChord)
        {
            // The window may have been widened or narrowed since the list was made.
            for (const bool moves : {false, true})
            {
                const auto columns = columnsOf(moves);
                for (std::size_t i = 0; i < offered_.size(); ++i)
                {
                    if (columns.text(rowOf(offered_[i], moves)) != text)
                        continue;
                    chosen_ = i;
                    object_.chord = offered_[i].chord;
                    show();
                    return std::nullopt;
                }
            }
            return std::nullopt;
        }
        auto changed = object_;
        if (auto why = setChordObjectField(changed, heading, text,
                                           workspace_.document_.underlying().meter(track_),
                                           workspace_.ownChords()))
            return why;
        return use(changed);
    }

    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        auto changed = object_;
        const auto stepped = stepChordObjectField(changed, heading, steps, 1);
        if (const auto* why = std::get_if<std::string>(&stepped))
            return *why;
        return std::get<bool>(stepped) ? use(changed) : std::nullopt;
    }

    bool commit() override
    {
        preview_.reset();
        // . opens the panel again for the chord there rather than taking the same place in what
        // would be another list.
        if (!workspace_.repeat_.replaying && openingKeys_ > 0)
            workspace_.repeat_.changeKeys.resize(openingKeys_);
        const auto was = name(original_.chord);
        if (object_ == original_)
        {
            workspace_.setMessage("The " + was + " is as it was", MessageKind::Information);
            return true;
        }
        const bool same = object_.chord == original_.chord;
        const auto now = name(object_.chord);
        auto& document = workspace_.document_;
        document.edit((same ? "Change the " + was : "Substitute " + now + " for " + was) + " in " +
                          document.underlying().track(track_)->name,
                      workspace_.view().place(),
                      [&](core::Song& song) { song.replaceChordObject(track_, index_, object_); });
        if (auto why = document.takeRefusal())
        {
            workspace_.refuse(std::move(*why));
            return true;
        }
        workspace_.setMessage(same ? "Kept the " + was + "'s changes" : now + " in place of " + was,
                              MessageKind::Information);
        return true;
    }

    std::string hint() const override
    {
        // What it plays, then how it moves where the list hasn't room to say.
        std::string notes;
        for (const int pitch : pitches())
            notes +=
                core::pitchName(static_cast<std::uint8_t>(pitch), key_ ? &*key_ : nullptr) + " ";
        const auto& now = offered_[chosen_];
        if (!roomForMoves())
        {
            if (now.before)
                notes += "· from " + name(*before_) + ": " + moveText(*now.before) + " ";
            if (now.after)
                notes += "· to " + name(*after_) + ": " + moveText(*now.after) + " ";
        }
        return notes + "· Tab moves · Space plays the song with it · Ctrl-Enter keeps · "
                       "Esc cancels";
    }

    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while choosing a chord";
    }

private:
    struct Offered
    {
        core::Chord chord;
        std::string reason;
        std::optional<core::ChordMove> before;
        std::optional<core::ChordMove> after;
    };

    void add(core::Chord chord, std::string reason, std::optional<core::ChordMove> before,
             std::optional<core::ChordMove> after)
    {
        offered_.push_back({std::move(chord), std::move(reason), before, after});
    }

    std::string name(const core::Chord& chord) const
    {
        return core::chordText(chord, spelling_ ? &*spelling_ : nullptr, workspace_.ownChords());
    }

    // A line of the list: the chord, why, and how it moves from the one before and to the next.
    std::vector<std::string> rowOf(const Offered& each, bool moves) const
    {
        std::vector<std::string> row{name(each.chord), each.reason};
        if (moves && each.before)
            row.push_back(moveText(*each.before));
        if (moves && each.after)
            row.push_back(moveText(*each.after));
        return row;
    }
    std::vector<std::string> headings(bool moves) const
    {
        std::vector<std::string> row{
            std::to_string(chosen_ + 1) + " of " + std::to_string(offered_.size()), "Why"};
        if (moves && before_)
            row.push_back("From " + name(*before_));
        if (moves && after_)
            row.push_back("To " + name(*after_));
        return row;
    }
    Columns columnsOf(bool moves) const
    {
        Columns columns;
        columns.widen(headings(moves));
        // As wide whichever is chosen, so the columns keep their places.
        columns.widen({std::to_string(offered_.size()) + " of " + std::to_string(offered_.size())});
        for (const auto& each : offered_)
            columns.widen(rowOf(each, moves));
        return columns;
    }
    bool roomForMoves() const
    {
        return static_cast<int>(columnsOf(true).width()) + kVoicingCells <=
               workspace_.width_ / std::max(workspace_.cell_.width, 1);
    }

    std::optional<std::string> use(const core::ChordObject& changed)
    {
        if (auto why = leadingRefusal(workspace_.document_.underlying().chordObjects(track_),
                                      index_, changed))
            return why;
        object_ = changed;
        show();
        return std::nullopt;
    }

    // In its place in the song, and heard by itself unless the song is playing.
    void show()
    {
        preview_.change(previewed());
        workspace_.refresh();
        std::vector<core::Note> notes;
        for (const int pitch : pitches())
            notes.push_back({static_cast<std::uint8_t>(pitch),
                             static_cast<std::uint8_t>(object_.velocity), object_.length});
        workspace_.auditionChord(track_, notes, object_.start);
    }

    std::vector<int> pitches() const
    {
        const auto all = core::chordObjectVoicings(
            previewed()(workspace_.document_.underlying()).chordObjects(track_));
        return all[index_];
    }

    core::Document::Preview previewed() const
    {
        return [track = track_, index = index_, object = object_](const core::Song& song)
        {
            auto shown = song;
            shown.replaceChordObject(track, index, object);
            return shown;
        };
    }

    Workspace& workspace_;
    core::TrackId track_;
    std::size_t index_;
    core::ChordObject original_;
    core::ChordObject object_;
    std::optional<core::Key> key_;
    std::optional<core::Key> spelling_;
    std::optional<core::Chord> before_;
    std::optional<core::Chord> after_;
    std::vector<Offered> offered_; // the chord as it is first
    std::size_t chosen_ = 0;
    std::uint64_t version_;
    std::size_t openingKeys_;
    core::Document::PreviewHold preview_;
};

CommandResult Workspace::substituteChord()
{
    if (settingsDraft_)
        return {true};
    if (document_.hasPreview())
        return CommandResult::error("Not while another preview is shown");
    const bool onOne =
        (where() == Where::PianoRoll && pianoRoll().currentChordObject().has_value()) ||
        (where() == Where::EventList && eventList_->onChordObject());
    if (!onOne)
        return CommandResult::error("There's no chord object here to substitute; " +
                                    keysFor("chord-find") + " finds chords in notes");
    if (const auto target = view().editTarget(); target && target->take)
        return CommandResult::error("Chord objects belong to the part, not a take: substitute "
                                    "them on the comp");
    const auto target = view().target("object-chord-object", 1);
    if (!target || target->parts.empty() || target->parts.front().chords.empty())
        return {true, {}, false, true}; // which has said why
    const auto& part = target->parts.front();
    if (const auto refusal = recording_.eventEditRefusal(part.target.track))
        return CommandResult::error(*refusal);
    openSettingsDraft(std::make_unique<ChordSubstituteDraft>(
                          *this, part.target.track, part.chords.front(), repeat_.changeKeys.size()),
                      kChord);
    refresh();
    return {true};
}

} // namespace modal::ui
