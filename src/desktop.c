#include "desktop.h"

#include <ctype.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "lwm.h"
#include "util.h"

typedef struct {
  lwm_desktop_entry_t e;
  int removed;
} slot_t;

static slot_t *g_slots;
static int g_nslots;
static int g_scanned;
static lwm_desktop_entry_t **g_visible;
static int g_nvisible;

static char g_lang_full[32], g_lang_short[32];

static void init_locale(void) {
  const char *l = getenv("LC_ALL");
  char *p;

  if (!l || !*l) {
    l = getenv("LC_MESSAGES");
  }
  if (!l || !*l) {
    l = getenv("LANG");
  }
  if (!l || !*l || strcmp(l, "C") == 0 || strcmp(l, "POSIX") == 0) {
    g_lang_full[0] = g_lang_short[0] = '\0';
    return;
  }
  snprintf(g_lang_full, sizeof(g_lang_full), "%s", l);
  if ((p = strpbrk(g_lang_full, ".@"))) {
    *p = '\0';
  }
  snprintf(g_lang_short, sizeof(g_lang_short), "%s", g_lang_full);
  if ((p = strchr(g_lang_short, '_'))) {
    *p = '\0';
  }
}

static void entry_free(lwm_desktop_entry_t *e) {
  free(e->id);
  free(e->name);
  free(e->generic);
  free(e->comment);
  free(e->exec);
  free(e->icon);
  free(e->keywords);
  free(e->categories);
  free(e->wmclass);
  memset(e, 0, sizeof(*e));
}

void lwm_desktop_free(void) {
  int i;
  for (i = 0; i < g_nslots; i++) {
    entry_free(&g_slots[i].e);
  }
  free(g_slots);
  free(g_visible);
  g_slots = NULL;
  g_visible = NULL;
  g_nslots = g_nvisible = 0;
  g_scanned = 0;
}

static char *unescape(char *s) {
  char *r = s, *w = s;
  while (*r) {
    if (*r == '\\' && r[1]) {
      r++;
      switch (*r) {
      case 's':
        *w++ = ' ';
        break;
      case 'n':
        *w++ = '\n';
        break;
      case 't':
        *w++ = '\t';
        break;
      case 'r':
        *w++ = '\r';
        break;
      default:
        *w++ = *r;
        break;
      }
      r++;
    } else {
      *w++ = *r++;
    }
  }
  *w = '\0';
  return s;
}

static void set_localized(char **dst, int *prio, const char *locale, const char *value) {
  int p;
  if (!locale) {
    p = 1;
  } else if (*g_lang_full && strcmp(locale, g_lang_full) == 0) {
    p = 3;
  } else if (*g_lang_short && strcmp(locale, g_lang_short) == 0) {
    p = 2;
  } else {
    return;
  }
  if (p < *prio) {
    return;
  }
  *prio = p;
  free(*dst);
  *dst = lwm_xstrdup(value);
}

static int in_path(const char *prog) {
  const char *path = getenv("PATH");
  char buf[PATH_MAX], *dirs, *d, *save = NULL;
  int found = 0;

  if (strchr(prog, '/')) {
    return access(prog, X_OK) == 0;
  }
  if (!path) {
    return 0;
  }
  dirs = lwm_xstrdup(path);
  for (d = strtok_r(dirs, ":", &save); d && !found; d = strtok_r(NULL, ":", &save)) {
    snprintf(buf, sizeof(buf), "%s/%s", d, prog);
    found = access(buf, X_OK) == 0;
  }
  free(dirs);
  return found;
}

static int parse_file(const char *path, lwm_desktop_entry_t *e, int *removed) {
  FILE *fp = fopen(path, "r");
  char *line = NULL, *tryexec = NULL;
  size_t cap = 0;
  ssize_t n;
  int in_group = 0, ok = 1, app = 0;
  int pname = 0, pgeneric = 0, pcomment = 0, pkeywords = 0;

  *removed = 0;
  if (!fp) {
    return 0;
  }
  while ((n = getline(&line, &cap, fp)) != -1) {
    char *key, *val, *eq, *loc = NULL, *br;

    while (n > 0 && (line[n - 1] == '\n' || line[n - 1] == '\r')) {
      line[--n] = '\0';
    }
    if (line[0] == '[') {
      in_group = strcmp(line, "[Desktop Entry]") == 0;
      continue;
    }
    if (!in_group || line[0] == '#' || !(eq = strchr(line, '='))) {
      continue;
    }
    *eq = '\0';
    key = lwm_trim(line);
    val = unescape(lwm_trim(eq + 1));
    if ((br = strchr(key, '[')) && br[strlen(br) - 1] == ']') {
      *br = '\0';
      loc = br + 1;
      loc[strlen(loc) - 1] = '\0';
    }

    if (strcmp(key, "Type") == 0) {
      app = strcmp(val, "Application") == 0;
    } else if (strcmp(key, "Name") == 0) {
      set_localized(&e->name, &pname, loc, val);
    } else if (strcmp(key, "GenericName") == 0) {
      set_localized(&e->generic, &pgeneric, loc, val);
    } else if (strcmp(key, "Comment") == 0) {
      set_localized(&e->comment, &pcomment, loc, val);
    } else if (strcmp(key, "Keywords") == 0) {
      set_localized(&e->keywords, &pkeywords, loc, val);
    } else if (loc) {
      continue;
    } else if (strcmp(key, "Exec") == 0) {
      e->exec = (free(e->exec), lwm_xstrdup(val));
    } else if (strcmp(key, "Icon") == 0) {
      e->icon = (free(e->icon), lwm_xstrdup(val));
    } else if (strcmp(key, "Categories") == 0) {
      e->categories = (free(e->categories), lwm_xstrdup(val));
    } else if (strcmp(key, "StartupWMClass") == 0) {
      e->wmclass = (free(e->wmclass), lwm_xstrdup(val));
    } else if (strcmp(key, "TryExec") == 0) {
      tryexec = (free(tryexec), lwm_xstrdup(val));
    } else if (strcmp(key, "Terminal") == 0) {
      e->terminal = strcmp(val, "true") == 0;
    } else if (strcmp(key, "NoDisplay") == 0) {
      e->nodisplay = strcmp(val, "true") == 0;
    } else if (strcmp(key, "Hidden") == 0 && strcmp(val, "true") == 0) {
      *removed = 1;
    }
  }
  free(line);
  fclose(fp);

  if (!app || !e->name || !e->exec) {
    ok = 0;
  }
  if (ok && tryexec && !in_path(tryexec)) {
    ok = 0;
  }
  free(tryexec);
  return ok || *removed;
}

static slot_t *slot_find(const char *id) {
  int i;
  for (i = 0; i < g_nslots; i++) {
    if (strcmp(g_slots[i].e.id, id) == 0) {
      return &g_slots[i];
    }
  }
  return NULL;
}

static void scan_dir(const char *base, const char *prefix, int depth) {
  DIR *d = opendir(base);
  struct dirent *de;
  char path[PATH_MAX], id[PATH_MAX];

  if (!d) {
    return;
  }
  while ((de = readdir(d))) {
    struct stat st;
    size_t len = strlen(de->d_name);

    if (de->d_name[0] == '.') {
      continue;
    }
    if (snprintf(path, sizeof(path), "%s/%s", base, de->d_name) >= (int)sizeof(path) ||
        snprintf(id, sizeof(id), "%s%s", prefix, de->d_name) >= (int)sizeof(id) - 1) {
      continue;
    }
    if (stat(path, &st) != 0) {
      continue;
    }
    if (S_ISDIR(st.st_mode)) {
      if (depth < 4) {
        strcat(id, "-");
        scan_dir(path, id, depth + 1);
      }
      continue;
    }
    if (len < 9 || strcmp(de->d_name + len - 8, ".desktop") != 0 || slot_find(id)) {
      continue;
    }

    lwm_desktop_entry_t e = {0};
    int removed;
    if (!parse_file(path, &e, &removed)) {
      entry_free(&e);
      continue;
    }
    e.id = lwm_xstrdup(id);
    g_slots = lwm_xrealloc(g_slots, (g_nslots + 1) * sizeof(*g_slots));
    g_slots[g_nslots].e = e;
    g_slots[g_nslots].removed = removed;
    g_nslots++;
  }
  closedir(d);
}

static int cmp_name(const void *a, const void *b) {
  const lwm_desktop_entry_t *x = *(lwm_desktop_entry_t *const *)a,
                            *y = *(lwm_desktop_entry_t *const *)b;
  return strcasecmp(x->name, y->name);
}

void lwm_desktop_scan(void) {
  const char *home = getenv("HOME"), *dh = getenv("XDG_DATA_HOME"), *dd = getenv("XDG_DATA_DIRS");
  char path[PATH_MAX], *dirs, *d, *save = NULL;
  int i;

  lwm_desktop_free();
  init_locale();
  if (dh && *dh) {
    snprintf(path, sizeof(path), "%s/applications", dh);
  } else {
    snprintf(path, sizeof(path), "%s/.local/share/applications", home ? home : "");
  }
  scan_dir(path, "", 0);

  dirs = lwm_xstrdup(dd && *dd ? dd : "/usr/local/share:/usr/share");
  for (d = strtok_r(dirs, ":", &save); d; d = strtok_r(NULL, ":", &save)) {
    snprintf(path, sizeof(path), "%s/applications", d);
    scan_dir(path, "", 0);
  }
  free(dirs);

  g_visible = lwm_xcalloc(MAX(g_nslots, 1), sizeof(*g_visible));
  for (i = 0; i < g_nslots; i++) {
    if (!g_slots[i].removed) {
      g_visible[g_nvisible++] = &g_slots[i].e;
    }
  }
  qsort(g_visible, g_nvisible, sizeof(*g_visible), cmp_name);
  g_scanned = 1;
  lwm_dbg("%d desktop entries", g_nvisible);
}

static void ensure_scanned(void) {
  if (!g_scanned) {
    lwm_desktop_scan();
  }
}

int lwm_desktop_count(void) {
  ensure_scanned();
  return g_nvisible;
}

lwm_desktop_entry_t *lwm_desktop_get(int i) {
  ensure_scanned();
  return i >= 0 && i < g_nvisible ? g_visible[i] : NULL;
}

lwm_desktop_entry_t *lwm_desktop_find(const char *id) {
  char want[PATH_MAX];
  int i;

  ensure_scanned();
  if (snprintf(want, sizeof(want), "%s%s", id,
               strlen(id) > 8 && strcmp(id + strlen(id) - 8, ".desktop") == 0 ? "" : ".desktop") >=
      (int)sizeof(want)) {
    return NULL;
  }
  for (i = 0; i < g_nvisible; i++) {
    if (strcasecmp(g_visible[i]->id, want) == 0) {
      return g_visible[i];
    }
  }
  return NULL;
}

static int id_matches(const char *id, const char *name) {
  char base[PATH_MAX], *dot;
  if (!name || !*name) {
    return 0;
  }
  snprintf(base, sizeof(base), "%s", id);
  if ((dot = strstr(base, ".desktop"))) {
    *dot = '\0';
  }
  if (strcasecmp(base, name) == 0) {
    return 1;
  }
  return (dot = strrchr(base, '.')) && strcasecmp(dot + 1, name) == 0;
}

lwm_desktop_entry_t *lwm_desktop_for_class(const char *res_class, const char *res_name) {
  int i;

  ensure_scanned();
  for (i = 0; i < g_nvisible; i++) {
    const char *wc = g_visible[i]->wmclass;
    if (wc && ((res_class && strcasecmp(wc, res_class) == 0) ||
               (res_name && strcasecmp(wc, res_name) == 0))) {
      return g_visible[i];
    }
  }
  for (i = 0; i < g_nvisible; i++) {
    if (id_matches(g_visible[i]->id, res_class) || id_matches(g_visible[i]->id, res_name)) {
      return g_visible[i];
    }
  }
  return NULL;
}

char *lwm_desktop_command(const lwm_desktop_entry_t *e) {
  size_t cap = strlen(e->exec) + 1, len = 0;
  char *cmd = lwm_xmalloc(cap), *out;
  const char *p;

  for (p = e->exec; *p; p++) {
    if (*p == '%' && p[1]) {
      if (p[1] == '%') {
        cmd[len++] = '%';
      }
      p++;
      continue;
    }
    cmd[len++] = *p;
  }
  while (len > 0 && isspace((unsigned char)cmd[len - 1])) {
    len--;
  }
  cmd[len] = '\0';
  if (!e->terminal) {
    return cmd;
  }
  out = lwm_xmalloc(strlen(cmd) + 64 + (g_wm.cfg.terminal ? strlen(g_wm.cfg.terminal) : 5));
  sprintf(out, "%s -e %s", g_wm.cfg.terminal ? g_wm.cfg.terminal : "xterm", cmd);
  free(cmd);
  return out;
}
