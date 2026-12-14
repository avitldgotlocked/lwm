#include "layout.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "bar.h"
#include "client.h"
#include "monitor.h"
#include "script.h"
#include "util.h"

static const char *g_names[LWM_LAYOUT_LAST] = {"floating", "tile", "bstack", "grid", "monocle"};
static int g_last_default = -1;

const char *lwm_layout_name(int l) {
  return l >= 0 && l < LWM_LAYOUT_LAST ? g_names[l] : "floating";
}

int lwm_layout_from_name(const char *s) {
  int i;
  if (lwm_strieq(s, "tiling") || lwm_strieq(s, "tiled")) {
    return LWM_LAYOUT_TILE;
  }
  for (i = 0; i < LWM_LAYOUT_LAST; i++) {
    if (lwm_strieq(s, g_names[i])) {
      return i;
    }
  }
  return -1;
}

void lwm_layouts_init(void) {
  int n = g_wm.cfg.ndesktops, i, old = g_wm.ndesk_state;
  int reset = g_last_default != g_wm.cfg.layout;

  if (n != old) {
    g_wm.desk_layout = lwm_xrealloc(g_wm.desk_layout, n * sizeof(int));
    g_wm.desk_ratio = lwm_xrealloc(g_wm.desk_ratio, n * sizeof(double));
    g_wm.desk_nmaster = lwm_xrealloc(g_wm.desk_nmaster, n * sizeof(int));
  }
  for (i = 0; i < n; i++) {
    if (reset || i >= old) {
      g_wm.desk_layout[i] = g_wm.cfg.layout;
      g_wm.desk_ratio[i] = g_wm.cfg.master_ratio;
      g_wm.desk_nmaster[i] = g_wm.cfg.master_count;
    }
  }
  g_wm.ndesk_state = n;
  g_last_default = g_wm.cfg.layout;
}

int lwm_layout_of(int desk) {
  return desk >= 0 && desk < g_wm.ndesk_state ? g_wm.desk_layout[desk] : LWM_LAYOUT_FLOATING;
}

int lwm_client_tileable(const lwm_client_t *c) {
  return !c->floating && !c->iconified && !c->fullscreen && !c->maximized && !c->sticky &&
         !c->skip_taskbar;
}

void lwm_layout_check(void) {
  int *dirty;
  int d;
  lwm_client_t *c;

  if (g_wm.ndesk_state <= 0) {
    return;
  }
  dirty = lwm_xcalloc(g_wm.ndesk_state, sizeof(*dirty));
  for (c = g_wm.clients; c; c = c->next) {
    int want;
    if (c->desktop < 0 || c->desktop >= g_wm.ndesk_state) {
      continue;
    }
    want = lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING && lwm_client_tileable(c);
    if (want != c->in_layout) {
      dirty[c->desktop] = 1;
    }
  }
  for (d = 0; d < g_wm.ndesk_state; d++) {
    if (dirty[d]) {
      lwm_arrange(d);
    }
  }
  free(dirty);
}

static void place(lwm_client_t *c, lwm_rect_t r) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c);
  int w = MAX(r.w - 2 * bw, 1), h = MAX(r.h - th - 2 * bw, 1);

  if (c->minw > 0) {
    w = MAX(w, c->minw);
  }
  if (c->minh > 0) {
    h = MAX(h, c->minh);
  }
  if (c->x == r.x && c->y == r.y && c->w == w && c->h == h && !c->shaded) {
    return;
  }
  c->shaded = 0;
  c->tiled = 0;
  c->x = r.x;
  c->y = r.y;
  c->w = w;
  c->h = h;
  lwm_client_configure(c);
}

static void split(lwm_client_t **v, int n, lwm_rect_t r, int gap, int vertical) {
  int i, total, pos;
  if (n <= 0) {
    return;
  }
  total = (vertical ? r.h : r.w) - gap * (n - 1);
  pos = vertical ? r.y : r.x;
  for (i = 0; i < n; i++) {
    int len = i == n - 1 ? (vertical ? r.y + r.h : r.x + r.w) - pos : total / n;
    lwm_rect_t s = r;
    if (vertical) {
      s.y = pos;
      s.h = len;
    } else {
      s.x = pos;
      s.w = len;
    }
    place(v[i], s);
    pos += len + gap;
  }
}

static void lay_tile(lwm_client_t **v, int n, lwm_rect_t a, int gap, double ratio, int nm,
                     int bottom) {
  int m = MIN(nm, n), s = n - m;
  lwm_rect_t mr = a, sr = a;

  if (m && s) {
    if (bottom) {
      mr.h = (int)((a.h - gap) * ratio);
      sr.y = a.y + mr.h + gap;
      sr.h = a.h - mr.h - gap;
    } else {
      mr.w = (int)((a.w - gap) * ratio);
      sr.x = a.x + mr.w + gap;
      sr.w = a.w - mr.w - gap;
    }
  }
  split(v, m, mr, gap, !bottom);
  split(v + m, s, sr, gap, !bottom);
}

static void lay_grid(lwm_client_t **v, int n, lwm_rect_t a, int gap) {
  int cols = (int)ceil(sqrt(n)), rows = (n + cols - 1) / cols, r, i = 0;
  int rh = (a.h - gap * (rows - 1)) / rows;

  for (r = 0; r < rows; r++) {
    int in_row = MIN(cols, n - i);
    lwm_rect_t row = {a.x, a.y + r * (rh + gap), a.w,
                      r == rows - 1 ? a.y + a.h - (a.y + r * (rh + gap)) : rh};
    split(v + i, in_row, row, gap, 0);
    i += in_row;
  }
}

static void arrange_monitor(int desk, int mon) {
  int layout = lwm_layout_of(desk), n = 0, gi = g_wm.cfg.gap_inner, go = g_wm.cfg.gap_outer;
  lwm_rect_t a = g_wm.mons[mon].work;
  lwm_client_t *c, **v;

  for (c = g_wm.clients; c; c = c->next) {
    n++;
  }
  v = lwm_xcalloc(MAX(n, 1), sizeof(*v));
  n = 0;
  for (c = g_wm.clients; c; c = c->next) {
    if (c->desktop != desk || lwm_client_monitor(c) != &g_wm.mons[mon]) {
      continue;
    }
    if (layout != LWM_LAYOUT_FLOATING && lwm_client_tileable(c)) {
      if (!c->in_layout) {
        c->float_geom = (lwm_rect_t){c->x, c->y, c->w, c->h};
        c->in_layout = 1;
      }
      v[n++] = c;
    } else if (c->in_layout) {
      c->in_layout = 0;
      if (layout == LWM_LAYOUT_FLOATING || c->floating) {
        c->x = c->float_geom.x;
        c->y = c->float_geom.y;
        c->w = c->float_geom.w;
        c->h = c->float_geom.h;
        if (!c->maximized && !c->fullscreen) {
          lwm_client_configure(c);
        }
      }
    }
  }
  if (n == 1 && g_wm.cfg.smart_gaps) {
    gi = go = 0;
  }
  a.x += go;
  a.y += go;
  a.w = MAX(a.w - 2 * go, 1);
  a.h = MAX(a.h - 2 * go, 1);
  switch (layout) {
  case LWM_LAYOUT_TILE:
    lay_tile(v, n, a, gi, g_wm.desk_ratio[desk], g_wm.desk_nmaster[desk], 0);
    break;
  case LWM_LAYOUT_BSTACK:
    lay_tile(v, n, a, gi, g_wm.desk_ratio[desk], g_wm.desk_nmaster[desk], 1);
    break;
  case LWM_LAYOUT_GRID:
    lay_grid(v, n, a, gi);
    break;
  case LWM_LAYOUT_MONOCLE:
    for (int i = 0; i < n; i++) {
      place(v[i], a);
    }
    break;
  default:
    break;
  }
  free(v);
}

void lwm_arrange(int desk) {
  int m;

  if (desk < 0 || desk >= g_wm.ndesk_state) {
    return;
  }
  for (m = 0; m < g_wm.nmons; m++) {
    arrange_monitor(desk, m);
  }
  if (lwm_layout_of(desk) == LWM_LAYOUT_MONOCLE && g_wm.focused && g_wm.focused->in_layout) {
    lwm_client_raise(g_wm.focused);
  } else {
    lwm_stack_apply();
  }
  lwm_bar_mark_dirty();
}

void lwm_arrange_all(void) {
  int d;
  for (d = 0; d < g_wm.ndesk_state; d++) {
    lwm_arrange(d);
  }
}

void lwm_layout_set(int desk, int layout) {
  if (desk < 0 || desk >= g_wm.ndesk_state || layout < 0 || layout >= LWM_LAYOUT_LAST) {
    return;
  }
  g_wm.desk_layout[desk] = layout;
  if (layout != LWM_LAYOUT_FLOATING) {
    g_wm.cfg.tile_layout = layout;
  }
  lwm_arrange(desk);
  lwm_script_emit("layout", NULL);
}

void lwm_layout_toggle_tiling(void) {
  int cur = lwm_layout_of(g_wm.desktop);
  lwm_layout_set(g_wm.desktop,
                 cur == LWM_LAYOUT_FLOATING ? g_wm.cfg.tile_layout : LWM_LAYOUT_FLOATING);
}

void lwm_layout_cycle(int dir) {
  int l = (lwm_layout_of(g_wm.desktop) + dir + LWM_LAYOUT_LAST) % LWM_LAYOUT_LAST;
  lwm_layout_set(g_wm.desktop, l);
}

void lwm_client_set_floating(lwm_client_t *c, int on) {
  c->float_pref = on;
  if (c->floating == on) {
    return;
  }
  c->floating = on;
  lwm_arrange(c->desktop);
  if (on && !c->in_layout) {
    lwm_client_raise(c);
  }
}

void lwm_client_set_titlebar(lwm_client_t *c, int on) {
  c->titlebar = on;
  lwm_client_update_frame_extents(c);
  lwm_client_configure(c);
  if (c->in_layout) {
    lwm_arrange(c->desktop);
  }
}

int lwm_dir_from_name(const char *s) {
  if (!s) {
    return 0;
  }
  if (lwm_strieq(s, "left") || lwm_strieq(s, "h") || lwm_strieq(s, "west")) {
    return LWM_DIR_W;
  }
  if (lwm_strieq(s, "right") || lwm_strieq(s, "l") || lwm_strieq(s, "east")) {
    return LWM_DIR_E;
  }
  if (lwm_strieq(s, "up") || lwm_strieq(s, "k") || lwm_strieq(s, "north")) {
    return LWM_DIR_N;
  }
  if (lwm_strieq(s, "down") || lwm_strieq(s, "j") || lwm_strieq(s, "south")) {
    return LWM_DIR_S;
  }
  return 0;
}

static lwm_client_t *neighbor(lwm_client_t *from, int dir, int tiled_only) {
  int fw, fh, cx, cy;
  long best = -1;
  lwm_client_t *c, *pick = NULL;

  if (from) {
    lwm_client_frame_size(from, &fw, &fh);
    cx = from->x + fw / 2;
    cy = from->y + fh / 2;
  } else {
    lwm_pointer_position(&cx, &cy);
  }
  for (c = g_wm.clients; c; c = c->next) {
    int ow, oh, ox, oy;
    long along, side, score;
    if (c == from || !lwm_client_visible(c) || (tiled_only && !c->in_layout)) {
      continue;
    }
    lwm_client_frame_size(c, &ow, &oh);
    ox = c->x + ow / 2;
    oy = c->y + oh / 2;
    switch (dir) {
    case LWM_DIR_W:
      along = cx - ox;
      side = labs(oy - cy);
      break;
    case LWM_DIR_E:
      along = ox - cx;
      side = labs(oy - cy);
      break;
    case LWM_DIR_N:
      along = cy - oy;
      side = labs(ox - cx);
      break;
    default:
      along = oy - cy;
      side = labs(ox - cx);
      break;
    }
    if (along <= 0) {
      continue;
    }
    score = along + 2 * side;
    if (best < 0 || score < best) {
      best = score;
      pick = c;
    }
  }
  return pick;
}

void lwm_focus_dir(int dir) {
  lwm_client_t *c = neighbor(g_wm.focused, dir, 0);
  if (c) {
    lwm_client_raise(c);
    lwm_client_focus(c);
  }
}

void lwm_move_dir(lwm_client_t *c, int dir) {
  int step = g_wm.cfg.move_step;
  lwm_client_t *o;

  if (!c) {
    return;
  }
  if (c->in_layout) {
    if ((o = neighbor(c, dir, 1))) {
      lwm_clients_swap(c, o);
      lwm_arrange(c->desktop);
    }
    return;
  }
  if (c->fullscreen || c->maximized) {
    return;
  }
  lwm_client_move(c,
                  c->x + (dir == LWM_DIR_W   ? -step
                          : dir == LWM_DIR_E ? step
                                             : 0),
                  c->y + (dir == LWM_DIR_N   ? -step
                          : dir == LWM_DIR_S ? step
                                             : 0));
  lwm_bar_mark_dirty();
}

void lwm_resize_dir(lwm_client_t *c, int dir) {
  int step = g_wm.cfg.resize_step, w, h;

  if (!c) {
    return;
  }
  if (c->in_layout) {
    int d = c->desktop;
    g_wm.desk_ratio[d] = CLAMP(
        g_wm.desk_ratio[d] + (dir == LWM_DIR_W || dir == LWM_DIR_N ? -0.05 : 0.05), 0.1, 0.9);
    lwm_arrange(d);
    return;
  }
  if (c->fullscreen) {
    return;
  }
  if (c->maximized || c->tiled) {
    c->maximized = c->tiled = 0;
  }
  w = c->w + (dir == LWM_DIR_W ? -step : dir == LWM_DIR_E ? step : 0);
  h = c->h + (dir == LWM_DIR_N ? -step : dir == LWM_DIR_S ? step : 0);
  lwm_client_apply_size_hints(c, &w, &h);
  c->w = w;
  c->h = h;
  lwm_client_configure(c);
}

void lwm_layout_zoom(lwm_client_t *c) {
  lwm_client_t *first = NULL, *o;
  if (!c || !c->in_layout) {
    return;
  }
  for (o = g_wm.clients; o; o = o->next) {
    if (o->in_layout && o->desktop == c->desktop &&
        lwm_client_monitor(o) == lwm_client_monitor(c)) {
      first = o;
      break;
    }
  }
  if (first == c) {
    for (o = c->next; o; o = o->next) {
      if (o->in_layout && o->desktop == c->desktop &&
          lwm_client_monitor(o) == lwm_client_monitor(c)) {
        first = o;
        break;
      }
    }
  }
  if (first && first != c) {
    lwm_clients_swap(c, first);
    lwm_arrange(c->desktop);
    lwm_client_focus(c);
  }
}

void lwm_layout_gaps(int delta) {
  g_wm.cfg.gap_inner = CLAMP(g_wm.cfg.gap_inner + delta, 0, 200);
  g_wm.cfg.gap_outer = CLAMP(g_wm.cfg.gap_outer + delta, 0, 200);
  lwm_arrange_all();
}

void lwm_layout_master_count(int delta) {
  int d = g_wm.desktop;
  g_wm.desk_nmaster[d] = CLAMP(g_wm.desk_nmaster[d] + delta, 0, 16);
  lwm_arrange(d);
}
