#define _XOPEN_SOURCE 700
#include "fs_utils.h"
#include "logger.h"
#include "server_utils.h"
#include "../db/database.h"

#include <errno.h>
#include <fcntl.h>
#include <dirent.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include <sys/fcntl.h>

pthread_mutex_t fs_tree_mutex = PTHREAD_MUTEX_INITIALIZER;

bool fs_valid_name(const char *name)
{
    if (name == NULL || *name == '\0' || strlen(name) > 255 ||
        strcmp(name, ".") == 0 || strcmp(name, "..") == 0) return false;
    for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
        if (*p <= 32 || *p == 127 || strchr("/\\|", *p)) return false;
    }
    return true;
}

bool fs_user_name(const char *name)
{
    if (!fs_valid_name(name)) return false;
    return strncasecmp(name, ".upload-", 8) && strncasecmp(name, ".copy-", 6) &&
           strncasecmp(name, ".trash-", 7);
}

static bool path_is_safe(const char *path, bool leaf_link)
{
    if (path == NULL || strncmp(path, "root/", 5) != 0 || path[5] == '\0') return false;
    char prefix[PATH_MAX];
    if (strlen(path) >= sizeof(prefix)) return false;
    strcpy(prefix, path);
    for (char *p = prefix; ; ++p) {
        if (*p != '/' && *p != '\0') continue;
        char end = *p;
        *p = '\0';
        const char *name = strrchr(prefix, '/');
        if (!fs_valid_name(name ? name + 1 : prefix)) return false;
        struct stat st;
        if (lstat(prefix, &st) == 0) {
            if (end && !S_ISDIR(st.st_mode)) return false;
            if (!end && !leaf_link && S_ISLNK(st.st_mode)) return false;
        } else if (errno != ENOENT) {
            return false;
        }
        *p = end;
        if (!end) return true;
    }
}

bool fs_path_is_safe(const char *path)
{
    return path_is_safe(path, false);
}

int fs_full_path(const char *db_path, char *out, size_t cap)
{
    if (!fs_path_is_safe(db_path)) return -1;
    int n = snprintf(out, cap, "./%s", db_path);
    return n >= 0 && (size_t)n < cap ? 0 : -1;
}

/* Người gọi giữ fs_tree_mutex từ lúc kiểm tra đến khi đổi tên. */
int fs_rename_new(const char *src, const char *dst)
{
    struct stat st;
    if (lstat(dst, &st) == 0) {
        errno = EEXIST;
        return -1;
    }
    if (errno != ENOENT) return -1;
    return rename(src, dst);
}

/* Cấp tên tạm dưới cùng mutex với thao tác công bố file. */
int fs_temp_name(long group, const char *kind, char *out, size_t cap)
{
    static unsigned long sequence;
    struct stat st;
    do {
        int n = snprintf(out, cap, "root/%ld/.%s-%ld-%lu", group, kind,
                         (long)getpid(), ++sequence);
        if (n < 0 || (size_t)n >= cap) {
            errno = ENAMETOOLONG;
            return -1;
        }
    } while (lstat(out, &st) == 0);
    if (errno != ENOENT || !fs_path_is_safe(out)) return -1;
    return 0;
}

int fs_copy_file(const char *src, const char *dst)
{
    int in = open(src, O_RDONLY | O_NOFOLLOW);
    if (in < 0) return -1;
    pthread_mutex_lock(&fs_tree_mutex);
    int out = open(dst, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
    int open_error = errno;
    pthread_mutex_unlock(&fs_tree_mutex);
    if (out < 0) {
        close(in);
        errno = open_error;
        return -1;
    }
    char buf[64 * 1024];
    int err = 0;
    for (;;) {
        ssize_t n = read(in, buf, sizeof(buf));
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) {
            if (n < 0) err = errno;
            break;
        }
        for (ssize_t off = 0; off < n;) {
            ssize_t sent = write(out, buf + off, (size_t)(n - off));
            if (sent < 0 && errno == EINTR) continue;
            if (sent <= 0) {
                err = sent < 0 ? errno : EIO;
                break;
            }
            off += sent;
        }
        if (err) break;
    }
    if (close(in) < 0 && !err) err = errno;
    if (close(out) < 0 && !err) err = errno;
    if (!err) return 0;
    unlink(dst);
    errno = err;
    return -1;
}

static int remove_node(const char *path)
{
    struct stat st;
    if (lstat(path, &st) < 0) return -1;
    if (!S_ISDIR(st.st_mode)) return unlink(path);
    DIR *dir = opendir(path);
    if (!dir) return -1;
    int err = 0;
    for (;;) {
        errno = 0;
        struct dirent *entry = readdir(dir);
        if (!entry) {
            err = errno;
            break;
        }
        if (!strcmp(entry->d_name, ".") || !strcmp(entry->d_name, "..")) continue;
        char child[PATH_MAX];
        int n = snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
        if (n < 0 || (size_t)n >= sizeof(child)) {
            err = ENAMETOOLONG;
            break;
        }
        if (remove_node(child) < 0) {
            err = errno;
            break;
        }
    }
    if (closedir(dir) < 0 && !err) err = errno;
    if (!err) return rmdir(path);
    errno = err;
    return -1;
}

int fs_remove_tree(const char *path)
{
    if (strncmp(path, "./", 2) == 0) path += 2;
    if (!path_is_safe(path, true)) return -1;
    return remove_node(path);
}

int fs_trash_name(const char *path, long id, char *out, size_t cap)
{
    const char *slash = strrchr(path, '/');
    if (!slash) return -1;
    int n = snprintf(out, cap, "%.*s/.trash-%ld-%ld", (int)(slash - path), path, id, (long)getpid());
    return n >= 0 && (size_t)n < cap ? 0 : -1;
}

static int tx(PGconn *conn, const char *cmd)
{
    PGresult *res;
    if (db_execute(conn, cmd, 0, NULL, &res) != DB_EXECUTE_SUCCESS) return -1;
    int ok = strcmp(PQcmdStatus(res), cmd) == 0;
    PQclear(res);
    return ok ? 0 : -1;
}

int fs_tx_begin(PGconn *conn) { return tx(conn, "BEGIN"); }
int fs_tx_commit(PGconn *conn) { return tx(conn, "COMMIT"); }
int fs_tx_rollback(PGconn *conn) { return tx(conn, "ROLLBACK"); }

int fs_send_status(int fd, const char *line)
{
    char buf[256];
    int n = snprintf(buf, sizeof(buf), "%s\r\n\r\n", line);
    return n >= 0 && (size_t)n < sizeof(buf) ? send_all(fd, buf, (size_t)n) : -1;
}

void fs_log(long user_id, const char *action, long entry_id, long group_id, int code)
{
    printf("[FS] user=%ld %s entry=%ld group=%ld status=%d\n",
           user_id, action, entry_id, group_id, code);
    char detail[64];
    snprintf(detail, sizeof(detail), "code=%d", code);
    log_activity(user_id, "server", action, group_id, entry_id,
                 (code >= 200 && code < 300) ? "OK" : "FAIL", detail);
}
