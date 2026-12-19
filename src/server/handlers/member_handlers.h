#ifndef MEMBER_HANDLERS_H
#define MEMBER_HANDLERS_H

#include <libpq-fe.h>
#include "../util/server_utils.h"

void handle_remove_member(int fd, Session **head, long group, long target,
                          PGconn *conn, pthread_mutex_t *mutex);
int try_dispatch_member_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                            const char *command, const char *line);

#endif
