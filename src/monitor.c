#include "monitor.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <X11/extensions/Xrandr.h>

#include "bar.h"
#include "client.h"
#include "deskicon.h"
#include "ewmh.h"
#include "util.h"

void lwm_monitors_update(void) {
  free(g_wm.mons);
  g_wm.mons = NULL;
  g_wm.nmons = 0;

  if (g_wm.has_randr) {
    int n = 0, i;
    XRRMonitorInfo *mi = XRRGetMonitors(g_wm.dpy, g_wm.root, True, &n);
    if (mi && n > 0) {
      g_wm.mons = lwm_xcalloc(n, sizeof(lwm_monitor_t));
      for (i = 0; i < n; i++) {
        g_wm.mons[i].geom = (lwm_rect_t){mi[i].x, mi[i].y, mi[i].width, mi[i].height};
      }
      g_wm.nmons = n;
    }
    if (mi) {
      XRRFreeMonitors(mi);
    }
  }
  if (g_wm.nmons == 0) {
    g_wm.mons = lwm_xcalloc(1, sizeof(lwm_monitor_t));
    g_wm.mons[0].geom = (lwm_rect_t){0, 0, g_wm.sw, g_wm.sh};
    g_wm.nmons = 1;
  }
  lwm_dbg("%d monitor(s)", g_wm.nmons);
  if (g_wm.barcfg.enabled) {
    lwm_bars_create();
  }
  lwm_workarea_update();
}

void lwm_screen_changed(void) {
  Window dw;
  int x, y;
  unsigned int w, h, bw, depth;

  g_wm.screen_dirty = 0;
  if (!XGetGeometry(g_wm.dpy, g_wm.root, &dw, &x, &y, &w, &h, &bw, &depth)) {
    return;
  }
  lwm_dbg("screen is %ux%u (was %dx%d)", w, h, g_wm.sw, g_wm.sh);
  g_wm.sw = (int)w;
  g_wm.sh = (int)h;
  if (g_wm.has_randr) {
    XRRScreenResources *res = XRRGetScreenResources(g_wm.dpy, g_wm.root);
    if (res) {
      XRRFreeScreenResources(res);
    }
  }
  lwm_ewmh_set_desktop_geometry();
  lwm_monitors_update();
  lwm_wm_apply_root_bg();
}

void lwm_workarea_update(void) {
  long l = 0, r = 0, t = 0, b = 0;
  int i;

  for (i = 0; i < g_wm.ndocks; i++) {
    l = MAX(l, g_wm.docks[i].strut[0]);
    r = MAX(r, g_wm.docks[i].strut[1]);
    t = MAX(t, g_wm.docks[i].strut[2]);
    b = MAX(b, g_wm.docks[i].strut[3]);
  }
  for (i = 0; i < g_wm.nmons; i++) {
    lwm_rect_t g = g_wm.mons[i].geom;
    int x0 = MAX(g.x, (int)l), y0 = MAX(g.y, (int)t);
    int x1 = MIN(g.x + g.w, g_wm.sw - (int)r), y1 = MIN(g.y + g.h, g_wm.sh - (int)b);
    int bar_top, bar_bottom;
    lwm_bar_reserve(i, &bar_top, &bar_bottom);
    y0 = MAX(y0, g.y + bar_top);
    y1 = MIN(y1, g.y + g.h - bar_bottom);
    g_wm.mons[i].work = (lwm_rect_t){x0, y0, MAX(x1 - x0, 1), MAX(y1 - y0, 1)};
    lwm_dbg("monitor %d: %dx%d+%d+%d, work area %dx%d+%d+%d", i, g.w, g.h, g.x, g.y,
            g_wm.mons[i].work.w, g_wm.mons[i].work.h, g_wm.mons[i].work.x, g_wm.mons[i].work.y);
  }
  lwm_ewmh_set_workarea();
  lwm_clients_refit();
  lwm_deskicons_arrange();
}

lwm_monitor_t *lwm_monitor_at(int x, int y) {
  lwm_monitor_t *best = &g_wm.mons[0];
  long bestd = LONG_MAX;
  int i;

  for (i = 0; i < g_wm.nmons; i++) {
    lwm_rect_t g = g_wm.mons[i].geom;
    long dx, dy, d;
    if (x >= g.x && x < g.x + g.w && y >= g.y && y < g.y + g.h) {
      return &g_wm.mons[i];
    }
    dx = x < g.x ? g.x - x : x >= g.x + g.w ? x - (g.x + g.w - 1) : 0;
    dy = y < g.y ? g.y - y : y >= g.y + g.h ? y - (g.y + g.h - 1) : 0;
    d = dx * dx + dy * dy;
    if (d < bestd) {
      bestd = d;
      best = &g_wm.mons[i];
    }
  }
  return best;
}

int lwm_pointer_position(int *x, int *y) {
  Window dw;
  int di;
  unsigned int dm;
  return XQueryPointer(g_wm.dpy, g_wm.root, &dw, &dw, x, y, &di, &di, &dm);
}

lwm_monitor_t *lwm_monitor_under_pointer(void) {
  int x = 0, y = 0;
  lwm_pointer_position(&x, &y);
  return lwm_monitor_at(x, y);
}

static lwm_dock_t *dock_get(Window w) {
  int i;
  for (i = 0; i < g_wm.ndocks; i++) {
    if (g_wm.docks[i].win == w) {
      return &g_wm.docks[i];
    }
  }
  return NULL;
}

int lwm_dock_find(Window w) {
  return dock_get(w) != NULL;
}

void lwm_dock_add(Window w) {
  lwm_dock_t *d;

  if (dock_get(w)) {
    return;
  }
  g_wm.docks = lwm_xrealloc(g_wm.docks, (g_wm.ndocks + 1) * sizeof(lwm_dock_t));
  d = &g_wm.docks[g_wm.ndocks++];
  memset(d, 0, sizeof(*d));
  d->win = w;
  lwm_ewmh_get_strut(w, d->strut);
  XSelectInput(g_wm.dpy, w, PropertyChangeMask);
  lwm_dbg("dock 0x%lx strut %ld %ld %ld %ld", w, d->strut[0], d->strut[1], d->strut[2],
          d->strut[3]);
  lwm_workarea_update();
}

int lwm_dock_remove(Window w) {
  lwm_dock_t *d = dock_get(w);
  if (!d) {
    return 0;
  }
  memmove(d, d + 1, (g_wm.ndocks - (d - g_wm.docks) - 1) * sizeof(lwm_dock_t));
  g_wm.ndocks--;
  lwm_workarea_update();
  return 1;
}

void lwm_dock_update(Window w) {
  lwm_dock_t *d = dock_get(w);
  if (!d) {
    return;
  }
  memset(d->strut, 0, sizeof(d->strut));
  lwm_ewmh_get_strut(w, d->strut);
  lwm_workarea_update();
}

void lwm_docks_raise(void) {
  lwm_stack_apply();
}
