// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

// The graphics preset a phone starts with: Medium for a new player with a Snapdragon, Low for the other chips, which are
// not tested. Who played before keeps starting from Low, so that an update does not change the picture or the speed.
// Decided once and kept in a file, because after the first game a new player looks like an old one.
namespace rex::glue::start_preset {

inline constexpr const char* kFile = "graphics_start";

// Every game played leaves its shaders here.
inline bool PlayedBefore(const std::filesystem::path& cache_root) {
  std::error_code error;
  std::filesystem::directory_iterator it(cache_root / "shaders" / "shareable", error);
  for (const std::filesystem::directory_iterator end; !error && it != end; it.increment(error))
    if (it->path().extension() == ".xsh") return true;
  return false;
}

inline std::string Choose(const std::filesystem::path& cache_root, bool snapdragon) {
  std::string kept;
  if (std::ifstream(cache_root / kFile) >> kept && (kept == "low" || kept == "medium")) return kept;
  const std::string chosen = snapdragon && !PlayedBefore(cache_root) ? "medium" : "low";
  std::error_code error;
  std::filesystem::create_directories(cache_root, error);
  std::ofstream(cache_root / kFile) << chosen << '\n';
  return chosen;
}

// The phone's memory in MB from /proc/meminfo, 0 when it cannot be read. A "6 GB" phone shows about 5500.
inline uint64_t TotalMemoryMb(const std::filesystem::path& meminfo = "/proc/meminfo") {
  std::ifstream file(meminfo);
  std::string name, unit;
  uint64_t kilobytes = 0;
  while (file >> name >> kilobytes) {
    if (name == "MemTotal:") return kilobytes / 1024;
    std::getline(file, unit);
  }
  return 0;
}

// A "6 GB" phone starts with the smaller textures, an "8 GB" one (7226 MB on a OnePlus 10T) with all.
inline bool LittleMemory(uint64_t memory_mb) { return memory_mb && memory_mb < 6656; }

// Other chips unpack the game's textures, which takes several times the memory. With little of it the picture starts at
// 540 lines and in 16:9 there, as a wider one holds about a quarter more.
inline bool StartsSmall(uint64_t memory_mb, bool snapdragon) { return !snapdragon && LittleMemory(memory_mb); }

}  // namespace rex::glue::start_preset
