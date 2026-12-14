#include "client.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>

#include "layout.h"
#include "notify.h"
#include "session.h"
#include "deskicon.h"
#include "bar.h"
#include "ewmh.h"
#include "frame.h"
#include "icon.h"
#include "monitor.h"
#include "script.h"
#include "systray.h"
#include "launcher.h"
#include "util.h"

#define FRAME_EVENTS                                                                               \
  (SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask | ButtonReleaseMask |       \
   PointerMotionMask | EnterWindowMask | LeaveWindowMask | ExposureMask)

lwm_client_t *lwm_client_find(Window w) {
  lwm_client_t *c;
  if (w == None) {
    return NULL;
  }
  for (c = g_wm.clients; c; c = c->next) {
    if (c->win == w || c->frame == w) {
      return c;
    }
  }
  return NULL;
}

static void attach(lwm_client_t *c) {
  lwm_client_t **tc;
  for (tc = &g_wm.clients; *tc; tc = &(*tc)->next)
    ;
  c->next = NULL;
  *tc = c;
}

static void detach(lwm_client_t *c) {
  lwm_client_t **tc;
  for (tc = &g_wm.clients; *tc && *tc != c; tc = &(*tc)->next)
    ;
  if (*tc) {
    *tc = c->next;
  }
}

static void stack_remove(lwm_client_t *c) {
  lwm_client_t **tc;
  for (tc = &g_wm.stack; *tc && *tc != c; tc = &(*tc)->snext)
    ;
  if (*tc) {
    *tc = c->snext;
  }
}

static void fhist_remove(lwm_client_t *c) {
  lwm_client_t **tc;
  for (tc = &g_wm.fhist; *tc && *tc != c; tc = &(*tc)->fnext)
    ;
  if (*tc) {
    *tc = c->fnext;
  }
}

int lwm_client_mru(lwm_client_t **out, int max, int this_desktop) {
  lwm_client_t *c;
  int n = 0;
  for (c = g_wm.fhist; c && n < max; c = c->fnext) {
    if (!this_desktop || lwm_client_on_desktop(c)) {
      out[n++] = c;
    }
  }
  for (c = g_wm.clients; c && n < max; c = c->next) {
    lwm_client_t *f;
    for (f = g_wm.fhist; f && f != c; f = f->fnext)
      ;
    if (!f && (!this_desktop || lwm_client_on_desktop(c))) {
      out[n++] = c;
    }
  }
  return n;
}

void lwm_clients_swap(lwm_client_t *a, lwm_client_t *b) {
  lwm_client_t **v, *c;
  int n = 0, i, ia = -1, ib = -1;

  if (a == b) {
    return;
  }
  for (c = g_wm.clients; c; c = c->next) {
    n++;
  }
  v = lwm_xmalloc(n * sizeof(*v));
  for (i = 0, c = g_wm.clients; c; c = c->next, i++) {
    v[i] = c;
    if (c == a) {
      ia = i;
    }
    if (c == b) {
      ib = i;
    }
  }
  if (ia >= 0 && ib >= 0) {
    v[ia] = b;
    v[ib] = a;
    for (i = 0; i < n; i++) {
      v[i]->next = i + 1 < n ? v[i + 1] : NULL;
    }
    g_wm.clients = v[0];
  }
  free(v);
}

static void stack_push(lwm_client_t *c) {
  c->snext = g_wm.stack;
  g_wm.stack = c;
}

static void stack_append(lwm_client_t *c) {
  lwm_client_t **tc;
  for (tc = &g_wm.stack; *tc; tc = &(*tc)->snext)
    ;
  c->snext = NULL;
  *tc = c;
}

int lwm_client_bw(const lwm_client_t *c) {
  if (!c->decorated || c->fullscreen) {
    return 0;
  }
  return c->fs && c->fs->border_width >= 0 ? c->fs->border_width : g_wm.theme.border_width;
}

int lwm_client_th(const lwm_client_t *c) {
  if (!c->decorated || c->fullscreen) {
    return 0;
  }
  if (c->titlebar == 0 || (c->titlebar < 0 && !g_wm.cfg.titlebars)) {
    return 0;
  }
  return c->fs && c->fs->title_height >= 0 ? c->fs->title_height : g_wm.theme.title_height;
}

void lwm_client_frame_size(const lwm_client_t *c, int *fw, int *fh) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c);
  *fw = c->w + 2 * bw;
  *fh = (c->shaded ? 0 : c->h) + th + 2 * bw;
}

lwm_monitor_t *lwm_client_monitor(const lwm_client_t *c) {
  int fw, fh;
  lwm_client_frame_size(c, &fw, &fh);
  return lwm_monitor_at(c->x + fw / 2, c->y + fh / 2);
}

void lwm_client_send_configure(lwm_client_t *c) {
  XConfigureEvent ce;
  int bw = lwm_client_bw(c), th = lwm_client_th(c);

  memset(&ce, 0, sizeof(ce));
  ce.type = ConfigureNotify;
  ce.display = g_wm.dpy;
  ce.event = c->win;
  ce.window = c->win;
  ce.x = c->x + bw;
  ce.y = c->y + bw + th;
  ce.width = c->w;
  ce.height = c->h;
  ce.border_width = 0;
  ce.above = None;
  ce.override_redirect = False;
  XSendEvent(g_wm.dpy, c->win, False, StructureNotifyMask, (XEvent *)&ce);
}

void lwm_client_configure(lwm_client_t *c) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c), fw, fh;

  lwm_client_frame_size(c, &fw, &fh);
  XMoveResizeWindow(g_wm.dpy, c->frame, c->x, c->y, MAX(fw, 1), MAX(fh, 1));
  XMoveResizeWindow(g_wm.dpy, c->win, bw, c->shaded ? fh : bw + th, MAX(c->w, 1), MAX(c->h, 1));
  lwm_client_send_configure(c);
  lwm_frame_draw(c);
}

void lwm_client_move(lwm_client_t *c, int x, int y) {
  if (c->x == x && c->y == y) {
    return;
  }
  c->x = x;
  c->y = y;
  XMoveWindow(g_wm.dpy, c->frame, x, y);
  lwm_client_send_configure(c);
}

void lwm_client_update_size_hints(lwm_client_t *c) {
  XSizeHints h;
  long supplied;

  memset(&h, 0, sizeof(h));
  if (!XGetWMNormalHints(g_wm.dpy, c->win, &h, &supplied)) {
    h.flags = 0;
  }
  if (h.flags & PBaseSize) {
    c->basew = h.base_width;
    c->baseh = h.base_height;
  } else if (h.flags & PMinSize) {
    c->basew = h.min_width;
    c->baseh = h.min_height;
  } else {
    c->basew = c->baseh = 0;
  }
  if (h.flags & PResizeInc) {
    c->incw = h.width_inc;
    c->inch = h.height_inc;
  } else {
    c->incw = c->inch = 0;
  }
  if (h.flags & PMaxSize) {
    c->maxw = h.max_width;
    c->maxh = h.max_height;
  } else {
    c->maxw = c->maxh = 0;
  }
  if (h.flags & PMinSize) {
    c->minw = h.min_width;
    c->minh = h.min_height;
  } else if (h.flags & PBaseSize) {
    c->minw = h.base_width;
    c->minh = h.base_height;
  } else {
    c->minw = c->minh = 0;
  }
  c->hints_pos = (h.flags & (USPosition | PPosition)) != 0;
}

void lwm_client_apply_size_hints(const lwm_client_t *c, int *w, int *h) {
  if (c->minw > 0) {
    *w = MAX(*w, c->minw);
  }
  if (c->minh > 0) {
    *h = MAX(*h, c->minh);
  }
  if (c->incw > 0 && *w > c->basew) {
    *w -= (*w - c->basew) % c->incw;
  }
  if (c->inch > 0 && *h > c->baseh) {
    *h -= (*h - c->baseh) % c->inch;
  }
  if (c->maxw > 0) {
    *w = MIN(*w, c->maxw);
  }
  if (c->maxh > 0) {
    *h = MIN(*h, c->maxh);
  }
  *w = MAX(*w, 1);
  *h = MAX(*h, 1);
}

void lwm_client_update_wm_hints(lwm_client_t *c) {
  XWMHints *h = XGetWMHints(g_wm.dpy, c->win);
  if (!h) {
    c->never_focus = 0;
    return;
  }
  if (c->urgent != ((h->flags & XUrgencyHint) != 0)) {
    lwm_bar_mark_dirty();
  }
  c->urgent = (h->flags & XUrgencyHint) != 0;
  c->never_focus = (h->flags & InputHint) ? !h->input : 0;
  XFree(h);
}

int lwm_client_update_title(lwm_client_t *c) {
  char old[sizeof(c->title)];

  memcpy(old, c->title, sizeof(old));
  if (!lwm_get_text_prop(c->win, g_atoms[LWM_NET_WM_NAME], c->title, sizeof(c->title))) {
    lwm_get_text_prop(c->win, XA_WM_NAME, c->title, sizeof(c->title));
  }
  if (strcmp(old, c->title) == 0) {
    return 0;
  }
  lwm_bar_mark_dirty();
  return 1;
}

static void update_class(lwm_client_t *c) {
  XClassHint ch = {NULL, NULL};
  c->res_class[0] = c->res_name[0] = '\0';
  if (!XGetClassHint(g_wm.dpy, c->win, &ch)) {
    return;
  }
  if (ch.res_class) {
    snprintf(c->res_class, sizeof(c->res_class), "%s", ch.res_class);
  }
  if (ch.res_name) {
    snprintf(c->res_name, sizeof(c->res_name), "%s", ch.res_name);
  }
  XFree(ch.res_class);
  XFree(ch.res_name);
}

static int has_type(Window w, int type) {
  return lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_WINDOW_TYPE], g_atoms[type]);
}

static int is_popup(Window w) {
  return has_type(w, LWM_NET_WM_WINDOW_TYPE_POPUP_MENU) ||
         has_type(w, LWM_NET_WM_WINDOW_TYPE_DROPDOWN_MENU) ||
         has_type(w, LWM_NET_WM_WINDOW_TYPE_TOOLTIP) || has_type(w, LWM_NET_WM_WINDOW_TYPE_COMBO) ||
         has_type(w, LWM_NET_WM_WINDOW_TYPE_DND) ||
         has_type(w, LWM_NET_WM_WINDOW_TYPE_NOTIFICATION);
}

static int want_decorations(Window w) {
  if (lwm_motif_no_decorations(w)) {
    return 0;
  }
  return !has_type(w, LWM_NET_WM_WINDOW_TYPE_SPLASH) &&
         !has_type(w, LWM_NET_WM_WINDOW_TYPE_DESKTOP) && !is_popup(w);
}

void lwm_client_update_float_hint(lwm_client_t *c) {
  static const int types[] = {
      LWM_NET_WM_WINDOW_TYPE_DIALOG,  LWM_NET_WM_WINDOW_TYPE_UTILITY, LWM_NET_WM_WINDOW_TYPE_SPLASH,
      LWM_NET_WM_WINDOW_TYPE_TOOLBAR, LWM_NET_WM_WINDOW_TYPE_MENU,
  };
  size_t i;
  int f = c->transient_for != None || is_popup(c->win) ||
          (c->minw > 0 && c->minw == c->maxw && c->minh > 0 && c->minh == c->maxh) ||
          lwm_ewmh_has_atom(c->win, g_atoms[LWM_NET_WM_STATE], g_atoms[LWM_NET_WM_STATE_MODAL]);
  for (i = 0; i < LENGTH(types) && !f; i++) {
    f = has_type(c->win, types[i]);
  }
  c->auto_float = f;
  c->floating = c->float_pref >= 0 ? c->float_pref != 0 : f;
}

void lwm_client_update_frame_extents(lwm_client_t *c) {
  int bw = lwm_client_bw(c), th = lwm_client_th(c);
  lwm_ewmh_set_frame_extents(c->win, bw, bw, bw + th, bw);
}

void lwm_client_update_decorations(lwm_client_t *c) {
  int d = !c->force_undecorated && want_decorations(c->win);
  if (d == c->decorated) {
    return;
  }
  c->decorated = d;
  if (!d) {
    c->shaded = 0;
  }
  lwm_client_update_frame_extents(c);
  lwm_client_configure(c);
}

static long overlap(int x, int y, int w, int h, const lwm_client_t *self) {
  const lwm_client_t *o;
  long total = 0;
  for (o = g_wm.clients; o; o = o->next) {
    int ow, oh, ix, iy;
    if (o == self || !lwm_client_visible(o) || o->frame == None) {
      continue;
    }
    lwm_client_frame_size(o, &ow, &oh);
    ix = MIN(x + w, o->x + ow) - MAX(x, o->x);
    iy = MIN(y + h, o->y + oh) - MAX(y, o->y);
    if (ix > 0 && iy > 0) {
      total += (long)ix * iy * (o->layer == LWM_LAYER_ABOVE ? 2 : 1);
    }
  }
  for (o = g_wm.clients; o; o = o->next) {
    lwm_rect_t r;
    int ix, iy;
    if (o == self || !lwm_deskicon_rect(o, &r)) {
      continue;
    }
    ix = MIN(x + w, r.x + r.w) - MAX(x, r.x);
    iy = MIN(y + h, r.y + r.h) - MAX(y, r.y);
    if (ix > 0 && iy > 0) {
      total += (long)ix * iy * 2;
    }
  }
  return total;
}

static void place_smart(lwm_client_t *c, lwm_rect_t r, int fw, int fh) {
  int *xs = NULL, *ys = NULL, nx = 0, ny = 0, i, j;
  long best = -1;
  int bx = r.x, by = r.y;
  const lwm_client_t *o;

#define ADD(arr, n, v)                                                                             \
  do {                                                                                             \
    arr = lwm_xrealloc(arr, (n + 1) * sizeof(int));                                                \
    arr[n++] = (v);                                                                                \
  } while (0)
  ADD(xs, nx, r.x);
  ADD(xs, nx, r.x + r.w - fw);
  ADD(ys, ny, r.y);
  ADD(ys, ny, r.y + r.h - fh);
  for (o = g_wm.clients; o; o = o->next) {
    int ow, oh;
    lwm_rect_t ir;
    if (lwm_deskicon_rect(o, &ir)) {
      ADD(xs, nx, ir.x + ir.w);
      ADD(ys, ny, ir.y - fh);
    }
    if (o == c || !lwm_client_visible(o) || o->frame == None) {
      continue;
    }
    lwm_client_frame_size(o, &ow, &oh);
    ADD(xs, nx, o->x + ow);
    ADD(xs, nx, o->x - fw);
    ADD(ys, ny, o->y + oh);
    ADD(ys, ny, o->y - fh);
  }
#undef ADD
  for (i = 0; i < ny; i++) {
    for (j = 0; j < nx; j++) {
      int x = xs[j], y = ys[i];
      long ov;
      if (x < r.x || y < r.y || (fw <= r.w && x + fw > r.x + r.w) ||
          (fh <= r.h && y + fh > r.y + r.h)) {
        continue;
      }
      ov = overlap(x, y, fw, fh, c);
      if (best < 0 || ov < best || (ov == best && (y < by || (y == by && x < bx)))) {
        best = ov;
        bx = x;
        by = y;
      }
    }
  }
  free(xs);
  free(ys);
  c->x = bx;
  c->y = by;
}

static void place(lwm_client_t *c, const XWindowAttributes *wa, int adopting) {
  static int cascade;
  int bw = lwm_client_bw(c), th = lwm_client_th(c), fw, fh, px = 0, py = 0;
  lwm_client_t *p = c->transient_for ? lwm_client_find(c->transient_for) : NULL;
  lwm_monitor_t *m;
  lwm_rect_t r;

  lwm_client_frame_size(c, &fw, &fh);
  if (adopting || (c->hints_pos && (wa->x != 0 || wa->y != 0))) {
    c->x = wa->x;
    c->y = wa->y;
    m = lwm_monitor_at(c->x + fw / 2, c->y + fh / 2);
  } else if (p) {
    int pw, ph;
    lwm_client_frame_size(p, &pw, &ph);
    c->x = p->x + (pw - fw) / 2;
    c->y = p->y + (ph - fh) / 2;
    m = lwm_client_monitor(p);
  } else {
    lwm_pointer_position(&px, &py);
    m = lwm_monitor_at(px, py);
    r = m->work;
    switch (g_wm.cfg.placement) {
    case LWM_PLACE_CENTER:
      c->x = r.x + (r.w - fw) / 2;
      c->y = r.y + (r.h - fh) / 2;
      break;
    case LWM_PLACE_SMART:
      place_smart(c, r, fw, fh);
      break;
    case LWM_PLACE_CASCADE: {
      int step = MAX(th, 16) + bw;
      int off = (cascade++ % 10) * step;
      c->x = r.x + 32 + off;
      c->y = r.y + 32 + off;
      break;
    }
    default:
      c->x = px - fw / 2;
      c->y = py - bw - th / 2;
      break;
    }
  }

  r = m->work;
  if (fw > r.w || fh > r.h) {
    if (fw > r.w) {
      c->w = r.w - 2 * bw;
    }
    if (fh > r.h) {
      c->h = r.h - th - 2 * bw;
    }
    lwm_client_apply_size_hints(c, &c->w, &c->h);
    lwm_client_frame_size(c, &fw, &fh);
  }
  if (c->x + fw > r.x + r.w) {
    c->x = r.x + r.w - fw;
  }
  if (c->y + fh > r.y + r.h) {
    c->y = r.y + r.h - fh;
  }
  c->x = MAX(c->x, r.x);
  c->y = MAX(c->y, r.y);
}

static int wants_iconic(Window w) {
  XWMHints *h = XGetWMHints(g_wm.dpy, w);
  int iconic = h && (h->flags & StateHint) && h->initial_state == IconicState;
  if (h) {
    XFree(h);
  }
  return iconic;
}

void lwm_client_manage(Window w, const XWindowAttributes *wa, int adopting) {
  XSetWindowAttributes fa;
  Window trans = None;
  lwm_client_t *c;
  int fw, fh;
  long desktop;
  const lwm_session_entry_t *remembered;
  int iconic;

  if (w == g_wm.wmcheck || lwm_client_find(w)) {
    return;
  }
  if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_WINDOW_TYPE], g_atoms[LWM_NET_WM_WINDOW_TYPE_DOCK])) {
    lwm_dock_add(w);
    XMapWindow(g_wm.dpy, w);
    lwm_docks_raise();
    return;
  }

  c = lwm_xcalloc(1, sizeof(*c));
  c->win = w;
  c->titlebar = -1;
  c->w = wa->width;
  c->h = wa->height;
  c->oldbw = wa->border_width;
  c->cursor = g_wm.cur_normal;
  c->decorated = want_decorations(w);
  lwm_client_update_title(c);
  update_class(c);
  lwm_client_update_size_hints(c);
  lwm_client_update_wm_hints(c);
  if (XGetTransientForHint(g_wm.dpy, w, &trans)) {
    c->transient_for = trans;
  }
  c->float_pref = -1;
  lwm_client_update_float_hint(c);
  lwm_client_apply_size_hints(c, &c->w, &c->h);
  place(c, wa, adopting);
  remembered = adopting || (c->hints_pos && (wa->x || wa->y)) ? NULL : lwm_session_lookup(c);
  if (remembered) {
    lwm_client_t *o;
    for (o = g_wm.clients; o; o = o->next) {
      if (strcmp(o->res_class, c->res_class) == 0 && strcmp(o->res_name, c->res_name) == 0) {
        remembered = NULL;
      }
    }
  }
  if (remembered) {
    lwm_monitor_t *m = lwm_monitor_at(remembered->x + remembered->w / 2,
                                      remembered->y + remembered->h / 2);
    c->w = remembered->w;
    c->h = remembered->h;
    lwm_client_apply_size_hints(c, &c->w, &c->h);
    c->x = CLAMP(remembered->x, m->work.x, MAX(m->work.x, m->work.x + m->work.w - c->w));
    c->y = CLAMP(remembered->y, m->work.y, MAX(m->work.y, m->work.y + m->work.h - c->h));
  }

  lwm_client_frame_size(c, &fw, &fh);
  memset(&fa, 0, sizeof(fa));
  fa.override_redirect = True;
  fa.background_pixmap = None;
  fa.border_pixel = 0;
  c->opacity = -1;
  if (wa->depth == 32 && wa->visual) {
    c->visual = wa->visual;
    c->depth = 32;
    c->cmap = XCreateColormap(g_wm.dpy, g_wm.root, wa->visual, AllocNone);
  } else {
    c->visual = g_wm.visual;
    c->depth = g_wm.depth;
    c->cmap = g_wm.cmap;
  }
  fa.colormap = c->cmap;
  fa.event_mask = FRAME_EVENTS;
  fa.cursor = g_wm.cur_normal;
  c->frame = XCreateWindow(
      g_wm.dpy, g_wm.root, c->x, c->y, MAX(fw, 1), MAX(fh, 1), 0, c->depth, InputOutput, c->visual,
      CWOverrideRedirect | CWBackPixmap | CWBorderPixel | CWColormap | CWEventMask | CWCursor, &fa);

  lwm_client_update_opacity(c);
  XSetWindowBorderWidth(g_wm.dpy, w, 0);
  XAddToSaveSet(g_wm.dpy, w);
  XSelectInput(g_wm.dpy, w, PropertyChangeMask);
  if (wa->map_state == IsViewable) {
    c->ignore_unmap++;
    c->mapped = 1;
  }
  XReparentWindow(g_wm.dpy, w, c->frame, lwm_client_bw(c), lwm_client_bw(c) + lwm_client_th(c));

  attach(c);
  stack_push(c);
  lwm_client_grab_buttons(c, 0);
  desktop = lwm_ewmh_get_client_desktop(w);
  if (desktop == -1) {
    c->sticky = 1;
  }
  c->desktop = desktop >= 0 && desktop < g_wm.cfg.ndesktops ? (int)desktop : g_wm.desktop;
  if (remembered && desktop == -2) {
    c->desktop = CLAMP(remembered->desktop, 0, g_wm.cfg.ndesktops - 1);
    c->sticky = remembered->sticky;
  }
  if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE], g_atoms[LWM_NET_WM_STATE_STICKY])) {
    c->sticky = 1;
  }
  if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE], g_atoms[LWM_NET_WM_STATE_ABOVE])) {
    c->layer = LWM_LAYER_ABOVE;
  } else if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE], g_atoms[LWM_NET_WM_STATE_BELOW])) {
    c->layer = LWM_LAYER_BELOW;
  }
  c->skip_taskbar = lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE],
                                      g_atoms[LWM_NET_WM_STATE_SKIP_TASKBAR]);
  c->skip_pager = lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE],
                                    g_atoms[LWM_NET_WM_STATE_SKIP_PAGER]);
  if (is_popup(w)) {
    c->skip_taskbar = c->skip_pager = 1;
    c->skip_focus = has_type(w, LWM_NET_WM_WINDOW_TYPE_TOOLTIP) ||
                    has_type(w, LWM_NET_WM_WINDOW_TYPE_NOTIFICATION) ||
                    has_type(w, LWM_NET_WM_WINDOW_TYPE_DND);
  }
  if (c->transient_for) {
    lwm_client_t *p = lwm_client_find(c->transient_for);
    if (p) {
      c->desktop = p->desktop;
      c->sticky = p->sticky;
    }
  }
  lwm_client_update_frame_extents(c);

  iconic = adopting ? lwm_icccm_get_state(w) == IconicState : wants_iconic(w);

  if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE], g_atoms[LWM_NET_WM_STATE_FULLSCREEN])) {
    lwm_client_set_fullscreen(c, 1);
  } else {
    lwm_client_configure(c);
    if (((lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE],
                            g_atoms[LWM_NET_WM_STATE_MAXIMIZED_VERT]) &&
          lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_STATE],
                            g_atoms[LWM_NET_WM_STATE_MAXIMIZED_HORZ])) ||
         (remembered && remembered->maximized)) &&
        !(lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING && lwm_client_tileable(c))) {
      lwm_client_set_maximized(c, 1);
    }
  }

  if (iconic) {
    c->iconified = 1;
  }
  lwm_ewmh_update_client_list();
  lwm_dbg("managed 0x%lx \"%s\" (%s) %dx%d+%d+%d", w, c->title, c->res_class, c->w, c->h, c->x,
          c->y);

  lwm_script_emit("manage", c);
  if (!(c = lwm_client_find(w)) || c->win != w) {
    return;
  }
  if (lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING) {
    lwm_arrange(c->desktop);
  }

  lwm_ewmh_set_client_desktop(c);
  if (c->iconified) {
    lwm_icccm_set_state(c, IconicState);
  } else {
    XMapWindow(g_wm.dpy, w);
    c->mapped = 1;
    lwm_icccm_set_state(c, NormalState);
    lwm_client_update_visibility(c);
  }
  lwm_ewmh_set_state(c);
  lwm_bar_mark_dirty();

  if (!c->iconified) {
    lwm_client_raise(c);
    if (!adopting && !c->skip_focus && lwm_client_visible(c)) {
      lwm_client_focus(c);
    }
  }
}

static void free_frame_colormap(lwm_client_t *c) {
  if (c->cmap && c->cmap != g_wm.cmap) {
    XFreeColormap(g_wm.dpy, c->cmap);
  }
  c->cmap = g_wm.cmap;
}

void lwm_client_update_opacity(lwm_client_t *c) {
  lwm_ewmh_set_opacity(c->frame, c->opacity >= 0 ? c->opacity : lwm_ewmh_get_opacity(c->win));
}

void lwm_client_set_opacity(lwm_client_t *c, double opacity) {
  c->opacity = opacity < 0 ? -1 : CLAMP(opacity, 0.0, 1.0);
  lwm_client_update_opacity(c);
}

void lwm_client_unmanage(lwm_client_t *c, int destroyed) {
  int was_focused = g_wm.focused == c;
  int desk = c->desktop;

  lwm_dbg("unmanage 0x%lx%s", c->win, destroyed ? " (destroyed)" : "");
  lwm_session_record(c);
  lwm_session_save();
  lwm_script_emit("unmanage", c);
  lwm_bar_mark_dirty();
  detach(c);
  stack_remove(c);
  fhist_remove(c);
  if (g_wm.pressed == c) {
    g_wm.pressed = NULL;
  }
  if (was_focused) {
    g_wm.focused = NULL;
  }

  if (!destroyed) {
    XGrabServer(g_wm.dpy);
    XSetErrorHandler(lwm_xerror_ignore);
    XSelectInput(g_wm.dpy, c->win, NoEventMask);
    XUngrabButton(g_wm.dpy, AnyButton, AnyModifier, c->win);
    XReparentWindow(g_wm.dpy, c->win, g_wm.root, c->x, c->y);
    XSetWindowBorderWidth(g_wm.dpy, c->win, c->oldbw);
    XRemoveFromSaveSet(g_wm.dpy, c->win);
    lwm_icccm_set_state(c, WithdrawnState);
    XSync(g_wm.dpy, False);
    XSetErrorHandler(lwm_xerror_handler);
    XUngrabServer(g_wm.dpy);
  }
  XDestroyWindow(g_wm.dpy, c->frame);
  free_frame_colormap(c);
  lwm_deskicon_destroy(c);
  lwm_client_icon_invalidate(c);
  free(c->fs);
  free(c);
  lwm_deskicons_arrange();
  lwm_arrange(desk);
  lwm_ewmh_update_client_list();
  if (was_focused) {
    lwm_client_focus(lwm_client_top_visible(NULL));
  }
}

void lwm_client_release(lwm_client_t *c, int keep_iconic) {
  XSelectInput(g_wm.dpy, c->win, NoEventMask);
  XUngrabButton(g_wm.dpy, AnyButton, AnyModifier, c->win);
  XReparentWindow(g_wm.dpy, c->win, g_wm.root, c->x, c->y);
  XSetWindowBorderWidth(g_wm.dpy, c->win, c->oldbw);
  if (c->iconified && !keep_iconic) {
    XMapWindow(g_wm.dpy, c->win);
    lwm_icccm_set_state(c, NormalState);
  }
  XRemoveFromSaveSet(g_wm.dpy, c->win);
  XDestroyWindow(g_wm.dpy, c->frame);
  free_frame_colormap(c);
  lwm_deskicon_destroy(c);
  lwm_client_icon_invalidate(c);
}

void lwm_client_grab_buttons(lwm_client_t *c, int focused) {
  unsigned int locks[] = {0, LockMask, g_wm.numlockmask, g_wm.numlockmask | LockMask};
  size_t j;
  int i;

  XUngrabButton(g_wm.dpy, AnyButton, AnyModifier, c->win);
  if (!focused) {
    XGrabButton(g_wm.dpy, AnyButton, AnyModifier, c->win, False,
                ButtonPressMask | ButtonReleaseMask, GrabModeSync, GrabModeAsync, None, None);
  }
  for (i = 0; i < g_wm.cfg.nmouse; i++) {
    lwm_mouse_binding_t *b = &g_wm.cfg.mouse[i];
    unsigned int button = b->button ? b->button : AnyButton;
    if (!(b->ctx & LWM_CTX_WINDOW)) {
      continue;
    }
    if (b->mod == AnyModifier) {
      XGrabButton(g_wm.dpy, button, AnyModifier, c->win, False, ButtonPressMask | ButtonReleaseMask,
                  GrabModeAsync, GrabModeAsync, None, None);
      continue;
    }
    for (j = 0; j < LENGTH(locks); j++) {
      XGrabButton(g_wm.dpy, button, lwm_binding_mods(b->mod) | locks[j], c->win, False,
                  ButtonPressMask | ButtonReleaseMask, GrabModeAsync, GrabModeAsync, None, None);
    }
  }
}

int lwm_client_on_desktop(const lwm_client_t *c) {
  return c->sticky || c->desktop == g_wm.desktop;
}

int lwm_client_visible(const lwm_client_t *c) {
  return !c->iconified && lwm_client_on_desktop(c);
}

void lwm_client_update_visibility(lwm_client_t *c) {
  int show = lwm_client_visible(c);
  if (c->iconwin) {
    if (lwm_client_on_desktop(c)) {
      XMapWindow(g_wm.dpy, c->iconwin);
    } else {
      XUnmapWindow(g_wm.dpy, c->iconwin);
    }
  }
  if (show == c->frame_mapped) {
    return;
  }
  c->frame_mapped = show;
  if (show) {
    XMapWindow(g_wm.dpy, c->frame);
  } else {
    XUnmapWindow(g_wm.dpy, c->frame);
  }
}

void lwm_desktop_goto(int d) {
  lwm_client_t *c;

  d = ((d % g_wm.cfg.ndesktops) + g_wm.cfg.ndesktops) % g_wm.cfg.ndesktops;
  if (d == g_wm.desktop) {
    return;
  }
  g_wm.desktop = d;
  for (c = g_wm.stack; c; c = c->snext) {
    if (lwm_client_visible(c)) {
      lwm_client_update_visibility(c);
    }
  }
  for (c = g_wm.stack; c; c = c->snext) {
    if (!lwm_client_visible(c)) {
      lwm_client_update_visibility(c);
    }
  }
  lwm_ewmh_set_desktops();
  lwm_arrange(d);
  if (!g_wm.focused || !lwm_client_visible(g_wm.focused)) {
    lwm_client_focus(lwm_client_top_visible(NULL));
  }
  lwm_bar_mark_dirty();
  lwm_script_emit("desktop", NULL);
}

void lwm_client_set_desktop(lwm_client_t *c, int d) {
  if (d < 0 || d >= g_wm.cfg.ndesktops) {
    return;
  }
  c->desktop = d;
  c->sticky = 0;
  lwm_ewmh_set_client_desktop(c);
  lwm_ewmh_set_state(c);
  lwm_client_update_visibility(c);
  if (g_wm.focused == c && !lwm_client_visible(c)) {
    lwm_client_focus(lwm_client_top_visible(NULL));
  }
  lwm_bar_mark_dirty();
  lwm_arrange_all();
}

void lwm_client_set_sticky(lwm_client_t *c, int on) {
  if (c->sticky == on) {
    return;
  }
  c->sticky = on;
  if (!on) {
    c->desktop = g_wm.desktop;
  }
  lwm_ewmh_set_client_desktop(c);
  lwm_ewmh_set_state(c);
  lwm_client_update_visibility(c);
  lwm_frame_draw(c);
  lwm_bar_mark_dirty();
  lwm_arrange(c->desktop);
}

void lwm_client_set_layer(lwm_client_t *c, int layer) {
  c->layer = CLAMP(layer, LWM_LAYER_BELOW, LWM_LAYER_ABOVE);
  lwm_ewmh_set_state(c);
  lwm_stack_apply();
}

int lwm_monitor_has_fullscreen(int mon) {
  lwm_client_t *c;
  for (c = g_wm.clients; c; c = c->next) {
    if (c->fullscreen && lwm_client_visible(c) && lwm_client_monitor(c) == &g_wm.mons[mon]) {
      return 1;
    }
  }
  return 0;
}

void lwm_stack_apply(void) {
  Window *v, tray = lwm_systray_window();
  int cap = 8 + g_wm.ndocks + g_wm.nbars, n = 0, i, layer, nicons;
  int fs_any = 0;
  lwm_client_t *c;

  for (c = g_wm.clients; c; c = c->next) {
    cap += 2;
    fs_any |= c->fullscreen && lwm_client_visible(c);
  }
  v = lwm_xcalloc(cap, sizeof(*v));
  if (!fs_any) {
    for (i = 0; i < g_wm.ndocks; i++) {
      v[n++] = g_wm.docks[i].win;
    }
  }
  if (tray && !fs_any) {
    v[n++] = tray;
  }
  for (i = 0; i < g_wm.nbars; i++) {
    if (!lwm_monitor_has_fullscreen(g_wm.bars[i].mon)) {
      v[n++] = g_wm.bars[i].win;
    }
  }
  for (layer = LWM_LAYER_ABOVE; layer >= LWM_LAYER_BELOW; layer--) {
    for (c = g_wm.stack; c; c = c->snext) {
      if (c->layer == layer && !c->in_layout) {
        v[n++] = c->frame;
      }
    }
    for (c = g_wm.stack; c; c = c->snext) {
      if (c->layer == layer && c->in_layout) {
        v[n++] = c->frame;
      }
    }
    if (layer == LWM_LAYER_NORMAL) {
      for (i = 0; i < g_wm.nbars; i++) {
        if (lwm_monitor_has_fullscreen(g_wm.bars[i].mon)) {
          v[n++] = g_wm.bars[i].win;
        }
      }
      if (tray && fs_any) {
        v[n++] = tray;
      }
      if (fs_any) {
        for (i = 0; i < g_wm.ndocks; i++) {
          v[n++] = g_wm.docks[i].win;
        }
      }
    }
  }
  nicons = lwm_deskicons_list(v + n, cap - n);
  n += nicons;
  if (n > 0) {
    XRaiseWindow(g_wm.dpy, v[0]);
    XRestackWindows(g_wm.dpy, v, n);
  }
  free(v);
  lwm_notify_raise();
  lwm_launcher_raise();
  lwm_ewmh_update_client_list();
}

lwm_client_t *lwm_client_top_visible(const lwm_client_t *except) {
  lwm_client_t *c;
  for (c = g_wm.stack; c; c = c->snext) {
    if (c != except && lwm_client_visible(c) && !c->skip_focus) {
      return c;
    }
  }
  for (c = g_wm.stack; c; c = c->snext) {
    if (c != except && lwm_client_visible(c)) {
      return c;
    }
  }
  return NULL;
}

void lwm_client_focus(lwm_client_t *c) {
  lwm_client_t *old = g_wm.focused;

  if (c && !lwm_client_visible(c)) {
    c = NULL;
  }
  if (old && old != c) {
    g_wm.focused = NULL;
    lwm_client_grab_buttons(old, 0);
    lwm_ewmh_set_state(old);
    lwm_frame_draw(old);
  }
  g_wm.focused = c;
  if (old != c) {
    lwm_bar_mark_dirty();
    lwm_script_emit("focus", c);
    if (c && (g_wm.focused != c || !lwm_client_find(c->win))) {
      return;
    }
  }
  if (!c) {
    XSetInputFocus(g_wm.dpy, g_wm.root, RevertToPointerRoot, CurrentTime);
    lwm_ewmh_set_active(None);
    return;
  }
  if (old != c) {
    lwm_client_grab_buttons(c, 1);
  }
  fhist_remove(c);
  c->fnext = g_wm.fhist;
  g_wm.fhist = c;
  if (c->urgent) {
    c->urgent = 0;
  }
  if (!c->never_focus) {
    XSetInputFocus(g_wm.dpy, c->win, RevertToPointerRoot, CurrentTime);
  }
  lwm_send_protocol(c, g_atoms[LWM_WM_TAKE_FOCUS]);
  lwm_ewmh_set_active(c->win);
  lwm_ewmh_set_state(c);
  lwm_frame_draw(c);
}

void lwm_client_raise(lwm_client_t *c) {
  lwm_client_t *t;

  stack_remove(c);
  stack_push(c);
  for (t = g_wm.clients; t; t = t->next) {
    if (t != c && t->transient_for == c->win && !t->iconified) {
      stack_remove(t);
      stack_push(t);
    }
  }
  lwm_stack_apply();
}

void lwm_client_lower(lwm_client_t *c) {
  stack_remove(c);
  stack_append(c);
  lwm_stack_apply();
}

void lwm_client_cycle(int dir) {
  lwm_client_t *c, **v;
  int n = 0, i, idx = -1;

  for (c = g_wm.clients; c; c = c->next) {
    n++;
  }
  if (n == 0) {
    return;
  }
  v = lwm_xmalloc(n * sizeof(*v));
  n = 0;
  for (c = g_wm.clients; c; c = c->next) {
    if (!lwm_client_on_desktop(c) || c->skip_focus) {
      continue;
    }
    if (c == g_wm.focused) {
      idx = n;
    }
    v[n++] = c;
  }
  if (n == 0) {
    free(v);
    return;
  }
  if (idx < 0) {
    i = dir > 0 ? 0 : n - 1;
  } else {
    i = ((idx + dir) % n + n) % n;
  }
  c = v[i];
  free(v);

  if (c->iconified) {
    lwm_client_deiconify(c);
  } else {
    lwm_client_raise(c);
    lwm_client_focus(c);
  }
}

void lwm_client_center(lwm_client_t *c) {
  lwm_monitor_t *m;
  int fw, fh;

  if (c->fullscreen || c->maximized) {
    return;
  }
  m = lwm_client_monitor(c);
  lwm_client_frame_size(c, &fw, &fh);
  lwm_client_move(c, m->work.x + (m->work.w - fw) / 2, m->work.y + (m->work.h - fh) / 2);
}

void lwm_client_close(lwm_client_t *c) {
  if (!lwm_send_protocol(c, g_atoms[LWM_WM_DELETE_WINDOW])) {
    lwm_client_kill(c);
  }
}

void lwm_client_kill(lwm_client_t *c) {
  XGrabServer(g_wm.dpy);
  XSetErrorHandler(lwm_xerror_ignore);
  XSetCloseDownMode(g_wm.dpy, DestroyAll);
  XKillClient(g_wm.dpy, c->win);
  XSync(g_wm.dpy, False);
  XSetErrorHandler(lwm_xerror_handler);
  XUngrabServer(g_wm.dpy);
}

void lwm_client_iconify(lwm_client_t *c) {
  if (c->iconified) {
    return;
  }
  c->iconified = 1;
  if (c->mapped) {
    c->ignore_unmap++;
    XUnmapWindow(g_wm.dpy, c->win);
    c->mapped = 0;
  }
  lwm_client_update_visibility(c);
  lwm_bar_mark_dirty();
  lwm_icccm_set_state(c, IconicState);
  lwm_ewmh_set_state(c);
  lwm_deskicon_update(c);
  if (g_wm.focused == c) {
    lwm_client_focus(lwm_client_top_visible(c));
  }
  lwm_arrange(c->desktop);
}

void lwm_client_deiconify(lwm_client_t *c) {
  if (!c->iconified) {
    return;
  }
  c->iconified = 0;
  if (!lwm_client_on_desktop(c)) {
    lwm_desktop_goto(c->desktop);
  }
  XMapWindow(g_wm.dpy, c->win);
  c->mapped = 1;
  lwm_client_update_visibility(c);
  lwm_deskicon_update(c);
  lwm_bar_mark_dirty();
  lwm_icccm_set_state(c, NormalState);
  lwm_ewmh_set_state(c);
  lwm_arrange(c->desktop);
  lwm_client_raise(c);
  lwm_client_focus(c);
}

static void fit_maximized(lwm_client_t *c) {
  lwm_rect_t r = lwm_client_monitor(c)->work;
  int bw = lwm_client_bw(c), th = lwm_client_th(c);

  c->x = r.x;
  c->y = r.y;
  c->w = MAX(r.w - 2 * bw, 1);
  c->h = MAX(r.h - th - 2 * bw, 1);
  lwm_client_configure(c);
}

static void fit_fullscreen(lwm_client_t *c, lwm_monitor_t *m) {
  c->x = m->geom.x;
  c->y = m->geom.y;
  c->w = m->geom.w;
  c->h = m->geom.h;
  lwm_client_configure(c);
}

void lwm_client_set_maximized(lwm_client_t *c, int on) {
  if (c->fullscreen || on == c->maximized) {
    return;
  }
  if (on) {
    c->saved = (lwm_rect_t){c->x, c->y, c->w, c->h};
    c->maximized = 1;
    c->shaded = 0;
    fit_maximized(c);
  } else {
    c->maximized = 0;
    c->x = c->saved.x;
    c->y = c->saved.y;
    c->w = c->saved.w;
    c->h = c->saved.h;
    lwm_client_configure(c);
  }
  lwm_ewmh_set_state(c);
  if (lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING) {
    lwm_arrange(c->desktop);
  }
}

void lwm_client_set_fullscreen(lwm_client_t *c, int on) {
  if (on == c->fullscreen) {
    return;
  }
  if (on) {
    lwm_monitor_t *m = lwm_client_monitor(c);
    c->fs_saved = (lwm_rect_t){c->x, c->y, c->w, c->h};
    c->fullscreen = 1;
    fit_fullscreen(c, m);
    lwm_client_raise(c);
  } else {
    c->fullscreen = 0;
    c->x = c->fs_saved.x;
    c->y = c->fs_saved.y;
    c->w = c->fs_saved.w;
    c->h = c->fs_saved.h;
    lwm_client_configure(c);
    lwm_stack_apply();
  }
  lwm_client_update_frame_extents(c);
  lwm_ewmh_set_state(c);
  if (lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING) {
    lwm_arrange(c->desktop);
  }
}

void lwm_client_set_shaded(lwm_client_t *c, int on) {
  if (on && (!c->decorated || c->fullscreen || lwm_client_th(c) == 0)) {
    return;
  }
  if (on == c->shaded) {
    return;
  }
  c->shaded = on;
  lwm_client_configure(c);
  lwm_ewmh_set_state(c);
}

void lwm_client_tile(lwm_client_t *c, int zone) {
  lwm_rect_t r;
  int bw, th, x, y, w, h;

  if (c->fullscreen) {
    return;
  }
  if (zone == 0) {
    if (c->tiled) {
      c->tiled = 0;
      c->x = c->saved.x;
      c->y = c->saved.y;
      c->w = c->saved.w;
      c->h = c->saved.h;
      lwm_client_configure(c);
    }
    return;
  }
  if (zone == LWM_DIR_N) {
    lwm_client_tile(c, 0);
    lwm_client_set_maximized(c, 1);
    return;
  }
  if (c->maximized) {
    lwm_client_set_maximized(c, 0);
  }
  if (!c->tiled) {
    c->saved = (lwm_rect_t){c->x, c->y, c->w, c->h};
  }
  r = lwm_client_monitor(c)->work;
  bw = lwm_client_bw(c);
  th = lwm_client_th(c);
  x = r.x;
  y = r.y;
  w = (zone & (LWM_DIR_W | LWM_DIR_E)) ? r.w / 2 : r.w;
  h = (zone & (LWM_DIR_N | LWM_DIR_S)) ? r.h / 2 : r.h;
  if (zone & LWM_DIR_E) {
    x = r.x + r.w - w;
  }
  if (zone & LWM_DIR_S) {
    y = r.y + r.h - h;
  }
  c->x = x;
  c->y = y;
  c->w = MAX(w - 2 * bw, 1);
  c->h = MAX(h - th - 2 * bw, 1);
  c->tiled = 1;
  c->shaded = 0;
  lwm_client_configure(c);
  lwm_bar_mark_dirty();
}

void lwm_clients_refit(void) {
  lwm_client_t *c;
  for (c = g_wm.clients; c; c = c->next) {
    if (c->fullscreen) {
      fit_fullscreen(c, lwm_client_monitor(c));
    } else if (c->maximized) {
      fit_maximized(c);
    } else if (c->in_layout) {
      lwm_client_update_frame_extents(c);
    } else {
      lwm_rect_t r = lwm_client_monitor(c)->work;
      int fw, fh;
      lwm_client_frame_size(c, &fw, &fh);
      if (c->x >= r.x + r.w - 32 || c->x + fw <= r.x + 32) {
        c->x = MAX(r.x, r.x + r.w - fw);
      }
      if (c->y >= r.y + r.h - 16 || c->y < r.y) {
        c->y = MAX(r.y, MIN(c->y, r.y + r.h - fh));
      }
      lwm_client_configure(c);
    }
    lwm_client_update_frame_extents(c);
  }
  lwm_arrange_all();
}
