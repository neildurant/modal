// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/song.hpp>

namespace modal::test
{

// Eight bars of 4/4 in three sections, A (bars 1-2), B (3-5) and C (6-8), with a track, a
// label "in" at bar 2 and "out" at bar 7.
inline core::Song punchSong(core::Ppqn ppqn)
{
    core::Song song{ppqn};
    const core::Tick bar = ppqn.whole();
    song.addTrack("Keys");
    song.renameSection(0, "A");
    song.splitSection(2 * bar, "B");
    song.splitSection(5 * bar, "C");
    song.setLabel(bar, "in");
    song.setLabel(6 * bar, "out");
    return song;
}

} // namespace modal::test
