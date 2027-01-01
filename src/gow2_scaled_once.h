// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
#pragma once

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>

namespace rex::glue {

// Remembers the last scaled words for up to 8 settings objects so drawing twice with the same
// object does not apply the factors again. Render thread only; no lock.
class ScaledOnce {
 public:
  static constexpr size_t kCapacity = 8;

  std::array<uint32_t, 3> Scale(uint32_t address, std::array<uint32_t, 3> words,
                                std::array<float, 3> factors) {
    Entry* existing = Find(address);
    if (existing != nullptr && existing->words == words) {
      return words;
    }

    const std::array<uint32_t, 3> scaled = {
        ScaleWord(words[0], factors[0]),
        ScaleWord(words[1], factors[1]),
        ScaleWord(words[2], factors[2]),
    };

    // Nothing changed: nothing to protect either. Remembering it would hide a factor that changes later.
    if (scaled == words) {
      if (existing != nullptr) existing->address = 0;
      return words;
    }
    if (existing != nullptr) {
      existing->words = scaled;
    } else if (count_ < kCapacity) {
      entries_[count_++] = Entry{address, scaled};
    } else {
      entries_[next_] = Entry{address, scaled};
      next_ = (next_ + 1) % kCapacity;
    }
    return scaled;
  }

 private:
  struct Entry {
    uint32_t address = 0;
    std::array<uint32_t, 3> words{};
  };

  static uint32_t ScaleWord(uint32_t word, float factor) {
    if (factor == 1.0f) return word;
    return std::bit_cast<uint32_t>(std::bit_cast<float>(word) * factor);
  }

  Entry* Find(uint32_t address) {
    for (size_t i = 0; i < count_; ++i) {
      if (entries_[i].address == address) {
        return &entries_[i];
      }
    }
    return nullptr;
  }

  std::array<Entry, kCapacity> entries_{};
  size_t count_ = 0;
  size_t next_ = 0;
};

}  // namespace rex::glue
