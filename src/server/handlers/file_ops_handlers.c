#include "fs_commands.h"
#include "../db/repository/entry_tree_repo.h"
#include "../db/repository/group_repo.h"
#include "../util/fs_utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *const server_error = "500 Server Error";

static const char *duplicate(bool dir)
{
    return dir ? "528 Directory Already Exists" : "527 File Already Exists";
}

const char *fs_prepare_change(PGconn *conn, long user, long id, bool dir, FsOp op,
                              long dest, const char *name, FsChange *c)
{
    if (!user) return "515 User Not Authenticated";
    if (id <= 0 || ((op == FS_COPY || op == FS_MOVE) && dest < 0)) return server_error;
    if (op == FS_RENAME && !fs_user_name(name))
        return dir ? "530 Invalid Directory Name" : "529 Invalid File Name";
    int rc = entry_get(conn, id, &c->entry);
    if (rc < 0) return server_error;
    if (rc || strcmp(c->entry.type, dir ? "DIRECTORY" : "FILE"))
        return dir ? "526 Directory Not Found" : "525 File Not Found";
    long group = c->entry.group_id;
    bool ok;
    if (check_group_member(conn, group, user, &ok) < 0) return server_error;
    if (!ok) return "515 Group Access Denied";
    if (check_group_owner(conn, group, user, &ok) < 0) return server_error;
    if (!ok) return "535 Not Group Owner";
    if (fs_full_path(c->entry.path, c->src, sizeof(c->src)) < 0) return server_error;
    if (op == FS_DELETE) return NULL;

    c->parent = op == FS_RENAME ? c->entry.parent_id : dest;
    char parent[1025];
    if (c->parent) {
        Entry e;
        rc = entry_get(conn, c->parent, &e);
        if (rc < 0) return server_error;
        if (rc || e.group_id != group || strcmp(e.type, "DIRECTORY")) return "526 Directory Not Found";
        if (dir && entry_path_below(c->entry.path, e.path)) return "532 Invalid Destination";
        strcpy(parent, e.path);
    } else {
        snprintf(parent, sizeof(parent), "root/%ld", group);
    }
    if (!name) name = c->entry.name;
    if (entry_name_taken(conn, group, c->parent, name, &ok) != 0) return server_error;
    if (ok) return duplicate(dir);
    int n = snprintf(c->path, sizeof(c->path), "%s/%s", parent, name);
    if (n < 0 || (size_t)n >= sizeof(c->path) ||
        fs_full_path(c->path, c->dst, sizeof(c->dst)) < 0) return server_error;
    return NULL;
}

const char *fs_relocate(PGconn *conn, const FsChange *c, bool dir, const char *name)
{
    long id = c->entry.id, group = c->entry.group_id;
    if (fs_tx_begin(conn) < 0) return server_error;
    if (fs_rename_new(c->src, c->dst) < 0) {
        int err = errno;
        fs_tx_rollback(conn);
        return err == EEXIST ? duplicate(dir) : server_error;
    }
    int rc;
    if (name) rc = entry_rename(conn, id, group, name, c->path);
    else rc = entry_move(conn, id, group, c->parent, c->path);
    if (!rc && dir) rc = entry_update_descendants(conn, group, c->entry.path, c->path);
    if (!rc && fs_tx_commit(conn) == 0) return NULL;
    fs_tx_rollback(conn);
    /* DB chưa lưu được nên trả file về tên cũ. */
    if (fs_rename_new(c->dst, c->src) < 0) perror("rename rollback");
    return rc == ENTRY_UNIQUE ? duplicate(dir) : server_error;
}

const char *fs_delete_change(PGconn *conn, const FsChange *c, bool dir)
{
    char trash[1100];
    if (fs_trash_name(c->src, c->entry.id, trash, sizeof(trash)) < 0) return server_error;
    if (fs_tx_begin(conn) < 0) return server_error;
    bool staged = fs_rename_new(c->src, trash) == 0;
    if (!staged && (dir || errno != ENOENT)) {
        fs_tx_rollback(conn);
        return server_error;
    }
    int rc = entry_delete(conn, c->entry.id, c->entry.group_id);
    if (rc != 0 || fs_tx_commit(conn) < 0) {
        fs_tx_rollback(conn);
        if (staged && fs_rename_new(trash, c->src) < 0) perror("delete rollback");
        return server_error;
    }
    if (staged && (dir ? fs_remove_tree(trash) : unlink(trash)) < 0) perror("delete cleanup");
    return NULL;
}

static const char *copy_file(PGconn *conn, long user, long dest, const FsChange *c)
{
    char staged[128];
    if (fs_temp_name(c->entry.group_id, "copy", staged, sizeof(staged)) < 0)
        return server_error;
    /* Chép dữ liệu ngoài mutex, kiểm tra lại đích trước khi đổi tên. */
    pthread_mutex_unlock(&fs_tree_mutex);
    int rc = fs_copy_file(c->src, staged);
    pthread_mutex_lock(&fs_tree_mutex);
    if (rc < 0) return server_error;

    FsChange now;
    const char *reply = fs_prepare_change(conn, user, c->entry.id, false, FS_COPY, dest, NULL, &now);
    if (!reply && strcmp(c->src, now.src)) reply = server_error;
    if (!reply && fs_rename_new(staged, now.dst) < 0)
        reply = errno == EEXIST ? duplicate(false) : server_error;
    if (reply) {
        if (unlink(staged) < 0) perror("copy cleanup");
        return reply;
    }
    rc = entry_create(conn, now.entry.group_id, now.parent, now.entry.name, "FILE", user, NULL);
    if (rc == 0) return NULL;
    if (unlink(now.dst) < 0) perror("copy rollback");
    return rc == ENTRY_UNIQUE ? duplicate(false) : server_error;
}

static void file_op(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                    FsOp op, long id, long dest, const char *name)
{
    static const char *action[] = {"RENAME","DELETE","COPY","MOVE"};
    static const char *success[] = {"245 File Renamed","246 File Deleted","247 File Copied","248 File Moved"};
    long user = fs_user(head, fd, mutex);
    FsChange c = {0};
    pthread_mutex_lock(&fs_tree_mutex);
    const char *reply = fs_prepare_change(conn, user, id, false, op, dest, name, &c);
    if (!reply) {
        if (op == FS_COPY) reply = copy_file(conn, user, dest, &c);
        else if (op == FS_DELETE) reply = fs_delete_change(conn, &c, false);
        else reply = fs_relocate(conn, &c, false, name);
    }
    pthread_mutex_unlock(&fs_tree_mutex);
    if (!reply) reply = success[op];
    fs_send_status(fd, reply);
    fs_log(user, action[op], id, c.entry.group_id, atoi(reply));
}

void handle_rename_file_entry(int fd, Session **head, long id, const char *name, PGconn *conn, pthread_mutex_t *mutex)
{
    file_op(fd, head, conn, mutex, FS_RENAME, id, 0, name);
}

void handle_delete_file_entry(int fd, Session **head, long id, PGconn *conn, pthread_mutex_t *mutex)
{
    file_op(fd, head, conn, mutex, FS_DELETE, id, 0, NULL);
}

void handle_copy_file_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex)
{
    file_op(fd, head, conn, mutex, FS_COPY, id, dest, NULL);
}

void handle_move_file_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex)
{
    file_op(fd, head, conn, mutex, FS_MOVE, id, dest, NULL);
}

int try_dispatch_file_ops_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                              const char *command, const char *line)
{
    static const char *commands[] = {"RENAME","DELETE","COPY","MOVE"};
    int op = 0;
    while (op < 4 && strcmp(command, commands[op])) ++op;
    if (op == 4) return 0;
    char id[32], arg[257], extra;
    int n = op == FS_DELETE ? sscanf(line, "%*31s %31s %c", id, &extra)
                            : sscanf(line, "%*31s %31s %256s %c", id, arg, &extra);
    if (n != (op == FS_DELETE ? 1 : 2) &&
        !(op == FS_RENAME && (n == 1 || (n == 3 && strlen(arg) > 255)))) {
        fs_send_status(fd, server_error);
        return 1;
    }
    long entry = fs_read_id(id);
    switch (op) {
    case FS_RENAME: handle_rename_file_entry(fd, head, entry, n == 1 ? "" : arg, conn, mutex); break;
    case FS_DELETE: handle_delete_file_entry(fd, head, entry, conn, mutex); break;
    case FS_COPY: handle_copy_file_entry(fd, head, entry, fs_read_id(arg), conn, mutex); break;
    case FS_MOVE: handle_move_file_entry(fd, head, entry, fs_read_id(arg), conn, mutex); break;
    }
    return 1;
}
