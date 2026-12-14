#ifndef LWM_DRAW_H
#define LWM_DRAW_H

#include "lwm.h"

typedef struct {
  Pixmap pm;
  cairo_surface_t *sf;
  cairo_t *cr;
  int w, h, depth;
} lwm_canvas_t;

void lwm_draw_init(void);
void lwm_draw_cleanup(void);

int lwm_canvas_init(lwm_canvas_t *c, int w, int h);
int lwm_canvas_init_for(lwm_canvas_t *c, int w, int h, Visual *visual, int depth);
void lwm_canvas_blit(lwm_canvas_t *c, Drawable dst, int sx, int sy, int w, int h, int dx, int dy);
Pixmap lwm_canvas_steal(lwm_canvas_t *c);
void lwm_canvas_free(lwm_canvas_t *c);

int lwm_color_parse(const char *spec, lwm_color_t *out);
unsigned long lwm_color_pixel(const lwm_color_t *c);
void lwm_set_color(cairo_t *cr, const lwm_color_t *c);

void lwm_draw_rect(cairo_t *cr, const lwm_color_t *c, double x, double y, double w, double h);
void lwm_draw_rounded_path(cairo_t *cr, double x, double y, double w, double h, double r);
void lwm_draw_box(cairo_t *cr, const lwm_style_t *s, double x, double y, double w, double h);
lwm_color_t lwm_color_shade(const lwm_color_t *c, double amount);
void lwm_draw_bevel(cairo_t *cr, double x, double y, double w, double h, int width,
                    const lwm_color_t *hi, const lwm_color_t *sh, int sunken);
void lwm_style_bevel_colors(const lwm_style_t *s, lwm_color_t *hi, lwm_color_t *sh);
void lwm_bevel_derive(const lwm_color_t *base, lwm_color_t *hi, lwm_color_t *sh);

PangoFontDescription *lwm_font_load(const char *name);
int lwm_font_height(PangoFontDescription *fd);
int lwm_text_size(PangoFontDescription *fd, const char *text, int markup, int *h);
void lwm_draw_text(cairo_t *cr, PangoFontDescription *fd, const lwm_color_t *fg, int x, int y,
                   int w, int h, const char *text, int align, int markup);
void lwm_shape_rounded(Window w, int width, int height, int radius);
void lwm_draw_icon(cairo_t *cr, cairo_surface_t *icon, double x, double y, int size, double alpha);

#endif
