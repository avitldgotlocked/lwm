#ifndef LWM_LAYOUT_H
#define LWM_LAYOUT_H

#include "lwm.h"

void lwm_layouts_init(void);
const char *lwm_layout_name(int layout);
int lwm_layout_from_name(const char *name);
int lwm_layout_of(int desk);
void lwm_layout_set(int desk, int layout);
void lwm_layout_toggle_tiling(void);
void lwm_layout_cycle(int dir);
void lwm_arrange(int desk);
void lwm_arrange_all(void);

int lwm_client_tileable(const lwm_client_t *c);
void lwm_client_set_floating(lwm_client_t *c, int on);
void lwm_client_set_titlebar(lwm_client_t *c, int on);

void lwm_focus_dir(int dir);
void lwm_move_dir(lwm_client_t *c, int dir);
void lwm_resize_dir(lwm_client_t *c, int dir);
void lwm_layout_zoom(lwm_client_t *c);
void lwm_layout_gaps(int delta);
void lwm_layout_master_count(int delta);
int lwm_dir_from_name(const char *s);

void lwm_layout_check(void);

#endif
