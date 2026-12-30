// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "gow2_options_phone.h"

#include <algorithm>
#include <cstdlib>
#include <span>

namespace rex::glue::options {

namespace {

using Id = std::string_view;

struct ResolutionChoice {
  Id height, resolution_scale, render_scale;
};

constexpr ResolutionChoice kResolutions[] = {
    {"540", "1", "75"}, {"612", "1", "85"}, {"720", "1", "100"}, {"1080", "2", "75"}};

constexpr std::string_view kStretched = ", stretched";

// Gone on a phone: the phone has its own volume keys and compositor (no tearing), and the merged rows
// below replace the rest.
constexpr Id kRemoved[] = {
    "vsync", "gow2_unlock_fps", "gow2_fps_cap", "gow2_widescreen", "present_letterbox", "resolution_scale",
    "gow2_render_scale", "gow2_audio_volume", "audio_mute", "audio_maxqframes", "controller_layout"};

// Still useful to somebody, but noise for a player.
constexpr Id kAdvanced[] = {
    "gow2_fps_cap_adaptive", "present_android_frame_rate", "gow2_native_renderer", "gow2_native_frontend",
    "present_fsr_sharpness_reduction", "present_dither", "texture_memory", "gow2_black_shading_fix",
    "gow2_texture_streaming_fix", "gow2_aniso16", "gow2_ao_upscaling_fix", "gow2_dof_upscaling_fix",
    "gow2_split4", "input_pad_first_user", "coop_check", "net_port_offset", "net_beacon_gate",
    "system_link_trace", "bind_coop_go_to_player1", "gow2_coop_extra_players_game_over", "gow2_save_dir",
    "gow2_save_dir_text", "save_dir_effective", "gow2_post_load_pause", "runtime_settings", "config_path"};

// The quality rows a player recognises; the preset still sets the others.
constexpr Id kMainQuality[] = {
    "gow2_gfx_preset", "gow2_gfx_light_environment_shadows", "gow2_gfx_dynamic_shadows", "gow2_gfx_bloom",
    "gow2_gfx_motion_blur", "gow2_gfx_depth_of_field", "gow2_gfx_ambient_occlusion"};

// Only with a keyboard and mouse in use.
constexpr Id kKeyboardMouse[] = {"gow2_mouse_aim", "gow2_mouse_scale", "mnk_sensitivity", "gow2_mouse_invert_y",
                                 "gow2_mouse_aim_assist", "keybindings"};
constexpr Id kGyro[] = {"gow2_gyro_sensitivity", "gow2_gyro_invert_x", "gow2_gyro_invert_y"};

// First in their tab, in this order; the other rows keep the shared order after them.
constexpr Id kFirst[] = {
    "phone_resolution", "phone_framerate", "phone_aspect", "gow2_fov", "gow2_show_fps", "gow2_menu_scale",
    "gow2_gfx_preset", "swap_post_effect", "present_effect_android", "present_sgsr_sharpness", "present_fsr_sharpen",
    "pad_buttons", "pad_left_dead_zone", "pad_right_dead_zone", "gow2_prompts", "gow2_gyro"};

bool Contains(std::span<const Id> ids, Id id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

Choice Same(Id value, Id label) { return Choice{.value = value, .label_en = label, .label_es = label}; }

std::vector<Setting> PhoneRows() {
  std::vector<Setting> rows;
  rows.push_back(Setting{
      .id = "phone_resolution", .tab = Tab::kDisplay, .kind = Kind::kChoice, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "Resolution", .label_es = "Resolución",
      .help_en = "Lower is faster and cooler, higher is sharper. 720p is the console's own. 1080p needs a "
                 "much faster phone.",
      .help_es = "Más baja es más rápida y calienta menos, más alta se ve más nítida. 720p es la de la "
                 "consola. 1080p necesita un teléfono mucho más rápido.",
      .choices = {Same("540", "540p"), Same("612", "612p"), Same("720", "720p (original)"),
                  Same("1080", "1080p")}});
  rows.push_back(Setting{
      .id = "phone_framerate", .tab = Tab::kDisplay, .kind = Kind::kChoice, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "Framerate", .label_es = "Fotogramas por segundo",
      .help_en = "The most frames per second the game draws. 30 is the original: steady and coolest. "
                 "Higher limits need a faster phone and make it hotter.",
      .help_es = "El máximo de fotogramas por segundo. 30 es el original: estable y el que menos calienta. "
                 "Más alto necesita un teléfono más rápido y lo calienta más.",
      .choices = {Same("30", "30"), Same("45", "45"), Same("60", "60"),
                  Choice{.value = "0", .label_en = "Unlocked", .label_es = "Sin límite"}}});
  rows.push_back(Setting{
      .id = "phone_aspect", .tab = Tab::kDisplay, .kind = Kind::kChoice, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "Aspect ratio", .label_es = "Formato de pantalla",
      .help_en = "Fullscreen fills the phone's screen and shows more at the sides. 16:9 is the original "
                 "picture, with black bars, and is a little faster.",
      .help_es = "Pantalla completa llena la pantalla y muestra más a los lados. 16:9 es la imagen "
                 "original, con barras negras, y es un poco más rápida.",
      .choices = {Choice{.value = "auto", .label_en = "Fullscreen", .label_es = "Pantalla completa"},
                  Same("off", "16:9 (original)")}});
  rows.push_back(Setting{
      .id = "present_fsr_sharpen", .tab = Tab::kGraphics, .kind = Kind::kToggle, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "FSR sharpening", .label_es = "Nitidez de FSR",
      .help_en = "Sharpens the picture after FSR. Makes jagged edges stand out more.",
      .help_es = "Aumenta la nitidez después de FSR. Resalta más los bordes dentados.",
      .visible_if_id = "present_effect", .visible_if_value = "fsr"});
  rows.push_back(Setting{
      .id = "present_sgsr_sharpness", .tab = Tab::kGraphics, .kind = Kind::kNumber, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "GSR sharpness", .label_es = "Nitidez de GSR",
      .help_en = "2 is the sharpest, 1 the softest.", .help_es = "2 es lo más nítido, 1 lo más suave.",
      .min = 1, .max = 2, .step = 0.1, .decimals = 1,
      .visible_if_id = "present_effect", .visible_if_value = "sgsr"});
  rows.push_back(Setting{
      .id = "gow2_pause_when_idle", .tab = Tab::kSystem, .kind = Kind::kToggle, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "Pause in this menu and in the background",
      .label_es = "Pausar en este menú y en segundo plano",
      .help_en = "Stops the game and its sound while this menu or another app is open. Saves battery and "
                 "heat. Network games go on.",
      .help_es = "Detiene el juego y su sonido mientras este menú u otra aplicación está abierta. Ahorra "
                 "batería y calor. Las partidas en red continúan."});
  return rows;
}

void Adapt(Setting& row) {
  if (Contains(kAdvanced, row.id)) row.advanced = true;
  if (row.id.starts_with("gow2_gfx_") && !Contains(kMainQuality, row.id)) row.advanced = true;
  if (Contains(kKeyboardMouse, row.id)) {
    row.visible_if_id = "mnk_mode";
    row.visible_if_value = "true";
  }
  if (Contains(kGyro, row.id)) {
    row.visible_if_id = "gow2_gyro";
    row.visible_if_value = "!off";
  }
  if (row.id == "gow2_unlock_all_chapters") row.tab = Tab::kSystem;
  if (row.id == "gow2_show_fps") {
    row.label_en = "Performance overlay";
    row.label_es = "Indicador de rendimiento";
    row.help_en = "Shows frames per second, frame time and the phone's battery temperature.";
    row.help_es = "Muestra los fotogramas por segundo, el tiempo por fotograma y la temperatura de la batería.";
  }
  if (row.id == "gow2_menu_scale") {
    row.help_en = "Size of the text in this menu and in the performance overlay.";
    row.help_es = "Tamaño del texto de este menú y del indicador de rendimiento.";
  }
}

size_t Rank(const Setting& row) {
  if (row.id == "gow2_menu_advanced") return std::size(kFirst) + 1;  // last
  return size_t(std::find(std::begin(kFirst), std::end(kFirst), row.id) - std::begin(kFirst));
}

}  // namespace

std::vector<Setting> PhoneCatalog(std::vector<Setting> shared) {
  std::erase_if(shared, [](const Setting& row) {
    return (row.platforms & kAndroid) == 0 || Contains(kRemoved, row.id);
  });
  for (Setting& row : shared) Adapt(row);
  for (Setting& row : PhoneRows()) shared.push_back(std::move(row));
  std::stable_sort(shared.begin(), shared.end(),
                   [](const Setting& a, const Setting& b) { return Rank(a) < Rank(b); });
  return shared;
}

std::string PhoneResolution(std::string_view resolution_scale, std::string_view render_scale) {
  for (const auto& choice : kResolutions) {
    if (choice.resolution_scale == resolution_scale && choice.render_scale == render_scale)
      return std::string(choice.height);
  }
  const long lines = 720 * std::atol(std::string(resolution_scale).c_str()) *
                     std::atol(std::string(render_scale).c_str()) / 100;
  return std::to_string(lines) + "p (" + std::string(resolution_scale) + "x, " + std::string(render_scale) + "%)";
}

std::pair<std::string, std::string> PhoneResolutionScales(std::string_view value) {
  for (const auto& choice : kResolutions) {
    if (choice.height == value) return {std::string(choice.resolution_scale), std::string(choice.render_scale)};
  }
  const size_t open = value.find("p ("), middle = value.find("x, "), end = value.find("%)");
  if (open == value.npos || middle == value.npos || end == value.npos || middle < open || end < middle) return {};
  return {std::string(value.substr(open + 3, middle - open - 3)), std::string(value.substr(middle + 3, end - middle - 3))};
}

std::string PhoneAspect(std::string_view widescreen, std::string_view letterbox) {
  return std::string(widescreen) + std::string(letterbox == "false" ? kStretched : std::string_view());
}

std::pair<std::string, std::string> PhoneAspectRows(std::string_view value) {
  if (!value.ends_with(kStretched)) return {std::string(value), "true"};
  return {std::string(value.substr(0, value.size() - kStretched.size())), "false"};
}

std::string PhoneFramerate(std::string_view unlocked, std::string_view cap) {
  return unlocked == "true" ? std::string(cap) : std::string("30");
}

std::vector<std::string_view> PhoneNamedRows() {
  std::vector<Id> ids;
  for (std::span<const Id> list : {std::span<const Id>(kRemoved), std::span<const Id>(kAdvanced),
                                   std::span<const Id>(kMainQuality), std::span<const Id>(kKeyboardMouse),
                                   std::span<const Id>(kGyro), std::span<const Id>(kFirst)})
    ids.insert(ids.end(), list.begin(), list.end());
  return ids;
}

}  // namespace rex::glue::options
