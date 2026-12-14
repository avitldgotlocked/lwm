#ifndef LWM_APPEARANCE_H
#define LWM_APPEARANCE_H

#include "lwm.h"

int lwm_gtk_setting(const char *key, char *out, size_t size);
const char *lwm_appearance_icon_theme(void);
void lwm_appearance_apply_cursors(void);
void lwm_appearance_cleanup(void);

#endif
