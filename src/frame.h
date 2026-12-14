#ifndef LWM_FRAME_H
#define LWM_FRAME_H

#include "lwm.h"

typedef enum {
  LWM_REG_NONE,
  LWM_REG_CLIENT,
  LWM_REG_TITLE,
  LWM_REG_BUTTON,
  LWM_REG_BORDER
} lwm_frame_region_t;

void lwm_frame_draw(lwm_client_t *c);
lwm_frame_region_t lwm_frame_region(lwm_client_t *c, int x, int y, lwm_button_type_t *btn);
int lwm_frame_resize_dir(lwm_client_t *c, int x, int y);
void lwm_frame_hover(lwm_client_t *c, int x, int y);
void lwm_frame_unhover(lwm_client_t *c);

#endif
