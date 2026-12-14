local c = {
  bg0 = "#1e222a", bg1 = "#2e3440", bg2 = "#3b4252", bg3 = "#434c5e", bg4 = "#4c566a",
  fg0 = "#eceff4", fg1 = "#d8dee9", fg2 = "#aeb6c4", dim = "#6b7385", dimmer = "#5c6577",
  red = "#bf616a", orange = "#d08770", frost = "#5e81ac", frost2 = "#81a1c1",
}

return {
  name        = "Modern",
  description = "Flat and dark",
  colors = c,

  font              = "Sans Bold 10",
  title_height      = 24,
  border_width      = 4,
  title_align       = "center",
  title_padding     = 8,
  buttons_left      = {},
  buttons_right     = { "iconify", "maximize", "close" },
  button_size       = 16,
  button_spacing    = 4,
  button_line_width = 2,

  active_title_bg   = c.bg2,  active_title_fg   = c.fg0,
  inactive_title_bg = c.bg1,  inactive_title_fg = c.dim,
  active_border     = c.frost, inactive_border   = c.bg1,  -- the focus cue when titlebars are off
  active_button_fg  = c.fg1,  inactive_button_fg = c.dimmer,
  button_hover_bg   = c.bg4,  button_hover_fg   = c.fg0,
  close_hover_bg    = c.red,

  root_bg  = "#232834",
  root_bg2 = "#15181e",

  bar_height     = 36,
  bar_margin_x   = 10,  -- margins float the panel off the screen edges
  bar_margin_y   = 8,
  task_max_width = 200,

  panel = {
    bg = { "#2e3440", "#272c36" }, fg = c.fg1, font = "Sans 10",
    border = c.bg3, border_width = 1, padding = { 8, 5 }, spacing = 6,
  },
  widget = { padding_x = 8, radius = 6 },
  task = {
    bg = "#353c4a", fg = c.fg2, radius = 6, padding = { 8, 0 },
    spacing = 4, icon_size = 16,
  },
  task_active = { bg = { c.bg4, c.bg3 }, fg = c.fg0, border = c.frost2, border_width = 1 },
  task_iconic = { bg = "#0000", fg = c.dim, border = c.bg3, border_width = 1 },  -- "#0000" = transparent
  task_urgent = { bg = c.orange, fg = c.bg1 },
  tray  = { padding_x = 6, spacing = 6, icon_size = 18 },
  desktop_icon    = { bg = "#2e3440d9", fg = c.fg1, radius = 8, padding = { 4, 6 }, icon_size = 36,
                      font = "Sans 8" },
  notify          = { bg = c.bg1, fg = c.fg1, border = c.bg3, border_width = 1, radius = 12,
                      padding = 12, spacing = 12, icon_size = 36, font = "Sans 10" },
  notify_critical = { border = c.red, border_width = 2 },
  pager_desk          = { bg = "#272c36", fg = c.dim, border = c.bg2, border_width = 1, spacing = 3 },
  pager_desk_active   = { bg = c.bg2, border = c.frost2 },
  pager_window        = { bg = c.bg4, border = c.dim, border_width = 1 },
  pager_window_active = { bg = c.frost, border = c.frost2 },
  error = { bg = c.red, fg = "#ffffff", padding_x = 8, radius = 6 },

  styles = {
    accent = { bg = { c.frost2, c.frost }, fg = "#ffffff", radius = 6, padding_x = 12,
               font = "Sans Bold 10" },
    clock  = { bg = c.bg2, padding_x = 10 },
    subtle = { fg = c.fg2 },
  },

  launcher_width = 620,
  launcher_lines = 8,

  launcher = {
    bg = c.bg1, fg = c.fg1, border = c.bg4, border_width = 2, radius = 12,
    padding = 14, spacing = 10, font = "Sans 11", icon_size = 24,
  },
  launcher_input    = { bg = c.bg2, fg = c.fg0, radius = 8, padding = { 12, 9 } },
  launcher_item     = { radius = 8, padding = { 10, 5 }, spacing = 12 },
  launcher_selected = { bg = c.frost, fg = "#ffffff" },
}
