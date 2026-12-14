#include "events.h"

#include <stdlib.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <X11/XKBlib.h>
#include <X11/extensions/Xrandr.h>

#include "actions.h"
#include "bar.h"
#include "client.h"
#include "layout.h"
#include "ewmh.h"
#include "frame.h"
#include "icon.h"
#include "notify.h"
#include "deskicon.h"
#include "launcher.h"
#include "monitor.h"
#include "script.h"
#include "systray.h"
#include "util.h"

static struct {
  Time time;
  Window win;
  unsigned int button;
} g_last_click;

static lwm_mouse_binding_t *find_mouse(int ctx, unsigned int button, unsigned int state) {
  int i;
  for (i = 0; i < g_wm.cfg.nmouse; i++) {
    lwm_mouse_binding_t *b = &g_wm.cfg.mouse[i];
    if (!(b->ctx & ctx)) {
      continue;
    }
    if (b->button && b->button != button) {
      continue;
    }
    if (b->mod != AnyModifier &&
        lwm_clean_mask(lwm_binding_mods(b->mod)) != lwm_clean_mask(state)) {
      continue;
    }
    return b;
  }
  return NULL;
}

static int detect_gesture(XButtonEvent *e, int want_double) {
  const int threshold = 4, hold_ms = 400;
  long long start = lwm_now_ms(), released = 0;
  XEvent ev;
  int result = -1;

  if (XGrabPointer(g_wm.dpy, g_wm.root, False,
                   ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
                   GrabModeAsync, None, None, CurrentTime) != GrabSuccess) {
    return LWM_GESTURE_CLICK;
  }
  XSync(g_wm.dpy, False);
  while (result < 0) {
    long long now = lwm_now_ms();
    if (XCheckMaskEvent(g_wm.dpy, ButtonPressMask | ButtonReleaseMask | PointerMotionMask, &ev)) {
      if (ev.type == MotionNotify && !released &&
          (abs(ev.xmotion.x_root - e->x_root) > threshold ||
           abs(ev.xmotion.y_root - e->y_root) > threshold)) {
        result = LWM_GESTURE_DRAG;
      } else if (ev.type == ButtonRelease && ev.xbutton.button == e->button && !released) {
        released = now;
      } else if (ev.type == ButtonPress && ev.xbutton.button == e->button && released) {
        while (!XCheckMaskEvent(g_wm.dpy, ButtonReleaseMask, &ev) && lwm_now_ms() - now < 1000) {
          usleep(2000);
        }
        result = LWM_GESTURE_DOUBLE;
      }
      continue;
    }
    if (released && (!want_double || now - released >= g_wm.cfg.double_click_ms)) {
      result = LWM_GESTURE_CLICK;
    } else if (!released && now - start >= hold_ms) {
      result = LWM_GESTURE_HOLD;
    } else {
      usleep(3000);
    }
  }
  XUngrabPointer(g_wm.dpy, CurrentTime);
  return result;
}

static void run_mouse(lwm_mouse_binding_t *b, lwm_client_t *c, XEvent *ev, int ctx) {
  int g;
  const lwm_action_t *a;

  if (!b->gest) {
    lwm_action_run(&b->act, c, ev, ctx);
    return;
  }
  g = detect_gesture(&ev->xbutton, b->gest[LWM_GESTURE_DOUBLE].type != LWM_ACT_NONE);
  a = &b->gest[g];
  if (a->type == LWM_ACT_NONE && (g == LWM_GESTURE_HOLD || g == LWM_GESTURE_DOUBLE)) {
    a = &b->gest[LWM_GESTURE_CLICK];
  }
  if (c && !lwm_client_find(c->win)) {
    return;
  }
  if (g == LWM_GESTURE_DRAG) {
    lwm_action_set_drag_origin(ev->xbutton.x_root, ev->xbutton.y_root);
  }
  lwm_action_run(a, c, ev, ctx);
  lwm_action_clear_drag_origin();
}

static void on_button_press(XEvent *ev) {
  XButtonEvent *e = &ev->xbutton;
  lwm_client_t *c = lwm_client_find(e->window);
  lwm_mouse_binding_t *b;
  lwm_button_type_t btn;
  lwm_frame_region_t r;
  lwm_bar_t *bar;
  int ctx;

  if ((bar = lwm_bar_find(e->window))) {
    lwm_bar_click(bar, e);
    return;
  }
  if (!c) {
    if (e->window == g_wm.root && (b = find_mouse(LWM_CTX_ROOT, e->button, e->state))) {
      run_mouse(b, NULL, ev, LWM_CTX_ROOT);
    }
    return;
  }

  if (e->window == c->win) {
    if (c != g_wm.focused) {
      lwm_client_focus(c);
    }
    if (g_wm.cfg.click_raises && g_wm.stack != c) {
      lwm_client_raise(c);
    }
    if ((b = find_mouse(LWM_CTX_WINDOW, e->button, e->state))) {
      XAllowEvents(g_wm.dpy, AsyncPointer, e->time);
      run_mouse(b, c, ev, LWM_CTX_WINDOW);
    } else {
      XAllowEvents(g_wm.dpy, ReplayPointer, e->time);
    }
    return;
  }

  if (c != g_wm.focused) {
    lwm_client_focus(c);
  }
  if (e->button == Button1 && g_wm.cfg.click_raises && g_wm.stack != c) {
    lwm_client_raise(c);
  }

  r = lwm_frame_region(c, e->x, e->y, &btn);
  if (r == LWM_REG_BUTTON && e->button == Button1) {
    c->pressed = btn;
    g_wm.pressed = c;
    lwm_frame_draw(c);
    return;
  }
  if (r == LWM_REG_NONE || r == LWM_REG_CLIENT) {
    return;
  }

  ctx = (r == LWM_REG_TITLE || r == LWM_REG_BUTTON) ? LWM_CTX_TITLE : LWM_CTX_FRAME;
  if (ctx == LWM_CTX_TITLE) {
    int dbl = g_last_click.win == c->frame && g_last_click.button == e->button &&
              e->time - g_last_click.time < (Time)g_wm.cfg.double_click_ms;
    if (dbl && (b = find_mouse(LWM_CTX_TITLEDOUBLE, e->button, e->state))) {
      g_last_click.time = 0;
      g_last_click.win = None;
      run_mouse(b, c, ev, LWM_CTX_TITLEDOUBLE);
      return;
    }
    g_last_click.time = e->time;
    g_last_click.win = c->frame;
    g_last_click.button = e->button;
  }
  if ((b = find_mouse(ctx, e->button, e->state))) {
    run_mouse(b, c, ev, ctx);
  }
}

static void on_button_release(XButtonEvent *e) {
  lwm_client_t *c = g_wm.pressed;
  lwm_button_type_t pressed, at;

  if (!c) {
    return;
  }
  pressed = c->pressed;
  c->pressed = LWM_BTN_NONE;
  g_wm.pressed = NULL;
  lwm_frame_draw(c);
  if (e->window == c->frame && lwm_frame_region(c, e->x, e->y, &at) == LWM_REG_BUTTON &&
      at == pressed) {
    lwm_button_activate(c, pressed);
  }
}

static void on_motion(XMotionEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);
  if (c && e->window == c->frame) {
    lwm_frame_hover(c, e->x, e->y);
  }
}

static void on_enter(XCrossingEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);
  lwm_bar_t *b;

  if ((b = lwm_bar_find(e->window))) {
    lwm_bar_hover(b, 1);
    return;
  }
  if (!c || e->window != c->frame) {
    return;
  }
  if (e->mode != NotifyNormal || e->detail == NotifyInferior) {
    return;
  }
  if (g_wm.cfg.focus_follows_mouse && c != g_wm.focused) {
    lwm_client_focus(c);
  }
}

static void on_leave(XCrossingEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);
  lwm_bar_t *b;

  if ((b = lwm_bar_find(e->window))) {
    if (e->detail != NotifyInferior) {
      lwm_bar_hover(b, 0);
    }
    return;
  }
  if (c && e->window == c->frame) {
    lwm_frame_unhover(c);
  }
}

static void on_key_press(XEvent *ev) {
  XKeyEvent *e = &ev->xkey;
  KeySym sym = XkbKeycodeToKeysym(g_wm.dpy, (KeyCode)e->keycode, 0, 0);
  int i;

  for (i = 0; i < g_wm.cfg.nkeys; i++) {
    lwm_key_binding_t *k = &g_wm.cfg.keys[i];
    if (k->sym != sym) {
      continue;
    }
    if (k->mod != AnyModifier &&
        lwm_clean_mask(lwm_binding_mods(k->mod)) != lwm_clean_mask(e->state)) {
      continue;
    }
    lwm_action_run(&k->act, g_wm.focused, ev, 0);
    return;
  }
}

static void on_map_request(XMapRequestEvent *e) {
  XWindowAttributes wa;
  lwm_client_t *c;

  if (!XGetWindowAttributes(g_wm.dpy, e->window, &wa) || wa.override_redirect) {
    return;
  }
  if ((c = lwm_client_find(e->window))) {
    if (c->iconified) {
      lwm_client_deiconify(c);
    }
    return;
  }
  lwm_client_manage(e->window, &wa, 0);
}

static void on_unmap(XUnmapEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);

  if (!c || e->window != c->win) {
    if (!c) {
      lwm_dock_remove(e->window);
    }
    return;
  }
  if (e->send_event) {
    lwm_client_unmanage(c, 0);
  } else if (c->ignore_unmap > 0) {
    c->ignore_unmap--;
  } else {
    lwm_client_unmanage(c, 0);
  }
}

static void on_destroy(XDestroyWindowEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);
  if (c && e->window == c->win) {
    lwm_client_unmanage(c, 1);
  } else if (!c) {
    lwm_dock_remove(e->window);
  }
}

static void on_configure_request(XConfigureRequestEvent *e) {
  lwm_client_t *c = lwm_client_find(e->window);
  XWindowChanges wc;

  if (c && e->window == c->win) {
    int bw = lwm_client_bw(c), th = lwm_client_th(c);
    if (c->fullscreen || c->maximized || c->in_layout ||
        (lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING && lwm_client_tileable(c))) {
      lwm_client_send_configure(c);
      return;
    }
    if (e->value_mask & CWWidth) {
      c->w = e->width;
    }
    if (e->value_mask & CWHeight) {
      c->h = e->height;
    }
    lwm_client_apply_size_hints(c, &c->w, &c->h);
    if (e->value_mask & CWX) {
      c->x = e->x - bw;
    }
    if (e->value_mask & CWY) {
      c->y = e->y - bw - th;
    }
    lwm_client_configure(c);
    return;
  }
  wc.x = e->x;
  wc.y = e->y;
  wc.width = e->width;
  wc.height = e->height;
  wc.border_width = e->border_width;
  wc.sibling = e->above;
  wc.stack_mode = e->detail;
  XConfigureWindow(g_wm.dpy, e->window, e->value_mask, &wc);
}

static void on_configure_notify(XConfigureEvent *e) {
  if (e->window == g_wm.root) {
    g_wm.screen_dirty = 1;
  }
}

static void on_property(XPropertyEvent *e) {
  lwm_client_t *c;

  if (e->window == g_wm.root) {
    return;
  }
  if (e->atom == g_atoms[LWM_NET_WM_WINDOW_OPACITY]) {
    if ((c = lwm_client_find(e->window)) && e->window == c->win) {
      lwm_client_update_opacity(c);
    }
    return;
  }
  if (e->state == PropertyDelete) {
    return;
  }
  if (!(c = lwm_client_find(e->window)) || e->window != c->win) {
    if (!c &&
        (e->atom == g_atoms[LWM_NET_WM_STRUT] || e->atom == g_atoms[LWM_NET_WM_STRUT_PARTIAL])) {
      lwm_dock_update(e->window);
    }
    return;
  }
  if (e->atom == XA_WM_NAME || e->atom == g_atoms[LWM_NET_WM_NAME]) {
    if (lwm_client_update_title(c)) {
      lwm_frame_draw(c);
      if (c->iconwin) {
        lwm_deskicon_update(c);
      }
      lwm_script_emit("title", c);
    }
  } else if (e->atom == XA_WM_NORMAL_HINTS) {
    lwm_client_update_size_hints(c);
    lwm_client_update_float_hint(c);
  } else if (e->atom == XA_WM_HINTS) {
    lwm_client_update_wm_hints(c);
    lwm_frame_draw(c);
  } else if (e->atom == XA_WM_TRANSIENT_FOR) {
    Window t = None;
    XGetTransientForHint(g_wm.dpy, c->win, &t);
    c->transient_for = t;
    lwm_client_update_float_hint(c);
  } else if (e->atom == g_atoms[LWM_NET_WM_WINDOW_TYPE]) {
    lwm_client_update_float_hint(c);
  } else if (e->atom == g_atoms[LWM_MOTIF_WM_HINTS]) {
    lwm_client_update_decorations(c);
  } else if (e->atom == g_atoms[LWM_NET_WM_ICON]) {
    lwm_client_icon_invalidate(c);
    lwm_bar_mark_dirty();
    if (c->iconwin) {
      lwm_deskicon_update(c);
    }
  }
}

static void wm_state_change(lwm_client_t *c, long action, Atom a) {
  if (a == g_atoms[LWM_NET_WM_STATE_FULLSCREEN]) {
    lwm_client_set_fullscreen(c, action == 1 || (action == 2 && !c->fullscreen));
  } else if (a == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_VERT] ||
             a == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_HORZ]) {
    if (c->in_layout) {
      lwm_ewmh_set_state(c);
    } else {
      lwm_client_set_maximized(c, action == 1 || (action == 2 && !c->maximized));
    }
  } else if (a == g_atoms[LWM_NET_WM_STATE_SHADED]) {
    lwm_client_set_shaded(c, action == 1 || (action == 2 && !c->shaded));
  } else if (a == g_atoms[LWM_NET_WM_STATE_HIDDEN] && action == 1) {
    lwm_client_iconify(c);
  } else if (a == g_atoms[LWM_NET_WM_STATE_STICKY]) {
    lwm_client_set_sticky(c, action == 1 || (action == 2 && !c->sticky));
  } else if (a == g_atoms[LWM_NET_WM_STATE_ABOVE]) {
    lwm_client_set_layer(c, (action == 1 || (action == 2 && c->layer != LWM_LAYER_ABOVE))
                                ? LWM_LAYER_ABOVE
                                : LWM_LAYER_NORMAL);
  } else if (a == g_atoms[LWM_NET_WM_STATE_BELOW]) {
    lwm_client_set_layer(c, (action == 1 || (action == 2 && c->layer != LWM_LAYER_BELOW))
                                ? LWM_LAYER_BELOW
                                : LWM_LAYER_NORMAL);
  } else if (a == g_atoms[LWM_NET_WM_STATE_SKIP_TASKBAR] ||
             a == g_atoms[LWM_NET_WM_STATE_SKIP_PAGER]) {
    int *f = a == g_atoms[LWM_NET_WM_STATE_SKIP_TASKBAR] ? &c->skip_taskbar : &c->skip_pager;
    *f = action == 1 || (action == 2 && !*f);
    lwm_ewmh_set_state(c);
    lwm_bar_mark_dirty();
  }
}

static void on_client_message(XClientMessageEvent *e) {
  lwm_client_t *c;

  if (e->window == g_wm.root && e->message_type == g_atoms[LWM_COMMAND]) {
    switch (e->data.l[0]) {
    case LWM_CMD_RELOAD:
      g_wm.reload = 1;
      break;
    case LWM_CMD_RESTART:
      g_wm.restart = 1;
      g_wm.running = 0;
      break;
    case LWM_CMD_QUIT:
      g_wm.running = 0;
      break;
    }
    return;
  }
  if (e->window == g_wm.root && e->message_type == g_atoms[LWM_NET_CURRENT_DESKTOP]) {
    lwm_desktop_goto((int)e->data.l[0]);
    return;
  }
  if (e->message_type == g_atoms[LWM_NET_REQUEST_FRAME_EXTENTS]) {
    int bw = g_wm.theme.border_width, th = g_wm.theme.title_height;
    lwm_ewmh_set_frame_extents(e->window, bw, bw, bw + th, bw);
    return;
  }
  if (!(c = lwm_client_find(e->window)) || e->window != c->win) {
    return;
  }

  if (e->message_type == g_atoms[LWM_NET_WM_STATE]) {
    Atom a1 = (Atom)e->data.l[1], a2 = (Atom)e->data.l[2];
    int maxpair = (a1 == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_VERT] &&
                   a2 == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_HORZ]) ||
                  (a2 == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_VERT] &&
                   a1 == g_atoms[LWM_NET_WM_STATE_MAXIMIZED_HORZ]);
    wm_state_change(c, e->data.l[0], a1);
    if (a2 && !maxpair) {
      wm_state_change(c, e->data.l[0], a2);
    }
  } else if (e->message_type == g_atoms[LWM_NET_WM_DESKTOP]) {
    if ((unsigned long)e->data.l[0] == 0xFFFFFFFFUL || e->data.l[0] == -1) {
      lwm_client_set_sticky(c, 1);
    } else {
      lwm_client_set_desktop(c, (int)e->data.l[0]);
    }
  } else if (e->message_type == g_atoms[LWM_NET_ACTIVE_WINDOW]) {
    if (!lwm_client_on_desktop(c)) {
      lwm_desktop_goto(c->desktop);
    }
    if (c->iconified) {
      lwm_client_deiconify(c);
    } else {
      lwm_client_raise(c);
      lwm_client_focus(c);
    }
  } else if (e->message_type == g_atoms[LWM_NET_CLOSE_WINDOW]) {
    lwm_client_close(c);
  } else if (e->message_type == g_atoms[LWM_WM_CHANGE_STATE] && e->data.l[0] == IconicState) {
    lwm_client_iconify(c);
  }
}

static void on_expose(XExposeEvent *e) {
  lwm_client_t *c;
  lwm_bar_t *b;
  if (e->count != 0) {
    return;
  }
  if ((b = lwm_bar_find(e->window))) {
    lwm_bar_draw(b);
  } else if ((c = lwm_client_find(e->window)) && e->window == c->frame) {
    lwm_frame_draw(c);
  }
}

static void on_mapping(XMappingEvent *e) {
  XRefreshKeyboardMapping(e);
  if (e->request == MappingKeyboard || e->request == MappingModifier) {
    lwm_wm_grab_keys();
  }
}

void lwm_events_handle(XEvent *ev) {
  if (lwm_launcher_handle_event(ev) || lwm_systray_handle_event(ev) ||
      lwm_deskicon_handle_event(ev) || lwm_notify_handle_event(ev)) {
    return;
  }
  switch (ev->type) {
  case ButtonPress:
    on_button_press(ev);
    break;
  case ButtonRelease:
    on_button_release(&ev->xbutton);
    break;
  case MotionNotify:
    on_motion(&ev->xmotion);
    break;
  case EnterNotify:
    on_enter(&ev->xcrossing);
    break;
  case LeaveNotify:
    on_leave(&ev->xcrossing);
    break;
  case KeyPress:
    on_key_press(ev);
    break;
  case MapRequest:
    on_map_request(&ev->xmaprequest);
    break;
  case UnmapNotify:
    on_unmap(&ev->xunmap);
    break;
  case DestroyNotify:
    on_destroy(&ev->xdestroywindow);
    break;
  case ConfigureRequest:
    on_configure_request(&ev->xconfigurerequest);
    break;
  case ConfigureNotify:
    on_configure_notify(&ev->xconfigure);
    break;
  case PropertyNotify:
    on_property(&ev->xproperty);
    break;
  case ClientMessage:
    on_client_message(&ev->xclient);
    break;
  case Expose:
    on_expose(&ev->xexpose);
    break;
  case MappingNotify:
    on_mapping(&ev->xmapping);
    break;
  default:
    if (g_wm.has_randr && ev->type == g_wm.randr_event + RRScreenChangeNotify) {
      XRRUpdateConfiguration(ev);
      g_wm.screen_dirty = 1;
    } else if (g_wm.has_randr && ev->type == g_wm.randr_event + RRNotify) {
      g_wm.screen_dirty = 1;
    }
    break;
  }
}
