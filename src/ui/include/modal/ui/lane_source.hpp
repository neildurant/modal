// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/event_query.hpp>
#include <modal/core/ramp.hpp>
#include <modal/core/song.hpp>
#include <modal/core/track.hpp>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace modal::ui
{

// What the piano roll's lane of values reads and edits (decided 8 December 2026, so that the
// conductor's tempo can be shown and edited there as a track's controllers are): its points,
// each a time and a value, and changes to them, made together as one undo step.
class LaneSource
{
public:
    struct Point
    {
        core::Tick tick = 0;
        int value = 0;
        std::uint8_t place = 0; // where a selection keeps it: a note's pitch, 0 for the others
        bool muted = false;     // kept but not heard
        bool owned = false;     // made by a ramp, which is edited rather than the point
        std::size_t index = 0;  // the source's own, to find it by again
    };
    // Changes made together: points removed, points given a new time or value (put back in
    // the order given, after those changed and removed have gone), and points added.
    struct Edit
    {
        struct Change
        {
            std::size_t index;
            core::Tick tick;
            int value;
        };
        std::vector<std::size_t> removed;
        std::vector<Change> changed;
        std::vector<std::pair<core::Tick, int>> added;
    };

    LaneSource() = default;
    LaneSource(const LaneSource&) = delete;
    LaneSource& operator=(const LaneSource&) = delete;
    virtual ~LaneSource() = default;

    // The points, in time order, their indices rising with it.
    virtual std::span<const Point> points() const = 0;
    // The point with an index, or null if there's none.
    const Point* point(std::size_t index) const;
    // The values a point can have, the nearest of them to a value, and the value held before
    // any point.
    virtual int lowest() const = 0;
    virtual int highest() const = 0;
    virtual int limit(int value) const = 0;
    virtual int rest() const = 0;
    // The values the lane's height shows, from its bottom to its top.
    virtual std::pair<int, int> scale() const { return {lowest(), highest()}; }
    // A value as shown and typed, and how many of the lane's values a typed whole number is,
    // so 1 BPM is 100 of the tempo's hundredths; with more than one, decimals can be typed.
    virtual std::string text(int value) const { return std::to_string(value); }
    virtual int unit() const { return 1; }
    // Whether a search finds a point.
    virtual bool matches(const core::EventQuery& query, const Point& point) const = 0;
    // Makes the changes as an undo step with a title, merged with the step before if it has the
    // same merge key; false if they were refused, having said why.
    virtual bool apply(std::string title, const Edit& edit, std::string_view mergeKey) const = 0;
};

// A track's events in its lane: a note's velocity, or a controller's, bend's or pressure's
// value. Edits go through the function given, which the piano roll gives as its own, so a
// take's span and the track's refusals apply as they do to the notes; with none, it's for
// reading, and edits nothing.
class TrackLaneSource final : public LaneSource
{
public:
    using EditEvents = std::function<bool(std::string, const std::function<void(core::EventList&)>&,
                                          std::string_view)>;

    TrackLaneSource(std::shared_ptr<const core::EventList> events, core::Lane lane,
                    std::span<const core::ControllerRamp> ramps, core::Ppqn ppqn, EditEvents edit);

    std::span<const Point> points() const override { return points_; }
    int lowest() const override { return lane_.lowest(); }
    int highest() const override { return lane_.highest(); }
    int limit(int value) const override;
    int rest() const override;
    bool matches(const core::EventQuery& query, const Point& point) const override;
    bool apply(std::string title, const Edit& edit, std::string_view mergeKey) const override;

private:
    std::shared_ptr<const core::EventList> events_;
    core::Lane lane_;
    core::Ppqn ppqn_;
    EditEvents edit_;
    std::vector<Point> points_;
};

// The song's tempo as it plays, the conductor's (decided 8 December 2026), in hundredths of a
// BPM: a point at each tempo change, those a tempo ramp makes its own. Edits change the tempo
// as it plays, as the conductor's event list does, refused inside a ramp's span and for moving
// or deleting a section's own tempo at its start, which can be changed.
class ConductorLaneSource final : public LaneSource
{
public:
    using EditSong =
        std::function<bool(std::string, const std::function<void(core::Song&)>&, std::string_view)>;
    using Refuse = std::function<void(std::string)>;

    static constexpr int kUnit = 100;             // hundredths of a BPM
    static constexpr int kLowest = kUnit;         // 1 BPM
    static constexpr int kHighest = 1000 * kUnit; // 1000 BPM

    ConductorLaneSource(const core::Song& song, EditSong edit, Refuse refuse);

    std::span<const Point> points() const override { return points_; }
    int lowest() const override { return kLowest; }
    int highest() const override { return kHighest; }
    int limit(int value) const override;
    int rest() const override;
    std::pair<int, int> scale() const override;
    std::string text(int value) const override;
    int unit() const override { return kUnit; }
    bool matches(const core::EventQuery& query, const Point& point) const override;
    bool apply(std::string title, const Edit& edit, std::string_view mergeKey) const override;

    // A tempo as the lane's value, and back; and a value as shown.
    static int valueOf(core::Tempo tempo);
    static core::Tempo tempoOf(int value);
    static std::string bpmText(int value);
    // A tempo ramp as the lane's ramps are, From and To in its values, on the tempo's lane; and
    // back, keeping a tempo the ramp had where its value is unchanged, so a tempo between two
    // hundredths isn't rounded by moving the ramp.
    static core::ControllerRamp laneRamp(const core::TempoRamp& ramp);
    static core::TempoRamp tempoRamp(const core::ControllerRamp& ramp,
                                     const core::TempoRamp* before = nullptr);

private:
    // Why an edit can't be made, or nothing if it can.
    std::optional<std::string> refusal(const Edit& edit) const;
    bool sectionStart(core::Tick tick) const;
    bool inRamp(core::Tick tick) const;

    const core::Song& song_;
    EditSong edit_;
    Refuse refuse_;
    std::vector<Point> points_;
};

} // namespace modal::ui
