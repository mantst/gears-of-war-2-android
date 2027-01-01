// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors

#include "gow2_touch_model.h"

#include <algorithm>
#include <charconv>
#include <cmath>

namespace rex::glue::touch {

namespace {

constexpr float kStickZoneMaxX = 0.40f;
constexpr float kStickZoneMinY = 0.15f;
constexpr float kHitSlop = 1.2f;
// A tap stays pressed until the game has read it, and at least this long.
constexpr int64_t kMinPressMs = 100;
// Longer than the slowest game frame measured on the phone (1.3 s); an older tap is dropped.
constexpr int64_t kMaxPendingMs = 2000;
// A reader that has not polled for this long (a finished thread) is forgotten.
constexpr int64_t kForgetConsumerMs = 10000;
// Polls closer than this are one frame reading the pad twice: they get the same look value.
constexpr int64_t kMinLookIntervalMs = 16;
constexpr int64_t kMaxLookIntervalMs = 1500;
// Direct look: a drag over the height of the screen, at look_gain 1.
constexpr float kLookRadiansPerHeight = 100.0f * 3.14159265f / 180.0f;
constexpr float kLookFullSpeed = 1.0f;
constexpr float kGameDeadZone = 0.30f;
constexpr float kLookNoise = 0.02f;
constexpr float kLookSnapStartDeg = 8.0f;
constexpr float kLookSnapEndDeg = 16.0f;
constexpr float kDragSlop = 0.02f;
constexpr uint8_t kTriggerPressed = 128;

constexpr int16_t kAxisMax = 32767;
constexpr uint8_t kTriggerMax = 255;
constexpr float kMsPerSecond = 1000.0f;
constexpr float kRightAngleDeg = 90.0f;
constexpr float kHalfRightAngleDeg = 45.0f;
constexpr float kDegPerRad = 57.29577951308232f;

uint32_t ControlBit(ControlId id) {
  return 1u << static_cast<uint32_t>(id);
}

ControlId ControlAt(size_t index) {
  return static_cast<ControlId>(index);
}

uint16_t ButtonMask(ControlId id) {
  switch (id) {
    case ControlId::kA:
      return button::kA;
    case ControlId::kB:
      return button::kB;
    case ControlId::kX:
      return button::kX;
    case ControlId::kY:
      return button::kY;
    case ControlId::kRightShoulder:
      return button::kRightShoulder;
    case ControlId::kLeftShoulder:
      return button::kLeftShoulder;
    case ControlId::kDpadUp:
      return button::kDpadUp;
    case ControlId::kDpadDown:
      return button::kDpadDown;
    case ControlId::kDpadLeft:
      return button::kDpadLeft;
    case ControlId::kDpadRight:
      return button::kDpadRight;
    case ControlId::kStart:
      return button::kStart;
    case ControlId::kBack:
      return button::kBack;
    case ControlId::kRightThumb:
      return button::kRightThumb;
    default:
      return 0;
  }
}

bool IsReportedPressed(const PadState& reported, ControlId id) {
  switch (id) {
    case ControlId::kFire:
      return reported.right_trigger >= kTriggerPressed;
    case ControlId::kAim:
      return reported.left_trigger >= kTriggerPressed;
    case ControlId::kAimFire:
      return reported.left_trigger >= kTriggerPressed && reported.right_trigger >= kTriggerPressed;
    default:
      return (reported.buttons & ButtonMask(id)) != 0;
  }
}

bool DragsTheCamera(ControlId id) {
  return id == ControlId::kFire || id == ControlId::kAim || id == ControlId::kAimFire;
}

// Names in gow2.toml, in the order of ControlId.
constexpr std::array<std::string_view, kControlCount> kControlNames = {
    "rt",      "lt",        "a",         "b",          "x",     "y",    "rb", "lb",
    "dpad_up", "dpad_down", "dpad_left", "dpad_right", "start", "back", "r3", "gear",
    "aim_fire", "move"};

constexpr float kPositionUnits = 10000.0f;
constexpr float kPercent = 100.0f;

struct StoredPlacement {
  int x, y, scale, visible;
  bool operator==(const StoredPlacement&) const = default;
};

StoredPlacement ToStored(const Placement& p) {
  return {static_cast<int>(std::lround(p.x * kPositionUnits)),
          static_cast<int>(std::lround(p.y * kPositionUnits)),
          static_cast<int>(std::lround(p.scale * kPercent)), p.visible ? 1 : 0};
}

bool ParseNumbers(std::string_view text, std::array<int, 4>* out) {
  for (size_t i = 0; i < out->size(); ++i) {
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, (*out)[i]);
    if (result.ec != std::errc{}) return false;
    text.remove_prefix(static_cast<size_t>(result.ptr - text.data()));
    const bool last = i + 1 == out->size();
    if (last) return text.empty();
    if (text.empty() || text.front() != ',') return false;
    text.remove_prefix(1);
  }
  return false;
}

void ParsePlacement(std::string_view entry, Layout* layout) {
  const size_t equals = entry.find('=');
  if (equals == std::string_view::npos) return;
  const auto name = std::find(kControlNames.begin(), kControlNames.end(), entry.substr(0, equals));
  std::array<int, 4> numbers{};
  if (name == kControlNames.end() || !ParseNumbers(entry.substr(equals + 1), &numbers)) return;
  const size_t index = static_cast<size_t>(name - kControlNames.begin());
  Placement& placement = (*layout)[index];
  placement.x = std::clamp(static_cast<float>(numbers[0]) / kPositionUnits, 0.0f, 1.0f);
  placement.y = std::clamp(static_cast<float>(numbers[1]) / kPositionUnits, 0.0f, 1.0f);
  placement.scale =
      std::clamp(static_cast<float>(numbers[2]) / kPercent, kMinControlScale, kMaxControlScale);
  placement.visible = numbers[3] != 0 || ControlAt(index) == ControlId::kSettings;
}

bool IsDpad(ControlId id) {
  return id >= ControlId::kDpadUp && id <= ControlId::kDpadRight;
}

int FindNearestButton(const Layout& layout, float x, float y, float width, float height, float scale,
                      bool editing) {
  int best_index = -1;
  float best_dist_sq = 0.0f;
  for (size_t i = 0; i < kControlCount; ++i) {
    if (!layout[i].visible && !editing) continue;
    if (ControlAt(i) == ControlId::kMove && !editing) continue;  // not a button, see ClaimStickOrLook
    const float max_dist = DefaultLayout()[i].radius * height * scale * layout[i].scale * kHitSlop;
    const float dx = x - layout[i].x * width;
    const float dy = y - layout[i].y * height;
    const float dist_sq = dx * dx + dy * dy;
    if (dist_sq > max_dist * max_dist) continue;
    if (best_index < 0 || dist_sq < best_dist_sq) {
      best_dist_sq = dist_sq;
      best_index = static_cast<int>(i);
    }
  }
  return best_index;
}

// 0 near an axis, the drag's own angle further out, and a ramp between them so the direction never
// jumps; d is the angle to the nearest axis.
float SnapAngleToAxis(float d) {
  if (d < kLookSnapStartDeg) return 0.0f;
  if (d < kLookSnapEndDeg) return 2.0f * (d - kLookSnapStartDeg);
  return d;
}

float ShapeLookMagnitude(float magnitude, float dead_zone) {
  // The game's look response past its dead zone is convex; the square root keeps slow drags from
  // vanishing in it.
  return dead_zone + (1.0f - dead_zone) * std::sqrt(std::min(magnitude, 1.0f));
}

float SignOf(float value) {
  return value < 0.0f ? -1.0f : 1.0f;
}

int16_t QuantizeAxis(float normalized) {
  const float rounded = std::round(normalized * static_cast<float>(kAxisMax));
  const int32_t clamped = std::clamp<int32_t>(static_cast<int32_t>(rounded), -kAxisMax, kAxisMax);
  return static_cast<int16_t>(clamped);
}

}  // namespace

const std::array<ControlSpec, kControlCount>& DefaultLayout() {
  static constexpr std::array<ControlSpec, kControlCount> kLayout = {{
      {ControlId::kFire, 0.7508f, 0.8749f, 0.085f, "RT", 0.8f},
      {ControlId::kAim, 0.0518f, 0.6200f, 0.068f, "LT"},
      {ControlId::kA, 0.8405f, 0.8762f, 0.060f, "A"},
      {ControlId::kB, 0.9333f, 0.7911f, 0.060f, "B"},
      {ControlId::kX, 0.8281f, 0.4717f, 0.060f, "X"},
      {ControlId::kY, 0.9462f, 0.4284f, 0.060f, "Y"},
      {ControlId::kRightShoulder, 0.8660f, 0.3294f, 0.055f, "RB"},
      {ControlId::kLeftShoulder, 0.0513f, 0.3144f, 0.055f, "LB"},
      {ControlId::kDpadUp, 0.1537f, 0.3550f, 0.045f, "^"},
      {ControlId::kDpadDown, 0.1537f, 0.5550f, 0.045f, "v"},
      {ControlId::kDpadLeft, 0.1037f, 0.4550f, 0.045f, "<"},
      {ControlId::kDpadRight, 0.2037f, 0.4550f, 0.045f, ">"},
      {ControlId::kStart, 0.8621f, 0.0656f, 0.040f, "START"},
      {ControlId::kBack, 0.7821f, 0.0656f, 0.040f, "BACK"},
      {ControlId::kRightThumb, 0.9277f, 0.2333f, 0.040f, "R3"},
      {ControlId::kSettings, 0.965f, 0.07f, 0.035f, "Settings"},
      {ControlId::kAimFire, 0.9031f, 0.6011f, 0.068f, "LT+RT"},
      // As far from the bottom of the screen as from the D-pad above it.
      {ControlId::kMove, 0.17f, 0.7996f, 0.10f, ""},
  }};
  return kLayout;
}

ControlShape ShapeOf(ControlId id) {
  switch (id) {
    case ControlId::kStart:
    case ControlId::kBack:
      return {1.2f, 0.65f, 0.3f};
    case ControlId::kLeftShoulder:
    case ControlId::kRightShoulder:
      return {1.2f, 0.72f, 0.4f};
    case ControlId::kDpadUp:
    case ControlId::kDpadDown:
    case ControlId::kDpadLeft:
    case ControlId::kDpadRight:
      return {0.98f, 0.98f, 0.25f};
    default:
      return {};
  }
}

Layout DefaultPlacements() {
  Layout layout;
  for (size_t i = 0; i < kControlCount; ++i) {
    const ControlSpec& spec = DefaultLayout()[i];
    layout[i] = Placement{.x = spec.x, .y = spec.y, .scale = spec.scale};
  }
  return layout;
}

std::string FormatLayout(const Layout& layout) {
  const Layout defaults = DefaultPlacements();
  std::string text;
  for (size_t i = 0; i < kControlCount; ++i) {
    const StoredPlacement stored = ToStored(layout[i]);
    if (stored == ToStored(defaults[i])) continue;
    text += std::string(kControlNames[i]) + "=" + std::to_string(stored.x) + "," +
            std::to_string(stored.y) + "," + std::to_string(stored.scale) + "," +
            std::to_string(stored.visible) + ";";
  }
  return text;
}

Layout ParseLayout(std::string_view text) {
  Layout layout = DefaultPlacements();
  while (!text.empty()) {
    const size_t end = text.find(';');
    ParsePlacement(text.substr(0, end), &layout);
    if (end == std::string_view::npos) break;
    text.remove_prefix(end + 1);
  }
  return layout;
}

LayoutEditor::LayoutEditor(const Layout& layout, float width, float height, float all_scale)
    : layout_(layout), width_(width), height_(height), all_scale_(all_scale) {}

bool LayoutEditor::InGroup(size_t index) const {
  if (selected_ < 0) return false;
  if (static_cast<size_t>(selected_) == index) return true;
  return IsDpad(selected()) && IsDpad(ControlAt(index));
}

bool LayoutEditor::IsSelected(ControlId id) const { return InGroup(static_cast<size_t>(id)); }

float LayoutEditor::Radius(size_t index) const {
  return DefaultLayout()[index].radius * height_ * all_scale_ * layout_[index].scale;
}

void LayoutEditor::PointerDown(float x, float y) {
  dragging_ = false;
  if (width_ <= 0.0f || height_ <= 0.0f) return;
  selected_ = FindNearestButton(layout_, x, y, width_, height_, all_scale_, true);
  dragging_ = selected_ >= 0;
  last_x_ = x;
  last_y_ = y;
}

void LayoutEditor::PointerMove(float x, float y) {
  if (!dragging_) return;
  MoveBy(x - last_x_, y - last_y_);
  last_x_ = x;
  last_y_ = y;
}

void LayoutEditor::PointerUp() {
  if (dragging_) KeepInside();
  dragging_ = false;
}

void LayoutEditor::MoveBy(float dx, float dy) {
  for (size_t i = 0; i < kControlCount; ++i) {
    if (!InGroup(i)) continue;
    layout_[i].x += dx / width_;
    layout_[i].y += dy / height_;
  }
}

// Brings the whole group back by the same amount, so the D-pad keeps its shape.
void LayoutEditor::KeepInside() {
  float left = 0.0f, right = 0.0f, up = 0.0f, down = 0.0f;
  for (size_t i = 0; i < kControlCount; ++i) {
    if (!InGroup(i)) continue;
    const float r = Radius(i);
    const float half = r * std::max(1.0f, ShapeOf(ControlAt(i)).half_width);
    left = std::max(left, half - layout_[i].x * width_);
    right = std::max(right, layout_[i].x * width_ + half - width_);
    up = std::max(up, r - layout_[i].y * height_);
    down = std::max(down, layout_[i].y * height_ + r - height_);
  }
  MoveBy(left > 0.0f ? left : -right, up > 0.0f ? up : -down);
}

void LayoutEditor::Resize(float step) {
  if (!has_selection()) return;
  const float old_scale = layout_[static_cast<size_t>(selected_)].scale;
  const float new_scale = std::clamp(old_scale + step, kMinControlScale, kMaxControlScale);
  float centre_x = 0.0f, centre_y = 0.0f;
  int count = 0;
  for (size_t i = 0; i < kControlCount; ++i) {
    if (!InGroup(i)) continue;
    centre_x += layout_[i].x;
    centre_y += layout_[i].y;
    ++count;
  }
  centre_x /= static_cast<float>(count);
  centre_y /= static_cast<float>(count);
  const float ratio = new_scale / old_scale;
  for (size_t i = 0; i < kControlCount; ++i) {
    if (!InGroup(i)) continue;
    layout_[i].scale = new_scale;
    layout_[i].x = centre_x + (layout_[i].x - centre_x) * ratio;
    layout_[i].y = centre_y + (layout_[i].y - centre_y) * ratio;
  }
  KeepInside();
}

void LayoutEditor::ToggleVisible() {
  if (!CanHide()) return;
  const bool visible = !layout_[static_cast<size_t>(selected_)].visible;
  for (size_t i = 0; i < kControlCount; ++i) {
    if (InGroup(i)) layout_[i].visible = visible;
  }
}

void LayoutEditor::ResetAll() {
  layout_ = DefaultPlacements();
  selected_ = -1;
  dragging_ = false;
}

std::vector<ControlView> LayoutEditor::Controls() const {
  std::vector<ControlView> views;
  for (size_t i = 0; i < kControlCount; ++i) {
    views.push_back(ControlView{
        .id = ControlAt(i),
        .x = layout_[i].x * width_,
        .y = layout_[i].y * height_,
        .radius = Radius(i),
        .label = DefaultLayout()[i].label,
        .pressed = InGroup(i),
    });
  }
  return views;
}

void ShapeLook(float raw_x, float raw_y, float dead_zone, float* out_x, float* out_y) {
  const float magnitude = std::hypot(raw_x, raw_y);
  if (magnitude < kLookNoise) {
    *out_x = 0.0f;
    *out_y = 0.0f;
    return;
  }
  const float shaped = ShapeLookMagnitude(magnitude, dead_zone);
  const float angle = std::atan2(std::abs(raw_y), std::abs(raw_x)) * kDegPerRad;
  const float to_axis = std::min(angle, kRightAngleDeg - angle);
  const float snapped = SnapAngleToAxis(to_axis);
  const float out_angle = angle <= kHalfRightAngleDeg ? snapped : kRightAngleDeg - snapped;
  *out_x = SignOf(raw_x) * shaped * std::cos(out_angle / kDegPerRad);
  *out_y = SignOf(raw_y) * shaped * std::sin(out_angle / kDegPerRad);
}

void TouchModel::SetViewport(float width, float height) {
  width_ = width;
  height_ = height;
}

void TouchModel::SetSettings(const Settings& settings) {
  settings_ = settings;
}

TouchModel::TrackedPointer* TouchModel::FindPointer(uint32_t pointer) {
  auto it = std::find_if(pointers_.begin(), pointers_.end(),
                         [pointer](const TrackedPointer& p) { return p.id == pointer; });
  return it == pointers_.end() ? nullptr : &*it;
}

void TouchModel::TrackPointer(uint32_t pointer, PointerTarget target, ControlId button_id, float x,
                              float y, int64_t now_ms) {
  pointers_.push_back(TrackedPointer{
      .id = pointer,
      .target = target,
      .button_id = button_id,
      .down_x = x,
      .down_y = y,
      .down_ms = now_ms,
      .last_x = x,
      .last_y = y,
  });
}

void TouchModel::PointerDown(uint32_t pointer, float x, float y, int64_t now_ms) {
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return;
  }
  if (FindPointer(pointer)) {
    PointerUp(pointer, now_ms);
  }
  const int index = FindNearestButton(layout_, x, y, width_, height_, settings_.scale, false);
  if (index >= 0) {
    PressControl(pointer, ControlAt(static_cast<size_t>(index)), x, y, now_ms);
    return;
  }
  TrackPointer(pointer, ClaimStickOrLook(x, y), ControlId::kFire, x, y, now_ms);
}

void TouchModel::PressControl(uint32_t pointer, ControlId id, float x, float y, int64_t now_ms) {
  if (id == ControlId::kSettings) {
    settings_requested_ = true;
  } else if (id == ControlId::kAim && settings_.aim_toggle) {
    aim_toggle_flag_ = !aim_toggle_flag_;
  } else {
    RegisterPress(id, now_ms);
  }
  TrackPointer(pointer, PointerTarget::kButton, id, x, y, now_ms);
}

// A press every reader has to see once even when the finger lifts before its next poll. A reader
// that last saw this control pressed first has to see it released.
void TouchModel::RegisterPress(ControlId id, int64_t now_ms) {
  const bool was_held = IsHeld(id);
  const uint32_t bit = ControlBit(id);
  press_ms_[static_cast<size_t>(id)] = now_ms;
  for (ConsumerState& consumer : consumers_) {
    if (now_ms - consumer.last_poll_ms > kMaxPendingMs) continue;
    if (!was_held && (consumer.last_reported & bit)) consumer.rearm |= bit;
    consumer.pending |= bit;
  }
}

float TouchModel::StickRadius() const {
  const size_t index = static_cast<size_t>(ControlId::kMove);
  return DefaultLayout()[index].radius * height_ * settings_.scale * layout_[index].scale;
}

// The side of the screen the stick rests on, and the stick itself wherever it is.
bool TouchModel::InStickZone(float x, float y) const {
  const Placement& rest = layout_[static_cast<size_t>(ControlId::kMove)];
  if (std::hypot(x - rest.x * width_, y - rest.y * height_) <= StickRadius()) return true;
  const float from_edge = rest.x > 0.5f ? width_ - x : x;
  return from_edge < kStickZoneMaxX * width_ && y > kStickZoneMinY * height_;
}

TouchModel::PointerTarget TouchModel::ClaimStickOrLook(float x, float y) {
  const bool stick_side = (layout_[static_cast<size_t>(ControlId::kMove)].x > 0.5f ? width_ - x : x) <
                          kStickZoneMaxX * width_;
  if (stick_side || InStickZone(x, y)) {
    if (!InStickZone(x, y) || stick_active_) return PointerTarget::kNone;
    stick_active_ = true;
    stick_base_x_ = x;
    stick_base_y_ = y;
    stick_curr_x_ = x;
    stick_curr_y_ = y;
    return PointerTarget::kStick;
  }
  if (look_active_) return PointerTarget::kNone;
  look_active_ = true;
  return PointerTarget::kLook;
}

void TouchModel::IgnorePointer(uint32_t pointer, int64_t now_ms) {
  if (FindPointer(pointer)) {
    PointerUp(pointer, now_ms);
  }
  TrackPointer(pointer, PointerTarget::kNone, ControlId::kFire, 0.0f, 0.0f, now_ms);
}

void TouchModel::PointerMove(uint32_t pointer, float x, float y, int64_t now_ms) {
  TrackedPointer* ptr = FindPointer(pointer);
  if (!ptr) {
    return;
  }
  if (ptr->target == PointerTarget::kStick) {
    stick_curr_x_ = x;
    stick_curr_y_ = y;
  } else if (ptr->target == PointerTarget::kLook) {
    AddLookTravel(x - ptr->last_x, y - ptr->last_y, now_ms);
    ptr->last_x = x;
    ptr->last_y = y;
  } else if (ptr->target == PointerTarget::kButton && DragsTheCamera(ptr->button_id)) {
    MoveDraggableButton(*ptr, x, y, now_ms);
  }
}

// A finger on RT or LT that slides past a small slop also turns the camera, as in mobile shooters,
// so aiming, firing and looking need two fingers on the right side instead of three.
void TouchModel::MoveDraggableButton(TrackedPointer& ptr, float x, float y, int64_t now_ms) {
  if (ptr.dragging) {
    AddLookTravel(x - ptr.last_x, y - ptr.last_y, now_ms);
  } else if (std::hypot(x - ptr.down_x, y - ptr.down_y) > kDragSlop * height_) {
    ptr.dragging = true;
  } else {
    return;
  }
  ptr.last_x = x;
  ptr.last_y = y;
}

void TouchModel::AddLookTravel(float dx, float dy, int64_t now_ms) {
  if (settings_.direct_look) {
    direct_x_ += dx;
    direct_y_ += dy;
    return;
  }
  look_travel_.push_back(LookTravel{++last_look_seq_, now_ms, dx, dy});
  const int64_t oldest = now_ms - kMaxLookIntervalMs;
  std::erase_if(look_travel_, [oldest](const LookTravel& step) { return step.ms < oldest; });
}

LookAngles TouchModel::TakeLook(int64_t now_ms) {
  LookAngles look;
  const bool in_time = now_ms - last_direct_ms_ <= kMaxLookIntervalMs;
  last_direct_ms_ = now_ms;
  if (settings_.direct_look && in_time && height_ > 0.0f) {
    const float scale = settings_.look_gain * kLookRadiansPerHeight / height_;
    look = {.right = direct_x_ * scale, .up = -direct_y_ * scale};
  }
  direct_x_ = 0.0f;
  direct_y_ = 0.0f;
  return look;
}

void TouchModel::PointerUp(uint32_t pointer, int64_t now_ms) {
  (void)now_ms;
  TrackedPointer* ptr = FindPointer(pointer);
  if (!ptr) {
    return;
  }
  if (ptr->target == PointerTarget::kStick) {
    stick_active_ = false;
  } else if (ptr->target == PointerTarget::kLook) {
    // Its travel stays until each reader's next poll, so a flick between two polls still turns.
    look_active_ = false;
  }
  std::erase_if(pointers_, [pointer](const TrackedPointer& p) { return p.id == pointer; });
}

void TouchModel::ReleaseAll() {
  pointers_.clear();
  for (ConsumerState& consumer : consumers_) {
    consumer.pending = 0;
    consumer.rearm = 0;
    consumer.last_look_rx = 0;
    consumer.last_look_ry = 0;
  }
  aim_toggle_flag_ = false;
  settings_requested_ = false;
  stick_active_ = false;
  stick_base_x_ = 0.0f;
  stick_base_y_ = 0.0f;
  stick_curr_x_ = 0.0f;
  stick_curr_y_ = 0.0f;
  look_active_ = false;
  look_travel_.clear();
  direct_x_ = 0.0f;
  direct_y_ = 0.0f;
}

void TouchModel::DropPendingInput() {
  for (ConsumerState& consumer : consumers_) {
    consumer.pending = 0;
    consumer.rearm = 0;
  }
  look_travel_.clear();
  direct_x_ = 0.0f;
  direct_y_ = 0.0f;
}

const TouchModel::ConsumerState* TouchModel::FindConsumer(ConsumerId id) const {
  auto it = std::find_if(consumers_.begin(), consumers_.end(),
                         [id](const ConsumerState& c) { return c.id == id; });
  return it == consumers_.end() ? nullptr : &*it;
}

TouchModel::ConsumerState& TouchModel::ConsumerFor(ConsumerId id) {
  auto it = std::find_if(consumers_.begin(), consumers_.end(),
                         [id](const ConsumerState& c) { return c.id == id; });
  if (it != consumers_.end()) return *it;
  consumers_.push_back(ConsumerState{.id = id, .look_seq = last_look_seq_});
  return consumers_.back();
}

void TouchModel::ForgetIdleConsumers(int64_t now_ms) {
  std::erase_if(consumers_, [now_ms](const ConsumerState& c) {
    return now_ms - c.last_poll_ms > kForgetConsumerMs;
  });
}

bool TouchModel::IsHeld(ControlId id) const {
  return std::any_of(pointers_.begin(), pointers_.end(), [id](const TrackedPointer& p) {
    return p.target == PointerTarget::kButton && p.button_id == id;
  });
}

bool TouchModel::IsPending(const ConsumerState& consumer, ControlId id, int64_t now_ms) const {
  if (!(consumer.pending & ControlBit(id))) return false;
  return now_ms - press_ms_[static_cast<size_t>(id)] <= kMaxPendingMs;
}

bool TouchModel::IsPendingForAnyone(ControlId id, int64_t now_ms) const {
  return std::any_of(consumers_.begin(), consumers_.end(), [&](const ConsumerState& consumer) {
    return IsPending(consumer, id, now_ms);
  });
}

bool TouchModel::IsPressedFor(const ConsumerState& consumer, ControlId id, int64_t now_ms) const {
  if (consumer.rearm & ControlBit(id)) return false;
  return IsHeld(id) || IsPending(consumer, id, now_ms);
}

void TouchModel::AddControl(PadState& state, ControlId id, bool pressed) const {
  if (id == ControlId::kFire) {
    if (pressed) state.right_trigger = kTriggerMax;
  } else if (id == ControlId::kAim) {
    const bool aiming = settings_.aim_toggle ? aim_toggle_flag_ : pressed;
    if (aiming) state.left_trigger = kTriggerMax;
  } else if (id == ControlId::kAimFire) {
    if (pressed) state.left_trigger = state.right_trigger = kTriggerMax;
  } else if (pressed) {
    state.buttons |= ButtonMask(id);
  }
}

void TouchModel::LeftStick(PadState& state) const {
  const float r = StickRadius();
  if (!stick_active_ || r <= 0.0f) {
    return;
  }
  float dx = (stick_curr_x_ - stick_base_x_) / r;
  float dy = (stick_curr_y_ - stick_base_y_) / r;
  const float len = std::hypot(dx, dy);
  if (len > 1.0f) {
    dx /= len;
    dy /= len;
  }
  if (!settings_.game_dead_zone) {
    const float way = std::min(len, 1.0f);
    const float scale = way > kGameDeadZone ? (way - kGameDeadZone) / (1.0f - kGameDeadZone) / way : 0.0f;
    dx *= scale;
    dy *= scale;
  }
  state.thumb_lx = QuantizeAxis(dx);
  state.thumb_ly = QuantizeAxis(-dy);
}

// The look speed is the travel since the previous poll over the time since that poll, so every
// poll of a steady drag turns the camera however long the game's frames take.
void TouchModel::LookStick(const ConsumerState& consumer, int64_t now_ms, int16_t* rx,
                           int16_t* ry) const {
  if (settings_.direct_look) {
    *rx = 0;
    *ry = 0;
    return;
  }
  if (now_ms - consumer.last_look_poll_ms < kMinLookIntervalMs) {
    *rx = consumer.last_look_rx;
    *ry = consumer.last_look_ry;
    return;
  }
  float travel_x = 0.0f;
  float travel_y = 0.0f;
  for (const LookTravel& step : look_travel_) {
    if (step.seq <= consumer.look_seq) continue;
    travel_x += step.dx;
    travel_y += step.dy;
  }
  const int64_t interval =
      std::clamp(now_ms - consumer.last_look_poll_ms, kMinLookIntervalMs, kMaxLookIntervalMs);
  const float seconds = static_cast<float>(interval) / kMsPerSecond;
  const float scale = settings_.look_gain / (height_ * seconds * kLookFullSpeed);
  float shaped_x = 0.0f;
  float shaped_y = 0.0f;
  ShapeLook(travel_x * scale, -travel_y * scale, settings_.game_dead_zone ? kGameDeadZone : 0.0f, &shaped_x, &shaped_y);
  *rx = QuantizeAxis(shaped_x);
  *ry = QuantizeAxis(shaped_y);
}

PadState TouchModel::Sample(ConsumerId consumer_id, int64_t now_ms) const {
  PadState state{};
  if (width_ <= 0.0f || height_ <= 0.0f) {
    return state;
  }
  const ConsumerState* known = FindConsumer(consumer_id);
  // A reader's first poll: it has seen no press and no travel yet.
  const ConsumerState fresh{.id = consumer_id, .look_seq = last_look_seq_};
  const ConsumerState& consumer = known ? *known : fresh;
  for (size_t i = 0; i < kControlCount; ++i) {
    const ControlId id = ControlAt(i);
    if (id == ControlId::kSettings) continue;
    AddControl(state, id, IsPressedFor(consumer, id, now_ms));
  }
  LeftStick(state);
  LookStick(consumer, now_ms, &state.thumb_rx, &state.thumb_ry);
  return state;
}

uint32_t TouchModel::ReportedBits(const PadState& reported) const {
  uint32_t bits = 0;
  for (size_t i = 0; i < kControlCount; ++i) {
    const ControlId id = ControlAt(i);
    if (id != ControlId::kSettings && IsReportedPressed(reported, id)) bits |= ControlBit(id);
  }
  return bits;
}

void TouchModel::ClearAcknowledgedPresses(ConsumerState& consumer, uint32_t reported_bits,
                                          int64_t now_ms) {
  for (size_t i = 0; i < kControlCount; ++i) {
    const uint32_t bit = ControlBit(ControlAt(i));
    if (!(consumer.pending & bit)) continue;
    const int64_t age = now_ms - press_ms_[i];
    const bool seen_long_enough = (reported_bits & bit) && age >= kMinPressMs;
    if (seen_long_enough || age > kMaxPendingMs) consumer.pending &= ~bit;
  }
}

void TouchModel::MarkLookRead(ConsumerState& consumer, const PadState& reported, int64_t now_ms) {
  if (now_ms - consumer.last_look_poll_ms < kMinLookIntervalMs) {
    return;
  }
  consumer.look_seq = last_look_seq_;
  consumer.last_look_poll_ms = now_ms;
  consumer.last_look_rx = reported.thumb_rx;
  consumer.last_look_ry = reported.thumb_ry;
}

void TouchModel::Acknowledge(ConsumerId consumer_id, const PadState& reported, int64_t now_ms) {
  ForgetIdleConsumers(now_ms);
  ConsumerState& consumer = ConsumerFor(consumer_id);
  const uint32_t reported_bits = ReportedBits(reported);
  consumer.rearm &= reported_bits;
  ClearAcknowledgedPresses(consumer, reported_bits, now_ms);
  consumer.last_reported = reported_bits;
  consumer.last_poll_ms = now_ms;
  MarkLookRead(consumer, reported, now_ms);
}

bool TouchModel::TakeSettingsRequest() {
  const bool requested = settings_requested_;
  settings_requested_ = false;
  return requested;
}

std::vector<ControlView> TouchModel::Controls(int64_t now_ms) const {
  const auto& layout = DefaultLayout();
  std::vector<ControlView> views;
  views.reserve(kControlCount);
  for (const ControlSpec& spec : layout) {
    const Placement& placement = layout_[static_cast<size_t>(spec.id)];
    if (!placement.visible || spec.id == ControlId::kMove) continue;  // the stick is Stick()
    const bool toggled_aim = spec.id == ControlId::kAim && settings_.aim_toggle;
    const bool pressed = toggled_aim ? aim_toggle_flag_
                                     : IsHeld(spec.id) || IsPendingForAnyone(spec.id, now_ms);
    views.push_back(ControlView{
        .id = spec.id,
        .x = placement.x * width_,
        .y = placement.y * height_,
        .radius = spec.radius * height_ * settings_.scale * placement.scale,
        .label = spec.label,
        .pressed = pressed,
    });
  }
  return views;
}

StickView TouchModel::Stick() const {
  const float r = StickRadius();
  if (!stick_active_) {
    const Placement& rest = layout_[static_cast<size_t>(ControlId::kMove)];
    const float idle_x = rest.x * width_;
    const float idle_y = rest.y * height_;
    return StickView{
        .active = false,
        .visible = rest.visible,
        .base_x = idle_x,
        .base_y = idle_y,
        .knob_x = idle_x,
        .knob_y = idle_y,
        .radius = r,
    };
  }

  float dx = 0.0f;
  float dy = 0.0f;
  if (r > 0.0f) {
    dx = (stick_curr_x_ - stick_base_x_) / r;
    dy = (stick_curr_y_ - stick_base_y_) / r;
    const float len = std::hypot(dx, dy);
    if (len > 1.0f) {
      dx /= len;
      dy /= len;
    }
  }

  return StickView{
      .active = true,
      .base_x = stick_base_x_,
      .base_y = stick_base_y_,
      .knob_x = stick_base_x_ + dx * r,
      .knob_y = stick_base_y_ + dy * r,
      .radius = r,
  };
}

bool TouchModel::HasPointers() const {
  return !pointers_.empty();
}

}  // namespace rex::glue::touch
