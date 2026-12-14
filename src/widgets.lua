local lwm = lwm
local W = lwm.widgets

local WARN_FG, CRIT_FG, DIM_FG = "#d08770", "#bf616a", "#80868f"

local function read(path, fmt)
  local f = io.open(path)
  if not f then return nil end
  local v = f:read(fmt or "l")
  f:close()
  return v
end

local function lines(path)
  local f = io.open(path)
  if not f then return function() return nil end end
  return f:lines()
end

local function readnum(path) return tonumber(read(path) or "") end

local function exists(path)
  local f = io.open(path)
  if f then f:close() return true end
  return false
end

local function have(cmd)
  for dir in (os.getenv("PATH") or "/usr/bin:/bin"):gmatch("[^:]+") do
    if exists(dir .. "/" .. cmd) then return true end
  end
  return false
end

local function listdir(path)
  local out, p = {}, io.popen("ls -1 '" .. path .. "' 2>/dev/null")
  if p then
    for name in p:lines() do out[#out + 1] = name end
    p:close()
  end
  return out
end

local function fill(fmt, info)
  if type(fmt) == "function" then return fmt(info) end
  return (fmt:gsub("{([%w_]+)}", function(k)
    local v = info[k]
    if v == nil then return "" end
    if math.type(v) == "float" then return string.format("%.0f", v) end
    return tostring(v)
  end))
end

local function human(bytes)
  local units, i = { "B", "K", "M", "G", "T" }, 1
  while bytes >= 1024 and i < #units do bytes = bytes / 1024; i = i + 1 end
  return string.format(bytes < 10 and i > 1 and "%.1f%s" or "%.0f%s", bytes, units[i])
end

local function level(o, v, low)
  if v == nil then return nil end
  local function past(t) return t and (low and v <= t or not low and v >= t) end
  if past(o.critical) then return o.critical_fg or CRIT_FG end
  if past(o.warn) then return o.warn_fg or WARN_FG end
  return nil
end

local function defaults(o, d)
  o = o or {}
  for k, v in pairs(d) do if o[k] == nil then o[k] = v end end
  return o
end

local function async(o, start)
  o.update = function(self)
    if self._fresh then
      self._fresh = false
      return self._last
    end
    start(self, function(res)
      self._last, self._fresh = res, true
      self:refresh()
    end)
    return self._last
  end
  return o
end

function W.cpu(o)
  o = defaults(o, { interval = 2, format = "cpu {percent}%", warn = 80, critical = 95 })
  local prev_total, prev_idle
  o.update = function()
    local line = read("/proc/stat")
    if not line then return nil end
    local total, n, idle = 0, 0, 0
    for field in line:gmatch("%d+") do
      local v = tonumber(field)
      n = n + 1
      total = total + v
      if n == 4 or n == 5 then idle = idle + v end
    end
    local pct = 0
    if prev_total and total > prev_total then
      pct = 100 * (1 - (idle - prev_idle) / (total - prev_total))
    end
    prev_total, prev_idle = total, idle
    pct = math.floor(pct + 0.5)
    return { text = fill(o.format, { percent = pct }), fg = level(o, pct) }
  end
  if o.click == nil then
    o.click = function() lwm.spawn(o.terminal or "xterm -e top") end
  end
  return lwm.widget(o)
end

function W.memory(o)
  o = defaults(o, { interval = 5, format = "ram {percent}%", warn = 80, critical = 95 })
  o.update = function()
    local m = {}
    for line in lines("/proc/meminfo") do
      local k, v = line:match("^(%w+):%s+(%d+)")
      if k then m[k] = tonumber(v) * 1024 end
    end
    if not (m.MemTotal and m.MemAvailable) then return nil end
    local used = m.MemTotal - m.MemAvailable
    local pct = math.floor(used / m.MemTotal * 100 + 0.5)
    local info = { percent = pct, used = human(used), total = human(m.MemTotal),
                   free = human(m.MemAvailable),
                   swap = m.SwapTotal and m.SwapTotal > 0 and human(m.SwapTotal - (m.SwapFree or 0)) or "0B" }
    return { text = fill(o.format, info), fg = level(o, pct) }
  end
  return lwm.widget(o)
end

function W.load(o)
  local ncpu = 0
  for line in lines("/proc/cpuinfo") do
    if line:find("^processor") then ncpu = ncpu + 1 end
  end
  o = defaults(o, { interval = 5, format = "load {load1}", warn = math.max(ncpu, 1) })
  o.update = function()
    local s = read("/proc/loadavg")
    if not s then return nil end
    local l1, l5, l15 = s:match("([%d.]+) ([%d.]+) ([%d.]+)")
    local info = { load1 = l1, load5 = l5, load15 = l15 }
    return { text = fill(o.format, info), fg = level(o, tonumber(l1)) }
  end
  return lwm.widget(o)
end

function W.battery(o)
  o = defaults(o, { interval = 30, warn = 25, critical = 10, notify = 10,
                    format = function(i) return (i.charging and "\u{26a1}" or "bat ") .. i.percent .. "%" end })
  local dir = o.device and "/sys/class/power_supply/" .. o.device
  if not dir then
    for _, name in ipairs(listdir("/sys/class/power_supply")) do
      if read("/sys/class/power_supply/" .. name .. "/type") == "Battery" then
        dir = "/sys/class/power_supply/" .. name
        break
      end
    end
  end
  local note, warned
  o.update = function()
    local cap = dir and readnum(dir .. "/capacity")
    if not cap then return nil end
    local status = read(dir .. "/status") or "Unknown"
    local charging = status == "Charging" or status == "Full"
    local info = { percent = cap, status = status, charging = charging }
    local now, rate = readnum(dir .. "/energy_now") or readnum(dir .. "/charge_now"),
                      readnum(dir .. "/power_now") or readnum(dir .. "/current_now")
    if now and rate and rate > 0 and status == "Discharging" then
      local h = now / rate
      info.time = string.format("%d:%02d", math.floor(h), math.floor((h % 1) * 60))
    else
      info.time = ""
    end
    if charging or not o.notify or cap > o.notify then
      warned = false
    elseif not warned then
      warned = true
      note = lwm.notify { title = "Battery low", body = cap .. "% left",
                          urgency = "critical", icon = "battery-caution", replaces = note }
    end
    return { text = fill(o.format, info), fg = not charging and level(o, cap, true) or nil }
  end
  return lwm.widget(o)
end

local mixers = {
  wpctl = {
    get = "wpctl get-volume @DEFAULT_AUDIO_SINK@",
    parse = function(out)
      local v = tonumber(out:match("([%d.]+)"))
      return v and math.floor(v * 100 + 0.5), out:find("MUTED") ~= nil
    end,
    change = function(d) return string.format("wpctl set-volume -l 1.5 @DEFAULT_AUDIO_SINK@ %d%%%s",
                                              math.abs(d), d < 0 and "-" or "+") end,
    mute = "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle",
  },
  pamixer = {
    get = "pamixer --get-mute --get-volume",
    parse = function(out) return tonumber(out:match("(%d+)%s*$")), out:find("true") ~= nil end,
    change = function(d) return string.format("pamixer -%s %d", d < 0 and "d" or "i", math.abs(d)) end,
    mute = "pamixer -t",
  },
  amixer = {
    get = "amixer get Master",
    parse = function(out) return tonumber(out:match("%[(%d+)%%%]")), out:find("%[off%]") ~= nil end,
    change = function(d) return string.format("amixer -q set Master %d%%%s", math.abs(d), d < 0 and "-" or "+") end,
    mute = "amixer -q set Master toggle",
  },
}

function W.volume(o)
  o = defaults(o, { interval = 5, step = 5,
                    format = function(i) return i.muted and "vol muted" or "vol " .. i.percent .. "%" end })
  local m
  if o.backend then
    m = mixers[o.backend]
  else
    for _, name in ipairs { "wpctl", "pamixer", "amixer" } do
      if have(name) then m = mixers[name]; break end
    end
  end
  local mixer_app = o.mixer
  if not mixer_app then
    for _, app in ipairs { "pavucontrol", "pwvucontrol", "pulsemixer", "alsamixer" } do
      if have(app) then
        mixer_app = (app == "pulsemixer" or app == "alsamixer") and "xterm -e " .. app or app
        break
      end
    end
  end
  if not m then
    o.update = function() return nil end
    o.change = function() end
    o.toggle_mute = function() end
    return lwm.widget(o)
  end
  async(o, function(_, done)
    lwm.spawn(m.get .. " 2>/dev/null", function(out)
      local pct, muted = m.parse(out or "")
      if not pct then return done(nil) end
      done({ text = fill(o.format, { percent = pct, muted = muted }), fg = muted and DIM_FG or nil })
    end)
  end)
  local w
  o.change = function(_, d) lwm.spawn(m.change(d), function() w:refresh() end) end
  o.toggle_mute = function() lwm.spawn(m.mute, function() w:refresh() end) end
  if o.click == nil then
    o.click = function(self, button)
      if button == 1 then self:toggle_mute()
      elseif button == 3 and mixer_app then lwm.spawn(mixer_app)
      elseif button == 4 then self:change(o.step)
      elseif button == 5 then self:change(-o.step) end
    end
  end
  w = lwm.widget(o)
  return w
end

function W.brightness(o)
  o = defaults(o, { interval = 10, step = 5, format = "bri {percent}%" })
  local dir = o.device and "/sys/class/backlight/" .. o.device
  if not dir then
    local first = listdir("/sys/class/backlight")[1]
    dir = first and "/sys/class/backlight/" .. first
  end
  local tool = have("brightnessctl") and "brightnessctl" or have("xbacklight") and "xbacklight" or nil
  o.update = function()
    local cur, max = dir and readnum(dir .. "/brightness"), dir and readnum(dir .. "/max_brightness")
    if not (cur and max and max > 0) then return nil end
    return fill(o.format, { percent = math.floor(cur / max * 100 + 0.5) })
  end
  local w
  o.change = function(_, d)
    if tool == "brightnessctl" then
      lwm.spawn(string.format("brightnessctl -q set %d%%%s", math.abs(d), d < 0 and "-" or "+"), function() w:refresh() end)
    elseif tool == "xbacklight" then
      lwm.spawn(string.format("xbacklight -%s %d", d < 0 and "dec" or "inc", math.abs(d)), function() w:refresh() end)
    end
  end
  if o.click == nil then
    o.click = function(self, button)
      if button == 4 then self:change(o.step) elseif button == 5 then self:change(-o.step) end
    end
  end
  w = lwm.widget(o)
  return w
end

function W.network(o)
  o = defaults(o, { interval = 5, format_wired = "{iface}", format_wireless = "{essid} {signal}%",
                    format_offline = "offline" })
  local prev_rx, prev_tx, prev_t
  local wifi = {}
  local use_iw = have("iw")
  o.update = function(self)
    local iface = o.interface
    if not iface then
      for line in lines("/proc/net/route") do
        local name, dest = line:match("^(%S+)%s+(%x+)")
        if dest == "00000000" then iface = name; break end
      end
    end
    if not iface or read("/sys/class/net/" .. iface .. "/operstate") == "down" then
      prev_rx = nil
      return { text = o.format_offline, fg = DIM_FG }
    end
    local base = "/sys/class/net/" .. iface
    local info = { iface = iface }
    if exists(base .. "/phy80211/name") then
      info.essid, info.signal = wifi.essid or iface, wifi.signal
      if self._iw_done then
        self._iw_done = false
      elseif use_iw then
        lwm.spawn("iw dev '" .. iface .. "' link 2>/dev/null", function(out)
          local dbm = tonumber((out or ""):match("signal:%s*(%-?%d+)"))
          wifi.essid = (out or ""):match("SSID:%s*([^\n]+)")
          wifi.signal = dbm and math.max(0, math.min(100, 2 * (dbm + 100)))
          self._iw_done = true
          self:refresh()
        end)
      end
    end
    local rx, tx, t = readnum(base .. "/statistics/rx_bytes"), readnum(base .. "/statistics/tx_bytes"), os.time()
    if prev_rx and rx and t > prev_t then
      info.down = human((rx - prev_rx) / (t - prev_t)) .. "/s"
      info.up = human((tx - prev_tx) / (t - prev_t)) .. "/s"
      prev_rx, prev_tx, prev_t = rx, tx, t
    elseif not prev_rx then
      info.down, info.up = "-", "-"
      prev_rx, prev_tx, prev_t = rx, tx, t
    else
      info.down, info.up = self._down or "-", self._up or "-"
    end
    self._down, self._up = info.down, info.up
    if o.format then return fill(o.format, info) end
    return fill(info.signal and o.format_wireless or o.format_wired, info)
  end
  if o.click == nil and have("nm-connection-editor") then
    o.click = function() lwm.spawn("nm-connection-editor") end
  end
  return lwm.widget(o)
end

function W.disk(o)
  o = defaults(o, { interval = 60, path = "/", format = "disk {percent}%", warn = 85, critical = 95 })
  async(o, function(_, done)
    lwm.spawn("df -Pk '" .. o.path .. "' 2>/dev/null", function(out)
      local size, used, avail, pct = (out or ""):match("\n%S+%s+(%d+)%s+(%d+)%s+(%d+)%s+(%d+)%%")
      if not size then return done(nil) end
      pct = tonumber(pct)
      done({ text = fill(o.format, { percent = pct, path = o.path, size = human(size * 1024),
                                     used = human(used * 1024), free = human(avail * 1024) }),
             fg = level(o, pct) })
    end)
  end)
  return lwm.widget(o)
end

function W.temperature(o)
  o = defaults(o, { interval = 5, format = "{temp}°C", warn = 75, critical = 90 })
  local path = o.path
  if not path then
    for _, h in ipairs(listdir("/sys/class/hwmon")) do
      local name = read("/sys/class/hwmon/" .. h .. "/name")
      if name == "coretemp" or name == "k10temp" or name == "zenpower" or name == "cpu_thermal" then
        path = "/sys/class/hwmon/" .. h .. "/temp1_input"
        break
      end
    end
  end
  if not path then
    for _, z in ipairs(listdir("/sys/class/thermal")) do
      local t = read("/sys/class/thermal/" .. z .. "/type")
      if t and (t == "x86_pkg_temp" or t:find("cpu") or not path) and z:find("^thermal_zone") then
        path = "/sys/class/thermal/" .. z .. "/temp"
        if t == "x86_pkg_temp" or t:find("cpu") then break end
      end
    end
  end
  o.update = function()
    local v = path and readnum(path)
    if not v then return nil end
    local temp = math.floor(v / 1000 + 0.5)
    return { text = fill(o.format, { temp = temp }), fg = level(o, temp) }
  end
  return lwm.widget(o)
end

function W.title(o)
  o = defaults(o, { format = "{title}", max_length = 60 })
  o.update = function()
    local c = lwm.focused()
    if not c then return "" end
    local t = c.title or ""
    if utf8.len(t) and utf8.len(t) > o.max_length then
      t = t:sub(1, utf8.offset(t, o.max_length) - 1) .. "\u{2026}"
    end
    return fill(o.format, { title = t, class = c.class or "" })
  end
  local w = lwm.widget(o)
  lwm.on("focus", function() w:refresh() end)
  lwm.on("title", function() w:refresh() end)
  lwm.on("unmanage", function() w:refresh() end)
  lwm.on("desktop", function() w:refresh() end)
  return w
end

function W.layout(o)
  o = defaults(o, { symbols = { floating = "><>", tile = "[]=", bstack = "TTT", grid = "###", monocle = "[M]" } })
  o.style = o.style or { font = "Monospace Bold 9", padding_x = 6 }
  o.update = function() return o.symbols[lwm.layout()] or lwm.layout() end
  if o.click == nil then
    local order = { "floating", "tile", "bstack", "grid", "monocle" }
    o.click = function(_, button)
      if button == 3 then return lwm.toggle_tiling() end
      local cur = lwm.layout()
      for i, name in ipairs(order) do
        if name == cur then
          return lwm.set_layout(order[(i + (button == 5 and #order - 2 or 0)) % #order + 1])
        end
      end
    end
  end
  local w = lwm.widget(o)
  lwm.on("layout", function() w:refresh() end)
  lwm.on("desktop", function() w:refresh() end)
  return w
end

function W.command(o)
  o = defaults(o, { interval = 10, format = "{output}" })
  assert(o.command, "lwm.widgets.command needs command = \"...\"")
  async(o, function(_, done)
    lwm.spawn(o.command, function(out)
      out = (out or ""):gsub("%s+$", "")
      if out == "" then return done(nil) end
      done(fill(o.format, { output = out }))
    end)
  end)
  return lwm.widget(o)
end
