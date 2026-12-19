#ifndef ENTRY_TREE_REPO_H
#define ENTRY_TREE_REPO_H

#include <libpq-fe.h>
#include <stdbool.h>
#include "models.h"

enum { ENTRY_ERROR = -1, ENTRY_UNIQUE = -2, ENTRY_MISSING = 1 };

int entry_get(PGconn *conn, long id, Entry *out);
int entry_name_taken(PGconn *conn, long group, long parent, const char *name, bool *taken);
int entry_create(PGconn *conn, long group, long parent, const char *name,
                 const char *type, long uploader, Entry *out);
int entry_rename(PGconn *conn, long id, long group, const char *name, const char *path);
int entry_move(PGconn *conn, long id, long group, long parent, const char *path);
int entry_update_descendants(PGconn *conn, long group, const char *old_path, const char *path);
int entry_delete(PGconn *conn, long id, long group);
int entry_children(PGconn *conn, long group, long parent, Entry **list, int *count);
int entry_list_subtree(PGconn *conn, long group, long root, Entry **list, int *count);
bool entry_path_below(const char *ancestor, const char *candidate);

#endif
