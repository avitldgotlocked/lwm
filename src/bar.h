#ifndef LWM_BAR_H
#define LWM_BAR_H

#include "lwm.h"

void lwm_bar_config_reset(void);
lwm_panel_t *lwm_bar_add_panel(void);
int lwm_bar_add_widget(lwm_widget_type_t type, int section, int ref);
void lwm_bar_reserve(int mon, int *top, int *bottom);
void lwm_bar_hover(lwm_bar_t *b, int inside);
lwm_widget_t *lwm_bar_widget(int index);
void lwm_widget_set_content(lwm_widget_t *w, const char *text, const char *fg, const char *bg);
void lwm_widget_add_app(lwm_widget_t *w, const char *name, const char *exec, const char *icon);
void lwm_widget_refresh(int index);

void lwm_bars_create(void);
void lwm_bars_destroy(void);
void lwm_bars_raise(void);
void lwm_bars_toggle(void);
void lwm_bars_redraw(void);
void lwm_bar_mark_dirty(void);
lwm_bar_t *lwm_bar_find(Window w);
void lwm_bar_draw(lwm_bar_t *b);
void lwm_bar_click(lwm_bar_t *b, XButtonEvent *e);
int lwm_bar_height(void);
long long lwm_bars_tick(long long now);

#endif
