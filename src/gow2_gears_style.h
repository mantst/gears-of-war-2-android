// SPDX-License-Identifier: BSD-3-Clause
//
// Pieces in the manner of the game's own titles and menus, for the shader screen and Device options: typewriter
// capitals with a black shadow, wide text, a dark red band that fades out, thin grey lines and a cog.
#pragma once

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <string_view>

#include <imgui.h>

namespace rex::glue::gears_style {

inline ImU32 Fade(ImU32 color, float alpha) {
  return (color & ~IM_COL32_A_MASK) |
         (ImU32(float(color >> IM_COL32_A_SHIFT & 255) * std::clamp(alpha, 0.0f, 1.0f)) << IM_COL32_A_SHIFT);
}

// AddText moves text to whole units, which are several pixels on a phone; this one leaves it where it belongs.
inline void TextAt(ImDrawList* draw, ImFont* font, float size, ImVec2 pos, ImU32 color, const char* text, const char* end) {
  const ImVec2 whole{std::floor(pos.x), std::floor(pos.y)};
  const int first = draw->VtxBuffer.Size;
  draw->AddText(font, size, whole, color, text, end);
  for (int i = first; i < draw->VtxBuffer.Size; ++i) {
    draw->VtxBuffer[i].pos.x += pos.x - whole.x;
    draw->VtxBuffer[i].pos.y += pos.y - whole.y;
  }
}

// One character after the other with room between them, twice for bold, and a shadow.
// `spacing` is the width of a place, in letters.
inline void Typewriter(ImDrawList* draw, ImFont* font, float size, float centre, float y, ImU32 color, const char* text,
                       float spacing = 1.32f) {
  const float step = font->CalcTextSizeA(size, FLT_MAX, 0.0f, "M").x * spacing;
  int count = 0;
  for (const char* c = text; *c; ++c) count += (*c & 0xC0) != 0x80;
  const float left = centre - step * float(count) * 0.5f;
  for (int layer = 0; layer < 2; ++layer) {
    float x = left;
    for (const char* c = text; *c;) {
      const char* end = c + 1;
      while ((*end & 0xC0) == 0x80) ++end;
      const float inset = (step - font->CalcTextSizeA(size, FLT_MAX, 0.0f, c, end).x) * 0.5f;
      const float bold = size * 0.045f, away = size * 0.075f;
      for (int twice = 0; twice < 2; ++twice) {
        const float dx = inset + bold * float(twice);
        if (layer == 0)
          TextAt(draw, font, size, {x + dx + away, y + away}, IM_COL32(0, 0, 0, 255), c, end);
        else
          TextAt(draw, font, size, {x + dx, y}, color, c, end);
      }
      x += step;
      c = end;
    }
  }
}

inline void Cog(ImDrawList* draw, ImVec2 centre, float radius, float turn) {
  constexpr int kTeeth = 8;
  constexpr float kPi = 3.14159265f;
  const ImU32 white = IM_COL32(226, 224, 220, 255);
  const auto at = [&](float angle, float distance) {
    return ImVec2(centre.x + std::cos(angle) * distance, centre.y + std::sin(angle) * distance);
  };
  for (int i = 0; i < kTeeth; ++i) {
    const float a = turn + float(i) * 2.0f * kPi / float(kTeeth);
    draw->AddQuadFilled(at(a - 0.25f, radius * 0.74f), at(a - 0.15f, radius), at(a + 0.15f, radius),
                        at(a + 0.25f, radius * 0.74f), white);
  }
  draw->AddCircle(centre, radius * 0.68f, white, 48, radius * 0.24f);
  draw->AddCircle(centre, radius * 0.47f, IM_COL32(170, 14, 14, 255), 48, radius * 0.10f);
}

// How wide that is at size 1.
inline float TypewriterWidth(ImFont* font, const char* text, float spacing = 1.32f) {
  int count = 0;
  for (const char* c = text; *c; ++c) count += (*c & 0xC0) != 0x80;
  return font->CalcTextSizeA(100.0f, FLT_MAX, 0.0f, "M").x * 0.01f * spacing * float(count);
}

// Makes what was drawn since `first` wider, from `left` on.
inline void Stretch(ImDrawList* draw, int first, float left, float wider) {
  for (int i = first; i < draw->VtxBuffer.Size; ++i)
    draw->VtxBuffer[i].pos.x = left + (draw->VtxBuffer[i].pos.x - left) * wider;
}

// A box whose colour fades out towards its left and right ends, over `left` and `right` units.
// `below` is the colour at the lower edge.
inline void FadedBox(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, ImU32 below, float left, float right) {
  left = std::clamp(left, 0.0f, max.x - min.x);
  right = std::clamp(right, 0.0f, max.x - min.x - left);
  const ImU32 none = Fade(color, 0.0f), none_below = Fade(below, 0.0f);
  const float a = min.x + left, b = max.x - right;
  if (left > 0) draw->AddRectFilledMultiColor(min, {a, max.y}, none, color, below, none_below);
  if (b > a) draw->AddRectFilledMultiColor({a, min.y}, {b, max.y}, color, color, below, below);
  if (right > 0) draw->AddRectFilledMultiColor({b, min.y}, max, color, none, none_below, below);
}
inline void FadedBox(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float left, float right) {
  FadedBox(draw, min, max, color, color, left, right);
}

// The band behind what is selected: dark red, lighter at the top, between two thin grey lines.
inline void Band(ImDrawList* draw, ImVec2 min, ImVec2 max, float left, float right, float strength = 1.0f) {
  const float line = 1.0f;
  FadedBox(draw, min, max, Fade(IM_COL32(152, 16, 15, 255), strength), Fade(IM_COL32(84, 6, 7, 255), strength), left,
           right);
  const ImU32 grey = Fade(IM_COL32(170, 164, 156, 170), strength);
  FadedBox(draw, min, {max.x, min.y + line}, grey, left, right);
  FadedBox(draw, {min.x, max.y - line}, max, grey, left, right);
}

// Between two thin grey lines, for a button that is not the main one.
inline void Lines(ImDrawList* draw, ImVec2 min, ImVec2 max, ImU32 color, float left, float right) {
  FadedBox(draw, min, {max.x, min.y + 1.0f}, color, left, right);
  FadedBox(draw, {min.x, max.y - 1.0f}, max, color, left, right);
}

}  // namespace rex::glue::gears_style
