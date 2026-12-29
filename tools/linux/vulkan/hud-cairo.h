#pragma once
// Host generator only. The Linux build uses the Cairo 2 runtime ABI,
// without installing development headers into the cross-toolchain.
extern "C" {
struct cairo_t;
int cairo_status(cairo_t *);
struct cairo_pattern_t;
struct cairo_surface_t;
cairo_surface_t *cairo_image_surface_create_for_data(unsigned char *, int, int, int, int);
void cairo_surface_flush(cairo_surface_t *);
void cairo_surface_destroy(cairo_surface_t *);
cairo_t *cairo_create(cairo_surface_t *);
void cairo_destroy(cairo_t *);
void cairo_scale(cairo_t *, double, double);
void cairo_translate(cairo_t *, double, double);
void cairo_rotate(cairo_t *, double);
void cairo_save(cairo_t *);
void cairo_restore(cairo_t *);
void cairo_set_source_rgba(cairo_t *, double, double, double, double);
void cairo_set_source(cairo_t *, cairo_pattern_t *);
void cairo_set_line_width(cairo_t *, double);
void cairo_set_line_join(cairo_t *, int);
void cairo_set_line_cap(cairo_t *, int);
void cairo_move_to(cairo_t *, double, double);
void cairo_line_to(cairo_t *, double, double);
void cairo_curve_to(cairo_t *, double, double, double, double, double, double);
void cairo_close_path(cairo_t *);
void cairo_rectangle(cairo_t *, double, double, double, double);
void cairo_set_fill_rule(cairo_t *, int);
void cairo_fill(cairo_t *);
void cairo_paint(cairo_t *);
void cairo_stroke(cairo_t *);
void cairo_stroke_preserve(cairo_t *);
void cairo_clip(cairo_t *);
void cairo_arc(cairo_t *, double, double, double, double, double);
cairo_pattern_t *cairo_pattern_create_linear(double, double, double, double);
cairo_pattern_t *cairo_pattern_create_radial(double, double, double, double, double, double);
void cairo_pattern_add_color_stop_rgba(cairo_pattern_t *, double, double, double, double, double);
void cairo_pattern_destroy(cairo_pattern_t *);
void cairo_select_font_face(cairo_t *, const char *, int, int);
void cairo_set_font_size(cairo_t *, double);
void cairo_text_path(cairo_t *, const char *);
void cairo_path_extents(cairo_t *, double *, double *, double *, double *);
void cairo_new_path(cairo_t *);
}
