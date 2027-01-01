// gow2 - ReXGlue Recompiled Project
//
// Bloom and depth of field, each on its own and at once, without losing the game's colours.
#pragma once

namespace rex::glue {

// Once, after the settings are loaded and before the game draws.
void InstallScreenEffects();

// Whether the player wants the heat haze (gow2_heat_haze.cpp).
bool HeatHazeOn();

}  // namespace rex::glue
