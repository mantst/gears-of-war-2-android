// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <filesystem>
#include <fstream>
#include <system_error>

// "Delete compiled shaders" of the phone's menu. Only what the drivers built (*.vkpc) goes; the list of the shaders to
// prepare stays, so that the next start builds all of them again. A running game writes its file again when it ends,
// therefore a mark makes the next start delete it once more, before it is read.
namespace rex::glue::compiled_shaders {

inline constexpr const char* kMark = "delete_compiled";

inline bool DeleteFiles(const std::filesystem::path& directory) {
  std::error_code error;
  if (!std::filesystem::exists(directory, error)) return !error;
  bool ok = true;
  std::filesystem::directory_iterator it(directory, error);
  for (const std::filesystem::directory_iterator end; !error && it != end; it.increment(error)) {
    if (it->path().extension() != ".vkpc") continue;
    std::error_code remove_error;
    std::filesystem::remove(it->path(), remove_error);
    ok &= !remove_error;
  }
  return ok && !error;
}

inline bool Delete(const std::filesystem::path& directory) {
  std::error_code error;
  std::filesystem::create_directories(directory, error);
  std::ofstream mark(directory / kMark);
  mark.close();
  return bool(mark) && DeleteFiles(directory);
}

// True if the player asked for it since the last start.
inline bool DeleteAtStart(const std::filesystem::path& directory) {
  std::error_code error;
  if (!std::filesystem::exists(directory / kMark, error)) return false;
  // The mark stays when a file could not be deleted.
  if (DeleteFiles(directory)) std::filesystem::remove(directory / kMark, error);
  return true;
}

}  // namespace rex::glue::compiled_shaders
