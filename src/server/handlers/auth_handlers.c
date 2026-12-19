#include "auth_handlers.h"

#include "../db/repository/models.h"
#include "../db/repository/user_repo.h"

#include <stdio.h>
#include <string.h>

static Session *get_authenticated_session(
    int client_fd,
    Session **head,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_session(head, client_fd, session_mutex);

    if (session == NULL || !session->logged_in || session->user_id <= 0) {
        return NULL;
    }

    return session;
}

void handle_register(
    int client_fd,
    Session **head,
    const char *username,
    const char *password,
    PGconn *conn,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_session(head, client_fd, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "452 Session Invalid\r\n\r\n",
                 strlen("452 Session Invalid\r\n\r\n"));
        return;
    }

    if (session->logged_in) {
        send_all(client_fd, "514 Already Authenticated\r\n\r\n",
                 strlen("514 Already Authenticated\r\n\r\n"));
        return;
    }

    if (username == NULL || username[0] == '\0') {
        send_all(client_fd, "512 Username Missing\r\n\r\n",
                 strlen("512 Username Missing\r\n\r\n"));
        return;
    }

    if (password == NULL || password[0] == '\0') {
        send_all(client_fd, "513 Password Missing\r\n\r\n",
                 strlen("513 Password Missing\r\n\r\n"));
        return;
    }

    bool username_exists = false;
    if (check_username_exist(conn, username, &username_exists) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    if (username_exists) {
        send_all(client_fd, "510 User Existed\r\n\r\n",
                 strlen("510 User Existed\r\n\r\n"));
        return;
    }

    if (register_account(conn, username, password, NULL) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    send_all(client_fd, "210 Register Successful\r\n\r\n",
             strlen("210 Register Successful\r\n\r\n"));
}

void handle_login(
    int client_fd,
    Session **head,
    const char *username,
    const char *password,
    PGconn *conn,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_session(head, client_fd, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "452 Session Invalid\r\n\r\n",
                 strlen("452 Session Invalid\r\n\r\n"));
        return;
    }

    if (session->logged_in) {
        send_all(client_fd, "514 Already Authenticated\r\n\r\n",
                 strlen("514 Already Authenticated\r\n\r\n"));
        return;
    }

    if (username == NULL || username[0] == '\0') {
        send_all(client_fd, "512 Username Missing\r\n\r\n",
                 strlen("512 Username Missing\r\n\r\n"));
        return;
    }

    if (password == NULL || password[0] == '\0') {
        send_all(client_fd, "513 Password Missing\r\n\r\n",
                 strlen("513 Password Missing\r\n\r\n"));
        return;
    }

    bool credentials_valid = false;
    User user;
    if (check_credentials(conn, username, password, &credentials_valid, &user) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    if (!credentials_valid) {
        send_all(client_fd, "511 Authentication Failed\r\n\r\n",
                 strlen("511 Authentication Failed\r\n\r\n"));
        return;
    }

    session->user_id = user.id;
    session->logged_in = 1;
    send_all(client_fd, "211 Login Successful\r\n\r\n",
             strlen("211 Login Successful\r\n\r\n"));
}

void handle_logout(int client_fd, Session **head, pthread_mutex_t *session_mutex)
{
    Session *session = get_authenticated_session(client_fd, head, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "452 Session Invalid\r\n\r\n",
                 strlen("452 Session Invalid\r\n\r\n"));
        return;
    }

    session->user_id = -1;
    session->logged_in = 0;
    session->current_group_id = -1;
    session->current_entry_id = 0;
    session->current_dir[0] = '\0';

    send_all(client_fd, "212 Logout Successful\r\n\r\n",
             strlen("212 Logout Successful\r\n\r\n"));
}

void handle_whoami(
    int client_fd,
    Session **head,
    PGconn *conn,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_authenticated_session(client_fd, head, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "515 User Not Authenticated\r\n\r\n",
                 strlen("515 User Not Authenticated\r\n\r\n"));
        return;
    }

    User user;
    bool user_found = false;
    if (get_user_by_id(conn, session->user_id, &user, &user_found) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    if (!user_found) {
        send_all(client_fd, "452 Session Invalid\r\n\r\n",
                 strlen("452 Session Invalid\r\n\r\n"));
        return;
    }

    char response[256];
    int response_length = snprintf(
        response,
        sizeof(response),
        "213 User Information Retrieved\r\nID|%ld\r\nName|%s\r\n\r\n",
        user.id,
        user.name);

    if (response_length > 0 && (size_t)response_length < sizeof(response)) {
        send_all(client_fd, response, (size_t)response_length);
    }
}

void handle_update_username(
    int client_fd,
    Session **head,
    const char *new_username,
    PGconn *conn,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_authenticated_session(client_fd, head, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "515 User Not Authenticated\r\n\r\n",
                 strlen("515 User Not Authenticated\r\n\r\n"));
        return;
    }

    if (new_username == NULL || new_username[0] == '\0') {
        send_all(client_fd, "512 Username Missing\r\n\r\n",
                 strlen("512 Username Missing\r\n\r\n"));
        return;
    }

    bool username_exists = false;
    if (check_username_exist(conn, new_username, &username_exists) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    if (username_exists) {
        send_all(client_fd, "516 Username Already Taken\r\n\r\n",
                 strlen("516 Username Already Taken\r\n\r\n"));
        return;
    }

    bool updated = false;
    if (update_username(conn, session->user_id, new_username, &updated) < 0 || !updated) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    char response[160];
    int response_length = snprintf(
        response,
        sizeof(response),
        "214 Username Changed\r\n%s\r\n\r\n",
        new_username);

    if (response_length > 0 && (size_t)response_length < sizeof(response)) {
        send_all(client_fd, response, (size_t)response_length);
    }
}

void handle_change_password(
    int client_fd,
    Session **head,
    const char *new_password,
    PGconn *conn,
    pthread_mutex_t *session_mutex)
{
    Session *session = get_authenticated_session(client_fd, head, session_mutex);
    if (session == NULL) {
        send_all(client_fd, "515 User Not Authenticated\r\n\r\n",
                 strlen("515 User Not Authenticated\r\n\r\n"));
        return;
    }

    if (new_password == NULL || new_password[0] == '\0') {
        send_all(client_fd, "513 Password Missing\r\n\r\n",
                 strlen("513 Password Missing\r\n\r\n"));
        return;
    }

    if (change_password(conn, session->user_id, new_password) < 0) {
        send_all(client_fd, "500 Server Error\r\n\r\n",
                 strlen("500 Server Error\r\n\r\n"));
        return;
    }

    send_all(client_fd, "215 Password Changed\r\n\r\n",
             strlen("215 Password Changed\r\n\r\n"));
}
