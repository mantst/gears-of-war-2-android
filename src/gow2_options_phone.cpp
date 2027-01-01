// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#include "gow2_options_phone.h"

#include <algorithm>
#include <cstdlib>
#include <span>

#include "gow2_graphics_quality.h"

namespace rex::glue::options {

namespace {

using Id = std::string_view;

struct ResolutionChoice {
  Id height, resolution_scale, render_scale;
};

constexpr ResolutionChoice kResolutions[] = {
    {"540", "1", "75"}, {"720", "1", "100"}, {"1080", "2", "75"}};

constexpr std::string_view kStretched = ", stretched";

// Gone on a phone: the phone has its own volume keys and compositor (no tearing), Quit has its own button in
// the menu, and the merged rows below replace the rest.
constexpr Id kRemoved[] = {
    "vsync", "gow2_unlock_fps", "gow2_fps_cap", "gow2_widescreen", "present_letterbox", "resolution_scale",
    "gow2_render_scale", "gow2_audio_volume", "audio_mute", "audio_maxqframes", "controller_layout",
    "quit_game", "gow2_gfx_light_environment_shadows", "gow2_gfx_dynamic_shadows", "gow2_gfx_max_shadow_resolution",
    "gow2_gfx_shadow_texels_per_pixel", "gow2_gfx_shadow_filter_quality_bias"};

// Still useful to somebody, but noise for a player.
constexpr Id kAdvanced[] = {
    "gow2_fps_cap_adaptive", "present_android_frame_rate", "gow2_native_renderer", "gow2_native_frontend",
    "present_fsr_sharpness_reduction", "present_dither", "texture_memory", "gow2_black_shading_fix",
    "gow2_texture_streaming_fix", "gow2_aniso16", "gow2_ao_upscaling_fix", "gow2_dof_upscaling_fix",
    "gow2_split4", "input_pad_first_user", "coop_check", "net_port_offset", "net_beacon_gate",
    "system_link_trace", "bind_coop_go_to_player1", "coop_go_to_player1", "gow2_coop_go_to_player1_pad", "gow2_coop_extra_players_game_over", "gow2_save_dir",
    "gow2_save_dir_text", "save_dir_effective", "gow2_post_load_pause", "runtime_settings", "config_path"};

// The quality rows a player recognises; the preset still sets the others.
constexpr Id kMainQuality[] = {
    "gow2_gfx_preset", "gow2_gfx_shadows", "gow2_gfx_bloom", "gow2_gfx_motion_blur",
    "gow2_gfx_depth_of_field", "gow2_gfx_ambient_occlusion", "gow2_gfx_distortion"};

// Only with a keyboard and mouse in use.
constexpr Id kKeyboardMouse[] = {"gow2_mouse_aim", "gow2_mouse_scale", "mnk_sensitivity", "gow2_mouse_invert_y",
                                 "gow2_mouse_aim_assist", "keybindings", "gow2_touch_hide_seconds"};
constexpr Id kGyro[] = {"gow2_gyro_sensitivity", "gow2_gyro_invert_x", "gow2_gyro_invert_y"};

// First in their tab, in this order; the other rows keep the shared order after them.
constexpr Id kFirst[] = {
    "phone_resolution", "swap_post_effect", "present_effect_android", "present_sgsr_sharpness",
    "present_fsr_sharpen", "present_fsr_sharpness_reduction", "present_cas_additional_sharpness",
    "gow2_color_filter", "phone_framerate", "phone_aspect", "gow2_fov", "gow2_show_fps", "gow2_menu_scale",
    // The preset right above the rows it changes, so they are seen changing.
    "game_quality_group", "gow2_gfx_preset", "vulkan_smaller_textures", "anisotropic_override", "gow2_gfx_shadows", "gow2_gfx_bloom",
    "gow2_gfx_depth_of_field", "gow2_gfx_ambient_occlusion",
    // No preset turns these two on.
    "gow2_gfx_motion_blur", "gow2_gfx_distortion",
    "pad_buttons", "pad_left_dead_zone", "pad_right_dead_zone", "input_vibration", "gow2_prompts", "gow2_gyro",
    "gow2_touch", "touch_layout_edit", "gow2_touch_opacity", "gow2_touch_scale", "gow2_touch_look_gain",
    "gow2_touch_aim_toggle", "phone_keyboard_mouse",
    "gow2_view_achievements", "gow2_view_collectibles",
    "gow2_pause_when_idle"};

// At the end of their tab, in this order.
constexpr Id kLast[] = {"gow2_menu_shortcut", "report_problem", "delete_shaders", "reset_all", "gow2_menu_advanced", "version", "config_path"};

// They work on the finished picture, like the resolution, not on what the game draws.
constexpr Id kDisplay[] = {"swap_post_effect", "present_effect_android", "present_sgsr_sharpness", "present_fsr_sharpen",
                           "present_fsr_sharpness_reduction", "present_cas_additional_sharpness"};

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
      .choices = {Same("540", "540p"), Same("720", "720p (original)"),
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
      .id = "vulkan_smaller_textures", .tab = Tab::kGraphics, .kind = Kind::kChoice, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "Textures", .label_es = "Texturas",
      .help_en = "Low: half the detail, needs much less memory. For phones with 6 GB. High: the game's full detail, for "
                 "phones with 8 GB or more. No preset changes this.",
      .help_es = "Bajo: la mitad de detalle, necesita mucha menos memoria. Para teléfonos con 6 GB. Alto: todo el detalle "
                 "del juego, para teléfonos con 8 GB o más. Ningún preajuste lo cambia.",
      .choices = {Choice{.value = "1", .label_en = "Low", .label_es = "Bajo"},
                  Choice{.value = "0", .label_en = "High", .label_es = "Alto"}}});
  rows.push_back(Setting{
      .id = "gow2_gfx_shadows", .tab = Tab::kGraphics, .kind = Kind::kChoice, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "Shadows", .label_es = "Sombras",
      .help_en = "Low: simple shadows of people and moving things, fast. High: the game's own shadows, slow on phones; "
                 "simple ones far away if ambient occlusion is on.",
      .help_es = "Bajo: sombras simples de personas y cosas en movimiento, rápidas. Alto: las sombras del juego, "
                 "lentas en teléfonos; simples a lo lejos si hay oclusión ambiental.",
      .choices = {Choice{.value = "off", .label_en = "Off", .label_es = "Apagado"},
                  Choice{.value = "low", .label_en = "Low", .label_es = "Bajo"},
                  Choice{.value = "high", .label_en = "High", .label_es = "Alto"}}});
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
      .id = "phone_keyboard_mouse", .tab = Tab::kControls, .kind = Kind::kAction, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "Keyboard and mouse", .label_es = "Teclado y mouse",
      .help_en = "Enable keyboard and mouse controls, sensitivity, aim assist and key bindings.",
      .help_es = "Activa teclado y mouse, sensibilidad, asistencia de puntería y asignación de teclas."});
  rows.push_back(Setting{
      .id = "gow2_pause_when_idle", .tab = Tab::kSystem, .kind = Kind::kToggle, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "Pause in this menu and in the background",
      .label_es = "Pausar en este menú y en segundo plano",
      .help_en = "Stops the game and its sound while this menu or another app is open. Saves battery and "
                 "heat. Network games go on.",
      .help_es = "Detiene el juego y su sonido mientras este menú u otra aplicación está abierta. Ahorra "
                 "batería y calor. Las partidas en red continúan."});
  rows.push_back(Setting{
      .id = "delete_shaders", .tab = Tab::kSystem, .kind = Kind::kAction, .apply = Apply::kRestart,
      .platforms = kAndroid, .label_en = "Delete compiled shaders", .label_es = "Borrar sombreadores compilados",
      .help_en = "Frees their space and builds them again at the next start, which then takes longer. Can help with "
                 "graphics errors after changing the driver. Asks first.",
      .help_es = "Libera su espacio y los crea de nuevo en el próximo inicio, que tardará más. Puede ayudar con "
                 "errores gráficos tras cambiar el controlador. Pregunta antes."});
  rows.push_back(Setting{
      .id = "reset_all", .tab = Tab::kSystem, .kind = Kind::kAction, .apply = Apply::kNow,
      .platforms = kAndroid, .label_en = "Reset all settings", .label_es = "Restablecer todos los ajustes",
      .help_en = "Sets every option of this menu back to its default. Asks first.",
      .help_es = "Devuelve todas las opciones de este menú a su valor por defecto. Pregunta antes."});
  return rows;
}

// "Auto" is the game's own value, not one that suits the phone, so it only repeats another choice
// (gow2_app.h turns a saved one into that).
void AdaptQuality(Setting& row) {
  if (row.id == "gow2_gfx_ambient_occlusion") {
    row.choices = {Choice{.value="off", .label_en="Off", .label_es="Apagado"},
                   Choice{.value="medium", .label_en="Medium", .label_es="Medio"},
                   Choice{.value="on", .label_en="High", .label_es="Alto"}};
  }
  if (row.id == "anisotropic_override") {
    // 1x is the same picture as Off.
    std::erase_if(row.choices, [](const Choice& choice) { return choice.value == "1"; });
    row.help_en = "Keeps floors and walls sharp at steep angles. The preset sets it too: Lowest off, Low 4x, Medium 8x, High 16x.";
    row.help_es = "Mantiene nítidos suelos y paredes vistos de lado. El preajuste también lo cambia: Mínimo "
                  "apagado, Bajo 4x, Medio 8x, Alto 16x.";
  }
  if (row.id == "gow2_gfx_preset") {
    row.help_en = "Lowest: everything off. Low: only effects that cost almost nothing. Medium: also simple shadows and "
                  "ambient occlusion. High: everything, for fast phones. Motion blur and heat haze stay off.";
    row.help_es = "Mínimo: todo apagado. Bajo: solo efectos que casi no cuestan. Medio: también sombras simples y "
                  "oclusión ambiental. Alto: todo, para teléfonos rápidos. El desenfoque de movimiento y las ondas de "
                  "calor quedan apagados.";
    row.choices.insert(row.choices.begin(), Choice{.value = "lowest", .label_en = "Lowest", .label_es = "Mínimo"});
    for (Choice& choice : row.choices) {
      if (choice.value != "high") continue;
      choice.label_en = "High";
      choice.label_es = "Alto";
    }
  }
  if (!row.id.starts_with("gow2_gfx_") || row.id == "gow2_gfx_preset") return;
  std::erase_if(row.choices, [](const Choice& choice) { return choice.value == "auto"; });
}

void Adapt(Setting& row) {
  AdaptQuality(row);
  if (Contains(kAdvanced, row.id)) row.advanced = true;
  if (row.id.starts_with("gow2_gfx_") && !Contains(kMainQuality, row.id)) row.advanced = true;
  if (row.id == "mnk_mode") {
    row.tab = Tab::kControls;
    row.page = Page::kKeyboardMouse;
  }
  if (Contains(kKeyboardMouse, row.id)) {
    row.tab = Tab::kControls;
    row.page = Page::kKeyboardMouse;
    row.visible_if_id = "mnk_mode";
    row.visible_if_value = "true";
  } else if (row.tab == Tab::kTouch) {
    row.tab = Tab::kControls;
  }
  if (Contains(kGyro, row.id)) {
    row.visible_if_id = "gow2_gyro";
    row.visible_if_value = "!off";
  }
  if (row.id == "gow2_unlock_all_chapters") row.tab = Tab::kSystem;
  if (Contains(kDisplay, row.id)) row.tab = Tab::kDisplay;
  if (row.id == "gow2_show_fps") {
    row.label_en = "Performance overlay";
    row.label_es = "Indicador de rendimiento";
    row.help_en = "Shows frames per second, frame time and the phone's battery temperature.";
    row.help_es = "Muestra los fotogramas por segundo, el tiempo por fotograma y la temperatura de la batería.";
  }
  if (row.id == "gow2_menu_advanced") {
    row.help_en = "Adds expert options to the other pages: finer graphics and network settings, and a page for where "
                  "saves are kept.";
    row.help_es = "Añade opciones para expertos en las otras páginas: ajustes finos de gráficos y red, y una página "
                  "sobre dónde se guardan las partidas.";
  }
  if (row.id == "gow2_menu_scale") {
    row.help_en = "Size of the text in this menu and in the performance overlay.";
    row.help_es = "Tamaño del texto de este menú y del indicador de rendimiento.";
  }
}

size_t Rank(const Setting& row) {
  const auto last = std::find(std::begin(kLast), std::end(kLast), row.id);
  if (last != std::end(kLast)) return std::size(kFirst) + 1 + size_t(last - std::begin(kLast));
  return size_t(std::find(std::begin(kFirst), std::end(kFirst), row.id) - std::begin(kFirst));
}

}  // namespace

std::vector<Setting> PhoneCatalog(std::vector<Setting> shared) {
  std::erase_if(shared, [](const Setting& row) {
    return (row.platforms & kAndroid) == 0 || Contains(kRemoved, row.id);
  });
  for (Setting& row : PhoneRows()) shared.push_back(std::move(row));
  for (Setting& row : shared) Adapt(row);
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

std::vector<std::string> PhoneShadowValues(std::string_view level) {
  using graphics_quality::kShadowSettings;
  constexpr Id kCustom = "Custom (";
  if (level.starts_with(kCustom) && level.ends_with(")")) {
    std::vector<std::string> out{"on", "on"};
    level = level.substr(kCustom.size(), level.size() - kCustom.size() - 1);
    for (size_t comma; (comma = level.find(", ")) != level.npos; level = level.substr(comma + 2))
      out.emplace_back(level.substr(0, comma));
    out.emplace_back(level);
    return out.size() == std::size(kShadowSettings) ? out : std::vector<std::string>();
  }
  if (level != "off" && level != "low" && level != "high") return {};
  std::vector<std::string> out;
  for (const Id id : kShadowSettings) {
    for (const auto& setting : graphics_quality::Settings()) {
      if (setting.id != id) continue;
      if (setting.boolean) out.emplace_back(level == "off" ? "off" : "on");
      else out.push_back(graphics_quality::PresetValue(setting, level == "off" ? "low" : level));
    }
  }
  return out;
}

std::string PhoneShadows(const std::vector<std::string>& values) {
  if (values.size() != std::size(graphics_quality::kShadowSettings)) return "off";
  if (values[0] != "on" || values[1] != "on") return "off";
  for (const Id level : {"low", "high"})
    if (values == PhoneShadowValues(level)) return std::string(level);
  // Medium of earlier versions.
  if (values[2] == "512" && values[3] == "1" && values[4] == "0") return "low";
  return "Custom (" + values[2] + ", " + values[3] + ", " + values[4] + ")";
}

std::vector<std::string_view> PhoneNamedRows() {
  std::vector<Id> ids;
  for (std::span<const Id> list : {std::span<const Id>(kRemoved), std::span<const Id>(kAdvanced),
                                   std::span<const Id>(kMainQuality), std::span<const Id>(kKeyboardMouse),
                                   std::span<const Id>(kGyro), std::span<const Id>(kFirst),
                                   std::span<const Id>(kLast), std::span<const Id>(kDisplay)})
    ids.insert(ids.end(), list.begin(), list.end());
  return ids;
}

}  // namespace rex::glue::options
