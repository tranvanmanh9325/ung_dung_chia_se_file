#ifndef FILESHARE_AUTHZ_H
#define FILESHARE_AUTHZ_H

#include <stdbool.h>

#include "../db/db_types.h"
#include "session.h"

typedef enum {
    AUTHZ_PUBLIC = 0,
    AUTHZ_AUTHENTICATED,
    AUTHZ_GROUP_MEMBER,
    AUTHZ_GROUP_OWNER
} authz_level_t;

bool authz_is_safe_name(const char *name);
bool authz_is_safe_path(const char *path);
int authz_require_authenticated(const Session *session, int *out_code, const char **out_msg);
int authz_check_group_permission(PGconn *conn,
                                 const Session *session,
                                 long group_id,
                                 authz_level_t required,
                                 bool is_file_op,
                                 int *out_code,
                                 const char **out_msg);

#endif /* FILESHARE_AUTHZ_H */
