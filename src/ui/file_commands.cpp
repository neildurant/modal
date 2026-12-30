// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/files.hpp>
#include <modal/core/smf.hpp>
#include <modal/core/song_file.hpp>
#include <modal/ui/config.hpp>
#include <modal/ui/file_commands.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace modal::ui
{

namespace
{

constexpr std::array<CommandInfo, 15> kFileCommands{{
    {.name = "edit",
     .description = "Open a song or MIDI file as a song of its own; with no file, choose one",
     .aliases = "e",
     .usage = "[FILE]",
     .bang = true,
     .choices = {Choices::File}},
    {.name = "write",
     .description = "Save the song, to its file or to FILE",
     .aliases = "w",
     .usage = "[FILE]",
     .bang = true,
     .choices = {Choices::File}},
    {.name = "export",
     .description = "Export the song as a Standard MIDI File",
     .usage = "[FILE]",
     .bang = true,
     .choices = {Choices::File}},
    {.name = "new", .description = "Start a new song", .bang = true},
    {.name = "quit", .description = "Quit", .aliases = "q qa", .bang = true},
    {.name = "wq", .description = "Save the song, then quit", .keys = false},
    {.name = "song-select", .description = "Select an open song"},
    {.name = "song-close", .description = "Close the current song", .bang = true},
    {.name = "song-save-as",
     .description = "Save the song as another file; with no file, choose one",
     .aliases = "saveas",
     .usage = "[FILE]",
     .bang = true,
     .choices = {Choices::File}},
    {.name = "song-next",
     .description = "Switch to the next open song, round to the first after the last",
     .count = true},
    {.name = "song-previous",
     .description = "Switch to the open song before, round to the last before the first",
     .count = true},
    {.name = "song-open-copy",
     .description = "Open a copy of FILE as a new song without a file, leaving FILE as it is",
     .usage = "FILE",
     .choices = {Choices::File}},
    {.name = "write-all",
     .description = "Save every song with unsaved changes, asking for a file for each new one",
     .aliases = "wa"},
    {.name = "wqa",
     .description = "Save every song with unsaved changes, then quit",
     .aliases = "xa",
     .keys = false},
    {.name = "song-go",
     .description = "Switch to the open song the jump list knows by ID",
     .usage = "ID",
     .keys = false,
     .palette = false},
}};

// The argument as a path: the rest of the line, without quotes around it, from a folder,
// given an extension if it has none.
std::optional<std::filesystem::path> fileArgument(std::string_view text, std::string_view extension,
                                                  const std::filesystem::path& folder,
                                                  const std::optional<std::filesystem::path>& home)
{
    const auto first = text.find_first_not_of(" \t");
    if (first == std::string_view::npos)
    {
        return std::nullopt;
    }
    text = text.substr(first, text.find_last_not_of(" \t") - first + 1);
    auto path = typedPath(text, folder, home);
    if (!path.has_extension())
    {
        path += utf8Path(extension);
    }
    return path;
}

std::string named(const std::filesystem::path& file)
{
    return utf8Text(file.filename());
}

// A file's extension in lower case, as .mid for Song.MID.
std::string lowerExtension(const std::filesystem::path& file)
{
    auto extension = utf8Text(file.extension());
    std::ranges::transform(extension, extension.begin(), [](char c)
                           { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; });
    return extension;
}

bool namesMidi(const std::filesystem::path& file)
{
    const auto extension = lowerExtension(file);
    return extension == ".mid" || extension == ".midi";
}

// Why a file's name is the wrong kind for what's being written to it, if it is: a song saved
// as Song.mid would be found not to be a MIDI file when opened again (found in a code review,
// November 2026).
std::optional<CommandResult> wrongKind(const std::filesystem::path& file, bool song)
{
    if (song && namesMidi(file))
    {
        return CommandResult::error(named(file) +
                                    " is a MIDI file's name: :export writes one, :w a song");
    }
    if (!song && lowerExtension(file) == ".modal")
    {
        return CommandResult::error(named(file) +
                                    " is a song's name: :w saves one, :export a MIDI file");
    }
    return std::nullopt;
}

// Whether writing to a file would write over another one.
bool overwrites(const std::filesystem::path& file, const std::optional<std::filesystem::path>& own)
{
    std::error_code error;
    if (!std::filesystem::exists(file, error))
    {
        return false;
    }
    return !own || !std::filesystem::equivalent(file, *own, error);
}

CommandResult unsaved(std::string_view command)
{
    return CommandResult::error("Unsaved changes: :w saves them, or :" + std::string{command} +
                                "! " + (command == "q" ? "quits anyway" : "discards them"));
}

std::filesystem::path absolutePath(const std::filesystem::path& file)
{
    std::error_code error;
    const auto absolute = std::filesystem::absolute(file, error);
    return error ? file : absolute;
}

bool sameFile(const std::filesystem::path& left, const std::filesystem::path& right)
{
    std::error_code error;
    if (std::filesystem::equivalent(left, right, error))
        return true;
    const auto leftPath = std::filesystem::weakly_canonical(absolutePath(left), error);
    if (error)
        return left == right;
    const auto rightPath = std::filesystem::weakly_canonical(absolutePath(right), error);
    return error ? left == right : leftPath == rightPath;
}

constexpr const char* kOthersUnsaved =
    "Other open songs have unsaved changes: :wqa saves them all and quits, or :song-select "
    "reaches them";

class FileCommands
{
public:
    FileCommands(core::RecordingSession& recording, FileHost& host,
                 std::optional<std::filesystem::path> home)
        : recording_(recording)
        , document_(recording.document())
        , host_(host)
        , home_(std::move(home))
    {
        songs_.push_back({nullptr, 1, nullptr, nextId_++});
    }

    CommandResult edit(const CommandCall& call)
    {
        if (const auto file = argument(call, ".modal"))
        {
            return opened(*file, call.bang);
        }
        host_.chooseOpen(
            [this, force = call.bang, activation = activation_](auto file)
            {
                if (file)
                {
                    host_.report(activation == activation_ ? opened(*file, force) : songChanged());
                }
            });
        return {};
    }

    // Saving: to FILE when given, or to the song's own file, or else to one chosen in the
    // picker, as saving as always does.
    CommandResult write(const CommandCall& call, bool thenQuit, bool saveAs = false)
    {
        if (const auto file = argument(call, ".modal"))
        {
            if (auto wrong = wrongKind(*file, true))
            {
                return *wrong;
            }
            if (!call.bang && overwrites(*file, document_.file()))
            {
                return CommandResult::error(named(*file) +
                                            " exists: :" + (saveAs ? "song-save-as! " : "w! ") +
                                            std::string{call.arguments} + " writes over it");
            }
            return saved(*file, thenQuit);
        }
        if (document_.file() && !saveAs)
        {
            return saved(*document_.file(), thenQuit);
        }
        const auto& imported = document_.importedFrom();
        auto suggested = document_.file() ? *document_.file()
                         : imported ? std::filesystem::path{*imported}.replace_extension(".modal")
                                    : std::filesystem::path{"Untitled.modal"};
        host_.chooseSave(FileHost::FileKind::Song, suggested,
                         [this, thenQuit, activation = activation_](auto file)
                         {
                             if (file)
                             {
                                 host_.report(activation == activation_ ? saved(*file, thenQuit)
                                                                        : songChanged());
                             }
                         });
        return {};
    }

    CommandResult exportMidi(const CommandCall& call)
    {
        if (const auto file = argument(call, ".mid"))
        {
            if (auto wrong = wrongKind(*file, false))
            {
                return *wrong;
            }
            if (!call.bang && overwrites(*file, std::nullopt))
            {
                return CommandResult::error(named(*file) + " exists: :export! " +
                                            std::string{call.arguments} + " writes over it");
            }
            return exported(*file);
        }
        const auto& file = document_.file() ? document_.file() : document_.importedFrom();
        auto suggested = file ? std::filesystem::path{*file}.replace_extension(".mid")
                              : std::filesystem::path{"Untitled.mid"};
        host_.chooseSave(FileHost::FileKind::Midi, suggested,
                         [this, activation = activation_](auto chosen)
                         {
                             if (chosen)
                             {
                                 host_.report(activation == activation_ ? exported(*chosen)
                                                                        : songChanged());
                             }
                         });
        return {};
    }

    CommandResult newSong(const CommandCall& call)
    {
        return activateNew(std::make_unique<core::Document>(ui::newSong()), call.bang);
    }

    CommandResult quit(const CommandCall& call)
    {
        if (!call.bang && otherModified())
            return CommandResult::error(std::string{kOthersUnsaved});
        if (document_.modified() && !call.bang)
        {
            return unsaved("q");
        }
        host_.quit();
        return {true};
    }

    bool otherModified() const
    {
        return std::ranges::any_of(songs_, [](const auto& song)
                                   { return song.document && song.document->modified(); });
    }

    OpenSongList openSongs() const
    {
        OpenSongList list{.songs = {}, .active = active_};
        list.songs.reserve(songs_.size());
        for (std::size_t i = 0; i < songs_.size(); ++i)
            list.songs.push_back(describe(i));
        return list;
    }

    CommandResult selectSong()
    {
        auto list = openSongs();
        host_.chooseSong(
            std::move(list.songs), list.active, [this, activation = activation_](auto index)
            { host_.report(activation == activation_ ? activate(index, false) : songChanged()); });
        return {true};
    }

    // Steps through the open songs in the chooser's order, going round at either end, as
    // there are usually only a few.
    CommandResult stepSong(int count, bool forward)
    {
        const auto open = songs_.size();
        if (open < 2)
            return {false, "Only one song is open", false, true};
        const auto steps = static_cast<std::size_t>(std::max(count, 1)) % open;
        const auto index = forward ? (active_ + steps) % open : (active_ + open - steps) % open;
        if (auto switched = activate(index, false); switched.refused)
            return switched;
        const auto reached = describe(active_);
        return {true,
                "Song " + std::to_string(active_ + 1) + " of " + std::to_string(open) + ": " +
                    (reached.title.empty() ? reached.name : reached.title),
                false};
    }

    CommandResult closeSong(const CommandCall& call)
    {
        if (document_.modified() && !call.bang)
            return unsaved("song-close");
        if (songs_.size() == 1)
            return activateNew(std::make_unique<core::Document>(ui::newSong()), true);
        return activate(active_ == 0 ? 1 : active_ - 1, true);
    }

    std::vector<std::string> unsavedSongs() const
    {
        std::vector<std::string> names;
        for (std::size_t i = 0; i < songs_.size(); ++i)
        {
            if (!at(i).modified())
                continue;
            auto song = describe(i);
            names.push_back(song.title.empty() ? std::move(song.name) : std::move(song.title));
        }
        return names;
    }

    // Saves every song with unsaved changes (decided 23 November 2026, following Vim's :wa):
    // those with files where they are, then each new one in turn, switching to it and asking
    // for a file, as :w does. Quits after, with thenQuit, once every song is saved.
    CommandResult saveAll(bool thenQuit)
    {
        if (auto refusal = recording_.fileOperationRefusal())
            return CommandResult::error(std::move(*refusal));
        Saves saves;
        std::vector<std::size_t> unnamed;
        for (std::size_t i = 0; i < songs_.size(); ++i)
        {
            auto& song = at(i);
            if (!song.modified())
                continue;
            if (!song.file())
            {
                unnamed.push_back(i);
                continue;
            }
            const auto file = *song.file();
            const auto kept = keep(song, file);
            if (!kept.error.empty())
                return CommandResult::error(savedSoFar(saves) + "Can't save " + named(file) + ": " +
                                            kept.error);
            ++saves.count;
            saves.last = named(file);
            if (kept.newFormat)
            {
                ++saves.newFormat;
                saves.format = std::max(saves.format, *kept.newFormat);
            }
            if (!kept.noBackup.empty() && saves.warning.empty())
                saves.warning = "no backup was made of " + named(file) + ": " + kept.noBackup;
        }
        if (unnamed.empty())
            return allSaved(saves, thenQuit);
        return nameNext(std::move(unnamed), std::move(saves), thenQuit);
    }

    // A copy of a file as a new song, without the file, as a backup is opened: saving asks
    // where, so the file is never written over by chance (decided 23 November 2026).
    CommandResult openCopy(const CommandCall& call)
    {
        if (auto refusal = recording_.fileOperationRefusal())
            return CommandResult::error(std::move(*refusal));
        const auto file = argument(call, ".modal");
        if (!file)
            return CommandResult::error("Name the file to open a copy of");
        auto song = std::make_unique<core::Document>();
        auto result = openFile(*song, *file, host_.importCh10AsDrums());
        if (!result.opened)
            return CommandResult::error(std::move(result.message));
        auto copy = song->underlying();
        song->replace(std::move(copy), std::nullopt);
        if (const auto switched = activateNew(std::move(song), soleUntouched()); switched.refused)
            return switched;
        if (!result.message.empty())
            return {true, std::move(result.message), true};
        return {true, "Opened a copy of " + named(*file) + " as a new song", false};
    }

    // Switches to the song with an id, as the jump list asks (decided 23 November 2026).
    CommandResult goToSong(std::string_view text)
    {
        std::uint64_t id = 0;
        const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), id);
        if (error != std::errc{} || end != text.data() + text.size())
            return CommandResult::error("song-go takes the number of an open song");
        for (std::size_t i = 0; i < songs_.size(); ++i)
        {
            if (songs_[i].id == id)
                return activate(i, false);
        }
        return CommandResult::error("That song isn't open now");
    }

    // Only one song, new and never touched, whose place a song opened can take.
    bool soleUntouched() const
    {
        return songs_.size() == 1 && !document_.file() && !document_.importedFrom() &&
               !document_.modified() && !document_.canUndo() && !document_.canRedo() &&
               document_.underlying() == ui::newSong();
    }

private:
    // What saving every song has done so far.
    struct Saves
    {
        std::size_t count = 0;
        std::string last;          // the last one's name
        std::string warning;       // the first
        std::size_t newFormat = 0; // how many went up to a later format
        int format = 0;            // the latest of those
    };

    // Asks for a file for the first new song with changes, shown while it's asked, and goes on
    // to the next once it's saved; stopping where a dialog is cancelled or a save fails.
    CommandResult nameNext(std::vector<std::size_t> unnamed, Saves saves, bool thenQuit)
    {
        const auto index = unnamed.front();
        unnamed.erase(unnamed.begin());
        if (auto switched = activate(index, false); switched.refused)
            return CommandResult::error(savedSoFar(saves) + switched.message);
        const auto& imported = document_.importedFrom();
        auto suggested = imported ? std::filesystem::path{*imported}.replace_extension(".modal")
                                  : std::filesystem::path{"Untitled.modal"};
        host_.chooseSave(
            FileHost::FileKind::Song, suggested,
            [this, unnamed = std::move(unnamed), saves = std::move(saves), thenQuit,
             activation = activation_](auto file) mutable
            {
                if (activation != activation_)
                {
                    host_.report(songChanged());
                    return;
                }
                if (!file)
                {
                    host_.report(
                        {false, savedSoFar(saves) + "This song isn't saved: :wa asks again", true});
                    return;
                }
                auto result = saved(*file, false);
                if (result.refused)
                {
                    result.message = savedSoFar(saves) + result.message;
                    host_.report(result);
                    return;
                }
                ++saves.count;
                saves.last = named(*file);
                if (result.warning && saves.warning.empty())
                    saves.warning = result.message;
                host_.report(unnamed.empty()
                                 ? allSaved(saves, thenQuit)
                                 : nameNext(std::move(unnamed), std::move(saves), thenQuit));
            });
        return {};
    }

    CommandResult allSaved(const Saves& saves, bool thenQuit)
    {
        if (thenQuit)
        {
            host_.quit();
            return {true};
        }
        if (saves.count == 0)
            return {false, "No songs have unsaved changes", false};
        const auto what = saves.count == 1 ? saves.last : std::to_string(saves.count) + " songs";
        return savedMessage(what,
                            saves.newFormat == 0 ? std::string{}
                            : saves.count == 1   ? "now"
                                                 : std::to_string(saves.newFormat) + " now",
                            saves.format, saves.warning);
    }

    static std::string savedSoFar(const Saves& saves)
    {
        return saves.count == 0   ? std::string{}
               : saves.count == 1 ? "Saved " + saves.last + ". "
                                  : "Saved " + std::to_string(saves.count) + " songs. ";
    }

    // What was saved, whether that took it to a later format ("now", or "2 now" of several) and
    // which, the latest where several went to different ones,
    // and what went wrong besides.
    static CommandResult savedMessage(const std::string& what, const std::string& now, int format,
                                      const std::string& warning)
    {
        auto message = "Saved " + what;
        if (!now.empty())
            message += ", " + now + " in format " + std::to_string(format) +
                       ", which older versions of Modal can't read";
        if (!warning.empty())
            return {true, message + ", but " + warning, true};
        return {true, std::move(message), false};
    }

    core::Document& at(std::size_t index)
    {
        return index == active_ ? document_ : *songs_[index].document;
    }

    struct SongSlot
    {
        std::unique_ptr<core::Document> document;
        std::size_t number;
        std::shared_ptr<void> place = nullptr; // the window's views of it while inactive
        // Which song it is for the jump list, new when another song takes its place.
        std::uint64_t id = 0;
    };

    const core::Document& at(std::size_t index) const
    {
        return index == active_ ? document_ : *songs_[index].document;
    }

    OpenSong describe(std::size_t index) const
    {
        const auto& song = at(index);
        const auto& file = song.file() ? song.file() : song.importedFrom();
        const auto& title = song.underlying().title;
        if (!file)
        {
            return {title, "Untitled " + std::to_string(songs_[index].number), "Unsaved",
                    song.modified()};
        }
        const auto location = utf8Text(absolutePath(*file).lexically_normal().parent_path());
        return {title, named(*file), location, song.modified(), !song.file().has_value()};
    }

    std::optional<std::size_t> openedFile(const std::filesystem::path& file,
                                          bool includeImports) const
    {
        for (std::size_t i = 0; i < songs_.size(); ++i)
        {
            const auto& song = at(i);
            const auto& source = includeImports && !song.file() ? song.importedFrom() : song.file();
            if (source && sameFile(file, *source))
                return i;
        }
        return std::nullopt;
    }

    static CommandResult songChanged()
    {
        return CommandResult::error("The active song changed. Open the chooser again");
    }

    std::optional<CommandResult> beforeChange() const
    {
        if (auto refusal = recording_.fileOperationRefusal())
            return CommandResult::error(std::move(*refusal));
        if (!document_.canSwitchSong())
            return CommandResult::error("Finish the current edit before changing songs");
        if (!host_.stopSongPlayback())
            return CommandResult::error("The engine is busy. Try switching songs again");
        return std::nullopt;
    }

    void changedSong()
    {
        ++activation_;
        host_.songReplaced();
    }

    CommandResult activate(std::size_t index, bool closeCurrent)
    {
        if (index >= songs_.size())
            return songChanged();
        if (index == active_)
            return {};
        if (auto refusal = beforeChange())
            return *refusal;
        const auto previous = active_;
        auto leaving = closeCurrent ? nullptr : host_.leaveSong();
        document_.swapSong(*songs_[index].document);
        songs_[previous].document = std::move(songs_[index].document);
        songs_[previous].place = std::move(leaving);
        auto returning = std::move(songs_[index].place);
        active_ = index;
        if (closeCurrent)
        {
            host_.songClosed(songs_[previous].id);
            songs_.erase(songs_.begin() + static_cast<std::ptrdiff_t>(previous));
            if (previous < index)
                --active_;
        }
        ++activation_;
        host_.returnToSong(std::move(returning));
        host_.songShown(songs_[active_].id);
        return {true};
    }

    CommandResult activateNew(std::unique_ptr<core::Document> song, bool replace)
    {
        if (!replace)
            songs_.reserve(songs_.size() + 1);
        if (auto refusal = beforeChange())
            return *refusal;
        auto leaving = replace ? nullptr : host_.leaveSong();
        document_.swapSong(*song);
        if (!replace)
        {
            songs_[active_].document = std::move(song);
            songs_[active_].place = std::move(leaving);
            active_ = songs_.size();
            songs_.push_back({nullptr, nextNumber_++, nullptr, nextId_++});
        }
        else
        {
            // Another song in its place: the places in the one replaced go with it.
            host_.songClosed(songs_[active_].id);
            songs_[active_].id = nextId_++;
        }
        changedSong();
        host_.songShown(songs_[active_].id);
        return {true};
    }

    std::optional<std::filesystem::path> argument(const CommandCall& call,
                                                  std::string_view extension) const
    {
        return fileArgument(call.arguments, extension,
                            songFolder(document_, home_, host_.songsFolder()), home_);
    }

    CommandResult opened(const std::filesystem::path& file, bool force)
    {
        if (auto refusal = recording_.fileOperationRefusal())
        {
            return CommandResult::error(std::move(*refusal));
        }
        if (const auto existing = openedFile(file, true);
            existing && (!force || *existing != active_))
        {
            const auto switched = activate(*existing, force);
            if (switched.refused)
                return switched;
            host_.songUsed(document_.file() ? *document_.file() : file, std::nullopt,
                           document_.underlying().title);
            return {true, "Opened " + named(file), false};
        }
        auto song = std::make_unique<core::Document>();
        auto result = openFile(*song, file, host_.importCh10AsDrums());
        if (!result.opened)
        {
            return CommandResult::error(std::move(result.message));
        }
        if (const auto switched = activateNew(std::move(song), force || soleUntouched());
            switched.refused)
            return switched;
        host_.songUsed(file, std::nullopt, document_.underlying().title);
        if (!result.message.empty())
        {
            return {true, std::move(result.message), true}; // opened, with a warning
        }
        return {true, "Opened " + named(file), false};
    }

    CommandResult saved(const std::filesystem::path& file, bool thenQuit)
    {
        if (auto refusal = recording_.fileOperationRefusal())
        {
            return CommandResult::error(std::move(*refusal));
        }
        if (auto wrong = wrongKind(file, true)) // from a dialog too
        {
            return *wrong;
        }
        if (const auto existing = openedFile(file, false); existing && *existing != active_)
            return CommandResult::error(named(file) + " is already open in another song");
        const auto kept = keep(document_, file);
        if (!kept.error.empty())
            return CommandResult::error("Can't save " + named(file) + ": " + kept.error);
        if (thenQuit)
        {
            if (otherModified())
                return CommandResult::error("Saved " + named(file) + ". " + kOthersUnsaved);
            host_.quit();
        }
        return savedMessage(named(file), kept.newFormat ? "now" : "", kept.newFormat.value_or(0),
                            kept.noBackup.empty() ? "" : "no backup was made: " + kept.noBackup);
    }

    // Saves a song, open or not, to a file: the file as it was kept as a backup first, the
    // save going ahead without one so a full state directory can't stop work being kept.
    struct Kept
    {
        std::string error;            // why it couldn't be saved, or nothing
        std::string noBackup;         // why no backup was made, or nothing
        std::optional<int> newFormat; // the one it's now in, its own file having been in an earlier
    };

    Kept keep(core::Document& song, const std::filesystem::path& file)
    {
        Kept kept;
        if (std::error_code error; std::filesystem::is_regular_file(file, error))
            kept.noBackup = host_.backUp(file);
        const auto before = song.file() == file ? core::songFileFormat(file) : std::nullopt;
        kept.error = core::writeSongFile(song.underlying(), file);
        if (!kept.error.empty())
            return kept;
        if (const int now = core::formatFor(song.underlying()); before && *before < now)
            kept.newFormat = now;
        // A MIDI file imported and now saved as a song gives the song its place in the list.
        std::optional<std::filesystem::path> imported;
        if (!song.file())
            imported = song.importedFrom();
        song.markSaved(file);
        host_.songUsed(file, imported, song.underlying().title);
        return kept;
    }

    CommandResult exported(const std::filesystem::path& file)
    {
        if (auto refusal = recording_.fileOperationRefusal())
        {
            return CommandResult::error(std::move(*refusal));
        }
        if (auto wrong = wrongKind(file, false))
        {
            return *wrong;
        }
        const auto result = core::exportSmfFile(document_.underlying(), file);
        if (!result.error.empty())
        {
            return CommandResult::error("Can't export " + named(file) + ": " + result.error);
        }
        return {false, "Exported " + named(file), false};
    }

    core::RecordingSession& recording_;
    core::Document& document_;
    FileHost& host_;
    std::optional<std::filesystem::path> home_;
    // A null document marks the active slot, which uses the workspace's stable document.
    std::vector<SongSlot> songs_;
    std::size_t active_ = 0;
    std::size_t nextNumber_ = 2;
    std::uint64_t nextId_ = 1;
    std::uint64_t activation_ = 0;
};

} // namespace

std::span<const CommandInfo> fileCommands()
{
    return kFileCommands;
}

std::string windowTitle(const core::Document& song)
{
    // The title is what the song is known by, and the file tells copies apart.
    const auto& file = song.file();
    const auto& imported = song.importedFrom();
    const auto& title = song.underlying().title;
    std::string name;
    if (title.empty())
    {
        name = file       ? named(*file)
               : imported ? named(*imported) + " (imported)"
                          : std::string{"Untitled"};
    }
    else
    {
        name = title + " (" +
               (file       ? named(*file)
                : imported ? named(*imported) + ", imported"
                           : std::string{"unsaved"}) +
               ")";
    }
    return name + (song.modified() ? " [+]" : "") + " – Modal";
}

std::string closingQuestion(const std::vector<std::string>& unsaved)
{
    if (unsaved.size() == 1)
        return unsaved.front() + " has changes not saved. Save them before closing?";
    constexpr std::size_t kNamed = 4;
    const auto named = std::min(unsaved.size(), kNamed);
    std::string list;
    for (std::size_t i = 0; i < named; ++i)
    {
        if (i > 0)
            list += i + 1 == named && named == unsaved.size() ? " and " : ", ";
        list += unsaved[i];
    }
    if (named < unsaved.size())
        list += " and " + std::to_string(unsaved.size() - named) + " more";
    return std::to_string(unsaved.size()) + " songs have changes not saved: " + list +
           ". Save them all before closing?";
}

std::function<std::vector<std::string>()> addFileCommands(CommandRegistry& registry,
                                                          core::RecordingSession& recording,
                                                          FileHost& host,
                                                          std::optional<std::filesystem::path> home)
{
    // Kept as long as the registry runs them.
    auto commands = std::make_shared<FileCommands>(recording, host, std::move(home));
    host.setOpenSongs([commands] { return commands->openSongs(); });
    // Check before opening a dialog too; the callbacks above check again, as recording can
    // start while a dialog is waiting for its answer.
    const auto add = [&](const CommandInfo& info, auto run)
    {
        registry.add(info,
                     [&recording, run](const CommandCall& call)
                     {
                         if (auto refusal = recording.fileOperationRefusal())
                         {
                             return CommandResult::error(std::move(*refusal));
                         }
                         return run(call);
                     });
    };
    add(kFileCommands[0], [commands](const CommandCall& call) { return commands->edit(call); });
    add(kFileCommands[1],
        [commands](const CommandCall& call) { return commands->write(call, false); });
    add(kFileCommands[2],
        [commands](const CommandCall& call) { return commands->exportMidi(call); });
    add(kFileCommands[3], [commands](const CommandCall& call) { return commands->newSong(call); });
    add(kFileCommands[4], [commands](const CommandCall& call) { return commands->quit(call); });
    add(kFileCommands[5],
        [commands](const CommandCall& call) { return commands->write(call, true); });
    add(kFileCommands[6], [commands](const CommandCall&) { return commands->selectSong(); });
    add(kFileCommands[7],
        [commands](const CommandCall& call) { return commands->closeSong(call); });
    add(kFileCommands[8],
        [commands](const CommandCall& call) { return commands->write(call, false, true); });
    add(kFileCommands[9],
        [commands](const CommandCall& call) { return commands->stepSong(call.count, true); });
    add(kFileCommands[10],
        [commands](const CommandCall& call) { return commands->stepSong(call.count, false); });
    add(kFileCommands[11],
        [commands](const CommandCall& call) { return commands->openCopy(call); });
    add(kFileCommands[12], [commands](const CommandCall&) { return commands->saveAll(false); });
    add(kFileCommands[13], [commands](const CommandCall&) { return commands->saveAll(true); });
    add(kFileCommands[14],
        [commands](const CommandCall& call) { return commands->goToSong(call.arguments); });
    return [commands] { return commands->unsavedSongs(); };
}

std::filesystem::path songFolder(const core::Document& document,
                                 const std::optional<std::filesystem::path>& home,
                                 const std::optional<std::filesystem::path>& songs)
{
    // The song's own folder first, its context outweighing the usual one (decided 20 November
    // 2026), then the Songs folder, then home.
    if (const auto& file = document.file() ? document.file() : document.importedFrom())
    {
        return file->parent_path();
    }
    if (songs)
    {
        return *songs;
    }
    if (home)
    {
        return *home;
    }
    std::error_code error;
    return std::filesystem::current_path(error);
}

OpenResult openFile(core::Document& document, const std::filesystem::path& file, bool ch10AsDrums)
{
    if (namesMidi(file))
    {
        auto result = core::importSmfFile(file);
        if (!result.song)
        {
            return {false, "Can't import " + named(file) + ": " + result.error};
        }
        auto& song = *result.song;
        const std::vector<std::shared_ptr<const core::Track>> tracks{song.tracks().begin(),
                                                                     song.tracks().end()};
        for (const auto& track : tracks)
        {
            if (ch10AsDrums && track->channel == 10)
            {
                song.updateTrack(track->id(),
                                 [](core::Track& edited) { edited.setPercussion(true); });
            }
        }
        document.replace(std::move(song), std::nullopt, file);
        if (result.warnings.empty())
        {
            return {true, {}};
        }
        return {true, named(file) + ": " + result.warnings.front() +
                          (result.warnings.size() > 1
                               ? " (and " + std::to_string(result.warnings.size() - 1) + " more)"
                               : std::string{})};
    }
    auto result = core::readSongFile(file);
    if (!result.song)
    {
        return {false, "Can't open " + result.error};
    }
    document.replace(std::move(*result.song), file);
    if (result.warnings.empty())
    {
        return {true, {}};
    }
    return {true, named(file) + ": " + result.warnings.front() +
                      (result.warnings.size() > 1
                           ? " (and " + std::to_string(result.warnings.size() - 1) + " more)"
                           : std::string{})};
}

core::Song newSong()
{
    core::Song song;
    song.addTrack("Track 1");
    return song;
}

namespace
{
constexpr std::string_view kRecoveryNote = "recovered";
} // namespace

std::optional<std::filesystem::path> writeRecovery(const core::Document& document,
                                                   const std::filesystem::path& stateDirectory,
                                                   std::string_view stamp) noexcept
{
    try
    {
        if (!document.modified())
        {
            return std::nullopt;
        }
        std::error_code ignored;
        std::filesystem::create_directories(stateDirectory, ignored);
        const auto file = stateDirectory / utf8Path("recovered-" + std::string{stamp} + ".modal");
        if (!core::writeSongFile(document.underlying(), file).empty())
        {
            return std::nullopt;
        }
        const auto name = utf8Text(file);
        static_cast<void>(core::writeFileAtomically(
            stateDirectory / kRecoveryNote,
            {reinterpret_cast<const std::uint8_t*>(name.data()), name.size()}));
        return file;
    }
    catch (...)
    {
        return std::nullopt;
    }
}

std::optional<std::string> takeRecoveryNotice(const std::filesystem::path& stateDirectory)
{
    const auto note = stateDirectory / kRecoveryNote;
    std::string name;
    {
        std::ifstream in{note, std::ios::binary};
        if (!in)
        {
            return std::nullopt;
        }
        name.assign(std::istreambuf_iterator<char>{in}, std::istreambuf_iterator<char>{});
    }
    std::error_code ignored;
    std::filesystem::remove(note, ignored);
    if (name.empty())
    {
        return std::nullopt;
    }
    return "Modal ended unexpectedly last time: the song's unsaved changes are in " + name +
           " (:e opens it)";
}

} // namespace modal::ui
