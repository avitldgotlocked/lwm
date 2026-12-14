local terminal = os.getenv("TERMINAL") or "xterm"

local use_builtin_bar = true  -- false: use polybar or another bar instead

local modkey = os.getenv("LWM_MODKEY") or "Mod4"
-- Mod+Alt collapses into Mod when Mod is Alt, so use Mod+Ctrl+Shift then.
local alt = (modkey == "Mod1" or modkey:lower() == "alt") and "Ctrl+Shift" or "Alt"

lwm.options {
  modkey              = modkey,
  focus_follows_mouse = false,
  click_raises        = true,
  snap_distance       = 10,
  double_click_time   = 300,
  placement           = "smart",      -- smart | pointer | center | cascade
  remember            = true,
  edge_tiling         = true,
  icons               = true,
  icon_box            = "bottom",     -- bottom | left | right | top
  notifications       = true,
  notify_position     = "top-right",
  notify_timeout      = 6,
  -- "auto" uses the icon and cursor themes set in GTK settings.
  icon_theme          = "auto",
  cursor_theme        = "auto",
  cursor_size         = 0,            -- 0 = auto
  terminal            = terminal,     -- for .desktop apps with Terminal=true
  desktops            = { "1", "2", "3", "4" },

  titlebars           = true,
  layout              = "floating",   -- floating | tile | bstack | grid | monocle
  tile_layout         = "tile",       -- what Mod+e switches to
  gaps                = { inner = 8, outer = 8 },
  smart_gaps          = false,
  master_ratio        = 0.55,
  master_count        = 1,
  move_step           = 20,
  resize_step         = 20,
}

lwm.load_theme(lwm.theme_choice("retro"))  -- the theme picked in the Themes menu, else retro

local function window_list(at_pointer)
  local items = {}
  for _, c in ipairs(lwm.clients()) do
    table.insert(items, {
      name = c.title ~= "" and c.title or c.class,
      desc = (c.sticky and "*" or lwm.desktop_names()[c.desktop]) .. (c.iconified and " (iconic)" or ""),
      icon = c.instance,
      action = function() c:focus() end,
    })
  end
  lwm.menu { prompt = "Windows", items = items, at_pointer = at_pointer, width = 360 }
end

local function desktops_submenu(c)
  return function()
    local items = {}
    for i, name in ipairs(lwm.desktop_names()) do
      local here = c and c.desktop == i or (not c and lwm.desktop() == i)
      table.insert(items, {
        name = (here and "\u{2713} " or "    ") .. "Desktop " .. name,
        action = function()
          if c then c:move_to_desktop(i) else lwm.goto_desktop(i) end
        end,
      })
    end
    return items
  end
end

local function themes_submenu()
  local items, cur = {}, lwm.current_theme()
  for _, t in ipairs(lwm.themes()) do
    table.insert(items, {
      name = (t.id == cur and "\u{2713} " or "    ") .. t.name,
      desc = t.description,
      action = function() lwm.set_theme(t.id) end,
    })
  end
  return items
end

local function layouts_submenu()
  local items, cur = {}, lwm.layout()
  for _, name in ipairs(lwm.layouts()) do
    table.insert(items, {
      name = (name == cur and "\u{2713} " or "    ") .. name,
      action = function() lwm.set_layout(name) end,
    })
  end
  table.insert(items, "-")
  table.insert(items, { name = lwm.bar_visible() and "Hide panel" or "Show panel",
                        action = lwm.toggle_bar })
  return items
end

local function window_menu(c)
  if not c then return end
  lwm.menu {
    prompt = c.title ~= "" and c.title or "Window", at_pointer = true, width = 280,
    items = {
      { name = c.maximized and "Restore" or "Maximize", action = function() c:maximize() end },
      { name = "Iconify", action = function() c:iconify() end },
      { name = c.shaded and "Unshade" or "Shade", action = function() c:shade() end },
      { name = "Fullscreen", action = function() c:fullscreen() end },
      { name = c.floating and "Tile this window" or "Float this window",
        desc = "tiling layouts", action = function() c:set_floating() end },
      { name = c.titlebar and "Hide titlebar" or "Show titlebar",
        action = function() c:set_titlebar(not c.titlebar) end },
      { name = "Snap", submenu = {
          { name = "Left half", action = function() c:tile("left") end },
          { name = "Right half", action = function() c:tile("right") end },
          { name = "Top left", action = function() c:tile("top-left") end },
          { name = "Top right", action = function() c:tile("top-right") end },
          { name = "Bottom left", action = function() c:tile("bottom-left") end },
          { name = "Bottom right", action = function() c:tile("bottom-right") end },
          { name = "Untile", action = function() c:tile() end },
      } },
      "-",
      { name = c.sticky and "Unstick" or "Stick", desc = "show on all desktops",
        action = function() c:stick() end },
      { name = c.layer == "above" and "Normal layer" or "Stay on top",
        action = function() c:set_layer(c.layer == "above" and "normal" or "above") end },
      { name = "Send to desktop", submenu = desktops_submenu(c) },
      "-",
      { name = "Move", action = function() c:mouse_move() end },
      { name = "Resize", action = function() c:mouse_resize() end },
      { name = "Identify", desc = "class, role, geometry...", action = function() lwm.ident(c) end },
      "-",
      { name = "Close", action = function() c:close() end },
      { name = "Destroy", desc = "force quit", action = function() c:kill() end },
    },
  }
end

lwm.on("window_menu", window_menu)

local function root_menu()
  lwm.menu {
    prompt = "lwm", at_pointer = true, width = 240,
    items = {
      { name = "Terminal", icon = "utilities-terminal", action = function() lwm.spawn(terminal) end },
      { name = "Applications", icon = "view-app-grid-symbolic", submenu = lwm.apps_menu },
      { name = "Run command…", icon = "system-run", action = function() lwm.launcher("run") end },
      "-",
      { name = "Window list", action = function() window_list(true) end },
      { name = "Desktops", submenu = desktops_submenu(nil) },
      { name = "Layout", icon = "view-grid-symbolic", submenu = layouts_submenu },
      { name = "Themes", icon = "preferences-desktop-theme", submenu = themes_submenu },
      "-",
      { name = "Reload config", icon = "view-refresh", action = lwm.reload },
      { name = "Restart lwm", icon = "system-reboot", action = lwm.restart },
      { name = "Exit lwm", icon = "system-log-out", action = lwm.quit },
    },
  }
end

local function session_menu()
  lwm.menu {
    prompt = "Session", at_pointer = true, width = 220,
    items = {
      { name = "Lock screen", icon = "system-lock-screen", action = "loginctl lock-session" },
      { name = "Log out", icon = "system-log-out", action = lwm.quit },
      "-",
      { name = "Suspend", icon = "system-suspend", action = "systemctl suspend" },
      { name = "Reboot", icon = "system-reboot", action = "systemctl reboot" },
      { name = "Power off", icon = "system-shutdown", action = "systemctl poweroff" },
    },
  }
end

lwm.key("Mod+Shift+Return", function() lwm.spawn(terminal) end)
lwm.key("Mod+Shift+d",     "launcher")
lwm.key("Mod+r",           "run")
lwm.key("Mod+Tab",         "switcher")
lwm.key("Mod+Shift+Tab",   "switcher_prev")
lwm.key("Mod+w",           function() window_list(false) end)
lwm.key("Mod+Escape",      session_menu)
lwm.key("Mod+space",       window_menu)
lwm.key("Mod+Shift+t",     function() lwm.theme_menu() end)
lwm.key("Mod+i",           function(c) lwm.ident(c) end)
lwm.key("Mod+q",           "close")
lwm.key("Mod+Shift+q",     "kill")
lwm.key("Mod+m",           "maximize")
lwm.key("Mod+f",           "fullscreen")
lwm.key("Mod+n",           "iconify")
lwm.key("Mod+s",           "shade")
lwm.key("Mod+t",           "stick")
lwm.key("Mod+c",           "center")
lwm.key("Mod+F7",          "move")
lwm.key("Mod+F8",          "resize")
lwm.key("Mod+Shift+r",     "reload")
lwm.key("Mod+Ctrl+r",      "restart")
lwm.key("Mod+Shift+e",     "quit")

for _, d in ipairs { { "h", "Left", "left" }, { "j", "Down", "down" },
                     { "k", "Up", "up" }, { "l", "Right", "right" } } do
  for _, k in ipairs { d[1], d[2] } do
    lwm.key("Mod+" .. k,       "focus " .. d[3])
    lwm.key("Mod+Shift+" .. k, "move_dir " .. d[3])
    lwm.key("Mod+Ctrl+" .. k,  "resize_dir " .. d[3])
  end
end
lwm.key("Mod+" .. alt .. "+Left",  "tile left")
lwm.key("Mod+" .. alt .. "+Right", "tile right")
lwm.key("Mod+" .. alt .. "+Up",    "tile max")
lwm.key("Mod+" .. alt .. "+Down",  "tile none")

lwm.key("Mod+e",             "toggle_tiling")
lwm.key("Mod+backslash",     "layout_next")
lwm.key("Mod+" .. alt .. "+t",         "layout tile")
lwm.key("Mod+" .. alt .. "+b",         "layout bstack")
lwm.key("Mod+" .. alt .. "+g",         "layout grid")
lwm.key("Mod+" .. alt .. "+m",         "layout monocle")
lwm.key("Mod+" .. alt .. "+f",         "layout floating")
lwm.key("Mod+Shift+space",   "toggle_floating")
lwm.key("Mod+Return",        "zoom")
lwm.key("Mod+equal",         "gaps 4")
lwm.key("Mod+minus",         "gaps -4")
lwm.key("Mod+bracketright",  "master_count 1")
lwm.key("Mod+bracketleft",   "master_count -1")
lwm.key("Mod+b",             "toggle_titlebar")
lwm.key("Mod+Shift+b",       "toggle_bar")

for i = 1, math.min(lwm.desktop_count(), 9) do
  lwm.key("Mod+" .. i, "goto_desktop " .. i)
  lwm.key("Mod+Shift+" .. i, "send_to_desktop " .. i)
end
lwm.key("Mod+Page_Down", "desktop_next")
lwm.key("Mod+Page_Up",   "desktop_prev")

lwm.key("Mod+Shift+n", function()
  for _, c in ipairs(lwm.clients()) do
    if c.iconified then c:restore() end
  end
end)

lwm.button("title", "1", { click = "raise", drag = "move", double = "maximize",
                           hold = window_menu })
lwm.button("title",       "2",     "lower")
lwm.button("title",       "3",     window_menu)
lwm.button("frame",       "1",     "resize")
lwm.button("window",      "Mod+1", "move")
lwm.button("window",      "Mod+3", "resize")
lwm.button("window",      "Mod+2", "lower")
lwm.button("root",        "1",     root_menu)
lwm.button("root",        "2",     function() window_list(true) end)
lwm.button("root",        "3",     session_menu)
lwm.button("root",        "4",     "desktop_prev")
lwm.button("root",        "5",     "desktop_next")
lwm.button("title",       "4",     function(c) c:shade(true) end)
lwm.button("title",       "5",     function(c) c:shade(false) end)

lwm.rule { match = { class = "^mpv$" }, decorated = false }
lwm.rule { match = { class = "^Pavucontrol$" }, size = { 700, 450 }, center = true, floating = true }
lwm.rule { match = { type = { "dialog", "utility" } }, center = true }
lwm.rule { match = { class = "^XClock$" }, sticky = true, layer = "above", skip_taskbar = true,
           frame = { title_height = 0, border_width = 2 } }

lwm.key("Mod+F1", function()
  lwm.notify { title = "lwm " .. lwm.version, icon = "dialog-information",
               body = "Theme: <b>" .. lwm.current_theme() .. "</b>, desktop " .. lwm.desktop() }
end)

-- lwm.autostart("picom -b")
-- lwm.autostart("nm-applet")

-- Pin the first four of these that are installed.
local installed = {}
for _, app in ipairs(lwm.apps()) do
  installed[app.id:gsub("%.desktop$", ""):lower()] = true
end
local pinned = { icon_size = 18, style = { spacing = 6, padding_x = 4 } }
for _, id in ipairs { "firefox", "org.mozilla.firefox", "chromium-browser", "google-chrome",
                      "org.gnome.Nautilus", "thunar", "org.gnome.Ptyxis", "alacritty",
                      "Alacritty", "xterm" } do
  if installed[id:lower()] and #pinned < 4 then table.insert(pinned, id) end
end

-- Not on the bar by default, but the media keys use them.
local volume     = lwm.widgets.volume()
local brightness = lwm.widgets.brightness()
lwm.key("XF86AudioRaiseVolume",  function() volume:change(5) end)
lwm.key("XF86AudioLowerVolume",  function() volume:change(-5) end)
lwm.key("XF86AudioMute",         function() volume:toggle_mute() end)
lwm.key("XF86MonBrightnessUp",   function() brightness:change(5) end)
lwm.key("XF86MonBrightnessDown", function() brightness:change(-5) end)

local clock = lwm.widgets.clock {
  format = "%a %d %b  <b>%H:%M</b>", markup = true, style = "clock",
  click  = function() lwm.spawn(terminal .. " -e sh -c 'cal -3; read x'") end,
}

if use_builtin_bar then
  lwm.bar {
    position = "bottom",
    left  = { lwm.widgets.pager(), lwm.widgets.launchers(pinned), lwm.widgets.taskbar() },
    right = { lwm.widgets.cpu(), lwm.widgets.memory(), clock, lwm.widgets.systray() },
  }
end
