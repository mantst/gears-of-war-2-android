// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Bloom, depth of field and the strength of motion blur. The game draws the first two in one step with its colour filter: first a small picture with the glow
// and the out-of-focus parts, then one pass that mixes it with the scene and applies the colours. The game's own switches
// (Bloom, DepthOfField in [SystemSettings]) drop the whole step or nothing at all, so those stay on and the values of the
// effect go to zero instead, as the game does itself for a scene without the effect.
// The colour filter itself can be left out: its values then change nothing.
// Motion blur is a step of its own that needs the game's switch; here only its strength changes.
#include "gow2_screen_effects.h"

#include <array>
#include <atomic>
#include <bit>
#include <cstdint>
#include <string>
#include <string_view>

#include <rex/cvar.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_guest.h"
#include "gow2_scaled_once.h"

// Gentler on phones: the owner's choice on a small, bright screen.
#if defined(__ANDROID__)
#define GOW2_BLOOM_STRENGTH_DEFAULT 0.6
#else
#define GOW2_BLOOM_STRENGTH_DEFAULT 1.0
#endif
REXCVAR_DEFINE_DOUBLE(gow2_bloom_strength, GOW2_BLOOM_STRENGTH_DEFAULT, "graphics",
                      "Strength of the glow around bright parts; 1 is the original").range(0.0, 2.0);

REXCVAR_DEFINE_BOOL(gow2_color_filter, true, "graphics",
                    "The game's own colour filter for the look of each scene; off shows the plain colours");

namespace rex::glue {
namespace {

// Of the effect's settings for one frame (written by sub_822D1BD0).
constexpr uint32_t kMaxNearBlur = 16;
constexpr uint32_t kMaxFarBlur = 20;
constexpr uint32_t kBloomScale = 52;
// Of the motion blur's settings (the render thread's copy, kept between frames).
constexpr uint32_t kMaxVelocity = 8;
constexpr uint32_t kMotionBlurAmount = 12;

// Near things lose more: that is where the player stands.
constexpr float kLowNearBlur = 0.3f;
constexpr float kLowFarBlur = 0.5f;
constexpr float kLowMotionBlur = 0.5f;

// 0 is off, 1 the original.
std::atomic<float> g_bloom{1.0f};
std::atomic<float> g_depth_of_field{1.0f};
std::atomic<float> g_motion_blur{1.0f};
std::atomic<float> g_bloom_strength{1.0f};
std::atomic<float> g_heat_haze{1.0f};
std::atomic<bool> g_color_filter{true};
// Render thread only; no lock.
bool g_in_small_picture = false;
bool g_small_picture_empty = false;
ScaledOnce g_small_picture_scaled;

void Follow(const char* name, std::atomic<float>& strength, float low) {
  const auto set = [&strength, low](std::string_view value) {
    strength = value == "off" ? 0.0f : value == "low" ? low : 1.0f;
  };
  rex::cvar::RegisterChangeCallback(name, [set](std::string_view, std::string_view value) { set(value); });
  set(rex::cvar::Query<std::string>(name));
}

float LoadF32(const uint8_t* base, uint32_t address) { return std::bit_cast<float>(guest::LoadU32(base, address)); }

void ScaleF32(uint8_t* base, uint32_t address, float factor) {
  if (factor == 1.0f) return;
  guest::StoreU32(base, address, std::bit_cast<uint32_t>(LoadF32(base, address) * factor));
}

}  // namespace

bool HeatHazeOn() { return g_heat_haze != 0.0f; }

void InstallScreenEffects() {
  static bool installed = false;
  if (installed) return;
  installed = true;
  Follow("gow2_gfx_bloom", g_bloom, 1.0f);
  Follow("gow2_gfx_depth_of_field", g_depth_of_field, kLowFarBlur);
  Follow("gow2_gfx_motion_blur", g_motion_blur, kLowMotionBlur);
  Follow("gow2_gfx_distortion", g_heat_haze, 1.0f);
  rex::cvar::RegisterChangeCallback("gow2_bloom_strength", [](std::string_view, std::string_view) {
    g_bloom_strength = float(REXCVAR_GET(gow2_bloom_strength));
  });
  g_bloom_strength = float(REXCVAR_GET(gow2_bloom_strength));
  rex::cvar::RegisterChangeCallback("gow2_color_filter", [](std::string_view, std::string_view) {
    g_color_filter = REXCVAR_GET(gow2_color_filter);
  });
  g_color_filter = REXCVAR_GET(gow2_color_filter);
  REXLOG_INFO("SCREENEFFECTS color filter {}, bloom {} x {}, depth of field {}, motion blur {}, heat haze {}", g_color_filter.load(), g_bloom.load(), g_bloom_strength.load(),
              g_depth_of_field.load(), g_motion_blur.load(), g_heat_haze.load());
}

}  // namespace rex::glue

REX_EXTERN(__imp__sub_822D1D58);
REX_EXTERN(__imp__sub_82728F30);
REX_EXTERN(__imp__sub_82729610);
REX_EXTERN(__imp__sub_824EC8E0);
REX_EXTERN(__imp__sub_8235F530);

// Hands the colour filter to the pass with the colours. r5 = shadows, r6 = highlights, r7 = midtones (three floats each,
// the scene's own, so they are put back), f1 = desaturation.
REX_HOOK_RAW(sub_8235F530) {
  using namespace rex::glue;
  if (g_color_filter) {
    __imp__sub_8235F530(ctx, base);
    return;
  }
  const uint32_t values[3] = {ctx.r5.u32, ctx.r6.u32, ctx.r7.u32};
  constexpr float kNeutral[3] = {0.0f, 1.0f, 1.0f};
  uint32_t saved[3][3];
  for (uint32_t i = 0; i < 3; ++i)
    for (uint32_t j = 0; j < 3; ++j) saved[i][j] = guest::LoadU32(base, values[i] + j * 4);
  for (uint32_t i = 0; i < 3; ++i)
    for (uint32_t j = 0; j < 3; ++j) guest::StoreU32(base, values[i] + j * 4, std::bit_cast<uint32_t>(kNeutral[i]));
  ctx.f1.f64 = 0.0;
  __imp__sub_8235F530(ctx, base);
  for (uint32_t i = 0; i < 3; ++i)
    for (uint32_t j = 0; j < 3; ++j) guest::StoreU32(base, values[i] + j * 4, saved[i][j]);
}

// Draws the small picture. r3 = the effect's settings, which the pass with the colours reads afterwards.
REX_HOOK_RAW(sub_822D1D58) {
  using namespace rex::glue;
  const uint32_t settings = ctx.r3.u32;
  const float depth_of_field = g_depth_of_field;
  const std::array<uint32_t, 3> words = {
      guest::LoadU32(base, settings + kMaxNearBlur),
      guest::LoadU32(base, settings + kMaxFarBlur),
      guest::LoadU32(base, settings + kBloomScale),
  };
  const std::array<float, 3> factors = {
      depth_of_field == kLowFarBlur ? kLowNearBlur : depth_of_field,
      depth_of_field,
      g_bloom * g_bloom_strength,
  };
  const auto scaled = g_small_picture_scaled.Scale(settings, words, factors);
  if (scaled[0] != words[0]) guest::StoreU32(base, settings + kMaxNearBlur, scaled[0]);
  if (scaled[1] != words[1]) guest::StoreU32(base, settings + kMaxFarBlur, scaled[1]);
  if (scaled[2] != words[2]) guest::StoreU32(base, settings + kBloomScale, scaled[2]);
  g_small_picture_empty = std::bit_cast<float>(scaled[0]) == 0.0f && std::bit_cast<float>(scaled[1]) == 0.0f &&
                          std::bit_cast<float>(scaled[2]) == 0.0f;
  g_in_small_picture = true;
  __imp__sub_822D1D58(ctx, base);
  g_in_small_picture = false;
}

// Draws a rectangle. The small picture was cleared to zero right before, and zero is what an empty one comes to.
REX_HOOK_RAW(sub_82728F30) {
  if (rex::glue::g_in_small_picture && rex::glue::g_small_picture_empty) return;
  __imp__sub_82728F30(ctx, base);
}

// Blurs the small picture; always follows sub_822D1D58.
REX_HOOK_RAW(sub_82729610) {
  if (rex::glue::g_small_picture_empty) return;
  __imp__sub_82729610(ctx, base);
}

// Draws the motion blur. r3 = its settings; they are put back, or every frame would shorten the trails again.
REX_HOOK_RAW(sub_824EC8E0) {
  using namespace rex::glue;
  const uint32_t settings = ctx.r3.u32;
  const float strength = g_motion_blur;
  // Off can only be chosen while it is on: the switch itself waits for the next start.
  if (strength == 0.0f || strength == 1.0f) {
    __imp__sub_824EC8E0(ctx, base);
    return;
  }
  const uint32_t max_velocity = guest::LoadU32(base, settings + kMaxVelocity);
  const uint32_t amount = guest::LoadU32(base, settings + kMotionBlurAmount);
  ScaleF32(base, settings + kMaxVelocity, strength);
  ScaleF32(base, settings + kMotionBlurAmount, strength);
  __imp__sub_824EC8E0(ctx, base);
  guest::StoreU32(base, settings + kMaxVelocity, max_velocity);
  guest::StoreU32(base, settings + kMotionBlurAmount, amount);
}
