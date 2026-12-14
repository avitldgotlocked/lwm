#include "systray.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>

#include "bar.h"
#include "ewmh.h"
#include "util.h"

#define REQUEST_DOCK 0
#define XEMBED_EMBEDDED_NOTIFY 0
#define XEMBED_MAPPED (1 << 0)

typedef struct {
  Window win;
  int mapped;
} tray_icon_t;

static Window g_tray;
static Atom g_selection;
static int g_owner, g_shown;
static tray_icon_t *g_icons;
static int g_nicons;
static int g_cur_size = 18, g_cur_spacing = 4;

static tray_icon_t *find_icon(Window w) {
  int i;
  for (i = 0; i < g_nicons; i++) {
    if (g_icons[i].win == w) {
      return &g_icons[i];
    }
  }
  return NULL;
}

int lwm_systray_count(void) {
  int i, n = 0;
  for (i = 0; i < g_nicons; i++) {
    n += g_icons[i].mapped;
  }
  return n;
}

static void layout_icons(void) {
  int i, x = 0;
  XWindowAttributes wa;
  int h = g_cur_size;

  if (g_tray && XGetWindowAttributes(g_wm.dpy, g_tray, &wa)) {
    h = wa.height;
  }
  for (i = 0; i < g_nicons; i++) {
    if (!g_icons[i].mapped) {
      continue;
    }
    XMoveResizeWindow(g_wm.dpy, g_icons[i].win, x, (h - g_cur_size) / 2, g_cur_size, g_cur_size);
    x += g_cur_size + g_cur_spacing;
  }
}

static int acquire(void) {
  XSetWindowAttributes wa;
  XEvent ev;
  char name[64];
  long orient = 0;
  VisualID vid = XVisualIDFromVisual(g_wm.visual);
  Window other;

  snprintf(name, sizeof(name), "_NET_SYSTEM_TRAY_S%d", g_wm.screen);
  g_selection = XInternAtom(g_wm.dpy, name, False);
  other = XGetSelectionOwner(g_wm.dpy, g_selection);
  if (other != None && other != g_tray) {
    lwm_warn("another system tray is already running");
    return 0;
  }
  if (!g_tray) {
    memset(&wa, 0, sizeof(wa));
    wa.override_redirect = True;
    wa.event_mask = SubstructureRedirectMask | SubstructureNotifyMask | StructureNotifyMask;
    wa.background_pixmap = ParentRelative;
    g_tray = XCreateWindow(g_wm.dpy, g_wm.root, -1, -1, 1, 1, 0, g_wm.depth, InputOutput,
                           g_wm.visual, CWOverrideRedirect | CWEventMask | CWBackPixmap, &wa);
    lwm_ewmh_set_own_window(g_tray, "lwm-systray", LWM_NET_WM_WINDOW_TYPE_DOCK);
    XChangeProperty(g_wm.dpy, g_tray, g_atoms[LWM_NET_SYSTEM_TRAY_ORIENTATION], XA_CARDINAL, 32,
                    PropModeReplace, (unsigned char *)&orient, 1);
    XChangeProperty(g_wm.dpy, g_tray, g_atoms[LWM_NET_SYSTEM_TRAY_VISUAL], XA_VISUALID, 32,
                    PropModeReplace, (unsigned char *)&vid, 1);
  }
  XSetSelectionOwner(g_wm.dpy, g_selection, g_tray, CurrentTime);
  if (XGetSelectionOwner(g_wm.dpy, g_selection) != g_tray) {
    lwm_warn("could not become the system tray");
    return 0;
  }
  memset(&ev, 0, sizeof(ev));
  ev.xclient.type = ClientMessage;
  ev.xclient.window = g_wm.root;
  ev.xclient.message_type = g_atoms[LWM_MANAGER];
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = CurrentTime;
  ev.xclient.data.l[1] = (long)g_selection;
  ev.xclient.data.l[2] = (long)g_tray;
  XSendEvent(g_wm.dpy, g_wm.root, False, StructureNotifyMask, &ev);
  g_owner = 1;
  lwm_dbg("system tray acquired");
  return 1;
}

void lwm_systray_enable(int on) {
  if (on && !g_owner) {
    acquire();
  }
  if (!on) {
    lwm_systray_hide();
  }
}

static void remove_icon(Window w, int reparent) {
  tray_icon_t *ic = find_icon(w);
  if (!ic) {
    return;
  }
  if (reparent) {
    XSetErrorHandler(lwm_xerror_ignore);
    XSelectInput(g_wm.dpy, w, NoEventMask);
    XUnmapWindow(g_wm.dpy, w);
    XReparentWindow(g_wm.dpy, w, g_wm.root, 0, 0);
    XRemoveFromSaveSet(g_wm.dpy, w);
    XSync(g_wm.dpy, False);
    XSetErrorHandler(lwm_xerror_handler);
  }
  memmove(ic, ic + 1, (g_nicons - (ic - g_icons) - 1) * sizeof(*ic));
  g_nicons--;
  layout_icons();
  lwm_bar_mark_dirty();
}

void lwm_systray_shutdown(void) {
  while (g_nicons > 0) {
    remove_icon(g_icons[0].win, 1);
  }
  free(g_icons);
  g_icons = NULL;
  if (g_owner && XGetSelectionOwner(g_wm.dpy, g_selection) == g_tray) {
    XSetSelectionOwner(g_wm.dpy, g_selection, None, CurrentTime);
  }
  g_owner = 0;
  if (g_tray) {
    XDestroyWindow(g_wm.dpy, g_tray);
  }
  g_tray = None;
  g_shown = 0;
}

static long xembed_flags(Window w, int *has) {
  Atom type;
  int fmt;
  unsigned long n = 0, after;
  long *data = NULL, flags = XEMBED_MAPPED;

  *has = 0;
  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_XEMBED_INFO], 0, 2, False,
                         g_atoms[LWM_XEMBED_INFO], &type, &fmt, &n, &after,
                         (unsigned char **)&data) == Success &&
      data) {
    if (n >= 2) {
      flags = data[1];
      *has = 1;
    }
    XFree(data);
  }
  return flags;
}

static void set_mapped(tray_icon_t *ic, int mapped) {
  if (ic->mapped == mapped) {
    return;
  }
  ic->mapped = mapped;
  if (mapped) {
    XMapRaised(g_wm.dpy, ic->win);
  } else {
    XUnmapWindow(g_wm.dpy, ic->win);
  }
  layout_icons();
  lwm_bar_mark_dirty();
}

static void dock(Window w) {
  XWindowAttributes wa;
  XEvent ev;
  tray_icon_t *ic;
  int has_info;
  long flags;

  if (find_icon(w) || !XGetWindowAttributes(g_wm.dpy, w, &wa)) {
    return;
  }
  lwm_dbg("tray: docking 0x%lx", w);
  XSelectInput(g_wm.dpy, w, PropertyChangeMask);
  XReparentWindow(g_wm.dpy, w, g_tray, 0, 0);
  XResizeWindow(g_wm.dpy, w, g_cur_size, g_cur_size);
  XSetWindowBackgroundPixmap(g_wm.dpy, w, ParentRelative);
  XAddToSaveSet(g_wm.dpy, w);

  g_icons = lwm_xrealloc(g_icons, (g_nicons + 1) * sizeof(*g_icons));
  ic = &g_icons[g_nicons++];
  ic->win = w;
  ic->mapped = 0;

  memset(&ev, 0, sizeof(ev));
  ev.xclient.type = ClientMessage;
  ev.xclient.window = w;
  ev.xclient.message_type = g_atoms[LWM_XEMBED];
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = CurrentTime;
  ev.xclient.data.l[1] = XEMBED_EMBEDDED_NOTIFY;
  ev.xclient.data.l[3] = (long)g_tray;
  ev.xclient.data.l[4] = 0;
  XSendEvent(g_wm.dpy, w, False, NoEventMask, &ev);

  flags = xembed_flags(w, &has_info);
  set_mapped(ic, !has_info || (flags & XEMBED_MAPPED));
  lwm_bar_mark_dirty();
}

int lwm_systray_handle_event(XEvent *ev) {
  tray_icon_t *ic;

  if (!g_tray) {
    return 0;
  }
  switch (ev->type) {
  case ClientMessage:
    if (ev->xclient.window == g_tray &&
        ev->xclient.message_type == g_atoms[LWM_NET_SYSTEM_TRAY_OPCODE]) {
      if (ev->xclient.data.l[1] == REQUEST_DOCK && g_owner) {
        dock((Window)ev->xclient.data.l[2]);
      }
      return 1;
    }
    return 0;
  case SelectionClear:
    if (ev->xselectionclear.selection == g_selection) {
      lwm_warn("lost the system tray to another program");
      g_owner = 0;
      while (g_nicons > 0) {
        remove_icon(g_icons[0].win, 0);
      }
      return 1;
    }
    return 0;
  case DestroyNotify:
    if (find_icon(ev->xdestroywindow.window)) {
      remove_icon(ev->xdestroywindow.window, 0);
      return 1;
    }
    return ev->xdestroywindow.event == g_tray;
  case ReparentNotify:
    if (find_icon(ev->xreparent.window) && ev->xreparent.parent != g_tray) {
      remove_icon(ev->xreparent.window, 0);
      return 1;
    }
    return ev->xreparent.event == g_tray;
  case UnmapNotify:
    if (ev->xunmap.event == g_tray && (ic = find_icon(ev->xunmap.window)) && ic->mapped) {
      ic->mapped = 0;
      layout_icons();
      lwm_bar_mark_dirty();
    }
    return ev->xunmap.event == g_tray || ev->xunmap.window == g_tray;
  case MapRequest:
    if ((ic = find_icon(ev->xmaprequest.window))) {
      set_mapped(ic, 1);
      return 1;
    }
    return 0;
  case ConfigureRequest:
    if (find_icon(ev->xconfigurerequest.window)) {
      layout_icons();
      return 1;
    }
    return 0;
  case PropertyNotify:
    if (ev->xproperty.atom == g_atoms[LWM_XEMBED_INFO] && (ic = find_icon(ev->xproperty.window))) {
      int has;
      long flags = xembed_flags(ic->win, &has);
      set_mapped(ic, !has || (flags & XEMBED_MAPPED));
      return 1;
    }
    return 0;
  case MapNotify:
  case ConfigureNotify:
    return ev->xany.window == g_tray || find_icon(ev->xany.window) != NULL;
  }
  return 0;
}

void lwm_systray_place(lwm_bar_t *b, int x, int y, int w, int h, int icon_size, int spacing) {
  Pixmap bg;
  int i;

  if (!g_tray || !g_owner) {
    return;
  }
  if (w <= 0 || h <= 0) {
    lwm_systray_hide();
    return;
  }
  g_cur_size = icon_size;
  g_cur_spacing = spacing;
  XMoveResizeWindow(g_wm.dpy, g_tray, b->r.x + x, b->r.y + y, w, h);

  bg = XCreatePixmap(g_wm.dpy, g_tray, w, h, g_wm.depth);
  XCopyArea(g_wm.dpy, b->pm, bg, g_wm.gc, x, y, w, h, 0, 0);
  XSetWindowBackgroundPixmap(g_wm.dpy, g_tray, bg);
  XFreePixmap(g_wm.dpy, bg);
  XClearWindow(g_wm.dpy, g_tray);

  layout_icons();
  if (!g_shown) {
    XMapRaised(g_wm.dpy, g_tray);
    g_shown = 1;
  }
  for (i = 0; i < g_nicons; i++) {
    if (g_icons[i].mapped) {
      XClearArea(g_wm.dpy, g_icons[i].win, 0, 0, 0, 0, True);
    }
  }
}

void lwm_systray_hide(void) {
  if (g_tray && g_shown) {
    XUnmapWindow(g_wm.dpy, g_tray);
  }
  g_shown = 0;
}

Window lwm_systray_window(void) {
  return g_tray && g_shown ? g_tray : None;
}

void lwm_systray_raise(void) {
  if (g_tray && g_shown) {
    XRaiseWindow(g_wm.dpy, g_tray);
  }
}
