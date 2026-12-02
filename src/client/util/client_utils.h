#ifndef CLIENT_UTILS_H
#define CLIENT_UTILS_H
#include <stdbool.h>
#include <stdlib.h>

typedef struct {
    int socket_fd;              // Client's socket descriptor

    long user_id;
    bool logged_in;

    int current_group_id;       // Currently selected group
    int current_entry_id;       // Currently selected directory
    char current_dir[1024];     // Current directory path
} ClientSession;

void build_request(
    const char* command,
    const char* arguments[],
    size_t argument_count,
    char* request_buffer,
    size_t buffer_size
);

bool parse_response(
    const char* response_buffer,
    int* response_code,
    char* response_message,
    size_t message_buffer_size
);

void send_all(int socket_fd, const void* data, size_t length);
void recv_all(int socket_fd, void* buffer, size_t length);

#endif