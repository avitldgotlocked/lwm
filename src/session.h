#ifndef LWM_SESSION_H
#define LWM_SESSION_H

#include "lwm.h"

typedef struct {
  char *key;
  int x, y, w, h, desktop;
  int sticky, maximized;
} lwm_session_entry_t;

void lwm_session_load(void);
void lwm_session_save(void);
void lwm_session_cleanup(void);
void lwm_session_record(lwm_client_t *c);
const lwm_session_entry_t *lwm_session_lookup(lwm_client_t *c);

#endif
