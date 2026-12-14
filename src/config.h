#ifndef LWM_CONFIG_H
#define LWM_CONFIG_H

#include "lwm.h"

void lwm_config_defaults(lwm_config_t *cfg);
void lwm_config_free(lwm_config_t *cfg);
void lwm_config_set_desktops(lwm_config_t *cfg, const char **names, int n);

int lwm_parse_mods(const char *s, unsigned int *out);
int lwm_parse_key_combo(const char *s, unsigned int *mod, KeySym *sym);
int lwm_parse_button_combo(const char *s, unsigned int *mod, unsigned int *button);
int lwm_parse_context(const char *s, int *ctx);
int lwm_parse_action_string(const char *s, lwm_action_t *out);
const char *lwm_action_name(lwm_action_type_t t);

void lwm_config_bind_key(unsigned int mod, KeySym sym, lwm_action_t act);
void lwm_config_bind_mouse(unsigned int mod, unsigned int button, int ctx, lwm_action_t act);
void lwm_config_bind_mouse_gestures(unsigned int mod, unsigned int button, int ctx,
                                    lwm_action_t *gest);

#endif
