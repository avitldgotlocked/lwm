#include "util.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>

int g_debug = 0;

static void vmsg(const char *prefix, const char *fmt, va_list ap) {
  fprintf(stderr, "lwm: %s", prefix);
  vfprintf(stderr, fmt, ap);
  fputc('\n', stderr);
}

void lwm_die(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vmsg("error: ", fmt, ap);
  va_end(ap);
  exit(1);
}

void lwm_warn(const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  vmsg("warning: ", fmt, ap);
  va_end(ap);
}

void lwm_dbg(const char *fmt, ...) {
  va_list ap;
  if (!g_debug) {
    return;
  }
  va_start(ap, fmt);
  vmsg("debug: ", fmt, ap);
  va_end(ap);
}

void *lwm_xmalloc(size_t n) {
  void *p = malloc(n ? n : 1);
  if (!p) {
    lwm_die("out of memory");
  }
  return p;
}

void *lwm_xcalloc(size_t n, size_t size) {
  void *p = calloc(n ? n : 1, size ? size : 1);
  if (!p) {
    lwm_die("out of memory");
  }
  return p;
}

void *lwm_xrealloc(void *p, size_t n) {
  p = realloc(p, n ? n : 1);
  if (!p) {
    lwm_die("out of memory");
  }
  return p;
}

char *lwm_xstrdup(const char *s) {
  char *d = strdup(s ? s : "");
  if (!d) {
    lwm_die("out of memory");
  }
  return d;
}

char *lwm_trim(char *s) {
  char *e;
  while (isspace((unsigned char)*s)) {
    s++;
  }
  e = s + strlen(s);
  while (e > s && isspace((unsigned char)e[-1])) {
    *--e = '\0';
  }
  return s;
}

int lwm_strieq(const char *a, const char *b) {
  return strcasecmp(a, b) == 0;
}

int lwm_parse_bool(const char *s, int *out) {
  if (lwm_strieq(s, "yes") || lwm_strieq(s, "true") || lwm_strieq(s, "on") || strcmp(s, "1") == 0) {
    *out = 1;
  } else if (lwm_strieq(s, "no") || lwm_strieq(s, "false") || lwm_strieq(s, "off") ||
             strcmp(s, "0") == 0) {
    *out = 0;
  } else {
    return 0;
  }
  return 1;
}

int lwm_parse_int(const char *s, int *out) {
  char *end;
  long v;
  errno = 0;
  v = strtol(s, &end, 10);
  if (errno || end == s) {
    return 0;
  }
  while (isspace((unsigned char)*end)) {
    end++;
  }
  if (*end != '\0' || v < INT_MIN || v > INT_MAX) {
    return 0;
  }
  *out = (int)v;
  return 1;
}

long long lwm_now_ms(void) {
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return (long long)ts.tv_sec * 1000 + ts.tv_nsec / 1000000;
}

void lwm_state_path(char *buf, size_t n, const char *name) {
  const char *st = getenv("XDG_STATE_HOME"), *home = getenv("HOME");
  if (st && *st) {
    snprintf(buf, n, "%s/lwm/%s", st, name);
  } else {
    snprintf(buf, n, "%s/.local/state/lwm/%s", home ? home : "/tmp", name);
  }
}

void lwm_mkdir_parents(const char *path) {
  char buf[4096], *p;
  snprintf(buf, sizeof(buf), "%s", path);
  for (p = buf + 1; *p; p++) {
    if (*p == '/') {
      *p = '\0';
      mkdir(buf, 0755);
      *p = '/';
    }
  }
}

char *lwm_read_file(const char *path) {
  FILE *fp = fopen(path, "r");
  char *buf;
  long n;

  if (!fp) {
    return NULL;
  }
  fseek(fp, 0, SEEK_END);
  n = ftell(fp);
  rewind(fp);
  buf = lwm_xmalloc(n > 0 ? (size_t)n + 1 : 1);
  n = (long)fread(buf, 1, n > 0 ? (size_t)n : 0, fp);
  buf[n > 0 ? n : 0] = '\0';
  fclose(fp);
  return buf;
}

int lwm_write_file(const char *path, const char *data) {
  char tmp[4200];
  FILE *fp;

  lwm_mkdir_parents(path);
  snprintf(tmp, sizeof(tmp), "%s.tmp", path);
  if (!(fp = fopen(tmp, "w"))) {
    return 0;
  }
  fputs(data, fp);
  if (fclose(fp) != 0) {
    return 0;
  }
  return rename(tmp, path) == 0;
}
