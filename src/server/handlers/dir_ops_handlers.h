#ifndef DIR_OPS_HANDLERS_H
#define DIR_OPS_HANDLERS_H

#include <libpq-fe.h>
#include "../util/server_utils.h"

int try_dispatch_dir_ops_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                             const char *command, const char *line);
void handle_rename_directory_entry(int fd, Session **head, long id, const char *name, PGconn *conn, pthread_mutex_t *mutex);
void handle_delete_directory_entry(int fd, Session **head, long id, PGconn *conn, pthread_mutex_t *mutex);
void handle_copy_directory_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex);
void handle_move_directory_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex);

#endif
