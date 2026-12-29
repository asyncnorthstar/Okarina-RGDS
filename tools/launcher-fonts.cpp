// Build the launcher masks from the same Cinzel and Geist faces as site/style.css.
// The device needs neither a font installation nor a rasterizer, even before
// Okarina.sh has unpacked its payload.
#include "linux/vulkan/hud-cairo.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

// The host runtime ABIs, as for the HUD generator. HarfBuzz positions the
// complete wordmark so its kerning survives conversion to a single mask.
extern "C" {
struct Face;
struct Library;
int FT_Init_FreeType(Library**);
int FT_Done_FreeType(Library*);
int FT_New_Face(Library*, const char*, long, Face**);
int FT_Set_Var_Design_Coordinates(Face*, unsigned, long*);
int FT_Set_Char_Size(Face*, long, long, unsigned, unsigned);
struct Font;
struct Buffer;
struct Info { unsigned glyph, mask, cluster, priv[2]; };
struct Position { int advance, dy, x, y, priv; };
Font* hb_ft_font_create_referenced(Face*);
void hb_ft_font_set_load_flags(Font*, int);
Buffer* hb_buffer_create();
void hb_buffer_add_codepoints(Buffer*, const unsigned*, int, unsigned, int);
void hb_buffer_guess_segment_properties(Buffer*);
void hb_shape(Font*, Buffer*, const void*, unsigned);
Info* hb_buffer_get_glyph_infos(Buffer*, unsigned*);
Position* hb_buffer_get_glyph_positions(Buffer*, unsigned*);
void hb_buffer_destroy(Buffer*);
void hb_font_destroy(Font*);
struct CairoFace;
struct Glyph { unsigned long id; double x, y; };
CairoFace* cairo_ft_font_face_create_for_ft_face(Face*, int);
void cairo_set_font_face(cairo_t*, CairoFace*);
void cairo_glyph_path(cairo_t*, const Glyph*, int);
void cairo_font_face_destroy(CairoFace*);
void cairo_debug_reset_static_data();
}

namespace {
[[noreturn]] void fail(const char* detail) {
  std::fprintf(stderr, "launcher-fonts: %s\n", detail);
  std::exit(1);
}

struct Mask {
  int x, y, w, h, advance;
  size_t offset;
};
std::vector<unsigned char> pixels;

// The same extents for both wordmark layers keep the glow on the letter edges.
Mask render(CairoFace* face, int em, Font* font, const unsigned* text, int length, bool rim = false) {
  Buffer* b = hb_buffer_create();
  hb_buffer_add_codepoints(b, text, length, 0, length);
  hb_buffer_guess_segment_properties(b);
  hb_shape(font, b, nullptr, 0);
  unsigned count = 0;
  auto* info = hb_buffer_get_glyph_infos(b, &count);
  auto* pos = hb_buffer_get_glyph_positions(b, nullptr);
  std::vector<Glyph> glyphs;
  int advance = 0;
  for (unsigned i = 0; i < count; ++i) {
    if (!info[i].glyph) fail("missing glyph");
    glyphs.push_back({info[i].glyph, (advance + pos[i].x) / 64., -pos[i].y / 64.});
    advance += pos[i].advance;
  }
  hb_buffer_destroy(b);
  if (!advance) fail("missing advance");

  // A8 needs a stride divisible by four. Place the baseline clear of the
  // edges before measuring the paths, including any negative bearings.
  constexpr int width = 1024, height = 256, origin = 32, baseline = 192;
  unsigned char alpha[width * height] = {};
  auto* surface = cairo_image_surface_create_for_data(alpha, 2, width, height, width);
  auto* c = cairo_create(surface);
  cairo_set_font_face(c, face);
  cairo_set_font_size(c, em);
  cairo_translate(c, origin, baseline);
  cairo_glyph_path(c, glyphs.data(), int(count));
  double l, t, r, bottom;
  cairo_path_extents(c, &l, &t, &r, &bottom);
  if (length > 1) {
    const double cx = std::ceil((r - l) / 2) + 4, cy = std::ceil((bottom - t) / 2) + 4;
    for (auto& g : glyphs) {
      g.x += cx - (l + r) / 2;
      g.y -= cy + (t + bottom) / 2;
    }
    cairo_new_path(c);
    cairo_glyph_path(c, glyphs.data(), int(count));
    l = bottom = 0;
    t = -2 * cy;
    r = 2 * cx;
  }
  if (rim) {
    cairo_set_line_width(c, 2.85);
    cairo_stroke_preserve(c);
  }
  cairo_fill(c);
  cairo_surface_flush(surface);
  if (cairo_status(c)) fail("could not rasterize glyph");
  int x = int(std::floor(l)), y = int(std::floor(t));
  int w = int(std::ceil(r)) - x, h = int(std::ceil(bottom)) - y;
  if (origin + x < 0 || origin + x + w > width || baseline + y < 0 || baseline + y + h > height)
    fail("glyph exceeds the host canvas");
  Mask result{x, y, w, h, advance, pixels.size()};
  for (int j = 0; j < h; ++j) {
    auto* row = alpha + (baseline + y + j) * width + origin + x;
    pixels.insert(pixels.end(), row, row + w);
  }
  cairo_destroy(c);
  cairo_surface_destroy(surface);
  return result;
}

void generate(Library* library, const char* path, int weight, int em, Mask* masks) {
  Face* face;
  long axis = weight * 65536L;
  if (FT_New_Face(library, path, 0, &face) ||
      (weight && FT_Set_Var_Design_Coordinates(face, 1, &axis)) ||
      FT_Set_Char_Size(face, 0, 64 * em, 72, 72)) fail(path);
  constexpr int no_hinting = 2;
  auto* font = hb_ft_font_create_referenced(face);
  hb_ft_font_set_load_flags(font, no_hinting);
  auto* cairo = cairo_ft_font_face_create_for_ft_face(face, no_hinting);
  if (weight) {
    // The bundled Latin subset covers printable ASCII and Latin-1 except soft hyphen.
    for (unsigned i = 32; i < 256; ++i)
      if (i <= 126 || (i >= 160 && i != 173)) masks[i] = render(cairo, em, font, &i, 1);
  } else {
    constexpr unsigned word[] = {'O', 'k', 'a', 'r', 'i', 'n', 'a'};
    masks[0] = render(cairo, em, font, word, 7);
    masks[1] = render(cairo, em, font, word, 7, true);
  }
  cairo_font_face_destroy(cairo);
  hb_font_destroy(font);
}

void emit(const Mask& m) {
  if (!m.advance) std::printf("{}");
  else std::printf("{%d,%d,%d,%d,%d,coverage+%zu}", m.x, m.y, m.w, m.h, m.advance, m.offset);
}
}  // namespace

int main() {
  Library* library;
  if (FT_Init_FreeType(&library)) fail("cannot start FreeType");
  Mask logo[2], regular[256]{}, bold[256]{};
  generate(library, "site/fonts/cinzel-700-latin.woff2", 0, 162, logo);
  generate(library, "site/fonts/geist-latin.woff2", 400, 56, regular);
  generate(library, "site/fonts/geist-latin.woff2", 600, 56, bold);
  // Release Cairo's cached scaled fonts before FreeType frees the library and its faces.
  cairo_debug_reset_static_data();
  FT_Done_FreeType(library);
  std::puts("// Generated by tools/launcher-fonts.cpp. Advance is in 1/64 pixels.\n"
            "namespace launcher::art {\n"
            "struct Mask { int x,y,w,h,advance; const unsigned char* pixels; };\n"
            "constexpr unsigned char coverage[] =");
  for (size_t i = 0; i < pixels.size(); ++i) {
    if (i % 32 == 0) std::putchar('"');
    std::printf("\\x%02x", unsigned(pixels[i]));
    if (i % 32 == 31 || i + 1 == pixels.size()) std::puts("\"");
  }
  std::printf(";\nconstexpr Mask logo = ");
  emit(logo[0]);
  std::printf(";\nconstexpr Mask rim = ");
  emit(logo[1]);
  for (const auto* masks : {regular, bold}) {
    std::printf(";\nconstexpr Mask %s[256] = {\n", masks == regular ? "regular" : "bold");
    for (int i = 0; i < 256; ++i) {
      emit(masks[i]);
      std::puts(",");
    }
    std::putchar('}');
  }
  std::puts(";\n}");
  return std::fflush(stdout) != 0 || std::ferror(stdout);
}
