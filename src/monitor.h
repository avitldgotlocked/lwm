#ifndef LWM_MONITOR_H
#define LWM_MONITOR_H

#include "lwm.h"

void lwm_monitors_update(void);
void lwm_screen_changed(void);
void lwm_workarea_update(void);
lwm_monitor_t *lwm_monitor_at(int x, int y);
lwm_monitor_t *lwm_monitor_under_pointer(void);
int lwm_pointer_position(int *x, int *y);

void lwm_dock_add(Window w);
int lwm_dock_remove(Window w);
int lwm_dock_find(Window w);
void lwm_dock_update(Window w);
void lwm_docks_raise(void);

#endif
