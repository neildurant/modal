// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/tempo_map.hpp>

#include <vector>

namespace modal::test
{

// The tempo as heard: each change that changes it, one repeating the tempo before it left out,
// as the song keeps its tempo changes as written (decided 8 December 2026).
inline std::vector<core::TempoChange> heardTempo(const core::TempoMap& tempo)
{
    std::vector<core::TempoChange> heard;
    for (const auto& change : tempo.changes())
    {
        if (heard.empty() || heard.back().tempo != change.tempo)
            heard.push_back(change);
    }
    return heard;
}

} // namespace modal::test
