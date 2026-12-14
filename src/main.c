#include <errno.h>
#include <fcntl.h>
#include <locale.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <sys/wait.h>
#include <unistd.h>
#include <X11/Xproto.h>
#include <X11/Xatom.h>
#include <X11/keysym.h>
#include <X11/extensions/Xrandr.h>

#include "lwm.h"
#include "appearance.h"
#include "bar.h"
#include "client.h"
#include "config.h"
#include "desktop.h"
#include "draw.h"
#include "ewmh.h"
#include "events.h"
#include "icon.h"
#include "layout.h"
#include "notify.h"
#include "session.h"
#include "deskicon.h"
#include "ipc.h"
#include "launcher.h"
#include "monitor.h"
#include "script.h"
#include "systray.h"
#include "theme.h"
#include "util.h"

lwm_wm_t g_wm;

static int g_sigpipe_fd[2] = {-1, -1};
static volatile sig_atomic_t g_sig_reload, g_sig_quit;
static int g_another_wm;

int lwm_xerror_ignore(Display *dpy, XErrorEvent *ee) {
  (void)dpy;
  (void)ee;
  return 0;
}

int lwm_xerror_handler(Display *dpy, XErrorEvent *ee) {
  char msg[256];

  if (ee->error_code == BadWindow || ee->error_code == BadDrawable ||
      (ee->request_code == X_SetInputFocus && ee->error_code == BadMatch) ||
      (ee->request_code == X_ConfigureWindow && ee->error_code == BadMatch) ||
      (ee->request_code == X_GrabButton && ee->error_code == BadAccess) ||
      (ee->request_code == X_GrabKey && ee->error_code == BadAccess)) {
    return 0;
  }
  XGetErrorText(dpy, ee->error_code, msg, sizeof(msg));
  lwm_warn("X error: %s (request %d, resource 0x%lx)", msg, ee->request_code, ee->resourceid);
  return 0;
}

static int xerror_start(Display *dpy, XErrorEvent *ee) {
  (void)dpy;
  if (ee->error_code == BadAccess) {
    g_another_wm = 1;
  }
  return 0;
}

static void on_signal(int sig) {
  int saved = errno;
  if (sig == SIGHUP) {
    g_sig_reload = 1;
  } else {
    g_sig_quit = 1;
  }
  if (g_sigpipe_fd[1] >= 0 && write(g_sigpipe_fd[1], "x", 1) < 0) {
  }
  errno = saved;
}

static void setup_signals(void) {
  struct sigaction sa;
  int i;

  if (pipe(g_sigpipe_fd) < 0) {
    lwm_die("pipe: %s", strerror(errno));
  }
  for (i = 0; i < 2; i++) {
    fcntl(g_sigpipe_fd[i], F_SETFD, FD_CLOEXEC);
    fcntl(g_sigpipe_fd[i], F_SETFL, O_NONBLOCK);
  }

  memset(&sa, 0, sizeof(sa));
  sigemptyset(&sa.sa_mask);
  sa.sa_flags = SA_NOCLDSTOP | SA_NOCLDWAIT | SA_RESTART;
  sa.sa_handler = SIG_IGN;
  sigaction(SIGCHLD, &sa, NULL);
  while (waitpid(-1, NULL, WNOHANG) > 0)
    ;
  sa.sa_flags = 0;
  sigaction(SIGPIPE, &sa, NULL);

  sa.sa_handler = on_signal;
  sigaction(SIGHUP, &sa, NULL);
  sigaction(SIGINT, &sa, NULL);
  sigaction(SIGTERM, &sa, NULL);
}

unsigned int lwm_clean_mask(unsigned int mask) {
  return mask & ~(g_wm.numlockmask | LockMask) &
         (ShiftMask | ControlMask | Mod1Mask | Mod2Mask | Mod3Mask | Mod4Mask | Mod5Mask);
}

unsigned int lwm_binding_mods(unsigned int mod) {
  if (mod == AnyModifier) {
    return mod;
  }
  if (mod & LWM_MODKEY_PLACEHOLDER) {
    mod = (mod & ~LWM_MODKEY_PLACEHOLDER) | g_wm.cfg.modkey;
  }
  return mod;
}

static void update_numlock(void) {
  XModifierKeymap *mm = XGetModifierMapping(g_wm.dpy);
  KeyCode nl = XKeysymToKeycode(g_wm.dpy, XK_Num_Lock);
  int i, j;

  g_wm.numlockmask = 0;
  for (i = 0; i < 8 && nl; i++) {
    for (j = 0; j < mm->max_keypermod; j++) {
      if (mm->modifiermap[i * mm->max_keypermod + j] == nl) {
        g_wm.numlockmask = 1u << i;
      }
    }
  }
  XFreeModifiermap(mm);
}

void lwm_wm_grab_keys(void) {
  unsigned int locks[4];
  size_t j;
  int i;

  update_numlock();
  locks[0] = 0;
  locks[1] = LockMask;
  locks[2] = g_wm.numlockmask;
  locks[3] = g_wm.numlockmask | LockMask;

  XUngrabKey(g_wm.dpy, AnyKey, AnyModifier, g_wm.root);
  for (i = 0; i < g_wm.cfg.nkeys; i++) {
    lwm_key_binding_t *k = &g_wm.cfg.keys[i];
    KeyCode code = XKeysymToKeycode(g_wm.dpy, k->sym);
    unsigned int mod = lwm_binding_mods(k->mod);
    if (!code) {
      continue;
    }
    if (mod == AnyModifier) {
      XGrabKey(g_wm.dpy, code, AnyModifier, g_wm.root, True, GrabModeAsync, GrabModeAsync);
      continue;
    }
    for (j = 0; j < LENGTH(locks); j++) {
      XGrabKey(g_wm.dpy, code, mod | locks[j], g_wm.root, True, GrabModeAsync, GrabModeAsync);
    }
  }
}

static Pixmap g_root_pm;

static void draw_wallpaper(cairo_t *cr, cairo_surface_t *img, const char *mode, lwm_rect_t g) {
  double iw = cairo_image_surface_get_width(img), ih = cairo_image_surface_get_height(img);
  double sx = 1, sy = 1;

  cairo_save(cr);
  cairo_rectangle(cr, g.x, g.y, g.w, g.h);
  cairo_clip(cr);
  if (mode && strcmp(mode, "tile") == 0) {
    cairo_set_source_surface(cr, img, g.x, g.y);
    cairo_pattern_set_extend(cairo_get_source(cr), CAIRO_EXTEND_REPEAT);
    cairo_paint(cr);
    cairo_restore(cr);
    return;
  }
  if (mode && strcmp(mode, "stretch") == 0) {
    sx = g.w / iw;
    sy = g.h / ih;
  } else if (mode && strcmp(mode, "fit") == 0) {
    sx = sy = MIN(g.w / iw, g.h / ih);
  } else if (!mode || strcmp(mode, "center") != 0) {
    sx = sy = MAX(g.w / iw, g.h / ih);
  }
  cairo_translate(cr, g.x + (g.w - iw * sx) / 2, g.y + (g.h - ih * sy) / 2);
  cairo_scale(cr, sx, sy);
  cairo_set_source_surface(cr, img, 0, 0);
  cairo_pattern_set_filter(cairo_get_source(cr), CAIRO_FILTER_GOOD);
  cairo_paint(cr);
  cairo_restore(cr);
}

void lwm_wm_apply_root_bg(void) {
  lwm_theme_t *t = &g_wm.theme;
  cairo_surface_t *img = t->wallpaper ? lwm_image_get(t->wallpaper) : NULL;
  lwm_canvas_t cv;
  Pixmap pm;
  Atom a1, a2;
  int i;

  if (!img && !t->color_ok[LWM_COL_ROOT_BG]) {
    return;
  }
  if (!img && !t->color_ok[LWM_COL_ROOT_BG2]) {
    XSetWindowBackground(g_wm.dpy, g_wm.root, lwm_color_pixel(&t->color[LWM_COL_ROOT_BG]));
    XClearWindow(g_wm.dpy, g_wm.root);
    return;
  }
  if (!lwm_canvas_init(&cv, g_wm.sw, g_wm.sh)) {
    return;
  }
  lwm_draw_rect(cv.cr, &(lwm_color_t){0, 0, 0, 1}, 0, 0, g_wm.sw, g_wm.sh);
  for (i = 0; i < g_wm.nmons; i++) {
    lwm_rect_t g = g_wm.mons[i].geom;
    if (t->color_ok[LWM_COL_ROOT_BG]) {
      lwm_style_t s = {.set = LWM_SF_BG, .bg = t->color[LWM_COL_ROOT_BG]};
      if (t->color_ok[LWM_COL_ROOT_BG2]) {
        s.set |= LWM_SF_BG2;
        s.bg2 = t->color[LWM_COL_ROOT_BG2];
      }
      lwm_draw_box(cv.cr, &s, g.x, g.y, g.w, g.h);
    }
    if (img) {
      draw_wallpaper(cv.cr, img, t->wallpaper_mode, g);
    }
  }
  pm = lwm_canvas_steal(&cv);
  XSetWindowBackgroundPixmap(g_wm.dpy, g_wm.root, pm);
  XClearWindow(g_wm.dpy, g_wm.root);
  a1 = XInternAtom(g_wm.dpy, "_XROOTPMAP_ID", False);
  a2 = XInternAtom(g_wm.dpy, "ESETROOT_PMAP_ID", False);
  XChangeProperty(g_wm.dpy, g_wm.root, a1, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&pm, 1);
  XChangeProperty(g_wm.dpy, g_wm.root, a2, XA_PIXMAP, 32, PropModeReplace, (unsigned char *)&pm, 1);
  if (g_root_pm) {
    XFreePixmap(g_wm.dpy, g_root_pm);
  }
  g_root_pm = pm;
}

static void apply_icon_theme(void) {
  lwm_client_t *c;
  lwm_icon_set_theme(lwm_appearance_icon_theme());
  for (c = g_wm.clients; c; c = c->next) {
    lwm_client_icon_invalidate(c);
  }
}

void lwm_wm_reload(void) {
  lwm_client_t *c;

  lwm_dbg("reloading configuration");
  lwm_bars_destroy();
  lwm_theme_free(&g_wm.theme);
  lwm_config_load(g_wm.config_arg);
  lwm_theme_load(&g_wm.theme);
  lwm_layouts_init();
  apply_icon_theme();
  lwm_appearance_apply_cursors();
  lwm_desktop_scan();
  g_wm.desktop = MIN(g_wm.desktop, g_wm.cfg.ndesktops - 1);
  for (c = g_wm.clients; c; c = c->next) {
    if (c->desktop >= g_wm.cfg.ndesktops) {
      lwm_client_set_desktop(c, g_wm.cfg.ndesktops - 1);
    }
    lwm_client_update_visibility(c);
  }
  lwm_ewmh_set_desktops();
  lwm_wm_grab_keys();
  for (c = g_wm.clients; c; c = c->next) {
    lwm_client_grab_buttons(c, c == g_wm.focused);
  }
  lwm_monitors_update();
  lwm_wm_apply_root_bg();
  lwm_deskicons_refresh();
  lwm_notify_restyle();
  lwm_notify_init();
}

static void check_other_wm(void) {
  XSetErrorHandler(xerror_start);
  XSelectInput(g_wm.dpy, g_wm.root, SubstructureRedirectMask);
  XSync(g_wm.dpy, False);
  if (g_another_wm) {
    lwm_die("another window manager is already running");
  }
  XSetErrorHandler(lwm_xerror_handler);
  XSync(g_wm.dpy, False);
}

static void scan(void) {
  Window d1, d2, *wins = NULL;
  unsigned int n = 0, i;
  XWindowAttributes wa;
  int pass;

  if (!XQueryTree(g_wm.dpy, g_wm.root, &d1, &d2, &wins, &n)) {
    return;
  }
  for (pass = 0; pass < 2; pass++) {
    for (i = 0; i < n; i++) {
      Window trans = None;
      int is_trans;
      if (!XGetWindowAttributes(g_wm.dpy, wins[i], &wa) || wa.override_redirect ||
          wins[i] == g_wm.wmcheck) {
        continue;
      }
      is_trans = XGetTransientForHint(g_wm.dpy, wins[i], &trans) != 0;
      if (is_trans != (pass == 1)) {
        continue;
      }
      if (wa.map_state == IsViewable || lwm_icccm_get_state(wins[i]) == IconicState) {
        lwm_client_manage(wins[i], &wa, 1);
      }
    }
  }
  if (wins) {
    XFree(wins);
  }
}

static void setup(void) {
  XSetWindowAttributes wa;
  int rr_error;

  g_wm.screen = DefaultScreen(g_wm.dpy);
  g_wm.root = RootWindow(g_wm.dpy, g_wm.screen);
  g_wm.visual = DefaultVisual(g_wm.dpy, g_wm.screen);
  g_wm.depth = DefaultDepth(g_wm.dpy, g_wm.screen);
  g_wm.cmap = DefaultColormap(g_wm.dpy, g_wm.screen);
  g_wm.sw = DisplayWidth(g_wm.dpy, g_wm.screen);
  g_wm.sh = DisplayHeight(g_wm.dpy, g_wm.screen);

  check_other_wm();
  g_wm.gc = XCreateGC(g_wm.dpy, g_wm.root, 0, NULL);
  lwm_draw_init();
  if (XSetLocaleModifiers("") && !(g_wm.xim = XOpenIM(g_wm.dpy, NULL, NULL, NULL)) &&
      XSetLocaleModifiers("@im=none")) {
    g_wm.xim = XOpenIM(g_wm.dpy, NULL, NULL, NULL);
  }

  g_wm.has_randr = XRRQueryExtension(g_wm.dpy, &g_wm.randr_event, &rr_error);
  if (g_wm.has_randr) {
    XRRSelectInput(g_wm.dpy, g_wm.root,
                   RRScreenChangeNotifyMask | RRCrtcChangeNotifyMask | RROutputChangeNotifyMask);
  }

  lwm_ewmh_init();
  lwm_ipc_init();
  lwm_config_load(g_wm.config_arg);
  lwm_theme_load(&g_wm.theme);
  lwm_layouts_init();
  apply_icon_theme();
  lwm_appearance_apply_cursors();
  lwm_ewmh_set_desktops();
  lwm_monitors_update();

  wa.cursor = g_wm.cur_normal;
  wa.event_mask = SubstructureRedirectMask | SubstructureNotifyMask | ButtonPressMask |
                  StructureNotifyMask | PropertyChangeMask;
  XChangeWindowAttributes(g_wm.dpy, g_wm.root, CWEventMask | CWCursor, &wa);
  lwm_wm_apply_root_bg();
  lwm_wm_grab_keys();

  lwm_session_load();
  lwm_notify_init();
  scan();
  lwm_deskicons_refresh();
  if (!g_wm.focused) {
    lwm_client_focus(lwm_client_top_visible(NULL));
  }
  if (g_wm.first_start) {
    lwm_script_emit("startup", NULL);
  }
  g_wm.first_start = 0;
}

static void process_flags(void) {
  if (g_sig_quit) {
    g_sig_quit = 0;
    g_wm.running = 0;
  }
  if (g_sig_reload) {
    g_sig_reload = 0;
    g_wm.reload = 1;
  }
  if (g_wm.reload && g_wm.running) {
    g_wm.reload = 0;
    lwm_wm_reload();
  }
  if (g_wm.screen_dirty && g_wm.running && !XPending(g_wm.dpy)) {
    lwm_screen_changed();
  }
}

static long long earliest(long long a, long long b) {
  if (a < 0) {
    return b;
  }
  if (b < 0) {
    return a;
  }
  return MIN(a, b);
}

static void run(void) {
  int xfd = ConnectionNumber(g_wm.dpy);
  XEvent ev;
  char buf[64];

  XSync(g_wm.dpy, False);
  g_wm.running = 1;
  while (g_wm.running) {
    long long now, deadline;
    struct timeval tv, *tvp = NULL;
    fd_set fds;
    int maxfd;

    while (g_wm.running && XPending(g_wm.dpy)) {
      XNextEvent(g_wm.dpy, &ev);
      if (XFilterEvent(&ev, None)) {
        continue;
      }
      lwm_events_handle(&ev);
      process_flags();
    }
    process_flags();
    if (!g_wm.running) {
      break;
    }

    now = lwm_now_ms();
    lwm_layout_check();
    deadline = earliest(earliest(lwm_script_tick(now), lwm_bars_tick(now)), lwm_notify_tick(now));
    lwm_bars_redraw();
    XFlush(g_wm.dpy);
    if (XPending(g_wm.dpy) || g_wm.reload) {
      continue;
    }

    FD_ZERO(&fds);
    FD_SET(xfd, &fds);
    FD_SET(g_sigpipe_fd[0], &fds);
    maxfd = MAX(xfd, g_sigpipe_fd[0]);
    lwm_script_fill_fds(&fds, &maxfd);
    lwm_ipc_fill_fds(&fds, &maxfd);
    lwm_notify_fill_fds(&fds, &maxfd);
    if (deadline >= 0) {
      long long wait = MAX(deadline - lwm_now_ms(), 0);
      tv.tv_sec = wait / 1000;
      tv.tv_usec = (wait % 1000) * 1000;
      tvp = &tv;
    }
    if (select(maxfd + 1, &fds, NULL, NULL, tvp) < 0) {
      if (errno != EINTR) {
        lwm_die("select: %s", strerror(errno));
      }
      FD_ZERO(&fds);
    }
    if (FD_ISSET(g_sigpipe_fd[0], &fds)) {
      while (read(g_sigpipe_fd[0], buf, sizeof(buf)) > 0)
        ;
    }
    lwm_script_handle_fds(&fds);
    lwm_ipc_handle_fds(&fds);
    lwm_notify_handle_fds(&fds);
  }
}

static void cleanup(int restarting) {
  lwm_client_t *c, **order;
  int n = 0, i;

  for (c = g_wm.stack; c; c = c->snext) {
    n++;
  }
  order = lwm_xcalloc(n, sizeof(*order));
  for (i = 0, c = g_wm.stack; c; c = c->snext) {
    order[i++] = c;
  }
  for (i = 0; i < n; i++) {
    lwm_session_record(order[i]);
  }
  lwm_session_save();
  lwm_session_cleanup();
  for (i = n - 1; i >= 0; i--) {
    lwm_client_release(order[i], restarting);
    free(order[i]->fs);
    free(order[i]);
  }
  free(order);
  g_wm.clients = g_wm.stack = g_wm.focused = NULL;

  XUngrabKey(g_wm.dpy, AnyKey, AnyModifier, g_wm.root);
  lwm_launcher_close();
  lwm_ipc_cleanup();
  lwm_notify_cleanup();
  lwm_systray_shutdown();
  lwm_bars_destroy();
  lwm_script_shutdown();
  lwm_theme_free(&g_wm.theme);
  lwm_theme_release_specs(&g_wm.theme);
  lwm_config_free(&g_wm.cfg);
  free(g_wm.config_error);
  lwm_appearance_cleanup();
  lwm_icon_cleanup();
  lwm_desktop_free();
  lwm_draw_cleanup();
  if (g_wm.xim) {
    XCloseIM(g_wm.xim);
  }
  XFreeGC(g_wm.dpy, g_wm.gc);
  lwm_ewmh_cleanup();
  free(g_wm.mons);
  free(g_wm.docks);
  XSetInputFocus(g_wm.dpy, PointerRoot, RevertToPointerRoot, CurrentTime);
  XSync(g_wm.dpy, False);
  XCloseDisplay(g_wm.dpy);
  g_wm.dpy = NULL;
  close(g_sigpipe_fd[0]);
  close(g_sigpipe_fd[1]);
}

static int send_command(long cmd) {
  Display *dpy = XOpenDisplay(NULL);
  XEvent ev;

  if (!dpy) {
    lwm_die("cannot open display");
  }
  memset(&ev, 0, sizeof(ev));
  ev.xclient.type = ClientMessage;
  ev.xclient.window = DefaultRootWindow(dpy);
  ev.xclient.message_type = XInternAtom(dpy, "_LWM_COMMAND", False);
  ev.xclient.format = 32;
  ev.xclient.data.l[0] = cmd;
  XSendEvent(dpy, DefaultRootWindow(dpy), False, SubstructureRedirectMask | SubstructureNotifyMask,
             &ev);
  XSync(dpy, False);
  XCloseDisplay(dpy);
  return 0;
}

static void usage(FILE *f) {
  fprintf(f,
          "usage: lwm [-c init.lua] [-d]\n"
          "       lwm -e LUA | -r | -R | -Q | -v | -h\n"
          "       lwm-msg LUA...   (or lwm-msg - to read stdin)\n"
          "\n"
          "  -c FILE   use FILE instead of ~/.config/lwm/init.lua\n"
          "  -d        print debug messages\n"
          "  -e LUA    run Lua in the running lwm and print the result\n"
          "  -r        tell the running lwm to reload its configuration\n"
          "  -R        tell the running lwm to restart\n"
          "  -Q        tell the running lwm to quit\n"
          "  -v        print version\n"
          "  -h        show this help\n");
}

static int msg_main(int argc, char *argv[]) {
  size_t len = 0, cap = 256;
  char *code = lwm_xmalloc(cap);
  int i;

  code[0] = '\0';
  if (argc < 2 && isatty(STDIN_FILENO)) {
    char line[4096];
    printf("lwm %s console: Lua runs inside the window manager. Ctrl+D quits.\n", LWM_VERSION);
    for (;;) {
      printf("lwm> ");
      fflush(stdout);
      if (!fgets(line, sizeof(line), stdin)) {
        break;
      }
      if (*lwm_trim(line)) {
        lwm_ipc_send(lwm_trim(line));
      }
    }
    putchar('\n');
    free(code);
    return 0;
  }
  if (argc < 2) {
    fprintf(stderr,
            "usage: lwm-msg LUA...   e.g. lwm-msg 'lwm.goto_desktop(2)'\n"
            "       lwm-msg          (interactive console)\n");
    return 2;
  }
  if (argc == 2 && strcmp(argv[1], "-") == 0) {
    size_t r;
    while ((r = fread(code + len, 1, cap - len - 1, stdin)) > 0) {
      len += r;
      if (cap - len < 256) {
        code = lwm_xrealloc(code, cap *= 2);
      }
    }
    code[len] = '\0';
  } else {
    for (i = 1; i < argc; i++) {
      size_t l = strlen(argv[i]);
      while (len + l + 2 > cap) {
        code = lwm_xrealloc(code, cap *= 2);
      }
      if (i > 1) {
        code[len++] = ' ';
      }
      memcpy(code + len, argv[i], l + 1);
      len += l;
    }
  }
  i = lwm_ipc_send(code);
  free(code);
  return i;
}

int main(int argc, char *argv[]) {
  int opt;
  const char *base = strrchr(argv[0], '/');

  if (strncmp(base ? base + 1 : argv[0], "lwm-msg", 7) == 0) {
    return msg_main(argc, argv);
  }

  while ((opt = getopt(argc, argv, "c:de:rRQvh")) != -1) {
    switch (opt) {
    case 'e':
      return lwm_ipc_send(optarg);
    case 'c':
      g_wm.config_arg = optarg;
      break;
    case 'd':
      g_debug = 1;
      break;
    case 'r':
      return send_command(LWM_CMD_RELOAD);
    case 'R':
      return send_command(LWM_CMD_RESTART);
    case 'Q':
      return send_command(LWM_CMD_QUIT);
    case 'v':
      printf("lwm %s\n", LWM_VERSION);
      return 0;
    case 'h':
      usage(stdout);
      return 0;
    default:
      usage(stderr);
      return 1;
    }
  }
  if (optind < argc) {
    usage(stderr);
    return 1;
  }

  if (!setlocale(LC_CTYPE, "") || !XSupportsLocale()) {
    lwm_warn("no locale support");
  }
  if (!(g_wm.dpy = XOpenDisplay(NULL))) {
    lwm_die("cannot open display");
  }

  g_wm.first_start = !getenv("LWM_RESTARTED");
  unsetenv("LWM_RESTARTED");

  setup_signals();
  setup();
  run();

  cleanup(g_wm.restart);
  if (g_wm.restart) {
    setenv("LWM_RESTARTED", "1", 1);
    execvp(argv[0], argv);
    lwm_die("restart failed: %s", strerror(errno));
  }
  return 0;
}
