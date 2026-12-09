#ifndef CLIENT_HANDLER_H
#define CLIENT_HANDLER_H

#include <libpq-fe.h>
#include <pthread.h>

// Authentication
void handle_register(int client_fd);
void handle_login(int client_fd);
void handle_logout(int client_fd);

// Groups
void handle_see_all_groups(
    int client_fd, 
    Session** head, 
    PGconn* conn, 
    char* response, 
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
);

void handle_create_group(
    int client_fd, 
    Session** head, 
    PGconn *conn, 
    const char *group_name,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
);

void handle_leave_group(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
);

void handle_list_all_members(
    int client_fd,
    Session** head,
    long group_id,
    PGconn* conn,
    char* response,
    pthread_mutex_t* session_mutex,
    pthread_mutex_t* log_mutex
);

// Join requests
void handle_accept_join_group(int client_fd);
void handle_request_join_group(int client_fd);
void handle_deny_join_group(int client_fd);

// Files
void handle_upload_file(int client_fd);
void handle_download_file(int client_fd);
void handle_delete_file(int client_fd);

// Directories
void handle_create_directory(int client_fd);
void handle_see_directory(int client_fd, void* output);
void handle_change_directory(int client_fd);
void handle_rename_directory(int client_fd);
void handle_delete_directory(int client_fd);

// File and directory operations
void handle_copy_directory(int client_fd);
void handle_move_directory(int client_fd);
void handle_rename_file(int client_fd);
void handle_copy_file(int client_fd);
void handle_move_file(int client_fd);

#endif