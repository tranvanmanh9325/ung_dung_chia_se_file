#include "router.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/net_io.h"
#include "../../common/protocol.h"
#include "../handlers/client_handler.h"
#include "authz.h"
#include "logger.h"

typedef int (*route_handler_fn)(ServerContext *ctx, Session *s, const proto_command_t *cmd);

typedef struct {
    const char *name;
    authz_level_t required_authz;
    bool is_file_op;
    bool has_group_arg0;
    route_handler_fn handler;
} route_entry_t;

static long parse_positive_id(const char *arg)
{
    if (arg == NULL || arg[0] == '\0') {
        return -1;
    }
    for (size_t i = 0; arg[i] != '\0'; ++i) {
        if (!isdigit((unsigned char)arg[i])) {
            return -1;
        }
    }
    errno = 0;
    long v = strtol(arg, NULL, 10);
    if (errno == ERANGE || v <= 0) {
        return -1;
    }
    return v;
}

static const route_entry_t ROUTE_TABLE[] = {
    /* Public */
    { "REGISTER",        AUTHZ_PUBLIC,        false, false, handle_register },
    { "LOGIN",           AUTHZ_PUBLIC,        false, false, handle_login },
    { "QUIT",            AUTHZ_PUBLIC,        false, false, handle_quit },

    /* Authenticated */
    { "LOGOUT",          AUTHZ_AUTHENTICATED, false, false, handle_logout },
    { "WHOAMI",          AUTHZ_AUTHENTICATED, false, false, handle_whoami },
    { "PROFILE",         AUTHZ_AUTHENTICATED, false, false, handle_whoami },
    { "CHANGE_PASSWORD", AUTHZ_AUTHENTICATED, false, false, handle_change_password },
    { "PASV",            AUTHZ_AUTHENTICATED, false, false, handle_pasv },

    /* Group Management */
    { "GROUP_CREATE",    AUTHZ_AUTHENTICATED, false, false, handle_group_create },
    { "GROUP_LIST",      AUTHZ_AUTHENTICATED, false, false, handle_group_list },
    { "GROUP_JOIN",      AUTHZ_AUTHENTICATED, false, false, handle_group_join },
    { "GROUP_SELECT",    AUTHZ_AUTHENTICATED, false, false, handle_group_select },
    { "INVITE_LIST",     AUTHZ_AUTHENTICATED, false, false, handle_invite_list },
    { "INVITE_PROCESS",  AUTHZ_AUTHENTICATED, false, false, handle_invite_process },

    { "GROUP_INFO",      AUTHZ_GROUP_MEMBER,  false, true,  handle_group_info },
    { "MEMBER_LIST",     AUTHZ_GROUP_MEMBER,  false, true,  handle_member_list },
    { "GROUP_LEAVE",     AUTHZ_GROUP_MEMBER,  false, true,  handle_group_leave },

    { "REQUEST_LIST",    AUTHZ_GROUP_OWNER,   false, true,  handle_request_list },
    { "REQUEST_PROCESS", AUTHZ_GROUP_OWNER,   false, true,  handle_request_process },
    { "INVITE",          AUTHZ_GROUP_OWNER,   false, true,  handle_invite },
    { "GROUP_REMOVE",    AUTHZ_GROUP_OWNER,   false, true,  handle_group_remove },

    /* Directory & File Navigation / Transfer (uses s->current_group_id) */
    { "PWD",             AUTHZ_GROUP_MEMBER,  false, false, handle_pwd },
    { "CWD",             AUTHZ_GROUP_MEMBER,  false, false, handle_cwd },
    { "LIST",            AUTHZ_GROUP_MEMBER,  false, false, handle_list },
    { "MKDIR",           AUTHZ_GROUP_MEMBER,  false, false, handle_mkdir },
    { "UPLOAD",          AUTHZ_GROUP_MEMBER,  false, false, handle_upload },
    { "DOWNLOAD",        AUTHZ_GROUP_MEMBER,  false, false, handle_download },

    /* Owner-only Directory & File Mutations */
    { "RENAME_DIR",      AUTHZ_GROUP_OWNER,   true,  false, handle_rename_dir },
    { "RMDIR",           AUTHZ_GROUP_OWNER,   true,  false, handle_rmdir },
    { "COPY_DIR",        AUTHZ_GROUP_OWNER,   true,  false, handle_copy_dir },
    { "MOVE_DIR",        AUTHZ_GROUP_OWNER,   true,  false, handle_move_dir },
    { "RENAME",          AUTHZ_GROUP_OWNER,   true,  false, handle_rename_file },
    { "DELETE",          AUTHZ_GROUP_OWNER,   true,  false, handle_delete_file },
    { "COPY",            AUTHZ_GROUP_OWNER,   true,  false, handle_copy_file },
    { "MOVE",            AUTHZ_GROUP_OWNER,   true,  false, handle_move_file }
};

/* Quy trinh 3 buoc: (1) Parse dong lenh -> (2) Kiem tra quyen RBAC -> (3) Goi handler */
int router_dispatch(ServerContext *ctx, Session *s, const char *raw_line)
{
    if (ctx == NULL || s == NULL || raw_line == NULL) {
        return 0;
    }

    proto_command_t cmd;
    if (proto_parse_line(raw_line, &cmd) != 0) {
        net_send_response(s->control_fd, RESP_BAD_COMMAND, "Bad Command", NULL);
        logger_log(LOG_DEBUG, s->client_addr, s->user_id, "PARSE", 0, 0,
                   RESP_BAD_COMMAND, "Empty or malformed command line");
        return 0;
    }

    const route_entry_t *route = NULL;
    size_t nroutes = sizeof(ROUTE_TABLE) / sizeof(ROUTE_TABLE[0]);
    for (size_t i = 0; i < nroutes; ++i) {
        if (strcmp(ROUTE_TABLE[i].name, cmd.cmd) == 0) {
            route = &ROUTE_TABLE[i];
            break;
        }
    }

    if (route == NULL) {
        net_send_response(s->control_fd, RESP_BAD_COMMAND, "Bad Command", cmd.cmd);
        logger_log(LOG_WARN, s->client_addr, s->user_id, cmd.cmd, 0, 0,
                   RESP_BAD_COMMAND, "Unknown command");
        return 0;
    }

    /* Buoc 2: Kiem tra dang nhap va quyen thanh vien / truong nhom */
    int err_code = 0;
    const char *err_msg = NULL;

    if (route->required_authz != AUTHZ_PUBLIC) {
        if (authz_require_authenticated(s, &err_code, &err_msg) != 0) {
            net_send_response(s->control_fd, err_code, err_msg, NULL);
            return 0;
        }
    }

    if (route->required_authz == AUTHZ_GROUP_MEMBER ||
        route->required_authz == AUTHZ_GROUP_OWNER) {
        long target_group_id = s->current_group_id;
        if (route->has_group_arg0) {
            if (cmd.argc >= 1) {
                target_group_id = parse_positive_id(cmd.argv[0]);
                if (target_group_id <= 0) {
                    net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
                    return 0;
                }
            } else if (target_group_id <= 0) {
                net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
                return 0;
            }
        } else if (target_group_id <= 0) {
            net_send_response(s->control_fd, RESP_GROUP_ACCESS_DENIED,
                              "Group Access Denied", "No group selected");
            logger_log(LOG_WARN, s->client_addr, s->user_id, cmd.cmd, 0, 0,
                       RESP_GROUP_ACCESS_DENIED, "No active group selected");
            return 0;
        }

        if (authz_check_group_permission(ctx->db, s, target_group_id,
                                         route->required_authz,
                                         route->is_file_op,
                                         &err_code, &err_msg) != 0) {
            net_send_response(s->control_fd, err_code, err_msg, NULL);
            return 0;
        }
    }

    /* Buoc 3: Goi handler thuc thi nghiep vu */
    return route->handler(ctx, s, &cmd);
}
