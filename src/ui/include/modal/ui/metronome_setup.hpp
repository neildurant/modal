// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>
#include <modal/ui/inspector.hpp>

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace modal::ui
{

class ViewHost;

// The song's metronome and what comes before playback and recording, taken together: what the
// Metronome page edits one field at a time and the Metronome settings panel edits as a draft
// (decided 3 December 2026). Both read, set and step a field with the functions below, so
// they accept and refuse the same values.
struct MetronomeSetup
{
    core::MetronomeSettings metronome;
    core::CountInSettings countIn; // before recording
    core::CountInSettings playbackLeadIn;
    bool repeatPlaybackLeadIn = false;
    bool repeatRecordingLeadIn = false;

    static MetronomeSetup of(const core::Song& song);
    void applyTo(core::Song& song) const;

    friend bool operator==(const MetronomeSetup&, const MetronomeSetup&) = default;
};

// The settings, in the page's order, top to bottom.
enum class MetronomeSetting
{
    Plays,
    Port,
    Channel,
    Downbeat,
    Beat,
    Length,
    Mode,
    CountIn,
    PreRoll,
    LoopLeadIn,
};

// The fields a setting may have: its value; for a click its velocity and a button to play it;
// for a count-in or pre-roll whether it's in bars or beats.
enum class MetronomeField
{
    Value,
    Velocity,
    Test,
    Unit,
};

inline constexpr std::array<MetronomeSetting, 10> kMetronomeSettings{
    MetronomeSetting::Plays,     MetronomeSetting::Port,    MetronomeSetting::Channel,
    MetronomeSetting::Downbeat,  MetronomeSetting::Beat,    MetronomeSetting::Length,
    MetronomeSetting::Mode,      MetronomeSetting::CountIn, MetronomeSetting::PreRoll,
    MetronomeSetting::LoopLeadIn};

// Whether a setting belongs to a lead-in group, Before playback or Before recording, rather
// than to the metronome itself.
inline bool isLeadIn(MetronomeSetting setting)
{
    return setting >= MetronomeSetting::Mode;
}
inline bool isClick(MetronomeSetting setting)
{
    return setting == MetronomeSetting::Downbeat || setting == MetronomeSetting::Beat;
}
inline bool hasUnit(MetronomeSetting setting)
{
    return setting == MetronomeSetting::CountIn || setting == MetronomeSetting::PreRoll;
}

std::string_view metronomeLabel(MetronomeSetting setting);
// What a field is for, said while it's edited.
std::string_view metronomeAbout(MetronomeSetting setting, MetronomeField field, bool playback);
// The fields of a setting, left to right.
std::vector<MetronomeField> metronomeFields(MetronomeSetting setting);
// Whether a field is a number, or a length as 1/32, which a digit starts typing straight away.
bool metronomeNumeric(MetronomeSetting setting, MetronomeField field);

// What a field shows. playback chooses the lead-in group for the lead-in settings.
std::string metronomeText(const MetronomeSetup& setup, MetronomeSetting setting,
                          MetronomeField field, bool playback);
// A field as an editor has it, with its choices if it has a list of them; ports are the
// enabled outputs, the default first as an empty name.
InspectorField metronomeEditField(const MetronomeSetup& setup, MetronomeSetting setting,
                                  MetronomeField field, bool playback,
                                  const std::vector<std::string>& ports);

// The outputs the click can go to: the default first, as an empty name, then the enabled
// outputs by alias.
std::vector<std::string> metronomePorts(const ViewHost& host);

// What setting or stepping a field did: why not, or else what changed, to say.
struct MetronomeChange
{
    std::optional<std::string> refusal;
    std::string said;
};
MetronomeChange setMetronome(MetronomeSetup& setup, MetronomeSetting setting, MetronomeField field,
                             bool playback, const std::string& typed,
                             const std::vector<std::string>& ports);
MetronomeChange stepMetronome(MetronomeSetup& setup, MetronomeSetting setting, MetronomeField field,
                              bool playback, int steps, const std::vector<std::string>& ports);

} // namespace modal::ui
