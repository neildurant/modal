// SPDX-License-Identifier: GPL-3.0-or-later

// , h f and :chord-find (agreed 15 December 2026): finds the chords in notes played and makes
// them chord objects, with the settings panel open to say how, the result shown and heard.

#include <modal/core/chord_finding.hpp>
#include <modal/core/chords.hpp>
#include <modal/core/transforms.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/time_motions.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

namespace
{

constexpr std::string_view kTiming = "Timing";
constexpr std::string_view kMelody = "Melody";
constexpr std::string_view kBass = "Bass";
constexpr std::string_view kNotes = "Original notes";

// Each field's choices; of two, the first with its setting on.
const std::vector<std::string> kTimings{"to grid", "as played"};
const std::vector<std::string> kMelodies{"auto", "top line", "none"}; // as ChordFinding::Line
const std::vector<std::string> kBasses{"auto", "bass line", "none"};
const std::vector<std::string> kOriginals{"replace", "mute"};

std::string counted(std::size_t count, const std::string& one, const std::string& many)
{
    return std::to_string(count) + " " + (count == 1 ? one : many);
}

} // namespace

class ChordFindDraft final : public SettingsDraft
{
public:
    using Notes = std::vector<std::pair<core::TrackId, std::vector<std::size_t>>>;

    ChordFindDraft(Workspace& workspace, Notes notes)
        : workspace_(workspace)
        , notes_(std::move(notes))
        , how_(workspace.lastChordFinding_)
        , version_(workspace.document_.version())
    {
        look();
        preview_ =
            workspace.document_.holdPreview(core::Document::PreviewKind::Audition, previewed());
    }

    Inspection inspection() const override
    {
        Inspection result;
        result.kind = "Find chords · " + counted(total().objects, "chord", "chords");
        const auto add =
            [&](std::string_view heading, const std::vector<std::string>& choices, std::size_t at)
        {
            result.fields.push_back({.heading = std::string{heading},
                                     .value = choices[at],
                                     .editable = true,
                                     .choices = choices});
        };
        add(kTiming, kTimings, how_.toGrid ? 0 : 1);
        add(kMelody, kMelodies, static_cast<std::size_t>(how_.melody));
        add(kBass, kBasses, static_cast<std::size_t>(how_.bass));
        add(kNotes, kOriginals, how_.replace ? 0 : 1);
        return result;
    }

    std::optional<std::string> set(const std::string& heading, const std::string& text) override
    {
        const auto& choices = heading == kTiming   ? kTimings
                              : heading == kMelody ? kMelodies
                              : heading == kBass   ? kBasses
                                                   : kOriginals;
        const auto chosen = std::ranges::find(choices, text);
        if (chosen == choices.end())
        {
            std::string named;
            for (const auto& choice : choices)
                named += (named.empty() ? "" : &choice == &choices.back() ? " or " : ", ") + choice;
            return heading + " is " + named;
        }
        choose(heading, static_cast<std::size_t>(chosen - choices.begin()));
        return std::nullopt;
    }

    std::optional<std::string> step(const std::string& heading, int steps) override
    {
        const int count = heading == kMelody || heading == kBass ? 3 : 2;
        const int now = heading == kMelody   ? static_cast<int>(how_.melody)
                        : heading == kBass   ? static_cast<int>(how_.bass)
                        : heading == kTiming ? (how_.toGrid ? 0 : 1)
                                             : (how_.replace ? 0 : 1);
        choose(heading, static_cast<std::size_t>(((now + steps) % count + count) % count));
        return std::nullopt;
    }

    bool commit() override
    {
        const auto all = total();
        if (all.objects == 0)
        {
            workspace_.refuse("No chords found to keep" + left(all));
            return false;
        }
        preview_.reset();
        workspace_.lastChordFinding_ = how_;
        workspace_.document_.edit("Find " + counted(all.objects, "chord", "chords"),
                                  workspace_.view().place(),
                                  [&](core::Song& song) { apply(song, found_, how_.replace); });
        if (auto why = workspace_.document_.takeRefusal())
        {
            workspace_.refuse(std::move(*why));
            return true;
        }
        auto said = "Found " + counted(all.objects, "chord", "chords") + " in " +
                    counted(all.used, "note", "notes") + (how_.replace ? "" : ", now muted");
        if (all.inexact > 0)
            said += "; " + std::to_string(all.inexact) + " not voiced exactly as played";
        workspace_.setMessage(said + left(all), MessageKind::Information);
        return true;
    }

    std::string hint() const override
    {
        // The chords by name, as far as a line shows them.
        std::string names;
        std::size_t shown = 0;
        const auto& song = workspace_.document_.underlying();
        for (const auto& [track, found] : found_)
        {
            for (const auto& object : found.objects)
            {
                if (++shown > 8)
                    continue;
                names +=
                    core::chordText(object.chord, workspace_.chordKey(song, track, object.start),
                                    workspace_.ownChords()) +
                    " ";
            }
        }
        if (shown == 0)
            names = "No chords found ";
        else if (shown > 8)
            names += "… ";
        return names + "· Tab moves · Ctrl-Enter keeps · Esc cancels";
    }

    std::optional<std::string> stale() const override
    {
        if (workspace_.document_.version() == version_)
            return std::nullopt;
        return "The song changed while finding its chords";
    }

private:
    using Found = std::vector<std::pair<core::TrackId, core::FoundChords>>;
    struct Total
    {
        std::size_t objects = 0;
        std::size_t used = 0;
        std::size_t inexact = 0;
        std::size_t unnamed = 0;
    };

    // Sets a field to one of its choices, by its place among them.
    void choose(std::string_view heading, std::size_t choice)
    {
        if (heading == kTiming)
            how_.toGrid = choice == 0;
        else if (heading == kMelody)
            how_.melody = static_cast<core::ChordFinding::Line>(choice);
        else if (heading == kBass)
            how_.bass = static_cast<core::ChordFinding::Line>(choice);
        else
            how_.replace = choice == 0;
        show();
    }

    void look()
    {
        const auto& song = workspace_.document_.underlying();
        std::vector<core::Tick> sections;
        for (std::size_t s = 0; s <= song.sections().size(); ++s)
            sections.push_back(song.sectionStart(s));
        found_.clear();
        for (const auto& [id, events] : notes_)
        {
            const auto& meter = song.meter(id);
            const auto grid = std::max<core::Tick>(song.track(id)->grid.toTicks(song.ppqn()), 1);
            core::ChordFinding how{
                .meter = meter, .sections = sections, .existing = song.chordObjects(id)};
            how.together = [&](core::Tick first, core::Tick tick)
            { return together(song, first, tick, workspace_.chordWindow_); };
            if (how_.toGrid)
            {
                how.snap = [&meter, grid](core::Tick tick)
                { return core::nearestGridLine(meter, tick, grid); };
                how.shortest = grid;
            }
            how.melody = how_.melody;
            how.bass = how_.bass;
            how.own = workspace_.ownChords();
            found_.emplace_back(id, core::findChords(song.events(id), events, how));
        }
    }

    void show()
    {
        look();
        preview_.change(previewed());
        workspace_.refresh();
    }

    Total total() const
    {
        Total all;
        for (const auto& [track, found] : found_)
        {
            all.objects += found.objects.size();
            all.used += found.used.size();
            all.inexact += found.inexact;
            all.unnamed += found.unnamed;
        }
        return all;
    }

    static std::string left(const Total& all)
    {
        return all.unnamed == 0 ? std::string{}
                                : "; " + counted(all.unnamed, "place", "places") +
                                      " left, making no chord it knows";
    }

    static void apply(core::Song& song, const Found& all, bool replace)
    {
        for (const auto& [track, found] : all)
        {
            song.updateEvents(track,
                              [&](core::EventList& events)
                              {
                                  std::vector<core::Event> muted;
                                  for (auto i = found.used.rbegin(); i != found.used.rend(); ++i)
                                  {
                                      muted.push_back(events[*i]);
                                      events.erase(*i);
                                  }
                                  if (replace)
                                      return;
                                  for (auto& event : muted)
                                  {
                                      event.muted = true;
                                      events.insert(std::move(event));
                                  }
                              });
            for (const auto& object : found.objects)
                song.addChordObject(track, object);
        }
    }

    core::Document::Preview previewed() const
    {
        return [found = found_, replace = how_.replace](const core::Song& song)
        {
            auto shown = song;
            apply(shown, found, replace);
            return shown;
        };
    }

    Workspace& workspace_;
    Notes notes_;
    Workspace::ChordFindingSettings how_;
    Found found_;
    std::uint64_t version_;
    core::Document::PreviewHold preview_;
};

CommandResult Workspace::findChords()
{
    if (settingsDraft_)
        return {true};
    if (document_.hasPreview())
        return CommandResult::error("Not while another preview is shown");
    const auto& song = document_.song();
    if (const auto target = view().editTarget(); target && target->take)
        return CommandResult::error("Chord objects belong to the part, not a take: find them on "
                                    "the comp");
    ChordFindDraft::Notes notes;
    bool drums = false;
    const auto take = [&](core::TrackId id, std::vector<std::size_t> events)
    {
        const auto all = song.events(id).all();
        std::erase_if(events, [&](std::size_t i) { return !all[i].isNote() || all[i].muted; });
        if (events.empty())
            return;
        if (song.track(id)->percussion)
            drums = true;
        else
            notes.emplace_back(id, std::move(events));
    };
    if (selection_)
    {
        const auto target = view().target("visual", 1);
        if (!target)
            return {true, {}, false, true}; // which has said why
        for (const auto& part : target->parts)
            take(part.target.track, part.events);
    }
    else
    {
        // The bar's on the cursor's track, or on the strip its section's on every track.
        const auto [from, to] = tempoRampSpan();
        for (const auto& track : song.tracks())
        {
            if (where() != Where::Strip && view().cursor().track != track->id())
                continue;
            std::vector<std::size_t> events;
            const auto all = song.events(track->id()).all();
            for (std::size_t i = 0; i < all.size(); ++i)
                if (all[i].tick >= from && all[i].tick < to)
                    events.push_back(i);
            take(track->id(), std::move(events));
        }
    }
    if (notes.empty())
        return CommandResult::error(drums        ? "Chords aren't found on a percussion track"
                                    : selection_ ? "There are no notes in the selection"
                                    : where() == Where::Strip ? "There are no notes in this section"
                                                              : "There are no notes in this bar");
    for (const auto& [track, events] : notes)
        if (const auto refusal = recording_.eventEditRefusal(track))
            return CommandResult::error(*refusal);
    openSettingsDraft(std::make_unique<ChordFindDraft>(*this, std::move(notes)), kTiming);
    refresh();
    return {true};
}

} // namespace modal::ui
