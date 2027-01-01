// SPDX-License-Identifier: BSD-3-Clause
//
// Opens the game's own pause menu as the player leaves the app, so the fight does not go on the moment they return.
#include "gow2_dev_guest_calls.h"
#include "gow2_dev_host_verbs.h"
#include "gow2_pause.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

REXCVAR_DEFINE_BOOL(gow2_pause_menu_when_away, true, "UI",
                    "Android: open the game's pause menu when the app leaves the screen; never in a network game");

namespace rex::glue::pause {

void OpenPauseMenuIfLeft(const PPCContext& ctx, uint8_t* base) {
  if (!TakeLeft() || !REXCVAR_GET(gow2_pause_menu_when_away)) return;
  const uint32_t world_info = dev_verbs::GuardedWorldInfo(base);
  if (!world_info) return;
  const std::optional<std::vector<uint32_t>> players =
      dev_verbs::GuardedTargets(base, ctx.r3.u32, world_info, dev_commands::Target{});
  if (!players.has_value() || players->empty()) return;
  // The game's own command. It does nothing in the main menu, during a film, after a defeat and when paused already.
  const bool sent = guest_call::ConsoleCommand(ctx, base, players->front(), "ConditionalPauseGame").has_value();
  REXLOG_INFO("PAUSE menu {}", sent ? "asked for" : "not taken by the game");
}

}  // namespace rex::glue::pause
