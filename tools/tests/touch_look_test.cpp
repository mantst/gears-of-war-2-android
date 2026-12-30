// SPDX-License-Identifier: BSD-3-Clause
// Copyright (c) 2026 Santiago Quiroz Upegui and the gow2-recomp contributors
// Look sensitivity of the touch controls, and the stick dead zone.
#include <cmath>
#include <cstdio>

#include "../../src/gow2_touch_model.h"

using namespace rex::glue::touch;

static int checks = 0, failures = 0;
#define CHECK(c) do { ++checks; if (!(c)) { std::printf("FAIL %d: %s\n", __LINE__, #c); ++failures; } } while (0)
static bool Near(float a, float b) { return std::fabs(a - b) < 1e-3f; }

struct Result { float right = 0, up = 0; int stick = 0; float stick_sum = 0; };

// A drag of half the screen's height in 300 ms, read by the game 30 times a second.
static Result Drag(float gain, bool direct, float dx, float dy, int step_ms = 10) {
  TouchModel m;
  m.SetViewport(2400, 1080);
  m.SetSettings({.scale = 1, .look_gain = gain, .aim_toggle = false, .direct_look = direct});
  Result r;
  m.Acknowledge(1, m.Sample(1, 0), 0);
  m.TakeLook(0);
  m.PointerDown(7, 1500, 540, 0);
  for (int t = step_ms, next = 33; t <= 400; t += step_ms) {
    const float part = std::min(1.f, t / 300.f);
    m.PointerMove(7, 1500 + dx * part, 540 + dy * part, t);
    if (t < next) continue;
    next += 33;
    const auto pad = m.Sample(1, t);
    m.Acknowledge(1, pad, t);
    r.stick = std::max(r.stick, std::abs(int(pad.thumb_rx)));
    r.stick_sum += pad.thumb_rx / 32767.f;
    const auto look = m.TakeLook(t);
    r.right += look.right;
    r.up += look.up;
  }
  return r;
}

int main() {
  const float half = 540;
  for (float g : {0.1f, 0.5f, 1.f, 2.f, 5.f}) {
    const Result old = Drag(g, false, half, 0), now = Drag(g, true, half, 0);
    std::printf("sensitivity %.1f: before, stick at most %3.0f %%, sum %.2f; now %.1f degrees\n", g,
                old.stick / 327.67f, old.stick_sum, now.right * 57.29578f);
    CHECK(now.stick == 0);
    CHECK(Near(now.right * 57.29578f, 50.f * g));
    CHECK(Near(now.up, 0));
    CHECK(old.right == 0);
  }
  CHECK(Drag(1, true, 0, -half).up > 0.8f);   // finger up, camera up
  CHECK(Drag(1, true, -half, 0).right < -0.8f);
  CHECK(Near(Drag(1, true, half, 0, 3).right, Drag(1, true, half, 0, 25).right));  // not the event rate's business
  {
    TouchModel m;
    m.SetViewport(2400, 1080);
    m.SetSettings({.direct_look = true});
    m.TakeLook(0);
    m.PointerDown(1, 1500, 500, 10);
    m.PointerMove(1, 1700, 500, 20);
    CHECK(m.TakeLook(5000).right == 0);        // dragged during a loading screen
    m.PointerMove(1, 1800, 500, 5010);
    CHECK(m.TakeLook(5030).right > 0);
    CHECK(m.TakeLook(5060).right == 0);        // taken once
    m.PointerMove(1, 1900, 500, 5070);
    m.PointerUp(1, 5080);
    CHECK(m.TakeLook(5090).right > 0);         // a flick between two reads still counts
    m.PointerDown(2, 1500, 500, 5100);
    m.PointerMove(2, 1600, 500, 5110);
    m.ReleaseAll();
    CHECK(m.TakeLook(5120).right == 0);        // a menu opened
  }
  // The on-screen stick feels the same whether the game or the model ignores the first 30 %.
  for (float way : {0.f, .1f, .29f, .31f, .5f, .8f, 1.f, 1.5f}) {
    float seen[2];
    for (bool game : {true, false}) {
      TouchModel m;
      m.SetViewport(2400, 1080);
      m.SetSettings({.direct_look = true, .game_dead_zone = game});
      m.PointerDown(1, 400, 700, 0);
      m.PointerMove(1, 400 + way * 108, 700, 10);
      const float x = m.Sample(1, 20).thumb_lx / 32767.f;
      seen[game] = game ? std::max(0.f, x - .3f) / .7f : x;
    }
    CHECK(Near(seen[0], seen[1]));
  }
  std::printf("%d checks, %d failed\n", checks, failures);
  return failures != 0;
}
