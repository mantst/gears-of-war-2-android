// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Stops the game while nobody can play it: the options menu is open, or the phone shows another app.
#pragma once

#include <cstdint>

struct PPCContext;

namespace rex::glue::pause {

// Whether the player is in a game with others over the network.
bool InNetworkSession();
void SetMenuOpen(bool open);
// The app left the screen or came back (Gow2Activity).
void SetAway(bool away);
// Whether the app left the screen since the last call. Never in a network game.
bool TakeLeft();
// On the engine thread, before WaitWhilePaused: opens the game's pause menu if the app left the screen.
void OpenPauseMenuIfLeft(const PPCContext& ctx, uint8_t* base);
// Lets the game run for a few seconds, for a menu action that the game itself has to carry out.
void RunBriefly();
// On the engine thread at the start of a frame. Returns once the game may run; true after a pause.
bool WaitWhilePaused();
// Whether the level should stand still because its picture is still being prepared behind a loading screen.
// It has to go on drawing, so this is not a pause. Never in a network game.
bool WaitsForPicture();

}  // namespace rex::glue::pause
