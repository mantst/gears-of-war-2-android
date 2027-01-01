// SPDX-License-Identifier: BSD-3-Clause
#include <cstdio>

#include "gow2_start_preset.h"

namespace fs = std::filesystem;
using rex::glue::start_preset::Choose;
static int failures = 0;
#define CHECK(x) ((x) ? void() : (++failures, void(std::printf("FAILED line %d: %s\n", __LINE__, #x))))

int main() {
  const fs::path root = fs::temp_directory_path() / "gow2_start_preset_test";
  const fs::path shaders = root / "shaders" / "shareable";
  const auto fresh = [&] { fs::remove_all(root); };
  const auto play = [&] { fs::create_directories(shaders); std::ofstream(shaders / "4D53082D.xsh") << "x"; };
  fresh();
  CHECK(Choose(root, true) == "medium");
  play();  // stays after the first game
  CHECK(Choose(root, true) == "medium");
  fresh();
  CHECK(Choose(root, false) == "low");
  fresh();
  play();  // an update
  CHECK(Choose(root, true) == "low" && Choose(root, true) == "low");
  fresh();
  fs::create_directories(shaders);  // the folder alone is no game
  CHECK(Choose(root, true) == "medium");
  std::ofstream(root / rex::glue::start_preset::kFile) << "nonsense";
  play();
  CHECK(Choose(root, true) == "low");
  fresh();
  using namespace rex::glue::start_preset;
  fs::create_directories(root);
  std::ofstream(root / "meminfo") << "MemFree:  12 kB\nHugePages_Total:  3\nMemTotal:        5668060 kB\nx: 1 kB\n";
  CHECK(TotalMemoryMb(root / "meminfo") == 5535);
  CHECK(TotalMemoryMb(root / "missing") == 0);
  CHECK(StartsSmall(5535, false) && !StartsSmall(5535, true));
  CHECK(!StartsSmall(0, false) && !StartsSmall(7226, false) && !StartsSmall(6900, false));
  CHECK(LittleMemory(5535) && !LittleMemory(7226) && !LittleMemory(0));
  fresh();
  std::printf("%d failures\n", failures);
  return failures != 0;
}
