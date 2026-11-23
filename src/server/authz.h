#ifndef FILESHARE_AUTHZ_H
#define FILESHARE_AUTHZ_H

#include <stdbool.h>

#include "db/db_types.h"
#include "session.h"

typedef enum {
    AUTHZ_PUBLIC = 0,
    AUTHZ_AUTHENTICATED,
    AUTHZ_GROUP_MEMBER,
    AUTHZ_GROUP_OWNER
} authz_level_t;

/**
 * Kiem tra ten file / thu muc an toan (khong chua '/', '\', '.', '..', ky tu dieu khien).
 */
bool authz_is_safe_name(const char *name);

/**
 * Kiem tra duong dan an toan, chong Path Traversal (chan '..', '\', ky tu dieu khien).
 */
bool authz_is_safe_path(const char *path);

/**
 * Kiem tra phien da dang nhap chua.
 * Neu chua: dat *out_code = 452, *out_msg = "Session Invalid", ghi log WARN va tra ve -1.
 */
int authz_require_authenticated(const Session *session, int *out_code, const char **out_msg);

/**
 * Kiem tra quyen truy cap nhom/file (thanh vien hoac truong nhom).
 * Tra ve 0 neu duoc phep; -1 va dien ma loi/thong diep + ghi log WARN/ERROR neu bi tu choi.
 */
int authz_check_group_permission(PGconn *conn,
                                 const Session *session,
                                 long group_id,
                                 authz_level_t required,
                                 bool is_file_op,
                                 int *out_code,
                                 const char **out_msg);

#endif /* FILESHARE_AUTHZ_H */
