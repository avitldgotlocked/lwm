local c = {
  face    = "#33363c",  -- the grey everything is made of
  face_hi = "#3d4148",
  well    = "#26282d",  -- sunken wells: widgets, tray, pager
  text    = "#d4d7dc",
  dim     = "#868c96",
  title   = "#3f6390",  -- active window
  title2  = "#2f4c72",
  desk    = "#16181b",
  accent  = "#6f9bd1",
  red     = "#b8434a",
}

return {
  name        = "Retro",
  description = "fvwm inspired dark theme",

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
  inactive_title_bg = c.face,    inactive_title_fg = c.dim,
  active_border     = c.title,   inactive_border   = c.face,
  active_button_fg  = "#ffffff", inactive_button_fg = c.dim,
  button_hover_bg   = c.accent,  button_hover_fg   = "#ffffff",
  close_hover_bg    = c.red,

  root_bg = c.desk,

  bar_height     = 30,
  task_max_width = 190,

  panel  = { bg = c.face, fg = c.text, font = "Sans 9", relief = "raised", bevel = 1,
             padding = { 3, 3 }, spacing = 4 },
  widget = { bg = c.well, relief = "sunken", padding_x = 7 },
  task   = { bg = c.face, fg = c.text, relief = "raised", padding = { 6, 0 },
             spacing = 3, icon_size = 16 },
  task_active = { bg = c.face_hi, fg = "#ffffff", relief = "sunken", font = "Sans Bold 9" },
  task_iconic = { fg = c.dim },
  task_urgent = { bg = "#9a6a2a", fg = "#ffffff" },
  tray   = { bg = c.well, relief = "sunken", padding_x = 4, spacing = 4, icon_size = 16 },
  error  = { bg = c.red, fg = "#ffffff", relief = "sunken", padding_x = 8 },

  pager_desk          = { bg = c.well, fg = c.dim, relief = "sunken", spacing = 2,
                          font = "Sans 7" },
  pager_desk_active   = { bg = "#2c3a4d" },
  pager_window        = { bg = "#4a4f58", border = "#121316", border_width = 1 },
  pager_window_active = { bg = c.title, border = "#0e1a2a" },

  launcher_width = 460,
  launcher_lines = 12,

  launcher          = { bg = c.face, fg = c.text, relief = "raised", bevel = 2, radius = 0,
                        padding = 4, spacing = 3, font = "Sans 9", icon_size = 16 },
  launcher_input    = { bg = { c.title, c.title2 }, fg = "#ffffff", relief = "raised",
                        padding = { 6, 4 }, font = "Sans Bold 9" },
  launcher_item     = { padding = { 6, 3 }, spacing = 8 },
  launcher_selected = { bg = c.title, fg = "#ffffff", relief = "raised" },

  desktop_icon    = { bg = "$face", fg = "$text", relief = "raised", padding = { 3, 4 },
                      icon_size = 32, font = "Sans 8" },
  notify          = { bg = "$face", fg = "$text", relief = "raised", bevel = 2, radius = 0,
                      padding = 10, spacing = 10, icon_size = 32, font = "Sans 9" },
  notify_critical = { bg = "#4a2a2e", hilight = "$red", shadow = "#1a0e10" },

  styles = {
    accent = { bg = c.face, relief = "raised", font = "Sans Bold 9", padding_x = 10 },
    clock  = { bg = c.well, relief = "sunken", padding_x = 8 },
    subtle = { fg = c.dim },
  },
}
