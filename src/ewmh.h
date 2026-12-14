#ifndef LWM_EWMH_H
#define LWM_EWMH_H

#include <stddef.h>
#include "lwm.h"

enum {
  LWM_WM_PROTOCOLS,
  LWM_WM_DELETE_WINDOW,
  LWM_WM_TAKE_FOCUS,
  LWM_WM_STATE,
  LWM_WM_CHANGE_STATE,
  LWM_NET_SUPPORTED,
  LWM_NET_SUPPORTING_WM_CHECK,
  LWM_NET_WM_NAME,
  LWM_NET_CLIENT_LIST,
  LWM_NET_CLIENT_LIST_STACKING,
  LWM_NET_ACTIVE_WINDOW,
  LWM_NET_CLOSE_WINDOW,
  LWM_NET_NUMBER_OF_DESKTOPS,
  LWM_NET_CURRENT_DESKTOP,
  LWM_NET_DESKTOP_GEOMETRY,
  LWM_NET_DESKTOP_VIEWPORT,
  LWM_NET_WORKAREA,
  LWM_NET_WM_DESKTOP,
  LWM_NET_WM_STATE,
  LWM_NET_WM_STATE_FULLSCREEN,
  LWM_NET_WM_STATE_MAXIMIZED_VERT,
  LWM_NET_WM_STATE_MAXIMIZED_HORZ,
  LWM_NET_WM_STATE_HIDDEN,
  LWM_NET_WM_STATE_SHADED,
  LWM_NET_WM_STATE_FOCUSED,
  LWM_NET_WM_STATE_STICKY,
  LWM_NET_WM_STATE_ABOVE,
  LWM_NET_WM_STATE_BELOW,
  LWM_NET_WM_STATE_SKIP_TASKBAR,
  LWM_NET_WM_STATE_SKIP_PAGER,
  LWM_NET_DESKTOP_NAMES,
  LWM_NET_WM_WINDOW_TYPE,
  LWM_NET_WM_WINDOW_TYPE_NORMAL,
  LWM_NET_WM_WINDOW_TYPE_DOCK,
  LWM_NET_WM_WINDOW_TYPE_DESKTOP,
  LWM_NET_WM_WINDOW_TYPE_DIALOG,
  LWM_NET_WM_WINDOW_TYPE_SPLASH,
  LWM_NET_WM_WINDOW_TYPE_NOTIFICATION,
  LWM_NET_WM_WINDOW_TYPE_UTILITY,
  LWM_NET_WM_WINDOW_TYPE_POPUP_MENU,
  LWM_NET_WM_WINDOW_TYPE_DND,
  LWM_NET_WM_WINDOW_OPACITY,
  LWM_NET_WM_WINDOW_TYPE_MENU,
  LWM_NET_WM_WINDOW_TYPE_DROPDOWN_MENU,
  LWM_NET_WM_WINDOW_TYPE_TOOLTIP,
  LWM_NET_WM_WINDOW_TYPE_COMBO,
  LWM_NET_WM_WINDOW_TYPE_TOOLBAR,
  LWM_NET_WM_STATE_MODAL,
  LWM_NET_WM_STRUT,
  LWM_NET_WM_STRUT_PARTIAL,
  LWM_NET_FRAME_EXTENTS,
  LWM_NET_REQUEST_FRAME_EXTENTS,
  LWM_NET_LAST = LWM_NET_REQUEST_FRAME_EXTENTS,
  LWM_MOTIF_WM_HINTS,
  LWM_UTF8_STRING,
  LWM_COMMAND,
  LWM_NET_WM_ICON,
  LWM_NET_SYSTEM_TRAY_OPCODE,
  LWM_NET_SYSTEM_TRAY_ORIENTATION,
  LWM_NET_SYSTEM_TRAY_VISUAL,
  LWM_MANAGER,
  LWM_XEMBED,
  LWM_XEMBED_INFO,
  LWM_NET_WM_CM_S,
  LWM_ATOM_LAST
};

extern Atom g_atoms[LWM_ATOM_LAST];

void lwm_ewmh_init(void);
void lwm_ewmh_cleanup(void);
void lwm_ewmh_update_client_list(void);
void lwm_ewmh_set_active(Window w);
void lwm_ewmh_set_workarea(void);
void lwm_ewmh_set_desktops(void);
void lwm_ewmh_set_client_desktop(lwm_client_t *c);
long lwm_ewmh_get_client_desktop(Window w);
void lwm_ewmh_set_desktop_geometry(void);
void lwm_ewmh_set_frame_extents(Window w, int left, int right, int top, int bottom);
void lwm_ewmh_set_state(lwm_client_t *c);
int lwm_ewmh_has_atom(Window w, Atom prop, Atom value);
int lwm_ewmh_get_strut(Window w, long strut[4]);
void lwm_ewmh_set_own_window(Window w, const char *name, int type_atom);
void lwm_ewmh_set_window_type(Window w, int type_atom);
void lwm_ewmh_set_opacity(Window w, double opacity);
double lwm_ewmh_get_opacity(Window w);
int lwm_ewmh_compositing(void);
int lwm_motif_no_decorations(Window w);

void lwm_icccm_set_state(lwm_client_t *c, long state);
long lwm_icccm_get_state(Window w);
int lwm_get_text_prop(Window w, Atom prop, char *buf, size_t size);
int lwm_send_protocol(lwm_client_t *c, Atom proto);

#endif
