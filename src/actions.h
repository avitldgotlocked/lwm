#ifndef LWM_ACTIONS_H
#define LWM_ACTIONS_H

#include "lwm.h"

void lwm_action_run(const lwm_action_t *a, lwm_client_t *c, XEvent *ev, int ctx);
void lwm_button_activate(lwm_client_t *c, lwm_button_type_t b);
void lwm_action_move(lwm_client_t *c);
void lwm_action_set_drag_origin(int x, int y);
void lwm_action_clear_drag_origin(void);
void lwm_action_resize(lwm_client_t *c, int dir);
void lwm_spawn(const char *cmd);

#endif
