#include "actions.h"

#include <signal.h>
#include <stdlib.h>
#include <unistd.h>
#include <X11/keysym.h>
#include <X11/extensions/shape.h>
#include <string.h>

#include "bar.h"
#include "client.h"
#include "layout.h"
#include "draw.h"
#include "events.h"
#include "frame.h"
#include "launcher.h"
#include "monitor.h"
#include "script.h"
#include "ewmh.h"
#include "util.h"

#define DRAG_MASK (ButtonPressMask | ButtonReleaseMask | PointerMotionMask)
#define LOOP_MASK (DRAG_MASK | KeyPressMask | ExposureMask | SubstructureRedirectMask)
#define FRAME_RATE 120
#define DRAG_THRESHOLD 5

void lwm_spawn(const char *cmd) {
  pid_t pid;

  if (!cmd || !*cmd) {
    return;
  }
  pid = fork();
  if (pid == 0) {
    struct sigaction sa;
    if (g_wm.dpy) {
      close(ConnectionNumber(g_wm.dpy));
    }
    setsid();
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = 0;
    sa.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &sa, NULL);
    sigaction(SIGPIPE, &sa, NULL);
    execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
    _exit(127);
  } else if (pid < 0) {
    lwm_warn("fork failed for '%s'", cmd);
  }
}

static void handle_other(XEvent *ev) {
  if (ev->type == Expose || ev->type == ConfigureRequest || ev->type == MapRequest) {
    lwm_events_handle(ev);
  }
}

static int grab_for_drag(Cursor cur) {
  if (XGrabPointer(g_wm.dpy, g_wm.root, False, DRAG_MASK, GrabModeAsync, GrabModeAsync, None, cur,
                   CurrentTime) != GrabSuccess) {
    return 0;
  }
  XGrabKeyboard(g_wm.dpy, g_wm.root, True, GrabModeAsync, GrabModeAsync, CurrentTime);
  return 1;
}

static void ungrab_drag(void) {
  XUngrabKeyboard(g_wm.dpy, CurrentTime);
  XUngrabPointer(g_wm.dpy, CurrentTime);
}

static void snap(lwm_client_t *c, int *x, int *y) {
  int d = g_wm.cfg.snap_distance, fw, fh, ow, oh;
  lwm_rect_t r;
  lwm_client_t *o;

  if (d <= 0) {
    return;
  }
  lwm_client_frame_size(c, &fw, &fh);
  r = lwm_monitor_at(*x + fw / 2, *y + fh / 2)->work;

  if (abs(*x - r.x) < d) {
    *x = r.x;
  } else if (abs(*x + fw - (r.x + r.w)) < d) {
    *x = r.x + r.w - fw;
  }
  if (abs(*y - r.y) < d) {
    *y = r.y;
  } else if (abs(*y + fh - (r.y + r.h)) < d) {
    *y = r.y + r.h - fh;
  }

  for (o = g_wm.clients; o; o = o->next) {
    if (o == c || o->iconified) {
      continue;
    }
    lwm_client_frame_size(o, &ow, &oh);
    if (*y < o->y + oh && *y + fh > o->y) {
      if (abs(*x - (o->x + ow)) < d) {
        *x = o->x + ow;
      } else if (abs(*x + fw - o->x) < d) {
        *x = o->x - fw;
      }
    }
    if (*x < o->x + ow && *x + fw > o->x) {
      if (abs(*y - (o->y + oh)) < d) {
        *y = o->y + oh;
      } else if (abs(*y + fh - o->y) < d) {
        *y = o->y - fh;
      }
    }
  }
}

static int g_have_origin;
static int g_origin_x, g_origin_y;

void lwm_action_set_drag_origin(int x, int y) {
  g_have_origin = 1;
  g_origin_x = x;
  g_origin_y = y;
}

void lwm_action_clear_drag_origin(void) {
  g_have_origin = 0;
}

static int start_point(int *x, int *y) {
  if (g_have_origin) {
    g_have_origin = 0;
    *x = g_origin_x;
    *y = g_origin_y;
    return 1;
  }
  return lwm_pointer_position(x, y);
}

static Window g_preview;

static void preview_show(lwm_rect_t r) {
  XRectangle rects[4];
  XSetWindowAttributes wa;
  const lwm_color_t *col = g_wm.theme.color_ok[LWM_COL_BUTTON_HOVER_BG]
                               ? &g_wm.theme.color[LWM_COL_BUTTON_HOVER_BG]
                               : &(lwm_color_t){0.4, 0.6, 0.9, 1};
  int t = 4;

  if (!g_preview) {
    memset(&wa, 0, sizeof(wa));
    wa.override_redirect = True;
    wa.background_pixel = lwm_color_pixel(col);
    g_preview = XCreateWindow(g_wm.dpy, g_wm.root, r.x, r.y, r.w, r.h, 0, g_wm.depth, InputOutput,
                              g_wm.visual, CWOverrideRedirect | CWBackPixel, &wa);
    lwm_ewmh_set_own_window(g_preview, "lwm-preview", LWM_NET_WM_WINDOW_TYPE_DND);
  }
  XMoveResizeWindow(g_wm.dpy, g_preview, r.x, r.y, r.w, r.h);
  rects[0] = (XRectangle){0, 0, (unsigned short)r.w, (unsigned short)t};
  rects[1] = (XRectangle){0, (short)(r.h - t), (unsigned short)r.w, (unsigned short)t};
  rects[2] = (XRectangle){0, 0, (unsigned short)t, (unsigned short)r.h};
  rects[3] = (XRectangle){(short)(r.w - t), 0, (unsigned short)t, (unsigned short)r.h};
  XShapeCombineRectangles(g_wm.dpy, g_preview, ShapeBounding, 0, 0, rects, 4, ShapeSet, Unsorted);
  XMapRaised(g_wm.dpy, g_preview);
}

static void preview_hide(void) {
  if (g_preview) {
    XUnmapWindow(g_wm.dpy, g_preview);
  }
}

static int edge_zone(int px, int py) {
  lwm_rect_t g = lwm_monitor_at(px, py)->geom;
  int corner = 48, z = 0;
  int left = px <= g.x + 1, right = px >= g.x + g.w - 2;
  int top = py <= g.y + 1, bottom = py >= g.y + g.h - 2;

  if (left || right) {
    z = left ? LWM_DIR_W : LWM_DIR_E;
    if (py < g.y + corner) {
      z |= LWM_DIR_N;
    } else if (py > g.y + g.h - corner) {
      z |= LWM_DIR_S;
    }
  } else if (top) {
    z = LWM_DIR_N;
    if (px < g.x + corner) {
      z |= LWM_DIR_W;
    } else if (px > g.x + g.w - corner) {
      z |= LWM_DIR_E;
    }
  } else if (bottom) {
    if (px < g.x + corner) {
      z = LWM_DIR_S | LWM_DIR_W;
    } else if (px > g.x + g.w - corner) {
      z = LWM_DIR_S | LWM_DIR_E;
    }
  }
  return z;
}

static lwm_rect_t zone_rect(int px, int py, int zone) {
  lwm_rect_t r = lwm_monitor_at(px, py)->work;
  lwm_rect_t o = r;
  if (zone == LWM_DIR_N) {
    return r;
  }
  if (zone & (LWM_DIR_W | LWM_DIR_E)) {
    o.w = r.w / 2;
  }
  if (zone & (LWM_DIR_N | LWM_DIR_S)) {
    o.h = r.h / 2;
  }
  if (zone & LWM_DIR_E) {
    o.x = r.x + r.w - o.w;
  }
  if (zone & LWM_DIR_S) {
    o.y = r.y + r.h - o.h;
  }
  return o;
}

static void unmaximize_under_pointer(lwm_client_t *c, int px, int py) {
  int fw, fh;
  double rel;

  lwm_client_frame_size(c, &fw, &fh);
  rel = fw > 0 ? (double)(px - c->x) / fw : 0.5;
  if (c->tiled) {
    c->tiled = 0;
    c->w = c->saved.w;
    c->h = c->saved.h;
  }
  lwm_client_set_maximized(c, 0);
  lwm_client_frame_size(c, &fw, &fh);
  c->x = px - (int)(rel * fw);
  c->y = py - lwm_client_bw(c) - lwm_client_th(c) / 2;
  lwm_client_configure(c);
}

static void mouse_move(lwm_client_t *c, int from_key) {
  int px, py, ox, oy, zone = 0;
  int pending_unmax, cancelled = 0;
  Time last = 0;
  XEvent ev;

  if (c->fullscreen || !start_point(&px, &py)) {
    return;
  }
  if (c->in_layout) {
    c->floating = 1;
    c->float_pref = 1;
    c->in_layout = 0;
    lwm_arrange(c->desktop);
    lwm_client_raise(c);
  }
  pending_unmax = (c->maximized || c->tiled) && !from_key;
  if ((c->maximized || c->tiled) && from_key) {
    unmaximize_under_pointer(c, px, py);
  }
  if (!grab_for_drag(g_wm.cur_move)) {
    return;
  }
  ox = c->x;
  oy = c->y;

  for (;;) {
    XMaskEvent(g_wm.dpy, LOOP_MASK, &ev);
    if (ev.type == MotionNotify) {
      int nx, ny;
      if (pending_unmax) {
        if (abs(ev.xmotion.x_root - px) < DRAG_THRESHOLD &&
            abs(ev.xmotion.y_root - py) < DRAG_THRESHOLD) {
          continue;
        }
        unmaximize_under_pointer(c, px, py);
        ox = c->x;
        oy = c->y;
        pending_unmax = 0;
      }
      if (ev.xmotion.time - last < 1000 / FRAME_RATE) {
        continue;
      }
      last = ev.xmotion.time;
      nx = ox + ev.xmotion.x_root - px;
      ny = oy + ev.xmotion.y_root - py;
      snap(c, &nx, &ny);
      lwm_client_move(c, nx, ny);
      if (g_wm.cfg.edge_tiling && !from_key) {
        int z = edge_zone(ev.xmotion.x_root, ev.xmotion.y_root);
        if (z && z != zone) {
          preview_show(zone_rect(ev.xmotion.x_root, ev.xmotion.y_root, z));
        } else if (!z && zone) {
          preview_hide();
        }
        zone = z;
      }
    } else if (ev.type == ButtonRelease) {
      if (!from_key) {
        break;
      }
    } else if (ev.type == ButtonPress) {
      if (from_key) {
        break;
      }
    } else if (ev.type == KeyPress) {
      KeySym ks = XLookupKeysym(&ev.xkey, 0);
      if (ks == XK_Escape) {
        lwm_client_move(c, ox, oy);
        cancelled = 1;
        break;
      }
      if (ks == XK_Return || ks == XK_KP_Enter) {
        break;
      }
    } else {
      handle_other(&ev);
    }
  }
  ungrab_drag();
  preview_hide();
  if (zone && !cancelled) {
    lwm_client_tile(c, zone);
  }
}

static int dir_from_pointer(lwm_client_t *c, int px, int py) {
  int fw, fh, rx, ry, d = 0;

  lwm_client_frame_size(c, &fw, &fh);
  rx = px - c->x;
  ry = py - c->y;
  if (rx < fw / 3) {
    d |= LWM_DIR_W;
  } else if (rx > 2 * fw / 3) {
    d |= LWM_DIR_E;
  }
  if (ry < fh / 3) {
    d |= LWM_DIR_N;
  } else if (ry > 2 * fh / 3) {
    d |= LWM_DIR_S;
  }
  return d ? d : LWM_DIR_S | LWM_DIR_E;
}

static void mouse_resize(lwm_client_t *c, int dir, int from_key) {
  int px, py, ox, oy, ow, oh, fw, fh;
  Time last = 0;
  XEvent ev;

  if (c->fullscreen) {
    return;
  }
  if (c->in_layout) {
    c->floating = 1;
    c->float_pref = 1;
    c->in_layout = 0;
    lwm_arrange(c->desktop);
    lwm_client_raise(c);
  }
  if (c->shaded) {
    lwm_client_set_shaded(c, 0);
  }
  if (c->maximized || c->tiled) {
    c->maximized = c->tiled = 0;
    lwm_frame_draw(c);
  }
  if (from_key) {
    lwm_client_frame_size(c, &fw, &fh);
    dir = LWM_DIR_S | LWM_DIR_E;
    XWarpPointer(g_wm.dpy, None, c->frame, 0, 0, 0, 0, fw - 1, fh - 1);
  }
  if (!start_point(&px, &py) || !grab_for_drag(g_wm.cur_resize[dir])) {
    return;
  }
  ox = c->x;
  oy = c->y;
  ow = c->w;
  oh = c->h;

  for (;;) {
    XMaskEvent(g_wm.dpy, LOOP_MASK, &ev);
    if (ev.type == MotionNotify) {
      int dx, dy, nw = ow, nh = oh, nx = ox, ny = oy;
      if (ev.xmotion.time - last < 1000 / FRAME_RATE) {
        continue;
      }
      last = ev.xmotion.time;
      dx = ev.xmotion.x_root - px;
      dy = ev.xmotion.y_root - py;
      if (dir & LWM_DIR_E) {
        nw = ow + dx;
      }
      if (dir & LWM_DIR_W) {
        nw = ow - dx;
      }
      if (dir & LWM_DIR_S) {
        nh = oh + dy;
      }
      if (dir & LWM_DIR_N) {
        nh = oh - dy;
      }
      lwm_client_apply_size_hints(c, &nw, &nh);
      if (dir & LWM_DIR_W) {
        nx = ox + (ow - nw);
      }
      if (dir & LWM_DIR_N) {
        ny = oy + (oh - nh);
      }
      if (nw != c->w || nh != c->h || nx != c->x || ny != c->y) {
        c->x = nx;
        c->y = ny;
        c->w = nw;
        c->h = nh;
        lwm_client_configure(c);
      }
    } else if (ev.type == ButtonRelease) {
      if (!from_key) {
        break;
      }
    } else if (ev.type == ButtonPress) {
      if (from_key) {
        break;
      }
    } else if (ev.type == KeyPress) {
      KeySym ks = XLookupKeysym(&ev.xkey, 0);
      if (ks == XK_Escape) {
        c->x = ox;
        c->y = oy;
        c->w = ow;
        c->h = oh;
        lwm_client_configure(c);
        break;
      }
      if (ks == XK_Return || ks == XK_KP_Enter) {
        break;
      }
    } else {
      handle_other(&ev);
    }
  }
  ungrab_drag();
  while (XCheckMaskEvent(g_wm.dpy, EnterWindowMask, &ev))
    ;
}

static int buttons_held(void) {
  Window dw;
  int di;
  unsigned int mask = 0;
  XQueryPointer(g_wm.dpy, g_wm.root, &dw, &dw, &di, &di, &di, &di, &mask);
  return (mask & (Button1Mask | Button2Mask | Button3Mask | Button4Mask | Button5Mask)) != 0;
}

void lwm_action_move(lwm_client_t *c) {
  mouse_move(c, !buttons_held());
  lwm_bar_mark_dirty();
}

void lwm_action_resize(lwm_client_t *c, int dir) {
  int from_key = !buttons_held();
  int px = 0, py = 0;

  if (!dir) {
    if (from_key) {
      dir = LWM_DIR_S | LWM_DIR_E;
    } else {
      lwm_pointer_position(&px, &py);
      dir = dir_from_pointer(c, px, py);
    }
  }
  mouse_resize(c, dir, from_key);
}

void lwm_button_activate(lwm_client_t *c, lwm_button_type_t b) {
  switch (b) {
  case LWM_BTN_CLOSE:
    lwm_client_close(c);
    break;
  case LWM_BTN_MAXIMIZE:
    lwm_client_set_maximized(c, !c->maximized);
    break;
  case LWM_BTN_ICONIFY:
    lwm_client_iconify(c);
    break;
  case LWM_BTN_SHADE:
    lwm_client_set_shaded(c, !c->shaded);
    break;
  case LWM_BTN_STICK:
    lwm_client_set_sticky(c, !c->sticky);
    break;
  case LWM_BTN_MENU:
    lwm_script_emit("window_menu", c);
    break;
  default:
    break;
  }
}

void lwm_action_run(const lwm_action_t *a, lwm_client_t *c, XEvent *ev, int ctx) {
  int from_key = !ev || ev->type == KeyPress || !buttons_held();

  switch (a->type) {
  case LWM_ACT_NONE:
    return;
  case LWM_ACT_EXEC:
    lwm_spawn(a->arg);
    return;
  case LWM_ACT_LUA:
    lwm_script_call(a->ref, c);
    return;
  case LWM_ACT_LAUNCHER:
    lwm_launcher_open_apps();
    return;
  case LWM_ACT_RUN:
    lwm_launcher_open_run();
    return;
  case LWM_ACT_SWITCHER:
  case LWM_ACT_SWITCHER_PREV: {
    unsigned int hold = ev && ev->type == KeyPress ? lwm_clean_mask(ev->xkey.state) & ~ShiftMask
                                                   : 0;
    lwm_launcher_open_switcher(hold, a->type == LWM_ACT_SWITCHER ? 1 : -1);
    return;
  }
  case LWM_ACT_FOCUS_DIR:
    lwm_focus_dir(lwm_dir_from_name(a->arg));
    return;
  case LWM_ACT_TOGGLE_TILING:
    lwm_layout_toggle_tiling();
    return;
  case LWM_ACT_LAYOUT_NEXT:
    lwm_layout_cycle(1);
    return;
  case LWM_ACT_LAYOUT: {
    int l = lwm_layout_from_name(a->arg);
    if (l >= 0) {
      lwm_layout_set(g_wm.desktop, l);
    } else if (lwm_strieq(a->arg, "next") || lwm_strieq(a->arg, "prev")) {
      lwm_layout_cycle(lwm_strieq(a->arg, "next") ? 1 : -1);
    }
    return;
  }
  case LWM_ACT_GAPS:
    lwm_layout_gaps(atoi(a->arg));
    return;
  case LWM_ACT_MASTER_COUNT:
    lwm_layout_master_count(atoi(a->arg));
    return;
  case LWM_ACT_TOGGLE_BAR:
    lwm_bars_toggle();
    return;
  case LWM_ACT_DESKTOP_NEXT:
    lwm_desktop_goto(g_wm.desktop + 1);
    return;
  case LWM_ACT_DESKTOP_PREV:
    lwm_desktop_goto(g_wm.desktop - 1);
    return;
  case LWM_ACT_GOTO_DESKTOP:
    lwm_desktop_goto(atoi(a->arg) - 1);
    return;
  case LWM_ACT_RELOAD:
    g_wm.reload = 1;
    return;
  case LWM_ACT_RESTART:
    g_wm.restart = 1;
    g_wm.running = 0;
    return;
  case LWM_ACT_QUIT:
    g_wm.running = 0;
    return;
  case LWM_ACT_FOCUSNEXT:
    lwm_client_cycle(+1);
    return;
  case LWM_ACT_FOCUSPREV:
    lwm_client_cycle(-1);
    return;
  default:
    break;
  }

  if (!c) {
    c = g_wm.focused;
  }
  if (!c) {
    return;
  }

  switch (a->type) {
  case LWM_ACT_CLOSE:
    lwm_client_close(c);
    break;
  case LWM_ACT_KILL:
    lwm_client_kill(c);
    break;
  case LWM_ACT_MAXIMIZE:
    lwm_client_set_maximized(c, !c->maximized);
    break;
  case LWM_ACT_FULLSCREEN:
    lwm_client_set_fullscreen(c, !c->fullscreen);
    break;
  case LWM_ACT_ICONIFY:
    lwm_client_iconify(c);
    break;
  case LWM_ACT_SHADE:
    lwm_client_set_shaded(c, !c->shaded);
    break;
  case LWM_ACT_CENTER:
    lwm_client_center(c);
    break;
  case LWM_ACT_STICK:
    lwm_client_set_sticky(c, !c->sticky);
    break;
  case LWM_ACT_MOVE_DIR:
    lwm_move_dir(c, lwm_dir_from_name(a->arg));
    break;
  case LWM_ACT_RESIZE_DIR:
    lwm_resize_dir(c, lwm_dir_from_name(a->arg));
    break;
  case LWM_ACT_TOGGLE_FLOATING:
    lwm_client_set_floating(c, !c->floating);
    break;
  case LWM_ACT_ZOOM:
    lwm_layout_zoom(c);
    break;
  case LWM_ACT_TOGGLE_TITLEBAR: {
    int on = lwm_client_th(c) == 0;
    lwm_client_set_titlebar(c, on == g_wm.cfg.titlebars ? -1 : on);
    break;
  }
  case LWM_ACT_TILE_HALF: {
    const char *z = a->arg;
    int zone = (strstr(z, "left") ? LWM_DIR_W : 0) | (strstr(z, "right") ? LWM_DIR_E : 0) |
               (strstr(z, "top") ? LWM_DIR_N : 0) | (strstr(z, "bottom") ? LWM_DIR_S : 0);
    lwm_client_tile(c, c->tiled && !strstr(z, "max") ? 0 : strstr(z, "max") ? LWM_DIR_N : zone);
    break;
  }
  case LWM_ACT_SEND_TO_DESKTOP: {
    int d = atoi(a->arg) - 1;
    if (d >= 0 && d < g_wm.cfg.ndesktops) {
      lwm_client_set_desktop(c, d);
    }
    break;
  }
  case LWM_ACT_RAISE:
    lwm_client_raise(c);
    break;
  case LWM_ACT_LOWER:
    lwm_client_lower(c);
    break;
  case LWM_ACT_RAISELOWER:
    if (g_wm.stack == c) {
      lwm_client_lower(c);
    } else {
      lwm_client_raise(c);
    }
    break;
  case LWM_ACT_MOVE:
    mouse_move(c, from_key);
    lwm_bar_mark_dirty();
    break;
  case LWM_ACT_RESIZE: {
    int dir = LWM_DIR_S | LWM_DIR_E;
    if (!from_key && ev->type == ButtonPress) {
      if (ctx == LWM_CTX_FRAME) {
        dir = lwm_frame_resize_dir(c, ev->xbutton.x, ev->xbutton.y);
      } else {
        dir = dir_from_pointer(c, ev->xbutton.x_root, ev->xbutton.y_root);
      }
    }
    mouse_resize(c, dir, from_key);
    break;
  }
  default:
    break;
  }
}
