#include "ewmh.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>

#include "util.h"

Atom g_atoms[LWM_ATOM_LAST];

static const char *g_atom_names[LWM_ATOM_LAST] = {
    [LWM_WM_PROTOCOLS] = "WM_PROTOCOLS",
    [LWM_WM_DELETE_WINDOW] = "WM_DELETE_WINDOW",
    [LWM_WM_TAKE_FOCUS] = "WM_TAKE_FOCUS",
    [LWM_WM_STATE] = "WM_STATE",
    [LWM_WM_CHANGE_STATE] = "WM_CHANGE_STATE",
    [LWM_NET_SUPPORTED] = "_NET_SUPPORTED",
    [LWM_NET_SUPPORTING_WM_CHECK] = "_NET_SUPPORTING_WM_CHECK",
    [LWM_NET_WM_NAME] = "_NET_WM_NAME",
    [LWM_NET_CLIENT_LIST] = "_NET_CLIENT_LIST",
    [LWM_NET_CLIENT_LIST_STACKING] = "_NET_CLIENT_LIST_STACKING",
    [LWM_NET_ACTIVE_WINDOW] = "_NET_ACTIVE_WINDOW",
    [LWM_NET_CLOSE_WINDOW] = "_NET_CLOSE_WINDOW",
    [LWM_NET_NUMBER_OF_DESKTOPS] = "_NET_NUMBER_OF_DESKTOPS",
    [LWM_NET_CURRENT_DESKTOP] = "_NET_CURRENT_DESKTOP",
    [LWM_NET_DESKTOP_GEOMETRY] = "_NET_DESKTOP_GEOMETRY",
    [LWM_NET_DESKTOP_VIEWPORT] = "_NET_DESKTOP_VIEWPORT",
    [LWM_NET_WORKAREA] = "_NET_WORKAREA",
    [LWM_NET_WM_DESKTOP] = "_NET_WM_DESKTOP",
    [LWM_NET_WM_STATE] = "_NET_WM_STATE",
    [LWM_NET_WM_STATE_FULLSCREEN] = "_NET_WM_STATE_FULLSCREEN",
    [LWM_NET_WM_STATE_MAXIMIZED_VERT] = "_NET_WM_STATE_MAXIMIZED_VERT",
    [LWM_NET_WM_STATE_MAXIMIZED_HORZ] = "_NET_WM_STATE_MAXIMIZED_HORZ",
    [LWM_NET_WM_STATE_HIDDEN] = "_NET_WM_STATE_HIDDEN",
    [LWM_NET_WM_STATE_SHADED] = "_NET_WM_STATE_SHADED",
    [LWM_NET_WM_STATE_FOCUSED] = "_NET_WM_STATE_FOCUSED",
    [LWM_NET_WM_STATE_STICKY] = "_NET_WM_STATE_STICKY",
    [LWM_NET_WM_STATE_ABOVE] = "_NET_WM_STATE_ABOVE",
    [LWM_NET_WM_STATE_BELOW] = "_NET_WM_STATE_BELOW",
    [LWM_NET_WM_STATE_SKIP_TASKBAR] = "_NET_WM_STATE_SKIP_TASKBAR",
    [LWM_NET_WM_STATE_SKIP_PAGER] = "_NET_WM_STATE_SKIP_PAGER",
    [LWM_NET_DESKTOP_NAMES] = "_NET_DESKTOP_NAMES",
    [LWM_NET_WM_WINDOW_TYPE] = "_NET_WM_WINDOW_TYPE",
    [LWM_NET_WM_WINDOW_TYPE_NORMAL] = "_NET_WM_WINDOW_TYPE_NORMAL",
    [LWM_NET_WM_WINDOW_TYPE_DOCK] = "_NET_WM_WINDOW_TYPE_DOCK",
    [LWM_NET_WM_WINDOW_TYPE_DESKTOP] = "_NET_WM_WINDOW_TYPE_DESKTOP",
    [LWM_NET_WM_WINDOW_TYPE_DIALOG] = "_NET_WM_WINDOW_TYPE_DIALOG",
    [LWM_NET_WM_WINDOW_TYPE_SPLASH] = "_NET_WM_WINDOW_TYPE_SPLASH",
    [LWM_NET_WM_WINDOW_TYPE_NOTIFICATION] = "_NET_WM_WINDOW_TYPE_NOTIFICATION",
    [LWM_NET_WM_WINDOW_TYPE_UTILITY] = "_NET_WM_WINDOW_TYPE_UTILITY",
    [LWM_NET_WM_WINDOW_TYPE_POPUP_MENU] = "_NET_WM_WINDOW_TYPE_POPUP_MENU",
    [LWM_NET_WM_WINDOW_TYPE_DND] = "_NET_WM_WINDOW_TYPE_DND",
    [LWM_NET_WM_WINDOW_OPACITY] = "_NET_WM_WINDOW_OPACITY",
    [LWM_NET_WM_WINDOW_TYPE_MENU] = "_NET_WM_WINDOW_TYPE_MENU",
    [LWM_NET_WM_WINDOW_TYPE_DROPDOWN_MENU] = "_NET_WM_WINDOW_TYPE_DROPDOWN_MENU",
    [LWM_NET_WM_WINDOW_TYPE_TOOLTIP] = "_NET_WM_WINDOW_TYPE_TOOLTIP",
    [LWM_NET_WM_WINDOW_TYPE_COMBO] = "_NET_WM_WINDOW_TYPE_COMBO",
    [LWM_NET_WM_WINDOW_TYPE_TOOLBAR] = "_NET_WM_WINDOW_TYPE_TOOLBAR",
    [LWM_NET_WM_STATE_MODAL] = "_NET_WM_STATE_MODAL",
    [LWM_NET_WM_STRUT] = "_NET_WM_STRUT",
    [LWM_NET_WM_STRUT_PARTIAL] = "_NET_WM_STRUT_PARTIAL",
    [LWM_NET_FRAME_EXTENTS] = "_NET_FRAME_EXTENTS",
    [LWM_NET_REQUEST_FRAME_EXTENTS] = "_NET_REQUEST_FRAME_EXTENTS",
    [LWM_MOTIF_WM_HINTS] = "_MOTIF_WM_HINTS",
    [LWM_UTF8_STRING] = "UTF8_STRING",
    [LWM_COMMAND] = "_LWM_COMMAND",
    [LWM_NET_WM_ICON] = "_NET_WM_ICON",
    [LWM_NET_SYSTEM_TRAY_OPCODE] = "_NET_SYSTEM_TRAY_OPCODE",
    [LWM_NET_SYSTEM_TRAY_ORIENTATION] = "_NET_SYSTEM_TRAY_ORIENTATION",
    [LWM_NET_SYSTEM_TRAY_VISUAL] = "_NET_SYSTEM_TRAY_VISUAL",
    [LWM_MANAGER] = "MANAGER",
    [LWM_XEMBED] = "_XEMBED",
    [LWM_XEMBED_INFO] = "_XEMBED_INFO",
    [LWM_NET_WM_CM_S] = "_NET_WM_CM_S0",
};

static void set_cardinals(Window w, Atom prop, const long *v, int n) {
  XChangeProperty(g_wm.dpy, w, prop, XA_CARDINAL, 32, PropModeReplace, (const unsigned char *)v, n);
}

void lwm_ewmh_init(void) {
  long zero[2] = {0, 0};

  XInternAtoms(g_wm.dpy, (char **)g_atom_names, LWM_ATOM_LAST, False, g_atoms);
  if (g_wm.screen != 0) {
    char name[32];
    snprintf(name, sizeof(name), "_NET_WM_CM_S%d", g_wm.screen);
    g_atoms[LWM_NET_WM_CM_S] = XInternAtom(g_wm.dpy, name, False);
  }

  g_wm.wmcheck = XCreateSimpleWindow(g_wm.dpy, g_wm.root, -1, -1, 1, 1, 0, 0, 0);
  XChangeProperty(g_wm.dpy, g_wm.wmcheck, g_atoms[LWM_NET_SUPPORTING_WM_CHECK], XA_WINDOW, 32,
                  PropModeReplace, (unsigned char *)&g_wm.wmcheck, 1);
  XChangeProperty(g_wm.dpy, g_wm.wmcheck, g_atoms[LWM_NET_WM_NAME], g_atoms[LWM_UTF8_STRING], 8,
                  PropModeReplace, (const unsigned char *)"lwm", 3);
  XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_SUPPORTING_WM_CHECK], XA_WINDOW, 32,
                  PropModeReplace, (unsigned char *)&g_wm.wmcheck, 1);
  XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_SUPPORTED], XA_ATOM, 32, PropModeReplace,
                  (unsigned char *)&g_atoms[LWM_NET_SUPPORTED],
                  LWM_NET_LAST - LWM_NET_SUPPORTED + 1);

  (void)zero;
  lwm_ewmh_set_desktop_geometry();
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST]);
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST_STACKING]);
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_ACTIVE_WINDOW]);
}

void lwm_ewmh_cleanup(void) {
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_SUPPORTING_WM_CHECK]);
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_ACTIVE_WINDOW]);
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST]);
  XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST_STACKING]);
  XDestroyWindow(g_wm.dpy, g_wm.wmcheck);
}

void lwm_ewmh_set_desktop_geometry(void) {
  long geom[2] = {g_wm.sw, g_wm.sh};
  set_cardinals(g_wm.root, g_atoms[LWM_NET_DESKTOP_GEOMETRY], geom, 2);
}

void lwm_ewmh_update_client_list(void) {
  lwm_client_t *c;
  Window *list;
  int n = 0, i;

  for (c = g_wm.clients; c; c = c->next) {
    n++;
  }
  list = lwm_xcalloc(n, sizeof(Window));

  i = 0;
  for (c = g_wm.clients; c; c = c->next) {
    list[i++] = c->win;
  }
  XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST], XA_WINDOW, 32, PropModeReplace,
                  (unsigned char *)list, n);

  i = n;
  for (c = g_wm.stack; c; c = c->snext) {
    list[--i] = c->win;
  }
  XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_CLIENT_LIST_STACKING], XA_WINDOW, 32,
                  PropModeReplace, (unsigned char *)(list + i), n - i);
  free(list);
}

void lwm_ewmh_set_active(Window w) {
  if (w == None) {
    XDeleteProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_ACTIVE_WINDOW]);
  } else {
    XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_ACTIVE_WINDOW], XA_WINDOW, 32,
                    PropModeReplace, (unsigned char *)&w, 1);
  }
}

void lwm_ewmh_set_workarea(void) {
  lwm_rect_t r = g_wm.nmons ? g_wm.mons[0].work : (lwm_rect_t){0, 0, g_wm.sw, g_wm.sh};
  int n = MAX(g_wm.cfg.ndesktops, 1), i;
  long *v = lwm_xcalloc(4 * n, sizeof(long));
  for (i = 0; i < n; i++) {
    v[4 * i] = r.x;
    v[4 * i + 1] = r.y;
    v[4 * i + 2] = r.w;
    v[4 * i + 3] = r.h;
  }
  set_cardinals(g_wm.root, g_atoms[LWM_NET_WORKAREA], v, 4 * n);
  free(v);
}

void lwm_ewmh_set_desktops(void) {
  int n = MAX(g_wm.cfg.ndesktops, 1), i;
  long count = n, cur = g_wm.desktop;
  long *vp = lwm_xcalloc(2 * n, sizeof(long));
  size_t len = 0;
  char *names;

  set_cardinals(g_wm.root, g_atoms[LWM_NET_NUMBER_OF_DESKTOPS], &count, 1);
  set_cardinals(g_wm.root, g_atoms[LWM_NET_CURRENT_DESKTOP], &cur, 1);
  set_cardinals(g_wm.root, g_atoms[LWM_NET_DESKTOP_VIEWPORT], vp, 2 * n);
  free(vp);
  for (i = 0; i < n; i++) {
    len += strlen(g_wm.cfg.desktop_names[i]) + 1;
  }
  names = lwm_xmalloc(len + 1);
  for (i = 0, len = 0; i < n; i++) {
    size_t l = strlen(g_wm.cfg.desktop_names[i]) + 1;
    memcpy(names + len, g_wm.cfg.desktop_names[i], l);
    len += l;
  }
  XChangeProperty(g_wm.dpy, g_wm.root, g_atoms[LWM_NET_DESKTOP_NAMES], g_atoms[LWM_UTF8_STRING], 8,
                  PropModeReplace, (unsigned char *)names, (int)len);
  free(names);
  lwm_ewmh_set_workarea();
}

void lwm_ewmh_set_client_desktop(lwm_client_t *c) {
  long d = c->sticky ? 0xFFFFFFFFL : c->desktop;
  set_cardinals(c->win, g_atoms[LWM_NET_WM_DESKTOP], &d, 1);
}

long lwm_ewmh_get_client_desktop(Window w) {
  Atom type;
  int fmt;
  unsigned long n = 0, after;
  long *data = NULL, d = -2;
  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_DESKTOP], 0, 1, False, XA_CARDINAL, &type,
                         &fmt, &n, &after, (unsigned char **)&data) == Success &&
      data) {
    if (n == 1) {
      d = data[0] == 0xFFFFFFFFL || (unsigned long)data[0] == 0xFFFFFFFFUL ? -1 : data[0];
    }
    XFree(data);
  }
  return d;
}

void lwm_ewmh_set_frame_extents(Window w, int left, int right, int top, int bottom) {
  long v[4] = {left, right, top, bottom};
  set_cardinals(w, g_atoms[LWM_NET_FRAME_EXTENTS], v, 4);
}

void lwm_ewmh_set_state(lwm_client_t *c) {
  Atom st[16];
  int n = 0;

  if (c->fullscreen) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_FULLSCREEN];
  }
  if (c->maximized) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_MAXIMIZED_VERT];
    st[n++] = g_atoms[LWM_NET_WM_STATE_MAXIMIZED_HORZ];
  }
  if (c->iconified) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_HIDDEN];
  }
  if (c->shaded) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_SHADED];
  }
  if (c == g_wm.focused) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_FOCUSED];
  }
  if (c->sticky) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_STICKY];
  }
  if (c->layer == LWM_LAYER_ABOVE) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_ABOVE];
  }
  if (c->layer == LWM_LAYER_BELOW) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_BELOW];
  }
  if (c->skip_taskbar) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_SKIP_TASKBAR];
  }
  if (c->skip_pager) {
    st[n++] = g_atoms[LWM_NET_WM_STATE_SKIP_PAGER];
  }
  XChangeProperty(g_wm.dpy, c->win, g_atoms[LWM_NET_WM_STATE], XA_ATOM, 32, PropModeReplace,
                  (unsigned char *)st, n);
}

int lwm_ewmh_has_atom(Window w, Atom prop, Atom value) {
  Atom type, *list = NULL;
  int fmt;
  unsigned long n = 0, after, i;
  int found = 0;

  if (XGetWindowProperty(g_wm.dpy, w, prop, 0, 64, False, XA_ATOM, &type, &fmt, &n, &after,
                         (unsigned char **)&list) != Success ||
      !list) {
    return 0;
  }
  if (type == XA_ATOM && fmt == 32) {
    for (i = 0; i < n && !found; i++) {
      found = list[i] == value;
    }
  }
  XFree(list);
  return found;
}

static int get_cardinals(Window w, Atom prop, long *out, unsigned long want) {
  Atom type;
  int fmt;
  unsigned long n = 0, after, i;
  long *data = NULL;
  int ok = 0;

  if (XGetWindowProperty(g_wm.dpy, w, prop, 0, want, False, XA_CARDINAL, &type, &fmt, &n, &after,
                         (unsigned char **)&data) != Success ||
      !data) {
    return 0;
  }
  if (type == XA_CARDINAL && fmt == 32 && n >= want) {
    for (i = 0; i < want; i++) {
      out[i] = data[i];
    }
    ok = 1;
  }
  XFree(data);
  return ok;
}

int lwm_ewmh_get_strut(Window w, long strut[4]) {
  long partial[12];
  if (get_cardinals(w, g_atoms[LWM_NET_WM_STRUT_PARTIAL], partial, 12)) {
    memcpy(strut, partial, 4 * sizeof(long));
    return 1;
  }
  return get_cardinals(w, g_atoms[LWM_NET_WM_STRUT], strut, 4);
}

int lwm_motif_no_decorations(Window w) {
  Atom type;
  int fmt;
  unsigned long n = 0, after;
  long *hints = NULL;
  int nodecor = 0;

  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_MOTIF_WM_HINTS], 0, 5, False,
                         g_atoms[LWM_MOTIF_WM_HINTS], &type, &fmt, &n, &after,
                         (unsigned char **)&hints) != Success ||
      !hints) {
    return 0;
  }
  if (n >= 3 && (hints[0] & 2) && hints[2] == 0) {
    nodecor = 1;
  }
  XFree(hints);
  return nodecor;
}

void lwm_icccm_set_state(lwm_client_t *c, long state) {
  long data[2] = {state, None};
  XChangeProperty(g_wm.dpy, c->win, g_atoms[LWM_WM_STATE], g_atoms[LWM_WM_STATE], 32,
                  PropModeReplace, (unsigned char *)data, 2);
}

long lwm_icccm_get_state(Window w) {
  Atom type;
  int fmt;
  unsigned long n = 0, after;
  long *data = NULL, state = -1;

  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_WM_STATE], 0, 2, False, g_atoms[LWM_WM_STATE],
                         &type, &fmt, &n, &after, (unsigned char **)&data) != Success ||
      !data) {
    return -1;
  }
  if (n > 0) {
    state = data[0];
  }
  XFree(data);
  return state;
}

static void utf8_fix_tail(char *s) {
  size_t len = strlen(s), i = len, need;
  unsigned char ch;

  while (i > 0 && ((unsigned char)s[i - 1] & 0xC0) == 0x80) {
    i--;
  }
  if (i == 0) {
    return;
  }
  ch = (unsigned char)s[i - 1];
  need = ch >= 0xF0 ? 4 : ch >= 0xE0 ? 3 : ch >= 0xC0 ? 2 : 1;
  if (len - (i - 1) < need) {
    s[i - 1] = '\0';
  }
}

int lwm_get_text_prop(Window w, Atom prop, char *buf, size_t size) {
  XTextProperty tp = {0};
  char **list = NULL;
  int n = 0;

  if (!buf || size == 0) {
    return 0;
  }
  buf[0] = '\0';
  if (!XGetTextProperty(g_wm.dpy, w, &tp, prop) || !tp.nitems || !tp.value) {
    if (tp.value) {
      XFree(tp.value);
    }
    return 0;
  }
  if (tp.encoding == g_atoms[LWM_UTF8_STRING]) {
    strncpy(buf, (char *)tp.value, size - 1);
  } else if (Xutf8TextPropertyToTextList(g_wm.dpy, &tp, &list, &n) >= Success && n > 0 && list) {
    strncpy(buf, list[0], size - 1);
    XFreeStringList(list);
  }
  buf[size - 1] = '\0';
  utf8_fix_tail(buf);
  XFree(tp.value);
  return buf[0] != '\0';
}

int lwm_send_protocol(lwm_client_t *c, Atom proto) {
  Atom *protos = NULL;
  int n = 0;
  int exists = 0;
  XEvent ev;

  if (XGetWMProtocols(g_wm.dpy, c->win, &protos, &n)) {
    while (!exists && n--) {
      exists = protos[n] == proto;
    }
    XFree(protos);
  }
  if (exists) {
    memset(&ev, 0, sizeof(ev));
    ev.type = ClientMessage;
    ev.xclient.window = c->win;
    ev.xclient.message_type = g_atoms[LWM_WM_PROTOCOLS];
    ev.xclient.format = 32;
    ev.xclient.data.l[0] = (long)proto;
    ev.xclient.data.l[1] = CurrentTime;
    XSendEvent(g_wm.dpy, c->win, False, NoEventMask, &ev);
  }
  return exists;
}

void lwm_ewmh_set_window_type(Window w, int type_atom) {
  Atom t = g_atoms[type_atom];
  XChangeProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_WINDOW_TYPE], XA_ATOM, 32, PropModeReplace,
                  (unsigned char *)&t, 1);
}

void lwm_ewmh_set_own_window(Window w, const char *name, int type_atom) {
  XClassHint ch = {(char *)name, (char *)"Lwm"};
  XStoreName(g_wm.dpy, w, name);
  XChangeProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_NAME], g_atoms[LWM_UTF8_STRING], 8,
                  PropModeReplace, (const unsigned char *)name, (int)strlen(name));
  XSetClassHint(g_wm.dpy, w, &ch);
  lwm_ewmh_set_window_type(w, type_atom);
}

void lwm_ewmh_set_opacity(Window w, double opacity) {
  unsigned long v;
  if (opacity < 0) {
    XDeleteProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_WINDOW_OPACITY]);
    return;
  }
  v = (unsigned long)(CLAMP(opacity, 0.0, 1.0) * 0xffffffffu);
  XChangeProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_WINDOW_OPACITY], XA_CARDINAL, 32, PropModeReplace,
                  (unsigned char *)&v, 1);
}

double lwm_ewmh_get_opacity(Window w) {
  Atom type;
  int fmt;
  unsigned long n, after;
  unsigned char *data = NULL;
  double v = -1;
  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_WINDOW_OPACITY], 0, 1, False, XA_CARDINAL,
                         &type, &fmt, &n, &after, &data) == Success &&
      data && n == 1 && fmt == 32) {
    v = (double)(*(unsigned long *)data & 0xffffffffu) / 0xffffffffu;
  }
  if (data) {
    XFree(data);
  }
  return v;
}

int lwm_ewmh_compositing(void) {
  return XGetSelectionOwner(g_wm.dpy, g_atoms[LWM_NET_WM_CM_S]) != None;
}
