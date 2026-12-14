#include "launcher.h"

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <X11/keysym.h>

#include "actions.h"
#include "desktop.h"
#include "draw.h"
#include "icon.h"
#include "client.h"
#include "monitor.h"
#include "script.h"
#include "ewmh.h"
#include "util.h"

#define NOREF (-2)
#define DESC_ALPHA 0.55

enum { MODE_APPS, MODE_RUN, MODE_MENU, MODE_SWITCH };

#define MAX_DEPTH 8
typedef struct {
  lwm_launcher_item_t *items;
  int nitems;
  char *prompt;
  char query[512];
  int sel, scroll;
} level_t;

typedef struct {
  char *key;
  int count;
} hist_entry_t;

static struct {
  int open;
  int mode;
  Window win;
  XIC xic;
  lwm_rect_t r;
  char *prompt;
  lwm_launcher_item_t *items;
  int nitems;
  int *match;
  int nmatch;
  int *score;
  char query[512];
  int sel, scroll;
  int item_h, input_h, list_y;
  int at_pointer;
  int width;
  hist_entry_t *hist;
  int nhist;
  level_t levels[MAX_DEPTH];
  int depth;
  unsigned int hold_mask;
} g_launcher;

static void history_path(char *buf, size_t n) {
  const char *cache = getenv("XDG_CACHE_HOME"), *home = getenv("HOME");
  if (cache && *cache) {
    snprintf(buf, n, "%s/lwm/launcher_history", cache);
  } else {
    snprintf(buf, n, "%s/.cache/lwm/launcher_history", home ? home : "/tmp");
  }
}

static void history_free(void) {
  int i;
  for (i = 0; i < g_launcher.nhist; i++) {
    free(g_launcher.hist[i].key);
  }
  free(g_launcher.hist);
  g_launcher.hist = NULL;
  g_launcher.nhist = 0;
}

static void history_load(void) {
  char path[PATH_MAX], line[1024];
  FILE *fp;

  history_free();
  history_path(path, sizeof(path));
  if (!(fp = fopen(path, "r"))) {
    return;
  }
  while (fgets(line, sizeof(line), fp)) {
    char *tab = strchr(line, '\t');
    if (!tab) {
      continue;
    }
    *tab = '\0';
    g_launcher.hist = lwm_xrealloc(g_launcher.hist,
                                   (g_launcher.nhist + 1) * sizeof(*g_launcher.hist));
    g_launcher.hist[g_launcher.nhist].count = atoi(line);
    g_launcher.hist[g_launcher.nhist].key = lwm_xstrdup(lwm_trim(tab + 1));
    g_launcher.nhist++;
  }
  fclose(fp);
}

static int history_count(const char *key) {
  int i;
  if (!key) {
    return 0;
  }
  for (i = 0; i < g_launcher.nhist; i++) {
    if (strcmp(g_launcher.hist[i].key, key) == 0) {
      return g_launcher.hist[i].count;
    }
  }
  return 0;
}

static void mkdirs(const char *path) {
  char buf[PATH_MAX], *p;
  snprintf(buf, sizeof(buf), "%s", path);
  for (p = buf + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      mkdir(buf, 0755);
      *p = '/';
    }
  }
}

static void history_bump(const char *key) {
  char path[PATH_MAX];
  FILE *fp;
  int i;

  if (!key || !*key) {
    return;
  }
  history_load();
  for (i = 0; i < g_launcher.nhist && strcmp(g_launcher.hist[i].key, key) != 0; i++)
    ;
  if (i == g_launcher.nhist) {
    g_launcher.hist = lwm_xrealloc(g_launcher.hist,
                                   (g_launcher.nhist + 1) * sizeof(*g_launcher.hist));
    g_launcher.hist[g_launcher.nhist++] = (hist_entry_t){lwm_xstrdup(key), 0};
  }
  g_launcher.hist[i].count++;
  history_path(path, sizeof(path));
  mkdirs(path);
  if (!(fp = fopen(path, "w"))) {
    lwm_warn("cannot write %s: %s", path, strerror(errno));
    return;
  }
  for (i = 0; i < g_launcher.nhist; i++) {
    fprintf(fp, "%d\t%s\n", g_launcher.hist[i].count, g_launcher.hist[i].key);
  }
  fclose(fp);
}

static void free_items(lwm_launcher_item_t *items, int n) {
  int i;
  for (i = 0; i < n; i++) {
    lwm_launcher_item_t *it = &items[i];
    free(it->name);
    free(it->desc);
    free(it->icon);
    free(it->exec);
    free(it->search);
    free(it->id);
    if (it->ref != NOREF) {
      lwm_script_unref(it->ref);
    }
    if (it->sub_ref != NOREF) {
      lwm_script_unref(it->sub_ref);
    }
  }
  free(items);
}

static void items_free(void) {
  free_items(g_launcher.items, g_launcher.nitems);
  while (g_launcher.depth > 0) {
    level_t *lv = &g_launcher.levels[--g_launcher.depth];
    free_items(lv->items, lv->nitems);
    free(lv->prompt);
  }
  free(g_launcher.match);
  free(g_launcher.score);
  g_launcher.items = NULL;
  g_launcher.match = g_launcher.score = NULL;
  g_launcher.nitems = g_launcher.nmatch = 0;
}

static void add_item(const char *name, const char *desc, const char *icon, const char *exec,
                     const char *search, const char *id) {
  lwm_launcher_item_t *it;
  g_launcher.items = lwm_xrealloc(g_launcher.items,
                                  (g_launcher.nitems + 1) * sizeof(*g_launcher.items));
  it = &g_launcher.items[g_launcher.nitems++];
  memset(it, 0, sizeof(*it));
  it->name = lwm_xstrdup(name);
  it->desc = desc && *desc ? lwm_xstrdup(desc) : NULL;
  it->icon = icon && *icon ? lwm_xstrdup(icon) : NULL;
  it->exec = exec ? lwm_xstrdup(exec) : NULL;
  it->search = search && *search ? lwm_xstrdup(search) : NULL;
  it->id = id ? lwm_xstrdup(id) : NULL;
  it->ref = it->sub_ref = NOREF;
}

static void load_apps(void) {
  int i, n;
  lwm_desktop_scan();
  n = lwm_desktop_count();
  for (i = 0; i < n; i++) {
    lwm_desktop_entry_t *e = lwm_desktop_get(i);
    char search[1024], *cmd;
    if (e->nodisplay) {
      continue;
    }
    snprintf(search, sizeof(search), "%s %s %s", e->generic ? e->generic : "",
             e->keywords ? e->keywords : "", e->exec);
    cmd = lwm_desktop_command(e);
    add_item(e->name, e->generic ? e->generic : e->comment, e->icon, cmd, search, e->id);
    free(cmd);
  }
}

static int cmp_str(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

static void load_path(void) {
  const char *path = getenv("PATH");
  char *dirs, *d, *save = NULL, **names = NULL, full[PATH_MAX];
  int n = 0, i;

  if (!path) {
    return;
  }
  dirs = lwm_xstrdup(path);
  for (d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
    DIR *dir = opendir(d);
    struct dirent *de;
    if (!dir) {
      continue;
    }
    while ((de = readdir(dir))) {
      struct stat st;
      if (de->d_name[0] == '.') {
        continue;
      }
      snprintf(full, sizeof(full), "%s/%s", d, de->d_name);
      if (stat(full, &st) != 0 || !S_ISREG(st.st_mode) || access(full, X_OK) != 0) {
        continue;
      }
      names = lwm_xrealloc(names, (n + 1) * sizeof(*names));
      names[n++] = lwm_xstrdup(de->d_name);
    }
    closedir(dir);
  }
  free(dirs);
  qsort(names, n, sizeof(*names), cmp_str);
  for (i = 0; i < n; i++) {
    char id[PATH_MAX];
    if (i == 0 || strcmp(names[i], names[i - 1]) != 0) {
      snprintf(id, sizeof(id), "run:%s", names[i]);
      add_item(names[i], NULL, NULL, names[i], NULL, id);
    }
    free(names[i]);
  }
  free(names);
}

static int fuzzy(const char *pat, const char *str) {
  int score = 0, run = 0, last = -2, si, pi = 0;

  if (!str) {
    return -1;
  }
  if (!*pat) {
    return 0;
  }
  for (si = 0; str[si] && pat[pi]; si++) {
    if (tolower((unsigned char)str[si]) != tolower((unsigned char)pat[pi])) {
      continue;
    }
    int s = 1;
    if (si == 0) {
      s += 10;
    } else if (!isalnum((unsigned char)str[si - 1])) {
      s += 7;
    } else if (isupper((unsigned char)str[si]) && islower((unsigned char)str[si - 1])) {
      s += 5;
    }
    run = last == si - 1 ? run + 1 : 0;
    s += run * 4;
    score += s;
    last = si;
    pi++;
  }
  if (pat[pi]) {
    return -1;
  }
  if (strncasecmp(str, pat, strlen(pat)) == 0) {
    score += 25;
  }
  return score * 4 - (int)strlen(str) / 4;
}

static int match_item(const lwm_launcher_item_t *it, const char *q) {
  int best = fuzzy(q, it->name), s;
  if (best >= 0) {
    best = best * 3;
  }
  if ((s = fuzzy(q, it->search)) >= 0 && s > best) {
    best = s;
  }
  if ((s = fuzzy(q, it->desc)) >= 0 && s > best) {
    best = s;
  }
  if (best < 0) {
    return -1;
  }
  return best + MIN(history_count(it->id), 30) * 6;
}

static int cmp_match(const void *a, const void *b) {
  int ia = *(const int *)a, ib = *(const int *)b;
  if (g_launcher.score[ia] != g_launcher.score[ib]) {
    return g_launcher.score[ib] - g_launcher.score[ia];
  }
  return strcasecmp(g_launcher.items[ia].name, g_launcher.items[ib].name);
}

static void refilter(void) {
  int i;
  g_launcher.match = lwm_xrealloc(g_launcher.match,
                                  MAX(g_launcher.nitems, 1) * sizeof(*g_launcher.match));
  g_launcher.score = lwm_xrealloc(g_launcher.score,
                                  MAX(g_launcher.nitems, 1) * sizeof(*g_launcher.score));
  g_launcher.nmatch = 0;
  for (i = 0; i < g_launcher.nitems; i++) {
    int s;
    if (g_launcher.items[i].separator && g_launcher.query[0]) {
      continue;
    }
    s = g_launcher.query[0] ? match_item(&g_launcher.items[i], g_launcher.query)
                            : (g_launcher.mode == MODE_MENU || g_launcher.mode == MODE_SWITCH
                                   ? 0
                                   : history_count(g_launcher.items[i].id));
    g_launcher.score[i] = s;
    if (s >= 0) {
      g_launcher.match[g_launcher.nmatch++] = i;
    }
  }
  if ((g_launcher.mode != MODE_MENU && g_launcher.mode != MODE_SWITCH) || g_launcher.query[0]) {
    qsort(g_launcher.match, g_launcher.nmatch, sizeof(*g_launcher.match), cmp_match);
  }
  g_launcher.scroll = 0;
  for (g_launcher.sel = 0; g_launcher.sel < g_launcher.nmatch &&
                           g_launcher.items[g_launcher.match[g_launcher.sel]].separator;
       g_launcher.sel++)
    ;
  if (g_launcher.sel >= g_launcher.nmatch) {
    g_launcher.sel = 0;
  }
}

static int selectable(int idx) {
  return idx >= 0 && idx < g_launcher.nmatch && !g_launcher.items[g_launcher.match[idx]].separator;
}

static void compute_geometry(void) {
  const lwm_theme_t *t = &g_wm.theme;
  const lwm_style_t *box = &t->rstyles[LWM_ST_LAUNCHER], *in = &t->rstyles[LWM_ST_LAUNCHER_INPUT];
  const lwm_style_t *it = &t->rstyles[LWM_ST_LAUNCHER_ITEM];
  lwm_monitor_t *m = lwm_monitor_under_pointer();
  int inset_y = box->pad_y + box->border_width, h, lines = t->launcher_lines, px = 0, py = 0;

  g_launcher.input_h = lwm_font_height(in->fd) + 2 * in->pad_y;
  g_launcher.item_h = MAX(lwm_font_height(it->fd),
                          it->icon_size > 0 ? it->icon_size : box->icon_size) +
                      2 * it->pad_y;
  g_launcher.list_y = inset_y + g_launcher.input_h + box->spacing;
  if (g_launcher.mode == MODE_MENU || g_launcher.mode == MODE_SWITCH) {
    lines = CLAMP(g_launcher.nitems, 1, MAX(t->launcher_lines, 12));
  }
  h = g_launcher.list_y + lines * g_launcher.item_h + inset_y;
  g_launcher.r.w = MIN(g_launcher.width > 0 ? g_launcher.width : t->launcher_width, m->work.w - 20);
  g_launcher.r.h = MIN(h, m->work.h - 20);
  if (g_launcher.at_pointer && lwm_pointer_position(&px, &py)) {
    g_launcher.r.x = CLAMP(px, m->work.x, m->work.x + m->work.w - g_launcher.r.w);
    g_launcher.r.y = CLAMP(py, m->work.y, m->work.y + m->work.h - g_launcher.r.h);
  } else {
    g_launcher.r.x = m->work.x + (m->work.w - g_launcher.r.w) / 2;
    g_launcher.r.y = m->work.y + (m->work.h - g_launcher.r.h) / 3;
  }
}

static int visible_lines(void) {
  const lwm_style_t *box = &g_wm.theme.rstyles[LWM_ST_LAUNCHER];
  return MAX((g_launcher.r.h - g_launcher.list_y - box->pad_y - box->border_width) /
                 MAX(g_launcher.item_h, 1),
             1);
}

static void draw(void) {
  const lwm_theme_t *t = &g_wm.theme;
  const lwm_style_t *box = &t->rstyles[LWM_ST_LAUNCHER], *in = &t->rstyles[LWM_ST_LAUNCHER_INPUT];
  int inset_x = box->pad_x + box->border_width, inset_y = box->pad_y + box->border_width;
  int lines = visible_lines(), i, x, w;
  lwm_canvas_t cv;
  char count[32];
  lwm_color_t dim;

  if (!lwm_canvas_init(&cv, g_launcher.r.w, g_launcher.r.h)) {
    return;
  }
  if (t->color_ok[LWM_COL_ROOT_BG]) {
    lwm_draw_rect(cv.cr, &t->color[LWM_COL_ROOT_BG], 0, 0, g_launcher.r.w, g_launcher.r.h);
  }
  lwm_draw_box(cv.cr, box, 0, 0, g_launcher.r.w, g_launcher.r.h);

  x = inset_x;
  w = g_launcher.r.w - 2 * inset_x;
  lwm_draw_box(cv.cr, in, x, inset_y, w, g_launcher.input_h);
  {
    int tx = x + in->pad_x, tw = w - 2 * in->pad_x, ty = inset_y, th = g_launcher.input_h;
    int pw = 0, qw, cw;

    dim = in->fg;
    dim.a *= DESC_ALPHA;
    snprintf(count, sizeof(count), "%d", g_launcher.nmatch);
    cw = lwm_text_size(in->fd, count, 0, NULL);
    lwm_draw_text(cv.cr, in->fd, &dim, tx + tw - cw, ty, cw, th, count, LWM_ALIGN_RIGHT, 0);
    tw -= cw + 8;
    if (g_launcher.prompt && *g_launcher.prompt) {
      char crumbs[1024] = "";
      int d;
      for (d = 0; d < g_launcher.depth; d++) {
        strncat(crumbs, g_launcher.levels[d].prompt, sizeof(crumbs) - strlen(crumbs) - 1);
        strncat(crumbs, " \xe2\x96\xb8 ", sizeof(crumbs) - strlen(crumbs) - 1);
      }
      strncat(crumbs, g_launcher.prompt, sizeof(crumbs) - strlen(crumbs) - 1);
      pw = MIN(lwm_text_size(in->fd, crumbs, 0, NULL),
               g_launcher.mode >= MODE_MENU ? tw - 8 : tw * 2 / 3);
      lwm_draw_text(cv.cr, in->fd, g_launcher.mode >= MODE_MENU ? &in->fg : &dim, tx, ty, pw + 1,
                    th, crumbs, g_launcher.depth ? LWM_ALIGN_RIGHT : LWM_ALIGN_LEFT, 0);
      pw += 10;
    }
    if (g_launcher.query[0]) {
      qw = MIN(lwm_text_size(in->fd, g_launcher.query, 0, NULL), tw - pw - 2);
      lwm_draw_text(cv.cr, in->fd, &in->fg, tx + pw, ty, tw - pw, th, g_launcher.query,
                    LWM_ALIGN_LEFT, 0);
    } else {
      qw = 0;
      if (g_launcher.mode < MODE_MENU) {
        lwm_draw_text(cv.cr, in->fd, &dim, tx + pw + 4, ty, tw - pw - 4, th,
                      g_launcher.mode == MODE_RUN ? "Type a command…" : "Type to search…",
                      LWM_ALIGN_LEFT, 0);
      }
    }
    if (g_launcher.mode < MODE_MENU || g_launcher.query[0]) {
      lwm_draw_rect(cv.cr, &in->fg, tx + pw + qw + 1, ty + in->pad_y, 2, th - 2 * in->pad_y);
    }
  }

  for (i = 0; i < lines && g_launcher.scroll + i < g_launcher.nmatch; i++) {
    int idx = g_launcher.scroll + i;
    lwm_launcher_item_t *it = &g_launcher.items[g_launcher.match[idx]];
    const lwm_style_t *s =
        &t->rstyles[idx == g_launcher.sel ? LWM_ST_LAUNCHER_SELECTED : LWM_ST_LAUNCHER_ITEM];
    int iy = g_launcher.list_y + i * g_launcher.item_h, ix = inset_x + s->pad_x;
    int iw = g_launcher.r.w - 2 * inset_x - 2 * s->pad_x,
        isz = s->icon_size > 0 ? s->icon_size : box->icon_size;
    int nw;
    cairo_surface_t *icon = NULL;

    if (it->separator) {
      lwm_color_t hi, sh;
      lwm_style_bevel_colors(box, &hi, &sh);
      lwm_draw_rect(cv.cr, &sh, inset_x + 4, iy + g_launcher.item_h / 2 - 1,
                    g_launcher.r.w - 2 * inset_x - 8, 1);
      lwm_draw_rect(cv.cr, &hi, inset_x + 4, iy + g_launcher.item_h / 2,
                    g_launcher.r.w - 2 * inset_x - 8, 1);
      continue;
    }
    lwm_draw_box(cv.cr, s, inset_x, iy, g_launcher.r.w - 2 * inset_x, g_launcher.item_h);
    if (g_launcher.mode != MODE_RUN && isz > 0) {
      lwm_client_t *cl = it->client ? lwm_client_find(it->client) : NULL;
      if (cl) {
        icon = lwm_client_icon(cl, isz);
      } else if (it->icon) {
        icon = lwm_icon_lookup(it->icon, isz);
      }
      if (icon) {
        lwm_draw_icon(cv.cr, icon, ix, iy + (g_launcher.item_h - isz) / 2, isz,
                      cl && cl->iconified ? 0.5 : 1.0);
      }
      ix += isz + s->spacing;
      iw -= isz + s->spacing;
    }
    if (it->sub_ref != NOREF) {
      lwm_draw_text(cv.cr, s->fd, &s->fg, ix, iy, iw, g_launcher.item_h, "\xe2\x96\xb8",
                    LWM_ALIGN_RIGHT, 0);
      iw -= 16;
    }
    nw = MIN(lwm_text_size(s->fd, it->name, 0, NULL) + 1, iw);
    lwm_draw_text(cv.cr, s->fd, &s->fg, ix, iy, nw, g_launcher.item_h, it->name, LWM_ALIGN_LEFT, 0);
    if (it->desc && iw - nw > 40) {
      dim = s->fg;
      dim.a *= DESC_ALPHA;
      lwm_draw_text(cv.cr, s->fd, &dim, ix + nw + 12, iy, iw - nw - 12, g_launcher.item_h, it->desc,
                    LWM_ALIGN_LEFT, 0);
    }
  }
  lwm_canvas_blit(&cv, g_launcher.win, 0, 0, g_launcher.r.w, g_launcher.r.h, 0, 0);
  lwm_canvas_free(&cv);
}

static int grab_input(void) {
  int i;
  for (i = 0; i < 200; i++) {
    if (XGrabKeyboard(g_wm.dpy, g_launcher.win, True, GrabModeAsync, GrabModeAsync, CurrentTime) ==
        GrabSuccess) {
      break;
    }
    struct timespec ts = {0, 1000000};
    nanosleep(&ts, NULL);
  }
  if (i == 200) {
    lwm_warn("launcher: cannot grab the keyboard");
    return 0;
  }
  XGrabPointer(g_wm.dpy, g_launcher.win, False,
               ButtonPressMask | ButtonReleaseMask | PointerMotionMask, GrabModeAsync,
               GrabModeAsync, None, g_wm.cur_normal, CurrentTime);
  return 1;
}

static void show(int mode, const char *prompt) {
  XSetWindowAttributes wa;

  g_launcher.mode = mode;
  free(g_launcher.prompt);
  g_launcher.prompt = lwm_xstrdup(prompt ? prompt : "");
  g_launcher.query[0] = '\0';
  history_load();
  refilter();
  compute_geometry();

  memset(&wa, 0, sizeof(wa));
  wa.override_redirect = True;
  wa.background_pixmap = None;
  wa.event_mask = ExposureMask | KeyPressMask | KeyReleaseMask | ButtonPressMask |
                  ButtonReleaseMask | PointerMotionMask;
  g_launcher.win = XCreateWindow(g_wm.dpy, g_wm.root, g_launcher.r.x, g_launcher.r.y,
                                 g_launcher.r.w, g_launcher.r.h, 0, g_wm.depth, InputOutput,
                                 g_wm.visual, CWOverrideRedirect | CWBackPixmap | CWEventMask, &wa);
  lwm_ewmh_set_own_window(g_launcher.win,
                          g_launcher.mode == MODE_MENU ? "lwm-menu" : "lwm-launcher",
                          g_launcher.mode == MODE_MENU ? LWM_NET_WM_WINDOW_TYPE_POPUP_MENU
                                                       : LWM_NET_WM_WINDOW_TYPE_DIALOG);
  lwm_shape_rounded(g_launcher.win, g_launcher.r.w, g_launcher.r.h,
                    g_wm.theme.rstyles[LWM_ST_LAUNCHER].radius);
  XMapRaised(g_wm.dpy, g_launcher.win);
  if (g_wm.xim) {
    g_launcher.xic = XCreateIC(g_wm.xim, XNInputStyle, XIMPreeditNothing | XIMStatusNothing,
                               XNClientWindow, g_launcher.win, XNFocusWindow, g_launcher.win, NULL);
  }
  if (g_launcher.xic) {
    XSetICFocus(g_launcher.xic);
  }
  g_launcher.open = 1;
  if (!grab_input()) {
    lwm_launcher_close();
    return;
  }
  draw();
}

void lwm_launcher_close(void) {
  if (!g_launcher.open) {
    return;
  }
  XUngrabKeyboard(g_wm.dpy, CurrentTime);
  XUngrabPointer(g_wm.dpy, CurrentTime);
  if (g_launcher.xic) {
    XDestroyIC(g_launcher.xic);
  }
  g_launcher.xic = NULL;
  XDestroyWindow(g_wm.dpy, g_launcher.win);
  g_launcher.win = None;
  g_launcher.open = 0;
  items_free();
  history_free();
  free(g_launcher.prompt);
  g_launcher.prompt = NULL;
}

void lwm_launcher_raise(void) {
  if (g_launcher.open) {
    XRaiseWindow(g_wm.dpy, g_launcher.win);
  }
}

int lwm_launcher_is_open(void) {
  return g_launcher.open;
}

void lwm_launcher_open_apps(void) {
  lwm_launcher_close();
  g_launcher.hold_mask = 0;
  g_launcher.at_pointer = 0;
  g_launcher.width = 0;
  load_apps();
  show(MODE_APPS, "Apps");
}

void lwm_launcher_open_run(void) {
  lwm_launcher_close();
  g_launcher.hold_mask = 0;
  g_launcher.at_pointer = 0;
  g_launcher.width = 0;
  load_path();
  show(MODE_RUN, "Run");
}

void lwm_launcher_open_menu(const char *prompt, lwm_launcher_item_t *items, int n, int at_pointer,
                            int width) {
  lwm_launcher_close();
  g_launcher.hold_mask = 0;
  g_launcher.at_pointer = at_pointer;
  g_launcher.width = width;
  g_launcher.items = items;
  g_launcher.nitems = n;
  show(MODE_MENU, prompt);
}

static void relayout(void) {
  lwm_rect_t old = g_launcher.r;
  lwm_monitor_t *m;

  compute_geometry();
  if (g_launcher.at_pointer) {
    m = lwm_monitor_at(old.x, old.y);
    g_launcher.r.x = CLAMP(old.x, m->work.x, m->work.x + m->work.w - g_launcher.r.w);
    g_launcher.r.y = CLAMP(old.y, m->work.y, m->work.y + m->work.h - g_launcher.r.h);
  }
  XMoveResizeWindow(g_wm.dpy, g_launcher.win, g_launcher.r.x, g_launcher.r.y, g_launcher.r.w,
                    g_launcher.r.h);
  lwm_shape_rounded(g_launcher.win, g_launcher.r.w, g_launcher.r.h,
                    g_wm.theme.rstyles[LWM_ST_LAUNCHER].radius);
  draw();
}

static void enter_submenu(lwm_launcher_item_t *it) {
  int n = 0;
  lwm_launcher_item_t *items;
  level_t *lv;

  if (g_launcher.depth >= MAX_DEPTH || !(items = lwm_script_menu_items(it->sub_ref, &n))) {
    return;
  }
  lv = &g_launcher.levels[g_launcher.depth++];
  lv->items = g_launcher.items;
  lv->nitems = g_launcher.nitems;
  lv->prompt = g_launcher.prompt;
  snprintf(lv->query, sizeof(lv->query), "%s", g_launcher.query);
  lv->sel = g_launcher.sel;
  lv->scroll = g_launcher.scroll;
  g_launcher.prompt = lwm_xstrdup(it->name);
  g_launcher.items = items;
  g_launcher.nitems = n;
  g_launcher.query[0] = '\0';
  refilter();
  relayout();
}

static int leave_submenu(void) {
  level_t *lv;
  if (g_launcher.depth == 0) {
    return 0;
  }
  free_items(g_launcher.items, g_launcher.nitems);
  free(g_launcher.prompt);
  lv = &g_launcher.levels[--g_launcher.depth];
  g_launcher.items = lv->items;
  g_launcher.nitems = lv->nitems;
  g_launcher.prompt = lv->prompt;
  snprintf(g_launcher.query, sizeof(g_launcher.query), "%s", lv->query);
  refilter();
  g_launcher.sel = lv->sel;
  g_launcher.scroll = lv->scroll;
  relayout();
  return 1;
}

void lwm_launcher_open_switcher(unsigned int hold_mask, int dir) {
  lwm_client_t *mru[256];
  lwm_launcher_item_t *items;
  int n, i;

  lwm_launcher_close();
  n = lwm_client_mru(mru, 256, 1);
  if (n == 0) {
    return;
  }
  items = lwm_xcalloc(n, sizeof(*items));
  for (i = 0; i < n; i++) {
    items[i].name = lwm_xstrdup(mru[i]->title[0] ? mru[i]->title : mru[i]->res_class);
    items[i].desc = mru[i]->iconified ? lwm_xstrdup("(iconified)") : NULL;
    items[i].search = lwm_xstrdup(mru[i]->res_class);
    items[i].client = mru[i]->win;
    items[i].ref = items[i].sub_ref = NOREF;
  }
  g_launcher.at_pointer = 0;
  g_launcher.width = 0;
  g_launcher.items = items;
  g_launcher.nitems = n;
  g_launcher.hold_mask = hold_mask;
  g_launcher.mode = MODE_SWITCH;
  show(MODE_SWITCH, "Windows");
  if (g_launcher.open && n > 1) {
    g_launcher.sel = dir > 0 ? 1 : n - 1;
    draw();
  }
  if (g_launcher.open && hold_mask) {
    Window dw;
    int di;
    unsigned int mask = 0;
    XQueryPointer(g_wm.dpy, g_wm.root, &dw, &dw, &di, &di, &di, &di, &mask);
    if (!(mask & hold_mask)) {
      XEvent ev;
      memset(&ev, 0, sizeof(ev));
      ev.type = KeyRelease;
      ev.xkey.window = g_launcher.win;
      lwm_launcher_handle_event(&ev);
    }
  }
}

static void run_raw(const char *cmd) {
  char id[PATH_MAX];
  if (!*cmd) {
    return;
  }
  snprintf(id, sizeof(id), "run:%s", cmd);
  if (g_launcher.mode == MODE_RUN) {
    history_bump(id);
  }
  lwm_spawn(cmd);
}

static void activate(int raw) {
  char q[sizeof(g_launcher.query)];
  lwm_launcher_item_t *it;
  int ref = NOREF;
  char *exec = NULL;

  snprintf(q, sizeof(q), "%s", g_launcher.query);
  if (raw || g_launcher.nmatch == 0 || (g_launcher.mode == MODE_RUN && strchr(q, ' '))) {
    if (g_launcher.mode < MODE_MENU) {
      lwm_launcher_close();
      run_raw(lwm_trim(q));
    }
    return;
  }
  it = &g_launcher.items[g_launcher.match[g_launcher.sel]];
  if (it->separator) {
    return;
  }
  if (it->sub_ref != NOREF) {
    enter_submenu(it);
    return;
  }
  if (it->client) {
    lwm_client_t *c = lwm_client_find(it->client);
    lwm_launcher_close();
    if (c) {
      if (!lwm_client_on_desktop(c)) {
        lwm_desktop_goto(c->desktop);
      }
      if (c->iconified) {
        lwm_client_deiconify(c);
      } else {
        lwm_client_raise(c);
        lwm_client_focus(c);
      }
    }
    return;
  }
  history_bump(it->id);
  if (it->ref != NOREF) {
    ref = it->ref;
    it->ref = NOREF;
  } else if (it->exec) {
    exec = lwm_xstrdup(it->exec);
  }
  lwm_launcher_close();
  if (ref != NOREF) {
    lwm_script_call(ref, NULL);
    lwm_script_unref(ref);
  } else if (exec) {
    lwm_spawn(exec);
    free(exec);
  }
}

static void move_sel(int delta) {
  int lines = visible_lines(), step = delta < 0 ? -1 : 1, s;
  if (g_launcher.nmatch == 0) {
    return;
  }
  if (g_launcher.mode == MODE_SWITCH && (delta == 1 || delta == -1)) {
    s = ((g_launcher.sel + delta) % g_launcher.nmatch + g_launcher.nmatch) % g_launcher.nmatch;
  } else {
    s = CLAMP(g_launcher.sel + delta, 0, g_launcher.nmatch - 1);
  }
  while (!selectable(s) && s + step >= 0 && s + step < g_launcher.nmatch) {
    s += step;
  }
  while (!selectable(s) && s - step >= 0 && s - step < g_launcher.nmatch) {
    s -= step;
  }
  g_launcher.sel = s;
  if (g_launcher.sel < g_launcher.scroll) {
    g_launcher.scroll = g_launcher.sel;
  } else if (g_launcher.sel >= g_launcher.scroll + lines) {
    g_launcher.scroll = g_launcher.sel - lines + 1;
  }
}

static void delete_char(void) {
  size_t n = strlen(g_launcher.query);
  while (n > 0 && ((unsigned char)g_launcher.query[n - 1] & 0xC0) == 0x80) {
    n--;
  }
  if (n > 0) {
    n--;
  }
  g_launcher.query[n] = '\0';
}

static void delete_word(void) {
  size_t n = strlen(g_launcher.query);
  while (n > 0 && g_launcher.query[n - 1] == ' ') {
    n--;
  }
  while (n > 0 && g_launcher.query[n - 1] != ' ') {
    n--;
  }
  g_launcher.query[n] = '\0';
}

static void on_key(XKeyEvent *e) {
  char buf[64];
  KeySym ks = NoSymbol;
  Status st = 0;
  int n;
  int ctrl = (e->state & ControlMask) != 0, shift = (e->state & ShiftMask) != 0;

  if (g_launcher.xic) {
    n = Xutf8LookupString(g_launcher.xic, e, buf, sizeof(buf) - 1, &ks, &st);
  } else {
    n = XLookupString(e, buf, sizeof(buf) - 1, &ks, NULL);
  }
  if (n < 0) {
    n = 0;
  }
  buf[n] = '\0';

  if (ctrl) {
    switch (ks) {
    case XK_g:
    case XK_bracketleft:
      lwm_launcher_close();
      return;
    case XK_n:
    case XK_j:
      move_sel(1);
      goto redraw;
    case XK_p:
    case XK_k:
      move_sel(-1);
      goto redraw;
    case XK_u:
      g_launcher.query[0] = '\0';
      refilter();
      goto redraw;
    case XK_w:
    case XK_BackSpace:
      delete_word();
      refilter();
      goto redraw;
    case XK_Return:
      activate(1);
      return;
    default:
      return;
    }
  }
  switch (ks) {
  case XK_Escape:
    if (!leave_submenu()) {
      lwm_launcher_close();
    }
    return;
  case XK_Left:
    if (g_launcher.depth > 0 && !g_launcher.query[0]) {
      leave_submenu();
      return;
    }
    break;
  case XK_Right:
    if (g_launcher.nmatch > 0 &&
        g_launcher.items[g_launcher.match[g_launcher.sel]].sub_ref != NOREF) {
      enter_submenu(&g_launcher.items[g_launcher.match[g_launcher.sel]]);
      return;
    }
    break;
  case XK_BackSpace:
    if (!g_launcher.query[0] && leave_submenu()) {
      return;
    }
    break;
  default:
    break;
  }
  switch (ks) {
  case XK_Return:
  case XK_KP_Enter:
    activate(shift);
    return;
  case XK_Up:
  case XK_ISO_Left_Tab:
    move_sel(-1);
    goto redraw;
  case XK_Down:
    move_sel(1);
    goto redraw;
  case XK_Tab:
    move_sel(shift ? -1 : 1);
    goto redraw;
  case XK_Page_Up:
    move_sel(-visible_lines());
    goto redraw;
  case XK_Page_Down:
    move_sel(visible_lines());
    goto redraw;
  case XK_Home:
    move_sel(-g_launcher.nmatch);
    goto redraw;
  case XK_End:
    move_sel(g_launcher.nmatch);
    goto redraw;
  case XK_BackSpace:
    delete_char();
    refilter();
    goto redraw;
  default:
    break;
  }
  if (n > 0 && !(e->state & Mod1Mask) && (unsigned char)buf[0] >= 0x20 && buf[0] != 0x7f &&
      strlen(g_launcher.query) + n < sizeof(g_launcher.query) - 1) {
    strcat(g_launcher.query, buf);
    refilter();
    goto redraw;
  }
  return;
redraw:
  draw();
}

static int item_at(int y) {
  int row;
  if (y < g_launcher.list_y) {
    return -1;
  }
  row = (y - g_launcher.list_y) / MAX(g_launcher.item_h, 1);
  if (row >= visible_lines() || g_launcher.scroll + row >= g_launcher.nmatch) {
    return -1;
  }
  return g_launcher.scroll + row;
}

int lwm_launcher_handle_event(XEvent *ev) {
  int idx;

  if (!g_launcher.open || ev->xany.window != g_launcher.win) {
    return 0;
  }
  switch (ev->type) {
  case Expose:
    if (ev->xexpose.count == 0) {
      draw();
    }
    break;
  case KeyPress:
    on_key(&ev->xkey);
    break;
  case KeyRelease:
    if (g_launcher.mode == MODE_SWITCH && g_launcher.hold_mask) {
      Window dw;
      int di;
      unsigned int mask = 0;
      XQueryPointer(g_wm.dpy, g_wm.root, &dw, &dw, &di, &di, &di, &di, &mask);
      if (!(mask & g_launcher.hold_mask)) {
        activate(0);
      }
    }
    break;
  case ButtonPress: {
    XButtonEvent *b = &ev->xbutton;
    if (b->x < 0 || b->y < 0 || b->x >= g_launcher.r.w || b->y >= g_launcher.r.h) {
      lwm_launcher_close();
      break;
    }
    if (b->button == Button4 || b->button == Button5) {
      int lines = visible_lines();
      g_launcher.scroll = CLAMP(g_launcher.scroll + (b->button == Button4 ? -1 : 1), 0,
                                MAX(g_launcher.nmatch - lines, 0));
      g_launcher.sel = CLAMP(g_launcher.sel, g_launcher.scroll, g_launcher.scroll + lines - 1);
      draw();
    } else if (b->button == Button3 || (b->button == Button1 && b->y < g_launcher.list_y)) {
      if (!leave_submenu() && b->button == Button3) {
        lwm_launcher_close();
      }
    } else if (b->button == Button1 && (idx = item_at(b->y)) >= 0 && selectable(idx)) {
      g_launcher.sel = idx;
      activate(0);
    }
    break;
  }
  case MotionNotify:
    if ((idx = item_at(ev->xmotion.y)) >= 0 && idx != g_launcher.sel && selectable(idx) &&
        ev->xmotion.x >= 0 && ev->xmotion.x < g_launcher.r.w) {
      g_launcher.sel = idx;
      draw();
    }
    break;
  default:
    break;
  }
  return 1;
}
