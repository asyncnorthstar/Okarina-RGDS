// Software UI shared by Okarina.apk and the stand-alone BananaOS installer.
// Layout coordinates follow the two 1024 x 768 panels in the RG DS Plus design.
#include "launcher.h"
#include "../jni/panel_status.h"
#include "../jni/state_picture.h"
#include <sys/stat.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdio>
#include <string>
#include <string_view>

#include "launcher-fonts.inc"

namespace launcher {
namespace {
using art::Mask;
using text::Canvas;
using Color = uint32_t;
using View = std::string_view;

// The menu palette in the launcher's XRGB order.
constexpr Color ink = 0xf5f9fb, body = 0xc0cfda, muted = 0x9bb3c8, hint = 0xb1c2d2;
constexpr Color panel = 0x0b1118, bar = 0x111b26, chosen = 0x1f2c35, divider = 0x293541;
constexpr Color accent = 0xdcff94, danger = 0xff9890;
constexpr Color steel = 0x8db5d7, white = 0xe4eff7;

Color mix(Color a, Color b, int alpha) {
  constexpr Color rb = 0xff00ff, g = 0xff00;
  return ((((a & rb) * (256 - alpha) + (b & rb) * alpha) >> 8) & rb) |
         ((((a & g) * (256 - alpha) + (b & g) * alpha) >> 8) & g);
}

float unit(float a) { return std::clamp(a, 0.f, 1.f); }

// Keep the gradient table out of the animation loop. Look it up by squared
// distance so the inner loop only needs integer arithmetic.
void background(const Canvas& c, bool top, text::Rect area) {
  const auto gradient = [](Color centre, Color mid) {
    std::array<Color, 4096> ramp{};
    for (size_t i = 0; i < ramp.size(); ++i) {
      float t = unit((std::sqrt(float(i) / ramp.size()) * 640 - 15) / 625);
      ramp[i] = t < .6f ? mix(centre, mid, int(256 * t / .6f))
                        : mix(mid, 0x080b10, int(256 * (t - .6f) / .4f));
    }
    return ramp;
  };
  static const auto upper = gradient(0x111d2a, 0x0b121a);
  static const auto lower = gradient(0x0e161f, panel);
  const auto& ramp = top ? upper : lower;
  const int radius = std::max(c.width * 5 / 8, 1);
  const unsigned factor = unsigned((uint64_t(ramp.size()) << 16) / (radius * radius));
  const int cx = c.width / 2, cy = 355 * c.height / 768;
  for (int y = area.y; y < area.y + area.height; ++y) {
    Color* out = c.px + y * c.stride;
    // Both halves of the gradient have the same colours. Only reuse
    // pixels inside this repaint, before the foreground goes on top.
    const int dy = y - cy;
    if (dy > 0 && cy - dy >= area.y) {
      std::copy_n(c.px + (cy - dy) * c.stride + area.x, area.width, out + area.x);
      continue;
    }
    const auto at = [&](int dx) {
      unsigned i = (unsigned(dx * dx + dy * dy) * factor) >> 16;
      return ramp[std::min(i, unsigned(ramp.size() - 1))];
    };
    if (area.width == c.width) {
      if (c.width % 2 == 0) out[0] = at(cx);
      out[cx] = at(0);
      for (int dx = 1; cx + dx < c.width; ++dx)
        out[cx - dx] = out[cx + dx] = at(dx);
    } else {
      for (int x = area.x; x < area.x + area.width; ++x) out[x] = at(x - cx);
    }
  }
}

void fill(const Canvas& c, int x, int y, int width, int height, Color color) {
  const int left = std::max(x, 0), right = std::min(x + width, c.width);
  if (left >= right) return;
  for (int j = std::max(y, 0); j < std::min(y + height, c.height); ++j)
    std::fill(c.px + j * c.stride + left, c.px + j * c.stride + right, color);
}

void line(const Canvas& c, float x, float right, float y, float thickness, Color color,
          float opacity = 1) {
  const float a = y - thickness / 2, b = y + thickness / 2;
  for (int row = std::max(0, int(a)); row < std::min(int(std::ceil(b)), c.height); ++row) {
    const int alpha = int(256 * opacity * (std::min(row + 1.f, b) - std::max(float(row), a)));
    Color* out = c.px + row * c.stride;
    for (int i = std::max(0, int(x)); i < std::min(c.width, int(right)); ++i)
      out[i] = mix(out[i], color, alpha);
  }
}

// Convert once before measuring and wrapping. The bundled glyphs cover Latin-1.
// Keep a single visible replacement for an unsupported code point in a filename.
std::string latin(const char* label, bool action_tabs = false) {
  std::string result;
  auto p = reinterpret_cast<const unsigned char*>(label);
  while (*p) {
    unsigned code = *p++;
    if (code >= 128) {
      if ((code == 0xc2 || code == 0xc3) && (*p & 0xc0) == 0x80)
        code = ((code & 3) << 6) | (*p++ & 63);
      else if (code == 0xe2 && *p == 0x80 && (p[1] == 0x93 || p[1] == 0x94)) {
        code = '-';
        p += 2;
      } else {
        while ((*p & 0xc0) == 0x80) ++p;
        code = '?';
      }
    }
    if (code == '\n') result += '\n';
    else if (code == '\t') result += action_tabs ? '\t' : ' ';
    else if (code >= ' ') result += char(art::regular[code].advance ? code : '?');
  }
  return result;
}

// Sample just inside the outermost texels. The masks have no texture padding.
int coverage(const Mask& m, float x, float y) {
  x = std::clamp(x, 0.f, float(m.w - 1));
  y = std::clamp(y, 0.f, float(m.h - 1));
  const int i = int(x), j = int(y);
  const int dx = int(256 * (x - i)), dy = int(256 * (y - j));
  const auto* p = m.pixels + j * m.w + i;
  const auto horizontal = [&](const unsigned char* row) {
    return row[0] * (256 - dx) + row[i + 1 < m.w ? 1 : 0] * dx;
  };
  return (horizontal(p) * (256 - dy) + horizontal(p + (j + 1 < m.h ? m.w : 0)) * dy) >> 16;
}

struct Font {
  float size;
  const Mask* glyphs = art::regular;
  float spacing = 0;

  float advance(unsigned char ch) const {
    return glyphs[ch].advance * (size / (56 * 64)) + spacing;
  }
  float width(View s) const {
    float w = 0;
    for (unsigned char ch : s) w += advance(ch);
    return s.empty() ? 0 : w - spacing;
  }

  Font fit(View line, float width_limit) const {
    const float w = width(line);
    Font font = *this;
    if (w > width_limit && width_limit > 0) font.size *= width_limit / w;
    return font;
  }

  void put(const Canvas& c, View s, float x, float y, Color color, float align = .5f,
           float opacity = 1) const {
    int t = 0, b = 0;
    for (unsigned char ch : s) {
      const Mask& m = glyphs[ch];
      t = std::min(t, m.y);
      b = std::max(b, m.y + m.h);
    }
    const float scale = size / 56, inv = 1 / scale;
    const float base = y - (t + b) * scale / 2;
    x -= width(s) * align;
    for (unsigned char ch : s) {
      const Mask& m = glyphs[ch];
      if (m.w && m.h) {
        const float left = x + m.x * scale, top = base + m.y * scale;
        int right = std::min(c.width, int(left + m.w * scale + .5f));
        int bottom = std::min(c.height, int(top + m.h * scale + .5f));
        for (int j = std::max(0, int(top + .5f)); j < bottom; ++j) {
          Color* row = c.px + j * c.stride;
          for (int i = std::max(0, int(left + .5f)); i < right; ++i) {
            const float u = (i + .5f - left) * inv - .5f, v = (j + .5f - top) * inv - .5f;
            // Small text on the RG DS can sample between the stems of a letter.
            const float d = inv * .25f;
            int alpha = scale >= .65f ? coverage(m, u, v)
                : (coverage(m, u - d, v - d) + coverage(m, u + d, v - d) +
                   coverage(m, u - d, v + d) + coverage(m, u + d, v + d)) / 4;
            // The launcher uses XRGB. The in-game menu draws on opaque RGBA panels.
            if (alpha) row[i] = (row[i] & 0xff000000) | mix(row[i], color, int((alpha + 1) * opacity));
          }
        }
      }
      x += advance(ch);
    }
  }
};

struct Fly {
  float x, y, radius, glow;
  bool behind;
};

// Flight centres and the pulse, hover and through-O paths from site/site.js.
// Distances in the formula are relative to the Cinzel wordmark's em.
Fly flight(int i, float elapsed, float em, float cx, float cy) {
  static constexpr float centres[][3] = {
    {-2.87f, .46f, .52f}, {-1.864f, .427f, 1}, {-1.16f, .91f, .61f}, {-1.04f, .14f, .8f},
    {-.56f, .75f, .91f}, {.08f, .18f, .52f}, {.61f, .7f, .68f}, {1.12f, .17f, 1},
    {1.67f, .83f, .54f}, {2.21f, .3f, .88f}, {2.87f, .63f, .49f}
  };
  float x = centres[i][0], y = centres[i][1], size = centres[i][2];
  const float phase = i * 2.4f, speed = .52f + .16f * std::sin(phase);
  float time = elapsed + 2;
  float pulse = std::sin(1.83f * time + phase + .84f * std::sin(1.5f * (time * speed + phase)));
  float glow = .2f + .2f * (1 + pulse) * (1 + pulse);
  bool behind = size < .7f;
  if (i == 1) {
    float cycle = elapsed * 6.2831853f / 17;
    float angle = cycle + .18f * std::sin(2 * cycle);
    x -= .55f * std::cos(angle);
    y += -.25f + .28f * std::sin(angle) + .12f * std::sin(2 * angle);
    behind = std::cos(angle) > 0;
    size = 1 - .24f * std::cos(angle);
    glow = std::max(glow, .52f + .42f * std::sin(angle));
  } else {
    float t = .75f * time * speed + phase;
    float angle = t + .45f * std::sin(2 * t + phase);
    x += .36f * std::sin(angle) + .08f * std::cos(2.7f * angle);
    y += .24f * std::cos(1.63f * angle) + .05f * std::sin(3.2f * angle);
  }
  return {cx + x * em, cy + (y - .427f) * em, size * em, glow, behind};
}

// A soft halo, hot centre and pinprick of light. Draw only the local footprint.
void spark(const Canvas& c, const Fly& f) {
  constexpr float outer = .52f, strength = .14f, inner = .285f, coreRadius = .014f;
  // The outer halo's alpha is proportional to (1-t)^2 * (1+t).
  // Bound (1+t) by two and skip the part that rounds down to zero.
  const float bound = std::max(1.f, 2 * 256 * strength * f.glow);
  const float halo = outer * (1 - 1 / std::sqrt(bound));
  const float r = std::max({halo * f.radius, inner * f.radius, coreRadius * f.radius + .5f});
  for (int y = std::max(0, int(f.y - r)); y < std::min(c.height, int(f.y + r + 1)); ++y) {
    Color* row = c.px + y * c.stride;
    float dy = y + .5f - f.y;
    const float span = std::sqrt(std::max(0.f, r * r - dy * dy));
    for (int x = std::max(0, int(f.x - span)); x < std::min(c.width, int(f.x + span + 1)); ++x) {
      float dx = x + .5f - f.x;
      float d = std::sqrt(dx * dx + dy * dy) / f.radius;
      if (d >= outer) continue;
      auto layer = [&](float radius, Color tint, float opacity) {
        if (d >= radius) return;
        float t = d / radius;
        row[x] = mix(row[x], tint, int(256 * f.glow * opacity * (1 - t) * (1 - t * t)));
      };
      layer(outer, 0xa9f349, strength);
      layer(inner, 0xc0fc5b, .28f);
      layer(.123f, 0xd4ff71, .52f);
      layer(.060f, 0xe6ff7c, .9f);
      layer(.029f, 0xfcffc8, 1);
      const float core = unit((coreRadius - d) * f.radius + .5f);
      if (core > 0) row[x] = mix(row[x], 0xffffef, int(256 * f.glow * core));
    }
  }
}

using Swarm = std::array<Fly, 11>;

void wordmark(const Canvas& c, float cx, float cy, float scale, const Swarm& flies) {
  const float left = cx - art::logo.w * scale / 2;
  const float top = cy - art::logo.h * scale / 2;
  const bool direct = scale == 1 && left == int(left) && top == int(top);
  const int shadow = std::max(1, int(4 * scale));
  // A light can reach only a small part of the wordmark. Keep one bit per
  // light in each column and intersect it with the current row's lights.
  constexpr float reach = .58f;
  std::array<unsigned, 32> columns{};
  const int shift = std::bit_width((c.width - 1) / columns.size());
  for (size_t i = 0; i < flies.size(); ++i) {
    const auto& f = flies[i];
    const float r = f.radius * reach;
    const int first = std::max(0, int(f.x - r)) >> shift;
    const int last = std::min(c.width - 1, int(f.x + r)) >> shift;
    for (int j = first; j <= last; ++j) columns[j] |= 1u << i;
  }
  // Draw the shadow ahead of the current row. The next rows cover it with the face.
  for (int y = std::max(0, int(top)); y < std::min(c.height, int(top + art::logo.h * scale)); ++y) {
    unsigned row = 0;
    for (size_t i = 0; i < flies.size(); ++i)
      if (std::abs(flies[i].y - y) < flies[i].radius * reach) row |= 1u << i;
    for (int x = std::max(0, int(left)); x < std::min(c.width, int(left + art::logo.w * scale)); ++x) {
      const auto sample = [&](const Mask& mask) -> int {
        // On the Plus the wordmark is already at its native pixel size.
        if (direct) return mask.pixels[(y - int(top)) * mask.w + x - int(left)];
        return coverage(mask, (x + .5f - left) / scale - .5f, (y + .5f - top) / scale - .5f);
      };
      const int edge = sample(art::rim);
      if (!edge) continue;
      auto& p = c.px[y * c.stride + x];
      const int alpha = sample(art::logo);
      if (alpha && y + shadow < c.height) {
        auto& q = c.px[(y + shadow) * c.stride + x];
        q = mix(q, 0x02060d, alpha * 218 / 255);
      }
      const float t = unit(.5f + ((x - cx) + 7 * (y - cy)) / (1000 * scale));
      Color face = t < .36f ? mix(0xc7dded, 0x95b6d2, int(256 * t / .36f))
                 : t < .72f ? mix(0x95b6d2, 0x537fa6, int(256 * (t - .36f) / .36f))
                            : mix(0x537fa6, 0x8db0d0, int(256 * (t - .72f) / .28f));
      Color rim = mix(p, 0xd4ebff, 52);
      for (unsigned lights = row & columns[x >> shift]; lights; lights &= lights - 1) {
        const auto& f = flies[std::countr_zero(lights)];
        const float dx = f.x - x, dy = f.y - y, r = f.radius * reach;
        const float d2 = dx * dx + dy * dy;
        if (d2 >= r * r) continue;
        float d = std::sqrt(d2) / r;
        face = mix(face, 0xf5ffd3, int(220 * f.glow * (1 - d) * (1 - d * d)));
        rim = mix(rim, 0xffffe2, int(256 * f.glow * unit(1.2f - 1.3f * d)));
      }
      p = mix(mix(p, rim, edge + 1), face, alpha + 1);
    }
  }
}

struct HomeText {
  const char *internal, *card, *saved;
  const char *countdown, *paused, *confirm, *back, *exit, *options, *change;
};

const HomeText& home_text(int language) {
  static constexpr HomeText labels[] = {
      {"Internal storage", "SD card", "Last save", "Starting in %d s   ·   SELECT to pause",
       "Automatic start paused", "Confirm", "Back", "Exit", "Options", "Change"},
      {"Interner Speicher", "SD-Karte", "Zuletzt gespeichert", "Start in %d s   ·   Pause mit SELECT",
       "Autostart pausiert", "Bestätigen", "Zurück", "Verlassen", "Optionen", "Ändern"},
      {"Stockage interne", "Carte SD", "Dernière sauvegarde", "Démarrage dans %d s   ·   Pause avec SELECT",
       "Démarrage en pause", "Confirmer", "Retour", "Quitter", "Options", "Modifier"},
      {"Memoria interna", "Tarjeta SD", "Último guardado", "Inicio en %d s   ·   SELECT para pausar",
       "Inicio en pausa", "Confirmar", "Volver", "Salir", "Opciones", "Cambiar"},
      {"Memoria interna", "Scheda SD", "Ultimo salvataggio", "Avvio tra %d s   ·   SELECT per la pausa",
       "Avvio in pausa", "Conferma", "Indietro", "Esci", "Opzioni", "Modifica"},
  };
  return labels[std::clamp(language, 0, 4)];
}

// Keep the clock neutral when a battery warning or charging changes the percentage's colour.
void status_bar(const Canvas& c, View title, View version) {
  const auto status = panel_status::read();
  const float s = c.height / 768.f, pad = 54 * s, mid = 28 * s;
  const Font font{29 * s};
  fill(c, 0, 0, c.width, int(std::round(56 * s)), bar);
  float right = c.width - pad;
  if (status.battery >= 0) {
    char percent[12];
    std::snprintf(percent, sizeof percent, "%d%%", status.battery);
    font.put(c, percent, right, mid, panel_status::colour(status, body), 1);
    right -= font.width(percent);
    if (*status.clock) {
      const auto dot = latin("  ·  ");
      font.put(c, dot, right, mid, body, 1);
      right -= font.width(dot);
    }
  }
  font.put(c, status.clock, right, mid, body, 1);
  right -= font.width(status.clock) + 32 * s;
  const Font heading = font.fit(title, right - pad);
  heading.put(c, title, pad, mid, body, 0);
  const float x = pad + heading.width(title) + 24 * s;
  if (x < right) Font{24 * s}.fit(version, right - x).put(c, version, x, mid, muted, 0);
}

void branding(const Canvas& c, const char* device, const char* release, float time) {
  const float s = c.height / 768.f, cx = c.width / 2.f, cy = 346 * s;
  const float scale = std::min(c.width / 1024.f, s * 1.125f);
  const float em = 162 * scale;
  Swarm flies;
  for (int i = 0; i < int(flies.size()); ++i) flies[i] = flight(i, time, em, cx, cy);
  for (bool behind : {true, false}) {
    if (!behind) wordmark(c, cx, cy, scale, flies);
    for (int i = 0; i < int(flies.size()); ++i) {
      // Reconstruct the short-lived motes from the clock. This keeps both
      // renderers deterministic, including after a missed redraw.
      const float delay = .42f + .071f * std::cos(i + 1.f);
      const float now = time + std::sin(i * 13.7f);
      for (float age = now - std::floor(now / delay) * delay; age < 1.65f; age += delay) {
        Fly f = flight(i, time - age, em, cx, cy);
        if (f.behind != behind || f.glow < .58f) continue;
        f.x += std::sin((time - age) * 7 + i * 2.4f) * .08f * em * age / 1.65f;
        f.y += age * .098f * em;
        f.radius *= .33f;
        f.glow *= .63f * std::pow(1 - age / 1.65f, 1.3f);
        spark(c, f);
      }
      if (flies[i].behind == behind) spark(c, flies[i]);
    }
  }
  Font{31 * s, art::bold, 16 * s}.put(c, "RGDS", cx, 488 * s, 0xb6cadd);
  for (float x : {-211.f, 104.f}) line(c, cx + x * s, cx + (x + 107) * s, 488 * s, 1.7f * s, 0x557590);
  status_bar(c, latin(device), latin(release));
}

void title(const Canvas& c, const Home& home, float time) {
  branding(c, home.model, home.version, time);
  const float s = c.height / 768.f, cx = c.width / 2.f, width = c.width - 108 * s;
  const auto& words = home_text(home.language);
  auto status = latin(home.region);
  if (status == "USA") status = "USA Rev 1";
  const auto separator = latin("   ·   ");
  if (!status.empty()) status += separator;
  status += latin(home.card ? words.card : words.internal);
  if (home.free_space && *home.free_space) status += separator + latin(home.free_space);
  const bool saved = home.last_save && *home.last_save;
  Font{30 * s}.fit(status, width).put(c, status, cx, (saved ? 650 : 701) * s, body);
  if (saved) {
    const auto stamp = latin(words.saved) + "   " + latin(home.last_save);
    Font{28 * s}.fit(stamp, width).put(c, stamp, cx, 701 * s, muted);
  }
}

void key_cap(const Canvas& c, float x, float y, float s, View key) {
  const float radius = 20 * s, center = x + radius;
  for (int j = std::max(0, int(y - radius)); j < std::min(int(y + radius + 1), c.height); ++j) {
    auto* row = c.px + j * c.stride;
    for (int i = std::max(0, int(x)); i < std::min(int(x + 2 * radius + 1), c.width); ++i) {
      const auto edge = radius + .5f - std::hypot(i + .5f - center, j + .5f - y);
      row[i] = mix(row[i], hint, int(256 * unit(edge)));
    }
  }
  Font{27 * s, art::bold}.put(c, key, center, y, panel);
}

void chevron(const Canvas& c, int x, int y, int direction, Color colour) {
  const float s = c.height / 768.f;
  const int r = int(std::round(10 * s));
  for (int j = -r; j <= r; ++j) {
    if (y + j < 0 || y + j >= c.height) continue;
    auto* row = c.px + (y + j) * c.stride;
    for (int i = -r; i <= r; ++i) {
      if (x + i < 0 || x + i >= c.width) continue;
      const float dist = std::abs(i * direction + .8f * (std::abs(j) - r * .5f));
      row[x + i] = mix(row[x + i], colour, int(256 * unit(2 * s + .5f - dist)));
    }
  }
}

void controls(const Canvas& c, const HomeText& words, bool home, bool adjustable) {
  const float s = c.height / 768.f;
  const int height = int(std::round(72 * s));
  fill(c, 0, c.height - height, c.width, height, panel);
  fill(c, 0, c.height - height, c.width, 1, divider);
  const float mid = c.height - height * .5f;
  const Font legend{30 * s};
  if (adjustable) {
    chevron(c, int(60 * s), int(mid), -1, hint);
    chevron(c, int(91 * s), int(mid), 1, hint);
    legend.put(c, latin(words.change), 118 * s, mid, hint, 0);
  }
  const float key_width = 54 * s;
  float x = c.width - 54 * s;
  auto right_key = [&](View name, View action) {
    x -= key_width + legend.width(action);
    key_cap(c, x, mid, s, name);
    legend.put(c, action, x + key_width, mid, hint, 0);
    x -= 48 * s;
  };
  right_key("B", latin(home ? words.exit : words.back));
  right_key("A", latin(words.confirm));
}

void countdown(const Canvas& c, const HomeText& words, int64_t elapsed, int paused) {
  const float s = c.height / 768.f, cx = c.width / 2.f;
  const Font font{28 * s};
  const auto smooth = [](float t) {
    t = unit(t);
    return t * t * (3 - 2 * t);
  };
  float countdownOpacity = 1;
  if (paused >= 0) {
    // Freeze the bar at the point of interruption. When returning from
    // Options the screen opens paused, so there is no previous bar to fade.
    elapsed -= paused;
    countdownOpacity = elapsed > 0 ? 1 - smooth(paused / 340.f) : 0;
    const float opacity = smooth((paused - 220) / 330.f) * smooth((kPauseMs - paused) / 1000.f);
    if (opacity > 0) font.put(c, latin(words.paused), cx, 654 * s, muted, .5f, opacity);
    if (countdownOpacity == 0) return;
  }
  const float fraction = unit(1 - elapsed / 2000.f);
  const float pad = 54 * s, stroke = std::max(1.f, 2 * s);
  line(c, pad, c.width - pad, 619 * s, stroke, divider, countdownOpacity);
  line(c, pad, pad + (c.width - 2 * pad) * fraction, 619 * s, stroke, accent, countdownOpacity);
  char caption[96];
  std::snprintf(caption, sizeof caption, words.countdown, elapsed >= 1000 ? 1 : 2);
  const auto text = latin(caption);
  font.fit(text, c.width - 2 * pad).put(c, text, cx, 654 * s, body, .5f, countdownOpacity);
}

View take(View& source, size_t count) {
  const View part = source.substr(0, count);
  source.remove_prefix(std::min(source.size(), part.size() + 1));
  return part;
}

// The platforms still send exactly one line per touch target. Decode layout
// markers only on those lines, never in the upper screen's text or paths.
struct Action {
  View name, detail;
  bool group, destructive;
};

Action next_action(View& label) {
  auto row = take(label, label.find('\n'));
  const bool group = row.starts_with('\t');
  if (group) row.remove_prefix(1);
  const bool destructive = row.starts_with('\t');
  if (destructive) row.remove_prefix(1);
  const auto name = take(row, row.find('\t'));
  return {name, row, group, destructive};
}

// Keep the buttons stacked over the existing full-width touch rows. The
// first action is the safe choice on both platforms.
void confirmation(const Canvas& c, Rows rows, View cancel, View confirm, int selected) {
  const float s = c.height / 768.f;
  const int margin = int(96 * s), gap = int(16 * s);
  for (int i = 0; i < 2; ++i) {
    const int top = rows.y + i * rows.height;
    const bool active = selected == i;
    const auto text = i ? confirm : cancel;
    const int width = c.width - 2 * margin;
    fill(c, margin, top + gap, width, rows.height - 2 * gap,
         active ? (i ? danger : accent) : divider);
    Font{36 * s, active ? art::bold : art::regular}.fit(text, width - 48 * s)
        .put(c, text, c.width * .5f, top + rows.height * .5f, active ? panel : body);
  }
}

Color highlight(float amount) {
  return mix(panel, chosen, int(std::round(256 * amount)));
}

text::Rect pointer(const Canvas& c, Rows rows, int selected, int64_t elapsed, float remaining) {
  if (!rows.left || rows.height <= 0 || selected < 0) return {};
  const float s = std::min(c.height / 768.f, rows.height / 52.f);
  const int cy = rows.y + selected * rows.height + rows.height / 2;
  const int r = int(std::round(11 * s));
  const int x0 = std::max(0, int(rows.left - 66 * s)), x1 = std::min(c.width, int(rows.left - 28 * s));
  const int y0 = std::max(0, cy - r), y1 = std::min(c.height, cy + r);
  if (x1 <= x0 || y1 <= y0) return {};
  // The pointer eases into a new row and continues to move slightly at rest.
  const float phase = (elapsed % 1200) * (6.2831853f / 1200);
  const int left = rows.left - int(std::round((48 + 4 * std::cos(phase) + 8 * remaining) * s));
  const auto base = highlight(1 - .5f * remaining);
  for (int y = y0; y < y1; ++y) {
    auto* out = c.px + y * c.stride;
    const float extent = .75f * (r - std::abs(y + .5f - cy));
    // Rebuild every pixel here: Android may already have swapped the channels.
    for (int x = x0; x < x1; ++x)
      out[x] = x < left ? base : mix(base, accent, int(256 * unit(extent - (x - left))));
  }
  return {x0, y0, x1 - x0, y1 - y0};
}

void draw_picture(const Canvas& c, const state_picture::Picture& picture, int x0, int y0, int w, int h) {
  if (x0 < 0 || y0 < 0 || x0 + w > c.width || y0 + h > c.height) return;
  state_picture::scale(picture.w, picture.h, w, h,
      [&](int x, int y) { return &picture.rgb[(y * picture.w + x) * 3]; },
      [&](int x, int y, int r, int g, int b) {
        c.px[(y0 + y) * c.stride + x0 + x] = (r << 16) | (g << 8) | b;
      });
}

Rows actions(const Canvas& c, View label, const Home* home, int options_language, int selected,
             int64_t elapsed, Selection* transition, float center = 384,
             const state_picture::Picture* thumbnail = nullptr) {
  const float s = c.height / 768.f;
  const bool options = options_language >= 0;
  if (options) center = (768 - 72) * .5f;  // leave the footer outside the touch rows
  const int n = 1 + int(std::count(label.begin(), label.end(), '\n'));
  const int pitch = std::max(1, int(std::round(std::min(132.f, 650.f / n) * s)));
  // A second tap on Delete ROM must still hit Back in the confirmation.
  const int slots = n == 2 ? 3 : n;
  const int start = int(std::round((home ? 342 : center) * s - slots * pitch / 2.f));
  if (selected < 0) {
    Font{36 * s}.fit(label, c.width * .9f).put(c, label, c.width * .5f, c.height * .5f, muted);
    return {};
  }
  if (!home && n == 2) {
    View rest = label;
    const auto first = next_action(rest);
    const auto second = next_action(rest);
    if (second.destructive) {
      const Rows buttons{start, pitch, 0};
      confirmation(c, buttons, first.name, second.name, selected);
      return buttons;
    }
  }

  const float remaining = transition ? transition->frame(selected, uint32_t(elapsed)) : 0;
  const Rows rows{start, pitch, int(std::round(98 * s))};
  const int right = c.width - int(std::round(58 * s)), width = right - rows.left;
  const int gap = std::min(pitch / 8, int(std::round((home ? 10 : 5) * s)));
  bool adjustable = false;
  for (int i = 0; i < n; ++i) {
    const auto row = next_action(label);
    const int top = start + i * pitch;
    const float y = top + .5f * pitch;
    const bool focus = i == selected;
    if (i && row.group) fill(c, rows.left, top, width, 1, divider);
    if (focus || (remaining && transition->previous == i)) {
      const auto color = highlight(focus ? 1 - .5f * remaining : .5f * remaining);
      fill(c, 0, top + gap, c.width, pitch - 2 * gap, color);
    }
    const bool detail = !row.detail.empty();
    const float size = std::min(36 * s, (detail ? .45f : .60f) * pitch);
    const Font font{size, focus ? art::bold : art::regular};
    const auto color = focus ? ink : body;
    // Language, Game and Automatic start have a value after two spaces.
    const size_t split = row.name.find("  ");
    if (!detail && !home && split != View::npos && split > 0) {
      const auto name = row.name.substr(0, split), value = row.name.substr(split + 2);
      const auto tint = focus ? accent : muted;
      const Font side{size * (33.f / 36), font.glyphs};
      if (options) {
        // The corresponding Android touch split is midway between these arrows.
        const int left = c.width - int(std::round(280 * s));
        if (focus) adjustable = true;
        chevron(c, left, int(y), -1, tint);
        chevron(c, right, int(y), 1, tint);
        font.fit(name, left - rows.left - 26 * s).put(c, name, rows.left, y, color, 0);
        side.fit(value, right - left - 56 * s).put(c, value, (left + right) * .5f, y, tint);
      } else {
        const auto label = side.fit(value, width * .45f);
        font.fit(name, width - label.width(value) - 30 * s).put(c, name, rows.left, y, color, 0);
        label.put(c, value, right, y, tint, 1);
      }
    } else {
      float space = width;
      if (focus && thumbnail && !thumbnail->empty()) {
        const int room = pitch - 2 * gap;
        const float scale = std::min(width * .32f / thumbnail->w, float(room) / thumbnail->h);
        const int w = int(thumbnail->w * scale), h = int(thumbnail->h * scale);
        draw_picture(c, *thumbnail, right - w, top + (pitch - h) / 2, w, h);
        space -= w + 24 * s;
      }
      const float dy = detail ? std::min(18 * s, .19f * pitch) : 0;
      font.fit(row.name, space).put(c, row.name, rows.left, y - dy, color, 0);
      if (detail) {
        const Font small{std::min(28 * s, .35f * pitch)};
        small.fit(row.detail, space).put(c, row.detail, rows.left,
                                         y + std::min(27 * s, .23f * pitch), focus ? hint : muted, 0);
      }
    }
  }
  pointer(c, rows, selected, elapsed, remaining);
  if (home || options)
    controls(c, home_text(home ? home->language : options_language), home != nullptr, adjustable);
  return rows;
}

// Wrap by glyph advance, preserving explicit breaks and splitting filenames
// that have no spaces. Keep the action list independent of this wrapping.
struct Lines {
  std::array<View, 32> rows{};
  int count = 0;
  bool clipped = false;
};

Lines wrap(View text, Font font, float width) {
  Lines lines;
  while (!text.empty()) {
    if (lines.count == int(lines.rows.size())) {
      lines.clipped = true;
      break;
    }
    size_t i = 0, space = View::npos;
    float x = 0;
    for (; i < text.size() && text[i] != '\n'; ++i) {
      if (text[i] == ' ') space = i;
      x += font.advance(text[i]);
      if (x > width && i) {
        if (space != View::npos && space > 0) i = space;
        break;
      }
    }
    lines.rows[lines.count++] = text.substr(0, i);
    text.remove_prefix(i);
    if (!text.empty() && text.front() == '\n') text.remove_prefix(1);
    else while (!text.empty() && text.front() == ' ') text.remove_prefix(1);
  }
  return lines;
}

void heading(const Canvas& c, View line) {
  const float s = c.height / 768.f;
  float x = 54 * s;
  if (line.starts_with("OKARINA ")) {
    const auto name = take(line, line.find(' '));
    const Font title{27 * s, art::bold, 1.5f * s};
    title.put(c, name, x, 56 * s, body, 0);
    x += title.width(name) + 22 * s;
  }
  Font{24 * s}.fit(line, c.width - x - 54 * s).put(c, line, x, 56 * s, muted, 0);
}

struct StartupText {
  const char* titles[5];  // Step order. BananaOS installs the launcher instead of the game.
  const char* banana_install;
  const char *check_package, *check_game, *install_game, *install_program, *start;
  const char *wait, *keep_on, *cancel_import;
  const char* phases[5];  // Stage order.
  const char* units[5];
  const char* explanation[3];
  const char *cancel, *retry;
};

const StartupText& words(text::Startup startup) {
  static constexpr StartupText labels[] = {
      {{"Checking Okarina.sh", "Checking game", "Installing game", "Preparing graphics", "Starting game"},
       "Installing Okarina",
       "Checking package files", "Checking game file", "Installing game files",
       "Installing program files", "Starting game",
       "Please wait", "Keep the device on", "Cancel",
       {"Reading game materials", "Compiling shaders", "Building pipelines", "Linking shaders",
        "Loading vertex programs"},
       {"materials", "entries", "pipelines", "programs", "programs"},
       {"When you first start the game, Okarina can",
        "compile shaders for minutes. With the shader cache,",
        "the game usually starts more quickly."},
       "To cancel, hold HOME for 1.5 seconds.",
       "At the next start, Okarina prepares the shaders again."},
      {{"Paketprüfung", "Spielprüfung", "Installation", "Grafikvorbereitung", "Spielstart"},
       "Installation",
       "Prüfe Okarina.sh", "Prüfe Spieldatei", "Installiere Spiel", "Installiere Okarina", "Starte Spiel",
       "Bitte warten", "Gerät eingeschaltet lassen", "Abbrechen",
       {"Lese Materialien", "Kompiliere Shader", "Erstelle Grafikpipelines", "Verknüpfe Shader",
        "Lade Vertexprogramme"},
       {"Materialien", "Einträge", "Pipelines", "Programme", "Programme"},
       {"Beim ersten Start kann die Grafikvorbereitung",
        "mehrere Minuten dauern. Okarina speichert",
        "die Ergebnisse für einen schnelleren Start."},
       "Zum Abbrechen HOME 1,5 s gedrückt halten.",
       "Okarina holt den Rest beim nächsten Start nach."},
      {{"Vérification de Okarina.sh", "Vérification du jeu", "Installation du jeu",
        "Préparation graphique", "Démarrage du jeu"},
       "Installation de Okarina",
       "Vérification des fichiers du paquet", "Vérification du fichier du jeu",
       "Installation des fichiers du jeu", "Installation des fichiers du programme", "Démarrage du jeu",
       "Veuillez patienter", "Ne pas éteindre", "Annuler",
       {"Lecture des matériaux", "Compilation des shaders", "Création des pipelines",
        "Liaison des shaders", "Chargement des programmes de sommets"},
       {"matériaux", "entrées", "pipelines", "programmes", "programmes"},
       {"Le premier lancement peut prendre plusieurs",
        "minutes. Okarina garde les données graphiques",
        "pour démarrer plus vite les fois suivantes."},
       "Pour annuler, maintenez HOME pendant 1,5 s.",
       "Okarina réessaiera au prochain lancement."},
      {{"Verificando Okarina.sh", "Verificando juego", "Instalando juego",
        "Preparando gráficos", "Iniciando el juego"},
       "Instalando Okarina",
       "Verificando archivos del paquete", "Verificando archivo del juego",
       "Instalando archivos del juego", "Instalando archivos del programa", "Iniciando el juego",
       "Espera un momento", "No apagues la consola", "Cancelar",
       {"Leyendo materiales", "Compilando shaders", "Creando pipelines", "Enlazando shaders",
        "Cargando programas de vértices"},
       {"materiales", "entradas", "pipelines", "programas", "programas"},
       {"Preparar los gráficos puede tardar varios",
        "minutos la primera vez. Okarina guarda los",
        "resultados para acelerar los próximos inicios."},
       "Mantén HOME 1,5 s para cancelar.",
       "Okarina lo intentará de nuevo al iniciar."},
      {{"Verifica Okarina.sh", "Verifica gioco", "Installazione del gioco",
        "Preparazione grafica", "Avvio del gioco"},
       "Installazione di Okarina",
       "Verifica dei file del pacchetto", "Verifica del file di gioco",
       "Installazione dei file di gioco", "Installazione dei file del programma", "Avvio del gioco",
       "Attendi", "Non spegnere", "Annulla",
       {"Lettura dei materiali", "Compilazione degli shader", "Creazione delle pipeline",
        "Collegamento degli shader", "Caricamento dei programmi per vertici"},
       {"materiali", "voci", "pipeline", "programmi", "programmi"},
       {"Al primo avvio, preparare la grafica può",
        "richiedere diversi minuti. Okarina salva i",
        "risultati per velocizzare gli avvii successivi."},
       "Tieni premuto HOME per 1,5 s per annullare.",
       "Okarina riproverà al prossimo avvio."},
  };
  return labels[std::clamp(startup.language, 0, 4)];
}

void progress_bar(const Canvas& c, float y, float fraction, float start = 0) {
  const float s = c.height / 768.f, left = c.width / 2.f - 322 * s;
  line(c, left, left + 644 * s, y * s, 5 * s, 0x33465a);
  line(c, left + 644 * s * start, left + 644 * s * fraction, y * s, 5 * s, steel);
}

void message(const Canvas& c, View label, int percent, int options_language) {
  const float s = c.height / 768.f, cx = c.width / 2.f, width = c.width - 108 * s;
  View head;
  if (label.starts_with("OKARINA ")) {
    head = take(label, label.find('\n'));
    if (label.starts_with("\n")) label.remove_prefix(1);
  }
  if (options_language >= 0) {
    if (!head.empty()) head.remove_prefix(8);  // "OKARINA "
    status_bar(c, latin(home_text(options_language).options), head);
  } else if (!head.empty()) {
    heading(c, head);
  }
  if (percent >= 0) {
    progress_bar(c, 420, percent / 100.f);
    char digits[16];
    std::snprintf(digits, sizeof digits, "%d%%", percent);
    Font{34 * s}.put(c, digits, cx, 485 * s, steel);
  }
  Font font{35 * s};
  Lines lines;
  int capacity;
  for (int size = 35; ; size -= 2) {
    font.size = size * s;
    lines = wrap(label, font, width - font.size);
    capacity = int((percent < 0 ? 595 : 225) * s / (1.38f * font.size));
    if (lines.count <= capacity || size <= 25) break;
  }
  const int n = std::min(capacity, lines.count);
  const float pitch = 1.38f * font.size;
  const float center = (percent < 0 ? 400 : 320) * s;
  for (int i = 0; i < n; ++i) {
    auto row = lines.rows[i];
    Font style = font;
    if (i == 0) {
      style.glyphs = art::bold;
      style.size *= 1.16f;
      if (style.width(row) > width) style.size *= width / style.width(row);
    }
    std::string truncated;
    if (i == n - 1 && (n < lines.count || lines.clipped)) {
      while (!row.empty() && style.width(row) + style.width("...") > width) row.remove_suffix(1);
      truncated = std::string(row) + "...";
      row = truncated;
    }
    style.put(c, row, cx, center + (i - (n - 1) * .5f) * pitch, i ? body : white);
  }
}
void caption(const Canvas& c, const char* label, float y, float size, Color color,
             const Mask* glyphs = art::regular) {
  const float s = c.height / 768.f, width = c.width - 108 * s;
  Font font{size * s, glyphs};
  const auto row = latin(label);
  if (font.width(row) > width) font.size *= width / font.width(row);
  font.put(c, row, c.width / 2.f, y * s, color);
}

// Keep the bar and its value in place across every numbered step.
void task_progress(const Canvas& c, const char* task, const char* wait, int64_t elapsed_ms,
                   unsigned done, unsigned total) {
  background(c, false, {0, 0, c.width, c.height});
  caption(c, task, 152, 46, white, art::bold);
  if (total) {
    progress_bar(c, 232, float(done) / total);
    char digits[8];
    std::snprintf(digits, sizeof digits, "%u%%", unsigned(uint64_t(done) * 100 / total));
    caption(c, digits, 298, 42, steel, art::bold);
  } else {
    const float start = .4f * (1 - std::cos(elapsed_ms * .003f));
    progress_bar(c, 232, start + .2f, start);
    caption(c, wait, 298, 34, steel);
  }
}
}  // namespace

float geist_width(const char* line, float size, bool bold) {
  return Font{size, bold ? art::bold : art::regular}.width(latin(line));
}

void geist_put(const Canvas& canvas, const char* line, float size, bool bold,
               float x, float center_y, uint32_t color, float align) {
  Font{size, bold ? art::bold : art::regular}.put(canvas, latin(line), x, center_y, color, align);
}

void startup_title(const Canvas& c, const char* model, const char* version,
                   int64_t elapsed_ms, text::Startup startup, Step step) {
  background(c, true, {0, 0, c.width, c.height});
  branding(c, model, version, elapsed_ms * .001f);
  const auto& labels = words(startup);
  const char* title = startup.banana && step == Step::Install ? labels.banana_install
                                                            : labels.titles[int(step)];
  const int first = int(startup.banana ? Step::Package : Step::Game);
  char line[80];
  std::snprintf(line, sizeof line, "%d/%d   %s", int(step) - first + 1,
                int(Step::Start) - first + 1, title);
  caption(c, line, 701, 31, body);
}

Rows import_progress(const Canvas& c, Step step, int percent, int64_t elapsed_ms,
                     text::Startup startup, const char* location) {
  const auto& labels = words(startup);
  const char* task = step == Step::Package ? labels.check_package :
                     step == Step::Game ? labels.check_game :
                     startup.banana ? labels.install_program : labels.install_game;
  task_progress(c, task, labels.wait, elapsed_ms, std::clamp(percent, 0, 100), percent < 0 ? 0 : 100);
  if (step == Step::Install && *location) caption(c, location, 355, 30, body);
  if (step == Step::Game && !startup.banana)
    return actions(c, latin(labels.cancel_import), nullptr, -1, 0, elapsed_ms, nullptr, 608);
  caption(c, labels.keep_on, 658, 30, body, art::bold);
  return {};
}

void graphics_progress(const Canvas& c, text::Progress progress, int64_t elapsed_ms,
                       text::Startup startup, int finish_ms) {
  const auto& labels = words(startup);
  if (finish_ms >= 0) {
    task_progress(c, labels.start, labels.wait, elapsed_ms, 1, 1);
    const float s = c.height / 768.f, cx = c.width / 2.f;
    line(c, cx - 322 * s, cx + 322 * s, 232 * s, 5 * s, white, unit(1 - float(finish_ms) / kFlashMs));
    return;
  }
  const auto [stage, count, total] = progress;
  const auto done = std::min(count, total);
  task_progress(c, labels.phases[int(stage)], labels.wait, elapsed_ms, done, total);
  if (total) {
    char digits[80];
    std::snprintf(digits, sizeof digits, "%u / %u %s", done, total, labels.units[int(stage)]);
    caption(c, digits, 355, 30, body);
  }
  for (int i = 0; i < 3; ++i)
    caption(c, labels.explanation[i], 464 + i * 41, 29, muted);
  if (startup.banana) {
    caption(c, labels.cancel, 658, 30, body, art::bold);
    caption(c, labels.retry, 701, 28, muted);
  }
}

float Selection::frame(int selected, uint32_t now_ms) {
  constexpr uint32_t duration = 100;
  if (selected != row) {
    previous = row;
    row = selected;
    start_ms = now_ms;
  }
  const uint32_t elapsed = now_ms - start_ms;
  if (elapsed >= duration) previous = -1;
  if (!moving()) return 0;
  const float left = 1 - float(elapsed) / duration;
  return left * left;
}

text::Rect animate_pointer(const Canvas& c, Rows rows, int selected, int64_t elapsed_ms) {
  return pointer(c, rows, selected, elapsed_ms, 0);
}

Rows draw(const Canvas& c, const char* label, bool top, const Home* home,
          int64_t elapsed_ms, int paused_ms, int progress, int selected,
          int options_language, Selection* transition, const state_picture::Picture* thumbnail) {
  if (c.width < 2 || c.height < 2) return {};
  if (top) {
    background(c, true, {0, 0, c.width, c.height});
    if (home) title(c, *home, elapsed_ms * .001f);
    else message(c, latin(label), std::clamp(progress, -1, 100), options_language);
    return {};
  }
  fill(c, 0, 0, c.width, c.height, panel);
  const auto rows = actions(c, latin(label, selected >= 0), home, options_language,
                            selected, elapsed_ms, transition, 384, thumbnail);
  if (home && home->autostart) countdown(c, home_text(home->language), elapsed_ms, paused_ms);
  return rows;
}

void load_picture(const char* path, state_picture::Picture* out) {
  struct stat st{};
  if (!path || lstat(path, &st) || !S_ISREG(st.st_mode)) out->clear();
  else state_picture::read(path, out);
}

void preview(const Canvas& c, const char* label, const char* path) {
  state_picture::Picture picture;
  load_picture(path, &picture);
  if (picture.empty()) {
    draw(c, label, true, nullptr, 0, 0);
    return;
  }
  background(c, true, {0, 0, c.width, c.height});
  const auto content = latin(label);
  View caption = content;
  heading(c, take(caption, caption.find('\n')));
  if (caption.starts_with("\n")) caption.remove_prefix(1);
  const float s = c.height / 768.f, width = c.width - 108 * s;
  Font font{39 * s, art::bold};
  if (font.width(caption) > width) font.size *= width / font.width(caption);
  font.put(c, caption, c.width * .5f, 142 * s, white);
  const float scale = std::min(width / picture.w, 500 * s / picture.h);
  const int w = int(picture.w * scale), h = int(picture.h * scale);
  const int x0 = (c.width - w) / 2, y0 = int(454 * s) - h / 2;
  draw_picture(c, picture, x0, y0, w, h);
}

void guide(const Canvas& c, const char* header, const char* copy,
           const char* folder, const char* search, const char* note) {
  if (c.width < 2 || c.height < 2) return;
  background(c, true, {0, 0, c.width, c.height});
  heading(c, latin(header));
  const float s = c.height / 768.f, width = c.width - 164 * s;
  const Font font{31 * s};
  auto step = [&](View number, const char* text, float y) {
    font.put(c, number, 54 * s, y * s, steel, 0);
    const auto content = latin(text);
    auto lines = wrap(content, font, width);
    for (int i = 0; i < lines.count; ++i)
      font.put(c, lines.rows[i], 110 * s, (y + 43 * i) * s, white, 0);
  };
  step("1.", copy, 154);
  step("2.", search, 446);
  auto detail = [&](const char* text, Font style, int y, Color color) {
    auto value = latin(text);
    if (style.width(value) > width) style.size *= width / style.width(value);
    style.put(c, value, 110 * s, y * s, color, 0);
  };
  detail(folder, {36 * s, art::bold}, 341, steel);
  detail(note, {29 * s}, 678, muted);
}
}  // namespace launcher
