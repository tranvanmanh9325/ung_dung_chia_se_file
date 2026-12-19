#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "../db/db_types.h"
#include "logger.h"
#include "session.h"

/* Bo dem dung chung de tao danh sach tra qua PASV hoac inline */
typedef struct {
    char *data;
    size_t len;
    size_t cap;
    char inline_buf[2048];
    size_t inline_len;
    bool collect_inline;
} ListBuilder;

void list_builder_init(ListBuilder *lb, int count, bool collect_inline);
int list_builder_add(ListBuilder *lb, const char *pasv_line, const char *inline_item);
void list_builder_free(ListBuilder *lb);

/* Cac ham tien ich chung cho handler */
int parse_id_arg(const char *arg, bool allow_zero, long *out_id);
int reply_and_log(Session *s, log_level_t level, const char *action,
                  long gid, long tid, int code, const char *msg, const char *data);
int resolve_parent_logical_path(PGconn *conn, long group_id, long parent_id,
                                char *out, size_t out_size,
                                int *err_code, const char **err_msg);

/* Thao tac he thong tep tren dia */
int fs_mkdir_p(const char *path);
int fs_resolve_disk_path(const char *storage_root, const char *logical_path, char *out, size_t out_size);
int fs_build_group_root_disk_path(const char *storage_root, long group_id, char *out, size_t out_size);
int fs_build_child_logical_path(const char *parent_logical_path, const char *name, char *out, size_t out_size);
void fs_logical_to_display_dir(long group_id, const char *logical_path, char *out, size_t out_size);
int fs_remove_recursive(const char *path);
int fs_copy_file_chunked(const char *src_path, const char *dst_path);
int fs_copy_dir_recursive(const char *src_path, const char *dst_path);
int fs_get_file_size(const char *path, int64_t *out_size);

/* Truyen du lieu qua PASV Data Connection */
int pasv_accept_data_conn(Session *s, int timeout_ms);
int send_list_over_data_or_inline(Session *s, int success_code, const char *success_msg,
                                  const ListBuilder *lb);

#endif /* SERVER_UTILS_H */
