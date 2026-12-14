#include "notify.h"

#include <poll.h>
#include <stdlib.h>
#include <string.h>
#include <pango/pangocairo.h>
#ifdef LWM_DBUS
#include <dbus/dbus.h>
#endif

#include "client.h"
#include "draw.h"
#include "icon.h"
#include "ewmh.h"
#include "util.h"

#define WIDTH 360
#define GAP 8
#define BODY_LINES 5

enum { CLOSE_EXPIRED = 1, CLOSE_DISMISSED = 2, CLOSE_CALLED = 3 };

typedef struct {
  unsigned int id;
  char *app, *summary, *body, *icon;
  int urgency;
  int default_action;
  long long expire_at;
  Window win;
  int h;
} note_t;

#define NPATH "/org/freedesktop/Notifications"
#define NIFACE "org.freedesktop.Notifications"

#ifdef LWM_DBUS
static DBusConnection *g_bus;
#endif
static note_t *g_notes;
static int g_nnotes;
static unsigned int g_next_id = 1;

static const lwm_style_t *note_style(const note_t *n) {
  return &g_wm.theme.rstyles[n->urgency >= 2 ? LWM_ST_NOTIFY_CRITICAL : LWM_ST_NOTIFY];
}

static PangoLayout *body_layout(const lwm_style_t *s, const char *text, int width) {
  PangoLayout *l = pango_layout_new(g_wm.pango);
  PangoFontDescription *fd = pango_font_description_copy(s->fd);
  pango_layout_set_font_description(l, fd);
  pango_font_description_free(fd);
  pango_layout_set_width(l, width * PANGO_SCALE);
  pango_layout_set_wrap(l, PANGO_WRAP_WORD_CHAR);
  pango_layout_set_ellipsize(l, PANGO_ELLIPSIZE_END);
  pango_layout_set_height(l, -BODY_LINES);
  if (pango_parse_markup(text, -1, 0, NULL, NULL, NULL, NULL)) {
    pango_layout_set_markup(l, text, -1);
  } else {
    pango_layout_set_text(l, text, -1);
  }
  return l;
}

static int icon_px(const lwm_style_t *s) {
  return s->icon_size > 0 ? s->icon_size : 32;
}

static int measure(note_t *n) {
  const lwm_style_t *s = note_style(n);
  int text_w = WIDTH - 2 * s->pad_x - icon_px(s) - s->spacing, th = 0, bh = 0;
  PangoLayout *l;

  lwm_text_size(s->fd, n->summary, 0, &th);
  if (n->body && *n->body) {
    l = body_layout(s, n->body, text_w);
    pango_layout_get_pixel_size(l, NULL, &bh);
    g_object_unref(l);
  }
  return MAX(th + (bh ? bh + 4 : 0), icon_px(s)) + 2 * s->pad_y;
}

static void draw(note_t *n) {
  const lwm_style_t *s = note_style(n);
  int isz = icon_px(s), x = s->pad_x, text_w, th = 0;
  cairo_surface_t *icon = NULL;
  PangoFontDescription *bold;
  lwm_canvas_t cv;
  Pixmap pm;

  if (!lwm_canvas_init(&cv, WIDTH, n->h)) {
    return;
  }
  if (g_wm.theme.color_ok[LWM_COL_ROOT_BG]) {
    lwm_draw_rect(cv.cr, &g_wm.theme.color[LWM_COL_ROOT_BG], 0, 0, WIDTH, n->h);
  }
  lwm_draw_box(cv.cr, s, 0, 0, WIDTH, n->h);
  if (n->icon && *n->icon) {
    icon = n->icon[0] == '/' || strncmp(n->icon, "file://", 7) == 0
               ? lwm_image_get(n->icon + (n->icon[0] == 'f' ? 7 : 0))
               : lwm_icon_lookup(n->icon, isz);
  }
  if (icon) {
    lwm_draw_icon(cv.cr, icon, x, s->pad_y, isz, 1.0);
    x += isz + s->spacing;
  }
  text_w = WIDTH - x - s->pad_x;
  bold = pango_font_description_copy(s->fd);
  pango_font_description_set_weight(bold, PANGO_WEIGHT_BOLD);
  lwm_text_size(bold, n->summary, 0, &th);
  lwm_draw_text(cv.cr, bold, &s->fg, x, s->pad_y, text_w, th, n->summary, LWM_ALIGN_LEFT, 0);
  pango_font_description_free(bold);
  if (n->body && *n->body) {
    PangoLayout *l = body_layout(s, n->body, text_w);
    lwm_color_t dim = s->fg;
    dim.a *= 0.85;
    lwm_set_color(cv.cr, &dim);
    cairo_move_to(cv.cr, x, s->pad_y + th + 4);
    pango_cairo_show_layout(cv.cr, l);
    g_object_unref(l);
  }
  pm = lwm_canvas_steal(&cv);
  XSetWindowBackgroundPixmap(g_wm.dpy, n->win, pm);
  XClearWindow(g_wm.dpy, n->win);
  XFreePixmap(g_wm.dpy, pm);
}

static void arrange(void) {
  lwm_rect_t r = g_wm.nmons ? g_wm.mons[0].work : (lwm_rect_t){0, 0, g_wm.sw, g_wm.sh};
  int top = (g_wm.cfg.notify_corner & LWM_DIR_N) != 0,
      left = (g_wm.cfg.notify_corner & LWM_DIR_W) != 0;
  int y = top ? r.y + GAP : r.y + r.h - GAP, i;

  for (i = g_nnotes - 1; i >= 0; i--) {
    note_t *n = &g_notes[i];
    int x = left ? r.x + GAP : r.x + r.w - WIDTH - GAP;
    if (!top) {
      y -= n->h;
    }
    XMoveResizeWindow(g_wm.dpy, n->win, x, y, WIDTH, n->h);
    lwm_shape_rounded(n->win, WIDTH, n->h, note_style(n)->radius);
    y += top ? n->h + GAP : -GAP;
  }
  lwm_notify_raise();
}

void lwm_notify_raise(void) {
  int i;
  for (i = 0; i < g_nnotes; i++) {
    XRaiseWindow(g_wm.dpy, g_notes[i].win);
  }
}

void lwm_notify_restyle(void) {
  int i;
  for (i = 0; i < g_nnotes; i++) {
    g_notes[i].h = measure(&g_notes[i]);
    draw(&g_notes[i]);
  }
  arrange();
}

static void note_free(note_t *n) {
  XDestroyWindow(g_wm.dpy, n->win);
  free(n->app);
  free(n->summary);
  free(n->body);
  free(n->icon);
}

static note_t *find(unsigned int id) {
  int i;
  for (i = 0; i < g_nnotes; i++) {
    if (g_notes[i].id == id) {
      return &g_notes[i];
    }
  }
  return NULL;
}

static void emit_closed(unsigned int id, int reason) {
#ifdef LWM_DBUS
  DBusMessage *s;
  dbus_uint32_t i = id, r = (dbus_uint32_t)reason;
  if (!g_bus || !(s = dbus_message_new_signal(NPATH, NIFACE, "NotificationClosed"))) {
    return;
  }
  dbus_message_append_args(s, DBUS_TYPE_UINT32, &i, DBUS_TYPE_UINT32, &r, DBUS_TYPE_INVALID);
  dbus_connection_send(g_bus, s, NULL);
  dbus_message_unref(s);
  dbus_connection_flush(g_bus);
#else
  (void)id;
  (void)reason;
#endif
}

static void emit_action(unsigned int id, const char *key) {
#ifdef LWM_DBUS
  DBusMessage *s;
  dbus_uint32_t i = id;
  if (!g_bus || !(s = dbus_message_new_signal(NPATH, NIFACE, "ActionInvoked"))) {
    return;
  }
  dbus_message_append_args(s, DBUS_TYPE_UINT32, &i, DBUS_TYPE_STRING, &key, DBUS_TYPE_INVALID);
  dbus_connection_send(g_bus, s, NULL);
  dbus_message_unref(s);
  dbus_connection_flush(g_bus);
#else
  (void)id;
  (void)key;
#endif
}

void lwm_notify_close(unsigned int id, int reason) {
  note_t *n = find(id);
  if (!n) {
    return;
  }
  note_free(n);
  memmove(n, n + 1, (g_nnotes - (n - g_notes) - 1) * sizeof(*n));
  g_nnotes--;
  emit_closed(id, reason);
  arrange();
}

unsigned int lwm_notify_show(const char *app, const char *summary, const char *body,
                             const char *icon, int urgency, int timeout_ms, unsigned int replaces,
                             int has_default_action) {
  XSetWindowAttributes wa;
  note_t *n = replaces ? find(replaces) : NULL;

  if (!n) {
    g_notes = lwm_xrealloc(g_notes, (g_nnotes + 1) * sizeof(*g_notes));
    n = &g_notes[g_nnotes++];
    memset(n, 0, sizeof(*n));
    n->id = g_next_id++;
    memset(&wa, 0, sizeof(wa));
    wa.override_redirect = True;
    wa.background_pixmap = None;
    wa.event_mask = ButtonPressMask;
    wa.cursor = g_wm.cur_normal;
    n->win = XCreateWindow(g_wm.dpy, g_wm.root, -WIDTH, 0, WIDTH, 10, 0, g_wm.depth, InputOutput,
                           g_wm.visual, CWOverrideRedirect | CWBackPixmap | CWEventMask | CWCursor,
                           &wa);
    lwm_ewmh_set_own_window(n->win, "lwm-notification", LWM_NET_WM_WINDOW_TYPE_NOTIFICATION);
  } else {
    free(n->app);
    free(n->summary);
    free(n->body);
    free(n->icon);
  }
  n->app = lwm_xstrdup(app ? app : "");
  n->summary = lwm_xstrdup(summary && *summary ? summary : (app ? app : ""));
  n->body = lwm_xstrdup(body ? body : "");
  n->icon = lwm_xstrdup(icon ? icon : "");
  n->urgency = urgency;
  n->default_action = has_default_action;
  if (timeout_ms < 0) {
    timeout_ms = g_wm.cfg.notify_timeout;
  }
  n->expire_at = (timeout_ms == 0 || urgency >= 2) ? 0 : lwm_now_ms() + timeout_ms;
  n->h = measure(n);
  draw(n);
  XMapRaised(g_wm.dpy, n->win);
  arrange();
  lwm_dbg("notification %u: %s", n->id, n->summary);
  return n->id;
}

long long lwm_notify_tick(long long now) {
  long long next = -1;
  int i;
  for (i = 0; i < g_nnotes;) {
    if (g_notes[i].expire_at && g_notes[i].expire_at <= now) {
      lwm_notify_close(g_notes[i].id, CLOSE_EXPIRED);
      continue;
    }
    if (g_notes[i].expire_at && (next < 0 || g_notes[i].expire_at < next)) {
      next = g_notes[i].expire_at;
    }
    i++;
  }
  return next;
}

int lwm_notify_handle_event(XEvent *ev) {
  int i;
  if (ev->type != ButtonPress) {
    return 0;
  }
  for (i = 0; i < g_nnotes; i++) {
    if (g_notes[i].win != ev->xbutton.window) {
      continue;
    }
    if (ev->xbutton.button == Button1 && g_notes[i].default_action) {
      emit_action(g_notes[i].id, "default");
    }
    lwm_notify_close(g_notes[i].id, CLOSE_DISMISSED);
    return 1;
  }
  return 0;
}

#ifdef LWM_DBUS

static const char k_introspect_xml[] = DBUS_INTROSPECT_1_0_XML_DOCTYPE_DECL_NODE
    "<node>\n"
    " <interface name=\"org.freedesktop.DBus.Introspectable\">\n"
    "  <method name=\"Introspect\"><arg name=\"xml\" type=\"s\" direction=\"out\"/></method>\n"
    " </interface>\n"
    " <interface name=\"" NIFACE
    "\">\n"
    "  <method name=\"Notify\">\n"
    "   <arg type=\"s\" direction=\"in\"/><arg type=\"u\" direction=\"in\"/>\n"
    "   <arg type=\"s\" direction=\"in\"/><arg type=\"s\" direction=\"in\"/>\n"
    "   <arg type=\"s\" direction=\"in\"/><arg type=\"as\" direction=\"in\"/>\n"
    "   <arg type=\"a{sv}\" direction=\"in\"/><arg type=\"i\" direction=\"in\"/>\n"
    "   <arg type=\"u\" direction=\"out\"/>\n"
    "  </method>\n"
    "  <method name=\"CloseNotification\"><arg type=\"u\" direction=\"in\"/></method>\n"
    "  <method name=\"GetCapabilities\"><arg type=\"as\" direction=\"out\"/></method>\n"
    "  <method name=\"GetServerInformation\">\n"
    "   <arg type=\"s\" direction=\"out\"/><arg type=\"s\" direction=\"out\"/>\n"
    "   <arg type=\"s\" direction=\"out\"/><arg type=\"s\" direction=\"out\"/>\n"
    "  </method>\n"
    "  <signal name=\"NotificationClosed\"><arg type=\"u\"/><arg type=\"u\"/></signal>\n"
    "  <signal name=\"ActionInvoked\"><arg type=\"u\"/><arg type=\"s\"/></signal>\n"
    " </interface>\n"
    "</node>\n";

static const char *iter_string(DBusMessageIter *it) {
  const char *s = "";
  if (dbus_message_iter_get_arg_type(it) == DBUS_TYPE_STRING) {
    dbus_message_iter_get_basic(it, &s);
  }
  dbus_message_iter_next(it);
  return s;
}

static int variant_int(DBusMessageIter *var, long *out) {
  DBusBasicValue v;
  switch (dbus_message_iter_get_arg_type(var)) {
  case DBUS_TYPE_BYTE:
    dbus_message_iter_get_basic(var, &v);
    *out = v.byt;
    return 1;
  case DBUS_TYPE_INT32:
    dbus_message_iter_get_basic(var, &v);
    *out = v.i32;
    return 1;
  case DBUS_TYPE_UINT32:
    dbus_message_iter_get_basic(var, &v);
    *out = (long)v.u32;
    return 1;
  default:
    return 0;
  }
}

static DBusMessage *m_notify(DBusMessage *m) {
  DBusMessageIter it, sub, ent, var;
  const char *app, *icon, *summary, *body, *image = NULL;
  dbus_uint32_t replaces, id;
  dbus_int32_t timeout;
  int urgency = 1;
  int def = 0;
  DBusMessage *reply;

  if (!dbus_message_has_signature(m, "susssasa{sv}i")) {
    return dbus_message_new_error(m, DBUS_ERROR_INVALID_ARGS, "expected susssasa{sv}i");
  }
  dbus_message_iter_init(m, &it);
  app = iter_string(&it);
  dbus_message_iter_get_basic(&it, &replaces);
  dbus_message_iter_next(&it);
  icon = iter_string(&it);
  summary = iter_string(&it);
  body = iter_string(&it);
  dbus_message_iter_recurse(&it, &sub);
  while (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_STRING) {
    const char *key = iter_string(&sub);
    if (strcmp(key, "default") == 0) {
      def = 1;
    }
    iter_string(&sub);
  }
  dbus_message_iter_next(&it);
  dbus_message_iter_recurse(&it, &sub);
  while (dbus_message_iter_get_arg_type(&sub) == DBUS_TYPE_DICT_ENTRY) {
    const char *key;
    dbus_message_iter_recurse(&sub, &ent);
    key = iter_string(&ent);
    dbus_message_iter_recurse(&ent, &var);
    if (strcmp(key, "urgency") == 0) {
      long u;
      if (variant_int(&var, &u)) {
        urgency = (int)u;
      }
    } else if (strcmp(key, "image-path") == 0 || strcmp(key, "image_path") == 0) {
      if (dbus_message_iter_get_arg_type(&var) == DBUS_TYPE_STRING) {
        dbus_message_iter_get_basic(&var, &image);
      }
    }
    dbus_message_iter_next(&sub);
  }
  dbus_message_iter_next(&it);
  dbus_message_iter_get_basic(&it, &timeout);

  id = lwm_notify_show(app, summary, body, image && *image ? image : icon, urgency, timeout,
                       replaces, def);
  if ((reply = dbus_message_new_method_return(m))) {
    dbus_message_append_args(reply, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID);
  }
  return reply;
}

static DBusMessage *m_close(DBusMessage *m) {
  dbus_uint32_t id;
  if (!dbus_message_get_args(m, NULL, DBUS_TYPE_UINT32, &id, DBUS_TYPE_INVALID)) {
    return dbus_message_new_error(m, DBUS_ERROR_INVALID_ARGS, "expected u");
  }
  lwm_notify_close(id, CLOSE_CALLED);
  return dbus_message_new_method_return(m);
}

static DBusMessage *m_caps(DBusMessage *m) {
  static const char *caps[] = {"body", "body-markup", "icon-static", "actions"};
  const char **p = caps;
  DBusMessage *reply = dbus_message_new_method_return(m);
  if (reply) {
    dbus_message_append_args(reply, DBUS_TYPE_ARRAY, DBUS_TYPE_STRING, &p,
                             (int)(sizeof(caps) / sizeof(*caps)), DBUS_TYPE_INVALID);
  }
  return reply;
}

static DBusMessage *m_info(DBusMessage *m) {
  const char *name = "lwm", *vendor = "lwm", *version = LWM_VERSION, *spec = "1.2";
  DBusMessage *reply = dbus_message_new_method_return(m);
  if (reply) {
    dbus_message_append_args(reply, DBUS_TYPE_STRING, &name, DBUS_TYPE_STRING, &vendor,
                             DBUS_TYPE_STRING, &version, DBUS_TYPE_STRING, &spec,
                             DBUS_TYPE_INVALID);
  }
  return reply;
}

static DBusMessage *m_introspect(DBusMessage *m) {
  const char *xml = k_introspect_xml;
  DBusMessage *reply = dbus_message_new_method_return(m);
  if (reply) {
    dbus_message_append_args(reply, DBUS_TYPE_STRING, &xml, DBUS_TYPE_INVALID);
  }
  return reply;
}

static DBusHandlerResult on_message(DBusConnection *c, DBusMessage *m, void *ud) {
  static const struct {
    const char *iface, *name;
    DBusMessage *(*fn)(DBusMessage *);
  } methods[] = {
      {NIFACE, "Notify", m_notify},
      {NIFACE, "CloseNotification", m_close},
      {NIFACE, "GetCapabilities", m_caps},
      {NIFACE, "GetServerInformation", m_info},
      {"org.freedesktop.DBus.Introspectable", "Introspect", m_introspect},
  };
  size_t i;
  (void)ud;
  for (i = 0; i < sizeof(methods) / sizeof(*methods); i++) {
    if (dbus_message_is_method_call(m, methods[i].iface, methods[i].name)) {
      DBusMessage *reply = methods[i].fn(m);
      if (reply) {
        if (!dbus_message_get_no_reply(m)) {
          dbus_connection_send(c, reply, NULL);
        }
        dbus_message_unref(reply);
      }
      return DBUS_HANDLER_RESULT_HANDLED;
    }
  }
  return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

static void bus_close(void) {
  if (!g_bus) {
    return;
  }
  dbus_connection_close(g_bus);
  dbus_connection_unref(g_bus);
  g_bus = NULL;
}

void lwm_notify_init(void) {
  static const DBusObjectPathVTable vt = {.message_function = on_message};
  DBusError err;
  int r;

  if (!g_wm.cfg.notifications || g_bus) {
    return;
  }
  dbus_error_init(&err);
  if (!(g_bus = dbus_bus_get_private(DBUS_BUS_SESSION, &err))) {
    lwm_dbg("notifications: no session bus (%s)", err.message);
    dbus_error_free(&err);
    return;
  }
  dbus_connection_set_exit_on_disconnect(g_bus, FALSE);
  if (!dbus_connection_try_register_object_path(g_bus, NPATH, &vt, NULL, &err)) {
    lwm_warn("notifications: %s", err.message);
    dbus_error_free(&err);
    bus_close();
    return;
  }
  r = dbus_bus_request_name(g_bus, NIFACE, DBUS_NAME_FLAG_DO_NOT_QUEUE, &err);
  if (r != DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER) {
    if (dbus_error_is_set(&err)) {
      lwm_warn("notifications: %s", err.message);
      dbus_error_free(&err);
    } else {
      lwm_warn("notifications: another notification daemon is running; not taking over");
    }
    bus_close();
    return;
  }
  lwm_dbg("notification daemon running");
}

void lwm_notify_fill_fds(fd_set *fds, int *maxfd) {
  int fd;
  if (!g_bus || !dbus_connection_get_unix_fd(g_bus, &fd)) {
    return;
  }
  FD_SET(fd, fds);
  *maxfd = MAX(*maxfd, fd);
}

void lwm_notify_handle_fds(fd_set *fds) {
  (void)fds;
  if (!g_bus) {
    return;
  }
  dbus_connection_read_write(g_bus, 0);
  while (dbus_connection_dispatch(g_bus) == DBUS_DISPATCH_DATA_REMAINS)
    ;
  if (!dbus_connection_get_is_connected(g_bus)) {
    lwm_warn("notifications: lost the session bus");
    bus_close();
    return;
  }
  dbus_connection_flush(g_bus);
}

#else

void lwm_notify_init(void) {
}
static void bus_close(void) {
}
void lwm_notify_fill_fds(fd_set *fds, int *maxfd) {
  (void)fds;
  (void)maxfd;
}
void lwm_notify_handle_fds(fd_set *fds) {
  (void)fds;
}

#endif

void lwm_notify_cleanup(void) {
  while (g_nnotes > 0) {
    note_free(&g_notes[g_nnotes - 1]);
    g_nnotes--;
  }
  free(g_notes);
  g_notes = NULL;
#ifdef LWM_DBUS
  if (g_bus) {
    DBusError err;
    dbus_error_init(&err);
    dbus_bus_release_name(g_bus, NIFACE, &err);
    dbus_error_free(&err);
  }
#endif
  bus_close();
}
