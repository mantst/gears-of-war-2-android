// SPDX-License-Identifier: BSD-3-Clause
#include "gow2_shadow_casters.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>

#define CHECK(cond)                                                                         \
  do {                                                                                      \
    if (!(cond)) {                                                                          \
      std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                  \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

namespace {

using rex::glue::hidden_objects::Caster;
using rex::glue::hidden_objects::Casters;

void MakeBox(float out[6], float cx, float cy, float cz, float ex = 43.0f, float ey = 35.0f, float ez = 71.0f) {
  out[0] = cx;
  out[1] = cy;
  out[2] = cz;
  out[3] = ex;
  out[4] = ey;
  out[5] = ez;
}

bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

}  // namespace

int main() {
  const float cam[3] = {0.0f, 0.0f, 0.0f};
  float box[6];

  // 1. Box validation: non-finite, height < 50, smaller horizontal extent < 10, largest extent > 400, distance > 2600.
  {
    Casters c;
    c.Start(1, cam);

    MakeBox(box, 100.0f, 0.0f, 0.0f);
    box[0] = std::numeric_limits<float>::quiet_NaN();
    c.Note(1, 10, true, box, 0.0f);

    MakeBox(box, 100.0f, 0.0f, 0.0f);
    box[3] = std::numeric_limits<float>::infinity();
    c.Note(2, 10, true, box, 0.0f);

    // Height 2 * 24.9 = 49.8 < 50.
    MakeBox(box, 100.0f, 0.0f, 0.0f, 30.0f, 30.0f, 24.9f);
    c.Note(3, 10, true, box, 0.0f);

    // Smaller horizontal extent 9.9 < 10.
    MakeBox(box, 100.0f, 0.0f, 0.0f, 9.9f, 30.0f, 50.0f);
    c.Note(4, 10, true, box, 0.0f);
    MakeBox(box, 100.0f, 0.0f, 0.0f, 30.0f, 9.9f, 50.0f);
    c.Note(5, 10, true, box, 0.0f);

    // Largest extent > 400.
    MakeBox(box, 100.0f, 0.0f, 0.0f, 400.1f, 30.0f, 50.0f);
    c.Note(6, 10, true, box, 0.0f);
    MakeBox(box, 100.0f, 0.0f, 0.0f, 30.0f, 30.0f, 400.1f);
    c.Note(7, 10, true, box, 0.0f);

    // Distance > 2600.
    MakeBox(box, 2601.0f, 0.0f, 0.0f, 30.0f, 30.0f, 50.0f);
    c.Note(8, 10, true, box, 0.0f);

    CHECK(c.Finish().empty());

    // Exact boundary values should be accepted.
    c.Start(2, cam);
    MakeBox(box, 2600.0f, 0.0f, 0.0f, 10.0f, 400.0f, 25.0f);
    c.Note(9, 10, true, box, 0.0f);
    auto list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 1.0f));
  }

  // 2. Figure has weight 1 from first view; duplicate in same view is not added twice.
  {
    Casters c;
    c.Start(1, cam);
    MakeBox(box, 200.0f, 0.0f, 0.0f);
    c.Note(100, 1, true, box, 0.0f);
    c.Note(100, 1, true, box, 0.0f);
    auto list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 1.0f));
  }

  // 3. Nearest 16 and stable order for equal distances.
  {
    Casters c;
    c.Start(1, cam);
    // Add 20 figures: first 4 at distance 500 with distinct y, then 16 closer ones including ties.
    for (uint32_t i = 0; i < 4; ++i) {
      MakeBox(box, 500.0f, float(i), 0.0f);
      c.Note(1000 + i, 1, true, box, 0.0f);
    }
    // 10 figures at exact distance 100; vary extent.x to verify stable insertion order.
    for (uint32_t i = 0; i < 10; ++i) {
      MakeBox(box, 100.0f, 0.0f, 0.0f, 20.0f + float(i), 30.0f, 60.0f);
      c.Note(2000 + i, 1, true, box, 0.0f);
    }
    // 8 figures at distance 50..120.
    for (uint32_t i = 0; i < 8; ++i) {
      MakeBox(box, 50.0f + float(i) * 10.0f, 0.0f, 0.0f, 40.0f, 30.0f, 60.0f);
      c.Note(3000 + i, 1, true, box, 0.0f);
    }
    auto list = c.Finish();
    CHECK(list.size() == Casters::kMost);
    // First 5 are distances 50, 60, 70, 80, 90 (from 3000..3004).
    for (uint32_t i = 0; i < 5; ++i) {
      CHECK(Near(list[i].centre[0], 50.0f + float(i) * 10.0f));
    }
    // Next 10 are the 10 equal-distance (100) figures from 2000..2009 in exact insertion order.
    for (uint32_t i = 0; i < 10; ++i) {
      CHECK(Near(list[5 + i].centre[0], 100.0f));
      CHECK(Near(list[5 + i].extent[0], 20.0f + float(i)));
    }
    // Last (16th) is the 100-distance figure from 3005 (inserted after 2000..2009).
    CHECK(Near(list[15].centre[0], 100.0f));
    CHECK(Near(list[15].extent[0], 40.0f));
  }

  // 4. Non-figure movement threshold (>= 8 units from first seen), ramp over 15 views, stays when stopped, gap <= 30.
  {
    Casters c;
    // View 1: first seen at x = 100.
    c.Start(1, cam);
    MakeBox(box, 100.0f, 0.0f, 0.0f);
    c.Note(500, 1, false, box, 0.0f);
    CHECK(c.Finish().empty());

    // View 2: moved 7.9 units -> still not a caster.
    c.Start(2, cam);
    MakeBox(box, 107.9f, 0.0f, 0.0f);
    c.Note(500, 1, false, box, 7.9f);
    CHECK(c.Finish().empty());

    // View 3: moved 8.0 units from origin -> becomes caster, ramp = 1/15.
    c.Start(3, cam);
    MakeBox(box, 108.0f, 0.0f, 0.0f);
    c.Note(500, 1, false, box, 0.1f);
    // Asking twice in same view must not add twice or advance ramp.
    c.Note(500, 1, false, box, 0.1f);
    auto list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 1.0f / 15.0f));

    // Views 4..17 (14 more views): stays stopped at 108, weight rises to 1.0 on view 17.
    for (uint32_t v = 4; v <= 17; ++v) {
      c.Start(v, cam);
      MakeBox(box, 108.0f, 0.0f, 0.0f);
      c.Note(500, 1, false, box, 0.0f);
      list = c.Finish();
      CHECK(list.size() == 1);
      CHECK(Near(list[0].weight, float(v - 2) / 15.0f));
    }
    CHECK(Near(list[0].weight, 1.0f));

    // Gap of exactly 30 views (17 -> 47): still a caster.
    c.Start(47, cam);
    MakeBox(box, 108.0f, 0.0f, 0.0f);
    c.Note(500, 1, false, box, 0.0f);
    list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 1.0f));

    // Gap of 31 views (47 -> 78): forgotten, no longer a caster until it moves 8 units again.
    c.Start(78, cam);
    MakeBox(box, 108.0f, 0.0f, 0.0f);
    c.Note(500, 1, false, box, 0.0f);
    CHECK(c.Finish().empty());
  }

  // 5. Different proxy at the same address is another object.
  {
    Casters c;
    c.Start(1, cam);
    MakeBox(box, 100.0f, 0.0f, 0.0f);
    c.Note(600, 1, false, box, 0.0f);
    CHECK(c.Finish().empty());

    // Move proxy 1 by 10 -> caster.
    c.Start(2, cam);
    MakeBox(box, 110.0f, 0.0f, 0.0f);
    c.Note(600, 1, false, box, 10.0f);
    CHECK(c.Finish().size() == 1);

    // Same object address 600, different proxy 2 at 110 -> brand new object, not yet a caster.
    c.Start(3, cam);
    MakeBox(box, 110.0f, 0.0f, 0.0f);
    c.Note(600, 2, false, box, 0.0f);
    CHECK(c.Finish().empty());
  }

  // 6. View number wrap-around (unsigned differences).
  {
    Casters c;
    const uint32_t v0 = 0xFFFFFFF0u;
    c.Start(v0, cam);
    MakeBox(box, 100.0f, 0.0f, 0.0f);
    c.Note(700, 1, false, box, 0.0f);
    CHECK(c.Finish().empty());

    // Wrap past UINT32_MAX within 30 views (v0 + 25 = 9).
    const uint32_t v1 = v0 + 25u;
    c.Start(v1, cam);
    MakeBox(box, 112.0f, 0.0f, 0.0f);
    c.Note(700, 1, false, box, 12.0f);
    auto list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 1.0f / 15.0f));

    // Another step after wrap.
    c.Start(v1 + 1u, cam);
    MakeBox(box, 112.0f, 0.0f, 0.0f);
    c.Note(700, 1, false, box, 0.0f);
    list = c.Finish();
    CHECK(list.size() == 1);
    CHECK(Near(list[0].weight, 2.0f / 15.0f));
  }

  return 0;
}
