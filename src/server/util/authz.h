#ifndef AUTHZ_H
#define AUTHZ_H

#include <libpq-fe.h>
#include <pthread.h>
#include "server_utils.h"

/*
 * Bốn mức quyền truy cập của server:
 * - ACCESS_PUBLIC       : ai cũng gọi được (chưa cần đăng nhập).
 * - ACCESS_AUTH_ONLY    : bắt buộc đã đăng nhập.
 * - ACCESS_GROUP_MEMBER : bắt buộc là thành viên của nhóm.
 * - ACCESS_GROUP_OWNER  : bắt buộc là trưởng nhóm.
 */
typedef enum {
    ACCESS_PUBLIC = 0,
    ACCESS_AUTH_ONLY,
    ACCESS_GROUP_MEMBER,
    ACCESS_GROUP_OWNER
} AccessLevel;

/* Trả về mức quyền yêu cầu tương ứng với tên lệnh. */
AccessLevel authz_get_command_level(const char* command);

/* Kiểm tra phiên hợp lệ, chưa hết hạn và đã đăng nhập.
 * Thành công trả 0 và gán *out_user_id (nếu != NULL).
 * Thất bại tự gửi mã lỗi (452/450/515), ghi log và trả -1. */
int authz_require_authenticated(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex,
    const char* action,
    long* out_user_id
);

/* Kiểm tra nhóm tồn tại và user_id là thành viên nhóm.
 * Thất bại tự gửi mã lỗi (551/515/500), ghi log và trả -1. */
int authz_require_group_member(
    int client_fd,
    PGconn* conn,
    long user_id,
    const char* client_ip,
    long group_id,
    const char* action
);

/* Kiểm tra nhóm tồn tại và user_id là trưởng nhóm.
 * Thất bại tự gửi mã lỗi (551/516/500), ghi log và trả -1. */
int authz_require_group_owner(
    int client_fd,
    PGconn* conn,
    long user_id,
    const char* client_ip,
    long group_id,
    const char* action
);

/* Cổng kiểm tra quyền tập trung trước khi gọi handler.
 * group_id dùng cho lệnh mức ACCESS_GROUP_MEMBER / ACCESS_GROUP_OWNER. */
int authz_check_command(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex,
    PGconn* conn,
    const char* command,
    long group_id,
    long* out_user_id
);

#endif /* AUTHZ_H */
