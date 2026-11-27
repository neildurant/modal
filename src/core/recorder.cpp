// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/recorder.hpp>

#include <algorithm>
#include <map>
#include <span>
#include <utility>

namespace modal::core
{

namespace
{

using std::chrono::nanoseconds;

std::int64_t secondsNow()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
               std::chrono::system_clock::now().time_since_epoch())
        .count();
}

constexpr std::uint8_t kPedalDown = 64;                    // values from this up hold a pedal down
constexpr std::array<std::uint8_t, 3> kPedals{64, 66, 67}; // sustain, sostenuto, soft

std::optional<std::size_t> pedalIndex(std::uint8_t controller)
{
    const auto it = std::ranges::find(kPedals, controller);
    if (it == kPedals.end())
    {
        return std::nullopt;
    }
    return static_cast<std::size_t>(it - kPedals.begin());
}

// The last value of each pedal, if any, among events up to a point.
class PedalState
{
public:
    void apply(const Event& event)
    {
        if (const auto* cc = std::get_if<ControlChange>(&event.data))
        {
            if (const auto index = pedalIndex(cc->controller))
            {
                values_[*index] = cc->value;
            }
        }
    }

    // The pedals held down, as controller and value.
    std::vector<ControlChange> down() const
    {
        std::vector<ControlChange> result;
        // Reserved, or GCC 13 at -O3 wrongly warns of an overflow in push_back.
        result.reserve(kPedals.size());
        for (std::size_t i = 0; i < kPedals.size(); ++i)
        {
            if (values_[i] && *values_[i] >= kPedalDown)
            {
                result.push_back({kPedals[i], *values_[i]});
            }
        }
        return result;
    }

private:
    std::array<std::optional<std::uint8_t>, kPedals.size()> values_{};
};

Tick endOf(const Event& event)
{
    return event.tick + std::get<Note>(event.data).duration;
}

void setEnd(Event& event, Tick end)
{
    std::get<Note>(event.data).duration = end - event.tick;
}

} // namespace

Recorder::Recorder(Song song, std::uint64_t play, Tick start, RecordMode mode,
                   InputResolver resolveInput)
    : song_(std::move(song))
    , play_(play)
    , start_(start)
    , mode_(mode)
    , recorded_(secondsNow())
{
    for (const auto& track : song_.tracks())
    {
        // As the plan takes a track's input: every input for All, or without a machine to ask
        // (an empty name then too); otherwise the port named, or the default for empty.
        const bool all =
            track->input == Track::kAllInputs || (track->input.empty() && !resolveInput);
        const auto input = !all && resolveInput ? resolveInput(track->input) : std::nullopt;
        if (track->arm && (all || input))
        {
            takes_.push_back({track->id(), track->timeOffset, input, {}, {}, {}});
        }
    }
}

void Recorder::receive(const StampedInput& input)
{
    if (play_ == 0 || input.play != play_)
    {
        return;
    }
    const std::span<const std::uint8_t> bytes{input.chunk.bytes.data(), input.chunk.size};
    const auto partial = std::ranges::find(partial_, input.input, &PartialSysEx::input);

    if (input.first)
    {
        if (partial != partial_.end())
        {
            partial_.erase(partial); // cut short on the way back
        }
        if (input.chunk.more)
        {
            partial_.push_back(
                {input.input, input.songTime, input.tempo, {bytes.begin(), bytes.end()}});
            return;
        }
        receiveMessage(input.input, bytes, input.songTime,
                       input.tempo ? *input.tempo : song_.tempo());
        return;
    }

    if (partial == partial_.end())
    {
        return; // the rest of a SysEx whose start was missed
    }
    partial->bytes.insert(partial->bytes.end(), bytes.begin(), bytes.end());
    if (!input.chunk.more)
    {
        const auto whole = std::move(*partial);
        partial_.erase(partial);
        receiveMessage(whole.input, whole.bytes, whole.songTime,
                       whole.tempo ? *whole.tempo : song_.tempo());
    }
}

void Recorder::receiveMessage(InputId input, std::span<const std::uint8_t> message,
                              nanoseconds songTime, const TempoMap& tempo)
{
    if (message.empty())
    {
        return;
    }
    const auto status = static_cast<std::uint8_t>(message[0] & 0xF0);
    const auto inChannel = static_cast<std::uint8_t>(message[0] & 0x0F);
    const auto a = message.size() > 1 ? message[1] : std::uint8_t{0};
    const auto b = message.size() > 2 ? message[2] : std::uint8_t{0};

    std::optional<EventData> data;
    if (message[0] == 0xF0)
    {
        data = makeSysEx({message.begin(), message.end()});
        if (!isValid(Event{0, *data}))
        {
            return;
        }
    }
    else if (status == 0xA0)
    {
        data = PolyPressure{a, b};
    }
    else if (status == 0xB0)
    {
        data = ControlChange{a, b};
    }
    else if (status == 0xC0)
    {
        data = ProgramChange{a};
    }
    else if (status == 0xD0)
    {
        data = ChannelPressure{a};
    }
    else if (status == 0xE0)
    {
        data = PitchBend{static_cast<std::int16_t>((b << 7 | a) - 8192)};
    }
    else if (status != 0x80 && status != 0x90)
    {
        return;
    }

    for (auto& take : takes_)
    {
        if (take.input && *take.input != input)
            continue;
        const Tick tick = take.timeOffset.undo(tempo, songTime);
        if (status == 0x90 && b > 0)
        {
            noteOn(take, input, inChannel, a, b, tick);
        }
        else if (status == 0x80 || status == 0x90)
        {
            noteOff(take, input, inChannel, a, status == 0x80 ? b : std::uint8_t{64}, tick);
        }
        else
        {
            take.events.push_back({Event{tick, *data}});
        }
    }
}

void Recorder::noteOn(TrackTake& take, InputId input, std::uint8_t inChannel, std::uint8_t pitch,
                      std::uint8_t velocity, Tick tick)
{
    if (const auto latest = take.latestNote[pitch])
    {
        auto& earlier = take.events[*latest];
        if (earlier.event.tick == tick)
        {
            earlier.removed = true;
        }
        else if (!earlier.ended || endOf(earlier.event) > tick)
        {
            setEnd(earlier.event, tick);
        }
        earlier.ended = true;
        std::erase_if(take.held, [&](const HeldNote& held) { return held.index == *latest; });
    }
    take.latestNote[pitch] = take.events.size();
    take.held.push_back({input, inChannel, pitch, take.events.size()});
    take.events.push_back({Event{tick, Note{pitch, velocity, 0}}, false});
}

void Recorder::noteOff(TrackTake& take, InputId input, std::uint8_t inChannel, std::uint8_t pitch,
                       std::uint8_t releaseVelocity, Tick tick)
{
    const auto held = std::ranges::find_if(
        take.held, [&](const HeldNote& note)
        { return note.input == input && note.inChannel == inChannel && note.pitch == pitch; });
    if (held == take.held.end())
    {
        return;
    }
    auto& note = take.events[held->index];
    setEnd(note.event, std::max(tick, note.event.tick + 1));
    std::get<Note>(note.event.data).releaseVelocity = releaseVelocity;
    note.ended = true;
    take.held.erase(held);
}

Song Recorder::finish(Tick stop) const
{
    return finish(song_, stop);
}

std::vector<TrackId> Recorder::tracks() const
{
    std::vector<TrackId> ids;
    for (const auto& take : takes_)
    {
        ids.push_back(take.track);
    }
    return ids;
}

Recorder Recorder::nextPass(Tick start) const
{
    Recorder next = *this;
    next.start_ = start;
    next.recorded_ = secondsNow();
    next.partial_.clear();
    for (auto& take : next.takes_)
    {
        const auto& before = take.events;
        std::vector<TakeEvent> events;
        PedalState pedals;
        for (const auto& taken : before)
        {
            if (!taken.removed)
                pedals.apply(taken.event);
        }
        // Before the record point, so held there (see applied()).
        for (const auto& pedal : pedals.down())
        {
            events.push_back({Event{start - 1, pedal}, true, false, true});
        }
        take.latestNote = {};
        for (auto& held : take.held)
        {
            const auto& note = std::get<Note>(before[held.index].event.data);
            held.index = events.size();
            take.latestNote[note.pitch] = held.index;
            events.push_back(
                {Event{start, Note{note.pitch, note.velocity, 0}}, false, false, true});
        }
        take.events = std::move(events);
    }
    return next;
}

bool Recorder::played(Tick stop) const
{
    return std::ranges::any_of(takes_, [&](const TrackTake& take) { return played(take, stop); });
}

bool Recorder::played(const TrackTake& take, Tick stop) const
{
    return std::ranges::any_of(
        take.events,
        [&](const TakeEvent& taken)
        {
            if (taken.removed || taken.carried || taken.event.tick >= stop)
            {
                return false;
            }
            if (taken.event.tick >= start_)
            {
                return true;
            }
            // A note played in the count-in or before punch-in, still
            // sounding at the record point, where the take has it start.
            const auto* note = std::get_if<Note>(&taken.event.data);
            return note != nullptr && (!taken.ended || taken.event.tick + note->duration > start_);
        });
}

Song Recorder::finish(Song song, Tick stop) const
{
    if (stop <= start_)
    {
        return song;
    }
    for (const auto& take : takes_)
    {
        // Replacing with nothing played leaves the track as it was (decided 27 November 2026):
        // more often a slip than a choice, and choosing None for the range silences it.
        if (mode_ == RecordMode::Replace && !played(take, stop))
        {
            continue;
        }
        // A take writing a ramp's controller inside its span removes the ramp, so what was
        // played is what's heard; undoing the take brings it back (decided 17 November 2026).
        const auto ramps = song.ramps(take.track);
        for (auto r = ramps.size(); r-- > 0;)
        {
            const auto& ramp = ramps[r];
            if (std::ranges::any_of(take.events,
                                    [&](const auto& taken)
                                    {
                                        return !taken.removed && taken.event.tick >= start_ &&
                                               taken.event.tick < stop && ramp.owns(taken.event);
                                    }))
            {
                song.removeRamp(take.track, r);
            }
        }
        std::vector<Event> releases;
        const auto played = captured(take, stop, releases);
        if (mode_ == RecordMode::Replace)
        {
            song.addRecordedTake(take.track, start_, stop, recorded_, played);
        }
        else
        {
            song.updateEvents(take.track, [&](EventList& events)
                              { events = overdubbed(events, played, releases, stop); });
        }
    }
    return song;
}

EventList Recorder::captured(const TrackTake& take, Tick stop, std::vector<Event>& releases) const
{
    // The take, kept to [start, stop), with what was held at the record point starting there.
    PedalState takeAtStart;
    PedalState takeAtStop;
    std::vector<Event> recorded;
    for (const auto& [event, ended, removed, carried] : take.events)
    {
        if (removed || event.tick >= stop)
        {
            continue;
        }
        if (!event.isNote())
        {
            if (event.tick < start_)
            {
                takeAtStart.apply(event);
                takeAtStop.apply(event);
            }
            else
            {
                takeAtStop.apply(event);
                recorded.push_back(event);
            }
            continue;
        }
        const Tick end = ended ? std::min(endOf(event), stop) : stop;
        if (end <= start_)
        {
            continue;
        }
        Event note = event;
        note.tick = std::max(event.tick, start_);
        setEnd(note, end);
        recorded.push_back(std::move(note));
    }
    EventList played;
    for (const auto& pedal : takeAtStart.down())
    {
        played.insert({start_, pedal});
    }
    for (auto& event : recorded)
    {
        played.insert(std::move(event));
    }
    for (const auto& pedal : takeAtStop.down())
    {
        releases.push_back({stop, ControlChange{pedal.controller, 0}});
    }
    return played;
}

EventList Recorder::overdubbed(const EventList& events, const EventList& captured,
                               const std::vector<Event>& releases, Tick stop) const
{
    auto result = merged(events, {captured.all().begin(), captured.all().end()});
    PedalState oldAtStop;
    for (const auto& event : events.all())
    {
        if (event.tick > stop)
        {
            break;
        }
        oldAtStop.apply(event);
    }
    for (const auto& event : releases)
    {
        result.insert(event);
    }
    for (const auto& pedal : oldAtStop.down())
    {
        if (std::ranges::any_of(
                releases, [&](const Event& event)
                { return std::get<ControlChange>(event.data).controller == pedal.controller; }))
        {
            result.insert({stop, pedal});
        }
    }
    return result;
}

} // namespace modal::core
