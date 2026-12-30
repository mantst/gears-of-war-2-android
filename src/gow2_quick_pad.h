// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// The game samples the four pads every 16 ms on a thread of its own and once more when a frame reads its input. The
// frame then gets the average of all samples since the frame before, so at 30 fps the sticks lag by up to half a frame.
// These helpers put the newest sample in its place. No SDK, so the PC tests can use them.
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace rex::glue::quick_pad {

// One sample in guest memory (big-endian): time in seconds, connected[4], then four XINPUT_STATE.
constexpr uint32_t kSampleSize = 84;
constexpr uint32_t kConnected = 4;
constexpr uint32_t kStates = 20;
constexpr uint32_t kStateSize = 16;
constexpr uint32_t kTriggers = 6;  // in the state: left, right
constexpr uint32_t kSticks = 8;    // in the state: lx, ly, rx, ry

// The ring's entry before the write position.
constexpr uint32_t NewestIndex(uint32_t write, uint32_t capacity) { return (write ? write : capacity) - 1; }

inline float SampleTime(const uint8_t* sample) {
  const uint32_t bits = uint32_t(sample[0]) << 24 | uint32_t(sample[1]) << 16 | uint32_t(sample[2]) << 8 | sample[3];
  float seconds;
  std::memcpy(&seconds, &bits, sizeof(seconds));
  return seconds;
}

// Sticks: the newest position. Triggers: whichever is further in, so that a short pull between two frames still counts.
// Buttons stay as the game joined them from all samples.
inline void UseNewest(uint8_t* joined, const uint8_t* newest) {
  for (uint32_t pad = 0; pad < 4; ++pad) {
    const uint8_t* connected = newest + kConnected + pad * 4;
    if (!(connected[0] | connected[1] | connected[2] | connected[3])) continue;
    uint8_t* to = joined + kStates + pad * kStateSize;
    const uint8_t* from = newest + kStates + pad * kStateSize;
    for (uint32_t i = kTriggers; i < kTriggers + 2; ++i) to[i] = std::max(to[i], from[i]);
    std::memcpy(to + kSticks, from + kSticks, 8);
  }
}

}  // namespace rex::glue::quick_pad
