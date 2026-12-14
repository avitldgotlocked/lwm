#ifndef LWM_NOTIFY_H
#define LWM_NOTIFY_H

#include <sys/select.h>
#include "lwm.h"

void lwm_notify_init(void);
void lwm_notify_cleanup(void);
unsigned int lwm_notify_show(const char *app, const char *summary, const char *body,
                             const char *icon, int urgency, int timeout_ms, unsigned int replaces,
                             int has_default_action);
void lwm_notify_close(unsigned int id, int reason);
long long lwm_notify_tick(long long now);
void lwm_notify_fill_fds(fd_set *fds, int *maxfd);
void lwm_notify_handle_fds(fd_set *fds);
int lwm_notify_handle_event(XEvent *ev);
void lwm_notify_raise(void);
void lwm_notify_restyle(void);

#endif
