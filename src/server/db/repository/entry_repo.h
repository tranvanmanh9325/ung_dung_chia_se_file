#ifndef ENTRY_REPO_H
#define ENTRY_REPO_H

#include <stdbool.h>
#include "../db_types.h"
#include "models.h"

/* Thao tac co ban tren bang entries (parent_id = NULL / "0" la thu muc goc nhom) */
void get_entries_by_parent(PGconn *conn, long group_id, const char *parent_id, Entry **entries, int *count);
void insert_entry(PGconn *conn, const char *name, const char *type, const char *parent_id, long uploader_id, long group_id, Entry **entry);
void delete_entry(PGconn *conn, long entry_id, long group_id, Entry **deleted_entry);

/* Thao tac mo rong cho quan ly file & thu muc */
int get_entry_by_id(PGconn *conn, long entry_id, long group_id, Entry *out_entry, bool *found);
int check_name_exists_in_parent(PGconn *conn, long group_id, long parent_id, const char *name, bool *exists);
int rename_entry_with_descendants(PGconn *conn, long entry_id, long group_id,
                                  const char *new_name, const char *new_path,
                                  const char *old_path, bool is_dir);
int move_entry_with_descendants(PGconn *conn, long entry_id, long group_id,
                                long new_parent_id, const char *new_path,
                                const char *old_path, bool is_dir);
int copy_entry_tree(PGconn *conn, long src_entry_id, long group_id,
                    long dest_parent_id, long uploader_id, Entry *out_new_root);
int check_entry_is_descendant(PGconn *conn, long group_id, long candidate_id,
                              long ancestor_id, bool *is_desc);

#endif /* ENTRY_REPO_H */
