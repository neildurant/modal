// SPDX-License-Identifier: GPL-3.0-or-later

#include "workspace_commands.hpp"

#include <modal/core/pitch.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/clipboard.hpp>
#include <modal/ui/completion.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/event_edit.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/event_text.hpp>
#include <modal/ui/file_commands.hpp>
#include <modal/ui/inspector.hpp>
#include <modal/ui/key_notation.hpp>
#include <modal/ui/palette.hpp>
#include <modal/ui/ports.hpp>
#include <modal/ui/settings.hpp>
#include <modal/ui/track_fields.hpp>
#include <modal/ui/view_parts.hpp>
#include <modal/ui/view_state.hpp>
#include <modal/ui/window_commands.hpp>
#include <modal/ui/workspace.hpp>

#include <algorithm>
#include <array>
#include <cassert>
#include <cctype>
#include <charconv>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <system_error>
#include <tuple>
#include <utility>
#include <vector>

namespace modal::ui
{

namespace
{
std::string_view withoutSpaces(std::string_view text)
{
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos)
        return {};
    return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

// A register's letter, as its lower case.
char32_t lowerLetter(char32_t letter)
{
    return letter >= U'A' && letter <= U'Z' ? letter - U'A' + U'a' : letter;
}

bool isShared(std::string_view name)
{
    // The transforms are too, from their table.
    const auto shared = sharedCommands();
    return std::ranges::find(shared, name, &CommandInfo::name) != shared.end() ||
           Workspace::findTransform(name) != nullptr;
}

// The kind of selection v, V and Ctrl-v make.
SelectionKind selectionKind(std::string_view command)
{
    return command == "visual"        ? SelectionKind::Range
           : command == "visual-rows" ? SelectionKind::Rows
                                      : SelectionKind::Box;
}

} // namespace

core::NoteFraction Workspace::timingUnit(core::NoteFraction grid) const
{
    return settings_ ? core::parseNoteFraction(settings_->text("timingunit")).value_or(grid) : grid;
}

Keymap Workspace::defaultKeymap()
{
    // Read once: the built-in modalrc and the commands it binds never change while running.
    static const Keymap keymap = []
    {
        Config config;
        CommandRegistry all;
        all.add(commands());
        all.add(windowCommands());
        all.add(fileCommands());
        ConfigReader reader{config, all};
        reader.runText(builtInModalrc(), "built-in modalrc", {});
        assert(reader.errors().empty()); // the tests run the built-in modalrc too
        return config.keymap;
    }();
    return keymap;
}

Workspace::Workspace(CommandRegistry& registry, core::Document& document, Keymap keymap,
                     std::int64_t timeout)
    : commands_(registry)
    , document_(document)
    , eventList_(std::make_unique<EventListView>(document, static_cast<ViewHost&>(*this)))
    , arrange_(std::make_unique<ArrangeView>(document, static_cast<ViewHost&>(*this)))
    , pianoRoll_(std::make_unique<PianoRollView>(document, static_cast<ViewHost&>(*this)))
    , tracks_(std::make_unique<TracksView>(document, static_cast<ViewHost&>(*this)))
    , ports_(std::make_unique<PortsView>(document, static_cast<ViewHost&>(*this)))
    , current_(eventList_.get())
    , keymap_(std::move(keymap))
    , keys_(timeout)
{
    keys_.setTakesCharacter([this](std::string_view command) { return takesCharacter(command); });
    for (const auto& info : commands())
    {
        registry.add(
            info,
            [this, name = info.name](const CommandCall& call) -> CommandResult
            {
                // Editing a take, the song's time and sections stay as they are, as a take's
                // span would move under it (agreed 29 November 2026).
                if (editingTake() &&
                    (name == "bar-insert" || name == "bar-delete" || name == "rebar" ||
                     name == "visual-delete-time" || name == "label-to-section" ||
                     (name.starts_with("section-") && name != "section-rename" &&
                      name != "section-play" && name != "section-key")))
                    return {false, "Not while editing a take", false, true};
                if (name == "port")
                {
                    return port(call.arguments);
                }
                if (name == "zen")
                    return zen(call.arguments);
                if (name == "tempo-strip")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return tempoStrip(call.arguments);
                }
                if (name == "key" || name == "key-transpose" || name == "harmony-delete" ||
                    name == "section-key" || name == "chord" || name == "chord-bake" ||
                    name == "chord-find" || name == "chord-substitute")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return name == "key"                ? keyCommand(call.arguments)
                           : name == "section-key"      ? findSectionKeys()
                           : name == "key-transpose"    ? transposeKeysCommand(call.arguments)
                           : name == "chord"            ? chordCommand(call.arguments)
                           : name == "chord-bake"       ? bakeChords()
                           : name == "chord-find"       ? findChords()
                           : name == "chord-substitute" ? substituteChord()
                                                        : deleteHarmony();
                }
                if (name == "tempo-scale")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return scaleTempo(call.arguments);
                }
                if (name == "tempo-thin" || name == "tempo-dedupe")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return name == "tempo-thin" ? thinTempo(call.arguments) : dedupeTempo();
                }
                if (name == "selection-grow" || name == "selection-shrink")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return name == "selection-grow" ? growRegion() : shrinkRegion();
                }
                if (name == "countin" || name == "preroll")
                {
                    return countIn(call.arguments, name == "preroll");
                }
                if (name == "event-insert")
                {
                    return insertEvent(call.arguments);
                }
                if (name == "phrase")
                {
                    if (!offered(name))
                        return {sayWhereFor(name)};
                    return phraseCommand(call.arguments);
                }
                if (name == "loop")
                    return loop(call.arguments);
                if (name == "loop-labels")
                    return chooseLoopLabel();
                if (name == "loop-clear")
                    return clearLoop();
                if (name == "loop-toggle")
                    return toggleLoop();
                if (name == "punch")
                    return punch(call.arguments);
                if (name == "punch-labels")
                    return chooseLoopLabel(std::nullopt, LabelPurpose::Punch);
                if (name == "punch-clear")
                    return clearPunch();
                if (name == "punch-toggle")
                    return togglePunch();
                if (name == "take-next" || name == "take-previous")
                    return stepTake(call.count, name == "take-next");
                if (name == "take-discard")
                    return discardTakeCommand(call.count);
                if (name == "take-restore")
                    return restoreTakeCommand(call.count);
                if (name == "comp-bake")
                    return bakeCompCommand();
                if (name == "comp-choose")
                    return chooseTakeRange();
                if (name == "comp-choose-take")
                    return chooseTakeHere(call.count);
                if (name == "join-inspect")
                    return inspectJoin();
                if (name == "put-as-take")
                    return putAsTake();
                if (name == "comp-bake-to-track")
                    return bakeCompToTrackCommand();
                // On a join in the piano roll, e or Enter opens it, as on a ramp (decided
                // 2 December 2026).
                if ((name == "join-edit" || name == "inspector-edit" || name == "lane-value-set") &&
                    mode_ == Mode::Normal && call.count == 0 && current_ == pianoRoll_.get() &&
                    pianoRoll_->currentJoin())
                    return inspectJoin();
                if (name == "join-edit")
                    return {false, "Enter edits a join the cursor is on: ]j goes to the next",
                            false, true};
                if (name == "take-new")
                    return newTakeCommand();
                if (name == "take-duplicate")
                    return duplicateTakeCommand(call.count);
                if (name == "take-copy")
                    return copyToTakeCommand(call.count);
                if (name == "take-create-from-comp")
                    return createTakeFromCompCommand();
                if (name == "take-lanes-toggle" || name == "arrangement-take-lanes-toggle")
                    return toggleTakeLanes();
                if (name == "track-freeze")
                {
                    return trackFreeze(call.arguments);
                }
                if (name == "drum-map")
                    return drumMap();
                if (name == "pitch-always-show")
                    return togglePitchAlwaysShow();
                if (name == "track-import")
                    return importTracks(call);
                if (name == "ghosts-choose")
                    return chooseGhosts();
                if (name == "song-recent")
                    return showRecentSongs();
                if (name == "song-backups")
                    return showBackups();
                if (name == "song-title")
                    return songTitle(call.arguments);
                if (name == "drum-map-load" || name == "drum-map-save")
                    return drumMapFile(call, name == "drum-map-save");
                if (name == "go-pitch")
                    return pitchCommand(call.arguments, false);
                if (name == "fold" || name == "fold-toggle")
                    return foldPianoRoll(name == "fold-toggle");
                if (name == "select")
                {
                    auto arguments = call.arguments;
                    if (arguments == "pitch" || arguments.starts_with("pitch ") ||
                        arguments.starts_with("pitch\t"))
                    {
                        arguments.remove_prefix(5);
                        return pitchCommand(arguments, true);
                    }
                    return CommandResult::error(
                        "Use :select pitch followed by a pitch or drum name");
                }
                if (name == "section-insert-before" || name == "section-insert-after" ||
                    name == "section-join")
                {
                    return sectionHere(name, call.count);
                }
                if (name == "section-split")
                {
                    return section(call.arguments);
                }
                if (name == "mark-delete")
                {
                    // From keys or the palette, asking which (, l x).
                    if (call.line.empty())
                    {
                        askName("Delete the marks (a, abc, or a-d): ", "",
                                [this](const std::string& letters)
                                { report(deleteMarks(letters)); });
                        return {true};
                    }
                    return deleteMarks(call.arguments);
                }
                if (name == "label")
                {
                    return label(call.arguments);
                }
                if (name == "label-move")
                {
                    return moveLabelCommand(call.arguments);
                }
                if (name == "label-delete")
                {
                    return deleteLabels();
                }
                if (name == "label-to-section")
                {
                    return labelToSection();
                }
                if (name == "bar-delete")
                {
                    return barDelete(call.count);
                }
                if (name == "bar-insert")
                {
                    // From keys or the palette, asking how many and in what
                    // meter (decided November 2026), a count answering the first.
                    if (call.line.empty())
                    {
                        return askBarInsert(call.count);
                    }
                    return barInsert(call.arguments);
                }
                if (name == "meter-follow")
                {
                    return meterFollow();
                }
                if (name == "meter-insert" || name == "rebar")
                {
                    // From keys or the palette, asking for the meter, the prompt
                    // saying what it will change (decided 13 November 2026).
                    const bool range = name == "rebar";
                    if (!range && withoutSpaces(call.arguments) == "follow")
                    {
                        return meterFollow();
                    }
                    if (call.line.empty())
                    {
                        return askMeter(range);
                    }
                    return range ? rebar(call.arguments) : meterInsert(call.arguments);
                }
                if (name == "section-rename")
                {
                    return renameSection(call.arguments);
                }
                if (name == "track-add" || name == "track-insert-before")
                {
                    return addTracks(name == "track-insert-before", call.count, call.arguments);
                }
                if (name == "track-delete")
                {
                    return deleteTracks();
                }
                if (name == "track-merge")
                {
                    return mergeTracksCommand();
                }
                if (name == "track-yank" || name == "track-duplicate")
                {
                    return yankTracks(name == "track-duplicate", call.count);
                }
                if (name == "track-put-after" || name == "track-put-before")
                {
                    return putTracks(registers_.unnamed().wholeTracks, name == "track-put-before",
                                     call.count);
                }
                if (name == "tracks-disarm")
                {
                    return disarmTracks();
                }
                if (name == "track-rename")
                {
                    return renameTrack(call.arguments);
                }
                if (name == "default-velocity")
                    return defaultVelocity(call.arguments);
                if (name.starts_with("transform-") && !call.line.empty())
                {
                    return transformLine(name, call.arguments);
                }
                if (auto result = view().runLine(name, call.arguments))
                {
                    return *result;
                }
                if (mode_ == Mode::Visual)
                {
                    if (const auto done = runVisual(name, call.count))
                    {
                        return {*done};
                    }
                }
                if (name == "mark-go")
                {
                    awaiting_ = Awaiting{std::string{name}, call.count};
                    return {true};
                }
                if (name == "find-next" || name == "find-previous")
                {
                    return {startFind(name == "find-next", call.count)};
                }
                if (name == "find-repeat" || name == "find-repeat-back")
                {
                    return {repeatFind(name == "find-repeat", call.count)};
                }
                if (name == "search-next" || name == "search-previous")
                {
                    const bool next = name == "search-next";
                    if (!searching_.query)
                    {
                        operator_.reset();
                        mode_ = mode_ == Mode::OperatorPending ? Mode::Normal : mode_;
                        refuse("No search yet: " + keysOf("search") + " searches",
                               MessageKind::Information);
                        return {true};
                    }
                    if (mode_ == Mode::OperatorPending)
                    {
                        return {runOperator(next == searching_.forward ? "cursor-match-next"
                                                                       : "cursor-match-previous",
                                            call.count)};
                    }
                    return {goToMatch(next, call.count)};
                }
                // After an operator, every command is its motion, or gives it up.
                if (mode_ == Mode::OperatorPending)
                {
                    return {runOperator(name, call.count)};
                }
                if (isShared(name))
                {
                    return {runShared(name, call.count).value_or(false)};
                }
                return {runViewCommand(name, call.count)};
            });
    }
}

Workspace::~Workspace() = default;

void Workspace::setKeymap(Keymap keymap)
{
    keymap_ = std::move(keymap);
    operatorKeymap_.reset();
    resolvedFor_.reset();
    operatorResolvedFor_.reset();
}

// Keys bound to several commands mean the one that does something here (J joins sections on
// the strip and goes down an octave in the piano roll). Each keymap is resolved when first
// needed in a place, as many places never see an operator or Visual mode.
const Keymap& Workspace::keymapHere() const
{
    const auto here = where();
    if (resolvedFor_ != here)
    {
        keymapHere_ = keymap_.resolved([this](const std::string& c) { return offered(c); });
        resolvedFor_ = here;
    }
    return keymapHere_;
}

const Keymap& Workspace::operatorKeymapHere() const
{
    const auto here = where();
    if (operatorResolvedFor_ != here)
    {
        operatorKeymapHere_ =
            operatorKeymap().resolved([this](const std::string& c) { return offered(c); });
        operatorResolvedFor_ = here;
    }
    return operatorKeymapHere_;
}

const Keymap& Workspace::operatorKeymap() const
{
    if (operatorKeymap_)
    {
        return *operatorKeymap_;
    }
    auto& made = operatorKeymap_.emplace(keymap_);
    auto normal = keymap_.bindings(Mode::Normal);
    for (const auto& [keys, binding] : normal)
    {
        const auto* info = commands_.find(binding.command);
        // An operator's own key again takes the cursor's bar (dd, >>); another's is refused.
        const bool wanted =
            isOperator(binding.command) || binding.command == "cancel" || (info && info->motion);
        if (wanted && keymap_.match(Mode::OperatorPending, keys).binding == nullptr)
        {
            made.bind(Mode::OperatorPending, keys, binding);
        }
    }
    // Visual mode's own keys, then the objects, which select what they take (vis), then
    // Normal mode's, but for keys that start an object's (i, a).
    const auto free = [&](const std::vector<Key>& keys)
    {
        const auto match = made.match(Mode::Visual, keys);
        return match.binding == nullptr && !match.longer;
    };
    for (const auto& [keys, binding] : keymap_.bindings(Mode::OperatorPending))
    {
        const auto* info = commands_.find(binding.command);
        if (info != nullptr && info->object && free(keys))
        {
            made.bind(Mode::Visual, keys, binding);
        }
    }
    // Every command a key is bound to, as in Normal mode, so the one that does something where
    // the cursor is runs (Enter opens bars on the tracks): free as Visual mode was before them.
    std::vector<std::pair<std::vector<Key>, Binding>> added;
    for (auto& [keys, binding] : normal)
    {
        if (free(keys))
        {
            added.emplace_back(std::move(keys), std::move(binding));
        }
    }
    for (auto& [keys, binding] : added)
    {
        made.bind(Mode::Visual, std::move(keys), std::move(binding));
    }
    return made;
}

const std::vector<core::Event>& Workspace::registerEvents() const
{
    static const std::vector<core::Event> none;
    return registers_.unnamed().tracks.empty() ? none : registers_.unnamed().tracks.front();
}

std::string Workspace::pending() const
{
    std::string text = cutNext_ ? keysOf("cut-at-edges") : std::string{};
    if (registerName_)
    {
        text += keysOf("register-use") + encodeUtf8(std::u32string(1, *registerName_));
    }
    if (operator_)
    {
        text = (operator_->count > 0 ? std::to_string(operator_->count) : std::string{}) +
               keysOf(operator_->name);
    }
    if (awaiting_)
    {
        text += keysOf(awaiting_->command);
    }
    text += keys_.pending();
    if (text.empty() && finding_.naming && finding_.naming->redo)
    {
        // An operator's find that a sharp or flat may yet change (dfC).
        text =
            (finding_.naming->redo->op.count > 0 ? std::to_string(finding_.naming->redo->op.count)
                                                 : std::string{}) +
            keysOf(finding_.naming->redo->op.name) +
            keysOf(finding_.naming->forward ? "find-next" : "find-previous") + finding_.name;
    }
    return text;
}

void Workspace::resize(int width, int height, CellSize cell)
{
    // Called before every frame, so only a new size scrolls to the cursor, not playback.
    cell = {std::max(cell.width, 1), std::max(cell.height, 1)};
    if (width == width_ && height == height_ && cell.width == cell_.width &&
        cell.height == cell_.height)
    {
        return;
    }
    width_ = width;
    height_ = height;
    cell_ = cell;
    layOut();
}

bool Workspace::zenLayout() const
{
    return zen_ && (current_ == arrange_.get() || current_ == pianoRoll_.get());
}

void Workspace::setOpenSongs(std::function<OpenSongList()> songs)
{
    openSongs_ = std::move(songs);
    layOut();
}

void Workspace::setShowTabline(std::string_view value)
{
    if (showTabline_ != value)
    {
        showTabline_ = value;
        layOut();
    }
}

bool Workspace::editingInspector() const
{
    return current_ == arrange_.get()
               ? arrange_->inspectorEditor().active()
               : pianoRoll_->inspectorEditor().active() || pianoRoll_->joinInspector();
}

CommandResult Workspace::zen(std::string_view argument)
{
    if (!argument.empty() && argument != "on" && argument != "off")
        return CommandResult::error("Use :zen, :zen on or :zen off");
    const bool enabled = argument.empty() ? !zen_ : argument == "on";
    if (zen_ != enabled)
    {
        zen_ = enabled;
        layOut();
    }
    return {true, zen_ ? "Zen mode on" : "Zen mode off"};
}

CommandResult Workspace::tempoStrip(std::string_view argument)
{
    // The arrangement and the piano roll each keep their own, saved with the song (decided
    // 9 December 2026); stepped on from what's showing, as it shows before one is chosen.
    const bool arrangement = current_ == arrange_.get();
    const auto& song = document_.song();
    const auto shown =
        shownTempoStrip(song, arrangement ? song.arrangeTempoStrip : song.rollTempoStrip);
    using core::TempoStrip;
    std::optional<TempoStrip> next;
    if (argument.empty())
        next = shown == TempoStrip::Hidden  ? TempoStrip::Small
               : shown == TempoStrip::Small ? TempoStrip::Large
                                            : TempoStrip::Hidden;
    else if (argument == "hidden")
        next = TempoStrip::Hidden;
    else if (argument == "small")
        next = TempoStrip::Small;
    else if (argument == "large")
        next = TempoStrip::Large;
    else
        return CommandResult::error("Use :tempo-strip, or :tempo-strip hidden, small or large");
    const std::string said = *next == TempoStrip::Hidden  ? "hidden"
                             : *next == TempoStrip::Small ? "small"
                                                          : "large";
    const std::string whose = arrangement ? "arrangement's" : "piano roll's";
    // Stepping again before anything else undoes as one, as the lane's height does.
    document_.edit(
        "Tempo strip " + said, view().place(), [&](core::Song& changed)
        { (arrangement ? changed.arrangeTempoStrip : changed.rollTempoStrip) = next; },
        "tempo-strip");
    refresh();
    return {true, "The " + whose + " tempo strip is " + said};
}

void Workspace::layOut()
{
    if (width_ == 0)
    {
        return;
    }
    // The view's own bar and the inspector, each with half a line after it, then the view, and
    // the status line at the bottom.
    auto heights = view().topHeights(cell_);
    const bool zen = zenLayout();
    if (zen)
    {
        if (editingInspector())
            heights.erase(heights.begin());
        else
            heights.clear();
    }
    const bool showTabs = !zen && openSongs_ && showTabline_ != "off" &&
                          (showTabline_ == "always" || openSongs_().songs.size() > 1);
    songTablineHeight_ = showTabs ? cell_.height : 0;
    layout_ = layoutWindow(width_, height_, cell_, heights,
                           settingsDraft_ ? 2 + settingsPanelRows()
                           : zen          ? 1
                                          : 2,
                           cell_.height / 2, songTablineHeight_);
    view().resize(layout_, width_, cell_);
}

void Workspace::refresh()
{
    eventList_->refresh();
    arrange_->refresh();
    pianoRoll_->refresh();
    tracks_->refresh();
    ports_->refresh();
}

void Workspace::resetForSong()
{
    closeSettingsDraft();
    regionGrowth_.reset();
    closeTakeChoice();
    songChoice_.reset();
    chooser_.reset();
    drumMapChoice_.reset();
    eventInsertChoice_.reset();
    ++drumMapDialog_;
    ports_->showSong();
    lastSelection_.reset(); // gv's, which belongs to the song left
    trackImportChoice_.reset();
    ghostChoice_.reset();
    history_.clear();
    jumpedFrom_.reset();
    playedFrom_.reset();
    heard_.reset();
    wasPlaying_ = false;
    returning_ = false;
}

void Workspace::showSong()
{
    resetForSong();
    eventList_->showSong();
    arrange_->showSong();
    pianoRoll_->showSong();
    tracks_->showSong();
    // A different song plays from its start, not from where the last one's marker was (found
    // in the hardware trial, 13 November 2026).
    if (player_ != nullptr)
        player_->resetMarkerForSong();
    layOut();
    reloadDrumMaps(true);
}

// A song's own views, holding their places, with what else names places in that song. The
// Ports and Metronome pages are the window's, shown afresh for each song.
struct Workspace::SongPlace
{
    std::unique_ptr<EventListView> eventList;
    std::unique_ptr<ArrangeView> arrange;
    std::unique_ptr<PianoRollView> pianoRoll;
    std::unique_ptr<TracksView> tracks;
    View* current = nullptr;
    std::vector<View*> history;
    std::optional<SavedSelection> lastSelection;
    std::optional<SongCursor> jumpedFrom;
    core::Tick marker = 0;
};

std::shared_ptr<void> Workspace::leaveSong()
{
    closeSettingsDraft();
    recordJump(here()); // switching songs is a jump, for Ctrl-o
    if (selection_)
        endVisual();
    current_->stopPlayhead(std::nullopt);
    auto place = std::make_shared<SongPlace>();
    place->current = current_;
    place->history = std::exchange(history_, {});
    place->lastSelection = std::exchange(lastSelection_, std::nullopt);
    place->jumpedFrom = jumpedFrom_;
    place->marker = player_ != nullptr ? player_->marker() : 0;
    auto& host = static_cast<ViewHost&>(*this);
    place->eventList = std::exchange(eventList_, std::make_unique<EventListView>(document_, host));
    place->arrange = std::exchange(arrange_, std::make_unique<ArrangeView>(document_, host));
    place->pianoRoll = std::exchange(pianoRoll_, std::make_unique<PianoRollView>(document_, host));
    place->tracks = std::exchange(tracks_, std::make_unique<TracksView>(document_, host));
    // The same kind of view goes on being shown, until the next song says which.
    const auto* shown = place->current;
    current_ = shown == place->eventList.get()   ? static_cast<View*>(eventList_.get())
               : shown == place->arrange.get()   ? arrange_.get()
               : shown == place->pianoRoll.get() ? pianoRoll_.get()
               : shown == place->tracks.get()    ? tracks_.get()
                                                 : current_;
    return place;
}

void Workspace::returnToSong(std::shared_ptr<void> kept)
{
    auto place = std::static_pointer_cast<SongPlace>(std::move(kept));
    if (!place)
    {
        showSong();
        return;
    }
    resetForSong();
    eventList_ = std::move(place->eventList);
    arrange_ = std::move(place->arrange);
    pianoRoll_ = std::move(place->pianoRoll);
    tracks_ = std::move(place->tracks);
    current_ = place->current;
    history_ = std::move(place->history);
    lastSelection_ = std::move(place->lastSelection);
    jumpedFrom_ = place->jumpedFrom;
    if (player_ != nullptr)
        player_->resetMarkerForSong(place->marker);
    refresh();
    layOut();
    // The drum maps' notice was given when the song was opened.
    reloadDrumMaps(false);
}

ViewKind Workspace::shown() const
{
    return current_ == arrange_.get()     ? ViewKind::Arrangement
           : current_ == tracks_.get()    ? ViewKind::Tracks
           : current_ == ports_.get()     ? ViewKind::Ports
           : current_ == pianoRoll_.get() ? ViewKind::PianoRoll
                                          : ViewKind::EventList;
}

void Workspace::show(ViewKind kind)
{
    switch (kind)
    {
    case ViewKind::Tracks:
        switchTo(*tracks_, true);
        break;
    case ViewKind::Arrangement:
        switchTo(*arrange_, true);
        break;
    case ViewKind::EventList:
        switchTo(*eventList_, true);
        break;
    case ViewKind::PianoRoll:
        switchTo(*pianoRoll_, true);
        break;
    case ViewKind::Ports:
        lookForPorts(); // as they may have come or gone since
        switchTo(*ports_, true);
        break;
    }
}

void Workspace::open(ViewKind kind)
{
    switchTo(kind == ViewKind::Tracks        ? static_cast<View&>(*tracks_)
             : kind == ViewKind::Ports       ? static_cast<View&>(*ports_)
             : kind == ViewKind::Arrangement ? static_cast<View&>(*arrange_)
             : kind == ViewKind::PianoRoll   ? static_cast<View&>(*pianoRoll_)
                                             : static_cast<View&>(*eventList_),
             true, true);
}

void Workspace::openTake(core::EditTarget take)
{
    pianoRoll_->editTake(take);
    open(ViewKind::PianoRoll);
}

void Workspace::switchTo(View& view, bool remember, bool fresh)
{
    if (&view == current_)
    {
        if (fresh)
        {
            view.open(view.cursor());
            heard_ = noteHeardHere();
        }
        return;
    }
    closeTakeChoice();
    closeSettingsDraft();
    // Leaving the piano roll leaves the take it edits (agreed 29 November 2026).
    if (current_ == pianoRoll_.get())
        pianoRoll_->editTake(std::nullopt);
    const auto cursor = current_->cursor();
    recordJump(here()); // changing view is a jump, for Ctrl-o
    if (selection_)
        endVisual();
    current_->stopPlayhead(std::nullopt);
    if (remember)
    {
        history_.push_back(current_);
    }
    current_ = &view;
    view.refresh();
    layOut();
    if (fresh)
    {
        view.open(cursor);
    }
    else
    {
        view.setCursor(cursor);
    }
    if (wasPlaying_)
    {
        showPlayhead();
    }
    // A note the cursor opens on isn't landed on, so it isn't heard.
    heard_ = noteHeardHere();
}

bool Workspace::handle(const Key& key, std::int64_t now)
{
    keyHandled_ = true; // from now on views changed are places the user was
    // Keys typed while a macro records go into it as typed (decided October 2026, as Vim's
    // q), but for those of the binding that ends it, which it takes off: those since nothing
    // was waiting.
    if (macros_.recording != 0)
    {
        if (keys_.pending().empty())
        {
            macros_.recordedBefore = macros_.recorded.size();
        }
        macros_.recorded.push_back(key);
    }
    const auto version = document_.version();
    const auto identity = document_.song().identity();
    const auto punch = document_.song().punch;
    const auto loop = document_.song().loop;
    const bool changed = recordChange(key, now);
    if (zenLayout() && editingInspector() != !layout_.top.empty())
        layOut();
    auditionHere(version);
    registers_.settle(); // what a yank or delete took in the key, the history and "0 keeping it
    noteRanges(identity, punch, loop);
    followLoop();
    return changed;
}

void Workspace::writeClipboard(const std::string& text)
{
    if (clipboard_ && clipboard_->write)
        clipboard_->write(text);
    else
        ownClipboard_ = text;
}

std::optional<std::string> Workspace::heldClipboard() const
{
    if (clipboard_ && clipboard_->read)
        return clipboard_->read();
    return ownClipboard_;
}

std::optional<Workspace::Heard> Workspace::noteHeardHere() const
{
    if (current_ != pianoRoll_.get())
    {
        return std::nullopt;
    }
    const auto& song = document_.song();
    const auto& tracks = song.tracks();
    if (pianoRoll_->track() >= tracks.size())
    {
        return std::nullopt;
    }
    // A chord object is heard as a note is (asked for on trial, 15 December 2026).
    if (const auto object = pianoRoll_->currentChordObject())
    {
        const auto id = tracks[pianoRoll_->track()]->id();
        const auto voicings = core::chordObjectVoicings(song.chordObjects(id));
        return Heard{.track = id,
                     .tick = song.chordObjects(id)[*object].start,
                     .pitch = static_cast<std::uint8_t>(voicings[*object].front()),
                     .chordObject = object};
    }
    const auto index = pianoRoll_->currentNote();
    if (!index)
    {
        return std::nullopt;
    }
    const auto target = pianoRoll_->editTarget();
    if (!target)
    {
        return std::nullopt;
    }
    const auto id = target->track;
    const auto events = pianoRoll_->targetEvents();
    const auto& event = (*events)[*index];
    return Heard{.track = id, .tick = event.tick, .pitch = std::get<core::Note>(event.data).pitch};
}

void Workspace::auditionHere(std::uint64_t versionBefore)
{
    if (settingsDraft_)
        return; // Space auditions the draft through the transport.
    // Heard as the cursor lands on a note by any move (decided 12 November 2026), but not as a
    // Visual selection grows, nor as the song changes: an added note or one moved to a new
    // pitch is heard by the view's asking.
    const auto here = noteHeardHere();
    const bool landed = here && here != heard_ && !takeChoice_ && mode_ != Mode::Visual &&
                        mode_ != Mode::Insert && document_.version() == versionBefore;
    heard_ = here;
    if (landed && here->chordObject)
    {
        pianoRoll_->hearChordObject(*here->chordObject);
    }
    else if (landed)
    {
        auditionNote(here->track, (*pianoRoll_->targetEvents())[*pianoRoll_->currentNote()]);
    }
}

void Workspace::sendValue(core::TrackId track, const core::EventData& data)
{
    if (player_ != nullptr && player_->playing())
    {
        (void)player_->sendValue(document_.song(), track, data);
    }
}

void Workspace::cancelDrafts()
{
    if (settingsDraft_)
    {
        closeSettingsDraft();
        layOut();
    }
    closeTakeChoice();
    endInsert();
    view().cancelEditing();
}

void Workspace::auditionNote(core::TrackId track, const core::Event& note)
{
    // Not while playing or recording, when it would be heard over the song.
    if (!audition_ || player_ == nullptr || player_->playing() || player_->stopping())
    {
        return;
    }
    if (const auto* played = std::get_if<core::Note>(&note.data))
    {
        (void)player_->auditionNote(document_.song(), track, note.tick, *played);
    }
}

void Workspace::auditionChord(core::TrackId track, std::span<const core::Note> notes,
                              core::Tick tick)
{
    if (!audition_ || player_ == nullptr || player_->playing() || player_->stopping())
    {
        return;
    }
    (void)player_->auditionChord(document_.song(), track, tick, notes);
}

bool Workspace::takesCharacter(std::string_view command) const
{
    return command == "register-use" || command == "mark-set" || command == "mark-go" ||
           command == "find-next" || command == "find-previous" || command == "macro-play" ||
           (command == "macro-record" && macros_.recording == 0);
}

bool Workspace::characterAfter(std::string_view command, const Key& key, int count)
{
    if (key.named == NamedKey::Escape)
    {
        if (operator_)
        {
            operator_.reset(); // d' Escape gives the operator up too
            mode_ = Mode::Normal;
        }
        return true;
    }
    if (key.named != NamedKey::None || (key.modifiers & (kCtrl | kAlt)) != 0)
    {
        refuse(keysFor(command) + (command.starts_with("find-") ? " takes a note name after it"
                                                                : " takes a letter after it"),
               MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        if (operator_)
        {
            operator_.reset();
            mode_ = Mode::Normal;
        }
        return true;
    }
    return withCharacter(command, key.character, count);
}

bool Workspace::withCharacter(std::string_view command, char32_t character, int count)
{
    if (command == "mark-set")
    {
        return setMark(character);
    }
    if (command == "mark-go")
    {
        return goToMark(character, count);
    }
    if (command == "find-next" || command == "find-previous")
    {
        return nameFind(command, character, count);
    }
    if (command == "macro-record" || command == "macro-play")
    {
        const bool play = command == "macro-play";
        if (play && character == U'@')
        {
            if (macros_.last == 0)
            {
                refuse("No macro played yet to play again", MessageKind::Information);
                macros_.failed = macros_.depth > 0;
                return true;
            }
            return playMacro(macros_.last, count);
        }
        if (!((character >= U'a' && character <= U'z') || (character >= U'A' && character <= U'Z')))
        {
            refuse(play ? "Macros are named by letters, @a to @z, or @@ plays the last again"
                        : "Macros are named by letters, Qa to Qz, a capital adding to one",
                   MessageKind::Information);
            macros_.failed = macros_.depth > 0;
            return true;
        }
        const char32_t name = lowerLetter(character);
        if (play)
        {
            return playMacro(name, count);
        }
        macros_.recording = name;
        const auto* had = remembered_.macro(name);
        macros_.recorded = character != name && had != nullptr ? *had : std::vector<Key>{};
        macros_.recordedBefore = macros_.recorded.size();
        return true;
    }
    if (command == "register-use")
    {
        if (!Registers::names(character))
        {
            refuse(std::string{Registers::nameRefusal()}, MessageKind::Information);
            return true;
        }
        registerName_ = character;
        registers_.beginNamed();
        return true;
    }
    return false;
}

bool Workspace::sayRegisters()
{
    // Each holding something, one a line, and the clipboard when it holds a copy from Modal.
    std::optional<EventRegister> clipboard;
    if (const auto text = heldClipboard(); text && isClipboardCopy(*text))
        clipboard = readClipboard(*text, document_.song().ppqn()).reg;
    auto lines = registers_.listing(lastPut_ ? lastPut_->index : std::nullopt,
                                    clipboard ? &*clipboard : nullptr);
    if (lines.empty())
    {
        setMessage("The registers are empty", MessageKind::Information);
        return true;
    }
    listing_ = std::move(lines);
    return true;
}

bool Workspace::setMark(char32_t character)
{
    // m Space is the play-from marker, which the keys bind apart, unless typed slowly.
    if (character == U' ')
    {
        return run("play-from-set", 0).changed;
    }
    if (character < U'a' || character > U'z')
    {
        refuse("Marks are named by letters, a to z", MessageKind::Information);
        macros_.failed = macros_.depth > 0;
        return true;
    }
    const auto cursor = view().cursor();
    core::Mark mark{.letter = static_cast<char>(character),
                    .tick = cursor.tick,
                    .track = cursor.track,
                    .pitch = core::Mark::kNoPitch};
    if (where() == Where::PianoRoll && cursor.pitch)
    {
        mark.pitch = *cursor.pitch;
    }
    document_.edit("Mark " + std::string(1, mark.letter), view().place(),
                   [&](core::Song& song) { song.setMark(mark); });
    refresh();
    return true;
}

bool Workspace::goToMark(char32_t character, int count)
{
    // A mark's place, or with ' (or `) where the cursor was before the last jump, swapping
    // with it so '' goes back and forth. Without a pitch, the cursor keeps its own; without
    // a track (the conductor's), its track.
    const bool back = character == U'\'' || character == U'`';
    auto to = view().cursor();
    if (back)
    {
        if (!jumpedFrom_)
        {
            refuse("No jump yet to go back from", MessageKind::Information);
            macros_.failed = macros_.depth > 0;
            return true;
        }
        to = *jumpedFrom_;
    }
    else
    {
        const auto* mark = character >= U'a' && character <= U'z'
                               ? document_.song().mark(static_cast<char>(character))
                               : nullptr;
        if (mark == nullptr)
        {
            refuse(character >= U'a' && character <= U'z'
                       ? "Mark " + encodeUtf8(std::u32string(1, character)) + " isn't set"
                       : std::string{"Marks are named by letters, a to z"},
                   MessageKind::Information);
            macros_.failed = macros_.depth > 0;
            if (operator_)
            {
                operator_.reset();
                mode_ = Mode::Normal;
            }
            return true;
        }
        to.tick = mark->tick;
        if (mark->track)
        {
            to.track = mark->track;
        }
        if (mark->pitch != core::Mark::kNoPitch)
        {
            to.pitch = static_cast<std::uint8_t>(mark->pitch);
        }
    }
    if (operator_)
    {
        // The range to its time, as ]l's to a label's.
        jumpTime_ = to.tick;
        const bool done = runOperator("cursor-mark", count);
        jumpTime_ = -1;
        return done;
    }
    const auto from = view().cursor();
    view().setCursor(to);
    if (mode_ != Mode::Visual)
    {
        jumped(from);
    }
    return true;
}

bool Workspace::takeTarget(std::string_view op, const OperatorTarget& target, core::Tick from,
                           core::Tick span)
{
    const auto& song = document_.song();
    EventRegister taken;
    for (const auto& part : target.parts)
    {
        const auto eventRead = core::targetEvents(song, part.target);
        auto& events = taken.tracks.emplace_back();
        for (const auto i : part.events)
        {
            auto event = (*eventRead)[i];
            event.tick -= from;
            events.push_back(std::move(event));
        }
    }
    taken.span = span;
    registers_.unnamed() = std::move(taken);
    registers_.took(op == "operator-yank" ? Taken::Yank : Taken::Delete);
    if (op == "operator-yank")
    {
        setMessage(target.what + " yanked", MessageKind::Information);
        return true;
    }
    document_.edit("Delete " + target.what, view().place(),
                   [&](core::Song& edited)
                   {
                       for (auto part : target.parts)
                       {
                           std::ranges::sort(part.events);
                           core::updateTargetEvents(edited, part.target,
                                                    [&](core::EventList& events)
                                                    {
                                                        for (auto it = part.events.rbegin();
                                                             it != part.events.rend(); ++it)
                                                        {
                                                            events.erase(*it);
                                                        }
                                                    });
                       }
                   });
    refresh();
    setMessage("Deleted " + target.what, MessageKind::Information);
    return true;
}

std::string Workspace::markAbout(const core::Mark& mark) const
{
    // Where it is: "5:1:000, Bass, C3", or "5:1:000, the conductor".
    const auto& song = document_.song();
    std::string text = positionText(song.meter(), mark.tick) + ", ";
    const auto* track = mark.track ? song.track(*mark.track) : nullptr;
    if (track == nullptr)
    {
        text += "the conductor";
    }
    else
    {
        const auto index = std::ranges::find_if(song.tracks(), [&](const auto& t)
                                                { return t->id() == *mark.track; }) -
                           song.tracks().begin();
        text += track->name.empty() ? "Track " + std::to_string(index + 1) : track->name;
    }
    if (mark.pitch != core::Mark::kNoPitch)
    {
        text += ", " + core::pitchName(static_cast<std::uint8_t>(mark.pitch),
                                       core::spellingKey(song, mark.track, mark.tick));
    }
    return text;
}

std::string Workspace::fileInfo() const
{
    const auto shown = [&](const std::filesystem::path& file)
    {
        std::error_code error;
        auto path = std::filesystem::absolute(file, error);
        path = (error ? file : path).lexically_normal();
        if (home_)
        {
            const auto relative = path.lexically_relative(home_->lexically_normal());
            if (!relative.empty() && *relative.begin() != "..")
                return utf8Text(std::filesystem::path{"~"} / relative);
        }
        return utf8Text(path);
    };
    const auto& song = document_.song();
    std::vector<std::string> parts;
    if (!song.title.empty())
        parts.push_back("\"" + song.title + "\"");
    if (const auto& file = document_.file())
        parts.push_back(shown(*file));
    else if (const auto& imported = document_.importedFrom())
        parts.push_back("imported from " + utf8Text(imported->filename()));
    else
        parts.emplace_back("No file");
    if (document_.modified())
        parts.emplace_back("modified");
    const auto bars = song.meter().toBarBeatTick(song.end()).bar - 1;
    auto time = songTime(song.tempo().toTime(song.end()));
    time = time.substr(0, time.find('.'));
    parts.push_back(std::to_string(bars) + (bars == 1 ? " bar, " : " bars, ") + time);
    std::string text;
    for (const auto& part : parts)
        text += (text.empty() ? "" : " · ") + part;
    return text;
}

bool Workspace::sayMarks()
{
    std::vector<std::pair<std::string, std::string>> lines;
    for (const auto& mark : document_.song().marks())
    {
        lines.emplace_back(std::string(1, mark.letter), markAbout(mark));
    }
    if (lines.empty())
    {
        setMessage("No marks set", MessageKind::Information);
        return true;
    }
    listing_ = std::move(lines);
    return true;
}

CommandResult Workspace::deleteMarks(std::string_view letters)
{
    // :mark-delete a, abc, a-d, as Vim's :delmarks; one undo step.
    std::string wanted;
    for (std::size_t i = 0; i < letters.size(); ++i)
    {
        const char c = letters[i];
        if (c == ' ')
        {
            continue;
        }
        if (c < 'a' || c > 'z')
        {
            return CommandResult::error("Marks are named by letters: a, abc, or a-d");
        }
        if (i + 2 < letters.size() && letters[i + 1] == '-')
        {
            const char last = letters[i + 2];
            if (last < c || last > 'z')
            {
                return CommandResult::error("Marks are named by letters: a, abc, or a-d");
            }
            for (char l = c; l <= last; ++l)
            {
                wanted += l;
            }
            i += 2;
            continue;
        }
        wanted += c;
    }
    if (wanted.empty())
    {
        return CommandResult::error("Which marks? :mark-delete a, abc, or a-d");
    }
    std::string gone;
    for (const char c : wanted)
    {
        if (document_.song().mark(c) != nullptr && gone.find(c) == std::string::npos)
        {
            gone += c;
        }
    }
    if (gone.empty())
    {
        return {false, "No marks there to delete", false};
    }
    std::string names;
    for (const char c : gone)
    {
        names += (names.empty() ? "" : ", ") + std::string(1, c);
    }
    auto title = (gone.size() == 1 ? "Delete mark " : "Delete marks ") + names;
    document_.edit(title, view().place(),
                   [&](core::Song& song)
                   {
                       for (const char c : gone)
                       {
                           song.removeMark(c);
                       }
                   });
    refresh();
    return {true, title.replace(0, 6, "Deleted"), false};
}

bool Workspace::handleKey(const Key& key, std::int64_t now)
{
    // f and F repeat a find while it's the last thing done, any other key ending that, but for
    // a count or keys waiting for more.
    searching_.gnKept = false;
    refused_ = false;
    if (takeChoice_)
        return takeChoiceKey(key);
    if (songChoice_)
        return songChoiceKey(key);
    if (chooser_)
        return chooserKey(key);
    if (trackImportChoice_)
        return trackImportKey(key);
    if (ghostChoice_)
        return ghostChoiceKey(key);
    if (recentChoice_)
        return recentKey(key);
    if (backupChoice_)
        return backupKey(key);
    if (filePicker_ && question_ && mode_ == Mode::Normal)
    {
        const auto match = keymap_.match(Mode::CommandLine, std::vector<Key>{key});
        if (match.binding != nullptr && match.binding->command == "panic")
            return run("panic", 0).changed;
    }
    if (drumMapChoice_)
    {
        const auto match = keymap_.match(mode_, std::vector<Key>{key});
        if (match.binding != nullptr && match.binding->command == "panic")
            return run("panic", 0).changed;
        return drumMapChoiceKey(key);
    }
    if (freezeChoice_)
    {
        return freezeChoiceKey(key);
    }
    if (eventInsertChoice_)
        return eventInsertChoiceKey(key);
    if (trackMove_)
    {
        return trackMoveKey(key);
    }
    widenSelection(); // a key run at a pause may have moved the cursor
    const bool changed = takeKey(key, now);
    widenSelection();
    // gn's run through matches, the same; . and n keep it, and the keys of an answer to ^.
    if (!searching_.gnKept && keys_.pending().empty() && mode_ != Mode::CommandLine && !operator_)
    {
        searching_.gnRun = false;
    }
    // The transform menu given up (Escape, or a key it hasn't), its range with it.
    if (keys_.keys().empty())
    {
        transformTarget_.reset();
    }
    return changed;
}

bool Workspace::takeKey(const Key& key, std::int64_t now)
{
    lastTime_ = now;
    // A listing showing (:registers) takes the next key to close it, and nothing else.
    if (!std::exchange(listing_, {}).empty())
    {
        message_.clear();
        return true;
    }
    stopKeepsMessage_ = std::exchange(punchedOutMessage_, std::nullopt);
    const bool hadMessage = !std::exchange(message_, std::string{}).empty();
    // A question asked takes only its answers: y for yes, n for no, and Escape to stop a run of
    // them or give it up; any other key shows it again, rather than being taken for no (decided
    // November 2026).
    if (question_)
    {
        const bool escape = key.named == NamedKey::Escape;
        const bool plain = key.named == NamedKey::None && (key.modifiers & (kCtrl | kAlt)) == 0;
        const bool yes = plain && key.character == U'y';
        const bool no = plain && key.character == U'n';
        if (!yes && !no && !escape)
        {
            setMessage(question_->text, MessageKind::Warning);
            return true;
        }
        auto question = *std::exchange(question_, std::nullopt);
        if (yes)
        {
            question.yes();
        }
        else if (escape && question.stop)
        {
            question.stop();
        }
        else if (no && question.no)
        {
            question.no();
        }
        else
        {
            refuse("Nothing done", MessageKind::Information);
        }
        if (!question_ && !settingsDraft_)
        {
            endVisual(); // a selection the question was about
        }
        return true;
    }
    // Space plays the song with a settings draft, except once typing in a field has begun,
    // where it's part of what's typed, as a track's name (decided 4 December 2026, for Split).
    if (settingsDraft_ && key == Key::typed(U' ') && !settingsEditor_.list() &&
        (!settingsEditor_.active() || settingsEditor_.replacing()))
        return transport("play-toggle");

    // The list of keys takes the keys while it shows: q, Escape or ? closes it, j and k (or the
    // arrows and Page Down and Up) turn its pages, and other keys do nothing.
    if (keysPage_)
    {
        const auto pages = static_cast<int>(keyPages(keyList()).size());
        const bool next = key == Key::typed(U'j') || key == Key::of(NamedKey::Down) ||
                          key == Key::of(NamedKey::PageDown) || key == Key::of(NamedKey::Right);
        const bool back = key == Key::typed(U'k') || key == Key::of(NamedKey::Up) ||
                          key == Key::of(NamedKey::PageUp) || key == Key::of(NamedKey::Left);
        if (key == Key::typed(U'q') || key == Key::of(NamedKey::Escape) || key == Key::typed(U'?'))
        {
            keysPage_.reset();
        }
        else if (next || back)
        {
            keysPage_ = std::clamp(*keysPage_ + (next ? 1 : -1), 0, std::max(pages - 1, 0));
        }
        return true;
    }
    // A command waiting for a character after it ("a): the next key, Escape giving it up.
    if (const auto waiting = std::exchange(awaiting_, std::nullopt))
    {
        const bool done = characterAfter(waiting->command, key, waiting->count);
        noteWaiting(now);
        return done;
    }
    // A find's name, which a sharp or flat straight after its letter goes on (fB, then b).
    if (finding_.naming)
    {
        const bool plain = key.named == NamedKey::None && (key.modifiers & (kCtrl | kAlt)) == 0;
        if (plain && (key.character == U'#' || key.character == U'b'))
        {
            const bool done = finishNaming(key.character);
            noteWaiting(now);
            return done;
        }
        if (key.named == NamedKey::Escape && finding_.naming->redo)
        {
            cancelNaming();
            return true;
        }
        settleNaming();
        if (macros_.failed)
        {
            return true; // a find in a macro that found nothing, which stops it here
        }
    }
    // At the prompt, a character that starts no command-line binding is typed.
    if (mode_ == Mode::CommandLine && keys_.pending().empty() && key.named == NamedKey::None &&
        (key.modifiers & (kCtrl | kAlt)) == 0)
    {
        const std::vector<Key> keys{key};
        const auto match = keymap_.match(Mode::CommandLine, keys);
        if (match.binding == nullptr && !match.longer)
        {
            if (settingsDraft_)
            {
                settingsEditor_.type(key.character);
            }
            else if (view().typing())
            {
                view().type(key.character);
            }
            else
            {
                if (filePicker_ && filePicker_->choosingPlace)
                    return true;
                const bool listed = completions().has_value();
                prompt_.line.insert(key.character);
                if (prompt_.palette)
                {
                    prompt_.palette->chosen = 0; // the best of what now matches
                }
                if (filePicker_)
                    filePickerEdited();
                else if (listed)
                {
                    refilter(); // the matches follow what's typed
                }
                else
                    suggest(); // back once what's typed matches again
            }
            return true;
        }
    }
    // In Insert mode, a character that starts no binding of its own is part of the phrase.
    if (insert_ && keys_.pending().empty() && key.named == NamedKey::None &&
        (key.modifiers & (kCtrl | kAlt)) == 0)
    {
        const auto match = keymap_.match(Mode::Insert, std::vector<Key>{key});
        if (match.binding == nullptr && !match.longer)
            return insertKey(key.character);
    }
    // A digit on a view's number field starts typing it rather than a count, where the view
    // takes it (decided November 2026), so a number can be typed without Enter first.
    if (mode_ == Mode::Normal && keys_.pending().empty() && key.named == NamedKey::None &&
        (key.modifiers & (kCtrl | kAlt)) == 0 && key.character >= U'0' && key.character <= U'9' &&
        view().typeToEdit(key.character))
    {
        return true;
    }
    const auto before = pending();
    const auto typedIn = mode_;
    const auto& keymap = mode_ == Mode::OperatorPending || mode_ == Mode::Visual
                             ? operatorKeymapHere()
                             : keymapHere();
    typedKeys_.assign(keys_.keys().begin(), keys_.keys().end());
    typedKeys_.push_back(key);
    const auto actions = keys_.key(keymap, mode_, key, now);
    const auto unbound =
        shownKeys(std::vector<Key>(keys_.unbound().begin(), keys_.unbound().end()));
    const bool changed = runAll(actions);
    // Keys after an operator that are no motion give the operator up, as in Vim, saying so;
    // and keys bound to nothing say so (decided October 2026, rather than nothing happening).
    if (mode_ == Mode::OperatorPending && actions.empty() && keys_.pending().empty())
    {
        if (!unbound.empty())
        {
            refuse(unbound + " isn't a range or object after " + keysOf(operator_->name),
                   MessageKind::Information);
            macros_.failed = macros_.depth > 0;
        }
        operator_.reset();
        mode_ = Mode::Normal;
    }
    else if ((typedIn == Mode::Normal || typedIn == Mode::Visual) && !unbound.empty())
    {
        refuse(unbound + " isn't a key here", MessageKind::Information);
        macros_.failed = macros_.depth > 0;
    }
    else if (typedIn == Mode::Insert && !unbound.empty())
    {
        refuse(unbound + " does nothing in Insert mode: Escape leaves it",
               MessageKind::Information);
        macros_.failed = macros_.depth > 0;
    }
    const bool hinted = hints().has_value();
    noteWaiting(now);
    // A message said, such as for a key bound to nothing, is drawn at once.
    return changed || hadMessage || !message_.empty() || pending() != before ||
           hinted != hints().has_value();
}

Where Workspace::where() const
{
    switch (shown())
    {
    case ViewKind::Arrangement:
        return arrange_->onStrip() ? Where::Strip : Where::Tracks;
    case ViewKind::PianoRoll:
        return pianoRoll_->inLane() ? Where::Lane : Where::PianoRoll;
    case ViewKind::Tracks:
        return Where::TrackList;
    case ViewKind::Ports:
        return Where::PortList;
    case ViewKind::EventList:
        break;
    }
    return Where::EventList;
}

void Workspace::sayWholeRows()
{
    // In the piano roll, V takes its pitches across the whole track, which is more than is
    // shown, so the status line says so.
    if (selection_ && selection_->kind == SelectionKind::Rows && where() == Where::PianoRoll)
    {
        setMessage("These pitches across the whole track: is or ib narrows the time",
                   MessageKind::Information);
    }
}

bool Workspace::refuseObject(std::string_view command)
{
    // Where the object is, rather than doing something wider or narrower than it says
    // (decided November 2026).
    const auto keys = keysOf(command);
    refuse(command == "object-track"
               ? keys + " takes a track: use it on the track, not the section strip"
               : keys + " takes every track: use it on the section strip",
           MessageKind::Information);
    macros_.failed = macros_.depth > 0;
    return true;
}

bool Workspace::offered(std::string_view command) const
{
    const auto* info = commands_.find(command);
    return info == nullptr || info->where == 0 || (info->where & whereBit(where())) != 0;
}

std::optional<std::int64_t> Workspace::deadline() const
{
    auto deadline = keys_.deadline();
    if (hintsOn_ && waitingSince_ && !hintsShown_)
    {
        const auto shown = *waitingSince_ + hintDelay_;
        deadline = deadline ? std::min(*deadline, shown) : shown;
    }
    if (wasPlaying_ || recording_.pending() || (player_ != nullptr && player_->planWaiting()))
    {
        const auto frame = lastTime_ + kFrameInterval;
        deadline = deadline ? std::min(*deadline, frame) : frame;
    }
    if (inputLitUntil_)
    {
        deadline = deadline ? std::min(*deadline, *inputLitUntil_) : *inputLitUntil_;
    }
    if (inputDue_)
    {
        deadline = deadline ? std::min(*deadline, *inputDue_) : *inputDue_;
    }
    return deadline;
}

bool Workspace::inputWoken(std::int64_t now)
{
    lastTime_ = now;
    inputDue_ = now + kInputSettle;
    return takeInput();
}

bool Workspace::takeInput()
{
    if (player_ == nullptr)
    {
        return false;
    }
    const bool activity = player_->takeInput() > 0;
    if (activity)
        inputLitUntil_ = lastTime_ + kInputLightTime;
    // Said once for each loss, rather than at every message, as a flood keeps losing more.
    const auto lost = player_->inputLost();
    if (lost == inputLost_)
    {
        return activity;
    }
    const auto more = lost - inputLost_;
    inputLost_ = lost;
    setMessage("MIDI input lost: " + std::to_string(more) + (more == 1 ? " message" : " messages") +
                   ", arriving faster than it was taken",
               MessageKind::Warning);
    return true;
}

bool Workspace::wake(std::int64_t now)
{
    lastTime_ = now;
    const auto before = keys_.pending();
    const auto& keymap = mode_ == Mode::OperatorPending || mode_ == Mode::Visual
                             ? operatorKeymapHere()
                             : keymapHere();
    typedKeys_.assign(keys_.keys().begin(), keys_.keys().end());
    bool changed = runAll(keys_.timeout(keymap, now));
    if (waitingSince_ && !hintsShown_ && now >= *waitingSince_ + hintDelay_)
    {
        hintsShown_ = true;
        changed = changed || hints().has_value();
    }
    if (keys_.keys().empty() && !operator_ && !findWaiting())
    {
        waitingSince_.reset();
        hintsShown_ = false;
    }
    if (wasPlaying_ || recording_.pending())
    {
        player_->poll();
        showPlayhead();
        const bool recording = recording_.pending();
        finishRecording();
        if (recording && !recording_.pending() && player_->playing())
        {
            punchedOutMessage_.emplace(message_, messageKind_);
        }
        else if (!player_->playing())
        {
            punchedOutMessage_.reset();
        }
        changed = true;
    }
    else if (player_ != nullptr && player_->planWaiting())
    {
        player_->poll(); // handing the engine the plan it couldn't take
    }
    if (inputDue_ && now >= *inputDue_)
    {
        // Check before draining: observing that the engine has finished publishes its final
        // batch too. A large burst may take several bounded engine passes while stopped.
        inputDue_ = player_ != nullptr && player_->inputPending()
                        ? std::optional{now + kInputSettle}
                        : std::nullopt;
        changed = takeInput() || changed;
    }
    else if (wasPlaying_)
    {
        changed = takeInput() || changed; // each frame, as recording will
    }
    if (recording_.refreshPreview())
    {
        // The take as it's played, and what it replaces going as the playhead passes.
        view().refresh();
        showPlayhead(); // as refreshing may have moved the view from it
        changed = true;
    }
    if (inputLitUntil_ && now >= *inputLitUntil_)
    {
        inputLitUntil_.reset();
        changed = true;
    }
    return changed || keys_.pending() != before;
}

bool Workspace::runAll(const std::vector<Action>& actions)
{
    bool changed = false;
    fromKeys_ = true;
    for (const auto& action : actions)
    {
        changed = (action.withAfter ? characterAfter(action.command, action.after, action.count)
                                    : run(action.command, action.count).changed) ||
                  changed;
    }
    fromKeys_ = false;
    return changed;
}

void Workspace::report(const CommandResult& result)
{
    const auto kind = result.warning ? MessageKind::Warning : MessageKind::Information;
    if (result.refused)
    {
        refuse(result.message, kind);
    }
    else if (!result.message.empty() || !drumMapNotice_.empty())
    {
        auto message = result.message;
        if (auto notice = takeDrumMapNotice(); !notice.empty())
            message = message.empty() ? notice : message + "; " + notice;
        setMessage(std::move(message), kind);
    }
    // An edit the document refused, as one to a track being recorded, whatever the command
    // went on to say.
    if (auto why = document_.takeRefusal())
    {
        refuse(*why);
    }
}

CommandResult Workspace::run(std::string_view command, int count)
{
    if (command != "cut-at-edges" && !isOperator(command) && mode_ != Mode::OperatorPending)
    {
        cutNext_ = false; // | is for the next operator only
    }
    // A register named before ("a): a put puts from it, a yank or delete fills it, or with a
    // capital adds to it, the unnamed register getting what's taken either way, as in Vim.
    // (As a letter, 0 for none, rather than an optional, which GCC's release build takes for
    // uninitialised.)
    const char32_t named = command != "register-use" ? registerName_.value_or(0) : 0;
    const char32_t letter = lowerLetter(named);
    const auto letterText = encodeUtf8(std::u32string(1, letter));
    // [p and ]p aren't puts of their own, but put again in a put's place.
    const bool put =
        command.starts_with("put-") && command != "put-older" && command != "put-newer";
    std::optional<EventRegister> unnamed;
    const bool numbered = named >= U'0' && named <= U'9';
    const bool blackHole = named == U'_';
    const bool clip = named == U'+' || named == U'*';
    if (clip && put)
    {
        // A copy from Modal, in this program or another (decided 23 November 2026).
        const auto text = heldClipboard();
        if (!text || !isClipboardCopy(*text))
        {
            registerName_.reset();
            refuse("The clipboard doesn't hold a copy from Modal", MessageKind::Warning);
            return {true};
        }
        auto read = readClipboard(*text, document_.song().ppqn());
        if (!read.reg)
        {
            registerName_.reset();
            refuse("The clipboard's copy from Modal can't be read: " + read.error,
                   MessageKind::Warning);
            return {true};
        }
        unnamed = std::exchange(registers_.unnamed(), std::move(*read.reg));
    }
    else if (named != 0 && put)
    {
        auto from = registers_.forPut(named);
        if (const auto* refused = std::get_if<RegisterRefusal>(&from))
        {
            registerName_.reset();
            refuse(refused->why,
                   refused->warning ? MessageKind::Warning : MessageKind::Information);
            return {true};
        }
        unnamed = std::exchange(registers_.unnamed(), std::move(std::get<EventRegister>(from)));
    }
    const bool taking =
        command == "track-yank" || command == "event-yank" || command == "event-delete" ||
        command == "operator-yank" || command == "operator-delete" ||
        command == "visual-delete-time" || command == "bar-delete" ||
        (operator_ && (operator_->name == "operator-yank" || operator_->name == "operator-delete"));
    if (taking && named != 0)
    {
        // Refused before a delete changes the song, or a yank changes either register.
        const bool whole = where() == Where::TrackList || command == "track-yank";
        if (const auto refused = registers_.refuseTaking(named, whole))
        {
            refuse(refused->why);
            registerName_.reset();
            return {true};
        }
    }
    const auto modeBefore = mode_;
    const auto selectionBefore = put ? selection_ : std::nullopt;
    const auto versionBefore = document_.version();
    // "_ (decided 23 November 2026): a delete or yank that takes nothing, the unnamed register
    // and so the paste history and "0 as they were.
    auto keep = blackHole ? std::optional{registers_.unnamed()} : std::nullopt;
    auto result = commands_.run(command, count, mode_);
    report(result);
    if (keep)
    {
        registers_.unnamed() = std::move(*keep);
        registers_.forgetTake();
    }
    if (put && document_.version() != versionBefore)
    {
        notePut(command, count, modeBefore, selectionBefore, registers_.unnamed());
    }
    if (named != 0 && put)
    {
        registers_.unnamed() = std::move(*unnamed);
        registerName_.reset();
    }
    else if ((numbered || blackHole) && mode_ != Mode::OperatorPending && !awaiting_ &&
             !prompt_.answer)
    {
        registerName_.reset(); // for nothing but a put, or for the delete or yank done
    }
    else if (clip && mode_ != Mode::OperatorPending && !awaiting_ && !prompt_.answer)
    {
        // What was taken, onto the clipboard too, the unnamed register having it as ever.
        if (registers_.changedSinceNamed() || (taking && !refused_))
        {
            if (const auto text = clipboardText(registers_.unnamed(), document_.song().ppqn()))
            {
                writeClipboard(*text);
                setMessage((message_.empty() ? std::string{"Taken"} : message_) +
                               ", onto the clipboard",
                           messageKind_);
            }
        }
        registerName_.reset();
    }
    else if (named != 0 && mode_ != Mode::OperatorPending && !awaiting_ && !prompt_.answer)
    {
        if (registers_.changedSinceNamed() || (taking && !refused_))
        {
            // Saying which register, and adding, what it now holds.
            const auto stored = registers_.store(named);
            if (!stored.added)
            {
                setMessage((message_.empty() ? std::string{"Taken"} : message_) +
                               ", into register " + letterText,
                           messageKind_);
            }
            else
            {
                setMessage("Added to register " + letterText + ", which now holds " + stored.holds,
                           MessageKind::Information);
            }
        }
        registerName_.reset();
    }
    return result;
}

bool Workspace::runViewCommand(std::string_view command, int count)
{
    // p and P with whole tracks in the register put them as new tracks after or before the
    // cursor's, in any view with tracks, as , t p and , t P do (decided 17 November 2026,
    // after use); the Tracks view puts them as rows itself. Not into a take, which takes one
    // track's events (decided 30 November 2026).
    if (!registers_.unnamed().wholeTracks.empty() && mode_ != Mode::Visual &&
        (where() == Where::Tracks || where() == Where::PianoRoll || where() == Where::Lane ||
         where() == Where::EventList) &&
        (command == "put-merge" || command == "put-insert" || command == "put-ending" ||
         command == "put-merge-at-pitch" || command == "put-insert-at-pitch"))
    {
        const bool insert = command == "put-insert" || command == "put-insert-at-pitch";
        const auto as = putAs(registers_.unnamed(), view().editTarget(),
                              insert                    ? PutKind::Insert
                              : command == "put-ending" ? PutKind::Ending
                                                        : PutKind::Merge);
        if (const auto* refused = std::get_if<PutRefusal>(&as))
        {
            refuse(refused->why,
                   refused->warning ? MessageKind::Warning : MessageKind::Information);
            return true;
        }
        report(putTracks(registers_.unnamed().wholeTracks, insert, count));
        return true;
    }
    // In the lane, only what's offered there, so a key it leaves out (Alt-k, moving a note
    // in the notes area) doesn't reach the piano roll from it; other views say for themselves
    // why what isn't theirs is refused.
    if (where() == Where::Lane && !offered(command))
    {
        return sayWhereFor(command);
    }
    const auto cursor = view().cursor();
    if (const auto changed = view().run(command, count))
    {
        // Jumps, for '' to go back from (decided October 2026): to the song's ends, sections,
        // labels and marks, but not bars, which are steps.
        constexpr std::array<std::string_view, 8> kJumps{"go-first",
                                                         "go-last",
                                                         "cursor-section-next",
                                                         "cursor-section-previous",
                                                         "cursor-label-next",
                                                         "cursor-label-previous",
                                                         "cursor-join-next",
                                                         "cursor-join-previous"};
        if (std::ranges::find(kJumps, command) != kJumps.end() && view().cursor() != cursor &&
            mode_ != Mode::Visual)
        {
            jumped(cursor);
        }
        // Moving the cursor or scrolling while playing lets go of the playhead (decided
        // October 2026, as in most sequencers): the view stays with the cursor, until
        // playback starts again or playhead-follow. A motion that leaves the cursor where it
        // is still brings the view back to it.
        const bool moves = command.starts_with("cursor-") || command.starts_with("scroll-") ||
                           command.starts_with("go-");
        if (wasPlaying_ && (moves || view().cursor() != cursor))
        {
            following_ = false;
        }
        // In a macro, a motion that can't move fails, as in Vim, ending a run at the song's
        // edge or the last note.
        if (macros_.depth > 0 && command.starts_with("cursor-") && view().cursor() == cursor)
        {
            macros_.failed = true;
        }
        return *changed;
    }
    return sayWhereFor(command);
}

bool Workspace::sayWhereFor(std::string_view command)
{
    // Where it does something instead, rather than where it doesn't, which reads as if it
    // were missing: "Note default is for the piano roll".
    const auto* info = commands_.find(command);
    auto title = info != nullptr ? titleOf(*info) : std::string{command};
    std::uint8_t where = info != nullptr ? info->where : 0;
    // Typed keys bound to several commands, none of them doing something here, say where each
    // does: "= is for the section strip, the piano roll and the event list".
    if (fromKeys_)
    {
        const auto mode = mode_ == Mode::Visual ? Mode::Visual : Mode::Normal;
        std::uint8_t theirs = 0;
        int bound = 0;
        bool ours = false;
        for (const auto& [keys, binding] : keymap_.bindings(mode))
        {
            if (keys == typedKeys_)
            {
                ++bound;
                ours = ours || binding.command == command;
                if (const auto* its = commands_.find(binding.command))
                {
                    theirs |= its->where;
                }
            }
        }
        if (ours && bound > 1)
        {
            title = shownKeys(typedKeys_);
            where = theirs;
        }
    }
    std::vector<std::string> places;
    constexpr std::array<std::pair<Where, std::string_view>, kPlacesCount> kPlaces{{
        {Where::Tracks, "the arrangement's tracks"},
        {Where::Strip, "the section strip"},
        {Where::PianoRoll, "the piano roll"},
        {Where::EventList, "the event list"},
        {Where::TrackList, "the tracks view"},
        {Where::PortList, "the ports view"},
        {Where::Lane, "the controller lane"},
    }};
    for (const auto& [place, name] : kPlaces)
    {
        // The lane is part of the piano roll, so named only for what's for the lane alone.
        if ((where & whereBit(place)) != 0 &&
            (place != Where::Lane || (where & whereBit(Where::PianoRoll)) == 0))
        {
            places.emplace_back(name);
        }
    }
    std::string text;
    for (std::size_t i = 0; i < places.size(); ++i)
    {
        text += (i == 0 ? "" : i + 1 == places.size() ? " and " : ", ") + places[i];
    }
    refuse(places.empty() ? title + " does nothing here" : title + " is for " + text,
           MessageKind::Information);
    macros_.failed = macros_.depth > 0;
    return true;
}

std::optional<bool> Workspace::runShared(std::string_view command, int count)
{
    if (!offered(command))
    {
        return sayWhereFor(command); // as the views' own commands do
    }
    const int n = std::max(count, 1);
    if (command.starts_with("command-line-"))
    {
        return runCommandLine(command);
    }
    if (command == kInsertCommand)
        return startInsert();
    if (insert_ && command == "insert-leave")
    {
        endInsert();
        return true;
    }
    if (insert_ && command == "insert-backspace")
        return insertBackspace();
    if (isOperator(command))
    {
        if (transformTarget_ && command != "operator-delete" && command != "operator-yank" &&
            command != "operator-transform")
        {
            presetTarget_ = std::exchange(transformTarget_, std::nullopt);
            const bool done = transform(command, n, "preset", 0);
            presetTarget_.reset();
            return done;
        }
        operator_ = PendingOperator{std::string{command}, count};
        mode_ = Mode::OperatorPending;
        return true;
    }
    if (const auto done = runEditCommand(command, count))
    {
        return done;
    }
    if (const auto done = runTransportCommand(command))
    {
        return done;
    }
    if (const auto done = runTrackCommand(command, count))
    {
        return done;
    }
    if (const auto done = runToggleCommand(command))
    {
        return done;
    }
    if (const auto done = runShowCommand(command, count))
    {
        return done;
    }
    return std::nullopt;
}

// The workspace's own commands, in parts (split after a code review, November 2026), each
// returning nothing for a command that isn't its own. First those of editing itself: the
// palette, Visual mode, repeating, registers, macros, marks, undo and cancelling.
std::optional<bool> Workspace::runEditCommand(std::string_view command, int count)
{
    const int n = std::max(count, 1);
    if (command == "cut-at-edges")
    {
        cutNext_ = true; // for the next operator
        return true;
    }
    if (command == "palette")
    {
        prompt_.palette = PaletteState{};
        mode_ = Mode::CommandLine;
        prompt_.line.open();
        prompt_.answer = {};
        prompt_.completing.reset();
        // The command ranked first chosen at once, once there's one, so Ctrl-p Enter runs it
        // again (decided October 2026).
        if (const auto shown = paletteShown(); !shown.empty() && shown.front().rank > 0)
        {
            prompt_.palette->chosen = 0;
        }
        return true;
    }
    if (command == "palette-forget")
    {
        remembered_.forgetCommands();
        rememberedChanged();
        setMessage("The palette's ranking of commands is forgotten", MessageKind::Information);
        return true;
    }
    if (command == "visual" || command == "visual-rows" || command == "visual-box")
    {
        const auto kind = selectionKind(command);
        if (kind == SelectionKind::Box && where() == Where::Lane && pianoRoll_->isSwitchLane())
        {
            // A box of values means nothing among a pedal's regions, which are down or up.
            refuse("A pedal's regions are down or up, so there's no box of values: v selects "
                   "them, and , c v shows its values",
                   MessageKind::Information);
            return true;
        }
        document_.breakMerge();
        selection_ =
            Selection{.anchor = view().cursor(),
                      .kind = kind,
                      .where = where(),
                      .index = view().selectionIndex(),
                      .span = kind == SelectionKind::Rows ? view().rowsSpan() : std::nullopt,
                      .cut = false,
                      .values = kind == SelectionKind::Box ? view().boxValues() : std::nullopt};
        mode_ = Mode::Visual;
        sayWholeRows();
        return true;
    }
    if (command == "visual-again")
    {
        if (!lastSelection_)
        {
            refuse("No selection yet to select again", MessageKind::Information);
            return true;
        }
        const auto saved = *lastSelection_;
        document_.breakMerge();
        const auto here = saved.selection.where;
        show(here == Where::TrackList                          ? ViewKind::Tracks
             : here == Where::EventList                        ? ViewKind::EventList
             : here == Where::PianoRoll || here == Where::Lane ? ViewKind::PianoRoll
                                                               : ViewKind::Arrangement);
        if (here == Where::Lane)
        {
            pianoRoll_->enterLane();
        }
        selection_ = saved.selection;
        beforeObject_ = saved.beforeObject;
        view().setCursor(saved.cursor);
        mode_ = Mode::Visual;
        return true;
    }
    if (command == "repeat")
    {
        return repeatChange(count);
    }
    if (command == "register-use")
    {
        awaiting_ = Awaiting{std::string{command}, count};
        return true;
    }
    if (command == "registers")
    {
        return sayRegisters();
    }
    if (command == "macro-record" && macros_.recording != 0)
    {
        return endRecording();
    }
    if (command == "macro-record" || command == "macro-play")
    {
        awaiting_ = Awaiting{std::string{command}, count};
        return true;
    }
    if (command == "macros")
    {
        return sayMacros();
    }
    if (command == "mark-set")
    {
        awaiting_ = Awaiting{std::string{command}, count};
        return true;
    }
    if (command == "marks")
    {
        return sayMarks();
    }
    if (command == "file-info")
    {
        setMessage(fileInfo(), MessageKind::Information);
        return true;
    }
    if (command == "put-older" || command == "put-newer")
    {
        return swapPut(count, command == "put-older");
    }
    if (command == "jump-back" || command == "jump-forward")
    {
        return walkJumps(count, command == "jump-back");
    }
    if (command == "jumps")
    {
        return sayJumps();
    }
    if (command == "undo" || command == "redo")
    {
        repeat_.notAChange = true;
        bool changed = false;
        for (int i = 0; i < n; ++i)
        {
            changed = undoOrRedo(command == "undo") || changed;
        }
        return changed;
    }
    if (command == "cancel")
    {
        // Escape from the controller lane goes back to the notes.
        if (where() == Where::Lane)
        {
            pianoRoll_->leaveLane();
            return true;
        }
        return false;
    }
    return std::nullopt;
}

// Playing and recording, and the song's settings for them.
std::optional<bool> Workspace::runTransportCommand(std::string_view command)
{
    if (command == "play-toggle" || command == "play-stop-back" || command == "play-cursor" ||
        command == "play-from-set" || command == "panic")
    {
        return transport(command);
    }
    if (command == "record")
    {
        return record();
    }
    if (command == "metronome-cycle" || command == "countin-cycle")
    {
        // Song settings, so undo steps, as the record mode is.
        const bool metronome = command == "metronome-cycle";
        auto song = document_.underlying();
        std::string text;
        if (metronome)
        {
            using enum core::MetronomeSettings::When;
            const auto when = song.metronome.when;
            song.metronome.when = when == Off ? Recording : when == Recording ? Always : Off;
            text = "Metronome " + whenText(song.metronome.when);
        }
        else
        {
            using enum core::CountInSettings::Mode;
            const auto mode = song.countIn.mode;
            song.countIn.mode = mode == None ? CountIn : mode == CountIn ? PreRoll : None;
            text = countInText(song.countIn);
        }
        document_.edit(text, view().place(),
                       [&](core::Song& changed)
                       {
                           changed.metronome = song.metronome;
                           changed.countIn = song.countIn;
                       });
        setMessage(text, MessageKind::Information);
        return true;
    }
    if (command == "record-mode-toggle")
    {
        if (player_ != nullptr && player_->recording())
        {
            refuse("Recording: stop first to change the record mode");
            return true;
        }
        const bool overdub = document_.song().recordMode == core::RecordMode::Replace;
        document_.edit(
            overdub ? "Record mode: Overdub" : "Record mode: Replace", view().place(),
            [&](core::Song& song)
            { song.recordMode = overdub ? core::RecordMode::Overdub : core::RecordMode::Replace; });
        setMessage(overdub ? "Overdub: what's recorded is added to what's there"
                           : "Replace: what's recorded replaces what's there",
                   MessageKind::Information);
        return true;
    }
    if (command == "playhead-follow")
    {
        following_ = true;
        showPlayhead();
        return true;
    }
    return std::nullopt;
}

// The tracks' buttons and order, from whichever view.
std::optional<bool> Workspace::runTrackCommand(std::string_view command, int count)
{
    if (command == "bars-mute-toggle")
    {
        // M on a selection in the arrangement: what a v range or Ctrl-v box holds, or the
        // tracks V selects, while the leader then t and m mutes tracks (decided 8 December 2026).
        return selection_ && selection_->kind != SelectionKind::Rows
                   ? muteBars()
                   : toggleTracks(TrackField::Mute);
    }
    if ((command == "tracks-mute-toggle" || command == "tracks-solo-toggle" ||
         command == "tracks-arm-toggle" || command == "tracks-percussion-toggle") &&
        where() == Where::Tracks)
    {
        return toggleTracks(command == "tracks-mute-toggle"   ? TrackField::Mute
                            : command == "tracks-solo-toggle" ? TrackField::Solo
                            : command == "tracks-arm-toggle"  ? TrackField::Arm
                                                              : TrackField::Percussion);
    }
    if (command == "tracks-mute-toggle" || command == "tracks-solo-toggle" ||
        command == "tracks-chase-toggle" || command == "tracks-quantize-toggle" ||
        command == "tracks-arm-toggle" || command == "tracks-thru-toggle" ||
        command == "tracks-percussion-toggle" || command == "percussion-button-toggle")
    {
        return view().run(command, count).value_or(false);
    }
    if (command == "track-arm-toggle" || command == "track-thru-toggle")
    {
        const bool arm = command == "track-arm-toggle";
        const auto id = view().cursor().track;
        if (!id)
        {
            refuse(arm ? "Select a track to arm" : "Select a track to change its thru");
            return true;
        }
        const auto* track = document_.song().track(*id);
        const bool on = !(arm ? track->arm : track->thru);
        document_.edit(arm ? (on ? "Arm" : "Disarm") : "Toggle thru", view().place(),
                       [&](core::Song& song)
                       {
                           song.updateTrack(*id, [&](core::Track& changed)
                                            { (arm ? changed.arm : changed.thru) = on; });
                       });
        refresh(); // for the arrangement's buttons
        if (arm)
        {
            const std::array ids{*id};
            const auto said = armedMessage(document_.song(), ids, on);
            setMessage(said.text, said.warning ? MessageKind::Warning : MessageKind::Information);
        }
        else
        {
            const auto* changed = document_.song().track(*id);
            setMessage(!on            ? "Thru off: MIDI input isn't sent to this track"
                       : changed->arm ? "Thru on: MIDI input is sent to this track"
                                      : "Thru on: MIDI input is sent to this track once it's armed",
                       MessageKind::Information);
        }
        return true;
    }
    if (command == "track-mute-toggle" || command == "track-solo-toggle")
    {
        const bool mute = command == "track-mute-toggle";
        const auto id = view().cursor().track;
        if (!id)
        {
            refuse(mute ? "Select a track to mute" : "Select a track to solo");
            return true;
        }
        const auto* track = document_.song().track(*id);
        const bool on = !(mute ? track->mute : track->solo);
        const auto name = track->name;
        document_.edit(mute ? "Toggle mute" : "Toggle solo", view().place(),
                       [&](core::Song& song)
                       {
                           song.updateTrack(*id, [&](core::Track& changed)
                                            { (mute ? changed.mute : changed.solo) = on; });
                       });
        refresh(); // for the arrangement's buttons
        setMessage(std::string{mute ? "Mute " : "Solo "} + (on ? "on: " : "off: ") + name,
                   MessageKind::Information);
        return true;
    }
    if (command == "track-reorder")
    {
        const auto block = trackBlock();
        if (!block)
        {
            refuse("Select a track to move");
            return true;
        }
        trackMove_ = TrackMove{block->first, block->second, block->first,
                               "track-reorder-" + std::to_string(++trackMoves_)};
        return true;
    }
    if (command == "track-move-up" || command == "track-move-down")
    {
        const auto block = trackBlock();
        if (!block)
        {
            refuse("Select a track to move");
            return true;
        }
        const auto [first, tracks] = *block;
        const auto last = document_.song().tracks().size() - tracks;
        const auto by = static_cast<std::size_t>(std::max(count, 1));
        const bool up = command == "track-move-up";
        const auto to = up ? first - std::min(first, by) : std::min(first + by, last);
        if (to == first)
        {
            refuse(up ? "Already the first track" : "Already the last track",
                   MessageKind::Information);
            return true;
        }
        // Moves one after another undo together, as with stepping a grid.
        moveTrackBlock(first, tracks, to, "track-move");
        return true;
    }
    if (command == "track-quantize-toggle")
    {
        const auto id = view().cursor().track;
        if (!id)
        {
            refuse("Select a track to quantise as it plays");
            return true;
        }
        const bool on = !document_.song().track(*id)->quantize.on;
        document_.edit(
            on ? "Quantise as it plays" : "Play as stored", view().place(), [&](core::Song& song)
            { song.updateTrack(*id, [&](core::Track& track) { track.quantize.on = on; }); });
        setMessage(on ? "Quantise on: " + quantizeSummary(*document_.song().track(*id))
                      : "Quantise off: playing as stored, its settings kept",
                   MessageKind::Information);
        return true;
    }
    if (command == "track-chase-toggle")
    {
        const auto id = view().cursor().track;
        if (!id)
        {
            refuse("Select a track to change note chasing");
            return true;
        }
        const bool on = !document_.song().track(*id)->chaseNotes;
        document_.edit(
            "Toggle note chasing", view().place(), [&](core::Song& song)
            { song.updateTrack(*id, [&](core::Track& track) { track.chaseNotes = on; }); });
        setMessage(on ? "Chase on: start notes already held at the playback position"
                      : "Chase off: wait for subsequent notes",
                   MessageKind::Information);
        return true;
    }
    if (command == "track-percussion-toggle")
    {
        const auto id = view().cursor().track;
        if (!id)
        {
            refuse("Select a track to make percussion");
            return true;
        }
        const auto* track = document_.song().track(*id);
        const bool on = !track->percussion;
        if (const auto why = on ? percussionRefusal(document_.song(), *id, "making it percussion")
                                : std::nullopt)
        {
            refuse(*why);
            return true;
        }
        const auto name = track->name;
        document_.edit(
            on ? "Make percussion" : "Make pitched", view().place(), [&](core::Song& song)
            { song.updateTrack(*id, [&](core::Track& edited) { edited.setPercussion(on); }); });
        refresh(); // for its notes' names
        setMessage(percussionMessage(name, on), MessageKind::Information);
        return true;
    }
    return std::nullopt;
}

// The session's switches, most of them settings set through the command line.
std::optional<bool> Workspace::runToggleCommand(std::string_view command)
{
    if (command == "quantize-bypass-toggle")
    {
        if (player_ == nullptr)
        {
            refuse("Nothing plays here");
            return true;
        }
        player_->setBypassQuantize(!player_->bypassQuantize());
        // What's heard: during a take the song shown has the take so far, which would be played
        // again (found in a code review, November 2026).
        player_->update(document_.playbackSong());
        setMessage(player_->bypassQuantize() ? "Quantise bypassed: every track plays as stored"
                                             : "Quantise back on, for the tracks that have it",
                   MessageKind::Information);
        return true;
    }
    if (command == "quantize-marks-toggle")
    {
        // Through the setting, as rewind's is.
        if (lineHandler_)
        {
            lineHandler_("set quantizemarks!");
        }
        else
        {
            quantizeMarks_ = !quantizeMarks_;
        }
        setMessage(quantizeMarks_ ? "Marks show where quantised notes will be heard"
                                  : "Marks of quantised notes hidden",
                   MessageKind::Information);
        return true;
    }
    if (command == "sustain-tails-toggle" || command == "sustain-tint-toggle")
    {
        const bool tails = command == "sustain-tails-toggle";
        auto& shown = tails ? sustainTails_ : sustainTint_;
        shown = !shown;
        if (lineHandler_)
            lineHandler_(std::string{"set "} + (tails ? "sustaintails=" : "sustaintint=") +
                         (shown ? "on" : "off"));
        setMessage(tails ? (sustainTails_ ? "Sustain tails shown after held notes"
                                          : "Sustain tails hidden")
                         : (sustainTint_ ? "Notes tinted where the sustain pedal is down"
                                         : "Sustain tint hidden"),
                   MessageKind::Information);
        return true;
    }
    if (command == "ghosts-toggle")
        return toggleGhosts();
    if (command == "scale-rows-toggle")
    {
        if (lineHandler_)
            lineHandler_("set scalerows!");
        else
            scaleRows_ = !scaleRows_;
        // Saying so where there's no key to show, as nothing would change.
        const bool keyed = !document_.song().keys().empty();
        setMessage(!scaleRows_ ? "Rows marked as the black keys"
                   : keyed     ? "Rows in the key's scale tinted, its tonic's more"
                               : "Rows in the key's scale tinted, once the song has a key "
                                 "(, h k sets one)",
                   MessageKind::Information);
        return true;
    }
    if (command == "chord-names-toggle")
    {
        if (lineHandler_)
            lineHandler_("set chordnames!");
        else
            setChordNames(!chordNames_);
        setMessage(chordNames_ ? "The cursor's track's chords named in the ruler"
                               : "Chord names hidden",
                   MessageKind::Information);
        return true;
    }
    if (command == "note-names-toggle")
    {
        if (lineHandler_)
            lineHandler_("set notenames!");
        else
            noteNames_ = !noteNames_;
        setMessage(noteNames_ ? "Note names shown" : "Note names hidden", MessageKind::Information);
        return true;
    }
    if (command == "own-meter-toggle")
    {
        if (lineHandler_)
            lineHandler_("set ownmeter!");
        else
            ownMeter_ = !ownMeter_;
        setMessage(ownMeter_ ? "Bars in a track's own meter tinted"
                             : "Bars in a track's own meter not tinted",
                   MessageKind::Information);
        return true;
    }
    if (command == "thru-toggle")
    {
        if (lineHandler_)
            lineHandler_("set thru!");
        else
            setThru(!thru_);
        setMessage(thru_ ? "Thru on" : "Thru off", MessageKind::Information);
        return true;
    }
    if (command == "rewind-toggle")
    {
        // Through the setting, where there is one, so it stays set as other settings change.
        if (lineHandler_)
        {
            lineHandler_("set rewind!");
        }
        else
        {
            setRewind(!rewind_);
        }
        setMessage(rewind_ ? "Rewind on: the play-from marker stays put"
                           : "Rewind off: the play-from marker moves to where playback stops",
                   MessageKind::Information);
        return true;
    }
    if (command == "grid-advance-toggle")
    {
        // Through the setting too, as rewind's is.
        if (lineHandler_)
        {
            lineHandler_("set gridadvance!");
        }
        else
        {
            pianoRoll().setGridAdvance(!pianoRoll().gridAdvance());
        }
        setMessage(pianoRoll().gridAdvance() ? "O moves on by the grid step"
                                             : "O moves on by the note's length",
                   MessageKind::Information);
        return true;
    }
    if (command == "audition-toggle")
    {
        if (lineHandler_)
        {
            lineHandler_("set audition!");
        }
        else
        {
            setAudition(!audition_);
        }
        setMessage(audition_ ? "Audition on: the piano roll plays notes as the cursor lands on them"
                             : "Audition off",
                   MessageKind::Information);
        return true;
    }
    return std::nullopt;
}

// The command line, searching and selecting, and going from view to view.
std::optional<bool> Workspace::runShowCommand(std::string_view command, int count)
{
    if (command == "command-line")
    {
        mode_ = Mode::CommandLine;
        prompt_.line.open();
        prompt_.answer = {};
        return true;
    }
    if (command == "search")
    {
        mode_ = Mode::CommandLine;
        std::swap(prompt_.line, prompt_.searchLine);
        prompt_.line.open();
        prompt_.answer = {};
        prompt_.searchPrompt = true;
        return true;
    }
    if (command == "search-here" || command == "search-here-back")
    {
        return searchHere(command == "search-here", count);
    }
    if (command == "search-clear")
    {
        searching_.query.reset();
        return true;
    }
    if (command == "select-match")
    {
        return selectMatch();
    }
    if (command.starts_with("select-"))
    {
        return select(command);
    }
    if (command == "keys-show")
    {
        keysPage_ = 0;
        return true;
    }
    if (command == "event-yank")
    {
        // The section strip yanks its section; everywhere else it's yin.
        if (const auto done = view().run(command, count))
        {
            return *done;
        }
        return view().operate("operator-yank", "object-note", count);
    }
    if (command == "view-ports")
    {
        show(ViewKind::Ports);
        return true;
    }
    if (command == "metronome-settings")
    {
        openMetronomeSettings();
        return true;
    }
    if (command == "tempo-ramp")
    {
        openTempoRamp();
        return true;
    }
    if (command == "tempo-ramp-bake")
    {
        bakeTempoRamp();
        return true;
    }
    if (command == "default-note-settings")
    {
        openDefaultNoteSettings();
        return true;
    }
    if (command == "view-tracks")
    {
        show(ViewKind::Tracks);
        if (count > 0)
        {
            auto cursor = view().cursor();
            const auto tracks = document_.song().tracks();
            if (!tracks.empty())
                cursor.track =
                    tracks[std::min(static_cast<std::size_t>(count - 1), tracks.size() - 1)]->id();
            view().setCursor(cursor);
        }
        return true;
    }
    if (command == "view-arrangement" || command == "view-events" || command == "view-piano-roll")
    {
        show(command == "view-arrangement" ? ViewKind::Arrangement
             : command == "view-events"    ? ViewKind::EventList
                                           : ViewKind::PianoRoll);
        return true;
    }
    if (command == "view-conductor")
    {
        // The event list's track 0, at the cursor's time.
        show(ViewKind::EventList);
        auto cursor = view().cursor();
        cursor.track.reset();
        cursor.pitch.reset();
        view().setCursor(cursor);
        return true;
    }
    if (command == "view-back")
    {
        if (history_.empty())
        {
            refuse("No view to go back to", MessageKind::Information);
            return true;
        }
        auto* back = history_.back();
        history_.pop_back();
        switchTo(*back, false);
        return true;
    }
    return std::nullopt;
}

bool Workspace::runOperator(std::string_view command, int count)
{
    const bool cut = std::exchange(cutNext_, false);
    const auto op = *operator_;
    operator_.reset();
    mode_ = Mode::Normal;
    if (command == "cancel")
    {
        return true;
    }
    if (isOperator(command))
    {
        // Its own key again is the cursor's bar, as dd is.
        if (command != op.name)
        {
            refuse(keysOf(command) + " isn't a range or object after " + keysOf(op.name),
                   MessageKind::Information);
            return true;
        }
        command = "operator-line";
    }
    if (command != "operator-line")
    {
        const auto* info = commands_.find(command);
        if (info == nullptr || !(info->motion || info->object))
        {
            return false;
        }
        if (std::ranges::find(kMovesOnly, command) != kMovesOnly.end())
        {
            refuse(keysOf(command) + " only moves the cursor; for a range, use " +
                       keysOf("cursor-bar-line-next") + " or " + keysOf("cursor-section-next") +
                       ", or an object such as ib",
                   MessageKind::Information);
            return true;
        }
        if (where() == Where::EventList && (command == "cursor-first" || command == "cursor-last"))
        {
            refuse(keysOf(command) + " goes to a field, not a time, in the event list",
                   MessageKind::Information);
            return true;
        }
    }
    if (!offered(command))
    {
        return refuseObject(command);
    }
    if (command == "object-match")
    {
        // One match; a count after the operator would be lost, so it's refused (decided
        // November 2026, after a review of the grammar).
        if (count > 0)
        {
            refuse(keysOf(command) + " takes the one match; . does the next",
                   MessageKind::Information);
            macros_.failed = macros_.depth > 0;
            return true;
        }
        return operateOnMatch(op.name, std::max(op.count, 1));
    }
    // Those with no "how far" multiply the counts, as d and y do: 2qq quantises two bars
    // (decided November 2026).
    const bool howFar = op.name == "operator-transpose-up" ||
                        op.name == "operator-transpose-down" || op.name == "operator-shift-later" ||
                        op.name == "operator-shift-earlier";
    if (!howFar && op.name != "operator-delete" && op.name != "operator-yank")
    {
        const int bars =
            op.count == 0 && count == 0 ? 0 : std::max(op.count, 1) * std::max(count, 1);
        const auto run = [&] { return transform(op.name, 1, command, bars); };
        return cut ? cutThen(op.name, command, bars, run) : run();
    }
    if (op.name != "operator-delete" && op.name != "operator-yank")
    {
        // The count before the operator is how far (3>ib, up three semitones), the one after
        // it the range's (>3ib, three bars up one).
        const auto run = [&] { return transform(op.name, std::max(op.count, 1), command, count); };
        return cut ? cutThen(op.name, command, count, run) : run();
    }
    // Counts before the operator and after it multiply, as in Vim: 2d3j is d6j.
    const int total = op.count == 0 && count == 0 ? 0 : std::max(op.count, 1) * std::max(count, 1);
    const auto run = [&]
    {
        // A bar's or a section's events are notes in time, landing in the bars where they're
        // put; what else is taken as bars brings them (decided 20 November 2026).
        const bool inner = command == "object-bar-contents" || command == "object-section-contents";
        const auto before = inner ? std::optional{registers_.unnamed()} : std::nullopt;
        const bool done = view().operate(op.name, command, total);
        if (before && !(registers_.unnamed() == *before))
            registers_.unnamed().meters.clear();
        return done;
    };
    return cut ? cutThen(op.name, command, total, run) : run();
}

bool Workspace::cutThen(std::string_view op, std::string_view motion, int count,
                        const std::function<bool()>& run)
{
    // Cutting the notes crossing the range's edges, then the operator on what's inside: d, D
    // and p after the cut, as one undo step under the operator's name; y on the song as it is,
    // what it yanks then cut to the range; the others cutting in their own change, so one that
    // asks first (^) cuts nothing if it's cancelled.
    const auto range = view().cutRange(motion, count);
    if (!range)
    {
        refuse("Cutting at the edges is for the arrangement and the piano roll",
               MessageKind::Information);
        return true;
    }
    if (op == "operator-yank")
    {
        const bool done = run();
        cutRegister(*range);
        return done;
    }
    if (op != "operator-delete" && op != "visual-delete-time")
    {
        cutting_ = range;
        const bool done = run();
        cutting_.reset();
        return done;
    }
    document_.beginGroup({}, view().place());
    cutSong(*range);
    const bool done = run();
    document_.endGroup();
    refresh();
    return done;
}

void Workspace::cutSong(const CutRange& range)
{
    document_.edit("Cut at the edges", view().place(),
                   [&](core::Song& song)
                   {
                       for (const auto& target : range.targets)
                       {
                           core::updateTargetEvents(
                               song, target,
                               [&](core::EventList& events)
                               {
                                   const auto which = [&](const core::Note& note)
                                   { return range.takes(note); };
                                   events = core::cutAt(core::cutAt(events, range.from, which),
                                                        range.to, which);
                               });
                       }
                   });
}

void Workspace::cutRegister(const CutRange& range)
{
    // What y took, its ticks from the range's start, cut to it: the parts inside of the notes
    // sounding into it from before, and of those sounding on past its end.
    const auto& song = document_.song();
    const auto length = range.to - range.from;
    for (std::size_t k = 0; k < registers_.unnamed().tracks.size() && k < range.targets.size(); ++k)
    {
        auto& taken = registers_.unnamed().tracks[k];
        for (auto& event : taken)
        {
            auto* note = std::get_if<core::Note>(&event.data);
            if (note != nullptr && range.takes(*note) && event.tick + note->duration > length)
            {
                note->duration = length - event.tick;
                note->releaseVelocity = core::Note{}.releaseVelocity;
            }
        }
        const auto events = core::targetEvents(song, range.targets[k]);
        for (const auto& event : events->all())
        {
            const auto* note = std::get_if<core::Note>(&event.data);
            if (note != nullptr && range.takes(*note) && event.tick < range.from &&
                event.tick + note->duration > range.from)
            {
                auto inside = *note;
                inside.duration = std::min(event.tick + note->duration, range.to) - range.from;
                if (event.tick + note->duration > range.to)
                {
                    inside.releaseVelocity = core::Note{}.releaseVelocity;
                }
                taken.insert(taken.begin(), core::Event{0, inside});
            }
        }
    }
}

std::optional<bool> Workspace::runVisual(std::string_view command, int count)
{
    // Escape or v again ends it; o goes to the other end; an object selects what it takes.
    // Motions, and the rest, are as in Normal mode, the selection following the cursor.
    if (command == "cancel")
    {
        endVisual();
        return true;
    }
    if (command == "visual" || command == "visual-rows" || command == "visual-box")
    {
        // Its own key again ends it, as in Vim; another's changes to it.
        const auto kind = selectionKind(command);
        if (selection_->kind == kind)
        {
            endVisual();
        }
        else if (kind == SelectionKind::Box && where() == Where::Lane && pianoRoll_->isSwitchLane())
        {
            refuse("A pedal's regions are down or up, so there's no box of values: v selects "
                   "them, and , c v shows its values",
                   MessageKind::Information);
        }
        else
        {
            document_.breakMerge();
            selection_->kind = kind;
            selection_->span = kind == SelectionKind::Rows ? view().rowsSpan() : std::nullopt;
            selection_->starts.reset();
            selection_->object.reset();
            selection_->movedNotes.reset();
            selection_->values = kind == SelectionKind::Box ? view().boxValues() : std::nullopt;
            sayWholeRows();
        }
        return true;
    }
    if (command == "cut-at-edges")
    {
        selection_->cut = !selection_->cut;
        return true;
    }
    if (command == "bar-open" && selection_->where == Where::Tracks)
    {
        // Enter on bars in the arrangement opens exactly those in the piano roll, on the
        // cursor's track; whole tracks open as Enter does.
        const auto span = view().selectionSpan();
        const bool whole = selection_->kind == SelectionKind::Rows && !selection_->span;
        auto cursor = view().cursor();
        endVisual();
        if (!span || whole)
        {
            return std::nullopt;
        }
        cursor.tick = span->first;
        switchTo(*pianoRoll_, true, true);
        pianoRoll_->openBars(cursor, span->first, span->second);
        return true;
    }
    if (command == "visual-other-end")
    {
        const auto other = selection_->anchor;
        selection_->anchor = view().cursor();
        selection_->index = view().selectionIndex();
        view().setCursor(other);
        // A box in the lane goes to its other corner, its values' edges swapping too.
        if (auto& values = selection_->values)
        {
            std::swap(values->first, values->second);
        }
        if (selection_->movedNotes)
        {
            auto notes = std::make_shared<Selection::MovedNotes>(*selection_->movedNotes);
            notes->after = view().place();
            selection_->movedNotes = std::move(notes);
        }
        if (selection_->object)
        {
            selection_->object->after = view().place(); // still the object's
        }
        return true;
    }
    if (isOperator(command) || command == "event-delete" || command == "event-yank" ||
        command == "visual-delete-time")
    {
        return operateOnSelection(command, count);
    }
    if (command.starts_with("put-") && command != "put-older" && command != "put-newer")
    {
        return putOverSelection();
    }
    if (const auto* info = commands_.find(command); info != nullptr && info->object)
    {
        if (!offered(command))
        {
            return refuseObject(command);
        }
        selectObject(command, count);
        return true;
    }
    return std::nullopt;
}

void Workspace::selectObject(std::string_view command, int count)
{
    // What the object takes, from where the cursor was when the selection began or the last
    // object was chosen, so vinib is vib: another object replaces one, rather than adding to it.
    // One that finds nothing to take, saying so, leaves the selection as it was.
    const auto previous = *selection_;
    const auto previousPlace = view().place();
    const auto previousBefore = beforeObject_;
    if (selection_->object && beforeObject_)
    {
        const auto at = selection_->object->at;
        *selection_ = *beforeObject_;
        view().restore(at);
    }
    else
    {
        beforeObject_ = *selection_;
    }
    const auto at = view().place();
    const auto base = *selection_;
    message_.clear();
    selection_->movedNotes.reset(); // choosing another object deliberately replaces its members
    view().selectObject(command, count, *selection_);
    const auto& now = *selection_;
    if (!message_.empty() && view().place() == at && now.anchor == base.anchor &&
        now.kind == base.kind && now.span == base.span && now.starts == base.starts &&
        now.index == base.index)
    {
        *selection_ = previous;
        view().restore(previousPlace);
        beforeObject_ = previousBefore;
        return;
    }
    document_.breakMerge(); // deliberately replacing an object's members starts another gesture
    // Taking a v selection's place, it's the object's; with V or Ctrl-v, which chose the rows, it
    // sets only their time, and operators take the selection.
    if (base.kind == SelectionKind::Range)
    {
        selection_->object = Selection::Object{std::string{command}, count, at, view().place()};
    }
}

std::vector<std::string> Workspace::recentLanes() const
{
    return {remembered_.lanes().begin(), remembered_.lanes().end()};
}

void Workspace::usedLane(const std::string& lane)
{
    remembered_.usedLane(lane);
    rememberedChanged();
}

void Workspace::keepSelectionNotes(std::vector<Selection::NotePosition> notes)
{
    if (!selection_)
    {
        return;
    }
    std::ranges::sort(notes);
    selection_->movedNotes = std::make_shared<const Selection::MovedNotes>(
        Selection::MovedNotes{*view().cursor().track, std::move(notes), view().place()});
}

void Workspace::moveSelection(core::Tick by, int pitches,
                              std::vector<Selection::NotePosition> notes)
{
    if (!selection_)
    {
        return;
    }
    const auto shiftPitch = [&](std::uint8_t pitch)
    { return static_cast<std::uint8_t>(std::clamp(pitch + pitches, 0, 127)); };
    const auto shift = [&](Selection& selection)
    {
        selection.anchor.tick = std::max<core::Tick>(0, selection.anchor.tick + by);
        if (auto& pitch = selection.anchor.pitch)
        {
            *pitch = shiftPitch(*pitch);
        }
        for (auto* range : {&selection.span, &selection.starts})
        {
            if (*range)
            {
                (*range)->first = std::max<core::Tick>(0, (*range)->first + by);
                (*range)->second += by;
            }
        }
    };
    shift(*selection_);
    if (by != 0 || pitches != 0 || selection_->movedNotes)
    {
        std::ranges::sort(notes);
        selection_->movedNotes = std::make_shared<const Selection::MovedNotes>(
            Selection::MovedNotes{*view().cursor().track, std::move(notes), view().place()});
    }
    if (selection_->object)
    {
        auto& object = *selection_->object;
        if (auto state = pianoRollStateOf(object.at))
        {
            state->pitch = shiftPitch(state->pitch);
            object.at =
                placeWith(object.at.track, std::max<core::Tick>(0, object.at.tick + by), *state);
        }
        object.after = view().place();
        object.moved = true;
        if (beforeObject_)
        {
            shift(*beforeObject_);
        }
    }
}

void Workspace::widenSelection()
{
    // Once the cursor moves, the selection is from its anchor to the cursor again, as v's, the
    // object's exact time and starts let go: V's whole rows, or the rest's ends.
    if (regionGrowth_ && !regionStillCurrent())
        regionGrowth_.reset();
    if (regionGrowth_ && mode_ == Mode::Visual && selection_->object)
    {
        // Scrolling and zooming can change the view's place while leaving this selection intact.
        selection_->object->after = view().place();
        regionGrowth_->current.selection->object->after = selection_->object->after;
    }
    if (mode_ == Mode::Visual && selection_ && selection_->movedNotes &&
        view().place() != selection_->movedNotes->after)
    {
        document_.breakMerge();
        selection_->movedNotes.reset();
    }
    if (mode_ != Mode::Visual || !selection_ || !selection_->object ||
        view().place() == selection_->object->after)
    {
        return;
    }
    document_.breakMerge();
    selection_->object.reset();
    selection_->starts.reset();
    selection_->span = selection_->kind == SelectionKind::Rows ? view().rowsSpan() : std::nullopt;
    beforeObject_.reset();
}

std::pair<std::string, int> Workspace::selectionRange(std::string_view command)
{
    if (selection_->object && !selection_->object->moved && !selection_->filter &&
        command != "visual-delete-time")
    {
        const auto& object = *selection_->object;
        view().restore(object.at);
        return {object.name, object.count};
    }
    return {"visual", 0};
}

bool Workspace::operateOnSelection(std::string_view command, int count)
{
    // d and x delete what's in it, y and Y yank it, D takes its time out, and the other
    // operators change it, the count before them saying how far; then Visual mode ends.
    const auto selection = *selection_;
    // Made by an object, and not widened since: as the operator with that object, from where
    // it was chosen.
    const auto [range, rangeCount] = selectionRange(command);
    const bool byObject = range != "visual";
    if (selection.filter && command == "visual-delete-time")
    {
        endVisual();
        refuse("D takes out the selection's time, not its matches", MessageKind::Information);
        return true;
    }
    const auto run = [&]
    {
        if (selection.filter && (command == "event-delete" || command == "operator-delete" ||
                                 command == "event-yank" || command == "operator-yank"))
        {
            return operateOnMatches(command == "event-delete" || command == "operator-delete"
                                        ? "operator-delete"
                                        : "operator-yank");
        }
        if (command == "visual-delete-time")
        {
            // Closing up within each section, whatever made the selection; taking bars out of
            // the song is :bar-delete's (decided November 2026).
            return view().operate("operator-delete", "visual-time", 0);
        }
        if (command == "event-delete" || command == "operator-delete")
        {
            return view().operate("operator-delete", range, rangeCount);
        }
        if (command == "event-yank" || command == "operator-yank")
        {
            return view().operate("operator-yank", range, rangeCount);
        }
        return transform(command, std::max(count, 1), range, rangeCount);
    };
    const auto op = command == "event-delete" ? std::string_view{"operator-delete"}
                    : command == "event-yank" ? std::string_view{"operator-yank"}
                                              : command;
    const bool done = selection.cut ? cutThen(op, range, rangeCount, run) : run();
    // What Alt-p puts at the cursor's pitch is placed by the selection's start, the pitch it
    // was begun on, rather than wherever the cursor stopped (decided November 2026, after use);
    // an object's, by the cursor where the object was chosen, as its operator's.
    if (!byObject && selection.anchor.pitch && where() == Where::PianoRoll &&
        (op == "operator-delete" || op == "operator-yank"))
    {
        registers_.unnamed().pitch = selection.anchor.pitch;
    }
    // Ended once the view has taken it; while the operator asks something, at the prompt as ^
    // does or yes or no as q does about pedalling, it stays shown until the answer or Escape,
    // though what's changed is already taken (decided October 2026).
    if (!prompt_.answer && !question_ && !settingsDraft_)
    {
        endVisual();
    }
    return done;
}

bool Workspace::putOverSelection()
{
    // p and P: what's in it goes, and the register goes in its place, as one undo step; the
    // register keeps what it had.
    if (where() == Where::TrackList)
    {
        const auto done = tracks_->run("put-replace", 1).value_or(false);
        endVisual();
        return done;
    }
    if (!registers_.unnamed().wholeTracks.empty())
    {
        refuse("Put whole tracks in the tracks view");
        return true;
    }
    const auto what = view().selectionStatus().value_or("the selection");
    const auto span = view().selectionSpan();
    if (selection_->filter)
    {
        endVisual();
        refuse("p puts over the selection's time, not its matches", MessageKind::Information);
        return true;
    }
    if (registers_.unnamed().empty())
    {
        endVisual();
        refuse("Nothing yanked or deleted to put", MessageKind::Warning);
        return true;
    }
    const bool strip = selection_->where == Where::Strip;
    if (registers_.unnamed().sections.empty() == strip)
    {
        endVisual();
        refuse(strip ? "The register holds bars of tracks: put them on the tracks"
                     : "The register holds sections: put them on the section strip",
               MessageKind::Warning);
        return true;
    }
    const auto saved = registers_.unnamed();
    const auto place = view().place();
    const auto selected = SavedSelection{*selection_, view().cursor(), beforeObject_};
    const auto first = span ? document_.song().sectionAt(span->first) : 0;
    const auto cut = selection_->cut ? view().cutRange("visual", 0) : std::nullopt;
    // The deletion and the put heard as one change, or not at all if refused.
    core::Document::AtomicGroup group{document_, "Put over " + what, place};
    if (cut)
    {
        cutSong(*cut);
    }
    view().operate("operator-delete", "visual", 0);
    // The register keeps what it had, the delete taking nothing into it.
    registers_.unnamed() = saved;
    registers_.forgetTake();
    endVisual();
    if (!refused_ && strip)
    {
        // Before what followed them, or after the last.
        view().run(first < document_.song().sections().size() ? "put-before" : "put-after", 1);
    }
    else if (!refused_)
    {
        if (span)
        {
            auto at = view().cursor();
            at.tick = span->first;
            view().setCursor(at);
        }
        view().run("put-merge", 1);
    }
    if (refused_)
    {
        // Deleting or cutting may already have changed the song: cancelling puts it back,
        // leaving no undo step and keeping any redo history.
        group.cancel();
        refresh();
        view().restore(place);
        lastSelection_ = selected;
        return true;
    }
    group.keep();
    refresh();
    std::size_t total = 0;
    for (const auto& events : saved.tracks)
    {
        total += events.size();
    }
    const auto put =
        !saved.sections.empty()
            ? (saved.sections.size() == 1 ? saved.sections.front()->name()
                                          : std::to_string(saved.sections.size()) + " sections")
            : eventCount(total);
    setMessage("Put " + put + " in place of " + what, MessageKind::Information);
    return true;
}

void Workspace::endVisual()
{
    regionGrowth_.reset();
    if (selection_)
    {
        lastSelection_ = SavedSelection{*selection_, view().cursor(), beforeObject_};
        document_.breakMerge();
    }
    selection_.reset();
    beforeObject_.reset();
    if (mode_ == Mode::Visual) // not once an operator has asked at the prompt, as ^ does
    {
        mode_ = Mode::Normal;
    }
}

bool Workspace::operateOnSections(std::string_view op, int count)
{
    const auto& song = document_.song();
    const auto range = sectionsFrom(song, view().cursor().tick, count);
    const auto what = sectionsText(song, range);
    registers_.unnamed() = EventRegister{};
    for (auto i = range.first; i < range.first + range.count; ++i)
    {
        registers_.unnamed().sections.push_back(song.sections()[i]);
    }
    takeSectionsFrom(registers_.unnamed(), song);
    registers_.took(op == "operator-yank" ? Taken::Yank : Taken::Delete);
    if (op == "operator-yank")
    {
        setMessage(what + " yanked; p on the section strip puts it back", MessageKind::Information);
        return true;
    }
    if (range.count >= song.sections().size())
    {
        refuse("A song keeps at least one section", MessageKind::Warning);
        return true;
    }
    document_.edit("Delete " + (range.count == 1 ? "section " : std::string{}) + what,
                   view().place(),
                   [&](core::Song& s) { s.removeSections(range.first, range.count); });
    refresh();
    return true;
}

std::string Workspace::keysOf(std::string_view command) const
{
    // Its shortest keys in Normal mode, or after an operator for an object (gn, is).
    std::string shortest;
    for (const auto mode : {Mode::Normal, Mode::OperatorPending})
    {
        for (const auto& [keys, binding] : keymapHere().bindings(mode))
        {
            if (binding.command == command)
            {
                auto text = shownKeys(keys);
                if (shortest.empty() || text.size() < shortest.size())
                {
                    shortest = std::move(text);
                }
            }
        }
        if (!shortest.empty())
        {
            break;
        }
    }
    return shortest.empty() ? std::string{command} : shortest;
}

bool Workspace::undoOrRedo(bool undo)
{
    const auto step = undo ? document_.undo() : document_.redo();
    if (!step)
    {
        refuse(undo ? "Nothing to undo" : "Nothing to redo", MessageKind::Information);
        return true;
    }
    // Back where the change was made: its track, time and scroll.
    view().restore(step->place);
    setMessage((undo ? "Undid: " : "Redid: ") + step->title, MessageKind::Information);
    return true;
}

bool Workspace::transport(std::string_view command)
{
    if (player_ == nullptr)
    {
        refuse("Nothing to play to", MessageKind::Warning);
        return true;
    }
    // The engine refuses only while its queue is full, for an instant; then nothing's changed,
    // and the key can be pressed again.
    bool taken = true;
    if (command == "play-toggle" || command == "play-stop-back")
    {
        const bool was = player_->playing();
        const bool stopping = was && !recording_.pending();
        taken = recording_.pending() ? recording_.stop() : was ? player_->stop() : startPlaying();
        if (command == "play-stop-back")
        {
            returning_ = taken ? was : returning_;
        }
        if (stopping && taken && stopKeepsMessage_)
        {
            setMessage(stopKeepsMessage_->first, stopKeepsMessage_->second);
        }
    }
    else if (command == "play-cursor" && recording_.pending())
    {
        // Playing from elsewhere would end the pass without saying so.
        refuse("Recording: Space stops it first");
        return true;
    }
    else if (command == "play-cursor" || command == "play-from-set")
    {
        const auto cursor = view().cursor().tick;
        player_->setMarker(cursor);
        if (command == "play-cursor")
        {
            // With a loop armed, from the cursor into it, or within it, wrapping at its end; past
            // its end, straight on (decided 25 November 2026).
            const auto loop = loopSpan();
            taken = loop && cursor < loop->to
                        ? player_->playLoop(document_.song(), loop->from, loop->to, cursor)
                        : player_->play(document_.song());
            following_ = following_ || taken;
        }
    }
    else
    {
        taken = player_->panic();
    }
    if (!taken)
    {
        refuse("The engine is busy and didn't take that: try again", MessageKind::Warning);
    }
    showPlayhead();
    return true;
}

bool Workspace::record()
{
    if (player_ == nullptr)
    {
        refuse("Nothing to record from", MessageKind::Warning);
        return true;
    }
    // While playing, only a punch range armed ahead of the playhead can be recorded, on the
    // fly (decided 24 November 2026).
    const auto punch = punchSpan();
    // With a loop armed, R records it pass after pass (decided 25 November 2026); not with a
    // punch range too, for now.
    const auto loop = loopSpan();
    const auto playhead = player_->position();
    // While a loop plays, R records it from its next pass (decided 25 November 2026).
    const bool looping = player_->playing() && player_->looping() && loop;
    if (recording_.pending() || player_->stopping() || (player_->playing() && !punch && !looping))
    {
        refuse(player_->recording() ? "Already recording: Space stops"
               : recording_.state() == core::RecordingSession::State::Finishing
                   ? "Finishing the take: try again in a moment"
                   : "Stop first to record");
        return true;
    }
    if (player_->playing() && player_->looping() && !looping)
    {
        refuse("Stop first to record");
        return true;
    }
    if (loop && punch && (looping || !player_->playing()))
    {
        refuse("A loop and a punch range are both on: " + keysOf("loop-toggle") + " or " +
               keysOf("punch-toggle") + " switches one off");
        return true;
    }
    if (player_->playing() && !looping && playhead && *playhead >= punch->from)
    {
        refuse("Past the punch-in point: stop first, then R");
        return true;
    }
    const auto& song = document_.song();
    // An armed track whose input can't be used records nothing; if none can, recording is
    // refused rather than letting a take be played for nothing (decided 12 November 2026).
    const auto silent = unrecordable();
    std::vector<core::TrackId> armed;
    for (const auto& track : song.tracks())
    {
        if (track->arm &&
            std::ranges::find(silent, track->id(), &std::pair<core::TrackId, std::string>::first) ==
                silent.end())
            armed.push_back(track->id());
    }
    // Why each track that can't record can't: "Lead, input Keys not found"; and, recording
    // the rest, "Lead records nothing: input Keys not found".
    std::string why;
    std::string nothing;
    for (const auto& [id, trouble] : silent)
    {
        const auto name = trackNames(song, std::span{&id, 1});
        why += (why.empty() ? "" : "; ") + name + ", " + trouble;
        nothing += "; " + name + " records nothing: " + trouble;
    }
    if (armed.empty() && silent.empty())
    {
        refuse("No track is armed: A arms a track");
        return true;
    }
    if (armed.empty())
    {
        refuse((silent.size() == 1 ? "Nothing to record from: " : "No armed track can record: ") +
                   why,
               MessageKind::Warning);
        return true;
    }
    // With a punch range armed, R records that (decided 24 November 2026), from its start.
    const auto recordLoop = !player_->playing() || looping ? loop : std::nullopt;
    if (!recording_.start(*player_, punch, recordLoop))
    {
        refuse("The engine is busy and didn't take that: try again", MessageKind::Warning);
        return true;
    }
    punching_ = punch;
    const bool overdub = document_.song().recordMode == core::RecordMode::Overdub;
    auto text =
        (overdub ? "Overdubbing onto " : "Recording onto ") + trackNames(document_.song(), armed);
    if (punch)
        text += ", punching in " + positionText(song.meter(), punch->from) + " to " +
                positionText(song.meter(), punch->to);
    if (recordLoop)
        text += ", looping " + positionText(song.meter(), recordLoop->from) + " to " +
                positionText(song.meter(), recordLoop->to) +
                (looping ? ", from the loop's start" : "");
    text += nothing;
    if (!player_->clicking())
        text += "; no click, with no metronome port or default output";
    // Several armed is often a mistake, so said as a warning (see Arming in the design).
    setMessage(text, armed.size() > 1 || !silent.empty() || !player_->clicking()
                         ? MessageKind::Warning
                         : MessageKind::Information);
    showPlayhead();
    return true;
}

void Workspace::auditionClick(bool downbeat)
{
    auditionClick(document_.song(), downbeat);
}

void Workspace::auditionClick(const core::Song& song, bool downbeat)
{
    if (player_ != nullptr && !player_->auditionClick(song, downbeat) && !clickPort())
    {
        setMessage("No click to hear: no metronome port or default output", MessageKind::Warning);
    }
}

std::vector<std::pair<core::TrackId, std::string>> Workspace::unrecordable() const
{
    std::vector<std::pair<core::TrackId, std::string>> result;
    const auto* table = portTable();
    if (table == nullptr)
        return result;
    for (const auto& track : document_.song().tracks())
    {
        if (!track->arm)
            continue;
        if (const auto trouble = portTrouble(*table, PortDirection::Input, track->input);
            trouble != PortTrouble::None)
            result.emplace_back(
                track->id(), portTroubleText(*table, PortDirection::Input, track->input, trouble));
    }
    return result;
}

bool Workspace::clickPort() const
{
    const auto* table = portTable();
    return table == nullptr ||
           table->resolve(PortDirection::Output, document_.song().metronome.port).port.has_value();
}

void Workspace::finishRecording()
{
    const auto tracks = recording_.tracks();
    const auto names = trackNames(document_.underlying(), tracks);
    // "Record onto Bass", or recording a loop, "Record pass 2 onto Bass".
    const auto title = [&](std::uint32_t pass)
    {
        return std::string{"Record "} + (pass > 0 ? "pass " + std::to_string(pass) + " " : "") +
               "onto " + (tracks.size() == 1 ? names : std::to_string(tracks.size()) + " tracks");
    };
    // Each pass of a loop as it ends, while recording carries on.
    while (const auto pass = recording_.finishPass(view().place(), title))
    {
        refresh();
        setMessage("Recorded pass " + std::to_string(pass->pass) + " onto " + names,
                   MessageKind::Information);
    }
    if (recording_.state() != core::RecordingSession::State::Finishing)
    {
        return;
    }
    const auto pass = player_ != nullptr ? player_->recordingPass().value_or(0) : 0;
    auto completed = recording_.finish(view().place(), title(pass));
    if (!completed)
    {
        return;
    }
    const auto punched = std::exchange(punching_, std::nullopt);
    if (!completed->changed && completed->pass > 1)
    {
        // The passes before it are kept, each its own undo step.
        setMessage("Recording stopped: nothing was played in pass " +
                       std::to_string(completed->pass),
                   MessageKind::Information);
        return;
    }
    if (!completed->changed)
    {
        // Stopped too soon, or recording nothing over nothing.
        setMessage(completed->reached ? "Nothing recorded: nothing was played"
                   : punched          ? "Nothing recorded: stopped before the punch-in point"
                                      : "Nothing recorded: stopped before the record point",
                   MessageKind::Information);
        return;
    }
    // Input availability and status wording belong to the UI; the session has committed
    // the take and released its preview and guard before reporting completion.
    std::string trouble;
    for (const auto& [id, why] : unrecordable())
    {
        if (std::ranges::find(completed->tracks, id) != completed->tracks.end())
            trouble += "; " + trackNames(document_.song(), std::span{&id, 1}) +
                       " lost its input during the take: " + why;
    }
    if (completed->inputLost > 0)
        trouble += "; " + std::to_string(completed->inputLost) + " MIDI input message" +
                   (completed->inputLost == 1 ? "" : "s") +
                   " lost during the take, arriving faster than taken";
    refresh();
    // Not saying where: stopped early, a punch ends short of its range's end.
    setMessage("Recorded " +
                   (completed->pass > 0 ? "pass " + std::to_string(completed->pass) + " " : "") +
                   "onto " + names + (punched ? " in the punch range" : "") + trouble,
               trouble.empty() ? MessageKind::Information : MessageKind::Warning);
}

bool Workspace::lostWhileRecording() const
{
    return recording_.inputLost();
}

void Workspace::setPlayer(core::Player* player)
{
    if (player_ != player)
    {
        if (auto refusal = recording_.fileOperationRefusal())
        {
            refuse(*refusal);
            return;
        }
        view().stopPlayhead(std::nullopt);
        wasPlaying_ = false;
        returning_ = false;
        playedFrom_.reset();
    }
    player_ = player;
    if (player_ != nullptr)
    {
        player_->setRewind(rewind_);
        player_->setThru(thru_);
    }
}

void Workspace::setThru(bool on)
{
    thru_ = on;
    if (player_)
        player_->setThru(on);
}

void Workspace::setChordNames(bool shown)
{
    chordNames_ = shown;
    refresh();
    layOut();
}

std::span<const core::LaneChord> Workspace::laneChords(core::TrackId id) const
{
    if (!chordNames_)
        return {};
    return chordCache_.chords(document_.song(), id, chordWindow_, ownChords_);
}

void Workspace::setRewind(bool rewind)
{
    rewind_ = rewind;
    if (player_ != nullptr)
    {
        player_->setRewind(rewind);
    }
}

void Workspace::showPlayhead()
{
    const bool playing = player_ != nullptr && player_->playing();
    if (playing && !wasPlaying_)
    {
        following_ = true;
        playedFrom_ = view().cursor();
    }
    if (playing)
    {
        // Until the engine starts, show where this play was asked to start.
        lastPlayhead_ = player_->position().value_or(
            player_->recording() ? player_->marker() : player_->startPosition());
        view().showPlayhead(lastPlayhead_, !following_ || takeChoice_  ? Follow::None
                                           : rewind_ || settingsDraft_ ? Follow::View
                                                                       : Follow::Cursor);
    }
    else if (wasPlaying_)
    {
        // Stopped where it is (decided October 2026, after use), with rewind on or off, which
        // says only where the next play starts: the view staying and the cursor landing there,
        // without rewind where the engine says it stopped; but where the cursor was moved to
        // while playing, it stays; and with play-stop-back it goes back to where it was when
        // playback started. With a settings panel open the cursor stays, as Space is only to hear
        // what the panel does, and moving it would change the selection (decided 15 December
        // 2026).
        if (settingsDraft_)
        {
            view().stopPlayhead(std::nullopt);
        }
        else if (returning_ && playedFrom_)
        {
            view().stopPlayhead(std::nullopt);
            view().setCursor(*playedFrom_);
        }
        else
        {
            view().stopPlayhead(!following_ || takeChoice_ ? std::nullopt
                                : rewind_                  ? std::optional{lastPlayhead_}
                                                           : std::optional{player_->marker()});
            // Stopping in place is a jump, so '' goes back as Shift-Space does.
            if (following_ && playedFrom_ && view().cursor() != *playedFrom_)
            {
                jumped(*playedFrom_);
            }
        }
        if (!player_->stopping())
        {
            returning_ = false;
        }
    }
    wasPlaying_ = playing || (player_ != nullptr && player_->stopping());
}

std::optional<std::pair<std::size_t, std::size_t>> Workspace::trackBlock() const
{
    const auto here = where();
    const auto cursor = view().cursor();
    if (!cursor.track || (here != Where::Tracks && here != Where::TrackList))
    {
        return std::nullopt;
    }
    const auto tracks = document_.song().tracks();
    const auto indexOf = [&](core::TrackId id)
    {
        return static_cast<std::size_t>(
            std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == id; }) -
            tracks.begin());
    };
    auto first = indexOf(*cursor.track);
    auto last = first;
    if (selection_ && selection_->anchor.track)
    {
        const auto anchor = indexOf(*selection_->anchor.track);
        first = std::min(first, anchor);
        last = std::max(last, anchor);
    }
    return std::pair{first, last - first + 1};
}

std::vector<core::TrackId> Workspace::movingTracks() const
{
    std::vector<core::TrackId> ids;
    if (trackMove_)
    {
        const auto tracks = document_.song().tracks();
        for (std::size_t i = 0; i < trackMove_->count; ++i)
        {
            ids.push_back(tracks[trackMove_->first + i]->id());
        }
    }
    return ids;
}

void Workspace::moveTrackBlock(std::size_t first, std::size_t count, std::size_t to,
                               const std::string& mergeKey)
{
    const auto cursor = view().cursor();
    document_.edit(
        count == 1 ? "Move a track" : "Move tracks", view().place(),
        [&](core::Song& song) { song.moveTracks(first, count, to); }, mergeKey);
    view().refresh();
    view().setCursor(cursor);
}

bool Workspace::trackMoveKey(const Key& key)
{
    auto& move = *trackMove_;
    const auto last = document_.song().tracks().size() - move.count;
    const auto go = [&](std::size_t to)
    {
        if (to != move.first)
        {
            moveTrackBlock(move.first, move.count, to, move.mergeKey);
            move.first = to;
        }
    };
    const auto steps = [&] { return static_cast<std::size_t>(std::max(move.number, 1)); };
    const bool plain = (key.modifiers & (kCtrl | kAlt)) == 0;
    const bool g = std::exchange(move.g, false);
    if (key.named == NamedKey::Enter)
    {
        trackMove_.reset();
        endVisual();
    }
    else if (key.named == NamedKey::Escape)
    {
        go(move.start);
        trackMove_.reset();
    }
    else if (key.named == NamedKey::Up || (plain && key.character == U'k'))
    {
        go(move.first - std::min(move.first, steps()));
        move.number = 0;
    }
    else if (key.named == NamedKey::Down || (plain && key.character == U'j'))
    {
        go(std::min(move.first + steps(), last));
        move.number = 0;
    }
    else if (plain && key.character == U'G')
    {
        go(last);
        move.number = 0;
    }
    else if (plain && key.character == U'g')
    {
        if (g)
        {
            go(0);
        }
        move.g = !g;
        move.number = 0;
    }
    else if (plain && key.character >= U'0' && key.character <= U'9' &&
             (key.character != U'0' || move.number > 0))
    {
        move.number = std::min(move.number * 10 + static_cast<int>(key.character - U'0'), 9999);
    }
    else
    {
        move.number = 0;
    }
    return true;
}

CommandResult Workspace::port(std::string_view name)
{
    const auto first = name.find_first_not_of(" \t");
    name = first == std::string_view::npos
               ? std::string_view{}
               : name.substr(first, name.find_last_not_of(" \t") - first + 1);
    if (!portFinder_)
    {
        return CommandResult::error("There are no MIDI ports here");
    }
    const auto id = view().cursor().track;
    if (!id)
    {
        return CommandResult::error("The conductor has no port; its tempo and meter aren't sent");
    }
    const auto found = portFinder_(name);
    const auto list = [](const std::vector<std::string>& names)
    {
        std::string text;
        for (const auto& n : names)
        {
            text += (text.empty() ? "" : ", ") + n;
        }
        return text;
    };
    const auto outputs = found.ports.empty() ? std::string{"there are no output ports"}
                                             : "outputs: " + list(found.ports);
    const auto tracks = document_.song().tracks();
    const auto at = std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == *id; });
    const auto& track = **at;
    // The track's name, starting the message with a capital.
    auto who = track.name.empty() ? "track " + std::to_string(at - tracks.begin() + 1) : track.name;
    const auto trackName = who;
    who[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(who[0])));
    if (name.empty())
    {
        return {false,
                who + " plays to " +
                    (track.port.empty() ? std::string{"the default port"} : track.port) + "; " +
                    outputs,
                false};
    }
    if (!found.port)
    {
        return CommandResult::error(
            found.candidates.empty()
                ? "No output port matches \"" + std::string{name} + "\"; " + outputs
                : "\"" + std::string{name} + "\" could be " + list(found.candidates));
    }
    const auto& full = *found.port;
    document_.edit("Set port of " + trackName + " to " + full, view().place(), [&](core::Song& song)
                   { song.updateTrack(*id, [&](core::Track& t) { t.port = full; }); });
    view().refresh();
    return {true, who + " plays to " + full, false};
}

CommandResult Workspace::countIn(std::string_view arguments, bool preRoll)
{
    // :countin 2, :countin 3 beats, :countin off; :preroll 2, :preroll 3 beats. Alone, says
    // what it is.
    std::vector<std::string> words;
    for (std::size_t at = 0; at < arguments.size();)
    {
        const auto from = arguments.find_first_not_of(" 	", at);
        if (from == std::string_view::npos)
            break;
        const auto to = std::min(arguments.find_first_of(" 	", from), arguments.size());
        words.emplace_back(arguments.substr(from, to - from));
        at = to;
    }
    auto settings = document_.song().countIn;
    if (words.empty())
    {
        return {false, countInText(settings), false};
    }
    const auto usage =
        std::string{preRoll ? "preroll" : "countin"} + " takes BARS, BEATS beats, or off";
    if (words.size() == 1 && words[0] == "off")
    {
        settings.mode = core::CountInSettings::Mode::None;
    }
    else
    {
        int number = 0;
        const auto& digits = words[0];
        const auto [end, problem] =
            std::from_chars(digits.data(), digits.data() + digits.size(), number);
        const bool beats = words.size() == 2 && (words[1] == "beats" || words[1] == "beat");
        if (problem != std::errc{} || end != digits.data() + digits.size() || words.size() > 2 ||
            (words.size() == 2 && !beats))
        {
            return CommandResult::error(usage);
        }
        if (number < 1 || number > 99)
        {
            return CommandResult::error(std::string{beats ? "Beats" : "Bars"} +
                                        " should be from 1 to 99");
        }
        if (preRoll)
        {
            settings.mode = core::CountInSettings::Mode::PreRoll;
            settings.preRollBars = beats ? settings.preRollBars : number;
            settings.preRollBeats = beats ? number : 0;
        }
        else
        {
            settings.mode = core::CountInSettings::Mode::CountIn;
            settings.bars = beats ? settings.bars : number;
            settings.beats = beats ? number : 0;
        }
    }
    const auto text = countInText(settings);
    if (settings != document_.song().countIn)
    {
        document_.edit(text, view().place(), [&](core::Song& song) { song.countIn = settings; });
    }
    return {true, text, false};
}

CommandResult Workspace::sectionHere(std::string_view command, int count)
{
    // On the cursor's section, from any view (, s, decided November 2026), as the strip's i, a
    // and J do there.
    const auto& song = document_.song();
    const auto section = song.sectionAt(view().cursor().tick);
    const auto last = song.sections().size() - 1;
    const auto name = [&](std::size_t i) { return song.sections()[i]->name(); };
    if (command == "section-join")
    {
        if (section == last)
        {
            return CommandResult::error(name(section) +
                                        " is the last section, with none after to join");
        }
        const auto joins = std::min<std::size_t>(
            static_cast<std::size_t>(std::max(std::max(count, 1) - 1, 1)), last - section);
        document_.edit("Join " + name(section) + " with " + name(section + 1) +
                           (joins > 1 ? " and the next " + std::to_string(joins - 1) : ""),
                       view().place(),
                       [&](core::Song& s)
                       {
                           for (std::size_t i = 0; i < joins; ++i)
                           {
                               s.joinSections(section);
                           }
                       });
        refresh();
        return {true};
    }
    // Asking its name first, with one to edit, so it goes in named, as one step; the cursor
    // then goes to it.
    const bool before = command == "section-insert-before";
    const auto at = before ? section : section + 1;
    const auto bars = count > 0 ? count : 4;
    askName("Insert a section " + std::string{before ? "before " : "after "} + name(section) +
                ", named: ",
            song.newSectionName(),
            [this, at, bars](const std::string& given)
            {
                document_.edit("Insert " + given, view().place(),
                               [&](core::Song& s) { s.insertEmptySection(at, given, bars); });
                refresh();
                auto cursor = view().cursor();
                cursor.tick = document_.song().sectionStart(at);
                view().setCursor(cursor);
            });
    return {true};
}

CommandResult Workspace::section(std::string_view name)
{
    const auto first = name.find_first_not_of(" \t");
    name = first == std::string_view::npos
               ? std::string_view{}
               : name.substr(first, name.find_last_not_of(" \t") - first + 1);
    auto& song = document_.song();
    const auto& meter = view().cursorMeter();
    const auto tick = meter.barStart(meter.toBarBeatTick(view().cursor().tick).bar);
    const auto at = positionText(meter, tick);
    const auto current = song.sectionAt(tick);
    if (tick >= song.end())
    {
        return CommandResult::error("There's no section after the song's end to split");
    }
    if (song.sectionStart(current) == tick)
    {
        return CommandResult::error(song.sections()[current]->name() + " starts at " + at +
                                    " already");
    }
    if (name.empty())
    {
        // Asking its name first, with one to edit, so it's split and named as one step.
        askName("Start a section at " + at + ", named: ", song.newSectionName(),
                [this](const std::string& given) { report(section(given)); });
        return {true};
    }
    const std::string wanted{name};
    std::optional<core::Song::Split> split;
    document_.edit("Start section " + wanted + " at " + at, view().place(),
                   [&](core::Song& s) { split = s.splitSection(tick, wanted); });
    refresh();
    if (!split)
    {
        if (const auto ramp = document_.song().rampAcross(tick))
        {
            return CommandResult::error(rampCutText(document_.song(), *ramp));
        }
        return CommandResult::error("Can't start a section at " + at);
    }
    // The name it got, numbered if another section had it.
    const auto& named = document_.song().sections()[split->index]->name();
    std::string cut;
    if (split->conductor)
    {
        cut = "the conductor and the tracks following it";
    }
    for (const auto id : split->tracks)
    {
        const auto track = document_.song().track(id);
        cut += (cut.empty() ? "" : ", ") +
               (track->name.empty() ? std::string{"a track"} : track->name);
    }
    if (!cut.empty())
    {
        // A bar the new section starts inside ends short, as a remainder bar.
        return CommandResult{true, named + " starts at " + at + "; this cuts a bar short in " + cut,
                             true};
    }
    return {true, named + " starts at " + at, false};
}

namespace
{

std::string trackNameOf(const core::Song& song, core::TrackId id)
{
    const auto* track = song.track(id);
    return track == nullptr || track->name.empty() ? std::string{"A track"} : track->name;
}

} // namespace

CommandResult Workspace::label(std::string_view name)
{
    // :label NAME puts a label at the cursor's time, or renames the one there; alone, it asks
    // for the name, with the one there to edit, as :section-rename does.
    while (!name.empty() && name.front() == ' ')
    {
        name.remove_prefix(1);
    }
    while (!name.empty() && name.back() == ' ')
    {
        name.remove_suffix(1);
    }
    const auto tick = view().cursor().tick;
    const auto labels = document_.song().labels();
    const auto it = std::ranges::find(labels, tick, &core::Label::tick);
    if (name.empty())
    {
        openPrompt("label " + (it == labels.end() ? std::string{} : it->name));
        return {true};
    }
    const std::string text{name};
    if (it != labels.end() && it->name == text)
    {
        return {true, "The label here is already " + text, false};
    }
    const auto title =
        it == labels.end() ? "Label " + text : "Rename label " + it->name + " to " + text;
    document_.edit(title, view().place(), [&](core::Song& song) { song.setLabel(tick, text); });
    refresh();
    return {true, (it == labels.end() ? "Labelled " : "Renamed it ") + text, false};
}

CommandResult Workspace::songTitle(std::string_view title)
{
    // :song-title TITLE sets it; alone, it asks, with the title to edit, and an empty answer
    // clears it, which the command line can't say.
    while (!title.empty() && title.front() == ' ')
        title.remove_prefix(1);
    while (!title.empty() && title.back() == ' ')
        title.remove_suffix(1);
    if (title.empty())
    {
        askFor(
            "Song title: ", [this](const std::string& answer) { report(setSongTitle(answer)); }, {},
            true);
        prompt_.line.open(decodeUtf8(document_.song().title));
        return {true};
    }
    return setSongTitle(std::string{title});
}

CommandResult Workspace::setSongTitle(std::string title)
{
    while (!title.empty() && title.front() == ' ')
        title.erase(title.begin());
    while (!title.empty() && title.back() == ' ')
        title.pop_back();
    const auto& now = document_.song().title;
    if (title == now)
    {
        return {true,
                title.empty() ? std::string{"The song has no title"}
                              : "The song's title is already " + title,
                false};
    }
    const auto step =
        title.empty() ? std::string{"Clear the song's title"} : "Title the song " + title;
    document_.edit(step, view().place(), [&](core::Song& song) { song.title = title; });
    refresh();
    return {true,
            title.empty() ? std::string{"The song has no title now"} : "Titled the song " + title,
            false};
}

CommandResult Workspace::deleteLabels()
{
    // The labels in the selection, or the one at the cursor's time; one undo step.
    const auto span = selection_ ? view().selectionSpan() : std::nullopt;
    const auto tick = view().cursor().tick;
    std::vector<core::Label> doomed;
    for (const auto& label : document_.song().labels())
    {
        if (span ? label.tick >= span->first && label.tick < span->second : label.tick == tick)
        {
            doomed.push_back(label);
        }
    }
    if (doomed.empty())
    {
        return CommandResult::error(
            span ? "There are no labels in " + view().selectionStatus().value_or("the selection")
                 : std::string{"There's no label here; ]l goes to the next"});
    }
    const auto title = doomed.size() == 1 ? "Delete label " + doomed.front().name
                                          : "Delete " + std::to_string(doomed.size()) + " labels";
    document_.edit(title, view().place(),
                   [&](core::Song& song)
                   {
                       for (const auto& label : doomed)
                       {
                           song.removeLabel(label.tick);
                       }
                   });
    refresh();
    return {true, "Deleted" + title.substr(6), false};
}

CommandResult Workspace::labelToSection()
{
    if (const auto span = selection_ ? view().selectionSpan() : std::nullopt)
    {
        return labelsToSections(span->first, span->second);
    }
    // The label at or before the cursor, its section starting at the bar line of its bar in
    // the conductor's bars, asking first unless the cursor is on it and it's on a bar line.
    const auto& song = document_.song();
    const auto& meter = song.meter();
    const auto tick = view().cursor().tick;
    const auto labels = song.labels();
    const auto after = std::ranges::upper_bound(labels, tick, {}, &core::Label::tick);
    if (after == labels.begin())
    {
        return CommandResult::error("There's no label at or before the cursor");
    }
    const auto label = *std::prev(after);
    const auto start = meter.barStart(meter.toBarBeatTick(label.tick).bar);
    const auto section = song.sectionAt(start);
    if (song.sectionStart(section) == start)
    {
        return CommandResult::error(label.name + " is at the start of " +
                                    song.sections()[section]->name() +
                                    ", so there's no section to start");
    }
    if (const auto ramp = song.rampAcross(start))
    {
        return CommandResult::error(rampCutText(song, *ramp));
    }
    const auto at = positionText(meter, start);
    const auto make = [this, label, start, at]
    {
        std::optional<core::Song::Split> split;
        document_.edit("Start section " + label.name + " at " + at + ", from its label",
                       view().place(),
                       [&](core::Song& s)
                       {
                           split = s.splitSection(start, label.name);
                           s.removeLabel(label.tick);
                       });
        refresh();
        const auto& named = document_.song().sections()[split->index]->name();
        setMessage(named + " starts at " + at + ", from its label", MessageKind::Information);
    };
    if (label.tick == tick && label.tick == start)
    {
        make();
        return {true, {}, false};
    }
    ask(label.tick == start ? "Start a section from the label " + label.name + " at " + at + "?"
                            : "Start a section at " + at + " from the label " + label.name +
                                  " at " + positionText(meter, label.tick) + "?",
        make);
    return {true, {}, false};
}

CommandResult Workspace::labelsToSections(core::Tick from, core::Tick to)
{
    const auto labels = document_.song().labels();
    if (std::ranges::none_of(labels, [&](const core::Label& label)
                             { return label.tick >= from && label.tick < to; }))
    {
        return CommandResult::error("There are no labels in " +
                                    view().selectionStatus().value_or("the selection"));
    }
    auto run = std::make_shared<LabelRun>();
    run->from = view().cursor();
    run->first = from;
    run->last = to;
    runLabels(run);
    return {true, {}, false};
}

void Workspace::runLabels(std::shared_ptr<LabelRun> run)
{
    // On through the labels from where the run is: those on a bar line taken, those whose bar
    // already starts a section (or another label's) passed over, and for each of the others
    // the cursor going to it and a question, after which the run goes on.
    const auto& song = document_.song();
    const auto& meter = song.meter();
    const auto labels = song.labels();
    for (; run->next < labels.size(); ++run->next)
    {
        const auto label = labels[run->next];
        if (label.tick < run->first || label.tick >= run->last)
        {
            continue; // outside the selection
        }
        const auto start = meter.barStart(meter.toBarBeatTick(label.tick).bar);
        if (song.sectionStart(song.sectionAt(start)) == start)
        {
            ++run->atStarts;
            continue;
        }
        if (std::ranges::find(run->starts, start, &std::pair<core::Tick, std::string>::first) !=
            run->starts.end())
        {
            ++run->sharing;
            continue;
        }
        const auto take = [run, label, start]
        {
            run->starts.emplace_back(start, label.name);
            run->labels.push_back(label.tick);
        };
        if (label.tick == start)
        {
            take();
            continue;
        }
        auto cursor = view().cursor();
        cursor.tick = label.tick;
        view().setCursor(cursor);
        ++run->next;
        ask(
            "Start a section at " + positionText(meter, start) + " from the label " + label.name +
                " at " + positionText(meter, label.tick) + "?",
            [this, run, take]
            {
                take();
                runLabels(run);
            },
            [this, run]
            {
                ++run->declined;
                runLabels(run);
            },
            [this, run]
            {
                view().setCursor(run->from);
                refuse("Nothing done", MessageKind::Information);
            });
        return;
    }
    finishLabels(*run);
}

void Workspace::finishLabels(const LabelRun& run)
{
    // Every section started at once, as one undo step, the cursor back where it was.
    view().setCursor(run.from);
    std::string left;
    const auto add = [&](int n, const std::string& one, const std::string& many)
    {
        if (n > 0)
        {
            left += "; " + (n == 1 ? "1 was " + one : std::to_string(n) + " were " + many);
        }
    };
    add(run.atStarts, "at a section's start", "at sections' starts");
    add(run.sharing, "in a bar with another", "in bars with others");
    add(run.declined, "left as it was", "left as they were");
    if (run.starts.empty())
    {
        setMessage("No labels turned into sections" + left, MessageKind::Information);
        return;
    }
    // A section can't start inside a ramp; none are made if one would (decided 17 November
    // 2026).
    for (const auto& [start, name] : run.starts)
    {
        if (const auto ramp = document_.song().rampAcross(start))
        {
            refuse(rampCutText(document_.song(), *ramp));
            return;
        }
    }
    const auto turned = run.starts.size();
    document_.edit("Turn " + std::to_string(turned) + (turned == 1 ? " label" : " labels") +
                       " into sections",
                   view().place(),
                   [&](core::Song& s)
                   {
                       for (const auto& [start, name] : run.starts)
                       {
                           s.splitSection(start, name);
                       }
                       for (const auto tick : run.labels)
                       {
                           s.removeLabel(tick);
                       }
                   });
    refresh();
    setMessage("Turned " + std::to_string(turned) +
                   (turned == 1 ? " label into a section" : " labels into sections") + left,
               MessageKind::Information);
}

CommandResult Workspace::barDelete(int count)
{
    if (const auto span = selection_ ? view().selectionSpan() : std::nullopt)
    {
        return deleteBars(span->first, span->second);
    }
    const auto& song = document_.song();
    const auto& meter = song.meter();
    const auto bar = meter.toBarBeatTick(view().cursor().tick).bar;
    const auto from = meter.barStart(bar);
    if (from >= song.end())
    {
        return CommandResult::error("There are no bars after the song's end to delete");
    }
    return deleteBars(from, std::min(meter.barStart(bar + std::max(count, 1)), song.end()));
}

CommandResult Workspace::deleteBars(core::Tick from, core::Tick to)
{
    // The conductor's bars from one bar line to another, on every track, done on a copy first,
    // which says whether it can be, as one undo step.
    const auto& song = document_.song();
    const auto& meter = song.meter();
    const auto bar = meter.toBarBeatTick(from).bar;
    const auto last = meter.toBarBeatTick(to).bar;
    if (meter.barStart(bar) != from || (to < song.end() && meter.barStart(last) != to))
    {
        return CommandResult::error(barsText(meter, from, to) +
                                    " aren't whole bars of the conductor's; take them out of "
                                    "each track instead");
    }
    auto n = last - bar;
    if (meter.barStart(last) != to)
    {
        ++n; // to the song's end, inside a bar
    }
    const auto bars = barsText(meter, from, to);
    auto edited = song;
    const auto edit = edited.removeBars(from, n);
    if (!edit.done)
    {
        if (edit.misaligned)
        {
            return CommandResult::error(trackNameOf(song, *edit.misaligned) +
                                        "'s bars don't line up with " + bars +
                                        "; delete them on each track instead");
        }
        if (edit.ramp)
        {
            return CommandResult::error(rampCutText(song, *edit.ramp));
        }
        return CommandResult::error("A song keeps at least one bar");
    }
    document_.edit("Delete " + bars + " on every track", view().place(),
                   [&](core::Song& s) { s = edited; });
    registers_.unnamed() = EventRegister{};
    registers_.unnamed().sections = edit.removed;
    takeSectionsFrom(registers_.unnamed(), song);
    registers_.took(Taken::Delete);
    refresh();
    return {true,
            "Deleted " + bars +
                " on every track; p on the section strip puts them back as a section",
            false};
}

CommandResult Workspace::askBarInsert(int count)
{
    // How many bars (1), then their meter (the one there), Enter taking each default.
    const auto& song = document_.song();
    const auto& meter = song.meter();
    const auto bar = meter.toBarBeatTick(view().cursor().tick).bar;
    if (meter.barStart(bar) >= song.end())
    {
        return CommandResult::error("Bars go in before a bar of the song");
    }
    const auto signature = meter.signatureAt(meter.barStart(bar));
    const auto here =
        std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator);
    const auto before = "Insert bars before bar " + std::to_string(bar);
    const auto askMeter = [this, before, here](const std::string& bars)
    {
        askFor(
            before + ", " + bars + ", in the meter (" + here + "): ",
            [this, bars](const std::string& given) { report(barInsert(bars + " " + given)); },
            here);
    };
    if (count > 0)
    {
        askMeter(std::to_string(count));
        return {true};
    }
    askFor(before + ", how many (1): ", askMeter, "1");
    return {true};
}

CommandResult Workspace::barInsert(std::string_view arguments)
{
    // A number of bars and a meter, either or both, in either order.
    const auto& song = document_.song();
    std::int64_t n = 1;
    std::optional<core::TimeSignature> signature;
    std::size_t at = 0;
    while (true)
    {
        const auto start = arguments.find_first_not_of(" \t", at);
        if (start == std::string_view::npos)
        {
            break;
        }
        const auto stop = std::min(arguments.find_first_of(" \t", start), arguments.size());
        const auto word = arguments.substr(start, stop - start);
        at = stop;
        std::int64_t number = 0;
        const auto [ptr, ec] = std::from_chars(word.data(), word.data() + word.size(), number);
        if (ec == std::errc{} && ptr == word.data() + word.size() && number > 0)
        {
            n = number;
        }
        else if (const auto meter = signatureOf(word, song.ppqn()))
        {
            signature = meter;
        }
        else
        {
            return CommandResult::error(
                "bar-insert takes a number of bars and a meter, such as 2 3/4");
        }
    }
    const auto& meter = song.meter();
    const auto bar = meter.toBarBeatTick(view().cursor().tick).bar;
    const auto from = meter.barStart(bar);
    if (from >= song.end())
    {
        return CommandResult::error("Bars go in before a bar of the song");
    }
    const auto what = (n == 1 ? std::string{"a bar"} : std::to_string(n) + " bars") +
                      (signature ? " of " + std::to_string(signature->numerator) + "/" +
                                       std::to_string(signature->denominator)
                                 : std::string{});
    auto edited = song;
    const auto edit = edited.insertBars(from, n, signature);
    if (!edit.done)
    {
        if (edit.misaligned)
        {
            return CommandResult::error(trackNameOf(song, *edit.misaligned) +
                                        "'s bars don't line up with " + what +
                                        "; put them in on each track instead");
        }
        if (edit.ramp)
        {
            return CommandResult::error(rampCutText(song, *edit.ramp));
        }
        return CommandResult::error("Can't insert " + what + " here");
    }
    document_.edit("Insert " + what + " before bar " + std::to_string(bar) + " on every track",
                   view().place(), [&](core::Song& s) { s = edited; });
    refresh();
    if (signature)
    {
        chosenMeter(*signature);
    }
    return {true, {}, false};
}

namespace
{

std::string signatureText(core::TimeSignature signature)
{
    return std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator);
}

// A place in a track's bars, "bar 5", or "bar 5 beat 2" inside a bar, or "bar 5 beat 2 and
// a bit" off a beat.
std::string placeText(const core::MeterMap& meter, core::Tick tick)
{
    const auto at = meter.toBarBeatTick(tick);
    auto text = "bar " + std::to_string(at.bar);
    if (at.beat > 1 || at.tick > 0)
        text += " beat " + std::to_string(at.beat) + (at.tick > 0 ? " and a bit" : "");
    return text;
}
} // namespace

std::optional<Workspace::MeterPlace> Workspace::meterPlace(std::string* why) const
{
    // From the cursor, for what its track follows there: the conductor, or the track's own
    // meter; to the next change of that meter or the section's end.
    const auto& song = document_.song();
    const auto cursor = view().cursor();
    if (cursor.tick >= song.end())
    {
        *why = "A meter goes in at a place in the song, before its end";
        return std::nullopt;
    }
    const auto section = song.sectionAt(cursor.tick);
    MeterPlace place{
        .track = std::nullopt, .from = cursor.tick, .to = 0, .whose = "the song", .tracks = {}};
    if (cursor.track)
    {
        const auto* content = song.sections()[section]->content(*cursor.track);
        if (content != nullptr && content->meter)
        {
            place.track = cursor.track;
            place.whose = trackNameOf(song, *cursor.track);
        }
    }
    const auto& meter = place.track ? song.meter(*place.track) : song.meter();
    place.to = song.sectionStart(section + 1);
    for (const auto& change : meter.changes())
    {
        if (change.tick > cursor.tick)
        {
            place.to = std::min(place.to, change.tick);
            break;
        }
    }
    return place;
}

std::optional<Workspace::MeterPlace> Workspace::rebarPlace(std::string* why) const
{
    const auto span = selection_ ? view().selectionSpan() : std::nullopt;
    if (!selection_ || !span)
    {
        *why = "Rebarring takes a selection; , b m without one puts in a meter at the cursor";
        return std::nullopt;
    }
    const auto& song = document_.song();
    MeterPlace place{.track = std::nullopt,
                     .from = span->first,
                     .to = std::min(span->second, song.end()),
                     .whose = "the song",
                     .tracks = {}};
    // v across every track rebars the song's bars; Ctrl-v and V the tracks they choose; in the
    // piano roll and event list, the track shown (decided 13 November 2026).
    if (selection_->where == Where::Strip ||
        (selection_->where == Where::Tracks && selection_->kind == SelectionKind::Range))
        return place;
    if (selection_->where == Where::Tracks)
    {
        if (const auto block = trackBlock())
            for (std::size_t i = 0; i < block->second; ++i)
                place.tracks.push_back(song.tracks()[block->first + i]->id());
    }
    else if (const auto track = view().cursor().track)
    {
        place.tracks.push_back(*track);
    }
    if (place.tracks.empty())
        return place; // the conductor's own list
    place.whose = trackNames(song, place.tracks);
    return place;
}

CommandResult Workspace::meterFollow()
{
    // A track follows by whole sections, so a selection must be whole sections, lest its time
    // read as what follows; v across every track sets them all (decided 13 November 2026).
    const auto& song = document_.song();
    std::vector<core::TrackId> tracks;
    std::size_t first = song.sectionAt(std::min(view().cursor().tick, song.end() - 1));
    std::size_t last = first;
    if (const auto span = selection_ ? view().selectionSpan() : std::nullopt)
    {
        const auto from = std::min(span->first, song.end() - 1);
        const auto to = std::min(std::max(span->second, from + 1), song.end());
        first = song.sectionAt(from);
        last = song.sectionAt(to - 1);
        if (song.sectionStart(first) != from || song.sectionStart(last + 1) != to)
            return CommandResult::error("A track follows the song's meter for whole sections: "
                                        "select whole sections, or none for the cursor's");
        std::string why;
        if (const auto place = rebarPlace(&why))
            tracks = place->tracks;
        if (tracks.empty())
            for (const auto& track : song.tracks())
                tracks.push_back(track->id());
    }
    else if (const auto track = view().cursor().track)
    {
        tracks.push_back(*track);
    }
    if (tracks.empty())
        return CommandResult::error("The song's meter is the conductor's: following it is for "
                                    "tracks with a meter of their own");
    // Only those with a meter of their own in the sections touched change.
    std::vector<core::TrackId> own;
    for (const auto id : tracks)
        for (auto s = first; s <= last; ++s)
            if (const auto* content = song.sections()[s]->content(id);
                content != nullptr && content->meter)
            {
                own.push_back(id);
                break;
            }
    const auto sections =
        first == last ? song.sections()[first]->name()
                      : song.sections()[first]->name() + " to " + song.sections()[last]->name();
    const bool every = tracks.size() == song.tracks().size() && tracks.size() > 1;
    if (own.empty())
        return {true,
                (every ? std::string{"Every track already follows"}
                       : trackNames(song, tracks) +
                             (tracks.size() == 1 ? " already follows" : " already follow")) +
                    " the song's meter in " + sections,
                false};
    const auto names = trackNames(song, own);
    const auto from = song.sectionStart(first);
    const auto to = song.sectionStart(last + 1);
    document_.edit("Rebar " + names + " to follow the song's meter", view().place(),
                   [&](core::Song& s)
                   {
                       for (const auto id : own)
                           s.followConductor(id, from, to);
                   });
    endVisual();
    refresh();
    return {true,
            names + (own.size() == 1 ? " follows" : " follow") + " the song's meter in " + sections,
            false};
}

CommandResult Workspace::askMeter(bool range)
{
    std::string why;
    const auto place = range ? rebarPlace(&why) : meterPlace(&why);
    if (!place)
        return CommandResult::error(why);
    const auto& song = document_.song();
    const auto& meter = place->track ? song.meter(*place->track) : song.meter();
    const auto here = signatureText(meter.signatureAt(place->from));
    const auto section = song.sections()[song.sectionAt(place->from)]->name();
    const auto question = range ? "Rebar " + barsText(meter, place->from, place->to) + ", for " +
                                      place->whose + ", in the meter (" + here + "): "
                                : "Meter from " + placeText(meter, place->from) + " of " + section +
                                      ", for " + place->whose + " (" + here + "): ";
    askFor(
        question, [this, range](const std::string& given)
        { report(range ? rebar(given) : meterInsert(given)); }, here);
    return {true};
}

CommandResult Workspace::meterInsert(std::string_view arguments)
{
    const auto& song = document_.song();
    const auto signature = signatureOf(withoutSpaces(arguments), song.ppqn());
    if (!signature)
        return CommandResult::error("meter takes a time signature, such as 3/4");
    std::string why;
    const auto place = meterPlace(&why);
    if (!place)
        return CommandResult::error(why);
    const auto meterText = signatureText(*signature);
    auto edited = song;
    if (!edited.setMeter(place->track, place->from, place->to, *signature))
        return CommandResult::error("Can't put " + meterText + " here");
    // Where it goes, and where it stops, in the bars it makes.
    const auto& meter = place->track ? edited.meter(*place->track) : edited.meter();
    const auto from = placeText(meter, place->from);
    const auto section = edited.sectionAt(place->from);
    const bool toSectionEnd = place->to == edited.sectionStart(section + 1);
    const auto until = toSectionEnd ? "the end of " + edited.sections()[section]->name()
                                    : placeText(meter, place->to) + ", where " +
                                          signatureText(meter.signatureAt(place->to)) + " starts";
    document_.edit("Meter " + meterText + " from " + from, view().place(),
                   [&](core::Song& s) { s = edited; });
    refresh();
    chosenMeter(*signature);
    return {true, meterText + " from " + from + " to " + until + ", for " + place->whose, false};
}

CommandResult Workspace::rebar(std::string_view arguments)
{
    const auto& song = document_.song();
    const auto signature = signatureOf(withoutSpaces(arguments), song.ppqn());
    if (!signature)
        return CommandResult::error("rebar takes a time signature, such as 3/4");
    std::string why;
    const auto place = rebarPlace(&why);
    if (!place)
        return CommandResult::error(why);
    const auto meterText = signatureText(*signature);
    if (!place->tracks.empty())
    {
        // In the cursor's track's bars, as the selection was made.
        const auto cursor = view().cursor();
        const auto bars = barsText(cursor.track ? song.meter(*cursor.track) : song.meter(),
                                   place->from, place->to);
        auto edited = song;
        for (const auto id : place->tracks)
            if (!edited.setMeter(id, place->from, place->to, *signature))
                return CommandResult::error("Can't rebar " + bars + " to " + meterText);
        document_.edit("Rebar " + bars + " to " + meterText + " for " + place->whose,
                       view().place(), [&](core::Song& s) { s = edited; });
        endVisual();
        refresh();
        chosenMeter(*signature);
        return {true, "Rebarred " + bars + " to " + meterText + ", for " + place->whose, false};
    }
    const auto bars = barsText(song.meter(), place->from, place->to);
    // Tracks with a meter of their own there keep it (decided 13 November 2026), and are named.
    std::string kept;
    for (const auto& track : song.tracks())
    {
        bool own = false;
        for (auto s = song.sectionAt(place->from);
             s < song.sections().size() && song.sectionStart(s) < place->to; ++s)
        {
            const auto* content = song.sections()[s]->content(track->id());
            own = own || (content != nullptr && content->meter);
        }
        if (own)
            kept += "; " + trackNameOf(song, track->id()) + " keeps its own " +
                    signatureText(song.meter(track->id()).signatureAt(place->from));
    }
    auto edited = song;
    if (!edited.setMeter(std::nullopt, place->from, place->to, *signature))
        return CommandResult::error("Can't rebar " + bars + " to " + meterText);
    document_.edit("Rebar " + bars + " to " + meterText, view().place(),
                   [&](core::Song& s) { s = edited; });
    endVisual();
    refresh();
    chosenMeter(*signature);
    return {true, "Rebarred " + bars + " to " + meterText + ", for the song" + kept, false};
}

void Workspace::chosenMeter(core::TimeSignature meter)
{
    // Offered from now on, unless it's built in.
    if (std::ranges::find(offeredMeters(), meter) == offeredMeters().end())
    {
        remembered_.typedMeter(meter);
        rememberedChanged();
    }
}

CommandResult Workspace::renameSection(std::string_view name)
{
    const auto first = name.find_first_not_of(" \t");
    const auto index = document_.song().sectionAt(view().cursor().tick);
    const auto old = document_.song().sections()[index]->name();
    if (first == std::string_view::npos)
    {
        // Asking for one, with its name to edit, as c on the strip does.
        openPrompt("section-rename " + old);
        return {true};
    }
    name = name.substr(first, name.find_last_not_of(" \t") - first + 1);
    document_.edit("Rename " + old + " to " + std::string{name}, view().place(),
                   [&](core::Song& song) { song.renameSection(index, std::string{name}); });
    refresh();
    // As renamed, numbered if another section had the name.
    return {true, "Renamed " + old + " to " + document_.song().sections()[index]->name(), false};
}

bool Workspace::muteBars()
{
    // M on a range of time or a box of bars mutes what's in it (decided 8 December 2026): the
    // events starting in it on the tracks it covers, the chord objects starting there too
    // (decided 15 December 2026), and any ramp whose points it takes, as a whole, its points
    // being made from it. V and M mute whole tracks.
    auto target = view().target("visual", 0);
    if (!target)
    {
        return true; // refused, saying why
    }
    const auto& song = document_.song();
    struct Taken
    {
        core::EditTarget target;
        std::vector<std::size_t> events;
        std::vector<std::size_t> ramps;
        std::vector<std::size_t> chords;
    };
    std::vector<Taken> taken;
    bool allMuted = true;
    std::size_t count = 0;
    for (const auto& part : target->parts)
    {
        const auto events = core::targetEvents(song, part.target);
        const auto ramps = part.target.take ? std::span<const core::ControllerRamp>{}
                                            : song.ramps(part.target.track);
        Taken one{part.target, {}, {}, part.chords};
        for (const auto i : part.events)
        {
            const auto& event = (*events)[i];
            bool owned = false;
            for (std::size_t r = 0; r < ramps.size(); ++r)
                if (ramps[r].owns(event))
                {
                    owned = true;
                    if (std::ranges::find(one.ramps, r) == one.ramps.end())
                    {
                        one.ramps.push_back(r);
                        allMuted = allMuted && ramps[r].muted;
                    }
                }
            if (!owned)
            {
                one.events.push_back(i);
                allMuted = allMuted && event.muted;
            }
        }
        const auto chords = song.chordObjects(part.target.track);
        for (const auto c : one.chords)
            allMuted = allMuted && chords[c].muted;
        count += one.events.size() + one.ramps.size() + one.chords.size();
        if (!one.events.empty() || !one.ramps.empty() || !one.chords.empty())
            taken.push_back(std::move(one));
    }
    if (count == 0)
    {
        refuse("Nothing to mute in " + target->what, MessageKind::Information);
        return true;
    }
    const bool mute = !allMuted;
    endVisual();
    document_.edit(std::string{mute ? "Mute " : "Unmute "} + target->what, view().place(),
                   [&](core::Song& edited)
                   {
                       for (const auto& one : taken)
                       {
                           core::updateTargetEvents(edited, one.target,
                                                    [&](core::EventList& list)
                                                    {
                                                        for (const auto i : one.events)
                                                            list.setMuted(i, mute);
                                                    });
                           for (const auto r : one.ramps)
                           {
                               auto ramp = edited.ramps(one.target.track)[r];
                               ramp.muted = mute;
                               edited.replaceRamp(one.target.track, r, ramp);
                           }
                           for (const auto c : one.chords)
                           {
                               auto object = edited.chordObjects(one.target.track)[c];
                               object.muted = mute;
                               edited.replaceChordObject(one.target.track, c, object);
                           }
                       }
                   });
    refresh();
    return true;
}

bool Workspace::toggleTracks(TrackField field)
{
    if (selection_ && selection_->kind == SelectionKind::Range)
    {
        refuse("v selects time across every track: V or Ctrl-v selects tracks");
        return true;
    }
    const auto block = trackBlock();
    const auto cursor = view().cursor().track;
    if (!block || !cursor)
    {
        refuse("Select a track to change");
        return true;
    }
    const auto& song = document_.song();
    std::vector<core::TrackId> ids;
    for (std::size_t i = 0; i < block->second; ++i)
    {
        ids.push_back(song.tracks()[block->first + i]->id());
    }
    const bool on = !trackButtonOn(field, *song.track(*cursor));
    if (on && field == TrackField::Percussion)
    {
        for (const auto id : ids)
        {
            if (const auto why = percussionRefusal(song, id, "making it percussion"))
            {
                refuse(*why);
                return true;
            }
        }
    }
    const auto names = trackNames(song, ids);
    const std::string_view what = field == TrackField::Mute   ? "mute"
                                  : field == TrackField::Solo ? "solo"
                                  : field == TrackField::Arm  ? "arm"
                                                              : "percussion";
    document_.edit("Toggle " + std::string{what}, view().place(),
                   [&](core::Song& edited)
                   {
                       for (const auto id : ids)
                       {
                           edited.updateTrack(
                               id, [&](core::Track& track)
                               { setTrackField(track, field, on ? "on" : "off", edited.ppqn()); });
                       }
                   });
    endVisual();
    refresh();
    if (field == TrackField::Arm)
    {
        const auto said = armedMessage(document_.song(), ids, on);
        setMessage(said.text, said.warning ? MessageKind::Warning : MessageKind::Information);
    }
    else if (field == TrackField::Percussion)
    {
        setMessage(percussionMessage(names, on), MessageKind::Information);
    }
    else
    {
        setMessage(std::string{field == TrackField::Mute ? "Mute " : "Solo "} +
                       (on ? "on: " : "off: ") + names,
                   MessageKind::Information);
    }
    return true;
}

CommandResult Workspace::addTracks(bool before, int count, std::string_view name)
{
    // Named Track and the next number, on the lowest channel no track uses (1 when all are),
    // playing to the cursor's track's port, as a new part usually goes to the same instrument
    // (decided 13 November 2026).
    const auto& song = document_.song();
    const auto tracks = song.tracks();
    const auto cursor = view().cursor();
    const core::Track* here = cursor.track ? song.track(*cursor.track) : nullptr;
    std::size_t at = tracks.size();
    if (here != nullptr)
    {
        at = static_cast<std::size_t>(
            std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == here->id(); }) -
            tracks.begin());
        at += before ? 0 : 1;
    }
    const auto n = static_cast<std::size_t>(std::max(count, 1));
    const auto first = name.find_first_not_of(" \t");
    const auto given =
        first == std::string_view::npos
            ? std::string{}
            : std::string{name.substr(first, name.find_last_not_of(" \t") - first + 1)};
    int number = 0;
    std::array<bool, 17> used{};
    for (const auto& track : tracks)
    {
        if (track->name.starts_with("Track "))
        {
            int value = 0;
            const auto digits = std::string_view{track->name}.substr(6);
            if (const auto [end, error] =
                    std::from_chars(digits.data(), digits.data() + digits.size(), value);
                error == std::errc{} && end == digits.data() + digits.size())
            {
                number = std::max(number, value);
            }
        }
        if (track->channel >= 1 && track->channel <= 16)
        {
            used[static_cast<std::size_t>(track->channel)] = true;
        }
    }
    std::vector<std::string> names;
    for (std::size_t i = 0; i < n; ++i)
    {
        names.push_back(!given.empty() && n == 1 ? given : "Track " + std::to_string(++number));
    }
    std::vector<core::TrackId> added;
    document_.edit(n == 1 ? "Add " + names.front() : "Add " + std::to_string(n) + " tracks",
                   view().place(),
                   [&](core::Song& edited)
                   {
                       for (std::size_t i = 0; i < n; ++i)
                       {
                           const auto id = edited.addTrack(at + i, names[i]);
                           int channel = 1;
                           for (int c = 1; c <= 16; ++c)
                           {
                               if (!used[static_cast<std::size_t>(c)])
                               {
                                   channel = c;
                                   used[static_cast<std::size_t>(c)] = true;
                                   break;
                               }
                           }
                           edited.updateTrack(id,
                                              [&](core::Track& track)
                                              {
                                                  track.channel = channel;
                                                  track.port = here ? here->port : std::string{};
                                              });
                           added.push_back(id);
                       }
                   });
    endVisual();
    refresh();
    view().setCursor({added.front(), cursor.tick, cursor.pitch});
    const auto hereId = here == nullptr ? core::TrackId{} : here->id();
    const auto where = here == nullptr ? std::string{}
                                       : (before ? " before " : " after ") +
                                             trackNames(document_.song(), std::span{&hereId, 1});
    if (n == 1 && given.empty())
    {
        // Asking for its name, with this one to keep or type over, as a new section does.
        openPrompt("track-rename " + names.front());
        return {true};
    }
    return {true, "Added " + (n == 1 ? names.front() : std::to_string(n) + " tracks") + where,
            false};
}

CommandResult Workspace::deleteTracks()
{
    // The selected tracks, from V or Ctrl-v; a v range, across every track, chooses none.
    const auto& song = document_.song();
    const auto cursor = view().cursor();
    if (!cursor.track)
    {
        return CommandResult::error("No track to delete");
    }
    std::vector<core::TrackId> ids{*cursor.track};
    if (selection_)
    {
        if (where() == Where::Tracks && selection_->kind == SelectionKind::Range)
        {
            return CommandResult::error(
                "v selects time across every track: V or Ctrl-v selects tracks to delete");
        }
        if (const auto block = trackBlock())
        {
            ids.clear();
            for (std::size_t i = 0; i < block->second; ++i)
            {
                ids.push_back(song.tracks()[block->first + i]->id());
            }
        }
    }
    const auto tracks = song.tracks();
    const auto first = static_cast<std::size_t>(
        std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == ids.front(); }) -
        tracks.begin());
    const auto names = trackNames(song, ids);
    EventRegister taken;
    for (const auto id : ids)
    {
        taken.wholeTracks.push_back(*song.copyTrack(id));
    }
    document_.edit("Delete " + names, view().place(),
                   [&](core::Song& edited)
                   {
                       for (const auto id : ids)
                       {
                           edited.removeTrack(id);
                       }
                   });
    registers_.unnamed() = std::move(taken);
    registers_.took(Taken::Delete);
    endVisual();
    refresh();
    // The track after them, or the last.
    const auto left = document_.song().tracks();
    if (!left.empty())
    {
        view().setCursor({left[std::min(first, left.size() - 1)]->id(), cursor.tick, cursor.pitch});
    }
    return {true, "Deleted " + names, false};
}

std::optional<std::vector<core::TrackId>> Workspace::chosenTracks(std::string_view verb)
{
    // The cursor's track, or those V or Ctrl-v selected; a v range, across every track,
    // chooses none.
    const auto& song = document_.song();
    const auto cursor = view().cursor();
    if (!cursor.track)
    {
        refuse("No track to " + std::string{verb});
        return std::nullopt;
    }
    std::vector<core::TrackId> ids{*cursor.track};
    if (selection_)
    {
        if (where() == Where::Tracks && selection_->kind == SelectionKind::Range)
        {
            refuse("v selects time across every track: V or Ctrl-v selects tracks to " +
                   std::string{verb});
            return std::nullopt;
        }
        if (const auto block = trackBlock())
        {
            ids.clear();
            for (std::size_t i = 0; i < block->second; ++i)
            {
                ids.push_back(song.tracks()[block->first + i]->id());
            }
        }
    }
    return ids;
}

CommandResult Workspace::yankTracks(bool duplicate, int count)
{
    // Whole tracks, settings and all, into the register to put as new tracks, from any view
    // with tracks (decided 16 November 2026), as V and y do in the Tracks view; or duplicated
    // just after, the register left as it was.
    const auto ids = chosenTracks(duplicate ? "duplicate" : "yank");
    if (!ids)
    {
        return {true};
    }
    const auto& song = document_.song();
    std::vector<core::TrackCopy> copies;
    for (const auto id : *ids)
    {
        copies.push_back(*song.copyTrack(id));
    }
    const auto names = trackNames(song, *ids);
    endVisual();
    if (duplicate)
    {
        // After the last of them, the cursor on the first copy.
        view().setCursor({ids->back(), view().cursor().tick, view().cursor().pitch});
        return putTracks(copies, false, count);
    }
    EventRegister taken;
    taken.wholeTracks = std::move(copies);
    registers_.unnamed() = std::move(taken);
    registers_.took(Taken::Yank);
    return {false, "Yanked " + names + (ids->size() == 1 ? ", the whole track" : ", whole tracks"),
            false};
}

CommandResult Workspace::putTracks(std::vector<core::TrackCopy> copies, bool before, int count,
                                   std::string title)
{
    if (copies.empty())
    {
        return CommandResult::error("No whole tracks yanked: , t y yanks this one");
    }
    auto& song = document_.song();
    for (const auto& copy : copies)
    {
        if (!song.canInsertTrack(copy))
        {
            return CommandResult::error("The copied tracks were taken at another PPQN");
        }
    }
    const auto cursor = view().cursor();
    const auto tracks = song.tracks();
    std::size_t at = 0;
    if (cursor.track)
    {
        at = static_cast<std::size_t>(
            std::ranges::find_if(tracks, [&](const auto& t) { return t->id() == *cursor.track; }) -
            tracks.begin());
        at = before ? at : std::min(at + 1, tracks.size());
    }
    endVisual();
    std::optional<core::TrackId> first;
    std::size_t made = 0;
    const auto sections = song.sections().size();
    if (title.empty())
        title = copies.size() == 1 ? "Put a whole track" : "Put whole tracks";
    document_.edit(title, view().place(),
                   [&](core::Song& edited)
                   {
                       for (int n = 0; n < std::max(count, 1); ++n)
                       {
                           for (const auto& copy : copies)
                           {
                               const auto id = edited.insertTrack(at++, copy);
                               if (!first)
                               {
                                   first = id;
                               }
                               ++made;
                           }
                       }
                   });
    refresh();
    if (first)
    {
        view().setCursor({*first, cursor.tick, cursor.pitch});
    }
    return {true,
            "Put " + std::to_string(made) + (made == 1 ? " whole track" : " whole tracks") +
                sectionsAddedText(document_.song(), sections),
            false};
}

CommandResult Workspace::disarmTracks()
{
    // Every armed track at once, from wherever the cursor is (decided 16 November 2026).
    std::vector<core::TrackId> armed;
    for (const auto& track : document_.song().tracks())
    {
        if (track->arm)
        {
            armed.push_back(track->id());
        }
    }
    if (armed.empty())
    {
        return {false, "No track is armed", false};
    }
    const auto names = trackNames(document_.song(), armed);
    document_.edit("Disarm " + names, view().place(),
                   [&](core::Song& song)
                   {
                       for (const auto id : armed)
                       {
                           song.updateTrack(id, [](core::Track& track) { track.arm = false; });
                       }
                   });
    refresh();
    return {true, "Disarmed " + names, false};
}

CommandResult Workspace::renameTrack(std::string_view name)
{
    const auto id = view().cursor().track;
    if (!id)
    {
        return CommandResult::error("No track to rename");
    }
    const auto old = document_.song().track(*id)->name;
    const auto first = name.find_first_not_of(" \t");
    if (first == std::string_view::npos)
    {
        // Asking for one, with its name to edit, as :section-rename does.
        openPrompt("track-rename " + old);
        return {true};
    }
    const std::string text{name.substr(first, name.find_last_not_of(" \t") - first + 1)};
    if (text == old)
    {
        return {true}; // kept, as Enter on a new track's name does, so adding is one undo step
    }
    std::optional<std::string> error;
    auto edited = document_.song();
    edited.updateTrack(*id, [&](core::Track& track)
                       { error = setTrackField(track, TrackField::Name, text, edited.ppqn()); });
    if (error)
    {
        return CommandResult::error(*error);
    }
    document_.edit("Rename " + old + " to " + text, view().place(),
                   [&](core::Song& song) { song = edited; });
    refresh();
    return {true, "Renamed " + (old.empty() ? std::string{"the track"} : old) + " to " + text,
            false};
}

void Workspace::openPrompt(std::string line)
{
    prompt_.answer = {};
    mode_ = Mode::CommandLine;
    prompt_.line.open(decodeUtf8(line));
}

void Workspace::ask(std::string question, std::function<void()> yes, std::function<void()> no,
                    std::function<void()> stop)
{
    auto text = std::move(question) + (stop ? " (y/n, Escape stops)" : " (y/n)");
    setMessage(text, MessageKind::Warning);
    question_ = Question{std::move(yes), std::move(no), std::move(stop), std::move(text)};
}

void Workspace::playFrom(core::Tick tick)
{
    if (player_ == nullptr)
    {
        refuse("Nothing to play to", MessageKind::Warning);
        return;
    }
    if (recording_.pending())
    {
        refuse("Recording: Space stops it first");
        return;
    }
    player_->setMarker(tick);
    if (!player_->play(document_.song()))
    {
        refuse("The engine is busy and didn't take that: try again", MessageKind::Warning);
        return;
    }
    following_ = true;
    showPlayhead();
}

void Workspace::setRemembered(Remembered remembered, std::function<void(const Remembered&)> changed)
{
    remembered_ = std::move(remembered);
    rememberedChanged_ = std::move(changed);
}

void Workspace::rememberedChanged()
{
    if (rememberedChanged_)
    {
        rememberedChanged_(remembered_);
    }
}

} // namespace modal::ui
