#include "client_handler.h"

#include <stdio.h>
#include <string.h>

#include "../../common/constants.h"
#include "../../common/response_codes.h"
#include "../db/repository/user_repo.h"
#include "../util/activity_log.h"
#include "../util/server_utils.h"

static bool invalid_arg(const char *arg, size_t max)
{
    return arg == NULL || arg[0] == '\0' || strnlen(arg, max + 1) > max;
}

static void reply(int fd, const char *action, int code, const char *message, long user_id)
{
    char buf[64];
    int n = snprintf(buf, sizeof(buf), "%d %s\r\n", code, message);
    if (n > 0 && (size_t)n < sizeof(buf) && send_all(fd, buf, (size_t)n)) {
        activity_log_write(user_id, action, user_id, 0, code);
    } else {
        log_write("WARN", "Không gửi được phản hồi xác thực");
    }
    snprintf(buf, sizeof(buf), "%s %d %s", action, code, message);
    log_write(code < 400 ? "INFO" : "WARN", buf);
}

void handle_register(int client_fd, PGconn *conn, const char *username, const char *password)
{
    User user;
    bool exists;
    if (get_session(client_fd) == NULL) {
        reply(client_fd, "REGISTER", RESPONSE_SERVER_ERROR, "Server Error", 0);
    } else if (invalid_arg(username, MAX_USERNAME_LENGTH)) {
        reply(client_fd, "REGISTER", RESPONSE_USERNAME_MISSING, "Username Missing", 0);
    } else if (invalid_arg(password, MAX_PASSWORD_LENGTH)) {
        reply(client_fd, "REGISTER", RESPONSE_PASSWORD_MISSING, "Password Missing", 0);
    } else if (check_username_exist(conn, username, &exists) != 0) {
        reply(client_fd, "REGISTER", RESPONSE_SERVER_ERROR, "Server Error", 0);
    } else if (exists) {
        reply(client_fd, "REGISTER", RESPONSE_USER_EXISTED, "User Existed", 0);
    } else if (register_account(conn, username, password, &user) != 0) {
        reply(client_fd, "REGISTER", RESPONSE_SERVER_ERROR, "Server Error", 0);
    } else {
        reply(client_fd, "REGISTER", RESPONSE_REGISTER_SUCCESSFUL, "Register Successful", user.id);
    }
}

void handle_login(int client_fd, PGconn *conn, const char *username, const char *password)
{
    Session *s = get_session(client_fd);
    User user;
    bool valid;
    if (s == NULL) {
        reply(client_fd, "LOGIN", RESPONSE_SERVER_ERROR, "Server Error", 0);
    } else if (s->logged_in) {
        reply(client_fd, "LOGIN", RESPONSE_ALREADY_AUTHENTICATED, "Already Authenticated", 0);
    } else if (invalid_arg(username, MAX_USERNAME_LENGTH) ||
               invalid_arg(password, MAX_PASSWORD_LENGTH)) {
        reply(client_fd, "LOGIN", RESPONSE_AUTHENTICATION_FAILED, "Authentication Failed", 0);
    } else if (check_credentials(conn, username, password, &valid, &user) != 0) {
        reply(client_fd, "LOGIN", RESPONSE_SERVER_ERROR, "Server Error", 0);
    } else if (!valid) {
        reply(client_fd, "LOGIN", RESPONSE_AUTHENTICATION_FAILED, "Authentication Failed", 0);
    } else {
        s->user_id = user.id;
        s->logged_in = true;
        reply(client_fd, "LOGIN", RESPONSE_LOGIN_SUCCESSFUL, "Login Successful", user.id);
    }
}

void handle_logout(int client_fd)
{
    Session *s = get_session(client_fd);
    if (s == NULL || !s->logged_in) {
        reply(client_fd, "LOGOUT", RESPONSE_SESSION_INVALID, "Session Invalid", 0);
        return;
    }
    long user_id = s->user_id;
    s->user_id = 0;
    s->logged_in = false;
    s->current_group_id = 0;
    s->current_entry_id = 0;
    memset(s->current_dir, 0, sizeof(s->current_dir));
    reply(client_fd, "LOGOUT", RESPONSE_LOGOUT_SUCCESSFUL, "Logout Successful", user_id);
}
