#ifndef LWM_IPC_H
#define LWM_IPC_H

#include <sys/select.h>
#include "lwm.h"

void lwm_ipc_init(void);
void lwm_ipc_cleanup(void);
void lwm_ipc_fill_fds(fd_set *fds, int *maxfd);
void lwm_ipc_handle_fds(fd_set *fds);
const char *lwm_ipc_socket_path(void);
int lwm_ipc_send(const char *code);

#endif
