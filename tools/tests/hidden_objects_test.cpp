// Host-side test of the hidden-object rule: random scenes of boxes are drawn into a small depth picture, and an object
// that has a pixel in front of everything must never be called hidden (no game data, no SDK).
#include "gow2_hidden_objects.h"

#include <cstdio>
#include <cstdlib>
#include <random>
#include <vector>

using namespace rex::glue::hidden_objects;

struct Box { float c[3], e[3]; };
constexpr int W = 400, H = 176;

// Row-vector look matrix with yaw and pitch, near plane 10, and the reversed or normal depth of the engine.
static Matrix Camera(const float o[3], float yaw, float pitch, bool reversed) {
  const float f[3] = {std::cos(yaw) * std::cos(pitch), std::sin(yaw) * std::cos(pitch), std::sin(pitch)};
  const float r[3] = {-std::sin(yaw), std::cos(yaw), 0};
  const float u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
  const float sx = 1.43f, sy = 1.43f * W / H, up = u[2] < 0 ? -1.0f : 1.0f;
  Matrix m{};
  auto dot = [&](const float a[3]) { return a[0] * o[0] + a[1] * o[1] + a[2] * o[2]; };
  for (int i = 0; i < 3; ++i) {
    m.m[i][0] = r[i] * sx; m.m[i][1] = u[i] * up * sy; m.m[i][2] = reversed ? 0 : f[i]; m.m[i][3] = f[i];
  }
  m.m[3][0] = -dot(r) * sx; m.m[3][1] = -dot(u) * up * sy; m.m[3][3] = -dot(f);
  m.m[3][2] = reversed ? 10.0f : -dot(f) - 10.0f;
  return m;
}

static void Draw(const Matrix& m, const float o[3], const std::vector<Box>& boxes, std::vector<float>& depth, std::vector<int>& owner) {
    // One ray per pixel, slab test; w along the ray direction (which has w = 1 per unit).
    depth.assign(W * H, 0.0f);
    owner.assign(W * H, -1);
    const float f[3] = {m.m[0][3], m.m[1][3], m.m[2][3]};
    float r[3], u[3];
    for (int i = 0; i < 3; ++i) { r[i] = m.m[i][0] / 1.43f; u[i] = m.m[i][1] / (1.43f * W / H); }
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) {
      const float nx = ((x + 0.5f) / W * 2 - 1) / 1.43f, ny = (1 - (y + 0.5f) / H * 2) / (1.43f * W / H);
      float best = INFINITY;
      for (int i = 0; i < int(boxes.size()); ++i) {
        float t0 = 10, t1 = INFINITY;
        for (int k = 0; k < 3; ++k) {
          const float dir = f[k] + r[k] * nx + u[k] * ny, inv = 1 / (std::fabs(dir) < 1e-9f ? 1e-9f : dir);
          float a = (boxes[i].c[k] - boxes[i].e[k] - o[k]) * inv, b = (boxes[i].c[k] + boxes[i].e[k] - o[k]) * inv;
          if (a > b) std::swap(a, b);
          t0 = std::max(t0, a); t1 = std::min(t1, b);
        }
        if (t0 <= t1 && t0 < best) { best = t0; owner[y * W + x] = i; }
      }
      if (best < INFINITY) depth[y * W + x] = 10.0f / best;
    }
}

int main(int argc, char** argv) {
  const int scenes = argc > 1 ? std::atoi(argv[1]) : 60;
  int checks = 0, failures = 0;
  auto expect = [&](bool ok, const char* what) { ++checks; if (!ok && ++failures < 20) std::printf("FAIL: %s\n", what); };
  std::mt19937 rng(7);
  auto rnd = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
  constexpr int kSteps = 6;
  const float shift[kSteps] = {0, 1, 40, 0, 0, 150}, turned[kSteps] = {0, 0.001f, 0.02f, 0.15f, 0.5f, 0.1f};
  long moving_hidden[kSteps] = {}, late[kSteps] = {}, late_pixels[kSteps] = {}, old_hidden[kSteps] = {}, old_late[kSteps] = {}, no_pixel[kSteps] = {};
  Shifter shifter;
  long hidden_total = 0, truly_hidden = 0, objects = 0;
  for (int scene = 0; scene < scenes; ++scene) {
    const float o[3] = {rnd(-9000, 9000), rnd(-9000, 9000), rnd(200, 900)};
    const float yaw = rnd(0, 6.28f), pitch = rnd(-0.4f, 0.4f);
    const bool reversed = scene & 1;
    const Matrix m = Camera(o, yaw, pitch, reversed);
    expect(IsWorldToClip(m, o), "camera matrix is recognised");
    Matrix untranslated = m;
    for (int j = 0; j < 4; ++j) untranslated.m[3][j] = 0;
    expect(!IsWorldToClip(untranslated, o), "matrix without the position is refused");
    const DepthLine line = MakeDepthLine(m, o);
    expect(std::fabs(line.a) < 1e-3f && std::fabs(line.b - 10.0f) < 0.02f, "depth line");
    std::vector<Box> boxes;
    for (int i = 0; i < 60; ++i) {
      const float d = rnd(150, 6000), a = yaw + rnd(-0.8f, 0.8f);
      Box b;
      b.c[0] = o[0] + std::cos(a) * d; b.c[1] = o[1] + std::sin(a) * d; b.c[2] = o[2] + rnd(-600, 600);
      const bool wall = i % 6 == 0;
      for (float& e : b.e) e = wall ? rnd(100, 900) : rnd(5, 120);
      bool inside = scene % 4 != 3;  // in every fourth scene the camera may be inside a wall
      for (int k = 0; k < 3; ++k) inside = inside && std::fabs(b.c[k] - o[k]) < b.e[k] + 60;
      if (inside) { --i; continue; }
      boxes.push_back(b);
    }
    std::vector<float> depth; std::vector<int> owner;
    Draw(m, o, boxes, depth, owner);
    const int tx = W / 8, ty = H / 8;
    std::vector<float> tiles(tx * ty, 9.0f);
    for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) tiles[y / 8 * tx + x / 8] = std::min(tiles[y / 8 * tx + x / 8], depth[y * W + x]);
    const DepthTiles picture{tiles.data(), tx, ty, float(W), float(H)};
    std::vector<int> pixels(boxes.size());
    for (int i : owner) if (i >= 0) ++pixels[i];
    for (size_t i = 0; i < boxes.size(); ++i) {
      const bool hidden = Hidden(m, line, picture, boxes[i].c, boxes[i].e);
      expect(!(hidden && pixels[i]), "an object in sight is never hidden");
      hidden_total += hidden; truly_hidden += pixels[i] == 0; ++objects;
    }
    const std::vector<float> real = tiles;
    std::fill(tiles.begin(), tiles.end(), 0.0f);
    expect(!Hidden(m, line, picture, boxes[1].c, boxes[1].e), "empty sky hides nothing");
    expect(!Hidden(m, line, DepthTiles{}, boxes[1].c, boxes[1].e), "no picture hides nothing");
    std::fill(tiles.begin(), tiles.end(), 0.9f);
    const float nan3[3] = {NAN, 0, 0};
    expect(!Hidden(m, line, picture, nan3, boxes[1].e) && !Hidden(m, line, picture, boxes[1].c, nan3), "not a number is in sight");
    expect(!Hidden(m, line, picture, o, boxes[1].e), "around the camera is in sight");
    // The camera has moved on since: what is in sight now must not be hidden by the shifted picture.
    for (int step = 0; step < kSteps; ++step) {
      const float a = rnd(0, 6.28f), turn = rnd(0, 1) < 0.5f ? -turned[step] : turned[step];
      float now[3] = {o[0] + std::cos(a) * shift[step], o[1] + std::sin(a) * shift[step], o[2]};
      if (step == 3 || step == 4) {  // around the character, 250 units in front of the camera
        now[0] = o[0] + 250 * (std::cos(yaw) - std::cos(yaw + turn)); now[1] = o[1] + 250 * (std::sin(yaw) - std::sin(yaw + turn));
      }
      const Matrix later = Camera(now, yaw + turn, pitch, reversed);
      std::vector<float> depth2; std::vector<int> owner2;
      Draw(later, now, boxes, depth2, owner2);
      std::vector<int> pixels2(boxes.size());
      for (int i : owner2) if (i >= 0) ++pixels2[i];
      const DepthLine line2 = MakeDepthLine(later, now);
      const DepthTiles shifted = shifter.Shift(DepthTiles{real.data(), tx, ty, float(W), float(H)}, m, o, line, later, line2);
      const DepthTiles unshifted{real.data(), tx, ty, float(W), float(H)};
      for (size_t i = 0; i < boxes.size(); ++i) {
        const bool hidden = Hidden(later, line2, shifted, boxes[i].c, boxes[i].e);
        const bool before = Hidden(m, line, unshifted, boxes[i].c, boxes[i].e);  // test app 3, without its margin
        moving_hidden[step] += hidden; old_hidden[step] += before; no_pixel[step] += pixels2[i] == 0;
        if (hidden && pixels2[i]) { ++late[step]; late_pixels[step] += pixels2[i]; }
        old_late[step] += before && pixels2[i];
      }
      if (step == 0) expect(late[0] == 0, "standing still nothing is late");
    }
  }
  Motion motion;
  float p[3] = {0, 0, 0};
  expect(motion.Allowance(0x1000, p, 1, 5) < 0, "a new object is in sight");
  expect(motion.Allowance(0x1000, p, 2, 5) == 0, "one that stands still needs no room");
  p[0] = 10;
  expect(std::fabs(motion.Allowance(0x1000, p, 3, 5) - 50) < 0.01f, "one that moves gets room for five views");
  expect(motion.Allowance(0x1000, p, 4, 5) > 30, "and keeps some when it stops");
  for (uint32_t v = 5; v < 40; ++v) motion.Allowance(0x1000, p, v, 5);
  expect(motion.Allowance(0x1000, p, 40, 5) == 0, "but not for ever");
  expect(motion.Allowance(0x1000, p, 60, 5) < 0, "after a pause it is new again");
  expect(hidden_total > 3 * scenes, "finds hidden objects at all");
  std::printf("%d checks, %d failed; %ld objects, %ld without a pixel, %ld called hidden\n", checks, failures, objects, truly_hidden, hidden_total);
  const char* names[kSteps] = {"still", "swaying", "walking", "turning by a door", "spinning by a door", "running fast"};
  for (int i = 0; i < kSteps; ++i)
    std::printf("%-18s without a pixel %ld | shifted: hidden %ld, wrongly %ld (%ld pixels of %d) | old way: hidden %ld, wrongly %ld\n", names[i],
                no_pixel[i], moving_hidden[i], late[i], late_pixels[i], scenes * W * H, old_hidden[i], old_late[i]);
  return failures != 0;
}
