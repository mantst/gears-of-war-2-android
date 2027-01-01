#include "gow2_shadow_limit.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <random>

namespace {

int g_checks = 0;
int g_failures = 0;

void CheckImpl(bool ok, int line, const char* text) {
  ++g_checks;
  if (!ok) {
    ++g_failures;
    std::printf("FAIL line %d: %s\n", line, text);
  }
}

#define CHECK(x) CheckImpl(static_cast<bool>(x), __LINE__, #x)

using rex::glue::shadow_limit::Limiter;

void TestNoLimit() {
  Limiter limiter;
  limiter.Begin(-1, 0.016f);
  CHECK(limiter.Ask(1, 0.5f) == 1.0f);
  CHECK(limiter.Ask(2, 0.0f) == 1.0f);
  CHECK(limiter.Ask(3, 2.0f) == 1.0f);
  limiter.End();
  CHECK(limiter.asked() == 3);
  CHECK(limiter.shown() == 3);
  CHECK(limiter.chosen() == 3);
}

void TestLimitOneKeepsLargest() {
  Limiter limiter;
  // First frame adds three casters; caster 1 takes the free slot, then End picks the largest.
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 5.0f) == 0.0f);
  CHECK(limiter.Ask(3, 2.0f) == 0.0f);
  limiter.End();
  CHECK(limiter.chosen() == 1);

  // Fade completes over 150 ms so only caster 2 keeps a shadow.
  for (int i = 0; i < 3; ++i) {
    limiter.Begin(1, 0.05f);
    limiter.Ask(1, 1.0f);
    limiter.Ask(2, 5.0f);
    limiter.Ask(3, 2.0f);
    limiter.End();
  }

  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 0.0f);
  CHECK(limiter.Ask(2, 5.0f) == 1.0f);
  CHECK(limiter.Ask(3, 2.0f) == 0.0f);
  limiter.End();
  CHECK(limiter.asked() == 3);
  CHECK(limiter.shown() == 1);
  CHECK(limiter.chosen() == 1);
}

void TestNoFlipFlopWithin25Percent() {
  Limiter limiter;
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(10, 1.0f) == 1.0f);
  CHECK(limiter.Ask(20, 0.9f) == 0.0f);
  limiter.End();

  // Caster 20 rises to 1.24, which is still below 1.0 * 1.25.
  for (int i = 0; i < 5; ++i) {
    limiter.Begin(1, 0.05f);
    CHECK(limiter.Ask(10, 1.0f) == 1.0f);
    CHECK(limiter.Ask(20, 1.24f) == 0.0f);
    limiter.End();

    limiter.Begin(1, 0.05f);
    CHECK(limiter.Ask(10, 1.1f) == 1.0f);
    CHECK(limiter.Ask(20, 1.0f) == 0.0f);
    limiter.End();
  }
}

void TestSwitchWithFade() {
  Limiter limiter;
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 0.8f) == 0.0f);
  limiter.End();

  // Caster 2 beats caster 1 by more than 25 %, so End switches choice to caster 2.
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 1.3f) == 0.0f);
  limiter.End();

  // After 50 ms, both casters are mid-fade.
  limiter.Begin(1, 0.05f);
  const float a1 = limiter.Ask(1, 1.0f);
  const float b1 = limiter.Ask(2, 1.3f);
  limiter.End();
  CHECK(a1 > 0.0f && a1 < 1.0f);
  CHECK(b1 > 0.0f && b1 < 1.0f);
  CHECK(limiter.shown() == 2);

  // After 100 ms, both casters are still mid-fade and moving toward their targets.
  limiter.Begin(1, 0.05f);
  const float a2 = limiter.Ask(1, 1.0f);
  const float b2 = limiter.Ask(2, 1.3f);
  limiter.End();
  CHECK(a2 > 0.0f && a2 < a1);
  CHECK(b2 > b1 && b2 < 1.0f);

  // After 150 ms, both ends are reached.
  limiter.Begin(1, 0.05f);
  const float a3 = limiter.Ask(1, 1.0f);
  const float b3 = limiter.Ask(2, 1.3f);
  limiter.End();
  CHECK(a3 == 0.0f);
  CHECK(b3 == 1.0f);
  CHECK(limiter.shown() == 1);
  CHECK(limiter.chosen() == 1);
}

void TestDroppedCasterFreesPlace() {
  Limiter limiter;
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 2.0f) == 1.0f);
  limiter.End();

  // Frame without caster 1 drops it at End.
  limiter.Begin(1, 0.05f);
  limiter.End();
  CHECK(limiter.asked() == 0);
  CHECK(limiter.chosen() == 0);

  // A new caster now finds a free slot and starts at 1.
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(2, 1.0f) == 1.0f);
  limiter.End();
  CHECK(limiter.chosen() == 1);
}

void TestNewCasterWhenFullStartsAtZero() {
  Limiter limiter;
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  limiter.End();

  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 10.0f) == 0.0f);
  limiter.End();
}

void TestSameKeyTwiceInOneFrame() {
  Limiter limiter;
  // Set up caster 1 as fading out from 1 to 0.
  limiter.Begin(1, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 5.0f) == 0.0f);
  limiter.End();

  // Ask caster 1 twice: fade must move only once, and the larger score (10.0) must win at End.
  limiter.Begin(1, 0.05f);
  const float first = limiter.Ask(1, 0.5f);
  const float second = limiter.Ask(1, 10.0f);
  limiter.Ask(2, 5.0f);
  limiter.End();
  CHECK(first > 0.0f && first < 1.0f);
  CHECK(second == first);
  CHECK(limiter.asked() == 2);

  // Because 10.0 > 5.0 * 1.25, caster 1 is chosen again and fades back up next frame.
  limiter.Begin(1, 0.05f);
  const float next = limiter.Ask(1, 10.0f);
  limiter.Ask(2, 5.0f);
  limiter.End();
  CHECK(next > first);
}

void TestLimitZeroFadesOutAndBackToNoLimit() {
  Limiter limiter;
  limiter.Begin(2, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 2.0f) == 1.0f);
  limiter.End();

  // Switching to limit 0 unchooses all casters at End; new casters start at 0.
  limiter.Begin(0, 0.05f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 2.0f) == 1.0f);
  CHECK(limiter.Ask(3, 5.0f) == 0.0f);
  limiter.End();
  CHECK(limiter.chosen() == 0);

  // Over 150 ms all existing shadows fade to exactly 0.
  float f1 = 1.0f;
  float f2 = 1.0f;
  for (int i = 0; i < 3; ++i) {
    limiter.Begin(0, 0.05f);
    f1 = limiter.Ask(1, 1.0f);
    f2 = limiter.Ask(2, 2.0f);
    limiter.End();
  }
  CHECK(f1 == 0.0f);
  CHECK(f2 == 0.0f);
  CHECK(limiter.shown() == 0);
  CHECK(limiter.chosen() == 0);

  // Going back to no limit gives 1 right away.
  limiter.Begin(-1, 0.016f);
  CHECK(limiter.Ask(1, 1.0f) == 1.0f);
  CHECK(limiter.Ask(2, 2.0f) == 1.0f);
  CHECK(limiter.Ask(4, 0.5f) == 1.0f);
  limiter.End();
  CHECK(limiter.shown() == 3);
  CHECK(limiter.chosen() == 3);
}

void TestNanAndNegativeScoresCountAsZero() {
  Limiter limiter;
  const float nan_val = std::numeric_limits<float>::quiet_NaN();

  limiter.Begin(2, 0.05f);
  CHECK(limiter.Ask(1, nan_val) == 0.0f);
  CHECK(limiter.Ask(2, -3.0f) == 0.0f);
  CHECK(limiter.Ask(3, 1.0f) == 1.0f);
  limiter.End();
  CHECK(limiter.chosen() == 1);

  // A previously chosen caster whose score becomes NaN is no longer chosen at End.
  limiter.Begin(2, 0.05f);
  CHECK(limiter.Ask(3, nan_val) == 1.0f);
  limiter.End();
  CHECK(limiter.chosen() == 0);

  // A previously chosen caster whose score becomes negative is no longer chosen at End.
  limiter.Begin(2, 0.05f);
  CHECK(limiter.Ask(4, 2.0f) == 1.0f);
  limiter.End();
  CHECK(limiter.chosen() == 1);

  limiter.Begin(2, 0.05f);
  CHECK(limiter.Ask(4, -1.0f) == 1.0f);
  limiter.End();
  CHECK(limiter.chosen() == 0);
}

void TestRandomFrames() {
  Limiter limiter;
  std::mt19937 rng(0x5EED1234u);
  std::uniform_int_distribution<int32_t> limit_dist(-1, 10);
  std::uniform_real_distribution<float> dt_dist(-0.02f, 0.2f);
  std::uniform_int_distribution<int> count_dist(0, 30);
  std::uniform_int_distribution<uint64_t> key_dist(1, 40);
  std::uniform_int_distribution<int> score_kind(0, 9);
  std::uniform_real_distribution<float> score_dist(0.0f, 10.0f);
  const float nan_val = std::numeric_limits<float>::quiet_NaN();

  bool all_fades_valid = true;
  bool all_limits_respected = true;
  bool all_counts_valid = true;

  for (int frame = 0; frame < 2000; ++frame) {
    const int32_t limit = limit_dist(rng);
    const float dt = dt_dist(rng);
    limiter.Begin(limit, dt);

    const int num_asks = count_dist(rng);
    for (int i = 0; i < num_asks; ++i) {
      const uint64_t key = key_dist(rng);
      float score = score_dist(rng);
      const int kind = score_kind(rng);
      if (kind == 0) {
        score = 0.0f;
      } else if (kind == 1) {
        score = -score;
      } else if (kind == 2) {
        score = nan_val;
      }
      const float factor = limiter.Ask(key, score);
      if (!std::isfinite(factor) || factor < 0.0f || factor > 1.0f) {
        all_fades_valid = false;
      }
    }

    limiter.End();
    if (limit >= 0 && limiter.chosen() > static_cast<uint32_t>(limit)) {
      all_limits_respected = false;
    }
    if (limiter.shown() > limiter.asked()) {
      all_counts_valid = false;
    }
  }

  CHECK(all_fades_valid);
  CHECK(all_limits_respected);
  CHECK(all_counts_valid);
}

}  // namespace

int main() {
  TestNoLimit();
  TestLimitOneKeepsLargest();
  TestNoFlipFlopWithin25Percent();
  TestSwitchWithFade();
  TestDroppedCasterFreesPlace();
  TestNewCasterWhenFullStartsAtZero();
  TestSameKeyTwiceInOneFrame();
  TestLimitZeroFadesOutAndBackToNoLimit();
  TestNanAndNegativeScoresCountAsZero();
  TestRandomFrames();

  if (g_failures > 0) {
    return 1;
  }
  std::printf("%d checks passed\n", g_checks);
  return 0;
}
