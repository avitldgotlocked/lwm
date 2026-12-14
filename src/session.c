#include "session.h"

#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <X11/Xatom.h>

#include "ewmh.h"
#include "util.h"

static lwm_session_entry_t *g_entries;
static int g_nentries;
static int g_dirty;

static void make_key(lwm_client_t *c, char *buf, size_t n) {
  char role[128] = "";
  lwm_get_text_prop(c->win, XInternAtom(g_wm.dpy, "WM_WINDOW_ROLE", False), role, sizeof(role));
  snprintf(buf, n, "%s/%s/%s", c->res_class, c->res_name, role);
  for (char *p = buf; *p; p++) {
    if (*p == '\t' || *p == '\n') {
      *p = ' ';
    }
  }
}

static lwm_session_entry_t *find(const char *key) {
  int i;
  for (i = 0; i < g_nentries; i++) {
    if (strcmp(g_entries[i].key, key) == 0) {
      return &g_entries[i];
    }
  }
  return NULL;
}

void lwm_session_cleanup(void) {
  int i;
  for (i = 0; i < g_nentries; i++) {
    free(g_entries[i].key);
  }
  free(g_entries);
  g_entries = NULL;
  g_nentries = 0;
}

void lwm_session_load(void) {
  char path[PATH_MAX], *data, *line, *save = NULL;

  lwm_session_cleanup();
  lwm_state_path(path, sizeof(path), "session");
  if (!(data = lwm_read_file(path))) {
    return;
  }
  for (line = strtok_r(data, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
    lwm_session_entry_t e = {0};
    char key[512];
    int st, mx;
    if (sscanf(line, "%511[^\t]\t%d\t%d\t%d\t%d\t%d\t%d\t%d", key, &e.x, &e.y, &e.w, &e.h,
               &e.desktop, &st, &mx) != 8 ||
        e.w <= 0 || e.h <= 0) {
      continue;
    }
    e.key = lwm_xstrdup(key);
    e.sticky = st != 0;
    e.maximized = mx != 0;
    g_entries = lwm_xrealloc(g_entries, (g_nentries + 1) * sizeof(*g_entries));
    g_entries[g_nentries++] = e;
  }
  free(data);
}

void lwm_session_save(void) {
  char path[PATH_MAX], *buf;
  size_t cap = 4096, len = 0;
  int i;

  if (!g_dirty) {
    return;
  }
  buf = lwm_xmalloc(cap);
  buf[0] = '\0';
  for (i = 0; i < g_nentries; i++) {
    lwm_session_entry_t *e = &g_entries[i];
    char line[700];
    int n = snprintf(line, sizeof(line), "%s\t%d\t%d\t%d\t%d\t%d\t%d\t%d\n", e->key, e->x, e->y,
                     e->w, e->h, e->desktop, e->sticky, e->maximized);
    while (len + n + 1 > cap) {
      buf = lwm_xrealloc(buf, cap *= 2);
    }
    memcpy(buf + len, line, n + 1);
    len += n;
  }
  lwm_state_path(path, sizeof(path), "session");
  if (!lwm_write_file(path, buf)) {
    lwm_warn("cannot write %s", path);
  }
  free(buf);
  g_dirty = 0;
}

void lwm_session_record(lwm_client_t *c) {
  char key[512];
  lwm_session_entry_t *e;
  lwm_rect_t g;

  if (!g_wm.cfg.remember || c->transient_for || !c->res_class[0] || c->fullscreen) {
    return;
  }
  make_key(c, key, sizeof(key));
  if (!(e = find(key))) {
    g_entries = lwm_xrealloc(g_entries, (g_nentries + 1) * sizeof(*g_entries));
    e = &g_entries[g_nentries++];
    memset(e, 0, sizeof(*e));
    e->key = lwm_xstrdup(key);
  }
  g = (c->maximized || c->tiled) ? c->saved : (lwm_rect_t){c->x, c->y, c->w, c->h};
  e->x = g.x;
  e->y = g.y;
  e->w = g.w;
  e->h = g.h;
  e->desktop = c->desktop;
  e->sticky = c->sticky;
  e->maximized = c->maximized;
  g_dirty = 1;
}

const lwm_session_entry_t *lwm_session_lookup(lwm_client_t *c) {
  char key[512];
  if (!g_wm.cfg.remember || c->transient_for || !c->res_class[0]) {
    return NULL;
  }
  make_key(c, key, sizeof(key));
  return find(key);
}
