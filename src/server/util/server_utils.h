#ifndef SERVER_UTILS_H
#define SERVER_UTILS_H
#include <stdbool.h>

typedef struct {
    int client_fd;
    long user_id;
    bool logged_in;
    int current_group_id;       // Group id that the user is looking at
    int current_entry_id;       // The id of the directory the user is looking at
    char current_dir[1024];

    struct Session* next;
} Session;

int start_server(int port);     // Start server, returning server socket FD

// Session management
void add_session(Session* session);
void remove_session(int client_fd);
Session* get_session(int client_fd);

// Data transfer
void send_all(int socket_fd, const void* data, size_t length);
void recv_all(int socket_fd, void* buffer, size_t length);

// Logging
void log_write(const char* status, const char* message);

#endif