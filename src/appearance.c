#include "appearance.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xcursor/Xcursor.h>
#include <X11/cursorfont.h>

#include "util.h"

static char g_cur_theme[128];
static int g_cur_size = -1;
static int g_cursors_made;

static int read_setting(const char *path, const char *key, char *out, size_t size) {
  FILE *f = fopen(path, "r");
  char line[512];
  size_t klen = strlen(key);
  int found = 0;

  if (!f) {
    return 0;
  }
  while (!found && fgets(line, sizeof(line), f)) {
    char *p = line, *v, *end;
    while (isspace((unsigned char)*p)) {
      p++;
    }
    if (strncmp(p, key, klen) != 0) {
      continue;
    }
    p += klen;
    while (*p == ' ' || *p == '\t') {
      p++;
    }
    if (*p != '=') {
      continue;
    }
    p++;
    while (*p == ' ' || *p == '\t' || *p == '"') {
      p++;
    }
    v = p;
    end = v + strlen(v);
    while (end > v && (isspace((unsigned char)end[-1]) || end[-1] == '"')) {
      end--;
    }
    *end = '\0';
    if (*v) {
      snprintf(out, size, "%s", v);
      found = 1;
    }
  }
  fclose(f);
  return found;
}

int lwm_gtk_setting(const char *key, char *out, size_t size) {
  const char *home = getenv("HOME"), *xch = getenv("XDG_CONFIG_HOME");
  char path[1024];

  if (xch && *xch) {
    snprintf(path, sizeof(path), "%s/gtk-3.0/settings.ini", xch);
  } else {
    snprintf(path, sizeof(path), "%s/.config/gtk-3.0/settings.ini", home ? home : "");
  }
  if (read_setting(path, key, out, size)) {
    return 1;
  }
  snprintf(path, sizeof(path), "%s/.gtkrc-2.0", home ? home : "");
  if (read_setting(path, key, out, size)) {
    return 1;
  }
  if (xch && *xch) {
    snprintf(path, sizeof(path), "%s/gtk-4.0/settings.ini", xch);
  } else {
    snprintf(path, sizeof(path), "%s/.config/gtk-4.0/settings.ini", home ? home : "");
  }
  return read_setting(path, key, out, size);
}

static int is_auto(const char *s) {
  return !s || !*s || lwm_strieq(s, "auto");
}

const char *lwm_appearance_icon_theme(void) {
  static char buf[128];
  if (!is_auto(g_wm.cfg.icon_theme)) {
    return g_wm.cfg.icon_theme;
  }
  if (lwm_gtk_setting("gtk-icon-theme-name", buf, sizeof(buf))) {
    return buf;
  }
  return "Adwaita";
}

static Cursor load_cursor(const char *name, unsigned int fallback) {
  Cursor c = XcursorLibraryLoadCursor(g_wm.dpy, name);
  return c ? c : XCreateFontCursor(g_wm.dpy, fallback);
}

static void free_cursors(void) {
  size_t i;
  if (!g_cursors_made) {
    return;
  }
  XFreeCursor(g_wm.dpy, g_wm.cur_normal);
  XFreeCursor(g_wm.dpy, g_wm.cur_move);
  for (i = 0; i < LENGTH(g_wm.cur_resize); i++) {
    if (g_wm.cur_resize[i]) {
      XFreeCursor(g_wm.dpy, g_wm.cur_resize[i]);
    }
  }
  memset(g_wm.cur_resize, 0, sizeof(g_wm.cur_resize));
  g_cursors_made = 0;
}

void lwm_appearance_apply_cursors(void) {
  char theme[128] = "", buf[32];
  int size = 0;
  lwm_client_t *c;

  if (!is_auto(g_wm.cfg.cursor_theme)) {
    snprintf(theme, sizeof(theme), "%s", g_wm.cfg.cursor_theme);
  } else if (!lwm_gtk_setting("gtk-cursor-theme-name", theme, sizeof(theme)) &&
             getenv("XCURSOR_THEME")) {
    snprintf(theme, sizeof(theme), "%s", getenv("XCURSOR_THEME"));
  }
  if (g_wm.cfg.cursor_size > 0) {
    size = g_wm.cfg.cursor_size;
  } else if (lwm_gtk_setting("gtk-cursor-theme-size", buf, sizeof(buf))) {
    size = atoi(buf);
  } else if (getenv("XCURSOR_SIZE")) {
    size = atoi(getenv("XCURSOR_SIZE"));
  }

  if (g_cursors_made && strcmp(theme, g_cur_theme) == 0 && size == g_cur_size) {
    return;
  }
  snprintf(g_cur_theme, sizeof(g_cur_theme), "%s", theme);
  g_cur_size = size;
  if (*theme) {
    XcursorSetTheme(g_wm.dpy, theme);
    setenv("XCURSOR_THEME", theme, 1);
  }
  if (size > 0) {
    XcursorSetDefaultSize(g_wm.dpy, size);
    snprintf(buf, sizeof(buf), "%d", size);
    setenv("XCURSOR_SIZE", buf, 1);
  }
  lwm_dbg("cursor theme '%s', size %d", *theme ? theme : "(default)", size);

  free_cursors();
  g_wm.cur_normal = load_cursor("left_ptr", XC_left_ptr);
  g_wm.cur_move = load_cursor("fleur", XC_fleur);
  g_wm.cur_resize[LWM_DIR_N] = load_cursor("top_side", XC_top_side);
  g_wm.cur_resize[LWM_DIR_S] = load_cursor("bottom_side", XC_bottom_side);
  g_wm.cur_resize[LWM_DIR_W] = load_cursor("left_side", XC_left_side);
  g_wm.cur_resize[LWM_DIR_E] = load_cursor("right_side", XC_right_side);
  g_wm.cur_resize[LWM_DIR_N | LWM_DIR_W] = load_cursor("top_left_corner", XC_top_left_corner);
  g_wm.cur_resize[LWM_DIR_N | LWM_DIR_E] = load_cursor("top_right_corner", XC_top_right_corner);
  g_wm.cur_resize[LWM_DIR_S | LWM_DIR_W] = load_cursor("bottom_left_corner", XC_bottom_left_corner);
  g_wm.cur_resize[LWM_DIR_S | LWM_DIR_E] = load_cursor("bottom_right_corner",
                                                       XC_bottom_right_corner);
  g_cursors_made = 1;

  XDefineCursor(g_wm.dpy, g_wm.root, g_wm.cur_normal);
  for (c = g_wm.clients; c; c = c->next) {
    XDefineCursor(g_wm.dpy, c->frame, g_wm.cur_normal);
    c->cursor = g_wm.cur_normal;
    if (c->iconwin) {
      XDefineCursor(g_wm.dpy, c->iconwin, g_wm.cur_normal);
    }
  }
}

void lwm_appearance_cleanup(void) {
  free_cursors();
}
