#ifndef LWM_SCRIPT_H
#define LWM_SCRIPT_H

#include <sys/select.h>
#include "lwm.h"

void lwm_config_load(const char *path);
void lwm_script_shutdown(void);

void lwm_script_call(int ref, lwm_client_t *c);
void lwm_script_unref(int ref);
const char *lwm_script_config_dir(void);
#include "launcher.h"
lwm_launcher_item_t *lwm_script_menu_items(int ref, int *count);
int lwm_script_eval(const char *code, char **out);
void lwm_script_emit(const char *event, lwm_client_t *c);
void lwm_script_widget_update(lwm_widget_t *w);
int lwm_script_widget_click(lwm_widget_t *w, unsigned int button, lwm_client_t *c);

long long lwm_script_tick(long long now);
void lwm_script_fill_fds(fd_set *fds, int *maxfd);
void lwm_script_handle_fds(fd_set *fds);

#endif
