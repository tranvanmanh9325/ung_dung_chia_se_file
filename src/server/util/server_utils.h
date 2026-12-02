
#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H

#include <stdbool.h>
#include <stddef.h>

typedef struct Session {
    int client_fd;
    long user_id;
    bool logged_in;
    int current_group_id;
    int current_entry_id;
    char current_dir[1024];

    struct Session* next;
} Session;

int start_server(int port);

// Session management
void add_session(Session* session);
void remove_session(int client_fd);
Session* get_session(int client_fd);

// Data transfer
int send_all(int socket_fd, const void* data, size_t length);
int recv_all(int socket_fd, void* buffer, size_t length);

// Logging
void log_write(const char* status, const char* message);

#endif