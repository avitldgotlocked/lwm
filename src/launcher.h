#ifndef LWM_LAUNCHER_H
#define LWM_LAUNCHER_H

#include "lwm.h"

typedef struct {
  char *name, *desc, *icon, *exec;
  char *search;
  char *id;
  int ref;
  int sub_ref;
  int separator;
  Window client;
} lwm_launcher_item_t;

void lwm_launcher_open_apps(void);
void lwm_launcher_open_run(void);
void lwm_launcher_open_menu(const char *prompt, lwm_launcher_item_t *items, int n, int at_pointer,
                            int width);
void lwm_launcher_close(void);
void lwm_launcher_open_switcher(unsigned int hold_mask, int dir);
int lwm_launcher_is_open(void);
void lwm_launcher_raise(void);
int lwm_launcher_handle_event(XEvent *ev);

#endif
