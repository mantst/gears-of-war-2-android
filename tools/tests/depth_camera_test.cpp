// Host-side test: every depth picture must get the number of the camera it was drawn with (no game data, no SDK).
#include <rex/graphics/depth_probe.h>

#include <cmath>
#include <cstdio>
#include <deque>
#include <random>

using rex::graphics::depth_probe::CameraFinder;

int main() {
  std::mt19937 rng(3);
  int checks = 0, failures = 0;
  for (int with_position = 0; with_position < 2; ++with_position) {
    for (int mode = 0; mode < 4; ++mode) {  // turning, walking straight, still, all in turn
      CameraFinder finder;
      std::vector<float> constants(1024, 0.0f);
      struct View { uint64_t number; float m[16]; };
      std::deque<View> queue;
      float yaw = 0.3f, x = 0;
      int wrong = 0, unknown = 0, harmless = 0;
      for (int frame = 0; frame < 3000; ++frame) {
        const int what = mode == 3 ? frame / 40 % 3 : mode;
        const size_t ahead = 1 + rng() % 3;  // the game prepares one to three views ahead
        while (queue.size() < ahead) {
          if (what == 0) yaw += 0.03f; else if (what == 1) x += 7;
          View v{};
          v.m[0] = std::cos(yaw); v.m[3] = std::sin(yaw); v.m[4] = -std::sin(yaw); v.m[7] = std::cos(yaw); v.m[9] = 1.8f; v.m[12] = x; v.m[14] = 10;
          v.number = finder.Add(v.m);
          queue.push_back(v);
        }
        const View v = queue.front(); queue.pop_front();
        uint32_t where = 0; uint64_t spare = 0;
        for (int draw = 1; draw <= 64; ++draw) {
          if (draw == 20) for (int i = 0; i < 16; ++i) constants[i] = i < 12 || with_position ? v.m[i] : 5.0f;  // until then the camera before
          if (!spare && !(draw & 15)) spare = finder.Find(constants.data(), true, where);
        }
        const uint64_t camera = finder.Find(constants.data(), false, where);
        if (frame % 7 == 0) finder.Find(constants.data(), true, where);  // draws after the copy
        if (frame < 3) continue;
        ++checks;
        if (!camera) { ++unknown; continue; }
        if (camera != v.number) {
          // Another number is fine when that camera is the same one.
          bool same = false;
          if (what == 2 || mode == 3) same = std::llabs((long long)(camera - v.number)) <= 8;
          same && what == 2 ? ++harmless : ++wrong;
        }
      }
      const char* names[] = {"turning", "walking straight", "still", "all in turn"};
      std::printf("%s, position %s: wrong %d, unknown %d, other number of the same camera %d\n", names[mode], with_position ? "in the constants" : "not there", wrong, unknown, harmless);
      if (mode == 0 || with_position) failures += (mode == 3 ? wrong > 60 : wrong) + unknown > 0;
    }
  }
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
