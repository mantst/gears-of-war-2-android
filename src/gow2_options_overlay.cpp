// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// A game-style PC Options menu sharing the runtime's ImGui context.
#include "gow2_options_overlay.h"
#include "gow2_pause.h"
#include "gow2_shader_list.h"
#include "gow2_android_devices.h"
#include "gow2_host_ui.h"
#include "gow2_options_actions.h"
#include "gow2_collectibles.h"
#include "gow2_options_input.h"
#include "gow2_touch_controls.h"
#include "gow2_touch_draw.h"
#include "gow2_touch_model.h"
#include "gow2_cine_hint.h"
#include "gow2_coop_requests.h"
#include "gow2_cine_hint_plan.h"
#include "gow2_gears_style.h"
#include "gow2_input_activity.h"
#include "gow2_prompt_swap.h"
#if !defined(__ANDROID__)
#include "gow2_update_check.h"
#include "gow2_update_install.h"
#endif
#ifdef _WIN32
#include "gow2_texture_pack_builder.h"
#include "gow2_texture_pack_plan.h"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <set>
#include <optional>
#include <thread>
#include <utility>
#include <imgui.h>
#include <rex/cvar.h>
#include <rex/chrono/clock.h>
#include <rex/filesystem.h>
#include <rex/logging.h>
#include <rex/runtime.h>
#include <rex/system/achievement_manager.h>
#include <rex/system/kernel_state.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/overlay/achievement_icon_cache.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/windowed_app_context.h>

namespace rex::glue::options {
namespace {

constexpr ImU32 kRed = IM_COL32(179, 25, 27, 255);
constexpr ImU32 kWhite = IM_COL32(242, 242, 242, 255);
constexpr ImU32 kGray = IM_COL32(200, 200, 200, 255);
constexpr ImU32 kAmber = IM_COL32(224, 160, 48, 255);
constexpr ImU32 kGreen = IM_COL32(108, 192, 112, 255);
constexpr ImU32 kBlue = IM_COL32(106, 168, 232, 255);

TextId PageTitle(Page page) {
  if (page == Page::kHost) return TextId::kPageHost;
  if (page == Page::kPadButtons) return TextId::kPagePadButtons;
  if (page == Page::kKeyboardMouse) return TextId::kPageKeyboardMouse;
  if (page == Page::kTexturePackBuilder) return TextId::kPageTexturePackBuilder;
  return TextId::kPageKeybinds;
}
ImFont* g_regular = nullptr;
ImFont* g_bold = nullptr;
ImFont* g_typewriter = nullptr;  // large, for the screen while shaders are prepared
float MenuScale() {
  return static_cast<float>(rex::cvar::Query<int32_t>("gow2_menu_scale")) / 100.f;
}

// The whole screen: a window clips its drawing a little inside its own edges, where the game would show through.
void CoverScreen(ImDrawList* draw, ImU32 color) {
  const ImVec2 size = ImGui::GetIO().DisplaySize;
  const ImVec2 min{-8.f, -8.f}, max{size.x + 8.f, size.y + 8.f};
  draw->PushClipRect(min, max, false);
  draw->AddRectFilled(min, max, color);
  draw->PopClipRect();
}

void ApplyMenuStyleScale() {
  static ImGuiStyle base_style;
  static bool captured = false;
  if (!captured) {
    base_style = ImGui::GetStyle();
    captured = true;
#if defined(__ANDROID__)
    base_style.Colors[ImGuiCol_ModalWindowDimBg] = ImVec4(0.f, 0.f, 0.f, .5f);  // black like the menu
#endif
  }
  ImGui::GetStyle() = base_style;
  const float scale = MenuScale();
  ImGui::GetStyle().ScaleAllSizes(scale);
  ImGui::GetStyle().FontScaleMain = base_style.FontScaleMain * scale;
}

std::mutex g_modal_mutex;
std::condition_variable g_modal_cv;
bool g_exists = false;
bool g_shutdown = false;
uint64_t g_closed = 0;
uint64_t g_generation = 0;

#if defined(__ANDROID__)
constexpr float kWider = 1.12f;    // the game's menu text is wide
constexpr float kSpacing = 1.14f;  // typewriter
constexpr ImU32 kLine = IM_COL32(170, 164, 156, 170);

std::string Uppercase(std::string_view text);

// Typewriter capitals, made smaller to fit `width`. Returns the size used.
float DrawTypewriter(ImDrawList* draw, std::string_view text, float size, float left, float width, float middle,
                     ImU32 color, bool centred) {
  ImFont* font = g_typewriter ? g_typewriter : g_bold ? g_bold : ImGui::GetFont();
  const std::string capitals = Uppercase(text);
  const float full = gears_style::TypewriterWidth(font, capitals.c_str(), kSpacing);
  size = std::min(size, width / std::max(full, .01f));
  const float centre = centred ? left + width * .5f : left + full * size * .5f;
  gears_style::Typewriter(draw, font, size, centre, middle - size * .56f, color, capitals.c_str(), kSpacing);
  return size;
}

// The main button is the game's red band, the others lie between two grey lines.
bool DrawButton(const char* label, ImVec2 size, bool primary = false) {
  const ImVec2 pos = ImGui::GetCursorScreenPos();
  const bool clicked = ImGui::InvisibleButton(label, size);
  const bool held = ImGui::IsItemActive();
  auto* draw = ImGui::GetWindowDrawList();
  const ImVec2 max{pos.x + size.x, pos.y + size.y};
  const float fade = std::min(size.x * .22f, 60.f);
  if (primary) {
    gears_style::Band(draw, pos, max, fade, fade);
    if (held) gears_style::FadedBox(draw, pos, max, IM_COL32(255, 120, 90, 60), fade, fade);
  } else {
    if (held) gears_style::FadedBox(draw, pos, max, IM_COL32(255, 255, 255, 45), fade, fade);
    gears_style::Lines(draw, pos, max, kLine, fade, fade);
  }
  std::string_view words(label);
  words = words.substr(0, words.find("##"));
  const float font = ImGui::GetFontSize(), middle = pos.y + size.y * .5f;
  if (words.size() > 2) {
    DrawTypewriter(draw, words, font * 1.02f, pos.x + size.x * .06f, size.x * .88f, middle, kWhite, true);
  } else {  // a key of the keyboard
    const float width = ImGui::CalcTextSize(words.data(), words.data() + words.size()).x;
    draw->AddText({pos.x + (size.x - width) * .5f, middle - font * .5f}, kWhite, words.data(), words.data() + words.size());
  }
  return clicked;
}
#else
bool DrawButton(const char* label, ImVec2 size, bool primary = false) {
  ImGui::PushStyleColor(ImGuiCol_Button,primary ? ImGui::ColorConvertU32ToFloat4(kRed) : ImVec4(1.f,1.f,1.f,.08f));
  ImGui::PushStyleColor(ImGuiCol_ButtonHovered,primary ? ImGui::ColorConvertU32ToFloat4(IM_COL32(205,40,42,255)) : ImVec4(1.f,1.f,1.f,.14f));
  ImGui::PushStyleColor(ImGuiCol_ButtonActive,primary ? ImGui::ColorConvertU32ToFloat4(IM_COL32(155,20,22,255)) : ImVec4(1.f,1.f,1.f,.20f));
  ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32_WHITE);
  ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding,4.f);
  const bool clicked = ImGui::Button(label,size);
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(4);
  return clicked;
}
#endif

int64_t NowMs() {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
      std::chrono::steady_clock::now().time_since_epoch()).count();
}

PadSample CurrentPad() {
  const auto pad = ReadHostPad();
  if (!pad.connected) return {};
  return {pad.buttons, pad.lx, pad.ly, pad.ry};
}

// The pad plus the shortcut buttons as the controller events report them.
PadSample ShortcutPad() {
  PadSample pad = CurrentPad();
  pad.buttons |= RawMenuButtons();
  return pad;
}

bool HostInputsReleased(const ImGuiIO& io) {
  const auto pad = ReadHostPad();
  if (pad.buttons || std::abs(pad.lx) > .25f || std::abs(pad.ly) > .25f) return false;
  if (std::abs(pad.rx) > .25f || std::abs(pad.ry) > .25f) return false;
  if (pad.lt >= 30 || pad.rt >= 30) return false;
  for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_NamedKey_END; ++key) {
    if (ImGui::IsKeyDown(static_cast<ImGuiKey>(key))) return false;
  }
  for (bool down : io.MouseDown) {
    if (down) return false;
  }
  return true;
}

void NotifyUi(bool shown) {
  auto* runtime = rex::Runtime::instance();
  if (runtime && runtime->kernel_state()) runtime->kernel_state()->BroadcastNotification(0x9, shown ? 1 : 0);
}

void NotifyClosed() {
  { std::lock_guard lock(g_modal_mutex); ++g_closed; }
  g_modal_cv.notify_all();
}

void ReleaseNotificationLater(uint64_t generation) {
  std::thread([generation] {
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    std::lock_guard lock(g_modal_mutex);
    if (!g_shutdown && generation == g_generation && !HostUiOpen()) NotifyUi(false);
  }).detach();
}

const char* SourceName(OpenSource source) {
  switch (source) {
    case OpenSource::kShortcut: return "shortcut";
    case OpenSource::kChord: return "chord";
    case OpenSource::kGear: return "gear";
    case OpenSource::kGameMenu: return "game-menu";
  }
  return "shortcut";
}

void PushFont(float size, bool bold = false) {
  auto* font = bold ? g_bold : g_regular;
  ImGui::PushFont(font ? font : ImGui::GetFont(), size / MenuScale());
}

void DrawText(ImVec2 pos, std::string_view text, float size, ImU32 color, bool bold = false) {
  PushFont(size, bold);
#if defined(__ANDROID__)
  auto* draw = ImGui::GetWindowDrawList();
  const int first = draw->VtxBuffer.Size;
  draw->AddText(ImGui::GetFont(), size, pos, color, text.data(), text.data() + text.size());
  gears_style::Stretch(draw, first, pos.x, kWider);
#else
  ImGui::GetWindowDrawList()->AddText(ImGui::GetFont(), size, pos, color,
                                    text.data(), text.data() + text.size());
#endif
  ImGui::PopFont();
}

// The middle of the letters themselves on `centre`, not that of their line, and not moved to whole units.
void DrawCentred(ImVec2 centre, std::string_view text, float size, ImU32 color, bool bold = false) {
  auto* draw = ImGui::GetWindowDrawList();
  const int first = draw->VtxBuffer.Size;
  DrawText({std::floor(centre.x), std::floor(centre.y - size * .5f)}, text, size, color, bold);
  if (draw->VtxBuffer.Size == first) return;
  ImVec2 min = draw->VtxBuffer[first].pos, max = min;
  for (int i = first; i < draw->VtxBuffer.Size; ++i) {
    const ImVec2 pos = draw->VtxBuffer[i].pos;
    min = {std::min(min.x, pos.x), std::min(min.y, pos.y)};
    max = {std::max(max.x, pos.x), std::max(max.y, pos.y)};
  }
  const ImVec2 move{centre.x - (min.x + max.x) * .5f, centre.y - (min.y + max.y) * .5f};
  for (int i = first; i < draw->VtxBuffer.Size; ++i) {
    draw->VtxBuffer[i].pos.x += move.x;
    draw->VtxBuffer[i].pos.y += move.y;
  }
}

float TextWidth(std::string_view text, float size, bool bold = false) {
  PushFont(size, bold);
  const float width = ImGui::CalcTextSize(text.data(), text.data() + text.size()).x;
  ImGui::PopFont();
#if defined(__ANDROID__)
  return width * kWider;
#else
  return width;
#endif
}

std::string ElideMiddle(std::string_view text, float width, float font) {
  if (TextWidth(text,font) <= width) return std::string(text);
  if (TextWidth("...",font) > width) return {};
  std::vector<size_t> characters;
  for (size_t i=0;i<text.size();++i) {
    if ((static_cast<unsigned char>(text[i]) & 0xc0) != 0x80) characters.push_back(i);
  }
  characters.push_back(text.size());
  for (size_t count=characters.size()-1;count>0;--count) {
    const size_t keep = count-1;
    const size_t left = characters[(keep+1)/2];
    const size_t right = characters[characters.size()-1-keep/2];
    std::string result(text.substr(0,left));
    result += "...";
    result += text.substr(right);
    if (TextWidth(result,font) <= width) return result;
  }
  return "...";
}

std::string Uppercase(std::string_view text) {
  std::string result(text);
  for (char& c : result) if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
  for (size_t i=0;i+1<result.size();++i) {
    if (static_cast<unsigned char>(result[i]) != 0xc3) continue;
    const auto tail = static_cast<unsigned char>(result[i+1]);
    constexpr std::array<unsigned char,7> lowercase{0xa1,0xa9,0xad,0xb3,0xba,0xbc,0xb1};
    if (std::find(lowercase.begin(),lowercase.end(),tail) != lowercase.end()) result[i+1] -= 0x20;
  }
  return result;
}

void DeleteLastCharacter(std::vector<char>& buffer) {
  size_t size = std::strlen(buffer.data());
  if (!size) return;
  do { --size; } while (size && (static_cast<unsigned char>(buffer[size]) & 0xc0) == 0x80);
  buffer[size] = 0;
}

void CloseHostPortsBeforeExit() {
  if (!rex::cvar::Query<bool>("gow2_host_close_on_exit")) return;
  auto& host = options_actions::Host();
  host.StopBlocking(15000);
}

void RequestQuit() {
  auto* runtime = rex::Runtime::instance();
  if (!runtime || !runtime->app_context()) return;
  runtime->app_context()->CallInUIThread([] {
    auto* current = rex::Runtime::instance();
    if (!current || !current->display_window()) return;
#if defined(__ANDROID__)
    rex::glue::RemoveLaunchMarker();
#endif
    current->display_window()->RequestClose();
  });
}

// Key mapping adapted from ReXGlue settings_overlay.cpp (BSD-3-Clause).
rex::ui::VirtualKey KeyToVirtualKey(ImGuiKey key) {
  using VK = rex::ui::VirtualKey;
  if (key >= ImGuiKey_A && key <= ImGuiKey_Z)
    return static_cast<VK>(static_cast<uint16_t>(VK::kA) + key - ImGuiKey_A);
  if (key >= ImGuiKey_0 && key <= ImGuiKey_9)
    return static_cast<VK>(static_cast<uint16_t>(VK::k0) + key - ImGuiKey_0);
  if (key >= ImGuiKey_F1 && key <= ImGuiKey_F24)
    return static_cast<VK>(static_cast<uint16_t>(VK::kF1) + key - ImGuiKey_F1);
  if (key >= ImGuiKey_Keypad0 && key <= ImGuiKey_Keypad9)
    return static_cast<VK>(static_cast<uint16_t>(VK::kNumpad0) + key - ImGuiKey_Keypad0);
  switch (key) {
    case ImGuiKey_Space: return VK::kSpace;
    case ImGuiKey_Enter: case ImGuiKey_KeypadEnter: return VK::kReturn;
    case ImGuiKey_Tab: return VK::kTab;
    case ImGuiKey_Backspace: return VK::kBack;
    case ImGuiKey_Delete: return VK::kDelete;
    case ImGuiKey_Insert: return VK::kInsert;
    case ImGuiKey_Home: return VK::kHome;
    case ImGuiKey_End: return VK::kEnd;
    case ImGuiKey_PageUp: return VK::kPrior;
    case ImGuiKey_PageDown: return VK::kNext;
    case ImGuiKey_LeftArrow: return VK::kLeft;
    case ImGuiKey_RightArrow: return VK::kRight;
    case ImGuiKey_UpArrow: return VK::kUp;
    case ImGuiKey_DownArrow: return VK::kDown;
    case ImGuiKey_LeftShift: case ImGuiKey_RightShift: return VK::kShift;
    case ImGuiKey_LeftCtrl: case ImGuiKey_RightCtrl: return VK::kControl;
    case ImGuiKey_LeftAlt: case ImGuiKey_RightAlt: return VK::kMenu;
    case ImGuiKey_LeftSuper: return VK::kLWin;
    case ImGuiKey_RightSuper: return VK::kRWin;
    case ImGuiKey_Menu: return VK::kApps;
    case ImGuiKey_CapsLock: return VK::kCapital;
    case ImGuiKey_NumLock: return VK::kNumLock;
    case ImGuiKey_ScrollLock: return VK::kScroll;
    case ImGuiKey_PrintScreen: return VK::kSnapshot;
    case ImGuiKey_Pause: return VK::kPause;
    case ImGuiKey_GraveAccent: return VK::kOem3;
    case ImGuiKey_Minus: return VK::kOemMinus;
    case ImGuiKey_Equal: return VK::kOemPlus;
    case ImGuiKey_LeftBracket: return VK::kOem4;
    case ImGuiKey_RightBracket: return VK::kOem6;
    case ImGuiKey_Backslash: return VK::kOem5;
    case ImGuiKey_Semicolon: return VK::kOem1;
    case ImGuiKey_Apostrophe: return VK::kOem7;
    case ImGuiKey_Comma: return VK::kOemComma;
    case ImGuiKey_Period: return VK::kOemPeriod;
    case ImGuiKey_Slash: return VK::kOem2;
    case ImGuiKey_KeypadDecimal: return VK::kDecimal;
    case ImGuiKey_KeypadDivide: return VK::kDivide;
    case ImGuiKey_KeypadMultiply: return VK::kMultiply;
    case ImGuiKey_KeypadSubtract: return VK::kSubtract;
    case ImGuiKey_KeypadAdd: return VK::kAdd;
    default: return VK::kNone;
  }
}

enum class Device { kKeyboard, kMouse, kPad, kTouch };

Device StartingDevice(OpenSource source, bool touch_controls) {
  if (source == OpenSource::kChord) return Device::kPad;
  if (source == OpenSource::kGear) return Device::kTouch;
#if defined(__ANDROID__)
  if (touch_controls) return Device::kTouch;
#endif
  return Device::kKeyboard;
}

class OptionsOverlay;
OptionsOverlay* g_overlay = nullptr;
// The menu lives on the UI thread; only SaveOpenMenuForAway comes from another one.
std::recursive_timed_mutex g_menu_mutex;

class OptionsOverlay final : public rex::ui::ImGuiDialog {
 public:
  OptionsOverlay(rex::ui::ImGuiDrawer* drawer, GamePaths paths, bool touch)
      : ImGuiDialog(drawer), values_(std::move(paths)), touch_(touch) {
#if !defined(__ANDROID__)
    update::Start(values_.paths().user_data_root);
#endif
    BuildContext(touch_, &context_);
    CaptureLaunch(state_, Catalog(), values_);
    reader_.Reset(ShortcutPad());
    rex::ui::RegisterBind("bind_pc_options", "F10", "Toggle the PC Options menu",
                          [] { TogglePcOptions(OpenSource::kShortcut); });
    rex::ui::RegisterBind("bind_coop_go_to_player1", "F6", "Go to player 1 (campaign co-op)",
                          [] { coop_requests::RequestGoToPlayer1(); });
  }

  ~OptionsOverlay() override {
    std::lock_guard menu_lock(g_menu_mutex);
    rex::ui::UnregisterBind("bind_pc_options");
    rex::ui::UnregisterBind("bind_coop_go_to_player1");
    CloseForShutdown();
    {
      std::lock_guard lock(g_modal_mutex);
      g_exists = false;
      g_shutdown = true;
      if (g_overlay == this) g_overlay = nullptr;
    }
    g_modal_cv.notify_all();
  }

  void OpenMenu(OpenSource source) {
    if (open_) return;
    source_ = source;
    BuildContext(touch_, &context_);
    options::Open(state_, Catalog(), values_, context_.ctx);
    RestoreHostChange();
    releasing_ = false;
    open_ = true;
    journal_stats_ = collectibles::LoadStats(values_.paths().user_data_root);
    journal_tab_scroll_delta_ = 0.f;
    focus_ = scroll_selection_ = true;
    last_input_ms_ = NowMs();
    device_ = StartingDevice(source, touch_);
    { std::lock_guard lock(g_modal_mutex); ++g_generation; }
    SetHostUiOpen(true);
    pause::SetMenuOpen(true);
    rex::cvar::SetFlagByName("xam_input_block", "true");
    notify_game_ = source != OpenSource::kGameMenu && !launcher_;
    if (notify_game_) NotifyUi(true);
    reader_.Reset(ShortcutPad());
    REXLOG_INFO("PCOPTIONS open ({})", SourceName(source));
  }

  // Android may end an app in the background at any time. The changes stay marked as unsaved, so the player can
  // still discard them after coming back: CloseMenu then writes the old values again.
  void SaveForAway() {
    if (!open_ || state_.touched.empty() || values_.paths().config_path.empty()) return;
    if (SaveRows(values_.paths().config_path, state_.touched, nullptr))
      saved_away_.insert(state_.touched.begin(), state_.touched.end());
  }

  void Toggle(OpenSource source) {
    if (launcher_) return;
    if (!open_) { OpenMenu(source); return; }
    Dispatch(Command::kBack);
  }

  void OpenLauncher(std::function<void()> play, std::function<void()> quit) {
    play_ = std::move(play);
    quit_ = std::move(quit);
    launcher_ = true;
    OpenMenu(OpenSource::kShortcut);
    SelectTab(state_, 0, Catalog(), values_, context_.ctx);
  }

  void SetPaths(const GamePaths& paths) {
    values_.set_paths(paths);
#if !defined(__ANDROID__)
    update::Start(paths.user_data_root);
#endif
  }

  void CloseMenu() {
    if (!open_) return;
    if (!saved_away_.empty()) SaveRows(values_.paths().config_path, saved_away_, nullptr);
    saved_away_.clear();
    open_ = false;
    journal_view_ = JournalView::kNone;
#if defined(__ANDROID__)
    layout_editor_.reset();
#endif
    pause::SetMenuOpen(false);
    retire_popups_ = true;
    popup_id_.clear();
    releasing_ = true;
    release_deadline_ = NowMs() + 5000;
    reader_.Reset(ShortcutPad());
    NotifyClosed();
    REXLOG_INFO("PCOPTIONS close");
  }

  void CloseForShutdown() {
    CloseMenu();
    achievement_icons_.reset();
    ReleaseInput(false);
  }

 protected:
#if defined(__ANDROID__)
  bool WantsContinuousPaint() const override {
    return open_ || releasing_ || toast_until_ > NowMs() || CurrentCinematic().cinematic;
  }
#endif
  void OnDraw(ImGuiIO& io) override {
    std::lock_guard menu_lock(g_menu_mutex);
    ApplyMenuStyleScale();
    pad_ = CurrentPad();
    CheckCoopCombo();
    const auto now = NowMs();
    PadSample chord_pad = pad_;
    chord_pad.buttons |= RawMenuButtons() | TakeStickPress();
    NoteShortcutButtons(pad_.buttons, RawMenuButtons());
#if defined(__ANDROID__)
    const std::string shortcut = rex::cvar::Query<std::string>("gow2_menu_shortcut");
    const bool any = shortcut == "any";
    if (reader_.ToggleChord(chord_pad, now, any || shortcut == "select_start", any || shortcut == "sticks"))
      Toggle(OpenSource::kChord);
    // Online, holding Back shows the scoreboard.
    const bool hold = (any || shortcut == "hold_select") && !open_ && !pause::InNetworkSession();
    if (reader_.OpenHold(chord_pad, now, hold)) OpenMenu(OpenSource::kChord);
#else
    if (reader_.ToggleChord(chord_pad, now)) Toggle(OpenSource::kChord);
#endif
    ObserveHostResult();
#ifdef _WIN32
    ObserveTextureBuild();
#endif
    CheckInputRelease(io, now);
    if (!open_) {
      RetirePopups();
      DrawToast(io);
      DrawCineHint(io);
#if !defined(__ANDROID__)
      DrawUpdateNotice(io, now);
#endif
      return;
    }
    TrackDevice(io);
    if (popup_id_.empty()) ReadMenuInput(now);
    if (!open_) { RetirePopups(); return; }
    DrawMenu(io);
    DrawToast(io);
#if defined(__ANDROID__)
    // Nothing moves in a menu nobody touches: draw it about 20 times a second instead of 120.
    if (now - last_input_ms_ > 1500) std::this_thread::sleep_for(std::chrono::milliseconds(45));
#endif
#if !defined(__ANDROID__)
    DrawUpdateNotice(io, now);
#endif
  }

 private:
  // The first presses go to the log: a shortcut that does nothing then shows which side missed it.
  void NoteShortcutButtons(uint16_t pad, uint16_t raw) {
    constexpr uint16_t kShortcutButtons = 0x00F0;
    const uint32_t seen = uint32_t(pad & kShortcutButtons) << 16 | (raw & kShortcutButtons);
    if (seen == shortcut_seen_ || shortcut_logged_ >= 40) return;
    shortcut_seen_ = seen;
    ++shortcut_logged_;
    REXLOG_INFO("PCOPTIONS shortcut buttons: menu {:02X} controller {:02X}",
                pad & kShortcutButtons, raw & kShortcutButtons);
  }
  std::set<std::string, std::less<>> saved_away_;
  uint32_t shortcut_seen_ = 0;
  int shortcut_logged_ = 0;

  void ReleaseInput(bool notify = true) {
    if (!releasing_) return;
    releasing_ = false;
    rex::cvar::SetFlagByName("xam_input_block", "false");
    SetHostUiOpen(false);
    if (!notify || !notify_game_) return;
    uint64_t generation;
    { std::lock_guard lock(g_modal_mutex); generation = g_generation; }
    ReleaseNotificationLater(generation);
  }

  void CheckInputRelease(const ImGuiIO& io, int64_t now) {
    if (!releasing_) return;
    if (HostInputsReleased(io)) { ReleaseInput(); return; }
    if (now < release_deadline_) return;
    REXLOG_INFO("PCOPTIONS input release timed out after 5 s");
    ReleaseInput();
  }

  std::string_view T(TextId id) const { return Text(id, context_.ctx.lang); }

  void Refresh() { BuildContext(touch_, &context_); }

  void Dispatch(Command command) {
    if (!open_ || !popup_id_.empty()) return;
#if defined(__ANDROID__)
    if (layout_editor_) {
      if (command == Command::kBack) layout_editor_.reset();
      return;
    }
#endif
    if (journal_view_ != JournalView::kNone) {
      HandleJournalCommand(command);
      return;
    }
    // On the Journal tab, Down past the last action row scrolls through the inline statistics list.
    if (state_.page == Page::kMain && state_.prompt == Prompt::kNone && CurrentTabIsJournal()) {
      const auto rows = Rows(state_, Catalog(), values_, context_.ctx);
      if (command == Command::kDown && !rows.empty() && state_.row >= static_cast<int>(rows.size()) - 1) {
        journal_tab_scroll_delta_ += 64.f;
        return;
      }
      if (command == Command::kUp && journal_tab_scroll_y_ > 2.f) {
        journal_tab_scroll_delta_ -= 64.f;
        return;
      }
    }
    scroll_selection_ = true;
    if (LauncherPlays(command)) { Play(); return; }
#if defined(__ANDROID__)
    // Changes apply at once, so leaving keeps them, like the phone's own settings. The unsaved prompt
    // is left for a failed save.
    if (command == Command::kBack && state_.page == Page::kMain && state_.prompt == Prompt::kNone &&
        !state_.touched.empty() && Save()) {
      LeaveMenu();
      return;
    }
#endif
    ApplyOutcome(Handle(state_, command, Catalog(), values_, context_.ctx));
  }

  bool LauncherPlays(Command command) const {
    return launcher_ && command == Command::kBack && state_.page == Page::kMain && state_.prompt == Prompt::kNone;
  }

  void Play() {
    if (!SaveBeforeExit()) return;
    if (!RestartPending(state_,Catalog(),values_,context_.ctx).empty() && RestartFromLauncher()) return;
    launcher_ = false;
    CloseMenu();
    if (auto play = std::move(play_)) play();
  }

  bool RestartFromLauncher() {
    CloseHostPortsBeforeExit();
    if (!options_actions::RestartGame()) return false;
    REXLOG_INFO("LAUNCHER play: restarting to apply the options that need a restart");
    Quit();
    return true;
  }

  // Before the runtime exists RequestQuit has no window to close; the app's quit does.
  void Quit() {
    if (launcher_ && quit_) { quit_(); return; }
    RequestQuit();
  }

  void OpenTexturePacks() {
    options_actions::OpenFolder(rex::filesystem::GetExecutablePath().parent_path() / "texture_packs",
                                WindowToMinimize());
  }

  void* WindowToMinimize() const {
    auto* runtime = rex::Runtime::instance();
    if (!runtime) return nullptr;
    auto* window = runtime->display_window();
    if (!window || !window->IsFullscreen()) return nullptr;
    return window->GetNativeWindowHandle();
  }

#if !defined(__ANDROID__)
  void OpenDownloadPage() {
    const auto url = update::DownloadPageUrl();
    options_actions::OpenInShell(std::wstring(url.begin(), url.end()), WindowToMinimize());
    toast_ = std::string(T(TextId::kOpeningDownload)) + url;
    toast_until_ = NowMs() + 6000;
  }

  void ShowToast(std::string text, int64_t duration = 3000) {
    toast_ = std::move(text);
    toast_until_ = NowMs() + duration;
  }

  void InstallUpdate() {
    const auto install = update_install::GetInstallSnapshot();
    if (install.state == update_install::InstallState::kReady) {
      if (!SaveBeforeExit()) return;
      CloseHostPortsBeforeExit();
      std::string error;
      if (!update_install::ApplyStagedUpdate(&error)) {
        ShowToast(error, 6000);
        return;
      }
      if (!options_actions::RestartGame()) {
        ShowToast(MenuLang() == Lang::kEs ? "No se pudo reiniciar el juego" :
                                            "Could not restart the game");
        return;
      }
      Quit();
      return;
    }
    if (IsBusyInstall(install.state)) {
      ShowToast(UpdateInstallStatus(install));
      return;
    }
    if ((install.state == update_install::InstallState::kIdle ||
         install.state == update_install::InstallState::kFailed) && StartNewerInstall()) {
      ShowToast(MenuLang() == Lang::kEs ? "Descargando actualización…" : "Downloading update…", 5000);
      return;
    }
    ShowToast(MenuLang() == Lang::kEs ? "Ya estás al día" : "Already up to date");
  }

  bool StartNewerInstall() {
    const update::Snapshot snapshot = update::GetSnapshot();
    if (!update::IsNewer(snapshot.release.tag, update::CurrentVersion())) return false;
    update_install::StartInstall(snapshot.release);
    return true;
  }

  static bool IsBusyInstall(update_install::InstallState state) {
    return state == update_install::InstallState::kDownloading ||
        state == update_install::InstallState::kVerifying ||
        state == update_install::InstallState::kExtracting;
  }

  void MaybeStartAutomaticInstall() {
    if (auto_install_started_ || !rex::cvar::Query<bool>("gow2_update_check") ||
        !rex::cvar::Query<bool>("gow2_update_auto_install")) {
      return;
    }
    const update::Snapshot snapshot = update::GetSnapshot();
    if (!update::ShouldNotify(snapshot.release, update::CurrentVersion(), snapshot.dismissed) ||
        update_install::GetInstallSnapshot().state != update_install::InstallState::kIdle) {
      return;
    }
    auto_install_started_ = true;
    update_install::StartInstall(snapshot.release);
  }

  void MaybeShowReadyNotice(int64_t now) {
    if (ready_notice_shown_) return;
    const auto install = update_install::GetInstallSnapshot();
    if (install.state != update_install::InstallState::kReady) return;
    const bool spanish = MenuLang() == Lang::kEs;
    update_notice_ = spanish
        ? "Actualización " + install.tag +
              " lista — se instala al próximo arranque (Opciones > Opciones de PC > Sistema para reiniciar ya)"
        : "Update " + install.tag +
              " ready — installs on the next start (Options > PC Options > System to restart now)";
    update_notice_until_ = now + 8000;
    ready_notice_shown_ = true;
    ready_notice_active_ = true;
  }
#endif

  void ApplyOutcome(const Outcome& outcome) {
    switch (outcome.kind) {
      case Outcome::Kind::kChanged: Refresh(); break;
      case Outcome::Kind::kClose:
        if (outcome.id == "restart_later") { restart_declined_ = PendingLabels(); CloseMenu(); break; }
        LeaveMenu();
        break;
      case Outcome::Kind::kSave: Save(); break;
      case Outcome::Kind::kSaveAndClose: if (Save()) LeaveMenu(); break;
      case Outcome::Kind::kEditText: BeginEditor(outcome.id, false); break;
      case Outcome::Kind::kCaptureKey: BeginEditor(outcome.id, true); break;
      case Outcome::Kind::kRunAction: RunAction(outcome.id); break;
      default: break;
    }
  }

  std::vector<std::string> PendingLabels() const {
    return RestartPending(state_, Catalog(), values_, context_.ctx);
  }

  // Closes the menu; on a phone it first offers the restart that changed options wait for. Once per
  // set of options: who chose to play on is asked again only after changing something else.
  void LeaveMenu() {
#if defined(__ANDROID__)
    const auto pending = PendingLabels();
    if (pending.empty()) restart_declined_.clear();
    if (!pending.empty() && pending != restart_declined_) {
      state_.prompt = Prompt::kRestart;
      state_.prompt_choice = 0;
      return;
    }
#endif
    CloseMenu();
  }
  std::vector<std::string> restart_declined_;

  bool Save() {
    if (values_.paths().config_path.empty()) {
      toast_ = std::string(T(TextId::kSaveFailed));
      toast_until_ = NowMs() + 3000;
      return false;
    }
    std::string error;
    const bool ok = SaveRows(values_.paths().config_path, state_.touched, &error);
    if (ok) {
      MarkSaved(state_, Catalog(), values_);
      closed_host_original_.reset();
    }
    toast_ = std::string(T(ok ? TextId::kSaved : TextId::kSaveFailed)) + (ok ? "" : ": " + error);
    toast_until_ = NowMs() + 3000;
    return ok;
  }

  bool SaveBeforeExit() { return state_.touched.empty() || Save(); }

  void RunAction(const std::string& id) {
    REXLOG_INFO("PCOPTIONS action {}", id);
    if (id == "gow2_view_achievements") { OpenAchievementsView(); return; }
    if (id == "gow2_view_collectibles") { OpenCollectiblesView(); return; }
#if defined(__ANDROID__)
    if (id == "touch_layout_edit") { BeginLayoutEdit(); return; }
    if (id == "report_problem") { rex::glue::ShowProblemReport(); return; }
    if (id == "delete_shaders") {
      const bool ok = rex::glue::DeleteCompiledShaders();
      const bool es = context_.ctx.lang == Lang::kEs;
      toast_ = ok ? (es ? "Borrados. El próximo inicio los prepara de nuevo." : "Deleted. The next start prepares them again.")
                  : (es ? "No se pudieron borrar" : "Could not delete them");
      toast_until_ = NowMs() + 4000;
      return;
    }
#endif
    pause::RunBriefly();
#if !defined(__ANDROID__)
    if (id == "update_download") { OpenDownloadPage(); return; }
    if (id == "update_install") { InstallUpdate(); return; }
    if (id == "update_check_now") { update::CheckNow(); return; }
    if (id == "update_dismiss") {
      update::Dismiss();
      update_notice_until_ = 0;
      return;
    }
#endif
#ifdef _WIN32
    if (id == "texture_build_start") { StartTextureBuild(); return; }
    if (id == "texture_build_cancel") { texture_pack_builder::Cancel(); return; }
#endif
    if (id == "runtime_settings") {
      CloseMenu();
      auto* runtime = rex::Runtime::instance();
      if (runtime) ToggleRuntimeSettings(runtime->display_window());
      return;
    }
    if (id == "quit_game") {
      if (!SaveBeforeExit()) return;
      CloseHostPortsBeforeExit();
      Quit();
      return;
    }
    if (id == "restart_game") {
      if (!SaveBeforeExit()) return;
      CloseHostPortsBeforeExit();
      if (options_actions::RestartGame()) { Quit(); return; }
      toast_ = context_.ctx.lang == Lang::kEs ? "No se pudo reiniciar el juego" : "Could not restart the game";
      toast_until_ = NowMs() + 3000;
      return;
    }
    if (id == "gow2_open_texture_packs") { OpenTexturePacks(); return; }
    if (id == "save_open") {
      options_actions::OpenFolder(values_.paths().user_data_root, WindowToMinimize());
      return;
    }
    if (id == "save_dir_browse") { BrowseFolder(); return; }
    if (id == "coop_go_to_player1") { coop_requests::RequestGoToPlayer1(); return; }
    if (id == "host_open") { StartHost(); return; }
    if (id == "host_close") options_actions::Host().Stop();
  }

  void BrowseFolder() {
    const auto* setting = FindSetting("save_dir_browse");
    const auto title = setting ? Label(*setting, context_.ctx.lang) : T(TextId::kTitle);
    const auto folder = options_actions::PickFolder(title);
    if (folder) CommitText(state_, "gow2_save_dir_text", *folder, Catalog(), values_);
    Refresh();
  }

  void StartHost() {
    options_actions::HostRequest request;
    request.lease_hours = rex::cvar::Query<int32_t>("gow2_host_lease_hours");
    request.hostname = rex::cvar::Query<std::string>("net_public_address");
    request.allow_peers = rex::cvar::Query<std::string>("net_allow_peers");
    request.players = rex::cvar::Query<int32_t>("gow2_coop_players");
    request.port_offset = rex::cvar::Query<int32_t>("net_port_offset");
    if (options_actions::Host().Start(request)) host_pending_ = true;
  }

  void ObserveHostResult() {
    if (!host_pending_ || options_actions::Host().Busy()) return;
    host_pending_ = false;
    const auto result = options_actions::Host().Last();
    if (!result || result->mode != "Start" || !result->ok) return;
    if (!rex::cvar::Query<std::string>("net_public_address").empty()) return;
    if (!open_ && !closed_host_original_)
      closed_host_original_ = values_.Get("net_public_address");
    CommitText(state_, "net_public_address", result->peer_name, Catalog(), values_);
    Refresh();
  }

#ifdef _WIN32
  void StartTextureBuild() {
    const auto scale = texture_pack_plan::BuildScale(rex::cvar::Query<int32_t>("gow2_texture_build_scale"));
    texture_pack_builder::Start(scale, rex::cvar::Query<std::string>("gow2_texture_build_quality") == "bc7");
  }

  // A finished build may have made a new pack: Texture pack lists it without reopening the menu.
  void ObserveTextureBuild() {
    const auto finished = texture_pack_builder::GetSnapshot().finished;
    if (finished == texture_builds_seen_) return;
    texture_builds_seen_ = finished;
    if (open_) Refresh();
  }
#endif

  void RestoreHostChange() {
    if (!closed_host_original_) return;
    state_.opened["net_public_address"] = *closed_host_original_;
    if (values_.Get("net_public_address") != *closed_host_original_)
      state_.touched.insert("net_public_address");
    closed_host_original_.reset();
  }

  // The SDK hands fingers to ImGui as plain mouse input, without ImGuiMouseSource_TouchScreen (issue #27).
  static bool FingerPointer(const ImGuiIO& io) {
#if defined(__ANDROID__)
    return true;
#else
    return io.MouseSource == ImGuiMouseSource_TouchScreen;
#endif
  }

  void CheckCoopCombo() {
    if (!coop_previous_valid_) {
      coop_previous_buttons_ = pad_.buttons;
      coop_previous_valid_ = true;
      return;
    }
    const bool edge = ComboJustPressed(coop_previous_buttons_, pad_.buttons,
        rex::cvar::Query<std::string>("gow2_coop_go_to_player1_pad"));
    coop_previous_buttons_ = pad_.buttons;
    if (!open_ && edge) coop_requests::RequestGoToPlayer1();
  }

  void TrackDevice(const ImGuiIO& io) {
    if (io.MouseDown[0] || io.MouseReleased[0] || pad_.buttons != 0 || std::abs(pad_.lx) > .15f ||
        std::abs(pad_.ly) > .15f || io.MouseDelta.x != 0 || io.MouseDelta.y != 0) last_input_ms_ = NowMs();
    if (pad_.buttons != previous_pad_.buttons || std::abs(pad_.lx - previous_pad_.lx) > .15f ||
        std::abs(pad_.ly - previous_pad_.ly) > .15f) device_ = Device::kPad;
    previous_pad_ = pad_;
    if (!FingerPointer(io) &&
        (io.MouseDelta.x != 0 || io.MouseDelta.y != 0)) device_ = Device::kMouse;
    for (int key = ImGuiKey_NamedKey_BEGIN; key < ImGuiKey_GamepadStart; ++key)
      if (ImGui::IsKeyPressed(static_cast<ImGuiKey>(key), false)) device_ = Device::kKeyboard;
    if (ImGui::IsMouseClicked(0))
      device_ = FingerPointer(io) ? Device::kTouch : Device::kMouse;
  }

  void ReadMenuInput(int64_t now) {
    for (const auto command : reader_.Update(pad_, now)) {
#if defined(__ANDROID__)
      // Changes apply at once on a phone, so Y closes the menu instead of applying them.
      if (command == Command::kSave) { CloseAsking(); continue; }
#endif
      Dispatch(command);
    }
    // The SDK sends LeftCtrl/RightCtrl but never ImGuiMod_Ctrl, so io.KeyCtrl stays false.
    const bool ctrl = ImGui::IsKeyDown(ImGuiKey_LeftCtrl) || ImGui::IsKeyDown(ImGuiKey_RightCtrl) ||
                      ImGui::GetIO().KeyCtrl;
    constexpr std::array<std::pair<ImGuiKey, Command>, 13> keys{{
        {ImGuiKey_UpArrow, Command::kUp}, {ImGuiKey_DownArrow, Command::kDown},
        {ImGuiKey_LeftArrow, Command::kLeft}, {ImGuiKey_RightArrow, Command::kRight},
        {ImGuiKey_Enter, Command::kAccept}, {ImGuiKey_Space, Command::kAccept},
        {ImGuiKey_Escape, Command::kBack}, {ImGuiKey_Backspace, Command::kBack},
        {ImGuiKey_Q, Command::kTabPrev}, {ImGuiKey_PageUp, Command::kTabPrev},
        {ImGuiKey_E, Command::kTabNext}, {ImGuiKey_PageDown, Command::kTabNext},
        {ImGuiKey_Delete, Command::kResetRow}}};
    for (const auto [key, command] : keys)
      if (key != ImGuiKey_None && !(ctrl && key == ImGuiKey_Q) && ImGui::IsKeyPressed(key)) Dispatch(command);
    if (!ctrl) {
      constexpr std::array<std::pair<ImGuiKey, Command>, 4> movement{{
          {ImGuiKey_W,Command::kUp},{ImGuiKey_S,Command::kDown},
          {ImGuiKey_A,Command::kLeft},{ImGuiKey_D,Command::kRight}}};
      for (const auto [key, command] : movement)
        if (ImGui::IsKeyPressed(key)) Dispatch(command);
    }
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_Q)) Dispatch(Command::kQuit);
    if (ctrl && ImGui::IsKeyPressed(ImGuiKey_S)) Dispatch(Command::kSave);
  }

  bool Hit(const char* id, ImVec2 pos, ImVec2 size) {
    ImGui::SetCursorScreenPos(pos);
    return ImGui::InvisibleButton(id, size) && !touch_scrolling_;
  }

  void RetirePopups() {
    if (!retire_popups_) return;
    retire_popups_ = false;
    ImGui::SetNextWindowPos({-100,-100});
    ImGui::SetNextWindowSize({1,1});
    ImGui::Begin("##pc-options",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoBackground|
        ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings);
    constexpr std::array<const char*,5> popups{"##unsaved-options","##quit-options","##options-editor","##reset-options","##delete-shaders"};
    for (const auto* popup : popups) {
      if (!ImGui::IsPopupOpen(popup)) continue;
      if (!ImGui::BeginPopupModal(popup,nullptr,ImGuiWindowFlags_NoDecoration)) continue;
      ImGui::CloseCurrentPopup();
      ImGui::EndPopup();
    }
    ImGui::End();
  }

#if defined(__ANDROID__)
  // Landscape phone: tabs down the left, rows on the right, so six rows fit where the PC layout has
  // three. Sizes are in ImGui's units, about 390 high here; 44 is a comfortable touch target.
  void DrawMenu(ImGuiIO& io) {
    const float menu_scale = MenuScale();
    // The columns shrink with the screen's width, so the text has to as well. Full size from 19:9 on.
    const float shape = io.DisplaySize.x / io.DisplaySize.y;
    const float popup_h = io.DisplaySize.y * menu_scale * std::min(1.f, shape / 1.75f);
    const float popup_width = std::min(.90f * io.DisplaySize.x, 1.75f * popup_h);
    // Text and rows are sized from h_: larger than on a PC, where the menu is seen from further away.
    h_ = io.DisplaySize.y * menu_scale * 1.35f * std::min(1.f, shape / 2.1f);
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    if (focus_) { ImGui::SetNextWindowFocus(); focus_ = false; }
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
    ImGui::Begin("##pc-options", nullptr, flags);
    if (layout_editor_) {
      DrawLayoutEditor(io);
      ImGui::End();
      return;
    }
    if (journal_view_ != JournalView::kNone) {
      DrawJournalView(io, true);
      ImGui::End();
      return;
    }
    auto* draw = ImGui::GetWindowDrawList();
    // Black, not dark grey: some phones jump between 60 and 120 Hz with every press whatever the app asks for,
    // and an OLED screen shows dark grey a little lighter at one of the two. Black pixels are off at both.
    CoverScreen(draw, IM_COL32(0, 0, 0, 255));
    // Room for a camera hole on either short side.
    const float edge = std::max(24.f, .045f * io.DisplaySize.x);
    const float side = std::max(150.f, .2f * io.DisplaySize.x) * std::max(1.f, menu_scale);
    DrawPhoneTabs({edge, 10.f}, {side, io.DisplaySize.y - 20.f});
    left_ = edge + side + 18.f;
    const float close = 44.f * Larger();
    const float right = std::max(edge, close + 6.f);
    width_ = io.DisplaySize.x - right - left_;
    DrawCloseButton({io.DisplaySize.x - (right + close) * .5f, 6.f}, close);
    const float footer = 46.f * Larger();
    const float help = .05f * h_ + 20.f;
    float top = 10.f;
    top += DrawPhoneHeading(top);
    const float footer_y = io.DisplaySize.y - footer - 8.f;
    DrawRowList(top, footer_y - help - 8.f);
    DrawPhoneHelp({left_, footer_y - help - 2.f}, {width_, help});
    DrawPhoneFooter(footer_y, footer);
    h_ = popup_h * 1.25f;
    width_ = popup_width;
    left_ = (io.DisplaySize.x - width_) * .5f;
    if (state_.prompt == Prompt::kUnsaved || ImGui::IsPopupOpen("##unsaved-options")) DrawUnsaved();
    if (state_.prompt == Prompt::kQuit || ImGui::IsPopupOpen("##quit-options")) DrawQuit();
    if (state_.prompt == Prompt::kRestart || ImGui::IsPopupOpen("##restart-options")) DrawRestartPrompt();
    if (state_.prompt == Prompt::kReset || ImGui::IsPopupOpen("##reset-options")) DrawResetPrompt();
    if (state_.prompt == Prompt::kDeleteShaders || ImGui::IsPopupOpen("##delete-shaders")) DrawDeleteShadersPrompt();
    DrawEditor();
    ImGui::End();
  }

  // In the margin beside the rows, so it costs them no height. Unlike Apply it asks what to do with changes.
  void DrawCloseButton(ImVec2 pos, float size) {
    const bool clicked = Hit("##close-menu", pos, {size, size});
    const bool held = ImGui::IsItemActive();
    auto* draw = ImGui::GetWindowDrawList();
    const ImVec2 centre{pos.x + size * .5f, pos.y + size * .5f};
    const float arm = size * .19f, thick = size * .062f;
    const ImU32 color = held ? IM_COL32(236, 84, 76, 255) : kWhite;
    draw->AddLine({centre.x - arm, centre.y - arm}, {centre.x + arm, centre.y + arm}, color, thick);
    draw->AddLine({centre.x - arm, centre.y + arm}, {centre.x + arm, centre.y - arm}, color, thick);
    if (clicked) CloseAsking();
  }

  void CloseAsking() {
    if (!open_ || layout_editor_ || ModalActive()) return;
    if (state_.touched.empty()) { LeaveMenu(); return; }
    state_.prompt = Prompt::kUnsaved;
    state_.prompt_choice = 0;
  }

  void BeginLayoutEdit() {
    const ImVec2 size = ImGui::GetIO().DisplaySize;
    layout_editor_.emplace(touch::ParseLayout(rex::cvar::Query<std::string>("gow2_touch_layout")), size.x,
                           size.y, static_cast<float>(rex::cvar::Query<double>("gow2_touch_scale")));
    layout_panel_ = {-1.f, -1.f};
    layout_panel_moving_ = false;
  }

  void SaveLayout() {
    const std::string text = touch::FormatLayout(layout_editor_->layout());
    rex::cvar::SetFlagByName("gow2_touch_layout", text);
    ApplyTouchLayout(text);
    std::string error;
    const bool ok = SaveRows(values_.paths().config_path, {"gow2_touch_layout"}, &error);
    toast_ = std::string(T(ok ? TextId::kSaved : TextId::kSaveFailed)) + (ok ? "" : ": " + error);
    toast_until_ = NowMs() + 3000;
    layout_editor_.reset();
  }

  std::string LayoutHeading() const {
    const bool spanish = context_.ctx.lang == Lang::kEs;
    if (!layout_editor_->has_selection())
      return spanish ? "Toca un botón y arrástralo" : "Touch a button and drag it";
    const auto id = layout_editor_->selected();
    std::string name;
    for (const auto& spec : touch::DefaultLayout()) if (spec.id == id) name = spec.label;
    if (id >= touch::ControlId::kDpadUp && id <= touch::ControlId::kDpadRight)
      name = spanish ? "Cruceta" : "D-pad";
    if (id == touch::ControlId::kSettings) name = spanish ? "Ajustes" : "Settings gear";
    if (id == touch::ControlId::kMove) name = spanish ? "Mover" : "Move";
    if (id == touch::ControlId::kAimFire) name = spanish ? "Apuntar y disparar" : "Aim and shoot";
    const auto& placement = layout_editor_->layout()[static_cast<size_t>(id)];
    name += "   " + std::to_string(std::lround(placement.scale * 100.f)) + "%";
    if (!placement.visible) name += spanish ? "   oculto" : "   hidden";
    return name;
  }

  // The game's picture stays visible behind the buttons, so they are placed where they will be used.
  void DrawLayoutEditor(const ImGuiIO& io) {
    auto* draw = ImGui::GetWindowDrawList();
    CoverScreen(draw, IM_COL32(8, 8, 8, 150));
    for (const auto& view : layout_editor_->Controls()) {
      const bool shown = layout_editor_->layout()[static_cast<size_t>(view.id)].visible;
      DrawTouchButton(draw, view, 1.f, shown ? 1.f : .25f);
      if (view.pressed) DrawTouchSelection(draw, view, kRed);
    }
    const bool spanish = context_.ctx.lang == Lang::kEs;
    constexpr float kPad = 10.f, kGap = 8.f, kBar = 34.f, kButton = 44.f;
    const ImVec2 size{std::min(360.f, io.DisplaySize.x * .5f), kPad + kBar + 2.f * (kButton + kGap) + kPad};
    if (layout_panel_.x < 0.f)
      layout_panel_ = {(io.DisplaySize.x - size.x) * .5f, (io.DisplaySize.y - size.y) * .5f};
    HandleLayoutTouch(io, size, kPad + kBar);
    const ImVec2 pos = layout_panel_;
    // Out of the way while a button is dragged across the screen.
    const bool faded = layout_editor_->dragging();
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, faded ? .25f : 1.f);
    draw->AddRectFilled(pos, {pos.x + size.x, pos.y + size.y}, IM_COL32(20, 20, 20, faded ? 60 : 240), 6.f);
    draw->AddRectFilled(pos, {pos.x + size.x, pos.y + 4.f}, faded ? IM_COL32(179, 25, 27, 60) : kRed, 6.f);
    DrawText({pos.x + kPad, pos.y + kPad + 4.f}, LayoutHeading(), 15.f, faded ? IM_COL32(255, 255, 255, 60) : kWhite,
             true);
    // Three bars: the panel itself can be dragged by its top.
    for (int i = 0; i < 3; ++i)
      draw->AddRectFilled({pos.x + size.x - 32.f, pos.y + kPad + 5.f + 5.f * float(i)},
                          {pos.x + size.x - 12.f, pos.y + kPad + 7.f + 5.f * float(i)}, IM_COL32(200, 200, 200, 120));
    const float width = (size.x - 2.f * kPad - 2.f * kGap) / 3.f;
    const auto button = [&](int column, int row, const char* label, bool primary, bool enabled) {
      ImGui::SetCursorScreenPos({pos.x + kPad + float(column) * (width + kGap),
                                 pos.y + kPad + kBar + float(row) * (kButton + kGap)});
      ImGui::BeginDisabled(!enabled);
      const bool clicked = DrawButton(label, {width, kButton}, primary);
      ImGui::EndDisabled();
      return clicked && enabled;
    };
    PushFont(15.f, true);
    const bool selected = layout_editor_->has_selection();
    const bool hidden =
        selected && !layout_editor_->layout()[static_cast<size_t>(layout_editor_->selected())].visible;
    const bool smaller = button(0, 0, spanish ? "Menor" : "Smaller", false, selected);
    const bool bigger = button(1, 0, spanish ? "Mayor" : "Bigger", false, selected);
    const bool toggle = button(2, 0, hidden ? (spanish ? "Mostrar" : "Show") : (spanish ? "Ocultar" : "Hide"), false,
                               layout_editor_->CanHide());
    const bool reset = button(0, 1, spanish ? "Restablecer" : "Reset all", false, true);
    const bool cancel = button(1, 1, spanish ? "Cancelar" : "Cancel", false, true);
    const bool save = button(2, 1, spanish ? "Guardar" : "Save", true, true);
    ImGui::PopFont();
    ImGui::PopStyleVar();
    if (smaller) layout_editor_->Resize(-.1f);
    if (bigger) layout_editor_->Resize(.1f);
    if (toggle) layout_editor_->ToggleVisible();
    if (reset) layout_editor_->ResetAll();
    if (cancel) layout_editor_.reset();
    else if (save) SaveLayout();
  }

  // The panel lies over the buttons: a touch that starts on it never moves one of them.
  void HandleLayoutTouch(const ImGuiIO& io, ImVec2 size, float bar) {
    const ImVec2 at = io.MousePos;
    if (ImGui::IsMouseClicked(0)) {
      const bool on_panel = at.x >= layout_panel_.x && at.x < layout_panel_.x + size.x &&
                            at.y >= layout_panel_.y && at.y < layout_panel_.y + size.y;
      layout_panel_moving_ = on_panel && at.y < layout_panel_.y + bar;
      layout_grab_ = {at.x - layout_panel_.x, at.y - layout_panel_.y};
      if (!on_panel) layout_editor_->PointerDown(at.x, at.y);
    } else if (ImGui::IsMouseDown(0)) {
      if (layout_panel_moving_) {
        layout_panel_ = {std::clamp(at.x - layout_grab_.x, 0.f, io.DisplaySize.x - size.x),
                         std::clamp(at.y - layout_grab_.y, 0.f, io.DisplaySize.y - size.y)};
      } else {
        layout_editor_->PointerMove(at.x, at.y);
      }
    }
    if (ImGui::IsMouseReleased(0)) {
      layout_editor_->PointerUp();
      layout_panel_moving_ = false;
    }
  }

  std::optional<touch::LayoutEditor> layout_editor_;
  ImVec2 layout_panel_{-1.f, -1.f};
  ImVec2 layout_grab_{0.f, 0.f};
  bool layout_panel_moving_ = false;

  // Tablets and folding phones have room, and their text is larger: rows, switches and sliders grow with it. 1 on a phone.
  float Larger() const { return std::clamp(h_ / 530.f, 1.f, 2.f); }
  float CapFont() const { return .0225f * h_; }
  float CapHeight() const { return CapFont() + .012f * h_; }
  float CapWidth(std::string_view key) const { return TextWidth(key, CapFont()) + .016f * h_; }
  float PhoneRowHeight() const { return std::max(44.f * Larger(), .066f * h_); }

  void DrawPhoneTabs(ImVec2 pos, ImVec2 size) {
    const auto tabs = VisibleTabs(Catalog(), values_, context_.ctx);
    auto* draw = ImGui::GetWindowDrawList();
    const float title = .036f * h_;
    DrawTypewriter(draw, T(TextId::kTitle), title, pos.x + 4.f, size.x - 8.f, pos.y + 4.f + title * .5f, kWhite, false);
    gears_style::FadedBox(draw, {pos.x, pos.y + title + 10.f}, {pos.x + size.x, pos.y + title + 11.f}, kLine, 8.f,
                          size.x * .6f);
    const float quit = 42.f * Larger();
    float y = pos.y + title + 16.f;
    const float available = pos.y + size.y - quit - 6.f - y;
    const float height = std::clamp(available / float(std::max<size_t>(1, tabs.size())), 32.f, 46.f * Larger());
    const float font = .03f * h_;
    for (size_t i = 0; i < tabs.size(); ++i) {
      const bool selected = state_.tab == static_cast<int>(i);
      ImGui::PushID(static_cast<int>(i));
      if (Hit("##tab", {pos.x, y}, {size.x, height}) && !ModalActive()) {
        SelectTab(state_, static_cast<int>(i), Catalog(), values_, context_.ctx);
        scroll_selection_ = true;
      }
      ImGui::PopID();
      if (selected) {
        gears_style::Band(draw, {pos.x, y + 1.f}, {pos.x + size.x, y + height - 3.f}, 10.f, size.x * .5f);
      }
      DrawText({pos.x + 14.f, y + (height - 2.f - font) * .5f}, TabName(tabs[i], context_.ctx.lang), font,
               selected ? kWhite : kGray, selected);
      // The shoulder buttons step through the tabs: say so on the tabs they lead to.
      const int count = static_cast<int>(tabs.size());
      if (device_ == Device::kPad && count > 1) {
        const int index = static_cast<int>(i);
        const char* key = index == (state_.tab + count - 1) % count ? "LB"
                          : index == (state_.tab + 1) % count      ? "RB" : nullptr;
        if (key) DrawCap({pos.x + size.x - CapWidth(key) - 8.f, y + (height - 2.f - CapHeight()) * .5f}, key, CapFont());
      }
      y += height;
    }
    const ImVec2 quit_pos{pos.x, pos.y + size.y - quit};
    if (Hit("##quit-header", quit_pos, {size.x, quit}) && !ModalActive()) Dispatch(Command::kQuit);
    gears_style::Lines(draw, quit_pos, {quit_pos.x + size.x, quit_pos.y + quit}, IM_COL32(200, 40, 36, 220), 10.f,
                       size.x * .5f);
    const float cap = device_ == Device::kPad ? CapWidth("Select") + 14.f : 0.f;
    DrawTypewriter(draw, T(TextId::kHintQuit), font, quit_pos.x + 14.f, size.x - 24.f - cap, quit_pos.y + quit * .5f,
                   IM_COL32(236, 84, 76, 255), false);
    if (device_ == Device::kPad) {
      DrawCap({quit_pos.x + size.x - CapWidth("Select") - 10.f, quit_pos.y + (quit - CapHeight()) * .5f}, "Select",
              CapFont());
      const float progress = reader_.QuitHoldProgress(NowMs());
      if (progress > 0.f)
        draw->AddRectFilled({quit_pos.x, quit_pos.y + quit - 3.f},
                            {quit_pos.x + size.x * progress, quit_pos.y + quit}, IM_COL32(224, 80, 80, 255));
    }
  }

  // The sub-page's name, or what still waits for the next start. Returns the height it used.
  float DrawPhoneHeading(float y) {
    const float font = .026f * h_;
    if (state_.page != Page::kMain) {
      if (Hit("##page-back", {left_, y}, {width_, 34.f}) && !ModalActive()) Dispatch(Command::kBack);
      DrawTriangle({left_ + 12.f, y + 15.f}, false, kWhite);
      DrawText({left_ + 28.f, y + 15.f - font * .5f}, T(PageTitle(state_.page)), font, kWhite, true);
      return 34.f;
    }
    const auto pending = RestartPending(state_, Catalog(), values_, context_.ctx);
    if (pending.empty()) return 0.f;
    const std::string note = context_.ctx.lang == Lang::kEs
        ? "Los cambios marcados se aplican al reiniciar el juego."
        : "The marked changes apply after a restart of the game.";
    DrawRestartIcon({left_ + 12.f, y + 11.f});
    DrawText({left_ + 28.f, y + 11.f - font * .5f}, note, font, kAmber);
    return 26.f;
  }

  void DrawPhoneHelp(ImVec2 pos, ImVec2 size) {
    gears_style::FadedBox(ImGui::GetWindowDrawList(), pos, {pos.x + size.x, pos.y + 1.f}, kLine, 8.f, size.x * .5f);
    PushFont(.024f * h_);
    ImGui::SetCursorScreenPos({pos.x + 10.f, pos.y + 6.f});
    ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(200, 200, 200, 255));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + size.x - 20.f);
    const auto help = CurrentHelp(state_, Catalog(), values_, context_.ctx);
    ImGui::PushClipRect(pos, {pos.x + size.x, pos.y + size.y}, true);
    ImGui::TextUnformatted(help.data(), help.data() + help.size());
    ImGui::PopClipRect();
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }

  void DrawPhoneFooter(float y, float height) {
    const bool sub_page = state_.page != Page::kMain;
    const std::string done = sub_page ? std::string(T(TextId::kHintBack))
                                      : context_.ctx.lang == Lang::kEs ? "Aplicar" : "Apply";
    if (device_ == Device::kPad) {
      constexpr std::array<const char*, 4> keys{"A", "X", "B", "Y"};
      constexpr std::array<Command, 4> commands{Command::kAccept, Command::kResetRow, Command::kBack, Command::kSave};
      constexpr std::array<ImU32, 4> colors{kGreen, IM_COL32(74, 144, 226, 255), IM_COL32(224, 80, 80, 255),
                                            IM_COL32(236, 178, 24, 255)};
      const std::string_view close = context_.ctx.lang == Lang::kEs ? "Cerrar" : "Close";
      const std::array<std::string_view, 4> labels{T(TextId::kHintChange), T(TextId::kHintDefault), done, close};
      // As wide as their words, with the same room between them, in the middle under the rows.
      std::array<float, 4> wide{};
      float words = 0.f;
      PushFont(.023f * h_);
      for (size_t i = 0; i < keys.size(); ++i) {
        wide[i] = .042f * h_ + ImGui::CalcTextSize(labels[i].data(), labels[i].data() + labels[i].size()).x;
        words += wide[i];
      }
      ImGui::PopFont();
      const float gap = std::clamp((width_ - words) / float(keys.size()), 8.f, .07f * h_);
      float x = left_ + (width_ - words - gap * float(keys.size() - 1)) * .5f;
      for (size_t i = 0; i < keys.size(); ++i) {
        ImGui::PushID(static_cast<int>(i));
        DrawPadHint({x, y + 8.f}, keys[i], labels[i], colors[i]);
        if (Hit("##footer", {x - gap * .5f, y}, {wide[i] + gap, height}) && !ModalActive()) {
          if (commands[i] == Command::kSave) CloseAsking();
          else Dispatch(commands[i]);
        }
        ImGui::PopID();
        x += wide[i] + gap;
      }
      return;
    }
    PushFont(.028f * h_, true);
    ImGui::SetCursorScreenPos({left_, y});
    const bool reset = DrawButton(std::string(T(TextId::kHintDefault)).c_str(), {width_ * .36f, height}, false);
    ImGui::SetCursorScreenPos({left_ + width_ * .36f + 10.f, y});
    const bool leave = DrawButton((done + "##done").c_str(), {width_ * .64f - 10.f, height}, true);
    ImGui::PopFont();
    if (ModalActive()) return;
    if (reset) Dispatch(Command::kResetRow);
    if (leave) Dispatch(Command::kBack);
  }

  // On/Off rows get a switch and number rows a slider; everything else is drawn like on a PC.
  bool DrawPhoneRow(const RowView& row, int index) {
    const auto& setting = *row.setting;
    if (setting.kind != Kind::kToggle && setting.kind != Kind::kNumber) return false;
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    const float height = PhoneRowHeight();
    const float width = ImGui::GetContentRegionAvail().x;
    const float font = .029f * h_;
    const bool blocked = ModalActive() || row.disabled;
    auto* draw = ImGui::GetWindowDrawList();
    ImGui::PushID(index);
    if (row.selected) DrawSelection(pos, {width, height});
    const ImU32 color = row.disabled ? IM_COL32(138, 138, 138, 255) : row.selected ? IM_COL32_WHITE : kGray;
    const auto label = Label(setting, context_.ctx.lang);
    const float label_x = pos.x + .022f * h_;
    DrawText({label_x, pos.y + (height - font) * .5f}, label, font, color);
    const float mark_x = label_x + TextWidth(label, font);
    if (row.changed) draw->AddCircleFilled({mark_x + 7.f, pos.y + height * .32f}, 2.5f, kAmber);
    if (row.restart_pending) DrawRestartIcon({mark_x + 20.f, pos.y + height * .5f});
    const float k = Larger();
    const float right = pos.x + width - 18.f;
    const float middle = pos.y + height * .5f;
    if (setting.kind == Kind::kToggle) {
      const bool on = values_.Get(setting.id) == "true";
      const float plate = 50.f * k, half = 11.f * k, wide = 20.f * k;
      const ImVec2 min{right - plate, middle - half}, max{right, middle + half};
      if (on) gears_style::Band(draw, min, max, 0.f, 0.f, row.disabled ? .5f : 1.f);
      draw->AddRect(min, max, on ? kLine : IM_COL32(130, 126, 120, 200));
      const float block = on ? max.x - wide - 3.f : min.x + 3.f;
      draw->AddRectFilled({block, min.y + 3.f}, {block + wide, max.y - 3.f},
                          on && !row.disabled ? kWhite : IM_COL32(128, 124, 118, 255));
      if (Hit("##row", pos, {width, height}) && !blocked)
        ApplyOutcome(Click(state_, index, Catalog(), values_, context_.ctx));
    } else {
      DrawSlider(row, index, pos, {width, height}, right, font, color, blocked);
    }
    ImGui::SetCursorScreenPos({pos.x, pos.y + height});
    ImGui::Dummy({width, 0});
    if (row.selected && scroll_selection_) ImGui::SetScrollHereY(.5f);
    ImGui::PopID();
    return true;
  }

  // Drag sideways or tap the track; a drag up or down still scrolls the list.
  void DrawSlider(const RowView& row, int index, ImVec2 pos, ImVec2 size, float right, float font, ImU32 color,
                  bool blocked) {
    const auto& setting = *row.setting;
    const float track_left = pos.x + size.x * .5f;
    const float k = Larger();
    const float track_right = right - 66.f * k;
    const float track = std::max(1.f, track_right - track_left);
    const float middle = pos.y + size.y * .5f;
    if (Hit("##row", pos, {track_left - 12.f - pos.x, size.y}) && !blocked)
      ApplyOutcome(Click(state_, index, Catalog(), values_, context_.ctx));
    const bool tapped = Hit("##slider", {track_left - 12.f, pos.y}, {track + 24.f, size.y});
    if (ImGui::IsItemActive() && !touch_scrolling_ && !blocked) {
      const ImVec2 drag = ImGui::GetMouseDragDelta(ImGuiMouseButton_Left, 0.f);
      if (std::abs(drag.x) > 6.f && std::abs(drag.x) > std::abs(drag.y)) sliding_ = true;
    }
    if ((tapped || (ImGui::IsItemActive() && sliding_)) && !blocked) {
      const float fraction = (ImGui::GetIO().MousePos.x - track_left) / track;
      ApplyOutcome(SetFraction(state_, index, fraction, Catalog(), values_, context_.ctx));
    }
    const auto text = values_.Get(setting.id);
    char* end = nullptr;
    const double number = std::strtod(text.c_str(), &end);
    const double span = setting.max - setting.min;
    const float filled = end == text.c_str() || span <= 0
        ? 0.f : static_cast<float>(std::clamp((number - setting.min) / span, 0., 1.));
    auto* draw = ImGui::GetWindowDrawList();
    // The bar of the "preparing shaders" screen; its cog is the handle and rolls along.
    const float knob = track_left + track * filled;
    draw->AddRectFilled({track_left, middle - 6.f * k}, {track_right, middle + 6.f * k}, IM_COL32(0, 0, 0, 255));
    draw->AddRectFilled({track_left, middle - 4.f * k}, {track_right, middle + 4.f * k}, IM_COL32(58, 5, 6, 255));
    draw->AddRectFilled({track_left, middle - 4.f * k}, {knob, middle + 4.f * k}, IM_COL32(158, 14, 14, 255));
    draw->AddRectFilled({track_left, middle - 4.f * k}, {knob, middle - 1.f * k}, IM_COL32(196, 34, 28, 120));
    draw->AddRectFilled({track_left, middle - 6.f * k}, {track_right, middle - 6.f * k + 1.f}, kLine);
    draw->AddRectFilled({track_left, middle + 6.f * k - 1.f}, {track_right, middle + 6.f * k}, kLine);
    const float cog = 12.f * k;
    draw->AddCircleFilled({knob, middle}, cog * .8f, IM_COL32(0, 0, 0, 255));
    gears_style::Cog(draw, {knob, middle}, cog, track * filled / cog);
    const auto value = FormatValue(setting, text, context_.ctx);
    DrawText({right - TextWidth(value, font), middle - font * .5f}, value, font, color);
  }
#else
  void DrawMenu(ImGuiIO& io) {
    h_ = io.DisplaySize.y * MenuScale();
    width_ = std::min(.90f * io.DisplaySize.x, 1.75f * h_);
    left_ = (io.DisplaySize.x - width_) * .5f;
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize(io.DisplaySize);
    if (focus_) { ImGui::SetNextWindowFocus(); focus_ = false; }
    constexpr auto flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground;
    ImGui::Begin("##pc-options", nullptr, flags);
    if (journal_view_ != JournalView::kNone) {
      DrawJournalView(io, false);
      ImGui::End();
      return;
    }
    auto* draw = ImGui::GetWindowDrawList();
    CoverScreen(draw, IM_COL32(0, 0, 0, 230));
    const ImVec2 panel_min{left_-.02f*h_,.03f*h_};
    const ImVec2 panel_max{left_+width_+.02f*h_,BottomY(.97f)};
    draw->AddRectFilled(panel_min,panel_max,IM_COL32(12,12,12,240));
    draw->AddRect(panel_min,panel_max,IM_COL32(255,255,255,15),0.f,0,1.f);
    DrawHeader();
    DrawTabs();
    DrawRows();
    DrawHelp();
    DrawRestart();
    DrawFooter();
    if (state_.prompt == Prompt::kUnsaved || ImGui::IsPopupOpen("##unsaved-options")) DrawUnsaved();
    if (state_.prompt == Prompt::kQuit || ImGui::IsPopupOpen("##quit-options")) DrawQuit();
    if (state_.prompt == Prompt::kRestart || ImGui::IsPopupOpen("##restart-options")) DrawRestartPrompt();
    DrawEditor();
    ImGui::End();
  }
#endif

  void DrawHeader() {
    const float y = .06f * h_;
    const auto title = T(TextId::kTitle);
    DrawText({left_, y}, title, .06f*h_, kWhite, true);
    const float title_width = TextWidth(title, .06f*h_, true);
    ImGui::GetWindowDrawList()->AddRectFilled({left_, y + .07f*h_},
        {left_ + title_width, y + .076f*h_}, kRed);
    DrawHeaderQuit();
    if (state_.page == Page::kMain) return;
    const auto page = T(PageTitle(state_.page));
    DrawTriangle({left_+title_width+.03f*h_,y+.0355f*h_},true,kGray);
    DrawText({left_+title_width+.05f*h_,y+.018f*h_},page,.035f*h_,kGray,true);
  }

  void DrawHeaderQuit() {
    const float height = std::max(44.f,.05f*h_);
    const bool show_key = device_ == Device::kKeyboard || device_ == Device::kPad;
    const std::string_view key = device_ == Device::kPad ? "Select" : "Ctrl+Q";
    const auto label = T(TextId::kHintQuit);
    const float font = .022f*h_;
    const float key_width = show_key ? TextWidth(key,font)+.016f*h_ : 0.f;
    const float button_width = TextWidth(label,font,true)+key_width+.04f*h_;
    const float y = .06f*h_+.03f*h_-height*.5f;
    const ImVec2 pos{left_+width_-button_width,y};
    const ImVec2 size{button_width,height};
    const bool clicked = Hit("##quit-header",pos,size);
    const bool hovered = ImGui::IsItemHovered();
    auto* draw = ImGui::GetWindowDrawList();
    if (hovered) draw->AddRectFilled(pos,{pos.x+size.x,pos.y+size.y},IM_COL32(179,25,27,77));
    draw->AddRect(pos,{pos.x+size.x,pos.y+size.y},IM_COL32(224,80,80,255),0.f,0,1.f);
    float text_x = pos.x+.02f*h_;
    if (show_key) {
      DrawCap({text_x,pos.y+(height-font-.012f*h_)*.5f},key,font);
      text_x += key_width+.008f*h_;
    } else {
      text_x += (button_width-TextWidth(label,font,true))*.5f-.02f*h_;
    }
    DrawText({text_x,pos.y+(height-font)*.5f},label,font,IM_COL32(224,80,80,255),true);
    if (device_ == Device::kPad) {
      const float progress = reader_.QuitHoldProgress(NowMs());
      if (progress > 0.f)
        draw->AddRectFilled({pos.x,pos.y+height-3.f},{pos.x+button_width*progress,pos.y+height},
                            IM_COL32(224,80,80,255));
    }
    if (clicked && !ModalActive()) Dispatch(Command::kQuit);
  }

  void DrawCap(ImVec2 pos, std::string_view key, float size) {
    const float width = TextWidth(key, size) + .016f*h_;
    ImGui::GetWindowDrawList()->AddRectFilled(pos, {pos.x+width,pos.y+size+.012f*h_},
        IM_COL32(255,255,255,24), .004f*h_);
    DrawCentred({pos.x+width*.5f,pos.y+(size+.012f*h_)*.5f}, key, size, kGray);
  }

  void DrawTabs() {
    const auto tabs = VisibleTabs(Catalog(), values_, context_.ctx);
    const float y = .165f*h_;
    const float hint = std::max(44.f, .05f*h_);
    // Pointers tap the tabs directly; touches reach ImGui as mouse clicks, so both hide the hints.
    const bool pointer = device_ == Device::kTouch || device_ == Device::kMouse;
    const float inset = pointer ? 0.f : hint;
    if (!pointer) {
      DrawCap({left_, y}, device_ == Device::kPad ? "LB" : "Q", .02f*h_);
      if (Hit("##previous-tab", {left_,y}, {hint,hint})) Dispatch(Command::kTabPrev);
      DrawCap({left_+width_-hint,y}, device_ == Device::kPad ? "RB" : "E", .02f*h_);
      if (Hit("##next-tab", {left_+width_-hint,y}, {hint,hint})) Dispatch(Command::kTabNext);
    }
    ImGui::SetCursorScreenPos({left_+inset,y});
    ImGui::BeginChild("##options-tabs",{width_-inset*2,hint+8},ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar|ImGuiWindowFlags_NoBackground);
    for (size_t i=0;i<tabs.size();++i) {
      if (i) ImGui::SameLine(0,0);
      const auto pos = ImGui::GetCursorScreenPos();
      const auto text = Uppercase(TabName(tabs[i],context_.ctx.lang));
      const float size = .03f*h_;
      const float tab_width = std::max(44.f,TextWidth(text,size,true)+.022f*h_);
      ImGui::PushID(static_cast<int>(i));
      if (Hit("##tab", pos, {tab_width,hint})) {
        if (state_.prompt == Prompt::kNone && popup_id_.empty()) {
          SelectTab(state_,static_cast<int>(i),Catalog(),values_,context_.ctx);
          scroll_selection_ = true;
        }
      }
      const bool selected = state_.tab == static_cast<int>(i);
      const auto color = selected ? IM_COL32_WHITE : ImGui::IsItemHovered() ? IM_COL32(208,208,208,255) : IM_COL32(154,154,154,255);
      DrawText({pos.x+.011f*h_,pos.y},text,size,color,true);
      // Under the text, not at the bottom of the 44 px touch target (far below the text on a phone).
      const float line_y = pos.y+size*1.25f;
      if (selected) ImGui::GetWindowDrawList()->AddRectFilled({pos.x,line_y},{pos.x+tab_width,line_y+.004f*h_},kRed);
      if (selected && scroll_selection_) ImGui::SetScrollHereX(.5f);
      ImGui::PopID();
    }
    ImGui::EndChild();
  }

  void DrawRows() {
    DrawRowList(std::max(.235f*h_,.165f*h_+std::max(44.f,.05f*h_)+12),BottomY(.67f));
  }

  void DrawRowList(float top, float bottom) {
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize,std::max(6.f,.006f*h_));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding,3.f);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg,IM_COL32(0,0,0,0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab,IM_COL32(150,150,150,115));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered,IM_COL32(190,190,190,153));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive,kRed);
    ImGui::SetCursorScreenPos({left_, top});
    const float row_height = std::max(44.f,.066f*h_);
    ImGui::BeginChild("##option-rows", {width_, std::max(row_height,bottom-top)}, ImGuiChildFlags_None,
        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNavInputs);
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
      touch_scrolling_ = sliding_ = false;
    const auto rows = Rows(state_,Catalog(),values_,context_.ctx);
    for (size_t index=0;index<rows.size();++index) DrawRow(rows[index],static_cast<int>(index));
    if (state_.page == Page::kMain && CurrentTabIsJournal()) {
      DrawInlineJournalStats();
      if (journal_tab_scroll_delta_ != 0.f) {
        const float next_y = std::clamp(ImGui::GetScrollY() + journal_tab_scroll_delta_, 0.f,
                                        ImGui::GetScrollMaxY());
        ImGui::SetScrollY(next_y);
        journal_tab_scroll_delta_ = 0.f;
      }
      journal_tab_scroll_y_ = ImGui::GetScrollY();
    } else {
      journal_tab_scroll_y_ = 0.f;
      journal_tab_scroll_delta_ = 0.f;
    }
    const ImGuiIO& io = ImGui::GetIO();
    if (FingerPointer(io) && !sliding_ &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, std::max(12.f, .02f*h_))) {
      touch_scrolling_ = true;
      ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);
    scroll_selection_ = false;
  }

  void DrawTriangle(ImVec2 center, bool right, ImU32 color) {
    const float r = std::max(4.f,.006f*h_);
    const float sign = right ? 1.f : -1.f;
    ImGui::GetWindowDrawList()->AddTriangleFilled({center.x+sign*r,center.y},
        {center.x-sign*r,center.y-r},{center.x-sign*r,center.y+r},color);
  }

  void DrawRestartIcon(ImVec2 center) {
    auto* draw = ImGui::GetWindowDrawList();
    const float radius = std::max(5.f,.008f*h_);
    constexpr float end = 5.5f;
    draw->PathArcTo(center,radius,.5f,end,20);
    draw->PathStroke(kAmber,0,std::max(1.f,.0015f*h_));
    const ImVec2 tip{center.x+std::cos(end)*radius,center.y+std::sin(end)*radius};
    const float r = radius*.55f;
    draw->AddTriangleFilled({tip.x-r,tip.y},{tip.x+r,tip.y},{tip.x,tip.y+r},kAmber);
  }

  void DrawRow(const RowView& row, int index) {
    if (row.setting->id == "game_quality_group") {
      DrawQualityHeading(*row.setting);
      return;
    }
#if defined(__ANDROID__)
    if (DrawPhoneRow(row,index)) return;
#endif
    const ImVec2 pos = ImGui::GetCursorScreenPos();
#if defined(__ANDROID__)
    const float row_height = PhoneRowHeight();
#else
    const float row_height = std::max(44.f,.066f*h_);
#endif
    const float row_width = ImGui::GetContentRegionAvail().x;
    ImGui::PushID(index);
    const float arrow_width = std::max(44.f,.04f*h_);
    if (row.selected) DrawSelection(pos,{row_width,row_height});
    const auto color = row.selected ? IM_COL32_WHITE : kGray;
    const float font = .029f*h_;
    const auto label = Label(*row.setting,context_.ctx.lang);
    const float label_x = pos.x+.022f*h_;
#if defined(__ANDROID__)
    const bool badge = row.selected && row.setting->kind != Kind::kAction && row.setting->kind != Kind::kInfo;
    const float label_y = pos.y+(row_height-font-(badge ? .022f*h_ : 0.f))*.5f;
    const float badge_y = label_y+font+.003f*h_;
#else
    const float label_y = pos.y+(row.selected ? .004f*h_ : (row_height-font)*.5f);
    const float badge_y = pos.y+.038f*h_;
#endif
    const float gap = .02f*h_;
    const float right = pos.x+row_width-arrow_width;
    const float value_start = label_x+row_width*.4f+gap+arrow_width;
    const float value_available = std::max(0.f,right-value_start);
    const auto value = ElideMiddle(row.value_text,value_available,font);
    const float value_width = TextWidth(value,font);
    const float value_x = right-value_width;
    const float arrow_left = value_x-arrow_width;
    const float hit_end = row.can_increase ? right-pos.x : row_width;
    const float row_hit_width = row.can_decrease ? std::max(1.f,arrow_left-pos.x) : hit_end;
    const bool clicked = Hit("##row",pos,{row_hit_width,row_height});
    const bool value_clicked = row.can_decrease && Hit("##value",{value_x,pos.y},
        {std::max(1.f,hit_end-(value_x-pos.x)),row_height});
    const float label_max = std::max(row_width*.4f,arrow_left-label_x-gap);
    auto* draw = ImGui::GetWindowDrawList();
    draw->PushClipRect({label_x,pos.y},{label_x+label_max,pos.y+row_height},true);
    DrawText({label_x,label_y},label,font,row.selectable && !row.disabled ? color : IM_COL32(138,138,138,255));
    draw->PopClipRect();
    DrawText({value_x,pos.y+(row_height-font)*.5f},value,font,
             row.selectable ? color : IM_COL32(176,176,176,255));
    if (row.changed) draw->AddCircleFilled({label_x+std::min(label_max,TextWidth(label,font))+.009f*h_,label_y+.014f*h_},.0035f*h_,kAmber);
    if (row.restart_pending) DrawRestartIcon({label_x+std::min(label_max,TextWidth(label,font))+.028f*h_,label_y+.014f*h_});
    if ((row.setting->kind == Kind::kAction && !row.disabled) || row.setting->kind == Kind::kText)
      DrawTriangle({pos.x+row_width-arrow_width*.5f,pos.y+row_height*.5f},true,color);
    if (row.selected) DrawApplyBadge(*row.setting,{label_x,badge_y});
    if (row.setting->kind == Kind::kNumber) DrawProgress(row,{value_x,pos.y+row_height-.008f*h_},value_width);
    const bool blocked = state_.prompt != Prompt::kNone || !popup_id_.empty();
    if (row.can_decrease) DrawStep(row,index,-1,{arrow_left,pos.y},row_height,blocked);
    if (row.can_increase) DrawStep(row,index,1,{right,pos.y},row_height,blocked);
    if ((clicked || value_clicked) && row.selectable && !blocked)
      ApplyOutcome(Click(state_,index,Catalog(),values_,context_.ctx));
    ImGui::SetCursorScreenPos({pos.x,pos.y+row_height});
    ImGui::Dummy({row_width,0});
    if (row.selected && scroll_selection_) ImGui::SetScrollHereY(.5f);
    ImGui::PopID();
  }

  void DrawQualityHeading(const Setting& setting) {
    const auto pos = ImGui::GetCursorScreenPos();
    const auto width = ImGui::GetContentRegionAvail().x;
    const float height = std::max(38.f, .05f * h_);
    const float inset = .022f * h_;
#if defined(__ANDROID__)
    auto* draw = ImGui::GetWindowDrawList();
    DrawTypewriter(draw, Label(setting, context_.ctx.lang), .028f * h_, pos.x + inset, width - 2 * inset,
                   pos.y + height * .5f, IM_COL32_WHITE, false);
    gears_style::FadedBox(draw, {pos.x + inset, pos.y + height - 2}, {pos.x + width - inset, pos.y + height - 1}, kLine,
                          0.f, width * .6f);
#else
    DrawText({pos.x + inset, pos.y + .012f * h_}, Label(setting, context_.ctx.lang),
             .026f * h_, IM_COL32_WHITE);
    ImGui::GetWindowDrawList()->AddLine({pos.x + inset, pos.y + height - 2},
        {pos.x + width - inset, pos.y + height - 2}, kGray);
#endif
    ImGui::Dummy({width, height});
  }

  void DrawSelection(ImVec2 pos, ImVec2 size) {
    auto* draw = ImGui::GetWindowDrawList();
#if defined(__ANDROID__)
    gears_style::Band(draw, {pos.x, pos.y + 1.f}, {pos.x + size.x, pos.y + size.y - 1.f}, 10.f, size.x * .45f);
#else
    draw->AddRectFilled(pos,{pos.x+size.x,pos.y+size.y},IM_COL32(179,25,27,77));
    draw->AddRectFilled(pos,{pos.x+.006f*h_,pos.y+size.y},kRed);
#endif
  }

  void DrawApplyBadge(const Setting& row, ImVec2 pos) {
    if (row.kind == Kind::kAction || row.kind == Kind::kInfo) return;
    TextId text = TextId::kApplyNow;
    ImU32 color = kGreen;
    if (row.apply == Apply::kNextLevel) { text = TextId::kApplyNextLevel; color = kBlue; }
    if (row.apply == Apply::kRestart) { text = TextId::kApplyRestart; color = kAmber; }
    DrawText(pos,T(text),.018f*h_,color);
  }

  void DrawProgress(const RowView& row, ImVec2 pos, float width) {
    const auto& setting = *row.setting;
    const auto current = values_.Get(setting.id);
    char* end = nullptr;
    const double number = std::strtod(current.c_str(),&end);
    if (end == current.c_str() || setting.max <= setting.min) return;
    width = std::max(width,.08f*h_);
    const float fraction = static_cast<float>(std::clamp((number-setting.min)/(setting.max-setting.min),0.,1.));
    ImGui::GetWindowDrawList()->AddRectFilled(pos,{pos.x+width,pos.y+.002f*h_},IM_COL32(255,255,255,35));
    ImGui::GetWindowDrawList()->AddRectFilled(pos,{pos.x+width*fraction,pos.y+.002f*h_},kRed);
  }

  void DrawStep(const RowView&, int index, int direction, ImVec2 pos, float height, bool blocked) {
    const float width = std::max(44.f,.04f*h_);
    DrawTriangle({pos.x+width*.5f,pos.y+height*.5f},direction>0,kGray);
    if (Hit(direction<0 ? "##decrease" : "##increase",pos,{width,height}) && !blocked)
      ApplyOutcome(Step(state_,index,direction,Catalog(),values_,context_.ctx));
  }

  void DrawHelp() {
    const ImVec2 pos{left_,BottomY(.69f)};
    ImGui::GetWindowDrawList()->AddRectFilled(pos,{left_+width_,BottomY(.79f)},IM_COL32(255,255,255,13));
    PushFont(.024f*h_);
    ImGui::SetCursorScreenPos({left_+.018f*h_,pos.y+.013f*h_});
    ImGui::PushStyleColor(ImGuiCol_Text,IM_COL32(189,189,189,255));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width_-.036f*h_);
    const auto help = CurrentHelp(state_,Catalog(),values_,context_.ctx);
    ImGui::TextUnformatted(help.data(),help.data()+help.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
  }

  void DrawRestart() {
    const auto pending = RestartPending(state_,Catalog(),values_,context_.ctx);
    if (pending.empty()) return;
    std::string text(T(TextId::kRestartBanner));
    for (size_t i=0;i<pending.size();++i) {
      text += i ? ", " : " ";
      text += pending[i];
    }
    PushFont(.019f*h_);
    ImGui::SetCursorScreenPos({left_,BottomY(.806f)});
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX()+width_*.78f);
    ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(kAmber),"%s",text.c_str());
    ImGui::PopTextWrapPos();
#if !defined(__ANDROID__)
    const auto label = context_.ctx.lang == Lang::kEs ? "Reiniciar ahora" : "Restart now";
    ImGui::SetCursorScreenPos({left_+width_*.80f,BottomY(.80f)});
    const bool clicked = DrawButton(label,{width_*.20f,std::max(44.f,.066f*h_)},true);
    if (clicked && !ModalActive()) RunAction("restart_game");
#endif
    ImGui::PopFont();
  }

  bool ModalActive() const { return state_.prompt != Prompt::kNone || !popup_id_.empty(); }

  void DrawFooter() {
    if (device_ == Device::kTouch || device_ == Device::kMouse) {
      DrawPointerFooter();
      return;
    }
    if (device_ == Device::kPad) {
      constexpr std::array<Command,4> commands{Command::kAccept,Command::kBack,Command::kResetRow,Command::kSave};
      const std::array<TextId,4> text{TextId::kHintChange,BackHint(),TextId::kHintDefault,TextId::kHintSave};
      constexpr std::array<const char*,4> pad_keys{"A","B","X","Y"};
      constexpr std::array<ImU32,4> colors{kGreen,IM_COL32(224,80,80,255),IM_COL32(74,144,226,255),IM_COL32(232,196,64,255)};
      const float item_width = width_/4;
      for (size_t i=0;i<commands.size();++i) {
        const ImVec2 pos{left_+item_width*static_cast<float>(i),BottomY(.875f)};
        ImGui::PushID(static_cast<int>(i));
        DrawPadHint(pos,pad_keys[i],T(text[i]),colors[i]);
        if (Hit("##footer",pos,{item_width,std::max(44.f,.055f*h_)}) && !ModalActive()) Dispatch(commands[i]);
        ImGui::PopID();
      }
      return;
    }
    constexpr std::array<Command,4> commands{Command::kAccept,Command::kBack,Command::kResetRow,Command::kSave};
    const std::array<TextId,4> text{TextId::kHintChange,BackHint(),TextId::kHintDefault,TextId::kHintSave};
    constexpr std::array<const char*,4> keys{"Enter","Esc","Del","Ctrl+S"};
    const float item_width = width_/5;
    const ImVec2 move_pos{left_,BottomY(.875f)};
    DrawCap(move_pos,"WASD",.020f*h_);
    DrawText({move_pos.x+TextWidth("WASD",.020f*h_)+.024f*h_,move_pos.y+.004f*h_},
             T(TextId::kHintMove),.022f*h_,kGray);
    Hit("##footer-move",move_pos,{item_width,std::max(44.f,.055f*h_)});
    for (size_t i=0;i<commands.size();++i) {
      const ImVec2 item_pos{left_+item_width*static_cast<float>(i+1),BottomY(.875f)};
      ImGui::PushID(static_cast<int>(i));
      DrawCap(item_pos,keys[i],.020f*h_);
      DrawText({item_pos.x+TextWidth(keys[i],.020f*h_)+.024f*h_,item_pos.y+.004f*h_},T(text[i]),.022f*h_,kGray);
      if (Hit("##footer",item_pos,{item_width,std::max(44.f,.055f*h_)}) && !ModalActive()) Dispatch(commands[i]);
      ImGui::PopID();
    }
  }

  TextId BackHint() const {
    if (launcher_ && state_.page == Page::kMain) return TextId::kHintPlay;
    return state_.page == Page::kMain && state_.touched.empty() ? TextId::kHintClose : TextId::kHintBack;
  }

  float BottomY(float fraction) const {
    return ImGui::GetIO().DisplaySize.y - (1.f-fraction)*h_;
  }

  void DrawPointerFooter() {
    constexpr std::array<Command,3> commands{Command::kSave,Command::kResetRow,Command::kBack};
    const std::array<TextId,3> labels{TextId::kHintSave,TextId::kHintDefault,BackHint()};
    const Command primary = launcher_ ? Command::kBack : Command::kSave;
    const float item_width = width_/4;
    const ImVec2 size{item_width-.008f*h_,std::max(44.f,.055f*h_)};
    PushFont(.024f*h_,true);
    for (size_t i=0;i<commands.size();++i) {
      ImGui::SetCursorScreenPos({left_+item_width*static_cast<float>(i),BottomY(.875f)});
      ImGui::PushID(static_cast<int>(i));
      const bool clicked = DrawButton(std::string(T(labels[i])).c_str(),size,commands[i] == primary);
      ImGui::PopID();
      if (clicked && !ModalActive()) Dispatch(commands[i]);
    }
    ImGui::PopFont();
  }

  void DrawPadHint(ImVec2 pos, const char* key, std::string_view text, ImU32 color) {
    const float radius = .016f*h_;
    const ImVec2 center{pos.x+radius,pos.y+radius};
    ImGui::GetWindowDrawList()->AddCircleFilled(center,radius,color,48);
    DrawCentred(center,key,.022f*h_,IM_COL32(15,15,15,255),true);
    DrawText({pos.x+radius*2+.01f*h_,pos.y+.0055f*h_},text,.023f*h_,kGray);
  }

  bool BeginPanel(const char* id, float width, float height) {
    const auto display = ImGui::GetIO().DisplaySize;
    ImGui::SetNextWindowPos({display.x*.5f,display.y*.5f},ImGuiCond_Always,{.5f,.5f});
    ImGui::SetNextWindowSize({width,std::min(height,display.y*.94f)});
#if defined(__ANDROID__)
    ImGui::PushStyleColor(ImGuiCol_PopupBg,IM_COL32(0,0,0,255));  // a modal window takes this one
    ImGui::PushStyleColor(ImGuiCol_Border,ImVec4(1.f,1.f,1.f,.35f));
#else
    ImGui::PushStyleColor(ImGuiCol_WindowBg,IM_COL32(20,20,20,247));
    ImGui::PushStyleColor(ImGuiCol_Border,ImVec4(1.f,1.f,1.f,.08f));
#endif
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding,{.022f*h_,.022f*h_});
    ImGui::OpenPopup(id);
    const bool visible = ImGui::BeginPopupModal(id,nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_NoSavedSettings);
    if (visible) {
      const auto pos = ImGui::GetWindowPos();
#if defined(__ANDROID__)
      gears_style::FadedBox(ImGui::GetWindowDrawList(), pos, {pos.x + width, pos.y + .006f * h_},
                            IM_COL32(196, 34, 28, 255), width * .4f, width * .4f);
#else
      ImGui::GetWindowDrawList()->AddRectFilled(pos,{pos.x+width,pos.y+.005f*h_},kRed);
#endif
      PushFont(.026f*h_);
    }
    return visible;
  }

  void EndPanel(bool visible) {
    if (visible) { ImGui::PopFont(); ImGui::EndPopup(); }
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(2);
  }

  float PanelTextHeight(std::string_view text, float width) const {
    PushFont(.026f*h_);
    const float height = ImGui::CalcTextSize(text.data(),text.data()+text.size(),false,
        std::max(1.f,width-.044f*h_)).y;
    ImGui::PopFont();
    return height;
  }

  float UnsavedHeight(float width) const {
    return .044f*h_+PanelTextHeight(T(TextId::kUnsavedTitle),width)+
        ImGui::GetStyle().ItemSpacing.y*2+std::max(44.f,.06f*h_);
  }

  float QuitHeight(float width) const {
    float height = .044f*h_+PanelTextHeight(T(TextId::kQuitTitle),width);
    if (!state_.touched.empty()) height += ImGui::GetStyle().ItemSpacing.y+PanelTextHeight(T(TextId::kQuitSavesNote),width);
    return height+ImGui::GetStyle().ItemSpacing.y*2+std::max(44.f,.06f*h_);
  }

  float KeyboardHeight(float available) const {
    const auto& style = ImGui::GetStyle();
    const float minimum_width = 44.f*10+style.ItemSpacing.x*9;
    const float scrollbar = minimum_width > available ? style.ScrollbarSize : 0.f;
    return std::max(44.f,.062f*h_)*5+style.ItemSpacing.y*4+scrollbar;
  }

  float EditorHeight(float width, bool osk) const {
    const auto* setting = FindSetting(popup_id_);
    const auto title = capture_ ? T(TextId::kPressAKey) :
        setting ? Label(*setting,context_.ctx.lang) : T(TextId::kTitle);
    const auto& style = ImGui::GetStyle();
    float height = .044f*h_+PanelTextHeight(title,width)+style.ItemSpacing.y+
        std::max(44.f,.055f*h_);
    if (capture_) return height;
    height += std::max(44.f,.026f*h_+style.FramePadding.y*2)+style.ItemSpacing.y;
    if (osk) height += KeyboardHeight(width-.044f*h_)+style.ItemSpacing.y;
    return height;
  }

  void DrawUnsaved() {
    const float width = std::min(width_,.95f*h_);
    const bool visible = BeginPanel("##unsaved-options",width,UnsavedHeight(width));
    if (visible) {
      if (state_.prompt != Prompt::kUnsaved) {
        ImGui::CloseCurrentPopup();
        EndPanel(visible);
        return;
      }
      const auto title = T(TextId::kUnsavedTitle);
      ImGui::TextWrapped("%.*s",static_cast<int>(title.size()),title.data());
      ImGui::Spacing();
      constexpr std::array<TextId,3> labels{TextId::kUnsavedSave,TextId::kUnsavedDiscard,TextId::kUnsavedCancel};
      for (int i=0;i<3;++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        const bool clicked = DrawButton(std::string(T(labels[i])).c_str(),
            {ImGui::GetWindowWidth()/3-.025f*h_,std::max(44.f,.06f*h_)},state_.prompt_choice == i);
        ImGui::PopID();
        if (clicked) { state_.prompt_choice=i; Dispatch(Command::kAccept); }
      }
      if (state_.prompt != Prompt::kUnsaved || !open_) ImGui::CloseCurrentPopup();
    }
    EndPanel(visible);
  }

  void DrawQuit() {
    const float width = std::min(width_,.95f*h_);
    const bool visible = BeginPanel("##quit-options",width,QuitHeight(width));
    if (visible) {
      if (state_.prompt != Prompt::kQuit) {
        ImGui::CloseCurrentPopup();
        EndPanel(visible);
        return;
      }
      const auto title = T(TextId::kQuitTitle);
      ImGui::TextWrapped("%.*s",static_cast<int>(title.size()),title.data());
      if (!state_.touched.empty()) {
        ImGui::Spacing();
        const auto note = T(TextId::kQuitSavesNote);
        ImGui::TextWrapped("%.*s",static_cast<int>(note.size()),note.data());
      }
      ImGui::Spacing();
      constexpr std::array<TextId,2> labels{TextId::kQuitConfirm,TextId::kQuitCancel};
      for (int i=0;i<2;++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        const bool clicked = DrawButton(std::string(T(labels[i])).c_str(),
            {ImGui::GetWindowWidth()/2-.025f*h_,std::max(44.f,.06f*h_)},state_.prompt_choice == i);
        ImGui::PopID();
        if (clicked) { state_.prompt_choice=i; Dispatch(Command::kAccept); }
      }
      if (state_.prompt != Prompt::kQuit || !open_) ImGui::CloseCurrentPopup();
    }
    EndPanel(visible);
  }

  void DrawResetPrompt() {
    DrawConfirm("##reset-options",Prompt::kReset,TextId::kResetTitle,TextId::kResetNote,TextId::kResetConfirm);
  }
  void DrawDeleteShadersPrompt() {
    DrawConfirm("##delete-shaders",Prompt::kDeleteShaders,TextId::kDeleteShadersTitle,TextId::kDeleteShadersNote,
                TextId::kDeleteShadersConfirm);
  }

  void DrawConfirm(const char* id, Prompt prompt, TextId title, TextId note, TextId confirm) {
    const float width = std::min(width_,1.05f*h_);
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    const float height = .044f*h_+PanelTextHeight(T(title),width)+gap+
        PanelTextHeight(T(note),width)+gap*2+std::max(44.f,.06f*h_);
    const bool visible = BeginPanel(id,width,height);
    if (visible) {
      if (state_.prompt != prompt) {
        ImGui::CloseCurrentPopup();
        EndPanel(visible);
        return;
      }
      for (const auto text : {T(title), T(note)})
        ImGui::TextWrapped("%.*s",static_cast<int>(text.size()),text.data());
      ImGui::Spacing();
      const std::array<TextId,2> labels{confirm,TextId::kQuitCancel};
      for (int i=0;i<2;++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        const bool clicked = DrawButton(std::string(T(labels[i])).c_str(),
            {ImGui::GetWindowWidth()/2-.025f*h_,std::max(44.f,.06f*h_)},state_.prompt_choice == i);
        ImGui::PopID();
        if (clicked) { state_.prompt_choice=i; Dispatch(Command::kAccept); }
      }
      if (state_.prompt != prompt || !open_) ImGui::CloseCurrentPopup();
    }
    EndPanel(visible);
  }

  std::string RestartNames() const {
    std::string names;
    for (const auto& label : PendingLabels()) names += (names.empty() ? "" : ", ") + label;
    return names;
  }

  void DrawRestartPrompt() {
    const float width = std::min(width_,1.05f*h_);
    const std::string names = RestartNames();
    const float gap = ImGui::GetStyle().ItemSpacing.y;
    const float height = .044f*h_+PanelTextHeight(T(TextId::kRestartTitle),width)+gap+
        PanelTextHeight(names,width)+gap+PanelTextHeight(T(TextId::kRestartNote),width)+gap*2+
        std::max(44.f,.06f*h_);
    const bool visible = BeginPanel("##restart-options",width,height);
    if (visible) {
      if (state_.prompt != Prompt::kRestart) {
        ImGui::CloseCurrentPopup();
        EndPanel(visible);
        return;
      }
      const auto title = T(TextId::kRestartTitle);
      ImGui::TextWrapped("%.*s",static_cast<int>(title.size()),title.data());
      ImGui::PushStyleColor(ImGuiCol_Text,ImGui::ColorConvertU32ToFloat4(kAmber));
      ImGui::TextWrapped("%s",names.c_str());
      ImGui::PopStyleColor();
      const auto note = T(TextId::kRestartNote);
      ImGui::TextWrapped("%.*s",static_cast<int>(note.size()),note.data());
      ImGui::Spacing();
      constexpr std::array<TextId,2> labels{TextId::kRestartNow,TextId::kRestartLater};
      for (int i=0;i<2;++i) {
        if (i) ImGui::SameLine();
        ImGui::PushID(i);
        const bool clicked = DrawButton(std::string(T(labels[i])).c_str(),
            {ImGui::GetWindowWidth()/2-.025f*h_,std::max(44.f,.06f*h_)},state_.prompt_choice == i);
        ImGui::PopID();
        if (clicked) { state_.prompt_choice=i; Dispatch(Command::kAccept); }
      }
      if (state_.prompt != Prompt::kRestart || !open_) ImGui::CloseCurrentPopup();
    }
    EndPanel(visible);
  }

  void BeginEditor(const std::string& id, bool capture) {
    const auto* setting = FindSetting(id);
    if (!setting) return;
    popup_id_ = id;
    capture_ = capture;
    popup_focus_ = true;
    popup_frame_ = ImGui::GetFrameCount();
    const auto value = values_.Get(id);
    buffer_.assign(std::max(size_t{1},setting->max_length)+1,0);
    if (!capture) std::memcpy(buffer_.data(),value.data(),std::min(value.size(),buffer_.size()-1));
    popup_pad_.Reset(pad_);
    keyboard_gates_ = {};
    keyboard_row_ = keyboard_col_ = 0;
    shift_ = false;
    symbols_ = false;
    pending_edits_.clear();
    show_keyboard_ = device_ == Device::kPad;
  }

  void FinishEditor(bool accept) {
    FlushEdits();
    if (accept && !capture_) CommitText(state_,popup_id_,buffer_.data(),Catalog(),values_);
    popup_id_.clear();
    Refresh();
    reader_.Reset(pad_);
    ImGui::CloseCurrentPopup();
  }

  void DrawEditor() {
    if (popup_id_.empty()) return;
    if (device_ == Device::kPad) show_keyboard_ = true;
    const bool osk = !capture_ && show_keyboard_;
    const float width = std::min(width_,1.12f*h_);
    const bool visible = BeginPanel("##options-editor",width,EditorHeight(width,osk));
    if (visible) {
      if (capture_) DrawCapture();
      else DrawTextEditor(osk);
    }
    EndPanel(visible);
  }

  void DrawCapture() {
    const auto text = T(TextId::kPressAKey);
    ImGui::TextWrapped("%.*s",static_cast<int>(text.size()),text.data());
    if (DrawButton(std::string(T(TextId::kEditTextCancel)).c_str(),
        {ImGui::GetContentRegionAvail().x,std::max(44.f,.055f*h_)})) {
      FinishEditor(false);
      return;
    }
    const auto commands = popup_pad_.Update(pad_,NowMs());
    if (std::find(commands.begin(),commands.end(),Command::kBack) != commands.end() ||
        ImGui::IsKeyPressed(ImGuiKey_Escape,false)) { FinishEditor(false); return; }
    if (ImGui::GetFrameCount() == popup_frame_) return;
    const auto key = CapturedKey();
    if (key.empty()) return;
    CommitKey(state_,popup_id_,key,Catalog(),values_);
    FinishEditor(false);
  }

  std::string CapturedKey() {
    for (int key=ImGuiKey_NamedKey_BEGIN;key<ImGuiKey_GamepadStart;++key) {
      const auto imgui_key = static_cast<ImGuiKey>(key);
      if (!ImGui::IsKeyPressed(imgui_key,false)) continue;
      const auto vk = KeyToVirtualKey(imgui_key);
      if (vk != rex::ui::VirtualKey::kNone) return rex::ui::VirtualKeyToString(vk);
    }
    constexpr std::array<const char*,3> mouse{"LMB","RMB","MMB"};
    for (int button=0;button<3;++button) if (ImGui::IsMouseClicked(button)) return mouse[button];
    return {};
  }

  void DrawTextEditor(bool osk) {
    const auto* setting = FindSetting(popup_id_);
    if (!setting) { FinishEditor(false); return; }
    const auto label = Label(*setting,context_.ctx.lang);
    ImGui::TextWrapped("%.*s",static_cast<int>(label.size()),label.data());
    ImGui::SetNextItemWidth(-1);
    if (popup_focus_) { ImGui::SetKeyboardFocusHere(); popup_focus_ = false; }
    ImGui::PushStyleColor(ImGuiCol_TextSelectedBg,ImVec4(179.f/255.f,25.f/255.f,27.f/255.f,.55f));
    ImGui::PushStyleColor(ImGuiCol_FrameBg,ImVec4(1.f,1.f,1.f,.10f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgHovered,ImVec4(1.f,1.f,1.f,.14f));
    ImGui::PushStyleColor(ImGuiCol_FrameBgActive,ImVec4(1.f,1.f,1.f,.18f));
    const auto padding = ImGui::GetStyle().FramePadding;
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding,
        ImVec2(padding.x,std::max(padding.y,(44.f-ImGui::GetFontSize())*.5f)));
    const bool accepted = ImGui::InputText("##option-text",buffer_.data(),buffer_.size(),
        ImGuiInputTextFlags_EnterReturnsTrue|ImGuiInputTextFlags_CallbackAlways,EditCallback,this);
    ImGui::PopStyleVar();
    ImGui::PopStyleColor(4);
    if (!ImGui::IsItemActive()) FlushEdits();
    if (accepted) {
      FinishEditor(true); return;
    }
    if (ImGui::IsKeyPressed(ImGuiKey_Escape,false)) { FinishEditor(false); return; }
    if (osk) { ReadKeyboardPad(); if (popup_id_.empty()) return; DrawKeyboard(); }
    else ReadEditorPad();
    if (popup_id_.empty()) return;
    DrawEditorButtons();
  }

  void ReadEditorPad() {
    for (const auto command : popup_pad_.Update(pad_,NowMs())) {
      if (command == Command::kBack) { FinishEditor(false); return; }
      if (command == Command::kSave) { FinishEditor(true); return; }
    }
  }

  void DrawEditorButtons() {
    const auto size = ImVec2{ImGui::GetContentRegionAvail().x*.48f,std::max(44.f,.055f*h_)};
    if (DrawButton(std::string(T(TextId::kEditTextOk)).c_str(),size)) { FinishEditor(true); return; }
    ImGui::SameLine();
    if (DrawButton(std::string(T(TextId::kEditTextCancel)).c_str(),size)) FinishEditor(false);
  }

  int KeyboardColumns() const { return keyboard_row_ == 4 ? 4 : static_cast<int>(KeyboardRows()[keyboard_row_].size()); }

  const std::array<std::string_view,4>& KeyboardRows() const {
    static constexpr std::array<std::string_view,4> rows{"1234567890","qwertyuiop","asdfghjkl.","zxcvbnm-_:"};
    static constexpr std::array<std::string_view,4> symbols{
        "!@#$%^&*()",",./\\;:=+-_","'\"?[]{}<>|","~`"};
    return symbols_ ? symbols : rows;
  }

  void ReadKeyboardPad() {
    const auto now = NowMs();
    const std::array<bool,4> held{(pad_.buttons&1)!=0 || pad_.ly>.5f,
        (pad_.buttons&2)!=0 || pad_.ly<-.5f,(pad_.buttons&4)!=0 || pad_.lx<-.5f,
        (pad_.buttons&8)!=0 || pad_.lx>.5f};
    if (keyboard_gates_[0].Update(held[0],now)) keyboard_row_=(keyboard_row_+4)%5;
    if (keyboard_gates_[1].Update(held[1],now)) keyboard_row_=(keyboard_row_+1)%5;
    keyboard_col_=std::min(keyboard_col_,KeyboardColumns()-1);
    if (keyboard_gates_[2].Update(held[2],now)) keyboard_col_=(keyboard_col_+KeyboardColumns()-1)%KeyboardColumns();
    if (keyboard_gates_[3].Update(held[3],now)) keyboard_col_=(keyboard_col_+1)%KeyboardColumns();
    for (const auto command : popup_pad_.Update(pad_,now)) {
      if (command == Command::kBack) { FinishEditor(false); return; }
      if (command == Command::kSave) { FinishEditor(true); return; }
      if (command == Command::kResetRow) pending_edits_.push_back({true,{}});
      if (command == Command::kAccept) TypeKeyboardKey(keyboard_row_,keyboard_col_);
      if (popup_id_.empty()) return;
    }
  }

  std::string KeyboardLabel(int row, int col) const {
    if (row < 4) {
      char c = KeyboardRows()[row][col];
      if (shift_ && c >= 'a' && c <= 'z') c -= 'a'-'A';
      return std::string(1,c);
    }
    switch (col) {
      case 0: return "Shift";
      case 1: return context_.ctx.lang == Lang::kEs ? "Espacio" : "Space";
      case 2: return context_.ctx.lang == Lang::kEs ? "Borrar" : "Delete";
      default: return symbols_ ? "[ABC]" : "[Symbols]";
    }
  }

  void TypeKeyboardKey(int row, int col) {
    if (row < 4) { AppendText(KeyboardLabel(row,col)); return; }
    if (col == 0) { shift_ = !shift_; return; }
    if (col == 1) { AppendText(" "); return; }
    if (col == 2) pending_edits_.push_back({true,{}});
    if (col == 3) symbols_ = !symbols_;
  }

  void AppendText(std::string_view text) {
    pending_edits_.push_back({false,std::string(text)});
  }

  void AppendBuffer(std::string_view text) {
    const auto length = std::strlen(buffer_.data());
    if (length+text.size() >= buffer_.size()) return;
    std::memcpy(buffer_.data()+length,text.data(),text.size());
    buffer_[length+text.size()] = 0;
  }

  void FlushEdits() {
    for (const auto& edit : pending_edits_) {
      if (edit.erase) DeleteLastCharacter(buffer_);
      else AppendBuffer(edit.text);
    }
    pending_edits_.clear();
  }

  static int EditCallback(ImGuiInputTextCallbackData* data) {
    auto& self = *static_cast<OptionsOverlay*>(data->UserData);
    for (const auto& edit : self.pending_edits_) {
      if (edit.erase) {
        int end = data->BufTextLen;
        if (!end) continue;
        int start = end-1;
        while (start && (static_cast<unsigned char>(data->Buf[start]) & 0xc0) == 0x80) --start;
        data->DeleteChars(start,end-start);
      } else data->InsertChars(data->BufTextLen,edit.text.c_str());
    }
    self.pending_edits_.clear();
    return 0;
  }

  void DrawKeyboard() {
    const float available = ImGui::GetContentRegionAvail().x;
    const float spacing = ImGui::GetStyle().ItemSpacing.x;
    const float key_width = std::max(44.f,(available-spacing*9)/10);
    const float keyboard_width = key_width*10+spacing*9;
    const float height = std::max(44.f,.062f*h_);
    ImGui::BeginChild("##options-keyboard",{available,KeyboardHeight(available)},ImGuiChildFlags_None,
        ImGuiWindowFlags_HorizontalScrollbar);
    for (int row=0;row<5;++row) {
      const int columns = row==4 ? 4 : static_cast<int>(KeyboardRows()[row].size());
      const float width = (keyboard_width-spacing*(columns-1))/columns;
      for (int col=0;col<columns;++col) {
        if (col) ImGui::SameLine();
        ImGui::PushID(row*16+col);
        const bool selected = keyboard_row_ == row && keyboard_col_ == col;
        const bool clicked = DrawButton(KeyboardLabel(row,col).c_str(),{width,height},selected);
        if (selected && device_ == Device::kPad) {
          ImGui::SetScrollHereX(.5f);
          ImGui::SetScrollHereY(.5f);
        }
        ImGui::PopID();
        if (clicked) TypeKeyboardKey(row,col);
        if (popup_id_.empty()) { ImGui::EndChild(); return; }
      }
    }
    ImGui::EndChild();
  }

#if !defined(__ANDROID__)
  void DrawUpdateNotice(const ImGuiIO& io, int64_t now) {
    const bool update_checks = rex::cvar::Query<bool>("gow2_update_check");
    if (!update_checks && !ready_notice_active_) update_notice_until_ = 0;
    if (update_checks && update::TakeNotice()) {
      const auto snapshot = update::GetSnapshot();
      const bool spanish = MenuLang() == Lang::kEs;
      update_notice_ = (spanish ? "Actualización disponible: " : "Update available: ") +
          snapshot.release.tag + (spanish ? " — Opciones > Opciones de PC > Sistema" :
                                            " — Options > PC Options > System");
      update_notice_until_ = now + 8000;
      ready_notice_active_ = false;
    }
    MaybeStartAutomaticInstall();
    MaybeShowReadyNotice(now);
    const auto remaining = update_notice_until_ - now;
    if (remaining <= 0 || update_notice_.empty()) return;
    const float alpha = std::min(1.f,static_cast<float>(remaining)/500.f);
    ImGui::SetNextWindowPos({io.DisplaySize.x*.96f,io.DisplaySize.y*.04f},ImGuiCond_Always,{1,0});
    ImGui::SetNextWindowBgAlpha(.95f*alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,alpha);
    ImGui::Begin("##update-notice",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|
        ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing);
    PushFont(.024f*io.DisplaySize.y*MenuScale());
    ImGui::TextUnformatted(update_notice_.c_str());
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleVar();
  }
#endif

  void DrawToast(const ImGuiIO& io) {
    const auto remaining = toast_until_ - NowMs();
    if (remaining <= 0 || toast_.empty()) return;
    const float alpha = std::min(1.f,static_cast<float>(remaining)/500.f);
    ImGui::SetNextWindowPos({io.DisplaySize.x*.96f,io.DisplaySize.y*.96f},ImGuiCond_Always,{1,1});
    ImGui::SetNextWindowBgAlpha(.95f*alpha);
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha,alpha);
    ImGui::Begin("##options-toast",nullptr,ImGuiWindowFlags_NoDecoration|ImGuiWindowFlags_AlwaysAutoResize|
        ImGuiWindowFlags_NoInputs|ImGuiWindowFlags_NoSavedSettings|ImGuiWindowFlags_NoFocusOnAppearing);
    PushFont(.024f*io.DisplaySize.y*MenuScale());
    ImGui::TextUnformatted(toast_.c_str());
    ImGui::PopFont();
    ImGui::End();
    ImGui::PopStyleVar();
  }

  std::string KeyboardBackLabel() const {
    std::string value = rex::cvar::Query<std::string>("keybind_back");
    if (value.empty()) value = "Tab";
    const size_t comma = value.find(',');
    if (comma != std::string::npos) value.resize(comma);
    if (value.empty()) value = "Tab";
    return "[" + value + "]";
  }

  void DrawCineHint(const ImGuiIO& io) {
    if (!rex::cvar::Query<bool>("gow2_skip_hint")) return;
    const uint64_t now = rex::chrono::Clock::QueryHostUptimeMillis();
    int pad_type = 0;
    const uint64_t last_input = std::max(LastKeyboardMouseActivityMs(), LastPadActivityMs(&pad_type));
    const CineNow game = CurrentCinematic();
    const cine_hint::Hint hint = cine_hint::NextHint(
        {game.cinematic, game.host, now, last_input}, &cine_state_);
    if (hint == cine_hint::Hint::kNone) return;
    std::string text;
    if (hint == cine_hint::Hint::kSkip) {
      const auto device = CurrentPromptDevice();
      const std::string key = device == prompt_device::Device::kKeyboard
                                  ? KeyboardBackLabel()
                                  : "[" + std::string(cine_hint::PadKeyLabel(static_cast<int>(device))) + "]";
      text = key + "  " + std::string(T(TextId::kCineSkip));
    } else {
      text = T(TextId::kCineHostOnly);
    }
    ImGui::SetNextWindowPos({io.DisplaySize.x * .96f, io.DisplaySize.y * .90f}, ImGuiCond_Always,
                            {1, 1});
    ImGui::SetNextWindowBgAlpha(.75f);
    ImGui::Begin("##cine-hint", nullptr,
                 ImGuiWindowFlags_NoInputs | ImGuiWindowFlags_NoDecoration |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoFocusOnAppearing);
    PushFont(.024f * io.DisplaySize.y * MenuScale());
    ImGui::TextUnformatted(text.c_str());
    ImGui::PopFont();
    ImGui::End();
  }

  CvarValues values_;
  OwnedContext context_;
  State state_;
  cine_hint::HintState cine_state_;
  PadReader reader_;
  PadReader popup_pad_;
  PadSample pad_{};
  PadSample previous_pad_{};
  uint16_t coop_previous_buttons_ = 0;
  bool coop_previous_valid_ = false;
  std::array<RepeatGate,4> keyboard_gates_{};
  bool touch_ = false;
  bool open_ = false;
  bool releasing_ = false;
  int64_t release_deadline_ = 0;
  bool focus_ = false;
  bool scroll_selection_ = false;
  bool touch_scrolling_ = false;
  bool sliding_ = false;
  int64_t last_input_ms_ = 0;
  bool capture_ = false;
  bool popup_focus_ = false;
  bool shift_ = false;
  bool symbols_ = false;
  bool host_pending_ = false;
#ifdef _WIN32
  uint64_t texture_builds_seen_ = 0;
#endif
  bool launcher_ = false;
  bool notify_game_ = false;
  std::function<void()> play_;
  std::function<void()> quit_;
  std::optional<std::string> closed_host_original_;
  bool show_keyboard_ = false;
  bool retire_popups_ = false;
  OpenSource source_ = OpenSource::kShortcut;
  Device device_ = Device::kKeyboard;
  std::string popup_id_;
  std::vector<char> buffer_;
  struct TextEdit { bool erase; std::string text; };
  std::vector<TextEdit> pending_edits_;
  int popup_frame_ = 0;
  int keyboard_row_ = 0;
  int keyboard_col_ = 0;
  float h_ = 1080;
  float width_ = 0;
  float left_ = 0;
  struct JournalAchievement {
    rex::system::AchievementInfo info;
    std::string description;
    bool unlocked = false;
  };

  enum class JournalView : uint8_t { kNone, kAchievements, kCollectibles };

  bool CurrentTabIsJournal() const {
    const auto tabs = VisibleTabs(Catalog(), values_, context_.ctx);
    return state_.tab >= 0 && state_.tab < static_cast<int>(tabs.size()) && tabs[state_.tab] == Tab::kJournal;
  }

  void DrawInlineJournalStats() {
    if (journal_stats_.empty()) return;
    const bool es = context_.ctx.lang == Lang::kEs;
    auto* draw = ImGui::GetWindowDrawList();
    const float w = ImGui::GetContentRegionAvail().x;
    const float hdr_font = .022f * h_;
    const float row_font = .025f * h_;
    const float row_h = std::max(34.f, .048f * h_);

    ImGui::Dummy({w, 12.f});
    const ImVec2 hp = ImGui::GetCursorScreenPos();
    const char* hdr = es ? "ESTADÍSTICAS DEL JUEGO" : "GAME STATISTICS";
    DrawText({hp.x + .022f * h_, hp.y}, hdr, hdr_font, kAmber, true);
    gears_style::FadedBox(draw, {hp.x, hp.y + hdr_font + 6.f}, {hp.x + w, hp.y + hdr_font + 7.f}, kLine, 8.f, w * .5f);
    ImGui::SetCursorScreenPos({hp.x, hp.y + hdr_font + 12.f});
    ImGui::Dummy({w, 0.f});

    for (size_t i = 0; i < journal_stats_.size(); ++i) {
      const auto& st = journal_stats_[i];
      const ImVec2 pos = ImGui::GetCursorScreenPos();
      if ((i & 1) == 0) {
        draw->AddRectFilled(pos, {pos.x + w, pos.y + row_h}, IM_COL32(255, 255, 255, 10), 3.f);
      }
      const std::string& lbl = es ? st.label_es : st.label_en;
      const float ty = pos.y + (row_h - row_font) * .5f;
      DrawText({pos.x + .022f * h_, ty}, lbl, row_font, kGray);
      const float vw = TextWidth(st.value, row_font, true);
      DrawText({pos.x + w - vw - 16.f, ty}, st.value, row_font, kAmber, true);
      ImGui::SetCursorScreenPos({pos.x, pos.y + row_h + 2.f});
      ImGui::Dummy({w, 0.f});
    }
  }

  void DrawCollectibleIcon(ImDrawList* draw, ImVec2 min, float size, std::string_view id, bool found) {
    const ImVec2 max{min.x + size, min.y + size};
    const ImVec2 c{min.x + size * .5f, min.y + size * .5f};
    const ImU32 bg = found ? IM_COL32(44, 14, 14, 255) : IM_COL32(24, 24, 26, 255);
    const ImU32 border = found ? IM_COL32(190, 52, 42, 220) : IM_COL32(70, 70, 76, 180);
    const ImU32 fg = found ? kAmber : IM_COL32(110, 112, 118, 255);
    const ImU32 fg2 = found ? kWhite : IM_COL32(84, 86, 92, 255);
    draw->AddRectFilled(min, max, bg, 4.f);
    draw->AddRect(min, max, border, 4.f, 0, 1.2f);

    if (id.find("COGTag") != std::string_view::npos) {
      // COG Tag silhouette + Gears cog emblem
      const float rx = size * .30f, ry = size * .22f;
      draw->AddRectFilled({c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, found ? IM_COL32(165, 165, 175, 255) : IM_COL32(75, 78, 84, 255), 4.f);
      draw->AddCircleFilled({c.x - rx + 4.f, c.y}, 2.2f, bg);
      gears_style::Cog(draw, {c.x + 2.f, c.y}, size * .18f, 0.f);
    } else if (id.find("Locust") != std::string_view::npos || id.find("Kantus") != std::string_view::npos ||
               id.find("Worm") != std::string_view::npos || id.find("Tablet") != std::string_view::npos ||
               id.find("Finger") != std::string_view::npos || id.find("Nexis") != std::string_view::npos ||
               id.find("Palace") != std::string_view::npos) {
      // Locust artifact / emblem diamond
      const float r = size * .30f;
      draw->AddQuadFilled({c.x, c.y - r}, {c.x + r * .85f, c.y}, {c.x, c.y + r}, {c.x - r * .85f, c.y},
                          found ? IM_COL32(158, 28, 24, 255) : IM_COL32(62, 62, 68, 255));
      draw->AddQuad({c.x, c.y - r}, {c.x + r * .85f, c.y}, {c.x, c.y + r}, {c.x - r * .85f, c.y}, fg, 1.5f);
      draw->AddCircleFilled(c, size * .09f, fg);
    } else if (id.find("Journal") != std::string_view::npos || id.find("Jornal") != std::string_view::npos ||
               id.find("Log") != std::string_view::npos || id.find("File") != std::string_view::npos) {
      // Book / journal icon
      const float rx = size * .24f, ry = size * .30f;
      draw->AddRectFilled({c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, found ? IM_COL32(110, 62, 34, 255) : IM_COL32(58, 58, 64, 255), 2.f);
      draw->AddRect({c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, fg, 2.f);
      draw->AddLine({c.x - rx + 4.f, c.y - ry}, {c.x - rx + 4.f, c.y + ry}, fg, 1.5f);
      draw->AddLine({c.x - rx + 8.f, c.y - 4.f}, {c.x + rx - 4.f, c.y - 4.f}, fg2, 1.4f);
      draw->AddLine({c.x - rx + 8.f, c.y + 2.f}, {c.x + rx - 6.f, c.y + 2.f}, fg2, 1.4f);
    } else {
      // Newspaper / document / memo icon
      const float rx = size * .24f, ry = size * .30f;
      draw->AddRectFilled({c.x - rx, c.y - ry}, {c.x + rx, c.y + ry}, found ? IM_COL32(215, 206, 190, 255) : IM_COL32(72, 74, 80, 255), 2.f);
      draw->AddRectFilled({c.x - rx + 3.f, c.y - ry + 4.f}, {c.x + rx - 3.f, c.y - ry + 9.f}, found ? kRed : IM_COL32(48, 48, 54, 255));
      for (int ln = 0; ln < 3; ++ln) {
        const float ly = c.y - 2.f + ln * 5.f;
        draw->AddLine({c.x - rx + 3.f, ly}, {c.x + rx - 4.f, ly}, IM_COL32(45, 45, 50, 220), 1.4f);
      }
    }
  }

  void DrawAchievementIcon(ImDrawList* draw, ImVec2 min, float size, const JournalAchievement& a) {
    const ImVec2 max{min.x + size, min.y + size};
    const ImU32 border = a.unlocked ? kAmber : IM_COL32(70, 70, 76, 180);
    draw->AddRectFilled(min, max, IM_COL32(24, 24, 26, 255), 4.f);
    rex::ui::ImmediateTexture* icon = achievement_icons_ ? achievement_icons_->GetIcon(a.info) : nullptr;
    if (icon) {
      const ImU32 tint = a.unlocked ? IM_COL32(255, 255, 255, 255) : IM_COL32(100, 100, 100, 160);
      draw->AddImage(reinterpret_cast<ImTextureID>(icon), {min.x + 2.f, min.y + 2.f}, {max.x - 2.f, max.y - 2.f},
                     {0.f, 0.f}, {1.f, 1.f}, tint);
    } else {
      const ImVec2 c{min.x + size * .5f, min.y + size * .5f};
      gears_style::Cog(draw, c, size * .30f, 0.f);
    }
    draw->AddRect(min, max, border, 4.f, 0, a.unlocked ? 1.5f : 1.0f);
  }

  void OpenAchievementsView() {
    journal_achievements_.clear();
    journal_earned_gs_ = 0;
    journal_total_gs_ = 0;
    journal_unlocked_ = 0;
    auto* runtime = rex::Runtime::instance();
    if (!achievement_icons_ && runtime && imgui_drawer() && imgui_drawer()->immediate_drawer()) {
      achievement_icons_ =
          std::make_unique<rex::ui::AchievementIconCache>(imgui_drawer()->immediate_drawer(), runtime);
    }
    auto* ks = runtime ? runtime->kernel_state() : nullptr;
    if (ks) {
      auto& mgr = ks->achievements();
      for (const auto& a : mgr.ListAchievements()) {
        const bool unlocked = mgr.IsUnlocked(a.id);
        journal_total_gs_ += static_cast<int>(a.gamerscore);
        if (unlocked) {
          ++journal_unlocked_;
          journal_earned_gs_ += static_cast<int>(a.gamerscore);
        }
        JournalAchievement item;
        item.info = a;
        item.description = unlocked ? a.description : a.unachieved_description;
        if (item.description.empty()) item.description = unlocked ? a.unachieved_description : a.description;
        item.unlocked = unlocked;
        journal_achievements_.push_back(std::move(item));
      }
    }
    journal_selected_ = 0;
    journal_scroll_ = true;
    journal_view_ = JournalView::kAchievements;
  }

  void OpenCollectiblesView() {
    std::string game_dir = rex::cvar::GetFlagByName("game_data_root");
    if (game_dir.empty()) game_dir = rex::cvar::GetFlagByName("game");
    const bool spanish = context_.ctx.lang == Lang::kEs;
    journal_collectibles_ =
        collectibles::Load(std::filesystem::path(game_dir), values_.paths().user_data_root, spanish);
    journal_found_ = 0;
    for (const auto& c : journal_collectibles_) {
      if (c.found) ++journal_found_;
    }
    journal_selected_ = 0;
    journal_scroll_ = true;
    journal_view_ = JournalView::kCollectibles;
  }

  int JournalCount() const {
    if (journal_view_ == JournalView::kAchievements) return static_cast<int>(journal_achievements_.size());
    if (journal_view_ == JournalView::kCollectibles) return static_cast<int>(journal_collectibles_.size());
    return 0;
  }

  void HandleJournalCommand(Command command) {
    if (command == Command::kBack) {
      journal_view_ = JournalView::kNone;
      return;
    }
    if (command == Command::kTabPrev || command == Command::kTabNext) {
      if (journal_view_ == JournalView::kAchievements) OpenCollectiblesView();
      else if (context_.ctx.game_running) OpenAchievementsView();
      return;
    }
    const int count = JournalCount();
    if (count <= 0) return;
    if (command == Command::kUp) {
      journal_selected_ = (journal_selected_ + count - 1) % count;
      journal_scroll_ = true;
      journal_details_reset_scroll_ = true;
    } else if (command == Command::kDown) {
      journal_selected_ = (journal_selected_ + 1) % count;
      journal_scroll_ = true;
      journal_details_reset_scroll_ = true;
    }
  }

  void DrawJournalView(const ImGuiIO& io, bool phone) {
    auto* draw = ImGui::GetWindowDrawList();
    CoverScreen(draw, phone ? IM_COL32(0, 0, 0, 255) : IM_COL32(0, 0, 0, 235));
    const bool es = context_.ctx.lang == Lang::kEs;
    const bool is_ach = journal_view_ == JournalView::kAchievements;
    const float edge = phone ? std::max(24.f, .045f * io.DisplaySize.x) : left_;
    const float w = phone ? (io.DisplaySize.x - edge * 2.f) : width_;
    const float top_y = phone ? 12.f : .04f * h_;
    const float title_font = phone ? .034f * h_ : .042f * h_;
    const float body_font = phone ? .024f * h_ : .025f * h_;
    const float small_font = phone ? .020f * h_ : .020f * h_;
    const float header_h = std::max(40.f, title_font + 14.f);

    // Back button + title on the left.
    const std::string_view title = is_ach ? (es ? "Logros" : "Achievements")
                                          : (es ? "Coleccionables" : "Collectibles");
    if (Hit("##journal-back", {edge, top_y}, {std::max(140.f, TextWidth(title, title_font, true) + 38.f), header_h})) {
      journal_view_ = JournalView::kNone;
      return;
    }
    DrawTriangle({edge + 12.f, top_y + header_h * .5f}, false, kWhite);
    DrawText({edge + 28.f, top_y + (header_h - title_font) * .5f}, title, title_font, kWhite, true);

    // Switch button on the right (Achievements <-> Collectibles).
    const bool can_switch = is_ach || context_.ctx.game_running;
    const std::string_view other_label = is_ach ? (es ? "Coleccionables" : "Collectibles")
                                                : (es ? "Logros" : "Achievements");
    const float switch_w = TextWidth(other_label, small_font, true) + 26.f;
    const float switch_h = std::max(32.f, small_font + 14.f);
    if (can_switch) {
      const ImVec2 sp{edge + w - switch_w, top_y + (header_h - switch_h) * .5f};
      draw->AddRectFilled(sp, {sp.x + switch_w, sp.y + switch_h}, IM_COL32(36, 36, 36, 255), 4.f);
      draw->AddRect(sp, {sp.x + switch_w, sp.y + switch_h}, kLine, 4.f);
      DrawText({sp.x + 13.f, sp.y + (switch_h - small_font) * .5f}, other_label, small_font, kWhite, true);
      if (Hit("##journal-switch", sp, {switch_w, switch_h})) {
        if (is_ach) OpenCollectiblesView();
        else OpenAchievementsView();
        return;
      }
    }

    // Progress counter next to the switch button.
    const int count = JournalCount();
    const int done = is_ach ? journal_unlocked_ : journal_found_;
    std::string summary = std::to_string(done) + " / " + std::to_string(count);
    if (is_ach) {
      summary += "   " + std::to_string(journal_earned_gs_) + "G / " + std::to_string(journal_total_gs_) + "G";
    }
    const float sum_x = edge + w - (can_switch ? switch_w + 18.f : 0.f) - TextWidth(summary, body_font, true);
    DrawText({sum_x, top_y + (header_h - body_font) * .5f}, summary, body_font, kAmber, true);

    // Progress bar.
    const float bar_y = top_y + header_h + 4.f;
    const float bar_h = 5.f;
    draw->AddRectFilled({edge, bar_y}, {edge + w, bar_y + bar_h}, IM_COL32(40, 40, 44, 255), 2.f);
    if (count > 0 && done > 0) {
      const float frac = std::clamp(float(done) / float(count), 0.f, 1.f);
      draw->AddRectFilled({edge, bar_y}, {edge + w * frac, bar_y + bar_h}, kRed, 2.f);
    }

    // Layout: full-height card list for Achievements; card list + scrollable details panel for Collectibles.
    const float footer_h = phone ? 42.f : .055f * h_;
    const float footer_y = io.DisplaySize.y - footer_h - 8.f;
    const float details_h = is_ach ? 0.f : std::clamp(io.DisplaySize.y * .28f, 92.f, 230.f);
    const float details_y = footer_y - details_h - (is_ach ? 0.f : 6.f);
    const float list_top = bar_y + bar_h + 10.f;
    const float list_h = std::max(60.f, (is_ach ? footer_y : details_y) - list_top - 8.f);

    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, std::max(6.f, .006f * h_));
    ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3.f);
    ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(150, 150, 150, 115));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, IM_COL32(190, 190, 190, 153));
    ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kRed);
    ImGui::SetCursorScreenPos({edge, list_top});
    ImGui::BeginChild("##journal-list", {w, list_h}, ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNavInputs);
    auto* list_draw = ImGui::GetWindowDrawList();
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left))
      touch_scrolling_ = false;
    const float card_h = std::max(54.f, .078f * h_);
    const float icon_sz = card_h - 14.f;
    const float gap = 5.f;
    if (count == 0) {
      const char* empty_msg = is_ach ? (es ? "No hay logros cargados." : "No achievements loaded.")
                                     : (es ? "No se encontraron coleccionables." : "No collectibles found.");
      DrawText({edge + 12.f, list_top + 12.f}, empty_msg, body_font, kGray);
    }
    for (int i = 0; i < count; ++i) {
      const ImVec2 pos = ImGui::GetCursorScreenPos();
      const float rw = ImGui::GetContentRegionAvail().x - 6.f;
      const bool selected = (i == journal_selected_);
      const bool unlocked = is_ach ? journal_achievements_[i].unlocked : journal_collectibles_[i].found;
      ImGui::PushID(i);

      // Card background + border
      if (selected) {
        DrawSelection(pos, {rw, card_h});
      } else {
        const ImU32 card_bg = unlocked ? IM_COL32(28, 18, 18, 235) : IM_COL32(18, 18, 20, 220);
        const ImU32 card_bd = unlocked ? IM_COL32(120, 44, 38, 140) : IM_COL32(52, 52, 58, 120);
        list_draw->AddRectFilled(pos, {pos.x + rw, pos.y + card_h}, card_bg, 5.f);
        list_draw->AddRect(pos, {pos.x + rw, pos.y + card_h}, card_bd, 5.f);
      }

      // Left icon tile
      const ImVec2 icon_pos{pos.x + 8.f, pos.y + (card_h - icon_sz) * .5f};
      if (is_ach) {
        DrawAchievementIcon(list_draw, icon_pos, icon_sz, journal_achievements_[i]);
      } else {
        DrawCollectibleIcon(list_draw, icon_pos, icon_sz, journal_collectibles_[i].id, unlocked);
      }

      // Right status/gamerscore pill badge
      std::string pill;
      if (is_ach) {
        pill = std::to_string(journal_achievements_[i].info.gamerscore) + "G";
      } else {
        pill = unlocked ? (es ? "ENCONTRADO" : "FOUND") : (es ? "PENDIENTE" : "LOCKED");
      }
      const float pill_tw = TextWidth(pill, small_font, true);
      const float pill_w = pill_tw + 18.f;
      const float pill_h = small_font + 10.f;
      const ImVec2 pill_pos{pos.x + rw - pill_w - 10.f, pos.y + (card_h - pill_h) * .5f};
      const ImU32 pill_bg = unlocked ? IM_COL32(60, 42, 12, 220) : IM_COL32(34, 34, 38, 200);
      const ImU32 pill_bd = unlocked ? kAmber : IM_COL32(82, 82, 88, 160);
      const ImU32 pill_fg = unlocked ? kAmber : IM_COL32(130, 130, 138, 255);
      list_draw->AddRectFilled(pill_pos, {pill_pos.x + pill_w, pill_pos.y + pill_h}, pill_bg, pill_h * .5f);
      list_draw->AddRect(pill_pos, {pill_pos.x + pill_w, pill_pos.y + pill_h}, pill_bd, pill_h * .5f);
      DrawText({pill_pos.x + 9.f, pill_pos.y + (pill_h - small_font) * .5f}, pill, small_font, pill_fg, true);

      // Center two-line title + subtitle
      const float text_x = icon_pos.x + icon_sz + 12.f;
      const float text_max_x = pill_pos.x - 12.f;
      const std::string& row_title = is_ach ? journal_achievements_[i].info.label : journal_collectibles_[i].name;
      const std::string& row_sub = is_ach ? journal_achievements_[i].description : journal_collectibles_[i].chapter;
      const ImU32 title_col = selected ? IM_COL32_WHITE : (unlocked ? kWhite : IM_COL32(158, 158, 164, 255));
      const ImU32 sub_col = selected ? IM_COL32(220, 220, 220, 255) : IM_COL32(136, 136, 142, 255);
      const float top_line_y = pos.y + (card_h - (body_font + small_font + 4.f)) * .5f;
      list_draw->PushClipRect({text_x, pos.y}, {std::max(text_x, text_max_x), pos.y + card_h}, true);
      DrawText({text_x, top_line_y}, row_title, body_font, title_col, unlocked || selected);
      if (!row_sub.empty()) {
        DrawText({text_x, top_line_y + body_font + 4.f}, row_sub, small_font, sub_col);
      }
      list_draw->PopClipRect();

      if (Hit("##jrow", pos, {rw, card_h})) {
        if (journal_selected_ != i) {
          journal_selected_ = i;
          journal_details_reset_scroll_ = true;
        }
      }
      ImGui::SetCursorScreenPos({pos.x, pos.y + card_h + gap});
      ImGui::Dummy({rw, 0});
      if (selected && journal_scroll_) ImGui::SetScrollHereY(.5f);
      ImGui::PopID();
    }
    if (FingerPointer(io) &&
        ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, std::max(12.f, .02f * h_))) {
      touch_scrolling_ = true;
      ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
    }
    ImGui::EndChild();
    ImGui::PopStyleColor(4);
    ImGui::PopStyleVar(2);
    journal_scroll_ = false;

    // Details panel for Collectibles only (scrollable with finger drag or gamepad right stick).
    if (!is_ach) {
      gears_style::FadedBox(draw, {edge, details_y}, {edge + w, details_y + 1.f}, kLine, 8.f, w * .5f);
      ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, std::max(6.f, .006f * h_));
      ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, 3.f);
      ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, IM_COL32(0, 0, 0, 0));
      ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, IM_COL32(150, 150, 150, 115));
      ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, IM_COL32(190, 190, 190, 153));
      ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, kRed);
      ImGui::SetCursorScreenPos({edge + 10.f, details_y + 6.f});
      ImGui::BeginChild("##journal-details", {w - 20.f, details_h - 10.f}, ImGuiChildFlags_None,
                        ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNavInputs);
      if (journal_details_reset_scroll_) {
        ImGui::SetScrollY(0.f);
        journal_details_reset_scroll_ = false;
      }
      if (journal_selected_ >= 0 && journal_selected_ < count) {
        PushFont(small_font);
        ImGui::PushTextWrapPos(0.f);
        const auto& c = journal_collectibles_[journal_selected_];
        ImGui::PushStyleColor(ImGuiCol_Text, c.found ? kAmber : IM_COL32(160, 160, 160, 255));
        const char* state_txt = c.found ? (es ? "Encontrado" : "Found")
                                        : (es ? "Aún no encontrado" : "Not found yet");
        if (!c.chapter.empty()) {
          ImGui::Text("%s  —  %s", state_txt, c.chapter.c_str());
        } else {
          ImGui::TextUnformatted(state_txt);
        }
        ImGui::PopStyleColor();
        if (c.found && !c.details.empty()) {
          ImGui::PushStyleColor(ImGuiCol_Text, IM_COL32(220, 220, 220, 255));
          ImGui::TextUnformatted(c.details.c_str());
          ImGui::PopStyleColor();
        }
        ImGui::PopTextWrapPos();
        ImGui::PopFont();
      }
      if (std::abs(pad_.ry) > 0.2f) {
        const float dt = std::clamp(io.DeltaTime, 0.005f, 0.1f);
        const float next_y =
            std::clamp(ImGui::GetScrollY() - pad_.ry * 360.f * dt, 0.f, ImGui::GetScrollMaxY());
        ImGui::SetScrollY(next_y);
      }
      if (FingerPointer(io) &&
          ImGui::IsWindowHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
          ImGui::IsMouseDragging(ImGuiMouseButton_Left, 6.f)) {
        ImGui::SetScrollY(ImGui::GetScrollY() - io.MouseDelta.y);
      }
      ImGui::EndChild();
      ImGui::PopStyleColor(4);
      ImGui::PopStyleVar(2);
    }

    // Footer Back button.
    const std::string_view back_lbl = T(TextId::kHintBack);
    const float bw = std::max(100.f, TextWidth(back_lbl, small_font, true) + 32.f);
    const float bh = std::max(34.f, footer_h - 6.f);
    const ImVec2 bp{edge, footer_y + (footer_h - bh) * .5f};
    draw->AddRectFilled(bp, {bp.x + bw, bp.y + bh}, IM_COL32(36, 36, 36, 255), 4.f);
    draw->AddRect(bp, {bp.x + bw, bp.y + bh}, kLine, 4.f);
    DrawText({bp.x + (bw - TextWidth(back_lbl, small_font, true)) * .5f, bp.y + (bh - small_font) * .5f},
             back_lbl, small_font, kWhite, true);
    if (Hit("##journal-footer-back", bp, {bw, bh})) {
      journal_view_ = JournalView::kNone;
    }
  }

  JournalView journal_view_ = JournalView::kNone;
  int journal_selected_ = 0;
  bool journal_scroll_ = false;
  bool journal_details_reset_scroll_ = false;
  float journal_tab_scroll_y_ = 0.f;
  float journal_tab_scroll_delta_ = 0.f;
  int journal_unlocked_ = 0;
  int journal_earned_gs_ = 0;
  int journal_total_gs_ = 0;
  int journal_found_ = 0;
  std::unique_ptr<rex::ui::AchievementIconCache> achievement_icons_;
  std::vector<JournalAchievement> journal_achievements_;
  std::vector<collectibles::Item> journal_collectibles_;
  std::vector<collectibles::StatEntry> journal_stats_;

  std::string toast_;
  int64_t toast_until_ = 0;
#if !defined(__ANDROID__)
  std::string update_notice_;
  int64_t update_notice_until_ = 0;
  bool auto_install_started_ = false;
  bool ready_notice_shown_ = false;
  bool ready_notice_active_ = false;
#endif
};

void RunModal() {
  auto* runtime = rex::Runtime::instance();
  if (!runtime || !runtime->app_context()) return;
  auto* context = runtime->app_context();
  if (context->IsInUIThread()) return;
  uint64_t closed;
  {
    std::lock_guard lock(g_modal_mutex);
    if (!g_exists || g_shutdown) return;
    closed = g_closed;
  }
  if (!context->CallInUIThread([closed] {
    bool available;
    { std::lock_guard lock(g_modal_mutex); available = g_exists && !g_shutdown && g_closed == closed; }
    std::lock_guard menu_lock(g_menu_mutex);
    if (available && g_overlay) g_overlay->OpenMenu(OpenSource::kGameMenu);
    else NotifyClosed();
  })) return;
  std::unique_lock lock(g_modal_mutex);
  while (g_exists && !g_shutdown && g_closed == closed)
    g_modal_cv.wait_for(lock,std::chrono::milliseconds(500));
}

ImFont* LoadFont(ImFontAtlas* atlas, const char* path) {
  std::error_code error;
  if (!std::filesystem::exists(path,error)) return nullptr;
  static constexpr ImWchar ranges[]{0x0020,0x00FF,0x0100,0x017F,0x2000,0x206F,
      0x2190,0x21FF,0x2200,0x22FF,0x25A0,0x25FF,0};
  return atlas->AddFontFromFileTTF(path,24.f,nullptr,ranges);
}

const char* FirstExistingFont(std::initializer_list<const char*> paths) {
  for (const char* path : paths) {
    std::error_code error;
    if (std::filesystem::exists(path,error)) return path;
  }
  return nullptr;
}

void MergeGlyphs(ImFontAtlas* atlas, const char* path, const ImWchar* ranges, const char* what) {
  if (!path) {
    REXLOG_WARN("FONTS no font with {} glyphs for the overlay",what);
    return;
  }
  ImFontConfig config;
  config.MergeMode = true;
  config.OversampleH = 1;
  config.OversampleV = 1;
  config.PixelSnapH = true;
  atlas->AddFontFromFileTTF(path,12.f,&config,ranges);
  REXLOG_INFO("FONTS overlay glyphs {} merged from {}",what,path);
}

const char* LatinCyrillicFont() {
#ifdef _WIN32
  return FirstExistingFont({"C:\\Windows\\Fonts\\segoeui.ttf"});
#elif defined(__ANDROID__)
  return FirstExistingFont({"/system/fonts/Roboto-Regular.ttf","/system/fonts/RobotoStatic-Regular.ttf",
                            "/system/fonts/NotoSans-Regular.ttf"});
#else
  return FirstExistingFont({"/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf","/usr/share/fonts/TTF/DejaVuSans.ttf",
                            "/usr/share/fonts/dejavu/DejaVuSans.ttf","/usr/share/fonts/noto/NotoSans-Regular.ttf"});
#endif
}

const char* CjkFont(const char* windows_path) {
#ifdef _WIN32
  return FirstExistingFont({windows_path});
#elif defined(__ANDROID__)
  (void)windows_path;
  return FirstExistingFont({"/system/fonts/NotoSansCJK-Regular.ttc"});
#else
  (void)windows_path;
  return nullptr;
#endif
}

unsigned long GameLanguage() {
  return std::strtoul(rex::cvar::GetFlagByName("user_language").c_str(),nullptr,10);
}

// ImGui 1.92 ignores GlyphRanges on merged sources, so the SDK's MS Gothic would supply full-width Cyrillic.
void ExcludeFromMergedSources(ImFontAtlas* atlas, const ImWchar* ranges) {
  for (ImFontConfig& source : atlas->Sources)
    if (source.MergeMode) source.GlyphExcludeRanges = ranges;
}

}

// The SDK's overlay font (achievement pop-up, achievement list) only has Latin-1 glyphs (#54).
void MergeOverlayFontGlyphs(ImFontAtlas* atlas) {
  if (!atlas || atlas->Fonts.Size == 0) return;
  static constexpr ImWchar kLatinCyrillic[]{0x0100,0x017F,0x0400,0x04FF,0};
  constexpr unsigned long kKorean = 7, kTraditionalChinese = 8;
  const char* latin_cyrillic = LatinCyrillicFont();
  if (latin_cyrillic) ExcludeFromMergedSources(atlas,kLatinCyrillic);
  MergeGlyphs(atlas,latin_cyrillic,kLatinCyrillic,"Latin Extended-A and Cyrillic");
  const unsigned long language = GameLanguage();
  if (language == kKorean)
    MergeGlyphs(atlas,CjkFont("C:\\Windows\\Fonts\\malgun.ttf"),atlas->GetGlyphRangesKorean(),"Korean");
  if (language == kTraditionalChinese)
    MergeGlyphs(atlas,CjkFont("C:\\Windows\\Fonts\\msjh.ttc"),atlas->GetGlyphRangesChineseFull(),
                "Traditional Chinese");
}

ImFont* OptionsFont(bool bold) { return bold ? g_bold : g_regular; }
ImFont* TypewriterFont() { return g_typewriter; }
void AddOptionsFonts(ImFontAtlas* atlas) {
  if (!atlas) return;
#ifdef _WIN32
  g_regular = LoadFont(atlas,"C:\\Windows\\Fonts\\segoeui.ttf");
  g_bold = LoadFont(atlas,"C:\\Windows\\Fonts\\segoeuib.ttf");
#elif defined(__ANDROID__)
  g_regular = LoadFont(atlas,"/system/fonts/Roboto-Regular.ttf");
  if (!g_regular) g_regular = LoadFont(atlas,"/system/fonts/RobotoStatic-Regular.ttf");
  if (!g_regular) g_regular = LoadFont(atlas,"/system/fonts/NotoSans-Regular.ttf");
  g_bold = LoadFont(atlas,"/system/fonts/Roboto-Bold.ttf");
  if (!g_bold) g_bold = LoadFont(atlas,"/system/fonts/RobotoStatic-Bold.ttf");
  if (!g_bold) g_bold = LoadFont(atlas,"/system/fonts/NotoSans-Bold.ttf");
  for (const char* path : {"/system/fonts/DroidSansMono.ttf", "/system/fonts/CutiveMono.ttf"}) {
    static constexpr ImWchar kCapitals[]{0x0020,0x005A,0x00A1,0x00A1,0x00BF,0x00DD,0};
    std::error_code error;
    if (!g_typewriter && std::filesystem::exists(path,error))
      g_typewriter = atlas->AddFontFromFileTTF(path,56.f,nullptr,kCapitals);
  }
#endif
  if (!g_bold) g_bold = g_regular;
  touch_draw::g_label_font = g_bold;
}

std::unique_ptr<rex::ui::ImGuiDialog> CreateOptionsOverlay(
    rex::ui::ImGuiDrawer* drawer, const GamePaths& paths, bool touch_controls) {
  { std::lock_guard lock(g_modal_mutex); if (g_exists) return nullptr; }
  auto overlay = std::make_unique<OptionsOverlay>(drawer,paths,touch_controls);
  g_overlay = overlay.get();
  { std::lock_guard lock(g_modal_mutex); g_exists=true; g_shutdown=false; }
  return overlay;
}

void SaveOpenMenuForAway() {
  // Not longer than a few frames: this holds up Android's own thread.
  std::unique_lock lock(g_menu_mutex, std::chrono::milliseconds(300));
  if (lock.owns_lock() && g_overlay) g_overlay->SaveForAway();
}

void TogglePcOptions(OpenSource source) {
  std::lock_guard menu_lock(g_menu_mutex);
  if (g_overlay) g_overlay->Toggle(source);
}

bool OpenPcOptionsLauncher(std::function<void()> play, std::function<void()> quit) {
  if (!g_overlay) return false;
  g_overlay->OpenLauncher(std::move(play), std::move(quit));
  return true;
}

void UpdatePcOptionsPaths(const GamePaths& paths) {
  if (g_overlay) g_overlay->SetPaths(paths);
}

void ClosePcOptionsForShutdown() {
  std::lock_guard menu_lock(g_menu_mutex);
  { std::lock_guard lock(g_modal_mutex); g_shutdown=true; g_exists=false; ++g_generation; }
  if (g_overlay) g_overlay->CloseForShutdown();
  g_overlay = nullptr;
  g_modal_cv.notify_all();
}

}

REXCVAR_DEFINE_COMMAND_ARGS(gow2_pc_options_modal, [](std::string_view) {
  rex::glue::options::RunModal();
}, "Menu", "Open PC Options and wait for it to close");
