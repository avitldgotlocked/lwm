return {
  name        = "Classic",
  description = "Simplistic and basic theme",

  font              = "Serif Bold 10",
  title_height      = 20,
  border_width      = 5,
  title_align       = "left",
  title_padding     = 6,
  relief            = true,
  handles           = true,
  button_style      = "raised",
  buttons_left      = { "menu", "shade" },
  buttons_right     = { "iconify", "maximize", "close" },
  button_size       = 14,
  button_spacing    = 2,
  button_line_width = 2,

  active_title_bg   = "#3d74ad", active_title_bg2 = "#1f4f80", active_title_fg = "#ffffff",
  inactive_title_bg = "#c4c0b8", inactive_title_bg2 = "#a8a49c", inactive_title_fg = "#4a4a4a",
  active_border     = "#c8c4bc", inactive_border   = "#a8a49c",
  active_button_fg  = "#ffffff", inactive_button_fg = "#5a5a5a",
  button_hover_bg   = "#5a8ec4", button_hover_fg   = "#ffffff",
  close_hover_bg    = "#b03030",

  root_bg = "#4a6a7a",

  bar_height     = 30,
  task_max_width = 180,

  panel = {
    bg = { "#dcd8d0", "#bcb8b0" }, fg = "#202020", font = "Serif 10",
    border = "#ece8e0", border_width = 1, padding = { 4, 3 }, spacing = 4,
  },
  widget = { padding_x = 6, border = "#9c988f", border_width = 1 },
  task = {
    bg = { "#ece8e0", "#ccc8c0" }, fg = "#202020", border = "#8c887f", border_width = 1,
    padding = { 6, 0 }, spacing = 3, icon_size = 16,
  },
  task_active = { bg = { "#3d74ad", "#1f4f80" }, fg = "#ffffff", border = "#163a60" },
  task_iconic = { fg = "#6a6a6a" },
  task_urgent = { bg = { "#f0a060", "#d07030" } },
  tray = { padding_x = 4, spacing = 4, icon_size = 18, border = "#9c988f", border_width = 1 },
  pager_desk          = { bg = "#8c9cac", relief = "sunken", spacing = 2, font = "Serif 7" },
  pager_desk_active   = { bg = "#a8bcd0" },
  pager_window        = { bg = "#ece8e0", border = "#303030", border_width = 1 },
  pager_window_active = { bg = "#3d74ad", border = "#163a60" },

  styles = {
    accent = { bg = { "#3d74ad", "#1f4f80" }, fg = "#ffffff", border = "#163a60",
               padding_x = 12, font = "Serif Bold 10" },
    clock  = { bg = { "#ece8e0", "#ccc8c0" }, fg = "#101010", padding_x = 8 },
    subtle = { fg = "#4a4a4a" },
  },

  desktop_icon    = { bg = { "#ece8e0", "#ccc8c0" }, fg = "#202020", relief = "raised", padding = { 3, 4 },
                      icon_size = 32, font = "Serif 8" },
  notify          = { bg = "#dcd8d0", fg = "#202020", relief = "raised", bevel = 2, padding = 10,
                      spacing = 10, icon_size = 32, font = "Serif 10" },
  notify_critical = { bg = "#f0d0c0" },

  launcher = {
    bg = "#dcd8d0", fg = "#202020", border = "#1f4f80", border_width = 3, radius = 0,
    padding = 10, spacing = 8, font = "Serif 11", icon_size = 22,
  },
  launcher_input    = { bg = "#ffffff", fg = "#000000", border = "#8c887f", border_width = 1, padding = { 8, 6 } },
  launcher_item     = { padding = { 8, 4 }, spacing = 10 },
  launcher_selected = { bg = { "#3d74ad", "#1f4f80" }, fg = "#ffffff" },
}
