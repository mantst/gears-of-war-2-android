// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>

#include "../../src/gow2_options_model.h"
#include "../../src/gow2_options_phone.h"

using namespace rex::glue::options;

static int failures = 0;
#define CHECK(c) do { if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
  const auto shared = Catalog();
  const auto phone = PhoneCatalog(shared);
  const auto find = [&](std::string_view id) {
    return std::find_if(phone.begin(), phone.end(), [&](const Setting& s) { return s.id == id; });
  };
  std::set<std::string_view> ids;
  for (const auto& s : phone) {
    CHECK(s.platforms & kAndroid);
    CHECK(s.tab != Tab::kAudio);
    CHECK(!s.label_en.empty() || s.kind == Kind::kInfo);
    if (!ids.insert(s.id).second) std::printf("note: id twice: %.*s\n", int(s.id.size()), s.id.data());
  }
  for (std::string_view gone : {"vsync", "gow2_unlock_fps", "gow2_fps_cap", "gow2_widescreen", "resolution_scale",
                                "gow2_render_scale", "audio_mute", "vulkan_sparse_shared_memory",
                                "gow2_android_sustained_performance"})
    CHECK(find(gone) == phone.end());
  // Every id the phone list names must exist in the shared one: a typo there would do nothing silently.
  for (std::string_view id : PhoneNamedRows()) {
    const bool known = std::any_of(shared.begin(), shared.end(), [&](const Setting& s) { return s.id == id; }) ||
                       find(id) != phone.end();
    if (!known) { std::printf("FAIL unknown row %.*s\n", int(id.size()), id.data()); ++failures; }
  }
  for (std::string_view height : {"540", "612", "720", "1080"}) {
    const auto [scale, render] = PhoneResolutionScales(height);
    CHECK(PhoneResolution(scale, render) == height);
    const auto& choices = find("phone_resolution")->choices;
    CHECK(std::any_of(choices.begin(), choices.end(), [&](const Choice& c) { return c.value == height; }));
  }
  for (auto [scale, render] : {std::pair{"2", "100"}, std::pair{"1", "50"}, std::pair{"3", "85"}}) {
    const auto back = PhoneResolutionScales(PhoneResolution(scale, render));
    CHECK(back.first == scale && back.second == render);
  }
  CHECK(find("present_sgsr_sharpness") != phone.end() && find("present_sgsr_sharpness")->visible_if_value == "sgsr");
  CHECK(PhoneResolution("1", "50") == "360p (1x, 50%)");
  CHECK(PhoneResolutionScales("rubbish").first.empty());
  CHECK(PhoneAspect("auto", "true") == "auto" && PhoneAspect("off", "true") == "off");
  for (auto [wide, bars] : {std::pair{"off", "false"}, std::pair{"auto", "true"}, std::pair{"21:9", "false"}}) {
    const auto back = PhoneAspectRows(PhoneAspect(wide, bars));
    CHECK(back.first == wide && back.second == bars);
  }
  CHECK(PhoneFramerate("true", "0") == "0");
  CHECK(PhoneFramerate("false", "60") == "30");
  // What a player sees, tab by tab.
  std::string_view tab;
  for (int t = 0; t < 16; ++t)
    for (const auto& s : phone)
      if (int(s.tab) == t && !s.advanced && s.page == Page::kMain) {
        if (tab != TabName(s.tab, Lang::kEn)) std::printf("\n[%s]", std::string(tab = TabName(s.tab, Lang::kEn)).c_str());
        std::printf(" %s%s;", std::string(s.label_en).c_str(), s.visible_if_id.empty() ? "" : "*");
      }
  std::printf("\n%zu rows of %zu, failures %d\n", phone.size(), shared.size(), failures);
  return failures != 0;
}
