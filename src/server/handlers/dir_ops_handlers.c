#include "fs_commands.h"
#include "../db/repository/entry_tree_repo.h"
#include "../util/fs_utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const char *const server_error = "500 Server Error";
static const char *const duplicate = "528 Directory Already Exists";

static int create_copy_entries(PGconn *conn, const FsChange *c, long user, const Entry *list, int n)
{
    long *ids = calloc((size_t)n, sizeof(*ids));
    if (!ids) return ENTRY_ERROR;
    int rc = 0;
    for (int i = 0; i < n; ++i) {
        int parent = 0;
        for (; parent < i; ++parent)
            if (list[parent].id == list[i].parent_id) break;
        if (i && parent == i) {
            rc = ENTRY_ERROR;
            break;
        }
        Entry e;
        rc = entry_create(conn, c->entry.group_id, i ? ids[parent] : c->parent,
                          list[i].name, list[i].type, user, &e);
        if (rc) break;
        ids[i] = e.id;
    }
    free(ids);
    return rc;
}

static int stage_tree(const char *temp, const Entry *list, int n)
{
    char root[1027];
    struct stat st;
    if (fs_full_path(list[0].path, root, sizeof(root)) < 0 ||
        stat(root, &st) < 0 || !S_ISDIR(st.st_mode)) return -1;
    size_t len = strlen(list[0].path);
    for (int i = 1; i < n; ++i) {
        char src[1027], dst[1100];
        if (!entry_path_below(list[0].path, list[i].path) ||
            fs_full_path(list[i].path, src, sizeof(src)) < 0) return -1;
        int m = snprintf(dst, sizeof(dst), "%s%s", temp, list[i].path + len);
        if (m < 0 || (size_t)m >= sizeof(dst)) return -1;
        if (strcmp(list[i].type, "DIRECTORY") == 0) {
            pthread_mutex_lock(&fs_tree_mutex);
            int rc = mkdir(dst, 0755);
            pthread_mutex_unlock(&fs_tree_mutex);
            if (rc < 0) return -1;
        } else if (fs_copy_file(src, dst) < 0) {
            return -1;
        }
    }
    return 0;
}

static bool tree_unchanged(PGconn *conn, const Entry *list, int n)
{
    Entry *now;
    int count;
    if (entry_list_subtree(conn, list[0].group_id, list[0].id, &now, &count) != 0) return false;
    bool same = n == count;
    for (int i = 0; same && i < n; ++i)
        same = list[i].id == now[i].id && strcmp(list[i].path, now[i].path) == 0;
    free(now);
    return same;
}

static const char *publish_tree(PGconn *conn, long user, const FsChange *c,
                                const char *temp, const Entry *list, int count)
{
    if (fs_tx_begin(conn) < 0) return server_error;
    int rc = create_copy_entries(conn, c, user, list, count);
    bool placed = false;
    if (rc == 0) {
        placed = fs_rename_new(temp, c->dst) == 0;
        if (placed && fs_tx_commit(conn) == 0) return NULL;
        if (!placed && errno == EEXIST) rc = ENTRY_UNIQUE;
    }
    fs_tx_rollback(conn);
    if (placed && fs_remove_tree(c->dst) < 0) perror("tree copy rollback");
    return rc == ENTRY_UNIQUE ? duplicate : server_error;
}

static const char *copy_tree(PGconn *conn, long user, long dest, const FsChange *c)
{
    Entry *list;
    int count;
    if (entry_list_subtree(conn, c->entry.group_id, c->entry.id, &list, &count) != 0 || count == 0)
        return server_error;
    char temp[128];
    if (fs_temp_name(c->entry.group_id, "copy", temp, sizeof(temp)) < 0 ||
        mkdir(temp, 0755) < 0) {
        free(list);
        return server_error;
    }
    /* Chỉ giữ mutex khi kiểm tra lại và đưa cây tạm vào vị trí đích. */
    pthread_mutex_unlock(&fs_tree_mutex);
    int rc = stage_tree(temp, list, count);
    pthread_mutex_lock(&fs_tree_mutex);
    const char *reply = server_error;
    if (rc == 0) {
        FsChange now;
        reply = fs_prepare_change(conn, user, c->entry.id, true, FS_COPY, dest, NULL, &now);
        if (!reply && !tree_unchanged(conn, list, count)) reply = server_error;
        if (!reply) reply = publish_tree(conn, user, &now, temp, list, count);
    }
    if (reply && fs_path_is_safe(temp) && fs_remove_tree(temp) < 0 && errno != ENOENT)
        perror("tree copy cleanup");
    free(list);
    return reply;
}

static void dir_op(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                   FsOp op, long id, long dest, const char *name)
{
    static const char *actions[] = {"RENAME_DIR","RMDIR","COPY_DIR","MOVE_DIR"};
    static const char *success[] = {"241 Directory Renamed","242 Directory Deleted",
                                    "243 Directory Copied","244 Directory Moved"};
    long user = fs_user(head, fd, mutex);
    FsChange c = {0};
    pthread_mutex_lock(&fs_tree_mutex);
    const char *reply = fs_prepare_change(conn, user, id, true, op, dest, name, &c);
    if (!reply) {
        if (op == FS_COPY) reply = copy_tree(conn, user, dest, &c);
        else if (op == FS_DELETE) reply = fs_delete_change(conn, &c, true);
        else reply = fs_relocate(conn, &c, true, name);
    }
    pthread_mutex_unlock(&fs_tree_mutex);
    if (!reply) reply = success[op];
    fs_send_status(fd, reply);
    fs_log(user, actions[op], id, c.entry.group_id, atoi(reply));
}

void handle_rename_directory_entry(int fd, Session **head, long id, const char *name, PGconn *conn, pthread_mutex_t *mutex)
{
    dir_op(fd, head, conn, mutex, FS_RENAME, id, 0, name);
}

void handle_delete_directory_entry(int fd, Session **head, long id, PGconn *conn, pthread_mutex_t *mutex)
{
    dir_op(fd, head, conn, mutex, FS_DELETE, id, 0, NULL);
}

void handle_copy_directory_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex)
{
    dir_op(fd, head, conn, mutex, FS_COPY, id, dest, NULL);
}

void handle_move_directory_entry(int fd, Session **head, long id, long dest, PGconn *conn, pthread_mutex_t *mutex)
{
    dir_op(fd, head, conn, mutex, FS_MOVE, id, dest, NULL);
}

int try_dispatch_dir_ops_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                             const char *command, const char *line)
{
    static const char *commands[] = {"RENAME_DIR","RMDIR","COPY_DIR","MOVE_DIR"};
    int op = 0;
    while (op < 4 && strcmp(command, commands[op])) ++op;
    if (op == 4) return 0;
    char id[32], arg[257], extra;
    int n = op == FS_DELETE ? sscanf(line, "%*31s %31s %c", id, &extra) :
                             sscanf(line, "%*31s %31s %256s %c", id, arg, &extra);
    if (n != (op == FS_DELETE ? 1 : 2) &&
        !(op == FS_RENAME && (n == 1 || (n == 3 && strlen(arg) > 255)))) {
        fs_send_status(fd, server_error);
        return 1;
    }
    long entry = fs_read_id(id);
    switch (op) {
    case FS_RENAME: handle_rename_directory_entry(fd, head, entry, n == 1 ? "" : arg, conn, mutex); break;
    case FS_DELETE: handle_delete_directory_entry(fd, head, entry, conn, mutex); break;
    case FS_COPY: handle_copy_directory_entry(fd, head, entry, fs_read_id(arg), conn, mutex); break;
    case FS_MOVE: handle_move_directory_entry(fd, head, entry, fs_read_id(arg), conn, mutex); break;
    }
    return 1;
}
