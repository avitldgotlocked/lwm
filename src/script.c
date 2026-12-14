#include "script.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#include "actions.h"
#include "bar.h"
#include "client.h"
#include "config.h"
#include "draw.h"
#include "desktop.h"
#include "icon.h"
#include "launcher.h"
#include "layout.h"
#include "monitor.h"
#include "theme.h"
#include "systray.h"
#include "notify.h"
#include "ipc.h"
#include "util.h"
#include "ewmh.h"

#define CLIENT_MT "lwm.client"
#define WIDGET_MT "lwm.widget"
#define MAX_JOB_OUTPUT (1 << 20)
#define NEVER ((long long)1 << 62)

typedef struct {
  int id, ref;
  long long interval, next;
  int repeat;
} script_timer_t;
typedef struct {
  pid_t pid;
  int fd;
  char *buf;
  size_t len;
  int ref;
} job_t;
typedef struct {
  Window win;
} lua_client_t;

static lua_State *L;
static int g_loading;
static int g_hooks_ref = LUA_NOREF;
static char g_config_dir[PATH_MAX];
#define MAX_SEARCH 12
static char g_search_dirs[MAX_SEARCH][PATH_MAX];
static int g_nsearch;
static script_timer_t *g_timers;
static int g_ntimers, g_next_timer_id = 1;
static job_t *g_jobs;
static int g_njobs;

static const char k_prelude[] =
    "local lwm = lwm\n"
    "local rules = {}\n"
    "function lwm.rule(r)\n"
    "  assert(type(r) == 'table', 'lwm.rule expects a table')\n"
    "  rules[#rules + 1] = r\n"
    "end\n"
    "local function match_value(want, have, c)\n"
    "  local t = type(want)\n"
    "  if t == 'function' then return want(have, c) end\n"
    "  if t == 'string' then return have ~= nil and tostring(have):find(want) ~= nil end\n"
    "  if t == 'table' then\n"
    "    for _, w in ipairs(want) do if match_value(w, have, c) then return true end end\n"
    "    return false\n"
    "  end\n"
    "  return want == have\n"
    "end\n"
    "local function matches(c, m)\n"
    "  for k, v in pairs(m) do if not match_value(v, c[k], c) then return false end end\n"
    "  return true\n"
    "end\n"
    "local apply = {\n"
    "  { 'floating', function(c, v) c:set_floating(v) end },\n"
    "  { 'titlebar', function(c, v) c:set_titlebar(v) end },\n"
    "  { 'opacity', function(c, v) c:set_opacity(v) end },\n"
    "  { 'desktop', function(c, v) c:move_to_desktop(v) end },\n"
    "  { 'sticky', function(c, v) c:stick(v) end },\n"
    "  { 'decorated', function(c, v) c:set_decorated(v) end },\n"
    "  { 'frame', function(c, v) c:set_frame_style(v) end },\n"
    "  { 'layer', function(c, v) c:set_layer(v) end },\n"
    "  { 'size', function(c, v) c:resize(v[1] or v.width, v[2] or v.height) end },\n"
    "  { 'position', function(c, v) c:move(v[1] or v.x, v[2] or v.y) end },\n"
    "  { 'geometry', function(c, v) c:geometry(v) end },\n"
    "  { 'center', function(c, v) if v then c:center() end end },\n"
    "  { 'maximized', function(c, v) c:maximize(v) end },\n"
    "  { 'fullscreen', function(c, v) c:fullscreen(v) end },\n"
    "  { 'shaded', function(c, v) c:shade(v) end },\n"
    "  { 'skip_taskbar', function(c, v) c:set_skip_taskbar(v) end },\n"
    "  { 'skip_pager', function(c, v) c:set_skip_pager(v) end },\n"
    "  { 'focus', function(c, v) c:set_skip_focus(not v) end },\n"
    "  { 'iconified', function(c, v) if v then c:iconify() end end },\n"
    "}\n"
    "lwm.on('manage', function(c)\n"
    "  for _, r in ipairs(rules) do\n"
    "    if matches(c, r.match or {}) then\n"
    "      for _, a in ipairs(apply) do\n"
    "        if r[a[1]] ~= nil then a[2](c, r[a[1]]) end\n"
    "      end\n"
    "      if r.run then r.run(c) end\n"
    "      if r.stop then break end\n"
    "    end\n"
    "  end\n"
    "end)\n"
    "local function repr(v, depth, seen)\n"
    "  if type(v) == 'string' then return string.format('%q', v) end\n"
    "  if type(v) ~= 'table' then return tostring(v) end\n"
    "  if seen[v] then return '<cycle>' end\n"
    "  if depth >= 4 then return '{...}' end\n"
    "  seen[v] = true\n"
    "  local parts, n = {}, #v\n"
    "  for i = 1, n do parts[#parts + 1] = repr(v[i], depth + 1, seen) end\n"
    "  local keys = {}\n"
    "  for k in pairs(v) do\n"
    "    if not (math.type(k) == 'integer' and k >= 1 and k <= n) then keys[#keys + 1] = k end\n"
    "  end\n"
    "  table.sort(keys, function(a, b) return tostring(a) < tostring(b) end)\n"
    "  for _, k in ipairs(keys) do\n"
    "    local ks = type(k) == 'string' and k:match('^[%a_][%w_]*$') and k or '[' .. repr(k, depth + 1, seen) .. ']'\n"
    "    parts[#parts + 1] = ks .. ' = ' .. repr(v[k], depth + 1, seen)\n"
    "  end\n"
    "  seen[v] = nil\n"
    "  return '{ ' .. table.concat(parts, ', ') .. ' }'\n"
    "end\n"
    "lwm._repr = function(v) return repr(v, 0, {}) end\n"
    "local cats = {\n"
    "  { 'AudioVideo', 'Multimedia', 'applications-multimedia' },\n"
    "  { 'Development', 'Development', 'applications-development' },\n"
    "  { 'Education', 'Education', 'applications-science' },\n"
    "  { 'Game', 'Games', 'applications-games' },\n"
    "  { 'Graphics', 'Graphics', 'applications-graphics' },\n"
    "  { 'Network', 'Internet', 'applications-internet' },\n"
    "  { 'Office', 'Office', 'applications-office' },\n"
    "  { 'Science', 'Science', 'applications-science' },\n"
    "  { 'Settings', 'Settings', 'preferences-desktop' },\n"
    "  { 'System', 'System', 'applications-system' },\n"
    "  { 'Utility', 'Accessories', 'applications-utilities' },\n"
    "}\n"
    "function lwm.apps_menu()\n"
    "  local groups, other, items = {}, {}, {}\n"
    "  for _, a in ipairs(lwm.apps()) do\n"
    "    if not a.hidden then\n"
    "      local entry = { name = a.name, desc = a.generic, icon = a.icon, action = a.exec }\n"
    "      local list = other\n"
    "      local c = ';' .. (a.categories or '') .. ';'\n"
    "      for _, cat in ipairs(cats) do\n"
    "        if c:find(';' .. cat[1] .. ';', 1, true) then\n"
    "          groups[cat[1]] = groups[cat[1]] or {}\n"
    "          list = groups[cat[1]]\n"
    "          break\n"
    "        end\n"
    "      end\n"
    "      list[#list + 1] = entry\n"
    "    end\n"
    "  end\n"
    "  for _, cat in ipairs(cats) do\n"
    "    if groups[cat[1]] then items[#items + 1] = { name = cat[2], icon = cat[3], submenu = groups[cat[1]] } end\n"
    "  end\n"
    "  if #other > 0 then items[#items + 1] = { name = 'Other', icon = 'applications-other', submenu = other } end\n"
    "  return items\n"
    "end\n"
    "function lwm.ident(c)\n"
    "  if not c then return end\n"
    "  local function row(k, v) return { name = k, desc = tostring(v) } end\n"
    "  lwm.menu { prompt = 'Identify: ' .. c.title, at_pointer = true, width = 420, items = {\n"
    "    row('Title', c.title), row('Class', c.class), row('Instance', c.instance),\n"
    "    row('Role', c.role ~= '' and c.role or '-'), row('Type', c.type),\n"
    "    row('Window id', string.format('0x%x', c.id)),\n"
    "    row('Geometry', string.format('%dx%d+%d+%d', c.width, c.height, c.x, c.y)),\n"
    "    row('Desktop', c.sticky and 'sticky' or c.desktop), row('Layer', c.layer),\n"
    "    row('State', (c.maximized and 'maximized ' or '') .. (c.fullscreen and 'fullscreen ' or '')\n"
    "        .. (c.iconified and 'iconified ' or '') .. (c.shaded and 'shaded ' or '') .. (c.urgent and 'urgent' or '')),\n"
    "    row('Transient', c.transient and tostring(c.transient_for) or 'no'),\n"
    "    row('Decorated', c.decorated),\n"
    "  } }\n"
    "end\n"
    "function lwm.theme_menu(opts)\n"
    "  local items, cur = {}, lwm.current_theme()\n"
    "  for _, t in ipairs(lwm.themes()) do\n"
    "    items[#items + 1] = { name = (t.id == cur and '\\u{2713} ' or '    ') .. t.name,\n"
    "      desc = t.description, keywords = t.id,\n"
    "      action = function() lwm.set_theme(t.id) end }\n"
    "  end\n"
    "  opts = opts or {}\n"
    "  lwm.menu { prompt = 'Themes', items = items, at_pointer = opts.at_pointer, width = opts.width or 420 }\n"
    "end\n";

#include "widgets_lua.h"

static const char k_fallback_config[] =
    "lwm.key('Mod+Shift+Return', function() lwm.spawn('xterm') end)\n"
    "lwm.key('Mod+Shift+d', 'launcher')\n"
    "lwm.key('Mod+q', 'close')\n"
    "lwm.key('Mod+Tab', 'focus_next')\n"
    "lwm.key('Mod+Shift+Tab', 'focus_prev')\n"
    "lwm.key('Mod+m', 'maximize')\n"
    "lwm.key('Mod+f', 'fullscreen')\n"
    "lwm.key('Mod+n', 'iconify')\n"
    "lwm.key('Mod+Shift+r', 'reload')\n"
    "lwm.key('Mod+Shift+e', 'quit')\n"
    "lwm.button('title', '1', 'move')\n"
    "lwm.button('titledouble', '1', 'maximize')\n"
    "lwm.button('frame', '1', 'resize')\n"
    "lwm.button('window', 'Mod+1', 'move')\n"
    "lwm.button('window', 'Mod+3', 'resize')\n"
    "lwm.bar { left = { lwm.widgets.pager(), lwm.widgets.taskbar() },\n"
    "          right = { lwm.widgets.cpu(), lwm.widgets.memory(), lwm.widgets.clock(),\n"
    "                    lwm.widgets.systray() } }\n";

static int traceback(lua_State *l) {
  const char *msg = lua_tostring(l, 1);
  if (!msg) {
    msg = luaL_tolstring(l, 1, NULL);
  }
  luaL_traceback(l, l, msg, 1);
  return 1;
}

static int pcall(int nargs, int nres, const char *what, char **errmsg) {
  int base = lua_gettop(L) - nargs;
  int r;

  lua_pushcfunction(L, traceback);
  lua_insert(L, base);
  r = lua_pcall(L, nargs, nres, base);
  lua_remove(L, base);
  if (r == LUA_OK) {
    return 1;
  }
  lwm_warn("lua: %s: %s", what, lua_tostring(L, -1));
  if (errmsg) {
    const char *m = lua_tostring(L, -1);
    size_t n = m ? strcspn(m, "\n") : 0;
    *errmsg = lwm_xmalloc(n + 1);
    memcpy(*errmsg, m ? m : "", n);
    (*errmsg)[n] = '\0';
  }
  lua_pop(L, 1);
  return 0;
}

static void lwarn(lua_State *l, const char *fmt, ...) {
  char msg[512];
  va_list ap;
  const char *where;

  luaL_where(l, 1);
  where = lua_tostring(l, -1);
  va_start(ap, fmt);
  vsnprintf(msg, sizeof(msg), fmt, ap);
  va_end(ap);
  lwm_warn("%s%s", where ? where : "", msg);
  if (!g_wm.config_error) {
    const char *slash = where ? strrchr(where, '/') : NULL;
    size_t n = strlen(slash ? slash + 1 : where ? where : "") + strlen(msg) + 1;
    g_wm.config_error = lwm_xmalloc(n);
    snprintf(g_wm.config_error, n, "%s%s", slash ? slash + 1 : where ? where : "", msg);
    lwm_bar_mark_dirty();
  }
  lua_pop(l, 1);
}

static void need_loading(lua_State *l, const char *fn) {
  if (!g_loading) {
    luaL_error(l, "lwm.%s() can only be used while loading the config", fn);
  }
}

static void push_client(lua_State *l, lwm_client_t *c) {
  lua_client_t *u;
  if (!c) {
    lua_pushnil(l);
    return;
  }
  u = lua_newuserdatauv(l, sizeof(*u), 0);
  u->win = c->win;
  luaL_setmetatable(l, CLIENT_MT);
}

static lwm_client_t *to_client(lua_State *l, int idx) {
  lua_client_t *u = luaL_checkudata(l, idx, CLIENT_MT);
  lwm_client_t *c = lwm_client_find(u->win);
  return (c && c->win == u->win) ? c : NULL;
}

static int opt_toggle(lua_State *l, int idx, int current) {
  return lua_isnoneornil(l, idx) ? !current : lua_toboolean(l, idx);
}

#define CLIENT_METHOD(name, body)                                                                  \
  static int c_##name(lua_State *l) {                                                              \
    lwm_client_t *c = to_client(l, 1);                                                             \
    if (c) {                                                                                       \
      body;                                                                                        \
    }                                                                                              \
    return 0;                                                                                      \
  }

static void float_if_tiled(lwm_client_t *c) {
  if (c->in_layout ||
      (lwm_layout_of(c->desktop) != LWM_LAYOUT_FLOATING && lwm_client_tileable(c))) {
    lwm_client_set_floating(c, 1);
  }
}

CLIENT_METHOD(close, lwm_client_close(c))
CLIENT_METHOD(kill, lwm_client_kill(c))
CLIENT_METHOD(raise, lwm_client_raise(c))
CLIENT_METHOD(lower, lwm_client_lower(c))
CLIENT_METHOD(iconify, lwm_client_iconify(c))
CLIENT_METHOD(restore, lwm_client_deiconify(c))
CLIENT_METHOD(center, (float_if_tiled(c), lwm_client_center(c)))
CLIENT_METHOD(maximize, lwm_client_set_maximized(c, opt_toggle(l, 2, c->maximized)))
CLIENT_METHOD(fullscreen, lwm_client_set_fullscreen(c, opt_toggle(l, 2, c->fullscreen)))
CLIENT_METHOD(shade, lwm_client_set_shaded(c, opt_toggle(l, 2, c->shaded)))
CLIENT_METHOD(mouse_move, lwm_action_move(c))
CLIENT_METHOD(mouse_resize, lwm_action_resize(c, 0))
CLIENT_METHOD(focus, {
  if (c->iconified) {
    lwm_client_deiconify(c);
  } else {
    lwm_client_raise(c);
    lwm_client_focus(c);
  }
})
CLIENT_METHOD(move_to_desktop, lwm_client_set_desktop(c, (int)luaL_checkinteger(l, 2) - 1))
CLIENT_METHOD(stick, lwm_client_set_sticky(c, opt_toggle(l, 2, c->sticky)))
CLIENT_METHOD(set_skip_taskbar, {
  c->skip_taskbar = lua_toboolean(l, 2);
  lwm_ewmh_set_state(c);
  lwm_bar_mark_dirty();
})
CLIENT_METHOD(set_skip_pager, {
  c->skip_pager = lua_toboolean(l, 2);
  lwm_ewmh_set_state(c);
  lwm_bar_mark_dirty();
})
CLIENT_METHOD(set_skip_focus, c->skip_focus = lua_toboolean(l, 2))
CLIENT_METHOD(set_layer, {
  const char *ly = luaL_checkstring(l, 2);
  lwm_client_set_layer(c, lwm_strieq(ly, "above") || lwm_strieq(ly, "top")      ? LWM_LAYER_ABOVE
                          : lwm_strieq(ly, "below") || lwm_strieq(ly, "bottom") ? LWM_LAYER_BELOW
                                                                                : LWM_LAYER_NORMAL);
})
static int c_set_frame_style(lua_State *l) {
  lwm_client_t *c = to_client(l, 1);
  lwm_frame_style_t *fs;

  if (!c) {
    return 0;
  }
  free(c->fs);
  c->fs = NULL;
  if (lua_istable(l, 2)) {
    fs = lwm_xcalloc(1, sizeof(*fs));
    fs->border_width = fs->title_height = fs->nleft = fs->nright = -1;
    lua_pushnil(l);
    while (lua_next(l, 2)) {
      const char *k = lua_type(l, -2) == LUA_TSTRING ? lua_tostring(l, -2) : "";
      int ci = lwm_theme_color_index(k);
      char buf[256];
      if (ci >= 0 && lua_isstring(l, -1) && lwm_color_parse(lua_tostring(l, -1), &fs->color[ci])) {
        fs->colors_set |= 1u << ci;
      } else if (strcmp(k, "border_width") == 0 && lua_isinteger(l, -1)) {
        fs->border_width = CLAMP((int)lua_tointeger(l, -1), 0, 64);
      } else if (strcmp(k, "title_height") == 0 && lua_isinteger(l, -1)) {
        fs->title_height = CLAMP((int)lua_tointeger(l, -1), 0, 256);
      } else if ((strcmp(k, "buttons_left") == 0 || strcmp(k, "buttons_right") == 0) &&
                 lua_istable(l, -1)) {
        lua_Integer i, n = (lua_Integer)lua_rawlen(l, -1);
        buf[0] = '\0';
        for (i = 1; i <= n; i++) {
          lua_rawgeti(l, -1, i);
          if (lua_isstring(l, -1)) {
            strncat(buf, lua_tostring(l, -1), sizeof(buf) - strlen(buf) - 2);
            strcat(buf, " ");
          }
          lua_pop(l, 1);
        }
        if (k[8] == 'l') {
          lwm_theme_parse_buttons(buf, fs->left, &fs->nleft);
        } else {
          lwm_theme_parse_buttons(buf, fs->right, &fs->nright);
        }
      } else {
        lwarn(l, "invalid frame style key '%s'", k);
      }
      lua_pop(l, 1);
    }
    c->fs = fs;
  }
  lwm_client_update_decorations(c);
  lwm_client_update_frame_extents(c);
  lwm_client_configure(c);
  return 0;
}

CLIENT_METHOD(tile, {
  const char *z = luaL_optstring(l, 2, "none");
  int zone = 0;
  if (strstr(z, "left")) {
    zone |= LWM_DIR_W;
  }
  if (strstr(z, "right")) {
    zone |= LWM_DIR_E;
  }
  if (strstr(z, "top")) {
    zone |= LWM_DIR_N;
  }
  if (strstr(z, "bottom")) {
    zone |= LWM_DIR_S;
  }
  if (strcmp(z, "max") == 0 || strcmp(z, "maximize") == 0) {
    zone = LWM_DIR_N;
  }
  lwm_client_tile(c, zone);
})
CLIENT_METHOD(set_floating, lwm_client_set_floating(c, opt_toggle(l, 2, c->floating)))
CLIENT_METHOD(set_opacity,
              lwm_client_set_opacity(c, lua_isnoneornil(l, 2) ? -1 : luaL_checknumber(l, 2)))
CLIENT_METHOD(set_titlebar,
              lwm_client_set_titlebar(c, lua_isnoneornil(l, 2) ? -1 : lua_toboolean(l, 2)))
CLIENT_METHOD(set_decorated, {
  c->force_undecorated = !lua_toboolean(l, 2);
  lwm_client_update_decorations(c);
})

static void set_geometry(lwm_client_t *c, lua_State *l, int t) {
  int x, y, w, h;

  if (c->fullscreen) {
    return;
  }
  float_if_tiled(c);
  x = c->x, y = c->y, w = c->w, h = c->h;
  if (c->maximized) {
    lwm_client_set_maximized(c, 0);
  }
  if (lua_getfield(l, t, "x") == LUA_TNUMBER) {
    x = (int)lua_tointeger(l, -1);
  }
  if (lua_getfield(l, t, "y") == LUA_TNUMBER) {
    y = (int)lua_tointeger(l, -1);
  }
  if (lua_getfield(l, t, "width") == LUA_TNUMBER) {
    w = (int)lua_tointeger(l, -1);
  }
  if (lua_getfield(l, t, "height") == LUA_TNUMBER) {
    h = (int)lua_tointeger(l, -1);
  }
  lua_pop(l, 4);
  lwm_client_apply_size_hints(c, &w, &h);
  c->x = x;
  c->y = y;
  c->w = w;
  c->h = h;
  lwm_client_configure(c);
  lwm_bar_mark_dirty();
}

static void push_rect(lua_State *l, int x, int y, int w, int h) {
  lua_createtable(l, 0, 4);
  lua_pushinteger(l, x);
  lua_setfield(l, -2, "x");
  lua_pushinteger(l, y);
  lua_setfield(l, -2, "y");
  lua_pushinteger(l, w);
  lua_setfield(l, -2, "width");
  lua_pushinteger(l, h);
  lua_setfield(l, -2, "height");
}

static int c_geometry(lua_State *l) {
  lwm_client_t *c = to_client(l, 1);
  if (!c) {
    return 0;
  }
  if (lua_istable(l, 2)) {
    set_geometry(c, l, 2);
  }
  push_rect(l, c->x, c->y, c->w, c->h);
  return 1;
}

static int c_move(lua_State *l) {
  lwm_client_t *c = to_client(l, 1);
  if (c && !c->fullscreen) {
    if (c->maximized) {
      lwm_client_set_maximized(c, 0);
    }
    float_if_tiled(c);
    lwm_client_move(c, (int)luaL_checkinteger(l, 2), (int)luaL_checkinteger(l, 3));
    lwm_bar_mark_dirty();
  }
  return 0;
}

static int c_resize(lua_State *l) {
  lwm_client_t *c = to_client(l, 1);
  if (c) {
    lua_createtable(l, 0, 2);
    lua_pushinteger(l, luaL_checkinteger(l, 2));
    lua_setfield(l, -2, "width");
    lua_pushinteger(l, luaL_checkinteger(l, 3));
    lua_setfield(l, -2, "height");
    set_geometry(c, l, lua_gettop(l));
  }
  return 0;
}

static const luaL_Reg k_client_methods[] = {{"close", c_close},
                                            {"kill", c_kill},
                                            {"focus", c_focus},
                                            {"raise", c_raise},
                                            {"lower", c_lower},
                                            {"iconify", c_iconify},
                                            {"minimize", c_iconify},
                                            {"restore", c_restore},
                                            {"center", c_center},
                                            {"maximize", c_maximize},
                                            {"fullscreen", c_fullscreen},
                                            {"shade", c_shade},
                                            {"move", c_move},
                                            {"resize", c_resize},
                                            {"geometry", c_geometry},
                                            {"set_decorated", c_set_decorated},
                                            {"mouse_move", c_mouse_move},
                                            {"mouse_resize", c_mouse_resize},
                                            {"move_to_desktop", c_move_to_desktop},
                                            {"stick", c_stick},
                                            {"set_layer", c_set_layer},
                                            {"tile", c_tile},
                                            {"set_floating", c_set_floating},
                                            {"set_titlebar", c_set_titlebar},
                                            {"set_opacity", c_set_opacity},
                                            {"set_frame_style", c_set_frame_style},
                                            {"set_skip_taskbar", c_set_skip_taskbar},
                                            {"set_skip_pager", c_set_skip_pager},
                                            {"set_skip_focus", c_set_skip_focus},
                                            {NULL, NULL}};

static const char *window_type_name(Window w) {
  static const struct {
    int atom;
    const char *name;
  } types[] = {
      {LWM_NET_WM_WINDOW_TYPE_DIALOG, "dialog"},
      {LWM_NET_WM_WINDOW_TYPE_UTILITY, "utility"},
      {LWM_NET_WM_WINDOW_TYPE_SPLASH, "splash"},
      {LWM_NET_WM_WINDOW_TYPE_NOTIFICATION, "notification"},
      {LWM_NET_WM_WINDOW_TYPE_DESKTOP, "desktop"},
      {LWM_NET_WM_WINDOW_TYPE_DOCK, "dock"},
  };
  size_t i;
  for (i = 0; i < LENGTH(types); i++) {
    if (lwm_ewmh_has_atom(w, g_atoms[LWM_NET_WM_WINDOW_TYPE], g_atoms[types[i].atom])) {
      return types[i].name;
    }
  }
  return "normal";
}

static int client_index(lua_State *l) {
  lua_client_t *u = luaL_checkudata(l, 1, CLIENT_MT);
  const char *k = luaL_checkstring(l, 2);
  lwm_client_t *c;

  lua_pushvalue(l, lua_upvalueindex(1));
  if (lua_getfield(l, -1, k) != LUA_TNIL) {
    return 1;
  }
  lua_pop(l, 2);

  if (strcmp(k, "id") == 0) {
    lua_pushinteger(l, (lua_Integer)u->win);
    return 1;
  }
  if (strcmp(k, "valid") == 0) {
    lua_pushboolean(l, to_client(l, 1) != NULL);
    return 1;
  }
  if (!(c = to_client(l, 1))) {
    return 0;
  }

  if (strcmp(k, "title") == 0) {
    lua_pushstring(l, c->title);
  } else if (strcmp(k, "class") == 0) {
    lua_pushstring(l, c->res_class);
  } else if (strcmp(k, "instance") == 0) {
    lua_pushstring(l, c->res_name);
  } else if (strcmp(k, "x") == 0) {
    lua_pushinteger(l, c->x);
  } else if (strcmp(k, "y") == 0) {
    lua_pushinteger(l, c->y);
  } else if (strcmp(k, "width") == 0) {
    lua_pushinteger(l, c->w);
  } else if (strcmp(k, "height") == 0) {
    lua_pushinteger(l, c->h);
  } else if (strcmp(k, "maximized") == 0) {
    lua_pushboolean(l, c->maximized);
  } else if (strcmp(k, "tiled") == 0) {
    lua_pushboolean(l, c->tiled);
  } else if (strcmp(k, "floating") == 0) {
    lua_pushboolean(l, c->floating);
  } else if (strcmp(k, "in_layout") == 0) {
    lua_pushboolean(l, c->in_layout);
  } else if (strcmp(k, "titlebar") == 0) {
    lua_pushboolean(l, lwm_client_th(c) > 0);
  } else if (strcmp(k, "opacity") == 0) {
    double o = c->opacity >= 0 ? c->opacity : lwm_ewmh_get_opacity(c->win);
    lua_pushnumber(l, o >= 0 ? o : 1.0);
  } else if (strcmp(k, "argb") == 0) {
    lua_pushboolean(l, c->depth == 32);
  } else if (strcmp(k, "fullscreen") == 0) {
    lua_pushboolean(l, c->fullscreen);
  } else if (strcmp(k, "iconified") == 0 || strcmp(k, "minimized") == 0) {
    lua_pushboolean(l, c->iconified);
  } else if (strcmp(k, "shaded") == 0) {
    lua_pushboolean(l, c->shaded);
  } else if (strcmp(k, "focused") == 0) {
    lua_pushboolean(l, c == g_wm.focused);
  } else if (strcmp(k, "decorated") == 0) {
    lua_pushboolean(l, c->decorated);
  } else if (strcmp(k, "urgent") == 0) {
    lua_pushboolean(l, c->urgent);
  } else if (strcmp(k, "transient_for") == 0) {
    push_client(l, c->transient_for ? lwm_client_find(c->transient_for) : NULL);
  } else if (strcmp(k, "desktop") == 0) {
    lua_pushinteger(l, c->desktop + 1);
  } else if (strcmp(k, "sticky") == 0) {
    lua_pushboolean(l, c->sticky);
  } else if (strcmp(k, "layer") == 0) {
    lua_pushstring(l, c->layer == LWM_LAYER_ABOVE   ? "above"
                      : c->layer == LWM_LAYER_BELOW ? "below"
                                                    : "normal");
  } else if (strcmp(k, "skip_taskbar") == 0) {
    lua_pushboolean(l, c->skip_taskbar);
  } else if (strcmp(k, "skip_pager") == 0) {
    lua_pushboolean(l, c->skip_pager);
  } else if (strcmp(k, "transient") == 0) {
    lua_pushboolean(l, c->transient_for != None);
  } else if (strcmp(k, "type") == 0) {
    lua_pushstring(l, window_type_name(c->win));
  } else if (strcmp(k, "role") == 0) {
    char role[256];
    lwm_get_text_prop(c->win, XInternAtom(g_wm.dpy, "WM_WINDOW_ROLE", False), role, sizeof(role));
    lua_pushstring(l, role);
  } else if (strcmp(k, "border") == 0) {
    lua_pushinteger(l, lwm_client_bw(c));
  } else if (strcmp(k, "title_height") == 0) {
    lua_pushinteger(l, lwm_client_th(c));
  } else if (strcmp(k, "screen") == 0) {
    lua_pushinteger(l, (lwm_client_monitor(c) - g_wm.mons) + 1);
  } else {
    return 0;
  }
  return 1;
}

static int client_eq(lua_State *l) {
  lua_client_t *a = luaL_checkudata(l, 1, CLIENT_MT), *b = luaL_checkudata(l, 2, CLIENT_MT);
  lua_pushboolean(l, a->win == b->win);
  return 1;
}

static int client_tostring(lua_State *l) {
  lua_client_t *u = luaL_checkudata(l, 1, CLIENT_MT);
  lwm_client_t *c = to_client(l, 1);
  lua_pushfstring(l, "client(0x%x, \"%s\")", (unsigned int)u->win, c ? c->title : "<gone>");
  return 1;
}

static int l_options(lua_State *l) {
  lwm_config_t *c = &g_wm.cfg;

  luaL_checktype(l, 1, LUA_TTABLE);
  lua_pushnil(l);
  while (lua_next(l, 1)) {
    const char *k = lua_tostring(l, -2);
    if (!k || lua_type(l, -2) != LUA_TSTRING) {
      lua_pop(l, 1);
      continue;
    }
    if (strcmp(k, "modkey") == 0) {
      unsigned int m;
      if (!lwm_parse_mods(luaL_checkstring(l, -1), &m) || (m & LWM_MODKEY_PLACEHOLDER)) {
        lwarn(l, "invalid modkey '%s'", lua_tostring(l, -1));
      } else {
        c->modkey = m;
      }
    } else if (strcmp(k, "focus_follows_mouse") == 0) {
      c->focus_follows_mouse = lua_toboolean(l, -1);
    } else if (strcmp(k, "click_raises") == 0) {
      c->click_raises = lua_toboolean(l, -1);
    } else if (strcmp(k, "snap_distance") == 0) {
      c->snap_distance = (int)luaL_checkinteger(l, -1);
    } else if (strcmp(k, "double_click_time") == 0) {
      c->double_click_ms = (int)luaL_checkinteger(l, -1);
    } else if (strcmp(k, "placement") == 0) {
      const char *p = luaL_checkstring(l, -1);
      if (lwm_strieq(p, "pointer")) {
        c->placement = LWM_PLACE_POINTER;
      } else if (lwm_strieq(p, "center")) {
        c->placement = LWM_PLACE_CENTER;
      } else if (lwm_strieq(p, "cascade")) {
        c->placement = LWM_PLACE_CASCADE;
      } else if (lwm_strieq(p, "smart") || lwm_strieq(p, "minoverlap")) {
        c->placement = LWM_PLACE_SMART;
      } else {
        lwarn(l, "invalid placement '%s' (pointer, center, cascade, smart)", p);
      }
    } else if (strcmp(k, "icon_theme") == 0) {
      free(c->icon_theme);
      c->icon_theme = lwm_xstrdup(luaL_checkstring(l, -1));
    } else if (strcmp(k, "cursor_theme") == 0) {
      free(c->cursor_theme);
      c->cursor_theme = lwm_xstrdup(luaL_checkstring(l, -1));
    } else if (strcmp(k, "cursor_size") == 0) {
      c->cursor_size = (int)luaL_checkinteger(l, -1);
    } else if (strcmp(k, "desktops") == 0) {
      if (lua_isinteger(l, -1)) {
        lwm_config_set_desktops(c, NULL, (int)lua_tointeger(l, -1));
      } else if (lua_istable(l, -1)) {
        int n = (int)lua_rawlen(l, -1), j;
        const char **names = lwm_xcalloc(MAX(n, 1), sizeof(*names));
        for (j = 0; j < n; j++) {
          lua_rawgeti(l, -1, j + 1);
          names[j] = lua_tostring(l, -1);
          lua_pop(l, 1);
        }
        lwm_config_set_desktops(c, names, n);
        free(names);
      } else {
        lwarn(l, "desktops must be a number or a list of names");
      }
      if (!g_loading) {
        g_wm.desktop = MIN(g_wm.desktop, c->ndesktops - 1);
        lwm_ewmh_set_desktops();
        lwm_bar_mark_dirty();
      }
    } else if (strcmp(k, "titlebars") == 0) {
      c->titlebars = lua_toboolean(l, -1);
    } else if (strcmp(k, "layout") == 0 || strcmp(k, "tile_layout") == 0) {
      const char *v = luaL_checkstring(l, -1);
      int lay = lwm_layout_from_name(v);
      if (lay < 0) {
        lwarn(l, "unknown layout '%s' (floating, tile, bstack, grid, monocle)", v);
      } else if (strcmp(k, "layout") == 0) {
        c->layout = lay;
      } else if (lay != LWM_LAYOUT_FLOATING) {
        c->tile_layout = lay;
      }
    } else if (strcmp(k, "gaps") == 0) {
      if (lua_isnumber(l, -1)) {
        c->gap_inner = c->gap_outer = (int)lua_tointeger(l, -1);
      } else if (lua_istable(l, -1)) {
        lua_getfield(l, -1, "inner");
        if (lua_isnil(l, -1)) {
          lua_pop(l, 1);
          lua_rawgeti(l, -1, 1);
        }
        c->gap_inner = (int)lua_tointeger(l, -1);
        lua_pop(l, 1);
        lua_getfield(l, -1, "outer");
        if (lua_isnil(l, -1)) {
          lua_pop(l, 1);
          lua_rawgeti(l, -1, 2);
        }
        c->gap_outer = lua_isnil(l, -1) ? c->gap_inner : (int)lua_tointeger(l, -1);
        lua_pop(l, 1);
      }
    } else if (strcmp(k, "smart_gaps") == 0) {
      c->smart_gaps = lua_toboolean(l, -1);
    } else if (strcmp(k, "master_ratio") == 0) {
      c->master_ratio = CLAMP(luaL_checknumber(l, -1), 0.1, 0.9);
    } else if (strcmp(k, "master_count") == 0) {
      c->master_count = CLAMP((int)luaL_checkinteger(l, -1), 0, 16);
    } else if (strcmp(k, "move_step") == 0) {
      c->move_step = (int)luaL_checkinteger(l, -1);
    } else if (strcmp(k, "resize_step") == 0) {
      c->resize_step = (int)luaL_checkinteger(l, -1);
    } else if (strcmp(k, "notifications") == 0) {
      c->notifications = lua_toboolean(l, -1);
    } else if (strcmp(k, "notify_position") == 0) {
      const char *pos = luaL_checkstring(l, -1);
      c->notify_corner = (strstr(pos, "bottom") ? LWM_DIR_S : LWM_DIR_N) |
                         (strstr(pos, "left") ? LWM_DIR_W : LWM_DIR_E);
    } else if (strcmp(k, "notify_timeout") == 0) {
      c->notify_timeout = (int)(luaL_checknumber(l, -1) * 1000);
    } else if (strcmp(k, "remember") == 0) {
      c->remember = lua_toboolean(l, -1);
    } else if (strcmp(k, "edge_tiling") == 0) {
      c->edge_tiling = lua_toboolean(l, -1);
    } else if (strcmp(k, "icons") == 0) {
      c->desktop_icons = lua_toboolean(l, -1);
    } else if (strcmp(k, "icon_box") == 0) {
      const char *b = luaL_checkstring(l, -1);
      c->icon_box = lwm_strieq(b, "right")    ? LWM_DIR_E
                    : lwm_strieq(b, "top")    ? LWM_DIR_N
                    : lwm_strieq(b, "bottom") ? LWM_DIR_S
                                              : LWM_DIR_W;
    } else if (strcmp(k, "terminal") == 0) {
      free(c->terminal);
      c->terminal = lwm_xstrdup(luaL_checkstring(l, -1));
    } else {
      lwarn(l, "unknown option '%s'", k);
    }
    lua_pop(l, 1);
  }
  if (!g_loading) {
    lwm_client_t *cl;
    lwm_wm_grab_keys();
    for (cl = g_wm.clients; cl; cl = cl->next) {
      lwm_client_update_frame_extents(cl);
      lwm_client_configure(cl);
    }
    lwm_arrange_all();
  }
  return 0;
}

static void style_apply_table(lua_State *l, int t, lwm_style_t *s, const char *what) {
  char buf[64];

  t = lua_absindex(l, t);
  lua_pushnil(l);
  while (lua_next(l, t)) {
    const char *k = lua_type(l, -2) == LUA_TSTRING ? lua_tostring(l, -2) : NULL;
    int ok = 0;

    if (!k) {
      lua_pop(l, 1);
      continue;
    }
    if ((strcmp(k, "bg") == 0 || strcmp(k, "background") == 0) && lua_istable(l, -1)) {
      lua_rawgeti(l, -1, 1);
      lua_rawgeti(l, -2, 2);
      ok = lua_isstring(l, -2) && lwm_style_set(s, "bg", lua_tostring(l, -2)) &&
           (!lua_isstring(l, -1) || lwm_style_set(s, "bg2", lua_tostring(l, -1)));
      lua_pop(l, 2);
    } else if (strcmp(k, "padding") == 0) {
      if (lua_isnumber(l, -1)) {
        snprintf(buf, sizeof(buf), "%d", (int)lua_tointeger(l, -1));
        ok = lwm_style_set(s, "padding_x", buf) && lwm_style_set(s, "padding_y", buf);
      } else if (lua_istable(l, -1)) {
        int px, py;
        lua_getfield(l, -1, "x");
        if (lua_isnil(l, -1)) {
          lua_pop(l, 1);
          lua_rawgeti(l, -1, 1);
        }
        px = (int)lua_tointeger(l, -1);
        lua_pop(l, 1);
        lua_getfield(l, -1, "y");
        if (lua_isnil(l, -1)) {
          lua_pop(l, 1);
          lua_rawgeti(l, -1, 2);
        }
        py = (int)lua_tointeger(l, -1);
        lua_pop(l, 1);
        snprintf(buf, sizeof(buf), "%d", px);
        ok = lwm_style_set(s, "padding_x", buf);
        snprintf(buf, sizeof(buf), "%d", py);
        ok = ok && lwm_style_set(s, "padding_y", buf);
      }
    } else if (lua_type(l, -1) == LUA_TNUMBER) {
      snprintf(buf, sizeof(buf), "%d", (int)lua_tointeger(l, -1));
      ok = lwm_style_set(s, k, buf);
    } else if (lua_type(l, -1) == LUA_TSTRING) {
      ok = lwm_style_set(s, k, lua_tostring(l, -1));
    }
    if (!ok) {
      lwarn(l, "invalid style setting %s.%s", what, k);
    }
    lua_pop(l, 1);
  }
}

static void theme_apply_table(lua_State *l, int t) {
  char buf[512];

  t = lua_absindex(l, t);
  if (lua_getfield(l, t, "colors") == LUA_TTABLE) {
    lua_pushnil(l);
    while (lua_next(l, -2)) {
      lwm_color_t col;
      if (lua_type(l, -2) == LUA_TSTRING && lua_isstring(l, -1) &&
          lwm_color_parse(lua_tostring(l, -1), &col)) {
        lwm_theme_palette_set(&g_wm.theme, lua_tostring(l, -2), &col);
      } else {
        lwarn(l, "invalid palette color '%s'", lua_tostring(l, -2));
      }
      lua_pop(l, 1);
    }
  }
  lua_pop(l, 1);
  lua_pushnil(l);
  while (lua_next(l, t)) {
    const char *k = lua_type(l, -2) == LUA_TSTRING ? lua_tostring(l, -2) : NULL;
    const char *v = NULL;

    if (!k) {
      lua_pop(l, 1);
      continue;
    }
    if (strcmp(k, "name") == 0 || strcmp(k, "description") == 0 || strcmp(k, "author") == 0 ||
        strcmp(k, "colors") == 0 || strcmp(k, "extra") == 0) {
      lua_pop(l, 1);
      continue;
    }
    if (lua_istable(l, -1) && lwm_style_index(k) >= 0) {
      style_apply_table(l, -1, &g_wm.theme.styles[lwm_style_index(k)], k);
      lua_pop(l, 1);
      continue;
    }
    if (strcmp(k, "styles") == 0 && lua_istable(l, -1)) {
      lua_pushnil(l);
      while (lua_next(l, -2)) {
        if (lua_type(l, -2) == LUA_TSTRING && lua_istable(l, -1)) {
          style_apply_table(l, -1, lwm_theme_named_style(&g_wm.theme, lua_tostring(l, -2), 1),
                            lua_tostring(l, -2));
        } else {
          lwarn(l, "theme.styles entries must be name = { ... }");
        }
        lua_pop(l, 1);
      }
      lua_pop(l, 1);
      continue;
    }
    switch (lua_type(l, -1)) {
    case LUA_TSTRING:
      v = lua_tostring(l, -1);
      break;
    case LUA_TNUMBER:
      snprintf(buf, sizeof(buf), "%lld", (long long)lua_tonumber(l, -1));
      v = buf;
      break;
    case LUA_TBOOLEAN:
      v = lua_toboolean(l, -1) ? "true" : "false";
      break;
    case LUA_TTABLE: {
      lua_Integer i, n = (lua_Integer)lua_rawlen(l, -1);
      buf[0] = '\0';
      for (i = 1; i <= n; i++) {
        lua_rawgeti(l, -1, i);
        if (lua_isstring(l, -1)) {
          strncat(buf, lua_tostring(l, -1), sizeof(buf) - strlen(buf) - 2);
          strcat(buf, " ");
        }
        lua_pop(l, 1);
      }
      if (n == 0) {
        snprintf(buf, sizeof(buf), "none");
      }
      v = buf;
      break;
    }
    default:
      break;
    }
    if (!v || !lwm_theme_set(&g_wm.theme, k, v)) {
      lwarn(l, "invalid theme setting '%s'", k);
    }
    lua_pop(l, 1);
  }
}

static int l_theme(lua_State *l) {
  need_loading(l, "theme");
  luaL_checktype(l, 1, LUA_TTABLE);
  theme_apply_table(l, 1);
  return 0;
}

static int find_file(const char *name, const char *subdir, char *out, size_t size) {
  int n, i;

  if (strchr(name, '/')) {
    n = name[0] == '/' ? snprintf(out, size, "%s", name)
                       : snprintf(out, size, "%s/%s", g_config_dir, name);
    return n > 0 && (size_t)n < size && access(out, R_OK) == 0;
  }
  for (i = 0; i < g_nsearch; i++) {
    n = snprintf(out, size, "%s/%s/%s.lua", g_search_dirs[i], subdir, name);
    if (n > 0 && (size_t)n < size && access(out, R_OK) == 0) {
      return 1;
    }
  }
  return 0;
}

static char g_current_theme[128];

static int l_load_theme(lua_State *l) {
  const char *name = luaL_checkstring(l, 1);
  char path[PATH_MAX];

  need_loading(l, "load_theme");
  if (!find_file(name, "themes", path, sizeof(path)) &&
      !(strcmp(name, "default") == 0 && find_file("retro", "themes", path, sizeof(path)))) {
    lwarn(l, "theme '%s' not found", name);
    return 0;
  }
  snprintf(g_current_theme, sizeof(g_current_theme), "%s",
           strcmp(name, "default") == 0 ? "retro" : name);
  if (luaL_loadfile(l, path) != LUA_OK) {
    lwarn(l, "%s", lua_tostring(l, -1));
    lua_pop(l, 1);
    return 0;
  }
  lua_call(l, 0, 1);
  if (!lua_istable(l, -1)) {
    lwarn(l, "theme '%s' did not return a table", name);
    return 0;
  }
  theme_apply_table(l, -1);
  return 1;
}

static int cmp_cstr(const void *a, const void *b) {
  return strcmp(*(char *const *)a, *(char *const *)b);
}

static int l_themes(lua_State *l) {
  char **ids = NULL, path[PATH_MAX * 2];
  int n = 0, i, d, out = 1;

  for (d = 0; d < g_nsearch; d++) {
    DIR *dir;
    struct dirent *de;
    snprintf(path, sizeof(path), "%s/themes", g_search_dirs[d]);
    if (!(dir = opendir(path))) {
      continue;
    }
    while ((de = readdir(dir))) {
      size_t len = strlen(de->d_name);
      char id[256];
      int dup = 0;
      if (len < 5 || strcmp(de->d_name + len - 4, ".lua") != 0 || len - 4 >= sizeof(id)) {
        continue;
      }
      memcpy(id, de->d_name, len - 4);
      id[len - 4] = '\0';
      for (i = 0; i < n && !dup; i++) {
        dup = strcmp(ids[i], id) == 0;
      }
      if (dup) {
        continue;
      }
      ids = lwm_xrealloc(ids, (n + 1) * sizeof(*ids));
      ids[n++] = lwm_xstrdup(id);
    }
    closedir(dir);
  }
  qsort(ids, n, sizeof(*ids), cmp_cstr);
  lua_newtable(l);
  for (i = 0; i < n; i++) {
    char file[PATH_MAX];
    if (find_file(ids[i], "themes", file, sizeof(file))) {
      lua_createtable(l, 0, 4);
      lua_pushstring(l, ids[i]);
      lua_setfield(l, -2, "id");
      lua_pushstring(l, file);
      lua_setfield(l, -2, "path");
      if (luaL_loadfile(l, file) == LUA_OK && lua_pcall(l, 0, 1, 0) == LUA_OK &&
          lua_istable(l, -1)) {
        lua_getfield(l, -1, "name");
        lua_setfield(l, -3, "name");
        lua_getfield(l, -1, "description");
        lua_setfield(l, -3, "description");
      }
      lua_pop(l, 1);
      lua_getfield(l, -1, "name");
      if (lua_isnil(l, -1)) {
        lua_pushstring(l, ids[i]);
        lua_setfield(l, -3, "name");
      }
      lua_pop(l, 1);
      lua_rawseti(l, -2, out++);
    }
    free(ids[i]);
  }
  free(ids);
  return 1;
}

static int l_theme_choice(lua_State *l) {
  const char *def = luaL_optstring(l, 1, "retro");
  char path[PATH_MAX], file[PATH_MAX], *saved;

  lwm_state_path(path, sizeof(path), "theme");
  if ((saved = lwm_read_file(path))) {
    char *name = lwm_trim(saved);
    if (*name && find_file(name, "themes", file, sizeof(file))) {
      lua_pushstring(l, name);
      free(saved);
      return 1;
    }
    free(saved);
  }
  lua_pushstring(l, def);
  return 1;
}

static int l_set_theme(lua_State *l) {
  const char *id = luaL_checkstring(l, 1);
  char path[PATH_MAX], file[PATH_MAX];

  if (!find_file(id, "themes", file, sizeof(file))) {
    return luaL_error(l, "no theme named '%s'", id);
  }
  lwm_state_path(path, sizeof(path), "theme");
  if (!lwm_write_file(path, id)) {
    return luaL_error(l, "cannot save theme choice to %s", path);
  }
  g_wm.reload = 1;
  return 0;
}

static int l_color(lua_State *l) {
  lwm_color_t c;
  const char *n = luaL_checkstring(l, 1);
  if (!lwm_color_parse(n[0] == '$' ? n : lua_pushfstring(l, "$%s", n), &c)) {
    return 0;
  }
  {
    char buf[16];
    snprintf(buf, sizeof(buf), "#%02x%02x%02x%02x", (int)(c.r * 255 + .5), (int)(c.g * 255 + .5),
             (int)(c.b * 255 + .5), (int)(c.a * 255 + .5));
    lua_pushstring(l, buf);
  }
  return 1;
}

static int l_current_theme(lua_State *l) {
  lua_pushstring(l, g_current_theme);
  return 1;
}

static int to_action(lua_State *l, int idx, lwm_action_t *a) {
  memset(a, 0, sizeof(*a));
  a->ref = LUA_NOREF;
  if (lua_isnoneornil(l, idx) || (lua_isboolean(l, idx) && !lua_toboolean(l, idx))) {
    a->type = LWM_ACT_NONE;
    return 1;
  }
  if (lua_isfunction(l, idx)) {
    lua_pushvalue(l, idx);
    a->type = LWM_ACT_LUA;
    a->ref = luaL_ref(l, LUA_REGISTRYINDEX);
    return 1;
  }
  if (lua_type(l, idx) == LUA_TSTRING && lwm_parse_action_string(lua_tostring(l, idx), a)) {
    return 1;
  }
  lwarn(l, "invalid action '%s'", luaL_tolstring(l, idx, NULL));
  lua_pop(l, 1);
  return 0;
}

static int l_key(lua_State *l) {
  const char *combo = luaL_checkstring(l, 1);
  unsigned int mod;
  KeySym sym;
  lwm_action_t a;

  if (!lwm_parse_key_combo(combo, &mod, &sym)) {
    lwarn(l, "invalid key '%s'", combo);
    return 0;
  }
  if (to_action(l, 2, &a)) {
    lwm_config_bind_key(mod, sym, a);
  }
  if (!g_loading) {
    lwm_wm_grab_keys();
  }
  return 0;
}

static int l_button(lua_State *l) {
  const char *ctxs = luaL_checkstring(l, 1), *combo = luaL_checkstring(l, 2);
  unsigned int mod, button;
  int ctx;
  lwm_action_t a;
  lwm_client_t *c;

  if (!lwm_parse_context(ctxs, &ctx)) {
    lwarn(l, "invalid context '%s' (root, title, titledouble, frame, window, any)", ctxs);
    return 0;
  }
  if (!lwm_parse_button_combo(combo, &mod, &button)) {
    lwarn(l, "invalid button '%s'", combo);
    return 0;
  }
  if (lua_istable(l, 3)) {
    static const char *names[LWM_GESTURE_LAST] = {"click", "double", "drag", "hold"};
    lwm_action_t gest[LWM_GESTURE_LAST];
    int g;
    for (g = 0; g < LWM_GESTURE_LAST; g++) {
      lua_getfield(l, 3, names[g]);
      if (!to_action(l, lua_gettop(l), &gest[g])) {
        gest[g] = (lwm_action_t){LWM_ACT_NONE, NULL, LUA_NOREF};
      }
      lua_pop(l, 1);
    }
    lwm_config_bind_mouse_gestures(mod, button, ctx, gest);
  } else if (to_action(l, 3, &a)) {
    lwm_config_bind_mouse(mod, button, ctx, a);
  }
  if (!g_loading) {
    for (c = g_wm.clients; c; c = c->next) {
      lwm_client_grab_buttons(c, c == g_wm.focused);
    }
  }
  return 0;
}

static int start_job(const char *cmd, int ref) {
  int p[2];
  pid_t pid;
  job_t *j;

  if (pipe(p) < 0) {
    return -1;
  }
  pid = fork();
  if (pid < 0) {
    close(p[0]);
    close(p[1]);
    return -1;
  }
  if (pid == 0) {
    struct sigaction sa;
    dup2(p[1], STDOUT_FILENO);
    close(p[0]);
    close(p[1]);
    if (g_wm.dpy) {
      close(ConnectionNumber(g_wm.dpy));
    }
    setsid();
    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = SIG_DFL;
    sigaction(SIGCHLD, &sa, NULL);
    sigaction(SIGPIPE, &sa, NULL);
    execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
    _exit(127);
  }
  close(p[1]);
  fcntl(p[0], F_SETFD, FD_CLOEXEC);
  fcntl(p[0], F_SETFL, O_NONBLOCK);
  g_jobs = lwm_xrealloc(g_jobs, (g_njobs + 1) * sizeof(*g_jobs));
  j = &g_jobs[g_njobs++];
  memset(j, 0, sizeof(*j));
  j->pid = pid;
  j->fd = p[0];
  j->ref = ref;
  return 0;
}

static int l_spawn(lua_State *l) {
  const char *cmd = luaL_checkstring(l, 1);
  if (lua_isfunction(l, 2)) {
    int ref;
    lua_pushvalue(l, 2);
    ref = luaL_ref(l, LUA_REGISTRYINDEX);
    if (start_job(cmd, ref) < 0) {
      luaL_unref(l, LUA_REGISTRYINDEX, ref);
      return luaL_error(l, "cannot run '%s': %s", cmd, strerror(errno));
    }
  } else {
    lwm_spawn(cmd);
  }
  return 0;
}

static int l_autostart(lua_State *l) {
  if (g_wm.first_start) {
    lwm_spawn(luaL_checkstring(l, 1));
  }
  return 0;
}

static int l_on(lua_State *l) {
  const char *ev = luaL_checkstring(l, 1);
  luaL_checktype(l, 2, LUA_TFUNCTION);
  lua_rawgeti(l, LUA_REGISTRYINDEX, g_hooks_ref);
  if (lua_getfield(l, -1, ev) != LUA_TTABLE) {
    lua_pop(l, 1);
    lua_newtable(l);
    lua_pushvalue(l, -1);
    lua_setfield(l, -3, ev);
  }
  lua_pushvalue(l, 2);
  lua_rawseti(l, -2, (lua_Integer)lua_rawlen(l, -2) + 1);
  return 0;
}

static int add_timer(lua_State *l, int repeat) {
  double secs = luaL_checknumber(l, 1);
  script_timer_t *t;

  luaL_checktype(l, 2, LUA_TFUNCTION);
  g_timers = lwm_xrealloc(g_timers, (g_ntimers + 1) * sizeof(*g_timers));
  t = &g_timers[g_ntimers++];
  t->id = g_next_timer_id++;
  t->interval = MAX((long long)(secs * 1000), repeat ? 10 : 0);
  t->next = lwm_now_ms() + t->interval;
  t->repeat = repeat;
  lua_pushvalue(l, 2);
  t->ref = luaL_ref(l, LUA_REGISTRYINDEX);
  lua_pushinteger(l, t->id);
  return 1;
}

static int l_timer(lua_State *l) {
  return add_timer(l, 1);
}
static int l_after(lua_State *l) {
  return add_timer(l, 0);
}

static void remove_timer(int i) {
  luaL_unref(L, LUA_REGISTRYINDEX, g_timers[i].ref);
  memmove(&g_timers[i], &g_timers[i + 1], (g_ntimers - i - 1) * sizeof(*g_timers));
  g_ntimers--;
}

static int l_stop_timer(lua_State *l) {
  int id = (int)luaL_checkinteger(l, 1), i;
  for (i = 0; i < g_ntimers; i++) {
    if (g_timers[i].id == id) {
      remove_timer(i);
      break;
    }
  }
  return 0;
}

static int l_clients(lua_State *l) {
  lwm_client_t *c;
  int i = 1;
  lua_newtable(l);
  for (c = g_wm.clients; c; c = c->next) {
    push_client(l, c);
    lua_rawseti(l, -2, i++);
  }
  return 1;
}

static int l_compositing(lua_State *l) {
  lua_pushboolean(l, lwm_ewmh_compositing());
  return 1;
}

static int l_focused(lua_State *l) {
  push_client(l, g_wm.focused);
  return 1;
}

static int l_screens(lua_State *l) {
  int i;
  lua_createtable(l, g_wm.nmons, 0);
  for (i = 0; i < g_wm.nmons; i++) {
    lwm_rect_t g = g_wm.mons[i].geom, w = g_wm.mons[i].work;
    push_rect(l, g.x, g.y, g.w, g.h);
    push_rect(l, w.x, w.y, w.w, w.h);
    lua_setfield(l, -2, "workarea");
    lua_rawseti(l, -2, i + 1);
  }
  return 1;
}

static int l_pointer(lua_State *l) {
  int x = 0, y = 0;
  lwm_pointer_position(&x, &y);
  lua_pushinteger(l, x);
  lua_pushinteger(l, y);
  return 2;
}

static int l_desktop(lua_State *l) {
  lua_pushinteger(l, g_wm.desktop + 1);
  return 1;
}
static int l_desktop_count(lua_State *l) {
  lua_pushinteger(l, g_wm.cfg.ndesktops);
  return 1;
}
static int l_goto_desktop(lua_State *l) {
  lwm_desktop_goto((int)luaL_checkinteger(l, 1) - 1);
  return 0;
}

static int l_desktop_names(lua_State *l) {
  int i;
  lua_createtable(l, g_wm.cfg.ndesktops, 0);
  for (i = 0; i < g_wm.cfg.ndesktops; i++) {
    lua_pushstring(l, g_wm.cfg.desktop_names[i]);
    lua_rawseti(l, -2, i + 1);
  }
  return 1;
}

static int l_focus_next(lua_State *l) {
  lwm_client_cycle(+1);
  return 0;
}
static int l_focus_prev(lua_State *l) {
  lwm_client_cycle(-1);
  return 0;
}
static int l_reload(lua_State *l) {
  g_wm.reload = 1;
  return 0;
}
static int l_restart(lua_State *l) {
  g_wm.restart = 1;
  g_wm.running = 0;
  return 0;
}
static int l_quit(lua_State *l) {
  g_wm.running = 0;
  return 0;
}

static int l_log(lua_State *l) {
  int i, n = lua_gettop(l);
  luaL_Buffer b;
  luaL_buffinit(l, &b);
  for (i = 1; i <= n; i++) {
    if (i > 1) {
      luaL_addchar(&b, ' ');
    }
    luaL_tolstring(l, i, NULL);
    luaL_addvalue(&b);
  }
  luaL_pushresult(&b);
  fprintf(stderr, "lwm: lua: %s\n", lua_tostring(l, -1));
  return 0;
}

static const char *opt_string_field(lua_State *l, int t, const char *k) {
  const char *s = NULL;
  if (lua_getfield(l, t, k) == LUA_TSTRING) {
    s = lua_tostring(l, -1);
  }
  lua_pop(l, 1);
  return s;
}

static int widget_constructor(lua_State *l, const char *type) {
  if (lua_isnoneornil(l, 1)) {
    lua_newtable(l);
  } else {
    luaL_checktype(l, 1, LUA_TTABLE);
  }
  lua_settop(l, 1);
  if (type) {
    lua_pushstring(l, type);
    lua_setfield(l, 1, "type");
  }
  luaL_setmetatable(l, WIDGET_MT);
  return 1;
}

static int l_widget(lua_State *l) {
  return widget_constructor(l, NULL);
}
static int l_w_taskbar(lua_State *l) {
  return widget_constructor(l, "taskbar");
}
static int l_w_clock(lua_State *l) {
  return widget_constructor(l, "clock");
}
static int l_w_systray(lua_State *l) {
  return widget_constructor(l, "systray");
}
static int l_w_launchers(lua_State *l) {
  return widget_constructor(l, "launchers");
}
static int l_w_pager(lua_State *l) {
  return widget_constructor(l, "pager");
}

static int l_w_spacer(lua_State *l) {
  lua_Integer w = luaL_optinteger(l, 1, 8);
  lua_createtable(l, 0, 2);
  lua_pushstring(l, "spacer");
  lua_setfield(l, -2, "type");
  lua_pushinteger(l, w);
  lua_setfield(l, -2, "width");
  luaL_setmetatable(l, WIDGET_MT);
  return 1;
}

static int widget_refresh_m(lua_State *l) {
  luaL_checktype(l, 1, LUA_TTABLE);
  if (lua_getfield(l, 1, "_index") == LUA_TNUMBER) {
    lwm_widget_refresh((int)lua_tointeger(l, -1));
  }
  return 0;
}

static int widget_set_m(lua_State *l) {
  lwm_widget_t *w;
  luaL_checktype(l, 1, LUA_TTABLE);
  lua_settop(l, 4);
  if (lua_getfield(l, 1, "_index") != LUA_TNUMBER) {
    return luaL_error(l, "widget is not on the bar");
  }
  w = lwm_bar_widget((int)lua_tointeger(l, -1));
  lua_pop(l, 1);
  if (w) {
    lwm_widget_set_content(w, luaL_optstring(l, 2, ""), luaL_optstring(l, 3, NULL),
                           luaL_optstring(l, 4, NULL));
  }
  return 0;
}

static int opt_bool_field(lua_State *l, int t, const char *k, int def) {
  int v = def;
  if (lua_getfield(l, t, k) != LUA_TNIL) {
    v = lua_toboolean(l, -1);
  }
  lua_pop(l, 1);
  return v;
}

static void add_pinned(lua_State *l, int idx, lwm_widget_t *w) {
  if (lua_type(l, idx) == LUA_TSTRING) {
    const char *id = lua_tostring(l, idx);
    lwm_desktop_entry_t *e = lwm_desktop_find(id);
    if (e) {
      char *cmd = lwm_desktop_command(e);
      lwm_widget_add_app(w, e->name, cmd, e->icon);
      free(cmd);
    } else {
      lwm_widget_add_app(w, id, id, id);
    }
  } else if (lua_istable(l, idx)) {
    const char *d = opt_string_field(l, idx, "desktop");
    lwm_desktop_entry_t *e = d ? lwm_desktop_find(d) : NULL;
    const char *name = opt_string_field(l, idx, "name"), *exec = opt_string_field(l, idx, "exec");
    const char *icon = opt_string_field(l, idx, "icon");
    char *cmd = e ? lwm_desktop_command(e) : NULL;
    lwm_widget_add_app(w,
                       name ? name
                       : e  ? e->name
                            : exec,
                       exec ? exec : cmd,
                       icon ? icon
                       : e  ? e->icon
                            : exec);
    free(cmd);
  } else {
    lwarn(l, "launchers: entries must be strings or tables");
  }
}

static void widget_options(lua_State *l, int wt, lwm_widget_t *w) {
  static const char *shorthands[] = {"fg", "bg", "font", "border", "radius", "icon_size"};
  size_t i;
  lua_Integer j, n;

  switch (lua_getfield(l, wt, "style")) {
  case LUA_TTABLE:
    style_apply_table(l, -1, &w->style, "style");
    break;
  case LUA_TSTRING:
    w->style_name = lwm_xstrdup(lua_tostring(l, -1));
    break;
  default:
    break;
  }
  lua_pop(l, 1);
  for (i = 0; i < LENGTH(shorthands); i++) {
    int ty = lua_getfield(l, wt, shorthands[i]);
    if ((ty == LUA_TSTRING || ty == LUA_TNUMBER) &&
        !lwm_style_set(&w->style, shorthands[i], lua_tostring(l, -1))) {
      lwarn(l, "invalid widget %s '%s'", shorthands[i], lua_tostring(l, -1));
    } else if (ty == LUA_TTABLE && strcmp(shorthands[i], "bg") == 0) {
      lua_newtable(l);
      lua_pushvalue(l, -2);
      lua_setfield(l, -2, "bg");
      style_apply_table(l, -1, &w->style, "bg");
      lua_pop(l, 1);
    }
    lua_pop(l, 1);
  }
  w->markup = opt_bool_field(l, wt, "markup", 0);
  w->show_icons = opt_bool_field(l, wt, "show_icons", 1);
  w->show_titles = opt_bool_field(l, wt, "show_titles", 1);
  w->all_desktops = opt_bool_field(l, wt, "all_desktops", 0);
  w->show_names = opt_bool_field(l, wt, "show_names", 0);
  w->tags = opt_bool_field(l, wt, "tags", 0);
  w->marks = LWM_TAG_MARK_SQUARE;
  {
    const char *m = opt_string_field(l, wt, "marks");
    if (m && lwm_strieq(m, "dot")) {
      w->marks = LWM_TAG_MARK_DOT;
    } else if (m && lwm_strieq(m, "bright")) {
      w->marks = LWM_TAG_MARK_BRIGHT;
    } else if (m && lwm_strieq(m, "none")) {
      w->marks = LWM_TAG_MARK_NONE;
    } else if (m && !lwm_strieq(m, "square")) {
      lwarn(l, "invalid pager marks '%s' (square, dot, bright, none)", m);
    }
  }
  w->expand = opt_bool_field(l, wt, "expand", 0);
  w->align = LWM_ALIGN_CENTER;
  {
    const char *a = opt_string_field(l, wt, "align");
    if (a && lwm_strieq(a, "left")) {
      w->align = LWM_ALIGN_LEFT;
    } else if (a && lwm_strieq(a, "right")) {
      w->align = LWM_ALIGN_RIGHT;
    } else if (a && !lwm_strieq(a, "center")) {
      lwarn(l, "invalid widget align '%s' (left, center, right)", a);
    }
  }
  if (lua_getfield(l, wt, "screen") == LUA_TNUMBER) {
    w->screen = (int)lua_tointeger(l, -1) - 1;
  }
  lua_pop(l, 1);
  if (w->type == LWM_W_LAUNCHERS) {
    n = (lua_Integer)lua_rawlen(l, wt);
    for (j = 1; j <= n; j++) {
      lua_rawgeti(l, wt, j);
      add_pinned(l, lua_gettop(l), w);
      lua_pop(l, 1);
    }
  }
}

static void add_section(lua_State *l, int t, const char *name, int section) {
  lua_Integer i, n;

  if (lua_getfield(l, t, name) != LUA_TTABLE) {
    lua_pop(l, 1);
    return;
  }
  n = (lua_Integer)lua_rawlen(l, -1);
  for (i = 1; i <= n; i++) {
    lwm_widget_type_t type = LWM_W_LUA;
    const char *ts;
    lwm_widget_t *w;
    int idx, wt;

    lua_rawgeti(l, -1, i);
    if (lua_type(l, -1) == LUA_TSTRING) {
      lua_newtable(l);
      lua_pushvalue(l, -2);
      lua_setfield(l, -2, "type");
      lua_remove(l, -2);
      luaL_setmetatable(l, WIDGET_MT);
    }
    if (!lua_istable(l, -1)) {
      lwarn(l, "bar.%s[%d] is not a widget", name, (int)i);
      lua_pop(l, 1);
      continue;
    }
    wt = lua_gettop(l);
    ts = opt_string_field(l, wt, "type");
    if (ts && lwm_strieq(ts, "taskbar")) {
      type = LWM_W_TASKBAR;
    } else if (ts && lwm_strieq(ts, "clock")) {
      type = LWM_W_CLOCK;
    } else if (ts && lwm_strieq(ts, "spacer")) {
      type = LWM_W_SPACER;
    } else if (ts && lwm_strieq(ts, "systray")) {
      type = LWM_W_SYSTRAY;
    } else if (ts && lwm_strieq(ts, "launchers")) {
      type = LWM_W_LAUNCHERS;
    } else if (ts && lwm_strieq(ts, "pager")) {
      type = LWM_W_PAGER;
    } else if (ts && !lwm_strieq(ts, "lua")) {
      lwarn(l, "unknown widget type '%s'", ts);
    }

    lua_pushvalue(l, wt);
    idx = lwm_bar_add_widget(type, section, luaL_ref(l, LUA_REGISTRYINDEX));
    lua_pushinteger(l, idx);
    lua_setfield(l, wt, "_index");
    w = lwm_bar_widget(idx);

    if (lua_getfield(l, wt, "width") == LUA_TNUMBER) {
      w->width = (int)lua_tointeger(l, -1);
    }
    lua_pop(l, 1);
    if (type == LWM_W_CLOCK) {
      const char *f = opt_string_field(l, wt, "format");
      w->format = lwm_xstrdup(f ? f : "%H:%M");
    }
    if (lua_getfield(l, wt, "interval") == LUA_TNUMBER) {
      w->interval_ms = (long long)(lua_tonumber(l, -1) * 1000);
    }
    lua_pop(l, 1);
    widget_options(l, wt, w);
    lwm_widget_set_content(w, opt_string_field(l, wt, "text"), NULL, NULL);
    w->next_update = 0;
    lua_pop(l, 1);
  }
  lua_pop(l, 1);
}

static int l_bar(lua_State *l) {
  const char *v;
  lwm_panel_t *p;

  need_loading(l, "bar");
  if (lua_isboolean(l, 1) && !lua_toboolean(l, 1)) {
    lwm_bar_config_reset();
    return 0;
  }
  luaL_checktype(l, 1, LUA_TTABLE);
  p = lwm_bar_add_panel();
  if ((v = opt_string_field(l, 1, "position"))) {
    if (lwm_strieq(v, "top")) {
      p->top = 1;
    } else if (!lwm_strieq(v, "bottom")) {
      lwarn(l, "invalid bar position '%s' (top, bottom)", v);
    }
  }
  if (lua_getfield(l, 1, "height") == LUA_TNUMBER) {
    p->height = (int)lua_tointeger(l, -1);
  }
  lua_pop(l, 1);
  switch (lua_getfield(l, 1, "width")) {
  case LUA_TNUMBER:
    p->width = (int)lua_tointeger(l, -1);
    break;
  case LUA_TSTRING:
    if (sscanf(lua_tostring(l, -1), "%d%%", &p->width_pct) != 1) {
      lwarn(l, "invalid bar width '%s' (px or \"N%%\")", lua_tostring(l, -1));
    }
    p->width_pct = CLAMP(p->width_pct, 0, 100);
    break;
  default:
    break;
  }
  lua_pop(l, 1);
  if ((v = opt_string_field(l, 1, "align"))) {
    p->align = lwm_strieq(v, "left")    ? LWM_ALIGN_LEFT
               : lwm_strieq(v, "right") ? LWM_ALIGN_RIGHT
                                        : LWM_ALIGN_CENTER;
  }
  switch (lua_getfield(l, 1, "margin")) {
  case LUA_TNUMBER:
    p->margin_x = p->margin_y = (int)lua_tointeger(l, -1);
    break;
  case LUA_TTABLE:
    lua_rawgeti(l, -1, 1);
    lua_rawgeti(l, -2, 2);
    p->margin_x = (int)lua_tointeger(l, -2);
    p->margin_y = (int)lua_tointeger(l, -1);
    lua_pop(l, 2);
    break;
  default:
    break;
  }
  lua_pop(l, 1);
  p->autohide = opt_bool_field(l, 1, "autohide", 0);
  switch (lua_getfield(l, 1, "screen")) {
  case LUA_TNUMBER:
    p->screen = (int)lua_tointeger(l, -1) - 1;
    break;
  case LUA_TSTRING:
    p->screen = -1;
    break;
  default:
    break;
  }
  lua_pop(l, 1);
  switch (lua_getfield(l, 1, "style")) {
  case LUA_TTABLE:
    style_apply_table(l, -1, &p->style, "bar.style");
    break;
  case LUA_TSTRING:
    p->style_name = lwm_xstrdup(lua_tostring(l, -1));
    break;
  default:
    break;
  }
  lua_pop(l, 1);
  add_section(l, 1, "left", LWM_SEC_LEFT);
  add_section(l, 1, "center", LWM_SEC_CENTER);
  add_section(l, 1, "right", LWM_SEC_RIGHT);
  return 0;
}

void lwm_script_widget_update(lwm_widget_t *w) {
  const char *fg, *bg, *text = "";
  int t, extra = 0;

  if (!L || w->ref == LUA_NOREF) {
    return;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, w->ref);
  t = lua_gettop(L);
  if (lua_getfield(L, t, "update") != LUA_TFUNCTION) {
    lua_pop(L, 2);
    return;
  }
  lua_pushvalue(L, t);
  if (!pcall(1, 1, "widget update", NULL)) {
    lwm_widget_set_content(w, "error", "#ffffff", "#bf616a");
    lua_pop(L, 1);
    return;
  }
  fg = bg = NULL;
  if (lua_istable(L, -1)) {
    const char *v;
    if ((v = opt_string_field(L, lua_gettop(L), "text"))) {
      text = v;
    }
    if ((v = opt_string_field(L, lua_gettop(L), "fg"))) {
      fg = v;
    }
    if ((v = opt_string_field(L, lua_gettop(L), "bg"))) {
      bg = v;
    }
    if (lua_getfield(L, -1, "markup") != LUA_TNIL && lua_toboolean(L, -1) != w->markup) {
      w->markup = lua_toboolean(L, -1);
      lwm_bar_mark_dirty();
    }
    lua_pop(L, 1);
  } else if (!lua_isnil(L, -1)) {
    text = luaL_tolstring(L, -1, NULL);
    extra = 1;
  }
  lwm_widget_set_content(w, text, fg, bg);
  lua_pop(L, 2 + extra);
}

int lwm_script_widget_click(lwm_widget_t *w, unsigned int button, lwm_client_t *c) {
  if (!L || w->ref == LUA_NOREF) {
    return 0;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, w->ref);
  if (lua_getfield(L, -1, "click") != LUA_TFUNCTION) {
    lua_pop(L, 2);
    return 0;
  }
  lua_pushvalue(L, -2);
  lua_pushinteger(L, button);
  push_client(L, c);
  pcall(3, 0, "widget click", NULL);
  lua_pop(L, 1);
  return 1;
}

static int l_launcher(lua_State *l) {
  const char *mode = luaL_optstring(l, 1, "apps");
  if (lwm_strieq(mode, "run")) {
    lwm_launcher_open_run();
  } else if (lwm_strieq(mode, "apps")) {
    lwm_launcher_open_apps();
  } else {
    return luaL_error(l, "unknown launcher mode '%s' (apps, run)", mode);
  }
  return 0;
}

static lwm_launcher_item_t *menu_items_from_table(lua_State *l, int idx, int *count) {
  lua_Integer i, n = (lua_Integer)lua_rawlen(l, idx);
  lwm_launcher_item_t *items = lwm_xcalloc(MAX(n, 1), sizeof(*items));

  idx = lua_absindex(l, idx);
  *count = 0;
  for (i = 1; i <= n; i++) {
    lwm_launcher_item_t *it = &items[*count];
    int t;
    lua_rawgeti(l, idx, i);
    t = lua_gettop(l);
    it->ref = it->sub_ref = LUA_NOREF;
    if (lua_type(l, t) == LUA_TSTRING) {
      const char *v = lua_tostring(l, t);
      it->separator = strcmp(v, "-") == 0 || strcmp(v, "") == 0;
      it->name = lwm_xstrdup(it->separator ? "" : v);
      if (!it->separator) {
        it->exec = lwm_xstrdup(v);
      }
    } else if (lua_istable(l, t)) {
      const char *v;
      it->separator = opt_bool_field(l, t, "separator", 0);
      it->name = lwm_xstrdup((v = opt_string_field(l, t, "name")) ? v : it->separator ? "" : "?");
      if ((v = opt_string_field(l, t, "desc"))) {
        it->desc = lwm_xstrdup(v);
      }
      if ((v = opt_string_field(l, t, "icon"))) {
        it->icon = lwm_xstrdup(v);
      }
      if ((v = opt_string_field(l, t, "keywords"))) {
        it->search = lwm_xstrdup(v);
      }
      lua_getfield(l, t, "submenu");
      if (lua_istable(l, -1) || lua_isfunction(l, -1)) {
        it->sub_ref = luaL_ref(l, LUA_REGISTRYINDEX);
      } else {
        lua_pop(l, 1);
      }
      lua_getfield(l, t, "action");
      if (lua_isfunction(l, -1)) {
        it->ref = luaL_ref(l, LUA_REGISTRYINDEX);
      } else {
        if (lua_isstring(l, -1)) {
          it->exec = lwm_xstrdup(lua_tostring(l, -1));
        }
        lua_pop(l, 1);
      }
    } else {
      lua_pop(l, 1);
      continue;
    }
    lua_pop(l, 1);
    (*count)++;
  }
  return items;
}

lwm_launcher_item_t *lwm_script_menu_items(int ref, int *count) {
  lwm_launcher_item_t *items = NULL;

  *count = 0;
  if (!L || ref == LUA_NOREF) {
    return NULL;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  if (lua_isfunction(L, -1) && !pcall(0, 1, "submenu", NULL)) {
    return NULL;
  }
  if (lua_istable(L, -1)) {
    items = menu_items_from_table(L, -1, count);
  }
  lua_pop(L, 1);
  return items;
}

static int l_menu(lua_State *l) {
  lwm_launcher_item_t *items;
  int count = 0, width = 0;
  const char *prompt;
  int at_pointer;

  luaL_checktype(l, 1, LUA_TTABLE);
  prompt = opt_string_field(l, 1, "prompt");
  if (lua_getfield(l, 1, "items") != LUA_TTABLE) {
    return luaL_error(l, "lwm.menu: 'items' must be a list");
  }
  items = menu_items_from_table(l, -1, &count);
  lua_pop(l, 1);
  at_pointer = opt_bool_field(l, 1, "at_pointer", 0);
  if (lua_getfield(l, 1, "width") == LUA_TNUMBER) {
    width = (int)lua_tointeger(l, -1);
  }
  lua_pop(l, 1);
  lwm_launcher_open_menu(prompt ? prompt : "Menu", items, count, at_pointer, width);
  return 0;
}

static int l_notify(lua_State *l) {
  const char *title, *body, *icon, *u;
  int urgency = 1, timeout = -1;
  unsigned int replaces = 0;

  if (lua_isstring(l, 1)) {
    lua_pushinteger(l, lwm_notify_show("lwm", lua_tostring(l, 1), "", "", 1, -1, 0, 0));
    return 1;
  }
  luaL_checktype(l, 1, LUA_TTABLE);
  title = opt_string_field(l, 1, "title");
  body = opt_string_field(l, 1, "body");
  icon = opt_string_field(l, 1, "icon");
  if ((u = opt_string_field(l, 1, "urgency"))) {
    urgency = lwm_strieq(u, "low") ? 0 : lwm_strieq(u, "critical") ? 2 : 1;
  }
  if (lua_getfield(l, 1, "timeout") == LUA_TNUMBER) {
    timeout = (int)(lua_tonumber(l, -1) * 1000);
  }
  lua_pop(l, 1);
  if (lua_getfield(l, 1, "replaces") == LUA_TNUMBER) {
    replaces = (unsigned int)lua_tointeger(l, -1);
  }
  lua_pop(l, 1);
  lua_pushinteger(
      l, lwm_notify_show("lwm", title ? title : "", body, icon, urgency, timeout, replaces, 0));
  return 1;
}

static int l_notify_close(lua_State *l) {
  lwm_notify_close((unsigned int)luaL_checkinteger(l, 1), 3);
  return 0;
}

static int l_layout(lua_State *l) {
  int d = (int)luaL_optinteger(l, 1, g_wm.desktop + 1) - 1;
  lua_pushstring(l, lwm_layout_name(lwm_layout_of(d)));
  return 1;
}

static int l_set_layout(lua_State *l) {
  const char *n = luaL_checkstring(l, 1);
  int lay = lwm_layout_from_name(n), d = (int)luaL_optinteger(l, 2, g_wm.desktop + 1) - 1;
  if (lay < 0) {
    return luaL_error(l, "unknown layout '%s' (floating, tile, bstack, grid, monocle)", n);
  }
  lwm_layout_set(d, lay);
  return 0;
}

static int l_layouts(lua_State *l) {
  int i;
  lua_createtable(l, LWM_LAYOUT_LAST, 0);
  for (i = 0; i < LWM_LAYOUT_LAST; i++) {
    lua_pushstring(l, lwm_layout_name(i));
    lua_rawseti(l, -2, i + 1);
  }
  return 1;
}

static int l_toggle_tiling(lua_State *l) {
  lwm_layout_toggle_tiling();
  return 0;
}
static int l_toggle_bar(lua_State *l) {
  lwm_bars_toggle();
  return 0;
}
static int l_bar_visible(lua_State *l) {
  lua_pushboolean(l, g_wm.barcfg.enabled && !g_wm.bars_hidden);
  return 1;
}

static int l_switcher(lua_State *l) {
  lwm_launcher_open_switcher(0, (int)luaL_optinteger(l, 1, 1));
  return 0;
}

static int l_apps(lua_State *l) {
  int i, n;
  lwm_desktop_scan();
  n = lwm_desktop_count();
  lua_createtable(l, n, 0);
  for (i = 0; i < n; i++) {
    lwm_desktop_entry_t *e = lwm_desktop_get(i);
    char *cmd = lwm_desktop_command(e);
    lua_createtable(l, 0, 8);
#define SETS(k, v)                                                                                 \
  do {                                                                                             \
    if (v) {                                                                                       \
      lua_pushstring(l, v);                                                                        \
      lua_setfield(l, -2, k);                                                                      \
    }                                                                                              \
  } while (0)
    SETS("id", e->id);
    SETS("name", e->name);
    SETS("generic", e->generic);
    SETS("comment", e->comment);
    SETS("exec", cmd);
    SETS("icon", e->icon);
    SETS("categories", e->categories);
#undef SETS
    lua_pushboolean(l, e->terminal);
    lua_setfield(l, -2, "terminal");
    lua_pushboolean(l, e->nodisplay);
    lua_setfield(l, -2, "hidden");
    lua_rawseti(l, -2, i + 1);
    free(cmd);
  }
  return 1;
}

const char *lwm_script_config_dir(void) {
  return g_config_dir;
}

void lwm_script_unref(int ref) {
  if (L && ref != LUA_NOREF) {
    luaL_unref(L, LUA_REGISTRYINDEX, ref);
  }
}

void lwm_script_call(int ref, lwm_client_t *c) {
  if (!L || ref == LUA_NOREF) {
    return;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  push_client(L, c);
  pcall(1, 0, "binding", NULL);
}

void lwm_script_emit(const char *event, lwm_client_t *c) {
  lua_Integer i, n;

  if (!L || g_hooks_ref == LUA_NOREF) {
    return;
  }
  lua_rawgeti(L, LUA_REGISTRYINDEX, g_hooks_ref);
  if (lua_getfield(L, -1, event) != LUA_TTABLE) {
    lua_pop(L, 2);
    return;
  }
  n = (lua_Integer)lua_rawlen(L, -1);
  for (i = 1; i <= n; i++) {
    lua_rawgeti(L, -1, i);
    push_client(L, c);
    pcall(1, 0, event, NULL);
  }
  lua_pop(L, 2);
}

long long lwm_script_tick(long long now) {
  long long next = -1;
  int i, n;
  int *due;

  if (!L) {
    return -1;
  }
  due = lwm_xcalloc(MAX(g_ntimers, 1), sizeof(*due));
  for (i = 0, n = 0; i < g_ntimers; i++) {
    if (g_timers[i].next <= now) {
      due[n++] = g_timers[i].id;
    }
  }
  for (i = 0; i < n; i++) {
    int j;
    for (j = 0; j < g_ntimers && g_timers[j].id != due[i]; j++)
      ;
    if (j == g_ntimers) {
      continue;
    }
    if (g_timers[j].repeat) {
      g_timers[j].next = now + g_timers[j].interval;
      lua_rawgeti(L, LUA_REGISTRYINDEX, g_timers[j].ref);
    } else {
      lua_rawgeti(L, LUA_REGISTRYINDEX, g_timers[j].ref);
      remove_timer(j);
    }
    pcall(0, 0, "timer", NULL);
  }
  free(due);
  for (i = 0; i < g_ntimers; i++) {
    if (next < 0 || g_timers[i].next < next) {
      next = g_timers[i].next;
    }
  }
  return next;
}

void lwm_script_fill_fds(fd_set *fds, int *maxfd) {
  int i;
  for (i = 0; i < g_njobs; i++) {
    FD_SET(g_jobs[i].fd, fds);
    *maxfd = MAX(*maxfd, g_jobs[i].fd);
  }
}

void lwm_script_handle_fds(fd_set *fds) {
  job_t *done = NULL;
  int ndone = 0, i;

  for (i = 0; i < g_njobs;) {
    job_t *j = &g_jobs[i];
    int finished = 0;
    if (FD_ISSET(j->fd, fds)) {
      char buf[4096];
      ssize_t r;
      while ((r = read(j->fd, buf, sizeof(buf))) > 0) {
        if (j->len + (size_t)r <= MAX_JOB_OUTPUT) {
          j->buf = lwm_xrealloc(j->buf, j->len + r + 1);
          memcpy(j->buf + j->len, buf, r);
          j->len += r;
        }
      }
      finished = r == 0 || (r < 0 && errno != EAGAIN && errno != EINTR);
    }
    if (finished) {
      close(j->fd);
      done = lwm_xrealloc(done, (ndone + 1) * sizeof(*done));
      done[ndone++] = *j;
      memmove(j, j + 1, (g_njobs - i - 1) * sizeof(*j));
      g_njobs--;
    } else {
      i++;
    }
  }
  for (i = 0; i < ndone; i++) {
    lua_rawgeti(L, LUA_REGISTRYINDEX, done[i].ref);
    luaL_unref(L, LUA_REGISTRYINDEX, done[i].ref);
    lua_pushlstring(L, done[i].buf ? done[i].buf : "", done[i].len);
    pcall(1, 0, "spawn callback", NULL);
    free(done[i].buf);
  }
  free(done);
}

static const luaL_Reg k_lwm_funcs[] = {{"options", l_options},
                                       {"theme", l_theme},
                                       {"load_theme", l_load_theme},
                                       {"key", l_key},
                                       {"button", l_button},
                                       {"spawn", l_spawn},
                                       {"autostart", l_autostart},
                                       {"on", l_on},
                                       {"timer", l_timer},
                                       {"after", l_after},
                                       {"stop_timer", l_stop_timer},
                                       {"clients", l_clients},
                                       {"focused", l_focused},
                                       {"screens", l_screens},
                                       {"pointer", l_pointer},
                                       {"focus_next", l_focus_next},
                                       {"focus_prev", l_focus_prev},
                                       {"reload", l_reload},
                                       {"restart", l_restart},
                                       {"quit", l_quit},
                                       {"log", l_log},
                                       {"compositing", l_compositing},
                                       {"bar", l_bar},
                                       {"widget", l_widget},
                                       {"launcher", l_launcher},
                                       {"menu", l_menu},
                                       {"apps", l_apps},
                                       {"switcher", l_switcher},
                                       {"notify", l_notify},
                                       {"notify_close", l_notify_close},
                                       {"layout", l_layout},
                                       {"set_layout", l_set_layout},
                                       {"layouts", l_layouts},
                                       {"toggle_tiling", l_toggle_tiling},
                                       {"toggle_bar", l_toggle_bar},
                                       {"bar_visible", l_bar_visible},
                                       {"desktop", l_desktop},
                                       {"desktop_count", l_desktop_count},
                                       {"themes", l_themes},
                                       {"theme_choice", l_theme_choice},
                                       {"set_theme", l_set_theme},
                                       {"current_theme", l_current_theme},
                                       {"color", l_color},
                                       {"goto_desktop", l_goto_desktop},
                                       {"desktop_names", l_desktop_names},
                                       {NULL, NULL}};

static const luaL_Reg k_widget_funcs[] = {{"taskbar", l_w_taskbar},
                                          {"clock", l_w_clock},
                                          {"spacer", l_w_spacer},
                                          {"systray", l_w_systray},
                                          {"launchers", l_w_launchers},
                                          {"pager", l_w_pager},
                                          {NULL, NULL}};

static void script_open(void) {

  L = luaL_newstate();
  if (!L) {
    lwm_die("cannot create Lua state");
  }
  luaL_openlibs(L);

  luaL_newmetatable(L, CLIENT_MT);
  luaL_newlib(L, k_client_methods);
  lua_pushcclosure(L, client_index, 1);
  lua_setfield(L, -2, "__index");
  lua_pushcfunction(L, client_eq);
  lua_setfield(L, -2, "__eq");
  lua_pushcfunction(L, client_tostring);
  lua_setfield(L, -2, "__tostring");
  lua_pop(L, 1);

  luaL_newmetatable(L, WIDGET_MT);
  lua_newtable(L);
  lua_pushcfunction(L, widget_refresh_m);
  lua_setfield(L, -2, "refresh");
  lua_pushcfunction(L, widget_set_m);
  lua_setfield(L, -2, "set");
  lua_setfield(L, -2, "__index");
  lua_pop(L, 1);

  lua_newtable(L);
  g_hooks_ref = luaL_ref(L, LUA_REGISTRYINDEX);

  luaL_newlib(L, k_lwm_funcs);
  luaL_newlib(L, k_widget_funcs);
  lua_setfield(L, -2, "widgets");
  lua_pushstring(L, LWM_VERSION);
  lua_setfield(L, -2, "version");
  lua_pushstring(L, LWM_DATADIR);
  lua_setfield(L, -2, "data_dir");
  lua_pushboolean(L, g_wm.first_start);
  lua_setfield(L, -2, "first_start");
  lua_pushstring(L, lwm_ipc_socket_path());
  lua_setfield(L, -2, "socket");
  lua_pushvalue(L, -1);
  lua_setglobal(L, "lwm");
  luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_LOADED_TABLE);
  lua_pushvalue(L, -2);
  lua_setfield(L, -2, "lwm");
  lua_pop(L, 2);

  {
    luaL_Buffer b;
    int i;
    lua_getglobal(L, "package");
    luaL_buffinit(L, &b);
    for (i = 0; i < g_nsearch; i++) {
      static const char *pats[] = {"/?.lua;", "/?/init.lua;", "/lua/?.lua;"};
      size_t k;
      for (k = 0; k < LENGTH(pats); k++) {
        luaL_addstring(&b, g_search_dirs[i]);
        luaL_addstring(&b, pats[k]);
      }
    }
    lua_getfield(L, -2, "path");
    luaL_addvalue(&b);
    luaL_pushresult(&b);
    lua_setfield(L, -2, "path");
    lua_pop(L, 1);
  }

  if (luaL_loadbuffer(L, k_prelude, sizeof(k_prelude) - 1, "=prelude") != LUA_OK ||
      !pcall(0, 0, "prelude", NULL)) {
    lwm_die("built-in Lua prelude failed");
  }
  if (luaL_loadbuffer(L, widgets_lua, sizeof(widgets_lua) - 1, "=widgets") != LUA_OK ||
      !pcall(0, 0, "widgets", NULL)) {
    lwm_die("built-in Lua widgets failed");
  }
}

int lwm_script_eval(const char *code, char **out) {
  int base, r, i, top;
  char *ret;
  luaL_Buffer b;

  *out = NULL;
  if (!L) {
    *out = lwm_xstrdup("no Lua state");
    return 0;
  }
  base = lua_gettop(L);
  ret = lwm_xmalloc(strlen(code) + 8);
  sprintf(ret, "return %s", code);
  if (luaL_loadbuffer(L, ret, strlen(ret), "=ipc") != LUA_OK) {
    lua_pop(L, 1);
    if (luaL_loadbuffer(L, code, strlen(code), "=ipc") != LUA_OK) {
      *out = lwm_xstrdup(lua_tostring(L, -1));
      lua_settop(L, base);
      free(ret);
      return 0;
    }
  }
  free(ret);
  lua_pushcfunction(L, traceback);
  lua_insert(L, base + 1);
  r = lua_pcall(L, 0, LUA_MULTRET, base + 1);
  if (r != LUA_OK) {
    *out = lwm_xstrdup(lua_tostring(L, -1) ? lua_tostring(L, -1) : "error");
    lua_settop(L, base);
    return 0;
  }
  top = lua_gettop(L);
  luaL_buffinit(L, &b);
  for (i = base + 2; i <= top; i++) {
    if (i > base + 2) {
      luaL_addchar(&b, '\n');
    }
    if (lua_type(L, i) == LUA_TSTRING) {
      lua_pushvalue(L, i);
    } else {
      lua_getglobal(L, "lwm");
      lua_getfield(L, -1, "_repr");
      lua_remove(L, -2);
      lua_pushvalue(L, i);
      if (lua_pcall(L, 1, 1, 0) != LUA_OK || !lua_isstring(L, -1)) {
        lua_pop(L, 1);
        luaL_tolstring(L, i, NULL);
      }
    }
    luaL_addvalue(&b);
  }
  luaL_pushresult(&b);
  *out = lwm_xstrdup(lua_tostring(L, -1));
  lua_settop(L, base);
  return 1;
}

static void script_close(void) {
  int i;
  for (i = 0; i < g_njobs; i++) {
    close(g_jobs[i].fd);
    free(g_jobs[i].buf);
  }
  free(g_jobs);
  g_jobs = NULL;
  g_njobs = 0;
  free(g_timers);
  g_timers = NULL;
  g_ntimers = 0;
  if (L) {
    lua_close(L);
  }
  L = NULL;
  g_hooks_ref = LUA_NOREF;
}

void lwm_script_shutdown(void) {
  lwm_bar_config_reset();
  script_close();
}

static void user_config_dir(char *out, size_t size) {
  const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
  if (xdg && *xdg) {
    snprintf(out, size, "%s/lwm", xdg);
  } else {
    snprintf(out, size, "%s/.config/lwm", home ? home : "");
  }
}

static void each_system_config_dir(void (*fn)(const char *dir, void *ud), void *ud) {
  const char *dirs = getenv("XDG_CONFIG_DIRS");
  char buf[PATH_MAX], d[PATH_MAX], *tok, *save = NULL;

  snprintf(buf, sizeof(buf), "%s", dirs && *dirs ? dirs : "/etc/xdg");
  for (tok = strtok_r(buf, ":", &save); tok; tok = strtok_r(NULL, ":", &save)) {
    if (*tok != '/') {
      continue;
    }
    snprintf(d, sizeof(d), "%s/lwm", tok);
    fn(d, ud);
  }
  snprintf(d, sizeof(d), "%s/lwm", LWM_SYSCONFDIR);
  fn(d, ud);
}

static void add_search_dir(const char *dir, void *ud) {
  int i;
  (void)ud;
  if (g_nsearch >= MAX_SEARCH || !*dir) {
    return;
  }
  for (i = 0; i < g_nsearch; i++) {
    if (strcmp(g_search_dirs[i], dir) == 0) {
      return;
    }
  }
  snprintf(g_search_dirs[g_nsearch++], PATH_MAX, "%s", dir);
}

static void build_search_dirs(void) {
  char d[PATH_MAX];
  g_nsearch = 0;
  add_search_dir(g_config_dir, NULL);
  user_config_dir(d, sizeof(d));
  add_search_dir(d, NULL);
  each_system_config_dir(add_search_dir, NULL);
  add_search_dir(LWM_DATADIR, NULL);
}

static void first_readable_init(const char *dir, void *ud) {
  char *found = ud, path[PATH_MAX];
  if (*found) {
    return;
  }
  snprintf(path, sizeof(path), "%s/init.lua", dir);
  if (access(path, R_OK) == 0) {
    snprintf(found, PATH_MAX, "%s", path);
  }
}

static char *find_config(const char *arg) {
  char path[PATH_MAX], found[PATH_MAX] = "";

  if (arg) {
    return lwm_xstrdup(arg);
  }
  user_config_dir(path, sizeof(path));
  strncat(path, "/init.lua", sizeof(path) - strlen(path) - 1);
  if (access(path, R_OK) == 0) {
    return lwm_xstrdup(path);
  }
  each_system_config_dir(first_readable_init, found);
  if (*found) {
    return lwm_xstrdup(found);
  }
  snprintf(path, sizeof(path), "%s/init.lua", LWM_DATADIR);
  if (access(path, R_OK) == 0) {
    return lwm_xstrdup(path);
  }
  return NULL;
}

static void reset_all(void) {
  script_close();
  lwm_bar_config_reset();
  lwm_config_free(&g_wm.cfg);
  lwm_config_defaults(&g_wm.cfg);
  lwm_theme_defaults(&g_wm.theme);
}

void lwm_config_load(const char *arg) {
  char *path = find_config(arg), *err = NULL, *slash;
  int ok = 0;

  lwm_launcher_close();
  reset_all();
  free(g_wm.config_error);
  g_wm.config_error = NULL;

  if (path) {
    snprintf(g_config_dir, sizeof(g_config_dir), "%s", path);
    if ((slash = strrchr(g_config_dir, '/'))) {
      *slash = '\0';
    } else {
      snprintf(g_config_dir, sizeof(g_config_dir), ".");
    }
  } else {
    snprintf(g_config_dir, sizeof(g_config_dir), "%s", LWM_DATADIR);
  }
  build_search_dirs();

  script_open();
  g_loading = 1;
  if (path) {
    lwm_dbg("loading config %s", path);
    if (luaL_loadfile(L, path) != LUA_OK) {
      const char *m = lua_tostring(L, -1);
      lwm_warn("lua: %s", m);
      err = lwm_xstrdup(m ? m : "cannot load config");
      lua_pop(L, 1);
    } else {
      ok = pcall(0, 0, "init.lua", &err);
    }
  }
  if (ok) {
    g_wm.cfg.path = path;
  } else {
    char *shown = NULL;
    if (err) {
      const char *base = strrchr(err, '/');
      size_t n = strlen(base ? base + 1 : err) + 32;
      shown = lwm_xmalloc(n);
      snprintf(shown, n, "config error: %s", base ? base + 1 : err);
    }
    free(path);
    free(err);
    reset_all();
    script_open();
    if (luaL_loadbuffer(L, k_fallback_config, sizeof(k_fallback_config) - 1, "=fallback") !=
            LUA_OK ||
        !pcall(0, 0, "fallback config", NULL)) {
      lwm_die("built-in fallback config failed");
    }
    free(g_wm.config_error);
    g_wm.config_error = shown;
  }
  g_loading = 0;
  lwm_bar_mark_dirty();
}
