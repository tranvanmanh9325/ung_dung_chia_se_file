#include "authz.h"

#include <string.h>

#include "../../common/protocol.h"
#include "../db/repository/group_repo.h"
#include "logger.h"

bool authz_is_safe_name(const char *name)
{
    if (name == NULL || name[0] == '\0') {
        return false;
    }
    size_t len = strlen(name);
    if (len >= 255) {
        return false;
    }
    if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (c == '/' || c == '\\' || c < 0x20 || c == 0x7F) {
            return false;
        }
    }
    return true;
}

bool authz_is_safe_path(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        return false;
    }
    size_t len = strlen(path);
    if (len >= PATH_MAX) {
        return false;
    }

    const char *seg_start = path;
    for (size_t i = 0; i <= len; ++i) {
        unsigned char c = (unsigned char)path[i];
        if (c == '\\' || (c != '\0' && (c < 0x20 || c == 0x7F))) {
            return false;
        }
        if (c == '/' || c == '\0') {
            size_t seg_len = (size_t)(&path[i] - seg_start);
            if (seg_len == 2 && seg_start[0] == '.' && seg_start[1] == '.') {
                return false;
            }
            seg_start = &path[i] + 1;
        }
    }
    return true;
}

int authz_require_authenticated(const Session *session, int *out_code, const char **out_msg)
{
    if (session != NULL && session->authenticated && session->user_id > 0) {
        return 0;
    }

    if (out_code != NULL) {
        *out_code = RESP_SESSION_INVALID;
    }
    if (out_msg != NULL) {
        *out_msg = "Session Invalid";
    }
    logger_log(LOG_WARN,
               session != NULL ? session->client_addr : NULL,
               0,
               "AUTHZ",
               0,
               0,
               RESP_SESSION_INVALID,
               "Unauthenticated access blocked");
    return -1;
}

int authz_check_group_permission(PGconn *conn,
                                 const Session *session,
                                 long group_id,
                                 authz_level_t required,
                                 bool is_file_op,
                                 int *out_code,
                                 const char **out_msg)
{
    if (authz_require_authenticated(session, out_code, out_msg) != 0) {
        return -1;
    }

    if (required == AUTHZ_PUBLIC || required == AUTHZ_AUTHENTICATED) {
        return 0;
    }

    if (group_id <= 0) {
        if (out_code != NULL) {
            *out_code = RESP_GROUP_NOT_FOUND;
        }
        if (out_msg != NULL) {
            *out_msg = "Group Not Found";
        }
        logger_log(LOG_WARN, session->client_addr, session->user_id,
                   "AUTHZ", group_id, 0, RESP_GROUP_NOT_FOUND, "Invalid group id");
        return -1;
    }

    bool exists = false;
    if (check_group_exists(conn, group_id, &exists) != 0) {
        if (out_code != NULL) {
            *out_code = RESP_SERVER_ERROR;
        }
        if (out_msg != NULL) {
            *out_msg = "Server Error";
        }
        logger_log(LOG_ERROR, session->client_addr, session->user_id,
                   "AUTHZ", group_id, 0, RESP_SERVER_ERROR, "Database error checking group");
        return -1;
    }

    if (!exists) {
        if (out_code != NULL) {
            *out_code = RESP_GROUP_NOT_FOUND;
        }
        if (out_msg != NULL) {
            *out_msg = "Group Not Found";
        }
        logger_log(LOG_WARN, session->client_addr, session->user_id,
                   "AUTHZ", group_id, 0, RESP_GROUP_NOT_FOUND, "Group not found");
        return -1;
    }

    if (required == AUTHZ_GROUP_MEMBER) {
        bool is_member = false;
        if (check_group_member(conn, group_id, session->user_id, &is_member) != 0) {
            if (out_code != NULL) {
                *out_code = RESP_SERVER_ERROR;
            }
            if (out_msg != NULL) {
                *out_msg = "Server Error";
            }
            return -1;
        }
        if (!is_member) {
            int code = is_file_op ? RESP_FILE_ACCESS_DENIED : RESP_GROUP_ACCESS_DENIED;
            const char *msg = is_file_op ? "File Access Denied" : "Group Access Denied";
            if (out_code != NULL) {
                *out_code = code;
            }
            if (out_msg != NULL) {
                *out_msg = msg;
            }
            logger_log(LOG_WARN, session->client_addr, session->user_id,
                       "AUTHZ", group_id, 0, code, "User is not a group member");
            return -1;
        }
    } else if (required == AUTHZ_GROUP_OWNER) {
        bool is_owner = false;
        if (check_group_owner(conn, group_id, session->user_id, &is_owner) != 0) {
            if (out_code != NULL) {
                *out_code = RESP_SERVER_ERROR;
            }
            if (out_msg != NULL) {
                *out_msg = "Server Error";
            }
            return -1;
        }
        if (!is_owner) {
            int code = is_file_op ? RESP_FILE_NOT_GROUP_OWNER : RESP_NOT_GROUP_OWNER;
            if (out_code != NULL) {
                *out_code = code;
            }
            if (out_msg != NULL) {
                *out_msg = "Not Group Owner";
            }
            logger_log(LOG_WARN, session->client_addr, session->user_id,
                       "AUTHZ", group_id, 0, code, "User is not group owner");
            return -1;
        }
    }

    return 0;
}
