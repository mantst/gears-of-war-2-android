// Is an object's box behind everything in the shrunken depth picture? Without the SDK so that it can be tested on a PC.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace rex::glue::hidden_objects {

// Number of the view whose objects were chosen last, for the draws that follow on the same thread (0 = unknown). They
// carry it to the graphics side, which then knows whose depth picture it has.
inline uint32_t g_drawn_view = 0;
inline bool g_view_was_drawn = true;
// Whether the graphics library works out the ambient occlusion (gow2_ambient_occlusion.cpp). It needs the cameras too.
bool HostAmbientOcclusion();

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
  // Right, up and forward at right angles, as Shifter expects.
  auto across = [&](int a, int b) {
    return std::fabs(m.m[0][a] * m.m[0][b] + m.m[1][a] * m.m[1][b] + m.m[2][a] * m.m[2][b]) < 0.02f;
  };
  return across(0, 1) && across(0, 3) && across(1, 3) &&
         std::fabs(length(3) - 1.0f) < 0.002f && length(0) > 0.2f && length(0) < 20.0f && length(1) > 0.2f &&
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

// Takes moving things out of a depth picture as far as they may have moved on since. What was behind the edge of a
// walking person may be in sight by now; what is behind their middle is not, and a wall that stays hides all the time.
class Loosener {
 public:
  // Copies the picture and prepares the farthest depth around each tile, for some reaches in all directions.
  void Start(const float* farthest, int tiles_x, int tiles_y) {
    tiles_x_ = tiles_x, tiles_y_ = tiles_y;
    result_.assign(farthest, farthest + size_t(tiles_x) * tiles_y);
    around_[0] = result_;
    prepared_ = 0;
  }
  // centre and extent of the box in the world, m and line of the picture's camera, moved: how far parts of the object
  // may have gone since the picture.
  void Loosen(const Matrix& m, const DepthLine& line, float width, float height, const float centre[3],
              const float extent[3], float moved) {
    if (!(moved > 0.0f) || !(line.b > 0.0f)) return;
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, nearest = INFINITY, away = -INFINITY;
    bool around = false;
    for (int corner = 0; corner < 8; ++corner) {
      float p[3];
      for (int i = 0; i < 3; ++i) p[i] = centre[i] + (corner >> i & 1 ? 1.0f : -1.0f) * (extent[i] * 1.05f + 4.0f);
      float clip[4];
      for (int j : {0, 1, 3}) clip[j] = p[0] * m.m[0][j] + p[1] * m.m[1][j] + p[2] * m.m[2][j] + m.m[3][j];
      nearest = std::min(nearest, clip[3]);
      away = std::max(away, clip[3]);
      if (!(clip[3] > 1.0f)) {
        around = true;
        continue;
      }
      const float x = (clip[0] / clip[3] * 0.5f + 0.5f) * width, y = (0.5f - clip[1] / clip[3] * 0.5f) * height;
      x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    }
    if (!(away > 1.0f)) return;  // behind the camera
    if (around) x0 = y0 = 0.0f, x1 = width, y1 = height;
    if (!(x1 >= 0.0f && y1 >= 0.0f && x0 <= width && y0 <= height)) return;
    const int l = std::max(0, int(std::floor(x0 / kTile))), t = std::max(0, int(std::floor(y0 / kTile)));
    const int r = std::min(tiles_x_ - 1, int(std::floor(std::min(x1, width) / kTile)));
    const int b = std::min(tiles_y_ - 1, int(std::floor(std::min(y1, height) / kTile)));
    // Only what lies as deep as the box: a wall in front of it or behind it stays. Nearer is a larger depth.
    const float deepest = line.a + line.b / (away * 1.01f + 5.0f);
    const float highest = nearest > 10.0f ? line.a + line.b / (nearest * 0.99f - 5.0f) : INFINITY;
    float across = 0.0f, up = 0.0f;
    for (int i = 0; i < 3; ++i) across += m.m[i][0] * m.m[i][0], up += m.m[i][1] * m.m[i][1];
    // At distance 1. Coming nearer also moves things outwards, the more the farther they are from the middle.
    const float sideways = moved * std::max(std::sqrt(across) * width, std::sqrt(up) * height) * 0.5f;
    const float outwards = moved * width * 0.5f;
    for (int y = t; y <= b; ++y) {
      for (int x = l; x <= r; ++x) {
        const size_t i = size_t(y) * tiles_x_ + x;
        const float depth = around_[0][i];
        if (!(depth >= deepest && depth <= highest)) continue;
        const float inverse = (depth - line.a) / line.b;  // 1 / distance
        if (!(inverse > 0.0f)) continue;
        const float off = std::fabs((float(x) + 0.5f) * kTile / (width * 0.5f) - 1.0f);
        const float reach = (sideways + outwards * off) * inverse / kTile;  // in tiles
        int level = 1;
        while (level < kLevels && reach > float(kReach[level])) ++level;
        if (level == kLevels) level = 0;
        if (level > prepared_) Prepare(level);
        float left = 0.0f;
        if (level) {
          left = around_[level][i] - line.a;
          // It may also have gone farther away.
          left = left > line.b * 1e-5f ? line.a + line.b / (line.b / left + moved) : 0.0f;
        }
        result_[i] = std::min(result_[i], left);
      }
    }
  }
  const float* Result() const { return result_.data(); }

 private:
  static constexpr int kLevels = 8;
  static constexpr int kReach[kLevels] = {0, 1, 2, 3, 4, 6, 8, 12};
  void Prepare(int wanted) {
    for (int level = prepared_ + 1; level <= wanted; ++level) {
      // The squares of the reach before, side by side, cover the larger one.
      const int step = kReach[level] - kReach[level - 1];
      const std::vector<float>& from = around_[level - 1];
      std::vector<float>& to = around_[level];
      to.resize(from.size());
      for (int y = 0; y < tiles_y_; ++y) {
        const float* rows[3] = {&from[size_t(std::max(y - step, 0)) * tiles_x_], &from[size_t(y) * tiles_x_],
                                &from[size_t(std::min(y + step, tiles_y_ - 1)) * tiles_x_]};
        for (int x = 0; x < tiles_x_; ++x) {
          const int before = std::max(x - step, 0), after = std::min(x + step, tiles_x_ - 1);
          float least = INFINITY;
          for (const float* row : rows) least = std::min(least, std::min(row[before], std::min(row[x], row[after])));
          to[size_t(y) * tiles_x_ + x] = least;
        }
      }
    }
    prepared_ = wanted;
  }
  int tiles_x_ = 0, tiles_y_ = 0;
  int prepared_ = 0;
  std::vector<float> result_, around_[kLevels];
};

// Where the moving objects were in each of the latest views.
class Movers {
 public:
  static constexpr uint32_t kViews = 16;
  struct Box {
    float centre[3], extent[3];
    float step;  // of the centre, per view
    // How far parts of it may go in so many views. Arms and legs are faster than the middle.
    float Moved(float views) const {
      const float size = std::max(extent[0], std::max(extent[1], extent[2]));
      return (step * 1.5f + (size < 300.0f ? 5.0f : 0.0f)) * views;
    }
  };
  // The sky and the like: their boxes hold the whole level, and they hide nothing.
  static constexpr float kLargest = 6000.0f;
  void Add(uint32_t view, const float centre[3], const float extent[3], float step) {
    if (!(std::max(extent[0], std::max(extent[1], extent[2])) < kLargest)) return;
    View& v = views_[view % kViews];
    if (v.view != view) v.view = view, v.full = false, v.boxes.clear();
    if (v.boxes.size() >= 2048) {
      v.full = true;
      return;
    }
    Box box;
    box.step = step;
    for (int i = 0; i < 3; ++i) box.centre[i] = centre[i], box.extent[i] = extent[i];
    v.boxes.push_back(box);
  }
  // Some did not fit, so the view's picture cannot be trusted.
  bool Full(uint32_t view) const { return views_[view % kViews].view == view && views_[view % kViews].full; }
  const std::vector<Box>& At(uint32_t view) const {
    static const std::vector<Box> none;
    const View& v = views_[view % kViews];
    return v.view == view ? v.boxes : none;
  }

 private:
  struct View {
    uint32_t view = ~0u;
    bool full = false;
    std::vector<Box> boxes;
  };
  View views_[kViews];
};

// Remembers where objects were, to give moving ones a larger box: they may have come out since the picture was drawn.
class Motion {
 public:
  // The distance an object may have gone in so many views; negative for one not seen before. view counts up by one.
  // box: centre and extent. kind: a different one at the same address is another object. Notes in movers where the
  // object is and was if it moves; null for an object that hides nothing. figure: people and the like, which move
  // their limbs also when they stand, count as moving from the first view on.
  float Follow(uint32_t object, uint32_t kind, bool figure, const float box[6], uint32_t view, float views, Movers* movers) {
    Entry& entry = Find(object, kind, view);
    const bool same = entry.object == object && entry.kind == kind && view - entry.view <= 4;
    if (same && view == entry.view) return entry.step * views;
    const Entry before = entry;
    float allowance = -1.0f;
    if (same) {
      float d2 = 0, grown = 0;
      for (int i = 0; i < 3; ++i) {
        d2 += (box[i] - entry.box[i]) * (box[i] - entry.box[i]);
        grown = std::max(grown, std::fabs(box[i + 3] - entry.box[i + 3]));
      }
      // Slows down only gradually, so that a step that ends does not hide it at once.
      entry.step = std::max((std::sqrt(d2) + grown) / float(view - entry.view), entry.step * 0.7f);
      if (!(entry.step < 1e6f)) entry.step = 1e6f;
      if (entry.step < 0.01f) entry.step = 0.0f;
      allowance = entry.step * views;
    } else {
      entry.step = 0.0f;
      entry.moved = 0;
    }
    entry.object = object;
    entry.kind = kind;
    entry.view = view;
    for (int i = 0; i < 6; ++i) entry.box[i] = box[i];
    if (!movers) return allowance;
    if (figure || entry.step > 0.0f) {
      if (same && !before.moved) {
        // It has just started, so it stood there in the views before.
        for (uint32_t back = 1; back < Movers::kViews && back <= view; ++back)
          movers->Add(view - back, before.box, before.box + 3, entry.step);
      }
      entry.moved = kKeep;
    } else if (entry.moved) {
      --entry.moved;
    }
    if (entry.moved) movers->Add(view, box, box + 3, entry.step);
    return allowance;
  }

 private:
  static constexpr int kBits = 14, kWays = 4;
  static constexpr uint32_t kKeep = 30;  // views that an object still counts as moving: people stop and go
  struct Entry {
    uint32_t object = 0, kind = 0, view = 0, moved = 0;
    float box[6] = {}, step = 0;
  };
  // Its own entry, or the one of its places that was unused for the longest time.
  Entry& Find(uint32_t object, uint32_t kind, uint32_t view) {
    const uint32_t first = (object >> 4) * 2654435761u >> (32 - kBits);
    Entry* oldest = nullptr;
    for (uint32_t i = 0; i < kWays; ++i) {
      Entry& entry = entries_[(first + i) & ((1u << kBits) - 1)];
      if (entry.object == object && entry.kind == kind) return entry;
      if (!oldest || view - entry.view > view - oldest->view) oldest = &entry;
    }
    return *oldest;
  }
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

// How accurate it was: each object left out in a view is compared with the real depth picture of that same view once it
// arrives, without any shifting or room. A box may show where the thing in it does not, so the numbers are for comparing.
class Truth {
 public:
  struct Counts {
    uint32_t pictures = 0, left_out = 0;
    uint32_t maybe = 0;       // some part of the box lay in front of the picture
    uint32_t likely = 0;      // one looked past the whole box, at least through one tile
    uint32_t likely_still = 0;  // of these, while the camera stood still
    uint64_t tiles = 0;       // of the likely ones
    uint32_t longest = 0;     // pictures in a row for the same object
    struct Kind {
      uint32_t kind = 0, count = 0;
    } kinds[6];
  };
  void LeftOut(uint32_t view, uint32_t object, uint32_t kind, const float box[6]) {
    View& v = views_[view % kViews];
    if (v.view != view) v.view = view, v.objects.clear();
    Object o{object, kind, {}};
    for (int i = 0; i < 6; ++i) o.box[i] = box[i];
    v.objects.push_back(o);
  }
  // m, line and depth: camera and unchanged picture of that view.
  void Check(uint32_t view, const Matrix& m, const DepthLine& line, const DepthTiles& depth, bool camera_still) {
    View& v = views_[view % kViews];
    ++counts.pictures;
    ++picture_;
    if (v.view != view) return;
    counts.left_out += uint32_t(v.objects.size());
    for (const Object& o : v.objects) {
      uint32_t past = 0;
      if (!Seen(m, line, depth, o.box, past)) continue;
      ++counts.maybe;
      if (!past) continue;
      ++counts.likely;
      counts.likely_still += camera_still;
      counts.tiles += past;
      Run& run = runs_[(o.object >> 4) * 2654435761u >> 22];
      run.length = run.object == o.object && run.picture + 1 == picture_ ? run.length + 1 : 1;
      run.object = o.object;
      run.picture = picture_;
      counts.longest = std::max(counts.longest, run.length);
      for (Counts::Kind& kind : counts.kinds) {
        if (kind.count && kind.kind != o.kind) continue;
        kind.kind = o.kind;
        ++kind.count;
        break;
      }
    }
    v.objects.clear();
  }
  Counts counts;

 private:
  static bool Seen(const Matrix& m, const DepthLine& line, const DepthTiles& depth, const float box[6], uint32_t& past) {
    if (!depth.farthest || !(line.b > 0.0f)) return false;
    float x0 = INFINITY, y0 = INFINITY, x1 = -INFINITY, y1 = -INFINITY, nearest = INFINITY, away = 0.0f;
    for (int corner = 0; corner < 8; ++corner) {
      float clip[4];
      for (int j : {0, 1, 3}) {
        clip[j] = m.m[3][j];
        for (int i = 0; i < 3; ++i) clip[j] += (box[i] + (corner >> i & 1 ? box[i + 3] : -box[i + 3])) * m.m[i][j];
      }
      if (!(clip[3] > 10.0f)) return false;
      const float x = (clip[0] / clip[3] * 0.5f + 0.5f) * depth.width, y = (0.5f - clip[1] / clip[3] * 0.5f) * depth.height;
      x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
      nearest = std::min(nearest, clip[3]), away = std::max(away, clip[3]);
    }
    if (!(x1 > 0.0f && y1 > 0.0f && x0 < depth.width && y0 < depth.height)) return false;
    const float front = line.a + line.b / (nearest * 0.99f), back = line.a + line.b / (away * 1.02f + 10.0f);
    const int l = int(std::max(x0, 0.0f) / kTile), r = std::min(int(std::min(x1, depth.width) / kTile), depth.tiles_x - 1);
    const int t = int(std::max(y0, 0.0f) / kTile), b = std::min(int(std::min(y1, depth.height) / kTile), depth.tiles_y - 1);
    bool seen = false;
    for (int y = t; y <= b; ++y) {
      for (int x = l; x <= r; ++x) {
        const float d = depth.farthest[size_t(y) * depth.tiles_x + x];
        if (!(d < front)) continue;
        seen = true;
        // The whole tile lies in the box.
        past += d < back && float(x) * kTile >= x0 && float(x + 1) * kTile <= x1 && float(y) * kTile >= y0 &&
                float(y + 1) * kTile <= y1;
      }
    }
    return seen;
  }
  static constexpr uint32_t kViews = 16;
  struct Object {
    uint32_t object, kind;
    float box[6];
  };
  struct View {
    uint32_t view = ~0u;
    std::vector<Object> objects;
  };
  struct Run {
    uint32_t object = 0, picture = 0, length = 0;
  };
  View views_[kViews];
  std::vector<Run> runs_ = std::vector<Run>(1024);
  uint32_t picture_ = 0;
};

}  // namespace rex::glue::hidden_objects
