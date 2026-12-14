# Configuring lwm

lwm is configured with a single Lua file `init.lua`. Eerything goes through the global `lwm` table (also available as
`require("lwm")`), and you can use variables, functions, loops and other Lua
files as you like.

- [Getting started](#getting-started)
- [Options](#options)
- [Key bindings](#key-bindings)
- [Mouse bindings](#mouse-bindings)
- [Actions](#actions)
- [Window rules](#window-rules)
- [Hooks](#hooks)
- [Menus](#menus)
- [The bar](#the-bar)
- [Themes](#themes)
- [Notifications](#notifications)
- [Scripting from a shell](#scripting-from-a-shell)
- [API reference](#api-reference)

## Getting started

lwm loads the first of these that exists:

1. the file given with `lwm -c FILE`
2. `~/.config/lwm/init.lua` (or `$XDG_CONFIG_HOME/lwm/init.lua`)
3. `lwm/init.lua` in `$XDG_CONFIG_DIRS`, normally `/etc/xdg/lwm/init.lua`

Run `make install-config` to copy the default config to
`~/.config/lwm/init.lua` and start from there.

**Reloading:** press Mod+Shift+r, run `lwm -r`, or send `SIGHUP`. Reloading
keeps your windows.

**Mistakes:** if `init.lua` fails to load, lwm falls back to a minimal
built-in config and shows the error in red in the bar, so you are never
locked out. Smaller problems, such as an unknown key name, skip just that
line and are reported the same way. Click the error to dismiss it.

**Other files:** `require()` finds Lua files next to `init.lua`, in
`~/.config/lwm`, in `/etc/xdg/lwm` and in lwm's data directory, so you can
split a large config into modules.

## Options

```lua
lwm.options {
  modkey              = "Mod4",       -- what "Mod" means in bindings: Mod4 = Super, Mod1 = Alt
  focus_follows_mouse = false,        -- true: focus follows the pointer (sloppy focus)
  click_raises        = true,
  snap_distance       = 10,           -- px; snap to screen and window edges, 0 = off
  double_click_time   = 300,          -- ms
  placement           = "smart",      -- smart (least overlap) | pointer | center | cascade
  remember            = true,         -- reopen each app where it was last time
  edge_tiling         = true,         -- drag a window to a screen edge or corner to snap it
  icons               = true,         -- iconified windows become desktop icons
  icon_box            = "bottom",     -- where icons line up: bottom | left | right | top
  notifications       = true,         -- be the notification daemon (if none is running)
  notify_position     = "top-right",  -- top-left | top-right | bottom-left | bottom-right
  notify_timeout      = 6,            -- seconds
  icon_theme          = "auto",       -- "auto" = the GTK/lxappearance setting, or a theme name
  cursor_theme        = "auto",       -- same
  cursor_size         = 0,            -- px, 0 = auto
  terminal            = "xterm",      -- used for .desktop apps with Terminal=true
  desktops            = { "1", "2", "3", "4" },  -- names, or just a number

  titlebars           = true,         -- false: borders only
  layout              = "floating",   -- what desktops start as: floating | tile | bstack | grid | monocle
  tile_layout         = "tile",       -- the layout Mod+e switches to
  gaps                = { inner = 8, outer = 8 },  -- or a single number
  smart_gaps          = false,        -- no gaps around a lone tiled window
  master_ratio        = 0.55,         -- share of the screen for the master area
  master_count        = 1,            -- windows in the master area
  move_step           = 20,           -- px per keyboard move of a floating window
  resize_step         = 20,           -- px per keyboard resize
}
```

`lwm.options` can be called again at any time (for example from `lwm-msg`),
and changes apply immediately.

**Icon and cursor themes:** with `"auto"`, lwm reads `gtk-icon-theme-name`,
`gtk-cursor-theme-name` and `gtk-cursor-theme-size` from
`~/.config/gtk-3.0/settings.ini` (then `~/.gtkrc-2.0`), which is what
lxappearance, nwg-look and gnome-tweaks write. Themes are found in
`~/.local/share/icons`, `~/.icons` and `/usr/share/icons`. lwm exports
`XCURSOR_THEME` and `XCURSOR_SIZE` so the apps it starts use the same cursor.

## Key bindings

```lua
lwm.key("Mod+Shift+Return", function() lwm.spawn("alacritty") end)
lwm.key("Mod+q", "close")
lwm.key("Mod+1", "goto_desktop 1")
lwm.key("XF86AudioMute", function() lwm.spawn("wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle") end)
lwm.key("Mod+q", nil)   -- remove a binding
```

- **Combos** are modifiers plus a keysym, joined with `+`: `"Mod+Shift+Return"`,
  `"Ctrl+Alt+t"`, `"F11"`, `"XF86AudioRaiseVolume"`. Modifiers: `Mod` (the
  `modkey` option), `Shift`, `Ctrl`/`Control`, `Alt`/`Mod1`, `Super`/`Mod4`,
  `Mod2`, `Mod3`, `Mod5`, `Lock`, `Any`, `None`.
- **Actions** are a Lua function (called with the focused client, or `nil`)
  or an [action string](#actions).

## Mouse bindings

```lua
lwm.button("title", "1", { click = "raise", drag = "move", double = "maximize", hold = window_menu })
lwm.button("frame", "1", "resize")
lwm.button("window", "Mod+1", "move")
lwm.button("root", "3", function() lwm.launcher() end)
```

- **Contexts:** `"root"` (the desktop), `"title"`, `"titledouble"` (a
  double-click on the title), `"frame"` (the border; resize uses the edge you
  grabbed), `"window"` (inside the app; use a modifier), `"any"`. Combine
  them with `+`, as in `"title+frame"`.
- **Combos:** modifiers plus a button number: 1 left, 2 middle, 3 right, 4 and
  5 the wheel.
- **Actions:** a function, an action string, or fvwm-style gestures:
  `{ click = ..., double = ..., drag = ..., hold = ... }`.

## Actions

Actions are strings usable in key and mouse bindings, menus and
`lwm.key`. Some take an argument after a space.

| Action | Does |
|---|---|
| `close`, `kill` | ask the window to close / force it |
| `maximize`, `fullscreen`, `iconify` (`minimize`), `shade`, `stick` | toggle that state |
| `move`, `resize` | move or resize with the mouse (also from the keyboard: Enter or a click drops, Escape cancels) |
| `raise`, `lower`, `raiselower`, `center` | stacking and centering |
| `focus_next`, `focus_prev` | cycle focus |
| `switcher`, `switcher_prev` | the Alt-Tab-style window switcher |
| `launcher`, `run` | the application launcher / run a command |
| `goto_desktop N`, `send_to_desktop N`, `desktop_next`, `desktop_prev` | virtual desktops |
| `focus DIR`, `move_dir DIR`, `resize_dir DIR` | DIR is `left`, `right`, `up` or `down` |
| `tile WHERE` | snap: `left`, `right`, `top-left`, ..., `max`, `none` |
| `toggle_tiling`, `layout NAME`, `layout_next` | layouts: `floating`, `tile`, `bstack`, `grid`, `monocle`, or `next`/`prev` |
| `toggle_floating`, `zoom` | take a window out of the layout / swap it with the master |
| `gaps N`, `master_count N` | change by N (e.g. `gaps 4`, `gaps -4`) |
| `toggle_titlebar`, `toggle_bar` | this window's titlebar / all panels |
| `exec COMMAND` (`spawn`) | run a shell command |
| `reload`, `restart`, `quit` | reload the config / restart in place / exit |

## Window rules

Rules run when a window appears, before it is shown.

```lua
lwm.rule { match = { class = "^firefox$" }, desktop = 2 }
lwm.rule { match = { class = "^mpv$" }, decorated = false }
lwm.rule { match = { class = "^Pavucontrol$" }, size = { 700, 450 }, center = true, floating = true }
lwm.rule { match = { type = { "dialog", "utility" } }, center = true }
lwm.rule { match = { class = "^Alacritty$" }, opacity = 0.9 }
lwm.rule { match = { class = "^XTerm$" }, frame = { active_title_bg = "#5a3a6a" } }
```

- **`match` keys:** `class`, `instance`, `title`, `role`, `type` (`"normal"`,
  `"dialog"`, `"utility"`, `"splash"`, ...) and `transient`. Strings are Lua
  patterns, a list means "any of", and a function `(value, client)` decides
  for itself.
- **Settings:** `desktop`, `sticky`, `floating`, `titlebar`, `decorated`,
  `opacity`, `layer` (`"above"`, `"normal"`, `"below"`), `size = { w, h }`,
  `position = { x, y }`, `geometry`, `center`, `maximized`, `fullscreen`,
  `shaded`, `iconified`, `skip_taskbar`, `skip_pager`, and `focus = false`
  (don't focus it when it appears).
- **`frame = { ... }`** gives the app its own look: any window color key
  from [theme keys](#window-frames), plus `border_width`, `title_height`,
  `buttons_left` and `buttons_right`.
- **`run = function(c) ... end`** runs your own code; **`stop = true`** skips
  any later rules.

On a tiled desktop, a rule that sets a size or position floats the window.

## Hooks

```lua
lwm.on("manage", function(c) lwm.log("new window", c.class) end)
lwm.on("desktop", function() lwm.log("now on desktop", lwm.desktop()) end)
```

| Event | When | Argument |
|---|---|---|
| `manage` | a new window appears (before it is shown) | the client |
| `unmanage` | a window goes away | the client |
| `focus` | focus changed | the client, or `nil` |
| `title` | a window's title changed | the client |
| `desktop` | the current desktop changed | |
| `layout` | a desktop's layout changed | |
| `window_menu` | the titlebar's menu button was clicked | the client |
| `startup` | once, after lwm started (not on reload or restart) | |

## Menus

```lua
lwm.menu {
  prompt = "lwm", at_pointer = true, width = 240,
  items = {
    { name = "Terminal", icon = "utilities-terminal", action = function() lwm.spawn("xterm") end },
    { name = "Applications", submenu = lwm.apps_menu },
    "-",
    { name = "Reload", action = lwm.reload },
    { name = "Exit", action = "quit" },
  },
}
```

- **Items:** `{ name, desc, icon, keywords, action }`, where `action` is a
  function or a shell command; `{ name, submenu = { ... } }` (or a function
  returning items, built when it opens); or `"-"` for a separator.
- **Using menus:** type to filter. Right or Enter opens a submenu; Left,
  Escape or a right-click goes back.
- **Built-in menus:** `lwm.apps_menu()` (installed apps by category),
  `lwm.theme_menu()`, `lwm.ident(c)` (window details), `lwm.launcher()` and
  `lwm.switcher()`.

## The bar

```lua
lwm.bar {
  position = "bottom",                 -- or "top"
  left   = { lwm.widgets.pager(), lwm.widgets.taskbar() },
  center = { },
  right  = { lwm.widgets.cpu(), lwm.widgets.memory(), lwm.widgets.clock(), lwm.widgets.systray() },
}
```

A panel is the widgets you list, in order. Panel options:

| Key | Meaning |
|---|---|
| `position` | `"bottom"` or `"top"` |
| `height`, `width` | px; `width` can also be a percentage, as in `"60%"` |
| `align` | `"left"`, `"center"` or `"right"` when narrower than the screen |
| `margin` | px, or `{ x, y }`; defaults to the theme's `bar_margin_x`/`bar_margin_y` |
| `autohide` | slide away, leaving a 2px strip to hover |
| `screen` | a monitor number, or `"all"` (the default) |
| `style` | a style table or the name of a theme style, on top of `panel` |

- **Several panels:** each `lwm.bar{}` call adds a panel; `lwm.bar(false)`
  removes them all.
- **Another bar instead:** to use polybar or another bar, don't call
  `lwm.bar` (or press Mod+Shift+b to hide it). Docks reserve their space
  through `_NET_WM_STRUT`.

### Widgets

Every widget accepts `style = { ... }` or `style = "name"`, the shorthands
`fg`, `bg`, `font`, `border`, `radius` and `icon_size`, and
`click = function(self, button) ... end` (buttons 4 and 5 are the wheel).

| Widget | Options | Notes |
|---|---|---|
| `pager{}` | `show_names`, `tags`, `marks` | desktops; `tags = true` shows dwm-style tags, `marks` = `"square"`, `"dot"`, `"bright"` or `"none"` |
| `taskbar{}` | `show_icons`, `show_titles`, `all_desktops`, `click(self, button, client)` | fills the free space; left focuses, middle closes, right maximizes, the wheel cycles |
| `launchers{ ... }` | .desktop ids, commands or `{ name, exec, icon }` | pinned apps |
| `systray{}` | `screen` | the system tray; only one panel can hold it |
| `clock{}` | `format` (strftime), `markup` | |
| `layout{}` | `symbols` | `[]=`, `><>` ...; click for the next layout, right-click toggles tiling |
| `title{}` | `max_length`, `format` | the focused window's title |
| `spacer(px)` | | empty space |

System widgets take `format`, either a template like `"cpu {percent}%"` or a
function receiving the fields, and `interval` in seconds. Where it makes
sense, `warn` and `critical` thresholds color the text (`warn_fg`,
`critical_fg`). Widgets for hardware you don't have stay hidden.

| Widget | Fields | Notes |
|---|---|---|
| `cpu{}` | `{percent}` | click runs `top` |
| `memory{}` | `{percent} {used} {total} {free} {swap}` | |
| `load{}` | `{load1} {load5} {load15}` | |
| `temperature{ path = }` | `{temp}` | finds the CPU sensor itself |
| `disk{ path = "/" }` | `{percent} {used} {free} {size} {path}` | |
| `network{ interface = }` | `{iface} {essid} {signal} {down} {up}` | `format_wired`, `format_wireless`, `format_offline`; Wi-Fi name and signal need `iw` |
| `battery{ device =, notify = 10 }` | `{percent} {status} {time} {charging}` | a low-battery notification once per discharge |
| `volume{ backend =, mixer =, step = 5 }` | `{percent} {muted}` | wpctl, pamixer or amixer; `:change(n)`, `:toggle_mute()` |
| `brightness{ device =, step = 5 }` | `{percent}` | `:change(n)` needs brightnessctl or xbacklight |
| `command{ command =, interval = }` | `{output}` | any shell command; hidden while its output is empty |

All widgets are created through `lwm.widgets`, as in `lwm.widgets.cpu{}`.

### Custom widgets

```lua
local uptime = lwm.widget {
  interval = 60,
  update = function()
    local s = io.open("/proc/uptime"):read("n")
    return string.format("up %dh", s // 3600)
  end,
  click = function(self, button) lwm.spawn("htop") end,
}
```

| Key | Meaning |
|---|---|
| `text` | static text |
| `markup` | the text is Pango markup (`<b>`, `<span color=...>`) |
| `update` | `function(self)` returning text or `{ text, fg, bg, markup }` |
| `interval` | seconds between `update` calls; without it, only on `:refresh()` |
| `click` | `function(self, button)` |
| `expand` | take the free space, like the taskbar |
| `align` | `"left"`, `"center"` or `"right"` |

Widgets have `:refresh()` (run `update` again soon) and
`:set(text, fg, bg)`. Never block in `update`: run slow commands with
`lwm.spawn(cmd, callback)`, which calls `callback(output)` when the command
finishes.

## Themes

```lua
lwm.load_theme(lwm.theme_choice("retro"))   -- the theme picked in the Themes menu, else retro
lwm.theme { border_width = 4, task_active = { bg = "#a3be8c" } }   -- override parts of it
```

A theme is a Lua file in `themes/` that returns a table. lwm looks for
themes next to your `init.lua`, in `~/.config/lwm/themes/`, in
`/etc/xdg/lwm/themes/` and in its data directory. A theme in
`~/.config/lwm/themes/` replaces a bundled one with the same name.

The Themes menu (Mod+Shift+t) lists every theme it finds. Picking one calls
`lwm.set_theme(id)`, which saves the choice and reloads. To make your own,
copy a bundled theme to `~/.config/lwm/themes/` under a new file name and
give it its own `name` and `description`.

```lua
local c = { bg = "#16181b", fg = "#d4d7dc", accent = "#3f6390" }

return {
  name = "Mine",
  description = "My theme",
  colors = c,                 -- a palette: "$accent" works in any color
  extra = { },                -- free-form data for your init.lua; lwm ignores it

  font = "Sans Bold 9",
  border_width = 4,
  active_border = c.accent,
  panel = { bg = c.bg, fg = c.fg, font = "Sans 9" },
  task_active = { bg = c.accent },
  styles = { clock = { fg = c.accent } },   -- extra named styles, for style = "clock"
}
```

**Colors** are `"#rgb"`, `"#rgba"`, `"#rrggbb"`, `"#rrggbbaa"`, X11 names
(`"SteelBlue"`) or `"$name"` from the palette. **Fonts** are Pango
descriptions such as `"Sans 10"` or `"Iosevka Term Bold 10"`.

### Window frames

| Key | Meaning |
|---|---|
| `font` | titlebar font |
| `title_height` | px; 0 hides titlebars |
| `border_width` | px |
| `title_align` | `"left"`, `"center"` or `"right"` |
| `title_padding` | px |
| `buttons_left`, `buttons_right` | any of `menu`, `iconify`, `maximize`, `close`, `shade`, `stick` |
| `button_style` | `"raised"` (beveled) or `"flat"` |
| `button_size`, `button_spacing`, `button_line_width` | px |
| `relief`, `handles`, `bevel_width` | 3D bevels; fvwm-style corner grooves; bevel px |
| `active_title_bg`, `inactive_title_bg` (+ `_bg2` for a gradient) | titlebar colors |
| `active_title_fg`, `inactive_title_fg` | title text |
| `active_border`, `inactive_border` | border colors (the focus cue without titlebars) |
| `active_button_fg`, `inactive_button_fg` | button glyphs |
| `button_hover_bg`, `button_hover_fg`, `close_hover_bg` | hover colors |
| `active_hilight`, `active_shadow`, `inactive_hilight`, `inactive_shadow` | bevel colors (derived from the frame color if unset) |
| `active_title_image`, `inactive_title_image` | an image as the titlebar background |

### Desktop and bar

| Key | Meaning |
|---|---|
| `root_bg`, `root_bg2` | desktop color; with `root_bg2`, a vertical gradient |
| `wallpaper`, `wallpaper_mode` | an image path; `fill`, `fit`, `center`, `tile` or `stretch` |
| `bar_height` | px |
| `bar_margin_x`, `bar_margin_y` | default panel margins (a floating panel) |
| `task_max_width` | px per taskbar button |
| `launcher_width`, `launcher_lines` | launcher size |

### Styles

The bar, pager, launcher, menus, desktop icons and notifications are drawn
with *styles*: tables with any of these keys.

| Key | Meaning |
|---|---|
| `bg` | color, or `{ top, bottom }` for a vertical gradient |
| `fg` | text color |
| `font` | Pango font |
| `relief`, `bevel` | `"raised"`, `"sunken"` or `"flat"`; bevel width in px |
| `hilight`, `shadow` | bevel colors |
| `border`, `border_width` | border color and px |
| `radius` | corner radius in px |
| `padding` | px, or `{ x, y }`; or `padding_x`, `padding_y` |
| `spacing` | gap between children (widgets, task buttons, icons) |
| `icon_size` | px |
| `image`, `image_mode` | a background image; `"tile"` or `"cover"` |

**Style names:**
- **Panel and taskbar:** `panel`, `widget`, `task`, `task_active`,
  `task_iconic`, `task_urgent`, `tray`, `error`
- **Pager:** `pager_desk`, `pager_desk_active`, `pager_window`,
  `pager_window_active`
- **Launcher and menus:** `launcher`, `launcher_input`, `launcher_item`,
  `launcher_selected`
- **Other:** `desktop_icon`, `notify`, `notify_critical`
- **Your own:** extra names go in `styles`.

**Inheritance:**
- `task_*` take unset keys from `task`, `pager_*_active` from `pager_*`, and
  `launcher_selected` from `launcher_item`.
- Text color and font flow down from `panel` (to widgets, tasks, the tray
  and the pager) and from `launcher` (to its input and items).
- For "no background" on a style whose parent has one, use `"#0000"`.

## Notifications

lwm is a freedesktop notification daemon (unless another one is running),
so `notify-send` and apps' notifications show up as themed popups. From Lua:

```lua
local id = lwm.notify { title = "Battery low", body = "10% left", icon = "battery-caution",
                        urgency = "critical", timeout = 0 }
lwm.notify { title = "Battery low", body = "8% left", replaces = id }   -- update it in place
lwm.notify_close(id)
```

`urgency` is `"low"`, `"normal"` or `"critical"` (critical ones stay until
clicked); `timeout` is in seconds, 0 for never. `body` may use Pango markup.

## Scripting from a shell

`lwm-msg` runs Lua inside the running lwm and prints the result:

```sh
lwm-msg 'lwm.goto_desktop(2)'
lwm-msg 'return lwm.focused().title'
lwm-msg 'for _, c in ipairs(lwm.clients()) do print(c.class) end'
lwm-msg                  # an interactive console
```

It talks to the lwm on `$DISPLAY` (through
`$XDG_RUNTIME_DIR/lwm-<display>.sock`). `lwm -e CODE` does the same.
`lwm -r`, `lwm -R` and `lwm -Q` reload, restart and quit the running lwm.

## API reference

### lwm functions

| Function | Description |
|---|---|
| `lwm.options{...}` | set [options](#options) |
| `lwm.key(combo, action)` | bind a key; `nil` removes the binding |
| `lwm.button(context, combo, action)` | bind a mouse button |
| `lwm.rule{...}` | add a [window rule](#window-rules) |
| `lwm.on(event, fn)` | run `fn` on a [hook](#hooks) |
| `lwm.spawn(cmd [, callback])` | run a shell command; `callback(output)` gets its output, without blocking |
| `lwm.autostart(cmd)` | run a command only when lwm starts (not on reload or restart) |
| `lwm.timer(secs, fn)`, `lwm.after(secs, fn)` | run `fn` every `secs`, or once after `secs`; both return an id |
| `lwm.stop_timer(id)` | cancel a timer |
| `lwm.clients()` | every managed window (client objects) |
| `lwm.focused()` | the focused client, or `nil` |
| `lwm.screens()` | monitors: `{ x, y, width, height, workarea = { ... } }` |
| `lwm.pointer()` | the pointer position: `x, y` |
| `lwm.desktop()`, `lwm.desktop_count()`, `lwm.desktop_names()` | desktops (numbered from 1) |
| `lwm.goto_desktop(n)` | switch desktop |
| `lwm.layout([desk])`, `lwm.set_layout(name [, desk])`, `lwm.layouts()` | the tiling layout of a desktop |
| `lwm.toggle_tiling()` | floating ↔ tiling on the current desktop |
| `lwm.toggle_bar()`, `lwm.bar_visible()` | hide or show the panels |
| `lwm.bar{...}`, `lwm.bar(false)` | add a [panel](#the-bar) / remove all panels |
| `lwm.widget{...}`, `lwm.widgets.*` | [widgets](#widgets) |
| `lwm.menu{...}` | open a [menu](#menus) |
| `lwm.launcher([mode])` | the launcher: `"apps"` (default) or `"run"` |
| `lwm.switcher([dir])` | the window switcher; `dir` 1 or -1 |
| `lwm.apps()` | installed applications: `{ id, name, generic, comment, exec, icon, categories, terminal, hidden }` |
| `lwm.apps_menu()` | menu items for installed apps, by category |
| `lwm.ident(c)` | a menu with a window's details |
| `lwm.notify{...}`, `lwm.notify_close(id)` | [notifications](#notifications) |
| `lwm.theme{...}` | override theme keys |
| `lwm.load_theme(name)` | load a theme; returns its table |
| `lwm.themes()` | every theme found: `{ id, name, description, path }` |
| `lwm.theme_choice(default)` | the theme picked in the Themes menu, else `default` |
| `lwm.set_theme(id)` | switch theme (saves the choice and reloads) |
| `lwm.current_theme()` | the loaded theme's id |
| `lwm.theme_menu()` | the Themes menu |
| `lwm.color(name)` | a palette color from the current theme |
| `lwm.compositing()` | whether a compositor (picom, ...) is running |
| `lwm.focus_next()`, `lwm.focus_prev()` | cycle focus |
| `lwm.reload()`, `lwm.restart()`, `lwm.quit()` | |
| `lwm.log(...)` | print to lwm's stderr |

Fields: `lwm.version`, `lwm.data_dir`, `lwm.first_start` (`true` only on the
first start, not after a reload or restart), `lwm.socket` (the `lwm-msg`
socket path).

### Client objects

Clients come from `lwm.clients()`, `lwm.focused()`, hooks and bindings.

**Properties:**

| Property | Description |
|---|---|
| `id` | the X window id |
| `valid` | `false` once the window is gone |
| `title`, `class`, `instance`, `role`, `type` | identification (`type` is `"normal"`, `"dialog"`, ...) |
| `x`, `y`, `width`, `height` | frame position and window size |
| `desktop`, `sticky`, `screen`, `layer` | where it is |
| `maximized`, `fullscreen`, `iconified` (`minimized`), `shaded`, `tiled` | state |
| `floating`, `in_layout` | out of the tiling layout / placed by it right now |
| `focused`, `urgent` | |
| `decorated`, `titlebar`, `border`, `title_height` | decorations |
| `opacity`, `argb` | opacity (0-1); whether it has a transparent visual |
| `transient`, `transient_for` | dialog relationships |
| `skip_taskbar`, `skip_pager` | |

**Methods:**

| Method | Description |
|---|---|
| `c:close()`, `c:kill()` | ask it to close / force it |
| `c:focus()` | focus it (switching desktop if needed) |
| `c:raise()`, `c:lower()` | stacking |
| `c:iconify()` (`c:minimize()`), `c:restore()` | |
| `c:maximize([on])`, `c:fullscreen([on])`, `c:shade([on])`, `c:stick([on])` | toggle without an argument |
| `c:tile(where)` | snap: `"left"`, `"right"`, `"top-left"`, ...; `nil` untiles |
| `c:center()`, `c:move(x, y)`, `c:resize(w, h)` | geometry (floats a tiled window) |
| `c:geometry([{ x, y, width, height }])` | get or set the geometry |
| `c:move_to_desktop(n)` | |
| `c:set_layer(layer)` | `"above"`, `"normal"` or `"below"` |
| `c:set_floating([on])` | take it out of the layout or put it back |
| `c:set_titlebar(on)` | `nil` follows `options.titlebars` |
| `c:set_decorated(on)` | frame or no frame |
| `c:set_opacity(value)` | 0-1, `nil` gives control back to the app |
| `c:set_frame_style({...})` | a per-window [frame style](#window-rules), `nil` resets it |
| `c:set_skip_taskbar(on)`, `c:set_skip_pager(on)`, `c:set_skip_focus(on)` | |
| `c:mouse_move()`, `c:mouse_resize()` | start an interactive move or resize |
