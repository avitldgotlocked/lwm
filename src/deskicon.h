#ifndef LWM_DESKICON_H
#define LWM_DESKICON_H

#include "lwm.h"

void lwm_deskicon_update(lwm_client_t *c);
void lwm_deskicon_destroy(lwm_client_t *c);
void lwm_deskicons_refresh(void);
void lwm_deskicons_arrange(void);
int lwm_deskicon_handle_event(XEvent *ev);
int lwm_deskicons_list(Window *out, int max);
int lwm_deskicon_rect(const lwm_client_t *c, lwm_rect_t *r);

#endif
