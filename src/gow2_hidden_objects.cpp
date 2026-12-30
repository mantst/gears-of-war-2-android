// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Leaves out objects behind walls. The engine has its own system for that, but the game ships with it switched off, and
// asking its questions hangs the renderer. The answer comes from a shrunken depth picture of a frame shortly before
// (rex/graphics/depth_probe.h), shifted to the camera of the new one (gow2_hidden_objects.h).
#include "gow2_hidden_objects.h"

#include <bit>
#include <cmath>
#include <cstdint>
#include <iterator>

#include <rex/cvar.h>
#include <rex/graphics/depth_probe.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_guest.h"

#if defined(__ANDROID__)
#define GOW2_HIDE_OCCLUDED_DEFAULT true
#else
#define GOW2_HIDE_OCCLUDED_DEFAULT false
#endif
REXCVAR_DEFINE_BOOL(gow2_hide_occluded, GOW2_HIDE_OCCLUDED_DEFAULT, "Display",
                    "Leave out objects that are hidden behind walls. Set it to false if objects are missing (Vulkan only)");

namespace rex::glue::hidden_objects {
namespace {

// Of the engine's view: camera position (x, y, z, w; w is 0 without perspective), width and height in pixels.
constexpr uint32_t kViewOrigin = 720;
constexpr uint32_t kViewSize = 48;
constexpr uint64_t kCameras = 16;

float LoadF32(const uint8_t* base, uint32_t address) { return std::bit_cast<float>(guest::LoadU32(base, address)); }

struct Camera {
  Matrix matrix;
  float origin[3];
  bool valid = false;
};
// Only the render thread runs the visibility loop.
struct State {
  uint32_t view = 0;  // being looped over
  uint32_t matrix_offset = 0;
  uint32_t searches = 0;
  Camera cameras[kCameras];  // by their number
  Camera camera;
  uint64_t age = 0, number = 0;
  Shifter shifter;
  Motion motion;
  bool usable = false;
  DepthLine line;  // of this view
  DepthTiles tiles;
  rex::graphics::depth_probe::Picture picture;
} g_state;

void LoadMatrix(const uint8_t* base, uint32_t address, Matrix& matrix) {
  for (uint32_t i = 0; i < 16; ++i) matrix.m[i / 4][i % 4] = LoadF32(base, address + i * 4);
}

// First object of a view: find its camera and take the newest depth picture.
void Begin(const uint8_t* base, uint32_t view) {
  State& s = g_state;
  s.view = view;
  Camera camera;
  for (uint32_t i = 0; i < 3; ++i) camera.origin[i] = LoadF32(base, view + kViewOrigin + i * 4);
  if (LoadF32(base, view + kViewOrigin + 12) > 0.0f) {
    if (!s.matrix_offset && s.searches < 2000) {
      ++s.searches;
      for (uint32_t offset = 64; offset <= 1400 && !s.matrix_offset; offset += 16) {
        LoadMatrix(base, view + offset, camera.matrix);
        if (IsWorldToClip(camera.matrix, camera.origin)) s.matrix_offset = offset;
      }
      if (s.matrix_offset) REXLOG_INFO("HIDDEN camera matrix found at view + {}", s.matrix_offset);
      if (s.searches == 2000 && !s.matrix_offset) REXLOG_WARN("HIDDEN no camera matrix found");
    }
    if (s.matrix_offset) {
      LoadMatrix(base, view + s.matrix_offset, camera.matrix);
      camera.valid = IsWorldToClip(camera.matrix, camera.origin);
    }
  }
  s.usable = false;
  s.tiles = {};
  if (!camera.valid) return;
  const float width = LoadF32(base, view + kViewSize), height = LoadF32(base, view + kViewSize + 4);
  if (!(width >= 320.0f && width <= 4096.0f && height >= 180.0f && height <= 4096.0f)) return;
  namespace probe = rex::graphics::depth_probe;
  probe::SetWantedView(uint32_t(width), uint32_t(height));
  const uint64_t number = probe::AddCamera(&camera.matrix.m[0][0]);
  s.cameras[number % kCameras] = camera;
  s.number = number;
  s.camera = camera;
  if (!probe::Latest(s.picture)) return;
  const auto& picture = s.picture;
  if (!picture.camera || picture.camera > number || number - picture.camera >= kCameras) return;
  if (std::fabs(float(picture.tiles_x) * kTile - width) > 32.0f) return;
  s.age = number - picture.camera;
  const Camera& then = s.cameras[picture.camera % kCameras];
  float d2 = 0;
  for (int i = 0; i < 3; ++i) d2 += (camera.origin[i] - then.origin[i]) * (camera.origin[i] - then.origin[i]);
  if (!then.valid || s.age > 10 || !(d2 < 1000.0f * 1000.0f)) return;
  s.usable = true;
  s.line = MakeDepthLine(camera.matrix, camera.origin);
  const DepthTiles old = {picture.farthest.data(), int(picture.tiles_x), int(picture.tiles_y), width, height};
  s.tiles = s.shifter.Shift(old, then.matrix, then.origin, MakeDepthLine(then.matrix, then.origin), camera.matrix, s.line);
}

bool Test(const uint8_t* base, uint32_t object) {
  State& s = g_state;
  float box[6];
  for (uint32_t i = 0; i < 6; ++i) box[i] = LoadF32(base, object + 16 + i * 4);
  // Everything that moves is followed also while there is no picture.
  const float allowance = s.motion.Allowance(object, box, uint32_t(s.number), float(s.age + 2));
  return s.usable && allowance >= 0.0f && Hidden(s.camera.matrix, s.line, s.tiles, box, box + 3, allowance);
}

}  // namespace
}  // namespace rex::glue::hidden_objects

// The visibility loop of one view.
REX_EXTERN(__imp__sub_8272DF48);
REX_HOOK_RAW(sub_8272DF48) {
  __imp__sub_8272DF48(ctx, base);
  rex::glue::hidden_objects::g_state.view = 0;
}

// "Is this object hidden?": r3 view state, r4 object, r5 view, r7 where "surely in sight" goes. Returns 1 when hidden.
REX_EXTERN(__imp__sub_8272A860);
REX_HOOK_RAW(sub_8272A860) {
  using namespace rex::glue;
  const uint32_t object = ctx.r4.u32, view = ctx.r5.u32, surely = ctx.r7.u32;
  __imp__sub_8272A860(ctx, base);
  if (!REXCVAR_GET(gow2_hide_occluded)) return;
  if (hidden_objects::g_state.view != view) hidden_objects::Begin(base, view);
  if (!hidden_objects::Test(base, object)) return;
  guest::StoreU32(base, surely, 0);
  ctx.r3.u64 = 1;
}
