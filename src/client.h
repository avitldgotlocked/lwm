#ifndef LWM_CLIENT_H
#define LWM_CLIENT_H

#include "lwm.h"

lwm_client_t *lwm_client_find(Window w);
void lwm_client_manage(Window w, const XWindowAttributes *wa, int adopting);
void lwm_client_unmanage(lwm_client_t *c, int destroyed);
void lwm_client_release(lwm_client_t *c, int keep_iconic);

int lwm_client_bw(const lwm_client_t *c);
int lwm_client_th(const lwm_client_t *c);
void lwm_client_frame_size(const lwm_client_t *c, int *fw, int *fh);
lwm_monitor_t *lwm_client_monitor(const lwm_client_t *c);

void lwm_client_configure(lwm_client_t *c);
void lwm_client_move(lwm_client_t *c, int x, int y);
void lwm_client_send_configure(lwm_client_t *c);
void lwm_client_apply_size_hints(const lwm_client_t *c, int *w, int *h);
void lwm_client_update_size_hints(lwm_client_t *c);
void lwm_client_update_wm_hints(lwm_client_t *c);
int lwm_client_update_title(lwm_client_t *c);
void lwm_client_update_decorations(lwm_client_t *c);
void lwm_client_update_frame_extents(lwm_client_t *c);
void lwm_client_grab_buttons(lwm_client_t *c, int focused);

void lwm_client_focus(lwm_client_t *c);
lwm_client_t *lwm_client_top_visible(const lwm_client_t *except);
void lwm_client_raise(lwm_client_t *c);
void lwm_client_lower(lwm_client_t *c);
void lwm_client_cycle(int dir);
void lwm_client_center(lwm_client_t *c);
void lwm_client_close(lwm_client_t *c);
void lwm_client_kill(lwm_client_t *c);
void lwm_client_iconify(lwm_client_t *c);
void lwm_client_deiconify(lwm_client_t *c);
void lwm_client_set_maximized(lwm_client_t *c, int on);
void lwm_client_set_fullscreen(lwm_client_t *c, int on);
void lwm_client_set_shaded(lwm_client_t *c, int on);
void lwm_clients_refit(void);
void lwm_client_tile(lwm_client_t *c, int zone);

int lwm_client_on_desktop(const lwm_client_t *c);
int lwm_client_visible(const lwm_client_t *c);
void lwm_client_update_visibility(lwm_client_t *c);
void lwm_desktop_goto(int d);
void lwm_client_set_desktop(lwm_client_t *c, int d);
void lwm_client_set_sticky(lwm_client_t *c, int on);
void lwm_client_set_layer(lwm_client_t *c, int layer);
int lwm_monitor_has_fullscreen(int mon);
void lwm_stack_apply(void);
void lwm_clients_swap(lwm_client_t *a, lwm_client_t *b);
int lwm_client_mru(lwm_client_t **out, int max, int this_desktop);

void lwm_client_update_opacity(lwm_client_t *c);
void lwm_client_set_opacity(lwm_client_t *c, double opacity);

void lwm_client_update_float_hint(lwm_client_t *c);

#endif
