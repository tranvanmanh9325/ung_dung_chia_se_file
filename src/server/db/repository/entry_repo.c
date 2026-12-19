#include "entry_repo.h"

#include <libpq-fe.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../database.h"

/* Cac cau SQL tham so hoa ($1, $2, ...) chong SQL Injection */
static const char * const SQL_GET_BY_PARENT =
    "SELECT id, name, type, path, uploader_id, group_id, parent_id, uploaded_at "
    "FROM entries WHERE group_id = $1 AND parent_id IS NOT DISTINCT FROM $2 "
    "ORDER BY type ASC, name ASC;";

static const char * const SQL_GET_BY_ID =
    "SELECT id, name, type, path, uploader_id, group_id, parent_id, uploaded_at "
    "FROM entries WHERE id = $1 AND group_id = $2;";

static const char * const SQL_CHECK_NAME_DUP =
    "SELECT EXISTS (SELECT 1 FROM entries "
    "WHERE group_id = $1 AND parent_id IS NOT DISTINCT FROM $2 AND name = $3);";

static const char * const SQL_INSERT_ENTRY =
    "INSERT INTO entries (name, type, path, uploader_id, group_id, parent_id) "
    "SELECT $1::text, $2::text, "
    "    CASE WHEN $3::bigint IS NULL THEN g.dir_path || '/' || $1 "
    "         ELSE parent.path || '/' || $1 END, "
    "    $4::bigint, g.id, $3 "
    "FROM groups g "
    "LEFT JOIN entries parent ON parent.id = $3 AND parent.group_id = g.id AND parent.type = 'DIRECTORY' "
    "WHERE g.id = $5::bigint AND ($3 IS NULL OR parent.id IS NOT NULL) "
    "RETURNING id, name, type, path, uploader_id, group_id, parent_id, uploaded_at;";

static const char * const SQL_RENAME_ENTRY =
    "UPDATE entries SET name = $1, path = $2 WHERE id = $3 AND group_id = $4 RETURNING id;";

static const char * const SQL_MOVE_ENTRY =
    "UPDATE entries SET parent_id = $1, path = $2 WHERE id = $3 AND group_id = $4 RETURNING id;";

static const char * const SQL_UPDATE_DESC_PATHS =
    "UPDATE entries SET path = $1 || SUBSTRING(path FROM CHAR_LENGTH($2) + 1) "
    "WHERE group_id = $3 AND LEFT(path, CHAR_LENGTH($2) + 1) = ($2 || '/');";

static const char * const SQL_DELETE_ENTRY =
    "DELETE FROM entries WHERE id = $1 AND group_id = $2 "
    "RETURNING id, name, type, path, uploader_id, group_id, parent_id, uploaded_at;";

static void populate_entry(PGresult *res, int row, Entry *e)
{
    memset(e, 0, sizeof(*e));
    e->id = atol(PQgetvalue(res, row, 0));
    snprintf(e->name, sizeof(e->name), "%s", PQgetvalue(res, row, 1));
    snprintf(e->type, sizeof(e->type), "%s", PQgetvalue(res, row, 2));
    snprintf(e->path, sizeof(e->path), "%s", PQgetvalue(res, row, 3));
    e->uploader_id = atol(PQgetvalue(res, row, 4));
    e->group_id = atol(PQgetvalue(res, row, 5));
    /* Quy uoc: parent_id = 0 trong C tuong ung SQL NULL (thu muc goc nhom) */
    e->parent_id = PQgetisnull(res, row, 6) ? 0 : atol(PQgetvalue(res, row, 6));
    snprintf(e->uploaded_at, sizeof(e->uploaded_at), "%s", PQgetvalue(res, row, 7));
}

/* Chuyen ID sang chuoi hoac NULL neu id <= 0 (de PostgreSQL nhan la SQL NULL) */
static const char *opt_id_param(long id, char buf[32])
{
    if (id <= 0) {
        return NULL;
    }
    snprintf(buf, 32, "%ld", id);
    return buf;
}

static int exec_sql_simple(PGconn *conn, const char *sql)
{
    PGresult *res = NULL;
    if (db_execute(conn, sql, 0, NULL, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    PQclear(res);
    return 0;
}

void get_entries_by_parent(PGconn *conn, long group_id, const char *parent_id, Entry **entries, int *count)
{
    *entries = NULL;
    *count = 0;

    char gid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { gid_buf, parent_id };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_GET_BY_PARENT, 2, params, &res) != DB_EXECUTE_SUCCESS) {
        return;
    }

    int n = PQntuples(res);
    if (n > 0) {
        *entries = calloc((size_t)n, sizeof(Entry));
        if (*entries != NULL) {
            for (int i = 0; i < n; i++) {
                populate_entry(res, i, &(*entries)[i]);
            }
            *count = n;
        }
    }
    PQclear(res);
}

void insert_entry(PGconn *conn, const char *name, const char *type,
                  const char *parent_id, long uploader_id, long group_id, Entry **entry)
{
    *entry = NULL;
    char uid_buf[32], gid_buf[32];
    snprintf(uid_buf, sizeof(uid_buf), "%ld", uploader_id);
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);

    const char *params[] = { name, type, parent_id, uid_buf, gid_buf };
    PGresult *res = NULL;
    if (db_execute(conn, SQL_INSERT_ENTRY, 5, params, &res) != DB_EXECUTE_SUCCESS) {
        return;
    }
    if (PQntuples(res) > 0) {
        *entry = malloc(sizeof(Entry));
        if (*entry != NULL) {
            populate_entry(res, 0, *entry);
        }
    }
    PQclear(res);
}

/* Xoa thu muc se tu dong xoa cac entry con nho ON DELETE CASCADE trong schema */
void delete_entry(PGconn *conn, long entry_id, long group_id, Entry **deleted_entry)
{
    *deleted_entry = NULL;
    char eid_buf[32], gid_buf[32];
    snprintf(eid_buf, sizeof(eid_buf), "%ld", entry_id);
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);

    const char *params[] = { eid_buf, gid_buf };
    PGresult *res = NULL;
    if (db_execute(conn, SQL_DELETE_ENTRY, 2, params, &res) != DB_EXECUTE_SUCCESS) {
        return;
    }
    if (PQntuples(res) > 0) {
        *deleted_entry = malloc(sizeof(Entry));
        if (*deleted_entry != NULL) {
            populate_entry(res, 0, *deleted_entry);
        }
    }
    PQclear(res);
}

int get_entry_by_id(PGconn *conn, long entry_id, long group_id, Entry *out_entry, bool *found)
{
    if (conn == NULL || entry_id <= 0 || group_id <= 0 || out_entry == NULL || found == NULL) {
        return -1;
    }
    *found = false;

    char eid_buf[32], gid_buf[32];
    snprintf(eid_buf, sizeof(eid_buf), "%ld", entry_id);
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { eid_buf, gid_buf };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_GET_BY_ID, 2, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    if (PQntuples(res) > 0) {
        populate_entry(res, 0, out_entry);
        *found = true;
    }
    PQclear(res);
    return 0;
}

int check_name_exists_in_parent(PGconn *conn, long group_id, long parent_id, const char *name, bool *exists)
{
    if (conn == NULL || group_id <= 0 || name == NULL || exists == NULL) {
        return -1;
    }
    *exists = false;

    char gid_buf[32], pid_buf[32];
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);
    const char *params[] = { gid_buf, opt_id_param(parent_id, pid_buf), name };

    PGresult *res = NULL;
    if (db_execute(conn, SQL_CHECK_NAME_DUP, 3, params, &res) != DB_EXECUTE_SUCCESS) {
        return -1;
    }
    if (PQntuples(res) > 0) {
        *exists = (strcmp(PQgetvalue(res, 0, 0), "t") == 0);
    }
    PQclear(res);
    return 0;
}

/* Ham dung chung cho ca Rename va Move: cap nhat entry goc + toan bo path con chau trong 1 transaction */
static int update_entry_and_descendants(PGconn *conn,
                                        const char *sql_update,
                                        const char *param0,
                                        const char *new_path,
                                        long entry_id,
                                        long group_id,
                                        const char *old_path,
                                        bool is_dir)
{
    if (exec_sql_simple(conn, "BEGIN") != 0) {
        return -1;
    }

    char eid_buf[32], gid_buf[32];
    snprintf(eid_buf, sizeof(eid_buf), "%ld", entry_id);
    snprintf(gid_buf, sizeof(gid_buf), "%ld", group_id);

    const char *params[] = { param0, new_path, eid_buf, gid_buf };
    PGresult *res = NULL;
    if (db_execute(conn, sql_update, 4, params, &res) != DB_EXECUTE_SUCCESS) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    int updated = PQntuples(res);
    PQclear(res);

    if (updated <= 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }

    if (is_dir) {
        const char *desc_params[] = { new_path, old_path, gid_buf };
        if (db_execute(conn, SQL_UPDATE_DESC_PATHS, 3, desc_params, &res) != DB_EXECUTE_SUCCESS) {
            exec_sql_simple(conn, "ROLLBACK");
            return -1;
        }
        PQclear(res);
    }

    if (exec_sql_simple(conn, "COMMIT") != 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    return 0;
}

int rename_entry_with_descendants(PGconn *conn, long entry_id, long group_id,
                                  const char *new_name, const char *new_path,
                                  const char *old_path, bool is_dir)
{
    if (conn == NULL || entry_id <= 0 || group_id <= 0 ||
        new_name == NULL || new_path == NULL || old_path == NULL) {
        return -1;
    }
    return update_entry_and_descendants(conn, SQL_RENAME_ENTRY, new_name,
                                        new_path, entry_id, group_id, old_path, is_dir);
}

int move_entry_with_descendants(PGconn *conn, long entry_id, long group_id,
                                long new_parent_id, const char *new_path,
                                const char *old_path, bool is_dir)
{
    if (conn == NULL || entry_id <= 0 || group_id <= 0 || new_path == NULL || old_path == NULL) {
        return -1;
    }
    char pid_buf[32];
    return update_entry_and_descendants(conn, SQL_MOVE_ENTRY, opt_id_param(new_parent_id, pid_buf),
                                        new_path, entry_id, group_id, old_path, is_dir);
}

/* De quy sao chep tung node trong cay thu muc tu src sang dest_parent_id */
static int copy_subtree_recursive(PGconn *conn, const Entry *src, long group_id,
                                  long dest_parent_id, long uploader_id, Entry *out_copied)
{
    char pid_buf[32];
    Entry *created = NULL;
    insert_entry(conn, src->name, src->type, opt_id_param(dest_parent_id, pid_buf),
                 uploader_id, group_id, &created);
    if (created == NULL) {
        return -1;
    }

    if (out_copied != NULL) {
        *out_copied = *created;
    }
    long new_dir_id = created->id;
    free(created);

    if (strcmp(src->type, "DIRECTORY") == 0) {
        char src_id_buf[32];
        snprintf(src_id_buf, sizeof(src_id_buf), "%ld", src->id);
        Entry *children = NULL;
        int count = 0;
        get_entries_by_parent(conn, group_id, src_id_buf, &children, &count);
        for (int i = 0; i < count; ++i) {
            if (copy_subtree_recursive(conn, &children[i], group_id, new_dir_id, uploader_id, NULL) != 0) {
                free(children);
                return -1;
            }
        }
        free(children);
    }
    return 0;
}

int copy_entry_tree(PGconn *conn, long src_entry_id, long group_id,
                    long dest_parent_id, long uploader_id, Entry *out_new_root)
{
    if (conn == NULL || src_entry_id <= 0 || group_id <= 0 || uploader_id <= 0) {
        return -1;
    }

    Entry src;
    bool found = false;
    if (get_entry_by_id(conn, src_entry_id, group_id, &src, &found) != 0 || !found) {
        return -1;
    }

    if (exec_sql_simple(conn, "BEGIN") != 0) {
        return -1;
    }
    if (copy_subtree_recursive(conn, &src, group_id, dest_parent_id, uploader_id, out_new_root) != 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    if (exec_sql_simple(conn, "COMMIT") != 0) {
        exec_sql_simple(conn, "ROLLBACK");
        return -1;
    }
    return 0;
}

/* Kiem tra candidate_id co nam trong cay con cua ancestor_id hay khong (chong copy/move vong) */
int check_entry_is_descendant(PGconn *conn, long group_id, long candidate_id, long ancestor_id, bool *is_desc)
{
    if (conn == NULL || group_id <= 0 || ancestor_id <= 0 || is_desc == NULL) {
        return -1;
    }
    *is_desc = false;
    if (candidate_id <= 0) {
        return 0;
    }
    if (candidate_id == ancestor_id) {
        *is_desc = true;
        return 0;
    }

    long cur = candidate_id;
    for (int depth = 0; depth < 256 && cur > 0; ++depth) {
        Entry e;
        bool found = false;
        if (get_entry_by_id(conn, cur, group_id, &e, &found) != 0) {
            return -1;
        }
        if (!found) {
            return 0;
        }
        if (e.parent_id == ancestor_id) {
            *is_desc = true;
            return 0;
        }
        cur = e.parent_id;
    }
    return 0;
}
