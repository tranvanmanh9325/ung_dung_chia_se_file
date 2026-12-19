#include "client_handler.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../common/net_io.h"
#include "../db/repository/user_repo.h"
#include "../util/logger.h"
#include "../util/server_utils.h"

int handle_register(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc == 0) {
        return reply_and_log(s, LOG_WARN, "REGISTER", 0, 0, RESP_USERNAME_MISSING, "Username Missing", NULL);
    }
    if (cmd->argc == 1) {
        return reply_and_log(s, LOG_WARN, "REGISTER", 0, 0, RESP_PASSWORD_MISSING, "Password Missing", NULL);
    }
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    const char *username = cmd->argv[0];
    const char *password = cmd->argv[1];
    if (!proto_is_valid_username(username)) {
        return reply_and_log(s, LOG_WARN, "REGISTER", 0, 0, RESP_INVALID_USERNAME, "Invalid Username", NULL);
    }
    if (!proto_is_valid_password(password)) {
        return reply_and_log(s, LOG_WARN, "REGISTER", 0, 0, RESP_INVALID_PASSWORD, "Invalid Password", NULL);
    }

    bool exists = false;
    if (check_username_exist(ctx->db, username, &exists) != 0) {
        return reply_and_log(s, LOG_ERROR, "REGISTER", 0, 0, RESP_SERVER_ERROR, "Server Error", NULL);
    }
    if (exists) {
        return reply_and_log(s, LOG_WARN, "REGISTER", 0, 0, RESP_USER_EXISTED, "User Existed", NULL);
    }

    User created;
    if (register_account(ctx->db, username, password, &created) != 0) {
        return reply_and_log(s, LOG_ERROR, "REGISTER", 0, 0, RESP_SERVER_ERROR, "Server Error", NULL);
    }

    net_send_response(s->control_fd, RESP_REGISTER_OK, "Register Successful", NULL);
    logger_log(LOG_INFO, s->client_addr, created.id, "REGISTER", 0, created.id,
               RESP_REGISTER_OK, "Account registered");
    return 0;
}

int handle_login(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (s->authenticated) {
        return reply_and_log(s, LOG_WARN, "LOGIN", 0, 0, RESP_ALREADY_AUTH, "Already Authenticated", NULL);
    }
    if (cmd->argc == 0) {
        return reply_and_log(s, LOG_WARN, "LOGIN", 0, 0, RESP_USERNAME_MISSING, "Username Missing", NULL);
    }
    if (cmd->argc == 1) {
        return reply_and_log(s, LOG_WARN, "LOGIN", 0, 0, RESP_PASSWORD_MISSING, "Password Missing", NULL);
    }
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    bool ok = false;
    User user;
    if (check_credentials(ctx->db, cmd->argv[0], cmd->argv[1], &ok, &user) != 0) {
        return reply_and_log(s, LOG_ERROR, "LOGIN", 0, 0, RESP_SERVER_ERROR, "Server Error", NULL);
    }
    if (!ok) {
        return reply_and_log(s, LOG_WARN, "LOGIN", 0, 0, RESP_AUTH_FAILED, "Authentication Failed", NULL);
    }
    if (session_authenticate(ctx->sessions, s, user.id, user.name) != 0) {
        return reply_and_log(s, LOG_WARN, "LOGIN", 0, user.id, RESP_ALREADY_AUTH, "Already Authenticated", NULL);
    }

    return reply_and_log(s, LOG_INFO, "LOGIN", 0, user.id, RESP_LOGIN_OK, "Login Successful", NULL);
}

int handle_logout(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    long uid = s->user_id;
    session_logout(ctx->sessions, s);
    net_send_response(s->control_fd, RESP_LOGOUT_OK, "Logout Successful", NULL);
    logger_log(LOG_INFO, s->client_addr, uid, "LOGOUT", 0, uid, RESP_LOGOUT_OK, "Logout successful");
    return 0;
}

int handle_whoami(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    User user;
    bool found = false;
    if (get_user_by_id(ctx->db, s->user_id, &user, &found) != 0) {
        return reply_and_log(s, LOG_ERROR, "WHOAMI", 0, s->user_id, RESP_SERVER_ERROR, "Server Error", NULL);
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_SESSION_INVALID, "Session Invalid", NULL);
        return 0;
    }

    char data[2048];
    snprintf(data, sizeof(data),
             "id=%ld name=%s group=%ld entry=%ld dir=%.1024s last_login=%s",
             user.id, user.name, s->current_group_id, s->current_entry_id,
             s->current_directory, user.last_login_at[0] != '\0' ? user.last_login_at : "never");
    return reply_and_log(s, LOG_INFO, "WHOAMI", s->current_group_id, s->user_id,
                         RESP_PROFILE_OK, "Profile Retrieved", data);
}

int handle_change_password(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc < 2) {
        net_send_response(s->control_fd, RESP_PASSWORD_MISSING, "Password Missing", NULL);
        return 0;
    }
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }
    if (!proto_is_valid_password(cmd->argv[1])) {
        return reply_and_log(s, LOG_WARN, "CHANGE_PASSWORD", 0, s->user_id,
                             RESP_INVALID_PASSWORD, "Invalid Password", NULL);
    }

    bool old_matched = false;
    if (update_user_password(ctx->db, s->user_id, cmd->argv[0], cmd->argv[1], &old_matched) != 0) {
        return reply_and_log(s, LOG_ERROR, "CHANGE_PASSWORD", 0, s->user_id,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }
    if (!old_matched) {
        return reply_and_log(s, LOG_WARN, "CHANGE_PASSWORD", 0, s->user_id,
                             RESP_AUTH_FAILED, "Authentication Failed", NULL);
    }

    return reply_and_log(s, LOG_INFO, "CHANGE_PASSWORD", 0, s->user_id,
                         RESP_PASSWORD_CHANGED, "Password Changed", NULL);
}

int handle_quit(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    (void)ctx;
    (void)cmd;
    long uid = s->user_id;
    net_send_response(s->control_fd, RESP_DISCONNECTED, "User Disconnected", NULL);
    logger_log(LOG_INFO, s->client_addr, uid, "QUIT", s->current_group_id, uid,
               RESP_DISCONNECTED, "Client requested disconnect");
    return 1; /* Tra ve 1 de server dong Control Connection va xoa Session */
}

/* Mo cong nghe tam thoi (port = p1 * 256 + p2) de chuan bi cho Data Connection */
int handle_pasv(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    (void)ctx;
    if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    session_close_data(s);

    int pfd = socket(AF_INET, SOCK_STREAM, 0);
    if (pfd < 0) {
        return reply_and_log(s, LOG_ERROR, "PASV", 0, 0, RESP_SERVER_ERROR, "Server Error", NULL);
    }

    int opt = 1;
    setsockopt(pfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    /* Bind voi sin_port = 0 de he dieu hanh tu chon 1 cong trong bat ky */
    struct sockaddr_in paddr;
    memset(&paddr, 0, sizeof(paddr));
    paddr.sin_family = AF_INET;
    paddr.sin_addr.s_addr = htonl(INADDR_ANY);
    paddr.sin_port = 0;

    socklen_t plen = sizeof(paddr);
    if (bind(pfd, (struct sockaddr *)&paddr, sizeof(paddr)) < 0 ||
        listen(pfd, 1) < 0 ||
        getsockname(pfd, (struct sockaddr *)&paddr, &plen) < 0) {
        close(pfd);
        return reply_and_log(s, LOG_ERROR, "PASV", 0, 0, RESP_SERVER_ERROR, "Server Error", NULL);
    }

    uint16_t port = ntohs(paddr.sin_port);
    struct sockaddr_in caddr;
    socklen_t clen = sizeof(caddr);
    uint32_t ip = (getsockname(s->control_fd, (struct sockaddr *)&caddr, &clen) == 0)
                      ? ntohl(caddr.sin_addr.s_addr)
                      : 0;
    if (ip == 0) {
        ip = (127U << 24) | 1U;
    }

    s->pasv_listen_fd = pfd;

    char msg[128];
    snprintf(msg, sizeof(msg),
             "Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
             (ip >> 24) & 0xFFU, (ip >> 16) & 0xFFU, (ip >> 8) & 0xFFU, ip & 0xFFU,
             port / 256U, port % 256U);
    return reply_and_log(s, LOG_INFO, "PASV", s->current_group_id, (long)port,
                         RESP_PASV_OK, msg, NULL);
}
