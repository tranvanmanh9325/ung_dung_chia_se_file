#ifndef CLIENT_UTILS_H
#define CLIENT_UTILS_H
#include <stdlib.h>

typedef struct {
    int socket_fd;              // Client's socket descriptor
    long user_id;
    int logged_in;
    int current_group_id;       // Currently selected group
    int current_entry_id;       // Currently selected directory
    char current_dir[1024];     // Current directory path
} ClientSession;

int open_passive_connection(int control_fd);

int send_all(int socket_fd, const void* data, size_t length);
int recv_all(int socket_fd, void* buffer, size_t length);
int recv_until_terminator(int socket_fd, char* buffer, size_t capacity, const char* delimiter);

int send_file(int socket_fd, const char* filepath, size_t size);
int recv_file(int socket_fd, const char* filepath, size_t size);

#endif
