// SPDX-License-Identifier: GPL-3.0-or-later

#include <modal/core/document.hpp>

#include <algorithm>
#include <atomic>
#include <cassert>
#include <utility>

namespace modal::core
{

namespace
{
std::uint64_t nextSongVersion()
{
    // Histories move between documents. A version must still identify a particular song state.
    static std::atomic<std::uint64_t> next{1};
    return next.fetch_add(1, std::memory_order_relaxed);
}
} // namespace

Document::Document(Song song, std::optional<std::filesystem::path> file)
    : song_(std::move(song))
{
    replace(song_, std::move(file));
}

void Document::replace(Song song, std::optional<std::filesystem::path> file,
                       std::optional<std::filesystem::path> importedFrom)
{
    song_ = std::move(song);
    file_ = std::move(file);
    importedFrom_ = std::move(importedFrom);
    states_.clear();
    songId_ = nextSongVersion();
    states_.push_back({song_.parts(), songId_, std::nullopt});
    current_ = 0;
    savedId_ = songId_;
    groupDepth_ = 0;
    group_.reset();
    groupStarts_.clear();
    atomicDepth_ = 0;
    unpublished_ = false;
    mergeKey_.clear();
    changed();
}

void Document::swapSong(Document& other)
{
    assert(canSwitchSong() && other.canSwitchSong());
    using std::swap;
    swap(song_, other.song_);
    swap(file_, other.file_);
    swap(importedFrom_, other.importedFrom_);
    swap(states_, other.states_);
    swap(current_, other.current_);
    swap(songId_, other.songId_);
    swap(savedId_, other.savedId_);
    for (auto* document : {this, &other})
    {
        document->breakMerge();
        document->refusal_.reset();
    }
    trim();
    changed();
    other.changed();
}

bool Document::edit(std::string title, const EditPlace& place,
                    const std::function<void(Song&)>& change)
{
    return edit(std::move(title), place, change, {});
}

const Song& Document::song() const
{
    return shown_ ? *shown_ : song_;
}

const Song& Document::playbackSong() const
{
    return shown_ && previewKind_ == PreviewKind::Audition ? *shown_ : song_;
}

Document::PreviewHold Document::holdPreview(PreviewKind kind, Preview preview)
{
    if (preview_ || !preview)
    {
        return {};
    }
    preview_ = std::move(preview);
    previewKind_ = kind;
    refreshPreview();
    if (kind == PreviewKind::Audition)
    {
        auditionChanged();
    }
    return PreviewHold{*this};
}

void Document::auditionChanged()
{
    if (atomicDepth_ > 0)
    {
        unpublished_ = true;
        return;
    }
    publish();
}

void Document::releasePreview()
{
    // Heard only if the audition differed from the song, which it doesn't once kept.
    const bool heard = previewKind_ == PreviewKind::Audition && shown_ && !(*shown_ == song_);
    preview_ = {};
    shown_.reset();
    if (heard)
    {
        auditionChanged();
    }
}

Document::PreviewHold& Document::PreviewHold::operator=(PreviewHold&& other) noexcept
{
    if (this != &other)
    {
        reset();
        document_ = std::exchange(other.document_, nullptr);
    }
    return *this;
}

void Document::PreviewHold::refresh()
{
    if (document_ != nullptr)
    {
        document_->refreshPreview();
        if (document_->previewKind_ == PreviewKind::Audition)
        {
            document_->auditionChanged();
        }
    }
}

void Document::PreviewHold::change(Preview preview)
{
    if (document_ != nullptr && preview)
    {
        document_->preview_ = std::move(preview);
        refresh();
    }
}

void Document::PreviewHold::reset()
{
    if (auto* document = std::exchange(document_, nullptr))
    {
        document->releasePreview();
    }
}

void Document::refreshPreview()
{
    // Made again in place, so a reference to the song shown stays good through a change, as
    // one to the song itself does.
    if (preview_)
    {
        shown_ = preview_(song_);
    }
}

bool Document::allowed(const Song& after)
{
    if (!guard_)
    {
        return true;
    }
    refusal_ = guard_(song_, after);
    return !refusal_;
}

bool Document::edit(std::string title, const EditPlace& place,
                    const std::function<void(Song&)>& change, std::string_view mergeKey)
{
    Song edited = song_;
    change(edited);
    edited.endLeadingFromNone();
    // A punch or loop range the edit leaves nowhere goes with it, in the same undo step, so
    // undoing the edit brings it back (decided 25 November 2026).
    for (auto* range : {&edited.punch, &edited.loop})
    {
        if (*range && !find(edited, **range).span)
        {
            range->reset();
        }
    }
    if (edited == song_ || !allowed(edited))
    {
        return false;
    }
    song_ = std::move(edited);
    songId_ = nextSongVersion();
    const bool merging = !mergeKey.empty() && mergeKey == mergeKey_ && groupDepth_ == 0 &&
                         current_ > 0 && !canRedo() && states_[current_].id != savedId_;
    if (merging && Song{states_[current_ - 1].parts} == song_)
    {
        // Back where the step started: no step.
        states_.pop_back();
        --current_;
        songId_ = states_[current_].id;
        mergeKey_.clear();
    }
    else if (merging)
    {
        auto& state = states_[current_];
        state.parts = song_.parts();
        state.id = songId_;
        state.step->title = std::move(title);
    }
    else if (groupDepth_ == 0)
    {
        record({std::move(title), place, std::chrono::system_clock::now()});
        mergeKey_ = mergeKey;
    }
    else
    {
        lastInGroup_ = std::move(title);
    }
    changed();
    return true;
}

void Document::breakMerge() noexcept
{
    mergeKey_.clear();
}

void Document::beginGroup(std::string title, const EditPlace& place)
{
    beginGroup(std::move(title), place, false);
}

void Document::beginGroup(std::string title, const EditPlace& place, bool atomic)
{
    groupStarts_.push_back({song_.parts(), songId_, atomic, unpublished_, false});
    atomicDepth_ += atomic ? 1 : 0;
    if (groupDepth_++ == 0)
    {
        group_ = EditStep{std::move(title), place, std::chrono::system_clock::now()};
    }
}

bool Document::beginAmending(std::string title, const EditPlace& place)
{
    if (groupDepth_ > 0 || current_ == 0)
    {
        return false;
    }
    auto parts = states_[current_ - 1].parts;
    // Track and take IDs are never reused, as when undoing.
    parts.nextTrackId = std::max(parts.nextTrackId, song_.parts().nextTrackId);
    parts.nextTakeId = std::max(parts.nextTakeId, song_.nextTakeId());
    Song before{std::move(parts)};
    if (!allowed(before))
    {
        return false;
    }
    // Cancelling goes back to the step as it is.
    beginGroup(std::move(title), place, true);
    groupStarts_.back().amends = true;
    song_ = std::move(before);
    songId_ = states_[current_ - 1].id;
    changed();
    return true;
}

bool Document::cancelGroup()
{
    if (groupDepth_ == 0)
    {
        return false;
    }
    const auto& start = groupStarts_.back();
    auto parts = start.parts;
    // Track and take IDs are never reused, even for one added in the group.
    parts.nextTrackId = std::max(parts.nextTrackId, song_.parts().nextTrackId);
    parts.nextTakeId = std::max(parts.nextTakeId, song_.nextTakeId());
    Song restored{std::move(parts)};
    if (!(restored == song_))
    {
        if (!allowed(restored))
        {
            return false;
        }
        song_ = std::move(restored);
    }
    const bool atomic = start.atomic;
    const bool unpublished = start.unpublished;
    songId_ = start.id;
    groupStarts_.pop_back();
    if (--groupDepth_ == 0)
    {
        group_.reset();
        lastInGroup_.clear();
        mergeKey_.clear();
    }
    if (!atomic)
    {
        changed();
        return true;
    }
    // Back to what the listener had heard when the group began, or had yet to.
    --atomicDepth_;
    refreshPreview();
    unpublished_ = unpublished;
    return true;
}

void Document::endGroup()
{
    assert(groupDepth_ > 0);
    const auto start = std::move(groupStarts_.back());
    groupStarts_.pop_back();
    if (start.atomic && --atomicDepth_ == 0 && unpublished_)
    {
        // Heard once, unless its edits left the song as the listener last heard it.
        if (!start.unpublished && Song{start.parts} == song_)
        {
            unpublished_ = false;
        }
        else
        {
            publish();
        }
    }
    if (--groupDepth_ > 0)
    {
        return;
    }
    mergeKey_.clear();
    // Edits that undid each other make no step. A group without a title takes its last
    // edit's.
    if (group_->title.empty())
    {
        group_->title = std::move(lastInGroup_);
    }
    lastInGroup_.clear();
    if (start.amends)
    {
        // In the latest step's place: it goes, with nothing after it to redo, and the group
        // is recorded after the step before, as any group is.
        states_.erase(states_.begin() + static_cast<std::ptrdiff_t>(current_), states_.end());
        --current_;
    }
    if (!(Song{states_[current_].parts} == song_))
    {
        record(std::move(*group_));
    }
    else
    {
        // Back as it was; saved as it is now, if saved since its last edit, as it then was
        // the same song (found in a code review, November 2026).
        if (savedId_ == songId_)
        {
            savedId_ = states_[current_].id;
        }
        songId_ = states_[current_].id;
    }
    group_.reset();
}

std::optional<EditStep> Document::undo()
{
    if (!canUndo() || groupDepth_ > 0)
    {
        return std::nullopt;
    }
    auto step = *states_[current_].step;
    if (!restore(current_ - 1))
    {
        return std::nullopt;
    }
    mergeKey_.clear();
    return step;
}

std::optional<EditStep> Document::redo()
{
    if (!canRedo() || groupDepth_ > 0 || !restore(current_ + 1))
    {
        return std::nullopt;
    }
    mergeKey_.clear();
    return *states_[current_].step;
}

void Document::markSaved(std::optional<std::filesystem::path> file)
{
    savedId_ = songId_;
    if (file)
    {
        file_ = std::move(file);
        importedFrom_.reset();
    }
}

void Document::setUndoLevels(std::size_t levels)
{
    undoLevels_ = levels;
    trim();
}

void Document::record(EditStep step)
{
    states_.erase(states_.begin() + static_cast<std::ptrdiff_t>(current_) + 1, states_.end());
    states_.push_back({song_.parts(), songId_, std::move(step)});
    current_ = states_.size() - 1;
    trim();
}

bool Document::restore(std::size_t index)
{
    auto parts = states_[index].parts;
    // Track and take IDs are never reused, even for one added after undoing the one that had it.
    parts.nextTrackId = std::max(parts.nextTrackId, song_.parts().nextTrackId);
    parts.nextTakeId = std::max(parts.nextTakeId, song_.nextTakeId());
    Song restored{std::move(parts)};
    if (!allowed(restored))
    {
        return false;
    }
    song_ = std::move(restored);
    current_ = index;
    songId_ = states_[index].id;
    trim();
    changed();
    return true;
}

void Document::trim()
{
    // Only steps that can be undone count; what can be redone stays.
    while (current_ > undoLevels_)
    {
        states_.pop_front();
        --current_;
    }
}

void Document::changed()
{
    refreshPreview();
    if (atomicDepth_ > 0)
    {
        unpublished_ = true;
        return;
    }
    publish();
}

void Document::publish()
{
    unpublished_ = false;
    if (listener_)
    {
        listener_(playbackSong());
    }
}

Document::AtomicGroup::AtomicGroup(Document& document, std::string title, const EditPlace& place)
    : document_(&document)
{
    document.beginGroup(std::move(title), place, true);
    depth_ = document.groupDepth_;
}

Document::AtomicGroup::AtomicGroup(Document& document, std::string title, const EditPlace& place,
                                   AmendLatest)
    : document_(document.beginAmending(std::move(title), place) ? &document : nullptr)
{
    depth_ = document.groupDepth_;
}

Document::AtomicGroup::~AtomicGroup()
{
    if (document_ != nullptr && !cancel())
    {
        keep();
    }
}

void Document::AtomicGroup::keep()
{
    assert(document_ != nullptr && document_->groupDepth_ == depth_);
    document_->endGroup();
    document_ = nullptr;
}

bool Document::AtomicGroup::cancel()
{
    assert(document_ != nullptr && document_->groupDepth_ == depth_);
    if (!document_->cancelGroup())
    {
        return false;
    }
    document_ = nullptr;
    return true;
}

} // namespace modal::core
