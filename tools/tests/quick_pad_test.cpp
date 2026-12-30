// Host-side test of gow2_quick_pad.h (no game data, no SDK).
#include <array>
#include <cstdio>

#include "../../src/gow2_quick_pad.h"

using namespace rex::glue::quick_pad;
static int checks = 0, failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)

int main() {
  CHECK(NewestIndex(0, 16) == 15);
  CHECK(NewestIndex(1, 16) == 0);
  CHECK(NewestIndex(15, 16) == 14);
  std::array<uint8_t, kSampleSize> joined{}, newest{};
  const uint8_t half[4] = {0x3F, 0x00, 0, 0};
  std::copy(half, half + 4, newest.begin());
  CHECK(SampleTime(newest.data()) == 0.5f);
  for (uint32_t i = 0; i < kSampleSize; ++i) { joined[i] = uint8_t(100 + i); }
  for (uint32_t i = 20; i < kSampleSize; ++i) { newest[i] = uint8_t(i); }
  newest[kConnected + 3] = 1;       // pad 0
  newest[kConnected + 8 + 3] = 1;   // pad 2
  newest[kStates + 7] = 255;        // pad 0: right trigger just pulled
  const auto before = joined;
  UseNewest(joined.data(), newest.data());
  for (uint32_t i = 0; i < kSampleSize; ++i) {
    const uint32_t pad = i < kStates ? 9 : (i - kStates) / kStateSize, at = i < kStates ? 0 : (i - kStates) % kStateSize;
    const bool connected = pad == 0 || pad == 2;
    if (connected && at >= kSticks) CHECK(joined[i] == newest[i]);
    else if (pad == 0 && at == 7) CHECK(joined[i] == 255);
    else CHECK(joined[i] == before[i]);  // time, connected, packet, buttons, a trigger let go, other pads
  }
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
