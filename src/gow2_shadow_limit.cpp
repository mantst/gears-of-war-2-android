// gow2 - ReXGlue Recompiled Project
//
// Object shadows only for the figures that look largest: every shadow makes the graphics chip of a phone interrupt the
// main picture. The game asks for each figure how strong its shadow is (0 = none, then nothing of it is drawn at all);
// the figures that are not chosen get 0 (gow2_shadow_limit.h).
#include "gow2_shadow_limit.h"

#include <atomic>
#include <bit>
#include <chrono>
#include <cstdint>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_guest.h"

REXCVAR_DEFINE_INT32(gow2_shadow_limit, -1, "graphics",
                     "How many figures have an object shadow at the same time, the largest on the screen first. -1 = all, like the original")
    .range(-1, 16)
    .lifecycle(rex::cvar::Lifecycle::kHotReload);

namespace rex::glue::shadow_limit {
namespace {

using Clock = std::chrono::steady_clock;

// Only the render thread sets up shadows.
struct State {
  Limiter limiter;
  int32_t limit = -1;
  bool in_frame = false;
  uint64_t caster = 0;  // the one being asked about, 0 outside
  uint32_t scene = 0;   // the renderer of this frame
  uint32_t pair = 0;    // figure and light being asked about
  Clock::time_point last{};
  Clock::time_point logged{};
  uint32_t frames = 0, made = 0;
  uint64_t asked = 0, shown = 0;
  float largest = 0.0f;
} g_state;

int32_t ShadowLimit() {
  static std::atomic<int32_t> limit{-1};
  static const bool followed = [] {
    rex::cvar::RegisterChangeCallback("gow2_shadow_limit", [](std::string_view, std::string_view) {
      limit = REXCVAR_GET(gow2_shadow_limit);
    });
    limit = REXCVAR_GET(gow2_shadow_limit);
    return true;
  }();
  return followed ? limit.load(std::memory_order_relaxed) : -1;
}

float LoadF32(const uint8_t* base, uint32_t address) { return std::bit_cast<float>(guest::LoadU32(base, address)); }

// Is the figure in sight in any of the views? One bit per figure in each view.
bool InSight(const uint8_t* base, uint32_t scene, uint32_t figure) {
  constexpr uint32_t kViewBytes = 3440, kBits = 1120, kLongBits = 1136;
  const uint32_t number = guest::LoadU32(base, figure + 28);
  const uint32_t count = guest::LoadU32(base, scene + 76);
  uint32_t view = guest::LoadU32(base, scene + 72);
  for (uint32_t i = 0; i < count && i < 4; ++i, view += kViewBytes) {
    const uint32_t far_bits = guest::LoadU32(base, view + kLongBits);
    const uint32_t bits = far_bits ? far_bits : view + kBits;
    if (guest::LoadU32(base, bits + (number >> 5) * 4) >> (number & 31) & 1) return true;
  }
  return false;
}

// The game's second fade: a figure's shadow goes away some time after the figure was last in sight, and comes back
// slowly. Kept in the pair, one value for each of the two cases, and already up to date when the size is asked for.
float SightStrength(const uint8_t* base, uint32_t scene, uint32_t pair) {
  const uint32_t light = guest::LoadU32(base, pair + 12), figure = guest::LoadU32(base, pair + 16);
  if (!(LoadF32(base, light + 356) > 0.0001f)) return 1.0f;
  return LoadF32(base, pair + (InSight(base, scene, figure) ? 0 : 4));
}

void Begin() {
  const auto now = Clock::now();
  const float seconds = std::chrono::duration<float>(now - g_state.last).count();
  g_state.last = now;
  g_state.limit = ShadowLimit();
  g_state.limiter.Begin(g_state.limit, seconds);
  g_state.in_frame = true;
}

void End() {
  State& s = g_state;
  s.limiter.End();
  s.in_frame = false;
  ++s.frames;
  s.asked += s.limiter.asked();
  s.shown += s.limiter.shown();
  const auto now = Clock::now();
  if (now - s.logged < std::chrono::seconds(5)) return;
  if (s.asked) {
    REXLOG_INFO("SHADOWLIMIT {}: per frame {:.2f} could have a shadow, {:.2f} allowed, {:.2f} made, largest size {:.0f}",
                s.limit, double(s.asked) / s.frames, double(s.shown) / s.frames,
                double(s.made) / s.frames, s.largest);
  }
  s.logged = now;
  s.frames = s.made = 0;
  s.asked = s.shown = 0;
  s.largest = 0.0f;
}

}  // namespace
}  // namespace rex::glue::shadow_limit

// Sets up the shadows of one frame.
REX_EXTERN(__imp__sub_82742438);
REX_HOOK_RAW(sub_82742438) {
  using namespace rex::glue::shadow_limit;
  Begin();
  __imp__sub_82742438(ctx, base);
  End();
}

// The shadow of one figure in one light: r4 the pair (+12 light, +16 figure). Returns the shadow, 0 when there is none.
REX_EXTERN(__imp__sub_82741070);
REX_HOOK_RAW(sub_82741070) {
  using namespace rex::glue;
  using shadow_limit::g_state;
  const uint32_t pair = ctx.r4.u32;
  if (g_state.in_frame) {
    g_state.scene = ctx.r3.u32;
    g_state.pair = pair;
    g_state.caster = uint64_t(guest::LoadU32(base, pair + 16)) << 32 | guest::LoadU32(base, pair + 12);
  }
  __imp__sub_82741070(ctx, base);
  g_state.caster = 0;
  g_state.made += ctx.r3.u32 != 0;
}

// How strong a shadow is: r3 its size in texels before limits, f1 returns 0 to 1.
REX_EXTERN(__imp__sub_8273F898);
REX_HOOK_RAW(sub_8273F898) {
  using rex::glue::shadow_limit::g_state;
  const float size = float(ctx.r3.s32);
  __imp__sub_8273F898(ctx, base);
  if (!g_state.caster) return;
  // Below 1/256 the game makes no shadow: such a figure must not take the place of one that has a shadow.
  const float strength = float(ctx.f1.f64) * rex::glue::shadow_limit::SightStrength(base, g_state.scene, g_state.pair);
  const bool real = strength > 0.00390625f;
  if (real && size > g_state.largest) g_state.largest = size;
  ctx.f1.f64 = ctx.f1.f64 * double(g_state.limiter.Ask(g_state.caster, real ? size * strength : 0.0f));
}
