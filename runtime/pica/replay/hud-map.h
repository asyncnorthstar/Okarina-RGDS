// Redraw the small field map from the player's decoded texture. Keep the
// guest's coordinate system so that its independently drawn markers align.
#pragma once

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <vector>

namespace hud_map {
namespace detail {

constexpr int kSource = 128, kScale = 4, kSide = kSource * kScale;
constexpr int kPitch = kSource + 2;  // Empty neighbours around the input.
constexpr int kCells = kPitch * kPitch;

struct Point {
  float x, y;
  Point operator+(Point b) const { return {x + b.x, y + b.y}; }
  Point operator-(Point b) const { return {x - b.x, y - b.y}; }
  Point operator*(float s) const { return {x * s, y * s}; }
  float dot(Point b) const { return x * b.x + y * b.y; }
};

enum Layer : uint8_t { Empty, Shadow, Land, Water, Road, Outline };

// The Hyrule Field recording at frame 7413 has one nonzero opacity.
// ETC1 compression spreads each ink across a range of RGB values. The
// cutoffs separate the clusters in that recording. Get the actual colours
// from the image to remove the block boundaries within a flat fill.
inline Layer layer(const uint8_t* p) {
  if (p[1] < 56 && p[0] < 32) return Shadow;
  if (p[0] >= 140) return Outline;
  if (p[1] >= 178) return Road;
  if (p[1] < 106 && p[0] < 20) return Water;
  return Land;
}

struct Paint {
  int rgb[3] = {};
  std::vector<uint16_t> cells;
  void add(int i, const uint8_t* p) {
    cells.push_back(uint16_t(i));
    for (int c = 0; c < 3; ++c) rgb[c] += p[c];
  }
};

// Smooth along the path. Averaging across the picture would also blend
// nearby parallel strokes. Keep endpoints and junctions in place.
inline void smooth(std::vector<Point>& path, bool closed, int passes) {
  const int n = int(path.size());
  if (n < 3) return;
  std::vector<Point> next = path;
  std::vector<uint8_t> corner(n);
  if (!closed) {
    // Reduce rounding where the straight sides of a gate meet.
    for (int i = 2; i < n - 2; ++i) {
      Point a = path[i - 2] - path[i], b = path[i + 2] - path[i];
      corner[i] = a.dot(a) == 4 && b.dot(b) == 4 && a.dot(b) == 0;
    }
  }
  for (int pass = 0; pass < passes; ++pass) {
    for (int i = closed ? 0 : 1; i < (closed ? n : n - 1); ++i) {
      Point mean = (path[i ? i - 1 : n - 1] + path[i] * 2 + path[i + 1 == n ? 0 : i + 1]) * .25f;
      next[i] = corner[i] ? path[i] * .875f + mean * .125f : mean;
    }
    path.swap(next);
  }
}

// Fills store signed changes in area coverage. Strokes store the maximum
// coverage of overlapping segments. Reuse the same storage for each layer.
class Coverage {
  static constexpr int kSamples = 8, kUnit = 256, kFull = kSamples * kUnit;
  struct Span { int first = kSide, last = 0; };
  Span spans_[kSide];
  int top_ = 0;
  std::vector<int16_t> values_;

 public:
  void prepare(int first, int last) {
    // Reserve just the occupied rows plus a source texel for rounded caps.
    top_ = std::max(0, (first - 1) * kScale);
    const int bottom = std::min(kSide, (last + 2) * kScale);
    values_.resize((bottom - top_) * kSide);
  }

  void edge(Point a, Point b) {
    // Clockwise edges enter the fill on the left. Crossings in holes have
    // the opposite sign. Split the change across adjacent pixels by area.
    const int sign = a.y > b.y ? 1 : -1;
    if (sign > 0) std::swap(a, b);
    const int begin = int(std::ceil(a.y * kSamples - .5f));
    const int end = int(std::ceil(b.y * kSamples - .5f));
    if (begin == end) return;
    const float step = (b.x - a.x) / ((b.y - a.y) * kSamples);
    for (int j = begin; j < end; ++j) {
      const int y = j / kSamples;
      const float x = a.x + (j + .5f - a.y * kSamples) * step;
      const int fixed = std::clamp(int(x * kUnit + .5f), 0, kSide * kUnit);
      const int col = fixed / kUnit, frac = fixed % kUnit;
      Span& span = spans_[y];
      span.first = std::min(span.first, col);
      span.last = std::max(span.last, std::min(col + 2, kSide));
      const int i = (y - top_) * kSide + col;
      if (col < kSide) values_[i] += sign * (kUnit - frac);
      if (col + 1 < kSide) values_[i + 1] += sign * frac;
    }
  }

  void stroke(Point a, Point b, float radius) {
    const float outer = radius + .5f, inner = radius - .5f;
    const int left = std::max(0, int(std::min(a.x, b.x) - outer));
    const int right = std::min(kSide, int(std::max(a.x, b.x) + outer + 1));
    const int top = std::max(0, int(std::min(a.y, b.y) - outer));
    const int bottom = std::min(kSide, int(std::max(a.y, b.y) + outer + 1));
    const Point d = b - a;
    const float inverse = d.dot(d) ? 1.f / d.dot(d) : 0;
    for (int y = top; y < bottom; ++y) {
      spans_[y].first = std::min(spans_[y].first, left);
      spans_[y].last = std::max(spans_[y].last, right);
      for (int x = left; x < right; ++x) {
        int16_t& v = values_[(y - top_) * kSide + x];
        if (v == kFull) continue;
        const Point q = Point{x + .5f, y + .5f} - a;
        const Point e = q - d * std::clamp(q.dot(d) * inverse, 0.f, 1.f);
        const float sq = e.dot(e);
        if (sq <= inner * inner) v = kFull;
        else if (sq < outer * outer)
          v = std::max(v, int16_t((outer - std::sqrt(sq)) * kFull + .5f));
      }
    }
  }

  void paint(uint8_t* dst, Layer layer, const Paint& ink, int alpha) {
    uint8_t rgb[3] = {};
    const int count = int(ink.cells.size());
    if (count)
      for (int k = 0; k < 3; ++k) rgb[k] = (ink.rgb[k] + count / 2) / count;
    for (int y = 0; y < kSide; ++y) {
      Span& span = spans_[y];
      int sum = 0;
      for (int x = span.first; x < span.last; ++x) {
        int16_t& v = values_[(y - top_) * kSide + x];
        sum = layer < Road ? sum + v : v;
        v = 0;
        if (sum <= 0) continue;
        auto* p = dst + 4 * (y * kSide + x);
        const int area = std::min(sum, kFull);
        if (layer == Shadow) p[3] = (alpha * area + kFull / 2) / kFull;
        if (area == kFull || layer == Shadow) {
          memcpy(p, rgb, 3);
        } else {
          for (int k = 0; k < 3; ++k)
            p[k] = (p[k] * (kFull - area) + rgb[k] * area + kFull / 2) / kFull;
        }
      }
      span = {};
    }
  }
};

class Map {
  std::vector<Layer> kind_ = std::vector<Layer>(kCells);
  std::vector<uint8_t> links_ = std::vector<uint8_t>(kCells);
  Paint paint_[Outline + 1];
  std::vector<Point> path_;
  Coverage coverage_;

  // Follow the exposed cell edges around each filled region. At a shared
  // corner prefer the right turn, keeping the two contours separate.
  void fill(Layer layer) {
    // The shadow sets the whole silhouette's opacity. Land continues under
    // the water and both types of line. Water has its own footprint.
    auto inside = [&](int i) { return layer == Water ? kind_[i] == Water : kind_[i] >= layer; };
    for (int k = layer; k <= (layer == Water ? Water : Outline); ++k) {
      for (int i : paint_[k].cells) {
        if (!inside(i - kPitch)) links_[i] |= 1;
        if (!inside(i + 1)) links_[i + 1] |= 2;
        if (!inside(i + kPitch)) links_[i + kPitch + 1] |= 4;
        if (!inside(i - 1)) links_[i + kPitch] |= 8;
      }
    }
    constexpr int step[] = {1, kPitch, -1, -kPitch};
    for (int start = 0; start < kCells; ++start) {
      while (links_[start]) {
        int i = start, dir = 0;
        path_.clear();
        do {
          path_.push_back({float(i % kPitch - 1), float(i / kPitch - 1)});
          dir = (dir + 1) & 3;
          while (!(links_[i] & (1 << dir))) dir = (dir + 3) & 3;
          links_[i] ^= 1 << dir;
          i += step[dir];
        } while (i != start);
        smooth(path_, true, path_.size() < 10 ? 1 : 3);
        Point a = path_.back() * kScale;
        for (Point p : path_) {
          coverage_.edge(a, p * kScale);
          a = p * kScale;
        }
      }
    }
  }

  // Trace the centre lines of single-texel markings. A diagonal may join
  // two endpoints, but must not cross a gap between complete strokes.
  void lines(Layer layer, float width) {
    constexpr int step[] = {1, kPitch + 1, kPitch, kPitch - 1, -1, -kPitch - 1, -kPitch, 1 - kPitch};
    auto on = [&](int i) { return kind_[i] == layer; };
    auto interior = [&](int i) {
      return on(i - 1) + on(i + 1) + on(i - kPitch) + on(i + kPitch) >= 2;
    };
    std::vector<uint8_t> junction(kCells);
    for (int i : paint_[layer].cells) {
      for (int n = 0; n < 8; ++n) {
        const int j = i + step[n];
        if (!on(j)) continue;
        if ((n & 1) && (on(i + step[n - 1]) || on(i + step[(n + 1) & 7]) ||
                        (interior(i) && interior(j)))) continue;
        links_[i] |= 1 << n;
      }
      junction[i] = std::popcount(links_[i]) != 2;
    }
    // Open chains first. What remains consists entirely of closed loops.
    for (int pass = 0; pass < 2; ++pass) {
      for (int start : paint_[layer].cells) {
        if (!pass && !junction[start]) continue;
        while (links_[start]) {
          int i = start;
          path_.clear();
          do {
            path_.push_back({i % kPitch - .5f, i / kPitch - .5f});
            if (i != start && junction[i]) break;
            const int n = std::countr_zero(links_[i]);
            links_[i] ^= 1 << n;
            i += step[n];
            links_[i] ^= 1 << (n ^ 4);
          } while (i != start);
          smooth(path_, i == start, 5);
          if (i == start) path_.push_back(path_.front());
          for (size_t j = 1; j < path_.size(); ++j)
            coverage_.stroke(path_[j - 1] * kScale, path_[j] * kScale, width * kScale * .5f);
        }
      }
    }
  }

 public:
  void draw(const uint8_t* src, uint8_t* dst) {
    int alpha = 0, first = kSource, last = 0;
    for (int y = 0; y < kSource; ++y) {
      for (int x = 0; x < kSource; ++x, src += 4) {
        if (!src[3]) continue;
        const auto ink = layer(src);
        const int i = (y + 1) * kPitch + x + 1;
        kind_[i] = ink;
        paint_[ink].add(i, src);
        first = std::min(first, y);
        last = y;
        alpha = std::max(alpha, int(src[3]));
      }
    }
    memset(dst, 0, 4 * kSide * kSide);
    if (!alpha) return;
    coverage_.prepare(first, last);
    for (auto ink : {Shadow, Land, Water, Road, Outline}) {
      if (ink == Road || ink == Outline) lines(ink, ink == Road ? .97f : 1.04f);
      else fill(ink);
      coverage_.paint(dst, ink, paint_[ink], alpha);
    }
  }
};
}  // namespace detail

// The caller identifies the field map before entry. Both images are RGBA8
// in Vulkan texture order (guest bottom row first), 128x128 in and 512x512 out.
inline void render(const uint8_t* src, uint8_t* dst) {
  detail::Map{}.draw(src, dst);
}

}  // namespace hud_map
