// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <modal/core/track.hpp>

#include <vector>

namespace modal::ui
{

// The notes a change takes away, as Split does, in order: those before with none after
// at the same start and pitch. None where the change moves notes or makes new ones, as those
// gone from their places aren't gone from the music.
std::vector<core::Event> takenNotes(const core::EventList& before, const core::EventList& after);

} // namespace modal::ui
