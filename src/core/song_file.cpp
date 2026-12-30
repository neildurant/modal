// SPDX-License-Identifier: GPL-3.0-or-later

#include "text_format.hpp"

#include <modal/core/files.hpp>
#include <modal/core/note_fraction.hpp>
#include <modal/core/pitch.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/song_file.hpp>
#include <modal/core/takes.hpp>
#include <modal/core/version.hpp>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <numeric>
#include <set>
#include <span>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace modal::core
{

namespace
{

using textFormat::parseInteger;
using textFormat::quotedText;
using textFormat::Token;
using textFormat::tokenize;

// The formats before the compatibility policy: songs without takes, and with them.
constexpr int kPlainVersion = 1;
constexpr int kTakesVersion = 2;
// After an event's values, for one that's muted.
constexpr std::string_view kMuted = "muted";
constexpr auto kOldTakes = "this song uses the old take format, which cannot be opened";
constexpr std::uintmax_t kMaxFileSize = 256u * 1024 * 1024;
constexpr std::int64_t kMaxPpqn = std::int64_t{1} << 20;

// A note length is written as a note fraction when its denominator divides this (down to
// 1/256 notes and their triplets), and otherwise in ticks.
constexpr std::int64_t kFractionDenominators = 768;

constexpr std::string_view kHexDigits = "0123456789ABCDEF";

// Writing.

// The words for the rules at joins between takes, in JoinRule's order.
constexpr std::array<std::string_view, 9> kJoinRuleWords{
    "retrigger",     "tie",   "keep-outgoing", "held", "outgoing-release",
    "incoming-only", "carry", "entry",         "next"};

std::string positionText(const MeterMap& meter, Tick tick)
{
    const auto position = meter.toBarBeatTick(tick);
    return std::to_string(position.bar) + ":" + std::to_string(position.beat) + ":" +
           std::to_string(position.tick);
}

std::string signatureText(TimeSignature signature)
{
    return std::to_string(signature.numerator) + "/" + std::to_string(signature.denominator);
}

std::string signedText(std::int64_t value)
{
    return (value > 0 ? "+" : "") + std::to_string(value);
}

std::string lengthText(Tick duration, Ppqn ppqn)
{
    if (duration > 0)
    {
        const NoteFraction fraction{duration, ppqn.whole()};
        if (kFractionDenominators % fraction.denominator() == 0)
        {
            return toString(fraction);
        }
    }
    return std::to_string(duration);
}

constexpr std::array<std::pair<MetaText::Kind, std::string_view>, 5> kTextKinds{{
    {MetaText::Kind::Text, "text"},
    {MetaText::Kind::Copyright, "copyright"},
    {MetaText::Kind::InstrumentName, "instrument"},
    {MetaText::Kind::Lyric, "lyric"},
    {MetaText::Kind::CuePoint, "cue"},
}};

struct EventText
{
    Ppqn ppqn;

    std::string operator()(const Note& note) const
    {
        std::string text = "note " + pitchName(note.pitch) + " v=" + std::to_string(note.velocity) +
                           " len=" + lengthText(note.duration, ppqn);
        if (note.releaseVelocity != 64)
        {
            text += " rel=" + std::to_string(note.releaseVelocity);
        }
        return text;
    }
    std::string operator()(const ControlChange& cc) const
    {
        return "cc " + std::to_string(cc.controller) + " " + std::to_string(cc.value);
    }
    std::string operator()(const ProgramChange& program) const
    {
        return "program " + std::to_string(program.program);
    }
    std::string operator()(const PitchBend& bend) const
    {
        return "bend " + std::to_string(bend.value);
    }
    std::string operator()(const ChannelPressure& pressure) const
    {
        return "pressure " + std::to_string(pressure.value);
    }
    std::string operator()(const PolyPressure& pressure) const
    {
        return "polypressure " + pitchName(pressure.pitch) + " " + std::to_string(pressure.value);
    }
    std::string operator()(const SysEx& sysex) const
    {
        std::string text = "sysex";
        for (const auto byte : *sysex.bytes)
        {
            text += ' ';
            text += kHexDigits[byte >> 4];
            text += kHexDigits[byte & 0xF];
        }
        return text;
    }
    std::string operator()(const MetaText& meta) const
    {
        const auto it = std::ranges::find(kTextKinds, meta.kind,
                                          &std::pair<MetaText::Kind, std::string_view>::first);
        return std::string{it->second} + " " + quotedText(*meta.text);
    }
};

// D dorian, with the degrees of a scale that isn't built in, so the song reads the same where
// the modalrc doesn't define it: D "hijaz" degrees="1 b2 3 4 5 b6 b7".
std::string keyText(const std::optional<Key>& key)
{
    if (!key)
    {
        return "none";
    }
    const auto* builtIn = findScale(key->scale.name, builtInScales());
    if (builtIn && builtIn->name == key->scale.name && builtIn->steps == key->scale.steps)
    {
        return key->text();
    }
    return key->tonicName + " " + quotedText(key->scale.name) +
           " degrees=" + quotedText(degreesText(key->scale.steps));
}

constexpr std::array<std::string_view, 3> kWhens{"off", "recording", "always"};
constexpr std::array<std::string_view, 3> kModes{"none", "countin", "preroll"};

// Reading.

// A tempo in BPM, decimals allowed, from 1 to 1000.
std::optional<Tempo> parseBpm(std::string_view text)
{
    double bpm = 0;
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), bpm);
    if (error != std::errc{} || end != text.data() + text.size() || !(bpm >= 1 && bpm <= 1000))
    {
        return std::nullopt;
    }
    return Tempo::fromBpm(bpm);
}

std::optional<BarBeatTick> parsePosition(std::string_view text)
{
    const auto first = text.find(':');
    const auto second = first == std::string_view::npos ? first : text.find(':', first + 1);
    if (second == std::string_view::npos)
    {
        return std::nullopt;
    }
    constexpr auto kMax = std::numeric_limits<std::int32_t>::max();
    const auto bar = parseInteger(text.substr(0, first), 1, kMax);
    const auto beat = parseInteger(text.substr(first + 1, second - first - 1), 1, kMax);
    const auto tick = parseInteger(text.substr(second + 1), 0, kMax);
    if (!bar || !beat || !tick || text.find('+') != std::string_view::npos)
    {
        return std::nullopt;
    }
    return BarBeatTick{*bar, *beat, *tick};
}

// A setting's name and value, as in ch=10; a token without = is a flag, with no value.
struct Setting
{
    std::string_view name;
    std::optional<std::string_view> value;
};

Setting settingOf(const Token& token)
{
    const std::string_view text = token.text;
    const auto equals = text.find('=');
    if (equals == std::string_view::npos)
    {
        return {text, std::nullopt};
    }
    return {text.substr(0, equals), text.substr(equals + 1)};
}

class Reader
{
public:
    SongReadResult read(std::string_view text);
    EventParseResult event(std::string_view text);

private:
    bool fail(const std::string& message) { return failAt(line_, message); }
    bool failAt(int line, const std::string& message)
    {
        if (error_.empty())
        {
            error_ = "line " + std::to_string(line) + ": " + message;
        }
        return false;
    }

    bool readLine(std::span<const Token> tokens);
    bool readVersion(std::span<const Token> tokens);
    bool readSong(std::span<const Token> tokens);
    bool readMetronome(std::span<const Token> tokens);
    bool readCountIn(std::span<const Token> tokens, bool playback);
    bool readRecord(std::span<const Token> tokens);
    bool readTempoStrip(std::span<const Token> tokens);
    bool readRange(Song& song, bool loop);
    bool readTrack(std::span<const Token> tokens);
    bool readDrumMap(std::span<const Token> tokens);
    bool readSection(std::span<const Token> tokens);
    bool readMeter(std::span<const Token> tokens);
    bool readTempo(std::span<const Token> tokens);
    bool readTempoRamp(std::span<const Token> tokens);
    bool readKey(std::span<const Token> tokens);
    bool readChord(std::span<const Token> tokens);
    bool readLabel(std::span<const Token> tokens);
    bool readMark(std::span<const Token> tokens);
    bool readBlock(std::span<const Token> tokens);
    bool readEvent(std::span<const Token> tokens);
    bool readRamp(std::span<const Token> tokens);
    bool readTake(std::span<const Token> tokens);
    bool readComp(std::span<const Token> tokens);
    bool readJoin(std::span<const Token> tokens);
    std::optional<EventData> eventData(std::span<const Token> tokens);

    // Ends the conductor's part of the section, ready for the tracks.
    bool closeConductor();
    // Ends the track block being read, and the section.
    bool closeBlock();
    bool closeSection();

    std::optional<Tick> tickAt(const MeterMap& meter, std::string_view text);
    std::optional<TimeSignature> signature(std::string_view text);
    std::optional<std::uint8_t> byteValue(std::string_view text, std::string_view what);
    std::optional<std::uint8_t> pitch(std::string_view text);
    std::optional<Tick> length(std::string_view text);

    enum class Stage : std::uint8_t
    {
        Version,
        Song,
        Header,
        Sections,
    };

    struct Pending
    {
        int line;
        Tick tick;
    };

    struct OpenSection
    {
        int line = 0;
        std::string name;
        std::optional<std::string> colour;
        std::int64_t bars = 0;
        std::optional<MeterMap> meter;
        bool meterClosed = false;                           // by a tempo, label or track line
        std::vector<std::pair<Pending, TempoChange>> tempo; // muted, or not, as written
        std::vector<std::pair<int, TempoRamp>> tempoRamps;  // with their lines
        std::vector<std::pair<Pending, KeyChange>> keys;
        std::vector<std::pair<Pending, std::string>> labels;
        std::vector<std::pair<int, Mark>> marks; // with their lines
        std::optional<Section> section;          // once the conductor's part is complete
        std::set<TrackId> blocks;
    };

    struct OpenBlock
    {
        TrackId id;
        std::optional<MeterMap> meter;
        EventList events; // a plain part's, before any take line
        std::vector<ControllerRamp> ramps;
        std::vector<ChordObject> chords;
        std::vector<Take> takes; // once one is open, the events read go into the last
        std::vector<TakeRange> comp;
        std::vector<JoinChoice> joins;
        // A plain part's take, from its track line: a number, or zero for a new one, and its
        // colour. Without them, a plain part's events are a new take in the first colour.
        std::uint32_t take = 0;
        std::uint8_t colour = 0;
        bool hasTake = false;
    };

    int line_ = 0;
    int version_ = kPlainVersion;
    std::string error_;
    Stage stage_ = Stage::Version;
    Ppqn ppqn_ = kPpqn;
    std::string title_;
    std::uint32_t nextTake_ = 1;
    MetronomeSettings metronome_;
    CountInSettings countIn_;
    CountInSettings playbackLeadIn_ = kDefaultPlaybackLeadIn;
    bool repeatPlaybackLeadIn_ = false;
    bool repeatRecordingLeadIn_ = false;
    RecordMode recordMode_ = RecordMode::Replace;
    std::optional<TempoStrip> arrangeTempoStrip_;
    std::optional<TempoStrip> rollTempoStrip_;
    std::size_t tempoStripLine_ = 0; // where it was read, as the song has one
    // The punch and loop lines, read once the song's sections are known, as they name them.
    struct RangeLine
    {
        int line = 0;
        std::vector<Token> tokens;
    };
    RangeLine punchLine_;
    RangeLine loopLine_;
    std::vector<Track> tracks_;
    std::optional<bool> percussionSaid_; // whether the last track's line said
    std::vector<Section> sections_;
    std::optional<OpenSection> section_;
    std::optional<OpenBlock> block_;
    std::set<char> marked_; // the letters marked so far, which mark one place in the song
};

SongReadResult Reader::read(std::string_view text)
{
    SongReadResult result;
    std::vector<Token> tokens;
    while (!text.empty() && error_.empty())
    {
        ++line_;
        const auto newline = text.find('\n');
        auto line = text.substr(0, newline);
        text.remove_prefix(newline == std::string_view::npos ? text.size() : newline + 1);
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        const auto first = line.find_first_not_of(" \t");
        if (first == std::string_view::npos || line[first] == '"')
        {
            continue; // a blank line or a comment
        }
        tokens.clear();
        if (const auto broken = tokenize(line, tokens); !broken.empty())
        {
            fail(broken);
            break;
        }
        readLine(tokens);
    }
    if (error_.empty())
    {
        ++line_;
        if (stage_ != Stage::Sections)
        {
            fail(stage_ == Stage::Version ? "not a Modal song: it's empty"
                                          : "the song has no sections");
        }
        else
        {
            closeSection();
        }
    }
    if (!error_.empty())
    {
        result.error = error_;
        return result;
    }
    result.song.emplace(ppqn_, std::move(tracks_), std::move(sections_), nextTake_);
    result.song->title = std::move(title_);
    result.song->metronome = std::move(metronome_);
    result.song->countIn = countIn_;
    result.song->playbackLeadIn = playbackLeadIn_;
    result.song->repeatPlaybackLeadIn = repeatPlaybackLeadIn_;
    result.song->repeatRecordingLeadIn = repeatRecordingLeadIn_;
    result.song->recordMode = recordMode_;
    result.song->arrangeTempoStrip = arrangeTempoStrip_;
    result.song->rollTempoStrip = rollTempoStrip_;
    if ((punchLine_.line != 0 && !readRange(*result.song, false)) ||
        (loopLine_.line != 0 && !readRange(*result.song, true)))
    {
        result.song.reset();
        result.error = error_;
    }
    return result;
}

bool Reader::readLine(std::span<const Token> tokens)
{
    const auto& word = tokens[0].text;
    if (stage_ == Stage::Version)
    {
        return readVersion(tokens);
    }
    if (stage_ == Stage::Song)
    {
        return word == "song" ? readSong(tokens) : fail("the song line should come second");
    }
    if (!tokens[0].quoted && !word.empty() && word[0] >= '0' && word[0] <= '9')
    {
        return readEvent(tokens);
    }
    if (word == "section")
    {
        return readSection(tokens);
    }
    if (word == "ramp")
    {
        return readRamp(tokens);
    }
    if (word == "chord")
    {
        return readChord(tokens);
    }
    if (word == "take")
    {
        return readTake(tokens);
    }
    if (word == "comp")
    {
        return readComp(tokens);
    }
    if (word == "join")
    {
        return readJoin(tokens);
    }
    if (word == "track")
    {
        return stage_ == Stage::Header ? readTrack(tokens) : readBlock(tokens);
    }
    if (word == "drum-map" || word == "drum-note" || word == "drum-always-show")
    {
        return readDrumMap(tokens);
    }
    if (word == "metronome" || word == "countin" || word == "playback-lead-in" ||
        word == "record" || word == "punch" || word == "loop" || word == "tempo-strip")
    {
        if (stage_ != Stage::Header)
        {
            return fail(word + " comes before the sections");
        }
        if (word == "metronome")
            return readMetronome(tokens);
        if (word == "record")
            return readRecord(tokens);
        if (word == "tempo-strip")
            return readTempoStrip(tokens);
        if (word == "punch" || word == "loop")
        {
            auto& range = word == "punch" ? punchLine_ : loopLine_;
            if (range.line != 0)
                return fail("the song has one " + word + " line");
            range = {line_, {tokens.begin(), tokens.end()}};
            return true;
        }
        return readCountIn(tokens, word == "playback-lead-in");
    }
    // marker: labels' old name, so songs saved before they were renamed still open.
    if (word == "meter" || word == "tempo" || word == "tempo-ramp" || word == "key" ||
        word == "label" || word == "marker" || word == "mark")
    {
        if (!section_)
        {
            return fail(word + " belongs in a section");
        }
        return word == "meter"                       ? readMeter(tokens)
               : word == "tempo"                     ? readTempo(tokens)
               : word == "tempo-ramp"                ? readTempoRamp(tokens)
               : word == "key"                       ? readKey(tokens)
               : word == "label" || word == "marker" ? readLabel(tokens)
                                                     : readMark(tokens);
    }
    return fail("unknown line \"" + word + "\"");
}

bool Reader::readVersion(std::span<const Token> tokens)
{
    if (tokens.size() < 2 || tokens[0].text != "modal-song")
    {
        return fail("not a Modal song: it should start with \"modal-song " +
                    std::to_string(kSongFormat) + "\"");
    }
    const auto version = parseInteger(tokens[1].text, 1, std::numeric_limits<int>::max());
    if (!version)
    {
        return fail("unknown format version \"" + tokens[1].text + "\"");
    }
    // Which Modal wrote it, from format 3. Looked for before the rest of the line is checked, as
    // a later format may have more on it.
    std::string writer;
    for (const auto& token : tokens.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        if (name == "modal" && value)
        {
            writer = *value;
        }
        else if (*version <= kSongFormat)
        {
            return fail("unknown setting \"" + token.text + "\" after the format");
        }
    }
    if (*version > kSongFormat)
    {
        return fail("this song needs a newer Modal: it's in format " + tokens[1].text +
                    (writer.empty() ? std::string{} : ", written by Modal " + writer) +
                    ", and this one reads formats up to " + std::to_string(kSongFormat));
    }
    version_ = static_cast<int>(*version);
    stage_ = Stage::Song;
    return true;
}

bool Reader::readSong(std::span<const Token> tokens)
{
    if (tokens.size() < 2 || !tokens[1].quoted)
    {
        return fail("the song line needs a title in quotes");
    }
    title_ = tokens[1].text;
    bool hasPpqn = false;
    for (const auto& token : tokens.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        // Format 2 said which rules at joins a song was made by. Songs play by the current ones.
        if (version_ == kTakesVersion && name == "join-rules" && value)
        {
            continue;
        }
        if (name == "next-take" && value)
        {
            const auto next = parseInteger(*value, 1, std::numeric_limits<std::uint32_t>::max());
            if (!next)
            {
                return fail("next-take is the number the next take gets, from 1");
            }
            nextTake_ = static_cast<std::uint32_t>(*next);
            continue;
        }
        if (name != "ppqn" || !value)
        {
            return fail("unknown song setting \"" + token.text + "\"");
        }
        const auto ppqn = parseInteger(*value, 1, kMaxPpqn);
        if (!ppqn)
        {
            return fail("ppqn should be a whole number from 1 to " + std::to_string(kMaxPpqn));
        }
        ppqn_ = Ppqn{static_cast<std::int32_t>(*ppqn)};
        hasPpqn = true;
    }
    if (!hasPpqn)
    {
        return fail("the song line needs its ppqn");
    }
    stage_ = Stage::Header;
    return true;
}

bool Reader::readMetronome(std::span<const Token> tokens)
{
    for (const auto& token : tokens.subspan(1))
    {
        const auto [name, value] = settingOf(token);
        if (!value)
        {
            return fail("unknown metronome setting \"" + token.text + "\"");
        }
        if (name == "when")
        {
            const auto it = std::ranges::find(kWhens, *value);
            if (it == kWhens.end())
            {
                return fail("when should be off, recording or always");
            }
            metronome_.when = static_cast<MetronomeSettings::When>(it - kWhens.begin());
        }
        else if (name == "port")
        {
            metronome_.port = std::string{*value};
        }
        else if (name == "ch")
        {
            const auto channel = parseInteger(*value, 1, 16);
            if (!channel)
            {
                return fail("ch should be a channel from 1 to 16");
            }
            metronome_.channel = static_cast<int>(*channel);
        }
        else if (name == "downbeat" || name == "beat")
        {
            const auto note = pitch(*value);
            if (!note)
            {
                return false;
            }
            (name == "downbeat" ? metronome_.downbeatNote : metronome_.beatNote) = *note;
        }
        else if (name == "downbeatvel" || name == "beatvel")
        {
            const auto velocity = parseInteger(*value, 1, 127);
            if (!velocity)
            {
                return fail(std::string{name} + " should be a velocity from 1 to 127");
            }
            (name == "downbeatvel" ? metronome_.downbeatVelocity : metronome_.beatVelocity) =
                static_cast<std::uint8_t>(*velocity);
        }
        else if (name == "len")
        {
            const auto fraction = parseNoteFraction(*value);
            if (!fraction)
            {
                return fail("len should be a note length, such as 1/32");
            }
            metronome_.length = *fraction;
        }
        else
        {
            return fail("unknown metronome setting \"" + std::string{name} + "\"");
        }
    }
    return true;
}

// record mode=overdub: the song's record mode, left out for replace.
bool Reader::readRecord(std::span<const Token> tokens)
{
    for (const auto& token : tokens.subspan(1))
    {
        const auto [name, value] = settingOf(token);
        if (!value || name != "mode")
        {
            return fail("unknown record setting \"" + token.text + "\"");
        }
        if (*value != "replace" && *value != "overdub")
        {
            return fail("record mode should be replace or overdub");
        }
        recordMode_ = *value == "overdub" ? RecordMode::Overdub : RecordMode::Replace;
    }
    return true;
}

bool Reader::readTempoStrip(std::span<const Token> tokens)
{
    // tempo-strip arrange=large roll=hidden, either left out where it hasn't been chosen.
    if (tempoStripLine_ != 0)
        return fail("the song has one tempo-strip line");
    tempoStripLine_ = line_;
    for (const auto& token : tokens.subspan(1))
    {
        const auto [name, value] = settingOf(token);
        if (!value || (name != "arrange" && name != "roll"))
            return fail("unknown tempo-strip setting \"" + token.text + "\"");
        const auto strip = *value == "hidden"  ? std::optional{TempoStrip::Hidden}
                           : *value == "small" ? std::optional{TempoStrip::Small}
                           : *value == "large" ? std::optional{TempoStrip::Large}
                                               : std::nullopt;
        if (!strip)
            return fail("a tempo strip should be hidden, small or large");
        (name == "arrange" ? arrangeTempoStrip_ : rollTempoStrip_) = strip;
    }
    return true;
}

bool Reader::readRange(Song& song, bool loop)
{
    // punch section=N, punch from="Label" from-section=N to="Label" to-section=N, or punch
    // from=POSITION to=POSITION, sections numbered from 1 and positions in the song's bars; a
    // loop line the same, and off if looping is switched off.
    const auto& line = loop ? loopLine_ : punchLine_;
    const std::string word = loop ? "loop" : "punch";
    line_ = line.line;
    std::map<std::string, std::string, std::less<>> settings;
    bool off = false;
    for (const auto& token : std::span{line.tokens}.subspan(1))
    {
        const auto [name, value] = settingOf(token);
        if (!value && name == "off" && !off)
        {
            off = true;
            continue;
        }
        if (!value ||
            (name != "section" && name != "from" && name != "to" && name != "from-section" &&
             name != "to-section") ||
            !settings.emplace(std::string{name}, std::string{*value}).second)
        {
            return fail("unknown " + word + " setting \"" + token.text + "\"");
        }
    }
    const auto has = [&](std::string_view name) { return settings.contains(name); };
    const auto sectionNumber = [&](std::string_view name) -> std::optional<std::size_t>
    {
        const auto number =
            parseInteger(settings.find(name)->second, 1, std::numeric_limits<int>::max());
        if (!number)
        {
            fail("a " + word + " line's section is a number from 1");
            return std::nullopt;
        }
        return static_cast<std::size_t>(*number - 1);
    };
    std::optional<SavedRange> range;
    if (has("section") && settings.size() == 1)
    {
        const auto section = sectionNumber("section");
        if (!section)
            return false;
        range = SavedRange{SavedRange::OfSection{*section}};
    }
    else if (has("from") && has("to") && has("from-section") && has("to-section") &&
             settings.size() == 4)
    {
        const auto fromSection = sectionNumber("from-section");
        const auto toSection = sectionNumber("to-section");
        if (!fromSection || !toSection)
            return false;
        range = SavedRange{SavedRange::OfLabels{{*fromSection, settings.find("from")->second},
                                                {*toSection, settings.find("to")->second}}};
    }
    else if (has("from") && has("to") && settings.size() == 2)
    {
        const auto from = tickAt(song.meter(), settings.find("from")->second);
        const auto to = from ? tickAt(song.meter(), settings.find("to")->second) : std::nullopt;
        if (!to)
            return false;
        if (*to <= *from)
            return fail("a " + word + " range needs its end after its start");
        range = SavedRange{ArmedRange::OfTime{*from, *to}};
    }
    else
    {
        return fail("a " + word + " line is a section, two labels or two positions");
    }
    const auto armed = restored(song, *range);
    if (!armed)
        return fail("the " + word + " range names a section the song hasn't");
    if (const auto found = find(song, *armed); !found.span)
        return fail("the " + word + " range is nowhere: " + found.gone);
    (loop ? song.loop : song.punch) = *armed;
    (loop ? song.loopOn : song.punchOn) = !off;
    return true;
}

bool Reader::readCountIn(std::span<const Token> tokens, bool playback)
{
    auto& settings = playback ? playbackLeadIn_ : countIn_;
    for (const auto& token : tokens.subspan(1))
    {
        const auto [name, value] = settingOf(token);
        if (!value)
        {
            return fail("unknown count-in setting \"" + token.text + "\"");
        }
        if (name == "mode")
        {
            const auto it = std::ranges::find(kModes, *value);
            if (it == kModes.end())
            {
                return fail("mode should be none, countin or preroll");
            }
            settings.mode = static_cast<CountInSettings::Mode>(it - kModes.begin());
            continue;
        }
        if (name == "loop")
        {
            if (*value != "first" && *value != "every")
                return fail(std::string{playback ? "playback" : "recording"} +
                            " loop lead-in should be first or every");
            (playback ? repeatPlaybackLeadIn_ : repeatRecordingLeadIn_) = *value == "every";
            continue;
        }
        int* field = name == "bars"           ? &settings.bars
                     : name == "beats"        ? &settings.beats
                     : name == "preroll"      ? &settings.preRollBars
                     : name == "prerollbeats" ? &settings.preRollBeats
                                              : nullptr;
        if (field == nullptr)
        {
            return fail("unknown count-in setting \"" + std::string{name} + "\"");
        }
        const auto number = parseInteger(*value, 0, 999);
        if (!number)
        {
            return fail(std::string{name} + " should be a whole number from 0 to 999");
        }
        *field = static_cast<int>(*number);
    }
    return true;
}

bool Reader::readDrumMap(std::span<const Token> tokens)
{
    if (stage_ != Stage::Header || tracks_.empty())
    {
        return fail("a drum map belongs after its track declaration, before the sections");
    }
    auto& map = tracks_.back().drumMap;
    if (tokens[0].text == "drum-map")
    {
        if (tokens.size() != 2 || !tokens[1].quoted)
        {
            return fail("drum-map needs its name in quotes");
        }
        if (map)
        {
            return fail("this track already has a drum map");
        }
        map.emplace();
        map->name = tokens[1].text;
        // As songs from before the percussion setting need, one saying otherwise apart.
        tracks_.back().percussion = percussionSaid_.value_or(true);
        return true;
    }
    if (!map)
    {
        return fail(tokens[0].text + " needs a drum-map line first");
    }
    if (tokens[0].text == "drum-always-show")
    {
        const auto note = tokens.size() == 2 && !tokens[1].quoted
                              ? parseInteger(tokens[1].text, 0, 127)
                              : std::nullopt;
        if (!note)
            return fail("drum-always-show needs a note number from 0 to 127");
        const auto pitch = static_cast<std::size_t>(*note);
        if (map->alwaysShow[pitch])
            return fail("drum-always-show is already set for note " + tokens[1].text);
        map->alwaysShow.set(pitch);
        return true;
    }
    if (tokens.size() != 3 || !tokens[2].quoted || tokens[2].text.empty())
    {
        return fail("drum-note needs a note number and a non-empty name in quotes");
    }
    const auto note = parseInteger(tokens[1].text, 0, 127);
    if (!note)
    {
        return fail("a drum note number should be from 0 to 127");
    }
    auto& name = map->notes[static_cast<std::size_t>(*note)];
    if (!name.empty())
    {
        return fail("there's already a name for drum note " + tokens[1].text);
    }
    name = tokens[2].text;
    return true;
}

bool Reader::readTrack(std::span<const Token> tokens)
{
    if (tokens.size() < 3 || !tokens[2].quoted)
    {
        return fail("a track line needs its number and a name in quotes");
    }
    const auto number = parseInteger(tokens[1].text, 1, std::numeric_limits<std::int64_t>::max());
    if (!number)
    {
        return fail("a track's number should be a whole number from 1");
    }
    const TrackId id{static_cast<std::uint64_t>(*number)};
    if (std::ranges::any_of(tracks_, [id](const Track& track) { return track.id() == id; }))
    {
        return fail("there's already a track " + tokens[1].text);
    }
    Track track{id};
    track.name = tokens[2].text;
    percussionSaid_.reset();
    for (const auto& token : tokens.subspan(3))
    {
        const auto [name, value] = settingOf(token);
        const auto signedValue = [&](std::int64_t limit, std::string_view suffix)
        {
            auto text = *value;
            if (text.ends_with(suffix))
            {
                text.remove_suffix(suffix.size());
            }
            return parseInteger(text, -limit, limit);
        };
        if (!value && (name == "mute" || name == "solo" || name == "arm"))
        {
            (name == "mute" ? track.mute : name == "solo" ? track.solo : track.arm) = true;
        }
        else if (value && name == "ch")
        {
            const auto channel = parseInteger(*value, Track::kMinChannel, Track::kMaxChannel);
            if (!channel)
            {
                return fail("ch should be a channel from 1 to 16");
            }
            track.channel = static_cast<int>(*channel);
        }
        else if (value && name == "port")
        {
            track.port = std::string{*value};
        }
        else if (value && name == "input")
        {
            track.input = std::string{*value};
        }
        else if (value && (name == "thru" || name == "chase"))
        {
            if (*value != "on" && *value != "off")
            {
                return fail(std::string{name} + " should be on or off");
            }
            (name == "thru" ? track.thru : track.chaseNotes) = *value == "on";
        }
        else if (value && name == "percussion")
        {
            if (*value != "on" && *value != "off")
            {
                return fail("percussion should be on or off");
            }
            percussionSaid_ = *value == "on";
            track.percussion = *percussionSaid_;
        }
        else if (value && (name == "bankmsb" || name == "banklsb" || name == "program"))
        {
            const auto setting = parseInteger(*value, 0, 127);
            if (!setting)
            {
                return fail(std::string{name} + " should be from 0 to 127");
            }
            auto& setup = track.programSetup;
            (name == "bankmsb"   ? setup.bankMsb
             : name == "banklsb" ? setup.bankLsb
                                 : setup.program) = static_cast<std::uint8_t>(*setting);
        }
        else if (value && (name == "transpose" || name == "velocity"))
        {
            const auto limit =
                name == "transpose" ? Track::kMaxTranspose : Track::kMaxVelocityOffset;
            const auto amount = signedValue(limit, "");
            if (!amount)
            {
                return fail(std::string{name} + " should be from -" + std::to_string(limit) +
                            " to +" + std::to_string(limit));
            }
            (name == "transpose" ? track.transpose : track.velocityOffset) =
                static_cast<int>(*amount);
        }
        else if (value && (name == "grid" || name == "len"))
        {
            const auto fraction = parseNoteFraction(*value);
            if (!fraction)
            {
                return fail(std::string{name} + " should be a note length, such as 1/16");
            }
            if (name == "grid")
            {
                track.grid = *fraction;
            }
            else
            {
                track.noteLength = *fraction;
            }
        }
        else if (value && name == "lane")
        {
            const auto lane = parseLane(*value);
            if (!lane)
            {
                return fail("lane should be velocity, a controller such as cc74, bend, "
                            "pressure or tempo");
            }
            track.lane = *lane;
        }
        else if (value && name == "laneheight")
        {
            const auto height = parseLaneHeight(*value);
            if (!height)
            {
                return fail("laneheight should be rows, quarter or half");
            }
            track.laneHeight = *height;
        }
        else if (value && name == "ghosts")
        {
            // Tracks by number, some perhaps still to come; the song leaves out any it hasn't.
            for (std::size_t at = 0; at <= value->size();)
            {
                const auto comma = std::min(value->find(',', at), value->size());
                const auto ghost = parseInteger(value->substr(at, comma - at), 1,
                                                std::numeric_limits<std::int64_t>::max());
                if (!ghost)
                {
                    return fail("ghosts should be tracks' numbers, such as 1,3");
                }
                track.ghosts.push_back(TrackId{static_cast<std::uint64_t>(*ghost)});
                at = comma + 1;
            }
        }
        else if (value && name == "ghostpercussion")
        {
            if (*value != "band" && *value != "pitches")
            {
                return fail("ghostpercussion should be band or pitches");
            }
            track.ghostPercussion =
                *value == "band" ? GhostPercussion::Band : GhostPercussion::Pitches;
        }
        else if (value && name == "leadingrange")
        {
            const auto comma = std::min(value->find(','), value->size());
            const auto lowest = parsePitch(value->substr(0, comma));
            const auto highest = comma < value->size() ? parsePitch(value->substr(comma + 1))
                                                       : std::optional<std::uint8_t>{};
            if (!lowest || !highest || *lowest > *highest)
            {
                return fail("leadingrange should be two pitches, the lower first, such as G3,G5");
            }
            track.leadingRange = {.lowest = *lowest, .highest = *highest};
        }
        else if (value && name == "vel")
        {
            const auto velocity = parseInteger(*value, 1, 127);
            if (!velocity)
            {
                return fail("vel should be a velocity from 1 to 127");
            }
            track.noteVelocity = static_cast<std::uint8_t>(*velocity);
        }
        else if (value && name == "quantize")
        {
            if (*value != "on" && *value != "off")
            {
                return fail("quantize should be on or off");
            }
            track.quantize.on = *value == "on";
        }
        else if (value && name == "qgrid")
        {
            const auto fraction = parseNoteFraction(*value);
            if (!fraction)
            {
                return fail("qgrid should be a note length, such as 1/16");
            }
            track.quantize.grid = *fraction;
        }
        else if (value && (name == "qstrength" || name == "qswing"))
        {
            const bool strength = name == "qstrength";
            const auto percent = parseInteger(*value, strength ? 0 : PlaybackQuantize::kMinSwing,
                                              strength ? 100 : PlaybackQuantize::kMaxSwing);
            if (!percent)
            {
                return fail(strength ? "qstrength should be from 0 to 100"
                                     : "qswing should be from 25 to 75");
            }
            (strength ? track.quantize.strength : track.quantize.swing) =
                static_cast<int>(*percent);
        }
        else if (value && name == "qmove")
        {
            const auto move = quantizeMove(*value);
            if (!move)
            {
                return fail("qmove should be starts, ends, both or lengths");
            }
            track.quantize.move = *move;
        }
        else if (value && name == "offset")
        {
            const auto amount = parseTimeOffset(*value, ppqn_);
            if (!amount)
            {
                return fail("offset needs milliseconds, ticks or a note fraction with fine ticks");
            }
            track.timeOffset = *amount;
        }
        else
        {
            return fail("unknown track setting \"" + token.text + "\"");
        }
    }
    tracks_.push_back(std::move(track));
    return true;
}

bool Reader::readSection(std::span<const Token> tokens)
{
    if (section_ && !closeSection())
    {
        return false;
    }
    if (tokens.size() < 2 || !tokens[1].quoted)
    {
        return fail("a section line needs a name in quotes");
    }
    OpenSection section;
    section.line = line_;
    section.name = tokens[1].text;
    for (const auto& token : tokens.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        if (value && name == "bars")
        {
            const auto bars = parseInteger(*value, 1, std::numeric_limits<std::int32_t>::max());
            if (!bars)
            {
                return fail("bars should be a whole number from 1");
            }
            section.bars = *bars;
        }
        else if (value && name == "colour")
        {
            section.colour = std::string{*value};
        }
        else
        {
            return fail("unknown section setting \"" + token.text + "\"");
        }
    }
    if (section.bars == 0)
    {
        return fail("a section line needs its length, as bars=N");
    }
    if (std::ranges::any_of(sections_, [&](const Section& s) { return s.name() == section.name; }))
    {
        return fail("there's already a section \"" + section.name + "\"");
    }
    section_ = std::move(section);
    stage_ = Stage::Sections;
    return true;
}

bool Reader::readMeter(std::span<const Token> tokens)
{
    if (tokens.size() != 3)
    {
        return fail("a meter line is a position and a time signature, as meter 1:1:0 4/4");
    }
    const auto newSignature = signature(tokens[2].text);
    if (!newSignature)
    {
        return false;
    }

    auto& meter = block_ ? block_->meter : section_->meter;
    if (block_ ? !block_->events.empty() || !block_->ramps.empty() || !block_->takes.empty() ||
                     !block_->comp.empty() || !block_->chords.empty()
               : section_->meterClosed)
    {
        return fail("meter lines come first");
    }
    if (!meter)
    {
        if (tokens[1].text != "1:1:0")
        {
            return fail("the first meter line should be at 1:1:0");
        }
        meter.emplace(ppqn_, *newSignature);
        return true;
    }
    const auto tick = tickAt(*meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    if (*tick <= meter->changes().back().tick)
    {
        return fail("meter lines should be in order");
    }
    if (meter->set(*tick, *newSignature) != *tick)
    {
        return fail("a meter can't change there");
    }
    return true;
}

bool Reader::readTempo(std::span<const Token> tokens)
{
    if (block_ || section_->section)
    {
        return fail("tempo lines come before the section's tracks");
    }
    const bool muted = tokens.size() == 4 && !tokens[3].quoted && tokens[3].text == kMuted;
    if (tokens.size() != 3 && !muted)
    {
        return fail("a tempo line is a position and the BPM, as tempo 1:1:0 120, and muted "
                    "if it is");
    }
    if (!section_->meter)
    {
        return fail("the section's meter comes before its tempo");
    }
    section_->meterClosed = true;
    const auto tick = tickAt(*section_->meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    const auto tempo = parseBpm(tokens[2].text);
    if (!tempo)
    {
        return fail("a tempo should be from 1 to 1000 BPM");
    }
    section_->tempo.push_back({{line_, *tick}, {*tick, *tempo, muted}});
    return true;
}

bool Reader::readTempoRamp(std::span<const Token> tokens)
{
    if (block_ || section_->section)
    {
        return fail("tempo-ramp lines come before the section's tracks");
    }
    if (tokens.size() < 2)
    {
        return fail("a tempo ramp is a position and settings, as tempo-ramp 1:1:0 len=2/1 "
                    "from=100 to=80");
    }
    if (!section_->meter)
    {
        return fail("the section's meter comes before its tempo");
    }
    section_->meterClosed = true;
    const auto tick = tickAt(*section_->meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    TempoRamp ramp{.start = *tick};
    std::optional<Tick> rampLength;
    std::optional<Tempo> from;
    std::optional<Tempo> to;
    for (const auto& token : tokens.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        if (value && name == "len")
        {
            rampLength = length(*value);
            if (!rampLength)
            {
                return false;
            }
        }
        else if (value && (name == "from" || name == "to"))
        {
            const auto tempo = parseBpm(*value);
            if (!tempo)
            {
                return fail("a tempo ramp's tempos should be from 1 to 1000 BPM");
            }
            (name == "from" ? from : to) = tempo;
        }
        else if (value && name == "shape")
        {
            const auto shape = parseRampShape(*value);
            if (!shape || *shape == TempoRamp::Shape::EqualPower)
            {
                return fail("a tempo ramp's shape is linear, curve or scurve");
            }
            ramp.shape = *shape;
        }
        else if (value && name == "amount")
        {
            const auto amount =
                parseInteger(*value, -ControllerRamp::kMaxAmount, ControllerRamp::kMaxAmount);
            if (!amount)
            {
                return fail("a tempo ramp's amount should be from -100 to 100");
            }
            ramp.amount = static_cast<int>(*amount);
        }
        else if (value && name == "density")
        {
            const auto density = parseInteger(*value, 1, ControllerRamp::kMaxDensity);
            if (!density)
            {
                return fail("a tempo ramp's density should be from 1 to " +
                            std::to_string(ControllerRamp::kMaxDensity));
            }
            ramp.density = static_cast<int>(*density);
        }
        else if (!value && name == kMuted)
        {
            ramp.muted = true;
        }
        else
        {
            return fail("unknown tempo ramp setting \"" + token.text + "\"");
        }
    }
    if (!rampLength || !from || !to)
    {
        return fail("a tempo ramp needs its length and tempos, as len=2/1 from=100 to=80");
    }
    ramp.length = *rampLength;
    ramp.from = *from;
    ramp.to = *to;
    if (!ramp.valid())
    {
        return fail("a tempo ramp needs a length");
    }
    section_->tempoRamps.push_back({line_, ramp});
    return true;
}

bool Reader::readKey(std::span<const Token> tokens)
{
    // key 1:1:0 D dorian, key 5:1:0 none, or a scale of the user's own with its degrees.
    if (block_ || section_->section)
    {
        return fail("key lines come before the section's tracks");
    }
    const bool none = tokens.size() == 3 && !tokens[2].quoted && tokens[2].text == "none";
    if (!none && tokens.size() != 4 && tokens.size() != 5)
    {
        return fail("a key line is a position and a key, as key 1:1:0 D dorian, or none");
    }
    if (!section_->meter)
    {
        return fail("the section's meter comes before its keys");
    }
    section_->meterClosed = true;
    const auto tick = tickAt(*section_->meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    std::optional<Key> key;
    if (!none)
    {
        std::vector<Scale> own;
        if (tokens.size() == 5)
        {
            const auto [name, value] = settingOf(tokens[4]);
            if (name != "degrees" || !value)
            {
                return fail("unknown key setting \"" + tokens[4].text + "\"");
            }
            auto steps = parseDegrees(*value);
            if (const auto* why = std::get_if<std::string>(&steps))
            {
                return fail(*why);
            }
            own.push_back({tokens[3].text, std::get<std::vector<int>>(std::move(steps))});
        }
        // The tonic is read alone, as the scale's name may be any text.
        key = parseKey(tokens[2].text + " major", builtInScales());
        const auto* scale = own.empty() ? findScale(tokens[3].text, builtInScales()) : &own.front();
        if (!key || !scale)
        {
            return fail("unknown key \"" + tokens[2].text + " " + tokens[3].text + "\"");
        }
        key->scale = *scale;
    }
    section_->keys.push_back({{line_, *tick}, {*tick, std::move(key)}});
    return true;
}

bool Reader::readChord(std::span<const Token> tokens)
{
    // chord 1:1:0 Fmaj7 len=1/1 register=C4 inversion=1 shape=drop-2 leading=nearest vel=80, or one
    // without a name by its notes, "C(1 3 4)/E".
    if (!block_)
    {
        return fail("a chord belongs in a track, in a section");
    }
    if (tokens.size() < 3)
    {
        return fail("a chord is a position, a chord and settings, as chord 1:1:0 Em9 len=1/1");
    }
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto tick = tickAt(meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    auto chord = parseChord(tokens[2].text);
    if (!chord)
    {
        return fail("unknown chord \"" + tokens[2].text + "\"");
    }
    ChordObject object{.start = *tick, .chord = std::move(*chord)};
    std::optional<Tick> objectLength;
    for (const auto& token : tokens.subspan(3))
    {
        const auto [name, value] = settingOf(token);
        if (value && name == "len")
        {
            objectLength = length(*value);
            if (!objectLength)
            {
                return false;
            }
        }
        else if (value && name == "register")
        {
            const auto pitch = parsePitch(*value);
            if (!pitch)
            {
                return fail("a chord's register is a note, as C4");
            }
            object.registerPitch = *pitch;
        }
        else if (value && name == "inversion")
        {
            const auto inversion =
                parseInteger(*value, -ChordObject::kMaxInversion, ChordObject::kMaxInversion);
            if (!inversion)
            {
                return fail("a chord's inversion should be from -3 to 3");
            }
            object.inversion = static_cast<int>(*inversion);
        }
        else if (value && name == "shape")
        {
            const auto shape = parseChordShape(*value);
            if (!shape)
            {
                return fail("a chord's shape is none, close, spread, drop-2 or drop-3");
            }
            object.shape = *shape;
        }
        else if (value && name == "leading" && (*value == "off" || *value == "nearest"))
        {
            object.nearest = *value == "nearest";
        }
        else if (value && name == "vel")
        {
            const auto velocity = parseInteger(*value, 1, 127);
            if (!velocity)
            {
                return fail("a chord's velocity should be from 1 to 127");
            }
            object.velocity = static_cast<int>(*velocity);
        }
        else if (!value && name == kMuted)
        {
            object.muted = true;
        }
        else
        {
            return fail("unknown chord setting \"" + token.text + "\"");
        }
    }
    if (!objectLength || *objectLength < 1)
    {
        return fail("a chord needs its length, as len=1/1");
    }
    object.length = *objectLength;
    if (object.end() > section_->section->length())
    {
        return fail("the chord runs past the end of the section");
    }
    if (std::ranges::any_of(block_->chords,
                            [&](const ChordObject& other) { return other.collides(object); }))
    {
        return fail("the chord overlaps another");
    }
    block_->chords.push_back(std::move(object));
    return true;
}

bool Reader::readLabel(std::span<const Token> tokens)
{
    if (block_ || section_->section)
    {
        return fail("label lines come before the section's tracks");
    }
    if (tokens.size() != 3 || !tokens[2].quoted)
    {
        return fail("a label line is a position and a name in quotes");
    }
    if (!section_->meter)
    {
        return fail("the section's meter comes before its labels");
    }
    section_->meterClosed = true;
    const auto tick = tickAt(*section_->meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    section_->labels.push_back({{line_, *tick}, tokens[2].text});
    return true;
}

bool Reader::readMark(std::span<const Token> tokens)
{
    // mark a 3:1:000 track=2 pitch=C3, the track and pitch if it has them.
    if (block_ || section_->section)
    {
        return fail("mark lines come before the section's tracks");
    }
    if (tokens.size() < 3 || tokens[1].quoted || tokens[1].text.size() != 1 ||
        tokens[1].text[0] < 'a' || tokens[1].text[0] > 'z')
    {
        return fail("a mark line is a letter from a to z, a position and its track and pitch");
    }
    if (!section_->meter)
    {
        return fail("the section's meter comes before its marks");
    }
    Mark mark;
    mark.letter = tokens[1].text[0];
    if (!marked_.insert(mark.letter).second)
    {
        return fail("there's already a mark " + tokens[1].text);
    }
    section_->meterClosed = true;
    const auto tick = tickAt(*section_->meter, tokens[2].text);
    if (!tick)
    {
        return false;
    }
    mark.tick = *tick;
    for (const auto& token : tokens.subspan(3))
    {
        const auto [name, value] = settingOf(token);
        if (value && name == "track")
        {
            const auto number = parseInteger(*value, 1, std::numeric_limits<std::int64_t>::max());
            const TrackId id{number ? static_cast<std::uint64_t>(*number) : 0};
            if (!number || std::ranges::none_of(tracks_, [id](const Track& track)
                                                { return track.id() == id; }))
            {
                return fail("the mark's track " + std::string{*value} + " isn't one of the song's");
            }
            mark.track = id;
        }
        else if (value && name == "pitch")
        {
            const auto at = pitch(*value);
            if (!at)
            {
                return false;
            }
            mark.pitch = *at;
        }
        else
        {
            return fail("a mark has a track= and a pitch=, not \"" + token.text + "\"");
        }
    }
    section_->marks.emplace_back(line_, mark);
    return true;
}

bool Reader::readBlock(std::span<const Token> tokens)
{
    if (!closeConductor() || !closeBlock())
    {
        return false;
    }
    if (tokens.size() < 2)
    {
        return fail("a track line in a section is its number, then a plain part's take, as "
                    "track 1 take=4 colour=2");
    }
    const auto number = parseInteger(tokens[1].text, 1, std::numeric_limits<std::int64_t>::max());
    const auto it = std::ranges::find_if(
        tracks_, [&](const Track& track)
        { return number && track.id().value == static_cast<std::uint64_t>(*number); });
    if (it == tracks_.end())
    {
        return fail("there's no track " + tokens[1].text);
    }
    if (!section_->blocks.insert(it->id()).second)
    {
        return fail("track " + tokens[1].text + " comes twice in this section");
    }
    block_.emplace(OpenBlock{it->id(), std::nullopt, {}, {}, {}, {}, {}, {}, 0, 0, false});
    for (const auto& token : tokens.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        if (name == "take" && value)
        {
            const auto id = parseInteger(*value, 1, std::numeric_limits<std::uint32_t>::max());
            if (!id)
            {
                return fail("a take's number is from 1");
            }
            block_->take = static_cast<std::uint32_t>(*id);
            block_->hasTake = true;
        }
        else if (name == "colour" && value)
        {
            const auto colour = parseInteger(*value, 1, kTakeColours);
            if (!colour)
            {
                return fail("a take's colour= is from 1 to " + std::to_string(kTakeColours));
            }
            block_->colour = static_cast<std::uint8_t>(*colour - 1);
        }
        else
        {
            return fail("unknown track setting \"" + token.text + "\" in a section");
        }
    }
    return true;
}

bool Reader::readEvent(std::span<const Token> tokens)
{
    if (!block_)
    {
        return fail("an event belongs in a track, in a section");
    }
    if (tokens.size() < 2)
    {
        return fail("an event needs its type after its position");
    }
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto tick = tickAt(meter, tokens[0].text);
    if (!tick)
    {
        return false;
    }
    if (*tick >= section_->section->length())
    {
        return fail("the event is past the end of the section");
    }
    auto rest = tokens.subspan(1);
    if (rest.size() > 1 && !rest.back().quoted && rest.back().text.starts_with("take="))
    {
        return fail(kOldTakes);
    }
    // Unquoted, so a text event's own word can't be taken for it.
    const bool muted = rest.size() > 1 && !rest.back().quoted && rest.back().text == kMuted;
    if (muted)
    {
        rest = rest.first(rest.size() - 1);
    }
    auto data = eventData(rest);
    if (!data)
    {
        return false;
    }
    Event event{.tick = *tick, .data = std::move(*data), .muted = muted};
    if (!isValid(event))
    {
        return fail("the event has a value out of range");
    }
    if (!block_->takes.empty())
    {
        if (!block_->comp.empty() || !block_->joins.empty())
        {
            return fail("take events come before comp ranges and join choices");
        }
        auto& open = block_->takes.back();
        if (event.tick < open.from || event.tick >= open.to)
        {
            return fail("the event is outside its take");
        }
        open.events.insert(std::move(event));
        return true;
    }
    block_->events.insert(std::move(event));
    return true;
}

bool Reader::readTake(std::span<const Token> tokens)
{
    if (version_ == kPlainVersion || (tokens.size() > 2 && tokens[2].text == "before"))
    {
        return fail(kOldTakes);
    }
    if (!block_)
    {
        return fail("a take belongs in a track, in a section");
    }
    if (!block_->comp.empty() || !block_->joins.empty())
    {
        return fail("takes come before comp ranges and join choices");
    }
    if (tokens.size() < 4 || tokens.size() > 6)
    {
        return fail("a take is a number and its span, as take 2 5:1:0 7:1:0 recorded=1764000000 "
                    "colour=2");
    }
    const auto id = parseInteger(tokens[1].text, 1, std::numeric_limits<std::uint32_t>::max());
    if (!id)
    {
        return fail("a take's number is from 1");
    }
    const auto span = tokens.subspan(2);
    Take take;
    take.id = static_cast<std::uint32_t>(*id);
    if (std::ranges::find(block_->takes, take.id, &Take::id) != block_->takes.end())
    {
        return fail("take " + tokens[1].text + " comes twice in this track");
    }
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto from = tickAt(meter, span[0].text);
    const auto to = from ? tickAt(meter, span[1].text) : std::nullopt;
    if (!from || !to)
    {
        return false;
    }
    if (*from >= *to || *to > section_->section->length())
    {
        return fail("a take's span runs forwards, within its section");
    }
    take.from = *from;
    take.to = *to;
    bool coloured = false;
    for (const auto& token : span.subspan(2))
    {
        const auto [name, value] = settingOf(token);
        if (name == "recorded" && value)
        {
            const auto recorded = parseInteger(*value, 0, std::numeric_limits<std::int64_t>::max());
            if (!recorded)
            {
                return fail("a take's recorded= is seconds since 1970");
            }
            take.recorded = *recorded;
        }
        else if (name == "colour" && value)
        {
            const auto colour = parseInteger(*value, 1, kTakeColours);
            if (!colour)
            {
                return fail("a take's colour= is from 1 to " + std::to_string(kTakeColours));
            }
            take.colour = static_cast<std::uint8_t>(*colour - 1);
            coloured = true;
        }
        else
        {
            return fail("unknown take setting \"" + token.text + "\"");
        }
    }
    // A take saved without its colour gets the one it would have had if made now.
    if (!coloured)
    {
        take.colour = newTakeColour(block_->takes);
    }
    block_->takes.push_back(std::move(take));
    return true;
}

bool Reader::readComp(std::span<const Token> tokens)
{
    if (version_ == kPlainVersion)
    {
        return fail("comp ranges require song format 2");
    }
    if (!block_ || tokens.size() != 4)
    {
        return fail("a comp range belongs in a track, as comp 2 5:1:0 7:1:0");
    }
    const auto id = parseInteger(tokens[1].text, 0, std::numeric_limits<std::uint32_t>::max());
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto from = tickAt(meter, tokens[2].text);
    const auto to = tickAt(meter, tokens[3].text);
    if (!id || !from || !to)
    {
        return fail("a comp range needs a take number and two positions");
    }
    if (!block_->joins.empty())
    {
        return fail("comp ranges come before join choices");
    }
    if (*from >= *to || *to > section_->section->length() ||
        (!block_->comp.empty() && *from < block_->comp.back().to))
    {
        return fail("comp ranges must run forwards in time order without overlaps");
    }
    block_->comp.push_back({*from, *to, static_cast<std::uint32_t>(*id)});
    return true;
}

bool Reader::readJoin(std::span<const Token> tokens)
{
    constexpr auto kForm = "a join choice is its place, the takes before and after it, what it "
                           "resolves and the rule, as join 3:1:0 1 2 note C5 tie";
    if (version_ == kPlainVersion)
    {
        return fail("join choices require song format 2");
    }
    if (!block_ || block_->takes.empty())
    {
        return fail("a join choice belongs in a track with takes, after them");
    }
    if (tokens.size() < 6 || tokens.size() > 7)
    {
        return fail(kForm);
    }
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto at = tickAt(meter, tokens[1].text);
    const auto outgoing =
        parseInteger(tokens[2].text, 0, std::numeric_limits<std::uint32_t>::max());
    const auto incoming =
        parseInteger(tokens[3].text, 0, std::numeric_limits<std::uint32_t>::max());
    if (!at || !outgoing || !incoming)
    {
        return fail(kForm);
    }
    JoinStream stream;
    const auto& kind = tokens[4].text;
    const bool numbered = kind == "note" || kind == "cc";
    if (tokens.size() != (numbered ? 7U : 6U))
    {
        return fail(kForm);
    }
    if (kind == "note")
    {
        const auto pitched = pitch(tokens[5].text);
        if (!pitched)
        {
            return false;
        }
        stream = {JoinStream::Kind::Note, *pitched};
    }
    else if (kind == "cc")
    {
        const auto controller = parseInteger(tokens[5].text, 0, 127);
        if (!controller)
        {
            return fail("a controller is from 0 to 127");
        }
        stream = {JoinStream::Kind::Controller, static_cast<std::uint8_t>(*controller)};
    }
    else if (kind == "program")
    {
        stream = {JoinStream::Kind::Program, 0};
    }
    else if (kind == "bend")
    {
        stream = {JoinStream::Kind::PitchBend, 0};
    }
    else if (kind == "pressure")
    {
        stream = {JoinStream::Kind::Pressure, 0};
    }
    else
    {
        return fail("a join resolves a note, cc, program, bend or pressure, not \"" + kind + "\"");
    }
    const auto& word = tokens.back().text;
    const auto found = std::ranges::find(kJoinRuleWords, word);
    const auto rules = joinRules(stream);
    const auto rule = static_cast<JoinRule>(std::distance(kJoinRuleWords.begin(), found));
    if (found == kJoinRuleWords.end() || std::ranges::find(rules, rule) == rules.end())
    {
        std::string allowed;
        for (const auto r : rules)
        {
            allowed += (allowed.empty() ? "" : ", ") +
                       std::string{kJoinRuleWords[static_cast<std::size_t>(r)]};
        }
        return fail("a join's " + kind + " is resolved by " + allowed + ", not \"" + word + "\"");
    }
    const JoinChoice choice{*at, static_cast<std::uint32_t>(*outgoing),
                            static_cast<std::uint32_t>(*incoming), stream, rule};
    if (!block_->joins.empty())
    {
        const auto& last = block_->joins.back();
        if (std::tuple{last.at, last.outgoing, last.incoming, last.stream} >=
            std::tuple{choice.at, choice.outgoing, choice.incoming, choice.stream})
        {
            return fail("join choices come once each, in time order");
        }
    }
    block_->joins.push_back(choice);
    return true;
}

bool Reader::readRamp(std::span<const Token> tokens)
{
    if (!block_)
    {
        return fail("a ramp belongs in a track, in a section");
    }
    if (tokens.size() < 3)
    {
        return fail("a ramp is a position, a lane and settings, as ramp 1:1:0 cc1 len=1/1 from=0 "
                    "to=127");
    }
    const auto& meter = block_->meter ? *block_->meter : section_->section->meter();
    const auto tick = tickAt(meter, tokens[1].text);
    if (!tick)
    {
        return false;
    }
    const auto lane = parseLane(tokens[2].text);
    if (!lane || !rampable(*lane))
    {
        return fail("a ramp is of a continuous controller, such as cc1, or of bend or pressure");
    }
    ControllerRamp ramp{.lane = *lane, .start = *tick};
    std::optional<Tick> rampLength;
    std::optional<std::int64_t> from;
    std::optional<std::int64_t> to;
    for (const auto& token : tokens.subspan(3))
    {
        const auto [name, value] = settingOf(token);
        if (value && name == "len")
        {
            rampLength = length(*value);
            if (!rampLength)
            {
                return false;
            }
        }
        else if (value && (name == "from" || name == "to"))
        {
            const auto number = parseInteger(*value, lane->lowest(), lane->highest());
            if (!number)
            {
                return fail("a ramp's values should be from " + std::to_string(lane->lowest()) +
                            " to " + std::to_string(lane->highest()));
            }
            (name == "from" ? from : to) = number;
        }
        else if (value && name == "shape")
        {
            const auto shape = parseRampShape(*value);
            if (!shape)
            {
                return fail("a ramp's shape is linear, curve, scurve or equalpower");
            }
            ramp.shape = *shape;
        }
        else if (value && name == "amount")
        {
            const auto amount =
                parseInteger(*value, -ControllerRamp::kMaxAmount, ControllerRamp::kMaxAmount);
            if (!amount)
            {
                return fail("a ramp's amount should be from -100 to 100");
            }
            ramp.amount = static_cast<int>(*amount);
        }
        else if (value && name == "density")
        {
            const auto density = parseInteger(*value, 1, ControllerRamp::kMaxDensity);
            if (!density)
            {
                return fail("a ramp's density should be from 1 to " +
                            std::to_string(ControllerRamp::kMaxDensity));
            }
            ramp.density = static_cast<int>(*density);
        }
        else if (!value && name == kMuted)
        {
            ramp.muted = true;
        }
        else
        {
            return fail("unknown ramp setting \"" + token.text + "\"");
        }
    }
    if (!rampLength || !from || !to)
    {
        return fail("a ramp needs its length and values, as len=1/1 from=0 to=127");
    }
    ramp.length = *rampLength;
    ramp.from = static_cast<int>(*from);
    ramp.to = static_cast<int>(*to);
    if (!ramp.valid())
    {
        return fail("a ramp needs a length");
    }
    if (ramp.end() >= section_->section->length())
    {
        return fail("the ramp runs past the end of the section");
    }
    if (std::ranges::any_of(block_->ramps,
                            [&](const ControllerRamp& other) { return other.collides(ramp); }))
    {
        return fail("the ramp touches or overlaps another of its lane");
    }
    block_->ramps.push_back(ramp);
    return true;
}

EventParseResult Reader::event(std::string_view text)
{
    std::vector<Token> tokens;
    if (auto broken = tokenize(text, tokens); !broken.empty())
    {
        return {std::nullopt, std::move(broken)};
    }
    if (tokens.empty())
    {
        return {std::nullopt, "Give the event, such as program 5 or cc 7 100"};
    }
    if (tokens[0].text == "note")
    {
        return {std::nullopt, "Notes are added with o, or by recording"};
    }
    auto data = eventData(tokens);
    // Without the line it would name in a file.
    if (const auto colon = error_.find(": "); colon != std::string::npos)
    {
        error_.erase(0, colon + 2);
    }
    if (data && !isValid(Event{0, *data}))
    {
        return {std::nullopt, "A value is out of range"};
    }
    return {std::move(data), error_};
}

std::optional<EventData> Reader::eventData(std::span<const Token> tokens)
{
    const auto& type = tokens[0].text;
    const auto values = tokens.subspan(1);
    const auto count = [&](std::size_t n, std::string_view form)
    {
        if (values.size() != n)
        {
            fail("a " + type + " event is " + std::string{form});
            return false;
        }
        return true;
    };

    if (type == "note")
    {
        if (values.empty())
        {
            fail("a note needs its pitch");
            return std::nullopt;
        }
        const auto notePitch = pitch(values[0].text);
        if (!notePitch)
        {
            return std::nullopt;
        }
        std::optional<std::uint8_t> velocity;
        std::optional<Tick> duration;
        std::uint8_t release = 64;
        for (const auto& token : values.subspan(1))
        {
            const auto [name, value] = settingOf(token);
            if (value && name == "v")
            {
                const auto v = parseInteger(*value, 1, 127);
                if (!v)
                {
                    fail("a note's velocity should be from 1 to 127");
                    return std::nullopt;
                }
                velocity = static_cast<std::uint8_t>(*v);
            }
            else if (value && name == "len")
            {
                duration = length(*value);
                if (!duration)
                {
                    return std::nullopt;
                }
            }
            else if (value && name == "rel")
            {
                const auto r = byteValue(*value, "a release velocity");
                if (!r)
                {
                    return std::nullopt;
                }
                release = *r;
            }
            else
            {
                fail("unknown note setting \"" + token.text + "\"");
                return std::nullopt;
            }
        }
        if (!velocity || !duration)
        {
            fail("a note needs its velocity and length, as v=100 len=1/8");
            return std::nullopt;
        }
        return Note{*notePitch, *velocity, *duration, release};
    }
    if (type == "cc")
    {
        if (!count(2, "a controller and a value"))
        {
            return std::nullopt;
        }
        const auto controller = byteValue(values[0].text, "a controller");
        const auto value = controller ? byteValue(values[1].text, "a value") : std::nullopt;
        return value ? std::optional<EventData>{ControlChange{*controller, *value}} : std::nullopt;
    }
    if (type == "program" || type == "pressure")
    {
        if (!count(1, "a value"))
        {
            return std::nullopt;
        }
        const auto value = byteValue(values[0].text, "a value");
        if (!value)
        {
            return std::nullopt;
        }
        return type == "program" ? EventData{ProgramChange{*value}}
                                 : EventData{ChannelPressure{*value}};
    }
    if (type == "bend")
    {
        if (!count(1, "a value from -8192 to 8191"))
        {
            return std::nullopt;
        }
        const auto value = parseInteger(values[0].text, PitchBend::kMin, PitchBend::kMax);
        if (!value)
        {
            fail("a bend should be from -8192 to 8191");
            return std::nullopt;
        }
        return PitchBend{static_cast<std::int16_t>(*value)};
    }
    if (type == "polypressure")
    {
        if (!count(2, "a pitch and a value"))
        {
            return std::nullopt;
        }
        const auto notePitch = pitch(values[0].text);
        const auto value = notePitch ? byteValue(values[1].text, "a value") : std::nullopt;
        return value ? std::optional<EventData>{PolyPressure{*notePitch, *value}} : std::nullopt;
    }
    if (type == "sysex")
    {
        std::vector<std::uint8_t> bytes;
        for (const auto& token : values)
        {
            unsigned value = 0;
            const auto& text = token.text;
            const auto [end, error] =
                std::from_chars(text.data(), text.data() + text.size(), value, 16);
            if (text.size() != 2 || error != std::errc{} || end != text.data() + text.size())
            {
                fail("SysEx is bytes in hex, as F0 7E 7F 09 01 F7");
                return std::nullopt;
            }
            bytes.push_back(static_cast<std::uint8_t>(value));
        }
        return makeSysEx(std::move(bytes));
    }
    const auto kind = std::ranges::find(kTextKinds, std::string_view{type},
                                        &std::pair<MetaText::Kind, std::string_view>::second);
    if (kind != kTextKinds.end())
    {
        if (values.size() != 1 || !values[0].quoted)
        {
            fail("a " + type + " event is text in quotes");
            return std::nullopt;
        }
        return makeMetaText(kind->first, values[0].text);
    }
    fail("unknown event type \"" + type + "\"");
    return std::nullopt;
}

bool Reader::closeConductor()
{
    auto& open = *section_;
    if (open.section)
    {
        return true;
    }
    if (!open.meter)
    {
        return failAt(open.line, "the section has no meter");
    }
    std::ranges::stable_sort(open.tempo, {}, [](const auto& t) { return t.first.tick; });
    std::ranges::stable_sort(open.labels, {}, [](const auto& m) { return m.first.tick; });
    if (open.tempo.empty() || open.tempo.front().first.tick != 0)
    {
        return failAt(open.line, "the section has no tempo at 1:1:0");
    }
    if (open.tempo.front().second.muted)
    {
        return failAt(open.tempo.front().first.line,
                      "a section's own tempo at its start can't be muted, as it needs one");
    }

    const Tick length = open.meter->barStart(open.bars + 1);
    Section section{open.name, length, std::move(*open.meter), open.tempo.front().second.tempo};
    section.setColour(std::move(open.colour));
    for (std::size_t i = 1; i < open.tempo.size(); ++i)
    {
        const auto& [at, change] = open.tempo[i];
        if (at.tick >= length)
        {
            return failAt(at.line, "the tempo change is past the end of the section");
        }
        if (at.tick == open.tempo[i - 1].first.tick)
        {
            return failAt(at.line, "there's already a tempo change there");
        }
        section.addTempo(change);
    }
    std::ranges::stable_sort(open.tempoRamps, {}, [](const auto& r) { return r.second.start; });
    for (std::size_t i = 0; i < open.tempoRamps.size(); ++i)
    {
        const auto& [at, ramp] = open.tempoRamps[i];
        if (ramp.end() >= length)
        {
            return failAt(at, "the tempo ramp runs past the end of the section");
        }
        if (i > 0 && open.tempoRamps[i - 1].second.collides(ramp))
        {
            return failAt(at, "the tempo ramp touches or overlaps another");
        }
        section.addTempoRamp(ramp);
    }
    std::ranges::stable_sort(open.keys, {}, [](const auto& k) { return k.first.tick; });
    for (std::size_t i = 0; i < open.keys.size(); ++i)
    {
        const auto& [at, change] = open.keys[i];
        if (at.tick >= length)
        {
            return failAt(at.line, "the key change is past the end of the section");
        }
        if (i > 0 && at.tick == open.keys[i - 1].first.tick)
        {
            return failAt(at.line, "there's already a key change there");
        }
        section.addKey(change);
    }
    for (std::size_t i = 0; i < open.labels.size(); ++i)
    {
        const auto& [at, name] = open.labels[i];
        if (at.tick >= length)
        {
            return failAt(at.line, "the label is past the end of the section");
        }
        if (i > 0 && at.tick == open.labels[i - 1].first.tick)
        {
            return failAt(at.line, "there's already a label there");
        }
        if (std::ranges::any_of(section.labels(), [&](const Label& m) { return m.name == name; }))
        {
            return failAt(at.line, "there's already a label \"" + name + "\" in this section");
        }
        section.addLabel({at.tick, name});
    }
    for (const auto& [at, mark] : open.marks)
    {
        if (mark.tick >= length)
        {
            return failAt(at, "the mark is past the end of the section");
        }
        section.addMark(mark);
    }
    open.section = std::move(section);
    return true;
}

bool Reader::closeBlock()
{
    if (block_)
    {
        std::ranges::stable_sort(block_->ramps, {}, &ControllerRamp::start);
        std::ranges::stable_sort(block_->chords, {}, &ChordObject::start);
        // A plain part is one take over the section (decided 27 November 2026), numbered by
        // the song if its track line doesn't give the number.
        const bool plain = block_->hasTake || !block_->events.empty();
        if (plain)
        {
            if (!block_->takes.empty())
            {
                return fail("a part with take lines has its events in them");
            }
            block_->takes.push_back({block_->take, 0, section_->section->length(), 0,
                                     std::move(block_->events), block_->colour});
        }
        TrackContent content{std::move(block_->meter), std::move(block_->ramps),
                             std::move(block_->takes), std::move(block_->comp),
                             std::move(block_->joins), std::move(block_->chords)};
        if (!plain && !content.validTakes(section_->section->length()))
        {
            return fail("a comp range names a missing take or runs outside its span");
        }
        if (!content.joins.empty())
        {
            const auto joins = partJoins(content);
            for (const auto& choice : content.joins)
            {
                if (std::ranges::find(joins, Join{choice.at, choice.outgoing, choice.incoming}) ==
                    joins.end())
                {
                    return fail("a join choice names no join between those takes there");
                }
            }
            keepJoinChoices(content);
        }
        section_->section->setContent(block_->id, std::move(content));
        block_.reset();
    }
    return true;
}

bool Reader::closeSection()
{
    if (!closeConductor() || !closeBlock())
    {
        return false;
    }
    sections_.push_back(std::move(*section_->section));
    section_.reset();
    return true;
}

std::optional<Tick> Reader::tickAt(const MeterMap& meter, std::string_view text)
{
    const auto position = parsePosition(text);
    if (!position)
    {
        fail("a position should be bar:beat:tick, as 3:1:0");
        return std::nullopt;
    }
    const Tick start = meter.barStart(position->bar);
    const auto signature = meter.signatureAt(start);
    if (position->beat > signature.numerator)
    {
        fail("bar " + std::to_string(position->bar) + " has only " +
             std::to_string(signature.numerator) + " beats");
        return std::nullopt;
    }
    const Tick beat = signature.beatLength().toTicks(ppqn_);
    if (position->tick >= beat)
    {
        fail("a beat in bar " + std::to_string(position->bar) + " has only " +
             std::to_string(beat) + " ticks");
        return std::nullopt;
    }
    return start + (position->beat - 1) * beat + position->tick;
}

std::optional<TimeSignature> Reader::signature(std::string_view text)
{
    const auto result = parseTimeSignature(text);
    if (!result)
    {
        fail("a time signature should be as 4/4, up to 255 over a power of two up to 64");
        return std::nullopt;
    }
    if (!result->beatLength().isExact(ppqn_))
    {
        fail("a " + std::string{text} + " beat isn't a whole number of ticks at " +
             std::to_string(ppqn_.value) + " PPQN");
        return std::nullopt;
    }
    return result;
}

std::optional<std::uint8_t> Reader::byteValue(std::string_view text, std::string_view what)
{
    const auto value = parseInteger(text, 0, 127);
    if (!value)
    {
        fail(std::string{what} + " should be from 0 to 127");
        return std::nullopt;
    }
    return static_cast<std::uint8_t>(*value);
}

std::optional<std::uint8_t> Reader::pitch(std::string_view text)
{
    const auto result = parsePitch(text);
    if (!result)
    {
        fail("\"" + std::string{text} + "\" isn't a pitch from C-1 to G9");
    }
    return result;
}

std::optional<Tick> Reader::length(std::string_view text)
{
    if (text.find('/') != std::string_view::npos)
    {
        const auto fraction = parseNoteFraction(text);
        if (!fraction || !fraction->isExact(ppqn_))
        {
            fail("\"" + std::string{text} + "\" isn't a length at " + std::to_string(ppqn_.value) +
                 " PPQN");
            return std::nullopt;
        }
        return fraction->toTicks(ppqn_);
    }
    const auto ticks = parseInteger(text, 0, std::numeric_limits<std::int32_t>::max());
    if (!ticks || text[0] == '+')
    {
        fail("a length should be a note length, as 1/8, or ticks");
        return std::nullopt;
    }
    return *ticks;
}

// A song's sections at another resolution. Bar lines, and so section boundaries, land
// exactly; positions within them round to the nearest tick, and a note's end rounds
// separately from its start, so notes that touched still touch.
std::optional<Song> rescaled(const Song& song, Ppqn to, std::string& error)
{
    const Ppqn from = song.ppqn();
    const auto scale = [&](Tick tick)
    { return (2 * tick * to.value + from.value) / (2 * from.value); };
    const auto meterAt = [&](const MeterMap& meter) -> std::optional<MeterMap>
    {
        MeterMap result{to, meter.changes().front().signature};
        for (const auto& change : meter.changes())
        {
            if (!change.signature.beatLength().isExact(to))
            {
                error = "a " + signatureText(change.signature) +
                        " beat isn't a whole number of ticks at " + std::to_string(to.value) +
                        " PPQN";
                return std::nullopt;
            }
            result.set(scale(change.tick), change.signature);
        }
        return result;
    };

    std::vector<Track> tracks;
    for (const auto& track : song.tracks())
    {
        tracks.push_back(*track);
        tracks.back().timeOffset = track->timeOffset.rescaled(from, to);
    }
    std::vector<Section> sections;
    for (const auto& old : song.sections())
    {
        auto meter = meterAt(old->meter());
        if (!meter)
        {
            return std::nullopt;
        }
        const Tick length = scale(old->length());
        Section section{old->name(), length, std::move(*meter), old->tempo().front().tempo};
        section.setColour(old->colour());
        for (const auto& change : old->tempo().subspan(1))
        {
            const Tick tick = scale(change.tick);
            if (tick > section.tempo().back().tick)
            {
                section.addTempo({tick, change.tempo, change.muted});
            }
        }
        for (auto ramp : old->tempoRamps())
        {
            const Tick start = ramp.start;
            ramp.start = scale(start);
            ramp.length = std::max(scale(start + ramp.length) - ramp.start, Tick{1});
            if (ramp.end() >= length ||
                (!section.tempoRamps().empty() && section.tempoRamps().back().collides(ramp)))
            {
                error = "two tempo ramps meet, or one meets its section's end, at " +
                        std::to_string(to.value) + " PPQN";
                return std::nullopt;
            }
            section.addTempoRamp(ramp);
        }
        for (const auto& change : old->keys())
        {
            if (const Tick tick = scale(change.tick); tick < length)
            {
                section.addKey({tick, change.key});
            }
        }
        for (const auto& label : old->labels())
        {
            const Tick tick = scale(label.tick);
            if (!section.labels().empty() && tick <= section.labels().back().tick)
            {
                error = "two labels fall on one tick at " + std::to_string(to.value) + " PPQN";
                return std::nullopt;
            }
            section.addLabel({tick, label.name});
        }
        for (auto mark : old->marks())
        {
            mark.tick = scale(mark.tick);
            section.addMark(mark);
        }
        for (const auto& track : song.tracks())
        {
            const auto* content = old->content(track->id());
            if (content == nullptr)
            {
                continue;
            }
            TrackContent scaled;
            if (content->meter)
            {
                scaled.meter = meterAt(*content->meter);
                if (!scaled.meter)
                {
                    return std::nullopt;
                }
            }
            const auto scaledEvent = [&](Event event)
            {
                const Tick start = event.tick;
                event.tick = std::min(scale(start), length - 1);
                if (auto* note = std::get_if<Note>(&event.data))
                {
                    note->duration = scale(start + note->duration) - scale(start);
                }
                return event;
            };
            for (const auto& take : content->takes)
            {
                Take scaledTake = take;
                scaledTake.from = std::min(scale(take.from), length - 1);
                scaledTake.to = std::min(std::max(scale(take.to), scaledTake.from + 1), length);
                scaledTake.events = {};
                for (const auto& event : take.events.all())
                {
                    auto moved = scaledEvent(event);
                    if (moved.tick >= scaledTake.to)
                    {
                        if (auto* note = std::get_if<Note>(&moved.data))
                        {
                            note->duration += moved.tick - (scaledTake.to - 1);
                        }
                        moved.tick = scaledTake.to - 1;
                    }
                    scaledTake.events.insert(std::move(moved));
                }
                scaled.takes.push_back(std::move(scaledTake));
            }
            for (const auto& range : content->comp)
            {
                const auto scaledFrom = scale(range.from);
                const auto scaledTo = scale(range.to);
                if (scaledFrom < scaledTo)
                {
                    scaled.comp.push_back({scaledFrom, scaledTo, range.take});
                }
            }
            for (auto choice : content->joins)
            {
                choice.at = scale(choice.at);
                scaled.joins.push_back(choice);
            }
            keepJoinChoices(scaled);
            for (auto ramp : content->ramps)
            {
                const Tick start = ramp.start;
                ramp.start = scale(start);
                ramp.length = std::max(scale(start + ramp.length) - ramp.start, Tick{1});
                const bool collides =
                    std::ranges::any_of(scaled.ramps, [&](const ControllerRamp& other)
                                        { return other.collides(ramp); });
                if (ramp.end() >= length || collides)
                {
                    error = "two ramps meet, or one meets its section's end, at " +
                            std::to_string(to.value) + " PPQN";
                    return std::nullopt;
                }
                scaled.ramps.push_back(ramp);
            }
            for (auto object : content->chords)
            {
                const Tick start = object.start;
                object.start = scale(start);
                object.length = std::max(scale(start + object.length) - object.start, Tick{1});
                const bool collides =
                    std::ranges::any_of(scaled.chords, [&](const ChordObject& other)
                                        { return other.collides(object); });
                if (object.end() > length || collides)
                {
                    error = "two chords overlap, or one passes its section's end, at " +
                            std::to_string(to.value) + " PPQN";
                    return std::nullopt;
                }
                scaled.chords.push_back(object);
            }
            section.setContent(track->id(), std::move(scaled));
        }
        sections.push_back(std::move(section));
    }
    Song result{to, std::move(tracks), std::move(sections)};
    result.title = song.title;
    result.reserveTakeIds(song.nextTakeId());
    result.metronome = song.metronome;
    result.countIn = song.countIn;
    result.playbackLeadIn = song.playbackLeadIn;
    result.repeatPlaybackLeadIn = song.repeatPlaybackLeadIn;
    result.repeatRecordingLeadIn = song.repeatRecordingLeadIn;
    result.recordMode = song.recordMode;
    // Sections are made again, so ranges are found again by their places.
    const auto rescaledRange = [&](const std::optional<ArmedRange>& armed)
    {
        auto range = armed ? saved(song, *armed) : std::nullopt;
        if (!range)
            return std::optional<ArmedRange>{};
        if (auto* time = std::get_if<ArmedRange::OfTime>(&range->source))
            *time = {scale(time->from), scale(time->to)};
        return restored(result, *range);
    };
    result.punch = rescaledRange(song.punch);
    result.loop = rescaledRange(song.loop);
    result.loopOn = song.loopOn;
    result.punchOn = song.punchOn;
    result.arrangeTempoStrip = song.arrangeTempoStrip;
    result.rollTempoStrip = song.rollTempoStrip;
    return result;
}

} // namespace

namespace
{

// A part's one take, if it's written plainly: it covers the section and nothing is chosen.
const Take* plainTake(const TrackContent& part, Tick length)
{
    return part.takes.size() == 1 && part.comp.empty() && part.takes[0].from == 0 &&
                   part.takes[0].to == length
               ? &part.takes[0]
               : nullptr;
}

} // namespace

int formatFor(const Song& song)
{
    constexpr int kFirstKept = 3; // the first with a promise that later Modals open it
    const bool ranged = std::ranges::any_of(song.tracks(), [](const auto& track)
                                            { return !track->leadingRange.whole(); });
    return ranged ? 4 : kFirstKept;
}

std::string writeSong(const Song& song)
{
    const auto ppqn = song.ppqn();
    std::string out;
    const auto line = [&](int indent, const std::string& text)
    {
        out.append(static_cast<std::size_t>(indent) * 2, ' ');
        out += text;
        out += '\n';
    };

    line(0, "modal-song " + std::to_string(formatFor(song)) + " modal=" + std::string{version()});
    line(0, "song " + quotedText(song.title) + " ppqn=" + std::to_string(ppqn.value) +
                (song.nextTakeId() > 1 ? " next-take=" + std::to_string(song.nextTakeId()) : ""));

    const auto& metronome = song.metronome;
    std::string metronomeLine =
        "metronome when=" + std::string{kWhens[static_cast<std::size_t>(metronome.when)]} +
        " ch=" + std::to_string(metronome.channel) +
        " downbeat=" + pitchName(metronome.downbeatNote) +
        " downbeatvel=" + std::to_string(metronome.downbeatVelocity) +
        " beat=" + pitchName(metronome.beatNote) +
        " beatvel=" + std::to_string(metronome.beatVelocity) + " len=" + toString(metronome.length);
    if (!metronome.port.empty())
    {
        metronomeLine += " port=" + quotedText(metronome.port);
    }
    line(0, metronomeLine);
    const auto writeLeadIn =
        [&](std::string_view name, const CountInSettings& settings, bool everyPass = false)
    {
        const auto mode = kModes[static_cast<std::size_t>(settings.mode)];
        line(0, std::string{name} + " mode=" + std::string{mode} + " bars=" +
                    std::to_string(settings.bars) + " beats=" + std::to_string(settings.beats) +
                    " preroll=" + std::to_string(settings.preRollBars) +
                    (settings.preRollBeats > 0
                         ? " prerollbeats=" + std::to_string(settings.preRollBeats)
                         : std::string{}) +
                    (everyPass ? " loop=every" : ""));
    };
    writeLeadIn("countin", song.countIn, song.repeatRecordingLeadIn);
    if (song.playbackLeadIn != kDefaultPlaybackLeadIn || song.repeatPlaybackLeadIn)
        writeLeadIn("playback-lead-in", song.playbackLeadIn, song.repeatPlaybackLeadIn);
    if (song.recordMode == RecordMode::Overdub)
    {
        line(0, "record mode=overdub");
    }
    const auto writeRange =
        [&](std::string_view word, const std::optional<ArmedRange>& armed, std::string_view after)
    {
        const auto range = armed ? saved(song, *armed) : std::nullopt;
        if (!range)
            return;
        const auto number = [](std::size_t section) { return std::to_string(section + 1); };
        std::string text{word};
        if (const auto* of = std::get_if<SavedRange::OfSection>(&range->source))
            text += " section=" + number(of->section);
        else if (const auto* labels = std::get_if<SavedRange::OfLabels>(&range->source))
            text += " from=" + quotedText(labels->from.name) +
                    " from-section=" + number(labels->from.section) +
                    " to=" + quotedText(labels->to.name) +
                    " to-section=" + number(labels->to.section);
        else
        {
            const auto& time = std::get<ArmedRange::OfTime>(range->source);
            text += " from=" + positionText(song.meter(), time.from) +
                    " to=" + positionText(song.meter(), time.to);
        }
        line(0, text + std::string{after});
    };
    writeRange("punch", song.punch, song.punchOn ? "" : " off");
    writeRange("loop", song.loop, song.loopOn ? "" : " off");
    if (song.arrangeTempoStrip || song.rollTempoStrip)
    {
        const auto name = [](TempoStrip strip)
        {
            return strip == TempoStrip::Hidden  ? "hidden"
                   : strip == TempoStrip::Small ? "small"
                                                : "large";
        };
        std::string text = "tempo-strip";
        if (song.arrangeTempoStrip)
            text += std::string{" arrange="} + name(*song.arrangeTempoStrip);
        if (song.rollTempoStrip)
            text += std::string{" roll="} + name(*song.rollTempoStrip);
        line(0, text);
    }

    if (!song.tracks().empty())
    {
        line(0, "");
    }
    for (const auto& track : song.tracks())
    {
        std::string text = "track " + std::to_string(track->id().value) + " " +
                           quotedText(track->name) + " ch=" + std::to_string(track->channel);
        if (!track->port.empty())
        {
            text += " port=" + quotedText(track->port);
        }
        text += track->mute ? " mute" : "";
        text += track->solo ? " solo" : "";
        if (!track->input.empty())
        {
            text += " input=" + quotedText(track->input);
        }
        text += track->arm ? " arm" : "";
        text += track->thru ? "" : " thru=off";
        text += track->chaseNotes ? "" : " chase=off";
        // Said only where it isn't what having a drum map or none would mean.
        if (track->percussion != track->drumMap.has_value())
        {
            text += track->percussion ? " percussion=on" : " percussion=off";
        }
        const auto setting = [&text](std::string_view name, std::optional<std::uint8_t> number)
        {
            if (number)
            {
                text += " " + std::string{name} + "=" + std::to_string(*number);
            }
        };
        setting("bankmsb", track->programSetup.bankMsb);
        setting("banklsb", track->programSetup.bankLsb);
        setting("program", track->programSetup.program);
        if (track->transpose != 0)
        {
            text += " transpose=" + signedText(track->transpose);
        }
        if (track->velocityOffset != 0)
        {
            text += " velocity=" + signedText(track->velocityOffset);
        }
        if (track->timeOffset.amount() != 0 || track->timeOffset.musical())
        {
            text += " offset=" + offsetText(track->timeOffset);
        }
        const auto& quantize = track->quantize;
        text += quantize.on ? " quantize=on" : "";
        if (quantize.grid)
        {
            text += " qgrid=" + toString(*quantize.grid);
        }
        if (quantize.strength != 100)
        {
            text += " qstrength=" + std::to_string(quantize.strength);
        }
        if (quantize.swing != 50)
        {
            text += " qswing=" + std::to_string(quantize.swing);
        }
        if (quantize.move != QuantizeMove::Starts)
        {
            text += " qmove=" + std::string{quantizeMoveName(quantize.move)};
        }
        if (track->grid != Track::kDefaultGrid)
        {
            text += " grid=" + toString(track->grid);
        }
        if (track->noteLength)
        {
            text += " len=" + toString(*track->noteLength);
        }
        if (track->noteVelocity != Track::kDefaultVelocity)
        {
            text += " vel=" + std::to_string(track->noteVelocity);
        }
        if (track->lane != Lane{})
        {
            text += " lane=" + toString(track->lane);
        }
        if (track->laneHeight != LaneHeight::Rows)
        {
            text += " laneheight=" + std::string{toString(track->laneHeight)};
        }
        for (std::size_t i = 0; i < track->ghosts.size(); ++i)
        {
            text += (i == 0 ? " ghosts=" : ",") + std::to_string(track->ghosts[i].value);
        }
        if (track->ghostPercussion)
        {
            text += *track->ghostPercussion == GhostPercussion::Band ? " ghostpercussion=band"
                                                                     : " ghostpercussion=pitches";
        }
        if (!track->leadingRange.whole())
        {
            text += " leadingrange=" +
                    pitchName(static_cast<std::uint8_t>(track->leadingRange.lowest)) + "," +
                    pitchName(static_cast<std::uint8_t>(track->leadingRange.highest));
        }
        line(0, text);
        if (track->drumMap)
        {
            line(1, "drum-map " + quotedText(track->drumMap->name));
            for (std::size_t note = 0; note < track->drumMap->notes.size(); ++note)
            {
                if (!track->drumMap->notes[note].empty())
                {
                    line(1, "drum-note " + std::to_string(note) + " " +
                                quotedText(track->drumMap->notes[note]));
                }
                if (track->drumMap->alwaysShow[note])
                    line(1, "drum-always-show " + std::to_string(note));
            }
        }
    }

    const EventText eventText{ppqn};
    // A muted event says so last, after its values.
    const auto eventLine = [&](const MeterMap& meter, const Event& event)
    {
        return positionText(meter, event.tick) + " " + std::visit(eventText, event.data) +
               (event.muted ? " " + std::string{kMuted} : std::string{});
    };
    for (const auto& section : song.sections())
    {
        const auto& meter = section->meter();
        const auto bars = meter.toBarBeatTick(section->length() - 1).bar;
        std::string text =
            "section " + quotedText(section->name()) + " bars=" + std::to_string(bars);
        if (section->colour())
        {
            text += " colour=" + quotedText(*section->colour());
        }
        line(0, "");
        line(0, text);
        for (const auto& change : meter.changes())
        {
            line(1, "meter " + positionText(meter, change.tick) + " " +
                        signatureText(change.signature));
        }
        for (const auto& change : section->tempo())
        {
            line(1, "tempo " + positionText(meter, change.tick) + " " + bpmText(change.tempo) +
                        (change.muted ? " " + std::string{kMuted} : std::string{}));
        }
        for (const auto& ramp : section->tempoRamps())
        {
            std::string rampText = "tempo-ramp " + positionText(meter, ramp.start) +
                                   " len=" + lengthText(ramp.length, ppqn) +
                                   " from=" + bpmText(ramp.from) + " to=" + bpmText(ramp.to);
            if (ramp.shape != TempoRamp::Shape::Linear)
            {
                rampText += " shape=" + std::string{toString(ramp.shape)};
            }
            if (ramp.amount != 0)
            {
                rampText += " amount=" + std::to_string(ramp.amount);
            }
            if (ramp.density != TempoRamp::kDefaultDensity)
            {
                rampText += " density=" + std::to_string(ramp.density);
            }
            if (ramp.muted)
            {
                rampText += " " + std::string{kMuted};
            }
            line(1, rampText);
        }
        for (const auto& change : section->keys())
        {
            line(1, "key " + positionText(meter, change.tick) + " " + keyText(change.key));
        }
        for (const auto& label : section->labels())
        {
            line(1, "label " + positionText(meter, label.tick) + " " + quotedText(label.name));
        }
        for (const auto& mark : section->marks())
        {
            std::string markText =
                "mark " + std::string(1, mark.letter) + " " + positionText(meter, mark.tick);
            if (mark.track)
            {
                markText += " track=" + std::to_string(mark.track->value);
            }
            if (mark.pitch != Mark::kNoPitch)
            {
                markText += " pitch=" + pitchName(static_cast<std::uint8_t>(mark.pitch));
            }
            line(1, markText);
        }
        for (const auto& track : song.tracks())
        {
            const auto* content = section->content(track->id());
            if (content == nullptr)
            {
                continue;
            }
            // A part with one take over the section and no choices is written plainly, its
            // take's number and colour on its track line (decided 27 November 2026).
            const auto* single = plainTake(*content, section->length());
            line(1, "track " + std::to_string(track->id().value) +
                        (single ? " take=" + std::to_string(single->id) +
                                      " colour=" + std::to_string(single->colour + 1)
                                : ""));
            const auto& trackMeter = content->meter ? *content->meter : meter;
            if (content->meter)
            {
                for (const auto& change : content->meter->changes())
                {
                    line(2, "meter " + positionText(trackMeter, change.tick) + " " +
                                signatureText(change.signature));
                }
            }
            for (const auto& ramp : content->ramps)
            {
                std::string rampText =
                    "ramp " + positionText(trackMeter, ramp.start) + " " + toString(ramp.lane) +
                    " len=" + lengthText(ramp.length, ppqn) + " from=" + std::to_string(ramp.from) +
                    " to=" + std::to_string(ramp.to);
                if (ramp.shape != ControllerRamp::Shape::Linear)
                {
                    rampText += " shape=" + std::string{toString(ramp.shape)};
                }
                if (ramp.amount != 0)
                {
                    rampText += " amount=" + std::to_string(ramp.amount);
                }
                if (ramp.density != ControllerRamp::kDefaultDensity)
                {
                    rampText += " density=" + std::to_string(ramp.density);
                }
                if (ramp.muted)
                {
                    rampText += " " + std::string{kMuted};
                }
                line(2, rampText);
            }
            for (const auto& object : content->chords)
            {
                const auto name = writtenChord(object.chord);
                std::string chordText =
                    "chord " + positionText(trackMeter, object.start) + " " +
                    (name.find(' ') == std::string::npos ? name : quotedText(name)) +
                    " len=" + lengthText(object.length, ppqn);
                if (object.registerPitch != ChordObject::kDefaultRegister)
                {
                    chordText +=
                        " register=" + pitchName(static_cast<std::uint8_t>(object.registerPitch));
                }
                if (object.inversion != 0)
                {
                    chordText += " inversion=" + std::to_string(object.inversion);
                }
                if (object.shape != ChordObject::Shape::None)
                {
                    chordText += " shape=" + std::string{toString(object.shape)};
                }
                if (object.nearest)
                {
                    chordText += " leading=nearest";
                }
                if (object.velocity != ChordObject::kDefaultVelocity)
                {
                    chordText += " vel=" + std::to_string(object.velocity);
                }
                if (object.muted)
                {
                    chordText += " " + std::string{kMuted};
                }
                line(2, chordText);
            }
            if (single)
            {
                for (const auto& event : single->events.all())
                {
                    line(2, eventLine(trackMeter, event));
                }
                continue;
            }
            // Each take after the part, its events under it, as played.
            for (const auto& take : content->takes)
            {
                std::string takeText = "take " + std::to_string(take.id) + " " +
                                       positionText(trackMeter, take.from) + " " +
                                       positionText(trackMeter, take.to);
                if (take.recorded != 0)
                {
                    takeText += " recorded=" + std::to_string(take.recorded);
                }
                takeText += " colour=" + std::to_string(take.colour + 1);
                line(2, takeText);
                for (const auto& event : take.events.all())
                {
                    line(3, eventLine(trackMeter, event));
                }
            }
            for (const auto& range : content->comp)
            {
                line(2, "comp " + std::to_string(range.take) + " " +
                            positionText(trackMeter, range.from) + " " +
                            positionText(trackMeter, range.to));
            }
            for (const auto& choice : content->joins)
            {
                std::string what;
                switch (choice.stream.kind)
                {
                case JoinStream::Kind::Note:
                    what = "note " + pitchName(choice.stream.number);
                    break;
                case JoinStream::Kind::Controller:
                    what = "cc " + std::to_string(choice.stream.number);
                    break;
                case JoinStream::Kind::Program:
                    what = "program";
                    break;
                case JoinStream::Kind::PitchBend:
                    what = "bend";
                    break;
                case JoinStream::Kind::Pressure:
                    what = "pressure";
                    break;
                }
                line(2, "join " + positionText(trackMeter, choice.at) + " " +
                            std::to_string(choice.outgoing) + " " +
                            std::to_string(choice.incoming) + " " + what + " " +
                            std::string{kJoinRuleWords[static_cast<std::size_t>(choice.rule)]});
            }
        }
    }
    return out;
}

EventParseResult parseEvent(std::string_view text)
{
    return Reader{}.event(text);
}

SongReadResult readSong(std::string_view text, Ppqn ppqn)
{
    auto result = Reader{}.read(text);
    if (result.song && result.song->ppqn() != ppqn)
    {
        auto song = rescaled(*result.song, ppqn, result.error);
        result.song = std::move(song);
    }
    if (result.song)
    {
        auto& song = *result.song;
        song.endLeadingFromNone();
        std::vector<std::shared_ptr<const Track>> drums;
        std::ranges::copy_if(
            song.tracks(), std::back_inserter(drums), [&](const auto& track)
            { return track->percussion && !song.chordObjects(track->id()).empty(); });
        for (const auto& track : drums)
        {
            const auto count = song.chordObjects(track->id()).size();
            std::vector<std::size_t> all(count);
            std::iota(all.begin(), all.end(), std::size_t{0});
            song.bakeChordObjects(track->id(), all);
            result.warnings.push_back(track->name +
                                      (count == 1 ? "'s chord object is" : "'s chord objects are") +
                                      " notes now, as a percussion track can't have chord objects");
        }
    }
    return result;
}

std::string writeSongFile(const Song& song, const std::filesystem::path& path)
{
    const auto text = writeSong(song);
    return writeFileAtomically(path,
                               {reinterpret_cast<const std::uint8_t*>(text.data()), text.size()});
}

std::optional<int> songFileFormat(const std::filesystem::path& path)
{
    constexpr std::string_view kHeader = "modal-song ";
    std::array<char, 32> start{};
    std::ifstream file{path, std::ios::binary};
    file.read(start.data(), start.size());
    std::string_view text{start.data(), static_cast<std::size_t>(file.gcount())};
    if (!text.starts_with(kHeader))
    {
        return std::nullopt;
    }
    text.remove_prefix(kHeader.size());
    const auto format = parseInteger(text.substr(0, text.find_first_of(" \r\n")), 1,
                                     std::numeric_limits<int>::max());
    return format ? std::optional{static_cast<int>(*format)} : std::nullopt;
}

SongReadResult readSongFile(const std::filesystem::path& path, Ppqn ppqn)
{
    SongReadResult result;
    const auto bytes = readFile(path, kMaxFileSize, "a song", result.error);
    if (!result.error.empty())
    {
        return result;
    }
    result = readSong({reinterpret_cast<const char*>(bytes.data()), bytes.size()}, ppqn);
    if (!result.error.empty())
    {
        result.error = textOf(path) + ", " + result.error;
    }
    return result;
}

} // namespace modal::core
