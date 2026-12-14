#include "frame.h"

#include <string.h>

#include "client.h"
#include "draw.h"
#include "theme.h"
#include "util.h"

typedef struct {
  int n;
  lwm_rect_t r[2 * LWM_MAX_BUTTONS];
  lwm_button_type_t type[2 * LWM_MAX_BUTTONS];
  int text_x0, text_x1;
} layout_t;

static void layout_title(const lwm_client_t *c, layout_t *l) {
  const lwm_theme_t *t = &g_wm.theme;
  int th = lwm_client_th(c), tw = c->w;
  int bs = MIN(t->button_size, th);
  int margin = (th - bs) / 2, x, i;
  const lwm_frame_style_t *fs = c->fs;
  int nleft = fs && fs->nleft >= 0 ? fs->nleft : t->nbuttons_left;
  int nright = fs && fs->nright >= 0 ? fs->nright : t->nbuttons_right;
#define LEFT(i) (fs && fs->nleft >= 0 ? (lwm_button_type_t)fs->left[i] : t->buttons_left[i])
#define RIGHT(i) (fs && fs->nright >= 0 ? (lwm_button_type_t)fs->right[i] : t->buttons_right[i])

  memset(l, 0, sizeof(*l));
  l->text_x0 = 0;
  l->text_x1 = tw;
  if (th <= 0 || bs <= 0) {
    return;
  }

  x = margin;
  for (i = 0; i < nleft; i++) {
    if (x + bs > tw) {
      break;
    }
    l->r[l->n] = (lwm_rect_t){x, margin, bs, bs};
    l->type[l->n++] = LEFT(i);
    x += bs + t->button_spacing;
  }
  l->text_x0 = x;

  x = tw - margin - bs;
  for (i = nright - 1; i >= 0; i--) {
    if (x < l->text_x0) {
      break;
    }
    l->r[l->n] = (lwm_rect_t){x, margin, bs, bs};
    l->type[l->n++] = RIGHT(i);
    x -= bs + t->button_spacing;
  }
  l->text_x1 = x + bs;
#undef LEFT
#undef RIGHT
}

static const lwm_client_t *g_painting;

static const lwm_color_t *col(int c) {
  static const lwm_color_t black = {0, 0, 0, 1};
  if (g_painting && g_painting->fs && (g_painting->fs->colors_set & (1u << c))) {
    return &g_painting->fs->color[c];
  }
  return g_wm.theme.color_ok[c] ? &g_wm.theme.color[c] : &black;
}

static int col_ok(int c) {
  return (g_painting && g_painting->fs && (g_painting->fs->colors_set & (1u << c))) ||
         g_wm.theme.color_ok[c];
}

static void bevel_colors(int active, const lwm_color_t *base, lwm_color_t *hi, lwm_color_t *sh) {
  int hc = active ? LWM_COL_ACTIVE_HILIGHT : LWM_COL_INACTIVE_HILIGHT;
  int sc = active ? LWM_COL_ACTIVE_SHADOW : LWM_COL_INACTIVE_SHADOW;
  lwm_color_t dhi, dsh;
  lwm_bevel_derive(base, &dhi, &dsh);
  *hi = col_ok(hc) ? *col(hc) : dhi;
  *sh = col_ok(sc) ? *col(sc) : dsh;
}

static void glyph_box(cairo_t *cr, double x, double y, double w, double h, const lwm_color_t *hi,
                      const lwm_color_t *sh, int sunken) {
  lwm_draw_bevel(cr, (int)x, (int)y, (int)w, (int)h, 1, hi, sh, sunken);
}

static void draw_button(cairo_t *cr, lwm_button_type_t type, lwm_rect_t r, int active, int hover,
                        int pressed, const lwm_client_t *c) {
  const lwm_theme_t *t = &g_wm.theme;
  const lwm_color_t *tbg = col(active ? LWM_COL_ACTIVE_TITLE_BG : LWM_COL_INACTIVE_TITLE_BG);
  int fg = hover && !t->buttons_raised ? LWM_COL_BUTTON_HOVER_FG
           : active                    ? LWM_COL_ACTIVE_BUTTON_FG
                                       : LWM_COL_INACTIVE_BUTTON_FG;
  double lw = t->button_line_width, p = MAX(r.w / 4.0, lw);
  double x0 = r.x + p, y0 = r.y + p, x1 = r.x + r.w - p, y1 = r.y + r.h - p;
  double mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
  lwm_color_t hi, sh;
  int on = (type == LWM_BTN_MAXIMIZE && c->maximized) || (type == LWM_BTN_STICK && c->sticky) ||
           (type == LWM_BTN_SHADE && c->shaded);

  if (t->buttons_raised) {
    lwm_color_t face = hover ? lwm_color_shade(tbg, 0.15) : *tbg;
    if (type == LWM_BTN_CLOSE && hover && col_ok(LWM_COL_CLOSE_HOVER_BG)) {
      face = *col(LWM_COL_CLOSE_HOVER_BG);
    }
    lwm_draw_rect(cr, &face, r.x, r.y, r.w, r.h);
    bevel_colors(active, &face, &hi, &sh);
    lwm_draw_bevel(cr, r.x, r.y, r.w, r.h, 1, &hi, &sh, pressed);
    if (pressed) {
      x0 += 1;
      x1 += 1;
      y0 += 1;
      y1 += 1;
      mx += 1;
      my += 1;
    }
  } else if (hover || pressed) {
    lwm_set_color(cr,
                  col(type == LWM_BTN_CLOSE ? LWM_COL_CLOSE_HOVER_BG : LWM_COL_BUTTON_HOVER_BG));
    lwm_draw_rounded_path(cr, r.x, r.y, r.w, r.h, r.w / 4.0);
    cairo_fill(cr);
  }
  bevel_colors(active, tbg, &hi, &sh);
  lwm_set_color(cr, col(fg));
  cairo_set_line_width(cr, lw);
  cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
  cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);

  switch (type) {
  case LWM_BTN_CLOSE:
    cairo_move_to(cr, x0, y0);
    cairo_line_to(cr, x1, y1);
    cairo_move_to(cr, x0, y1);
    cairo_line_to(cr, x1, y0);
    cairo_stroke(cr);
    break;
  case LWM_BTN_MAXIMIZE:
    if (t->buttons_raised) {
      glyph_box(cr, x0, y0, x1 - x0, y1 - y0, &hi, &sh, on);
    } else if (on) {
      double o = MAX((x1 - x0) / 4, lw + 1);
      cairo_rectangle(cr, x0 + o, y0, x1 - x0 - o, y1 - y0 - o);
      cairo_stroke(cr);
      lwm_set_color(cr, hover ? col(LWM_COL_BUTTON_HOVER_BG) : tbg);
      cairo_rectangle(cr, x0, y0 + o, x1 - x0 - o, y1 - y0 - o);
      cairo_fill_preserve(cr);
      lwm_set_color(cr, col(fg));
      cairo_stroke(cr);
    } else {
      cairo_rectangle(cr, x0, y0, x1 - x0, y1 - y0);
      cairo_stroke(cr);
    }
    break;
  case LWM_BTN_ICONIFY:
    if (t->buttons_raised) {
      double s = MAX((x1 - x0) / 2.5, 3);
      glyph_box(cr, mx - s / 2, my - s / 2, s, s, &hi, &sh, 0);
    } else {
      cairo_move_to(cr, x0, y1);
      cairo_line_to(cr, x1, y1);
      cairo_stroke(cr);
    }
    break;
  case LWM_BTN_MENU:
    if (t->buttons_raised) {
      double h = MAX((y1 - y0) / 3.5, 3);
      glyph_box(cr, x0, my - h / 2, x1 - x0, h, &hi, &sh, 0);
    } else {
      double gap = (y1 - y0) / 3;
      for (int i = 0; i < 3; i++) {
        cairo_move_to(cr, x0, y0 + i * gap + lw / 2);
        cairo_line_to(cr, x1, y0 + i * gap + lw / 2);
      }
      cairo_stroke(cr);
    }
    break;
  case LWM_BTN_STICK:
    cairo_arc(cr, mx, my, (x1 - x0) / 3, 0, 2 * 3.14159265);
    if (on) {
      cairo_fill(cr);
    } else {
      cairo_stroke(cr);
    }
    break;
  case LWM_BTN_SHADE:
    cairo_move_to(cr, x0, y0);
    cairo_line_to(cr, x1, y0);
    cairo_move_to(cr, x0, on ? y0 + lw * 2 : y1);
    cairo_line_to(cr, mx, on ? y1 : my + lw);
    cairo_line_to(cr, x1, on ? y0 + lw * 2 : y1);
    cairo_stroke(cr);
    break;
  default:
    break;
  }
}

static void paint_frame(cairo_t *cr, lwm_client_t *c, int fw, int fh) {
  const lwm_theme_t *t = &g_wm.theme;
  int active = c == g_wm.focused;
  int bw = lwm_client_bw(c), th = lwm_client_th(c), i;
  int bg = active ? LWM_COL_ACTIVE_TITLE_BG : LWM_COL_INACTIVE_TITLE_BG;
  int bg2 = active ? LWM_COL_ACTIVE_TITLE_BG2 : LWM_COL_INACTIVE_TITLE_BG2;
  int fg = active ? LWM_COL_ACTIVE_TITLE_FG : LWM_COL_INACTIVE_TITLE_FG;
  const lwm_color_t *border = col(active ? LWM_COL_ACTIVE_BORDER : LWM_COL_INACTIVE_BORDER);
  lwm_color_t hi, sh;
  layout_t l;

  g_painting = c;
  lwm_draw_rect(cr, border, 0, 0, fw, fh);
  if (t->relief && bw > 0) {
    int bv = MAX(MIN(t->bevel_width, bw / 2), 1);
    int inner_h = th + (c->shaded ? 0 : c->h);
    bevel_colors(active, border, &hi, &sh);
    lwm_draw_bevel(cr, 0, 0, fw, fh, bv, &hi, &sh, 0);
    if (bw > bv) {
      lwm_draw_bevel(cr, bw - bv, bw - bv, c->w + 2 * bv, inner_h + 2 * bv, bv, &hi, &sh, 1);
    }
    if (t->handles && bw >= 3) {
      int corner = MIN(MAX(th, 16) + bw, MIN(fw, fh) / 3);
      int xs[2] = {corner, fw - corner - 2}, ys[2] = {corner, fh - corner - 2};
      for (i = 0; i < 2; i++) {
        lwm_draw_rect(cr, &sh, xs[i], 0, 1, bw);
        lwm_draw_rect(cr, &hi, xs[i] + 1, 0, 1, bw);
        lwm_draw_rect(cr, &sh, xs[i], fh - bw, 1, bw);
        lwm_draw_rect(cr, &hi, xs[i] + 1, fh - bw, 1, bw);
        lwm_draw_rect(cr, &sh, 0, ys[i], bw, 1);
        lwm_draw_rect(cr, &hi, 0, ys[i] + 1, bw, 1);
        lwm_draw_rect(cr, &sh, fw - bw, ys[i], bw, 1);
        lwm_draw_rect(cr, &hi, fw - bw, ys[i] + 1, bw, 1);
      }
    }
  }
  if (th <= 0 || c->w <= 0) {
    return;
  }

  cairo_save(cr);
  cairo_translate(cr, bw, bw);
  cairo_rectangle(cr, 0, 0, c->w, th);
  cairo_clip(cr);
  if (col_ok(bg2)) {
    lwm_style_t s = {.set = LWM_SF_BG | LWM_SF_BG2, .bg = *col(bg), .bg2 = *col(bg2)};
    lwm_draw_box(cr, &s, 0, 0, c->w, th);
  } else {
    lwm_draw_rect(cr, col(bg), 0, 0, c->w, th);
  }
  if (t->title_image[active]) {
    lwm_style_t s = {.set = LWM_SF_IMAGE, .image = t->title_image[active], .image_tile = 1};
    lwm_draw_box(cr, &s, 0, 0, c->w, th);
  }
  if (t->relief) {
    bevel_colors(active, col(bg), &hi, &sh);
    lwm_draw_bevel(cr, 0, 0, c->w, th, 1, &hi, &sh, 0);
  }
  layout_title(c, &l);
  for (i = 0; i < l.n; i++) {
    draw_button(cr, l.type[i], l.r[i], active, c->hover == l.type[i], c->pressed == l.type[i], c);
  }
  if (c->title[0] && col_ok(fg)) {
    int pad = t->title_padding, x0 = l.text_x0 + pad, x1 = l.text_x1 - pad;
    if (t->title_align == LWM_ALIGN_CENTER) {
      int tw = lwm_text_size(t->font, c->title, 0, NULL), cx = (c->w - tw) / 2;
      if (cx >= x0 && cx + tw <= x1) {
        x0 = cx;
        x1 = cx + tw + 1;
      }
    }
    lwm_draw_text(cr, t->font, col(fg), x0, 0, x1 - x0, th, c->title, t->title_align, 0);
  }
  cairo_restore(cr);
}

void lwm_frame_draw(lwm_client_t *c) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c), fw, fh, i;
  lwm_rect_t strips[4];
  lwm_canvas_t cv;

  if (!c->decorated || c->fullscreen || !g_wm.theme.font) {
    return;
  }
  lwm_client_frame_size(c, &fw, &fh);
  strips[0] = (lwm_rect_t){0, 0, fw, bw + th};
  strips[1] = (lwm_rect_t){0, fh - bw, fw, bw};
  strips[2] = (lwm_rect_t){0, bw + th, bw, fh - 2 * bw - th};
  strips[3] = (lwm_rect_t){fw - bw, bw + th, bw, fh - 2 * bw - th};
  for (i = 0; i < 4; i++) {
    lwm_rect_t r = strips[i];
    if (r.w <= 0 || r.h <= 0 || !lwm_canvas_init_for(&cv, r.w, r.h, c->visual, c->depth)) {
      continue;
    }
    cairo_translate(cv.cr, -r.x, -r.y);
    paint_frame(cv.cr, c, fw, fh);
    lwm_canvas_blit(&cv, c->frame, 0, 0, r.w, r.h, r.x, r.y);
    lwm_canvas_free(&cv);
  }
}

lwm_frame_region_t lwm_frame_region(lwm_client_t *c, int x, int y, lwm_button_type_t *btn) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c), fw, fh, i;
  layout_t l;

  if (btn) {
    *btn = LWM_BTN_NONE;
  }
  lwm_client_frame_size(c, &fw, &fh);
  if (x < 0 || y < 0 || x >= fw || y >= fh) {
    return LWM_REG_NONE;
  }
  if (y >= bw && y < bw + th && x >= bw && x < fw - bw) {
    layout_title(c, &l);
    for (i = 0; i < l.n; i++) {
      lwm_rect_t r = l.r[i];
      if (x - bw >= r.x && x - bw < r.x + r.w && y - bw >= r.y && y - bw < r.y + r.h) {
        if (btn) {
          *btn = l.type[i];
        }
        return LWM_REG_BUTTON;
      }
    }
    return LWM_REG_TITLE;
  }
  if (x >= bw && x < fw - bw && y >= bw + th && y < fh - bw) {
    return LWM_REG_CLIENT;
  }
  return LWM_REG_BORDER;
}

int lwm_frame_resize_dir(lwm_client_t *c, int x, int y) {
  int fw, fh, d = 0;
  int corner = MAX(lwm_client_th(c), 16) + lwm_client_bw(c);

  lwm_client_frame_size(c, &fw, &fh);
  if (x < corner) {
    d |= LWM_DIR_W;
  } else if (x >= fw - corner) {
    d |= LWM_DIR_E;
  }
  if (y < corner) {
    d |= LWM_DIR_N;
  } else if (y >= fh - corner) {
    d |= LWM_DIR_S;
  }
  return d ? d : LWM_DIR_S | LWM_DIR_E;
}

static void set_cursor(lwm_client_t *c, Cursor cur) {
  if (c->cursor == cur) {
    return;
  }
  c->cursor = cur;
  XDefineCursor(g_wm.dpy, c->frame, cur);
}

void lwm_frame_hover(lwm_client_t *c, int x, int y) {
  lwm_button_type_t btn;
  lwm_frame_region_t r = lwm_frame_region(c, x, y, &btn);

  if (btn != c->hover) {
    c->hover = btn;
    lwm_frame_draw(c);
  }
  if (r == LWM_REG_BORDER && !c->maximized) {
    set_cursor(c, g_wm.cur_resize[lwm_frame_resize_dir(c, x, y)]);
  } else {
    set_cursor(c, g_wm.cur_normal);
  }
}

void lwm_frame_unhover(lwm_client_t *c) {
  if (c->hover != LWM_BTN_NONE) {
    c->hover = LWM_BTN_NONE;
    lwm_frame_draw(c);
  }
}
