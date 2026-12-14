#ifndef LWM_THEME_H
#define LWM_THEME_H

#include "lwm.h"

void lwm_theme_defaults(lwm_theme_t *t);
void lwm_theme_release_specs(lwm_theme_t *t);
int lwm_theme_set(lwm_theme_t *t, const char *key, const char *value);
void lwm_theme_load(lwm_theme_t *t);
void lwm_theme_free(lwm_theme_t *t);
const char *lwm_button_name(lwm_button_type_t b);
lwm_style_t *lwm_theme_named_style(lwm_theme_t *t, const char *name, int create);
void lwm_theme_palette_set(lwm_theme_t *t, const char *name, const lwm_color_t *c);
int lwm_theme_palette_get(const lwm_theme_t *t, const char *name, lwm_color_t *out);
int lwm_theme_color_index(const char *key);
int lwm_theme_parse_buttons(const char *s, int *out, int *n);

int lwm_style_index(const char *name);
const char *lwm_style_name(int st);
int lwm_style_set(lwm_style_t *s, const char *key, const char *value);
void lwm_style_clear(lwm_style_t *s);
void lwm_style_resolve(lwm_style_t *dst, const lwm_style_t *child, const lwm_style_t *parent,
                       int text_only);

#endif
