// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Stops the game while nobody can play it: the options menu is open, or the phone shows another app.
#pragma once

namespace rex::glue::pause {

void SetMenuOpen(bool open);
// The app left the screen or came back (Gow2Activity).
void SetAway(bool away);
// Lets the game run for a few seconds, for a menu action that the game itself has to carry out.
void RunBriefly();
// On the engine thread at the start of a frame. Returns once the game may run; true after a pause.
bool WaitWhilePaused();

}  // namespace rex::glue::pause
