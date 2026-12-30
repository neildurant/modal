// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/core/tick.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modal::core
{

// The native song format: plain text to read, diff and keep in version control, one event a
// line, grouped by section, with every position relative to its section in the bars that
// apply there (see docs/design.md, File formats).
//
//   modal-song 3 modal=0.1.0
//   song "Untitled" ppqn=960
//   track 1 "Bass" ch=1 port="Pro-800"
//
//   section "Intro" bars=4
//     meter 1:1:0 4/4
//     tempo 1:1:0 120
//     label 3:1:0 "fix this fill"
//     track 1
//       1:1:0 note E1 v=96 len=1/8

// The format songs are written in. It goes up when a song may hold something the Modal before
// couldn't read, and every earlier format is still read, a sample of each being kept in
// tests/fixtures/formats. A song in a later one is refused, as opening it without what isn't
// known would lose that on saving. This is the latest; a song is written in the lowest format that
// has what it uses, from 3 (decided 29 December 2026), so that simple ones still open in an older
// Modal. Format 4 adds a track's leading range.
inline constexpr int kSongFormat = 4;

// The format a song is written in.
int formatFor(const Song& song);

struct SongReadResult
{
    std::optional<Song> song; // none if the file couldn't be read
    std::string error;        // why, naming the line, when there's no song
    // What was put right in reading it: chord objects on a percussion track, which can't
    // have both, made notes (decided 17 December 2026).
    std::vector<std::string> warnings = {};
};

// Writes a song in the native format.
std::string writeSong(const Song& song);

// Reads a song at the given resolution; a file at another is rescaled. Anything wrong in the
// file stops it being read, with the line given, so nothing is lost without a word.
SongReadResult readSong(std::string_view text, Ppqn ppqn = kPpqn);

// An event but for its time, as the format writes it: cc 7 100, program 5, bend -200, pressure 60,
// polypressure C4 60, sysex F0 7D 01 F7, or text, copyright, instrument, lyric or cue with its
// words in quotes. Notes aren't read here, needing a time and resolution. Says why if it can't.
struct EventParseResult
{
    std::optional<EventData> data;
    std::string error;
};
EventParseResult parseEvent(std::string_view text);

// Writes a song to a file, writing a temporary file beside it first and then renaming it, so
// a failed save never leaves half a file. Returns an error message, or an empty string.
std::string writeSongFile(const Song& song, const std::filesystem::path& path);

// The format a file says it's in, without reading the rest; none if it isn't a Modal song.
std::optional<int> songFileFormat(const std::filesystem::path& path);

SongReadResult readSongFile(const std::filesystem::path& path, Ppqn ppqn = kPpqn);

} // namespace modal::core
