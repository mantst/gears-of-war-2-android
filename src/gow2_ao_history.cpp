// gow2 - ReXGlue Recompiled Project
//
// Ambient occlusion without the game's memory of earlier frames (HistoryConvergenceTime 0): the memory leaves black
// strips beside moving characters on phones, and its extra passes cost time.

#include "gow2_dev_guest_calls.h"
#include "gow2_dev_host_verbs.h"
#include "gow2_engine_tick.h"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#if defined(__ANDROID__)
#define GOW2_AO_HISTORY_DEFAULT false
#else
#define GOW2_AO_HISTORY_DEFAULT true
#endif

REXCVAR_DEFINE_BOOL(gow2_ao_history, GOW2_AO_HISTORY_DEFAULT, "graphics",
                    "Ambient occlusion uses earlier frames too, like the original. Off (the default on phones) = only the current one: no black strips beside moving characters, and a little faster. Needs a restart");

namespace rex::glue {
namespace {

constexpr uint32_t kCheckEveryTicks = 30;
constexpr const char* kCommand = "set AmbientOcclusionEffect HistoryConvergenceTime 0";

// Sent once per world, to the effects that are loaded and to the class's default for later ones.
void AoHistoryTick(const PPCContext& ctx, uint8_t* base) {
  static const bool keep = REXCVAR_GET(gow2_ao_history);
  static uint32_t ticks = 0;
  static uint32_t done_world = 0;
  if (keep || ++ticks % kCheckEveryTicks != 0) return;
  const uint32_t world_info = dev_verbs::GuardedWorldInfo(base);
  if (!world_info || world_info == done_world) return;
  const std::optional<std::vector<uint32_t>> targets =
      dev_verbs::GuardedTargets(base, ctx.r3.u32, world_info, dev_commands::Target{});
  if (!targets.has_value() || targets->empty()) return;
  done_world = world_info;
  const auto start = std::chrono::steady_clock::now();
  const std::optional<std::string> out =
      guest_call::ConsoleCommand(ctx, base, targets->front(), kCommand);
  const double ms =
      std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
  if (out.has_value()) {
    REXLOG_INFO("AOHISTORY off for world {:08X} in {:.1f} ms {}", world_info, ms, *out);
  } else {
    REXLOG_WARN("AOHISTORY: the game did not take the command, ambient occlusion keeps its memory");
  }
}

[[maybe_unused]] const bool kRegistered = (AddEngineTickListener(&AoHistoryTick), true);

}  // namespace
}  // namespace rex::glue
