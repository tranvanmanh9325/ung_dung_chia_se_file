#ifndef FILE_OPS_HANDLERS_H
#define FILE_OPS_HANDLERS_H

#include <libpq-fe.h>
#include <stdbool.h>
#include "../db/repository/models.h"
#include "../util/server_utils.h"

typedef enum { FS_RENAME, FS_DELETE, FS_COPY, FS_MOVE } FsOp;
typedef struct {
    Entry entry;
    long parent;
    char path[1025];
    char src[1027], dst[1027];
} FsChange;

const char *fs_prepare_change(PGconn *conn, long user, long id, bool dir, FsOp op,
                              long dest, const char *name, FsChange *change);
const char *fs_relocate(PGconn *conn, const FsChange *change, bool dir, const char *name);
const char *fs_delete_change(PGconn *conn, const FsChange *change, bool dir);
int try_dispatch_file_ops_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                              const char *command, const char *line);
void handle_rename_file_entry(int fd, Session **head, long id, const char *name, PGconn *conn, pthread_mutex_t *mutex);
void handle_delete_file_entry(int fd, Session **head, long id, PGconn *conn, pthread_mutex_t *mutex);
void handle_copy_file_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex);
void handle_move_file_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex);

#endif
