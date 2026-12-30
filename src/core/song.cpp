// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/song.hpp>
#include <modal/core/takes.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cassert>
#include <charconv>
#include <iterator>
#include <limits>
#include <string_view>
#include <utility>

namespace modal::core
{

namespace
{

constexpr Tick kForever = std::numeric_limits<Tick>::max();

bool onBarLine(const MeterMap& meter, Tick tick)
{
    const auto position = meter.toBarBeatTick(tick);
    return position.beat == 1 && position.tick == 0;
}

Tick barLineAtOrAfter(const MeterMap& meter, Tick tick)
{
    return onBarLine(meter, tick) ? tick : meter.barStart(meter.toBarBeatTick(tick).bar + 1);
}

// The part of a meter from one tick until another, positioned from the first, where a new
// bar starts.
MeterMap meterBetween(const MeterMap& meter, Tick from, Tick to)
{
    MeterMap part{meter.ppqn(), meter.signatureAt(from)};
    for (const auto& change : meter.changes())
    {
        if (change.tick > from && change.tick < to)
        {
            part.set(change.tick - from, change.signature);
        }
    }
    return part;
}

// Makes a bar that would run past the end a remainder bar ending there. Returns whether there
// was one to cut.
bool cutAt(MeterMap& meter, Tick end)
{
    if (onBarLine(meter, end))
    {
        return false;
    }
    // Any other meter from the end makes the bar before it a remainder bar. Nothing after the
    // end matters, so the change goes again.
    const TimeSignature other =
        meter.signatureAt(end) == TimeSignature{1, 4} ? TimeSignature{1, 8} : TimeSignature{1, 4};
    meter.remove(meter.set(end, other));
    return true;
}

// The events starting from one tick until another, positioned from the first.
EventList eventsBetween(const EventList& events, Tick from, Tick to)
{
    EventList part;
    for (auto event : events.startingIn(from, to))
    {
        event.tick -= from;
        part.insert(std::move(event));
    }
    return part;
}

// The ramps starting from one tick until another, positioned from the first.
std::vector<ControllerRamp> rampsBetween(std::span<const ControllerRamp> ramps, Tick from, Tick to)
{
    std::vector<ControllerRamp> part;
    for (auto ramp : ramps)
    {
        if (ramp.start >= from && ramp.start < to)
        {
            ramp.start -= from;
            part.push_back(ramp);
        }
    }
    return part;
}

// The chord objects sounding from one tick until another, positioned from the first, each cut to
// that part of its length, so splitting a section cuts one across it in two.
std::vector<ChordObject> chordsBetween(std::span<const ChordObject> chords, Tick from, Tick to)
{
    std::vector<ChordObject> part;
    for (auto object : chords)
    {
        const Tick start = std::max(object.start, from);
        const Tick end = std::min(object.end(), to);
        if (start < end)
        {
            object.start = start - from;
            object.length = end - start;
            part.push_back(object);
        }
    }
    return part;
}

// The takes recording from one tick until another, each cut to that part of its span with the
// events starting there, positioned from the first.
std::vector<Take> takesBetween(std::span<const Take> takes, Tick from, Tick to)
{
    std::vector<Take> part;
    for (const auto& take : takes)
    {
        const Tick start = std::max(take.from, from);
        const Tick end = std::min(take.to, to);
        if (start >= end)
        {
            continue;
        }
        Take cut = take;
        cut.from = start - from;
        cut.to = end - from;
        cut.events = {};
        for (auto event : take.events.startingIn(start, end))
        {
            event.tick -= from;
            cut.events.insert(std::move(event));
        }
        part.push_back(std::move(cut));
    }
    return part;
}

// A part of a track's content from one tick until another, positioned from the first.
TrackContent contentBetween(const TrackContent& content, Tick from, Tick to)
{
    TrackContent result{std::nullopt, rampsBetween(content.ramps, from, to),
                        takesBetween(content.takes, from, to)};
    result.chords = chordsBetween(content.chords, from, to);
    if (!result.takes.empty())
    {
        for (const auto& range : content.comp)
        {
            const auto start = std::max(from, range.from);
            const auto end = std::min(to, range.to);
            if (start < end)
            {
                result.comp.push_back({start - from, end - from, range.take});
            }
        }
        // A join at the piece's start isn't one: a section's start never is.
        for (auto choice : content.joins)
        {
            if (choice.at > from && choice.at < to)
            {
                choice.at -= from;
                result.joins.push_back(choice);
            }
        }
        keepJoinChoices(result);
    }
    return result;
}

// Rejoins pieces of one take. Takes are numbered across the song, so two different takes can
// only share a number in a song written before that (decided 27 November 2026); such a take
// gets a new number from the song's count, `next`, together with its choices.
void joinTakes(TrackContent& content, const TrackContent& after, Tick at, std::uint32_t& next)
{
    std::map<std::uint32_t, std::uint32_t> ids;
    for (const auto& take : after.takes)
    {
        const auto it =
            std::ranges::find_if(content.takes, [&](const Take& t)
                                 { return t.id == take.id && t.recorded == take.recorded; });
        if (it != content.takes.end())
        {
            it->to = std::max(it->to, at + take.to);
            for (auto event : take.events.all())
            {
                event.tick += at;
                it->events.insert(std::move(event));
            }
            continue;
        }
        Take moved = take;
        if (content.take(take.id) != nullptr)
        {
            moved.id = next++;
            ids[take.id] = moved.id;
        }
        moved.from += at;
        moved.to += at;
        moved.events = {};
        for (auto event : take.events.all())
        {
            event.tick += at;
            moved.events.insert(std::move(event));
        }
        content.takes.push_back(std::move(moved));
    }
    for (auto range : after.comp)
    {
        if (const auto it = ids.find(range.take); it != ids.end())
        {
            range.take = it->second;
        }
        range.from += at;
        range.to += at;
        assignTake(content, range);
    }
    const auto renumbered = [&](std::uint32_t take)
    {
        const auto it = ids.find(take);
        return it == ids.end() ? take : it->second;
    };
    for (auto choice : after.joins)
    {
        choice.at += at;
        choice.outgoing = renumbered(choice.outgoing);
        choice.incoming = renumbered(choice.incoming);
        content.joins.push_back(choice);
    }
    keepJoinChoices(content);
}

// Where an event ends: a note's end, or just after any other event.
Tick endOf(const Event& event)
{
    const auto* note = std::get_if<Note>(&event.data);
    return event.tick + (note ? std::max(note->duration, Tick{1}) : Tick{1});
}

// A name made unique by a number after it, in brackets, as Windows numbers copies of a file
// (decided October 2026): the second with it is "Chorus (2)".
std::string numbered(const std::string& name, int n)
{
    return name + " (" + std::to_string(n) + ")";
}

// The tempo a section's changes play at a tick, the muted passed over.
Tempo tempoAt(std::span<const TempoChange> changes, Tick tick)
{
    auto it = std::ranges::upper_bound(changes, tick, {}, &TempoChange::tick);
    do
    {
        --it;
    } while (it->muted && it != changes.begin());
    return it->tempo;
}

// The ramps that play, hiding the tempo changes beneath them.
std::vector<TempoRamp> unmutedRamps(std::span<const TempoRamp> ramps)
{
    std::vector<TempoRamp> result;
    std::ranges::copy_if(ramps, std::back_inserter(result),
                         [](const TempoRamp& ramp) { return !ramp.muted; });
    return result;
}

// The tempo playing at a tick of a section, with its ramps.
Tempo playedTempoAt(const Section& section, Tick tick)
{
    return tempoAt(section.playedTempo(), tick);
}

// The tempo for a section starting at a tick of another, so it plays as before: the tempo
// playing there, or, where a ramp starts there and goes with it, the tempo beneath the ramp.
Tempo startingTempoAt(const Section& section, Tick tick)
{
    const auto ramps = section.tempoRamps();
    return std::ranges::find(ramps, tick, &TempoRamp::start) != ramps.end()
               ? tempoAt(section.tempo(), tick)
               : playedTempoAt(section, tick);
}

// A key as a song keeps it: without its scale's other names, which are only for typing it, and
// which the song file doesn't hold.
std::optional<Key> keptKey(std::optional<Key> key)
{
    if (key)
    {
        key->scale.aliases.clear();
    }
    return key;
}

std::optional<Key> startingKeyAt(const Section& section, Tick tick)
{
    const auto* key = section.keyAt(tick);
    return key ? std::optional{*key} : std::nullopt;
}

// The tempo ramps starting from one tick until another, positioned from the first.
std::vector<TempoRamp> tempoRampsBetween(std::span<const TempoRamp> ramps, Tick from, Tick to)
{
    std::vector<TempoRamp> part;
    for (auto ramp : ramps)
    {
        if (ramp.start >= from && ramp.start < to)
        {
            ramp.start -= from;
            part.push_back(ramp);
        }
    }
    return part;
}

} // namespace

const Take* TrackContent::take(std::uint32_t id) const
{
    const auto it = std::ranges::find(takes, id, &Take::id);
    return it == takes.end() ? nullptr : &*it;
}

JoinRule defaultJoinRule(JoinStream stream)
{
    return joinRules(stream).front();
}

std::span<const JoinRule> joinRules(JoinStream stream)
{
    static constexpr std::array kNotes{JoinRule::Retrigger, JoinRule::Tie, JoinRule::KeepOutgoing};
    static constexpr std::array kPedals{JoinRule::Held, JoinRule::OutgoingRelease,
                                        JoinRule::IncomingOnly};
    static constexpr std::array kCarried{JoinRule::Carry, JoinRule::AtEntry, JoinRule::Next};
    // Pitch bend and aftertouch take the incoming take's value by default, a bend carried
    // from the outgoing take leaving every incoming note bent (decided 1 December 2026).
    static constexpr std::array kAtEntry{JoinRule::AtEntry, JoinRule::Carry, JoinRule::Next};
    switch (stream.kind)
    {
    case JoinStream::Kind::Note:
        return kNotes;
    case JoinStream::Kind::Controller:
        if (stream.number == 64 || stream.number == 66 || stream.number == 67)
        {
            return kPedals;
        }
        return kCarried;
    case JoinStream::Kind::Program:
        return kCarried;
    case JoinStream::Kind::PitchBend:
    case JoinStream::Kind::Pressure:
        return kAtEntry;
    }
    return kCarried;
}

std::uint8_t newTakeColour(std::span<const Take> takes)
{
    std::array<std::size_t, kTakeColours> used{};
    for (const auto& take : takes)
    {
        ++used[take.colour % kTakeColours];
    }
    return static_cast<std::uint8_t>(std::ranges::min_element(used) - used.begin());
}

TrackContent plainPart(EventList events, Tick length)
{
    TrackContent part;
    part.takes.push_back({0, 0, length, 0, std::move(events), 0});
    return part;
}

bool TrackContent::validTakes(Tick sectionLength) const
{
    for (const auto& source : takes)
    {
        if (source.id == 0 || take(source.id) != &source || source.from < 0 ||
            source.from >= source.to || source.to > sectionLength ||
            (!source.events.empty() &&
             (source.events[0].tick < source.from || source.events.all().back().tick >= source.to)))
        {
            return false;
        }
    }
    Tick end = 0;
    for (const auto& range : comp)
    {
        const auto* selected = take(range.take);
        if (range.from < end || range.from >= range.to || range.to > sectionLength ||
            (range.take != 0 &&
             (!selected || range.from < selected->from || range.to > selected->to)))
        {
            return false;
        }
        end = range.to;
    }
    return comp.empty() || !takes.empty();
}

Section::Section(std::string name, Tick length, MeterMap meter, Tempo tempo)
    : name_(std::move(name))
    , length_(length)
    , tempo_{{0, tempo}}
    , meter_(std::move(meter))
{
    assert(length > 0);
}

const TrackContent* Section::content(TrackId id) const
{
    const auto it = content_.find(id);
    return it == content_.end() ? nullptr : it->second.get();
}

void Section::addTempo(TempoChange change)
{
    assert(change.tick >= 0 && change.tick < length_);
    if (change.tick == 0)
    {
        tempo_.front() = change;
        return;
    }
    assert(change.tick > tempo_.back().tick);
    tempo_.push_back(change);
}

void Section::addTempoRamp(TempoRamp ramp)
{
    assert(ramp.valid() && ramp.end() < length_);
    assert(tempoRamps_.empty() || ramp.start > tempoRamps_.back().end());
    tempoRamps_.push_back(ramp);
}

std::vector<TempoChange> Section::playedTempo() const
{
    std::vector<TempoChange> unmuted;
    std::ranges::copy_if(tempo_, std::back_inserter(unmuted),
                         [](const TempoChange& change) { return !change.muted; });
    return withTempoRamps(unmuted, unmutedRamps(tempoRamps_), meter_.ppqn());
}

std::vector<WrittenTempo> Section::writtenTempo() const
{
    const auto playing = unmutedRamps(tempoRamps_);
    std::vector<WrittenTempo> result;
    for (const auto& change : tempo_)
    {
        if (std::ranges::none_of(playing,
                                 [&](const TempoRamp& ramp) { return ramp.owns(change.tick); }))
        {
            result.push_back({change, std::nullopt});
        }
    }
    for (std::size_t r = 0; r < tempoRamps_.size(); ++r)
    {
        for (auto change : tempoRampChanges(tempoRamps_[r], meter_.ppqn()))
        {
            change.muted = tempoRamps_[r].muted;
            result.push_back({change, r});
        }
    }
    std::ranges::stable_sort(result, {}, [](const WrittenTempo& w) { return w.change.tick; });
    return result;
}

const Key* Section::keyAt(Tick tick) const
{
    const auto it = std::ranges::upper_bound(keys_, tick, {}, &KeyChange::tick);
    return it != keys_.begin() && std::prev(it)->key ? &*std::prev(it)->key : nullptr;
}

void Section::addKey(KeyChange change)
{
    assert(change.tick >= 0 && change.tick < length_);
    assert(keys_.empty() || change.tick >= keys_.back().tick);
    if (!keys_.empty() && keys_.back().tick == change.tick)
    {
        keys_.pop_back();
    }
    // A change to no key means something only after a key.
    if (change.key || (!keys_.empty() && keys_.back().key))
    {
        keys_.push_back({change.tick, keptKey(std::move(change.key))});
    }
}

void Section::addLabel(Label label)
{
    assert(label.tick >= 0 && label.tick < length_);
    assert(labels_.empty() || label.tick > labels_.back().tick);
    labels_.push_back(std::move(label));
}

void Section::addMark(Mark mark)
{
    assert(mark.tick >= 0 && mark.tick < length_);
    assert(std::ranges::find(marks_, mark.letter, &Mark::letter) == marks_.end());
    marks_.insert(std::ranges::upper_bound(marks_, mark.letter, {}, &Mark::letter),
                  std::move(mark));
}

void Section::setContent(TrackId id, TrackContent content)
{
    if (content.empty())
    {
        content_.erase(id);
        return;
    }
    content_[id] = std::make_shared<const TrackContent>(std::move(content));
}

bool operator==(const Section& a, const Section& b)
{
    const auto sameContent = [](const auto& x, const auto& y)
    { return x.first == y.first && (x.second == y.second || *x.second == *y.second); };
    return a.name_ == b.name_ && a.colour_ == b.colour_ && a.length_ == b.length_ &&
           a.tempo_ == b.tempo_ && a.tempoRamps_ == b.tempoRamps_ && a.meter_ == b.meter_ &&
           a.keys_ == b.keys_ && a.labels_ == b.labels_ && a.marks_ == b.marks_ &&
           std::ranges::equal(a.content_, b.content_, sameContent);
}

std::uint64_t Section::newId()
{
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

std::uint64_t Song::newIdentity()
{
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}

Song::Song(Ppqn ppqn)
    : tempo_(ppqn)
    , sourceTempo_(ppqn)
    , meter_(ppqn)
{
    const MeterMap meter{ppqn};
    sections_.push_back(std::make_shared<Section>("Section 1", meter.barStart(kNewSongBars + 1),
                                                  meter, kDefaultTempo));
    rebuildConductor();
}

Song::Song(Ppqn ppqn, std::vector<Track> tracks, std::vector<Section> sections,
           std::uint32_t nextTakeId)
    : tempo_(ppqn)
    , sourceTempo_(ppqn)
    , meter_(ppqn)
{
    assert(!sections.empty());
    for (auto& track : tracks)
    {
        nextTrackId_ = std::max(nextTrackId_, track.id().value + 1);
        tracks_.push_back(std::make_shared<const Track>(std::move(track)));
    }
    for (auto& track : tracks_)
    {
        if (!track->ghosts.empty())
        {
            auto copy = std::make_shared<Track>(*track);
            tidyGhosts(*copy);
            track = std::move(copy);
        }
    }
    nextTakeId_ = std::max(nextTakeId_, nextTakeId);
    for (auto& section : sections)
    {
        assert(section.meter_.ppqn() == ppqn);
        for (const auto& [id, content] : section.content_)
        {
            for (const auto& take : content->takes)
            {
                nextTakeId_ = std::max(nextTakeId_, take.id + 1);
            }
        }
    }
    // Then the takes still to be numbered, in order through the song.
    for (auto& section : sections)
    {
        for (auto& [id, content] : section.content_)
        {
            if (std::ranges::any_of(content->takes, [](const Take& take) { return take.id == 0; }))
            {
                auto numbered = *content;
                for (auto& take : numbered.takes)
                {
                    if (take.id == 0)
                    {
                        take.id = newTakeId();
                    }
                }
                content = std::make_shared<const TrackContent>(std::move(numbered));
            }
        }
        sections_.push_back(std::make_shared<const Section>(std::move(section)));
    }
    rebuildAll();
}

Song::Song(Parts parts)
    : title(std::move(parts.title))
    , metronome(std::move(parts.metronome))
    , countIn(parts.countIn)
    , playbackLeadIn(parts.playbackLeadIn)
    , repeatPlaybackLeadIn(parts.repeatPlaybackLeadIn)
    , repeatRecordingLeadIn(parts.repeatRecordingLeadIn)
    , recordMode(parts.recordMode)
    , punch(std::move(parts.punch))
    , punchOn(parts.punchOn)
    , loop(std::move(parts.loop))
    , loopOn(parts.loopOn)
    , arrangeTempoStrip(parts.arrangeTempoStrip)
    , rollTempoStrip(parts.rollTempoStrip)
    , tracks_(std::move(parts.tracks))
    , sections_(std::move(parts.sections))
    , nextTrackId_(parts.nextTrackId)
    , nextTakeId_(parts.nextTakeId)
    , identity_(parts.identity)
    , tempo_(parts.ppqn)
    , sourceTempo_(parts.ppqn)
    , meter_(parts.ppqn)
{
    assert(!sections_.empty());
    rebuildAll();
}

Song::Parts Song::parts() const
{
    return {ppqn(),
            title,
            metronome,
            countIn,
            playbackLeadIn,
            repeatPlaybackLeadIn,
            repeatRecordingLeadIn,
            recordMode,
            punch,
            punchOn,
            loop,
            loopOn,
            arrangeTempoStrip,
            rollTempoStrip,
            tracks_,
            sections_,
            nextTrackId_,
            nextTakeId_,
            identity_};
}

bool operator==(const Song& a, const Song& b)
{
    const auto same = [](const auto& x, const auto& y) { return x == y || *x == *y; };
    return a.ppqn() == b.ppqn() && a.title == b.title && a.metronome == b.metronome &&
           a.countIn == b.countIn && a.playbackLeadIn == b.playbackLeadIn &&
           a.repeatPlaybackLeadIn == b.repeatPlaybackLeadIn &&
           a.repeatRecordingLeadIn == b.repeatRecordingLeadIn && a.recordMode == b.recordMode &&
           a.punch == b.punch && a.punchOn == b.punchOn && a.loop == b.loop &&
           a.loopOn == b.loopOn && a.arrangeTempoStrip == b.arrangeTempoStrip &&
           a.rollTempoStrip == b.rollTempoStrip && std::ranges::equal(a.tracks_, b.tracks_, same) &&
           std::ranges::equal(a.sections_, b.sections_, same);
}

const Track* Song::track(TrackId id) const
{
    const auto index = indexOf(id);
    return index < tracks_.size() ? tracks_[index].get() : nullptr;
}

TrackId Song::addTrack(std::string name)
{
    return addTrack(tracks_.size(), std::move(name));
}

TrackId Song::addTrack(std::size_t position, std::string name)
{
    assert(position <= tracks_.size());
    const TrackId id{nextTrackId_++};
    auto track = std::make_shared<Track>(id);
    track->name = std::move(name);
    const auto offset = static_cast<std::ptrdiff_t>(position);
    tracks_.insert(tracks_.begin() + offset, std::move(track));
    const auto none = std::make_shared<const EventList>();
    const auto noTakes = std::make_shared<const Takes>();
    flattened_.insert(flattened_.begin() + offset,
                      Flattened{meter_,
                                none,
                                none,
                                {},
                                noTakes,
                                noTakes,
                                none,
                                none,
                                std::make_shared<const std::vector<JoinedNote>>(),
                                {},
                                none});
    return id;
}

bool Song::moveTracks(std::size_t first, std::size_t count, std::size_t to)
{
    if (count == 0 || first + count > tracks_.size() || to + count > tracks_.size())
    {
        return false;
    }
    const auto move = [&](auto& items)
    {
        const auto begin = items.begin();
        const auto from = static_cast<std::ptrdiff_t>(first);
        const auto size = static_cast<std::ptrdiff_t>(count);
        const auto at = static_cast<std::ptrdiff_t>(to);
        if (to < first)
        {
            std::rotate(begin + at, begin + from, begin + from + size);
        }
        else
        {
            std::rotate(begin + from, begin + from + size, begin + at + size);
        }
    };
    move(tracks_);
    move(flattened_);
    return true;
}

bool Song::updateTrack(TrackId id, const std::function<void(Track&)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return false;
    }
    auto copy = std::make_shared<Track>(*tracks_[index]);
    edit(*copy);
    assert(copy->id() == id);
    if (copy->drumMap && !tracks_[index]->drumMap)
    {
        copy->setPercussion(true);
    }
    if (copy->percussion && !flattened_[index].chords.empty())
    {
        return false;
    }
    tidyGhosts(*copy);
    const bool ranged = copy->leadingRange != tracks_[index]->leadingRange;
    tracks_[index] = std::move(copy);
    if (ranged)
    {
        playChords(index);
    }
    return true;
}

void Song::tidyGhosts(Track& track) const
{
    std::ranges::sort(track.ghosts);
    const auto again = std::ranges::unique(track.ghosts);
    track.ghosts.erase(again.begin(), again.end());
    std::erase_if(track.ghosts, [&](TrackId ghost)
                  { return ghost == track.id() || indexOf(ghost) == tracks_.size(); });
}

std::vector<TrackId> Song::ghostsHere(const TrackCopy& copy) const
{
    std::vector<TrackId> here;
    for (std::size_t i = 0; i < copy.settings.ghosts.size() && i < copy.ghosts.size(); ++i)
    {
        const auto& name = copy.ghosts[i];
        const auto* same = track(copy.settings.ghosts[i]);
        if (same != nullptr && same->name == name)
        {
            here.push_back(same->id());
            continue;
        }
        const auto named =
            std::ranges::find_if(tracks_, [&](const auto& each) { return each->name == name; });
        if (named != tracks_.end())
        {
            here.push_back((*named)->id());
        }
    }
    return here;
}

std::optional<TrackCopy> Song::copyTrack(TrackId id) const
{
    const auto* settings = track(id);
    if (!settings)
        return std::nullopt;
    TrackCopy copy{*settings, ppqn(), {}};
    for (const auto& section : sections_)
    {
        const auto* content = section->content(id);
        copy.parts.push_back({section->name(), section->length(),
                              content ? *content : TrackContent{}, section->meter()});
    }
    for (const auto ghost : settings->ghosts)
    {
        copy.ghosts.push_back(track(ghost)->name);
    }
    return copy;
}

bool Song::canInsertTrack(const TrackCopy& copy) const
{
    return copy.ppqn == ppqn();
}

namespace
{

// Whether a copy's parts match a song's sections by name and length.
bool sameSections(const TrackCopy& copy, std::span<const std::shared_ptr<const Section>> sections)
{
    if (copy.parts.size() != sections.size())
        return false;
    for (std::size_t i = 0; i < sections.size(); ++i)
    {
        if (copy.parts[i].length != sections[i]->length() ||
            copy.parts[i].section != sections[i]->name())
            return false;
    }
    return true;
}

// Whether a meter has the same bars over a span as another has from its start.
bool sameBars(const MeterMap& meter, Tick from, Tick length, const MeterMap& other)
{
    const auto at = meter.toBarBeatTick(from);
    if (at.beat != 1 || at.tick != 0 || meter.signatureAt(from) != other.signatureAt(0))
        return false;
    std::vector<MeterChange> here;
    std::vector<MeterChange> there;
    for (const auto& change : meter.changes())
    {
        if (change.tick > from && change.tick < from + length)
            here.push_back({change.tick - from, change.signature});
    }
    for (const auto& change : other.changes())
    {
        if (change.tick > 0 && change.tick < length)
            there.push_back(change);
    }
    return here == there;
}

} // namespace

std::optional<TrackId> Song::insertTrack(std::size_t position, const TrackCopy& copy)
{
    if (position > tracks_.size() || !canInsertTrack(copy))
        return std::nullopt;
    const std::string base = copy.settings.name.empty() ? "Track" : copy.settings.name;
    std::string name = base;
    for (int n = 2; std::ranges::any_of(tracks_, [&](const auto& t) { return t->name == name; });
         ++n)
        name = numbered(base, n);
    const auto ghosts = ghostsHere(copy);
    if (sameSections(copy, sections_))
    {
        const auto id = addTrack(position, name);
        updateTrack(id,
                    [&](Track& track)
                    {
                        track = copy.settings.withId(id);
                        track.name = name;
                        track.ghosts = ghosts;
                    });
        for (std::size_t i = 0; i < sections_.size(); ++i)
            updateContent(i, id, [&](TrackContent& content) { content = copy.parts[i].content; });
        rebuildMeters();
        rebuildEvents(position);
        return id;
    }

    // Along time: room for all of it first, in whole bars of the meter at the song's end.
    Tick length = 0;
    for (const auto& part : copy.parts)
        length += part.length;
    if (length > end())
    {
        const auto& last = *sections_.back();
        const MeterMap bars{ppqn(), last.meter_.signatureAt(last.length_ - 1)};
        const auto bar = *bars.toTick({2, 1, 0});
        insertEmptySection(sections_.size(), newSectionName(), (length - end() + bar - 1) / bar);
    }
    const auto id = addTrack(position, name);
    updateTrack(id,
                [&](Track& track)
                {
                    track = copy.settings.withId(id);
                    track.name = name;
                    track.ghosts = ghosts;
                });
    EventList events;
    std::vector<ControllerRamp> ramps;
    std::vector<ChordObject> chords;
    Tick offset = 0;
    for (const auto& part : copy.parts)
    {
        const auto playing = core::performedEvents(part.content);
        for (auto event : playing.all())
        {
            event.tick += offset;
            events.insert(std::move(event));
        }
        for (auto ramp : part.content.ramps)
        {
            ramp.start += offset;
            ramps.push_back(ramp);
        }
        for (auto object : part.content.chords)
        {
            object.start += offset;
            chords.push_back(object);
        }
        offset += part.length;
    }
    // A chord object across one of the song's section starts is cut there, as splitting a
    // section cuts it.
    std::vector<ChordObject> cut;
    for (std::size_t i = 0; i + 1 < starts_.size(); ++i)
    {
        const auto piece = chordsBetween(chords, starts_[i], starts_[i + 1]);
        for (auto object : piece)
        {
            object.start += starts_[i];
            cut.push_back(object);
        }
    }
    // A ramp the song's sections won't allow becomes the events it makes, in place of those
    // it hid, as converting it would.
    const auto put = [&]
    {
        return updateTrackContent(id,
                                  [&](EventList& source, std::vector<ControllerRamp>& kept)
                                  {
                                      source = events;
                                      kept = ramps;
                                  });
    };
    for (auto edit = put(); !edit.done() && edit.index < ramps.size(); edit = put())
    {
        const auto ramp = ramps[edit.index];
        ramps.erase(ramps.begin() + static_cast<std::ptrdiff_t>(edit.index));
        EventList made;
        for (const auto& event : events.all())
        {
            if (!ownedByRamp(event, std::span{&ramp, 1}))
                made.insert(event);
        }
        for (auto event : rampEvents(ramp, ppqn()))
            made.insert(std::move(event));
        events = std::move(made);
    }
    setChords(position, std::move(cut));
    // The copy's bars, where they differ from the song's.
    offset = 0;
    for (const auto& part : copy.parts)
    {
        keepBars(id, offset, part.length,
                 part.content.meter ? *part.content.meter : part.conductor);
        offset += part.length;
    }
    return id;
}

bool Song::keepBars(TrackId id, Tick from, Tick length, const MeterMap& bars)
{
    if (!track(id))
        return false;
    length = std::min(length, end() - from);
    if (length <= 0 || sameBars(meter(id), from, length, bars))
        return false;
    const auto changes = bars.changes();
    for (std::size_t i = 0; i < changes.size() && changes[i].tick < length; ++i)
    {
        const auto start = from + changes[i].tick;
        const auto stop =
            from + std::min(i + 1 < changes.size() ? changes[i + 1].tick : length, length);
        if (start < stop)
            setMeter(id, start, stop, changes[i].signature);
    }
    return true;
}

bool Song::removeTrack(TrackId id)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const auto& marks = sections_[i]->marks_;
        const bool marked =
            std::ranges::any_of(marks, [id](const Mark& m) { return m.track == id; });
        if (sections_[i]->content(id) || marked)
        {
            auto section = std::make_shared<Section>(*sections_[i]);
            section->content_.erase(id);
            std::erase_if(section->marks_, [id](const Mark& m) { return m.track == id; });
            sections_[i] = std::move(section);
        }
    }
    if (std::ranges::any_of(marks_, [id](const Mark& m) { return m.track == id; }))
    {
        rebuildConductor();
    }
    const auto offset = static_cast<std::ptrdiff_t>(index);
    tracks_.erase(tracks_.begin() + offset);
    flattened_.erase(flattened_.begin() + offset);
    for (auto& track : tracks_)
    {
        if (std::ranges::find(track->ghosts, id) != track->ghosts.end())
        {
            auto copy = std::make_shared<Track>(*track);
            std::erase(copy->ghosts, id);
            track = std::move(copy);
        }
    }
    return true;
}

std::size_t Song::sectionAt(Tick tick) const
{
    const auto it = std::ranges::upper_bound(starts_.begin(), std::prev(starts_.end()), tick);
    return static_cast<std::size_t>(std::max<std::ptrdiff_t>(it - starts_.begin() - 1, 0));
}

std::optional<Song::Split> Song::splitSection(Tick tick, std::string name)
{
    if (tick <= 0 || tick >= end())
    {
        return std::nullopt;
    }
    const auto index = sectionAt(tick);
    const Tick at = tick - starts_[index];
    if (at == 0 || rampAcross(tick))
    {
        return std::nullopt;
    }
    const Section& old = *sections_[index];

    auto first = std::make_shared<Section>(old);
    auto second =
        std::make_shared<Section>(uniqueSectionName(std::move(name)), old.length_ - at,
                                  meterBetween(old.meter_, at, kForever), startingTempoAt(old, at));
    first->length_ = at;
    first->meter_ = meterBetween(old.meter_, 0, at);
    Split split{index + 1, cutAt(first->meter_, at), {}};

    // The new section starts a new bar, so the rest of the old one may no longer be whole
    // bars: the last section grows to the next bar line, and any other ends in a remainder.
    if (index + 1 == sections_.size())
    {
        second->length_ = barLineAtOrAfter(second->meter_, second->length_);
    }
    else
    {
        cutAt(second->meter_, second->length_);
    }

    std::erase_if(first->tempo_, [at](const auto& change) { return change.tick >= at; });
    for (const auto& change : old.tempo_)
    {
        if (change.tick > at)
        {
            second->tempo_.push_back({change.tick - at, change.tempo, change.muted});
        }
    }
    first->tempoRamps_ = tempoRampsBetween(old.tempoRamps_, 0, at);
    second->tempoRamps_ = tempoRampsBetween(old.tempoRamps_, at, kForever);

    std::erase_if(first->keys_, [at](const auto& change) { return change.tick >= at; });
    second->addKey({0, startingKeyAt(old, at)});
    for (const auto& change : old.keys_)
    {
        if (change.tick > at)
        {
            second->addKey({change.tick - at, change.key});
        }
    }

    std::erase_if(first->labels_, [at](const auto& label) { return label.tick >= at; });
    for (const auto& label : old.labels_)
    {
        if (label.tick >= at)
        {
            second->labels_.push_back({label.tick - at, label.name});
        }
    }
    std::erase_if(first->marks_, [at](const Mark& mark) { return mark.tick >= at; });
    second->marks_.clear();
    for (auto mark : old.marks_)
    {
        if (mark.tick >= at)
        {
            mark.tick -= at;
            second->marks_.push_back(mark);
        }
    }

    first->content_.clear();
    for (const auto& [id, content] : old.content_)
    {
        auto before = contentBetween(*content, 0, at);
        auto after = contentBetween(*content, at, kForever);
        if (content->meter)
        {
            before.meter = meterBetween(*content->meter, 0, at);
            if (cutAt(*before.meter, at))
            {
                split.tracks.push_back(id);
            }
            after.meter = meterBetween(*content->meter, at, kForever);
        }
        if (!before.empty())
        {
            first->content_.emplace(id, std::make_shared<const TrackContent>(std::move(before)));
        }
        if (!after.empty())
        {
            second->content_.emplace(id, std::make_shared<const TrackContent>(std::move(after)));
        }
    }
    std::ranges::sort(split.tracks, {}, [this](TrackId id) { return indexOf(id); });

    sections_[index] = std::move(first);
    sections_.insert(sections_.begin() + static_cast<std::ptrdiff_t>(index) + 1, std::move(second));
    rebuildConductor();
    rebuildMeters();
    // A chord object across the split is now two.
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        rebuildChords(i);
    }
    return split;
}

std::string Song::newSectionName() const
{
    std::int64_t highest = 0;
    for (const auto& section : sections_)
    {
        const std::string_view name = section->name_;
        constexpr std::string_view kPrefix = "Section ";
        std::int64_t number = 0;
        const auto* end = name.data() + name.size();
        if (name.starts_with(kPrefix) &&
            std::from_chars(name.data() + kPrefix.size(), end, number).ptr == end)
        {
            highest = std::max(highest, number);
        }
    }
    return "Section " + std::to_string(highest + 1);
}

bool Song::removeSections(std::size_t index, std::size_t count)
{
    count = std::min(count, sections_.size() - std::min(index, sections_.size()));
    if (count == 0 || count >= sections_.size())
    {
        return false;
    }
    const auto first = sections_.begin() + static_cast<std::ptrdiff_t>(index);
    sections_.erase(first, first + static_cast<std::ptrdiff_t>(count));
    rebuildAll();
    return true;
}

bool Song::insertSections(std::size_t index,
                          std::span<const std::shared_ptr<const Section>> sections)
{
    index = std::min(index, sections_.size());
    // A copy's takes are takes of their own, with new numbers, so each copy of a performance
    // can be edited apart (decided 27 November 2026); the pieces of one take keep one number.
    std::map<std::pair<TrackId, std::uint32_t>, std::uint32_t> renumbered;
    for (const auto& section : sections)
    {
        auto copy = std::make_shared<Section>(*section);
        copy->id_ = Section::newId(); // a section of its own, however alike
        copy->name_ = uniqueSectionName(copy->name_);
        copy->marks_.clear();
        std::erase_if(copy->content_,
                      [this](const auto& entry)
                      {
                          return std::ranges::none_of(tracks_, [&](const auto& track)
                                                      { return track->id() == entry.first; });
                      });
        for (auto& [track, content] : copy->content_)
        {
            if (content->takes.empty())
            {
                continue;
            }
            auto changed = *content;
            const auto number = [&](std::uint32_t old)
            {
                const auto [it, added] = renumbered.try_emplace({track, old}, 0);
                if (added)
                {
                    it->second = newTakeId();
                }
                return it->second;
            };
            for (auto& take : changed.takes)
            {
                take.id = number(take.id);
            }
            for (auto& range : changed.comp)
            {
                if (range.take != 0)
                {
                    range.take = number(range.take);
                }
            }
            for (auto& choice : changed.joins)
            {
                choice.outgoing = choice.outgoing != 0 ? number(choice.outgoing) : 0;
                choice.incoming = choice.incoming != 0 ? number(choice.incoming) : 0;
            }
            content = std::make_shared<const TrackContent>(std::move(changed));
        }
        sections_.insert(sections_.begin() + static_cast<std::ptrdiff_t>(index++), std::move(copy));
    }
    if (sections.empty())
    {
        return false;
    }
    rebuildAll();
    return true;
}

std::vector<std::string>
Song::insertSectionsFrom(std::size_t index,
                         std::span<const std::shared_ptr<const Section>> sections,
                         std::span<const std::shared_ptr<const Track>> from)
{
    std::map<TrackId, TrackId> to;
    std::vector<TrackId> used;
    std::vector<std::string> added;
    std::vector<std::pair<TrackId, std::shared_ptr<const Track>>> made;
    for (const auto& source : from)
    {
        const auto id = source->id();
        if (std::ranges::none_of(sections,
                                 [id](const auto& s) { return s->content(id) != nullptr; }))
            continue;
        const auto match =
            std::ranges::find_if(tracks_,
                                 [&](const auto& track)
                                 {
                                     return track->name == source->name &&
                                            std::ranges::find(used, track->id()) == used.end();
                                 });
        if (match != tracks_.end())
        {
            to[id] = (*match)->id();
            used.push_back((*match)->id());
            continue;
        }
        const std::string base = source->name.empty() ? "Track" : source->name;
        std::string name = base;
        for (int n = 2;
             std::ranges::any_of(tracks_, [&](const auto& t) { return t->name == name; }); ++n)
            name = numbered(base, n);
        const auto addedId = addTrack(tracks_.size(), name);
        updateTrack(addedId,
                    [&](Track& track)
                    {
                        track = source->withId(addedId);
                        track.name = name;
                        track.ghosts.clear();
                    });
        to[id] = addedId;
        made.emplace_back(addedId, source);
        used.push_back(addedId);
        added.push_back(name);
    }
    // Their ghosts, once every track that came is here: as it came, or else by its name.
    for (const auto& [id, source] : made)
    {
        std::vector<TrackId> ghosts;
        for (const auto ghost : source->ghosts)
        {
            if (const auto it = to.find(ghost); it != to.end())
            {
                ghosts.push_back(it->second);
                continue;
            }
            const auto was = std::ranges::find(from, ghost, [](const auto& t) { return t->id(); });
            const auto named = was == from.end()
                                   ? tracks_.end()
                                   : std::ranges::find_if(tracks_, [&](const auto& track)
                                                          { return track->name == (*was)->name; });
            if (named != tracks_.end())
                ghosts.push_back((*named)->id());
        }
        if (!ghosts.empty())
            updateTrack(id, [&](Track& track) { track.ghosts = ghosts; });
    }
    std::vector<std::shared_ptr<const Section>> mapped;
    for (const auto& section : sections)
    {
        auto copy = std::make_shared<Section>(*section);
        copy->content_.clear();
        for (const auto& [id, content] : section->content_)
        {
            if (const auto it = to.find(id); it != to.end())
                copy->content_[it->second] = content;
        }
        mapped.push_back(std::move(copy));
    }
    insertSections(index, mapped);
    return added;
}

bool Song::insertEmptySection(std::size_t index, std::string name, std::int64_t bars)
{
    if (bars < 1)
    {
        return false;
    }
    index = std::min(index, sections_.size());
    // The meter and tempo where it goes: at the end of the section before, or the start of the
    // first.
    TimeSignature signature = sections_.front()->meter_.signatureAt(0);
    Tempo tempo = sections_.front()->tempo_.front().tempo;
    if (index > 0)
    {
        const Section& before = *sections_[index - 1];
        signature = before.meter_.signatureAt(before.length_ - 1);
        tempo = playedTempoAt(before, before.length_ - 1);
    }
    MeterMap meter{ppqn(), signature};
    auto section = std::make_shared<Section>(uniqueSectionName(std::move(name)),
                                             meter.barStart(bars + 1), meter, tempo);
    sections_.insert(sections_.begin() + static_cast<std::ptrdiff_t>(index), std::move(section));
    rebuildAll();
    return true;
}

std::size_t Song::moveSection(std::size_t index, std::ptrdiff_t by)
{
    if (index >= sections_.size())
    {
        return index;
    }
    const auto to = static_cast<std::size_t>(
        std::clamp<std::ptrdiff_t>(static_cast<std::ptrdiff_t>(index) + by, 0,
                                   static_cast<std::ptrdiff_t>(sections_.size()) - 1));
    if (to == index)
    {
        return index;
    }
    auto section = std::move(sections_[index]);
    sections_.erase(sections_.begin() + static_cast<std::ptrdiff_t>(index));
    sections_.insert(sections_.begin() + static_cast<std::ptrdiff_t>(to), std::move(section));
    rebuildAll();
    return to;
}

bool Song::resizeSection(std::size_t index, std::int64_t bars)
{
    if (index >= sections_.size() || bars == 0)
    {
        return false;
    }
    const Section& old = *sections_[index];
    auto section = std::make_shared<Section>(old);
    if (bars > 0)
    {
        // More bars of the last bar's meter, a whole bar of it even after a remainder bar.
        const auto signature = old.meter_.signatureAt(old.length_ - 1);
        section->meter_.set(old.length_, signature);
        MeterMap added{ppqn(), signature};
        section->length_ = old.length_ + added.barStart(bars + 1);
        for (auto& [id, content] : section->content_)
        {
            if (content->meter)
            {
                auto longer = *content;
                longer.meter->set(old.length_, longer.meter->signatureAt(old.length_ - 1));
                content = std::make_shared<const TrackContent>(std::move(longer));
            }
        }
    }
    else
    {
        const auto last = old.meter_.toBarBeatTick(old.length_ - 1).bar;
        if (last + bars < 1)
        {
            return false;
        }
        const Tick end = old.meter_.barStart(last + bars + 1);
        if (rampAcross(starts_[index] + end))
        {
            return false;
        }
        section->length_ = end;
        section->meter_ = meterBetween(old.meter_, 0, end);
        std::erase_if(section->tempo_, [end](const auto& change) { return change.tick >= end; });
        section->tempoRamps_ = tempoRampsBetween(old.tempoRamps_, 0, end);
        std::erase_if(section->keys_, [end](const auto& change) { return change.tick >= end; });
        std::erase_if(section->labels_, [end](const auto& label) { return label.tick >= end; });
        std::erase_if(section->marks_, [end](const Mark& mark) { return mark.tick >= end; });
        for (auto it = section->content_.begin(); it != section->content_.end();)
        {
            auto shorter = contentBetween(*it->second, 0, end);
            if (it->second->meter)
            {
                shorter.meter = meterBetween(*it->second->meter, 0, end);
                cutAt(*shorter.meter, end);
            }
            if (shorter.empty())
            {
                it = section->content_.erase(it);
                continue;
            }
            it->second = std::make_shared<const TrackContent>(std::move(shorter));
            ++it;
        }
    }
    sections_[index] = std::move(section);
    rebuildAll();
    return true;
}

bool Song::joinSections(std::size_t index)
{
    if (index + 1 >= sections_.size())
    {
        return false;
    }
    const Section& first = *sections_[index];
    const Section& second = *sections_[index + 1];
    const Tick at = first.length_;
    auto joined = std::make_shared<Section>(first);
    joined->length_ = first.length_ + second.length_;

    // A meter, then another from where the first section ends.
    const auto followedBy = [at](MeterMap meter, const MeterMap& after)
    {
        for (const auto& change : after.changes())
        {
            meter.set(at + change.tick, change.signature);
        }
        return meter;
    };
    joined->meter_ = followedBy(first.meter_, second.meter_);
    // The second's own tempo at its start goes only where it changes nothing, as heard or
    // beneath the ramps.
    for (const auto& change : second.tempo_)
    {
        if (change.tick > 0 || change.tempo != tempoAt(first.tempo_, at - 1) ||
            change.tempo != playedTempoAt(first, at - 1))
        {
            joined->tempo_.push_back({at + change.tick, change.tempo, change.muted});
        }
    }
    for (auto ramp : second.tempoRamps_)
    {
        ramp.start += at;
        joined->tempoRamps_.push_back(ramp);
    }
    // The second's own key at its start likewise, or its having none.
    if (const auto key = startingKeyAt(second, 0); key != startingKeyAt(first, at - 1))
    {
        joined->addKey({at, key});
    }
    for (const auto& change : second.keys_)
    {
        if (change.tick > 0)
        {
            joined->addKey({at + change.tick, change.key});
        }
    }
    for (const auto& label : second.labels_)
    {
        // Names stay unique within the section.
        std::string name = label.name;
        for (int n = 2;
             std::ranges::find(joined->labels_, name, &Label::name) != joined->labels_.end(); ++n)
        {
            name = numbered(label.name, n);
        }
        joined->labels_.push_back({at + label.tick, std::move(name)});
    }
    for (auto mark : second.marks_)
    {
        mark.tick += at;
        joined->marks_.insert(
            std::ranges::upper_bound(joined->marks_, mark.letter, {}, &Mark::letter), mark);
    }

    joined->content_.clear();
    std::vector<TrackId> ids;
    for (const auto& [id, content] : first.content_)
    {
        ids.push_back(id);
    }
    for (const auto& [id, content] : second.content_)
    {
        if (!first.content_.contains(id))
        {
            ids.push_back(id);
        }
    }
    for (const auto id : ids)
    {
        const auto* before = first.content(id);
        const auto* after = second.content(id);
        TrackContent content = before ? *before : TrackContent{};
        content.meter.reset();
        if (after)
        {
            joinTakes(content, *after, at, nextTakeId_);
            for (auto ramp : after->ramps)
            {
                ramp.start += at;
                content.ramps.push_back(ramp);
            }
            for (auto object : after->chords)
            {
                object.start += at;
                content.chords.push_back(object);
            }
        }
        if ((before && before->meter) || (after && after->meter))
        {
            content.meter = followedBy(before && before->meter ? *before->meter : first.meter_,
                                       after && after->meter ? *after->meter : second.meter_);
        }
        joined->content_.emplace(id, std::make_shared<const TrackContent>(std::move(content)));
    }

    sections_[index] = std::move(joined);
    sections_.erase(sections_.begin() + static_cast<std::ptrdiff_t>(index) + 1);
    rebuildAll();
    return true;
}

Song::BarsEdit Song::removeBars(Tick from, std::int64_t count)
{
    BarsEdit result;
    if (count < 1 || from < 0 || from >= end() || !onBarLine(meter_, from))
    {
        return result;
    }
    const Tick to = std::min(meter_.barStart(meter_.toBarBeatTick(from).bar + count), end());
    if (from == 0 && to == end())
    {
        return result; // a song keeps a bar
    }
    for (const Tick tick : {from, to})
    {
        if (const auto ramp = rampAcross(tick))
        {
            result.ramp = ramp;
            return result;
        }
    }
    // The bars cut out as sections of their own, then removed, and the section they were cut
    // from joined up again.
    const auto first = sectionAt(from);
    const auto last = sectionAt(to - 1);
    Song edited = *this;
    for (const Tick tick : {from, to})
    {
        if (tick < edited.end() && edited.starts_[edited.sectionAt(tick)] != tick)
        {
            const auto split = edited.splitSection(tick, sections_[sectionAt(tick)]->name_);
            if (!split || !split->tracks.empty())
            {
                result.misaligned = split ? std::optional{split->tracks.front()} : std::nullopt;
                return result;
            }
        }
    }
    const auto firstCut = edited.sectionAt(from);
    const auto cuts = edited.sectionAt(to - 1) - firstCut + 1;
    for (std::size_t i = 0; i < cuts; ++i)
    {
        auto piece = std::make_shared<Section>(*edited.sections_[firstCut + i]);
        piece->name_ = "From " + sections_[sectionAt(edited.starts_[firstCut + i])]->name_;
        result.removed.push_back(std::move(piece));
    }
    edited.removeSections(firstCut, cuts);
    const bool before = starts_[first] < from;
    const bool after = to < starts_[last] + sections_[last]->length_;
    if (before && after && first == last)
    {
        edited.joinSections(firstCut - 1);
    }
    else if (after)
    {
        // What's left of the last section, under its own name again.
        auto rest = std::make_shared<Section>(*edited.sections_[firstCut]);
        rest->id_ = sections_[last]->id_;
        rest->name_ = sections_[last]->name_;
        rest->colour_ = sections_[last]->colour_;
        edited.replaceSection(firstCut, std::move(rest));
    }
    *this = std::move(edited);
    result.done = true;
    return result;
}

Song::BarsEdit Song::insertBars(Tick at, std::int64_t count, std::optional<TimeSignature> signature)
{
    BarsEdit result;
    if (count < 1 || at < 0 || at >= end() || !onBarLine(meter_, at))
    {
        return result;
    }
    if (const auto ramp = rampAcross(at))
    {
        result.ramp = ramp;
        return result;
    }
    const auto index = sectionAt(at);
    const Section& old = *sections_[index];
    const Tick offset = at - starts_[index];
    const MeterMap meter{ppqn(), signature.value_or(old.meter_.signatureAt(offset))};
    auto added = std::make_shared<Section>(old.name_, meter.barStart(count + 1), meter,
                                           startingTempoAt(old, offset));
    added->addKey({0, startingKeyAt(old, offset)});
    for (const auto& [id, content] : old.content_)
    {
        if (content->meter)
        {
            const MeterMap own{ppqn(), content->meter->signatureAt(offset)};
            if (!onBarLine(own, added->length_))
            {
                result.misaligned = id;
                return result;
            }
            added->content_.emplace(
                id, std::make_shared<const TrackContent>(TrackContent{own, {}, {}}));
        }
    }
    Song edited = *this;
    if (offset > 0)
    {
        const auto split = edited.splitSection(at, old.name_);
        if (!split || !split->tracks.empty())
        {
            result.misaligned = split ? std::optional{split->tracks.front()} : std::nullopt;
            return result;
        }
    }
    const auto place = offset > 0 ? index + 1 : index;
    edited.sections_.insert(edited.sections_.begin() + static_cast<std::ptrdiff_t>(place),
                            std::move(added));
    edited.rebuildAll();
    edited.joinSections(index);
    if (offset > 0)
    {
        edited.joinSections(index);
    }
    // The section the bars went into, under its own name and colour.
    auto joined = std::make_shared<Section>(*edited.sections_[index]);
    joined->id_ = old.id_;
    joined->name_ = old.name_;
    joined->colour_ = old.colour_;
    edited.replaceSection(index, std::move(joined));
    *this = std::move(edited);
    result.done = true;
    return result;
}

bool Song::renameSection(std::size_t index, std::string name)
{
    if (index >= sections_.size())
    {
        return false;
    }
    auto section = std::make_shared<Section>(*sections_[index]);
    section->name_ = uniqueSectionName(std::move(name), index);
    replaceSection(index, std::move(section));
    return true;
}

void Song::fitToContent()
{
    const auto last = sections_.size() - 1;
    auto section = std::make_shared<Section>(*sections_[last]);

    Tick extent = 1;
    for (const auto& [id, content] : section->content_)
    {
        for (const auto& take : content->takes)
        {
            // A take running to the section's end, as one made by entering material does, is
            // open to whatever length the section has; another's span is kept, rests and all.
            if (take.to < section->length_)
            {
                extent = std::max(extent, take.to);
            }
            for (const auto& event : take.events.all())
            {
                extent = std::max(extent, endOf(event));
            }
        }
        for (const auto& range : content->comp)
        {
            extent = std::max(extent, range.to);
        }
        for (const auto& ramp : content->ramps)
        {
            extent = std::max(extent, ramp.end() + 1);
        }
        for (const auto& object : content->chords)
        {
            extent = std::max(extent, object.end());
        }
    }
    for (const auto& label : section->labels_)
    {
        extent = std::max(extent, label.tick + 1);
    }
    for (const auto& mark : section->marks_)
    {
        extent = std::max(extent, mark.tick + 1);
    }
    for (const auto& change : section->tempo_)
    {
        extent = std::max(extent, change.tick + 1);
    }
    for (const auto& ramp : section->tempoRamps_)
    {
        extent = std::max(extent, ramp.end() + 1);
    }
    for (const auto& change : section->keys_)
    {
        extent = std::max(extent, change.tick + 1);
    }

    section->length_ = barLineAtOrAfter(section->meter_, extent);
    section->meter_ = meterBetween(section->meter_, 0, section->length_);
    for (auto& [id, content] : section->content_)
    {
        auto trimmed = *content;
        if (trimmed.meter)
        {
            trimmed.meter = meterBetween(*content->meter, 0, section->length_);
        }
        for (auto& take : trimmed.takes)
        {
            take.to = std::min(take.to, section->length_);
        }
        std::erase_if(trimmed.takes, [](const Take& take) { return take.from >= take.to; });
        for (auto& range : trimmed.comp)
        {
            range.to = std::min(range.to, section->length_);
        }
        std::erase_if(trimmed.comp, [](const TakeRange& range) { return range.from >= range.to; });
        keepJoinChoices(trimmed);
        if (!(trimmed == *content))
        {
            content = std::make_shared<const TrackContent>(std::move(trimmed));
        }
    }
    replaceSection(last, std::move(section));
    rebuildConductor();
    rebuildMeters();
}

const MeterMap& Song::meter(TrackId id) const
{
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? flattened_[index].meter : meter_;
}

const EventList& Song::events(TrackId id) const
{
    static const EventList kNone;
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? *flattened_[index].events : kNone;
}

std::shared_ptr<const EventList> Song::eventSnapshot(TrackId id) const
{
    static const auto kNone = std::make_shared<const EventList>();
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? flattened_[index].events : kNone;
}

std::span<const std::uint32_t> Song::eventTakes(TrackId id) const
{
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? std::span<const std::uint32_t>{*flattened_[index].takes}
                                  : std::span<const std::uint32_t>{};
}

const EventList& Song::performedEvents(TrackId id) const
{
    static const EventList kNone;
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? *flattened_[index].performed : kNone;
}

std::span<const JoinedNote> Song::joinedNotes(TrackId id) const
{
    const auto index = indexOf(id);
    return index < tracks_.size() ? std::span<const JoinedNote>{*flattened_[index].joined}
                                  : std::span<const JoinedNote>{};
}

const EventList& Song::sourceEvents(TrackId id) const
{
    static const EventList kNone;
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? *flattened_[index].source : kNone;
}

std::span<const ControllerRamp> Song::ramps(TrackId id) const
{
    const auto index = indexOf(id);
    return index < tracks_.size() ? std::span<const ControllerRamp>{flattened_[index].ramps}
                                  : std::span<const ControllerRamp>{};
}

std::span<const ChordObject> Song::chordObjects(TrackId id) const
{
    const auto index = indexOf(id);
    return index < tracks_.size() ? std::span<const ChordObject>{flattened_[index].chords}
                                  : std::span<const ChordObject>{};
}

std::vector<std::vector<int>> Song::chordVoicings(TrackId id) const
{
    const auto* settings = track(id);
    return settings != nullptr ? chordObjectVoicings(chordObjects(id), settings->leadingRange)
                               : std::vector<std::vector<int>>{};
}

std::shared_ptr<const EventList> Song::soundingSnapshot(TrackId id) const
{
    static const auto kNone = std::make_shared<const EventList>();
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? flattened_[index].sounding : kNone;
}

const EventList& Song::soundingEvents(TrackId id) const
{
    static const EventList kNone;
    const auto index = indexOf(id);
    assert(index < tracks_.size());
    return index < tracks_.size() ? *flattened_[index].sounding : kNone;
}

std::optional<Song::RampAt> Song::rampAcross(Tick tick) const
{
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        const auto& ramps = flattened_[i].ramps;
        for (std::size_t r = 0; r < ramps.size(); ++r)
        {
            if (ramps[r].start < tick && ramps[r].end() >= tick)
            {
                return RampAt{tracks_[i]->id(), r};
            }
        }
    }
    for (std::size_t r = 0; r < tempoRamps_.size(); ++r)
    {
        if (tempoRamps_[r].start < tick && tempoRamps_[r].end() >= tick)
        {
            return RampAt{std::nullopt, r};
        }
    }
    return std::nullopt;
}

Song::RampEdit Song::checkRamp(std::size_t trackIndex, const ControllerRamp& ramp,
                               std::optional<std::size_t> except) const
{
    if (!ramp.valid())
    {
        return {RampRefusal::Invalid};
    }
    if (ramp.end() >= end())
    {
        return {RampRefusal::PastEnd};
    }
    if (ramp.end() >= starts_[sectionAt(ramp.start) + 1])
    {
        return {RampRefusal::CrossesSection};
    }
    const auto& ramps = flattened_[trackIndex].ramps;
    for (std::size_t r = 0; r < ramps.size(); ++r)
    {
        if (r != except && ramps[r].collides(ramp))
        {
            return {RampRefusal::Collides, r};
        }
    }
    return {};
}

Song::RampEdit Song::addRamp(TrackId id, ControllerRamp ramp)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    if (const auto refused = checkRamp(index, ramp, std::nullopt); !refused.done())
    {
        return refused;
    }
    auto ramps = flattened_[index].ramps;
    const auto at = std::ranges::upper_bound(ramps, ramp.start, {}, &ControllerRamp::start);
    const auto position = static_cast<std::size_t>(at - ramps.begin());
    ramps.insert(at, ramp);
    setRamps(index, std::move(ramps));
    return {RampRefusal::None, position};
}

Song::RampEdit Song::replaceRamp(TrackId id, std::size_t which, ControllerRamp ramp)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    if (which >= flattened_[index].ramps.size())
    {
        return {RampRefusal::NoRamp};
    }
    if (const auto refused = checkRamp(index, ramp, which); !refused.done())
    {
        return refused;
    }
    auto ramps = flattened_[index].ramps;
    ramps.erase(ramps.begin() + static_cast<std::ptrdiff_t>(which));
    const auto at = std::ranges::upper_bound(ramps, ramp.start, {}, &ControllerRamp::start);
    const auto position = static_cast<std::size_t>(at - ramps.begin());
    ramps.insert(at, ramp);
    setRamps(index, std::move(ramps));
    return {RampRefusal::None, position};
}

bool Song::removeRamp(TrackId id, std::size_t which)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || which >= flattened_[index].ramps.size())
    {
        return false;
    }
    auto ramps = flattened_[index].ramps;
    ramps.erase(ramps.begin() + static_cast<std::ptrdiff_t>(which));
    setRamps(index, std::move(ramps));
    return true;
}

Song::RampEdit Song::updateTrackContent(
    TrackId id,
    const std::function<void(EventList& source, std::vector<ControllerRamp>& ramps)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    EventList source = *flattened_[index].source;
    auto ramps = flattened_[index].ramps;
    edit(source, ramps);
    std::ranges::stable_sort(ramps, {}, &ControllerRamp::start);
    if (const auto refused = checkRamps(ramps); !refused.done())
    {
        return refused;
    }
    setSource(index, std::move(source));
    setRamps(index, std::move(ramps));
    return {};
}

Song::RampEdit Song::checkRamps(std::span<const ControllerRamp> ramps) const
{
    for (std::size_t r = 0; r < ramps.size(); ++r)
    {
        const auto& ramp = ramps[r];
        if (!ramp.valid())
        {
            return {RampRefusal::Invalid, r};
        }
        if (ramp.end() >= end())
        {
            return {RampRefusal::PastEnd, r};
        }
        if (ramp.end() >= starts_[sectionAt(ramp.start) + 1])
        {
            return {RampRefusal::CrossesSection, r};
        }
        for (std::size_t other = 0; other < r; ++other)
        {
            if (ramps[other].collides(ramp))
            {
                return {RampRefusal::Collides, r};
            }
        }
    }
    return {};
}

bool Song::convertRamp(TrackId id, std::size_t which)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || which >= flattened_[index].ramps.size())
    {
        return false;
    }
    auto ramps = flattened_[index].ramps;
    const auto ramp = ramps[which];
    EventList source;
    for (const auto& event : flattened_[index].source->all())
    {
        if (!ramp.owns(event))
        {
            source.insert(event);
        }
    }
    for (auto& event : rampEvents(ramp, ppqn()))
    {
        source.insert(std::move(event));
    }
    ramps.erase(ramps.begin() + static_cast<std::ptrdiff_t>(which));
    flattened_[index].ramps = ramps;
    setSource(index, std::move(source));
    setRamps(index, std::move(ramps));
    return true;
}

Song::RampEdit Song::checkChord(std::size_t index, std::span<const ChordObject> chords,
                                const ChordObject& object, std::optional<std::size_t> except) const
{
    if (tracks_[index]->percussion)
    {
        return {RampRefusal::Percussion};
    }
    if (!object.valid() || object.start < 0)
    {
        return {RampRefusal::Invalid};
    }
    if (object.end() > end())
    {
        return {RampRefusal::PastEnd};
    }
    if (object.end() > starts_[sectionAt(object.start) + 1])
    {
        return {RampRefusal::CrossesSection};
    }
    for (std::size_t c = 0; c < chords.size(); ++c)
    {
        if (c != except && chords[c].collides(object))
        {
            return {RampRefusal::Collides, c};
        }
    }
    return {};
}

Song::RampEdit Song::addChordObject(TrackId id, ChordObject object)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    if (const auto refused = checkChord(index, flattened_[index].chords, object, std::nullopt);
        !refused.done())
    {
        return refused;
    }
    auto chords = flattened_[index].chords;
    const auto at = std::ranges::upper_bound(chords, object.start, {}, &ChordObject::start);
    const auto position = static_cast<std::size_t>(at - chords.begin());
    chords.insert(at, std::move(object));
    setChords(index, std::move(chords));
    return {RampRefusal::None, position};
}

Song::RampEdit Song::replaceChordObject(TrackId id, std::size_t which, ChordObject object)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    if (which >= flattened_[index].chords.size())
    {
        return {RampRefusal::NoRamp};
    }
    if (const auto refused = checkChord(index, flattened_[index].chords, object, which);
        !refused.done())
    {
        return refused;
    }
    auto chords = flattened_[index].chords;
    chords.erase(chords.begin() + static_cast<std::ptrdiff_t>(which));
    const auto at = std::ranges::upper_bound(chords, object.start, {}, &ChordObject::start);
    const auto position = static_cast<std::size_t>(at - chords.begin());
    chords.insert(at, std::move(object));
    setChords(index, std::move(chords));
    return {RampRefusal::None, position};
}

bool Song::removeChordObject(TrackId id, std::size_t which)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || which >= flattened_[index].chords.size())
    {
        return false;
    }
    auto chords = flattened_[index].chords;
    chords.erase(chords.begin() + static_cast<std::ptrdiff_t>(which));
    setChords(index, std::move(chords));
    return true;
}

std::optional<Song::BakedChords> Song::bakeChordObjects(TrackId id,
                                                        std::span<const std::size_t> which)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || which.empty() ||
        std::ranges::any_of(which,
                            [&](std::size_t i) { return i >= flattened_[index].chords.size(); }))
    {
        return std::nullopt;
    }
    const auto chords = flattened_[index].chords;
    const auto voicings = chordObjectVoicings(chords, tracks_[index]->leadingRange);
    BakedChords done;
    std::vector<ChordObject> left;
    std::vector<Event> notes;
    bool ledFromBaked = false; // whether the last one heard is baked
    for (std::size_t c = 0; c < chords.size(); ++c)
    {
        auto object = chords[c];
        const bool baked = std::ranges::find(which, c) != which.end();
        if (baked)
        {
            ++done.objects;
            for (const int pitch : voicings[c])
            {
                notes.push_back({object.start,
                                 Note{static_cast<std::uint8_t>(pitch),
                                      static_cast<std::uint8_t>(object.velocity), object.length},
                                 object.muted});
            }
        }
        else
        {
            if (object.nearest && ledFromBaked)
            {
                if (const auto unled = unledAs(object, voicings[c]))
                {
                    object = *unled;
                    ++done.unled;
                }
            }
            left.push_back(object);
        }
        if (!chords[c].muted)
        {
            ledFromBaked = baked;
        }
    }
    EventList source = *flattened_[index].source;
    const auto put = insertBaked(source, std::move(notes));
    done.notes = put.notes;
    done.muted = put.muted;
    done.fitted = put.fitted;
    setSource(index, std::move(source));
    setChords(index, std::move(left));
    return done;
}

void Song::endLeadingFromNone()
{
    for (std::size_t t = 0; t < tracks_.size(); ++t)
    {
        if (!flattened_[t].chords.empty() && flattened_[t].chords.front().nearest)
        {
            auto chords = flattened_[t].chords;
            chords.front().nearest = false;
            setChords(t, std::move(chords));
        }
    }
}

Song::ContentEdit Song::updateTrackContent(
    TrackId id, const std::function<void(EventList& source, std::vector<ControllerRamp>& ramps,
                                         std::vector<ChordObject>& chords)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return {RampRefusal::NoTrack};
    }
    EventList source = *flattened_[index].source;
    auto ramps = flattened_[index].ramps;
    auto chords = flattened_[index].chords;
    edit(source, ramps, chords);
    std::ranges::stable_sort(ramps, {}, &ControllerRamp::start);
    std::ranges::stable_sort(chords, {}, &ChordObject::start);
    for (std::size_t c = 0; c < chords.size(); ++c)
    {
        // In order of start, an overlap is with one before it.
        if (const auto refused =
                checkChord(index, std::span{chords}.first(c), chords[c], std::nullopt);
            !refused.done())
        {
            return {refused.refusal, c, true};
        }
    }
    if (const auto refused = checkRamps(ramps); !refused.done())
    {
        return {refused.refusal, refused.index, false};
    }
    setSource(index, std::move(source));
    setRamps(index, std::move(ramps));
    setChords(index, std::move(chords));
    return {};
}

void Song::updateTempo(const std::function<void(TempoMap&)>& edit)
{
    TempoMap played = tempo_;
    edit(played);
    assert(played.ppqn() == ppqn());
    growTo(played.changes().back().tick + 1);
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const Tick start = starts_[i];
        const Tick next = i + 1 < sections_.size() ? starts_[i + 1] : end();
        const Section& old = *sections_[i];
        auto section = std::make_shared<Section>(old);
        const auto hidden = [&](Tick tick)
        {
            return std::ranges::any_of(old.tempoRamps_, [&](const TempoRamp& ramp)
                                       { return !ramp.muted && ramp.owns(tick - start); });
        };
        // What the edit made of the tempo as it plays, outside the ramps' spans; beneath
        // them, the changes they hide, as they were.
        std::vector<TempoChange> changes{
            {0, hidden(start) ? old.tempo_.front().tempo : played.tempoAt(start)}};
        for (const auto& change : played.changes())
        {
            if (change.tick > start && change.tick < next && !hidden(change.tick))
            {
                changes.push_back({change.tick - start, change.tempo});
            }
        }
        for (const auto& change : old.tempo_)
        {
            const Tick tick = start + change.tick;
            if (change.tick == 0)
            {
                continue;
            }
            // Kept beneath a ramp, to be heard again when it goes; and muted, where the edit
            // set no tempo, as it doesn't play.
            if (hidden(tick) ||
                (change.muted &&
                 std::ranges::find(changes, change.tick, &TempoChange::tick) == changes.end()))
            {
                changes.push_back(change);
            }
        }
        std::ranges::stable_sort(changes, {}, &TempoChange::tick);
        section->tempo_ = std::move(changes);
        replaceSection(i, std::move(section));
    }
    rebuildConductor();
}

void Song::updateTempoChanges(const std::function<void(std::vector<TempoChange>&)>& edit)
{
    std::vector<TempoChange> all;
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        for (auto change : sections_[i]->tempo_)
        {
            change.tick += starts_[i];
            all.push_back(change);
        }
    }
    edit(all);
    // One at a tick, the last made there.
    std::ranges::stable_sort(all, {}, &TempoChange::tick);
    std::vector<TempoChange> kept;
    for (const auto& change : all)
    {
        if (!kept.empty() && kept.back().tick == change.tick)
            kept.back() = change;
        else if (change.tick >= 0)
            kept.push_back(change);
    }
    if (!kept.empty())
    {
        growTo(kept.back().tick + 1);
    }
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const Tick start = starts_[i];
        const Tick next = i + 1 < sections_.size() ? starts_[i + 1] : end();
        auto section = std::make_shared<Section>(*sections_[i]);
        std::vector<TempoChange> changes;
        for (const auto& change : kept)
        {
            if (change.tick >= start && change.tick < next)
                changes.push_back({change.tick - start, change.tempo, change.muted});
        }
        // A section's own tempo at its start stays, and plays.
        if (changes.empty() || changes.front().tick != 0)
            changes.insert(changes.begin(), sections_[i]->tempo_.front());
        changes.front().muted = false;
        section->tempo_ = std::move(changes);
        replaceSection(i, std::move(section));
    }
    rebuildConductor();
}

Song::RampEdit Song::checkTempoRamp(const TempoRamp& ramp, std::optional<std::size_t> except) const
{
    if (!ramp.valid())
    {
        return {RampRefusal::Invalid};
    }
    if (ramp.end() >= end())
    {
        return {RampRefusal::PastEnd};
    }
    if (ramp.end() >= starts_[sectionAt(ramp.start) + 1])
    {
        return {RampRefusal::CrossesSection};
    }
    for (std::size_t r = 0; r < tempoRamps_.size(); ++r)
    {
        if (r != except && tempoRamps_[r].collides(ramp))
        {
            return {RampRefusal::Collides, r};
        }
    }
    return {};
}

void Song::updateSectionTempo(
    std::size_t index,
    const std::function<void(std::vector<TempoChange>&, std::vector<TempoRamp>&)>& edit)
{
    auto section = std::make_shared<Section>(*sections_[index]);
    edit(section->tempo_, section->tempoRamps_);
    std::ranges::stable_sort(section->tempoRamps_, {}, &TempoRamp::start);
    replaceSection(index, std::move(section));
}

Song::RampEdit Song::addTempoRamp(TempoRamp ramp)
{
    if (const auto refused = checkTempoRamp(ramp, std::nullopt); !refused.done())
    {
        return refused;
    }
    const auto index = sectionAt(ramp.start);
    auto local = ramp;
    local.start -= starts_[index];
    updateSectionTempo(index,
                       [&](auto&, std::vector<TempoRamp>& ramps) { ramps.push_back(local); });
    rebuildConductor();
    const auto at = std::ranges::find(tempoRamps_, ramp.start, &TempoRamp::start);
    return {RampRefusal::None, static_cast<std::size_t>(at - tempoRamps_.begin())};
}

Song::RampEdit Song::replaceTempoRamp(std::size_t which, TempoRamp ramp)
{
    if (which >= tempoRamps_.size())
    {
        return {RampRefusal::NoRamp};
    }
    if (const auto refused = checkTempoRamp(ramp, which); !refused.done())
    {
        return refused;
    }
    auto old = tempoRamps_[which];
    const auto from = sectionAt(old.start);
    old.start -= starts_[from];
    updateSectionTempo(from, [&](auto&, std::vector<TempoRamp>& ramps) { std::erase(ramps, old); });
    const auto to = sectionAt(ramp.start);
    auto local = ramp;
    local.start -= starts_[to];
    updateSectionTempo(to, [&](auto&, std::vector<TempoRamp>& ramps) { ramps.push_back(local); });
    rebuildConductor();
    const auto at = std::ranges::find(tempoRamps_, ramp.start, &TempoRamp::start);
    return {RampRefusal::None, static_cast<std::size_t>(at - tempoRamps_.begin())};
}

bool Song::removeTempoRamp(std::size_t which)
{
    if (which >= tempoRamps_.size())
    {
        return false;
    }
    auto ramp = tempoRamps_[which];
    const auto index = sectionAt(ramp.start);
    ramp.start -= starts_[index];
    updateSectionTempo(index,
                       [&](auto&, std::vector<TempoRamp>& ramps) { std::erase(ramps, ramp); });
    rebuildConductor();
    return true;
}

bool Song::convertTempoRamp(std::size_t which)
{
    if (which >= tempoRamps_.size())
    {
        return false;
    }
    auto ramp = tempoRamps_[which];
    const auto index = sectionAt(ramp.start);
    ramp.start -= starts_[index];
    updateSectionTempo(index,
                       [&](std::vector<TempoChange>& changes, std::vector<TempoRamp>& ramps)
                       {
                           std::erase(ramps, ramp);
                           std::erase_if(changes, [&](const TempoChange& change)
                                         { return change.tick > 0 && ramp.owns(change.tick); });
                           for (const auto& change : tempoRampChanges(ramp, ppqn()))
                           {
                               if (change.tick == 0)
                               {
                                   changes.front() = change;
                               }
                               else
                               {
                                   changes.push_back(change);
                               }
                           }
                           std::ranges::stable_sort(changes, {}, &TempoChange::tick);
                       });
    rebuildConductor();
    return true;
}

void Song::updateMeter(const std::function<void(MeterMap&)>& edit)
{
    MeterMap meter = meter_;
    edit(meter);
    assert(meter.ppqn() == ppqn());
    growTo(meter.changes().back().tick + 1);
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        auto section = std::make_shared<Section>(*sections_[i]);
        section->meter_ = meterBetween(meter, starts_[i], starts_[i + 1]);
        if (i + 1 == sections_.size())
        {
            section->length_ = barLineAtOrAfter(section->meter_, section->length_);
        }
        else
        {
            cutAt(section->meter_, section->length_);
        }
        replaceSection(i, std::move(section));
    }
    rebuildConductor();
    rebuildMeters();
}

bool Song::updateMeter(TrackId id, const std::function<void(MeterMap&)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return false;
    }
    MeterMap meter = flattened_[index].meter;
    edit(meter);
    assert(meter.ppqn() == ppqn());
    growTo(meter.changes().back().tick + 1);
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        updateContent(i, id, [&](TrackContent& content)
                      { content.meter = meterBetween(meter, starts_[i], starts_[i + 1]); });
    }
    rebuildConductor();
    rebuildMeters();
    return true;
}

bool Song::updateEvents(TrackId id, const std::function<void(EventList&)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return false;
    }
    EventList events = *flattened_[index].events;
    edit(events);
    const auto& ramps = flattened_[index].ramps;
    if (ramps.empty())
    {
        setSource(index, std::move(events));
        return true;
    }
    // What the edit left outside the ramps, and what they hid before.
    EventList source;
    for (const auto& event : events.all())
    {
        if (!ownedByRamp(event, ramps))
        {
            source.insert(event);
        }
    }
    for (const auto& event : flattened_[index].source->all())
    {
        if (ownedByRamp(event, ramps))
        {
            source.insert(event);
        }
    }
    setSource(index, std::move(source));
    return true;
}

bool Song::updatePart(std::size_t section, TrackId id,
                      const std::function<void(TrackContent&)>& edit)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || section >= sections_.size())
    {
        return false;
    }
    const auto* old = sections_[section]->content(id);
    TrackContent content = old ? *old : TrackContent{};
    edit(content);
    const Tick length = sections_[section]->length_;
    if (!content.validTakes(length))
    {
        return false;
    }
    updateContent(section, id,
                  [&](TrackContent& part)
                  {
                      const auto meter = std::move(part.meter);
                      part = std::move(content);
                      part.meter = meter;
                  });
    rebuildEvents(index);
    return true;
}

void Song::addRecordedTake(TrackId id, Tick from, Tick to, std::int64_t recorded,
                           const EventList& events)
{
    const auto index = indexOf(id);
    if (index == tracks_.size() || from < 0 || to <= from)
    {
        return;
    }
    const auto previousEnd = end();
    if (!events.empty())
    {
        growTo(to);
    }
    else if (from >= previousEnd)
    {
        return;
    }
    // The pass's piece in each section where it captures or replaces MIDI.
    struct Piece
    {
        std::size_t section;
        Tick from;
        Tick to;
        EventList played;
    };
    std::vector<Piece> pieces;
    for (std::size_t section = sectionAt(from); section < sections_.size(); ++section)
    {
        const Tick start = starts_[section];
        const Tick first = std::max(from, start);
        const Tick last = std::min(to, starts_[section + 1]);
        if (first >= last)
        {
            break;
        }
        const auto captured = events.startingIn(first, last);
        if (captured.empty() && flattened_[index].source->startingIn(first, last).empty())
        {
            continue;
        }
        EventList played;
        for (auto event : captured)
        {
            event.tick -= start;
            played.insert(std::move(event));
        }
        pieces.push_back({section, first - start, last - start, std::move(played)});
    }
    // The pass's pieces share one number (decided 27 November 2026).
    const auto take = pieces.empty() ? 0 : newTakeId();
    // One colour for the whole pass, the first none of the parts it goes into has, so it looks
    // the same in each section.
    std::vector<Take> beside; // their colours alone
    for (const auto& piece : pieces)
    {
        if (const auto* part = sections_[piece.section]->content(id))
        {
            for (const auto& other : part->takes)
            {
                beside.emplace_back().colour = other.colour;
            }
        }
    }
    const auto colour = newTakeColour(beside);
    for (auto& piece : pieces)
    {
        updateContent(piece.section, id,
                      [&](TrackContent& part)
                      {
                          part.takes.push_back({take, piece.from, piece.to, recorded,
                                                std::move(piece.played), colour});
                          assignTake(part, {piece.from, piece.to, take});
                      });
    }
    rebuildEvents(index);
}

void Song::setSource(std::size_t trackIndex, EventList source)
{
    const auto id = tracks_[trackIndex]->id();
    Tick extent = 0;
    for (const auto& event : source.all())
    {
        extent = std::max(extent, endOf(event));
    }
    growTo(extent);
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        updateContent(i, id,
                      [&](TrackContent& content)
                      {
                          replacePlayingEvents(
                              content, eventsBetween(source, starts_[i], starts_[i + 1]),
                              sections_[i]->length_, [this] { return newTakeId(); });
                      });
    }
    // The parts play the source back as it was given, as each tick's events go into one take;
    // rebuilding from them gives each event's take.
    rebuildEvents(trackIndex);
}

void Song::setRamps(std::size_t trackIndex, std::vector<ControllerRamp> ramps)
{
    const auto id = tracks_[trackIndex]->id();
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        updateContent(i, id, [&](TrackContent& content)
                      { content.ramps = rampsBetween(ramps, starts_[i], starts_[i + 1]); });
    }
    auto& flat = flattened_[trackIndex];
    flat.ramps = std::move(ramps);
    playRamps(trackIndex);
}

void Song::playRamps(std::size_t trackIndex)
{
    auto& flat = flattened_[trackIndex];
    const bool joined = flat.performedSource != flat.source;
    if (flat.ramps.empty())
    {
        flat.events = flat.source;
        flat.takes = flat.sourceTakes;
        flat.performed = flat.performedSource;
        playChords(trackIndex);
        return;
    }
    // Ramps decide their controller at joins too, as over any event.
    flat.performed = joined ? std::make_shared<const EventList>(
                                  withRamps(*flat.performedSource, flat.ramps, ppqn()))
                            : nullptr;
    // As withRamps does, keeping each event's take; a ramp's points come from none.
    auto events = std::make_shared<EventList>();
    auto takes = std::make_shared<Takes>();
    const auto put = [&](Event event, std::uint32_t take)
    {
        const auto at = events->insert(std::move(event));
        takes->insert(takes->begin() + static_cast<std::ptrdiff_t>(at), take);
    };
    const auto source = flat.source->all();
    for (std::size_t i = 0; i < source.size(); ++i)
    {
        if (!ownedByRamp(source[i], flat.ramps))
        {
            put(source[i], (*flat.sourceTakes)[i]);
        }
    }
    for (const auto& ramp : flat.ramps)
    {
        for (auto& event : rampEvents(ramp, ppqn()))
        {
            put(std::move(event), 0);
        }
    }
    flat.events = std::move(events);
    flat.takes = std::move(takes);
    if (!joined)
    {
        flat.performed = flat.events;
    }
    playChords(trackIndex);
}

void Song::playChords(std::size_t trackIndex)
{
    auto& flat = flattened_[trackIndex];
    if (flat.chords.empty())
    {
        flat.sounding = flat.performed;
        return;
    }
    auto sounding = std::make_shared<EventList>(*flat.performed);
    for (auto& note : chordObjectNotes(flat.chords, tracks_[trackIndex]->leadingRange))
    {
        sounding->insert(std::move(note));
    }
    flat.sounding = std::move(sounding);
}

void Song::rebuildChords(std::size_t trackIndex)
{
    const auto id = tracks_[trackIndex]->id();
    std::vector<ChordObject> chords;
    for (std::size_t s = 0; s < sections_.size(); ++s)
    {
        if (const auto* content = sections_[s]->content(id))
        {
            for (auto object : content->chords)
            {
                object.start += starts_[s];
                chords.push_back(object);
            }
        }
    }
    auto& flat = flattened_[trackIndex];
    if (chords != flat.chords)
    {
        flat.chords = std::move(chords);
        playChords(trackIndex);
    }
}

void Song::setChords(std::size_t trackIndex, std::vector<ChordObject> chords)
{
    const auto id = tracks_[trackIndex]->id();
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        updateContent(i, id, [&](TrackContent& content)
                      { content.chords = chordsBetween(chords, starts_[i], starts_[i + 1]); });
    }
    auto& flat = flattened_[trackIndex];
    flat.chords = std::move(chords);
    playChords(trackIndex);
}

bool Song::setMeter(std::optional<TrackId> track, Tick from, Tick to, TimeSignature signature)
{
    if ((track && indexOf(*track) == tracks_.size()) || from < 0 || to <= from || to > end() ||
        !signature.isValid() || !signature.beatLength().isExact(ppqn()))
    {
        return false;
    }
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        const Tick start = starts_[i];
        const Tick length = sections_[i]->length_;
        if (start + length <= from || start >= to)
        {
            continue;
        }
        const auto* content = track ? sections_[i]->content(*track) : nullptr;
        MeterMap meter = content && content->meter ? *content->meter : sections_[i]->meter_;
        const Tick localFrom = std::max(from, start) - start;
        const Tick localTo = std::min(to, start + length) - start;
        // The meter before, where the span ends and the first of its bar lines from there.
        const auto before = meter;
        const auto changes = before.changes();
        for (auto it = changes.rbegin(); it != changes.rend(); ++it)
        {
            if (it->tick > localFrom && it->tick < localTo)
            {
                meter.remove(it->tick);
            }
        }
        meter.set(localFrom, signature);
        if (localTo < length)
        {
            const auto resumed = before.signatureAt(localTo);
            const Tick barLine = barLineAtOrAfter(before, localTo);
            meter.set(localTo, resumed);
            // Back onto the old bar lines, unless a change there already brings it.
            if (barLine != localTo && barLine < length &&
                std::ranges::find(changes, barLine, &MeterChange::tick) == changes.end())
            {
                meter.set(barLine, resumed);
            }
        }
        if (track)
        {
            cutAt(meter, length);
            updateContent(i, *track, [&](TrackContent& part) { part.meter = std::move(meter); });
        }
        else
        {
            auto section = std::make_shared<Section>(*sections_[i]);
            cutAt(meter, length);
            section->meter_ = std::move(meter);
            replaceSection(i, std::move(section));
        }
    }
    rebuildConductor();
    rebuildMeters();
    return true;
}

bool Song::followConductor(TrackId id, Tick from, Tick to)
{
    if (indexOf(id) == tracks_.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        if (starts_[i] < to && starts_[i + 1] > from)
        {
            updateContent(i, id, [](TrackContent& content) { content.meter.reset(); });
        }
    }
    rebuildMeters();
    return true;
}

bool Song::followConductor(TrackId id)
{
    const auto index = indexOf(id);
    if (index == tracks_.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < sections_.size(); ++i)
    {
        updateContent(i, id, [](TrackContent& content) { content.meter.reset(); });
    }
    rebuildMeters();
    return true;
}

const Key* Song::keyAt(Tick tick) const
{
    if (tick < 0 || tick >= end())
    {
        return nullptr;
    }
    const auto index = sectionAt(tick);
    return sections_[index]->keyAt(tick - starts_[index]);
}

void Song::updateSectionKeys(std::size_t index,
                             const std::function<void(std::vector<KeyChange>&)>& edit)
{
    auto section = std::make_shared<Section>(*sections_[index]);
    auto changes = section->keys_;
    edit(changes);
    section->keys_.clear();
    for (auto& change : changes)
    {
        section->addKey(std::move(change));
    }
    replaceSection(index, std::move(section));
}

void Song::setKey(Tick tick, const std::optional<Key>& key)
{
    assert(tick >= 0);
    growTo(tick + 1);
    const auto index = sectionAt(tick);
    const Tick at = tick - starts_[index];
    updateSectionKeys(index,
                      [&](std::vector<KeyChange>& changes)
                      {
                          const auto it =
                              std::ranges::lower_bound(changes, at, {}, &KeyChange::tick);
                          if (it != changes.end() && it->tick == at)
                          {
                              it->key = key;
                          }
                          else
                          {
                              changes.insert(it, {at, key});
                          }
                      });
    rebuildConductor();
}

bool Song::setKey(Tick from, Tick to, const std::optional<Key>& key)
{
    if (from < 0 || from >= to || to > end())
    {
        return false;
    }
    for (auto i = sectionAt(from); i < sections_.size() && starts_[i] < to; ++i)
    {
        const Tick first = std::max(from - starts_[i], Tick{0});
        const Tick last = to - starts_[i];
        const bool resumes = last < sections_[i]->length_;
        const auto after = resumes ? startingKeyAt(*sections_[i], last) : std::nullopt;
        updateSectionKeys(
            i,
            [&](std::vector<KeyChange>& changes)
            {
                std::erase_if(changes, [&](const KeyChange& change)
                              { return change.tick >= first && change.tick <= last; });
                if (first == 0 || startingKeyAt(*sections_[i], first - 1) != keptKey(key))
                {
                    changes.push_back({first, key});
                }
                if (resumes && after != keptKey(key))
                {
                    changes.push_back({last, after});
                }
                std::ranges::sort(changes, {}, &KeyChange::tick);
            });
    }
    rebuildConductor();
    return true;
}

std::vector<Song::KeyStretch> Song::keyStretches(Tick from, Tick to) const
{
    std::vector<KeyStretch> stretches;
    to = std::min(to, end());
    for (auto at = std::max<Tick>(from, 0); at < to;)
    {
        auto next = std::min(to, starts_[sectionAt(at) + 1]);
        const auto change = std::ranges::upper_bound(keys_, at, {}, &KeyChange::tick);
        if (change != keys_.end())
        {
            next = std::min(next, change->tick);
        }
        if (const auto* key = keyAt(at))
        {
            stretches.push_back({at, next, *key});
        }
        at = next;
    }
    return stretches;
}

bool Song::transposeKeys(Tick from, Tick to, int semitones)
{
    if (from < 0 || from >= to || to > end())
    {
        return false;
    }
    // As they are before any is moved.
    const auto stretches = keyStretches(from, to);
    for (const auto& each : stretches)
    {
        setKey(each.from, each.to, transposedKey(each.key, semitones));
    }
    return !stretches.empty();
}

bool Song::removeKey(Tick tick)
{
    if (tick < 0 || tick >= end())
    {
        return false;
    }
    const auto index = sectionAt(tick);
    const Tick at = tick - starts_[index];
    if (std::ranges::find(sections_[index]->keys_, at, &KeyChange::tick) ==
        sections_[index]->keys_.end())
    {
        return false;
    }
    updateSectionKeys(
        index, [at](std::vector<KeyChange>& changes)
        { std::erase_if(changes, [at](const KeyChange& change) { return change.tick == at; }); });
    rebuildConductor();
    return true;
}

void Song::setLabel(Tick tick, std::string name)
{
    assert(tick >= 0);
    growTo(tick + 1);
    const auto index = sectionAt(tick);
    const Tick at = tick - starts_[index];
    auto section = std::make_shared<Section>(*sections_[index]);
    auto& labels = section->labels_;

    std::string unique = name;
    for (int n = 2; std::ranges::any_of(labels, [&](const Label& label)
                                        { return label.name == unique && label.tick != at; });
         ++n)
    {
        unique = numbered(name, n);
    }

    const auto it = std::ranges::lower_bound(labels, at, {}, &Label::tick);
    if (it != labels.end() && it->tick == at)
    {
        it->name = std::move(unique);
    }
    else
    {
        labels.insert(it, {at, std::move(unique)});
    }
    sections_[index] = std::move(section);
    rebuildConductor();
}

const Mark* Song::mark(char letter) const
{
    const auto it = std::ranges::find(marks_, letter, &Mark::letter);
    return it != marks_.end() ? &*it : nullptr;
}

void Song::setMark(Mark mark)
{
    assert(mark.tick >= 0);
    removeMark(mark.letter);
    growTo(mark.tick + 1);
    const auto index = sectionAt(mark.tick);
    mark.tick -= starts_[index];
    auto section = std::make_shared<Section>(*sections_[index]);
    section->addMark(mark);
    sections_[index] = std::move(section);
    rebuildConductor();
}

bool Song::removeMark(char letter)
{
    for (auto& held : sections_)
    {
        if (std::ranges::find(held->marks_, letter, &Mark::letter) != held->marks_.end())
        {
            auto section = std::make_shared<Section>(*held);
            std::erase_if(section->marks_, [letter](const Mark& m) { return m.letter == letter; });
            held = std::move(section);
            rebuildConductor();
            return true;
        }
    }
    return false;
}

bool Song::removeLabel(Tick tick)
{
    if (tick < 0 || tick >= end())
    {
        return false;
    }
    const auto index = sectionAt(tick);
    const Tick at = tick - starts_[index];
    const auto& labels = sections_[index]->labels_;
    const auto it = std::ranges::find(labels, at, &Label::tick);
    if (it == labels.end())
    {
        return false;
    }
    auto section = std::make_shared<Section>(*sections_[index]);
    section->labels_.erase(section->labels_.begin() + std::distance(labels.begin(), it));
    sections_[index] = std::move(section);
    rebuildConductor();
    return true;
}

std::size_t Song::indexOf(TrackId id) const
{
    const auto it = std::ranges::find_if(tracks_, [id](const auto& t) { return t->id() == id; });
    return static_cast<std::size_t>(std::distance(tracks_.begin(), it));
}

void Song::growTo(Tick end)
{
    if (end <= this->end())
    {
        return;
    }
    const auto last = sections_.size() - 1;
    auto section = std::make_shared<Section>(*sections_[last]);
    section->length_ = barLineAtOrAfter(section->meter_, end - starts_[last]);
    sections_[last] = std::move(section);
    starts_.back() = starts_[last] + sections_[last]->length_;
}

void Song::replaceSection(std::size_t index, std::shared_ptr<Section> section)
{
    if (section->id_ != sections_[index]->id_ || *section != *sections_[index])
    {
        sections_[index] = std::move(section);
    }
}

void Song::updateContent(std::size_t index, TrackId id,
                         const std::function<void(TrackContent&)>& edit)
{
    const auto* old = sections_[index]->content(id);
    TrackContent content = old ? *old : TrackContent{};
    edit(content);
    // A choice at a join goes when the join does.
    keepJoinChoices(content);
    // A take put in directly, as a test or a reader may, still keeps its number from being used
    // again.
    for (const auto& take : content.takes)
    {
        nextTakeId_ = std::max(nextTakeId_, take.id + 1);
    }
    const bool empty = content.empty();
    if (old ? content == *old : empty)
    {
        return;
    }
    auto section = std::make_shared<Section>(*sections_[index]);
    if (empty)
    {
        section->content_.erase(id);
    }
    else
    {
        section->content_[id] = std::make_shared<const TrackContent>(std::move(content));
    }
    sections_[index] = std::move(section);
}

void Song::rebuildConductor()
{
    const auto ppqn = tempo_.ppqn();
    tempo_ = TempoMap{ppqn, sections_.front()->playedTempo().front().tempo};
    sourceTempo_ = TempoMap{ppqn, sections_.front()->tempo_.front().tempo};
    tempoRamps_.clear();
    writtenTempo_.clear();
    meter_ = MeterMap{ppqn, sections_.front()->meter_.changes().front().signature};
    keys_.clear();
    labels_.clear();
    marks_.clear();
    starts_.clear();
    Tick start = 0;
    for (const auto& section : sections_)
    {
        starts_.push_back(start);
        // Every change as written, one repeating the tempo before it too, as a controller's
        // repeated value is kept (decided 8 December 2026): silent, but there to see and edit.
        for (const auto& change : section->tempo_)
        {
            if (!change.muted)
                sourceTempo_.set(start + change.tick, change.tempo);
        }
        const auto rampsBefore = tempoRamps_.size();
        for (auto written : section->writtenTempo())
        {
            written.change.tick += start;
            if (written.ramp)
                *written.ramp += rampsBefore;
            writtenTempo_.push_back(written);
        }
        for (const auto& change : section->playedTempo())
        {
            tempo_.set(start + change.tick, change.tempo);
        }
        for (auto ramp : section->tempoRamps_)
        {
            ramp.start += start;
            tempoRamps_.push_back(ramp);
        }
        for (const auto& change : section->meter_.changes())
        {
            meter_.set(start + change.tick, change.signature);
        }
        if (!section->keyAt(0) && !keys_.empty() && keys_.back().key)
        {
            keys_.push_back({start, std::nullopt});
        }
        for (const auto& change : section->keys_)
        {
            keys_.push_back({start + change.tick, change.key});
        }
        for (const auto& label : section->labels_)
        {
            labels_.push_back({start + label.tick, label.name});
        }
        for (auto mark : section->marks_)
        {
            mark.tick += start;
            marks_.push_back(mark);
        }
        start += section->length_;
    }
    starts_.push_back(start);
    std::ranges::sort(marks_, {}, &Mark::letter);
}

void Song::rebuildEvents(std::size_t trackIndex)
{
    const auto id = tracks_[trackIndex]->id();
    auto source = std::make_shared<EventList>();
    auto takes = std::make_shared<Takes>();
    std::vector<ControllerRamp> ramps;
    std::vector<ChordObject> chords;
    // What each part performs, where the join rules change anything.
    std::vector<std::optional<PerformedComp>> performed(sections_.size());
    std::vector<EventList> resolved(sections_.size());
    // The program and bank playing as each part starts: the track's setup, then each section's
    // last, so a join doesn't send the one already playing.
    const auto& setup = tracks_[trackIndex]->programSetup;
    ProgramState program{setup.program, setup.bankMsb, setup.bankLsb};
    for (std::size_t s = 0; s < sections_.size(); ++s)
    {
        if (const auto* content = sections_[s]->content(id))
        {
            auto playing = resolveComp(*content);
            performed[s] = performComp(*content, playing, program);
            for (const auto& event : (performed[s] ? performed[s]->events : playing.events).all())
            {
                if (const auto* change = std::get_if<ProgramChange>(&event.data))
                    program.program = change->program;
                else if (const auto* cc = std::get_if<ControlChange>(&event.data);
                         cc && cc->controller == 0)
                    program.bankMsb = cc->value;
                else if (cc && cc->controller == 32)
                    program.bankLsb = cc->value;
            }
            const auto events = playing.events.all();
            for (std::size_t i = 0; i < events.size(); ++i)
            {
                auto event = events[i];
                event.tick += starts_[s];
                const auto at = source->insert(std::move(event));
                takes->insert(takes->begin() + static_cast<std::ptrdiff_t>(at), playing.takes[i]);
            }
            for (auto ramp : content->ramps)
            {
                ramp.start += starts_[s];
                ramps.push_back(ramp);
            }
            for (auto object : content->chords)
            {
                object.start += starts_[s];
                chords.push_back(object);
            }
            resolved[s] = std::move(playing.events);
        }
    }
    auto& flat = flattened_[trackIndex];
    flat.source = std::move(source);
    flat.sourceTakes = std::move(takes);
    flat.ramps = std::move(ramps);
    flat.chords = std::move(chords);
    if (std::ranges::any_of(performed, [](const auto& part) { return part.has_value(); }))
    {
        // The parts the rules change as performed, and the rest as they are.
        auto played = std::make_shared<EventList>();
        auto joined = std::make_shared<std::vector<JoinedNote>>();
        for (std::size_t s = 0; s < sections_.size(); ++s)
        {
            const auto start = starts_[s];
            const auto& events = performed[s] ? performed[s]->events : resolved[s];
            for (auto event : events.all())
            {
                event.tick += start;
                played->insert(std::move(event));
            }
            if (performed[s])
            {
                for (auto note : performed[s]->notes)
                {
                    note.start += start;
                    note.end += start;
                    joined->push_back(note);
                }
            }
        }
        flat.performedSource = std::move(played);
        flat.joined = std::move(joined);
    }
    else
    {
        flat.performedSource = flat.source;
        flat.joined = std::make_shared<const std::vector<JoinedNote>>();
    }
    playRamps(trackIndex);
}

void Song::rebuildAll()
{
    rebuildConductor();
    flattened_.clear();
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        flattened_.push_back({meter_,
                              nullptr,
                              nullptr,
                              {},
                              nullptr,
                              nullptr,
                              nullptr,
                              nullptr,
                              nullptr,
                              {},
                              nullptr});
        rebuildEvents(i);
    }
    rebuildMeters();
}

void Song::rebuildMeters()
{
    for (std::size_t i = 0; i < tracks_.size(); ++i)
    {
        const auto id = tracks_[i]->id();
        const auto partOf = [id](const Section& section) -> const MeterMap&
        {
            const auto* content = section.content(id);
            return content && content->meter ? *content->meter : section.meter_;
        };
        MeterMap meter{ppqn(), partOf(*sections_.front()).changes().front().signature};
        for (std::size_t s = 0; s < sections_.size(); ++s)
        {
            for (const auto& change : partOf(*sections_[s]).changes())
            {
                if (change.tick < sections_[s]->length_)
                {
                    meter.set(starts_[s] + change.tick, change.signature);
                }
            }
        }
        flattened_[i].meter = std::move(meter);
    }
}

std::string Song::uniqueSectionName(std::string name, std::optional<std::size_t> except) const
{
    const auto taken = [&](const std::string& candidate)
    {
        for (std::size_t i = 0; i < sections_.size(); ++i)
        {
            if (i != except && sections_[i]->name_ == candidate)
            {
                return true;
            }
        }
        return false;
    };
    std::string unique = name;
    for (int n = 2; taken(unique); ++n)
    {
        unique = numbered(name, n);
    }
    return unique;
}

const Key* spellingKey(const Song& song, std::optional<TrackId> track, Tick tick)
{
    const auto* found = track ? song.track(*track) : nullptr;
    return found && found->percussion ? nullptr : song.keyAt(tick);
}

} // namespace modal::core
