// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// How the on-screen controls look: the Xbox 360 pad's shapes and colours, see-through. Only ImGui and
// the touch model, so the picture can be drawn on any host.
#pragma once

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>

#include <imgui.h>

#include "gow2_touch_model.h"

namespace rex::glue::touch_draw {

constexpr float kIdleFillAlpha = 0.18f;
constexpr float kPressedFillAlpha = 0.45f;
constexpr float kFaceIdleFillAlpha = 0.45f;
constexpr float kFacePressedFillAlpha = 0.85f;
constexpr float kOutlineAlpha = 0.70f;
constexpr float kLabelAlpha = 0.90f;
constexpr float kStickCap = 0.58f;
constexpr float kStickDotPlace = 0.40f;
constexpr float kStickDot = 0.05f;
constexpr float kShortLabelSize = 0.70f;
constexpr float kLongLabelSize = 0.42f;
constexpr float kBarLabelSize = 0.62f;  // START and BACK
constexpr float kMinOutline = 1.5f;
constexpr float kOutlineRatio = 0.06f;
constexpr int kGearTeeth = 8;
constexpr float kGearHubRadius = 0.30f;
constexpr float kGearToothInner = 0.38f;
constexpr float kGearToothOuter = 0.62f;
constexpr float kGearToothWidth = 0.16f;
constexpr float kSightRing = 0.32f;
constexpr float kSightTickInner = 0.20f;
constexpr float kSightTickOuter = 0.52f;
constexpr float kSightDot = 0.06f;
constexpr float kSightWidth = 0.05f;
constexpr float kTwoPi = 6.28318530718f;

struct Colour {
  int r = 255, g = 255, b = 255;
};

inline ImU32 Tint(Colour c, float alpha) {
  return IM_COL32(c.r, c.g, c.b, std::clamp(static_cast<int>(alpha * 255.0f + 0.5f), 0, 255));
}

inline ImU32 White(float alpha) { return Tint({}, alpha); }

inline bool IsFace(touch::ControlId id) { return id >= touch::ControlId::kA && id <= touch::ControlId::kY; }

inline Colour ColourOf(touch::ControlId id) {
  switch (id) {
    case touch::ControlId::kA: return {76, 175, 60};
    case touch::ControlId::kB: return {214, 58, 40};
    case touch::ControlId::kX: return {44, 98, 214};
    case touch::ControlId::kY: return {236, 178, 24};
    default: return {};
  }
}

// The menu's bold font once it is loaded; ImGui's own is a small pixel font.
inline ImFont* g_label_font = nullptr;

// Letters and signs stay readable on a bright wall when the buttons are set to be faint.
inline float MarkAlpha(float alpha) { return std::min(1.0f, alpha * 1.7f) * kLabelAlpha; }

inline void DrawLabel(ImDrawList* list, ImVec2 centre, float size, const char* text, float alpha) {
  ImFont* font = g_label_font ? g_label_font : ImGui::GetFont();
  const ImVec2 extent = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text);
  const ImVec2 pos(centre.x - extent.x * 0.5f, centre.y - extent.y * 0.5f);
  list->AddText(font, size, pos, White(MarkAlpha(alpha)), text);
}

// The outline of a control, grown by extra on every side.
inline void DrawOutline(ImDrawList* list, const touch::ControlView& view, float k, float extra, ImU32 colour,
                        float thickness) {
  const float radius = view.radius * k;
  const touch::ControlShape shape = touch::ShapeOf(view.id);
  const ImVec2 half(shape.half_width * radius + extra, shape.half_height * radius + extra);
  list->AddRect(ImVec2(view.x * k - half.x, view.y * k - half.y), ImVec2(view.x * k + half.x, view.y * k + half.y),
                colour, shape.rounding * radius + extra, 0, thickness);
}

inline void DrawBody(ImDrawList* list, const touch::ControlView& view, float k, float alpha) {
  const float radius = view.radius * k;
  const touch::ControlShape shape = touch::ShapeOf(view.id);
  const ImVec2 half(shape.half_width * radius, shape.half_height * radius);
  const Colour colour = ColourOf(view.id);
  const float fill = IsFace(view.id) ? (view.pressed ? kFacePressedFillAlpha : kFaceIdleFillAlpha)
                                     : (view.pressed ? kPressedFillAlpha : kIdleFillAlpha);
  list->AddRectFilled(ImVec2(view.x * k - half.x, view.y * k - half.y),
                      ImVec2(view.x * k + half.x, view.y * k + half.y), Tint(colour, alpha * fill),
                      shape.rounding * radius);
  DrawOutline(list, view, k, 0.0f, Tint(colour, alpha * kOutlineAlpha), std::max(kMinOutline, radius * kOutlineRatio));
}

inline void DrawGear(ImDrawList* list, ImVec2 centre, float radius, float alpha) {
  const ImU32 colour = White(MarkAlpha(alpha));
  const float width = std::max(kMinOutline, radius * kGearToothWidth);
  list->AddCircle(centre, radius * kGearHubRadius, colour, 0, width);
  for (int i = 0; i < kGearTeeth; ++i) {
    const float angle = kTwoPi * static_cast<float>(i) / static_cast<float>(kGearTeeth);
    const ImVec2 dir(std::cos(angle), std::sin(angle));
    list->AddLine(ImVec2(centre.x + dir.x * radius * kGearToothInner,
                         centre.y + dir.y * radius * kGearToothInner),
                  ImVec2(centre.x + dir.x * radius * kGearToothOuter,
                         centre.y + dir.y * radius * kGearToothOuter),
                  colour, width);
  }
}

// A gunsight: a ring with four ticks across it and a dot in the middle.
inline void DrawSight(ImDrawList* list, ImVec2 centre, float radius, float alpha) {
  const ImU32 colour = White(MarkAlpha(alpha));
  const float width = std::max(kMinOutline, radius * kSightWidth);
  list->AddCircle(centre, radius * kSightRing, colour, 0, width);
  list->AddCircleFilled(centre, std::max(kMinOutline, radius * kSightDot), colour);
  for (const ImVec2 dir : {ImVec2(1, 0), ImVec2(-1, 0), ImVec2(0, 1), ImVec2(0, -1)}) {
    list->AddLine(ImVec2(centre.x + dir.x * radius * kSightTickInner, centre.y + dir.y * radius * kSightTickInner),
                  ImVec2(centre.x + dir.x * radius * kSightTickOuter, centre.y + dir.y * radius * kSightTickOuter),
                  colour, width);
  }
}

// An arrow that points away from the middle of the D-pad.
inline void DrawArrow(ImDrawList* list, ImVec2 centre, float radius, ImVec2 dir, float alpha) {
  const ImVec2 side(-dir.y * radius * 0.45f, dir.x * radius * 0.45f);
  const ImVec2 back(centre.x - dir.x * radius * 0.28f, centre.y - dir.y * radius * 0.28f);
  list->AddTriangleFilled(ImVec2(centre.x + dir.x * radius * 0.45f, centre.y + dir.y * radius * 0.45f),
                          ImVec2(back.x + side.x, back.y + side.y), ImVec2(back.x - side.x, back.y - side.y),
                          White(MarkAlpha(alpha)));
}

// The part under the thumb, with the pad's four dots.
inline void DrawStickCap(ImDrawList* list, ImVec2 centre, float radius, float fill, float alpha) {
  list->AddCircleFilled(centre, radius * kStickCap, White(alpha * fill));
  list->AddCircle(centre, radius * kStickCap, White(alpha * kOutlineAlpha), 0,
                  std::max(kMinOutline, radius * kOutlineRatio * 0.6f));
  for (const ImVec2 dir : {ImVec2(1, 0), ImVec2(-1, 0), ImVec2(0, 1), ImVec2(0, -1)})
    list->AddCircleFilled(ImVec2(centre.x + dir.x * radius * kStickDotPlace, centre.y + dir.y * radius * kStickDotPlace),
                          std::max(kMinOutline, radius * kStickDot), White(MarkAlpha(alpha)));
}

inline void DrawButton(ImDrawList* list, const touch::ControlView& view, float k, float alpha) {
  const ImVec2 centre(view.x * k, view.y * k);
  const float radius = view.radius * k;
  DrawBody(list, view, k, alpha);
  switch (view.id) {
    case touch::ControlId::kSettings: DrawGear(list, centre, radius, alpha); break;
    case touch::ControlId::kAimFire: DrawSight(list, centre, radius, alpha); break;
    case touch::ControlId::kDpadUp: DrawArrow(list, centre, radius, ImVec2(0, -1), alpha); break;
    case touch::ControlId::kDpadDown: DrawArrow(list, centre, radius, ImVec2(0, 1), alpha); break;
    case touch::ControlId::kDpadLeft: DrawArrow(list, centre, radius, ImVec2(-1, 0), alpha); break;
    case touch::ControlId::kDpadRight: DrawArrow(list, centre, radius, ImVec2(1, 0), alpha); break;
    case touch::ControlId::kStart:
    case touch::ControlId::kBack: DrawLabel(list, centre, radius * kBarLabelSize, view.label, alpha); break;
    case touch::ControlId::kMove: DrawStickCap(list, centre, radius, kIdleFillAlpha, alpha); break;
    default:
      DrawLabel(list, centre, radius * (std::strlen(view.label) <= 2 ? kShortLabelSize : kLongLabelSize), view.label,
                alpha);
  }
}

inline void DrawStick(ImDrawList* list, const touch::StickView& stick, float k, float alpha) {
  const touch::ControlView rest{.id = touch::ControlId::kMove, .x = stick.base_x, .y = stick.base_y,
                                .radius = stick.radius, .label = "", .pressed = false};
  if (!stick.active) {
    if (stick.visible) DrawButton(list, rest, k, alpha);
    return;
  }
  DrawBody(list, rest, k, alpha);
  DrawStickCap(list, ImVec2(stick.knob_x * k, stick.knob_y * k), stick.radius * k, kPressedFillAlpha, alpha);
}

}  // namespace rex::glue::touch_draw
