// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/section_keys.hpp>

#include <algorithm>
#include <variant>

namespace modal::core
{

const Key* SectionKeys::at(const Song& song, Tick tick)
{
    std::vector<std::shared_ptr<const EventList>> events;
    for (const auto& track : song.tracks())
    {
        if (!track->percussion)
        {
            events.push_back(song.eventSnapshot(track->id()));
        }
    }
    std::vector<Tick> starts;
    for (std::size_t index = 0; index <= song.sections().size(); ++index)
    {
        starts.push_back(song.sectionStart(index));
    }
    if (events != events_ || starts != starts_)
    {
        events_ = std::move(events);
        starts_ = std::move(starts);
        // Enough notes to tell one key from another, as the key prompt asks.
        constexpr std::size_t kEnoughToTell = 6;
        std::vector<std::vector<Sounding>> heard(song.sections().size());
        for (const auto& list : events_)
        {
            for (const auto& event : list->all())
            {
                const auto* note = std::get_if<Note>(&event.data);
                if (note == nullptr || event.muted || event.tick >= song.end())
                {
                    continue;
                }
                const auto section = song.sectionAt(event.tick);
                const auto end = std::min(event.tick + note->duration, starts_[section + 1]);
                heard[section].push_back({note->pitch, std::max<Tick>(end - event.tick, 1)});
            }
        }
        keys_.clear();
        for (const auto& notes : heard)
        {
            const auto keys = notes.size() >= kEnoughToTell ? suggestKeys(notes, builtInScales())
                                                            : std::vector<Key>{};
            keys_.push_back(keys.empty() ? std::nullopt : std::optional{keys.front()});
        }
    }
    if (keys_.empty())
    {
        return nullptr;
    }
    const auto& key = keys_[std::min(song.sectionAt(tick), keys_.size() - 1)];
    return key ? &*key : nullptr;
}

const Key* chordSpellingKey(const Song& song, std::optional<TrackId> track, Tick tick,
                            const Key* guessed)
{
    const auto* found = track ? song.track(*track) : nullptr;
    if (found != nullptr && found->percussion)
    {
        return nullptr;
    }
    if (const auto* key = song.keyAt(tick))
    {
        return key;
    }
    return guessed;
}

} // namespace modal::core
