// SPDX-License-Identifier: BSD-3-Clause
// Chooses the figures and moving objects that may cast a screen-space shadow in a view.
// Standard library only, so it can be tested on a PC.
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <span>

namespace rex::glue::hidden_objects {

struct Caster {
  float centre[3];
  float extent[3];
  float weight;
};

class Casters {
 public:
  static constexpr uint32_t kMost = 16;

  void Start(uint32_t view, const float camera[3]) {
    view_ = view;
    camera_[0] = camera[0];
    camera_[1] = camera[1];
    camera_[2] = camera[2];
    count_ = 0;
    order_ = 0;
  }

  // Called for every object that is not an effect.
  // box: centre[3], extent[3] (half sizes, world axes, z up).
  // step: distance moved per view.
  void Note(uint32_t object, uint32_t proxy, bool figure, const float box[6], float step) {
    (void)step;
    for (int i = 0; i < 6; ++i) {
      if (!std::isfinite(box[i])) return;
    }
    const float ex = box[3], ey = box[4], ez = box[5];
    // Reject boxes that are too short, too thin horizontally, or too large.
    if (2.0f * ez < 50.0f) return;
    if (std::min(ex, ey) < 10.0f) return;
    if (std::max(ex, std::max(ey, ez)) > 400.0f) return;

    const float dx = box[0] - camera_[0];
    const float dy = box[1] - camera_[1];
    const float dz = box[2] - camera_[2];
    const float dist2 = dx * dx + dy * dy + dz * dz;
    if (!(dist2 <= kMaxDistance * kMaxDistance)) return;

    float weight = 1.0f;
    if (!figure) {
      Entry& e = Find(object, proxy, view_);
      const bool match = e.active != 0 && e.object == object && e.proxy == proxy;
      if (match) {
        const uint32_t gap = view_ - e.last_view;
        if (gap == 0) return;  // Already noted in this view.
        e.last_view = view_;
        if (gap > kMaxGap) {
          e.active = 1;
          e.ramp = 0;
          e.origin[0] = box[0];
          e.origin[1] = box[1];
          e.origin[2] = box[2];
          return;
        }
        if (e.active == 1) {
          const float mx = box[0] - e.origin[0];
          const float my = box[1] - e.origin[1];
          const float mz = box[2] - e.origin[2];
          if (mx * mx + my * my + mz * mz < kMoveThreshold * kMoveThreshold) return;
          e.active = 2;
          e.ramp = 1;
        } else {
          const uint32_t next = uint32_t(e.ramp) + gap;
          e.ramp = uint8_t(next < kRampViews ? next : kRampViews);
        }
        weight = float(e.ramp) / float(kRampViews);
      } else {
        e.object = object;
        e.proxy = proxy;
        e.last_view = view_;
        e.origin[0] = box[0];
        e.origin[1] = box[1];
        e.origin[2] = box[2];
        e.active = 1;
        e.ramp = 0;
        return;
      }
    }

    // Do not add the same object twice in one view.
    for (uint32_t i = 0; i < count_; ++i) {
      if (candidates_[i].object == object && candidates_[i].proxy == proxy) return;
    }

    const uint32_t ord = order_++;
    if (count_ == kMost) {
      // Equal distances keep the earlier object (stable order).
      if (!(dist2 < candidates_[kMost - 1].dist2)) return;
    } else {
      ++count_;
    }

    uint32_t pos = count_ - 1;
    while (pos > 0 && dist2 < candidates_[pos - 1].dist2) {
      candidates_[pos] = candidates_[pos - 1];
      --pos;
    }
    Candidate& c = candidates_[pos];
    c.caster.centre[0] = box[0];
    c.caster.centre[1] = box[1];
    c.caster.centre[2] = box[2];
    c.caster.extent[0] = ex;
    c.caster.extent[1] = ey;
    c.caster.extent[2] = ez;
    c.caster.weight = weight;
    c.object = object;
    c.proxy = proxy;
    c.dist2 = dist2;
    c.order = ord;
  }

  std::span<const Caster> Finish() {
    for (uint32_t i = 0; i < count_; ++i) result_[i] = candidates_[i].caster;
    return {result_.data(), count_};
  }

 private:
  static constexpr uint32_t kBits = 12;  // 4096 entries
  static constexpr uint32_t kWays = 4;
  static constexpr uint32_t kMaxGap = 30;
  static constexpr uint32_t kRampViews = 15;
  static constexpr float kMoveThreshold = 8.0f;
  static constexpr float kMaxDistance = 2600.0f;

  struct Entry {
    uint32_t object = 0;
    uint32_t proxy = 0;
    uint32_t last_view = 0;
    float origin[3] = {};
    uint8_t active = 0;  // 0 = empty, 1 = seen, 2 = caster
    uint8_t ramp = 0;
  };

  struct Candidate {
    Caster caster = {};
    uint32_t object = 0;
    uint32_t proxy = 0;
    float dist2 = 0.0f;
    uint32_t order = 0;
  };

  Entry& Find(uint32_t object, uint32_t proxy, uint32_t view) {
    const uint32_t first = ((object >> 4) * 2654435761u) >> (32 - kBits);
    const uint32_t mask = (1u << kBits) - 1u;
    Entry* empty = nullptr;
    Entry* oldest = nullptr;
    for (uint32_t i = 0; i < kWays; ++i) {
      Entry& entry = entries_[(first + i) & mask];
      if (entry.active != 0 && entry.object == object && entry.proxy == proxy) return entry;
      if (entry.active == 0) {
        if (!empty) empty = &entry;
      } else if (!oldest || (view - entry.last_view) > (view - oldest->last_view)) {
        oldest = &entry;
      }
    }
    return empty ? *empty : *oldest;
  }

  uint32_t view_ = 0;
  float camera_[3] = {};
  uint32_t count_ = 0;
  uint32_t order_ = 0;
  std::array<Candidate, kMost> candidates_{};
  std::array<Caster, kMost> result_{};
  std::array<Entry, size_t(1) << kBits> entries_{};
};

}  // namespace rex::glue::hidden_objects
