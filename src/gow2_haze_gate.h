// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Decides picture by picture whether heat haze is drawn (gow2_heat_haze.cpp). Without the SDK so that it can be tested
// on a PC.
#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>

namespace rex::glue {

// What decides about one picture. Render thread.
struct HazeScene {
  uint32_t objects = 0;   // haze objects in front of the camera, all views together
  float camera[16] = {};  // view-projection matrix of the first view, its directions in the first 12
  float origin[3] = {};   // where that camera is
};

class HazeGate {
 public:
  static constexpr uint32_t kHiddenNeeded = 3;     // looks in a row without a bent pixel before anything is left out
  static constexpr uint32_t kLookMoving = 3;       // while the camera moves: every 3rd picture looks
  static constexpr uint32_t kLookStill = 10;       // while it stands still
  // Pictures always drawn after the number of objects changed or the camera jumped: long enough for all answers about
  // the time before to come in.
  static constexpr uint32_t kDrawAfterChange = 6;

  // Render thread, once per picture with objects > 0; true means draw the haze.
  bool Draw(const HazeScene& scene) {
    const bool moving = CameraMoved(scene.camera);
    if (has_prev_ && (scene.objects != prev_objects_ || CameraCut(scene))) {
      force_draw_left_ = kDrawAfterChange;
      hidden_streak_.store(0, std::memory_order_relaxed);
    }
    prev_objects_ = scene.objects;
    for (int i = 0; i < 16; ++i) {
      prev_camera_[i] = scene.camera[i];
    }
    for (int i = 0; i < 3; ++i) {
      prev_origin_[i] = scene.origin[i];
    }
    has_prev_ = true;

    bool draw = true;
    if (force_draw_left_ > 0) {
      --force_draw_left_;
      since_look_ = 0;
    } else if (hidden_streak_.load(std::memory_order_relaxed) >= kHiddenNeeded) {
      ++since_look_;
      const uint32_t interval = moving ? kLookMoving : kLookStill;
      if (since_look_ >= interval) {
        since_look_ = 0;
      } else {
        draw = false;
      }
    } else {
      since_look_ = 0;
    }

    if (draw) {
      drawn_.fetch_add(1, std::memory_order_relaxed);
    } else {
      left_out_.fetch_add(1, std::memory_order_relaxed);
    }
    return draw;
  }

  // Graphics thread, once per haze that was really drawn, in order, a few pictures late.
  void Seen(bool any_pixel) {
    if (any_pixel) {
      hidden_streak_.store(0, std::memory_order_relaxed);
      return;
    }
    // Cap at kHiddenNeeded so long hidden runs never wrap uint32_t.
    uint32_t cur = hidden_streak_.load(std::memory_order_relaxed);
    while (cur < kHiddenNeeded &&
           !hidden_streak_.compare_exchange_weak(cur, cur + 1, std::memory_order_relaxed)) {
    }
  }

  // Render thread, a picture without haze objects: the next one with some starts anew.
  void NoObjects() { prev_objects_ = 0; }

  // Render thread: back to "always draw".
  void Reset() {
    hidden_streak_.store(0, std::memory_order_relaxed);
    has_prev_ = false;
    prev_objects_ = 0;
    for (float& v : prev_camera_) {
      v = 0.0f;
    }
    force_draw_left_ = kDrawAfterChange;
    since_look_ = 0;
  }

  // Counts of Draw's answers, readable from any thread.
  uint64_t drawn() const { return drawn_.load(std::memory_order_relaxed); }
  uint64_t left_out() const { return left_out_.load(std::memory_order_relaxed); }

 private:
  static constexpr float kMoveEpsilon = 0.0005f;
  // Another shot, not a movement: a turn by more than about 20 degrees or a step of more than 300 units in one picture.
  static constexpr float kCutTurn = 0.35f;
  static constexpr float kCutStep = 300.0f;

  bool CameraCut(const HazeScene& scene) const {
    float turned = 0.0f, size = 0.0f, step = 0.0f;
    for (int i = 0; i < 12; ++i) {
      const float d = scene.camera[i] - prev_camera_[i];
      turned += d * d;
      size += prev_camera_[i] * prev_camera_[i];
    }
    for (int i = 0; i < 3; ++i) {
      const float d = scene.origin[i] - prev_origin_[i];
      step += d * d;
    }
    // Written so that NaN is a cut too.
    return !(turned <= kCutTurn * kCutTurn * size) || !(step <= kCutStep * kCutStep);
  }

  bool CameraMoved(const float camera[16]) const {
    for (int i = 0; i < 16; ++i) {
      const float cur = camera[i];
      if (!std::isfinite(cur)) {
        return true;
      }
      if (has_prev_) {
        const float prev = prev_camera_[i];
        if (!std::isfinite(prev)) {
          return true;
        }
        const float limit = kMoveEpsilon * (1.0f + std::fabs(prev));
        if (std::fabs(cur - prev) > limit) {
          return true;
        }
      }
    }
    return false;
  }

  // Relaxed order is enough: this counter is the only shared state between Draw and Seen,
  // no other data is published alongside it, and Seen already arrives a few pictures late.
  std::atomic<uint32_t> hidden_streak_{0};

  // Counters are single-writer (render thread) and only read for diagnostics, so relaxed suffices.
  std::atomic<uint64_t> drawn_{0};
  std::atomic<uint64_t> left_out_{0};

  // Render-thread-only state.
  bool has_prev_ = false;
  uint32_t prev_objects_ = 0;
  float prev_camera_[16] = {};
  float prev_origin_[3] = {};
  uint32_t force_draw_left_ = 0;
  uint32_t since_look_ = 0;
};

}  // namespace rex::glue
