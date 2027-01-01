#include "copied_areas.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <random>
#include <tuple>
#include <vector>

namespace {

using rex::graphics::CopiedAreas;

int g_failures = 0;

void Check(bool condition, const char* expression, int line) {
  if (!condition) {
    std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    ++g_failures;
  }
}

#define CHECK(expr) Check((expr), #expr, __LINE__)

void TestFirstCopy() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 10) == 10);
  CHECK(areas.Note(0x2000, 6, 40, 640, 480, 0) == 0);
  CHECK(areas.Note(0x3000, 6, 40, UINT32_MAX, UINT32_MAX, 5) == 5);
}

void TestSameSizeRepeatedly() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 10) == 10);
  for (uint64_t frame = 11; frame <= 100; ++frame) {
    CHECK(areas.Note(0x1000, 6, 40, 1280, 720, frame) == 10);
  }
}

void TestLargerCopyBetween() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 11) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 20) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 21) == 20);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 22) == 20);
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 23) == 10);
}

void TestLongBreakKeepsKnowledge() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 20) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 21) == 20);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 10021) == 20);
  CHECK(areas.Note(0x1000, 6, 40, 1280, 720, 20021) == 10);
}

void TestRightLargerBottomSmaller() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 800, 300, 20) == 10);
  // 800 > 640 counts as outside even though 300 < 480.
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 21) == 20);
  // 480 > 300 counts as outside even though 640 < 800.
  CHECK(areas.Note(0x1000, 6, 40, 800, 300, 22) == 21);
  // (800, 480) covers both (800, 300) and (640, 480).
  CHECK(areas.Note(0x1000, 6, 40, 800, 480, 23) == 10);
}

void TestUint32Max() {
  CopiedAreas areas;
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 15) == 10);
  CHECK(areas.Note(0x1000, 6, 40, UINT32_MAX, UINT32_MAX, 20) == 0);
  CHECK(areas.Note(0x1000, 6, 40, 640, 480, 25) == 20);
  CHECK(areas.Note(0x1000, 6, 40, UINT32_MAX - 1, UINT32_MAX - 1, 26) == 20);

  // Single-axis UINT32_MAX reaches outside any finite extent on that axis.
  CHECK(areas.Note(0x2000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x2000, 6, 40, UINT32_MAX, 100, 30) == 10);
  CHECK(areas.Note(0x2000, 6, 40, 1000, 1000, 31) == 30);
}

void TestFifthExtentMergesSafely() {
  {
    // Merge oldest pair including the initial unknown-memory (UINT32_MAX, UINT32_MAX) entry.
    CopiedAreas areas;
    CHECK(areas.Note(0x1000, 6, 40, 100, 100, 1) == 1);
    CHECK(areas.Note(0x1000, 6, 40, 200, 100, 2) == 1);
    CHECK(areas.Note(0x1000, 6, 40, 100, 200, 3) == 2);
    CHECK(areas.Note(0x1000, 6, 40, 300, 50, 4) == 3);
    // Fifth distinct extent triggers merging (MAX, MAX, 1) and (200, 100, 2) -> (MAX, MAX, 2).
    CHECK(areas.Note(0x1000, 6, 40, 50, 300, 5) == 4);
    // Merged entry errs conservatively towards newer frame 2 (>= true history 1).
    CHECK(areas.Note(0x1000, 6, 40, 400, 400, 6) == 2);
    CHECK(areas.Note(0x1000, 6, 40, 250, 250, 7) == 6);
  }
  {
    // Merge two finite oldest extents into (max right, max bottom, newer frame).
    CopiedAreas areas;
    CHECK(areas.Note(0x2000, 6, 40, 100, 100, 1) == 1);
    CHECK(areas.Note(0x2000, 6, 40, 200, 100, 2) == 1);
    CHECK(areas.Note(0x2000, 6, 40, 100, 200, 3) == 2);
    CHECK(areas.Note(0x2000, 6, 40, UINT32_MAX, UINT32_MAX, 4) == 0);
    CHECK(areas.Note(0x2000, 6, 40, 300, 300, 5) == 4);
    // Fifth extent triggers merging (200, 100, 2) and (100, 200, 3) -> (200, 200, 3).
    CHECK(areas.Note(0x2000, 6, 40, 400, 400, 6) == 4);
    CHECK(areas.Note(0x2000, 6, 40, 150, 150, 7) == 6);
    CHECK(areas.Note(0x2000, 6, 40, 500, 500, 8) == 4);
  }
}

void TestRecordLimit257() {
  CopiedAreas areas;
  for (uint32_t i = 0; i < 256; ++i) {
    CHECK(areas.Note(i << 12, 6, 40, 640, 480, 10) == 10);
  }
  // Existing records among the 256 do not trigger a clear.
  CHECK(areas.Note(0, 6, 40, 640, 480, 20) == 10);
  CHECK(areas.Note(255u << 12, 6, 40, 640, 480, 21) == 10);
  // 257th distinct record clears all previous records.
  CHECK(areas.Note(256u << 12, 6, 40, 640, 480, 30) == 30);
  // Old records are unknown again.
  CHECK(areas.Note(0, 6, 40, 640, 480, 40) == 40);
  // The 257th record was kept.
  CHECK(areas.Note(256u << 12, 6, 40, 640, 480, 50) == 30);
}

void TestSeparatePitchAndFormat() {
  CopiedAreas areas;
  CHECK(areas.Note(0x4000, 6, 40, 640, 480, 10) == 10);
  CHECK(areas.Note(0x4000, 6, 40, 640, 480, 11) == 10);
  // Different format is a separate record.
  CHECK(areas.Note(0x4000, 7, 40, 640, 480, 12) == 12);
  // Different pitch is a separate record.
  CHECK(areas.Note(0x4000, 6, 80, 640, 480, 13) == 13);

  CHECK(areas.Note(0x4000, 7, 40, 1280, 720, 20) == 12);
  CHECK(areas.Note(0x4000, 6, 80, 1280, 720, 21) == 13);
  // Unaffected by larger copies on other format or pitch.
  CHECK(areas.Note(0x4000, 6, 40, 640, 480, 22) == 10);
  CHECK(areas.Note(0x4000, 7, 40, 640, 480, 23) == 20);
  CHECK(areas.Note(0x4000, 6, 80, 640, 480, 24) == 21);
}

void TestRandomAgainstFullHistory() {
  struct Key {
    uint32_t base;
    uint32_t format;
    uint32_t pitch;
    bool operator<(const Key& other) const {
      return std::tie(base, format, pitch) < std::tie(other.base, other.format, other.pitch);
    }
  };
  struct HistoryExtent {
    uint32_t right;
    uint32_t bottom;
    uint64_t frame;
  };

  constexpr uint32_t kCoords[] = {
      0,   8,   16,  32,  64,   128,  256,  320,  480,  512,
      640, 720, 800, 960, 1024, 1280, 1600, 1920, 2048, UINT32_MAX,
  };
  constexpr size_t kCoordCount = sizeof(kCoords) / sizeof(kCoords[0]);
  constexpr uint32_t kFormats[] = {6, 22, 32};
  constexpr uint32_t kPitches[] = {40, 80};

  CopiedAreas areas;
  std::map<Key, std::vector<HistoryExtent>> history;
  std::mt19937_64 rng(0x123456789ABCDEF0ULL);
  uint64_t frame = 1;

  for (int step = 0; step < 200000; ++step) {
    const uint64_t frame_roll = rng() % 100;
    if (frame_roll < 30) {
      // Same frame as previous step.
    } else if (frame_roll < 80) {
      frame += 1;
    } else if (frame_roll < 95) {
      frame += 2 + (rng() % 10);
    } else {
      frame += 1000 + (rng() % 10000);
    }

    Key key;
    if (step < 150000) {
      // Small key space to exercise frequent extent merging.
      key.base = uint32_t(rng() % 4) << 12;
      key.format = kFormats[rng() % 2];
      key.pitch = kPitches[rng() % 2];
    } else {
      // Larger key space (> 256) to exercise full table clears.
      key.base = uint32_t(rng() % 100) << 12;
      key.format = kFormats[rng() % 3];
      key.pitch = kPitches[0];
    }

    uint32_t right;
    uint32_t bottom;
    if ((rng() % 10) == 0) {
      right = UINT32_MAX;
      bottom = UINT32_MAX;
    } else {
      right = kCoords[rng() % kCoordCount];
      bottom = kCoords[rng() % kCoordCount];
    }

    uint64_t expected = 0;
    auto it = history.find(key);
    if (it == history.end()) {
      history[key].push_back({UINT32_MAX, UINT32_MAX, frame});
      expected = frame;
    } else {
      std::vector<HistoryExtent>& list = it->second;
      bool found = false;
      for (HistoryExtent& e : list) {
        if (e.right > right || e.bottom > bottom) {
          expected = std::max(expected, e.frame);
        }
        if (e.right == right && e.bottom == bottom) {
          e.frame = std::max(e.frame, frame);
          found = true;
        }
      }
      if (!found) {
        list.push_back({right, bottom, frame});
      }
    }

    const uint64_t got = areas.Note(key.base, key.format, key.pitch, right, bottom, frame);
    if (got < expected || got > frame) {
      std::fprintf(stderr,
                   "FAIL random step %d: key=(0x%X,%u,%u) rect=(%u,%u) frame=%llu got=%llu "
                   "expected>=%llu\n",
                   step, key.base, key.format, key.pitch, right, bottom,
                   static_cast<unsigned long long>(frame), static_cast<unsigned long long>(got),
                   static_cast<unsigned long long>(expected));
      ++g_failures;
      return;
    }
  }
}

}  // namespace

int main() {
  TestFirstCopy();
  TestSameSizeRepeatedly();
  TestLargerCopyBetween();
  TestLongBreakKeepsKnowledge();
  TestRightLargerBottomSmaller();
  TestUint32Max();
  TestFifthExtentMergesSafely();
  TestRecordLimit257();
  TestSeparatePitchAndFormat();
  TestRandomAgainstFullHistory();
  return g_failures ? 1 : 0;
}
