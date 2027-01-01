#include "gow2_scaled_once.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>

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

using rex::glue::ScaledOnce;
using Words = std::array<uint32_t, 3>;
using Factors = std::array<float, 3>;

uint32_t Bits(float value) { return std::bit_cast<uint32_t>(value); }
float Float(uint32_t bits) { return std::bit_cast<float>(bits); }

void TestNormalRebuildEachFrame() {
  ScaledOnce scaled;
  const Words fresh = {Bits(2.0f), Bits(4.0f), Bits(1.0f)};
  const Factors factors = {0.3f, 0.5f, 0.6f};
  const Words expected = {Bits(2.0f * 0.3f), Bits(4.0f * 0.5f), Bits(1.0f * 0.6f)};

  // Same address rebuilt anew every frame.
  for (int frame = 0; frame < 5; ++frame) {
    CHECK(scaled.Scale(0x1000u, fresh, factors) == expected);
  }

  // Different address rebuilt anew each frame.
  for (uint32_t i = 1; i <= 4; ++i) {
    CHECK(scaled.Scale(0x1000u + i * 0x40u, fresh, factors) == expected);
  }
}

void TestDrawnTwiceScalesOnce() {
  ScaledOnce scaled;
  const Words initial = {Bits(2.0f), Bits(4.0f), Bits(1.0f)};
  const Factors factors = {0.3f, 0.5f, 0.6f};
  const Words expected = {Bits(2.0f * 0.3f), Bits(4.0f * 0.5f), Bits(1.0f * 0.6f)};

  const Words first = scaled.Scale(0x2000u, initial, factors);
  CHECK(first == expected);

  // Second and third draws with the same settings object keep the once-scaled words.
  const Words second = scaled.Scale(0x2000u, first, factors);
  CHECK(second == first);
  const Words third = scaled.Scale(0x2000u, second, factors);
  CHECK(third == first);
}

void TestRebuiltWithOtherValuesScalesAgain() {
  ScaledOnce scaled;
  const Factors factors = {0.5f, 0.5f, 0.5f};

  const Words first = scaled.Scale(0x3000u, {Bits(4.0f), Bits(8.0f), Bits(12.0f)}, factors);
  CHECK(first == (Words{Bits(2.0f), Bits(4.0f), Bits(6.0f)}));

  // Rebuilt with three new values.
  const Words second = scaled.Scale(0x3000u, {Bits(10.0f), Bits(20.0f), Bits(30.0f)}, factors);
  CHECK(second == (Words{Bits(5.0f), Bits(10.0f), Bits(15.0f)}));
  CHECK(scaled.Scale(0x3000u, second, factors) == second);

  // Rebuilt where only one of the three words differs: must scale again.
  const Words partial = {second[0], second[1], Bits(40.0f)};
  const Words third = scaled.Scale(0x3000u, partial, factors);
  CHECK(third == (Words{Bits(2.5f), Bits(5.0f), Bits(20.0f)}));
  CHECK(scaled.Scale(0x3000u, third, factors) == third);
}

void TestFactorOneKeepsBits() {
  ScaledOnce scaled;
  constexpr uint32_t kNegZero = 0x80000000u;
  constexpr uint32_t kSubnormal = 0x00000001u;
  constexpr uint32_t kNanPayload = 0x7FC12345u;

  const Words special = {kNegZero, kSubnormal, kNanPayload};
  const Words out = scaled.Scale(0x4000u, special, {1.0f, 1.0f, 1.0f});
  CHECK(out == special);
  CHECK(scaled.Scale(0x4000u, out, {1.0f, 1.0f, 1.0f}) == special);

  // Mixed factors: slots with 1.0f keep their exact bits while the other slot scales.
  const Words mixed = {kNegZero, Bits(4.0f), kNanPayload};
  const Words mixed_out = scaled.Scale(0x4040u, mixed, {1.0f, 0.5f, 1.0f});
  CHECK(mixed_out == (Words{kNegZero, Bits(2.0f), kNanPayload}));
  CHECK(scaled.Scale(0x4040u, mixed_out, {1.0f, 0.5f, 1.0f}) == mixed_out);
}

void TestFactorChangesWhileTheSceneStandsStill() {
  ScaledOnce scaled;
  const Words fresh = {Bits(2.0f), Bits(4.0f), Bits(1.0f)};
  for (int frame = 0; frame < 3; ++frame) CHECK(scaled.Scale(0x4800u, fresh, {1.0f, 1.0f, 1.0f}) == fresh);
  const Words low = {Bits(2.0f * 0.3f), Bits(4.0f * 0.5f), Bits(1.0f)};
  CHECK(scaled.Scale(0x4800u, fresh, {0.3f, 0.5f, 1.0f}) == low);
  CHECK(scaled.Scale(0x4800u, fresh, {1.0f, 1.0f, 1.0f}) == fresh);
  CHECK(scaled.Scale(0x4800u, fresh, {0.3f, 0.5f, 1.0f}) == low);
}

void TestZeroStaysZero() {
  ScaledOnce scaled;
  const uint32_t zero = Bits(0.0f);
  const Words zeros = {zero, zero, zero};

  const Words out1 = scaled.Scale(0x5000u, zeros, {0.3f, 0.5f, 0.6f});
  CHECK(out1 == zeros);
  CHECK(scaled.Scale(0x5000u, out1, {0.3f, 0.5f, 0.6f}) == zeros);

  const Words out2 = scaled.Scale(0x5040u, {Bits(2.0f), Bits(4.0f), Bits(6.0f)}, {0.0f, 0.0f, 0.0f});
  CHECK(out2 == zeros);
  CHECK(scaled.Scale(0x5040u, out2, {0.0f, 0.0f, 0.0f}) == zeros);
}

void TestTwoObjectsByTurns() {
  ScaledOnce scaled;
  const Factors factors = {0.5f, 0.25f, 0.5f};

  const Words a1 = scaled.Scale(0xA000u, {Bits(4.0f), Bits(8.0f), Bits(10.0f)}, factors);
  CHECK(a1 == (Words{Bits(2.0f), Bits(2.0f), Bits(5.0f)}));

  const Words b1 = scaled.Scale(0xB000u, {Bits(12.0f), Bits(16.0f), Bits(20.0f)}, factors);
  CHECK(b1 == (Words{Bits(6.0f), Bits(4.0f), Bits(10.0f)}));

  // Alternating second draws keep both objects unchanged.
  CHECK(scaled.Scale(0xA000u, a1, factors) == a1);
  CHECK(scaled.Scale(0xB000u, b1, factors) == b1);

  // Rebuilding object A updates A in place without disturbing B or filling the ring.
  for (int i = 1; i <= 20; ++i) {
    const float v = float(i * 4);
    const Words updated = scaled.Scale(0xA000u, {Bits(v), Bits(v), Bits(v)}, factors);
    CHECK(updated == (Words{Bits(v * 0.5f), Bits(v * 0.25f), Bits(v * 0.5f)}));
    CHECK(scaled.Scale(0xA000u, updated, factors) == updated);
  }
  CHECK(scaled.Scale(0xB000u, b1, factors) == b1);
}

void TestNinthAddressReplacesOldest() {
  ScaledOnce scaled;
  const Words initial = {Bits(8.0f), Bits(16.0f), Bits(24.0f)};
  const Words once = {Bits(4.0f), Bits(8.0f), Bits(12.0f)};
  const Words twice = {Bits(2.0f), Bits(4.0f), Bits(6.0f)};
  const Factors factors = {0.5f, 0.5f, 0.5f};

  for (uint32_t i = 0; i < 8; ++i) {
    CHECK(scaled.Scale(0x1000u + i * 0x100u, initial, factors) == once);
  }

  // Ninth address replaces the oldest (0x1000).
  CHECK(scaled.Scale(0x1800u, initial, factors) == once);

  // Addresses 1..8 are still remembered.
  for (uint32_t i = 1; i <= 8; ++i) {
    CHECK(scaled.Scale(0x1000u + i * 0x100u, once, factors) == once);
  }

  // Address 0 was evicted, so passing its already-scaled words scales them again
  // and evicts the next oldest (address 1).
  CHECK(scaled.Scale(0x1000u, once, factors) == twice);
  CHECK(scaled.Scale(0x1000u, twice, factors) == twice);
  for (uint32_t i = 2; i <= 8; ++i) {
    CHECK(scaled.Scale(0x1000u + i * 0x100u, once, factors) == once);
  }
  CHECK(scaled.Scale(0x1100u, once, factors) == twice);
}

void TestNaN() {
  ScaledOnce scaled;
  constexpr uint32_t kNan1 = 0x7FC12345u;
  constexpr uint32_t kNan2 = 0x7FC12346u;
  const Factors factors = {0.5f, 0.5f, 0.5f};

  const Words first = scaled.Scale(0x9000u, {kNan1, Bits(4.0f), Bits(8.0f)}, factors);
  CHECK(std::isnan(Float(first[0])));
  CHECK(first[1] == Bits(2.0f));
  CHECK(first[2] == Bits(4.0f));

  // Bit comparison recognizes the stored NaN, so the other floats are not scaled a second time.
  const Words second = scaled.Scale(0x9000u, first, factors);
  CHECK(second == first);

  // A different NaN bit pattern is treated as new words and scales again.
  const uint32_t other_nan = (first[0] == kNan1) ? kNan2 : kNan1;
  const Words third = scaled.Scale(0x9000u, {other_nan, first[1], first[2]}, factors);
  CHECK(std::isnan(Float(third[0])));
  CHECK(third[1] == Bits(1.0f));
  CHECK(third[2] == Bits(2.0f));

  // Factor 1 keeps the exact NaN bit pattern.
  const Words kept = scaled.Scale(0x9040u, {kNan2, Bits(2.0f), Bits(4.0f)}, {1.0f, 0.5f, 1.0f});
  CHECK(kept == (Words{kNan2, Bits(1.0f), Bits(4.0f)}));
  CHECK(scaled.Scale(0x9040u, kept, {1.0f, 0.5f, 1.0f}) == kept);
}

}  // namespace

int main() {
  TestNormalRebuildEachFrame();
  TestDrawnTwiceScalesOnce();
  TestRebuiltWithOtherValuesScalesAgain();
  TestFactorOneKeepsBits();
  TestFactorChangesWhileTheSceneStandsStill();
  TestZeroStaysZero();
  TestTwoObjectsByTurns();
  TestNinthAddressReplacesOldest();
  TestNaN();

  if (g_failures > 0) {
    return 1;
  }
  std::printf("%d checks passed\n", g_checks);
  return 0;
}
