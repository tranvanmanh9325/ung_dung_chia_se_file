#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <stddef.h>
#include <errno.h>
#include <sys/types.h>
#include <unistd.h>
#include <sys/socket.h>

int build_request(
    const char* command,
    const char* arguments[],
    size_t argument_count,
    char* request_buffer,
    size_t buffer_size
) {
    if (command == NULL || request_buffer == NULL || buffer_size == 0 ||
        (argument_count > 0 && arguments == NULL)) {
        return 0;
    }

    int written = snprintf(request_buffer, buffer_size, "%s", command);

    if (written < 0 || (size_t)written >= buffer_size) {
        return 0;
    }

    for (size_t i = 0; i < argument_count; ++i) {
        if (arguments[i] == NULL) {
            return 0;
        }

        int appended = snprintf(
            request_buffer + written,
            buffer_size - (size_t)written,
            " %s",
            arguments[i]
        );

        if (appended < 0 || (size_t)appended >= buffer_size - (size_t)written) {
            return 0;
        }

        written += appended;
    }

    return 1;
}

int parse_response(
    const char* response_buffer,
    int* response_code,
    char* response_message,
    size_t message_buffer_size
) {
    if (response_code != NULL) {
        *response_code = -1;
    }

    if (response_message != NULL && message_buffer_size > 0) {
        response_message[0] = '\0';
    }

    if (response_buffer == NULL ||
        response_code == NULL ||
        response_message == NULL ||
        message_buffer_size == 0) {
        return 0;
    }

    int code;
    int consumed = 0;

    if (sscanf(response_buffer, "%3d%n", &code, &consumed) != 1 ||
        consumed != 3 ||
        (response_buffer[consumed] != ' ' &&
         response_buffer[consumed] != '\0')) {
        return 0;
    }

    *response_code = code;

    if (response_buffer[consumed] == ' ') {
        snprintf(
            response_message,
            message_buffer_size,
            "%s",
            response_buffer + consumed + 1
        );
    }

    return 1;
}

int send_all(int socket_fd, const void* data, size_t length) {
    const char* ptr = (const char*)data;
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(
            socket_fd,
            ptr + total_sent,
            length - total_sent,
            0
        );

        if (sent < 0) {
            if (errno == EINTR) {
                continue;
            }

            return 0;
        }

        if (sent == 0) {
            return 0;
        }

        total_sent += (size_t)sent;
    }

    return 1;
}


int recv_all(int socket_fd, void* buffer, size_t length) {
    char* ptr = (char*)buffer;
    size_t total_received = 0;

    while (total_received < length) {
        ssize_t received = recv(
            socket_fd,
            ptr + total_received,
            length - total_received,
            0
        );

        if (received < 0) {
            if (errno == EINTR) {
                continue;
            }

            return 0;
        }

        if (received == 0) {
            return 0;
        }

        total_received += (size_t)received;
    }

    return 1;
}

