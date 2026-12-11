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


// Trim spaces on the start and end of strings
void trim(char* str);

// Full request is saved on request_buffer
void build_request(const char* cmd, const char* args[], int argc, char* request_buffer, size_t buf_size);
// The response is parsed into the code and the body, outputted on the last two parameters
void parse_response(const char *response, int *code, char *body, size_t body_size);

int send_all(int socket_fd, const void* data, size_t length);
int recv_all(int socket_fd, void* buffer, size_t length);

#endif