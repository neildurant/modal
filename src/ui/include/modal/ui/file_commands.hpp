// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/document.hpp>
#include <modal/core/recording_session.hpp>
#include <modal/core/song.hpp>
#include <modal/ui/commands.hpp>

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace modal::ui
{

struct OpenSong
{
    std::string title;    // empty for a song without one
    std::string name;     // the file's name, or Untitled and a number for a song without a file
    std::string location; // the file's folder, or Unsaved
    bool modified;
    bool imported = false;
};

struct OpenSongList
{
    std::vector<OpenSong> songs;
    std::size_t active = 0;
};

// The window's title for a song: its title and then its file, or the file alone where the song
// has no title, and [+] where it has unsaved changes.
std::string windowTitle(const core::Document& song);

// What the file commands need from the program: the system's file dialogs, quitting, and
// somewhere to show what happened.
class FileHost
{
public:
    virtual ~FileHost() = default;

    enum class FileKind : std::uint8_t
    {
        Song,   // a song to open: .modal, or a MIDI file to import
        Tracks, // either, to import tracks from into this song
        Midi,   // a MIDI file to export
        Config, // a config file, written by write-config
        DrumMap,
        DrumMapSave, // the save command confirms replacement in its comparison
    };

    // Asks for a file to open or to save to, suggesting one (beside the song's file, or the
    // file it was imported from, if it has one), and calls done with it, or with
    // nothing if the dialog was cancelled. done may be called later, on the program's own
    // thread, after other events, so the command has finished by then.
    using Chosen = std::function<void(std::optional<std::filesystem::path>)>;
    virtual void chooseOpen(Chosen done) = 0;
    virtual void chooseOpenFile(FileKind, const std::filesystem::path&, Chosen done)
    {
        chooseOpen(std::move(done));
    }
    virtual void chooseSave(FileKind kind, const std::filesystem::path& suggested, Chosen done) = 0;

    virtual void quit() = 0;

    using SongChosen = std::function<void(std::size_t)>;
    virtual void chooseSong(std::vector<OpenSong>, std::size_t, SongChosen) {}
    virtual void setOpenSongs(std::function<OpenSongList()>) {}
    virtual bool stopSongPlayback() { return true; }

    // The document has a new song, opened or new, to show from the start.
    virtual void songReplaced() = 0;

    // A song file opened or saved, for the recent list, an imported file it took the place
    // of, if any (decided 20 November 2026), and the song's title, which needn't be the
    // active song's when every song is saved.
    virtual void songUsed(const std::filesystem::path&, const std::optional<std::filesystem::path>&,
                          const std::string& /*title*/)
    {
    }

    // Before a save replaces a song file: keeps a backup of it (decided 23 November 2026),
    // returning why none could be made, or nothing.
    virtual std::string backUp(const std::filesystem::path&) { return {}; }

    // The songfolder setting's folder, if set: where a song without a file starts.
    virtual std::optional<std::filesystem::path> songsFolder() const { return std::nullopt; }

    // The importch10asdrums setting, for openFile().
    virtual bool importCh10AsDrums() const { return true; }

    // Before another song is shown, what the window keeps of the active one (its views and
    // places), opaque here; and, after, showing a song returned to with what was kept, or as
    // a new one if nothing was.
    virtual std::shared_ptr<void> leaveSong() { return nullptr; }
    virtual void returnToSong(std::shared_ptr<void> kept)
    {
        if (!kept)
            songReplaced();
    }

    // Which open song is shown, and that one has closed or been replaced, each by an id kept
    // for as long as it's open, for the jump list (decided 23 November 2026).
    virtual void songShown(std::uint64_t /*id*/) {}
    virtual void songClosed(std::uint64_t /*id*/) {}

    // Shows the outcome of a command finished after a dialog, as a command's result would be.
    virtual void report(const CommandResult& result) = 0;
};

// The file commands (decided in milestone 4, following Vim):
//
//   edit, e [FILE]     opens a song, or imports a MIDI file (.mid, .midi); with no file, the
//                      open picker; switches to an already open song
//   write, w [FILE]    saves the song, to its file or else through the save dialog; with a
//                      file, saves it there and makes that the song's file, refusing to write
//                      over another file unless write!
//   export [FILE]      writes a Standard MIDI File, through the save dialog if none is given;
//                      refusing to write over a file unless export!
//   new                opens another untitled song
//   song-select        chooses among the open songs
//   song-close[!]      closes the current song, with ! to discard changes
//   quit, q            quits; refused with unsaved changes, unless quit!
//   wq                 saves, then quits
//   write-all, wa      saves every song with changes, asking for a file for each new one
//   wqa, xa            saves every song with changes, then quits; qa quits as q does
//   song-open-copy FILE  opens a copy of FILE as a new song without a file
//
// A FILE without an extension is given .modal (or .mid for export). A relative FILE is in the
// song's folder (see songFolder), and ~ is the home folder.
std::span<const CommandInfo> fileCommands();

// Gives the registry file commands for the session's document. The session, its document
// and the host outlive the commands' use of them. Returns what names the open songs with
// unsaved changes, in the chooser's order, each by its title or else its file (or Untitled and
// a number), for the window's close question. home is what ~ stands for.
std::function<std::vector<std::string>()>
addFileCommands(CommandRegistry& registry, core::RecordingSession& recording, FileHost& host,
                std::optional<std::filesystem::path> home = std::nullopt);

// The window's question on closing with unsaved songs, named as addFileCommands' check names
// them (decided 23 November 2026): one song by name, several counted and named, up to a few.
std::string closingQuestion(const std::vector<std::string>& unsaved);

// Where a song's files typed with a relative path are (decided November 2026, rather than the
// program's current directory, which means little when it's started from a menu): the folder
// of the song's file, or of the file it was imported from; or else the home folder; or else
// the current directory.
std::filesystem::path songFolder(const core::Document& document,
                                 const std::optional<std::filesystem::path>& home,
                                 const std::optional<std::filesystem::path>& songs = std::nullopt);

// Opens a song file, or imports a MIDI file, into the document, replacing its song: whether
// it did, and what went wrong, or else the first warning and how many more, if any. With
// ch10AsDrums a MIDI file's tracks on channel 10 are made percussion (decided 20 December 2026),
// the only use made of the channel; a song file says which of its tracks are.
struct OpenResult
{
    bool opened = false;
    std::string message;
};
OpenResult openFile(core::Document& document, const std::filesystem::path& file, bool ch10AsDrums);

// The song a new song starts as: one empty track, Track 1 on channel 1, and the conductor's
// one section at 120 BPM in 4/4.
core::Song newSong();

// When Modal is ending unexpectedly, as for an exception nothing caught: saves a song with
// unsaved changes as recovered-STAMP.modal in the state directory, and leaves a note of it
// there for the next start (decided 17 November 2026, after a code review, so that such an
// end doesn't lose the work). The stamp tells one recovery from another, and must do in a
// file's name. Returns the file, or nothing if the song had no changes or couldn't be saved.
// Never throws.
std::optional<std::filesystem::path> writeRecovery(const core::Document& document,
                                                   const std::filesystem::path& stateDirectory,
                                                   std::string_view stamp) noexcept;

// At the start: what to say of a song recovered at the last end, once, or nothing.
std::optional<std::string> takeRecoveryNotice(const std::filesystem::path& stateDirectory);

} // namespace modal::ui
