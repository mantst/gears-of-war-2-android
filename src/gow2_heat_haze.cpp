// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Heat haze only while some of it can be seen. The game draws it, with two copies of the screen, as soon as a haze
// object is in front of the camera, also when a wall hides it. The graphics library tells a few pictures later whether
// any pixel was reached (depth_probe::GetHazeCounts); HazeGate decides from that. Not at all if the player turned it off.
#include <bit>
#include <chrono>
#include <cstdint>

#include <rex/cvar.h>
#include <rex/graphics/depth_probe.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_guest.h"
#include "gow2_haze_gate.h"
#include "gow2_screen_effects.h"

#if defined(__ANDROID__)
#define GOW2_HAZE_GATE_DEFAULT true
#else
#define GOW2_HAZE_GATE_DEFAULT false
#endif

REXCVAR_DEFINE_BOOL(gow2_haze_only_when_seen, GOW2_HAZE_GATE_DEFAULT, "graphics",
                    "Leave the heat haze step out while no pixel of it can be seen");

namespace rex::glue {
namespace {

// Of the scene renderer: its views, and in each view the haze objects of every depth group and the camera.
constexpr uint32_t kViews = 72, kViewCount = 76, kViewSize = 3440;
constexpr uint32_t kHazeObjects = 1480, kHazeGroupSize = 12;
constexpr uint32_t kViewMatrix = 384, kViewOrigin = 720;

// Render thread only.
struct State {
  HazeGate gate;
  uint32_t group = 0;
  uint32_t looks = 0, bent = 0;  // told so far
  std::chrono::steady_clock::time_point logged{}, last{};
} g_state;

bool Draw(const uint8_t* base, uint32_t renderer, uint32_t group) {
  State& s = g_state;
  HazeScene scene;
  const uint32_t views = guest::LoadU32(base, renderer + kViews);
  const uint32_t count = guest::LoadU32(base, renderer + kViewCount);
  // One camera is followed; with a split screen everything is drawn.
  if (!views || count > 1) return true;
  for (uint32_t i = 0; i < count; ++i) {
    scene.objects += guest::LoadU32(base, views + i * kViewSize + kHazeObjects + group * kHazeGroupSize);
  }
  if (!scene.objects) {
    if (group == s.group) s.gate.NoObjects();
    return true;  // the game itself leaves it out
  }
  for (uint32_t i = 0; i < 16; ++i) {
    scene.camera[i] = std::bit_cast<float>(guest::LoadU32(base, views + kViewMatrix + i * 4));
  }
  for (uint32_t i = 0; i < 3; ++i) {
    scene.origin[i] = std::bit_cast<float>(guest::LoadU32(base, views + kViewOrigin + i * 4));
  }
  const auto now = std::chrono::steady_clock::now();
  // Nothing asked for a while: loading, a pause or haze turned off. What was hidden then says nothing about now.
  if (now - s.last > std::chrono::milliseconds(250)) s.gate.Reset();
  s.last = now;
  uint32_t looks = 0, bent = 0;
  rex::graphics::depth_probe::GetHazeCounts(looks, bent);
  if (group != s.group) s.gate.Reset();  // more than one group with haze: the answers cannot be told apart
  s.group = group;
  if (bent != s.bent) {
    s.gate.Seen(true);
  } else {
    for (uint32_t i = s.looks; i != looks && i - s.looks < HazeGate::kHiddenNeeded; ++i) s.gate.Seen(false);
  }
  s.looks = looks;
  s.bent = bent;
  const bool draw = s.gate.Draw(scene);
  if (now - s.logged > std::chrono::seconds(5)) {
    s.logged = now;
    if (rex::cvar::Query<bool>("gow2_frame_log")) {
      REXLOG_INFO("HAZE objects {}, drawn {}, left out {}, answers {}, seen {}", scene.objects, s.gate.drawn(),
                  s.gate.left_out(), looks, bent);
    }
  }
  return draw;
}

}  // namespace
}  // namespace rex::glue

// The heat haze of one depth group: r3 = scene renderer, r4 = group. Returns whether it drew anything.
REX_EXTERN(__imp__sub_822D0FB0);
REX_HOOK_RAW(sub_822D0FB0) {
  using namespace rex::glue;
  if (!HeatHazeOn() || (REXCVAR_GET(gow2_haze_only_when_seen) && !Draw(base, ctx.r3.u32, ctx.r4.u32))) {
    ctx.r3.u64 = 0;
    return;
  }
  __imp__sub_822D0FB0(ctx, base);
}
