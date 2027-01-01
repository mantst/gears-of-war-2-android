// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Low shadows of the phone: simple shadows of people and moving things, which the graphics library works out together
// with the ambient occlusion (host_ao_vulkan.inc reads the same five settings); the game's own shadows are off then.
#pragma once

#include <string_view>

namespace rex::glue::shadow_limit {

// Whether the row "Shadows" is on Low, from the values it saves. Otherwise the game's own shadows are used as they are
// set: off, High or a combination made by hand. 512, 1, 0 was Medium in earlier versions.
template <class Read>
bool Budget(Read read) {
  if (read("gow2_gfx_dynamic_shadows") != "on" || read("gow2_gfx_light_environment_shadows") != "on") return false;
  const auto size = read("gow2_gfx_max_shadow_resolution");
  const auto density = read("gow2_gfx_shadow_texels_per_pixel");
  const auto bias = read("gow2_gfx_shadow_filter_quality_bias");
  return (size == "256" && density == "0.5" && bias == "-1") || (size == "512" && density == "1" && bias == "0");
}

}  // namespace rex::glue::shadow_limit
