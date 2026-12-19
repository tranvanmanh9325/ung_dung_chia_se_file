#ifndef FS_UTILS_H
#define FS_UTILS_H

#include <libpq-fe.h>
#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

extern pthread_mutex_t fs_tree_mutex;

bool fs_valid_name(const char *name);
bool fs_user_name(const char *name);
bool fs_path_is_safe(const char *path);
int fs_full_path(const char *db_path, char *out, size_t cap);
int fs_copy_file(const char *src, const char *dst);
int fs_rename_new(const char *src, const char *dst);
int fs_temp_name(long group, const char *kind, char *out, size_t cap);
int fs_remove_tree(const char *path);
int fs_trash_name(const char *path, long id, char *out, size_t cap);
int fs_tx_begin(PGconn *conn);
int fs_tx_commit(PGconn *conn);
int fs_tx_rollback(PGconn *conn);
int fs_send_status(int fd, const char *line);
void fs_log(long user_id, const char *action, long entry_id, long group_id, int code);

#endif
