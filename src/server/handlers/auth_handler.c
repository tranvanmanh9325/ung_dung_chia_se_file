#include "auth_handler.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../common/net_io.h"
#include "../db/repository/user_repo.h"
#include "../logger.h"

int handle_register(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc == 0) {
        net_send_response(s->control_fd, RESP_USERNAME_MISSING, "Username Missing", NULL);
        logger_log(LOG_WARN, s->client_addr, s->user_id, "REGISTER", 0, 0,
                   RESP_USERNAME_MISSING, "Username missing");
        return 0;
    }
    if (cmd->argc == 1) {
        net_send_response(s->control_fd, RESP_PASSWORD_MISSING, "Password Missing", NULL);
        logger_log(LOG_WARN, s->client_addr, s->user_id, "REGISTER", 0, 0,
                   RESP_PASSWORD_MISSING, "Password missing");
        return 0;
    }
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    const char *username = cmd->argv[0];
    const char *password = cmd->argv[1];

    if (!proto_is_valid_username(username)) {
        net_send_response(s->control_fd, RESP_INVALID_USERNAME, "Invalid Username", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "REGISTER", 0, 0,
                   RESP_INVALID_USERNAME, "Invalid username format");
        return 0;
    }
    if (!proto_is_valid_password(password)) {
        net_send_response(s->control_fd, RESP_INVALID_PASSWORD, "Invalid Password", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "REGISTER", 0, 0,
                   RESP_INVALID_PASSWORD, "Invalid password format");
        return 0;
    }

    bool exists = false;
    if (check_username_exist(ctx->db, username, &exists) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, 0, "REGISTER", 0, 0,
                   RESP_SERVER_ERROR, "Database error checking username");
        return 0;
    }
    if (exists) {
        net_send_response(s->control_fd, RESP_USER_EXISTED, "User Existed", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "REGISTER", 0, 0,
                   RESP_USER_EXISTED, "Username already exists");
        return 0;
    }

    User created;
    if (register_account(ctx->db, username, password, &created) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, 0, "REGISTER", 0, 0,
                   RESP_SERVER_ERROR, "Database error registering user");
        return 0;
    }

    net_send_response(s->control_fd, RESP_REGISTER_OK, "Register Successful", NULL);
    logger_log(LOG_INFO, s->client_addr, created.id, "REGISTER", 0, created.id,
               RESP_REGISTER_OK, "Account registered");
    return 0;
}

int handle_login(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (s->authenticated) {
        net_send_response(s->control_fd, RESP_ALREADY_AUTH, "Already Authenticated", NULL);
        logger_log(LOG_WARN, s->client_addr, s->user_id, "LOGIN", 0, 0,
                   RESP_ALREADY_AUTH, "Session already authenticated");
        return 0;
    }

    if (cmd->argc == 0) {
        net_send_response(s->control_fd, RESP_USERNAME_MISSING, "Username Missing", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "LOGIN", 0, 0,
                   RESP_USERNAME_MISSING, "Username missing");
        return 0;
    }
    if (cmd->argc == 1) {
        net_send_response(s->control_fd, RESP_PASSWORD_MISSING, "Password Missing", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "LOGIN", 0, 0,
                   RESP_PASSWORD_MISSING, "Password missing");
        return 0;
    }
    if (cmd->argc != 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    const char *username = cmd->argv[0];
    const char *password = cmd->argv[1];

    bool ok = false;
    User user;
    if (check_credentials(ctx->db, username, password, &ok, &user) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, 0, "LOGIN", 0, 0,
                   RESP_SERVER_ERROR, "Database error verifying credentials");
        return 0;
    }

    if (!ok) {
        net_send_response(s->control_fd, RESP_AUTH_FAILED, "Authentication Failed", NULL);
        logger_log(LOG_WARN, s->client_addr, 0, "LOGIN", 0, 0,
                   RESP_AUTH_FAILED, "Invalid username or password");
        return 0;
    }

    if (session_authenticate(ctx->sessions, s, user.id, user.name) != 0) {
        net_send_response(s->control_fd, RESP_ALREADY_AUTH, "Already Authenticated", NULL);
        logger_log(LOG_WARN, s->client_addr, user.id, "LOGIN", 0, user.id,
                   RESP_ALREADY_AUTH, "Account already logged in on another session");
        return 0;
    }

    net_send_response(s->control_fd, RESP_LOGIN_OK, "Login Successful", NULL);
    logger_log(LOG_INFO, s->client_addr, user.id, "LOGIN", 0, user.id,
               RESP_LOGIN_OK, "Login successful");
    return 0;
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
    logger_log(LOG_INFO, s->client_addr, uid, "LOGOUT", 0, uid,
               RESP_LOGOUT_OK, "Logout successful");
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
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, s->user_id, "WHOAMI", 0, s->user_id,
                   RESP_SERVER_ERROR, "Database error fetching profile");
        return 0;
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_SESSION_INVALID, "Session Invalid", NULL);
        return 0;
    }

    char data[2048];
    snprintf(data, sizeof(data),
             "id=%ld name=%s group=%ld dir=%.1024s last_login=%s",
             user.id,
             user.name,
             s->current_group_id,
             s->current_directory,
             user.last_login_at[0] != '\0' ? user.last_login_at : "never");

    net_send_response(s->control_fd, RESP_PROFILE_OK, "Profile Retrieved", data);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "WHOAMI", s->current_group_id,
               s->user_id, RESP_PROFILE_OK, "Profile retrieved");
    return 0;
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

    const char *old_pw = cmd->argv[0];
    const char *new_pw = cmd->argv[1];

    if (!proto_is_valid_password(new_pw)) {
        net_send_response(s->control_fd, RESP_INVALID_PASSWORD, "Invalid Password", NULL);
        logger_log(LOG_WARN, s->client_addr, s->user_id, "CHANGE_PASSWORD", 0, s->user_id,
                   RESP_INVALID_PASSWORD, "New password invalid");
        return 0;
    }

    bool old_matched = false;
    if (update_user_password(ctx->db, s->user_id, old_pw, new_pw, &old_matched) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, s->user_id, "CHANGE_PASSWORD", 0, s->user_id,
                   RESP_SERVER_ERROR, "Database error updating password");
        return 0;
    }

    if (!old_matched) {
        net_send_response(s->control_fd, RESP_AUTH_FAILED, "Authentication Failed", NULL);
        logger_log(LOG_WARN, s->client_addr, s->user_id, "CHANGE_PASSWORD", 0, s->user_id,
                   RESP_AUTH_FAILED, "Old password incorrect");
        return 0;
    }

    net_send_response(s->control_fd, RESP_PASSWORD_CHANGED, "Password Changed", NULL);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "CHANGE_PASSWORD", 0, s->user_id,
               RESP_PASSWORD_CHANGED, "Password updated successfully");
    return 0;
}

int handle_quit(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    (void)ctx;
    (void)cmd;

    long uid = s->user_id;
    net_send_response(s->control_fd, RESP_DISCONNECTED, "User Disconnected", NULL);
    logger_log(LOG_INFO, s->client_addr, uid, "QUIT", s->current_group_id, uid,
               RESP_DISCONNECTED, "Client requested disconnect");
    return 1;
}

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
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, s->user_id, "PASV", 0, 0,
                   RESP_SERVER_ERROR, "Failed to create passive socket");
        return 0;
    }

    int opt = 1;
    setsockopt(pfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    struct sockaddr_in paddr;
    memset(&paddr, 0, sizeof(paddr));
    paddr.sin_family = AF_INET;
    paddr.sin_addr.s_addr = htonl(INADDR_ANY);
    paddr.sin_port = 0;

    if (bind(pfd, (struct sockaddr *)&paddr, sizeof(paddr)) < 0 || listen(pfd, 1) < 0) {
        close(pfd);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        logger_log(LOG_ERROR, s->client_addr, s->user_id, "PASV", 0, 0,
                   RESP_SERVER_ERROR, "Failed to bind or listen passive socket");
        return 0;
    }

    socklen_t plen = sizeof(paddr);
    if (getsockname(pfd, (struct sockaddr *)&paddr, &plen) < 0) {
        close(pfd);
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    uint16_t port = ntohs(paddr.sin_port);

    struct sockaddr_in caddr;
    socklen_t clen = sizeof(caddr);
    uint32_t ip = 0;
    if (getsockname(s->control_fd, (struct sockaddr *)&caddr, &clen) == 0) {
        ip = ntohl(caddr.sin_addr.s_addr);
    }
    if (ip == 0) {
        ip = (127U << 24) | 1U;
    }

    unsigned int h1 = (ip >> 24) & 0xFFU;
    unsigned int h2 = (ip >> 16) & 0xFFU;
    unsigned int h3 = (ip >> 8) & 0xFFU;
    unsigned int h4 = ip & 0xFFU;
    unsigned int p1 = port / 256U;
    unsigned int p2 = port % 256U;

    s->pasv_listen_fd = pfd;

    char msg[128];
    snprintf(msg, sizeof(msg),
             "Entering Passive Mode (%u,%u,%u,%u,%u,%u)",
             h1, h2, h3, h4, p1, p2);
    net_send_response(s->control_fd, RESP_PASV_OK, msg, NULL);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "PASV", s->current_group_id,
               (long)port, RESP_PASV_OK, "Passive listening socket opened");
    return 0;
}
