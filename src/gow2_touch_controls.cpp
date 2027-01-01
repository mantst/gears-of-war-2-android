// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors

#include "gow2_touch_controls.h"
#include "gow2_touch_draw.h"
#include "gow2_touch_model.h"
#include "gow2_host_ui.h"
#include "gow2_mouse_aim.h"
#include "gow2_options_overlay.h"

#include <algorithm>
#include <atomic>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/input/input.h>
#include <rex/input/input_driver.h>
#include <rex/input/input_system.h>
#include <rex/logging.h>
#include <rex/platform.h>
#include <rex/runtime.h>
#include <rex/ui/imgui_dialog.h>
#include <rex/ui/imgui_drawer.h>
#include <rex/ui/keybinds.h>
#include <rex/ui/ui_event.h>
#include <rex/ui/virtual_key.h>
#include <rex/ui/window.h>
#include <rex/ui/window_listener.h>
#include <rex/ui/windowed_app_context.h>

#if defined(__ANDROID__)
#include <SDL3/SDL_error.h>
#include <SDL3/SDL_events.h>
#include <SDL3/SDL_gamepad.h>
#include <SDL3/SDL_haptic.h>
#include <SDL3/SDL_init.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>
#include <SDL3/SDL_touch.h>
#define GOW2_TOUCH_DEFAULT "auto"
#else
#define GOW2_TOUCH_DEFAULT "off"
#endif
REXCVAR_DEFINE_STRING(gow2_touch, GOW2_TOUCH_DEFAULT, "input",
                      "On-screen touch controls: auto (on when the device has a touchscreen), on "
                      "or off")
    .allowed({"auto", "on", "off"});
#undef GOW2_TOUCH_DEFAULT
REXCVAR_DEFINE_DOUBLE(gow2_touch_opacity, 0.5, "input", "Opacity of the on-screen touch controls")
    .range(0.0, 1.0);
REXCVAR_DEFINE_DOUBLE(gow2_touch_look_gain, 1.0, "input",
                      "Camera speed for a drag on the right side of the screen")
    .range(0.1, 5.0);
REXCVAR_DEFINE_BOOL(gow2_touch_direct_look, true, "input",
                    "A drag turns the camera by an angle, like a mouse; off moves the right stick instead");
REXCVAR_DEFINE_BOOL(gow2_touch_aim_toggle, false, "input",
                    "The touch aim button (LT) toggles instead of being held");
REXCVAR_DEFINE_DOUBLE(gow2_touch_scale, 1.0, "input", "Size of the on-screen touch controls")
    .range(0.5, 2.0);
REXCVAR_DEFINE_STRING(gow2_touch_layout, "", "input",
                      "Touch controls that were moved, resized or hidden with Edit layout in Device "
                      "Options; empty = the default layout");
REXCVAR_DEFINE_DOUBLE(gow2_touch_hide_seconds, 10.0, "input",
                      "Seconds the touch controls stay hidden after a keyboard or mouse is used "
                      "(a controller hides them until the next touch); the next touch shows them "
                      "again")
    .range(0.0, 600.0);
REXCVAR_DEFINE_BOOL(gow2_touch_log, false, "debug",
                    "Log every read of the touch pad that is not neutral, and every key event it "
                    "reports (TOUCHPAD lines)");

namespace rex::glue {

namespace {

using rex::input::X_INPUT_KEYSTROKE;
using rex::ui::VirtualKey;

constexpr int64_t kNeverMs = std::numeric_limits<int64_t>::min() / 4;
constexpr int64_t kNsPerMs = 1000000;
constexpr int64_t kSettingsButtonMs = 4000;
constexpr uint8_t kTriggerKeyThreshold = 128;
constexpr uint8_t kTriggerMax = 255;
constexpr uint32_t kButtonBits = 0xFFFF;
constexpr uint32_t kLeftTriggerBit = 1u << 16;
constexpr uint32_t kRightTriggerBit = 1u << 17;

int64_t NowMs() {
#if defined(__ANDROID__)
  // The clock SDL stamps touch and gamepad events with.
  return static_cast<int64_t>(SDL_GetTicksNS() / kNsPerMs);
#else
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
#endif
}

std::atomic<bool> g_own_dead_zone{false};

touch::Settings SettingsFromCvars() {
  touch::Settings settings;
  settings.scale = static_cast<float>(REXCVAR_GET(gow2_touch_scale));
  settings.look_gain = static_cast<float>(REXCVAR_GET(gow2_touch_look_gain));
  settings.aim_toggle = REXCVAR_GET(gow2_touch_aim_toggle);
  settings.direct_look = REXCVAR_GET(gow2_touch_direct_look) && ProcessInputHooksInstalled();
  settings.game_dead_zone = !g_own_dead_zone.load(std::memory_order_relaxed);
  return settings;
}

struct TouchViewport {
  float width = 0;
  float height = 0;
};

struct KeystrokeBit {
  uint32_t bit;
  VirtualKey key;
};

constexpr KeystrokeBit kKeystrokeBits[] = {
    {touch::button::kDpadUp, VirtualKey::kXInputPadDpadUp},
    {touch::button::kDpadDown, VirtualKey::kXInputPadDpadDown},
    {touch::button::kDpadLeft, VirtualKey::kXInputPadDpadLeft},
    {touch::button::kDpadRight, VirtualKey::kXInputPadDpadRight},
    {touch::button::kStart, VirtualKey::kXInputPadStart},
    {touch::button::kBack, VirtualKey::kXInputPadBack},
    {touch::button::kLeftThumb, VirtualKey::kXInputPadLThumbPress},
    {touch::button::kRightThumb, VirtualKey::kXInputPadRThumbPress},
    {touch::button::kLeftShoulder, VirtualKey::kXInputPadLShoulder},
    {touch::button::kRightShoulder, VirtualKey::kXInputPadRShoulder},
    {touch::button::kA, VirtualKey::kXInputPadA},
    {touch::button::kB, VirtualKey::kXInputPadB},
    {touch::button::kX, VirtualKey::kXInputPadX},
    {touch::button::kY, VirtualKey::kXInputPadY},
    {kLeftTriggerBit, VirtualKey::kXInputPadLTrigger},
    {kRightTriggerBit, VirtualKey::kXInputPadRTrigger},
};

uint32_t KeystrokeBits(const touch::PadState& pad) {
  uint32_t bits = pad.buttons;
  if (pad.left_trigger >= kTriggerKeyThreshold) bits |= kLeftTriggerBit;
  if (pad.right_trigger >= kTriggerKeyThreshold) bits |= kRightTriggerBit;
  return bits;
}

// Key events form one queue, whoever reads it; every thread that reads the pad state is its own
// reader, so a thread that polls every 16 ms cannot use up a tap before the game thread sees it.
constexpr touch::ConsumerId kKeystrokeConsumer = 1;

touch::ConsumerId StateConsumerOfThisThread() {
  const size_t thread = std::hash<std::thread::id>{}(std::this_thread::get_id());
  return static_cast<touch::ConsumerId>(thread) << 1;
}

touch::PadState PadFromKeystrokeBits(uint32_t bits) {
  touch::PadState pad;
  pad.buttons = static_cast<uint16_t>(bits & kButtonBits);
  pad.left_trigger = (bits & kLeftTriggerBit) ? kTriggerMax : 0;
  pad.right_trigger = (bits & kRightTriggerBit) ? kTriggerMax : 0;
  return pad;
}

void FillKeystroke(VirtualKey key, uint16_t flags, X_INPUT_KEYSTROKE* out) {
  out->virtual_key = static_cast<uint16_t>(key);
  out->unicode = 0;
  out->flags = flags;
  // InputSystem stamps the guest user this device is assigned to.
  out->user_index = 0;
  out->hid_code = 0;
}

void LogStateRead(const touch::PadState& pad, int64_t now) {
  if (!REXCVAR_GET(gow2_touch_log) || pad == touch::PadState{}) return;
  REXLOG_INFO("TOUCHPAD state t={} buttons {:04X} lt {} rt {} lx {} ly {} rx {} ry {}", now,
              pad.buttons, pad.left_trigger, pad.right_trigger, pad.thumb_lx, pad.thumb_ly,
              pad.thumb_rx, pad.thumb_ry);
}

void LogKeystroke(const X_INPUT_KEYSTROKE& key, int64_t now) {
  if (!REXCVAR_GET(gow2_touch_log)) return;
  REXLOG_INFO("TOUCHPAD key t={} vk {:04X} {}", now, static_cast<uint16_t>(key.virtual_key),
              (key.flags & rex::input::X_INPUT_KEYSTROKE_KEYUP) ? "up" : "down");
}

// One change per call, releases before presses, like the SDK's SDL driver.
bool NextKeystroke(uint32_t current, uint32_t& reported, X_INPUT_KEYSTROKE* out) {
  for (const KeystrokeBit& entry : kKeystrokeBits) {
    if ((reported & entry.bit) && !(current & entry.bit)) {
      reported &= ~entry.bit;
      FillKeystroke(entry.key, rex::input::X_INPUT_KEYSTROKE_KEYUP, out);
      return true;
    }
  }
  for (const KeystrokeBit& entry : kKeystrokeBits) {
    if (!(reported & entry.bit) && (current & entry.bit)) {
      reported |= entry.bit;
      FillKeystroke(entry.key, rex::input::X_INPUT_KEYSTROKE_KEYDOWN, out);
      return true;
    }
  }
  return false;
}

}  // namespace

class TouchControls {
 public:
  explicit TouchControls(bool settings_only = false) : settings_only_(settings_only) {}

  // The touch controls are off: a touch only shows the button that opens Device Options.
  bool settings_only() const { return settings_only_; }

  void SetViewport(float width, float height) {
    std::lock_guard<std::mutex> lock(mutex_);
    viewport_ = {width, height};
    model_.SetViewport(width, height);
  }

  void SetLayout(const touch::Layout& layout) {
    std::lock_guard<std::mutex> lock(mutex_);
    model_.ReleaseAll();
    model_.SetLayout(layout);
  }

  TouchViewport Viewport() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return viewport_;
  }

  // x and y are fractions of the window, as SDL reports fingers.
  void HandleFinger(rex::ui::TouchEvent::Action action, uint32_t pointer, float x, float y,
                    int64_t ms) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (IgnoreHostUiFinger(action, pointer)) return;
    if (settings_only_) {
      if (action != rex::ui::TouchEvent::Action::kDown) return;
      model_.SetSettings(SettingsFromCvars());
      for (const touch::ControlView& view : model_.Controls(ms)) {
        if (view.id != touch::ControlId::kSettings || !OverlayVisible(ms)) continue;
        // Half as large again as it looks, for a thumb.
        if (std::hypot(x * viewport_.width - view.x, y * viewport_.height - view.y) <= view.radius * 1.5f)
          settings_requested_ = true;
      }
      last_touch_ms_.store(ms, std::memory_order_relaxed);
      return;
    }
    model_.SetSettings(SettingsFromCvars());
    const float px = x * viewport_.width;
    const float py = y * viewport_.height;
    switch (action) {
      case rex::ui::TouchEvent::Action::kDown:
        PointerDown(pointer, px, py, ms);
        break;
      case rex::ui::TouchEvent::Action::kMove:
        model_.PointerMove(pointer, px, py, ms);
        break;
      case rex::ui::TouchEvent::Action::kUp:
      case rex::ui::TouchEvent::Action::kCancel:
        model_.PointerUp(pointer, ms);
        break;
    }
    last_touch_ms_.store(ms, std::memory_order_relaxed);
  }

  touch::PadState PollState(int64_t now, bool active) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (HostUiOpen()) {
      ClearHostUiInput();
      return {};
    }
    if (!active) {
      model_.DropPendingInput();
      return {};
    }
    model_.SetSettings(SettingsFromCvars());
    const touch::ConsumerId reader = StateConsumerOfThisThread();
    const touch::PadState pad = model_.Sample(reader, now);
    model_.Acknowledge(reader, pad, now);
    LogStateRead(pad, now);
    return pad;
  }

  bool PollKeystroke(int64_t now, bool active, X_INPUT_KEYSTROKE* out) {
    std::lock_guard<std::mutex> lock(mutex_);
    if (HostUiOpen()) {
      ClearHostUiInput();
      return false;
    }
    if (!active) {
      model_.DropPendingInput();
      return NextKeystroke(0, keystroke_bits_, out);
    }
    model_.SetSettings(SettingsFromCvars());
    const uint32_t current = KeystrokeBits(model_.Sample(kKeystrokeConsumer, now));
    const bool changed = NextKeystroke(current, keystroke_bits_, out);
    model_.Acknowledge(kKeystrokeConsumer, PadFromKeystrokeBits(keystroke_bits_), now);
    if (changed) LogKeystroke(*out, now);
    return changed;
  }

  touch::LookAngles TakeLook(int64_t now) {
    std::lock_guard<std::mutex> lock(mutex_);
    return model_.TakeLook(now);
  }

  bool TakeSettingsRequest() {
    std::lock_guard<std::mutex> lock(mutex_);
    return model_.TakeSettingsRequest() || std::exchange(settings_requested_, false);
  }

  std::vector<touch::ControlView> Controls(int64_t now) const {
    std::lock_guard<std::mutex> lock(mutex_);
    return model_.Controls(now);
  }

  touch::StickView Stick() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return model_.Stick();
  }

  void ReleaseAll() {
    std::lock_guard<std::mutex> lock(mutex_);
    model_.ReleaseAll();
  }

  void NoteGamepadAdded(uint32_t id, bool can_rumble = false) {
    std::lock_guard<std::mutex> lock(gamepads_mutex_);
    gamepads_[id] = can_rumble;
  }

  void NoteGamepadRemoved(uint32_t id) {
    std::lock_guard<std::mutex> lock(gamepads_mutex_);
    gamepads_.erase(id);
  }

  bool AnyRumbleGamepadConnected() const {
    std::lock_guard<std::mutex> lock(gamepads_mutex_);
    for (const auto& [id, can_rumble] : gamepads_) {
      if (can_rumble) return true;
    }
    return false;
  }

  void NoteGamepadInput(int64_t ms) { last_gamepad_input_ms_.store(ms, std::memory_order_relaxed); }

  void NoteKeyboardMouseInput(int64_t ms) {
    last_keyboard_mouse_ms_.store(ms, std::memory_order_relaxed);
  }

  bool UsingGamepad() const {
    return GamepadInUse(last_touch_ms_.load(std::memory_order_relaxed));
  }

  bool OverlayVisible(int64_t now) const {
    if (HostUiOpen()) return false;
    const int64_t touch = last_touch_ms_.load(std::memory_order_relaxed);
    if (settings_only_) return now - touch < kSettingsButtonMs;
    if (GamepadInUse(touch)) return false;
    return !KeyboardMouseHides(now, touch);
  }

 private:
  void ClearHostUiInput() {
    model_.ReleaseAll();
    keystroke_bits_ = 0;
  }

  bool IgnoreHostUiFinger(rex::ui::TouchEvent::Action action, uint32_t pointer) {
    const bool open = HostUiOpen();
    const bool ignored = ignored_fingers_.contains(pointer);
    if (!open && !ignored) return false;
    if (open) ClearHostUiInput();
    const bool lifted = action == rex::ui::TouchEvent::Action::kUp ||
                        action == rex::ui::TouchEvent::Action::kCancel;
    if (lifted) {
      ignored_fingers_.erase(pointer);
    } else {
      ignored_fingers_.insert(pointer);
    }
    return true;
  }

  void PointerDown(uint32_t pointer, float x, float y, int64_t ms) {
    if (OverlayVisible(ms)) {
      model_.PointerDown(pointer, x, y, ms);
    } else {
      // The first touch on hidden controls only shows them.
      model_.IgnorePointer(pointer, ms);
    }
  }

  bool AnyGamepadConnected() const {
    std::lock_guard<std::mutex> lock(gamepads_mutex_);
    return !gamepads_.empty();
  }

  // A held stick or trigger sends no events, so a connected pad keeps the controls hidden until
  // the next touch instead of for a while.
  bool GamepadInUse(int64_t last_touch) const {
    return AnyGamepadConnected() &&
           last_gamepad_input_ms_.load(std::memory_order_relaxed) > last_touch;
  }

  bool KeyboardMouseHides(int64_t now, int64_t last_touch) const {
    const int64_t used = last_keyboard_mouse_ms_.load(std::memory_order_relaxed);
    if (used <= last_touch) return false;
    const double hide_ms = REXCVAR_GET(gow2_touch_hide_seconds) * 1000.0;
    return static_cast<double>(now - used) < hide_ms;
  }

  const bool settings_only_;
  bool settings_requested_ = false;
  mutable std::mutex mutex_;
  touch::TouchModel model_;
  TouchViewport viewport_;
  uint32_t keystroke_bits_ = 0;
  std::set<uint32_t> ignored_fingers_;
  mutable std::mutex gamepads_mutex_;
  std::map<uint32_t, bool> gamepads_;
  std::atomic<int64_t> last_touch_ms_{kNeverMs};
  std::atomic<int64_t> last_gamepad_input_ms_{kNeverMs};
  std::atomic<int64_t> last_keyboard_mouse_ms_{kNeverMs};
};

namespace {

using rex::input::DeviceId;
using rex::input::DeviceInfo;
using rex::input::X_INPUT_CAPABILITIES;
using rex::input::X_INPUT_STATE;
using rex::input::X_INPUT_VIBRATION;

// Above the keyboard/mouse driver (0) and native mouse look (1), below the ImGui drawer (64),
// which never consumes touches.
constexpr size_t kTouchListenerZOrder = 32;
constexpr DeviceId kTouchDevice = static_cast<DeviceId>(0x544F4348);
constexpr int kRealAxisThreshold = 8000;

void FillState(const touch::PadState& pad, uint32_t packet_number, X_INPUT_STATE* out) {
  std::memset(out, 0, sizeof(*out));
  out->packet_number = packet_number;
  out->gamepad.buttons = pad.buttons;
  out->gamepad.left_trigger = pad.left_trigger;
  out->gamepad.right_trigger = pad.right_trigger;
  out->gamepad.thumb_lx = pad.thumb_lx;
  out->gamepad.thumb_ly = pad.thumb_ly;
  out->gamepad.thumb_rx = pad.thumb_rx;
  out->gamepad.thumb_ry = pad.thumb_ry;
}

void FillGamepadCapabilities(X_INPUT_CAPABILITIES* caps) {
  std::memset(caps, 0, sizeof(*caps));
  caps->type = 0x01;      // XINPUT_DEVTYPE_GAMEPAD
  caps->sub_type = 0x01;  // XINPUT_DEVSUBTYPE_GAMEPAD
  caps->gamepad.buttons = 0xFFFF;
  caps->gamepad.left_trigger = 0xFF;
  caps->gamepad.right_trigger = 0xFF;
  caps->gamepad.thumb_lx = static_cast<int16_t>(0x7FFF);
  caps->gamepad.thumb_ly = static_cast<int16_t>(0x7FFF);
  caps->gamepad.thumb_rx = static_cast<int16_t>(0x7FFF);
  caps->gamepad.thumb_ry = static_cast<int16_t>(0x7FFF);
  caps->vibration.left_motor_speed = 0xFFFF;
  caps->vibration.right_motor_speed = 0xFFFF;
}

#if defined(__ANDROID__)
int64_t EventMs(Uint64 timestamp_ns) {
  return static_cast<int64_t>(timestamp_ns / kNsPerMs);
}

bool IsFingerEvent(const SDL_Event& event) {
  return event.type == SDL_EVENT_FINGER_DOWN || event.type == SDL_EVENT_FINGER_UP ||
         event.type == SDL_EVENT_FINGER_MOTION || event.type == SDL_EVENT_FINGER_CANCELED;
}

rex::ui::TouchEvent::Action FingerAction(Uint32 type) {
  switch (type) {
    case SDL_EVENT_FINGER_DOWN:
      return rex::ui::TouchEvent::Action::kDown;
    case SDL_EVENT_FINGER_UP:
      return rex::ui::TouchEvent::Action::kUp;
    case SDL_EVENT_FINGER_CANCELED:
      return rex::ui::TouchEvent::Action::kCancel;
    default:
      return rex::ui::TouchEvent::Action::kMove;
  }
}

void ForwardFinger(TouchControls& touch, const SDL_TouchFingerEvent& finger) {
  // Mouse clicks that SDL repeats as touches; the window drops them too (patch 0007).
  if (finger.touchID == SDL_MOUSE_TOUCHID) return;
  touch.HandleFinger(FingerAction(finger.type), static_cast<uint32_t>(finger.fingerID), finger.x,
                     finger.y, EventMs(finger.timestamp));
}

bool IsRealAxisInput(const SDL_GamepadAxisEvent& axis) {
  return std::abs(static_cast<int>(axis.value)) > kRealAxisThreshold;
}

bool GamepadHasRumble(SDL_JoystickID id) {
  SDL_Gamepad* pad = SDL_OpenGamepad(id);
  if (!pad) return false;
  const SDL_PropertiesID props = SDL_GetGamepadProperties(pad);
  const bool can = props && SDL_GetBooleanProperty(props, SDL_PROP_GAMEPAD_CAP_RUMBLE_BOOLEAN, false);
  SDL_CloseGamepad(pad);
  return can;
}

void NoteGamepadEvent(TouchControls& touch, const SDL_Event& event) {
  switch (event.type) {
    case SDL_EVENT_GAMEPAD_ADDED: {
      const bool can_rumble = GamepadHasRumble(event.gdevice.which);
      touch.NoteGamepadAdded(event.gdevice.which, can_rumble);
      REXLOG_INFO("TOUCH controller {} connected (rumble={})", event.gdevice.which,
                  can_rumble ? "yes" : "no");
      break;
    }
    case SDL_EVENT_GAMEPAD_REMOVED:
      touch.NoteGamepadRemoved(event.gdevice.which);
      REXLOG_INFO("TOUCH controller {} removed", event.gdevice.which);
      break;
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      touch.NoteGamepadInput(EventMs(event.gbutton.timestamp));
      break;
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
      if (IsRealAxisInput(event.gaxis)) touch.NoteGamepadInput(EventMs(event.gaxis.timestamp));
      break;
    default:
      break;
  }
}

// The menu shortcut buttons of real controllers, from the events themselves.
std::atomic<uint16_t> g_raw_menu_buttons{0};
std::atomic<uint16_t> g_stick_press{0};

void NoteMenuButtons(const SDL_Event& event) {
  if (event.type == SDL_EVENT_GAMEPAD_REMOVED) {
    g_raw_menu_buttons.store(0, std::memory_order_relaxed);
    return;
  }
  if (event.type != SDL_EVENT_GAMEPAD_BUTTON_DOWN && event.type != SDL_EVENT_GAMEPAD_BUTTON_UP) {
    return;
  }
  uint16_t bit = 0;
  switch (event.gbutton.button) {
    case SDL_GAMEPAD_BUTTON_BACK: bit = 0x0020; break;
    case SDL_GAMEPAD_BUTTON_START: bit = 0x0010; break;
    case SDL_GAMEPAD_BUTTON_LEFT_STICK: bit = 0x0040; break;
    case SDL_GAMEPAD_BUTTON_RIGHT_STICK: bit = 0x0080; break;
    default: return;
  }
  if (event.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN) {
    const uint16_t held = g_raw_menu_buttons.fetch_or(bit, std::memory_order_relaxed) | bit;
    if ((bit & 0x00C0) && (held & 0x00C0) == 0x00C0) {
      g_stick_press.store(0x00C0, std::memory_order_relaxed);
    }
  } else {
    g_raw_menu_buttons.fetch_and(static_cast<uint16_t>(~bit), std::memory_order_relaxed);
  }
}

// Phone vibrator via SDL3's Android haptic subsystem (VIBRATOR_SERVICE).
constexpr Uint32 kPhoneRumbleMs = 1500;
constexpr int64_t kPhoneRumbleRefreshMs = 1000;
constexpr int kPhoneRumbleStep = 8;

struct PhoneHaptic {
  std::mutex mutex;
  SDL_Haptic* device = nullptr;
  bool tried_open = false;
  bool active = false;
  int last_amp = 0;
  int64_t last_play_ms = 0;
};

PhoneHaptic g_phone_haptic;

void OpenPhoneHaptic() {
  std::lock_guard<std::mutex> lock(g_phone_haptic.mutex);
  if (g_phone_haptic.tried_open) return;
  g_phone_haptic.tried_open = true;
  if (!SDL_InitSubSystem(SDL_INIT_HAPTIC)) {
    REXLOG_INFO("TOUCH phone vibrator none ({})", SDL_GetError());
    return;
  }
  int count = 0;
  SDL_HapticID* ids = SDL_GetHaptics(&count);
  SDL_Haptic* h = (ids && count > 0) ? SDL_OpenHaptic(ids[0]) : nullptr;
  SDL_free(ids);
  if (h && !SDL_InitHapticRumble(h)) {
    SDL_CloseHaptic(h);
    h = nullptr;
  }
  g_phone_haptic.device = h;
  if (h) {
    REXLOG_INFO("TOUCH phone vibrator {} opened", SDL_GetHapticName(h));
  } else {
    REXLOG_INFO("TOUCH phone vibrator none ({})", SDL_GetError());
  }
}

void StopPhoneVibration() {
  std::lock_guard<std::mutex> lock(g_phone_haptic.mutex);
  if (!g_phone_haptic.device || !g_phone_haptic.active) return;
  SDL_StopHapticRumble(g_phone_haptic.device);
  g_phone_haptic.active = false;
  g_phone_haptic.last_amp = 0;
}

void ClosePhoneHaptic() {
  std::lock_guard<std::mutex> lock(g_phone_haptic.mutex);
  if (g_phone_haptic.device) {
    if (g_phone_haptic.active) SDL_StopHapticRumble(g_phone_haptic.device);
    SDL_CloseHaptic(g_phone_haptic.device);
    g_phone_haptic.device = nullptr;
  }
  g_phone_haptic.active = false;
  g_phone_haptic.last_amp = 0;
  g_phone_haptic.tried_open = false;
}

void SetPhoneVibration(uint16_t left_motor, uint16_t right_motor, int64_t now_ms) {
  std::lock_guard<std::mutex> lock(g_phone_haptic.mutex);
  if (!g_phone_haptic.device) return;
  const float strength = std::clamp(
      (static_cast<float>(left_motor) * 0.6f + static_cast<float>(right_motor) * 0.4f) / 65535.0f,
      0.0f, 1.0f);
  const int amp = static_cast<int>(std::lround(strength * 255.0f));
  if (amp < 1) {
    if (g_phone_haptic.active) {
      SDL_StopHapticRumble(g_phone_haptic.device);
      g_phone_haptic.active = false;
      g_phone_haptic.last_amp = 0;
    }
    return;
  }
  const bool changed = !g_phone_haptic.active ||
                       std::abs(amp - g_phone_haptic.last_amp) >= kPhoneRumbleStep ||
                       (now_ms - g_phone_haptic.last_play_ms) >= kPhoneRumbleRefreshMs;
  if (!changed) return;
  if (SDL_PlayHapticRumble(g_phone_haptic.device, strength, kPhoneRumbleMs)) {
    g_phone_haptic.active = true;
    g_phone_haptic.last_amp = amp;
    g_phone_haptic.last_play_ms = now_ms;
  }
}

// SDL calls watches when an event is pushed: fingers arrive on the activity's thread as they
// happen, not after the UI thread's next present, which can take a whole slow game frame.
bool SDLCALL TouchEventWatch(void* userdata, SDL_Event* event) {
  if (!event) return true;
  auto& touch = *static_cast<TouchControls*>(userdata);
  if (IsFingerEvent(*event)) {
    ForwardFinger(touch, event->tfinger);
  } else if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND ||
             event->type == SDL_EVENT_DID_ENTER_BACKGROUND ||
             event->type == SDL_EVENT_WINDOW_MINIMIZED) {
    StopPhoneVibration();
  } else {
    NoteGamepadEvent(touch, *event);
    NoteMenuButtons(*event);
  }
  return true;
}

void NoteConnectedGamepads(TouchControls& touch) {
  int count = 0;
  SDL_JoystickID* ids = SDL_GetGamepads(&count);
  for (int i = 0; ids && i < count; ++i) touch.NoteGamepadAdded(ids[i], GamepadHasRumble(ids[i]));
  SDL_free(ids);
}
#endif

class TouchInputDriver final : public rex::input::InputDriver,
                               public rex::ui::WindowInputListener,
                               public rex::ui::WindowListener {
 public:
  explicit TouchInputDriver(std::shared_ptr<TouchControls> touch)
      : InputDriver(nullptr, kTouchListenerZOrder), touch_(std::move(touch)) {}

  ~TouchInputDriver() override { Detach(); }

  X_STATUS Setup() override { return X_STATUS_SUCCESS; }

  void EnumerateDevices(std::vector<DeviceInfo>& out) override {
    if (touch_->settings_only()) return;
    DeviceInfo info;
    info.id = kTouchDevice;
    info.name = "Touch controls";
    // Synthetic devices feed guest user 0 next to the first real pad and never take its slot.
    info.synthetic = true;
    out.push_back(info);
  }

  X_RESULT GetDeviceState(DeviceId id, X_INPUT_STATE* out_state) override {
    if (id != kTouchDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
#if defined(__ANDROID__)
    if (!is_active() || HostUiOpen()) StopPhoneVibration();
#endif
    // Neutral while one of the runtime's own overlays has the input.
    const touch::PadState pad = touch_->PollState(NowMs(), is_active());
    std::lock_guard<std::mutex> lock(mutex_);
    if (!(pad == last_pad_)) {
      ++packet_number_;
      last_pad_ = pad;
    }
    if (out_state) FillState(pad, packet_number_, out_state);
    return X_ERROR_SUCCESS;
  }

  X_RESULT GetDeviceCapabilities(DeviceId id, uint32_t flags,
                                 X_INPUT_CAPABILITIES* out_caps) override {
    (void)flags;
    if (id != kTouchDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (out_caps) FillGamepadCapabilities(out_caps);
    return X_ERROR_SUCCESS;
  }

  X_RESULT SetDeviceVibration(DeviceId id, X_INPUT_VIBRATION* vibration) override {
    if (id != kTouchDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
#if defined(__ANDROID__)
    const bool gamepad_rumbles = touch_->UsingGamepad() && touch_->AnyRumbleGamepadConnected();
    if (!vibration || !is_active() || HostUiOpen() || gamepad_rumbles) {
      StopPhoneVibration();
    } else {
      SetPhoneVibration(vibration->left_motor_speed, vibration->right_motor_speed, NowMs());
    }
#else
    (void)vibration;
#endif
    return X_ERROR_SUCCESS;
  }

  X_RESULT GetDeviceKeystroke(DeviceId id, uint32_t flags, X_INPUT_KEYSTROKE* out) override {
    (void)flags;
    if (id != kTouchDevice) return X_ERROR_DEVICE_NOT_CONNECTED;
    if (!out) return X_ERROR_BAD_ARGUMENTS;
    return touch_->PollKeystroke(NowMs(), is_active(), out) ? X_ERROR_SUCCESS : X_ERROR_EMPTY;
  }

  void OnWindowAvailable(rex::ui::Window* window) override {
    if (!window || window_) return;
    window_ = window;
    window->AddInputListener(this, window_z_order());
    window->AddListener(this);
    UpdateViewport(window);
#if defined(__ANDROID__)
    SDL_AddEventWatch(&TouchEventWatch, touch_.get());
    NoteConnectedGamepads(*touch_);
    OpenPhoneHaptic();
#endif
    REXLOG_INFO("TOUCH driver attached to a {}x{} window", window->GetActualPhysicalWidth(),
                window->GetActualPhysicalHeight());
  }

  // The fingers already reached the model through the SDL event watch.
  void OnTouchEvent(rex::ui::TouchEvent& e) override {
    if (e.target()) UpdateViewport(e.target());
    if (HostUiOpen()) return;
    if (!touch_->settings_only()) e.set_handled(true);
    if (touch_->TakeSettingsRequest()) RequestSettingsToggle();
  }

  void OnKeyDown(rex::ui::KeyEvent&) override { touch_->NoteKeyboardMouseInput(NowMs()); }
  void OnMouseDown(rex::ui::MouseEvent&) override { touch_->NoteKeyboardMouseInput(NowMs()); }
  void OnMouseMove(rex::ui::MouseEvent&) override { touch_->NoteKeyboardMouseInput(NowMs()); }

  void OnClosing(rex::ui::UIEvent&) override { Detach(); }
  void OnLostFocus(rex::ui::UISetupEvent&) override {
    touch_->ReleaseAll();
#if defined(__ANDROID__)
    StopPhoneVibration();
#endif
  }
  void OnMinimized(rex::ui::UIEvent&) override {
    touch_->ReleaseAll();
#if defined(__ANDROID__)
    StopPhoneVibration();
#endif
  }
  void OnResize(rex::ui::UISetupEvent& e) override {
    if (e.target()) UpdateViewport(e.target());
  }

 private:
  void UpdateViewport(rex::ui::Window* window) {
    touch_->SetViewport(static_cast<float>(window->GetActualPhysicalWidth()),
                        static_cast<float>(window->GetActualPhysicalHeight()));
  }

  // Open after dispatch so the gear's touch cannot also activate a menu row.
  void RequestSettingsToggle() {
    rex::ui::Window* window = window_;
    if (!window) return;
    window->app_context().CallInUIThreadDeferred([] {
      options::TogglePcOptions(options::OpenSource::kGear);
    });
  }

  void Detach() {
    rex::ui::Window* window = window_;
    if (!window) return;
    window_ = nullptr;
    window->app_context().CallInUIThreadSynchronous([this, window] {
      window->RemoveInputListener(this);
      window->RemoveListener(this);
#if defined(__ANDROID__)
      SDL_RemoveEventWatch(&TouchEventWatch, touch_.get());
      ClosePhoneHaptic();
#endif
    });
    touch_->ReleaseAll();
  }

  std::shared_ptr<TouchControls> touch_;
  // Written on the UI thread only.
  rex::ui::Window* window_ = nullptr;
  std::mutex mutex_;
  touch::PadState last_pad_;
  uint32_t packet_number_ = 0;
};

class TouchOverlay final : public rex::ui::ImGuiDialog {
 public:
  TouchOverlay(rex::ui::ImGuiDrawer* drawer, std::shared_ptr<TouchControls> touch)
      : ImGuiDialog(drawer), touch_(std::move(touch)) {}

#if REX_PLATFORM_ANDROID
  // Redrawn with each guest frame; a repaint at the phone's 120 Hz cost the game GPU time.
  bool WantsContinuousPaint() const override { return false; }
#endif

 protected:
  void OnDraw(ImGuiIO& io) override {
    const int64_t now = NowMs();
    if (!touch_->OverlayVisible(now)) return;
    const TouchViewport viewport = touch_->Viewport();
    if (viewport.width <= 0) return;
    // ImGui draws in logical units, the model works in physical pixels.
    const float k = io.DisplaySize.x / viewport.width;
    const float alpha = std::clamp(static_cast<float>(REXCVAR_GET(gow2_touch_opacity)), 0.f, 1.f);
    // Behind every ImGui window, so the runtime's settings and console stay on top.
    ImDrawList* list = ImGui::GetBackgroundDrawList();
    for (const touch::ControlView& view : touch_->Controls(now)) {
      if (touch_->settings_only() && view.id != touch::ControlId::kSettings) continue;
      touch_draw::DrawButton(list, view, k, alpha);
    }
    if (!touch_->settings_only()) touch_draw::DrawStick(list, touch_->Stick(), k, alpha);
  }

 private:
  std::shared_ptr<TouchControls> touch_;
};

std::weak_ptr<TouchControls> g_touch_controls;

}  // namespace

void ApplyTouchLayout(const std::string& text) {
  if (auto touch = g_touch_controls.lock()) touch->SetLayout(touch::ParseLayout(text));
}

void SetTouchDeadZone(bool needed) { g_own_dead_zone.store(needed, std::memory_order_relaxed); }

touch::LookAngles TakeTouchLook() {
  auto touch = g_touch_controls.lock();
  return touch ? touch->TakeLook(NowMs()) : touch::LookAngles{};
}

void DrawTouchButton(ImDrawList* list, const touch::ControlView& view, float k, float alpha) {
  touch_draw::DrawButton(list, view, k, alpha);
}

void DrawTouchSelection(ImDrawList* list, const touch::ControlView& view, uint32_t colour) {
  touch_draw::DrawOutline(list, view, 1.f, 3.f, colour, 2.5f);
}

uint16_t TakeStickPress() {
#if defined(__ANDROID__)
  return g_stick_press.exchange(0, std::memory_order_relaxed);
#else
  return 0;
#endif
}

uint16_t RawMenuButtons() {
#if defined(__ANDROID__)
  return g_raw_menu_buttons.load(std::memory_order_relaxed);
#else
  return 0;
#endif
}

std::shared_ptr<TouchControls> CreateTouchControls(bool has_touchscreen) {
  const std::string mode = REXCVAR_GET(gow2_touch);
  const bool on = mode == "on" || (mode == "auto" && has_touchscreen);
  REXLOG_INFO("TOUCH controls {} (gow2_touch={}, touchscreen {})", on ? "on" : "off", mode,
              has_touchscreen ? "present" : "absent");
  if (!on) {
#if defined(__ANDROID__)
    if (has_touchscreen) {
      auto button = std::make_shared<TouchControls>(true);
      button->SetLayout(touch::ParseLayout(REXCVAR_GET(gow2_touch_layout)));
      return button;
    }
#endif
    return nullptr;
  }
  auto touch = std::make_shared<TouchControls>();
  g_touch_controls = touch;
  ApplyTouchLayout(REXCVAR_GET(gow2_touch_layout));
  return touch;
}

bool HasTouchControls(const std::shared_ptr<TouchControls>& touch) { return touch && !touch->settings_only(); }

void AddTouchDriver(rex::RuntimeConfig& config, std::shared_ptr<TouchControls> touch) {
  if (!touch) return;
  auto previous = config.input_factory;
  if (!previous) {
    previous = [](bool tool_mode) -> std::unique_ptr<rex::system::IInputSystem> {
      return rex::input::CreateDefaultInputSystem(tool_mode);
    };
  }
  config.input_factory = [previous = std::move(previous), touch = std::move(touch)](
                             bool tool_mode) -> std::unique_ptr<rex::system::IInputSystem> {
    std::unique_ptr<rex::system::IInputSystem> system = previous(tool_mode);
    if (system && !tool_mode) {
      // ReXApp's factory and CreateDefaultInputSystem both build a rex::input::InputSystem.
      static_cast<rex::input::InputSystem*>(system.get())
          ->AddDriver(std::make_unique<TouchInputDriver>(touch));
    }
    return system;
  };
}

std::unique_ptr<rex::ui::ImGuiDialog> CreateTouchOverlay(rex::ui::ImGuiDrawer* drawer,
                                                         std::shared_ptr<TouchControls> touch) {
  if (!drawer || !touch) return nullptr;
  return std::make_unique<TouchOverlay>(drawer, std::move(touch));
}

}  // namespace rex::glue
