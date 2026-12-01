// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::core
{

// Where an edit was made, for undo and redo to go back to: the cursor's track (none for the
// conductor) and position, and the view's state (its scroll and zoom, or page), kept as the
// view gives it, with a tag saying which view's it is (0 for none), so a view reads only its
// own (named structures in the ui library, see view_state.hpp; tagged after a code review,
// November 2026). Moving and scrolling aren't undo steps themselves.
struct EditPlace
{
    std::optional<TrackId> track;
    Tick tick = 0;
    std::vector<std::int64_t> view = {};
    std::uint8_t viewKind = 0;

    friend bool operator==(const EditPlace&, const EditPlace&) = default;
};

// One undo step: what it did, as a title that reads on its own in a list ("Delete 3 events in
// Bass"), where, and when.
struct EditStep
{
    std::string title;
    EditPlace place;
    std::chrono::system_clock::time_point time;
};

// A song being edited, with its file and its undo history. Every change to the song goes
// through it, as one undo step, or part of a group made one step; undo and redo go back and
// forth through the history, which is linear. Past versions are kept as the song's parts,
// sharing what each edit didn't touch, so a step costs about what it changed.
class Document
{
public:
    static constexpr std::size_t kDefaultUndoLevels = 1000;

    explicit Document(Song song = Song{}, std::optional<std::filesystem::path> file = std::nullopt);

    // The song as the views show it: the song, or a preview of it (see holdPreview).
    const Song& song() const;

    // The song itself, beneath any preview: what edits change, undo goes back through and
    // saving writes.
    const Song& underlying() const { return song_; }

    // What playback hears, and so the listener: an audition's preview while there is one, and
    // otherwise the song itself, a recording's preview included (decided 1 December 2026).
    const Song& playbackSong() const;

    // A preview shows the views the song as something would leave it, made from the song at
    // once, again whenever the song changes and when its holder refreshes it, while edits, undo
    // and saving keep to the song beneath. Who it's for decides whether it's heard:
    // - Recording: the song with the take so far, as it would be if recording stopped now
    //   (decided November 2026), shown only, as playback is playing the take itself;
    // - Audition: the take chooser's choices before they're kept (agreed 29 November 2026),
    //   shown and heard.
    // One is shown at a time, held by a PreviewHold, which alone changes or ends it, so neither
    // can end the other's (decided 1 December 2026).
    using Preview = std::function<Song(const Song&)>;
    enum class PreviewKind : std::uint8_t
    {
        Recording,
        Audition,
    };
    class PreviewHold
    {
    public:
        PreviewHold() = default;
        ~PreviewHold() { reset(); }
        PreviewHold(PreviewHold&& other) noexcept
            : document_(std::exchange(other.document_, nullptr))
        {
        }
        PreviewHold& operator=(PreviewHold&& other) noexcept;
        PreviewHold(const PreviewHold&) = delete;
        PreviewHold& operator=(const PreviewHold&) = delete;

        // Whether it holds the preview.
        explicit operator bool() const { return document_ != nullptr; }

        // Makes the preview again, as a take grows, or from another maker, as choices change.
        void refresh();
        void change(Preview preview);
        // Shows the song again; heard, if what was heard changes.
        void reset();

    private:
        friend class Document;
        explicit PreviewHold(Document& document)
            : document_(&document)
        {
        }
        Document* document_ = nullptr;
    };
    // The hold on a new preview, made and shown at once, and an audition heard; empty, changing
    // nothing, while another is held.
    [[nodiscard]] PreviewHold holdPreview(PreviewKind kind, Preview preview);

    // Whether the song shown is a preview, and whose, independently of recording-session
    // liveness.
    bool hasPreview() const { return static_cast<bool>(preview_); }
    std::optional<PreviewKind> previewKind() const
    {
        return preview_ ? std::optional{previewKind_} : std::nullopt;
    }

    // While set, an edit, undo or redo whose result the guard objects to isn't made: the song
    // and its history stay as they were, and the guard's reason is kept for takeRefusal(), as
    // edits to the tracks being recorded are refused (decided November 2026). The guard is
    // given the song before and after.
    using Guard = std::function<std::optional<std::string>(const Song& before, const Song& after)>;
    void setGuard(Guard guard) { guard_ = std::move(guard); }

    // Why the last change was refused since last asked, if one was, and forgets it.
    std::optional<std::string> takeRefusal() { return std::exchange(refusal_, std::nullopt); }

    // The file the song was loaded from or last saved to, if any.
    const std::optional<std::filesystem::path>& file() const { return file_; }

    // The file the song was imported from, such as a MIDI file, which saving doesn't write
    // over; none once the song is saved to a file of its own.
    const std::optional<std::filesystem::path>& importedFrom() const { return importedFrom_; }

    // Starts again with another song, as when opening a file: no history, and unmodified.
    void replace(Song song, std::optional<std::filesystem::path> file,
                 std::optional<std::filesystem::path> importedFrom = std::nullopt);

    // Swap songs and their histories while keeping each document's session hooks. The
    // caller must finish edits and recording before switching.
    bool canSwitchSong() const { return groupDepth_ == 0 && !preview_; }
    void swapSong(Document& other);

    // Changes a copy of the song and keeps it, as one undo step, unless the change left the
    // song as it was. Returns whether it changed the song.
    bool edit(std::string title, const EditPlace& place, const std::function<void(Song&)>& change);

    // The same, merged into the step before if that was made with the same merge key, is the
    // latest, and hasn't been saved since, so changes made one after another, such as stepping
    // a track's grid, undo together (decided for milestone 5). The step takes the new title;
    // if the changes have left the song as it was before it, the step goes.
    bool edit(std::string title, const EditPlace& place, const std::function<void(Song&)>& change,
              std::string_view mergeKey);

    // Ends coalescing with the previous edit without changing the song or undo/redo history.
    // An explicit outer group remains one step, as a macro or recording pass requires.
    void breakMerge() noexcept;

    // Makes the edits until the matching end one undo step, with this title and place, as a
    // recording pass, a macro or a repeat with . will; with no title, its last edit's, as when
    // notes are cut at a range's edges before an operator. Groups can nest; the outermost
    // counts.
    void beginGroup(std::string title, const EditPlace& place);
    void endGroup();
    // Ends the innermost group with the song as it was when it began, as cancelling an
    // inspector does (decided 17 November 2026): its edits are no step and nothing is left to
    // redo. False, changing nothing, if there's no group or the guard refuses.
    bool cancelGroup();

    // A group the listener hears once, as it's kept, rather than edit by edit, so playback
    // never hears a command half done; and not at all if it's cancelled, as nothing of it was
    // heard (decided 30 November 2026). The song shown, and any preview, follow every edit,
    // as views and the command's own later steps read them. Inspector panels keep ordinary
    // groups, whose edits are heard as they're made. Within another atomic group, the
    // outermost is heard as it's kept. Cancelled as it goes out of scope unless kept, so a
    // command that gives up part way leaves the song as it was.
    //
    // Given amendLatest, it amends the latest undo step instead, as swapping what was just put
    // for another copy does: it starts from the song before that step, and kept, takes the
    // step's place, still one step; cancelled, the step stays as it was. With no step to
    // amend, a group already open, or the guard refusing to go back, it isn't opened, and
    // tests false.
    struct AmendLatest
    {
    };
    static constexpr AmendLatest amendLatest{};
    class AtomicGroup
    {
    public:
        AtomicGroup(Document& document, std::string title, const EditPlace& place);
        AtomicGroup(Document& document, std::string title, const EditPlace& place, AmendLatest);
        ~AtomicGroup();
        AtomicGroup(const AtomicGroup&) = delete;
        AtomicGroup& operator=(const AtomicGroup&) = delete;

        // Whether it's open, to be kept or cancelled.
        explicit operator bool() const { return document_ != nullptr; }

        // Ends the group as one undo step, heard once.
        void keep();
        // Ends it with the song as it began, heard as no change. False, the group still open,
        // if the guard refuses; going out of scope then keeps it rather than leave it open.
        bool cancel();

    private:
        Document* document_; // none once kept or cancelled
        int depth_ = 0;      // the document's group depth with this group open
    };

    // Undoes or redoes a step, returning it, to say what was done and go back to where; or
    // nothing if there's no step to undo or redo.
    std::optional<EditStep> undo();
    std::optional<EditStep> redo();

    bool canUndo() const { return current_ > 0; }
    // The step undo would undo, if there's one.
    const EditStep* latestStep() const
    {
        return current_ > 0 && states_[current_].step ? &*states_[current_].step : nullptr;
    }

    // Which version of the song this is: another after every change, undo and redo included,
    // and edits in a group before it ends.
    std::uint64_t version() const { return songId_; }
    bool canRedo() const { return current_ + 1 < states_.size(); }

    // Whether the song differs from the version last saved or loaded; undoing back to that
    // version makes it unmodified again.
    // Edits in a group count at once, so a macro that edits and then quits is asked about them
    // (found in a code review, November 2026).
    bool modified() const { return songId_ != savedId_; }

    // Records that the song as it is now has been saved, to a file if given.
    void markSaved(std::optional<std::filesystem::path> file = std::nullopt);

    // How many steps can be undone (undolevels); the oldest go when there are more. Steps
    // that can be redone don't count.
    void setUndoLevels(std::size_t levels);

    // Called with playbackSong() after every change to it, by an edit, undo, redo or replace, or
    // an audition beginning, changing or ending, as when handing the engine each new snapshot.
    using Listener = std::function<void(const Song&)>;
    void setListener(Listener listener) { listener_ = std::move(listener); }

private:
    // A version of the song, and the step that made it (none for the first).
    struct State
    {
        Song::Parts parts;
        std::uint64_t id;
        std::optional<EditStep> step;
    };

    // Keeps the song as it is now as a new version, dropping any that could have been
    // redone and the oldest beyond the undo levels.
    void record(EditStep step);
    // Goes to a version, rebuilding the song from its parts, unless the guard refuses it.
    bool restore(std::size_t index);
    // Whether the guard lets the song become `after`, keeping its reason if not.
    bool allowed(const Song& after);
    void trim();
    // After every change: the preview made again, and the listener told, unless an atomic
    // group is open, which tells it as the outermost is kept.
    void changed();
    void publish();
    void refreshPreview();
    // After an audition changes what's heard: the listener told, or told as an atomic group's
    // kept.
    void auditionChanged();
    void releasePreview();
    void beginGroup(std::string title, const EditPlace& place, bool atomic);
    // Opens an atomic group from the song before the latest step, for it to replace; false,
    // changing nothing, if it can't.
    bool beginAmending(std::string title, const EditPlace& place);

    Song song_;
    Preview preview_;
    PreviewKind previewKind_ = PreviewKind::Recording;
    std::optional<Song> shown_; // the preview, while there is one
    Guard guard_;
    std::optional<std::string> refusal_;
    std::optional<std::filesystem::path> file_;
    std::optional<std::filesystem::path> importedFrom_;
    std::deque<State> states_;
    std::size_t current_ = 0;
    std::uint64_t songId_ = 0; // the song as it is now, a version's or one in a group
    std::uint64_t savedId_ = 0;
    std::size_t undoLevels_ = kDefaultUndoLevels;
    int groupDepth_ = 0;
    std::optional<EditStep> group_; // the step being grouped
    // As each open group began, innermost last.
    struct GroupStart
    {
        Song::Parts parts;   // the song
        std::uint64_t id;    // and its version
        bool atomic;         // whether the group is heard once, as it's kept
        bool unpublished;    // whether the listener had yet to hear the song
        bool amends = false; // whether it replaces the latest step
    };
    std::vector<GroupStart> groupStarts_;
    int atomicDepth_ = 0;      // the atomic groups open
    bool unpublished_ = false; // a change the listener has yet to hear, in an atomic group
    std::string lastInGroup_;  // the title of its last edit, for a group without one
    std::string mergeKey_;     // the latest step's, while it can be merged into
    Listener listener_;
};

} // namespace modal::core
