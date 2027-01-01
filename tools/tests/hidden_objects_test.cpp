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
  const int part = argc > 2 ? std::atoi(argv[2]) : 0;  // 1 or 2 runs one half, so that both can run at once
  int checks = 0, failures = 0;
  auto expect = [&](bool ok, const char* what) { ++checks; if (!ok && ++failures < 20) std::printf("FAIL: %s\n", what); };
  std::mt19937 rng(7);
  auto rnd = [&](float a, float b) { return std::uniform_real_distribution<float>(a, b)(rng); };
  constexpr int kSteps = 6;
  const float shift[kSteps] = {0, 1, 40, 0, 0, 150}, turned[kSteps] = {0, 0.001f, 0.02f, 0.15f, 0.5f, 0.1f};
  long moving_hidden[kSteps] = {}, late[kSteps] = {}, late_pixels[kSteps] = {}, old_hidden[kSteps] = {}, old_late[kSteps] = {}, no_pixel[kSteps] = {};
  Shifter shifter;
  long hidden_total = 0, truly_hidden = 0, objects = 0;
  for (int scene = 0; scene < (part == 2 ? 0 : scenes); ++scene) {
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
  float p[6] = {0, 0, 0, 10, 10, 10};
  auto follow = [&](uint32_t view) { return motion.Follow(0x1000, 7, false, p, view, 5, nullptr); };
  expect(follow(1) < 0, "a new object is in sight");
  expect(follow(2) == 0, "one that stands still needs no room");
  p[0] = 10;
  expect(std::fabs(follow(3) - 50) < 0.01f, "one that moves gets room for five views");
  expect(follow(4) > 30, "and keeps some when it stops");
  for (uint32_t v = 5; v < 40; ++v) follow(v);
  expect(follow(40) == 0, "but not for ever");
  expect(motion.Follow(0x1000, 8, false, p, 41, 5, nullptr) < 0, "another kind at the same address is new");
  expect(follow(60) < 0, "after a pause it is new again");
  {
    Motion many;
    int known = 0;
    for (uint32_t view = 1; view <= 2; ++view)
      for (uint32_t i = 0; i < 4000; ++i) known += many.Follow(0x42000000 + i * 0x180, 7, false, p, view, 5, nullptr) == 0;
    expect(known > 3990, "four thousand objects do not push each other out");
    Movers full;
    for (int i = 0; i < 3000; ++i) full.Add(5, p, p + 3, 1);
    expect(full.Full(5) && !full.Full(4), "a list that is too long is noticed");
  }
  // Somebody walks, stands and starts again in front of a building, and a cart starts and stops; in the order of the real
  // game: the picture is three views old and is prepared before the objects of the new view are looked at.
  struct Tally { long missing = 0, pixels = 0, left_out = 0, reported = 0, maybe = 0; } plain, now;
  long out_of_sight = 0;
  const int walks = part == 1 ? 0 : std::max(scenes / 8, 12);
  for (int scene = 0; scene < walks; ++scene) {
    const float o[3] = {rnd(-9000, 9000), rnd(-9000, 9000), 300};
    const bool reversed = scene & 1;
    const Matrix m = Camera(o, 0, 0, reversed);
    const DepthLine line = MakeDepthLine(m, o);
    const int tx = W / 8, ty = H / 8;
    std::vector<Box> boxes;
    boxes.push_back({{o[0] + rnd(120, 600), o[1] + rnd(-150, 150), o[2] - 20}, {25, 30, 90}});   // the person
    boxes.push_back({{o[0] + rnd(300, 650), o[1] + rnd(-250, 250), o[2] - 60}, {60, 40, 50}});   // the cart
    boxes.push_back({{o[0] + 700, o[1] + 350, o[2]}, {20, 250, 300}});                           // a wall that stays
    for (int i = 0; i < 60; ++i) boxes.push_back({{o[0] + rnd(800, 4000), o[1] + rnd(-900, 900), o[2] + rnd(-300, 300)}, {rnd(5, 60), rnd(5, 60), rnd(5, 60)}});
    const float speed = rnd(2, 12) * (scene & 2 ? 1 : -1), cart = rnd(2, 10) * (scene & 4 ? 1 : -1);
    constexpr uint32_t kFigure = 1, kThing = 2, kSky = 3;
    Motion walk;
    Movers movers;
    Loosener loosener;
    Truth truth_plain, truth_now;
    std::vector<std::vector<float>> pictures(16);
    std::vector<float> depth;
    std::vector<int> owner;
    float sky[6] = {o[0], o[1], o[2], 150000, 150000, 150000};
    for (uint32_t view = 1; view <= 14; ++view) {
      if (view % 7 > 2) boxes[0].c[1] += speed;
      if (view % 9 > 4) boxes[1].c[1] += cart;
      sky[0] += 3;
      Draw(m, o, boxes, depth, owner);
      std::vector<int> pixels(boxes.size());
      for (int i : owner) if (i >= 0) ++pixels[i];
      std::vector<float>& tiles = pictures[view];
      tiles.assign(tx * ty, 9.0f);
      for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) tiles[y / 8 * tx + x / 8] = std::min(tiles[y / 8 * tx + x / 8], depth[y * W + x]);
      const bool usable = view > 3;
      const uint32_t then = view - 3;
      if (usable) {
        loosener.Start(pictures[then].data(), tx, ty);
        for (const Movers::Box& box : movers.At(then)) loosener.Loosen(m, line, W, H, box.centre, box.extent, box.Moved(4));
      }
      std::vector<Box> drawn_plain, drawn_now;
      walk.Follow(0x90000, kSky, false, sky, view, 5, &movers);
      for (uint32_t i = 0; i < boxes.size(); ++i) {
        float box[6];
        for (int k = 0; k < 3; ++k) box[k] = boxes[i].c[k], box[k + 3] = boxes[i].e[k];
        const float room = walk.Follow(0x1000 + i * 0x100, i ? kThing : kFigure, i == 0, box, view, 5, &movers);
        if (!usable || room < 0) continue;
        out_of_sight += pixels[i] == 0;
        const auto count = [&](const float* picture, Tally& tally, Truth& truth, std::vector<Box>& drawn) {
          if (!Hidden(m, line, DepthTiles{picture, tx, ty, float(W), float(H)}, box, box + 3, room)) {
            drawn.push_back(boxes[i]);
            return;
          }
          ++tally.left_out;
          tally.missing += pixels[i] != 0;
          tally.pixels += pixels[i];
          truth.LeftOut(view, 0x1000 + i * 0x100, kThing, box);
        };
        count(pictures[then].data(), plain, truth_plain, drawn_plain);
        count(loosener.Result(), now, truth_now, drawn_now);
      }
      if (!usable) continue;
      // The game's own picture of this view has only what was drawn.
      const auto check = [&](const std::vector<Box>& drawn, Truth& truth) {
        std::vector<float> left(tx * ty, 9.0f);
        Draw(m, o, drawn, depth, owner);
        for (int y = 0; y < H; ++y) for (int x = 0; x < W; ++x) left[y / 8 * tx + x / 8] = std::min(left[y / 8 * tx + x / 8], depth[y * W + x]);
        truth.Check(view, m, line, DepthTiles{left.data(), tx, ty, float(W), float(H)}, true);
      };
      check(drawn_plain, truth_plain);
      check(drawn_now, truth_now);
    }
    expect(movers.At(12).size() <= 2, "only the person and the cart move");
    plain.reported += truth_plain.counts.likely, plain.maybe += truth_plain.counts.maybe;
    now.reported += truth_now.counts.likely, now.maybe += truth_now.counts.maybe;
  }
  if (part != 1) {
  expect(plain.missing > 0 && plain.reported > 0, "without the rule there is a trail, and the counter reports it");
  expect(now.missing * 50 <= plain.missing, "nearly nothing is missing behind moving things");
  expect(now.left_out * 10 > plain.left_out * 5, "most of what is hidden is still left out");
  const char* rule[2] = {"old rule", "new rule"};
  const Tally* tallies[2] = {&plain, &now};
  for (int i = 0; i < 2; ++i)
    std::printf("moving things, %d scenes of 11 views, %s: left out %ld of %ld out of sight, wrongly %ld (%ld pixels), counter says %ld likely, %ld maybe\n", walks, rule[i],
                tallies[i]->left_out, out_of_sight, tallies[i]->missing, tallies[i]->pixels, tallies[i]->reported, tallies[i]->maybe);
  }
  if (part != 2) expect(hidden_total > 3 * scenes, "finds hidden objects at all");
  std::printf("%d checks, %d failed; %ld objects, %ld without a pixel, %ld called hidden\n", checks, failures, objects, truly_hidden, hidden_total);
  const char* names[kSteps] = {"still", "swaying", "walking", "turning by a door", "spinning by a door", "running fast"};
  for (int i = 0; i < kSteps; ++i)
    std::printf("%-18s without a pixel %ld | shifted: hidden %ld, wrongly %ld (%ld pixels of %d) | old way: hidden %ld, wrongly %ld\n", names[i],
                no_pixel[i], moving_hidden[i], late[i], late_pixels[i], scenes * W * H, old_hidden[i], old_late[i]);
  return failures != 0;
}
