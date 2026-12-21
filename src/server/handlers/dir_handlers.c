#include "fs_commands.h"
#include "../db/repository/entry_tree_repo.h"
#include "../db/repository/group_repo.h"
#include "../util/fs_utils.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char *dir_access(PGconn *conn, long user, long group, long dir)
{
    bool ok;
    if (check_group_exists(conn, group, &ok) < 0) return "500 Server Error";
    if (!ok) return "551 Group Not Found";
    if (dir) {
        Entry e;
        int rc = entry_get(conn, dir, &e);
        if (rc < 0) return "500 Server Error";
        if (rc || e.group_id != group || strcmp(e.type, "DIRECTORY")) return "526 Directory Not Found";
    }
    if (check_group_member(conn, group, user, &ok) < 0) return "500 Server Error";
    return ok ? NULL : "515 Group Access Denied";
}

static long long bytes(const Entry *entry)
{
    struct stat st;
    char path[sizeof(entry->path) + 2];
    if (strcmp(entry->type, "FILE") != 0 || fs_full_path(entry->path, path, sizeof(path)) < 0 ||
        stat(path, &st) < 0 || !S_ISREG(st.st_mode)) return 0;
    return (long long)st.st_size;
}

static void send_list(int fd, const Entry *list, int count)
{
    char buf[4096] = "249 Directory Listed\r\n";
    size_t used = strlen(buf);
    for (int i = 0; i < count; ++i) {
        const Entry *e = &list[i];
        char row[512];
        int n = snprintf(row, sizeof(row), "%ld|%s|%s|%lld|%s|%ld\r\n",
                         e->id, e->name, e->type, bytes(e), e->uploaded_at, e->uploader_id);
        if (n < 0 || (size_t)n >= sizeof(row)) return;
        if (used + (size_t)n + 2 > sizeof(buf)) {
            if (send_all(fd, buf, used) < 0) return;
            used = 0;
        }
        memcpy(buf + used, row, (size_t)n);
        used += (size_t)n;
    }
    memcpy(buf + used, "\r\n", 2);
    send_all(fd, buf, used + 2);
}

void handle_list_directory(int fd, Session **head, long group, long dir,
                           PGconn *conn, pthread_mutex_t *mutex)
{
    long user = fs_user(head, fd, mutex);
    const char *error = "500 Server Error";
    if (!user) error = "515 User Not Authenticated";
    else if (group > 0 && dir >= 0) error = dir_access(conn, user, group, dir);
    if (error) {
        fs_send_status(fd, error);
        fs_log(user, "LIST", dir, group, atoi(error));
        return;
    }
    Entry *list;
    int count;
    int rc = entry_children(conn, group, dir, &list, &count);
    if (rc != 0) fs_send_status(fd, "500 Server Error");
    else send_list(fd, list, count);
    fs_log(user, "LIST", dir, group, rc == 0 ? 249 : 500);
    free(list);
}

static const char *make_dir(PGconn *conn, long user, long group, long parent, const char *name, Entry *e)
{
    const char *error = dir_access(conn, user, group, parent);
    if (error) return error;
    if (fs_tx_begin(conn) < 0) return "500 Server Error";
    int rc = entry_create(conn, group, parent, name, "DIRECTORY", user, e);
    char path[sizeof(e->path) + 2];
    if (rc == 0 && fs_full_path(e->path, path, sizeof(path)) == 0) {
        if (mkdir(path, 0755) == 0) {
            if (fs_tx_commit(conn) == 0) return NULL;
            if (rmdir(path) < 0) perror("mkdir rollback");
        } else if (errno == EEXIST) rc = ENTRY_UNIQUE;
    }
    fs_tx_rollback(conn);
    if (rc == ENTRY_UNIQUE) return "528 Directory Already Exists";
    if (rc == ENTRY_MISSING) return "526 Directory Not Found";
    return "500 Server Error";
}

void handle_make_directory(int fd, Session **head, long group, long parent, const char *name,
                           PGconn *conn, pthread_mutex_t *mutex)
{
    long user = fs_user(head, fd, mutex);
    Entry e = {0};
    const char *reply;
    char buf[64];
    if (!user) reply = "515 User Not Authenticated";
    else if (group <= 0 || parent < 0) reply = "500 Server Error";
    else if (!fs_user_name(name)) reply = "530 Invalid Directory Name";
    else {
        pthread_mutex_lock(&fs_tree_mutex);
        reply = make_dir(conn, user, group, parent, name, &e);
        pthread_mutex_unlock(&fs_tree_mutex);
        if (!reply) {
            snprintf(buf, sizeof(buf), "240 Directory Created %ld", e.id);
            reply = buf;
        }
    }
    fs_send_status(fd, reply);
    fs_log(user, "MKDIR", !strncmp(reply, "240 ", 4) ? e.id : 0, group, atoi(reply));
}

int try_dispatch_dir_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                         const char *command, const char *line)
{
    bool mkdir_cmd = strcmp(command, "MKDIR") == 0;
    if (!mkdir_cmd && strcmp(command, "LIST") != 0) return 0;
    char group[32], dir[32], name[257], extra;
    int n = mkdir_cmd ? sscanf(line, "%*31s %31s %31s %256s %c", group, dir, name, &extra)
                      : sscanf(line, "%*31s %31s %31s %c", group, dir, &extra);
    if (mkdir_cmd && n >= 2 && (n <= 3 || strlen(name) > 255)) {
        handle_make_directory(fd, head, fs_read_id(group), fs_read_id(dir), n == 2 ? "" : name, conn, mutex);
    } else if (!mkdir_cmd && n == 2) {
        handle_list_directory(fd, head, fs_read_id(group), fs_read_id(dir), conn, mutex);
    } else {
        fs_send_status(fd, "500 Server Error");
    }
    return 1;
}
