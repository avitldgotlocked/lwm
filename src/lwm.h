#ifndef LWM_H
#define LWM_H

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <cairo.h>
#include <pango/pango.h>

#ifndef LWM_VERSION
#define LWM_VERSION "dev"
#endif
#ifndef LWM_DATADIR
#define LWM_DATADIR "/usr/local/share/lwm"
#endif

typedef struct {
  int x, y, w, h;
} lwm_rect_t;
typedef struct {
  double r, g, b, a;
} lwm_color_t;

enum {
  LWM_SF_BG = 1 << 0,
  LWM_SF_BG2 = 1 << 1,
  LWM_SF_FG = 1 << 2,
  LWM_SF_BORDER = 1 << 3,
  LWM_SF_BORDER_WIDTH = 1 << 4,
  LWM_SF_RADIUS = 1 << 5,
  LWM_SF_PAD_X = 1 << 6,
  LWM_SF_PAD_Y = 1 << 7,
  LWM_SF_FONT = 1 << 8,
  LWM_SF_SPACING = 1 << 9,
  LWM_SF_ICON_SIZE = 1 << 10,
  LWM_SF_RELIEF = 1 << 11,
  LWM_SF_BEVEL = 1 << 12,
  LWM_SF_HILIGHT = 1 << 13,
  LWM_SF_SHADOW = 1 << 14,
  LWM_SF_IMAGE = 1 << 15
};
enum { LWM_RELIEF_FLAT, LWM_RELIEF_RAISED, LWM_RELIEF_SUNKEN };
typedef struct {
  unsigned int set;
  lwm_color_t bg, bg2;
  lwm_color_t fg, border;
  int border_width, radius, pad_x, pad_y, spacing, icon_size;
  int relief, bevel;
  lwm_color_t hilight, shadow;
  char *image;
  int image_tile;
  char *font;
  PangoFontDescription *fd;
} lwm_style_t;

enum { LWM_DIR_N = 1, LWM_DIR_S = 2, LWM_DIR_W = 4, LWM_DIR_E = 8 };

typedef enum {
  LWM_BTN_NONE,
  LWM_BTN_CLOSE,
  LWM_BTN_MAXIMIZE,
  LWM_BTN_ICONIFY,
  LWM_BTN_SHADE,
  LWM_BTN_MENU,
  LWM_BTN_STICK
} lwm_button_type_t;
#define LWM_MAX_BUTTONS 8

typedef struct {
  unsigned int colors_set;
  lwm_color_t color[32];
  int border_width, title_height;
  int nleft, nright;
  int left[8], right[8];
} lwm_frame_style_t;

typedef struct lwm_client lwm_client_t;
struct lwm_client {
  Window win;
  Window frame;
  int x, y;
  int w, h;
  lwm_rect_t saved;
  lwm_rect_t fs_saved;
  int oldbw;
  int basew, baseh, incw, inch, minw, minh, maxw, maxh;
  int hints_pos;
  int decorated, maximized, fullscreen, iconified, shaded;
  int tiled;
  int floating;
  int float_pref;
  int auto_float;
  int in_layout;
  lwm_rect_t float_geom;
  int titlebar;
  int never_focus, urgent;
  int force_undecorated;
  int mapped;
  int frame_mapped;
  int desktop;
  int sticky;
  int layer;
  int skip_taskbar, skip_pager, skip_focus;
  int ignore_unmap;
  lwm_button_type_t hover, pressed;
  Cursor cursor;
  Visual *visual;
  int depth;
  Colormap cmap;
  double opacity;
  Window transient_for;
  char title[256];
  char res_class[128], res_name[128];
  lwm_frame_style_t *fs;
  Window iconwin;
  int icon_x, icon_y;
  int icon_moved;
  cairo_surface_t *icon;
  int icon_size;
  int icon_tried;
  lwm_client_t *next;
  lwm_client_t *snext;
  lwm_client_t *fnext;
};

enum { LWM_LAYER_BELOW = -1, LWM_LAYER_NORMAL = 0, LWM_LAYER_ABOVE = 1 };

typedef struct {
  lwm_rect_t geom;
  lwm_rect_t work;
} lwm_monitor_t;
typedef struct {
  Window win;
  long strut[4];
} lwm_dock_t;

enum {
  LWM_COL_ACTIVE_TITLE_BG,
  LWM_COL_ACTIVE_TITLE_BG2,
  LWM_COL_ACTIVE_TITLE_FG,
  LWM_COL_INACTIVE_TITLE_BG,
  LWM_COL_INACTIVE_TITLE_BG2,
  LWM_COL_INACTIVE_TITLE_FG,
  LWM_COL_ACTIVE_BORDER,
  LWM_COL_INACTIVE_BORDER,
  LWM_COL_ACTIVE_BUTTON_FG,
  LWM_COL_INACTIVE_BUTTON_FG,
  LWM_COL_BUTTON_HOVER_BG,
  LWM_COL_BUTTON_HOVER_FG,
  LWM_COL_CLOSE_HOVER_BG,
  LWM_COL_ACTIVE_HILIGHT,
  LWM_COL_ACTIVE_SHADOW,
  LWM_COL_INACTIVE_HILIGHT,
  LWM_COL_INACTIVE_SHADOW,
  LWM_COL_ROOT_BG,
  LWM_COL_ROOT_BG2,
  LWM_COL_LAST
};

enum {
  LWM_ST_PANEL,
  LWM_ST_WIDGET,
  LWM_ST_TASK,
  LWM_ST_TASK_ACTIVE,
  LWM_ST_TASK_ICONIC,
  LWM_ST_TASK_URGENT,
  LWM_ST_TRAY,
  LWM_ST_ERROR,
  LWM_ST_PAGER_DESK,
  LWM_ST_PAGER_DESK_ACTIVE,
  LWM_ST_PAGER_WINDOW,
  LWM_ST_PAGER_WINDOW_ACTIVE,
  LWM_ST_DESKTOP_ICON,
  LWM_ST_NOTIFY,
  LWM_ST_NOTIFY_CRITICAL,
  LWM_ST_LAUNCHER,
  LWM_ST_LAUNCHER_INPUT,
  LWM_ST_LAUNCHER_ITEM,
  LWM_ST_LAUNCHER_SELECTED,
  LWM_ST_LAST
};

enum { LWM_ALIGN_LEFT, LWM_ALIGN_CENTER, LWM_ALIGN_RIGHT };
enum { LWM_TAG_MARK_SQUARE, LWM_TAG_MARK_DOT, LWM_TAG_MARK_BRIGHT, LWM_TAG_MARK_NONE };

typedef struct {
  char *font_name;
  PangoFontDescription *font;
  int title_height, border_width, button_size, button_spacing;
  int button_line_width, title_padding, bar_height, task_max_width;
  int bar_margin_x, bar_margin_y;
  int launcher_width, launcher_lines;
  int bevel_width;
  int relief, handles, buttons_raised;
  int title_align;
  lwm_button_type_t buttons_left[LWM_MAX_BUTTONS], buttons_right[LWM_MAX_BUTTONS];
  int nbuttons_left, nbuttons_right;
  char *color_spec[LWM_COL_LAST];
  lwm_color_t color[LWM_COL_LAST];
  int color_ok[LWM_COL_LAST];
  char *wallpaper, *wallpaper_mode;
  char *title_image[2];
  struct PaletteColor {
    char *name;
    lwm_color_t c;
  } *palette;
  int npalette;
  lwm_style_t styles[LWM_ST_LAST];
  lwm_style_t rstyles[LWM_ST_LAST];
  struct NamedStyle {
    char *name;
    lwm_style_t s;
  } *named;
  int nnamed;
} lwm_theme_t;

typedef enum {
  LWM_ACT_NONE,
  LWM_ACT_EXEC,
  LWM_ACT_CLOSE,
  LWM_ACT_KILL,
  LWM_ACT_MAXIMIZE,
  LWM_ACT_FULLSCREEN,
  LWM_ACT_ICONIFY,
  LWM_ACT_SHADE,
  LWM_ACT_MOVE,
  LWM_ACT_RESIZE,
  LWM_ACT_RAISE,
  LWM_ACT_LOWER,
  LWM_ACT_RAISELOWER,
  LWM_ACT_FOCUSNEXT,
  LWM_ACT_FOCUSPREV,
  LWM_ACT_CENTER,
  LWM_ACT_RELOAD,
  LWM_ACT_RESTART,
  LWM_ACT_QUIT,
  LWM_ACT_LAUNCHER,
  LWM_ACT_RUN,
  LWM_ACT_DESKTOP_NEXT,
  LWM_ACT_DESKTOP_PREV,
  LWM_ACT_GOTO_DESKTOP,
  LWM_ACT_SEND_TO_DESKTOP,
  LWM_ACT_STICK,
  LWM_ACT_SWITCHER,
  LWM_ACT_SWITCHER_PREV,
  LWM_ACT_FOCUS_DIR,
  LWM_ACT_MOVE_DIR,
  LWM_ACT_RESIZE_DIR,
  LWM_ACT_TOGGLE_FLOATING,
  LWM_ACT_TOGGLE_TILING,
  LWM_ACT_LAYOUT,
  LWM_ACT_LAYOUT_NEXT,
  LWM_ACT_ZOOM,
  LWM_ACT_GAPS,
  LWM_ACT_MASTER_COUNT,
  LWM_ACT_TOGGLE_TITLEBAR,
  LWM_ACT_TOGGLE_BAR,
  LWM_ACT_TILE_HALF,
  LWM_ACT_LUA
} lwm_action_type_t;

typedef struct {
  lwm_action_type_t type;
  char *arg;
  int ref;
} lwm_action_t;

enum {
  LWM_CTX_ROOT = 1 << 0,
  LWM_CTX_TITLE = 1 << 1,
  LWM_CTX_FRAME = 1 << 2,
  LWM_CTX_WINDOW = 1 << 3,
  LWM_CTX_TITLEDOUBLE = 1 << 4
};
#define LWM_CTX_ANY (LWM_CTX_ROOT | LWM_CTX_TITLE | LWM_CTX_FRAME | LWM_CTX_WINDOW)

#define LWM_MODKEY_PLACEHOLDER (1u << 14)

typedef struct {
  unsigned int mod;
  KeySym sym;
  lwm_action_t act;
} lwm_key_binding_t;
enum {
  LWM_GESTURE_CLICK,
  LWM_GESTURE_DOUBLE,
  LWM_GESTURE_DRAG,
  LWM_GESTURE_HOLD,
  LWM_GESTURE_LAST
};
typedef struct {
  unsigned int mod;
  unsigned int button;
  int ctx;
  lwm_action_t act;
  lwm_action_t *gest;
} lwm_mouse_binding_t;

enum { LWM_PLACE_POINTER, LWM_PLACE_CENTER, LWM_PLACE_CASCADE, LWM_PLACE_SMART };
enum {
  LWM_LAYOUT_FLOATING,
  LWM_LAYOUT_TILE,
  LWM_LAYOUT_BSTACK,
  LWM_LAYOUT_GRID,
  LWM_LAYOUT_MONOCLE,
  LWM_LAYOUT_LAST
};

typedef struct {
  char *path;
  lwm_key_binding_t *keys;
  int nkeys;
  lwm_mouse_binding_t *mouse;
  int nmouse;
  unsigned int modkey;
  int focus_follows_mouse, click_raises;
  int snap_distance, double_click_ms, placement;
  int edge_tiling;
  int remember;
  int titlebars;
  int layout;
  int tile_layout;
  int gap_inner, gap_outer;
  int smart_gaps;
  double master_ratio;
  int master_count;
  int move_step, resize_step;
  int notifications;
  int notify_corner;
  int notify_timeout;
  char *icon_theme, *terminal;
  char *cursor_theme;
  int cursor_size;
  int desktop_icons;
  int icon_box;
  char **desktop_names;
  int ndesktops;
} lwm_config_t;

typedef enum {
  LWM_W_LUA,
  LWM_W_TASKBAR,
  LWM_W_CLOCK,
  LWM_W_SPACER,
  LWM_W_SYSTRAY,
  LWM_W_LAUNCHERS,
  LWM_W_PAGER
} lwm_widget_type_t;
enum { LWM_SEC_LEFT, LWM_SEC_CENTER, LWM_SEC_RIGHT };

typedef struct {
  char *name, *exec;
  char *icon_name;
  cairo_surface_t *icon;
} lwm_pinned_app_t;

typedef struct {
  lwm_widget_type_t type;
  int panel;
  int section;
  int ref;
  char *text;
  int markup;
  lwm_color_t dyn_fg, dyn_bg;
  int has_dyn_fg, has_dyn_bg;
  char *style_name;
  lwm_style_t style;
  lwm_style_t rstyle;
  long long interval_ms;
  long long next_update;
  char *format;
  int width;
  int show_icons, show_titles;
  int all_desktops;
  int show_names;
  int tags;
  int marks;
  int expand;
  int align;
  int screen;
  lwm_pinned_app_t *apps;
  int napps;
} lwm_widget_t;

typedef struct {
  int widget;
  int idx;
  Window c;
  int x, w;
} lwm_hit_item_t;

typedef struct {
  Window win;
  Pixmap pm;
  int mon;
  int panel;
  int hidden;
  long long hide_at;
  lwm_rect_t r;
  int *wx, *ww;
  lwm_hit_item_t *hits;
  int nhits;
} lwm_bar_t;

typedef struct {
  int top, autohide;
  int height;
  int width, width_pct;
  int align;
  int margin_x, margin_y;
  int screen;
  char *style_name;
  lwm_style_t style, rstyle;
} lwm_panel_t;

typedef struct {
  int enabled;
  lwm_panel_t *panels;
  int npanels;
  lwm_widget_t *widgets;
  int nwidgets;
} lwm_bar_config_t;

enum { LWM_CMD_RELOAD = 1, LWM_CMD_RESTART, LWM_CMD_QUIT };

typedef struct {
  Display *dpy;
  int screen, depth, sw, sh;
  Window root;
  Visual *visual;
  Colormap cmap;
  GC gc;
  PangoContext *pango;
  XIM xim;
  Window wmcheck;
  lwm_client_t *clients, *stack, *focused, *pressed, *fhist;
  lwm_monitor_t *mons;
  int nmons;
  lwm_dock_t *docks;
  int ndocks;
  lwm_bar_t *bars;
  int nbars;
  lwm_bar_config_t barcfg;
  int bar_dirty, screen_dirty;
  Cursor cur_normal, cur_move, cur_resize[16];
  unsigned int numlockmask;
  int has_randr;
  int randr_event;
  int running, restart, reload, first_start;
  int desktop;
  int *desk_layout;
  double *desk_ratio;
  int *desk_nmaster;
  int ndesk_state;
  int bars_hidden;
  lwm_theme_t theme;
  lwm_config_t cfg;
  char *config_error;
  const char *config_arg;
} lwm_wm_t;

extern lwm_wm_t g_wm;

void lwm_wm_grab_keys(void);
void lwm_wm_reload(void);
void lwm_wm_apply_root_bg(void);
unsigned int lwm_clean_mask(unsigned int mask);
unsigned int lwm_binding_mods(unsigned int mod);
int lwm_xerror_ignore(Display *dpy, XErrorEvent *ee);
int lwm_xerror_handler(Display *dpy, XErrorEvent *ee);

#endif
