#ifndef CLIENT_UTILS_H
#define CLIENT_UTILS_H

#include <stdlib.h>

int open_passive_connection(int control_fd, int *response_code);
int client_exchange(int control_fd, const char *request);
int client_receive_response(int control_fd);

int send_all(int socket_fd, const void *data, size_t length);
int recv_until_terminator(int socket_fd, char *buffer, size_t capacity, const char *delimiter);
int send_file(int socket_fd, const char *filepath, size_t size);
int recv_file(int socket_fd, const char *filepath, size_t size);

/* body must have room for length + 1 bytes; rows remain CRLF-separated. */
void parse_response(const char *buf, size_t length, int *code, char *body);

#endif

