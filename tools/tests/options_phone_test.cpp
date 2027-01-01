// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "../../src/gow2_graphics_quality.h"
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
                                "gow2_render_scale", "audio_mute", "quit_game", "vulkan_sparse_shared_memory",
                                "gow2_android_sustained_performance"})
    CHECK(find(gone) == phone.end());
  // Every id the phone list names must exist in the shared one: a typo there would do nothing silently.
  for (std::string_view id : PhoneNamedRows()) {
    const bool known = std::any_of(shared.begin(), shared.end(), [&](const Setting& s) { return s.id == id; }) ||
                       find(id) != phone.end();
    if (!known) { std::printf("FAIL unknown row %.*s\n", int(id.size()), id.data()); ++failures; }
  }
  for (std::string_view height : {"540", "720", "1080"}) {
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
  CHECK(PhoneResolution("1", "85") == "612p (1x, 85%)");  // left the menu, still works from the settings file
  CHECK(PhoneResolution("1", "50") == "360p (1x, 50%)");
  CHECK(PhoneResolutionScales("rubbish").first.empty());
  CHECK(PhoneAspect("auto", "true") == "auto" && PhoneAspect("off", "true") == "off");
  for (auto [wide, bars] : {std::pair{"off", "false"}, std::pair{"auto", "true"}, std::pair{"21:9", "false"}}) {
    const auto back = PhoneAspectRows(PhoneAspect(wide, bars));
    CHECK(back.first == wide && back.second == bars);
  }
  CHECK(PhoneFramerate("true", "0") == "0");
  CHECK(PhoneFramerate("false", "60") == "30");
  // The quality rows: no "auto", and what it stood for is still there to choose.
  int quality_rows = 0;
  for (const auto& q : rex::glue::graphics_quality::Settings())
    for (const auto& s : phone)
      if (s.id == q.id) {
        ++quality_rows;
        CHECK(s.choices.size() == q.choices.size() - 1);
        bool value = false;
        for (const auto& c : s.choices) {
          CHECK(c.value != "auto");
          value |= c.value == rex::glue::graphics_quality::AndroidAutoValue(q);
        }
        CHECK(value);
      }
  // The five shadow settings are one row.
  CHECK(quality_rows == 18);
  using rex::glue::graphics_quality::kShadowSettings;
  for (std::string_view id : kShadowSettings) CHECK(find(id) == phone.end());
  CHECK(find("gow2_gfx_shadows") != phone.end() && !find("gow2_gfx_shadows")->advanced);
  {
    std::vector<std::string> levels;
    for (const auto& c : find("gow2_gfx_shadows")->choices) {
      levels.emplace_back(c.value);
      const auto five = PhoneShadowValues(c.value);
      CHECK(five.size() == 5 && PhoneShadows(five) == c.value);
      // Never one switch without the other.
      CHECK(five[0] == five[1] && (five[0] == "off") == (c.value == "off"));
      for (size_t i = 0; i < five.size(); ++i)
        for (const auto& q : rex::glue::graphics_quality::Settings())
          if (q.id == kShadowSettings[i])
            CHECK(std::find(q.choices.begin(), q.choices.end(), five[i]) != q.choices.end());
    }
    CHECK((levels == std::vector<std::string>{"off", "low", "high"}));
    CHECK((PhoneShadowValues("low") == std::vector<std::string>{"on", "on", "256", "0.5", "-1"}));
    CHECK(PhoneShadows({"on", "on", "512", "1", "0"}) == "low");
    CHECK((PhoneShadowValues("high") == std::vector<std::string>{"on", "on", "800", "1.27324", "0"}));
    const std::vector<std::string> own{"on", "on", "800", "0.5", "1"};
    CHECK(PhoneShadows(own) == "Custom (800, 0.5, 1)" && PhoneShadowValues(PhoneShadows(own)) == own);
    CHECK(PhoneShadows({"on", "off", "800", "1", "0"}) == "off" && PhoneShadows({"off", "on", "800", "1", "0"}) == "off");
    for (std::string_view bad : {"", "on", "auto", "Custom ()", "Custom (1, 2)", "Custom (1, 2, 3, 4)"})
      CHECK(PhoneShadowValues(bad).empty());
  }
  // The preset, then the filter, then the rows a player recognises; the preset sets and recognises all of them.
  const auto at = [&](std::string_view id) { return find(id) - phone.begin(); };
  CHECK(at("gow2_gfx_preset") == at("game_quality_group") + 1 && at("anisotropic_override") == at("gow2_gfx_preset") + 2);
  CHECK(at("vulkan_smaller_textures") == at("gow2_gfx_preset") + 1 && find("vulkan_smaller_textures")->choices.size() == 2);
  CHECK(at("gow2_gfx_shadows") == at("anisotropic_override") + 1 && at("gow2_gfx_bloom") == at("gow2_gfx_shadows") + 1);
  // Heat haze closes that list, is seen without the advanced rows and switches while playing.
  CHECK(at("gow2_gfx_depth_of_field") == at("gow2_gfx_bloom") + 1 && at("gow2_gfx_ambient_occlusion") == at("gow2_gfx_bloom") + 2);
  CHECK(at("gow2_gfx_motion_blur") == at("gow2_gfx_ambient_occlusion") + 1);
  CHECK(at("gow2_gfx_distortion") == at("gow2_gfx_motion_blur") + 1 && !find("gow2_gfx_distortion")->advanced);
  CHECK(find("gow2_gfx_distortion")->apply == Apply::kNow && find("gow2_gfx_distortion")->label_en == "Heat haze");
  // What works on the finished picture is under Display, right after the resolution.
  for (std::string_view id : {"swap_post_effect", "present_effect_android", "present_sgsr_sharpness"})
    CHECK(find(id)->tab == Tab::kDisplay && at(id) > at("phone_resolution") && at(id) < at("phone_framerate"));
  // The game's color filter follows them and switches while playing.
  CHECK(at("gow2_color_filter") > at("present_sgsr_sharpness") && at("gow2_color_filter") + 1 == at("phone_framerate"));
  CHECK(find("gow2_color_filter")->tab == Tab::kDisplay && find("gow2_color_filter")->kind == Kind::kToggle &&
        find("gow2_color_filter")->apply == Apply::kNow && !find("gow2_color_filter")->advanced);
  CHECK(find("input_vibration") != phone.end() && find("input_vibration")->tab == Tab::kControls &&
        find("input_vibration")->kind == Kind::kToggle && find("input_vibration")->apply == Apply::kNow &&
        !find("input_vibration")->advanced && at("input_vibration") == at("pad_right_dead_zone") + 1);
  // Touch rows moved into Controls; Keyboard & Mouse packed into a sub-menu under Controls.
  for (std::string_view id : {"gow2_touch", "touch_layout_edit", "gow2_touch_opacity", "gow2_touch_scale",
                              "gow2_touch_look_gain", "gow2_touch_aim_toggle"})
    CHECK(find(id) != phone.end() && find(id)->tab == Tab::kControls && find(id)->page == Page::kMain);
  CHECK(find("phone_keyboard_mouse") != phone.end() && find("phone_keyboard_mouse")->tab == Tab::kControls &&
        find("phone_keyboard_mouse")->page == Page::kMain && find("phone_keyboard_mouse")->kind == Kind::kAction);
  CHECK(find("mnk_mode") != phone.end() && find("mnk_mode")->tab == Tab::kControls &&
        find("mnk_mode")->page == Page::kKeyboardMouse);
  CHECK(find("gow2_touch_hide_seconds")->tab == Tab::kControls &&
        find("gow2_touch_hide_seconds")->page == Page::kKeyboardMouse);
  // Journal tab holds Achievements and Collectibles (statistics are listed inline below them).
  for (std::string_view id : {"gow2_view_achievements", "gow2_view_collectibles"})
    CHECK(find(id) != phone.end() && find(id)->tab == Tab::kJournal &&
          find(id)->kind == Kind::kAction && !find(id)->advanced);
  CHECK(at("version") > at("gow2_menu_advanced") && at("reset_all") > at("report_problem"));
  CHECK(find("gow2_touch_hide_seconds")->visible_if_id == "mnk_mode" && find("coop_go_to_player1")->advanced);
  {
    struct Memory final : Values {
      std::map<std::string, std::string, std::less<>> now;
      std::string Get(std::string_view id) const override { const auto i = now.find(id); return i == now.end() ? "" : i->second; }
      bool Set(std::string_view id, std::string_view value) override { now[std::string(id)] = value; return true; }
      std::string Default(std::string_view) const override { return "default"; }
    } values;
    for (const auto& s : phone) values.now[std::string(s.id)] = "mine";
    Context ctx;
    ctx.platform = kAndroid;
    State state;
    Open(state, phone, values, ctx);
    const auto tabs = VisibleTabs(phone, values, ctx);
    SelectTab(state, int(std::find(tabs.begin(), tabs.end(), Tab::kSystem) - tabs.begin()), phone, values, ctx);
    const auto rows = Rows(state, phone, values, ctx);
    int row = 0;
    while (row < int(rows.size()) && rows[row].setting->id != "reset_all") ++row;
    CHECK(row < int(rows.size()));
    Click(state, row, phone, values, ctx);
    CHECK(state.prompt == Prompt::kReset && state.prompt_choice == 1);
    Handle(state, Command::kAccept, phone, values, ctx);  // Cancel is the one marked
    CHECK(state.prompt == Prompt::kNone && state.touched.empty() && values.Get("phone_resolution") == "mine");
    Click(state, row, phone, values, ctx);
    Handle(state, Command::kLeft, phone, values, ctx);
    CHECK(Handle(state, Command::kAccept, phone, values, ctx).kind == Outcome::Kind::kChanged);
    for (std::string_view id : {"user_name", "gow2_save_dir", "gow2_save_dir_text"}) CHECK(values.Get(id) == "mine");
    for (std::string_view id : {"phone_resolution", "present_effect_android", "gow2_touch_opacity", "gow2_gfx_bloom"})
      if (find(id) != phone.end()) CHECK(values.Get(id) == "default");
    CHECK(!state.touched.empty());
    Discard(state, values);
    CHECK(values.Get("phone_resolution") == "mine" && state.touched.empty());
  }
  {
    // Deleting the compiled shaders asks first, with Cancel marked.
    CHECK(at("delete_shaders") == at("report_problem") + 1 && at("reset_all") == at("delete_shaders") + 1);
    struct Fixed final : Values {
      std::string Get(std::string_view) const override { return ""; }
      bool Set(std::string_view, std::string_view) override { return true; }
      std::string Default(std::string_view) const override { return ""; }
    } values;
    Context ctx;
    ctx.platform = kAndroid;
    State state;
    Open(state, phone, values, ctx);
    const auto tabs = VisibleTabs(phone, values, ctx);
    SelectTab(state, int(std::find(tabs.begin(), tabs.end(), Tab::kSystem) - tabs.begin()), phone, values, ctx);
    const auto rows = Rows(state, phone, values, ctx);
    int row = 0;
    while (row < int(rows.size()) && rows[row].setting->id != "delete_shaders") ++row;
    CHECK(row < int(rows.size()));
    CHECK(Click(state, row, phone, values, ctx).kind == Outcome::Kind::kNone && state.prompt == Prompt::kDeleteShaders);
    CHECK(Handle(state, Command::kAccept, phone, values, ctx).kind == Outcome::Kind::kNone && state.prompt == Prompt::kNone);
    Click(state, row, phone, values, ctx);
    CHECK(Handle(state, Command::kBack, phone, values, ctx).kind == Outcome::Kind::kNone && state.prompt == Prompt::kNone);
    Click(state, row, phone, values, ctx);
    Handle(state, Command::kLeft, phone, values, ctx);
    const auto outcome = Handle(state, Command::kAccept, phone, values, ctx);
    CHECK(outcome.kind == Outcome::Kind::kRunAction && outcome.id == "delete_shaders" && state.prompt == Prompt::kNone);
  }
  for (const auto& c : find("anisotropic_override")->choices) CHECK(c.value != "1");
  for (const auto& c : find("gow2_gfx_preset")->choices) CHECK(c.label_en.find("retail") == std::string_view::npos);
  for (auto [preset, filter] : {std::pair{"lowest", "0"}, std::pair{"low", "3"}, std::pair{"medium", "4"}, std::pair{"high", "5"}}) {
    std::map<std::string, std::string, std::less<>> values{{"anisotropic_override", filter}};
    for (const auto& q : rex::glue::graphics_quality::Settings())
      values[std::string(q.id)] = rex::glue::graphics_quality::PresetValue(q, preset, true);
    const auto read = [&](std::string_view id) { return values.find(id)->second; };
    CHECK(rex::glue::graphics_quality::PresetAnisotropy(preset) == filter);
    CHECK(rex::glue::graphics_quality::DetectPreset(read, true) == preset);
    values["anisotropic_override"] = "2";
    CHECK(rex::glue::graphics_quality::DetectPreset(read, true) == "custom");
    // A preset sets the shadows row to one of its own choices.
    std::vector<std::string> five;
    for (std::string_view id : kShadowSettings) five.push_back(values.find(id)->second);
    const std::string_view level = preset;
    CHECK(five == PhoneShadowValues(level == "high" ? "high" : level == "medium" ? "low" : "off"));
    const auto shown = [&](std::string_view id) { return std::string_view(values.find(id)->second); };
    CHECK(shown("gow2_gfx_motion_blur") == "off" && shown("gow2_gfx_distortion") == "off");
    CHECK(shown("gow2_gfx_bloom") == (level == "lowest" ? "off" : "on"));
    CHECK(shown("gow2_gfx_depth_of_field") == (level == "lowest" ? "off" : level == "high" ? "on" : "low"));
    CHECK(shown("gow2_gfx_ambient_occlusion") == (level == "high" ? "on" : level == "medium" ? "medium" : "off"));
    for (const auto& q : rex::glue::graphics_quality::Settings())
      CHECK(std::find(q.choices.begin(), q.choices.end(), shown(q.id)) != q.choices.end());
  }
  {
    std::vector<std::string_view> presets;
    for (const auto& c : find("gow2_gfx_preset")->choices) presets.push_back(c.value);
    CHECK((presets == std::vector<std::string_view>{"lowest", "low", "medium", "high", "custom"}));
  }
  // What a player sees, tab by tab.
  std::string_view tab;
  for (int t = 0; t < 16; ++t)
    for (const auto& s : phone)
      if (int(s.tab) == t && !s.advanced && s.page == Page::kMain) {
        if (tab != TabName(s.tab, Lang::kEn)) std::printf("\n[%s]", std::string(tab = TabName(s.tab, Lang::kEn)).c_str());
        std::printf(" %s%s;", std::string(s.label_en).c_str(), s.visible_if_id.empty() ? "" : "*");
      }
  std::printf("\n\nAdvanced:");
  for (int t = 0; t < 16; ++t)
    for (const auto& s : phone)
      if (int(s.tab) == t && s.advanced) std::printf(" %s/%s;", std::string(TabName(s.tab, Lang::kEn)).c_str(), std::string(s.label_en).c_str());
  std::printf("\n%zu rows of %zu, failures %d\n", phone.size(), shared.size(), failures);
  return failures != 0;
}
