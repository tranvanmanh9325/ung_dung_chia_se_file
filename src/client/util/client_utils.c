#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <errno.h>
#include "../../common/constants.h"
#include "client_utils.h"

void trim(char *str) {
    char *start = str;
    char *end;

    // Skip leading whitespace
    while (isspace((unsigned char)*start)) {
        start++;
    }

    // Handle empty string or all-whitespace string
    if (*start == '\0') {
        str[0] = '\0';
        return;
    }

    // Find the last character
    end = start + strlen(start) - 1;

    // Remove trailing whitespace
    while (end > start && isspace((unsigned char)*end)) {
        end--;
    }

    // Terminate the trimmed string
    *(end + 1) = '\0';

    // Move trimmed content to the beginning
    memmove(str, start, strlen(start) + 1);
}

void build_request(const char *cmd, const char *args[], int argc, char *request_buffer, size_t buffer_size) {
    size_t offset = 0;

    request_buffer[0] = '\0';

    int written = snprintf(request_buffer, buffer_size, "%s", cmd);

    if (written < 0 || (size_t)written >= buffer_size) {
        return;
    }

    offset = (size_t)written;

    for (int i = 0; i < argc; i++) {
        written = snprintf(request_buffer + offset, buffer_size - offset, " %s", args[i]);

        if (written < 0 || (size_t)written >= buffer_size - offset) {
            request_buffer[0] = '\0';
            return;
        }

        offset += (size_t)written;
    }
}

void parse_response(const char *response, int *code, char *body, size_t body_size) {
    if (response == NULL || code == NULL || body == NULL || body_size == 0) {
        return;
    }

    body[0] = '\0';
    *code = -1;

    if (strlen(response) < 3) {
        return;
    }

    // Parse response code
    char code_str[4];
    memcpy(code_str, response, 3);
    code_str[3] = '\0';

    for (int i = 0; i < 3; i++) {
        if (code_str[i] < '0' || code_str[i] > '9') {
            return;
        }
    }

    *code = atoi(code_str);

    // Find body start
    const char *body_start = strstr(response, "\r\n");

    if (body_start == NULL) {
        *code = -1;
        return;
    }

    body_start += 2;

    // Find body end
    const char *body_end = strstr(body_start, "\r\n\r\n");

    if (body_end == NULL) {
        *code = -1;
        return;
    }

    // Copy body
    size_t body_length = body_end - body_start;

    if (body_length >= body_size) {
        *code = -1;
        return;
    }

    memcpy(body, body_start, body_length);
    body[body_length] = '\0';
}


int send_all(int socket_fd, const void *data, size_t length) {
    const char *ptr = (const char *)data;
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(socket_fd, ptr + total_sent, length - total_sent, 0);

        if (sent < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        if (sent == 0) {
            return -1;
        }

        total_sent += sent;
    }

    return 0;
}

int recv_all(int socket_fd, void *buffer, size_t length) {
    char *ptr = (char *)buffer;
    size_t total_received = 0;

    while (total_received < length) {
        ssize_t received = recv(socket_fd, ptr + total_received, length - total_received, 0);

        if (received < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        if (received == 0) {
            return -1;
        }

        total_received += received;
    }

    return 0;
}