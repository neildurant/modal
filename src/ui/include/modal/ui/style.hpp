// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace modal::ui
{

struct Colour
{
    std::uint8_t r = 0;
    std::uint8_t g = 0;
    std::uint8_t b = 0;

    friend bool operator==(Colour, Colour) = default;
};

// What a colour is for. Views name roles, never colours; a theme gives each role a colour.
enum class Role : std::uint8_t
{
    Background, // the window, and anything without a background of its own
    Text,
    Dim,     // secondary text, such as labels and hints
    Accent,  // text to draw the eye
    Warning, // problems and errors
    Message, // a message in the status line, such as the new font size
    Cursor,  // the cursor's background
    CursorText,
    Selection, // the background of what's selected
    Playhead,  // the background of what's playing, such as the event list's row
    Bar,       // the background of the status line and other bars
    BarText,
    Panel,  // the background of the inspector, a shade apart from the bars
    Chrome, // the window around the view, and the gaps between bars
    Mode,   // the mode indicator's background, such as NORMAL
    ModeText,
    GridLine, // grid steps in a timeline
    BeatLine,
    BarLine,
    Note,
    Label,
    Density1, // how busy a stretch of a track is, as in the arrangement, from sparse to dense
    Density2,
    Density3,
    Density4,
    OwnMeter,     // behind a track's bars where it has a meter of its own (ownmeter)
    TrackRows,    // behind the arrangement's track rows, names and bars alike
    HintKey,      // a key in the hint menu
    HintGroup,    // a group in the hint menu, keys that lead to more
    NoteSelected, // the note under the cursor, and the notes a selection takes
    Match,        // the matches of a search: notes' outlines, the event list's rows' text
    TrackMute,    // active track toggle backgrounds
    TrackSolo,
    TrackChase,
    TrackPercussion,
    TrackQuantize,
    TrackArm,
    TrackThru,
    ToggleText,
    EventSign, // a sign in a ruler for something in the song: a program change, the tempo strip
    Field,     // the background of a field free text is typed into, such as a name, so it shows
               // as one even when empty
    // The status line's indicators (decided 12 November 2026): one that's off, its text, and
    // the text of one that's lit; then each one's own colour when lit.
    Indicator,
    IndicatorText,
    IndicatorLitText,
    IndicatorArm,
    IndicatorRecordMode,
    IndicatorCount,
    IndicatorClick,
    IndicatorThru,
    IndicatorAudition,
    IndicatorRewind,
    IndicatorInput,
    MessageLine, // the row above the status line for messages, hints and the : prompt
    Take1,       // the repeating palette for take bands and event-list labels
    Take2,
    Take3,
    Take4,
    NoteText, // text on the body of a piano-roll note
};

inline constexpr std::size_t kRoleCount = static_cast<std::size_t>(Role::NoteText) + 1;

// A role's name, as themes and highlight write it: lower case with hyphens, such as
// cursor-text or density-1; and the role of a name, if there is one.
std::string_view roleName(Role role);
std::optional<Role> roleFromName(std::string_view name);

// A colour written as #rrggbb, in either case; and the colour so written, in lower case.
std::optional<Colour> parseColour(std::string_view text);
std::string formatColour(Colour colour);

// Text attributes, which combine.
using Attributes = std::uint8_t;
inline constexpr Attributes kPlain = 0;
inline constexpr Attributes kBold = 1;
inline constexpr Attributes kUnderline = 2;
inline constexpr Attributes kReverse = 4; // foreground and background swapped
// The background drawn a little short of the cell's top and bottom, so what's behind shows
// above and below it, as the status line's fields sit on it as chips (decided 12 November 2026).
inline constexpr Attributes kInset = 8;

struct Style
{
    Role foreground = Role::Text;
    Role background = Role::Background;
    Attributes attributes = kPlain;

    friend bool operator==(const Style&, const Style&) = default;
};

// A colour for every role; black until set. The built-in themes are in themes.hpp.
class Theme
{
public:
    Colour operator[](Role role) const { return colours_[static_cast<std::size_t>(role)]; }
    void set(Role role, Colour colour) { colours_[static_cast<std::size_t>(role)] = colour; }

    // The colours a style's text and background are drawn in, with reverse applied.
    Colour foreground(const Style& style) const;
    Colour background(const Style& style) const;

    friend bool operator==(const Theme&, const Theme&) = default;

private:
    std::array<Colour, kRoleCount> colours_{};
};

} // namespace modal::ui
