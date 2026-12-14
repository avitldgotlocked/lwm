#include "bar.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "actions.h"
#include "client.h"
#include "monitor.h"
#include "draw.h"
#include "icon.h"
#include "script.h"
#include "systray.h"
#include "theme.h"
#include "ewmh.h"
#include "util.h"

#define NEVER ((long long)1 << 62)
#define ICON_GAP 6

static void widget_free(lwm_widget_t *w) {
  int i;
  free(w->text);
  free(w->format);
  free(w->style_name);
  lwm_style_clear(&w->style);
  lwm_style_clear(&w->rstyle);
  for (i = 0; i < w->napps; i++) {
    free(w->apps[i].name);
    free(w->apps[i].exec);
    free(w->apps[i].icon_name);
  }
  free(w->apps);
}

void lwm_bar_config_reset(void) {
  int i;
  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    widget_free(&g_wm.barcfg.widgets[i]);
  }
  for (i = 0; i < g_wm.barcfg.npanels; i++) {
    free(g_wm.barcfg.panels[i].style_name);
    lwm_style_clear(&g_wm.barcfg.panels[i].style);
    lwm_style_clear(&g_wm.barcfg.panels[i].rstyle);
  }
  free(g_wm.barcfg.panels);
  free(g_wm.barcfg.widgets);
  memset(&g_wm.barcfg, 0, sizeof(g_wm.barcfg));
}

lwm_panel_t *lwm_bar_add_panel(void) {
  lwm_panel_t *p;
  g_wm.barcfg.panels = lwm_xrealloc(g_wm.barcfg.panels,
                                    (g_wm.barcfg.npanels + 1) * sizeof(lwm_panel_t));
  p = &g_wm.barcfg.panels[g_wm.barcfg.npanels++];
  memset(p, 0, sizeof(*p));
  p->screen = -1;
  p->align = LWM_ALIGN_CENTER;
  p->margin_x = p->margin_y = -1;
  g_wm.barcfg.enabled = 1;
  return p;
}

int lwm_bar_add_widget(lwm_widget_type_t type, int section, int ref) {
  lwm_widget_t *w;

  g_wm.barcfg.widgets = lwm_xrealloc(g_wm.barcfg.widgets,
                                     (g_wm.barcfg.nwidgets + 1) * sizeof(lwm_widget_t));
  w = &g_wm.barcfg.widgets[g_wm.barcfg.nwidgets];
  memset(w, 0, sizeof(*w));
  w->type = type;
  w->panel = MAX(g_wm.barcfg.npanels - 1, 0);
  w->section = section;
  w->ref = ref;
  w->show_icons = w->show_titles = 1;
  if (type == LWM_W_CLOCK) {
    w->interval_ms = 1000;
  }
  return g_wm.barcfg.nwidgets++;
}

lwm_widget_t *lwm_bar_widget(int index) {
  return (index >= 0 && index < g_wm.barcfg.nwidgets) ? &g_wm.barcfg.widgets[index] : NULL;
}

void lwm_widget_add_app(lwm_widget_t *w, const char *name, const char *exec, const char *icon) {
  lwm_pinned_app_t *a;
  w->apps = lwm_xrealloc(w->apps, (w->napps + 1) * sizeof(*w->apps));
  a = &w->apps[w->napps++];
  memset(a, 0, sizeof(*a));
  a->name = lwm_xstrdup(name ? name : "");
  a->exec = lwm_xstrdup(exec ? exec : "");
  a->icon_name = lwm_xstrdup(icon ? icon : "");
}

static int set_dyn(lwm_color_t *dst, int *has, const char *spec) {
  lwm_color_t c;
  int want = spec && *spec && lwm_color_parse(spec, &c);

  if (spec && *spec && !want) {
    lwm_warn("widget: invalid color '%s'", spec);
  }
  if (want == *has && (!want || memcmp(&c, dst, sizeof(c)) == 0)) {
    return 0;
  }
  *has = want;
  if (want) {
    *dst = c;
  }
  return 1;
}

void lwm_widget_set_content(lwm_widget_t *w, const char *text, const char *fg, const char *bg) {
  int changed = 0;

  if (!text) {
    text = "";
  }
  if (!w->text || strcmp(w->text, text) != 0) {
    free(w->text);
    w->text = lwm_xstrdup(text);
    changed = 1;
  }
  changed |= set_dyn(&w->dyn_fg, &w->has_dyn_fg, fg);
  changed |= set_dyn(&w->dyn_bg, &w->has_dyn_bg, bg);
  if (changed) {
    lwm_bar_mark_dirty();
  }
}

void lwm_widget_refresh(int index) {
  lwm_widget_t *w = lwm_bar_widget(index);
  if (w) {
    w->next_update = 0;
  }
}

static void update_widget(lwm_widget_t *w) {
  char buf[256];
  time_t t;
  struct tm tm;

  switch (w->type) {
  case LWM_W_CLOCK:
    t = time(NULL);
    localtime_r(&t, &tm);
    if (!strftime(buf, sizeof(buf), w->format ? w->format : "%H:%M", &tm)) {
      buf[0] = '\0';
    }
    if (!w->text || strcmp(w->text, buf) != 0) {
      free(w->text);
      w->text = lwm_xstrdup(buf);
      lwm_bar_mark_dirty();
    }
    break;
  case LWM_W_LUA:
    lwm_script_widget_update(w);
    break;
  default:
    break;
  }
}

static void bar_set_hidden(lwm_bar_t *b, int hidden);

long long lwm_bars_tick(long long now) {
  long long next = -1;
  int i;

  if (!g_wm.barcfg.enabled) {
    return -1;
  }
  for (i = 0; i < g_wm.nbars; i++) {
    lwm_bar_t *b = &g_wm.bars[i];
    if (b->hide_at && b->hide_at <= now) {
      b->hide_at = 0;
      bar_set_hidden(b, 1);
    } else if (b->hide_at && (next < 0 || b->hide_at < next)) {
      next = b->hide_at;
    }
  }
  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    lwm_widget_t *w = &g_wm.barcfg.widgets[i];
    if (w->type != LWM_W_LUA && w->type != LWM_W_CLOCK) {
      continue;
    }
    if (w->next_update <= now) {
      update_widget(w);
      w->next_update = w->interval_ms > 0 ? now + w->interval_ms : NEVER;
    }
    if (w->next_update < NEVER && (next < 0 || w->next_update < next)) {
      next = w->next_update;
    }
  }
  return next;
}

#define AUTOHIDE_PEEK 2
#define AUTOHIDE_DELAY 500

static const lwm_style_t *panel_style(const lwm_panel_t *p) {
  return p->rstyle.fd ? &p->rstyle : &g_wm.theme.rstyles[LWM_ST_PANEL];
}

static int panel_height(const lwm_panel_t *p) {
  const lwm_style_t *s = panel_style(p);
  int h = p->height > 0 ? p->height : g_wm.theme.bar_height;
  if (!s->fd) {
    return 0;
  }
  return MAX(h, lwm_font_height(s->fd) + 2 * (s->pad_y + s->border_width) + 2);
}

static int margin_x(const lwm_panel_t *p) {
  return p->margin_x >= 0 ? p->margin_x : g_wm.theme.bar_margin_x;
}
static int margin_y(const lwm_panel_t *p) {
  return p->margin_y >= 0 ? p->margin_y : g_wm.theme.bar_margin_y;
}

static int panel_on(const lwm_panel_t *p, int mon) {
  return p->screen < 0 || p->screen == mon || (p->screen >= g_wm.nmons && mon == 0);
}

void lwm_bar_reserve(int mon, int *top, int *bottom) {
  int i;
  *top = *bottom = 0;
  if (!g_wm.barcfg.enabled || g_wm.bars_hidden) {
    return;
  }
  for (i = 0; i < g_wm.barcfg.npanels; i++) {
    lwm_panel_t *p = &g_wm.barcfg.panels[i];
    if (p->autohide || !panel_on(p, mon)) {
      continue;
    }
    *(p->top ? top : bottom) += panel_height(p) + margin_y(p);
  }
}

int lwm_bar_height(void) {
  int top, bottom;
  lwm_bar_reserve(0, &top, &bottom);
  return top + bottom;
}

void lwm_bar_mark_dirty(void) {
  g_wm.bar_dirty = 1;
}

void lwm_bars_destroy(void) {
  int i;
  for (i = 0; i < g_wm.nbars; i++) {
    XDestroyWindow(g_wm.dpy, g_wm.bars[i].win);
    if (g_wm.bars[i].pm) {
      XFreePixmap(g_wm.dpy, g_wm.bars[i].pm);
    }
    free(g_wm.bars[i].wx);
    free(g_wm.bars[i].ww);
    free(g_wm.bars[i].hits);
  }
  free(g_wm.bars);
  g_wm.bars = NULL;
  g_wm.nbars = 0;
}

static int tray_widget(void) {
  int i;
  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    if (g_wm.barcfg.widgets[i].type == LWM_W_SYSTRAY) {
      return i;
    }
  }
  return -1;
}

static int tray_monitor(void) {
  int i = tray_widget();
  return i < 0 ? -1 : CLAMP(g_wm.barcfg.widgets[i].screen, 0, g_wm.nmons - 1);
}

static int bar_has_tray(const lwm_bar_t *b) {
  int i = tray_widget();
  return i >= 0 && b->mon == tray_monitor() && b->panel == g_wm.barcfg.widgets[i].panel;
}

static lwm_rect_t panel_rect(const lwm_panel_t *p, int mon, int off) {
  lwm_rect_t g = g_wm.mons[mon].geom;
  int h = panel_height(p), w, x;

  w = p->width > 0 ? p->width : p->width_pct > 0 ? g.w * p->width_pct / 100 : g.w - 2 * margin_x(p);
  w = CLAMP(w, 16, g.w);
  switch (p->align) {
  case LWM_ALIGN_LEFT:
    x = g.x + margin_x(p);
    break;
  case LWM_ALIGN_RIGHT:
    x = g.x + g.w - w - margin_x(p);
    break;
  default:
    x = g.x + (g.w - w) / 2;
    break;
  }
  return (lwm_rect_t){x, p->top ? g.y + margin_y(p) + off : g.y + g.h - h - margin_y(p) - off, w,
                      h};
}

void lwm_bars_create(void) {
  XSetWindowAttributes wa;
  int i, h;

  lwm_bars_destroy();
  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    lwm_widget_t *w = &g_wm.barcfg.widgets[i];
    const lwm_style_t *base =
        &g_wm.theme.rstyles[w->type == LWM_W_SYSTRAY ? LWM_ST_TRAY : LWM_ST_WIDGET];
    const lwm_style_t *named = w->style_name ? lwm_theme_named_style(&g_wm.theme, w->style_name, 0)
                                             : NULL;
    lwm_style_t mid = {0};

    if (w->style_name && !named) {
      lwm_warn("bar: no style named '%s' in the theme", w->style_name);
    }
    if (named) {
      lwm_style_resolve(&mid, named, base, 0);
      lwm_style_resolve(&w->rstyle, &w->style, &mid, 0);
      lwm_style_clear(&mid);
    } else {
      lwm_style_resolve(&w->rstyle, &w->style, base, 0);
    }
    w->rstyle.fd = lwm_font_load(w->rstyle.font);
  }
  lwm_systray_enable(g_wm.barcfg.enabled && !g_wm.bars_hidden && tray_monitor() >= 0);
  if (!g_wm.barcfg.enabled || g_wm.bars_hidden) {
    return;
  }
  (void)h;

  for (i = 0; i < g_wm.barcfg.npanels; i++) {
    lwm_panel_t *p = &g_wm.barcfg.panels[i];
    const lwm_style_t *base = &g_wm.theme.rstyles[LWM_ST_PANEL];
    const lwm_style_t *named = p->style_name ? lwm_theme_named_style(&g_wm.theme, p->style_name, 0)
                                             : NULL;
    lwm_style_t mid = {0};
    if (named) {
      lwm_style_resolve(&mid, named, base, 0);
      lwm_style_resolve(&p->rstyle, &p->style, &mid, 0);
      lwm_style_clear(&mid);
    } else {
      lwm_style_resolve(&p->rstyle, &p->style, base, 0);
    }
    p->rstyle.fd = lwm_font_load(p->rstyle.font);
  }

  memset(&wa, 0, sizeof(wa));
  wa.override_redirect = True;
  wa.background_pixmap = None;
  wa.cursor = g_wm.cur_normal;

  g_wm.bars = lwm_xcalloc(g_wm.nmons * g_wm.barcfg.npanels + 1, sizeof(lwm_bar_t));
  for (int m = 0; m < g_wm.nmons; m++) {
    int off_top = 0, off_bottom = 0;
    for (i = 0; i < g_wm.barcfg.npanels; i++) {
      lwm_panel_t *p = &g_wm.barcfg.panels[i];
      lwm_bar_t *b;
      int *off = p->top ? &off_top : &off_bottom;
      if (!panel_on(p, m)) {
        continue;
      }
      b = &g_wm.bars[g_wm.nbars++];
      b->mon = m;
      b->panel = i;
      b->r = panel_rect(p, m, *off);
      if (!p->autohide) {
        *off += b->r.h + margin_y(p);
      }
      wa.event_mask = ButtonPressMask | (p->autohide ? EnterWindowMask | LeaveWindowMask : 0);
      b->win = XCreateWindow(g_wm.dpy, g_wm.root, b->r.x, b->r.y, b->r.w, b->r.h, 0, g_wm.depth,
                             InputOutput, g_wm.visual,
                             CWOverrideRedirect | CWBackPixmap | CWEventMask | CWCursor, &wa);
      lwm_ewmh_set_own_window(b->win, "lwm-bar", LWM_NET_WM_WINDOW_TYPE_DOCK);
      lwm_shape_rounded(b->win, b->r.w, b->r.h, panel_style(p)->radius);
      XMapRaised(g_wm.dpy, b->win);
      if (p->autohide) {
        bar_set_hidden(b, 1);
      }
    }
  }
  lwm_stack_apply();
  lwm_bar_mark_dirty();
}

void lwm_bars_raise(void) {
  lwm_stack_apply();
}

lwm_bar_t *lwm_bar_find(Window w) {
  int i;
  for (i = 0; i < g_wm.nbars; i++) {
    if (g_wm.bars[i].win == w) {
      return &g_wm.bars[i];
    }
  }
  return NULL;
}

typedef struct {
  int x0, x1, y, h, spacing;
} content_t;

static content_t content_area(lwm_bar_t *b) {
  const lwm_style_t *p = panel_style(&g_wm.barcfg.panels[b->panel]);
  int inset_x = p->pad_x + p->border_width, inset_y = p->pad_y + p->border_width;
  return (content_t){inset_x, b->r.w - inset_x, inset_y, MAX(b->r.h - 2 * inset_y, 1), p->spacing};
}

static int icon_size_for(const lwm_style_t *s, int h) {
  int avail = h - 2 * s->pad_y;
  return (s->set & LWM_SF_ICON_SIZE) && s->icon_size > 0 ? MIN(s->icon_size, h) : MAX(avail, 8);
}

static int error_width(lwm_bar_t *b) {
  const lwm_style_t *s = &g_wm.theme.rstyles[LWM_ST_ERROR];
  if (!g_wm.config_error) {
    return 0;
  }
  return MIN(lwm_text_size(s->fd, g_wm.config_error, 0, NULL) + 2 * s->pad_x, b->r.w / 2);
}

static int pager_width(lwm_bar_t *b, lwm_widget_t *w, int h);

static int widget_width(lwm_bar_t *b, lwm_widget_t *w, int h) {
  const lwm_style_t *s = &w->rstyle;
  int n, isz, tw;

  if (w->panel != b->panel) {
    return 0;
  }
  switch (w->type) {
  case LWM_W_SPACER:
    return w->width;
  case LWM_W_TASKBAR:
    return -1;
  case LWM_W_SYSTRAY:
    if (!bar_has_tray(b) || !(n = lwm_systray_count())) {
      return 0;
    }
    isz = icon_size_for(s, h);
    return n * isz + (n - 1) * s->spacing + 2 * s->pad_x;
  case LWM_W_PAGER:
    return pager_width(b, w, h);
  case LWM_W_LAUNCHERS:
    if (!(n = w->napps)) {
      return 0;
    }
    isz = icon_size_for(s, h);
    return n * isz + (n - 1) * s->spacing + 2 * s->pad_x;
  default:
    if (w->expand) {
      return -1;
    }
    if (!w->text || !*w->text) {
      return w->width;
    }
    tw = lwm_text_size(s->fd, w->text, w->markup, NULL);
    return MAX(tw + 2 * s->pad_x, w->width);
  }
}

static void layout(lwm_bar_t *b, content_t *ca) {
  int n = g_wm.barcfg.nwidgets, i, s, nflex = 0, used = 0, free_w, x, cx, nvis;
  int secw[3] = {0, 0, 0}, start = ca->x0, *fw;

  if (g_wm.config_error && b->panel == 0) {
    start += error_width(b) + ca->spacing;
  }
  b->wx = lwm_xrealloc(b->wx, MAX(n, 1) * sizeof(int));
  b->ww = lwm_xrealloc(b->ww, MAX(n, 1) * sizeof(int));
  fw = lwm_xcalloc(MAX(n, 1), sizeof(int));

  for (i = 0, nvis = 0; i < n; i++) {
    fw[i] = widget_width(b, &g_wm.barcfg.widgets[i], ca->h);
    if (fw[i] < 0) {
      nflex++;
    } else {
      used += fw[i];
    }
    if (fw[i] != 0) {
      nvis++;
    }
  }
  used += MAX(nvis - 1, 0) * ca->spacing;
  free_w = MAX(ca->x1 - start - used, 0);
  for (i = 0; i < n; i++) {
    if (fw[i] < 0) {
      fw[i] = free_w / nflex;
    }
    if (fw[i] > 0) {
      secw[g_wm.barcfg.widgets[i].section] += fw[i] + ca->spacing;
    }
  }
  for (s = 0; s < 3; s++) {
    secw[s] = MAX(secw[s] - ca->spacing, 0);
  }

  cx = start + secw[LWM_SEC_LEFT] + (secw[LWM_SEC_LEFT] ? ca->spacing : 0);
  if (nflex == 0) {
    int ideal = (b->r.w - secw[LWM_SEC_CENTER]) / 2;
    if (ideal >= cx && ideal + secw[LWM_SEC_CENTER] <= ca->x1 - secw[LWM_SEC_RIGHT]) {
      cx = ideal;
    }
  }
  for (s = 0; s < 3; s++) {
    x = s == LWM_SEC_LEFT ? start : s == LWM_SEC_CENTER ? cx : ca->x1 - secw[LWM_SEC_RIGHT];
    for (i = 0; i < n; i++) {
      if (g_wm.barcfg.widgets[i].section != s) {
        continue;
      }
      b->wx[i] = x;
      b->ww[i] = fw[i];
      if (fw[i] > 0) {
        x += fw[i] + ca->spacing;
      }
    }
  }
  free(fw);
}

static void add_hit(lwm_bar_t *b, int widget, int idx, Window c, int x, int w) {
  b->hits = lwm_xrealloc(b->hits, (b->nhits + 1) * sizeof(*b->hits));
  b->hits[b->nhits++] = (lwm_hit_item_t){widget, idx, c, x, w};
}

static int in_taskbar(const lwm_widget_t *wd, const lwm_client_t *c, int mon) {
  return !c->skip_taskbar && lwm_client_monitor(c) == &g_wm.mons[mon] &&
         (wd->all_desktops || lwm_client_on_desktop(c));
}

static void draw_taskbar(lwm_bar_t *b, cairo_t *cr, int wi, int x, int y, int w, int h) {
  lwm_widget_t *wd = &g_wm.barcfg.widgets[wi];
  const lwm_style_t *box = &wd->rstyle, *base = &g_wm.theme.rstyles[LWM_ST_TASK];
  int ix = x + box->pad_x, iy = y + box->pad_y, iw = w - 2 * box->pad_x, ih = h - 2 * box->pad_y;
  int n = 0, bw, gap = base->spacing;
  lwm_client_t *c;

  for (c = g_wm.clients; c; c = c->next) {
    if (in_taskbar(wd, c, b->mon)) {
      n++;
    }
  }
  if (n == 0 || iw <= 0 || ih <= 0) {
    return;
  }
  if (wd->show_titles) {
    bw = MIN(g_wm.theme.task_max_width, (iw - (n - 1) * gap) / n);
  } else {
    bw = icon_size_for(base, ih) + 2 * base->pad_x;
  }
  bw = MAX(bw, 12);

  for (c = g_wm.clients; c; c = c->next) {
    const lwm_style_t *s;
    int cx, avail, isz;
    cairo_surface_t *icon = NULL;

    if (!in_taskbar(wd, c, b->mon)) {
      continue;
    }
    if (ix + bw > x + w - box->pad_x) {
      break;
    }
    s = &g_wm.theme.rstyles[c->urgent && c != g_wm.focused              ? LWM_ST_TASK_URGENT
                            : c == g_wm.focused                         ? LWM_ST_TASK_ACTIVE
                            : c->iconified || !lwm_client_on_desktop(c) ? LWM_ST_TASK_ICONIC
                                                                        : LWM_ST_TASK];
    lwm_draw_box(cr, s, ix, iy, bw, ih);
    cx = ix + s->pad_x;
    avail = bw - 2 * s->pad_x;
    isz = MIN(icon_size_for(s, ih), avail);
    if (wd->show_icons && isz > 0 && (icon = lwm_client_icon(c, isz))) {
      int icx = wd->show_titles ? cx : ix + (bw - isz) / 2;
      lwm_draw_icon(cr, icon, icx, iy + (ih - isz) / 2, isz, c->iconified ? 0.5 : 1.0);
      cx += isz + ICON_GAP;
      avail -= isz + ICON_GAP;
    }
    if (wd->show_titles || !icon) {
      const char *label = c->title[0] ? c->title : c->res_class[0] ? c->res_class : "?";
      lwm_draw_text(cr, s->fd, &s->fg, cx, iy + s->pad_y, avail, ih - 2 * s->pad_y, label,
                    wd->show_titles ? LWM_ALIGN_LEFT : LWM_ALIGN_CENTER, 0);
    }
    add_hit(b, wi, 0, c->win, ix, bw);
    ix += bw + gap;
  }
}

static int pager_cell_width(lwm_bar_t *b, int h) {
  lwm_rect_t g = g_wm.mons[b->mon].geom;
  return MAX(h * g.w / MAX(g.h, 1), 8);
}

static int tag_width(int d, int h) {
  const lwm_style_t *ds =
      &g_wm.theme.rstyles[d == g_wm.desktop ? LWM_ST_PAGER_DESK_ACTIVE : LWM_ST_PAGER_DESK];
  int pad = ds->pad_x > 0 ? ds->pad_x : h / 3;
  return lwm_text_size(ds->fd, g_wm.cfg.desktop_names[d], 0, NULL) + 2 * pad;
}

static int pager_width(lwm_bar_t *b, lwm_widget_t *w, int h) {
  const lwm_style_t *s = &w->rstyle;
  int ch = h - 2 * s->pad_y, n = g_wm.cfg.ndesktops, d, total = 0;
  int sp = g_wm.theme.rstyles[LWM_ST_PAGER_DESK].spacing;
  if (w->tags) {
    for (d = 0; d < n; d++) {
      total += tag_width(d, ch);
    }
    return total + (n - 1) * sp + 2 * s->pad_x;
  }
  return n * pager_cell_width(b, ch) + (n - 1) * sp + 2 * s->pad_x;
}

static void tag_state(int d, int *occupied, int *has_focus) {
  lwm_client_t *c;
  *occupied = *has_focus = 0;
  for (c = g_wm.clients; c; c = c->next) {
    if (c->skip_pager || c->sticky || c->desktop != d) {
      continue;
    }
    *occupied = 1;
    *has_focus |= c == g_wm.focused;
  }
}

static void draw_tag_mark(cairo_t *cr, const lwm_style_t *ds, int marks, int d, int x, int y, int w,
                          int h) {
  int occupied, has_focus;
  double box = MAX(h / 6.0 + 1, 3), off = MAX(h / 9.0, 1);
  tag_state(d, &occupied, &has_focus);
  if (!occupied || marks == LWM_TAG_MARK_NONE || marks == LWM_TAG_MARK_BRIGHT) {
    return;
  }
  lwm_set_color(cr, &ds->fg);
  if (marks == LWM_TAG_MARK_DOT) {
    cairo_arc(cr, x + w / 2.0, y + h - MAX(h / 7.0, 2.5), MAX(h / 14.0, 1.5), 0, 2 * M_PI);
    cairo_fill(cr);
    return;
  }
  if (has_focus) {
    cairo_rectangle(cr, x + off, y + off, box, box);
    cairo_fill(cr);
  } else {
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, x + off + 0.5, y + off + 0.5, box - 1, box - 1);
    cairo_stroke(cr);
  }
}

static void draw_pager(lwm_bar_t *b, cairo_t *cr, int wi, int x, int y, int h) {
  lwm_widget_t *wd = &g_wm.barcfg.widgets[wi];
  const lwm_style_t *box = &wd->rstyle;
  const lwm_style_t *desk = &g_wm.theme.rstyles[LWM_ST_PAGER_DESK];
  lwm_rect_t g = g_wm.mons[b->mon].geom;
  int ch = h - 2 * box->pad_y, cw = pager_cell_width(b, ch), d, cx = x + box->pad_x;
  int cy = y + box->pad_y;
  double sx = (double)cw / MAX(g.w, 1), sy = (double)ch / MAX(g.h, 1);
  lwm_client_t *c;

  for (d = 0; d < g_wm.cfg.ndesktops; d++) {
    const lwm_style_t *ds =
        &g_wm.theme.rstyles[d == g_wm.desktop ? LWM_ST_PAGER_DESK_ACTIVE : LWM_ST_PAGER_DESK];
    if (wd->tags) {
      int tw = tag_width(d, ch);
      int occ, foc;
      const lwm_color_t *fg = &ds->fg;
      tag_state(d, &occ, &foc);
      if (wd->marks == LWM_TAG_MARK_BRIGHT && occ && d != g_wm.desktop) {
        fg = &box->fg;
      }
      lwm_draw_box(cr, ds, cx, cy, tw, ch);
      lwm_draw_text(cr, ds->fd, fg, cx, cy, tw, ch, g_wm.cfg.desktop_names[d], LWM_ALIGN_CENTER, 0);
      draw_tag_mark(cr, ds, wd->marks, d, cx, cy, tw, ch);
      add_hit(b, wi, d, None, cx, tw);
      cx += tw + desk->spacing;
      continue;
    }
    lwm_draw_box(cr, ds, cx, cy, cw, ch);
    if (wd->show_names) {
      lwm_draw_text(cr, ds->fd, &ds->fg, cx, cy, cw, ch, g_wm.cfg.desktop_names[d],
                    LWM_ALIGN_CENTER, 0);
    }
    cairo_save(cr);
    cairo_rectangle(cr, cx, cy, cw, ch);
    cairo_clip(cr);
    for (int pass = 0; pass < 2; pass++) {
      lwm_client_t *order[512];
      int n = 0, i;
      for (c = g_wm.stack; c && n < 512; c = c->snext) {
        order[n++] = c;
      }
      for (i = n - 1; i >= 0; i--) {
        int fw, fh;
        const lwm_style_t *ws;
        c = order[i];
        if (c->iconified || c->skip_pager || !(c->sticky || c->desktop == d) ||
            lwm_client_monitor(c) != &g_wm.mons[b->mon] || (pass == 1) != (c == g_wm.focused)) {
          continue;
        }
        lwm_client_frame_size(c, &fw, &fh);
        ws = &g_wm.theme
                  .rstyles[c == g_wm.focused ? LWM_ST_PAGER_WINDOW_ACTIVE : LWM_ST_PAGER_WINDOW];
        lwm_draw_box(cr, ws, cx + (c->x - g.x) * sx, cy + (c->y - g.y) * sy, MAX(fw * sx, 3),
                     MAX(fh * sy, 3));
      }
    }
    cairo_restore(cr);
    add_hit(b, wi, d, None, cx, cw);
    cx += cw + desk->spacing;
  }
}

static void draw_launchers(lwm_bar_t *b, cairo_t *cr, int wi, int x, int y, int w, int h) {
  lwm_widget_t *wd = &g_wm.barcfg.widgets[wi];
  const lwm_style_t *s = &wd->rstyle;
  int isz = icon_size_for(s, h), i, ix = x + s->pad_x;

  for (i = 0; i < wd->napps; i++) {
    lwm_pinned_app_t *a = &wd->apps[i];
    cairo_surface_t *icon = lwm_icon_lookup(a->icon_name, isz);
    if (icon) {
      lwm_draw_icon(cr, icon, ix, y + (h - isz) / 2, isz, 1.0);
    } else {
      char letter[8] = {0};
      lwm_style_t ph = {.set = LWM_SF_BG | LWM_SF_RADIUS,
                        .radius = isz / 4,
                        .bg = {s->fg.r, s->fg.g, s->fg.b, 0.2}};
      lwm_draw_box(cr, &ph, ix, y + (h - isz) / 2, isz, isz);
      letter[0] = a->name[0] ? a->name[0] : '?';
      lwm_draw_text(cr, s->fd, &s->fg, ix, y + (h - isz) / 2, isz, isz, letter, LWM_ALIGN_CENTER,
                    0);
    }
    add_hit(b, wi, i, None, ix, isz);
    ix += isz + s->spacing;
  }
  (void)w;
}

void lwm_bar_draw(lwm_bar_t *b) {
  const lwm_theme_t *t = &g_wm.theme;
  const lwm_style_t *panel = panel_style(&g_wm.barcfg.panels[b->panel]);
  content_t ca;
  lwm_canvas_t cv;
  Pixmap old;
  int i, tray_x = -1, tray_w = 0, tray_isz = 0, tray_sp = 0;

  if (!panel->fd || !lwm_canvas_init(&cv, b->r.w, b->r.h)) {
    return;
  }
  ca = content_area(b);
  layout(b, &ca);
  b->nhits = 0;

  lwm_draw_box(cv.cr, panel, 0, 0, b->r.w, b->r.h);
  if (g_wm.config_error && b->panel == 0) {
    const lwm_style_t *e = &t->rstyles[LWM_ST_ERROR];
    int ew = error_width(b);
    lwm_draw_box(cv.cr, e, ca.x0, ca.y, ew, ca.h);
    lwm_draw_text(cv.cr, e->fd, &e->fg, ca.x0 + e->pad_x, ca.y, ew - 2 * e->pad_x, ca.h,
                  g_wm.config_error, LWM_ALIGN_LEFT, 0);
  }

  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    lwm_widget_t *w = &g_wm.barcfg.widgets[i];
    lwm_style_t s = w->rstyle;
    int x = b->wx[i], ww = b->ww[i];

    if (ww <= 0 || w->panel != b->panel) {
      continue;
    }
    if (w->has_dyn_bg) {
      s.bg = w->dyn_bg;
      s.set = (s.set | LWM_SF_BG) & ~LWM_SF_BG2;
    }
    lwm_draw_box(cv.cr, &s, x, ca.y, ww, ca.h);
    switch (w->type) {
    case LWM_W_TASKBAR:
      draw_taskbar(b, cv.cr, i, x, ca.y, ww, ca.h);
      break;
    case LWM_W_LAUNCHERS:
      draw_launchers(b, cv.cr, i, x, ca.y, ww, ca.h);
      break;
    case LWM_W_PAGER:
      draw_pager(b, cv.cr, i, x, ca.y, ca.h);
      break;
    case LWM_W_SYSTRAY:
      tray_x = x + s.pad_x;
      tray_w = ww - 2 * s.pad_x;
      tray_isz = icon_size_for(&s, ca.h);
      tray_sp = s.spacing;
      break;
    case LWM_W_SPACER:
      break;
    default:
      if (w->text && *w->text) {
        lwm_draw_text(cv.cr, s.fd, w->has_dyn_fg ? &w->dyn_fg : &s.fg, x + s.pad_x, ca.y + s.pad_y,
                      ww - 2 * s.pad_x, ca.h - 2 * s.pad_y, w->text, w->align, w->markup);
      }
      break;
    }
  }

  old = b->pm;
  b->pm = lwm_canvas_steal(&cv);
  XSetWindowBackgroundPixmap(g_wm.dpy, b->win, b->pm);
  XClearWindow(g_wm.dpy, b->win);
  if (old) {
    XFreePixmap(g_wm.dpy, old);
  }

  if (bar_has_tray(b)) {
    if (tray_x >= 0 && tray_w > 0 && !b->hidden) {
      lwm_systray_place(b, tray_x, ca.y, tray_w, ca.h, tray_isz, tray_sp);
    } else {
      lwm_systray_hide();
    }
  }
}

void lwm_bars_redraw(void) {
  int i;
  if (!g_wm.bar_dirty) {
    return;
  }
  g_wm.bar_dirty = 0;
  for (i = 0; i < g_wm.nbars; i++) {
    lwm_bar_draw(&g_wm.bars[i]);
  }
}

static void task_default_click(lwm_client_t *c, unsigned int button) {
  switch (button) {
  case Button1:
    if (c->iconified) {
      lwm_client_deiconify(c);
    } else if (c == g_wm.focused && g_wm.stack == c) {
      lwm_client_iconify(c);
    } else {
      lwm_client_raise(c);
      lwm_client_focus(c);
    }
    break;
  case Button2:
    lwm_client_close(c);
    break;
  case Button3:
    lwm_client_set_maximized(c, !c->maximized);
    break;
  case Button4:
    lwm_client_cycle(-1);
    break;
  case Button5:
    lwm_client_cycle(+1);
    break;
  }
}

void lwm_bar_click(lwm_bar_t *b, XButtonEvent *e) {
  content_t ca = content_area(b);
  int i;

  if (g_wm.config_error && b->panel == 0 && e->x >= ca.x0 && e->x < ca.x0 + error_width(b)) {
    free(g_wm.config_error);
    g_wm.config_error = NULL;
    lwm_bar_mark_dirty();
    return;
  }
  for (i = 0; i < b->nhits; i++) {
    lwm_hit_item_t *h = &b->hits[i];
    lwm_widget_t *w = lwm_bar_widget(h->widget);
    if (!w || e->x < h->x || e->x >= h->x + h->w) {
      continue;
    }
    if (w->type == LWM_W_TASKBAR) {
      lwm_client_t *c = lwm_client_find(h->c);
      if (c && !lwm_script_widget_click(w, e->button, c)) {
        task_default_click(c, e->button);
      }
    } else if (w->type == LWM_W_PAGER) {
      if (e->button == Button4 || e->button == Button5) {
        lwm_desktop_goto(g_wm.desktop + (e->button == Button4 ? -1 : 1));
      } else if (!lwm_script_widget_click(w, e->button, NULL) || e->button == Button1) {
        lwm_desktop_goto(h->idx);
      }
    } else if (w->type == LWM_W_LAUNCHERS && h->idx < w->napps) {
      if (e->button == Button1 && *w->apps[h->idx].exec) {
        lwm_spawn(w->apps[h->idx].exec);
      }
    }
    lwm_bar_mark_dirty();
    return;
  }
  for (i = 0; i < g_wm.barcfg.nwidgets; i++) {
    lwm_widget_t *w = &g_wm.barcfg.widgets[i];
    if (w->panel != b->panel || b->ww[i] <= 0 || e->x < b->wx[i] || e->x >= b->wx[i] + b->ww[i]) {
      continue;
    }
    if (w->type == LWM_W_PAGER && (e->button == Button4 || e->button == Button5)) {
      lwm_desktop_goto(g_wm.desktop + (e->button == Button4 ? -1 : 1));
    } else if (w->type == LWM_W_TASKBAR && (e->button == Button4 || e->button == Button5)) {
      lwm_client_cycle(e->button == Button4 ? -1 : +1);
    } else if (w->type != LWM_W_TASKBAR) {
      lwm_script_widget_click(w, e->button, NULL);
    }
    return;
  }
}

static void bar_set_hidden(lwm_bar_t *b, int hidden) {
  const lwm_panel_t *p = &g_wm.barcfg.panels[b->panel];
  int y = b->r.y;

  if (!p->autohide) {
    return;
  }
  b->hidden = hidden;
  if (hidden) {
    y = p->top ? b->r.y - b->r.h + AUTOHIDE_PEEK - margin_y(p)
               : b->r.y + b->r.h - AUTOHIDE_PEEK + margin_y(p);
  }
  XMoveWindow(g_wm.dpy, b->win, b->r.x, y);
  if (bar_has_tray(b)) {
    if (hidden) {
      lwm_systray_hide();
    } else {
      lwm_bar_mark_dirty();
    }
  }
  if (!hidden) {
    lwm_stack_apply();
  }
}

void lwm_bar_hover(lwm_bar_t *b, int inside) {
  if (!g_wm.barcfg.panels[b->panel].autohide) {
    return;
  }
  if (inside) {
    b->hide_at = 0;
    if (b->hidden) {
      bar_set_hidden(b, 0);
    }
  } else {
    b->hide_at = lwm_now_ms() + AUTOHIDE_DELAY;
  }
}

void lwm_bars_toggle(void) {
  g_wm.bars_hidden = !g_wm.bars_hidden;
  lwm_bars_create();
  lwm_workarea_update();
}
