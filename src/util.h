#ifndef LWM_UTIL_H
#define LWM_UTIL_H

#include <stddef.h>

#define LENGTH(a) (sizeof(a) / sizeof((a)[0]))
#undef MAX
#undef MIN
#undef CLAMP
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define CLAMP(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))

extern int g_debug;

void lwm_die(const char *fmt, ...);
void lwm_warn(const char *fmt, ...);
void lwm_dbg(const char *fmt, ...);
void *lwm_xmalloc(size_t n);
void *lwm_xcalloc(size_t n, size_t size);
void *lwm_xrealloc(void *p, size_t n);
char *lwm_xstrdup(const char *s);
char *lwm_trim(char *s);
int lwm_strieq(const char *a, const char *b);
int lwm_parse_bool(const char *s, int *out);
int lwm_parse_int(const char *s, int *out);
long long lwm_now_ms(void);
void lwm_state_path(char *buf, size_t n, const char *name);
void lwm_mkdir_parents(const char *path);
char *lwm_read_file(const char *path);
int lwm_write_file(const char *path, const char *data);

#endif
