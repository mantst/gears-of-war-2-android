// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// The settings menu as a phone needs it: the shared catalog without the PC-only and duplicate rows,
// the expert rows behind "Show advanced options", and one row each for resolution, frame rate,
// aspect ratio and shadows. Pure data, no SDK.
#pragma once

#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "gow2_options_catalog.h"

namespace rex::glue::options {

std::vector<Setting> PhoneCatalog(std::vector<Setting> shared);

// phone_resolution is the scene's height in lines, made of resolution_scale and gow2_render_scale.
std::string PhoneResolution(std::string_view resolution_scale, std::string_view render_scale);
// A combination from gow2.toml that the menu does not offer reads "360p (1x, 50%)".
// PhoneResolutionScales gives {resolution_scale, gow2_render_scale} for either form, else empty strings.
std::pair<std::string, std::string> PhoneResolutionScales(std::string_view value);
// phone_aspect is gow2_widescreen, with ", stretched" added when the black bars are off.
std::string PhoneAspect(std::string_view widescreen, std::string_view letterbox);
std::pair<std::string, std::string> PhoneAspectRows(std::string_view value);
// phone_framerate is a limit, "0" = unlocked; without the unlock patch the game holds 30 itself.
std::string PhoneFramerate(std::string_view unlocked, std::string_view cap);
// gow2_gfx_shadows is one row for graphics_quality::kShadowSettings, the values in that order: off, low or high.
// Other values from gow2.toml read "Custom (512, 0.5, 0)". PhoneShadowValues gives the five values, or none.
std::string PhoneShadows(const std::vector<std::string>& values);
std::vector<std::string> PhoneShadowValues(std::string_view level);
// Every row id the phone list treats specially, for the test that they exist.
std::vector<std::string_view> PhoneNamedRows();

}  // namespace rex::glue::options
