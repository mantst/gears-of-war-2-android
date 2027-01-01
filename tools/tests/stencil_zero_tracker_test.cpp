// What the graphics library may conclude about the stencil without a clear in the same frame
// (rex/graphics/util/stencil_zero_tracker.h): old clears count only where nothing was stored since.
#include <cstdio>

#include "rex/graphics/util/stencil_zero_tracker.h"

using Tracker = rex::graphics::StencilZeroTracker;

int g_failures = 0;
#define CHECK(cond) \
  do { \
    if (!(cond)) { \
      ++g_failures; \
      std::printf("FAIL line %d: %s\n", __LINE__, #cond); \
    } \
  } while (false)

int main() {
  const Tracker::Surface depth{704, 1280, 0};
  const Tracker::Rect all{0, 0, 1280, 704}, light{640, 128, 960, 384}, beside{0, 128, 320, 384};
  Tracker t;
  CHECK(t.CountNonZeroTiles(depth, light));  // nothing is known at the start
  t.ClearedToZero(1, depth, all);
  CHECK(t.Ask(1, depth, light) == Tracker::Answer::kZero);
  CHECK(t.Ask(100, depth, light) == Tracker::Answer::kNoClear && !t.CountNonZeroTiles(depth, light));
  t.MayStoreNonZero(depth, light);
  CHECK(t.CountNonZeroTiles(depth, light) && !t.CountNonZeroTiles(depth, beside));
  CHECK(t.Ask(1000, depth, light) == Tracker::Answer::kNoClear);  // however long ago: it is still there
  CHECK(t.CountNonZeroTiles(depth, light));
  t.ClearedToZero(1001, depth, all);
  CHECK(!t.CountNonZeroTiles(depth, light));
  t.ColorWritten(depth, false, light);
  CHECK(t.CountNonZeroTiles(depth, light));
  CHECK(t.Ask(1001, depth, light) == Tracker::Answer::kColor);
  std::printf("stencil_zero_tracker_test: %d failures\n", g_failures);
  return g_failures ? 1 : 0;
}
