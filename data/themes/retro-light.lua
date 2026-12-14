local c = {
  face   = "#bdbdbd",  -- the grey everything is made of
  face2  = "#cfcfcf",
  text   = "#101010",
  dim    = "#5a5a5a",
  title  = "#5d7ca6",  -- active window
  title2 = "#46648c",
  desk   = "#4b5866",
}

return {
  name        = "Retro Light",
  description = "fvwm inspired light theme",
  colors = c,

  font              = "Sans Bold 9",
  title_height      = 20,
  border_width      = 6,
  title_align       = "center",
  title_padding     = 6,
  relief            = true,
  handles           = true,
  bevel_width       = 1,
  button_style      = "raised",
  buttons_left      = { "menu" },
  buttons_right     = { "iconify", "maximize", "close" },
  button_size       = 16,
  button_spacing    = 2,
  button_line_width = 2,

  active_title_bg   = c.title,   active_title_fg   = "#ffffff",
  inactive_title_bg = c.face,    inactive_title_fg = "#3c3c3c",
  active_border     = c.title,   inactive_border   = c.face,
  active_button_fg  = "#ffffff", inactive_button_fg = "#3c3c3c",
  button_hover_bg   = "#7090ba", button_hover_fg   = "#ffffff",
  close_hover_bg    = "#b04545",

  root_bg = c.desk,

  bar_height     = 30,
  task_max_width = 190,

  panel  = { bg = c.face, fg = c.text, font = "Sans 9", relief = "raised", bevel = 1,
             padding = { 3, 3 }, spacing = 4 },
  widget = { bg = c.face, relief = "sunken", padding_x = 7 },
  task   = { bg = c.face, fg = c.text, relief = "raised", padding = { 6, 0 },
             spacing = 3, icon_size = 16 },
  task_active = { bg = c.face2, relief = "sunken", font = "Sans Bold 9" },
  task_iconic = { fg = c.dim },
  task_urgent = { bg = "#e3a35a" },
  tray   = { bg = c.face, relief = "sunken", padding_x = 4, spacing = 4, icon_size = 16 },
  error  = { bg = "#b04545", fg = "#ffffff", relief = "sunken", padding_x = 8 },

  pager_desk          = { bg = "#8e9aa6", fg = "#2a2a2a", relief = "sunken", spacing = 2,
                          font = "Sans 7" },
  pager_desk_active   = { bg = "#9fb3c9" },
  pager_window        = { bg = c.face2, border = "#303030", border_width = 1 },
  pager_window_active = { bg = c.title, border = "#1c2c44" },

  launcher_width = 460,
  launcher_lines = 12,

  launcher          = { bg = c.face, fg = c.text, relief = "raised", bevel = 2, radius = 0,
                        padding = 4, spacing = 3, font = "Sans 9", icon_size = 16 },
  launcher_input    = { bg = { c.title, c.title2 }, fg = "#ffffff", relief = "raised",
                        padding = { 6, 4 }, font = "Sans Bold 9" },
  launcher_item     = { padding = { 6, 3 }, spacing = 8 },
  launcher_selected = { bg = c.title, fg = "#ffffff", relief = "raised" },

  desktop_icon    = { bg = c.face, fg = c.text, relief = "raised", padding = { 3, 4 },
                      icon_size = 32, font = "Sans 8" },
  notify          = { bg = c.face, fg = c.text, relief = "raised", bevel = 2, radius = 0,
                      padding = 10, spacing = 10, icon_size = 32, font = "Sans 9" },
  notify_critical = { bg = "#f0d8d8" },

  styles = {
    accent = { bg = c.face, relief = "raised", font = "Sans Bold 9", padding_x = 10 },
    clock  = { bg = c.face, relief = "sunken", padding_x = 8 },
    subtle = { fg = c.dim },
  },
}
