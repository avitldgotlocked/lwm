# lwm - light window manager

![lwm](preview.png)

lwm is an extremely flexible and lightweight X11 window manager that works both as a floating
window manager and as a tiling window manager. Every part of it is configured and scripted in **Lua**.

## Features

- **Floating and tiling.** Every desktop is either floating (fvwm style) or tiled (`tile`, `bstack`, `grid`
  and `monocle` layouts).
- **Configured in Lua.** configured via `init.lua`, allows you to configure everything, incl. bars, keybinds, menus, etc.
- **A built-in bar you can shape.** Theme-able and modular status bar that can display both premade or custom widgets. Can be turned off.
- **Themes you switch live.** Themes are Lua files with palettes,
  gradients, bevels, wallpapers and per-element styles. Pick one from the
  Themes menu (Mod+Shift+t); bundled are *retro*, *modern*, *retro-light* and *classic*.
- **Launcher, menus and notifications built in.** A rofi-style app launcher
  (Mod+Shift+d), fvwm-style root and window menus, a Mod+Tab window
  switcher and a freedesktop notification daemon, all themed together.
- **Plays well with others.** EWMH and ICCCM support, multi-monitor (RandR),
   and it follows
  your custom icon and cursor themes.

## Building
  
You need a C99 compiler, `make`, `pkg-config`, and the development headers
for libX11, libXext, Xrandr, Xcursor, Lua (5.4 or 5.5), Cairo, Pango,
librsvg, gdk-pixbuf and libdbus. lwm doesn't need systemd. libdbus is only
for the notification daemon; `make DBUS=0` builds without it, and
`lwm.notify()` popups still work.

```sh
# Fedora: sudo dnf install libX11-devel libXext-devel libXrandr-devel libXcursor-devel lua-devel cairo-devel pango-devel librsvg2-devel gdk-pixbuf2-devel dbus-devel xorg-x11-server-Xephyr
# Debian: sudo apt install libx11-dev libxext-dev libxrandr-dev libxcursor-dev liblua5.4-dev libcairo2-dev libpango1.0-dev librsvg2-dev libgdk-pixbuf-2.0-dev libdbus-1-dev xserver-xephyr
make            # ./lwm (and the ./lwm-msg link)
make debug      # ./lwm-debug (-g -O0, plus ASan/UBSan if libasan/libubsan are installed)
sudo make install   # system-wide, see below
make install-config # install editable ~/.config/lwm/init.lua
```

`sudo make install` puts each file in its standard place (`PREFIX`
defaults to `/usr/local`; packagers can set `DESTDIR`):

| File | Installed to |
|---|---|
| `lwm`, `lwm-msg` | `$PREFIX/bin` |
| themes | `$PREFIX/share/lwm/themes/` |
| default `init.lua` | `/etc/xdg/lwm/init.lua` (set `SYSCONFDIR` or `XDGCONFDIR` to change) |
| session entry | `$PREFIX/share/xsessions/lwm.desktop` |

`make install-config` copies the default `init.lua` to
`~/.config/lwm/init.lua` (honoring `$XDG_CONFIG_HOME`) and creates
`~/.config/lwm/themes/` for your own themes. It never overwrites an
existing file. `sudo make uninstall` removes the system-wide files.

If your distribution names Lua's pkg-config file differently, override
`PKGS`, for example
`make PKGS="x11 xext xrandr xcursor lua5.4 cairo cairo-xlib pangocairo librsvg-2.0 gdk-pixbuf-2.0 dbus-1"`.


## Getting started

Pick **lwm** in your display manager after installing, or add `exec lwm` to
`~/.xinitrc`.

Your config is `~/.config/lwm/init.lua`: run `make install-config` to get a
copy of the default one, and reload it with Mod+Shift+r. See
[CONFIGURING.md](CONFIGURING.md) for how to configure lwm and the full Lua
API reference.

### Basic keybinds

| Keys | Action |
|---|---|
| Mod+Shift+Return | terminal |
| Mod+Shift+d | application launcher |
| Mod+e | toggle tiling on this desktop |
| Mod+h/j/k/l | focus left/down/up/right (+Shift to move, +Ctrl to resize) |
| Mod+q | close the window |
| Mod+Shift+t | theme menu |
| Mod+Shift+r / Mod+Shift+e | reload / quit |

To try lwm without leaving your current desktop, run it in a nested X
server: `scripts/xephyr.sh` (see `scripts/xephyr.sh -h`).
