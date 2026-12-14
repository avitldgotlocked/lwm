#include "theme.h"

#include <ctype.h>
#include <stddef.h>
#include <stdlib.h>
#include <string.h>

#include "draw.h"
#include "util.h"

#define DEFAULT_FONT "Sans Bold 10"

static const struct {
  const char *name;
  const char *def;
} k_colors[LWM_COL_LAST] = {
    [LWM_COL_ACTIVE_TITLE_BG] = {"ActiveTitleBg", "#3b4252"},
    [LWM_COL_ACTIVE_TITLE_BG2] = {"ActiveTitleBg2", ""},
    [LWM_COL_ACTIVE_TITLE_FG] = {"ActiveTitleFg", "#eceff4"},
    [LWM_COL_INACTIVE_TITLE_BG] = {"InactiveTitleBg", "#2e3440"},
    [LWM_COL_INACTIVE_TITLE_BG2] = {"InactiveTitleBg2", ""},
    [LWM_COL_INACTIVE_TITLE_FG] = {"InactiveTitleFg", "#7b8394"},
    [LWM_COL_ACTIVE_BORDER] = {"ActiveBorder", "#3b4252"},
    [LWM_COL_INACTIVE_BORDER] = {"InactiveBorder", "#2e3440"},
    [LWM_COL_ACTIVE_BUTTON_FG] = {"ActiveButtonFg", "#d8dee9"},
    [LWM_COL_INACTIVE_BUTTON_FG] = {"InactiveButtonFg", "#5c6577"},
    [LWM_COL_BUTTON_HOVER_BG] = {"ButtonHoverBg", "#4c566a"},
    [LWM_COL_BUTTON_HOVER_FG] = {"ButtonHoverFg", "#eceff4"},
    [LWM_COL_CLOSE_HOVER_BG] = {"CloseHoverBg", "#bf616a"},
    [LWM_COL_ACTIVE_HILIGHT] = {"ActiveHilight", ""},
    [LWM_COL_ACTIVE_SHADOW] = {"ActiveShadow", ""},
    [LWM_COL_INACTIVE_HILIGHT] = {"InactiveHilight", ""},
    [LWM_COL_INACTIVE_SHADOW] = {"InactiveShadow", ""},
    [LWM_COL_ROOT_BG] = {"RootBg", ""},
    [LWM_COL_ROOT_BG2] = {"RootBg2", ""},
};

static const struct {
  const char *name;
  size_t off;
  int def, min, max;
} k_ints[] = {
    {"TitleHeight", offsetof(lwm_theme_t, title_height), 24, 0, 256},
    {"BorderWidth", offsetof(lwm_theme_t, border_width), 4, 0, 64},
    {"ButtonSize", offsetof(lwm_theme_t, button_size), 16, 4, 256},
    {"ButtonSpacing", offsetof(lwm_theme_t, button_spacing), 4, 0, 64},
    {"ButtonLineWidth", offsetof(lwm_theme_t, button_line_width), 2, 1, 16},
    {"TitlePadding", offsetof(lwm_theme_t, title_padding), 8, 0, 256},
    {"BarHeight", offsetof(lwm_theme_t, bar_height), 30, 8, 512},
    {"TaskMaxWidth", offsetof(lwm_theme_t, task_max_width), 220, 16, 4096},
    {"BarMarginX", offsetof(lwm_theme_t, bar_margin_x), 0, 0, 512},
    {"BarMarginY", offsetof(lwm_theme_t, bar_margin_y), 0, 0, 512},
    {"LauncherWidth", offsetof(lwm_theme_t, launcher_width), 600, 200, 4096},
    {"LauncherLines", offsetof(lwm_theme_t, launcher_lines), 8, 1, 50},
    {"BevelWidth", offsetof(lwm_theme_t, bevel_width), 1, 1, 8},
};

static const struct {
  const char *name;
  lwm_button_type_t type;
} k_buttons[] = {
    {"Close", LWM_BTN_CLOSE},     {"Maximize", LWM_BTN_MAXIMIZE}, {"Max", LWM_BTN_MAXIMIZE},
    {"Iconify", LWM_BTN_ICONIFY}, {"Minimize", LWM_BTN_ICONIFY},  {"Min", LWM_BTN_ICONIFY},
    {"Shade", LWM_BTN_SHADE},     {"Menu", LWM_BTN_MENU},         {"Stick", LWM_BTN_STICK},
    {"Sticky", LWM_BTN_STICK},
};

static const struct {
  const char *name;
  int parent;
  int text_only;
} k_styles[LWM_ST_LAST] = {
    [LWM_ST_PANEL] = {"panel", -1, 0},
    [LWM_ST_WIDGET] = {"widget", LWM_ST_PANEL, 1},
    [LWM_ST_TASK] = {"task", LWM_ST_PANEL, 1},
    [LWM_ST_TASK_ACTIVE] = {"task_active", LWM_ST_TASK, 0},
    [LWM_ST_TASK_ICONIC] = {"task_iconic", LWM_ST_TASK, 0},
    [LWM_ST_TASK_URGENT] = {"task_urgent", LWM_ST_TASK, 0},
    [LWM_ST_TRAY] = {"tray", LWM_ST_PANEL, 1},
    [LWM_ST_ERROR] = {"error", LWM_ST_PANEL, 1},
    [LWM_ST_PAGER_DESK] = {"pager_desk", LWM_ST_PANEL, 1},
    [LWM_ST_PAGER_DESK_ACTIVE] = {"pager_desk_active", LWM_ST_PAGER_DESK, 0},
    [LWM_ST_PAGER_WINDOW] = {"pager_window", LWM_ST_PANEL, 1},
    [LWM_ST_PAGER_WINDOW_ACTIVE] = {"pager_window_active", LWM_ST_PAGER_WINDOW, 0},
    [LWM_ST_DESKTOP_ICON] = {"desktop_icon", LWM_ST_PANEL, 1},
    [LWM_ST_NOTIFY] = {"notify", -1, 0},
    [LWM_ST_NOTIFY_CRITICAL] = {"notify_critical", LWM_ST_NOTIFY, 0},
    [LWM_ST_LAUNCHER] = {"launcher", -1, 0},
    [LWM_ST_LAUNCHER_INPUT] = {"launcher_input", LWM_ST_LAUNCHER, 1},
    [LWM_ST_LAUNCHER_ITEM] = {"launcher_item", LWM_ST_LAUNCHER, 1},
    [LWM_ST_LAUNCHER_SELECTED] = {"launcher_selected", LWM_ST_LAUNCHER_ITEM, 0},
};

static int keyeq(const char *a, const char *b) {
  for (;;) {
    while (*a == '_') {
      a++;
    }
    while (*b == '_') {
      b++;
    }
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) {
      return 0;
    }
    if (!*a) {
      return 1;
    }
    a++;
    b++;
  }
}

const char *lwm_button_name(lwm_button_type_t b) {
  size_t i;
  for (i = 0; i < LENGTH(k_buttons); i++) {
    if (k_buttons[i].type == b) {
      return k_buttons[i].name;
    }
  }
  return "None";
}

static int parse_buttons(const char *s, lwm_button_type_t *out, int *n);

int lwm_style_index(const char *name) {
  int i;
  for (i = 0; i < LWM_ST_LAST; i++) {
    if (keyeq(name, k_styles[i].name)) {
      return i;
    }
  }
  return -1;
}

const char *lwm_style_name(int st) {
  return st >= 0 && st < LWM_ST_LAST ? k_styles[st].name : "?";
}

void lwm_style_clear(lwm_style_t *s) {
  free(s->image);
  free(s->font);
  if (s->fd) {
    pango_font_description_free(s->fd);
  }
  memset(s, 0, sizeof(*s));
}

static int set_color_field(lwm_style_t *s, unsigned int flag, lwm_color_t *dst, const char *v) {
  if (lwm_strieq(v, "none")) {
    s->set &= ~flag;
    return 1;
  }
  if (!lwm_color_parse(v, dst)) {
    return 0;
  }
  s->set |= flag;
  return 1;
}

static int set_int_field(lwm_style_t *s, unsigned int flag, int *dst, const char *v, int max) {
  int n;
  if (!lwm_parse_int(v, &n)) {
    return 0;
  }
  *dst = CLAMP(n, 0, max);
  s->set |= flag;
  return 1;
}

int lwm_style_set(lwm_style_t *s, const char *key, const char *v) {
  if (keyeq(key, "bg") || keyeq(key, "background")) {
    s->set &= ~LWM_SF_BG2;
    return set_color_field(s, LWM_SF_BG, &s->bg, v);
  }
  if (keyeq(key, "bg2")) {
    return set_color_field(s, LWM_SF_BG2, &s->bg2, v);
  }
  if (keyeq(key, "fg") || keyeq(key, "color")) {
    return set_color_field(s, LWM_SF_FG, &s->fg, v);
  }
  if (keyeq(key, "border") || keyeq(key, "border_color")) {
    return set_color_field(s, LWM_SF_BORDER, &s->border, v);
  }
  if (keyeq(key, "border_width")) {
    return set_int_field(s, LWM_SF_BORDER_WIDTH, &s->border_width, v, 64);
  }
  if (keyeq(key, "radius")) {
    return set_int_field(s, LWM_SF_RADIUS, &s->radius, v, 256);
  }
  if (keyeq(key, "padding_x")) {
    return set_int_field(s, LWM_SF_PAD_X, &s->pad_x, v, 256);
  }
  if (keyeq(key, "padding_y")) {
    return set_int_field(s, LWM_SF_PAD_Y, &s->pad_y, v, 256);
  }
  if (keyeq(key, "spacing")) {
    return set_int_field(s, LWM_SF_SPACING, &s->spacing, v, 256);
  }
  if (keyeq(key, "icon_size")) {
    return set_int_field(s, LWM_SF_ICON_SIZE, &s->icon_size, v, 512);
  }
  if (keyeq(key, "font")) {
    free(s->font);
    s->font = lwm_xstrdup(v);
    s->set |= LWM_SF_FONT;
    return 1;
  }
  if (keyeq(key, "relief")) {
    if (lwm_strieq(v, "raised")) {
      s->relief = LWM_RELIEF_RAISED;
    } else if (lwm_strieq(v, "sunken")) {
      s->relief = LWM_RELIEF_SUNKEN;
    } else if (lwm_strieq(v, "flat") || lwm_strieq(v, "none")) {
      s->relief = LWM_RELIEF_FLAT;
    } else {
      return 0;
    }
    s->set |= LWM_SF_RELIEF;
    return 1;
  }
  if (keyeq(key, "bevel")) {
    return set_int_field(s, LWM_SF_BEVEL, &s->bevel, v, 16);
  }
  if (keyeq(key, "image")) {
    free(s->image);
    s->image = NULL;
    s->set &= ~LWM_SF_IMAGE;
    if (!lwm_strieq(v, "none") && *v) {
      s->image = lwm_xstrdup(v);
      s->set |= LWM_SF_IMAGE;
    }
    return 1;
  }
  if (keyeq(key, "image_mode")) {
    if (!lwm_strieq(v, "tile") && !lwm_strieq(v, "cover")) {
      return 0;
    }
    s->image_tile = lwm_strieq(v, "tile");
    return 1;
  }
  if (keyeq(key, "hilight") || keyeq(key, "highlight")) {
    return set_color_field(s, LWM_SF_HILIGHT, &s->hilight, v);
  }
  if (keyeq(key, "shadow")) {
    return set_color_field(s, LWM_SF_SHADOW, &s->shadow, v);
  }
  return 0;
}

void lwm_style_resolve(lwm_style_t *dst, const lwm_style_t *child, const lwm_style_t *parent,
                       int text_only) {
  unsigned int take = text_only ? (LWM_SF_FG | LWM_SF_FONT) : ~0u;
  unsigned int from_parent = parent ? (parent->set & ~child->set & take) : 0;

  lwm_style_clear(dst);
  *dst = *child;
  dst->font = child->font ? lwm_xstrdup(child->font) : NULL;
  dst->image = child->image ? lwm_xstrdup(child->image) : NULL;
  dst->fd = NULL;
  if (!parent) {
    return;
  }
  if (from_parent & LWM_SF_BG) {
    dst->bg = parent->bg;
    if (parent->set & LWM_SF_BG2 && !(child->set & LWM_SF_BG2)) {
      dst->bg2 = parent->bg2;
      from_parent |= LWM_SF_BG2;
    }
  }
  if (from_parent & LWM_SF_FG) {
    dst->fg = parent->fg;
  }
  if (from_parent & LWM_SF_BORDER) {
    dst->border = parent->border;
  }
  if (from_parent & LWM_SF_BORDER_WIDTH) {
    dst->border_width = parent->border_width;
  }
  if (from_parent & LWM_SF_RADIUS) {
    dst->radius = parent->radius;
  }
  if (from_parent & LWM_SF_PAD_X) {
    dst->pad_x = parent->pad_x;
  }
  if (from_parent & LWM_SF_PAD_Y) {
    dst->pad_y = parent->pad_y;
  }
  if (from_parent & LWM_SF_SPACING) {
    dst->spacing = parent->spacing;
  }
  if (from_parent & LWM_SF_ICON_SIZE) {
    dst->icon_size = parent->icon_size;
  }
  if (from_parent & LWM_SF_RELIEF) {
    dst->relief = parent->relief;
  }
  if (from_parent & LWM_SF_BEVEL) {
    dst->bevel = parent->bevel;
  }
  if (from_parent & LWM_SF_HILIGHT) {
    dst->hilight = parent->hilight;
  }
  if (from_parent & LWM_SF_SHADOW) {
    dst->shadow = parent->shadow;
  }
  if ((from_parent & LWM_SF_IMAGE) && parent->image) {
    free(dst->image);
    dst->image = lwm_xstrdup(parent->image);
    dst->image_tile = parent->image_tile;
  }
  if ((from_parent & LWM_SF_FONT) && parent->font) {
    free(dst->font);
    dst->font = lwm_xstrdup(parent->font);
  }
  dst->set |= from_parent;
}

static const struct {
  int st;
  const char *key, *value;
} k_style_defaults[] = {
    {LWM_ST_PANEL, "bg", "#2e3440"},
    {LWM_ST_PANEL, "fg", "#d8dee9"},
    {LWM_ST_PANEL, "font", "Sans 10"},
    {LWM_ST_PANEL, "padding_x", "4"},
    {LWM_ST_PANEL, "padding_y", "3"},
    {LWM_ST_PANEL, "spacing", "4"},
    {LWM_ST_WIDGET, "padding_x", "6"},
    {LWM_ST_TASK, "bg", "#353c4a"},
    {LWM_ST_TASK, "fg", "#aeb6c4"},
    {LWM_ST_TASK, "radius", "4"},
    {LWM_ST_TASK, "padding_x", "8"},
    {LWM_ST_TASK, "spacing", "3"},
    {LWM_ST_TASK, "icon_size", "16"},
    {LWM_ST_TASK_ACTIVE, "bg", "#4c566a"},
    {LWM_ST_TASK_ACTIVE, "fg", "#eceff4"},
    {LWM_ST_TASK_ICONIC, "fg", "#6b7385"},
    {LWM_ST_TASK_URGENT, "bg", "#d08770"},
    {LWM_ST_TASK_URGENT, "fg", "#2e3440"},
    {LWM_ST_TRAY, "padding_x", "4"},
    {LWM_ST_TRAY, "spacing", "4"},
    {LWM_ST_TRAY, "icon_size", "18"},
    {LWM_ST_ERROR, "bg", "#bf616a"},
    {LWM_ST_ERROR, "fg", "#ffffff"},
    {LWM_ST_ERROR, "padding_x", "8"},
    {LWM_ST_ERROR, "radius", "4"},
    {LWM_ST_PAGER_DESK, "bg", "#272c36"},
    {LWM_ST_PAGER_DESK, "fg", "#6b7385"},
    {LWM_ST_PAGER_DESK, "border", "#3b4252"},
    {LWM_ST_PAGER_DESK, "border_width", "1"},
    {LWM_ST_PAGER_DESK, "spacing", "3"},
    {LWM_ST_PAGER_DESK, "font", "Sans 7"},
    {LWM_ST_PAGER_DESK_ACTIVE, "bg", "#3b4252"},
    {LWM_ST_PAGER_DESK_ACTIVE, "border", "#81a1c1"},
    {LWM_ST_PAGER_WINDOW, "bg", "#4c566a"},
    {LWM_ST_PAGER_WINDOW, "border", "#6b7385"},
    {LWM_ST_PAGER_WINDOW, "border_width", "1"},
    {LWM_ST_PAGER_WINDOW_ACTIVE, "bg", "#5e81ac"},
    {LWM_ST_PAGER_WINDOW_ACTIVE, "border", "#81a1c1"},
    {LWM_ST_DESKTOP_ICON, "bg", "#2e3440cc"},
    {LWM_ST_DESKTOP_ICON, "fg", "#d8dee9"},
    {LWM_ST_DESKTOP_ICON, "padding_x", "4"},
    {LWM_ST_DESKTOP_ICON, "padding_y", "4"},
    {LWM_ST_DESKTOP_ICON, "icon_size", "32"},
    {LWM_ST_DESKTOP_ICON, "spacing", "8"},
    {LWM_ST_DESKTOP_ICON, "radius", "4"},
    {LWM_ST_DESKTOP_ICON, "font", "Sans 8"},
    {LWM_ST_NOTIFY, "bg", "#2e3440"},
    {LWM_ST_NOTIFY, "fg", "#d8dee9"},
    {LWM_ST_NOTIFY, "border", "#4c566a"},
    {LWM_ST_NOTIFY, "border_width", "1"},
    {LWM_ST_NOTIFY, "radius", "8"},
    {LWM_ST_NOTIFY, "padding", "10"},
    {LWM_ST_NOTIFY, "spacing", "10"},
    {LWM_ST_NOTIFY, "icon_size", "32"},
    {LWM_ST_NOTIFY, "font", "Sans 10"},
    {LWM_ST_NOTIFY_CRITICAL, "border", "#bf616a"},
    {LWM_ST_NOTIFY_CRITICAL, "border_width", "2"},
    {LWM_ST_LAUNCHER, "bg", "#2e3440"},
    {LWM_ST_LAUNCHER, "fg", "#d8dee9"},
    {LWM_ST_LAUNCHER, "border", "#4c566a"},
    {LWM_ST_LAUNCHER, "border_width", "2"},
    {LWM_ST_LAUNCHER, "radius", "10"},
    {LWM_ST_LAUNCHER, "padding_x", "12"},
    {LWM_ST_LAUNCHER, "padding_y", "12"},
    {LWM_ST_LAUNCHER, "spacing", "8"},
    {LWM_ST_LAUNCHER, "font", "Sans 11"},
    {LWM_ST_LAUNCHER, "icon_size", "24"},
    {LWM_ST_LAUNCHER_INPUT, "bg", "#3b4252"},
    {LWM_ST_LAUNCHER_INPUT, "fg", "#eceff4"},
    {LWM_ST_LAUNCHER_INPUT, "radius", "6"},
    {LWM_ST_LAUNCHER_INPUT, "padding_x", "10"},
    {LWM_ST_LAUNCHER_INPUT, "padding_y", "8"},
    {LWM_ST_LAUNCHER_ITEM, "radius", "6"},
    {LWM_ST_LAUNCHER_ITEM, "padding_x", "8"},
    {LWM_ST_LAUNCHER_ITEM, "padding_y", "5"},
    {LWM_ST_LAUNCHER_ITEM, "spacing", "10"},
    {LWM_ST_LAUNCHER_SELECTED, "bg", "#5e81ac"},
    {LWM_ST_LAUNCHER_SELECTED, "fg", "#ffffff"},
};

void lwm_theme_release_specs(lwm_theme_t *t) {
  size_t i;
  free(t->font_name);
  t->font_name = NULL;
  for (i = 0; i < LWM_COL_LAST; i++) {
    free(t->color_spec[i]);
    t->color_spec[i] = NULL;
  }
  for (i = 0; i < LWM_ST_LAST; i++) {
    lwm_style_clear(&t->styles[i]);
    lwm_style_clear(&t->rstyles[i]);
  }
  free(t->wallpaper);
  free(t->wallpaper_mode);
  free(t->title_image[0]);
  free(t->title_image[1]);
  t->wallpaper = t->wallpaper_mode = t->title_image[0] = t->title_image[1] = NULL;
  for (i = 0; i < (size_t)t->npalette; i++) {
    free(t->palette[i].name);
  }
  free(t->palette);
  t->palette = NULL;
  t->npalette = 0;
  for (i = 0; i < (size_t)t->nnamed; i++) {
    free(t->named[i].name);
    lwm_style_clear(&t->named[i].s);
  }
  free(t->named);
  t->named = NULL;
  t->nnamed = 0;
}

void lwm_theme_palette_set(lwm_theme_t *t, const char *name, const lwm_color_t *c) {
  int i;
  for (i = 0; i < t->npalette; i++) {
    if (strcmp(t->palette[i].name, name) == 0) {
      t->palette[i].c = *c;
      return;
    }
  }
  t->palette = lwm_xrealloc(t->palette, (t->npalette + 1) * sizeof(*t->palette));
  t->palette[t->npalette].name = lwm_xstrdup(name);
  t->palette[t->npalette++].c = *c;
}

int lwm_theme_palette_get(const lwm_theme_t *t, const char *name, lwm_color_t *out) {
  int i;
  for (i = 0; i < t->npalette; i++) {
    if (strcmp(t->palette[i].name, name) == 0) {
      *out = t->palette[i].c;
      return 1;
    }
  }
  return 0;
}

int lwm_theme_color_index(const char *key) {
  int i;
  for (i = 0; i < LWM_COL_LAST; i++) {
    if (keyeq(key, k_colors[i].name)) {
      return i;
    }
  }
  return -1;
}

int lwm_theme_parse_buttons(const char *s, int *out, int *n) {
  lwm_button_type_t tmp[LWM_MAX_BUTTONS];
  int i;
  int ok = parse_buttons(s, tmp, n);
  for (i = 0; i < *n; i++) {
    out[i] = (int)tmp[i];
  }
  return ok;
}

lwm_style_t *lwm_theme_named_style(lwm_theme_t *t, const char *name, int create) {
  int i;
  for (i = 0; i < t->nnamed; i++) {
    if (strcmp(t->named[i].name, name) == 0) {
      return &t->named[i].s;
    }
  }
  if (!create) {
    return NULL;
  }
  t->named = lwm_xrealloc(t->named, (t->nnamed + 1) * sizeof(*t->named));
  memset(&t->named[t->nnamed], 0, sizeof(*t->named));
  t->named[t->nnamed].name = lwm_xstrdup(name);
  return &t->named[t->nnamed++].s;
}

void lwm_theme_defaults(lwm_theme_t *t) {
  size_t i;

  lwm_theme_release_specs(t);
  memset(t, 0, sizeof(*t));

  t->font_name = lwm_xstrdup(DEFAULT_FONT);
  for (i = 0; i < LENGTH(k_ints); i++) {
    *(int *)((char *)t + k_ints[i].off) = k_ints[i].def;
  }
  for (i = 0; i < LWM_COL_LAST; i++) {
    t->color_spec[i] = lwm_xstrdup(k_colors[i].def);
  }
  t->title_align = LWM_ALIGN_CENTER;
  t->buttons_right[0] = LWM_BTN_ICONIFY;
  t->buttons_right[1] = LWM_BTN_MAXIMIZE;
  t->buttons_right[2] = LWM_BTN_CLOSE;
  t->nbuttons_right = 3;
  for (i = 0; i < LENGTH(k_style_defaults); i++) {
    lwm_style_set(&t->styles[k_style_defaults[i].st], k_style_defaults[i].key,
                  k_style_defaults[i].value);
  }
}

static int parse_buttons(const char *s, lwm_button_type_t *out, int *n) {
  char buf[256], *tok, *save = NULL;
  size_t i;
  int ok = 1;

  *n = 0;
  strncpy(buf, s, sizeof(buf) - 1);
  buf[sizeof(buf) - 1] = '\0';
  for (tok = strtok_r(buf, " ,|\t", &save); tok; tok = strtok_r(NULL, " ,|\t", &save)) {
    if (lwm_strieq(tok, "None")) {
      continue;
    }
    for (i = 0; i < LENGTH(k_buttons); i++) {
      if (lwm_strieq(tok, k_buttons[i].name)) {
        break;
      }
    }
    if (i == LENGTH(k_buttons)) {
      lwm_warn("unknown titlebar button '%s'", tok);
      ok = 0;
      continue;
    }
    if (*n < LWM_MAX_BUTTONS) {
      out[(*n)++] = k_buttons[i].type;
    }
  }
  return ok;
}

int lwm_theme_set(lwm_theme_t *t, const char *key, const char *value) {
  size_t i;
  int v;

  if (keyeq(key, "Font") || keyeq(key, "TitleFont")) {
    free(t->font_name);
    t->font_name = lwm_xstrdup(value);
    return 1;
  }
  if (keyeq(key, "BarFont")) {
    return lwm_style_set(&t->styles[LWM_ST_PANEL], "font", value);
  }
  if (keyeq(key, "TitleAlign")) {
    if (lwm_strieq(value, "left")) {
      t->title_align = LWM_ALIGN_LEFT;
    } else if (lwm_strieq(value, "center") || lwm_strieq(value, "centre")) {
      t->title_align = LWM_ALIGN_CENTER;
    } else if (lwm_strieq(value, "right")) {
      t->title_align = LWM_ALIGN_RIGHT;
    } else {
      return 0;
    }
    return 1;
  }
  if (keyeq(key, "Wallpaper") || keyeq(key, "WallpaperMode") || keyeq(key, "ActiveTitleImage") ||
      keyeq(key, "InactiveTitleImage")) {
    char **dst = keyeq(key, "Wallpaper")          ? &t->wallpaper
                 : keyeq(key, "WallpaperMode")    ? &t->wallpaper_mode
                 : keyeq(key, "ActiveTitleImage") ? &t->title_image[1]
                                                  : &t->title_image[0];
    if (keyeq(key, "WallpaperMode") && !lwm_strieq(value, "fill") && !lwm_strieq(value, "fit") &&
        !lwm_strieq(value, "center") && !lwm_strieq(value, "tile") &&
        !lwm_strieq(value, "stretch")) {
      return 0;
    }
    free(*dst);
    *dst = lwm_strieq(value, "none") || !*value ? NULL : lwm_xstrdup(value);
    return 1;
  }
  if (keyeq(key, "Relief") || keyeq(key, "Handles")) {
    int b;
    if (!lwm_parse_bool(value, &b)) {
      return 0;
    }
    *(keyeq(key, "Relief") ? &t->relief : &t->handles) = b;
    return 1;
  }
  if (keyeq(key, "ButtonStyle")) {
    if (lwm_strieq(value, "raised")) {
      t->buttons_raised = 1;
    } else if (lwm_strieq(value, "flat")) {
      t->buttons_raised = 0;
    } else {
      return 0;
    }
    return 1;
  }
  if (keyeq(key, "ButtonsLeft")) {
    return parse_buttons(value, t->buttons_left, &t->nbuttons_left);
  }
  if (keyeq(key, "ButtonsRight")) {
    return parse_buttons(value, t->buttons_right, &t->nbuttons_right);
  }

  for (i = 0; i < LENGTH(k_ints); i++) {
    if (!keyeq(key, k_ints[i].name)) {
      continue;
    }
    if (!lwm_parse_int(value, &v)) {
      return 0;
    }
    *(int *)((char *)t + k_ints[i].off) = CLAMP(v, k_ints[i].min, k_ints[i].max);
    return 1;
  }
  for (i = 0; i < LWM_COL_LAST; i++) {
    lwm_color_t tmp;
    if (!keyeq(key, k_colors[i].name)) {
      continue;
    }
    if (!lwm_strieq(value, "none") && !lwm_color_parse(value, &tmp)) {
      return 0;
    }
    free(t->color_spec[i]);
    t->color_spec[i] = lwm_xstrdup(lwm_strieq(value, "none") ? "" : value);
    return 1;
  }
  return 0;
}

void lwm_theme_load(lwm_theme_t *t) {
  int i, fh;

  t->font = lwm_font_load(t->font_name);
  for (i = 0; i < LWM_COL_LAST; i++) {
    t->color_ok[i] = lwm_color_parse(t->color_spec[i], &t->color[i]);
  }

  for (i = 0; i < LWM_ST_LAST; i++) {
    int p = k_styles[i].parent;
    lwm_style_resolve(&t->rstyles[i], &t->styles[i], p >= 0 ? &t->rstyles[p] : NULL,
                      k_styles[i].text_only);
    if (!(t->rstyles[i].set & LWM_SF_FG)) {
      t->rstyles[i].fg = (lwm_color_t){1, 1, 1, 1};
    }
    t->rstyles[i].fd = lwm_font_load(t->rstyles[i].font);
  }

  fh = lwm_font_height(t->font);
  if (t->title_height > 0 && t->title_height < fh + 2) {
    t->title_height = fh + 2;
  }
}

void lwm_theme_free(lwm_theme_t *t) {
  int i;
  if (t->font) {
    pango_font_description_free(t->font);
  }
  t->font = NULL;
  for (i = 0; i < LWM_ST_LAST; i++) {
    lwm_style_clear(&t->rstyles[i]);
  }
}
