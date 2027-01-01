// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
//
// Reads Gears of War 2's 41 campaign collectibles from the player's own Coalesced_*.bin
// (names, chapters, details) and the found bitmask from profile setting 63E83FFF.
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace rex::glue::collectibles {

struct Item {
  int bit_index = 0;       // 1..41 (EGearDiscoverableType)
  std::string id;          // e.g. eDISC_Tut_Newspaper
  std::string name;        // localized title
  std::string chapter;     // e.g. "Act 1 — 1: Welcome to Delta"
  std::string details;     // localized body text
  bool found = false;
};

// Maps an EGearDiscoverableType enum name (e.g. "eDISC_Tut_Newspaper") to its 1..41 bit index, or 0.
int BitIndexForId(std::string_view collectable_id);

// Decompresses an LZO1X-compressed profile blob (4-byte big-endian uncompressed size + LZO1X stream).
bool DecompressProfileBlob(std::span<const uint8_t> blob, std::vector<uint8_t>& out);

// Extracts the 41-bit found mask from a decompressed UE3 OnlineProfileSettings buffer
// (DiscoverFound1 = pid 61 -> bits 0..31, DiscoverFound2 = pid 62 -> bits 32..63).
uint64_t ParseFoundMask(std::span<const uint8_t> decompressed);

// Reads the found bitmask from a raw (compressed) 63E83FFF profile blob. Returns 0 on failure.
uint64_t ReadFoundMaskFromBlob(std::span<const uint8_t> blob);

// Loads all 41 collectibles from game_data_root/GearGame/CookedXenon/Coalesced_*.bin and marks
// each found item using the profile blob (from in_memory_blob if non-empty, else from
// user_data_root/4D53082D/profile/User/63E83FFF).
std::vector<Item> Load(const std::filesystem::path& game_data_root,
                       const std::filesystem::path& user_data_root, bool spanish,
                       std::span<const uint8_t> in_memory_blob = {});

struct StatEntry {
  std::string label_en;
  std::string label_es;
  std::string value;
  std::string note_en;
  std::string note_es;
};

// Loads campaign & gameplay statistics from the player's 63E83FFF profile blob.
std::vector<StatEntry> LoadStats(const std::filesystem::path& user_data_root,
                                 std::span<const uint8_t> in_memory_blob = {});

}  // namespace rex::glue::collectibles
