#ifndef AUTH_HANDLERS_H
#define AUTH_HANDLERS_H

#include <libpq-fe.h>
#include <pthread.h>
#include "../util/server_utils.h"

void handle_register(
    int client_fd,
    Session** head,
    const char* username,
    const char* password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
);

void handle_login(
    int client_fd,
    Session** head,
    const char* username,
    const char* password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
);

void handle_logout(
    int client_fd,
    Session** head,
    pthread_mutex_t* session_mutex
);

void handle_whoami(
    int client_fd,
    Session** head,
    PGconn* conn,
    pthread_mutex_t* session_mutex
);

void handle_update_username(
    int client_fd,
    Session** head,
    const char* new_username,
    PGconn* conn,
    pthread_mutex_t* session_mutex
);

void handle_change_password(
    int client_fd,
    Session** head,
    const char* old_password,
    const char* new_password,
    PGconn* conn,
    pthread_mutex_t* session_mutex
);

#endif /* AUTH_HANDLERS_H */
