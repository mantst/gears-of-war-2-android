// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// On-screen touch controls as a pure model: the layout, which finger owns which control, and the
// virtual Xbox 360 pad the fingers produce. No SDK, SDL or ImGui types, so it is tested on any host
// (android/gamelibs/tests/touch_model_test.cpp). Coordinates are pixels of a landscape viewport,
// times are milliseconds of any monotonic clock.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace rex::glue::touch {

namespace button {
constexpr uint16_t kDpadUp = 0x0001;
constexpr uint16_t kDpadDown = 0x0002;
constexpr uint16_t kDpadLeft = 0x0004;
constexpr uint16_t kDpadRight = 0x0008;
constexpr uint16_t kStart = 0x0010;
constexpr uint16_t kBack = 0x0020;
constexpr uint16_t kLeftThumb = 0x0040;
constexpr uint16_t kRightThumb = 0x0080;
constexpr uint16_t kLeftShoulder = 0x0100;
constexpr uint16_t kRightShoulder = 0x0200;
constexpr uint16_t kA = 0x1000;
constexpr uint16_t kB = 0x2000;
constexpr uint16_t kX = 0x4000;
constexpr uint16_t kY = 0x8000;
}  // namespace button

struct PadState {
  uint16_t buttons = 0;
  uint8_t left_trigger = 0;
  uint8_t right_trigger = 0;
  int16_t thumb_lx = 0;
  int16_t thumb_ly = 0;
  int16_t thumb_rx = 0;
  int16_t thumb_ry = 0;

  bool operator==(const PadState&) const = default;
};

// The layout lists the controls in this order.
enum class ControlId : uint8_t {
  kFire,
  kAim,
  kA,
  kB,
  kX,
  kY,
  kRightShoulder,
  kLeftShoulder,
  kDpadUp,
  kDpadDown,
  kDpadLeft,
  kDpadRight,
  kStart,
  kBack,
  kRightThumb,
  kSettings,
  kAimFire,  // LT and RT together: aims and shoots with one finger
  kMove,     // the left stick: its resting place and size, see TouchModel::Stick
};
constexpr size_t kControlCount = 18;

// Who reads the pad: every guest thread that calls XamInputGetState, and the key-event reader, has
// to see every press itself (the game thread reads every slow frame, another thread every 16 ms).
using ConsumerId = uint64_t;

struct ControlSpec {
  ControlId id;
  float x;       // centre, fraction of the viewport width
  float y;       // centre, fraction of the viewport height
  float radius;  // fraction of the viewport height at scale 1
  const char* label;
  float scale = 1.0f;  // its own size in the default layout
};

const std::array<ControlSpec, kControlCount>& DefaultLayout();

// A control's outline in units of its radius: half its width and height, and the rounding of its corners.
struct ControlShape {
  float half_width = 1.0f;
  float half_height = 1.0f;
  float rounding = 1.0f;
};
ControlShape ShapeOf(ControlId id);

// Where the player put a control: centre as fractions of the viewport, its own size on top of the
// size of all controls, and whether it is shown at all.
struct Placement {
  float x = 0;
  float y = 0;
  float scale = 1.0f;
  bool visible = true;
};
// In the order of ControlId.
using Layout = std::array<Placement, kControlCount>;

constexpr float kMinControlScale = 0.5f;
constexpr float kMaxControlScale = 2.5f;

Layout DefaultPlacements();
// The text kept in gow2_touch_layout: only the controls that differ from the default, as
// "name=x,y,size,shown;" with x and y in 1/10000 of the viewport and size in percent.
std::string FormatLayout(const Layout& layout);
// Skips what it cannot read; the settings gear is always shown.
Layout ParseLayout(std::string_view text);

// Turns a look speed (viewport heights per second, y up) into right-stick deflection.
void ShapeLook(float raw_x, float raw_y, float dead_zone, float* out_x, float* out_y);

struct Settings {
  float scale = 1.0f;
  float look_gain = 1.0f;
  bool aim_toggle = false;
  // Drags turn the camera by an angle instead of moving the right stick. A stick has a top speed that an
  // ordinary drag already reaches, so with it a higher look_gain changed nothing.
  bool direct_look = false;
  // The game ignores the start of the stick's way (30 %); without that the model does.
  bool game_dead_zone = true;
};

// Radians.
struct LookAngles {
  float right = 0;
  float up = 0;
};

struct ControlView {
  ControlId id;
  float x;
  float y;
  float radius;
  const char* label;
  bool pressed;
};

struct StickView {
  bool active = false;
  bool visible = true;  // a hidden stick still works, it only shows under the finger
  float base_x = 0;
  float base_y = 0;
  float knob_x = 0;
  float knob_y = 0;
  float radius = 0;
};

// Moves, sizes and hides controls for the layout screen. The four D-pad buttons act as one.
class LayoutEditor {
 public:
  LayoutEditor(const Layout& layout, float width, float height, float all_scale);

  void PointerDown(float x, float y);
  void PointerMove(float x, float y);
  void PointerUp();
  // Steps the size of the selected control.
  void Resize(float step);
  void ToggleVisible();
  void ResetAll();

  const Layout& layout() const { return layout_; }
  bool has_selection() const { return selected_ >= 0; }
  ControlId selected() const { return static_cast<ControlId>(selected_); }
  bool IsSelected(ControlId id) const;
  bool CanHide() const { return has_selection() && selected() != ControlId::kSettings; }
  bool dragging() const { return dragging_; }
  std::vector<ControlView> Controls() const;

 private:
  bool InGroup(size_t index) const;
  float Radius(size_t index) const;
  void MoveBy(float dx, float dy);
  void KeepInside();

  Layout layout_;
  float width_;
  float height_;
  float all_scale_;
  int selected_ = -1;
  bool dragging_ = false;
  float last_x_ = 0;
  float last_y_ = 0;
};

class TouchModel {
 public:
  void SetViewport(float width, float height);
  void SetSettings(const Settings& settings);
  void SetLayout(const Layout& layout) { layout_ = layout; }

  void PointerDown(uint32_t pointer, float x, float y, int64_t now_ms);
  void IgnorePointer(uint32_t pointer, int64_t now_ms);
  void PointerMove(uint32_t pointer, float x, float y, int64_t now_ms);
  void PointerUp(uint32_t pointer, int64_t now_ms);
  void ReleaseAll();
  void DropPendingInput();

  // How far the camera should turn for the drags since the last call: x to the right, y up. Only with
  // Settings::direct_look; the right stick then stays still. Drags the game did not ask for in time (a
  // loading screen) are dropped.
  LookAngles TakeLook(int64_t now_ms);

  PadState Sample(ConsumerId consumer, int64_t now_ms) const;
  void Acknowledge(ConsumerId consumer, const PadState& reported, int64_t now_ms);
  bool TakeSettingsRequest();

  std::vector<ControlView> Controls(int64_t now_ms) const;
  StickView Stick() const;
  bool HasPointers() const;

 private:
  static constexpr int64_t kNeverMs = std::numeric_limits<int64_t>::min() / 4;

  enum class PointerTarget : uint8_t {
    kNone,
    kButton,
    kStick,
    kLook,
  };

  struct TrackedPointer {
    uint32_t id = 0;
    PointerTarget target = PointerTarget::kNone;
    ControlId button_id = ControlId::kFire;
    float down_x = 0;
    float down_y = 0;
    int64_t down_ms = 0;
    float last_x = 0;
    float last_y = 0;
    bool dragging = false;
  };

  struct LookTravel {
    uint64_t seq = 0;
    int64_t ms = 0;
    float dx = 0;
    float dy = 0;
  };

  struct ConsumerState {
    ConsumerId id = 0;
    uint32_t pending = 0;
    uint32_t rearm = 0;
    uint32_t last_reported = 0;
    int64_t last_poll_ms = kNeverMs;
    uint64_t look_seq = 0;
    int64_t last_look_poll_ms = kNeverMs;
    int16_t last_look_rx = 0;
    int16_t last_look_ry = 0;
  };

  TrackedPointer* FindPointer(uint32_t pointer);
  void TrackPointer(uint32_t pointer, PointerTarget target, ControlId button_id, float x, float y,
                    int64_t now_ms);
  void PressControl(uint32_t pointer, ControlId id, float x, float y, int64_t now_ms);
  void RegisterPress(ControlId id, int64_t now_ms);
  float StickRadius() const;
  bool InStickZone(float x, float y) const;
  PointerTarget ClaimStickOrLook(float x, float y);
  void MoveDraggableButton(TrackedPointer& ptr, float x, float y, int64_t now_ms);
  void AddLookTravel(float dx, float dy, int64_t now_ms);

  const ConsumerState* FindConsumer(ConsumerId id) const;
  ConsumerState& ConsumerFor(ConsumerId id);
  void ForgetIdleConsumers(int64_t now_ms);
  bool IsHeld(ControlId id) const;
  bool IsPending(const ConsumerState& consumer, ControlId id, int64_t now_ms) const;
  bool IsPendingForAnyone(ControlId id, int64_t now_ms) const;
  bool IsPressedFor(const ConsumerState& consumer, ControlId id, int64_t now_ms) const;
  void AddControl(PadState& state, ControlId id, bool pressed) const;
  void LeftStick(PadState& state) const;
  void LookStick(const ConsumerState& consumer, int64_t now_ms, int16_t* rx, int16_t* ry) const;
  uint32_t ReportedBits(const PadState& reported) const;
  void ClearAcknowledgedPresses(ConsumerState& consumer, uint32_t reported_bits, int64_t now_ms);
  void MarkLookRead(ConsumerState& consumer, const PadState& reported, int64_t now_ms);

  float width_ = 0;
  float height_ = 0;
  Settings settings_;
  Layout layout_ = DefaultPlacements();

  std::vector<TrackedPointer> pointers_;
  std::array<int64_t, kControlCount> press_ms_{};
  std::vector<ConsumerState> consumers_;
  bool aim_toggle_flag_ = false;
  bool settings_requested_ = false;

  bool stick_active_ = false;
  float stick_base_x_ = 0;
  float stick_base_y_ = 0;
  float stick_curr_x_ = 0;
  float stick_curr_y_ = 0;

  bool look_active_ = false;
  std::vector<LookTravel> look_travel_;
  uint64_t last_look_seq_ = 0;
  float direct_x_ = 0;  // pixels
  float direct_y_ = 0;
  int64_t last_direct_ms_ = kNeverMs;
};

}  // namespace rex::glue::touch
