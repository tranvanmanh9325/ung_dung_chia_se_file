#ifndef DIR_HANDLERS_H
#define DIR_HANDLERS_H
#include <libpq-fe.h>
#include "../util/server_utils.h"

void handle_list_directory(int fd, Session **head, long group, long dir,
                           PGconn *conn, pthread_mutex_t *mutex);
void handle_make_directory(int fd, Session **head, long group, long parent, const char *name,
                           PGconn *conn, pthread_mutex_t *mutex);
int try_dispatch_dir_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                         const char *command, const char *line);

#endif
