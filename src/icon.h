#ifndef LWM_ICON_H
#define LWM_ICON_H

#include "lwm.h"

void lwm_icon_set_theme(const char *theme);
void lwm_icon_cleanup(void);
cairo_surface_t *lwm_icon_lookup(const char *name, int size);
cairo_surface_t *lwm_client_icon(lwm_client_t *c, int size);
void lwm_client_icon_invalidate(lwm_client_t *c);
cairo_surface_t *lwm_image_get(const char *name);
int lwm_resolve_path(const char *name, char *out, size_t size);

#endif
