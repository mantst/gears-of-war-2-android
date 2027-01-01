#include "gow2_haze_gate.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <thread>

namespace {

using rex::glue::HazeGate;
using rex::glue::HazeScene;

int g_checks = 0;
int g_failures = 0;

#define CHECK(cond)                                       \
  do {                                                    \
    ++g_checks;                                           \
    if (!(cond)) {                                        \
      ++g_failures;                                       \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond); \
    }                                                     \
  } while (false)

HazeScene MakeIdentityScene(uint32_t objects) {
  HazeScene s;
  s.objects = objects;
  s.camera[0] = 1.0f;
  s.camera[5] = 1.0f;
  s.camera[10] = 1.0f;
  s.camera[15] = 1.0f;
  return s;
}

void HideGate(HazeGate& gate, const HazeScene& scene) {
  for (uint32_t i = 0; i < HazeGate::kHiddenNeeded; ++i) {
    CHECK(gate.Draw(scene));
    gate.Seen(false);
  }
}

void TestStartDraws() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(2);
  for (int i = 0; i < 5; ++i) {
    CHECK(gate.Draw(s));
  }
}

void TestHiddenThreshold() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);

  CHECK(gate.Draw(s));
  gate.Seen(false);
  CHECK(gate.Draw(s));
  gate.Seen(false);
  // Two hidden answers are not enough.
  CHECK(gate.Draw(s));
  gate.Seen(false);
  // Third hidden answer switches to hidden.
  CHECK(!gate.Draw(s));
}

void TestLookPatternStill() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);

  uint32_t drawn = 0;
  for (uint32_t i = 1; i <= 60; ++i) {
    const bool expected = (i % HazeGate::kLookStill) == 0;
    const bool actual = gate.Draw(s);
    CHECK(actual == expected);
    if (actual) {
      ++drawn;
    }
  }
  CHECK(drawn == 6);
}

void TestLookPatternMoving() {
  HazeGate gate;
  HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);

  uint32_t drawn = 0;
  for (uint32_t i = 1; i <= 60; ++i) {
    s.camera[12] = static_cast<float>(i);
    const bool expected = (i % HazeGate::kLookMoving) == 0;
    const bool actual = gate.Draw(s);
    CHECK(actual == expected);
    if (actual) {
      ++drawn;
    }
  }
  CHECK(drawn == 20);
}

void TestSeenTrueRestores() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);

  CHECK(!gate.Draw(s));
  gate.Seen(true);
  for (int i = 0; i < 12; ++i) {
    CHECK(gate.Draw(s));
  }
}

void TestStreakBrokenByTrue() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  CHECK(gate.Draw(s));

  gate.Seen(false);
  gate.Seen(false);
  gate.Seen(true);
  gate.Seen(false);
  gate.Seen(false);
  // Streak restarted at zero after true, so two false answers are not enough.
  CHECK(gate.Draw(s));

  gate.Seen(false);
  CHECK(!gate.Draw(s));
}

void TestObjectCountChange() {
  HazeGate gate;
  HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);
  CHECK(!gate.Draw(s));

  s.objects = 2;
  for (uint32_t i = 0; i < HazeGate::kDrawAfterChange; ++i) {
    CHECK(gate.Draw(s));
    gate.Seen(false);
  }
  // Exactly 6 pictures drawn after the change; the 7th returns to hidden.
  CHECK(!gate.Draw(s));
}

void TestTinyCameraNoiseStill() {
  HazeGate gate;
  HazeScene base = MakeIdentityScene(1);
  base.camera[12] = 100.0f;
  HideGate(gate, base);

  uint32_t drawn = 0;
  for (uint32_t i = 1; i <= 60; ++i) {
    HazeScene s = base;
    if ((i & 1u) != 0) {
      // All deltas stay below 0.0005 * (1 + |prev|).
      s.camera[0] += 0.0008f;
      s.camera[1] += 0.0004f;
      s.camera[12] += 0.04f;
    }
    const bool expected = (i % HazeGate::kLookStill) == 0;
    const bool actual = gate.Draw(s);
    CHECK(actual == expected);
    if (actual) {
      ++drawn;
    }
  }
  CHECK(drawn == 6);
}

void TestNanAlwaysDraws() {
  HazeGate gate;
  HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);
  s.camera[3] = std::numeric_limits<float>::quiet_NaN();
  for (int i = 0; i < 60; ++i) CHECK(gate.Draw(s));
}

void TestReset() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);
  CHECK(!gate.Draw(s));

  gate.Reset();
  for (int i = 0; i < 5; ++i) {
    CHECK(gate.Draw(s));
  }
  // Needs kHiddenNeeded false answers again after Reset.
  gate.Seen(false);
  gate.Seen(false);
  CHECK(gate.Draw(s));
  gate.Seen(false);
  CHECK(!gate.Draw(s));
}

// The view of another shot: turned by 90 degrees.
HazeScene Turned(HazeScene s) {
  s.camera[0] = 0.0f;
  s.camera[2] = 1.0f;
  s.camera[8] = -1.0f;
  s.camera[10] = 0.0f;
  return s;
}

void TestCameraCut() {
  const HazeScene s = MakeIdentityScene(1);
  HazeScene away = s;
  away.origin[1] = 5000.0f;
  for (const HazeScene& other : {Turned(s), away}) {
    HazeGate gate;
    HideGate(gate, s);
    CHECK(!gate.Draw(s));
    // Drawn from the first picture of the new shot on, also while answers about the old one still come in.
    CHECK(gate.Draw(other));
    for (uint32_t i = 0; i < HazeGate::kHiddenNeeded; ++i) gate.Seen(false);
    for (uint32_t i = 1; i < HazeGate::kDrawAfterChange; ++i) CHECK(gate.Draw(other));
    gate.Seen(true);
    for (int i = 0; i < 20; ++i) CHECK(gate.Draw(other));
  }
}

void TestFastTurnIsNoCut() {
  HazeGate gate;
  HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);
  uint32_t left_out = 0;
  for (int i = 1; i <= 30; ++i) {  // 10 degrees and 30 units a picture
    const float a = float(i) * 0.1745f;
    s.camera[0] = s.camera[10] = std::cos(a);
    s.camera[2] = std::sin(a);
    s.camera[8] = -std::sin(a);
    s.origin[0] = float(i) * 30.0f;
    left_out += !gate.Draw(s);
  }
  CHECK(left_out == 20);
}

void TestObjectsComeBack() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);
  CHECK(!gate.Draw(s));
  gate.NoObjects();
  for (uint32_t i = 0; i < HazeGate::kDrawAfterChange; ++i) CHECK(gate.Draw(s));
}

void TestCountersAddUp() {
  HazeGate gate;
  const HazeScene s = MakeIdentityScene(1);
  HideGate(gate, s);

  uint64_t expected_drawn = HazeGate::kHiddenNeeded;
  uint64_t expected_left_out = 0;
  for (uint32_t i = 1; i <= 25; ++i) {
    if (gate.Draw(s)) {
      ++expected_drawn;
    } else {
      ++expected_left_out;
    }
  }
  CHECK(gate.drawn() == expected_drawn);
  CHECK(gate.left_out() == expected_left_out);
  CHECK(gate.drawn() + gate.left_out() == HazeGate::kHiddenNeeded + 25);
}

void TestTwoThreads() {
  constexpr uint32_t kIterations = 100000;
  HazeGate gate;

  std::thread render_thread([&gate]() {
    HazeScene s = MakeIdentityScene(1);
    for (uint32_t i = 0; i < kIterations; ++i) {
      s.camera[12] = static_cast<float>(i & 7u);
      if ((i % 1000u) == 0) {
        s.objects = (i / 1000u) + 1u;
      }
      gate.Draw(s);
    }
  });

  std::thread graphics_thread([&gate]() {
    for (uint32_t i = 0; i < kIterations; ++i) {
      gate.Seen((i % 17u) == 0);
    }
  });

  render_thread.join();
  graphics_thread.join();

  CHECK(gate.drawn() + gate.left_out() == kIterations);
  CHECK(gate.drawn() > 0);
}

}  // namespace

int main() {
  TestStartDraws();
  TestHiddenThreshold();
  TestLookPatternStill();
  TestLookPatternMoving();
  TestSeenTrueRestores();
  TestStreakBrokenByTrue();
  TestObjectCountChange();
  TestTinyCameraNoiseStill();
  TestNanAlwaysDraws();
  TestReset();
  TestCameraCut();
  TestFastTurnIsNoCut();
  TestObjectsComeBack();
  TestCountersAddUp();
  TestTwoThreads();

  std::printf("haze_gate_test: %d checks, %d failures\n", g_checks, g_failures);
  return g_failures ? 1 : 0;
}
