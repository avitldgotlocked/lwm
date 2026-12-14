#include "deskicon.h"

#include <stdlib.h>
#include <string.h>

#include "client.h"
#include "draw.h"
#include "icon.h"
#include "monitor.h"
#include "script.h"
#include "ewmh.h"
#include "util.h"

#define ICON_W 92
#define GAP 8
#define DRAG_THRESHOLD 4

static const lwm_style_t *istyle(void) {
  return &g_wm.theme.rstyles[LWM_ST_DESKTOP_ICON];
}

static int icon_h(void) {
  const lwm_style_t *s = istyle();
  int isz = s->icon_size > 0 ? s->icon_size : 32;
  return isz + 2 * s->pad_y + (s->fd ? lwm_font_height(s->fd) : 12) + 4;
}

static void draw(lwm_client_t *c) {
  const lwm_style_t *s = istyle();
  int isz = s->icon_size > 0 ? s->icon_size : 32, h = icon_h();
  cairo_surface_t *icon;
  lwm_canvas_t cv;
  Pixmap pm;

  if (!c->iconwin || !lwm_canvas_init(&cv, ICON_W, h)) {
    return;
  }
  if (g_wm.theme.color_ok[LWM_COL_ROOT_BG]) {
    lwm_draw_rect(cv.cr, &g_wm.theme.color[LWM_COL_ROOT_BG], 0, 0, ICON_W, h);
  }
  lwm_draw_box(cv.cr, s, 0, 0, ICON_W, h);
  if ((icon = lwm_client_icon(c, isz))) {
    lwm_draw_icon(cv.cr, icon, (ICON_W - isz) / 2, s->pad_y, isz, 1.0);
  }
  lwm_draw_text(cv.cr, s->fd, &s->fg, s->pad_x, s->pad_y + isz + 2, ICON_W - 2 * s->pad_x,
                h - s->pad_y - isz - 2, c->title[0] ? c->title : c->res_class, LWM_ALIGN_CENTER, 0);
  pm = lwm_canvas_steal(&cv);
  XSetWindowBackgroundPixmap(g_wm.dpy, c->iconwin, pm);
  XClearWindow(g_wm.dpy, c->iconwin);
  XFreePixmap(g_wm.dpy, pm);
}

void lwm_deskicon_destroy(lwm_client_t *c) {
  if (c->iconwin) {
    XDestroyWindow(g_wm.dpy, c->iconwin);
  }
  c->iconwin = None;
}

void lwm_deskicons_arrange(void) {
  int h = icon_h(), i;
  int *slot = lwm_xcalloc(MAX(g_wm.nmons, 1), sizeof(int));
  lwm_client_t *c;

  for (c = g_wm.clients; c; c = c->next) {
    lwm_rect_t r;
    int m, per, k;
    if (!c->iconwin || c->icon_moved) {
      continue;
    }
    m = (int)(lwm_client_monitor(c) - g_wm.mons);
    r = g_wm.mons[m].work;
    k = slot[m]++;
    if (g_wm.cfg.icon_box == LWM_DIR_W || g_wm.cfg.icon_box == LWM_DIR_E) {
      per = MAX((r.h - GAP) / (h + GAP), 1);
      c->icon_x = g_wm.cfg.icon_box == LWM_DIR_W
                      ? r.x + GAP + (k / per) * (ICON_W + GAP)
                      : r.x + r.w - ICON_W - GAP - (k / per) * (ICON_W + GAP);
      c->icon_y = r.y + GAP + (k % per) * (h + GAP);
    } else {
      per = MAX((r.w - GAP) / (ICON_W + GAP), 1);
      c->icon_x = r.x + GAP + (k % per) * (ICON_W + GAP);
      c->icon_y = g_wm.cfg.icon_box == LWM_DIR_N ? r.y + GAP + (k / per) * (h + GAP)
                                                 : r.y + r.h - h - GAP - (k / per) * (h + GAP);
    }
    XMoveWindow(g_wm.dpy, c->iconwin, c->icon_x, c->icon_y);
  }
  (void)i;
  free(slot);
}

void lwm_deskicon_update(lwm_client_t *c) {
  int want = g_wm.cfg.desktop_icons && c->iconified && !c->skip_taskbar;
  XSetWindowAttributes wa;

  if (!want) {
    if (c->iconwin) {
      lwm_deskicon_destroy(c);
      lwm_deskicons_arrange();
    }
    return;
  }
  if (!c->iconwin) {
    memset(&wa, 0, sizeof(wa));
    wa.override_redirect = True;
    wa.background_pixmap = None;
    wa.event_mask = ButtonPressMask | ButtonReleaseMask;
    wa.cursor = g_wm.cur_normal;
    c->iconwin = XCreateWindow(g_wm.dpy, g_wm.root, c->icon_x, c->icon_y, ICON_W, icon_h(), 0,
                               g_wm.depth, InputOutput, g_wm.visual,
                               CWOverrideRedirect | CWBackPixmap | CWEventMask | CWCursor, &wa);
    lwm_ewmh_set_own_window(c->iconwin, "lwm-icon", LWM_NET_WM_WINDOW_TYPE_DESKTOP);
    lwm_shape_rounded(c->iconwin, ICON_W, icon_h(), istyle()->radius);
    lwm_deskicons_arrange();
    if (c->icon_moved) {
      XMoveWindow(g_wm.dpy, c->iconwin, c->icon_x, c->icon_y);
    }
  }
  draw(c);
  if (lwm_client_on_desktop(c)) {
    XMapWindow(g_wm.dpy, c->iconwin);
  } else {
    XUnmapWindow(g_wm.dpy, c->iconwin);
  }
  lwm_stack_apply();
}

void lwm_deskicons_refresh(void) {
  lwm_client_t *c;
  for (c = g_wm.clients; c; c = c->next) {
    lwm_deskicon_destroy(c);
    lwm_deskicon_update(c);
  }
  lwm_deskicons_arrange();
}

int lwm_deskicon_rect(const lwm_client_t *c, lwm_rect_t *r) {
  if (!c->iconwin || !lwm_client_on_desktop(c)) {
    return 0;
  }
  *r = (lwm_rect_t){c->icon_x, c->icon_y, ICON_W, icon_h()};
  return 1;
}

int lwm_deskicons_list(Window *out, int max) {
  lwm_client_t *c;
  int n = 0;
  for (c = g_wm.clients; c && n < max; c = c->next) {
    if (c->iconwin) {
      out[n++] = c->iconwin;
    }
  }
  return n;
}

static lwm_client_t *g_owner(Window w) {
  lwm_client_t *c;
  for (c = g_wm.clients; c; c = c->next) {
    if (c->iconwin && c->iconwin == w) {
      return c;
    }
  }
  return NULL;
}

static void restore(lwm_client_t *c) {
  lwm_client_deiconify(c);
}

static int drag(lwm_client_t *c, XButtonEvent *e) {
  int ox = c->icon_x, oy = c->icon_y;
  int moved = 0;
  XEvent ev;

  if (XGrabPointer(g_wm.dpy, g_wm.root, False, ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                   GrabModeAsync, None, g_wm.cur_move, CurrentTime) != GrabSuccess) {
    return 0;
  }
  for (;;) {
    XMaskEvent(g_wm.dpy, ButtonReleaseMask | PointerMotionMask | ExposureMask, &ev);
    if (ev.type == ButtonRelease) {
      break;
    }
    if (ev.type != MotionNotify) {
      continue;
    }
    if (!moved && abs(ev.xmotion.x_root - e->x_root) < DRAG_THRESHOLD &&
        abs(ev.xmotion.y_root - e->y_root) < DRAG_THRESHOLD) {
      continue;
    }
    moved = 1;
    c->icon_x = ox + ev.xmotion.x_root - e->x_root;
    c->icon_y = oy + ev.xmotion.y_root - e->y_root;
    XMoveWindow(g_wm.dpy, c->iconwin, c->icon_x, c->icon_y);
  }
  XUngrabPointer(g_wm.dpy, CurrentTime);
  if (moved) {
    c->icon_moved = 1;
  }
  return moved;
}

int lwm_deskicon_handle_event(XEvent *ev) {
  static Time last_time;
  static Window last_win;
  lwm_client_t *c;

  if (ev->type != ButtonPress || !(c = g_owner(ev->xbutton.window))) {
    return ev->type == ButtonRelease && g_owner(ev->xbutton.window);
  }
  switch (ev->xbutton.button) {
  case Button1:
    if (drag(c, &ev->xbutton)) {
      break;
    }
    if (last_win == c->iconwin && ev->xbutton.time - last_time < (Time)g_wm.cfg.double_click_ms) {
      last_win = None;
      restore(c);
    } else {
      last_win = c->iconwin;
      last_time = ev->xbutton.time;
    }
    break;
  case Button2:
    restore(c);
    break;
  case Button3:
    lwm_script_emit("window_menu", c);
    break;
  }
  return 1;
}
