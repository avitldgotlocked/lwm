#include "icon.h"

#include <ctype.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <X11/Xatom.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <librsvg/rsvg.h>

#include "desktop.h"
#include "ewmh.h"
#include "util.h"
#include "script.h"

enum { DIR_FIXED, DIR_SCALABLE, DIR_THRESHOLD };

typedef struct {
  char *sub;
  int size, min, max, threshold, type;
} icon_dir_t;

typedef struct {
  char *name;
  char **bases;
  int nbases;
  icon_dir_t *dirs;
  int ndirs;
  char **inherits;
  int ninherits;
} icon_theme_t;

typedef struct {
  char *name;
  int size;
  cairo_surface_t *s;
} cache_entry_t;

static icon_theme_t *g_themes;
static int g_nthemes;
static char **g_chain;
static int g_nchain;
static char *g_theme_name;
static cache_entry_t *g_cache;
static int g_ncache;
static cache_entry_t *g_images;
static int g_nimages;

static char **base_dirs(int *n) {
  const char *home = getenv("HOME"), *dh = getenv("XDG_DATA_HOME"), *dd = getenv("XDG_DATA_DIRS");
  char **v = NULL, buf[PATH_MAX], *dirs, *d, *save = NULL;

  *n = 0;
#define ADD(s)                                                                                     \
  do {                                                                                             \
    v = lwm_xrealloc(v, (*n + 1) * sizeof(*v));                                                    \
    v[(*n)++] = lwm_xstrdup(s);                                                                    \
  } while (0)
  if (dh && *dh) {
    snprintf(buf, sizeof(buf), "%s/icons", dh);
  } else {
    snprintf(buf, sizeof(buf), "%s/.local/share/icons", home ? home : "");
  }
  ADD(buf);
  snprintf(buf, sizeof(buf), "%s/.icons", home ? home : "");
  ADD(buf);
  dirs = lwm_xstrdup(dd && *dd ? dd : "/usr/local/share:/usr/share");
  for (d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
    snprintf(buf, sizeof(buf), "%s/icons", d);
    ADD(buf);
  }
  free(dirs);
#undef ADD
  return v;
}

static void split_list(const char *s, char ***out, int *n) {
  char *copy = lwm_xstrdup(s), *tok, *save = NULL;
  for (tok = strtok_r(copy, ",", &save); tok; tok = strtok_r(NULL, ",", &save)) {
    tok = lwm_trim(tok);
    if (!*tok) {
      continue;
    }
    *out = lwm_xrealloc(*out, (*n + 1) * sizeof(**out));
    (*out)[(*n)++] = lwm_xstrdup(tok);
  }
  free(copy);
}

static void parse_index(icon_theme_t *t, const char *path) {
  FILE *fp = fopen(path, "r");
  char *line = NULL, section[PATH_MAX] = "";
  size_t cap = 0;
  ssize_t n;
  char **dirnames = NULL;
  int ndirnames = 0, i;

  if (!fp) {
    return;
  }
  typedef struct {
    char *name;
    int size, min, max, threshold, type, scale;
    int seen;
  } Sec;
  Sec *secs = NULL;
  int nsecs = 0;
  Sec *cur = NULL;

  while ((n = getline(&line, &cap, fp)) != -1) {
    char *eq, *key, *val;
    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
      line[--n] = '\0';
    }
    if (line[0] == '[') {
      char *end = strchr(line, ']');
      if (end) {
        *end = '\0';
      }
      snprintf(section, sizeof(section), "%s", line + 1);
      cur = NULL;
      if (strcmp(section, "Icon Theme") != 0) {
        secs = lwm_xrealloc(secs, (nsecs + 1) * sizeof(*secs));
        cur = &secs[nsecs++];
        memset(cur, 0, sizeof(*cur));
        cur->name = lwm_xstrdup(section);
        cur->threshold = 2;
        cur->type = DIR_THRESHOLD;
        cur->scale = 1;
      }
      continue;
    }
    if (!(eq = strchr(line, '='))) {
      continue;
    }
    *eq = '\0';
    key = lwm_trim(line);
    val = lwm_trim(eq + 1);
    if (!cur) {
      if (strcmp(key, "Directories") == 0) {
        split_list(val, &dirnames, &ndirnames);
      } else if (strcmp(key, "Inherits") == 0) {
        split_list(val, &t->inherits, &t->ninherits);
      }
      continue;
    }
    if (strcmp(key, "Size") == 0) {
      cur->size = atoi(val);
    } else if (strcmp(key, "MinSize") == 0) {
      cur->min = atoi(val);
    } else if (strcmp(key, "MaxSize") == 0) {
      cur->max = atoi(val);
    } else if (strcmp(key, "Threshold") == 0) {
      cur->threshold = atoi(val);
    } else if (strcmp(key, "Scale") == 0) {
      cur->scale = atoi(val);
    } else if (strcmp(key, "Type") == 0) {
      cur->type = strcmp(val, "Fixed") == 0      ? DIR_FIXED
                  : strcmp(val, "Scalable") == 0 ? DIR_SCALABLE
                                                 : DIR_THRESHOLD;
    }
  }
  free(line);
  fclose(fp);

  for (i = 0; i < ndirnames; i++) {
    int j;
    for (j = 0; j < nsecs; j++) {
      Sec *s = &secs[j];
      icon_dir_t *d;
      if (strcmp(s->name, dirnames[i]) != 0 || s->scale != 1 || s->size <= 0) {
        continue;
      }
      t->dirs = lwm_xrealloc(t->dirs, (t->ndirs + 1) * sizeof(*t->dirs));
      d = &t->dirs[t->ndirs++];
      d->sub = lwm_xstrdup(s->name);
      d->size = s->size;
      d->min = s->min ? s->min : s->size;
      d->max = s->max ? s->max : s->size;
      d->threshold = s->threshold;
      d->type = s->type;
      break;
    }
    free(dirnames[i]);
  }
  free(dirnames);
  for (i = 0; i < nsecs; i++) {
    free(secs[i].name);
  }
  free(secs);
}

static icon_theme_t *theme_get(const char *name) {
  char **bases, path[PATH_MAX];
  int nb, i;
  int have_index = 0;
  icon_theme_t *t;

  for (i = 0; i < g_nthemes; i++) {
    if (strcmp(g_themes[i].name, name) == 0) {
      return &g_themes[i];
    }
  }
  g_themes = lwm_xrealloc(g_themes, (g_nthemes + 1) * sizeof(*g_themes));
  t = &g_themes[g_nthemes++];
  memset(t, 0, sizeof(*t));
  t->name = lwm_xstrdup(name);

  bases = base_dirs(&nb);
  for (i = 0; i < nb; i++) {
    snprintf(path, sizeof(path), "%s/%s", bases[i], name);
    if (access(path, R_OK) != 0) {
      free(bases[i]);
      continue;
    }
    t->bases = lwm_xrealloc(t->bases, (t->nbases + 1) * sizeof(*t->bases));
    t->bases[t->nbases++] = lwm_xstrdup(path);
    snprintf(path, sizeof(path), "%s/%s/index.theme", bases[i], name);
    if (!have_index && access(path, R_OK) == 0) {
      parse_index(t, path);
      have_index = 1;
    }
    free(bases[i]);
  }
  free(bases);
  return t;
}

static void chain_add(const char *name, int depth) {
  icon_theme_t *t;
  int i, ti;

  for (i = 0; i < g_nchain; i++) {
    if (strcmp(g_chain[i], name) == 0) {
      return;
    }
  }
  t = theme_get(name);
  if (!t->nbases) {
    return;
  }
  ti = (int)(t - g_themes);
  g_chain = lwm_xrealloc(g_chain, (g_nchain + 1) * sizeof(*g_chain));
  g_chain[g_nchain++] = lwm_xstrdup(name);
  if (depth < 8) {
    for (i = 0; i < g_themes[ti].ninherits; i++) {
      chain_add(g_themes[ti].inherits[i], depth + 1);
    }
  }
}

static void cache_clear(void) {
  int i;
  for (i = 0; i < g_ncache; i++) {
    free(g_cache[i].name);
    if (g_cache[i].s) {
      cairo_surface_destroy(g_cache[i].s);
    }
  }
  free(g_cache);
  g_cache = NULL;
  g_ncache = 0;
}

void lwm_icon_cleanup(void) {
  int i, j;
  cache_clear();
  for (i = 0; i < g_nimages; i++) {
    free(g_images[i].name);
    if (g_images[i].s) {
      cairo_surface_destroy(g_images[i].s);
    }
  }
  free(g_images);
  g_images = NULL;
  g_nimages = 0;
  for (i = 0; i < g_nthemes; i++) {
    icon_theme_t *t = &g_themes[i];
    free(t->name);
    for (j = 0; j < t->nbases; j++) {
      free(t->bases[j]);
    }
    for (j = 0; j < t->ndirs; j++) {
      free(t->dirs[j].sub);
    }
    for (j = 0; j < t->ninherits; j++) {
      free(t->inherits[j]);
    }
    free(t->bases);
    free(t->dirs);
    free(t->inherits);
  }
  free(g_themes);
  g_themes = NULL;
  g_nthemes = 0;
  for (i = 0; i < g_nchain; i++) {
    free(g_chain[i]);
  }
  free(g_chain);
  g_chain = NULL;
  g_nchain = 0;
  free(g_theme_name);
  g_theme_name = NULL;
}

void lwm_icon_set_theme(const char *name) {
  lwm_icon_cleanup();
  g_theme_name = lwm_xstrdup(name && *name ? name : "hicolor");
  chain_add(g_theme_name, 0);
  chain_add("hicolor", 0);
  lwm_dbg("icon theme chain: %d theme(s) starting at %s", g_nchain, g_theme_name);
}

static int dir_matches(const icon_dir_t *d, int size) {
  switch (d->type) {
  case DIR_FIXED:
    return d->size == size;
  case DIR_SCALABLE:
    return size >= d->min && size <= d->max;
  default:
    return size >= d->size - d->threshold && size <= d->size + d->threshold;
  }
}

static int dir_distance(const icon_dir_t *d, int size) {
  int lo = d->size, hi = d->size;
  if (d->type == DIR_SCALABLE) {
    lo = d->min;
    hi = d->max;
  } else if (d->type == DIR_THRESHOLD) {
    lo = d->size - d->threshold;
    hi = d->size + d->threshold;
  }
  if (size < lo) {
    return lo - size;
  }
  if (size > hi) {
    return (size - hi) * 2;
  }
  return 0;
}

static const char *g_exts[] = {"png", "svg", "xpm"};

static int find_in_theme(icon_theme_t *t, const char *name, int size, char *out, size_t outsz) {
  int best = INT_MAX, i, b;
  size_t e;
  char path[PATH_MAX];

  for (i = 0; i < t->ndirs; i++) {
    int dist = dir_matches(&t->dirs[i], size) ? 0 : dir_distance(&t->dirs[i], size);
    if (dist >= best) {
      continue;
    }
    for (b = 0; b < t->nbases; b++) {
      for (e = 0; e < LENGTH(g_exts); e++) {
        snprintf(path, sizeof(path), "%s/%s/%s.%s", t->bases[b], t->dirs[i].sub, name, g_exts[e]);
        if (access(path, R_OK) == 0) {
          snprintf(out, outsz, "%s", path);
          best = dist;
          goto next_dir;
        }
      }
    }
  next_dir:
    if (best == 0) {
      return 1;
    }
  }
  return best != INT_MAX;
}

static int find_icon(const char *name, int size, char *out, size_t outsz) {
  static const char *pixmaps[] = {"/usr/share/pixmaps", "/usr/local/share/pixmaps"};
  size_t i, e;
  int c;

  if (name[0] == '/') {
    snprintf(out, outsz, "%s", name);
    return access(out, R_OK) == 0;
  }
  if (!g_theme_name) {
    lwm_icon_set_theme("hicolor");
  }
  for (c = 0; c < g_nchain; c++) {
    if (find_in_theme(theme_get(g_chain[c]), name, size, out, outsz)) {
      return 1;
    }
  }
  for (i = 0; i < LENGTH(pixmaps); i++) {
    for (e = 0; e < LENGTH(g_exts); e++) {
      snprintf(out, outsz, "%s/%s.%s", pixmaps[i], name, g_exts[e]);
      if (access(out, R_OK) == 0) {
        return 1;
      }
    }
  }
  return 0;
}

static cairo_surface_t *from_pixbuf(GdkPixbuf *pb) {
  int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb);
  int nc = gdk_pixbuf_get_n_channels(pb), stride = gdk_pixbuf_get_rowstride(pb);
  int alpha = gdk_pixbuf_get_has_alpha(pb);
  const guchar *px = gdk_pixbuf_read_pixels(pb);
  cairo_surface_t *s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
  unsigned char *dst = cairo_image_surface_get_data(s);
  int ds = cairo_image_surface_get_stride(s), x, y;

  cairo_surface_flush(s);
  for (y = 0; y < h; y++) {
    uint32_t *row = (uint32_t *)(dst + y * ds);
    for (x = 0; x < w; x++) {
      const guchar *p = px + y * stride + x * nc;
      unsigned a = alpha ? p[3] : 255;
      unsigned r = p[0] * a / 255, g = p[1] * a / 255, b = p[2] * a / 255;
      row[x] = (a << 24) | (r << 16) | (g << 8) | b;
    }
  }
  cairo_surface_mark_dirty(s);
  return s;
}

static cairo_surface_t *load_file(const char *path, int size) {
  size_t n = strlen(path);
  GError *err = NULL;

  if (n > 4 && strcasecmp(path + n - 4, ".svg") == 0) {
    RsvgHandle *h = rsvg_handle_new_from_file(path, &err);
    cairo_surface_t *s;
    cairo_t *cr;
    RsvgRectangle vp = {0, 0, size, size};
    if (!h) {
      if (err) {
        g_error_free(err);
      }
      return NULL;
    }
    s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cr = cairo_create(s);
    if (!rsvg_handle_render_document(h, cr, &vp, &err) && err) {
      g_error_free(err);
      err = NULL;
    }
    cairo_destroy(cr);
    g_object_unref(h);
    return s;
  } else {
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_size(path, size, size, &err);
    cairo_surface_t *s;
    if (!pb) {
      if (err) {
        g_error_free(err);
      }
      return NULL;
    }
    s = from_pixbuf(pb);
    g_object_unref(pb);
    return s;
  }
}

cairo_surface_t *lwm_icon_lookup(const char *name, int size) {
  char path[PATH_MAX];
  cairo_surface_t *s = NULL;
  int i;

  if (!name || !*name || size <= 0) {
    return NULL;
  }
  for (i = 0; i < g_ncache; i++) {
    if (g_cache[i].size == size && strcmp(g_cache[i].name, name) == 0) {
      return g_cache[i].s;
    }
  }
  if (find_icon(name, size, path, sizeof(path))) {
    s = load_file(path, size);
  }
  g_cache = lwm_xrealloc(g_cache, (g_ncache + 1) * sizeof(*g_cache));
  g_cache[g_ncache++] = (cache_entry_t){lwm_xstrdup(name), size, s};
  return s;
}

static cairo_surface_t *netwm_icon(Window w, int size) {
  Atom type;
  int fmt;
  unsigned long n = 0, after, i, best = 0, bw = 0, bh = 0;
  unsigned long *data = NULL;
  cairo_surface_t *s;
  unsigned char *dst;
  int ds;
  unsigned long x, y;

  if (XGetWindowProperty(g_wm.dpy, w, g_atoms[LWM_NET_WM_ICON], 0, LONG_MAX / 4, False, XA_CARDINAL,
                         &type, &fmt, &n, &after, (unsigned char **)&data) != Success ||
      !data) {
    return NULL;
  }
  for (i = 0; i + 2 < n;) {
    unsigned long iw = data[i], ih = data[i + 1];
    if (iw == 0 || ih == 0 || iw * ih > n - i - 2) {
      break;
    }
    int better = !bw ||
                 (bw < (unsigned long)size ? iw > bw : (iw >= (unsigned long)size && iw < bw));
    if (better) {
      best = i;
      bw = iw;
      bh = ih;
    }
    i += 2 + iw * ih;
  }
  if (!bw) {
    XFree(data);
    return NULL;
  }
  s = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, (int)bw, (int)bh);
  dst = cairo_image_surface_get_data(s);
  ds = cairo_image_surface_get_stride(s);
  cairo_surface_flush(s);
  for (y = 0; y < bh; y++) {
    uint32_t *row = (uint32_t *)(dst + y * ds);
    for (x = 0; x < bw; x++) {
      uint32_t p = (uint32_t)data[best + 2 + y * bw + x];
      unsigned a = p >> 24;
      unsigned r = ((p >> 16) & 0xff) * a / 255, g = ((p >> 8) & 0xff) * a / 255;
      unsigned b = (p & 0xff) * a / 255;
      row[x] = (a << 24) | (r << 16) | (g << 8) | b;
    }
  }
  cairo_surface_mark_dirty(s);
  XFree(data);
  return s;
}

static cairo_surface_t *lookup_lower(const char *name, int size) {
  char buf[128];
  size_t i;
  if (!name || !*name) {
    return NULL;
  }
  for (i = 0; name[i] && i < sizeof(buf) - 1; i++) {
    buf[i] = (char)tolower((unsigned char)name[i]);
  }
  buf[i] = '\0';
  return lwm_icon_lookup(buf, size);
}

cairo_surface_t *lwm_client_icon(lwm_client_t *c, int size) {
  cairo_surface_t *s;
  lwm_desktop_entry_t *e;

  if (c->icon_tried && c->icon_size == size) {
    return c->icon;
  }
  lwm_client_icon_invalidate(c);
  c->icon_tried = 1;
  c->icon_size = size;
  if ((c->icon = netwm_icon(c->win, size))) {
    return c->icon;
  }
  e = lwm_desktop_for_class(c->res_class, c->res_name);
  s = e && e->icon ? lwm_icon_lookup(e->icon, size) : NULL;
  if (!s) {
    s = lookup_lower(c->res_class, size);
  }
  if (!s) {
    s = lookup_lower(c->res_name, size);
  }
  if (s) {
    c->icon = cairo_surface_reference(s);
  }
  return c->icon;
}

void lwm_client_icon_invalidate(lwm_client_t *c) {
  if (c->icon) {
    cairo_surface_destroy(c->icon);
  }
  c->icon = NULL;
  c->icon_tried = 0;
}

int lwm_resolve_path(const char *name, char *out, size_t size) {
  const char *home = getenv("HOME");
  if (name[0] == '/') {
    snprintf(out, size, "%s", name);
  } else if (name[0] == '~' && name[1] == '/' && home) {
    snprintf(out, size, "%s%s", home, name + 1);
  } else {
    snprintf(out, size, "%s/%s", lwm_script_config_dir(), name);
    if (access(out, R_OK) != 0) {
      snprintf(out, size, "%s/%s", LWM_DATADIR, name);
    }
  }
  return access(out, R_OK) == 0;
}

cairo_surface_t *lwm_image_get(const char *name) {
  char path[PATH_MAX];
  cairo_surface_t *s = NULL;
  GError *err = NULL;
  int i;

  for (i = 0; i < g_nimages; i++) {
    if (strcmp(g_images[i].name, name) == 0) {
      return g_images[i].s;
    }
  }
  if (lwm_resolve_path(name, path, sizeof(path))) {
    size_t n = strlen(path);
    if (n > 4 && strcasecmp(path + n - 4, ".svg") == 0) {
      RsvgHandle *h = rsvg_handle_new_from_file(path, &err);
      double w = 512, hh = 512;
      if (h) {
        rsvg_handle_get_intrinsic_size_in_pixels(h, &w, &hh);
        s = load_file(path, (int)MAX(MAX(w, hh), 16));
        g_object_unref(h);
      }
    } else {
      GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, &err);
      if (pb) {
        s = from_pixbuf(pb);
        g_object_unref(pb);
      }
    }
    if (err) {
      g_error_free(err);
    }
  }
  if (!s) {
    lwm_warn("cannot load image '%s'", name);
  }
  g_images = lwm_xrealloc(g_images, (g_nimages + 1) * sizeof(*g_images));
  g_images[g_nimages++] = (cache_entry_t){lwm_xstrdup(name), 0, s};
  return s;
}
