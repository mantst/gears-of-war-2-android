// Is an object's box behind everything in the shrunken depth picture? Without the SDK so that it can be tested on a PC.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rex::glue::hidden_objects {

// Row vectors: clip = (x, y, z, 1) * m. w is the distance along the view direction.
struct Matrix {
  float m[4][4];
};
struct DepthTiles {
  const float* farthest = nullptr;  // reversed: 0 is infinitely far
  int tiles_x = 0, tiles_y = 0;
  float width = 0, height = 0;  // of the view, in pixels
};
constexpr float kTile = 8.0f;

// Whether m is the world to clip matrix of a perspective camera at origin.
inline bool IsWorldToClip(const Matrix& m, const float origin[3]) {
  auto at = [&](int column) {
    return origin[0] * m.m[0][column] + origin[1] * m.m[1][column] + origin[2] * m.m[2][column] + m.m[3][column];
  };
  auto length = [&](int column) {
    return std::sqrt(m.m[0][column] * m.m[0][column] + m.m[1][column] * m.m[1][column] + m.m[2][column] * m.m[2][column]);
  };
  const float reach = 1.0f + 1e-4f * (std::fabs(origin[0]) + std::fabs(origin[1]) + std::fabs(origin[2]));
  return std::fabs(length(3) - 1.0f) < 0.002f && length(0) > 0.2f && length(0) < 20.0f && length(1) > 0.2f &&
         length(1) < 20.0f && std::fabs(at(0)) < reach && std::fabs(at(1)) < reach && std::fabs(at(3)) < reach &&
         // Rules out the camera at the world's origin with a matrix that has no translation.
         std::fabs(origin[0]) + std::fabs(origin[1]) + std::fabs(origin[2]) > 100.0f;
}

// Reversed depth as a function of w: a + b / w.
struct DepthLine {
  float a = 0, b = 0;
};
inline DepthLine MakeDepthLine(const Matrix& m, const float origin[3]) {
  DepthLine line;
  line.a = m.m[0][2] * m.m[0][3] + m.m[1][2] * m.m[1][3] + m.m[2][2] * m.m[2][3];
  line.b = origin[0] * m.m[0][2] + origin[1] * m.m[1][2] + origin[2] * m.m[2][2] + m.m[3][2];
  if (line.a > 0.5f) line = {1.0f - line.a, -line.b};  // 0 near, 1 far: the game turns it round
  return line;
}

// Shifts a depth picture to another camera. Places the old camera did not see, for example behind a wall's edge or
// beyond the picture's edge, become infinitely far, so that nothing there counts as hidden.
class Shifter {
 public:
  // old_line and new_line: MakeDepthLine of the two cameras. Returns the picture for the new camera.
  DepthTiles Shift(const DepthTiles& old, const Matrix& then, const float then_origin[3], const DepthLine& old_line,
                   const Matrix& now, const DepthLine& new_line) {
    const int sx = old.tiles_x * 2, sy = old.tiles_y * 2;  // two samples per tile and direction
    samples_.assign(size_t(sx) * sy, 0.0f);
    tiles_.assign(size_t(old.tiles_x) * old.tiles_y, 0.0f);
    DepthTiles result = old;
    result.farthest = tiles_.data();
    if (!old.farthest || !(old_line.b > 0.0f) || !(new_line.b > 0.0f)) return result;
    // The world direction of a pixel, with length 1 along the view: forward + right * nx + up * ny.
    float right[3], up[3], forward[3];
    float rr = 0, uu = 0;
    for (int i = 0; i < 3; ++i) rr += then.m[i][0] * then.m[i][0], uu += then.m[i][1] * then.m[i][1];
    for (int i = 0; i < 3; ++i) right[i] = then.m[i][0] / rr, up[i] = then.m[i][1] / uu, forward[i] = then.m[i][3];
    // The new camera's x, y and w of old origin + distance * direction are linear in all three.
    float at[3], along[3], per_x[3], per_y[3];
    const int column[3] = {0, 1, 3};
    for (int j = 0; j < 3; ++j) {
      auto dot = [&](const float v[3]) { return v[0] * now.m[0][column[j]] + v[1] * now.m[1][column[j]] + v[2] * now.m[2][column[j]]; };
      at[j] = dot(then_origin) + now.m[3][column[j]];
      along[j] = dot(forward), per_x[j] = dot(right), per_y[j] = dot(up);
    }
    const float half_w = old.width * 0.5f, half_h = old.height * 0.5f;
    for (int ty = 0; ty < old.tiles_y; ++ty) {
      const float ny[2] = {1.0f - float(ty) * kTile / half_h, 1.0f - float(ty + 1) * kTile / half_h};
      const float* row = old.farthest + size_t(ty) * old.tiles_x;
      for (int tx = 0; tx < old.tiles_x; ++tx) {
        const float d = row[tx] - old_line.a;
        if (!(d > old_line.b * 1e-5f)) continue;  // sky
        const float w = old_line.b / d;
        const float nx[2] = {float(tx) * kTile / half_w - 1.0f, float(tx + 1) * kTile / half_w - 1.0f};
        float x[4], y[4], farthest = 0.0f, nearest = INFINITY;
        for (int c = 0; c < 4; ++c) {
          float p[3];
          for (int j = 0; j < 3; ++j) p[j] = at[j] + w * (along[j] + per_x[j] * nx[c & 1] + per_y[j] * ny[c >> 1]);
          nearest = std::min(nearest, p[2]);
          farthest = std::max(farthest, p[2]);
          const float inverse = 1.0f / p[2];
          x[c] = (p[0] * inverse * 0.5f + 0.5f) * old.width;
          y[c] = (0.5f - p[1] * inverse * 0.5f) * old.height;
        }
        if (!(nearest > 1.0f)) continue;
        // The part that is surely covered, and a pixel more so that neighbours close up.
        const float x0 = std::max(x[0], x[2]) - 1.0f, x1 = std::min(x[1], x[3]) + 1.0f;
        const float y0 = std::max(y[0], y[1]) - 1.0f, y1 = std::min(y[2], y[3]) + 1.0f;
        if (!(x1 > 0.0f && y1 > 0.0f && x0 < old.width && y0 < old.height)) continue;
        const int l = std::max(0, int(std::ceil(x0 / 4.0f - 0.5f))), r = std::min(sx - 1, int(std::floor(x1 / 4.0f - 0.5f)));
        const int t = std::max(0, int(std::ceil(y0 / 4.0f - 0.5f))), b = std::min(sy - 1, int(std::floor(y1 / 4.0f - 0.5f)));
        const float depth = new_line.a + new_line.b / farthest;
        for (int v = t; v <= b; ++v) {
          float* sample = samples_.data() + size_t(v) * sx;
          for (int u = l; u <= r; ++u) sample[u] = std::max(sample[u], depth);
        }
      }
    }
    for (int ty = 0; ty < old.tiles_y; ++ty) {
      const float* upper = samples_.data() + size_t(ty) * 2 * sx;
      const float* lower = upper + sx;
      for (int tx = 0; tx < old.tiles_x; ++tx, upper += 2, lower += 2) {
        tiles_[size_t(ty) * old.tiles_x + tx] = std::min(std::min(upper[0], upper[1]), std::min(lower[0], lower[1]));
      }
    }
    return result;
  }

 private:
  std::vector<float> samples_, tiles_;
};

// Compares a shifted picture with the real one of the same camera. A tile is wrong when the shifted one claims
// something clearly nearer than what is really there; it could hide what is in sight.
struct Agreement {
  uint64_t known = 0, wrong = 0;
  void Add(const DepthTiles& shifted, const float* real, const DepthLine& line) {
    for (int i = 0; i < shifted.tiles_x * shifted.tiles_y; ++i) {
      const float a = shifted.farthest[i] - line.a, b = real[i] - line.a;
      if (!(shifted.farthest[i] > 0.0f)) continue;
      ++known;
      wrong += a > b * 1.05f && a - b > line.b * 1e-4f;
    }
  }
};

// Remembers where objects were, to give moving ones a larger box: they may have come out since the picture was drawn.
class Motion {
 public:
  // The distance an object may have gone in so many views; negative for one not seen before. view counts up by one.
  float Allowance(uint32_t object, const float centre[3], uint32_t view, float views) {
    Entry& entry = entries_[(object >> 4) * 2654435761u >> (32 - kBits)];
    float allowance = -1.0f;
    if (entry.object == object && view - entry.view <= 4) {
      if (view == entry.view) return entry.step * views;
      float d2 = 0;
      for (int i = 0; i < 3; ++i) d2 += (centre[i] - entry.centre[i]) * (centre[i] - entry.centre[i]);
      // Slows down only gradually, so that a step that ends does not hide it at once.
      entry.step = std::max(std::sqrt(d2) / float(view - entry.view), entry.step * 0.7f);
      if (!(entry.step < 1e6f)) entry.step = 1e6f;
      if (entry.step < 0.01f) entry.step = 0.0f;
      allowance = entry.step * views;
    } else {
      entry.step = 0.0f;
    }
    entry.object = object;
    entry.view = view;
    for (int i = 0; i < 3; ++i) entry.centre[i] = centre[i];
    return allowance;
  }

 private:
  static constexpr int kBits = 14;
  struct Entry {
    uint32_t object = 0, view = 0;
    float centre[3] = {}, step = 0;
  };
  std::vector<Entry> entries_ = std::vector<Entry>(size_t(1) << kBits);
};

// centre and extent of the box in the world, m the camera of the depth picture, more: added to every side.
// Anything doubtful is visible.
inline bool Hidden(const Matrix& m, const DepthLine& line, const DepthTiles& depth, const float centre[3],
                   const float extent[3], float more = 0.0f) {
  if (!depth.farthest || !(line.b > 0.0f)) return false;
  float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, nearest = INFINITY;
  for (int corner = 0; corner < 8; ++corner) {
    float p[3];
    for (int i = 0; i < 3; ++i) p[i] = centre[i] + (corner >> i & 1 ? 1.0f : -1.0f) * (extent[i] * 1.05f + 4.0f + more);
    float clip[4];
    for (int j : {0, 1, 3}) clip[j] = p[0] * m.m[0][j] + p[1] * m.m[1][j] + p[2] * m.m[2][j] + m.m[3][j];
    if (!(clip[3] > 20.0f)) return false;
    const float x = (clip[0] / clip[3] * 0.5f + 0.5f) * depth.width;
    const float y = (0.5f - clip[1] / clip[3] * 0.5f) * depth.height;
    x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    nearest = std::min(nearest, clip[3]);
  }
  if (!(x1 >= x0) || !(y1 >= y0)) return false;
  // One tile more on each side.
  const int left = int(std::floor(std::clamp(x0 / kTile, -1.0f, 1e5f))) - 1;
  const int top = int(std::floor(std::clamp(y0 / kTile, -1.0f, 1e5f))) - 1;
  const int right = int(std::floor(std::clamp(x1 / kTile, -1.0f, 1e5f))) + 1;
  const int bottom = int(std::floor(std::clamp(y1 / kTile, -1.0f, 1e5f))) + 1;
  // The picture may end a little above the view's lower edge.
  if (bottom >= depth.tiles_y && float(depth.tiles_y) * kTile < depth.height && y0 < depth.height) return false;
  const int l = std::max(left, 0), t = std::max(top, 0);
  const int r = std::min(right, depth.tiles_x - 1), b = std::min(bottom, depth.tiles_y - 1);
  if (l > r || t > b) return false;
  const float needed = line.a + line.b / ((nearest - 5.0f) / 1.01f);
  for (int y = t; y <= b; ++y) {
    const float* row = depth.farthest + size_t(y) * depth.tiles_x;
    for (int x = l; x <= r; ++x) {
      if (!(row[x] > needed)) return false;
    }
  }
  return true;
}

}  // namespace rex::glue::hidden_objects
