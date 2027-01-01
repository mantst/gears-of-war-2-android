// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// On-screen touch controls: fingers drive a virtual Xbox 360 pad (gow2_touch_model.h) that the SDK
// merges with real pads for guest user 0, drawn as a translucent ImGui overlay. Cvars: gow2_touch,
// gow2_touch_opacity, gow2_touch_look_gain, gow2_touch_aim_toggle, gow2_touch_scale,
// gow2_touch_hide_seconds, gow2_touch_layout (written by the layout screen in Device Options).
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

struct ImDrawList;

namespace rex {
struct RuntimeConfig;
}

namespace rex::ui {
class ImGuiDialog;
class ImGuiDrawer;
}  // namespace rex::ui

namespace rex::glue {

class TouchControls;

namespace touch {
struct ControlView;
struct LookAngles;
}

// Null without a touchscreen when gow2_touch is auto. With gow2_touch off, a phone still gets the button that
// opens Device Options, for a few seconds after a touch; elsewhere off is null.
std::shared_ptr<TouchControls> CreateTouchControls(bool has_touchscreen);

// Whether the buttons and sticks are on, not only the settings button.
bool HasTouchControls(const std::shared_ptr<TouchControls>& touch);

// Wraps config.input_factory: the input system it builds also gets the touch driver.
void AddTouchDriver(rex::RuntimeConfig& config, std::shared_ptr<TouchControls> touch);

std::unique_ptr<rex::ui::ImGuiDialog> CreateTouchOverlay(rex::ui::ImGuiDrawer* drawer,
                                                         std::shared_ptr<TouchControls> touch);

// Uses a layout text (touch::FormatLayout) from now on. UI thread.
void ApplyTouchLayout(const std::string& text);
// How far the drags since the last call turn the camera (touch::TouchModel::TakeLook). Any thread.
touch::LookAngles TakeTouchLook();
// Whether the game's own stick dead zone is off, so that the on-screen stick needs one.
void SetTouchDeadZone(bool needed);
// One on-screen button; k turns the view's pixels into ImGui units.
void DrawTouchButton(ImDrawList* list, const touch::ControlView& view, float k, float alpha);
// The line around the selected button in the layout editor.
void DrawTouchSelection(ImDrawList* list, const touch::ControlView& view, uint32_t colour);

// Back, Start and the two stick clicks (XInput bits) held on real controllers, taken from the
// controller events. Always 0 outside Android.
uint16_t RawMenuButtons();
// Both stick bits once after both sticks were down together, however short; otherwise 0.
uint16_t TakeStickPress();

}  // namespace rex::glue
