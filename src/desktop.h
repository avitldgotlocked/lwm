#ifndef LWM_DESKTOP_H
#define LWM_DESKTOP_H

typedef struct {
  char *id;
  char *name, *generic, *comment, *exec, *icon;
  char *keywords, *categories, *wmclass;
  int terminal, nodisplay;
} lwm_desktop_entry_t;

void lwm_desktop_scan(void);
void lwm_desktop_free(void);
int lwm_desktop_count(void);
lwm_desktop_entry_t *lwm_desktop_get(int i);
lwm_desktop_entry_t *lwm_desktop_find(const char *id);
lwm_desktop_entry_t *lwm_desktop_for_class(const char *res_class, const char *res_name);
char *lwm_desktop_command(const lwm_desktop_entry_t *e);

#endif
