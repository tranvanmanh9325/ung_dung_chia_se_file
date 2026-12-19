#ifndef SERVER_FS_COMMANDS_H
#define SERVER_FS_COMMANDS_H

#include "member_handlers.h"
#include "dir_handlers.h"
#include "file_ops_handlers.h"
#include "dir_ops_handlers.h"

int try_dispatch_fs_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                        const char *command, const char *line);
long fs_user(Session **head, int fd, pthread_mutex_t *mutex);
long fs_read_id(const char *text);

#endif
