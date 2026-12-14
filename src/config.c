#include "config.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "util.h"

static const struct {
  const char *name;
  lwm_action_type_t type;
  int needs_arg;
} k_actions[] = {
    {"exec", LWM_ACT_EXEC, 1},
    {"spawn", LWM_ACT_EXEC, 1},
    {"close", LWM_ACT_CLOSE, 0},
    {"kill", LWM_ACT_KILL, 0},
    {"maximize", LWM_ACT_MAXIMIZE, 0},
    {"fullscreen", LWM_ACT_FULLSCREEN, 0},
    {"iconify", LWM_ACT_ICONIFY, 0},
    {"minimize", LWM_ACT_ICONIFY, 0},
    {"shade", LWM_ACT_SHADE, 0},
    {"move", LWM_ACT_MOVE, 0},
    {"resize", LWM_ACT_RESIZE, 0},
    {"raise", LWM_ACT_RAISE, 0},
    {"lower", LWM_ACT_LOWER, 0},
    {"raiselower", LWM_ACT_RAISELOWER, 0},
    {"focus_next", LWM_ACT_FOCUSNEXT, 0},
    {"focusnext", LWM_ACT_FOCUSNEXT, 0},
    {"focus_prev", LWM_ACT_FOCUSPREV, 0},
    {"focusprev", LWM_ACT_FOCUSPREV, 0},
    {"center", LWM_ACT_CENTER, 0},
    {"reload", LWM_ACT_RELOAD, 0},
    {"restart", LWM_ACT_RESTART, 0},
    {"quit", LWM_ACT_QUIT, 0},
    {"launcher", LWM_ACT_LAUNCHER, 0},
    {"run", LWM_ACT_RUN, 0},
    {"desktop_next", LWM_ACT_DESKTOP_NEXT, 0},
    {"desktop_prev", LWM_ACT_DESKTOP_PREV, 0},
    {"goto_desktop", LWM_ACT_GOTO_DESKTOP, 1},
    {"send_to_desktop", LWM_ACT_SEND_TO_DESKTOP, 1},
    {"stick", LWM_ACT_STICK, 0},
    {"switcher", LWM_ACT_SWITCHER, 0},
    {"switcher_prev", LWM_ACT_SWITCHER_PREV, 0},
    {"focus", LWM_ACT_FOCUS_DIR, 1},
    {"move_dir", LWM_ACT_MOVE_DIR, 1},
    {"resize_dir", LWM_ACT_RESIZE_DIR, 1},
    {"toggle_floating", LWM_ACT_TOGGLE_FLOATING, 0},
    {"toggle_tiling", LWM_ACT_TOGGLE_TILING, 0},
    {"layout", LWM_ACT_LAYOUT, 1},
    {"layout_next", LWM_ACT_LAYOUT_NEXT, 0},
    {"zoom", LWM_ACT_ZOOM, 0},
    {"gaps", LWM_ACT_GAPS, 1},
    {"master_count", LWM_ACT_MASTER_COUNT, 1},
    {"toggle_titlebar", LWM_ACT_TOGGLE_TITLEBAR, 0},
    {"toggle_bar", LWM_ACT_TOGGLE_BAR, 0},
    {"tile", LWM_ACT_TILE_HALF, 1},
    {"none", LWM_ACT_NONE, 0},
    {"nop", LWM_ACT_NONE, 0},
};

static const struct {
  const char *name;
  unsigned int mask;
} k_modnames[] = {
    {"None", 0},           {"Shift", ShiftMask},
    {"Lock", LockMask},    {"Control", ControlMask},
    {"Ctrl", ControlMask}, {"Mod1", Mod1Mask},
    {"Alt", Mod1Mask},     {"Mod2", Mod2Mask},
    {"Mod3", Mod3Mask},    {"Mod4", Mod4Mask},
    {"Super", Mod4Mask},   {"Mod5", Mod5Mask},
    {"Any", AnyModifier},  {"Mod", LWM_MODKEY_PLACEHOLDER},
};

static const struct {
  const char *name;
  int ctx;
} k_contexts[] = {
    {"root", LWM_CTX_ROOT},
    {"title", LWM_CTX_TITLE},
    {"frame", LWM_CTX_FRAME},
    {"border", LWM_CTX_FRAME},
    {"window", LWM_CTX_WINDOW},
    {"any", LWM_CTX_ANY},
    {"titledouble", LWM_CTX_TITLEDOUBLE},
    {"title_double", LWM_CTX_TITLEDOUBLE},
};

void lwm_config_defaults(lwm_config_t *cfg) {
  cfg->modkey = Mod4Mask;
  cfg->click_raises = 1;
  cfg->focus_follows_mouse = 0;
  cfg->snap_distance = 10;
  cfg->double_click_ms = 300;
  cfg->placement = LWM_PLACE_POINTER;
  cfg->desktop_icons = 0;
  cfg->edge_tiling = 1;
  cfg->remember = 1;
  cfg->titlebars = 1;
  cfg->layout = LWM_LAYOUT_FLOATING;
  cfg->tile_layout = LWM_LAYOUT_TILE;
  cfg->gap_inner = 8;
  cfg->gap_outer = 8;
  cfg->smart_gaps = 0;
  cfg->master_ratio = 0.55;
  cfg->master_count = 1;
  cfg->move_step = 20;
  cfg->resize_step = 20;
  cfg->notifications = 1;
  cfg->notify_corner = LWM_DIR_N | LWM_DIR_E;
  cfg->notify_timeout = 6000;
  cfg->icon_box = LWM_DIR_S;
  lwm_config_set_desktops(cfg, NULL, 4);
}

void lwm_config_set_desktops(lwm_config_t *cfg, const char **names, int n) {
  int i;
  for (i = 0; i < cfg->ndesktops; i++) {
    free(cfg->desktop_names[i]);
  }
  free(cfg->desktop_names);
  n = CLAMP(n, 1, 32);
  cfg->desktop_names = lwm_xcalloc(n, sizeof(char *));
  for (i = 0; i < n; i++) {
    char buf[16];
    snprintf(buf, sizeof(buf), "%d", i + 1);
    cfg->desktop_names[i] = lwm_xstrdup(names && names[i] ? names[i] : buf);
  }
  cfg->ndesktops = n;
}

void lwm_config_free(lwm_config_t *cfg) {
  int i;
  for (i = 0; i < cfg->nkeys; i++) {
    free(cfg->keys[i].act.arg);
  }
  for (i = 0; i < cfg->nmouse; i++) {
    free(cfg->mouse[i].act.arg);
    if (cfg->mouse[i].gest) {
      int g;
      for (g = 0; g < LWM_GESTURE_LAST; g++) {
        free(cfg->mouse[i].gest[g].arg);
      }
      free(cfg->mouse[i].gest);
    }
  }
  free(cfg->keys);
  free(cfg->mouse);
  free(cfg->path);
  free(cfg->icon_theme);
  free(cfg->cursor_theme);
  free(cfg->terminal);
  for (i = 0; i < cfg->ndesktops; i++) {
    free(cfg->desktop_names[i]);
  }
  free(cfg->desktop_names);
  memset(cfg, 0, sizeof(*cfg));
}

static int lookup_mod(const char *tok, unsigned int *mask) {
  size_t i;
  for (i = 0; i < LENGTH(k_modnames); i++) {
    if (lwm_strieq(tok, k_modnames[i].name)) {
      *mask = k_modnames[i].mask;
      return 1;
    }
  }
  return 0;
}

int lwm_parse_mods(const char *s, unsigned int *out) {
  char buf[128], *tok, *save = NULL;
  unsigned int m;

  *out = 0;
  snprintf(buf, sizeof(buf), "%s", s);
  for (tok = strtok_r(buf, "+", &save); tok; tok = strtok_r(NULL, "+", &save)) {
    if (!lookup_mod(lwm_trim(tok), &m)) {
      return 0;
    }
    if (m == AnyModifier) {
      *out = AnyModifier;
      return 1;
    }
    *out |= m;
  }
  return 1;
}

static int split_combo(const char *s, unsigned int *mod, char *last, size_t lastsz) {
  char buf[128], *plus;

  snprintf(buf, sizeof(buf), "%s", s);
  plus = strrchr(buf, '+');
  if (plus && plus[1] == '\0' && plus > buf && plus[-1] == '+') {
    snprintf(last, lastsz, "plus");
    plus[-1] = '\0';
    return lwm_parse_mods(buf, mod);
  }
  if (!plus) {
    *mod = 0;
    snprintf(last, lastsz, "%s", lwm_trim(buf));
    return *last != '\0';
  }
  *plus = '\0';
  snprintf(last, lastsz, "%s", lwm_trim(plus + 1));
  return *last != '\0' && lwm_parse_mods(buf, mod);
}

int lwm_parse_key_combo(const char *s, unsigned int *mod, KeySym *sym) {
  char key[64];

  if (!split_combo(s, mod, key, sizeof(key))) {
    return 0;
  }
  *sym = XStringToKeysym(key);
  if (*sym == NoSymbol && strlen(key) == 1) {
    *sym = XStringToKeysym((char[]){(char)tolower((unsigned char)key[0]), 0});
  }
  return *sym != NoSymbol;
}

int lwm_parse_button_combo(const char *s, unsigned int *mod, unsigned int *button) {
  char b[32];
  int n;

  if (!split_combo(s, mod, b, sizeof(b))) {
    return 0;
  }
  if (lwm_strieq(b, "Any")) {
    *button = 0;
    return 1;
  }
  if (!lwm_parse_int(b, &n) || n < 1 || n > 9) {
    return 0;
  }
  *button = (unsigned int)n;
  return 1;
}

int lwm_parse_context(const char *s, int *ctx) {
  char buf[128], *tok, *save = NULL;
  size_t i;

  *ctx = 0;
  snprintf(buf, sizeof(buf), "%s", s);
  for (tok = strtok_r(buf, "+|,", &save); tok; tok = strtok_r(NULL, "+|,", &save)) {
    tok = lwm_trim(tok);
    for (i = 0; i < LENGTH(k_contexts); i++) {
      if (lwm_strieq(tok, k_contexts[i].name)) {
        break;
      }
    }
    if (i == LENGTH(k_contexts)) {
      return 0;
    }
    *ctx |= k_contexts[i].ctx;
  }
  return *ctx != 0;
}

int lwm_parse_action_string(const char *s, lwm_action_t *out) {
  char name[64];
  const char *arg;
  size_t i, n;

  while (isspace((unsigned char)*s)) {
    s++;
  }
  n = strcspn(s, " \t");
  if (n >= sizeof(name)) {
    return 0;
  }
  memcpy(name, s, n);
  name[n] = '\0';
  arg = s + n;
  while (isspace((unsigned char)*arg)) {
    arg++;
  }

  for (i = 0; i < LENGTH(k_actions); i++) {
    if (!lwm_strieq(name, k_actions[i].name)) {
      continue;
    }
    if (k_actions[i].needs_arg && !*arg) {
      return 0;
    }
    out->type = k_actions[i].type;
    out->arg = *arg ? lwm_xstrdup(arg) : NULL;
    out->ref = -2;
    return 1;
  }
  return 0;
}

const char *lwm_action_name(lwm_action_type_t t) {
  size_t i;
  if (t == LWM_ACT_LUA) {
    return "lua";
  }
  for (i = 0; i < LENGTH(k_actions); i++) {
    if (k_actions[i].type == t) {
      return k_actions[i].name;
    }
  }
  return "?";
}

void lwm_config_bind_key(unsigned int mod, KeySym sym, lwm_action_t act) {
  lwm_config_t *c = &g_wm.cfg;
  int i;

  for (i = 0; i < c->nkeys; i++) {
    if (c->keys[i].sym == sym && c->keys[i].mod == mod) {
      free(c->keys[i].act.arg);
      if (act.type == LWM_ACT_NONE) {
        memmove(&c->keys[i], &c->keys[i + 1], (c->nkeys - i - 1) * sizeof(*c->keys));
        c->nkeys--;
      } else {
        c->keys[i].act = act;
      }
      return;
    }
  }
  if (act.type == LWM_ACT_NONE) {
    return;
  }
  c->keys = lwm_xrealloc(c->keys, (c->nkeys + 1) * sizeof(*c->keys));
  c->keys[c->nkeys++] = (lwm_key_binding_t){mod, sym, act};
}

void lwm_config_bind_mouse_gestures(unsigned int mod, unsigned int button, int ctx,
                                    lwm_action_t *gest) {
  lwm_action_t placeholder = {LWM_ACT_NONE, NULL, -2};
  lwm_mouse_binding_t *m;
  placeholder.type = LWM_ACT_RAISE;
  lwm_config_bind_mouse(mod, button, ctx, placeholder);
  m = &g_wm.cfg.mouse[g_wm.cfg.nmouse - 1];
  for (int i = 0; i < g_wm.cfg.nmouse; i++) {
    if (g_wm.cfg.mouse[i].button == button && g_wm.cfg.mouse[i].mod == mod &&
        g_wm.cfg.mouse[i].ctx == ctx) {
      m = &g_wm.cfg.mouse[i];
    }
  }
  free(m->gest);
  m->gest = lwm_xcalloc(LWM_GESTURE_LAST, sizeof(lwm_action_t));
  memcpy(m->gest, gest, LWM_GESTURE_LAST * sizeof(lwm_action_t));
}

void lwm_config_bind_mouse(unsigned int mod, unsigned int button, int ctx, lwm_action_t act) {
  lwm_config_t *c = &g_wm.cfg;
  int i;

  for (i = 0; i < c->nmouse; i++) {
    lwm_mouse_binding_t *m = &c->mouse[i];
    if (m->button == button && m->mod == mod && m->ctx == ctx) {
      free(m->act.arg);
      if (m->gest) {
        int g;
        for (g = 0; g < LWM_GESTURE_LAST; g++) {
          free(m->gest[g].arg);
        }
        free(m->gest);
        m->gest = NULL;
      }
      if (act.type == LWM_ACT_NONE) {
        memmove(m, m + 1, (c->nmouse - i - 1) * sizeof(*m));
        c->nmouse--;
      } else {
        m->act = act;
      }
      return;
    }
  }
  if (act.type == LWM_ACT_NONE) {
    return;
  }
  c->mouse = lwm_xrealloc(c->mouse, (c->nmouse + 1) * sizeof(*c->mouse));
  c->mouse[c->nmouse++] = (lwm_mouse_binding_t){mod, button, ctx, act, NULL};
}
