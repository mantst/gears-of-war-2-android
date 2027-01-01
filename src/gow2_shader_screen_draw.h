// SPDX-License-Identifier: BSD-3-Clause
//
// The picture shown while the shaders are prepared at the start, in the manner of the game's own titles and menus:
// typewriter capitals with a black shadow, wide text, a dark red band that fades out, and a turning cog.
#pragma once

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <string>
#include <string_view>

#include <imgui.h>

#include "gow2_gears_style.h"

namespace rex::glue::shader_screen {

struct Words {
  const char* title;  // capitals
  const char* line;
};

using gears_style::Cog;
using gears_style::Fade;
using gears_style::Typewriter;

// Text a quarter wider than the font has it, and bold.
inline void Wide(ImDrawList* draw, ImFont* font, float size, float centre, float y, ImU32 color, const char* text) {
  constexpr float kWider = 1.24f;
  const float width = font->CalcTextSizeA(size, FLT_MAX, 0.0f, text).x;
  const int first = draw->VtxBuffer.Size;
  draw->AddText(font, size, {0, y}, color, text);
  draw->AddText(font, size, {size * 0.035f, y}, color, text);
  for (int i = first; i < draw->VtxBuffer.Size; ++i)
    draw->VtxBuffer[i].pos.x = centre + (draw->VtxBuffer[i].pos.x - width * 0.5f) * kWider;
}

// `fraction` from 0 to 1, `seconds` turns the cog. Sizes follow the smaller side of the screen, so it also fits 4:3.
inline void Draw(ImDrawList* draw, ImVec2 screen, ImFont* mono, ImFont* text, float fraction, float seconds,
                 const Words& words) {
  if (!text) text = ImGui::GetFont();
  if (!mono) mono = text;
  fraction = std::clamp(fraction, 0.0f, 1.0f);
  const float unit = std::min(screen.y / 1080.0f, screen.x / 1440.0f);
  const float centre = screen.x * 0.5f, middle = screen.y * 0.5f;
  const ImU32 white = IM_COL32(236, 234, 230, 255);
  draw->AddRectFilled({-8, -8}, {screen.x + 8, screen.y + 8}, IM_COL32(0, 0, 0, 255));

  Cog(draw, {centre, middle - 235 * unit}, 62 * unit, seconds * 1.2f);
  Typewriter(draw, mono, 58 * unit, centre, middle - 128 * unit, white, words.title);

  // The band: dark red, fading out to both sides.
  const float half = 560 * unit, top = middle - 26 * unit, bottom = middle + 26 * unit;
  const auto band = [&](float x0, float x1, float y0, float y1, ImU32 left, ImU32 right) {
    draw->AddRectFilledMultiColor({x0, y0}, {x1, y1}, left, right, right, left);
  };
  const float edge = 170 * unit;
  const auto faded = [&](float x0, float x1, float y0, float y1, ImU32 color) {
    // In three pieces: rising, full, falling. x1 may end anywhere.
    const float a = centre - half, b = a + edge, c = centre + half - edge, d = centre + half;
    const auto alpha = [&](float x) { return std::min((x - a) / edge, (d - x) / edge); };
    const float stops[4] = {a, b, c, d};
    for (int i = 0; i < 3; ++i) {
      const float l = std::max(x0, stops[i]), r = std::min(x1, stops[i + 1]);
      if (r > l) band(l, r, y0, y1, Fade(color, alpha(l)), Fade(color, alpha(r)));
    }
  };
  const float done = centre - half + 2 * half * fraction;
  faded(centre - half, centre + half, top, bottom, IM_COL32(58, 5, 6, 255));
  faded(centre - half, done, top, bottom, IM_COL32(158, 14, 14, 255));
  faded(centre - half, done, top, top + (bottom - top) * 0.42f, IM_COL32(196, 34, 28, 120));
  if (fraction > 0.0f && fraction < 1.0f)
    faded(done - 4 * unit, done, top, bottom, IM_COL32(255, 120, 90, 255));
  faded(centre - half, centre + half, top - 5 * unit, top - 3 * unit, IM_COL32(150, 146, 140, 150));
  faded(centre - half, centre + half, bottom + 3 * unit, bottom + 5 * unit, IM_COL32(150, 146, 140, 150));
  Typewriter(draw, mono, 38 * unit, centre, middle - 22 * unit, white, (std::to_string(int(fraction * 100.0f)) + "%").c_str());

  Wide(draw, text, 32 * unit, centre, middle + 74 * unit, IM_COL32(205, 202, 197, 255), words.line);
}

}  // namespace rex::glue::shader_screen
