#include "router.h"

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "../common/net_io.h"
#include "../common/protocol.h"
#include "authz.h"
#include "handlers/auth_handler.h"
#include "logger.h"

typedef int (*route_handler_fn)(ServerContext *ctx, Session *s, const proto_command_t *cmd);

typedef struct {
    const char *name;
    authz_level_t required_authz;
    bool is_file_op;
    bool has_group_arg0;
    route_handler_fn handler;
} route_entry_t;

static int handle_not_implemented_stub(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    (void)ctx;
    net_send_response(s->control_fd, RESP_NOT_IMPLEMENTED, "Not Implemented", cmd->cmd);
    logger_log(LOG_INFO, s->client_addr, s->user_id, cmd->cmd,
               s->current_group_id, 0, RESP_NOT_IMPLEMENTED,
               "Handler reserved for group/file module");
    return 0;
}

static long parse_positive_id(const char *str)
{
    if (str == NULL || str[0] == '\0') {
        return 0;
    }
    char *endptr = NULL;
    errno = 0;
    long val = strtol(str, &endptr, 10);
    if (errno != 0 || endptr == str || *endptr != '\0' || val <= 0) {
        return 0;
    }
    return val;
}

static const route_entry_t ROUTE_TABLE[] = {
    /* Nguoi 1: Auth, Account, Session, Passive Mode */
    { "REGISTER",        AUTHZ_PUBLIC,        false, false, handle_register },
    { "LOGIN",           AUTHZ_PUBLIC,        false, false, handle_login },
    { "QUIT",            AUTHZ_PUBLIC,        false, false, handle_quit },
    { "LOGOUT",          AUTHZ_AUTHENTICATED, false, false, handle_logout },
    { "WHOAMI",          AUTHZ_AUTHENTICATED, false, false, handle_whoami },
    { "PROFILE",         AUTHZ_AUTHENTICATED, false, false, handle_whoami },
    { "CHANGE_PASSWORD", AUTHZ_AUTHENTICATED, false, false, handle_change_password },
    { "PASV",            AUTHZ_AUTHENTICATED, false, false, handle_pasv },

    /* TODO(Nguoi 2): Thay handle_not_implemented_stub bang group_handler_* */
    { "GROUP_CREATE",    AUTHZ_AUTHENTICATED, false, false, handle_not_implemented_stub },
    { "GROUP_LIST",      AUTHZ_AUTHENTICATED, false, false, handle_not_implemented_stub },
    { "GROUP_JOIN",      AUTHZ_AUTHENTICATED, false, false, handle_not_implemented_stub },
    { "INVITE_LIST",     AUTHZ_AUTHENTICATED, false, false, handle_not_implemented_stub },
    { "INVITE_PROCESS",  AUTHZ_AUTHENTICATED, false, false, handle_not_implemented_stub },
    { "GROUP_INFO",      AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "MEMBER_LIST",     AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "GROUP_LEAVE",     AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "REQUEST_LIST",    AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },
    { "REQUEST_PROCESS", AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },
    { "INVITE",          AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },

    /* TODO(Nguoi 3): Thay handle_not_implemented_stub bang entry_handler_* / group_remove */
    { "GROUP_REMOVE",    AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },
    { "PWD",             AUTHZ_GROUP_MEMBER,  false, false, handle_not_implemented_stub },
    { "CWD",             AUTHZ_GROUP_MEMBER,  false, false, handle_not_implemented_stub },
    { "LIST",            AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "MKDIR",           AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "UPLOAD",          AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "DOWNLOAD",        AUTHZ_GROUP_MEMBER,  false, true,  handle_not_implemented_stub },
    { "RENAME_DIR",      AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },
    { "RMDIR",           AUTHZ_GROUP_OWNER,   false, true,  handle_not_implemented_stub },
    { "RENAME",          AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub },
    { "DELETE",          AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub },
    { "COPY",            AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub },
    { "MOVE",            AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub },
    { "COPY_DIR",        AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub },
    { "MOVE_DIR",        AUTHZ_GROUP_OWNER,   true,  true,  handle_not_implemented_stub }
};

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
        if (target_group_id <= 0 && route->has_group_arg0 && cmd.argc >= 1) {
            target_group_id = parse_positive_id(cmd.argv[0]);
        }

        if (authz_check_group_permission(ctx->db, s, target_group_id,
                                         route->required_authz,
                                         route->is_file_op,
                                         &err_code, &err_msg) != 0) {
            net_send_response(s->control_fd, err_code, err_msg, NULL);
            return 0;
        }
    }

    return route->handler(ctx, s, &cmd);
}
