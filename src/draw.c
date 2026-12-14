#include "draw.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <cairo-xlib.h>
#include <X11/extensions/shape.h>
#include <pango/pangocairo.h>

#include "icon.h"
#include "theme.h"
#include "util.h"

static GC g_gc_other;
static int g_gc_other_depth;

void lwm_draw_init(void) {
  PangoFontMap *fm = pango_cairo_font_map_get_default();
  cairo_font_options_t *fo;
  char *dpi_s;
  double dpi = 96.0;

  g_wm.pango = pango_font_map_create_context(fm);
  if ((dpi_s = XGetDefault(g_wm.dpy, "Xft", "dpi")) && atof(dpi_s) > 0) {
    dpi = atof(dpi_s);
  }
  pango_cairo_context_set_resolution(g_wm.pango, dpi);
  fo = cairo_font_options_create();
  cairo_font_options_set_antialias(fo, CAIRO_ANTIALIAS_GRAY);
  cairo_font_options_set_hint_style(fo, CAIRO_HINT_STYLE_SLIGHT);
  cairo_font_options_set_hint_metrics(fo, CAIRO_HINT_METRICS_ON);
  pango_cairo_context_set_font_options(g_wm.pango, fo);
  cairo_font_options_destroy(fo);
}

void lwm_draw_cleanup(void) {
  if (g_wm.pango) {
    g_object_unref(g_wm.pango);
  }
  g_wm.pango = NULL;
  if (g_gc_other) {
    XFreeGC(g_wm.dpy, g_gc_other);
  }
  g_gc_other = NULL;
}

int lwm_canvas_init_for(lwm_canvas_t *c, int w, int h, Visual *visual, int depth) {
  memset(c, 0, sizeof(*c));
  if (w <= 0 || h <= 0) {
    return 0;
  }
  c->w = w;
  c->h = h;
  c->depth = depth;
  c->pm = XCreatePixmap(g_wm.dpy, g_wm.root, w, h, depth);
  c->sf = cairo_xlib_surface_create(g_wm.dpy, c->pm, visual, w, h);
  c->cr = cairo_create(c->sf);
  if (depth != g_wm.depth) {
    cairo_set_source_rgba(c->cr, 0, 0, 0, 1);
    cairo_paint(c->cr);
  }
  return 1;
}

int lwm_canvas_init(lwm_canvas_t *c, int w, int h) {
  return lwm_canvas_init_for(c, w, h, g_wm.visual, g_wm.depth);
}

void lwm_canvas_blit(lwm_canvas_t *c, Drawable dst, int sx, int sy, int w, int h, int dx, int dy) {
  GC gc = g_wm.gc;
  cairo_surface_flush(c->sf);
  if (c->depth != g_wm.depth) {
    if (!g_gc_other || g_gc_other_depth != c->depth) {
      if (g_gc_other) {
        XFreeGC(g_wm.dpy, g_gc_other);
      }
      g_gc_other = XCreateGC(g_wm.dpy, c->pm, 0, NULL);
      g_gc_other_depth = c->depth;
    }
    gc = g_gc_other;
  }
  XCopyArea(g_wm.dpy, c->pm, dst, gc, sx, sy, w, h, dx, dy);
}

Pixmap lwm_canvas_steal(lwm_canvas_t *c) {
  Pixmap pm = c->pm;
  cairo_surface_flush(c->sf);
  cairo_destroy(c->cr);
  cairo_surface_destroy(c->sf);
  memset(c, 0, sizeof(*c));
  return pm;
}

void lwm_canvas_free(lwm_canvas_t *c) {
  if (!c->pm) {
    return;
  }
  XFreePixmap(g_wm.dpy, lwm_canvas_steal(c));
}

static int hexval(char ch) {
  if (ch >= '0' && ch <= '9') {
    return ch - '0';
  }
  if (ch >= 'a' && ch <= 'f') {
    return ch - 'a' + 10;
  }
  if (ch >= 'A' && ch <= 'F') {
    return ch - 'A' + 10;
  }
  return -1;
}

int lwm_color_parse(const char *spec, lwm_color_t *out) {
  XColor xc;
  size_t n, i;
  int v[8];

  if (!spec || !*spec) {
    return 0;
  }
  if (spec[0] == '$') {
    return lwm_theme_palette_get(&g_wm.theme, spec + 1, out);
  }
  if (spec[0] == '#') {
    n = strlen(spec + 1);
    if (n != 3 && n != 4 && n != 6 && n != 8) {
      return 0;
    }
    for (i = 0; i < n; i++) {
      if ((v[i] = hexval(spec[1 + i])) < 0) {
        return 0;
      }
    }
    if (n <= 4) {
      out->r = v[0] / 15.0;
      out->g = v[1] / 15.0;
      out->b = v[2] / 15.0;
      out->a = n == 4 ? v[3] / 15.0 : 1.0;
    } else {
      out->r = (v[0] * 16 + v[1]) / 255.0;
      out->g = (v[2] * 16 + v[3]) / 255.0;
      out->b = (v[4] * 16 + v[5]) / 255.0;
      out->a = n == 8 ? (v[6] * 16 + v[7]) / 255.0 : 1.0;
    }
    return 1;
  }
  if (!XParseColor(g_wm.dpy, g_wm.cmap, spec, &xc)) {
    return 0;
  }
  out->r = xc.red / 65535.0;
  out->g = xc.green / 65535.0;
  out->b = xc.blue / 65535.0;
  out->a = 1.0;
  return 1;
}

static unsigned long scale_mask(double v, unsigned long mask) {
  int shift = 0, bits = 0;
  unsigned long m = mask;
  if (!mask) {
    return 0;
  }
  while (!(m & 1)) {
    m >>= 1;
    shift++;
  }
  while (m & 1) {
    m >>= 1;
    bits++;
  }
  return ((unsigned long)lround(v * ((1ul << bits) - 1)) << shift) & mask;
}

unsigned long lwm_color_pixel(const lwm_color_t *c) {
  Visual *v = g_wm.visual;
  XColor xc;

  if (v->class == TrueColor || v->class == DirectColor) {
    return scale_mask(c->r, v->red_mask) | scale_mask(c->g, v->green_mask) |
           scale_mask(c->b, v->blue_mask);
  }
  xc.red = (unsigned short)(c->r * 65535);
  xc.green = (unsigned short)(c->g * 65535);
  xc.blue = (unsigned short)(c->b * 65535);
  xc.flags = DoRed | DoGreen | DoBlue;
  return XAllocColor(g_wm.dpy, g_wm.cmap, &xc) ? xc.pixel : BlackPixel(g_wm.dpy, g_wm.screen);
}

void lwm_set_color(cairo_t *cr, const lwm_color_t *c) {
  cairo_set_source_rgba(cr, c->r, c->g, c->b, c->a);
}

void lwm_draw_rect(cairo_t *cr, const lwm_color_t *c, double x, double y, double w, double h) {
  if (w <= 0 || h <= 0) {
    return;
  }
  lwm_set_color(cr, c);
  cairo_rectangle(cr, x, y, w, h);
  cairo_fill(cr);
}

void lwm_draw_rounded_path(cairo_t *cr, double x, double y, double w, double h, double r) {
  r = MIN(r, MIN(w, h) / 2);
  if (r <= 0) {
    cairo_rectangle(cr, x, y, w, h);
    return;
  }
  cairo_new_sub_path(cr);
  cairo_arc(cr, x + w - r, y + r, r, -M_PI / 2, 0);
  cairo_arc(cr, x + w - r, y + h - r, r, 0, M_PI / 2);
  cairo_arc(cr, x + r, y + h - r, r, M_PI / 2, M_PI);
  cairo_arc(cr, x + r, y + r, r, M_PI, 3 * M_PI / 2);
  cairo_close_path(cr);
}

lwm_color_t lwm_color_shade(const lwm_color_t *c, double amount) {
  lwm_color_t o = *c;
  if (amount >= 0) {
    o.r += (1 - o.r) * amount;
    o.g += (1 - o.g) * amount;
    o.b += (1 - o.b) * amount;
  } else {
    o.r *= 1 + amount;
    o.g *= 1 + amount;
    o.b *= 1 + amount;
  }
  return o;
}

void lwm_draw_bevel(cairo_t *cr, double x, double y, double w, double h, int width,
                    const lwm_color_t *hi, const lwm_color_t *sh, int sunken) {
  const lwm_color_t *tl = sunken ? sh : hi, *br = sunken ? hi : sh;
  int i;

  cairo_save(cr);
  cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
  for (i = 0; i < width && 2 * i < w && 2 * i < h; i++) {
    lwm_draw_rect(cr, tl, x + i, y + i, w - 2 * i, 1);
    lwm_draw_rect(cr, tl, x + i, y + i, 1, h - 2 * i);
    lwm_draw_rect(cr, br, x + i + 1, y + h - 1 - i, w - 2 * i - 1, 1);
    lwm_draw_rect(cr, br, x + w - 1 - i, y + i + 1, 1, h - 2 * i - 1);
  }
  cairo_restore(cr);
}

void lwm_bevel_derive(const lwm_color_t *base, lwm_color_t *hi, lwm_color_t *sh) {
  double lum = 0.2126 * base->r + 0.7152 * base->g + 0.0722 * base->b;
  double up = lum < 0.4 ? 0.12 + lum * 0.5 : 0.45;
  double down = lum < 0.4 ? -0.6 : -0.45;
  *hi = lwm_color_shade(base, up);
  *sh = lwm_color_shade(base, down);
  hi->a = sh->a = 1;
}

void lwm_style_bevel_colors(const lwm_style_t *s, lwm_color_t *hi, lwm_color_t *sh) {
  lwm_color_t base = (s->set & LWM_SF_BG) ? s->bg : (lwm_color_t){0.75, 0.75, 0.75, 1};
  base.a = 1;
  lwm_color_t dhi, dsh;
  lwm_bevel_derive(&base, &dhi, &dsh);
  *hi = (s->set & LWM_SF_HILIGHT) ? s->hilight : dhi;
  *sh = (s->set & LWM_SF_SHADOW) ? s->shadow : dsh;
}

void lwm_draw_box(cairo_t *cr, const lwm_style_t *s, double x, double y, double w, double h) {
  double bw = (s->set & LWM_SF_BORDER) ? s->border_width : 0;

  if (w <= 0 || h <= 0) {
    return;
  }
  cairo_save(cr);
  if (s->set & LWM_SF_BG) {
    lwm_draw_rounded_path(cr, x, y, w, h, s->radius);
    if (s->set & LWM_SF_BG2) {
      cairo_pattern_t *p = cairo_pattern_create_linear(0, y, 0, y + h);
      cairo_pattern_add_color_stop_rgba(p, 0, s->bg.r, s->bg.g, s->bg.b, s->bg.a);
      cairo_pattern_add_color_stop_rgba(p, 1, s->bg2.r, s->bg2.g, s->bg2.b, s->bg2.a);
      cairo_set_source(cr, p);
      cairo_fill(cr);
      cairo_pattern_destroy(p);
    } else {
      lwm_set_color(cr, &s->bg);
      cairo_fill(cr);
    }
  }
  if ((s->set & LWM_SF_IMAGE) && s->image) {
    cairo_surface_t *img = lwm_image_get(s->image);
    if (img) {
      int iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img);
      cairo_save(cr);
      lwm_draw_rounded_path(cr, x, y, w, h, s->radius);
      cairo_clip(cr);
      if (s->image_tile) {
        cairo_set_source_surface(cr, img, x, y);
        cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
      } else {
        double sc = MAX(w / iw, h / ih);
        cairo_translate(cr, x + (w - iw * sc) / 2, y + (h - ih * sc) / 2);
        cairo_scale(cr, sc, sc);
        cairo_set_source_surface(cr, img, 0, 0);
      }
      cairo_paint(cr);
      cairo_restore(cr);
    }
  }
  if (bw > 0) {
    lwm_draw_rounded_path(cr, x + bw / 2, y + bw / 2, w - bw, h - bw, MAX(s->radius - bw / 2, 0));
    lwm_set_color(cr, &s->border);
    cairo_set_line_width(cr, bw);
    cairo_stroke(cr);
  }
  cairo_restore(cr);
  if ((s->set & LWM_SF_RELIEF) && s->relief != LWM_RELIEF_FLAT) {
    lwm_color_t hi, sh;
    lwm_style_bevel_colors(s, &hi, &sh);
    lwm_draw_bevel(cr, x + bw, y + bw, w - 2 * bw, h - 2 * bw,
                   (s->set & LWM_SF_BEVEL) ? MAX(s->bevel, 1) : 1, &hi, &sh,
                   s->relief == LWM_RELIEF_SUNKEN);
  }
}

PangoFontDescription *lwm_font_load(const char *name) {
  PangoFontDescription *fd = pango_font_description_from_string(name && *name ? name : "Sans 10");
  if (!pango_font_description_get_family(fd)) {
    pango_font_description_set_family(fd, "Sans");
  }
  if (pango_font_description_get_size(fd) <= 0) {
    pango_font_description_set_size(fd, 10 * PANGO_SCALE);
  }
  return fd;
}

int lwm_font_height(PangoFontDescription *fd) {
  PangoFontMetrics *m = pango_context_get_metrics(g_wm.pango, fd, NULL);
  int h = (pango_font_metrics_get_ascent(m) + pango_font_metrics_get_descent(m)) / PANGO_SCALE;
  pango_font_metrics_unref(m);
  return h;
}

static PangoLayout *make_layout(PangoFontDescription *fd, const char *text, int markup) {
  PangoLayout *l = pango_layout_new(g_wm.pango);
  pango_layout_set_font_description(l, fd);
  if (markup) {
    pango_layout_set_markup(l, text, -1);
  } else {
    pango_layout_set_text(l, text, -1);
  }
  return l;
}

int lwm_text_size(PangoFontDescription *fd, const char *text, int markup, int *h) {
  PangoLayout *l;
  int w, hh;

  if (!text || !*text || !fd) {
    if (h) {
      *h = 0;
    }
    return 0;
  }
  l = make_layout(fd, text, markup);
  pango_layout_get_pixel_size(l, &w, &hh);
  g_object_unref(l);
  if (h) {
    *h = hh;
  }
  return w;
}

void lwm_draw_text(cairo_t *cr, PangoFontDescription *fd, const lwm_color_t *fg, int x, int y,
                   int w, int h, const char *text, int align, int markup) {
  PangoLayout *l;
  int tw, th;

  if (!text || !*text || w <= 0 || !fd) {
    return;
  }
  l = make_layout(fd, text, markup);
  pango_layout_set_width(l, w * PANGO_SCALE);
  pango_layout_set_ellipsize(l, align == LWM_ALIGN_RIGHT ? PANGO_ELLIPSIZE_START
                                                         : PANGO_ELLIPSIZE_END);
  pango_layout_set_alignment(l, align == LWM_ALIGN_LEFT    ? PANGO_ALIGN_LEFT
                                : align == LWM_ALIGN_RIGHT ? PANGO_ALIGN_RIGHT
                                                           : PANGO_ALIGN_CENTER);
  pango_layout_get_pixel_size(l, &tw, &th);
  cairo_save(cr);
  cairo_rectangle(cr, x, y, w, h);
  cairo_clip(cr);
  lwm_set_color(cr, fg);
  cairo_move_to(cr, x, y + (h - th) / 2);
  pango_cairo_show_layout(cr, l);
  cairo_restore(cr);
  g_object_unref(l);
}

void lwm_draw_icon(cairo_t *cr, cairo_surface_t *icon, double x, double y, int size, double alpha) {
  int iw, ih;
  double scale;

  if (!icon || size <= 0) {
    return;
  }
  iw = cairo_image_surface_get_width(icon);
  ih = cairo_image_surface_get_height(icon);
  if (iw <= 0 || ih <= 0) {
    return;
  }
  scale = (double)size / MAX(iw, ih);
  cairo_save(cr);
  cairo_translate(cr, x + (size - iw * scale) / 2, y + (size - ih * scale) / 2);
  cairo_scale(cr, scale, scale);
  cairo_set_source_surface(cr, icon, 0, 0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
  cairo_paint_with_alpha(cr, alpha);
  cairo_restore(cr);
}

void lwm_shape_rounded(Window w, int width, int height, int radius) {
  Pixmap mask;
  cairo_surface_t *sf;
  cairo_t *cr;

  if (radius <= 0) {
    XShapeCombineMask(g_wm.dpy, w, ShapeBounding, 0, 0, None, ShapeSet);
    return;
  }
  mask = XCreatePixmap(g_wm.dpy, w, width, height, 1);
  sf = cairo_xlib_surface_create_for_bitmap(g_wm.dpy, mask, ScreenOfDisplay(g_wm.dpy, g_wm.screen),
                                            width, height);
  cr = cairo_create(sf);
  cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
  cairo_set_operator(cr, CAIRO_OPERATOR_CLEAR);
  cairo_paint(cr);
  cairo_set_operator(cr, CAIRO_OPERATOR_SOURCE);
  cairo_set_source_rgba(cr, 1, 1, 1, 1);
  lwm_draw_rounded_path(cr, 0, 0, width, height, radius);
  cairo_fill(cr);
  cairo_destroy(cr);
  cairo_surface_destroy(sf);
  XShapeCombineMask(g_wm.dpy, w, ShapeBounding, 0, 0, mask, ShapeSet);
  XFreePixmap(g_wm.dpy, mask);
}
