#ifndef ENTRY_REPO_H
#define ENTRY_REPO_H

#include <stdbool.h>
#include <stddef.h>
#include <libpq-fe.h>
#include "models.h"

void get_entries_by_parent(PGconn *conn, long group_id, const char *parent_id, Entry **entries, int *count);
void get_parent_dir_entries(PGconn *conn, long entry_id, long group_id, Entry **entries, int *count);
void check_duplicate_entry(PGconn *conn, long group_id, const char *parent_id, const char *name, const char *type, bool *res);
int get_directory_entry_info(PGconn *conn, long group_id, long entry_id, char *path, size_t path_capacity);
int get_file_entry_info(PGconn *conn, long entry_id, long *group_id, char *path, size_t path_capacity);
void insert_entry(PGconn *conn, const char *name, const char *type, const char *parent_id, long uploader_id, long group_id, Entry **entry);
void rename_entry(PGconn *conn, long entry_id, long group_id, const char *new_name, const char *new_path);
void update_descendant_paths(PGconn *conn, const char *new_path, const char *old_path, long group_id);
void delete_entry(PGconn *conn, long entry_id, long group_id, Entry **deleted_entry);

#endif /* ENTRY_REPO_H */
