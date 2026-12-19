#define _POSIX_C_SOURCE 200809L
#include "server_utils.h"

#include <dirent.h>
#include <errno.h>
#include <limits.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

#include "../../common/net_io.h"
#include "../../common/protocol.h"
#include "../db/repository/entry_repo.h"
#include "authz.h"

void list_builder_init(ListBuilder *lb, int count, bool collect_inline)
{
    memset(lb, 0, sizeof(*lb));
    lb->collect_inline = collect_inline;
    int n = snprintf(lb->inline_buf, sizeof(lb->inline_buf), "count=%d", count);
    if (n > 0) {
        lb->inline_len = (size_t)n;
    }
}

int list_builder_add(ListBuilder *lb, const char *pasv_line, const char *inline_item)
{
    size_t plen = strlen(pasv_line);
    if (lb->len + plen + 1 > lb->cap) {
        size_t new_cap = (lb->cap == 0) ? 4096 : lb->cap * 2;
        while (new_cap < lb->len + plen + 1) {
            new_cap *= 2;
        }
        char *grown = realloc(lb->data, new_cap);
        if (grown == NULL) {
            return -1;
        }
        lb->data = grown;
        lb->cap = new_cap;
    }
    memcpy(lb->data + lb->len, pasv_line, plen);
    lb->len += plen;
    lb->data[lb->len] = '\0';

    if (lb->collect_inline && inline_item != NULL) {
        size_t ilen = strlen(inline_item);
        if (lb->inline_len + ilen + 2 < sizeof(lb->inline_buf)) {
            int w = snprintf(lb->inline_buf + lb->inline_len,
                             sizeof(lb->inline_buf) - lb->inline_len,
                             " %s", inline_item);
            if (w > 0) {
                lb->inline_len += (size_t)w;
            }
        }
    }
    return 0;
}

void list_builder_free(ListBuilder *lb)
{
    free(lb->data);
    lb->data = NULL;
    lb->len = 0;
    lb->cap = 0;
}

int parse_id_arg(const char *arg, bool allow_zero, long *out_id)
{
    int64_t val = 0;
    if (proto_parse_int64(arg, &val) != 0 || val > LONG_MAX) {
        return -1;
    }
    if (!allow_zero && val <= 0) {
        return -1;
    }
    *out_id = (long)val;
    return 0;
}

int reply_and_log(Session *s, log_level_t level, const char *action,
                  long gid, long tid, int code, const char *msg, const char *data)
{
    net_send_response(s->control_fd, code, msg, data);
    logger_log(level, s->client_addr, s->user_id, action, gid, tid, code,
               (data != NULL && data[0] != '\0') ? data : msg);
    return 0;
}

int resolve_parent_logical_path(PGconn *conn, long group_id, long parent_id,
                                char *out, size_t out_size,
                                int *err_code, const char **err_msg)
{
    if (parent_id == 0) {
        snprintf(out, out_size, "root/%ld", group_id);
        return 0;
    }

    Entry parent;
    bool found = false;
    if (get_entry_by_id(conn, parent_id, group_id, &parent, &found) != 0) {
        *err_code = RESP_SERVER_ERROR;
        *err_msg = "Server Error";
        return -1;
    }
    if (!found || strcmp(parent.type, "DIRECTORY") != 0) {
        *err_code = RESP_DIR_NOT_FOUND;
        *err_msg = "Directory Not Found";
        return -1;
    }
    snprintf(out, out_size, "%s", parent.path);
    return 0;
}

int fs_mkdir_p(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return -1;
    }

    char tmp[1024];
    size_t len = strlen(path);
    if (len >= sizeof(tmp)) {
        return -1;
    }
    memcpy(tmp, path, len + 1);

    for (char *p = tmp + 1; *p != '\0'; ++p) {
        if (*p == '/') {
            *p = '\0';
            if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
                return -1;
            }
            *p = '/';
        }
    }

    if (mkdir(tmp, 0755) != 0 && errno != EEXIST) {
        return -1;
    }
    return 0;
}

int fs_resolve_disk_path(const char *storage_root, const char *logical_path, char *out, size_t out_size)
{
    if (storage_root == NULL || storage_root[0] == '\0' ||
        logical_path == NULL || out == NULL || out_size == 0 ||
        !authz_is_safe_path(logical_path)) {
        return -1;
    }

    const char *rel = logical_path;
    if (strncmp(logical_path, "root/", 5) == 0) {
        rel = logical_path + 5;
    } else if (strcmp(logical_path, "root") == 0) {
        rel = "";
    } else if (logical_path[0] == '/') {
        rel = logical_path + 1;
    }

    int n = (rel[0] == '\0')
                ? snprintf(out, out_size, "%s", storage_root)
                : snprintf(out, out_size, "%s/%s", storage_root, rel);
    return (n < 0 || (size_t)n >= out_size) ? -1 : 0;
}

int fs_build_group_root_disk_path(const char *storage_root, long group_id, char *out, size_t out_size)
{
    if (storage_root == NULL || group_id <= 0 || out == NULL || out_size == 0) {
        return -1;
    }
    int n = snprintf(out, out_size, "%s/%ld", storage_root, group_id);
    return (n < 0 || (size_t)n >= out_size) ? -1 : 0;
}

int fs_build_child_logical_path(const char *parent_logical_path, const char *name, char *out, size_t out_size)
{
    if (parent_logical_path == NULL || name == NULL || out == NULL || out_size == 0) {
        return -1;
    }
    int n = snprintf(out, out_size, "%s/%s", parent_logical_path, name);
    return (n < 0 || (size_t)n >= out_size) ? -1 : 0;
}

void fs_logical_to_display_dir(long group_id, const char *logical_path, char *out, size_t out_size)
{
    if (out == NULL || out_size == 0) {
        return;
    }
    if (logical_path == NULL || logical_path[0] == '\0') {
        snprintf(out, out_size, "/");
        return;
    }

    char prefix[64];
    snprintf(prefix, sizeof(prefix), "root/%ld", group_id);
    size_t plen = strlen(prefix);
    if (strncmp(logical_path, prefix, plen) == 0) {
        const char *rest = logical_path + plen;
        snprintf(out, out_size, "%s", (rest[0] == '\0') ? "/" : rest);
    } else {
        snprintf(out, out_size, "/%s", logical_path);
    }
}

int fs_remove_recursive(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return -1;
    }

    struct stat st;
    if (lstat(path, &st) != 0) {
        return (errno == ENOENT) ? 0 : -1;
    }
    if (!S_ISDIR(st.st_mode)) {
        return unlink(path);
    }

    DIR *dir = opendir(path);
    if (dir == NULL) {
        return -1;
    }

    struct dirent *ent;
    int rc = 0;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char child[2048];
        int n = snprintf(child, sizeof(child), "%s/%s", path, ent->d_name);
        if (n < 0 || (size_t)n >= sizeof(child) || fs_remove_recursive(child) != 0) {
            rc = -1;
            break;
        }
    }
    closedir(dir);

    return (rc == 0) ? rmdir(path) : -1;
}

int fs_copy_file_chunked(const char *src_path, const char *dst_path)
{
    if (src_path == NULL || dst_path == NULL) {
        return -1;
    }

    FILE *in = fopen(src_path, "rb");
    if (in == NULL) {
        return -1;
    }
    FILE *out = fopen(dst_path, "wb");
    if (out == NULL) {
        fclose(in);
        return -1;
    }

    char *buf = malloc(PROTO_DATA_CHUNK_SIZE);
    if (buf == NULL) {
        fclose(in);
        fclose(out);
        unlink(dst_path);
        return -1;
    }

    int rc = 0;
    size_t nr;
    while ((nr = fread(buf, 1, PROTO_DATA_CHUNK_SIZE, in)) > 0) {
        if (fwrite(buf, 1, nr, out) != nr) {
            rc = -1;
            break;
        }
    }
    if (ferror(in)) {
        rc = -1;
    }

    free(buf);
    fclose(in);
    if (fclose(out) != 0) {
        rc = -1;
    }
    if (rc != 0) {
        unlink(dst_path);
    }
    return rc;
}

int fs_copy_dir_recursive(const char *src_path, const char *dst_path)
{
    if (src_path == NULL || dst_path == NULL) {
        return -1;
    }

    struct stat st;
    if (lstat(src_path, &st) != 0) {
        return -1;
    }
    if (!S_ISDIR(st.st_mode)) {
        return fs_copy_file_chunked(src_path, dst_path);
    }
    if (fs_mkdir_p(dst_path) != 0) {
        return -1;
    }

    DIR *dir = opendir(src_path);
    if (dir == NULL) {
        return -1;
    }

    struct dirent *ent;
    int rc = 0;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) {
            continue;
        }
        char sub_src[2048], sub_dst[2048];
        int n1 = snprintf(sub_src, sizeof(sub_src), "%s/%s", src_path, ent->d_name);
        int n2 = snprintf(sub_dst, sizeof(sub_dst), "%s/%s", dst_path, ent->d_name);
        if (n1 < 0 || (size_t)n1 >= sizeof(sub_src) ||
            n2 < 0 || (size_t)n2 >= sizeof(sub_dst) ||
            fs_copy_dir_recursive(sub_src, sub_dst) != 0) {
            rc = -1;
            break;
        }
    }
    closedir(dir);

    if (rc != 0) {
        fs_remove_recursive(dst_path);
    }
    return rc;
}

int fs_get_file_size(const char *path, int64_t *out_size)
{
    struct stat st;
    if (path == NULL || out_size == NULL || stat(path, &st) != 0 || !S_ISREG(st.st_mode)) {
        return -1;
    }
    *out_size = (int64_t)st.st_size;
    return 0;
}

int pasv_accept_data_conn(Session *s, int timeout_ms)
{
    if (s == NULL || s->pasv_listen_fd < 0) {
        return -1;
    }

    struct pollfd pfd = { .fd = s->pasv_listen_fd, .events = POLLIN, .revents = 0 };
    int rc;
    do {
        rc = poll(&pfd, 1, timeout_ms);
    } while (rc < 0 && errno == EINTR);

    if (rc <= 0 || !(pfd.revents & POLLIN)) {
        session_close_data(s);
        return -1;
    }

    int dfd = accept(s->pasv_listen_fd, NULL, NULL);
    close(s->pasv_listen_fd);
    s->pasv_listen_fd = -1;
    if (dfd < 0) {
        return -1;
    }

    struct timeval tv = { .tv_sec = 30, .tv_usec = 0 };
    setsockopt(dfd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(dfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    s->data_fd = dfd;
    return dfd;
}

int send_list_over_data_or_inline(Session *s, int success_code, const char *success_msg,
                                  const ListBuilder *lb)
{
    if (s == NULL || success_msg == NULL || lb == NULL) {
        return -1;
    }

    if (s->pasv_listen_fd >= 0) {
        if (net_send_response(s->control_fd, RESP_TRANSFER_READY, "Transfer Ready", NULL) != 0) {
            session_close_data(s);
            return -1;
        }
        int dfd = pasv_accept_data_conn(s, 10000);
        if (dfd < 0) {
            net_send_response(s->control_fd, RESP_CONN_INTERRUPTED, "Connection Interrupted", NULL);
            return -1;
        }
        if (lb->len > 0 && net_send_all(dfd, lb->data, lb->len) != (ssize_t)lb->len) {
            session_close_data(s);
            net_send_response(s->control_fd, RESP_TRANSFER_INTERRUPTED, "Transfer Interrupted", NULL);
            return -1;
        }
        session_close_data(s);
    }

    return net_send_response(s->control_fd, success_code, success_msg, lb->inline_buf);
}
