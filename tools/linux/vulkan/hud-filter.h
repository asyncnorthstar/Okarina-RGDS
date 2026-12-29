#pragma once

#include "hud-atlas.h"
#include <cassert>
#include <cmath>
#include <cstring>

namespace hud_art {

// The item sheet has 42 by 42 cells. The sword on the health sheet is smaller.
// Both images use Vulkan row order. The guest rectangle starts at the top left,
// while dst points to its lower left and dst_stride counts bytes.
inline void soft_filter(const uint8_t *source, int source_width, int source_height, int x, int y,
                        int w, int h, uint8_t *dst, int dst_stride) {
  constexpr int side = 42, border = 3, pitch = side + 2 * border;
  static_assert(pitch <= 64);  // One coverage mask per row.
  assert(w > 0 && h > 0 && w <= side && h <= side);
  assert(x >= 0 && y >= 0 && x + w <= source_width && y + h <= source_height);
  assert(dst_stride >= 4 * w * scale);
  struct Sample {
    float rgba[4];
  };
  struct Tensor {
    float xx, xy, yy;
  };
  Sample pixels[pitch * pitch];
  uint64_t coverage[pitch] = {};
  Tensor gradients[side * side], smooth[side * side];

  // Pad by replicating the cell boundary. No tap may sample a neighbouring
  // icon. Premultiplication keeps invisible colours out of the result.
  for (int j = -border; j < h + border; ++j) {
    const auto *row =
        source + 4 * ((source_height - 1 - y - std::clamp(j, 0, h - 1)) * source_width + x);
    for (int i = -border; i < w + border; ++i) {
      auto *p = row + 4 * std::clamp(i, 0, w - 1);
      auto &v = pixels[(j + border) * pitch + i + border];
      if (p[3]) coverage[j + border] |= uint64_t(1) << (i + border);
      v.rgba[3] = p[3];
      for (int k = 0; k < 3; ++k) v.rgba[k] = p[k] * p[3] / 255.f;
    }
  }

  // Scharr derivatives of colour and opacity give the local edge direction.
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      const auto *p = pixels + (j + border) * pitch + i + border;
      Tensor g{};
      for (int k = 0; k < 4; ++k) {
        auto f = [&](int u, int v) { return p[v * pitch + u].rgba[k]; };
        const float dx =
            (3 * (f(1, -1) - f(-1, -1)) + 10 * (f(1, 0) - f(-1, 0)) + 3 * (f(1, 1) - f(-1, 1))) /
            32;
        const float dy =
            (3 * (f(-1, 1) - f(-1, -1)) + 10 * (f(0, 1) - f(0, -1)) + 3 * (f(1, 1) - f(1, -1))) /
            32;
        const float weight = k == 3 ? 1.f : 1.f / 3;
        g.xx += weight * dx * dx;
        g.xy += weight * dx * dy;
        g.yy += weight * dy * dy;
      }
      gradients[j * w + i] = g;
    }
  }
  auto index = [&](int i, int j) { return std::clamp(j, 0, h - 1) * w + std::clamp(i, 0, w - 1); };
  for (int j = 0; j < h; ++j) {
    for (int i = 0; i < w; ++i) {
      Tensor g{};
      for (int u = -1; u <= 1; ++u) {
        for (int v = -1; v <= 1; ++v) {
          const auto &t = gradients[index(i + u, j + v)];
          float s = (u ? 1 : 2) * (v ? 1 : 2) / 16.f;
          g.xx += t.xx * s;
          g.xy += t.xy * s;
          g.yy += t.yy * s;
        }
      }
      smooth[j * w + i] = g;
    }
  }

  // Skip footprints that are entirely transparent. The six taps in each
  // dimension reach two texels before and three after the base position.
  uint64_t active[side + 1] = {};
  for (int j = 0; j <= h; ++j) {
    for (int v = 0; v < 6; ++v) active[j] |= coverage[j + v];
  }
  // Standard deviations in guest texels from the soft Hyrule HUD preview.
  // Widen the Gaussian along a coherent edge, narrow it across that edge.
  constexpr float base = .443f, across = .365f, along = .91f;
  for (int j = 0; j < h * scale; ++j) {
    const float sy = (j + .5f) / scale - .5f;
    const int top = int(std::floor(sy));
    const float b = sy - top;
    auto *row = dst + (h * scale - 1 - j) * dst_stride;
    for (int i = 0; i < w * scale; ++i) {
      const float sx = (i + .5f) / scale - .5f;
      const int left = int(std::floor(sx));
      const float a = sx - left;
      if (!(active[top + 1] & (uint64_t(0x3f) << (left + 1)))) {
        std::memset(row + 4 * i, 0, 4);
        continue;
      }
      Tensor g{};
      for (int v = 0; v <= 1; ++v) {
        for (int u = 0; u <= 1; ++u) {
          const auto &z = smooth[index(left + u, top + v)];
          float s = (u ? a : 1 - a) * (v ? b : 1 - b);
          g.xx += z.xx * s;
          g.xy += z.xy * s;
          g.yy += z.yy * s;
        }
      }
      const float diff = g.xx - g.yy, cross = 2 * g.xy;
      const float magnitude = std::sqrt(diff * diff + cross * cross);
      const float strength = magnitude / (g.xx + g.yy + 86.f);
      const float nx = diff / (magnitude + 1e-7f), ny = cross / (magnitude + 1e-7f);
      const float n = base + (across - base) * strength;
      const float t = base + (along - base) * strength;
      const float A = .25f / (n * n), B = .25f / (t * t);
      const float xx = A + B + (A - B) * nx;
      const float yy = A + B - (A - B) * nx;
      const float xy = (A - B) * ny * 2;
      // Project the ellipse onto the y axis to skip entire rows.
      const float radius2 = 7.5f * ((1 - nx) * n * n + (1 + nx) * t * t) + .001f;
      float sum[4] = {}, total = 0;
      for (int v = -2; v <= 3; ++v) {
        const auto *p = pixels + (top + border + v) * pitch + left + border;
        const float dy = v - b;
        if (dy * dy > radius2) continue;
        for (int u = -2; u <= 3; ++u) {
          const float dx = u - a;
          const float r2 = xx * dx * dx + xy * dx * dy + yy * dy * dy;
          if (r2 > 7.5f) continue;
          float weight = std::exp(-r2);
          for (int k = 0; k < 4; ++k) sum[k] += weight * p[u].rgba[k];
          total += weight;
        }
      }
      auto byte = [](float v) { return uint8_t(std::clamp(v + .5f, 0.f, 255.f)); };
      auto *out = row + 4 * i;
      out[3] = byte(sum[3] / total);
      for (int k = 0; k < 3; ++k) out[k] = sum[3] > .0001f ? byte(255 * sum[k] / sum[3]) : 0;
    }
  }
}

}  // namespace hud_art
