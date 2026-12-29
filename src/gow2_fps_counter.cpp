// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors

#include "gow2_fps_counter.h"
#include "gow2_android_devices.h"
#include "gow2_frame_stats.h"

#include <cfloat>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <optional>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/presenter.h>

REXCVAR_DEFINE_BOOL(gow2_show_fps, false, "UI", "Show the game's frame rate in a corner");

namespace rex::glue {

namespace {

constexpr float kInset = 0.015f;
#if REX_PLATFORM_ANDROID
constexpr float kTextHeight = 0.034f;
#else
constexpr float kTextHeight = 0.022f;
#endif
constexpr ImU32 kTextColour = IM_COL32(255, 255, 255, 255);
constexpr ImU32 kShadowColour = IM_COL32(0, 0, 0, 255);

float TextLeft(const ImGuiIO& io, float text_width) {
#if REX_PLATFORM_ANDROID
  // Between the touch controls' Start button and the gear.
  (void)text_width;
  return io.DisplaySize.x * 0.57f;
#else
  (void)text_width;
  return io.DisplaySize.x * kInset;
#endif
}

#if REX_PLATFORM_ANDROID
// Asked every few seconds: the battery reports about that often, and the question is a call to Android.
float PhoneTemperature() {
  using Clock = std::chrono::steady_clock;
  static Clock::time_point next{};
  static float celsius = 0.f;
  const auto now = Clock::now();
  if (now >= next) {
    next = now + std::chrono::seconds(5);
    celsius = BatteryTemperature();
  }
  return celsius;
}
#endif

void DrawReading(const ImGuiIO& io, const FrameReading& reading) {
  char text[64];
  const int length = std::snprintf(text, sizeof(text), "%.0f fps  %.1f ms", reading.fps, reading.frame_ms);
#if REX_PLATFORM_ANDROID
  const float celsius = PhoneTemperature();
  if (celsius > 0.f && length > 0 && length < int(sizeof(text)))
    std::snprintf(text + length, sizeof(text) - size_t(length), "  %.0f\xC2\xB0""C", celsius);
#else
  (void)length;
#endif
  const float scale = static_cast<float>(rex::cvar::Query<int32_t>("gow2_menu_scale")) / 100.f;
  ImFont* font = ImGui::GetFont();
  const float size = io.DisplaySize.y * kTextHeight * scale;
  const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
  const ImVec2 pos(TextLeft(io, extent.x), io.DisplaySize.y * kInset * scale);
  ImDrawList* list = ImGui::GetForegroundDrawList();
  list->AddText(font, size, ImVec2(pos.x + 1.0f, pos.y + 1.0f), kShadowColour, text);
  list->AddText(font, size, pos, kTextColour, text);
}

// Pictures handed to the screen, not the input steps gow2_frame_stats counts: a video runs those far
// more often than it shows a new picture. Nothing for two seconds without one (menus, loading).
std::optional<FrameReading> PictureReading() {
  using Clock = std::chrono::steady_clock;
  static Clock::time_point start = Clock::now();
  static Clock::time_point last_new = start;
  static uint64_t start_count = rex::ui::GuestPictureCount();
  static uint64_t last_count = start_count;
  static std::optional<FrameReading> latest;
  const auto now = Clock::now();
  const uint64_t count = rex::ui::GuestPictureCount();
  if (count == last_count) {
    if (now - last_new > std::chrono::seconds(2)) latest.reset();
    return latest;
  }
  if (now - last_new > std::chrono::seconds(2)) {
    // After a pause the first picture only starts the clock.
    start = now;
    start_count = count;
  }
  last_new = now;
  last_count = count;
  const double seconds = std::chrono::duration<double>(now - start).count();
  if (seconds >= 1.0) {
    const double pictures = static_cast<double>(count - start_count);
    latest = FrameReading{pictures / seconds, seconds * 1000.0 / pictures};
    start = now;
    start_count = count;
  }
  return latest;
}

// The game has already faded its loading screen out when the port waits for a new scene's shaders.
void DrawLoading(const ImGuiIO& io) {
  static constexpr const char* kSteps[] = {"Loading", "Loading.", "Loading..", "Loading..."};
  const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
  ImFont* font = ImGui::GetFont();
  const float size = io.DisplaySize.y * 0.05f;
  // Placed by the longest text, so it stands still while the dots change.
  const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, kSteps[3]);
  const ImVec2 pos((io.DisplaySize.x - extent.x) * 0.5f, io.DisplaySize.y * 0.86f);
  ImDrawList* list = ImGui::GetForegroundDrawList();
  const char* text = kSteps[(ms / 400) % 4];
  list->AddText(font, size, ImVec2(pos.x + 1.0f, pos.y + 1.0f), kShadowColour, text);
  list->AddText(font, size, pos, kTextColour, text);
}

class FpsCounter final : public rex::ui::ImGuiDialog {
 public:
  explicit FpsCounter(rex::ui::ImGuiDrawer* drawer) : ImGuiDialog(drawer) {}

#if REX_PLATFORM_ANDROID
  // Redrawn with each guest frame, like the touch controls.
  bool WantsContinuousPaint() const override { return false; }
#endif

 protected:
  void OnDraw(ImGuiIO& io) override {
    // The launcher draws before the runtime exists.
    if (!rex::Runtime::instance() || io.DisplaySize.y <= 0) return;
    if (rex::ui::LoadingHeld()) DrawLoading(io);
    if (!REXCVAR_GET(gow2_show_fps)) return;
    const auto reading = PictureReading();
    if (reading) DrawReading(io, *reading);
  }
};

}  // namespace

std::unique_ptr<rex::ui::ImGuiDialog> CreateFpsCounter(rex::ui::ImGuiDrawer* drawer) {
  if (!drawer) return nullptr;
  return std::make_unique<FpsCounter>(drawer);
}

}  // namespace rex::glue
