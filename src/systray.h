#ifndef LWM_SYSTRAY_H
#define LWM_SYSTRAY_H

#include "lwm.h"

void lwm_systray_enable(int on);
void lwm_systray_shutdown(void);
int lwm_systray_handle_event(XEvent *ev);
int lwm_systray_count(void);
void lwm_systray_place(lwm_bar_t *b, int x, int y, int w, int h, int icon_size, int spacing);
void lwm_systray_hide(void);
void lwm_systray_raise(void);
Window lwm_systray_window(void);

#endif
