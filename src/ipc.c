#include "ipc.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <sys/un.h>
#include <unistd.h>

#include "script.h"
#include "util.h"

#define MAX_REQUEST (256 * 1024)

static int g_listen_fd = -1;
static char g_sock_path[sizeof(((struct sockaddr_un *)0)->sun_path)];

static void compute_path(char *buf, size_t n) {
  const char *dir = getenv("XDG_RUNTIME_DIR"), *disp = getenv("DISPLAY");
  char d[64], *p;

  snprintf(d, sizeof(d), "%s", disp && *disp ? disp : "_0");
  for (p = d; *p; p++) {
    if (*p == ':' || *p == '/') {
      *p = '_';
    }
  }
  if (dir && *dir) {
    snprintf(buf, n, "%s/lwm-%s.sock", dir, d);
  } else {
    snprintf(buf, n, "/tmp/lwm-%d-%s.sock", (int)getuid(), d);
  }
}

const char *lwm_ipc_socket_path(void) {
  if (!g_sock_path[0]) {
    compute_path(g_sock_path, sizeof(g_sock_path));
  }
  return g_sock_path;
}

void lwm_ipc_init(void) {
  struct sockaddr_un addr;

  lwm_ipc_socket_path();
  if ((g_listen_fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0) {
    lwm_warn("ipc: socket: %s", strerror(errno));
    return;
  }
  fcntl(g_listen_fd, F_SETFD, FD_CLOEXEC);
  fcntl(g_listen_fd, F_SETFL, O_NONBLOCK);
  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", g_sock_path);
  unlink(g_sock_path);
  if (bind(g_listen_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 || listen(g_listen_fd, 8) < 0) {
    lwm_warn("ipc: cannot listen on %s: %s", g_sock_path, strerror(errno));
    close(g_listen_fd);
    g_listen_fd = -1;
    return;
  }
  chmod(g_sock_path, 0600);
  setenv("LWM_SOCKET", g_sock_path, 1);
  lwm_dbg("ipc socket %s", g_sock_path);
}

void lwm_ipc_cleanup(void) {
  if (g_listen_fd >= 0) {
    close(g_listen_fd);
    unlink(g_sock_path);
  }
  g_listen_fd = -1;
}

void lwm_ipc_fill_fds(fd_set *fds, int *maxfd) {
  if (g_listen_fd >= 0) {
    FD_SET(g_listen_fd, fds);
    *maxfd = MAX(*maxfd, g_listen_fd);
  }
}

static void write_all(int fd, const char *buf, size_t n) {
  while (n > 0) {
    ssize_t w = write(fd, buf, n);
    if (w < 0 && errno == EINTR) {
      continue;
    }
    if (w <= 0) {
      return;
    }
    buf += w;
    n -= (size_t)w;
  }
}

static void serve(int fd) {
  struct timeval tv = {1, 0};
  char *req = NULL, *out = NULL;
  size_t len = 0;
  ssize_t r;
  int ok;

  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
  req = lwm_xmalloc(4096 + 1);
  for (;;) {
    r = read(fd, req + len, 4096);
    if (r < 0 && errno == EINTR) {
      continue;
    }
    if (r <= 0) {
      break;
    }
    len += (size_t)r;
    if (len > MAX_REQUEST) {
      write_all(fd, "1request too large\n", 19);
      free(req);
      return;
    }
    req = lwm_xrealloc(req, len + 4096 + 1);
  }
  req[len] = '\0';
  ok = lwm_script_eval(req, &out);
  write_all(fd, ok ? "0" : "1", 1);
  if (out) {
    write_all(fd, out, strlen(out));
  }
  free(out);
  free(req);
}

void lwm_ipc_handle_fds(fd_set *fds) {
  int fd;
  if (g_listen_fd < 0 || !FD_ISSET(g_listen_fd, fds)) {
    return;
  }
  while ((fd = accept(g_listen_fd, NULL, NULL)) >= 0) {
    fcntl(fd, F_SETFD, FD_CLOEXEC);
    serve(fd);
    close(fd);
  }
}

int lwm_ipc_send(const char *code) {
  struct sockaddr_un addr;
  const char *env = getenv("LWM_SOCKET");
  char buf[4096];
  ssize_t r;
  int fd, status = 1;
  int first = 1, ends_nl = 1;

  memset(&addr, 0, sizeof(addr));
  addr.sun_family = AF_UNIX;
  compute_path(addr.sun_path, sizeof(addr.sun_path));
  if (access(addr.sun_path, F_OK) != 0 && env && *env) {
    snprintf(addr.sun_path, sizeof(addr.sun_path), "%s", env);
  }
  if ((fd = socket(AF_UNIX, SOCK_STREAM, 0)) < 0 ||
      connect(fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
    fprintf(stderr, "lwm-msg: cannot connect to %s: %s (is lwm running on this display?)\n",
            addr.sun_path, strerror(errno));
    return 2;
  }
  write_all(fd, code, strlen(code));
  shutdown(fd, SHUT_WR);
  while ((r = read(fd, buf, sizeof(buf))) > 0) {
    char *p = buf;
    if (first) {
      status = buf[0] == '0' ? 0 : 1;
      p++;
      r--;
      first = 0;
    }
    if (r > 0) {
      fwrite(p, 1, (size_t)r, status ? stderr : stdout);
      ends_nl = p[r - 1] == '\n';
    }
  }
  close(fd);
  if (first) {
    fprintf(stderr, "lwm-msg: no reply\n");
    return 2;
  }
  if (!ends_nl) {
    fputc('\n', status ? stderr : stdout);
  }
  return status;
}
