// Redraw the field and dungeon minimaps from the player's decoded texture. Keep the
// guest's coordinate system so that its independently drawn markers align.
#pragma once

#include <stdint.h>
#include <string.h>

#include <algorithm>
#include <bit>
#include <cmath>
#include <initializer_list>
#include <vector>

namespace hud_map {
enum class FieldStyle : uint8_t {
  Standard, Kokiri, Lake, DrainedLake, Area17, Dark, Maze, Mixed, Paths, Area18
};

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

enum Layer : uint8_t { Empty, Shadow, Land, Water, Accent, Road, Outline, Marker };

// Colour and opacity clusters measured in the US Rev 1 /menu/map/fm
// and *_i sheets. Room alpha distinguishes the frame, floor, wall glow
// and wall even on ETC1A4. Field maps have a single opacity, so use RGB
// to separate broad turquoise fills from thin roads and outlines.
constexpr uint8_t kFrameAlpha = 68;
inline Layer layer(const uint8_t* p, bool room) {
  if (!p[3]) return Empty;
  if (room) {
    if (p[3] <= kFrameAlpha) return Empty;
    if (p[3] == 85) return p[1] < 36 ? Empty : Land;
    // The pale marker on HIDAN 0A_2 shares the glow's opacity. At alpha
    // 136, DDAN 04 uses green 170 for walls. Narrow gaps have at most 153.
    if (p[3] == 255 || (p[3] == 102 && p[0] == 255)) return Marker;
    if (p[3] < 136 || (p[3] == 136 && p[1] < 170)) return Accent;
    return Outline;
  }
  if (p[1] < 42) return Shadow;
  if (p[0] >= 140 || (p[0] >= 90 && p[1] >= 229)) return Outline;
  if (p[1] >= 163 && p[0] < 47) return Accent;
  if (p[1] >= 178) return Road;
  if (p[1] < 115 && p[1] >= 70) return Water;
  return Land;
}

// These field sheets use the road colour for solid regions. The base is
// either dark, light, or a mix of both with an additional bright fill.
inline bool solid_regions(FieldStyle style) {
  return style == FieldStyle::Dark || style == FieldStyle::Maze || style == FieldStyle::Mixed ||
         style == FieldStyle::Paths || style == FieldStyle::Area18;
}

// Green-channel bands measured on the decoded US Rev 1 h_fm sheets.
// In mixed ETC1 blocks the shadow can be as bright as the darkest floor.
// Only extend it to an ambiguous texel next to a definite shadow.
inline Layer field_region(const uint8_t* p, int x, int y, FieldStyle style) {
  if (!p[3]) return Empty;
  const int g = p[1];
  if (g < 80) {
    const int cutoff = style == FieldStyle::Area18 ? 42 : 38;
    auto shadow = [cutoff](const uint8_t* q) { return q[3] && q[1] < cutoff; };
    if (style == FieldStyle::Maze || g < cutoff ||
        (x > 0 && shadow(p - 4)) || (x + 1 < kSource && shadow(p + 4)) ||
        (y > 0 && shadow(p - 4 * kSource)) || (y + 1 < kSource && shadow(p + 4 * kSource)))
      return Shadow;
  }
  if (p[0] >= 140 || (p[0] >= 100 && g >= 220)) return Outline;
  if (style == FieldStyle::Area18) return g >= 190 ? Outline : Land;
  if (style == FieldStyle::Maze) return g >= 169 ? Accent : Land;
  if (style == FieldStyle::Mixed || style == FieldStyle::Paths) {
    if (style == FieldStyle::Paths) {
      // On h_fm_15_1 only the upper strip is dark. Three short paths
      // in the middle use the same light ink as the broad regions.
      const int row = kSource - 1 - y;
      if (g < 115 && row > 18) return Land;
      if (g >= 157 && x >= 28 && x <= 42 && row >= 28 && row <= 36) return Road;
    }
    if (g < 115) return Water;
    return g >= 157 ? Accent : Land;
  }
  return g >= 144 || (g >= 140 && p[0] < 80) ? Accent : Land;
}

struct Paint {
  int rgba[4] = {};
  std::vector<uint16_t> cells;
  int count = 0;
  // Sample the original palette before replacing any local geometry.
  void sample(const uint8_t* p) {
    ++count;
    for (int c = 0; c < 4; ++c) rgba[c] += p[c];
  }
  void colour(uint8_t* out) const {
    if (count)
      for (int c = 0; c < 4; ++c) out[c] = (rgba[c] + count / 2) / count;
  }
};

// Smooth along the path. Averaging across the picture would also blend
// nearby parallel strokes. Keep endpoints and junctions in place.
inline void smooth(std::vector<Point>& path, bool closed, int passes, bool room_wall = false) {
  const int n = int(path.size());
  if (n < 3) return;
  std::vector<Point> next = path;
  std::vector<uint8_t> corner(n);
  // Protect right angles at doorways, including those on closed paths.
  for (int i = closed ? 0 : 2; i < (closed ? n : n - 2); ++i) {
    Point a = path[(i + n - 2) % n] - path[i], b = path[(i + 2) % n] - path[i];
    corner[i] = a.dot(a) == 4 && b.dot(b) == 4 && a.dot(b) == 0;
  }
  // The shallow steps on YDAN 05 and hakadan 14 are one texel deep
  // and three across. A circular cap can have the same centre. Require
  // a longer straight wall or two right angles at the outer ends.
  if (room_wall && n >= 13) {
    auto at = [&](int i) { return path[(i + n) % n]; };
    for (int i = closed ? 0 : 4; i < (closed ? n : n - 9); ++i) {
      Point rise = at(i + 1) - at(i), run = at(i + 4) - at(i + 1);
      if (rise.dot(rise) != 1 || run.dot(run) != 9 || run.dot(rise) != 0 ||
          (at(i + 4) - at(i + 5)).dot(rise) != 1) continue;
      if ((at(i) - at(i - 3)).dot(run) != 9 || (at(i + 8) - at(i + 5)).dot(run) != 9)
        continue;
      bool square = corner[(i + n - 3) % n] && corner[(i + 8) % n];
      if (!square && (at(i) - at(i - 4)).dot(run) != 12 && (at(i + 9) - at(i + 5)).dot(run) != 12)
        continue;
      for (int j : {0, 1, 4, 5}) corner[(i + j) % n] = 1;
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
  int top_ = 0, bottom_ = 0;
  std::vector<int16_t> values_;

 public:
  void prepare(int first, int last) {
    // Reserve just the occupied rows plus a source texel for rounded caps.
    top_ = std::max(0, (first - 1) * kScale);
    bottom_ = std::min(kSide, (last + 2) * kScale);
    values_.resize((bottom_ - top_) * kSide);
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
    const int top = std::max(top_, int(std::min(a.y, b.y) - outer));
    const int bottom = std::min(bottom_, int(std::max(a.y, b.y) + outer + 1));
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

  // Fill under the antialiased edge up to the solid core of the stroke.
  // The new colour marks visited pixels. Keep coverage and opacity intact.
  void enclosed(uint8_t* dst, int x, int y, const Paint& ink) const {
    if (!ink.count) return;
    uint8_t rgba[4];
    ink.colour(rgba);
    std::vector<int> pending;
    auto visit = [&](int i) {
      if (i < 0 || i >= int(values_.size()) || values_[i] == kFull) return;
      auto* p = dst + 4 * (top_ * kSide + i);
      if (!p[3] || !memcmp(p, rgba, 3)) return;
      memcpy(p, rgba, 3);
      pending.push_back(i);
    };
    const int row = (kSource - 1 - y) * kScale + kScale / 2 - top_;
    visit(row * kSide + x * kScale + kScale / 2);
    while (!pending.empty()) {
      int i = pending.back();
      pending.pop_back();
      if (i % kSide) visit(i - 1);
      if (i % kSide < kSide - 1) visit(i + 1);
      visit(i - kSide);
      visit(i + kSide);
    }
  }

  void paint(uint8_t* dst, Layer layer, const Paint& ink, bool stroke, int field_alpha) {
    uint8_t rgba[4] = {};
    ink.colour(rgba);
    for (int y = 0; y < kSide; ++y) {
      Span& span = spans_[y];
      int sum = 0;
      for (int x = span.first; x < span.last; ++x) {
        int16_t& v = values_[(y - top_) * kSide + x];
        sum = stroke ? v : sum + v;
        v = 0;
        if (sum <= 0) continue;
        auto* p = dst + 4 * (y * kSide + x);
        const int area = std::min(sum, kFull);
        if (layer == Shadow) p[3] = (field_alpha * area + kFull / 2) / kFull;
        else if (!field_alpha) p[3] = (p[3] * (kFull - area) + rgba[3] * area + kFull / 2) / kFull;
        if (area == kFull || layer == Shadow) {
          memcpy(p, rgba, 3);
        } else {
          for (int k = 0; k < 3; ++k)
            p[k] = (p[k] * (kFull - area) + rgba[k] * area + kFull / 2) / kFull;
        }
      }
      span = {};
    }
  }
};

// Dungeon rooms are drawn over a translucent rectangle. The transparent
// texels outside it also carry RGB. Keep their straight-alpha transition
// at the frame edge while replacing all wall and floor pixels inside.
inline void room_frame(const uint8_t* src, uint8_t* dst) {
  constexpr int unit = 2 * kScale;
  auto sample = [&](int x, int y) {
    x = std::clamp(x, 0, kSource - 1);
    y = std::clamp(y, 0, kSource - 1);
    const auto* p = src + (y * kSource + x) * 4;
    static constexpr uint8_t backing[] = {0, 0, 0, kFrameAlpha};
    return p[3] > kFrameAlpha ? backing : p;
  };
  for (int y = -1; y < kSource; ++y) {
    for (int x = -1; x < kSource; ++x) {
      auto a = sample(x, y), b = sample(x + 1, y);
      auto c = sample(x, y + 1), d = sample(x + 1, y + 1);
      const bool flat = !memcmp(a, b, 4) && !memcmp(a, c, 4) && !memcmp(a, d, 4);
      const int left = x * kScale + kScale / 2, top = y * kScale + kScale / 2;
      for (int v = std::max(0, -top); v < std::min(kScale, kSide - top); ++v) {
        const int fy = 2 * v + 1;
        for (int u = std::max(0, -left); u < std::min(kScale, kSide - left); ++u) {
          auto* p = dst + ((top + v) * kSide + left + u) * 4;
          if (flat) {
            memcpy(p, a, 4);
            continue;
          }
          const int fx = 2 * u + 1;
          for (int k = 0; k < 4; ++k) {
            int s = a[k] * (unit - fx) + b[k] * fx;
            int t = c[k] * (unit - fx) + d[k] * fx;
            p[k] = (s * (unit - fy) + t * fy + unit * unit / 2) / (unit * unit);
          }
        }
      }
    }
  }
}

// The marked features use several inks for a single stroke. Restore the
// local ground before tracing so the old edges cannot leave short spurs.
// Bounds are upright source texels from the US Rev 1 field minimaps.
inline Layer ground(FieldStyle style, int x, int y, Layer ink) {
  if (ink <= Shadow) return ink;
  if (style == FieldStyle::Maze && ink == Land) {
    // Continue the parallel sides of the square and the straight runs
    // through the ETC1 blocks that interrupt them on h_fm_05.
    if ((x == 25 && y >= 46 && y <= 47) ||
        ((x == 29 || x == 35) && y >= 50 && y <= 52) ||
        (y == 61 && (x == 28 || x == 29)) ||
        ((y == 63 || y == 67) && (x == 32 || x == 33))) return Accent;
  } else if (style == FieldStyle::Kokiri) {
    // Keep the field boundary above and below the tree.
    if ((y == 2 && (x == 80 || x == 81)) ||
        (y >= 3 && y <= 7 && x >= 67 && x <= 88 && x + y >= 74) ||
        (y >= 8 && y <= 18 && x >= 64 && x <= 90) ||
        (y >= 19 && y <= 26 && x >= 70 && x + y <= 107))
      return Land;
  } else if (style == FieldStyle::Lake || style == FieldStyle::DrainedLake) {
    const auto surface = style == FieldStyle::Lake ? Water : Land;
    if (y >= 33 && y <= 37 && x >= 30 && x <= 34) return Accent;
    if (y >= 37 && y <= 50 && x >= 28 && x <= 29) return surface;
    if (y >= 35 && y <= 38 && x >= 25 && x <= 28 && ink == Outline)
      return y == 35 ? Accent : surface;
    if (y >= 51 && y <= 55 && x >= 27 && x <= 31)
      return x > 27 && x < 31 && y > 51 && y < 55 ? Accent : surface;
    // Keep the extra shoreline where the bridge meets the exposed island.
    if (y >= 55 && y <= 60 && x >= 31 && x <= 41 &&
        (ink == Road || (x <= 35 && ink == Outline))) return surface;
  }
  return ink;
}

class Map {
  std::vector<Layer> kind_ = std::vector<Layer>(kCells);
  std::vector<uint8_t> links_ = std::vector<uint8_t>(kCells);
  Paint paint_[Marker + 1];
  std::vector<Point> path_;
  Coverage coverage_;

  Layer sample(const uint8_t* p, Layer ink, FieldStyle style, int x, int y) {
    // On h_fm_17 the dark fill overlaps the shadow range and both light
    // fills overlap the road range. Sample the four green-channel clusters
    // separately. Only trace the base here. The outline bounds the fills.
    if (style == FieldStyle::Area17 && ink != Outline) {
      if (p[1] < 90) {
        paint_[p[1] < 25 ? Shadow : Water].sample(p);
        return Shadow;
      }
      paint_[p[1] >= 157 ? Accent : Land].sample(p);
      return Land;
    }
    paint_[ink].sample(p);
    return ground(style, x, y, ink);
  }

  // Follow the exposed cell edges around each filled region. At a shared
  // corner prefer the right turn, keeping the two contours separate.
  void fill(Layer layer, Layer last, bool align) {
    // The shadow sets the whole silhouette's opacity. Land continues under
    // the water and both types of line. Water has its own footprint.
    auto inside = [&](int i) { return kind_[i] >= layer && kind_[i] <= last; };
    for (int k = layer; k <= last; ++k) {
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
        if (layer != Marker) smooth(path_, true, path_.size() < 10 ? 1 : 3);
        // Bring the fill and its backing to the centre of a shared outline.
        // Each adjacent outline texel contributes a quarter-texel shift.
        // Unoutlined edges and the outer alpha silhouette stay in place.
        if (align) {
          for (Point& p : path_) {
            const int j = (int(p.y + .5f) + 1) * kPitch + int(p.x + .5f) + 1;
            const int nw = kind_[j - kPitch - 1] == Outline, ne = kind_[j - kPitch] == Outline;
            const int sw = kind_[j - 1] == Outline, se = kind_[j] == Outline;
            p.x += .25f * (ne + se - nw - sw);
            p.y += .25f * (sw + se - nw - ne);
          }
        }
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
  void lines(Layer layer, float width, bool room) {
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
      if (!links_[i]) {
        Point p = Point{i % kPitch - .5f, i / kPitch - .5f} * kScale;
        coverage_.stroke(p, p, width * kScale * .5f);
      }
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
          smooth(path_, i == start, 5, room);
          if (i == start) path_.push_back(path_.front());
          for (size_t j = 1; j < path_.size(); ++j)
            coverage_.stroke(path_[j - 1] * kScale, path_[j] * kScale, width * kScale * .5f);
        }
      }
    }
  }

  // Paths follow the maintainer's annotations in upright minimap coordinates.
  // They use the outline ink and the same coverage buffer as the traced paths.
  void landmarks(FieldStyle style, uint8_t* dst) {
    if (style == FieldStyle::Area17) {
      // Seeds inside the closed outlines of h_fm_17, in upright texels.
      coverage_.enclosed(dst, 36, 24, paint_[Water]);
      coverage_.enclosed(dst, 22, 45, paint_[Water]);
      coverage_.enclosed(dst, 36, 38, paint_[Accent]);
      coverage_.enclosed(dst, 57, 38, paint_[Accent]);
      return;
    }
    auto segment = [&](Point a, Point b, float width) {
      auto flip = [](Point p) { return Point{p.x, kSource - p.y} * kScale; };
      coverage_.stroke(flip(a), flip(b), width * kScale * .5f);
    };
    auto line = [&](std::initializer_list<Point> path, float width) {
      for (auto p = path.begin() + 1; p != path.end(); ++p)
        segment(p[-1], *p, width);
    };
    if (style == FieldStyle::Kokiri) {
      line({{64, 16.8f}, {71.5f, 12.6f}, {68, 7.6f}, {72, 10}, {73.7f, 4.4f},
            {77.1f, 7.5f}, {80.6f, 3.55f}, {82.1f, 8.3f}, {87.8f, 4},
            {86.3f, 13.6f}, {90.2f, 17.5f}, {84.4f, 18.4f}, {85.25f, 22.15f},
            {81.7f, 20.85f}, {79.2f, 25.85f}, {76.5f, 21.6f}, {71.4f, 24.2f},
            {73, 20.7f}, {71.4f, 18.1f}, {64, 16.8f}}, .95f);
      // Round only the inner ring. Each quadratic meets the next at
      // the midpoint of the two controls with a common tangent.
      constexpr Point ring[] = {{73.2f, 9.4f}, {78, 9.7f}, {84.1f, 9.2f},
                                {83.5f, 14.5f}, {83.5f, 19}, {78, 20.1f},
                                {73.1f, 19.1f}, {73.4f, 14}};
      constexpr int n = std::size(ring);
      for (int i = 0; i < n; ++i) {
        auto b = ring[i];
        auto a = (ring[(i + n - 1) % n] + b) * .5f;
        auto c = (ring[(i + 1) % n] + b) * .5f;
        Point prev = a;
        for (int j = 1; j <= 6; ++j) {
          float t = j / 6.f, u = 1 - t;
          Point p = a * (u * u) + b * (2 * u * t) + c * (t * t);
          segment(prev, p, .94f);
          prev = p;
        }
      }
    } else if (style == FieldStyle::Lake || style == FieldStyle::DrainedLake) {
      line({{30.5f, 37.5f}, {30.5f, 33.5f}, {32.5f, 33.5f}, {32.5f, 34.5f},
            {34.5f, 34.5f}, {34.5f, 37.5f}, {28.5f, 37.5f}, {28.5f, 35.5f},
            {25.5f, 35.5f}, {25.5f, 38.5f}}, 1);
      line({{34.5f, 36.5f}, {35.5f, 36.5f}}, 1);
      line({{29, 37.5f}, {29, 51.5f}}, 1.15f);
      line({{27.5f, 51.5f}, {31.5f, 51.5f}, {31.5f, 55.5f},
            {27.5f, 55.5f}, {27.5f, 51.5f}}, 1);
      Point island = style == FieldStyle::Lake ? Point{41.9f, 61} : Point{39.8f, 59.8f};
      segment({31.5f, 55.5f}, island, 1.15f);
    }
  }

 public:
  void draw(const uint8_t* src, uint8_t* dst, bool room, FieldStyle style = FieldStyle::Standard) {
    int alpha = 0, first = kSource, last = 0;
    const bool regions = solid_regions(style);
    if (room) room_frame(src, dst);
    else memset(dst, 0, 4 * kSide * kSide);
    for (int y = 0; y < kSource; ++y) {
      for (int x = 0; x < kSource; ++x, src += 4) {
        const auto original = regions ? field_region(src, x, y, style) : layer(src, room);
        if (original == Empty) continue;
        const auto ink = sample(src, original, style, x, kSource - 1 - y);
        const int i = (y + 1) * kPitch + x + 1;
        kind_[i] = ink;
        paint_[ink].cells.push_back(uint16_t(i));
        first = std::min(first, y);
        last = y;
        alpha = std::max(alpha, int(src[3]));
      }
    }
    if (!alpha) return;
    coverage_.prepare(first, last);
    // Land extends under water and ink. A room's glow continues behind
    // the wall. Keep the shadow as a single silhouette with no interior seams.
    for (auto ink : {Shadow, Land, Water, Accent, Road, Outline, Marker}) {
      if (room && ink == Shadow) continue;
      if (paint_[ink].cells.empty() && ink != Shadow && ink != Land) continue;
      const bool stroke = ink == Outline || ink == Road;
      if (stroke) lines(ink, ink == Road ? .97f : 1.04f, room);
      else fill(ink, (ink <= Land || (room && ink == Accent)) ? Marker : ink,
                regions && ink != Shadow);
      if (ink == Outline) landmarks(style, dst);
      // Some outdoor maps have only water under the linework.
      const auto& paint = paint_[ink == Land && paint_[Land].cells.empty() ? Water : ink];
      coverage_.paint(dst, ink, paint, stroke, room ? 0 : alpha);
    }
  }
};
}  // namespace detail

// The caller identifies the map before entry. Both images are RGBA8
// in Vulkan texture order (guest bottom row first), 128x128 in and 512x512 out.
inline void render(const uint8_t* src, uint8_t* dst, FieldStyle style = FieldStyle::Standard) {
  detail::Map{}.draw(src, dst, false, style);
}

inline void room(const uint8_t* src, uint8_t* dst) {
  detail::Map{}.draw(src, dst, true);
}

}  // namespace hud_map
