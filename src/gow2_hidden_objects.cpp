// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Leaves out objects behind walls. The engine has its own system for that, but the game ships with it switched off, and
// asking its questions hangs the renderer. The answer comes from a shrunken depth picture of a frame shortly before
// (rex/graphics/depth_probe.h), shifted to the camera of the new one (gow2_hidden_objects.h).
#include "gow2_hidden_objects.h"

#include <algorithm>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>

#include <rex/cvar.h>
#include <rex/graphics/depth_probe.h>
#include <rex/hook.h>
#include <rex/logging.h>
#include <rex/ppc.h>

#include "gow2_guest.h"
#include "gow2_shadow_casters.h"

#if defined(__ANDROID__)
#define GOW2_HIDE_OCCLUDED_DEFAULT true
#else
#define GOW2_HIDE_OCCLUDED_DEFAULT false
#endif
REXCVAR_DEFINE_BOOL(gow2_hide_occluded, GOW2_HIDE_OCCLUDED_DEFAULT, "Display",
                    "Leave out objects that are hidden behind walls. Set it to false if objects are missing (Vulkan only)");
REXCVAR_DEFINE_BOOL(gow2_hidden_check, false, "debug",
                    "With gow2_frame_log: compare every left out object with the next pictures (HIDDENTRUTH lines). Costs time");

namespace rex::glue::hidden_objects {
namespace {

// Of the engine's view: camera position (x, y, z, w; w is 0 without perspective), width and height in pixels.
constexpr uint32_t kViewOrigin = 720;
constexpr uint32_t kViewSize = 48;
constexpr uint64_t kCameras = 16;
// Class (first word of what the second word points to) of the objects that are smoke, dust and other effects: large boxes that change all the time, but they are
// not in the depth picture and hide nothing.
constexpr uint32_t kEffect = 0x82168D10;
// People, creatures and other things with a skeleton.
constexpr uint32_t kFigure = 0x8212E9E0;

float LoadF32(const uint8_t* base, uint32_t address) { return std::bit_cast<float>(guest::LoadU32(base, address)); }

struct Camera {
  Matrix matrix;
  float origin[3];
  bool valid = false;
};
// Only our own shadows need the list of casters. Shadows are fixed from the start of the game on.
bool WantCasters() {
  static const bool wanted = rex::cvar::Query<std::string>("gow2_gfx_dynamic_shadows") != "off";
  return wanted;
}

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
  Movers movers;
  Loosener loosener;
  Casters casters;
  // For the log (gow2_frame_log).
  bool counting = false, checking = false;
  uint32_t views = 0, usable_views = 0, tested = 0, hidden = 0, movers_seen = 0;
  uint64_t tiles_known = 0, tiles_lost = 0, begin_ns = 0;
  uint32_t full_lists = 0;
  Truth truth;
  uint64_t checked = 0;  // serial of the picture that truth has seen
  std::chrono::steady_clock::time_point logged{};
  bool usable = false;
  DepthLine line;  // of this view
  DepthTiles tiles;
  rex::graphics::depth_probe::Picture picture;
} g_state;

void LoadMatrix(const uint8_t* base, uint32_t address, Matrix& matrix) {
  for (uint32_t i = 0; i < 16; ++i) matrix.m[i / 4][i % 4] = LoadF32(base, address + i * 4);
}

void LogCounts() {
  State& s = g_state;
  ++s.views;
  const auto now = std::chrono::steady_clock::now();
  if (now - s.logged < std::chrono::seconds(5)) return;
  if (s.counting && s.views) {
    REXLOG_INFO("HIDDENCOUNT per view: tested {} hidden {} moving {} | picture used in {} of {} views, tiles lost {:.1f} %",
                s.tested / s.views, s.hidden / s.views, s.usable_views ? s.movers_seen / s.usable_views : 0,
                s.usable_views, s.views, s.tiles_known ? 100.0 * double(s.tiles_lost) / double(s.tiles_known) : 0.0);
    const Truth::Counts& t = s.truth.counts;
    const double pictures = t.pictures ? double(t.pictures) : 1.0;
    if (s.checking) REXLOG_INFO(
        "HIDDENTRUTH {} pictures: left out {:.0f} per picture, wrong for certain {:.2f} (camera still {:.2f}, {:.1f} tiles), "
        "at most {:.2f}, longest {} | kinds {:08X}:{} {:08X}:{} {:08X}:{} {:08X}:{} | full lists {}, preparing {:.2f} ms",
        t.pictures, t.left_out / pictures, t.likely / pictures, t.likely_still / pictures, double(t.tiles) / pictures,
        t.maybe / pictures, t.longest, t.kinds[0].kind, t.kinds[0].count, t.kinds[1].kind, t.kinds[1].count,
        t.kinds[2].kind, t.kinds[2].count, t.kinds[3].kind, t.kinds[3].count, s.full_lists,
        double(s.begin_ns) / 1e6 / s.views);
  }
  s.counting = rex::cvar::Query<bool>("gow2_frame_log");
  s.checking = s.counting && REXCVAR_GET(gow2_hidden_check);
  s.logged = now;
  s.views = s.usable_views = s.tested = s.hidden = s.movers_seen = 0;
  s.tiles_known = s.tiles_lost = s.begin_ns = 0;
  s.full_lists = 0;
  s.truth.counts = {};
}

// Compares what was left out in the view of a new picture with that picture.
void CheckTruth(uint32_t width, uint32_t height) {
  State& s = g_state;
  const auto& picture = s.picture;
  if (!s.checking || picture.serial == s.checked) return;
  s.checked = picture.serial;
  const Camera& then = s.cameras[picture.camera % kCameras];
  if (!then.valid) return;
  const Camera& before = s.cameras[(picture.camera - 1) % kCameras];
  float change = 0;
  for (int i = 0; i < 16; ++i)
    change = std::max(change, std::fabs(then.matrix.m[i / 4][i % 4] - before.matrix.m[i / 4][i % 4]) * (i < 12 ? 100.0f : 1.0f));
  s.truth.Check(uint32_t(picture.camera), then.matrix, MakeDepthLine(then.matrix, then.origin),
                {picture.farthest.data(), int(picture.tiles_x), int(picture.tiles_y), float(width), float(height)},
                before.valid && change < 0.5f);
}

// First object of a view: find its camera and take the newest depth picture.
void Prepare(const uint8_t* base, uint32_t view) {
  State& s = g_state;
  s.view = view;
  s.number = 0;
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
  g_drawn_view = 0;
  if (!camera.valid) return;
  const float width = LoadF32(base, view + kViewSize), height = LoadF32(base, view + kViewSize + 4);
  if (!(width >= 320.0f && width <= 4096.0f && height >= 180.0f && height <= 4096.0f)) return;
  namespace probe = rex::graphics::depth_probe;
  probe::SetWantedView(uint32_t(width), uint32_t(height));
  const uint64_t number = probe::AddCamera(&camera.matrix.m[0][0]);
  s.cameras[number % kCameras] = camera;
  s.number = number;
  s.casters.Start(uint32_t(number), camera.origin);
  // Two views before anything is drawn (split screen): the draws cannot be told apart.
  g_drawn_view = g_view_was_drawn ? uint32_t(number) : 0;
  g_view_was_drawn = false;
  s.camera = camera;
  if (!probe::Latest(s.picture)) return;
  const auto& picture = s.picture;
  if (!picture.camera || picture.camera > number || number - picture.camera >= kCameras) return;
  if (std::fabs(float(picture.tiles_x) * kTile - width) > 32.0f) return;
  CheckTruth(uint32_t(width), uint32_t(height));
  if (s.movers.Full(uint32_t(picture.camera))) {
    ++s.full_lists;
    return;
  }
  s.age = number - picture.camera;
  const Camera& then = s.cameras[picture.camera % kCameras];
  float d2 = 0;
  for (int i = 0; i < 3; ++i) d2 += (camera.origin[i] - then.origin[i]) * (camera.origin[i] - then.origin[i]);
  if (!then.valid || s.age > 10 || !(d2 < 1000.0f * 1000.0f)) return;
  s.usable = true;
  s.line = MakeDepthLine(camera.matrix, camera.origin);
  const DepthLine then_line = MakeDepthLine(then.matrix, then.origin);
  const auto& movers = s.movers.At(uint32_t(picture.camera));
  s.loosener.Start(picture.farthest.data(), int(picture.tiles_x), int(picture.tiles_y));
  for (const Movers::Box& box : movers)
    s.loosener.Loosen(then.matrix, then_line, width, height, box.centre, box.extent, box.Moved(float(s.age + 1)));
  const DepthTiles old = {s.loosener.Result(), int(picture.tiles_x), int(picture.tiles_y), width, height};
  if (s.counting) {
    ++s.usable_views;
    s.movers_seen += uint32_t(movers.size());
    for (size_t i = 0; i < picture.farthest.size(); ++i) {
      s.tiles_known += picture.farthest[i] > 0.0f;
      s.tiles_lost += picture.farthest[i] > 0.0f && !(old.farthest[i] > 0.0f);
    }
  }
  s.tiles = s.shifter.Shift(old, then.matrix, then.origin, then_line, camera.matrix, s.line);
}

void Begin(const uint8_t* base, uint32_t view) {
  LogCounts();
  const auto start = std::chrono::steady_clock::now();
  Prepare(base, view);
  g_state.begin_ns += uint64_t(std::chrono::nanoseconds(std::chrono::steady_clock::now() - start).count());
}

bool Test(const uint8_t* base, uint32_t object, bool allow_hide) {
  State& s = g_state;
  if (!s.number) return false;
  float box[6];
  for (uint32_t i = 0; i < 6; ++i) box[i] = LoadF32(base, object + 16 + i * 4);
  // Everything that moves is followed also while there is no picture.
  const uint32_t proxy = guest::LoadU32(base, object + 4);
  const uint32_t kind = proxy ? guest::LoadU32(base, proxy) : 0;
  const float allowance = s.motion.Follow(object, proxy, kind == kFigure, box, uint32_t(s.number), float(s.age + 2),
                                          kind == kEffect ? nullptr : &s.movers);
  const bool hidden =
      allow_hide && s.usable && allowance >= 0.0f && Hidden(s.camera.matrix, s.line, s.tiles, box, box + 3, allowance);
  if (!hidden && kind != kEffect && WantCasters()) {
    const float step = allowance >= 0.0f ? allowance / float(s.age + 2) : 0.0f;
    s.casters.Note(object, proxy, kind == kFigure, box, step);
  }
  ++s.tested;
  s.hidden += hidden;
  if (hidden && s.checking) s.truth.LeftOut(uint32_t(s.number), object, kind, box);
  return hidden;
}

void FinishView() {
  State& s = g_state;
  if (s.number && WantCasters()) {
    const auto chosen = s.casters.Finish();
    rex::graphics::depth_probe::Caster out[rex::graphics::depth_probe::kMaxCasters];
    const uint32_t count = std::min(uint32_t(chosen.size()), rex::graphics::depth_probe::kMaxCasters);
    for (uint32_t i = 0; i < count; ++i) {
      for (int j = 0; j < 3; ++j) {
        out[i].centre[j] = chosen[i].centre[j];
        out[i].extent[j] = chosen[i].extent[j];
      }
      out[i].weight = chosen[i].weight;
    }
    rex::graphics::depth_probe::SetCasters(s.number, out, count);
  }
  s.view = 0;
  s.number = 0;
}

}  // namespace
}  // namespace rex::glue::hidden_objects

// The visibility loop of one view.
REX_EXTERN(__imp__sub_8272DF48);
REX_HOOK_RAW(sub_8272DF48) {
  __imp__sub_8272DF48(ctx, base);
  rex::glue::hidden_objects::FinishView();
}

// "Is this object hidden?": r3 view state, r4 object, r5 view, r7 where "surely in sight" goes. Returns 1 when hidden.
REX_EXTERN(__imp__sub_8272A860);
REX_HOOK_RAW(sub_8272A860) {
  using namespace rex::glue;
  const uint32_t object = ctx.r4.u32, view = ctx.r5.u32, surely = ctx.r7.u32;
  __imp__sub_8272A860(ctx, base);
  const bool hide = REXCVAR_GET(gow2_hide_occluded);
  if (!hide && !hidden_objects::HostAmbientOcclusion()) return;
  if (hidden_objects::g_state.view != view) hidden_objects::Begin(base, view);
  if (!hidden_objects::Test(base, object, hide) || !hide) return;
  guest::StoreU32(base, surely, 0);
  ctx.r3.u64 = 1;
}
