// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/chord_finding.hpp>
#include <modal/core/chord_object.hpp>
#include <modal/core/document.hpp>
#include <modal/core/freeze.hpp>
#include <modal/core/merge.hpp>
#include <modal/core/phrase.hpp>
#include <modal/core/player.hpp>
#include <modal/core/recording_session.hpp>
#include <modal/core/tempo_shaping.hpp>
#include <modal/core/transforms.hpp>
#include <modal/ui/arrange_view.hpp>
#include <modal/ui/bar.hpp>
#include <modal/ui/command_line.hpp>
#include <modal/ui/commands.hpp>
#include <modal/ui/drum_maps.hpp>
#include <modal/ui/event_list_view.hpp>
#include <modal/ui/event_register.hpp>
#include <modal/ui/frame.hpp>
#include <modal/ui/key.hpp>
#include <modal/ui/keymap.hpp>
#include <modal/ui/layout.hpp>
#include <modal/ui/list_chooser.hpp>
#include <modal/ui/palette.hpp>
#include <modal/ui/piano_roll_panes.hpp>
#include <modal/ui/piano_roll_view.hpp>
#include <modal/ui/ports_view.hpp>
#include <modal/ui/registers.hpp>
#include <modal/ui/remembered.hpp>
#include <modal/ui/settings_draft.hpp>
#include <modal/ui/tempo_thinning.hpp>
#include <modal/ui/tick_list.hpp>
#include <modal/ui/tracks_view.hpp>
#include <modal/ui/view.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <random>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace modal::ui
{

class Settings;
class FileHost;
struct OpenSong;
struct OpenSongList;

// Whether a command is an operator, waiting for a range or object: d, y, > and the others.
bool isOperator(std::string_view command);

// A transform's settings, each asked for in turn (decided November 2026): its name, as NAME=VALUE
// at the : prompt (none for the amount, which comes first there), the question, the default
// Enter takes, how it's written, dimmed after the answer, and the values Tab offers, note
// lengths too where it takes one.
struct TransformSetting
{
    std::string_view name;
    std::string_view question;
    std::string_view answer;
    std::string_view form = {};
    std::vector<std::string_view> values = {};
    bool lengths = false;
    bool tracks = false;   // the tracks' names, offered too
    bool controls = false; // continuous streams present in the range
    // Its field's heading in the settings panel; and whether it says what the transform acts
    // on (a controller, a track), which is taken from where it's used rather than remembered
    // (decided 4 December 2026).
    std::string_view heading = {};
    bool target = false;
    // The numbers it takes, which stepping in the panel stays within; typed ones outside are
    // refused by the transform, saying so.
    int least = std::numeric_limits<int>::min();
    int most = std::numeric_limits<int>::max();
    // Whether the panel shows its values as a list beside the other fields, the choice there
    // deciding what they take, as Remap's type does (decided 4 December 2026); and whether its
    // value is remembered for next time: not where it belongs to the part it's used on, as
    // Split's note, or where each use starts afresh, as a voicing from the notes as played.
    bool listed = false;
    bool remembered = true;
    // Set aside while another setting has a value, as the voicing's Inversion while Leading
    // chooses each chord's (decided 14 December 2026): `asideWhen` as NAME=VALUE, the panel
    // showing `asideText` dimmed in its place, Tab passing it by and the transform not told it.
    std::string_view asideWhen = {};
    std::string_view asideText = {};
    // Whether the : prompt asks for it where it isn't given; else it takes its answer, as the
    // voicing's Leading, so `:voice 1 shape=drop-2` still voices at once (decided 14 December
    // 2026). The settings panel shows it either way.
    bool prompted = true;
};

std::span<const TransformSetting> transformSettings(std::string_view command);

// Whether a setting is set aside by the answers given, as asideWhen says.
bool settingSetAside(const TransformSetting& setting,
                     std::span<const std::pair<std::string, std::string>> answers);

// How the transform menu's quantise was answered: a grid (or each track's own), how far, the
// swing, what's moved and the pedalling.
struct Quantizing
{
    std::optional<core::NoteFraction> grid = std::nullopt;
    int swing = 50;
    core::QuantizeHow::Move move = core::QuantizeHow::Move::Starts;
    int strength = 100;
    // Whether the pedalling moves with its notes, where they have any: follow or stay, or
    // asked.
    std::optional<bool> pedals = std::nullopt;
};

// The window's contents: the views of the song, one shown at a time, with what they share
// (decided for milestone 5). The workspace handles keys through the keymap, with counts and
// pending operators, runs the commands every view has (the : prompt, playing, undo, :port)
// and hands the rest to the view shown; it draws that view, then the status line, or the :
// prompt, at the bottom.
class Workspace final : private ViewHost
{
public:
    // Every command the workspace and its views run.
    static std::span<const CommandInfo> commands();

    // The keymap of the built-in modalrc alone, whose bindings run the workspace's commands
    // and the window's (see windowCommands).
    static Keymap defaultKeymap();

    // One definition for each transform (decided November 2026, after a code review): its
    // command; how it asks, for nothing, a key and the rest, its settings in turn or one
    // thing (the question's start, {} for what it takes, examples when it has no default, and
    // the default, {first} for the range's first note and {search} for the search's query);
    // and the function that does it.
    struct TransformSpec
    {
        enum class Asks : std::uint8_t
        {
            Nothing,
            Once,
            InTurn,
            Key,
        };
        using Apply = bool (Workspace::*)(std::string_view name, const OperatorTarget& target,
                                          const std::string& text);

        std::string_view name;
        std::string_view aliases;
        std::string_view usage;
        std::string_view description;
        Asks asks = Asks::Once;
        std::string_view label = {};
        std::string_view examples = {};
        std::string_view answer = {};
        std::vector<TransformSetting> settings = {};
        Apply apply = nullptr;
        // What its first word is at the : prompt, where it has no settings, for completing it.
        Choices first = Choices::None;
    };
    static std::span<const TransformSpec> transformSpecs();
    static const TransformSpec* findTransform(std::string_view name);

    // Shows the document's song, in the event list from track 1 (or the conductor's list, if
    // there are no tracks), until another view is shown. Gives the registry what runs the commands,
    // which keys then run through it with the registry's others, such as the window's. The registry
    // and the document outlive the workspace, which can't be copied or moved, since the registry
    // runs its commands on it.
    Workspace(CommandRegistry& registry, core::Document& document, Keymap keymap = defaultKeymap(),
              std::int64_t timeout = kDefaultTimeout);
    Workspace(const Workspace&) = delete;
    Workspace& operator=(const Workspace&) = delete;
    ~Workspace() override;

    EventListView& eventList() { return *eventList_; }
    const EventListView& eventList() const { return *eventList_; }
    ArrangeView& arrangement() { return *arrange_; }
    const ArrangeView& arrangement() const { return *arrange_; }
    // Cancels any draft open in a view, as closing the window does first.
    void cancelDrafts();
    // The piano roll of the pane with the focus.
    PianoRollView& pianoRoll() { return pianoRolls_->focused(); }
    const PianoRollView& pianoRoll() const { return pianoRolls_->focused(); }
    PianoRollPanes& pianoRolls() { return *pianoRolls_; }
    // The take chooser open, if one is.
    const TakeChoice* takeChooser() const { return takeChoice_ ? &*takeChoice_ : nullptr; }

    core::RecordingSession& recordingSession() { return recording_; }
    const core::RecordingSession& recordingSession() const { return recording_; }
    const core::Song& playbackSong() const { return document_.playbackSong(); }

    TracksView& tracks() { return *tracks_; }
    const TracksView& tracks() const { return *tracks_; }
    PortsView& portsView() { return *ports_; }
    const PortsView& portsView() const { return *ports_; }

    // Shows a view, its cursor where the cursor was in the view shown before, which Backspace
    // goes back to (decided for milestone 5).
    void show(ViewKind kind) override;
    void open(ViewKind kind) override;
    void openTake(core::EditTarget take) override;
    ViewKind shown() const;

    // Fits the views to the window, scrolling if the cursor would be out of view.
    void resize(int width, int height, CellSize cell);

    // Handles a key pressed at a time in milliseconds, through the keymap, returning whether
    // what's shown changed.
    bool handle(const Key& key, std::int64_t now);

    // When wake should next be called, for keys waiting on a timeout, or for the next frame
    // while playing; and the call, which returns whether what's shown changed.
    std::optional<std::int64_t> deadline() const;
    bool wake(std::int64_t now);

    // MIDI input has arrived, as another thread says: takes what the engine has passed back,
    // and again shortly after, for what it hadn't yet. Returns whether what's shown changed.
    bool inputWoken(std::int64_t now);

    // How long after input arrives to take it again, by when the engine will have passed back
    // anything it hadn't yet.
    static constexpr std::int64_t kInputSettle = 10; // milliseconds

    // How often to draw a frame while playing, in milliseconds; the display's refresh rate
    // may hold it back further.
    static constexpr std::int64_t kFrameInterval = 8;

    Frame frame() const;

    void setOpenSongs(std::function<OpenSongList()> songs);
    void setShowTabline(std::string_view value);

    // Runs a command through the registry with a count (0 for none), as a key bound to it
    // does, showing any message it gives.
    CommandResult run(std::string_view command, int count);

    // Shows the document's song as it is now, keeping the cursor's place; or a song new to
    // the document, opened or new, from its start.
    void refresh();
    void showSong();
    // The active song's views and places, taken away while another song is shown, and given
    // back on returning to it (decided 20 November 2026): the view shown, each view's place,
    // the views gone back through, '', gv and the play-from marker. Opaque to its keeper.
    std::shared_ptr<void> leaveSong();
    void returnToSong(std::shared_ptr<void> place);

    // The player the transport commands play the song with, or none, when they do nothing.
    // It must outlive the workspace.
    void setPlayer(core::Player* player);

    // Whether the play-from marker stays put when playback stops (the rewind setting), and the
    // cursor stays where it was; otherwise the play-from marker moves to where playback stops, and
    // the cursor follows the playhead there.
    void setRewind(bool rewind);
    void setThru(bool on);
    void setQuantizeMarks(bool marks) { quantizeMarks_ = marks; }
    void setOwnMeter(bool tint) { ownMeter_ = tint; }
    void setNoteNames(bool names) { noteNames_ = names; }
    void setScaleRows(bool rows) { scaleRows_ = rows; }
    // Whether the piano roll shows tracks' ghosts (ghosts).
    void setGhosts(bool shown) { ghosts_ = shown; }
    void setSustainShown(bool tails, bool tint)
    {
        sustainTails_ = tails;
        sustainTint_ = tint;
    }
    // Whether a note in the piano roll is heard as the cursor lands on it, and as one is added
    // or moved to a new pitch (the audition setting, decided 12 November 2026).
    void setAudition(bool on) { audition_ = on; }
    bool audition() const { return audition_; }

    // How far ~ moves notes at most, either way: in time (humanizetime) and in velocity
    // (humanizevel).
    void setHumanize(std::chrono::milliseconds time, int velocity)
    {
        humanizeTime_ = time;
        humanizeVelocity_ = velocity;
    }
    bool rewind() const { return rewind_; }
    // The modalrc's own scales, beside the built-in ones, for keys.
    void setScales(std::vector<core::Scale> scales) { userScales_ = std::move(scales); }
    std::vector<core::Scale> scales() const override;

    // The modalrc's own names for chords.
    void setOwnChords(std::vector<core::OwnChord> chords) { ownChords_ = std::move(chords); }
    core::OwnChords ownChords() const override { return ownChords_; }
    const core::Key* guessedKey(const core::Song& song, core::Tick tick) const override
    {
        return sectionKeys_.at(song, tick);
    }
    // How long before a change the pedalling tools lift the pedal, and after it press it.
    void setPedalTiming(std::chrono::milliseconds lift, std::chrono::milliseconds press)
    {
        pedalLift_ = lift;
        pedalPress_ = press;
    }
    // Settings the views and the chord tools ask for: kept here, so that a view made later, as
    // each song's are, has them too.
    void setChordWindow(std::chrono::milliseconds window) { chordWindow_ = window; }
    std::chrono::milliseconds chordWindow() const override { return chordWindow_; }
    void setNudge(std::chrono::milliseconds nudge) { nudge_ = nudge; }
    std::chrono::milliseconds nudge() const override { return nudge_; }
    void setGridAdvance(bool grid) { gridAdvance_ = grid; }
    bool gridAdvance() const override { return gridAdvance_; }
    void setGhostDrums(int most) { ghostDrums_ = most; }
    int ghostDrums() const override { return ghostDrums_; }
    // Shows or hides the chord-name lane (chordnames).
    void setChordNames(bool shown);
    // How velocity changes keep within their limits: the velclip and velfloor settings.
    void setVelocityLimits(core::VelocityLimits limits) { velocityLimits_ = limits; }
    // Whether q moves the pedalling with its notes, keeps it where it is, or asks (the
    // quantizepedal setting, decided November 2026); the menu's quantise always asks.
    enum class QuantizePedal
    {
        Follow,
        Keep,
        Ask,
    };
    void setQuantizePedal(QuantizePedal pedal) { quantizePedal_ = pedal; }

    // What a port name given to :port refers to: the output port's full name, or else the
    // ports it could be when several match equally well (none when none match); and every
    // output port there is. An empty name only lists them.
    struct PortLookup
    {
        std::optional<std::string> port;
        std::vector<std::string> candidates;
        std::vector<std::string> ports;
    };
    using PortFinder = std::function<PortLookup(std::string_view name)>;
    void setPortFinder(PortFinder finder) { portFinder_ = std::move(finder); }
    void setInputPorts(std::function<std::vector<std::string>()> ports)
    {
        inputPorts_ = std::move(ports);
    }

    // This machine's MIDI ports, for the Ports view: the table as it is, putting a changed one
    // into use, and looking for the ports there are now.
    struct PortControl
    {
        std::function<const PortTable*()> table;
        std::function<void(const PortTable&)> change;
        std::function<void()> look;
    };
    void setPortControl(PortControl control) { portControl_ = std::move(control); }

    // Where completion at the : prompt finds the choices of a kind of argument, from the word
    // typed so far (the workspace has those of commands, sections, roles, meters, lengths,
    // ports and files; the program the settings'), and the choices it shows, while there are
    // several, with the one chosen, and for a relative file the folder it's in ("In ...").
    using ChoiceSource = std::function<std::vector<std::string>(std::string_view word)>;
    void setChoices(Choices kind, ChoiceSource source);
    std::vector<std::string> choices(Choices kind, std::string_view word) const;
    // The folders files are completed from: the config directory, for write-config and source,
    // and the home folder, ~, which a new song's files are in (songs' files being in the
    // song's folder: see songFolder).
    void setFolders(std::optional<std::filesystem::path> config,
                    std::optional<std::filesystem::path> home);
    void setFileHost(FileHost* host) { fileHost_ = host; }
    void setStateFolder(std::optional<std::filesystem::path> state)
    {
        stateFolder_ = std::move(state);
    }
    // A song file opened or saved, for the recent list, in place of an imported file it was
    // made from, if any.
    // The title is the song's, the shown song's if not given.
    void songUsed(const std::filesystem::path& file,
                  const std::optional<std::filesystem::path>& replacing = std::nullopt,
                  const std::optional<std::string>& title = std::nullopt);

    // Which open song is shown, and that one has closed or been replaced, by the file
    // commands' ids, for the jump list.
    void songShown(std::uint64_t id) { songNumber_ = id; }
    void songClosed(std::uint64_t id);

    // Before a save replaces a song file: keeps a backup of it in the state folder, up to the
    // backups setting's number, returning why none could be made, or nothing.
    std::string backUp(const std::filesystem::path& file) const;

    // The songfolder setting's folder, if it's set (decided 20 November 2026).
    std::optional<std::filesystem::path> songsFolder() const;
    // The importch10asdrums setting, on without settings, as its default is.
    bool importCh10AsDrums() const;
    // Where a song's files are looked for: its own folder, or else the Songs folder or home.
    std::filesystem::path songsHere() const;

    enum class PickerKind
    {
        Song,
        Tracks, // to import tracks from into this song
        DrumMap,
        Config,
        Midi, // exporting a Standard MIDI File (decided 20 November 2026)
    };
    using PickedFile = std::function<void(std::optional<std::filesystem::path>)>;
    void pickFile(PickerKind kind, std::optional<std::filesystem::path> saveAs, PickedFile done,
                  bool confirmOverwrite = true);
    void chooseSong(std::vector<OpenSong> songs, std::size_t active,
                    std::function<void(std::size_t)> chosen);
    std::string takeDrumMapNotice() { return std::exchange(drumMapNotice_, {}); }
    struct Completions
    {
        std::vector<std::string> matches;
        std::optional<std::size_t> chosen;
        std::size_t scroll = 0;
        std::string heading;
    };
    std::optional<Completions> completions() const;

    // What runs a line entered at the : prompt, such as the program's command runner.
    using LineHandler = std::function<void(const std::string& line)>;
    void setLineHandler(LineHandler handler) { lineHandler_ = std::move(handler); }

    void setKeymap(Keymap keymap);

    // The settings, for the palette's ? to list with their values.
    core::NoteFraction timingUnit(core::NoteFraction grid) const override;
    void setSettings(const Settings* settings) { settings_ = settings; }

    // What's remembered between sessions, as read from the state directory, and what to call
    // when it changes, to write it there; and the clock it's kept by, seconds since 1970 (the
    // system's, unless a test sets one).
    void setRemembered(Remembered remembered, std::function<void(const Remembered&)> changed);
    const Remembered& remembered() const { return remembered_; }
    void setClock(std::function<std::int64_t()> clock) { clock_ = std::move(clock); }
    // The system clipboard, which "+ and "* name (decided 23 November 2026): the program gives
    // its own; without one, as in tests, the workspace keeps one of its own.
    struct Clipboard
    {
        std::function<void(const std::string&)> write;
        std::function<std::optional<std::string>()> read;
    };
    void setClipboard(Clipboard clipboard) { clipboard_ = std::move(clipboard); }
    void setTimeout(std::int64_t timeout) { keys_.setTimeout(timeout); }
    void setLeader(const Key& leader) { keys_.setLeader(leader); }

    // The hint menu (decided October 2026): after keys that start longer bindings, once
    // they've waited hintdelay, what can follow them, with each one's title. Off with hints off.
    void setHints(bool on, std::int64_t delay)
    {
        hintsOn_ = on;
        hintDelay_ = delay;
    }
    struct Hint
    {
        std::string keys;   // the next key, as typed
        std::string title;  // the binding's hint or command's title, or a group's title
        bool group = false; // it starts longer bindings, so leads to more hints
        friend bool operator==(const Hint&, const Hint&) = default;
    };
    // What the hint menu shows now, if it's showing.
    std::optional<std::vector<Hint>> hints() const;
    // A toggle's name and what it's set to now, for the hint menu, such as "Rewind: on"; none
    // for a command that isn't one, or a track's with no track to say of.
    std::optional<std::string> toggleTitle(std::string_view command) const;

    // The list of keys (, ?, decided October 2026): every binding that does something where the
    // cursor is, under the built-in modalrc's sections, over the view; its pages, if it needs
    // more than one, and whether it's showing.
    struct KeyGroup
    {
        std::string title;
        std::vector<Hint> keys;
    };
    std::vector<KeyGroup> keyList() const;
    bool showingKeys() const { return keysPage_.has_value(); }
    // The list laid out in pages of columns, each a run of lines: a group's title (continued,
    // when a group too long for a whole column goes on in the next), or a key and its title.
    struct KeyLine
    {
        const KeyGroup* group;
        const Hint* key; // or null for the group's title
        bool continued = false;
    };
    struct KeyColumn
    {
        std::vector<KeyLine> lines;
        int keys = 0;
        int width = 0;
    };
    std::vector<std::vector<KeyColumn>> keyPages(const std::vector<KeyGroup>& groups) const;

    // Where the cursor is, and whether a command does something there, so the hint menu
    // offers it.
    Where where() const;
    bool offered(std::string_view command) const;
    // An object not offered where the cursor is, saying where it is.
    bool refuseObject(std::string_view command);
    void sayWholeRows();

    // Normal; OperatorPending after d or y, waiting for a motion; or CommandLine at the :
    // prompt, or while a view takes typing, as when editing a field in place.
    Mode mode() const { return mode_; }
    const CommandLine& commandLine() const { return prompt_.line; }
    std::string pending() const; // the operator, count and keys typed so far
    // What a listing (:registers) shows, a name and what it is a line, until the next key.
    const std::vector<std::pair<std::string, std::string>>& listing() const { return listing_; }

    // What the unnamed register holds: an area's events, yanked or deleted; and those of its
    // first track alone.
    const EventRegister& registerArea() const { return registers_.unnamed(); }
    const std::vector<core::Event>& registerEvents() const;

    // Shows a message in the status line until the next key.
    std::optional<core::EventQuery> findQuery() const override { return finding_.query; }
    std::optional<core::EventQuery> searchQuery() const override { return searching_.query; }
    void searchWrapped(bool forward) override;
    std::optional<core::Tick> jumpTime() const override
    {
        return jumpTime_ >= 0 ? std::optional{jumpTime_} : std::nullopt;
    }

    // Report a registry command's outcome, independently of its message's severity.
    void report(const CommandResult& result);
    void setMessage(std::string message, MessageKind kind) override
    {
        message_ = std::move(message);
        messageKind_ = kind;
    }
    void refuse(std::string message, MessageKind kind = MessageKind::Warning) override
    {
        setMessage(std::move(message), kind);
        refused_ = true;
        macros_.failed = macros_.failed || macros_.depth > 0;
    }
    std::optional<std::string> eventEditRefusal(core::TrackId track) const override
    {
        return recording_.eventEditRefusal(track);
    }
    // Whether the last key's command was refused or given up, rather than done.
    bool refused() const { return refused_; }
    const std::string& message() const { return message_; }
    // Where the song's armed punch range is now, if one is armed.
    std::optional<core::ArmedSpan> punchSpan() const override;
    core::ArmedSpans armedRanges() const override;
    // The loop armed and on, where it is now: what Space plays.
    std::optional<core::ArmedSpan> loopSpan() const;
    MessageKind messageKind() const { return messageKind_; }

private:
    CommandResult drumMap();
    CommandResult togglePitchAlwaysShow();
    CommandResult drumMapFile(const CommandCall& call, bool save);
    CommandResult applyDrumMap(core::TrackId track, std::optional<core::DrumMap> map,
                               std::string title = {});
    std::filesystem::path drumMapFolder() const;
    void reloadDrumMaps(bool announce);
    std::string drumMapSummary(const core::DrumMap& map) const override;
    void chooseDrumMap() override { report(drumMap()); }
    bool drumMapChoiceKey(const Key& key);
    Region drumMapChoiceRegion() const;
    void reviewDrumMap(core::TrackId track, std::optional<SavedDrumMap> saved, bool saving = false);
    CommandResult loadDrumMap(core::TrackId track, const std::filesystem::path& file);
    CommandResult saveDrumMap(core::TrackId track, const std::filesystem::path& file,
                              bool overwrite);
    void saveDrumMapAs(core::TrackId track);
    CommandResult writeDrumMapCopy(const core::DrumMap& map, const std::filesystem::path& file);
    enum class DrumMapAction
    {
        Keep,
        UseSaved,
        ReplaceSaved,
        SaveAs
    };
    struct DrumMapChoice
    {
        enum class Stage
        {
            Maps,
            Copies,
            Review
        };
        core::TrackId track;
        std::optional<core::DrumMap> original = std::nullopt;
        std::vector<SavedDrumMap> offered{};
        std::optional<std::size_t> current = std::nullopt;
        ChoiceList list{std::vector<std::string>{}, 0, true};
        Stage stage = Stage::Maps;
        std::optional<SavedDrumMap> saved = std::nullopt;
        std::vector<DrumMapDifference> differences{};
        std::vector<DrumMapAction> actions{};
        std::size_t top = 0;
        bool saving = false;
    };
    std::optional<DrumMapChoice> drumMapChoice_;
    DrumMapLibrary drumMaps_;
    std::string drumMapNotice_;
    FileHost* fileHost_ = nullptr;
    std::uint64_t drumMapDialog_ = 0;
    CommandResult trackFreeze(std::string_view arguments);
    CommandResult applyFreeze(std::span<const core::TrackId> tracks, core::FreezePart part);
    using FreezePreparation = std::variant<std::vector<core::FrozenTrack>, std::string>;
    FreezePreparation prepareFreeze(std::span<const core::TrackId> tracks,
                                    core::FreezePart part) const;
    const std::array<std::optional<std::string>, 5>& freezeReasons() const;
    bool freezeChoiceKey(const Key& key);
    Region freezeChoiceRegion() const;
    struct FreezeChoice
    {
        std::vector<core::TrackId> tracks;
        std::size_t chosen = 0;
        // Preview invalidates with the song or transport, rather than transforming every
        // track again on each frame. Enter prepares the chosen operation afresh.
        mutable std::optional<std::uint64_t> version = std::nullopt;
        mutable bool bypass = false;
        mutable bool busy = false;
        mutable std::array<std::optional<std::string>, 5> reasons{};
    };
    std::optional<FreezeChoice> freezeChoice_;
    void startTyping() override { mode_ = Mode::CommandLine; }
    void openPrompt(std::string line) override;
    void askName(std::string label, std::string name,
                 std::function<void(const std::string&)> answer) override;
    void askValue(std::string label, std::string value,
                  std::function<void(const std::string&)> answer) override;
    void ask(std::string question, std::function<void()> yes, std::function<void()> no = {},
             std::function<void()> stop = {}) override;
    void playFrom(core::Tick tick) override;
    void togglePlayback() override { transport("play-toggle"); }
    void sendValue(core::TrackId track, const core::EventData& data) override;
    void endSelection() override { endVisual(); }
    std::optional<Selection> selection() const override { return selection_; }
    void moveSelection(core::Tick by, int pitches,
                       std::vector<Selection::NotePosition> notes) override;
    std::vector<std::string> recentLanes() const override;
    void usedLane(const std::string& lane) override;
    void setSelectionValues(std::pair<int, int> values, bool set = false) override
    {
        if (selection_)
        {
            selection_->values = values;
            selection_->valuesSet = selection_->valuesSet || set;
            selection_->movedNotes.reset();
        }
    }
    void keepSelectionNotes(std::vector<Selection::NotePosition> notes) override;
    void chosenMeter(core::TimeSignature meter) override;
    void stopTyping() override
    {
        mode_ = selection_ && where() == Where::TrackList ? Mode::Visual : Mode::Normal;
    }
    EventRegister& eventRegister() override { return registers_.unnamed(); }
    void took(Taken taken) override { registers_.took(taken); }
    const core::Player* player() const override { return player_; }
    std::vector<core::TrackId> movingTracks() const override;
    bool quantizeMarks() const override { return quantizeMarks_; }
    bool ownMeter() const override { return ownMeter_; }
    bool noteNames() const override { return noteNames_; }
    bool scaleRows() const override { return scaleRows_; }
    std::vector<core::TrackId> ghostsShown(core::TrackId track) const override;
    core::GhostPercussion ghostPercussionShown(core::TrackId track) const override;
    const core::Song* songBeforeDraft() const override
    {
        return settingsDraft_ ? &document_.underlying() : nullptr;
    }
    void showGhosts() override;
    bool sustainTails() const override { return sustainTails_; }
    bool sustainTint() const override { return sustainTint_; }
    bool chordNames() const override { return chordNames_; }
    std::span<const core::LaneChord> laneChords(core::TrackId id) const override;
    std::vector<std::string> outputPorts() const override
    {
        return portFinder_ ? portFinder_("").ports : std::vector<std::string>{};
    }

    std::vector<std::string> inputPorts() const override
    {
        return inputPorts_ ? inputPorts_() : std::vector<std::string>{};
    }
    const PortTable* portTable() const override
    {
        return portControl_.table ? portControl_.table() : nullptr;
    }
    void changePorts(const PortTable& table) override
    {
        if (portControl_.change)
            portControl_.change(table);
    }
    void auditionClick(bool downbeat) override;
    void auditionChord(core::TrackId track, std::span<const core::Note> notes,
                       core::Tick tick) override;
    // A song's click, as auditionClick plays the song's own: a draft's, before it's kept.
    void auditionClick(const core::Song& song, bool downbeat);
    void auditionNote(core::TrackId track, const core::Event& note) override;
    void lookForPorts() override
    {
        if (portControl_.look)
            portControl_.look();
    }

    View& view() const { return viewOf(shown_); }
    // The view of a kind, the piano roll's being the pane with the focus.
    View& viewOf(ViewKind kind) const;

    // Shows a view at the cursor, remembering the one before for Backspace, or not when going
    // back; and lays it out in the window.
    void switchTo(ViewKind kind, bool remember, bool fresh = false);
    void layOut();

    bool runAll(const std::vector<Action>& actions);

    // Takes the MIDI input waiting, reporting any lost; returns whether what's shown changed.
    bool takeInput();

    // Runs a command the workspace has itself, returning whether what's shown changed, or
    // nothing if it isn't one; or a view's command, through the view shown.
    std::optional<bool> runShared(std::string_view command, int count);
    // Its parts, each returning nothing for a command that isn't its own.
    std::optional<bool> runEditCommand(std::string_view command, int count);
    std::optional<bool> runTransportCommand(std::string_view command);
    std::optional<bool> runTrackCommand(std::string_view command, int count);
    std::optional<bool> runToggleCommand(std::string_view command);
    std::optional<bool> runShowCommand(std::string_view command, int count);
    bool runViewCommand(std::string_view command, int count);
    // Says where a command does something, for one run where it does nothing.
    bool sayWhereFor(std::string_view command);
    bool fromKeys_ = false;      // running commands typed as keys, not from the command line
    std::vector<Key> typedKeys_; // and the keys, as the bindings have them
    std::optional<bool> runCommandLine(std::string_view command);
    // The system clipboard's text put into the line or field being typed in, and the whole of
    // that line or field copied to it.
    bool pasteIntoLine();
    bool copyLine();
    // What follows the prompt's line once something's typed or pasted into it, given whether
    // completion's matches were showing.
    void lineTyped(bool listed);

    // The keymap in operator-pending mode: the Normal mode's motions, the operator's own keys
    // again for the cursor's place (dd), and Escape, unless omap binds those keys. Made when
    // first needed and kept until the keymap changes.
    const Keymap& operatorKeymap() const;
    // The keymaps for where the cursor is: of keys bound to several commands, the one doing
    // something here (see Keymap::resolved); kept until the place or the keymap changes.
    const Keymap& keymapHere() const;
    const Keymap& operatorKeymapHere() const;
    mutable std::optional<Where> resolvedFor_;
    mutable std::optional<Where> operatorResolvedFor_;
    mutable Keymap keymapHere_;
    mutable Keymap operatorKeymapHere_;

    // Runs a motion or the operator's own key after an operator, then the operator.
    bool runOperator(std::string_view command, int count);
    // das and yas away from the section strip: the cursor's section and as many after it as
    // the count says less one, taken out of the song or yanked, as x and Y do on the strip.
    bool operateOnSections(std::string_view op, int count);
    // The operators other than d and y, over what a range or object takes in the view shown,
    // by an amount (semitones, grid steps) the count before the operator gives (decided for
    // milestone 6); and changing the events each track's part of it takes, as one undo step,
    // or saying why it can't be.
    bool transform(std::string_view op, int amount, std::string_view motion, int count);
    // Quantises the notes' starts, and the pedals with them if asked.
    bool quantize(const OperatorTarget& target, bool pedals, const Quantizing& how = {});
    using Answers = std::vector<std::pair<std::string, std::string>>;
    bool quantizeAsked(std::string_view name, const OperatorTarget& target,
                       const std::string& text);
    bool cleanControlsAsked(std::string_view name, const OperatorTarget& target,
                            const std::string& text);
    bool shapeControlsAsked(std::string_view name, const OperatorTarget& target,
                            const std::string& text);
    bool thinAsked(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool splitAsked(std::string_view name, const OperatorTarget& target, const std::string& given);
    bool remapAsked(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyKeyLine(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyInvert(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyStretch(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyLength(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyFilter(std::string_view name, const OperatorTarget& target, const std::string& text);
    // Polyrhythms, which fill a stretch of one track's time, empty or not (workspace_polyrhythm
    // .cpp): the target for a range; one from the transform menu made that; the menu's for an
    // empty range; and whether anything of the track shown starts in a time.
    static constexpr std::string_view kPolyrhythm = "transform-polyrhythm";
    bool applyPolyrhythm(std::string_view name, const OperatorTarget& target,
                         const std::string& text);
    std::optional<OperatorTarget> timeTarget(std::string_view motion, int count);
    std::optional<OperatorTarget> toFill(const OperatorTarget& target);
    OperatorTarget emptyTarget() const;
    bool nothingIn(std::pair<core::Tick, core::Tick> time) const;
    // Whether a transform was refused, its range having no notes for it.
    bool refusedEmpty(std::string_view op, const OperatorTarget& target);
    // Filter's settings panel, or what . repeats of it (see workspace_filter.cpp).
    void openFilter(const OperatorTarget& target);
    bool prepareLaneTimingTarget(std::string_view command, OperatorTarget& target);
    bool applyRetrograde(std::string_view name, const OperatorTarget& target,
                         const std::string& text);
    bool applyTranspose(std::string_view name, const OperatorTarget& target,
                        const std::string& text);
    // A number of semitones, or degrees, up or down, as typed: 7, +12, -3.
    static std::optional<int> semitones(std::string_view text);
    // Transposes a target's notes and chord objects, and the keys there with them: where that's
    // in doubt asking, or only saying they were left, as the quick operators do (agreed 10
    // December 2026, the operators 15 December 2026).
    enum class KeysToo : std::uint8_t
    {
        Ask,
        Say,
        Yes,
        No,
    };
    bool transposeBy(const OperatorTarget& target, int semitones, KeysToo keys);
    // What changing a target's notes would do to the song's keys in its range, for
    // changeWithKeys(): the keys there that would change, each once, changing them in a song,
    // the question asked, and for the message where they're left, what was done to the notes
    // (transposed) and the command that changes the keys and what it does to them (moves).
    struct KeysFollow
    {
        std::vector<core::Key> named;
        std::function<void(core::Song&)> change;
        std::string question;
        std::string done;
        std::string command;
        std::string does;
        std::string left = {}; // what else was left as it is, to say with the keys
    };
    // Makes a change to a target's notes, given as `change`, and to the song's keys with it as
    // `keys` says: asking where every pitched track's notes there are taken, unless told, and
    // otherwise saying the keys were left, as transposing does.
    bool changeWithKeys(const OperatorTarget& target, const std::string& title,
                        const std::function<bool()>& change, const KeysFollow& keys, KeysToo too);
    // Changes the mode of a target's notes and chord objects, from one key into another with as
    // many notes, on the same tonic (agreed 17 December 2026).
    bool changeModeTo(const OperatorTarget& target, const core::Key& from, const core::Key& to,
                      KeysToo keys);
    // A target without its percussion tracks, and those it took events on (decided 17 and 20
    // December 2026). Nothing left is its parts having neither events nor chord objects.
    struct WithoutPercussion
    {
        OperatorTarget pitched;
        std::vector<core::TrackId> left;
        bool any = false;
    };
    WithoutPercussion withoutPercussion(const OperatorTarget& target) const;
    // That, for what reads its notes as harmony, named as in "Changing mode": refusing, saying
    // why, where percussion is all it takes; none then.
    std::optional<OperatorTarget> pitchedPart(const OperatorTarget& target, std::string_view doing);
    // Whether a target takes all the notes and chord objects of every pitched track
    // in its stretch of time, or any of them.
    struct PitchedTaken
    {
        bool all = true;
        bool any = false;
        bool otherTracks = false; // some of what's left is on tracks it takes nothing of
    };
    PitchedTaken pitchedTaken(const OperatorTarget& target) const;
    std::optional<std::pair<core::Tick, core::Tick>> keySpanOf(std::string_view motion, int count);
    bool applyLift(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyLimit(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool applyRamp(std::string_view name, const OperatorTarget& target, const std::string& text);
    bool askTransform(const TransformSpec& spec, const OperatorTarget& target);
    std::string defaultAnswer(std::string_view answer, const OperatorTarget& target,
                              const Answers& answers) const;
    bool pedalAsked(std::string_view op, const OperatorTarget& target, const std::string& text);
    std::chrono::milliseconds pedalLift_{-10}; // from a change, earlier negative
    std::chrono::milliseconds pedalPress_{60};
    std::string gridOf(const OperatorTarget& target) const;
    using EventsChange =
        std::function<core::Transformed(const core::EventList&, const OperatorTarget::Part&)>;
    // A change to a part's chord objects, given all the track's and changing those the part
    // takes; false where one can't be changed, having refused.
    using ChordsChange =
        std::function<bool(std::vector<core::ChordObject>&, const OperatorTarget::Part&)>;
    bool changeEvents(std::string title, const OperatorTarget& target, const EventsChange& change,
                      const ChordsChange& chords = {});
    // The song the transforms read: as it is under a settings draft's preview, which shows
    // the transform's own result, or else as shown.
    const core::Song& songToChange() const;
    // A transform's edit, as one undo step, or into the song an EditsInto guard holds; false
    // where the document refused it, having said why.
    bool editSong(std::string title, const std::function<void(core::Song&)>& apply);
    // While held, a transform's edit goes into the given song instead of the document, so a
    // settings draft can show what it would do (decided 4 December 2026, for live previews).
    class EditsInto
    {
    public:
        EditsInto(Workspace& workspace, core::Song& into)
            : workspace_(workspace)
            , previous_(std::exchange(workspace.editInto_, &into))
        {
        }
        EditsInto(const EditsInto&) = delete;
        EditsInto& operator=(const EditsInto&) = delete;
        ~EditsInto() { workspace_.editInto_ = previous_; }

    private:
        Workspace& workspace_;
        core::Song* previous_;
    };
    core::Song* editInto_ = nullptr;
    // The shortest keys bound to a command in Normal mode, as typed, or its name if none are.
    std::string keysOf(std::string_view command) const override;
    // Keys as shown in the hint menu and messages: the leader as typed, < as itself.
    std::string shownKeys(const std::vector<Key>& keys) const;

    bool undoOrRedo(bool undo);

    // Runs a transport command; then shows the playhead, or where playback stopped.
    bool transport(std::string_view command);
    void showPlayhead();
    // Records from the play-from marker onto the armed tracks (R); and once the engine has
    // said where recording stopped, puts the take into the song as one undo step.
    bool record();
    void finishRecording();
    // Whether the click has a port to go to: the song's metronome port, or the default output.
    // Without the machine's ports to ask, as in tests, it's taken to have.
    bool clickPort() const;
    // The armed tracks whose input can't be used, which would record nothing, each with why
    // (`input Keys not found`), in song order. Without the machine's ports to ask, none.
    std::vector<std::pair<core::TrackId, std::string>> unrecordable() const;

    // :port NAME sets the cursor's track's output port; :port alone says what it is.
    CommandResult port(std::string_view name);
    // :countin and :preroll set what comes before recording; alone, they say what it is.
    CommandResult countIn(std::string_view arguments, bool preRoll);
    // The adjoining tracks a track command acts on, as first and count: the selected ones, or the
    // cursor's. None on the conductor or the section strip.
    std::optional<std::pair<std::size_t, std::size_t>> trackBlock() const;
    // Moves them there, in a step with others of the same key, keeping the cursor on its track.
    void moveTrackBlock(std::size_t first, std::size_t count, std::size_t to,
                        const std::string& mergeKey);
    // What a key does while moving tracks. Only the keys for that do anything.
    bool trackMoveKey(const Key& key);

    // :event-insert puts an event of any kind but a note in the cursor's track at its time.
    std::optional<ChoiceList> eventInsertChoice_;
    bool eventInsertChoiceKey(const Key& key);
    void askEventField(std::size_t kind, const SongCursor& cursor, std::uint64_t version,
                       std::optional<std::string> first = std::nullopt, bool retry = false);
    CommandResult putEvent(const SongCursor& cursor, core::EventData data);
    CommandResult insertEvent(std::string_view text);

    // , p and :phrase TEXT (agreed 16 December 2026): enters a phrase typed as LilyPond writes
    // notes, as a put at the cursor, as given or asked for. Where its first note goes, and the
    // pitch that's nearest; and where the last phrase ended, for the next to carry on from
    // until the cursor moves or the song changes.
    struct PhrasePlace
    {
        core::EditTarget target;
        core::Tick at = 0;
        int nearest = 60;
    };
    struct PhraseEnd
    {
        std::uint64_t version = 0;
        SongCursor cursor; // where it was left
        core::Tick at = 0;
        int nearest = 60;
    };
    std::optional<PhraseEnd> phraseEnd_;
    std::variant<PhrasePlace, CommandResult> phrasePlace() const;
    // The song with a phrase entered as a put, its notes and the chord objects it names, or why
    // it can't be.
    std::variant<core::Song, std::string> withPhrase(const core::Song& song,
                                                     const core::EditTarget& target,
                                                     const core::Phrase& phrase) const;
    std::string phraseLabel(core::Tick at) const; // "Phrase at 3:1:000: "
    std::string insertLabel() const;
    void goToPhraseEnd(core::TrackId track, const core::Phrase& phrase);
    CommandResult phraseCommand(std::string_view text);
    CommandResult enterPhrase(std::string_view text, const PhrasePlace& place);

    // Insert mode, i (agreed 16 December 2026): the text typed since it began, read again after
    // every key and entered into the song as it was before, so what's there is always what the
    // text says.
    static constexpr std::string_view kInsertCommand = "phrase-insert";
    struct InsertState
    {
        PhrasePlace place;
        core::Song before;
        core::EditPlace from; // the view's place, for undo
        SongCursor cursor;
        std::uint64_t version = 0;                           // the song's when it began
        std::size_t opening = 0;                             // keys that began it, for .
        std::string text = {};                               // in full, a waiting note too
        std::optional<std::uint64_t> entered = std::nullopt; // the song's version as last left
        // Where in the text a note starts that can't go in as it is, though the next key may
        // change it: c may become c# where there's a C already.
        std::optional<std::size_t> waitingFrom = std::nullopt;
        std::vector<core::Note> struck = {}; // the last note or chord heard, and its place
        std::size_t struckFrom = 0;
    };
    struct Typed
    {
        core::Phrase phrase;
        core::Song song; // as it was before Insert mode, with the phrase entered
        std::string waiting = {};
        std::optional<std::size_t> waitingFrom = std::nullopt;
    };
    std::optional<InsertState> insert_;
    bool startInsert();
    std::variant<Typed, std::string> readInsert(std::string_view text) const;
    bool typeInsert(std::string text, bool heard);
    bool insertKey(char32_t character);
    bool insertBackspace();
    bool insertStands();
    void endInsert();

    // :section-split NAME starts a new section at the bar line of the cursor's bar, in the view's
    // own bars; :section-rename NAME renames the section at the cursor.
    CommandResult section(std::string_view name);
    CommandResult sectionHere(std::string_view command, int count);
    CommandResult askBarInsert(int count);
    // Bars on every track, at the cursor's bar in the conductor's bars.
    CommandResult barDelete(int count);
    // The conductor's bars from one bar line to another, on every track, closing up.
    CommandResult deleteBars(core::Tick from, core::Tick to);
    CommandResult barInsert(std::string_view arguments);
    // Inserting a meter at the cursor, and rebarring the selection (design.md, Inserting a
    // meter and rebarring); asking for the meter, the prompt saying what it will change.
    CommandResult askMeter(bool range);
    CommandResult meterInsert(std::string_view arguments);
    CommandResult rebar(std::string_view arguments);
    // Where a meter inserted at the cursor would go: what it changes (the conductor, or the
    // cursor's track's own meter), from where and to where; or why it can't.
    struct MeterPlace
    {
        std::optional<core::TrackId> track;
        core::Tick from = 0;
        core::Tick to = 0;
        std::string whose;                 // "the song", or the tracks' names
        std::vector<core::TrackId> tracks; // a rebar's, if not the song's
    };
    std::optional<MeterPlace> meterPlace(std::string* why) const;
    // The span a rebar takes: the selection's time, for the conductor (a range across every
    // track) or the tracks it chooses; or why it can't.
    std::optional<MeterPlace> rebarPlace(std::string* why) const;
    // The cursor's track following the conductor's meter in its section, or the selected tracks
    // in the sections the selection touches.
    CommandResult meterFollow();
    // Labels made section starts, the one at or before the cursor, or all of them.
    CommandResult labelToSection();
    // :label-to-section on a selection: every label from one time to another.
    CommandResult labelsToSections(core::Tick from, core::Tick to);
    CommandResult renameSection(std::string_view name);
    // Empty tracks after the cursor's track, or before it, with the next Track numbers, the
    // lowest channels no track uses and the cursor's track's port; one asks for its name.
    CommandResult addTracks(bool before, int count, std::string_view name);
    // The cursor's track, or the tracks a selection chooses, into the register as whole tracks.
    CommandResult deleteTracks();
    // , t y, , t p, , t P, , t D and , r A: whole tracks yanked, put, duplicated; and every
    // track disarmed. The tracks chosen are the cursor's, or those V or Ctrl-v selected.
    std::optional<std::vector<core::TrackId>> chosenTracks(std::string_view verb);
    CommandResult yankTracks(bool duplicate, int count);
    // Puts whole tracks after or before the cursor's, count times, as one undo step under a
    // title of its own if given.
    CommandResult putTracks(std::vector<core::TrackCopy> copies, bool before, int count,
                            std::string title = {});
    // Importing tracks from a file (see design.md, Importing tracks): the command, a file read,
    // which opens the chooser without a selection, and the tracks chosen put in.
    CommandResult importTracks(const CommandCall& call);
    CommandResult importTracksFrom(const std::filesystem::path& file,
                                   std::optional<std::string> selection);
    CommandResult importChosenTracks(const core::Song& from, const std::string& name,
                                     std::span<const std::size_t> chosen);
    CommandResult disarmTracks();
    CommandResult renameTrack(std::string_view name);
    // The piano roll's track's default note's velocity, from a number or a dynamic (mf), or
    // asked for with the dynamics offered.
    CommandResult defaultVelocity(std::string_view text);
    // In the arrangement, a button for the tracks a V or Ctrl-v selection takes, as the
    // Tracks view's rows do, all following the cursor's track.
    bool toggleTracks(TrackField field);
    // Mutes the events a v range or Ctrl-v box of bars takes, or unmutes them where they're
    // all muted; a ramp they take as a whole.
    bool muteBars();

    // The message row is reserved in the usual layout and drawn over the view in Zen mode.
    Rect messageRow() const
    {
        auto row = statusRow();
        row.y -= row.height;
        return row;
    }
    Rect statusRow() const { return layout_.bottom.back(); }
    bool zenLayout() const;
    Region songTabline() const;
    bool editingInspector() const;
    CommandResult zen(std::string_view argument);
    // The current view's tempo strip, in turn or as given.
    CommandResult tempoStrip(std::string_view argument);
    // The prompt's line, on the message row, or at the top of the palette, whose matches stand
    // on the message row.
    Region promptRegion() const;
    bool promptRowShown() const;
    // What panels above the bottom rows stand on: the message row.
    Rect panelBase() const;
    // How many of the palette's matches show, the same however many match.
    std::size_t paletteRows() const;
    Region statusRegion() const;
    std::string operatorAbout() const;
    // The status line: the mode, the transport and place on the left and the indicators on the
    // right, nothing in it changing in length but as the window's width does.
    Bar statusBar() const;
    // The message row: a message, or else what's going on (an operator waiting, a Visual
    // selection, a hint while editing), with keys waiting, the search and macro recording at
    // its right; nothing while the prompt is open there. Without the message when it's shown
    // above instead.
    Bar messageBar(bool withMessage = true) const;
    Region messageRowRegion() const;
    // A message too long for the message row, shown whole, wrapped, in a panel above it until
    // the next key (decided October 2026); its lines, none if it fits.
    std::vector<std::string> messageLines() const;
    Region messageRegion(const std::vector<std::string>& lines) const;

    CommandRegistry& commands_;
    core::Document& document_;
    core::RecordingSession recording_{document_};
    std::unique_ptr<EventListView> eventList_;
    std::unique_ptr<ArrangeView> arrange_;
    std::unique_ptr<PianoRollPanes> pianoRolls_;
    std::unique_ptr<TracksView> tracks_;
    std::unique_ptr<PortsView> ports_;
    PortControl portControl_;
    ViewKind shown_ = ViewKind::EventList;
    std::vector<ViewKind> history_; // the views shown before, for Backspace
    struct SongPlace;
    // What changing song resets, whether to a song new to the window or one returned to.
    void resetForSong();
    Keymap keymap_;
    mutable std::optional<Keymap> operatorKeymap_;
    KeyDispatcher keys_;
    struct PendingOperator
    {
        std::string name; // operator-delete, operator-yank, operator-quantize and so on
        int count;
    };
    std::optional<PendingOperator> operator_;
    // The Visual selection, and the last one with the cursor at its end, for gv.
    std::optional<Selection> selection_;
    // The selection as it was before an object made it, which another object starts from.
    std::optional<Selection> beforeObject_;
    struct SavedSelection
    {
        Selection selection;
        SongCursor cursor;
        std::optional<Selection> beforeObject;
    };
    std::optional<SavedSelection> lastSelection_;
    struct RegionStep
    {
        std::optional<Selection> selection;
        std::optional<Selection> beforeObject;
        core::EditPlace place;
        SongCursor cursor;
        std::optional<std::size_t> index;
        std::size_t next = 0;
    };
    struct RegionGrowth
    {
        std::uint64_t version;
        RegionStep current;
        std::vector<RegionStep> previous;
    };
    std::optional<RegionGrowth> regionGrowth_;
    bool regionStillCurrent() const;
    RegionStep regionStep(std::size_t next) const;
    void restoreRegionStep(const RegionStep& step);
    CommandResult growRegion();
    CommandResult shrinkRegion();
    // A command in Visual mode, or nothing to run it as in Normal mode; and ending it.
    std::optional<bool> runVisual(std::string_view command, int count);
    void selectObject(std::string_view command, int count);
    void widenSelection();
    // The range a selection names, restoring an object's original place before resolving it.
    std::pair<std::string, int> selectionRange(std::string_view command);
    // What the prompt shows before the line.
    std::u32string promptLabel() const;
    // The arguments of the command at the prompt not yet typed, as a hint after the line.
    std::string argumentHint() const;
    // The command palette, open at the prompt: the commands it searches, those matching what's
    // typed, best first, a command's keys (none if it has none), its keys while it's open, and
    // the list above the prompt.
    struct PaletteState
    {
        std::optional<std::size_t> chosen; // among the matches, 0 the best; none at first
    };
    Remembered remembered_;
    const Settings* settings_ = nullptr;
    std::function<void(const Remembered&)> rememberedChanged_;
    std::function<std::int64_t()> clock_ = []
    {
        return std::chrono::duration_cast<std::chrono::seconds>(
                   std::chrono::system_clock::now().time_since_epoch())
            .count();
    };
    void rememberedChanged();
    std::vector<PaletteItem> paletteItems() const;
    std::vector<PaletteItem> paletteShown() const;
    // The palette searching other things, by a first character: @ sections, # tracks, '
    // labels, ? settings; what it lists then, and going to one.
    std::optional<char> palettePrefix() const;
    bool inSongOrder() const;
    std::vector<PaletteItem> prefixItems(char prefix) const;
    bool runPrefixItem(char prefix, const PaletteItem& item);
    std::string keysFor(std::string_view command) const;
    bool runPalette(std::string_view command);
    // A key as typed, and as . and macros replay them; the keys of the last change, for .;
    // and repeating it.
    bool handleKey(const Key& key, std::int64_t now);
    bool takeKey(const Key& key, std::int64_t now);
    bool recordChange(const Key& key, std::int64_t now);
    // Ends the change being typed, for ., if nothing's waiting any more.
    void endChange();
    bool repeatChange(int count);
    // Macros, a to z, kept in the remembered state: the one recording (0 for none, rather than
    // an optional, which GCC's release build takes for uninitialised) and its keys so far,
    // where the keys of the binding being typed began, the last played, how deep in macros
    // the keys being run are, and whether a command among them failed, stopping them.
    static constexpr int kMaxMacroDepth = 20;
    struct MacroState
    {
        char32_t recording = 0;
        std::vector<Key> recorded;
        std::size_t recordedBefore = 0;
        char32_t last = 0;
        int depth = 0;
        bool failed = false;
    };
    MacroState macros_;
    static std::string macroName(char32_t name);
    bool endRecording();
    bool playMacro(char32_t name, int count);
    bool sayMacros();
    // Commands that take a character after them ("a), waiting for it; running one with it.
    struct Awaiting
    {
        std::string command;
        int count = 0;
    };
    std::optional<Awaiting> awaiting_;
    bool takesCharacter(std::string_view command) const;
    bool characterAfter(std::string_view command, const Key& key, int count);
    bool withCharacter(std::string_view command, char32_t character, int count);
    // Marks: setting one, going to one or back (''), the place before the last jump, and the
    // time of the one an operator is taking the range to (-1 for none, rather than an
    // optional, which GCC's release build takes for uninitialised).
    bool setMark(char32_t character);
    bool goToMark(char32_t character, int count);
    std::string markAbout(const core::Mark& mark) const;
    bool sayMarks();
    // What Ctrl-g says (decided 25 November 2026): the song's title, its file, with ~ for the
    // home folder, whether it has unsaved changes, and its length in bars and time.
    std::string fileInfo() const;
    CommandResult deleteMarks(std::string_view letters);
    CommandResult label(std::string_view name);
    CommandResult songTitle(std::string_view title);
    CommandResult setSongTitle(std::string title);
    CommandResult deleteLabels();
    // , l v and :label-move [NAME]: a label moved to the cursor's time, chosen from the labels,
    // the nearest first, or named.
    CommandResult moveLabelCommand(std::string_view name);

    // The Harmony group (decided 10 December 2026): the key from the cursor on, or over the
    // selection, as typed or asked for; and deleting the key changes here.
    CommandResult keyCommand(std::string_view text);
    // Sets the key of the cursor's section, or the selection's, from what its notes suggest.
    CommandResult findSectionKeys();
    CommandResult setKey(std::string_view text, core::Tick from, std::optional<core::Tick> to);
    CommandResult deleteHarmony();
    // , h t and :key-transpose [SEMITONES] (agreed 15 December 2026): moves the keys alone, all
    // of the key the cursor is in, its section's on the strip, or those in the selection.
    CommandResult transposeKeysCommand(std::string_view text);
    // , t v and :voice-leading-range [LOWEST HIGHEST|none] (agreed 30 December 2026): where
    // Leading keeps the chords of the cursor's track, or of the tracks selected.
    CommandResult leadingRangeCommand(std::string_view text);
    CommandResult setLeadingRange(std::string_view text, const std::vector<core::TrackId>& ids);
    CommandResult transposeKeys(std::string_view text, core::Tick from, core::Tick to);
    std::optional<std::pair<core::Tick, core::Tick>> keyHere() const;
    // , h c and :chord [SYMBOL] (agreed 14 December 2026): a chord object on the cursor's track
    // over the selection's time or the cursor's bar, its register the cursor's pitch, as typed
    // or asked for, the chord object before it offered.
    CommandResult chordCommand(std::string_view text);
    CommandResult makeChordObject(std::string_view text, core::TrackId track, core::Tick from,
                                  core::Tick to, int registerPitch);
    // , h b and :chord-bake (agreed 15 December 2026): makes the chord object the cursor is on
    // ordinary notes, or else those starting in its bar, or those a selection takes.
    CommandResult bakeChords();
    // , h f and :chord-find (agreed 15 December 2026): finds the chords in the notes of the
    // cursor's bar, or those a selection takes, its settings' panel open to say how.
    CommandResult findChords();
    // , h s and :chord-substitute (agreed 18 December 2026): chords to try in place of the chord
    // object at the cursor, in the settings panel with its voicing.
    CommandResult substituteChord();
    struct ChordFindingSettings
    {
        bool toGrid = true; // rather than as played
        core::ChordFinding::Line melody = core::ChordFinding::Line::Auto;
        core::ChordFinding::Line bass = core::ChordFinding::Line::Auto;
        bool replace = true; // the notes used, rather than muting them
    };
    ChordFindingSettings lastChordFinding_; // as last kept, to start from
    std::string lastChord_;                 // the last made, offered where there's none before
    // The selection's time, whole bars at its end in the event list, whose rows are places.
    std::optional<std::pair<core::Tick, core::Tick>> harmonySelection() const;
    CommandResult moveLabel(std::size_t index, core::Tick to);
    std::optional<SongCursor> jumpedFrom_;
    core::Tick jumpTime_ = -1;
    // The jump list (decided 23 November 2026): the places jumped from, across views and
    // songs, for Ctrl-o and Ctrl-i, oldest first, up to kMostJumps. jumpAt_ is the place in it
    // the cursor was last sent to, or its size when it's at none of them; each song shown has
    // a number of its own, so places in one closed or reloaded are passed over.
    struct JumpPlace
    {
        std::uint64_t song = 0;
        ViewKind view = ViewKind::Arrangement;
        SongCursor cursor;
        // What :jumps says of it, and its song's name, as they were when it was recorded,
        // its song not being shown later.
        std::string about;
        std::string songName;

        friend bool operator==(const JumpPlace& a, const JumpPlace& b)
        {
            return a.song == b.song && a.view == b.view && a.cursor == b.cursor;
        }
    };
    static constexpr std::size_t kMostJumps = 100;
    std::vector<JumpPlace> jumps_;
    std::size_t jumpAt_ = 0;
    bool walkingJumps_ = false;
    bool keyHandled_ = false;
    std::uint64_t songNumber_ = 1;
    JumpPlace here() const { return place(shown(), view().cursor()); }
    JumpPlace place(ViewKind view, const SongCursor& cursor) const;
    std::string songName() const;
    // A jump from a place in the view shown: for '' and the jump list.
    void jumped(const SongCursor& from);
    void recordJump(const JumpPlace& from);
    bool walkJumps(int count, bool back);
    bool usableJump(const JumpPlace& place) const;
    bool goToJump(const JumpPlace& place);
    std::string jumpAbout(const JumpPlace& place) const;
    bool sayJumps();
    // Finds (fE): the pitch class of the last, its name as typed, and whether f
    // and F repeat it, while it's the last thing done, and whether the key being handled kept
    // that. A find whose name may yet take a sharp or flat (b or #) after its letter: where it
    // started, whether it found nothing, which a macro fails on only once the name is done,
    // and for an operator, which has taken its range to the natural, what to do it again
    // from: the operator, the song and registers before it, and the undo group it's in until
    // the name is done.
    struct Redo
    {
        PendingOperator op;
        core::Song song;
        Registers::Snapshot registers;
        std::optional<char32_t> registerName;
        bool cut = false;
    };
    struct Naming
    {
        char32_t letter;
        bool forward;
        int count;
        SongCursor from;
        bool failed = false;
        std::optional<Redo> redo = {};
    };
    struct FindState
    {
        std::optional<Naming> naming;
        std::optional<core::EventQuery> query;
        std::string name;
        bool forward = true;
    };
    FindState finding_;
    bool startFind(bool forward, int count);
    // ; and Alt-; (decided November 2026): the last find again, its way or the other.
    bool repeatFind(bool same, int count);
    // Escape after an operator's find (dfC): undone, the song, registers and cursor as before.
    void cancelNaming();
    // The operator over the find's range, to its note named so far, saying so if there's none;
    // whether it found one.
    bool operateToFound(bool forward, int count);
    bool nameFind(std::string_view command, char32_t letter, int count);
    bool finishNaming(std::optional<char32_t> accidental);
    void settleNaming();
    // Going to the find's next or previous match, saying so if there's none; whether it found
    // one.
    bool goToFound(bool forward, int count);
    void sayNotFound(bool forward);
    // The registers: unnamed, named, "0 and the paste history (see Registers).
    Registers registers_;
    std::optional<Clipboard> clipboard_;
    std::string ownClipboard_;
    void writeClipboard(const std::string& text);
    std::optional<std::string> heldClipboard() const;
    // The last put, for [p and ]p to put another copy in its place: the command and count,
    // the mode and selection it was put in, which copy in the history it put (none for one
    // not in it), and the song's version, the view and the cursor it left.
    struct LastPut
    {
        std::string command;
        int count = 0;
        Mode mode = Mode::Normal;
        std::optional<Selection> selection;
        std::optional<std::size_t> index;
        std::uint64_t version = 0;
        std::uint64_t song = 0;
        ViewKind view = ViewKind::Arrangement;
        SongCursor after;
    };
    std::optional<LastPut> lastPut_;
    std::optional<std::size_t> swapTo_; // the copy a swap is putting, for notePut
    // Which copy in the history the unnamed register holds, if any: the one last put, if
    // it's that, or else the newest that's the same.
    std::optional<std::size_t> unnamedInHistory() const;
    void notePut(std::string_view command, int count, Mode mode,
                 const std::optional<Selection>& selection, const EventRegister& put);
    bool swapPut(int count, bool older);
    std::optional<char32_t> registerName_;
    // A listing over the view (:registers, :macros), a name and what it is a line, closed by
    // the next key; and drawing it.
    std::vector<std::pair<std::string, std::string>> listing_;
    Region listingRegion() const;
    bool sayRegisters();
    // The change . repeats: the keys typed since Normal mode was last idle, the last change's,
    // the song's version before them, whether undo, redo or . ran among them, and whether . or
    // a macro is replaying keys, which aren't recorded again.
    // A settings panel's kept settings, as the transform's arguments, which . applies again
    // in place of opening the panel.
    struct SettingsRepeat
    {
        std::string command;
        std::string arguments;
    };
    struct RepeatState
    {
        std::vector<Key> changeKeys;
        std::vector<Key> lastChange;
        std::optional<SettingsRepeat> changeSettings;
        std::optional<SettingsRepeat> lastSettings;
        std::optional<SettingsRepeat> playbackSettings;
        // The answer to whether a transposition moves the keys too, kept apart from the keys
        // typed, as repeating it elsewhere may not ask.
        std::optional<bool> changeKeysToo;
        std::optional<bool> lastKeysToo;
        std::uint64_t versionBefore = 0;
        bool notAChange = false;
        bool replaying = false;
    };
    RepeatState repeat_;
    Region paletteRegion() const;
    bool operateOnSelection(std::string_view command, int count);
    // Cutting at the edges (|): an operator run after cutting the notes crossing its range's
    // edges, as cutThen says; the cut on the song; and what y took, cut to the range.
    bool cutThen(std::string_view op, std::string_view motion, int count,
                 const std::function<bool()>& run);
    void cutSong(const CutRange& range);
    void cutRegister(const CutRange& range);
    bool cutNext_ = false;            // | typed, for the next operator
    std::optional<CutRange> cutting_; // the range the operator running cuts, for its target
    bool putOverSelection();
    void endVisual();
    // A question asked: what it runs for y, for n, and for Escape, and the question, shown
    // again at any other key.
    struct Question
    {
        std::function<void()> yes;
        std::function<void()> no;
        std::function<void()> stop;
        std::string text;
    };
    std::optional<Question> question_;
    // A question answered at the prompt, such as ^'s velocity: its label, shown in place of
    // the :, and what runs with the line typed.
    // A blank answer takes the default unless the question accepts the input as typed.
    void askFor(std::string label, std::function<void(const std::string&)> answer,
                std::string defaultAnswer = {}, bool acceptEmpty = false);
    // A question whose answer is one of a list, open as a drop-down under it from the start
    // (decided 4 December 2026), the choice at highlighted lit; a long list narrows as it's
    // typed into.
    void askChoice(std::string label, std::vector<std::string> choices,
                   std::function<void(std::size_t)> use, std::size_t highlighted = 0);
    CommandResult foldPianoRoll(bool toggle);
    void askSettings(const std::string& op, const OperatorTarget& target, Answers answers);
    // The settings panel's draft, if one is open, and its fields' editing.
    friend class QuantizeDraft;
    friend class MetronomeDraft;
    friend class TransformDraft;
    friend class FilterDraft;
    friend class DefaultNoteDraft;
    friend class ChordFindDraft;
    friend class ChordSubstituteDraft;
    friend class TempoRampDraft;
    friend class TempoEditDraft;
    friend class TempoScaleDraft;
    friend class TempoThinDraft;
    std::unique_ptr<SettingsDraft> settingsDraft_;
    InspectorEditor settingsEditor_;
    void openSettingsDraft(std::unique_ptr<SettingsDraft> draft, std::string_view first);
    std::optional<bool> runSettingsDraft(std::string_view command);
    void closeSettingsDraft();
    void openQuantizeSettings(const OperatorTarget& target, const Answers& answers);
    // The settings of a transform asking in turn, as a draft in the settings panel, with those
    // given already set (see workspace_transform_settings.cpp).
    void openTransformSettings(const std::string& op, const OperatorTarget& target,
                               const Answers& answers);
    // A transform's answers as the text its function reads, positional first, in the settings'
    // order, then any others given.
    static std::string settingsText(std::string_view op, const Answers& answers);
    // The settings last kept for a transform, without what it acts on.
    Answers rememberedAnswers(std::string_view op) const;
    void rememberAnswers(std::string_view op, const Answers& answers);
    // Whether a setting that isn't what the transform acts on is still known from where it's
    // used, as Remap's type, a controller, in a controller's lane: not remembered over that,
    // nor where the panel starts.
    bool knownHere(std::string_view op, std::size_t setting) const;
    // A setting's default: as remembered, or else as worked out where it's asked.
    // The voicing settings chord objects taken alone all share, for the panel to start from.
    std::optional<core::ChordObject> sharedVoicing(const OperatorTarget& target) const;
    std::string settingDefault(std::string_view op, std::size_t setting,
                               const OperatorTarget& target, const Answers& answers) const;
    // What a setting offers to choose from: its values, lengths, the range's controllers or
    // the tracks.
    std::vector<std::string> settingValues(std::string_view op, std::size_t setting,
                                           const OperatorTarget* target,
                                           const Answers& answers) const;
    // The metronome's and lead-ins' settings together over the view (, m s, :metronome).
    void openMetronomeSettings();
    // The piano roll's track's default note, its length and velocity, together (, n s).
    void openDefaultNoteSettings();
    // , a r: the tempo ramp here, or a new one over the selection, the cursor's bar or the
    // strip's section, in the settings panel, or the tempo lane's inspector.
    void openTempoRamp();
    // , a R: makes the tempo ramp here ordinary tempo changes.
    void bakeTempoRamp();
    // , a s: scales or shifts the tempo over the selection, the cursor's bar or the strip's
    // section, by what's given or else in the settings panel.
    CommandResult scaleTempo(std::string_view arguments);
    void keepTempoScale(std::pair<core::Tick, core::Tick> span, core::TempoScale scale);
    std::string tempoScaleRefusal(const core::TempoScaleResult& result) const;
    // , a t: thins the tempo changes over the same time, by what's given or else in the settings
    // panel; , a d: removes those repeating the tempo before them, at once.
    CommandResult thinTempo(std::string_view arguments);
    void keepTempoThinning(std::pair<core::Tick, core::Tick> span, TempoThinning how);
    CommandResult dedupeTempo();
    // An edit removing tempo changes, as one undo step, and how many it removed or what to say
    // where that's none.
    void removeTempoChanges(const std::string& name,
                            const std::function<std::size_t(core::Song&)>& edit,
                            const std::string& none);
    // The time the tempo's edits take. Tempo changes selected one by one are taken for as long
    // as the last holds, and a track's events for the bars they're in.
    std::optional<std::pair<core::Tick, core::Tick>> tempoEditSpan() const;
    // The tempo ramp the cursor's in, by its index; the time a new one takes without a
    // selection; and the meter positions are read in at the cursor.
    std::optional<std::size_t> tempoRampHere() const;
    std::optional<std::size_t> tempoRampAcrossSelection() const; // one the selection is all in
    std::pair<core::Tick, core::Tick> tempoRampSpan() const;
    const core::MeterMap& meterHere() const;
    bool quantizeHasPedals(const OperatorTarget& target, const Quantizing& how) const;
    bool applyQuantize(const OperatorTarget& target, const Quantizing& how);
    int settingsPanelRows() const;
    void addSettingsPanel(Frame& frame) const;
    std::string optionsCommand() const;
    // Search (/C1): what the last looks for, as read and as typed, and whether it went
    // forwards (* or /) or back (#), which n keeps to, as in Vim; and gn's run through matches
    // (see operateOnMatch): where its last change was, whether the run goes on, and whether
    // the key being handled kept it going.
    struct SearchState
    {
        std::optional<core::EventQuery> query;
        std::string text;
        bool forward = true;
        std::optional<SongCursor> gnLast;
        bool gnRun = false;
        bool gnKept = false;
    };
    SearchState searching_;
    // Searching for what's typed, / and Enter alone clearing the matches; going to the next
    // match in the search's direction, or the one before; and searching for what's under the
    // cursor (* and #).
    bool search(const std::string& text);
    bool searchPitch(core::EventQuery query, std::string text);
    const core::DrumMap* currentDrumMap() const;
    using PitchCounts = std::array<std::size_t, 128>;
    struct TrackPitchCounts
    {
        core::TrackId track;
        std::uint64_t version;
        PitchCounts counts{};
    };
    mutable std::optional<TrackPitchCounts> pitchCounts_;
    const PitchCounts& pitchCounts(core::TrackId track) const;
    bool withNamedDrumPitch(std::string_view name, std::function<void(std::uint8_t)> use);
    CommandResult pitchCommand(std::string_view text, bool selecting);
    void goToPitch(std::uint8_t pitch, bool selecting);
    bool goToMatch(bool next, int count);
    bool searchHere(bool forward, int count);
    // The , s group: selecting the bar, section, track or what's visible, or the matches in
    // them, or narrowing a selection to its matches (, s m).
    bool select(std::string_view command);
    // An operator's target narrowed to the selection's matches, saying so if there are none;
    // whether there are any. And d and y on them.
    bool onlyMatches(OperatorTarget& target);
    bool operateOnMatches(std::string_view op);
    // d or y on events: taken as a register holds them, from a time, with a span (0 for up to
    // the last's end), and deleted for d.
    bool takeTarget(std::string_view op, const OperatorTarget& target, core::Tick from,
                    core::Tick span);
    // gn: an operator on the match at the cursor, or the next, the cursor going to it; and
    // without one, selecting it. While running through matches with . and n, the status line
    // says how (decided November 2026, as it's seldom used): where the last change was, so .
    // moves on from it though it still matches, and whether the run goes on.
    bool operateOnMatch(std::string_view op, int amount);
    bool selectMatch();
    bool toMatchForGn();
    // A target an operator takes rather than asking the view, as gn's.
    std::optional<OperatorTarget> presetTarget_;
    // The transforms: ! and a range keeps the range while the transform menu waits for a key.
    std::optional<OperatorTarget> transformTarget_;
    bool openTransformMenu(OperatorTarget target);
    std::vector<Key> transformKeys() const;
    CommandResult transformLine(std::string_view name, std::string_view arguments);
    bool applyTransform(std::string_view name, const OperatorTarget& target,
                        const std::string& text);
    bool velocityOverTime(std::string_view name, const OperatorTarget& target,
                          const std::string& text);
    bool velocityInChords(std::string_view name, const OperatorTarget& target,
                          const std::string& text);
    bool applyVoicing(std::string_view name, const OperatorTarget& target, const std::string& text);
    // Chooses the altered dominants' tensions, each after the one before, once.
    bool applyTensions(std::string_view name, const OperatorTarget& target,
                       const std::string& text);
    std::chrono::milliseconds chordWindow_{30};
    std::chrono::milliseconds nudge_{5};
    bool gridAdvance_ = false;
    int ghostDrums_ = 6;
    // Keys, asked for each time (decided November 2026), the last used offered again, with a
    // history of their own for Up and Down.
    std::vector<core::Scale> userScales_;
    std::vector<core::OwnChord> ownChords_;
    std::string lastKey_ = "C major";
    std::string lastMode_;                    // the scale a change of mode last went to
    std::vector<std::string> keySuggestions_; // for the range asked about, best first
    void askKey(const OperatorTarget& target, std::function<void(const core::Key&)> then);
    // Asks for a key for something, `offered` at Enter if there's one, or else the one these notes
    // fit best, or `fallback` where they're too few to tell, and gives the answer as typed.
    void askKeyText(const std::string& question, std::span<const core::Sounding> notes,
                    const std::optional<std::string>& offered, const std::string& fallback,
                    std::function<void(const std::string&)> then);
    void askKeyed(const std::string& op, const OperatorTarget& target, const core::Key& key);
    bool applyKeyed(std::string_view op, const OperatorTarget& target, const core::Key& key,
                    const std::string& text);
    std::string firstPitch(const OperatorTarget& target) const;
    // A pitch named in the key where the target's notes start.
    std::string targetPitchName(const OperatorTarget& target, int pitch) const;
    // Remapping's questions: what was answered for a setting, how one is written once the type
    // is known, what of a type the range holds, and the first controller or program there.
    static std::string givenAnswer(const Answers& answers, std::string_view name);
    std::string settingForm(std::string_view op, std::size_t setting, const Answers& answers) const;
    std::vector<std::string> remapChoices(std::string_view type,
                                          const OperatorTarget& target) const;
    std::string firstOfType(std::string_view type, const OperatorTarget& target) const;
    core::VelocityLimits velocityLimits_;
    QuantizePedal quantizePedal_ = QuantizePedal::Follow;
    bool quantizeMarks_ = true;
    bool ownMeter_ = true;
    bool sustainTails_ = true; // sustaintails
    bool sustainTint_ = false; // sustaintint
    bool noteNames_ = true;
    bool scaleRows_ = false;  // scalerows
    bool ghosts_ = true;      // ghosts
    bool chordNames_ = false; // chordnames
    mutable core::TrackChordCache chordCache_;
    mutable core::SectionKeys sectionKeys_;
    bool refused_ = false; // the last key's command, refused or given up
    std::chrono::milliseconds humanizeTime_{10};
    int humanizeVelocity_ = 8;
    std::mt19937_64 random_{std::random_device{}()};
    // :label-to-section on a selection, going through its labels, asking about those off a
    // bar line.
    struct LabelRun
    {
        SongCursor from; // where the cursor goes back to
        std::size_t next = 0;
        std::vector<std::pair<core::Tick, std::string>> starts; // a section's start, its name
        std::vector<core::Tick> labels;                         // the labels turned
        int atStarts = 0;
        int sharing = 0;
        int declined = 0;
        core::Tick first = 0; // the selection's span, outside which labels are passed over
        core::Tick last = 0;
    };
    void runLabels(std::shared_ptr<LabelRun> run);
    void finishLabels(const LabelRun& run);
    std::string message_;
    MessageKind messageKind_ = MessageKind::Information;
    // A recording's outcome, said at punch-out with playback carrying on, kept through the key
    // that next stops playback (decided 28 November 2026): it's the one thing to know about the
    // pass, and stopping is the obvious next key. The second is the one for the key being taken.
    std::optional<std::pair<std::string, MessageKind>> punchedOutMessage_;
    std::optional<std::pair<std::string, MessageKind>> stopKeepsMessage_;
    LineHandler lineHandler_;
    PortFinder portFinder_;
    std::function<std::vector<std::string>()> inputPorts_;

    // Moving tracks through the others, from , t o until Enter or Escape.
    struct TrackMove
    {
        std::size_t first = 0; // where they are now
        std::size_t count = 1;
        std::size_t start = 0; // where they started, for Escape
        std::string mergeKey;  // so that the moves are one undo step, and another's a new one
        int number = 0;        // a count being typed
        bool g = false;        // g typed, waiting for the other
    };
    std::optional<TrackMove> trackMove_;
    std::uint64_t trackMoves_ = 0;
    Mode mode_ = Mode::Normal;
    bool zen_ = false;
    std::function<OpenSongList()> openSongs_;
    std::string showTabline_ = "auto";
    int songTablineHeight_ = 0;
    int width_ = 0;
    int height_ = 0;
    CellSize cell_{1, 1};
    WindowLayout layout_;
    core::Player* player_ = nullptr;
    bool rewind_ = true;
    bool thru_ = true;
    bool audition_ = true;
    // The note under the piano roll's cursor after the last key, by track, time and pitch, or
    // the chord object, by its start and lowest note, so that one is heard only as the cursor
    // lands on it.
    struct Heard
    {
        core::TrackId track{};
        core::Tick tick = 0;
        std::uint8_t pitch = 0;
        std::optional<std::size_t> chordObject = std::nullopt; // which, if it's one

        friend bool operator==(const Heard&, const Heard&) = default;
    };
    std::optional<Heard> heard_;
    // The note under the piano roll's cursor, if it's showing; and after a key, plays it if the
    // cursor has landed on it, as long as the song hasn't changed.
    std::optional<Heard> noteHeardHere() const;
    void auditionHere(std::uint64_t versionBefore);
    std::optional<std::int64_t> inputLitUntil_;
    static constexpr std::int64_t kInputLightTime = 150;
    bool wasPlaying_ = false;     // or stopping, until the player knows where it stopped
    bool following_ = true;       // the views following the playhead, until moved away from it
    core::Tick lastPlayhead_ = 0; // where the playhead was last shown
    std::optional<SongCursor> playedFrom_; // the cursor when playback started
    bool returning_ = false;               // stopping with play-stop-back, back to it
    std::int64_t lastTime_ = 0;            // of the last key or wake-up
    std::optional<std::int64_t> inputDue_; // when to take MIDI input again, after some arrived
    std::size_t inputLost_ = 0;            // input messages lost, as last reported
    // Whether input has been lost since recording started, for the IN light.
    bool lostWhileRecording() const;
    bool hintsOn_ = true;
    std::int64_t hintDelay_ = 400;
    std::optional<std::int64_t> waitingSince_; // when keys started longer bindings
    bool hintsShown_ = false;
    void noteWaiting(std::int64_t now);
    std::vector<Hint> hintsAfter(const Keymap& keymap, Mode mode, std::span<const Key> keys) const;
    // After an operator: its own key and the objects, then the motions, and how many are the
    // first.
    std::vector<Hint> operatorHints(std::size_t* objects = nullptr) const;
    // A find waiting for its note name (f), or after an operator for a sharp or flat (dfB),
    // which the hint menu shows.
    bool findWaiting() const;
    static std::vector<Hint> characterHints(std::string_view command);
    std::optional<int> keysPage_; // the list of keys' page, while it shows
    std::array<ChoiceSource, kChoicesCount> sources_;
    std::optional<std::filesystem::path> configFolder_;
    std::optional<std::filesystem::path> home_;
    std::optional<std::filesystem::path> stateFolder_;
    struct FilePicker
    {
        PickerKind kind;
        std::uint64_t version;
        PickedFile done;
        std::string suggested;
        std::filesystem::path folder;
        std::filesystem::path listingFolder;
        // Places: each one's name, folder, and a note after it, as the setting it comes from.
        struct Place
        {
            std::string name;
            std::filesystem::path folder;
            std::string note = {};
        };
        std::vector<Place> places;
        std::vector<std::string> entries;
        std::optional<std::size_t> selected;
        std::size_t place = 0;
        bool choosingPlace = false;
        bool save = false;
        bool confirmOverwrite = true;
        std::string error;
    };
    std::optional<FilePicker> filePicker_;
    struct SongChoice
    {
        struct Row
        {
            std::u32string marks; // the active song and unsaved changes
            std::u32string title;
            std::u32string name;
            std::u32string location;
        };
        ChoiceList list;
        std::vector<Row> rows;
        std::function<void(std::size_t)> chosen;
    };
    std::optional<SongChoice> songChoice_;
    // Choosing two labels, to loop between them or arm a punch range between them.
    enum class LabelPurpose : std::uint8_t
    {
        Loop,
        Punch,
    };
    // The list chooser open, if one is (see ListChooser): the loop and punch labels' so far.
    std::optional<ListChooser> chooser_;
    bool chooserKey(const Key& key);
    // The last two labels chosen in each song, by its identity, to choose again.
    using LabelPairs = std::map<std::uint64_t, std::pair<std::string, std::string>>;
    LabelPairs lastLoopLabels_;
    LabelPairs lastPunchLabels_;
    std::vector<std::string> loopLabelNames() const;
    // The labels at those indices as a chooser lists them, by name, their positions lined up
    // on the right after the longest.
    std::vector<std::string> labelChoices(const std::vector<std::size_t>& indices) const;
    // The two labels named in :loop's or :punch's arguments, as indices in the song's labels,
    // their names noted; or why not.
    struct NamedLabels
    {
        std::size_t from = 0;
        std::size_t to = 0;
        std::pair<std::string, std::string> names;
    };
    std::variant<NamedLabels, CommandResult> namedLabels(std::string_view arguments,
                                                         std::string_view command,
                                                         std::string_view chooser) const;
    CommandResult loop(std::string_view arguments);
    CommandResult armLoop(core::ArmedRange range);
    CommandResult clearLoop();
    CommandResult toggleLoop();
    // Starts playing as Space does: the loop armed and on, or else from the play-from marker.
    bool startPlaying();
    // While playing, gives the player the loop armed and on, once it differs from what the play
    // was last given (decided 25 November 2026): arming, switching, clearing, undoing and edits
    // the loop follows change the loop at once.
    void followLoop();
    // Whether a loop over the span changed now would loop at once: playing, before its end.
    bool loopsNow(core::ArmedSpan span) const;
    CommandResult chooseLoopLabel(std::optional<std::size_t> from = std::nullopt,
                                  LabelPurpose purpose = LabelPurpose::Loop);
    // Two labels chosen, or named, for the purpose.
    CommandResult labelsChosen(LabelPurpose purpose, std::size_t from, std::size_t to,
                               std::pair<std::string, std::string> names);

    std::optional<core::ArmedSpan> punching_; // the span the pass being recorded punches
    CommandResult punch(std::string_view arguments);
    CommandResult armPunch(core::ArmedRange range);
    CommandResult clearPunch();
    CommandResult togglePunch();
    // ]t and [t (decided 1 December 2026): the next or previous take over the cursor's bar or
    // the Visual time selection, where it covers, going round through what played there first.
    // Steps one after another are one undo step, each from the song as the first found it: the
    // range, the takes in turn, where they are among them, and the song's version, the view and
    // the cursor they left, which tell that nothing's happened since.
    struct TakeSteps
    {
        core::TrackId track;
        std::size_t section = 0;
        core::Tick from = 0;
        core::Tick to = 0;
        std::vector<std::uint32_t> cycle; // 0 for what played there, if not a take alone
        std::size_t start = 0;            // where in it what played there is
        std::size_t at = 0;
        bool stepped = false; // whether the song has a step of theirs to amend
        std::uint64_t version = 0;
        std::uint64_t song = 0;
        ViewKind view = ViewKind::Arrangement;
        SongCursor after;
    };
    std::optional<TakeSteps> takeSteps_;
    CommandResult stepTake(int count, bool forward);
    const TakeChoice* takeChoice() const override { return takeChoice_ ? &*takeChoice_ : nullptr; }
    std::span<const core::TrackId> expandedTakeTracks() const override;
    std::map<std::uint64_t, std::vector<core::TrackId>> expandedTakeTracks_;
    std::optional<TakeChoice> takeChoice_;
    // The chooser's choices, shown and heard until kept or cancelled.
    core::Document::PreviewHold choicePreview_;
    CommandResult toggleTakeLanes();
    // The time a take command works on: the Visual selection's, within one track and section, or
    // else the cursor's bar or section. Fails with the reason, `doing` naming the command's work.
    struct TakeTarget
    {
        core::TrackId track;
        std::size_t section;
        core::Tick from;
        core::Tick to;
    };
    std::variant<TakeTarget, CommandResult> takeTarget(bool wholeSection, std::string_view doing);
    // The same, only in the views that show take lanes, for the commands that work on them;
    // ]t and [t work in the event list too.
    std::variant<TakeTarget, CommandResult> takeTargetWithLanes(bool wholeSection,
                                                                std::string_view doing);
    CommandResult chooseTakeRange();
    // The join inspector (, k j), in the piano roll, on the join at the cursor or the nearest
    // in its bar.
    CommandResult inspectJoin();
    CommandResult putAsTake();
    CommandResult bakeCompToTrackCommand();
    // Bakes the source's comp over the range to the destination, or to a new track below it.
    CommandResult bakeCompToTrack(core::TrackId source, std::optional<core::TrackId> destination,
                                  core::Tick from, core::Tick to);
    // , t g: the cursor's track, or a V selection's, merged into a track chosen from a list
    // (decided 8 December 2026); then asking, where settings or drum maps differ, how.
    CommandResult mergeTracksCommand();
    CommandResult mergeInto(std::vector<core::TrackId> sources, core::TrackId target);
    CommandResult mergeTracks(const std::vector<core::TrackId>& sources, core::TrackId target,
                              core::MergeSound sound);
    // Whether the view edits one take, which changes to the song's time, its part's ramps and
    // freezing aren't made from (agreed 29 November 2026).
    bool editingTake() const;
    bool takeInAnyPane() const; // the piano roll's, whichever has the focus
    // , k c: the lane's take, or the one a count names, chosen for the cursor's bar or the
    // Visual time selection.
    CommandResult chooseTakeHere(int count);
    // Applies what the chooser chose, or , k c, as one undo step, saying what.
    void applyTakeChoices(core::TrackId track, std::span<const TakeChoice::Chosen> chosen);
    // The edited take, or in the cursor's part the take named by a count, the lane or playback.
    // A count takes precedence. Fails with the reason, `doing` naming the command's work.
    struct NamedTake
    {
        core::TrackId track;
        std::size_t section;
        std::uint32_t take;
        std::string where; // " on Keys in A"
    };
    std::variant<NamedTake, CommandResult> namedTake(int count, std::string_view doing);
    // , k n, , k N and , k C: takes made by hand.
    CommandResult newTakeCommand();
    CommandResult duplicateTakeCommand(int count);
    // Copy to take (, k t): the selection's events to take N, or one chosen from those the
    // whole selection fits in, at the same times; and the copy itself, as one step.
    CommandResult copyToTakeCommand(int count);
    CommandResult copyToTake(const CopySelection& copy, std::size_t section, std::uint32_t take);
    CommandResult createTakeFromCompCommand();
    // , k d, , k r and , k b.
    CommandResult discardTakeCommand(int count);
    CommandResult restoreTakeCommand(int count);
    CommandResult bakeCompCommand();
    bool moveTakeBar(int direction);
    bool takeChoiceKey(const Key& key);
    void updateTakePreview();
    // Leaves the chooser, the arrangement's cursor on the highlighted take's lane if its lanes
    // stay open.
    void closeTakeChoice();
    std::string armedRangeText(const core::ArmedRange& range, core::ArmedSpan span) const;
    // Says why, when a key's edit has cleared the song's punch range, as it left it nowhere: the
    // song it had before the key, and its range then.
    void noteRanges(std::uint64_t identity, const std::optional<core::ArmedRange>& punch,
                    const std::optional<core::ArmedRange>& loop);
    // The tracks of a file being imported, ticked with Space, which Enter imports by running the
    // line that names them.
    struct TrackImportChoice
    {
        TickList list;
        std::filesystem::path file;
    };
    std::optional<TrackImportChoice> trackImportChoice_;
    // The other tracks to show as ghosts behind one (, g), shown as they're ticked.
    struct GhostChoice
    {
        TickList list;
        core::TrackId track;
        std::vector<core::TrackId> others; // by their rows
        // Where percussion among them shows, once b has changed it.
        std::optional<core::GhostPercussion> percussion;
    };
    std::optional<GhostChoice> ghostChoice_;
    CommandResult chooseGhosts();
    // Tracks as a list's rows: number, name, how many notes play and whether it's percussion.
    std::vector<std::u32string> trackRows(std::span<const core::TrackId> tracks) const;
    // The piano roll's panes (workspace_panes.cpp): a list to choose the focused one's track.
    CommandResult choosePaneTrack();
    void showPaneTrack(std::size_t track);
    // Splitting, closing and going between them; and the focus moved to one.
    CommandResult paneCommand(std::string_view command, int count);
    void changePanes(const std::function<void(PianoRollPanes&)>& change);
    // The Visual selection left waiting in the focused pane, and the one waiting there resumed.
    void leaveSelection();
    // Moves the focus to a pane showing a track, if the focused one doesn't and another does, as
    // undo, jumps and coming from another view do, rather than changing the focused one's.
    void goToPaneOf(std::optional<core::TrackId> track);
    void resumeSelection();
    bool toggleGhosts();
    bool ghostChoiceKey(const Key& key);
    // Whether a percussion track is ticked, for b to say where it shows.
    bool percussionTicked() const;
    Region ghostChoiceRegion() const;
    // Recent songs (, f r): each file, whether it's gone, and when it was used.
    struct RecentChoice
    {
        std::optional<ChoiceList> list;
        std::vector<std::filesystem::path> paths;
        std::vector<bool> missing;
        std::vector<std::int64_t> used;
        std::vector<std::string> titles;
    };
    std::optional<RecentChoice> recentChoice_;
    // The current song's backups, to open one as a new song (decided 23 November 2026).
    struct BackupChoice
    {
        std::optional<ChoiceList> list;
        std::filesystem::path song;
        std::vector<std::filesystem::path> files;
        std::vector<std::size_t> numbers;
        std::vector<std::int64_t> saved;
    };
    std::optional<BackupChoice> backupChoice_;
    CommandResult showBackups();
    bool backupKey(const Key& key);
    Region backupRegion() const;
    CommandResult showRecentSongs();
    void listRecentSongs(std::size_t highlighted);
    bool recentKey(const Key& key);
    Region recentRegion() const;
    bool trackImportKey(const Key& key);
    Region trackImportRegion() const;
    bool songChoiceKey(const Key& key);
    Region songChoiceRegion() const;
    void enterPickerFolder(std::filesystem::path folder);
    void listPickerFolder();
    std::vector<std::string> filePickerMatches() const;
    std::vector<std::string> filePickerChoices(std::string_view word) const;
    void filePickerEdited();
    std::optional<bool> runFilePicker(std::string_view command);
    void submitFilePicker();
    void finishFilePicker(std::optional<std::filesystem::path> path);
    int filePickerRows() const;
    Region filePickerRegion() const;
    // The folder a kind of file argument starts from, if it's a file.
    std::optional<std::filesystem::path> fileFolder(Choices kind) const;
    // Completing at the prompt: the matches, the one chosen as Tab goes round them, where the
    // word they replace starts, and the line as completion left it, to know it's going on.
    struct Completing
    {
        std::vector<std::string> matches;
        std::optional<std::size_t> chosen;
        std::size_t start = 0;
        std::u32string line;
        std::size_t scroll = 0; // the first match shown, when they don't all fit
    };
    // The prompt's state, together (gathered November 2026, after a code review): the : line,
    // and the lines that take its place for a search and a key, each with its own history, as
    // Vim keeps searches apart from commands; the question being answered, if any, its label
    // shown in place of the :, its default for an empty answer, and the transform asking and
    // which of its settings; the palette, while open; and completion, while it shows.
    struct PromptState
    {
        CommandLine line;
        CommandLine searchLine;
        CommandLine keyLine;
        CommandLine phraseLine;
        bool searchPrompt = false;
        bool keyPrompt = false;
        bool phrasePrompt = false;
        bool acceptEmpty = false;
        std::string answerLabel;
        std::function<void(const std::string&)> answer;
        Choices answerChoices = Choices::None;
        std::string answerDefault;
        std::string answerCommand;
        std::size_t answerSetting = 0;
        std::optional<OperatorTarget> answerTarget;
        Answers answerGiven; // a transform's settings answered before this one
        std::optional<PaletteState> palette;
        std::optional<Completing> completing;
    };
    PromptState prompt_;
    // The word at the prompt's cursor to complete: where it starts, what's typed of it, and
    // the kind of thing it is, None if nothing completes there.
    struct CompletingWord
    {
        std::size_t start = 0;
        std::string typed;
        Choices kind = Choices::None;
    };
    CompletingWord completingWord() const;
    bool complete(int by);
    // Chooses the match some places on or back, as the arrow keys and Page Down and Up do,
    // stopping at the ends.
    bool chooseMatch(std::ptrdiff_t by);
    // The match shown at the top of completion's popup, the furthest from the line.
    std::size_t topShown() const;
    void chooseIndex(std::size_t to);
    // After the line is edited while the matches show, they're the matches of the word now.
    void refilter();
    // Whether the question being answered offers suggestions for a typed answer: a key, a
    // pitch or a transform's setting. They show from its opening, following what's typed.
    bool answerSuggests() const;
    void suggest();
    // The most matches the : prompt's completion shows at once, and how many it shows now.
    static constexpr std::size_t kCompletionRows = 10;
    static std::size_t completionRows(std::size_t matches)
    {
        return std::min(matches, kCompletionRows);
    }
    Region completionRegion(const Completions& shown) const;
    Region keysRegion() const;
    Region hintRegion(const std::vector<Hint>& hints) const;
    Region operatorHintRegion(const std::vector<Hint>& hints, std::size_t objects) const;
    std::string hintHeading() const;
};

} // namespace modal::ui
