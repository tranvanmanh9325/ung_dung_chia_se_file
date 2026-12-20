#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#include <ctype.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include "../../common/constants.h"
#include "../../common/response_codes.h"
#include "client_utils.h"

int recv_all(int fd, void *buffer, size_t length)
{
    char *ptr = buffer;
    size_t total = 0;
    while (total < length) {
        ssize_t n = recv(fd, ptr + total, length - total, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return -1;
        if (!n) {
            errno = ECONNRESET;
            return -1;
        }
        total += (size_t)n;
    }
    return 0;
}

int open_passive_connection(int control_fd, int *response_code)
{
    char response[128];
    char body[64];
    unsigned int ip1, ip2, ip3, ip4;
    unsigned int port1, port2;

    if (response_code != NULL) {
        *response_code = -1;
    }

    if (recv_until_terminator(control_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_PASSIVE_DATA_CONNECTION_READY) {
        if (response_code != NULL) {
            *response_code = code;
        }
        return -1;
    }

    if (sscanf(response,
               "264 Passive Data Connection Ready\r\n%u|%u|%u|%u|%u|%u",
               &ip1, &ip2, &ip3, &ip4, &port1, &port2) != 6 ||
        ip1 > 255 || ip2 > 255 || ip3 > 255 || ip4 > 255 ||
        port1 > 255 || port2 > 255) {
        errno = EPROTO;
        return -1;
    }

    struct sockaddr_in data_address = {0};
    data_address.sin_family = AF_INET;
    data_address.sin_port = htons((unsigned short)(port1 * 256 + port2));

    char ip_address[16];
    snprintf(ip_address, sizeof(ip_address), "%u.%u.%u.%u",
             ip1, ip2, ip3, ip4);
    if (inet_pton(AF_INET, ip_address, &data_address.sin_addr) != 1)
        return -1;

    int data_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (data_fd < 0) return -1;

    if (connect(data_fd, (struct sockaddr *)&data_address, sizeof(data_address)) < 0) {
        close(data_fd);
        return -1;
    }
    return data_fd;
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
        if (sent == 0) return -1;
        total_sent += (size_t)sent;
    }
    return 0;
}

int recv_until_terminator(int socket_fd, char *buffer, size_t capacity, const char *delimiter) {
    if (buffer == NULL || delimiter == NULL || capacity < 2) return -1;
    size_t total_received = 0;
    size_t delimiter_length = strlen(delimiter);
    if (delimiter_length == 0 || delimiter_length >= capacity) return -1;

    while (total_received < capacity - 1) {
        ssize_t received = recv(socket_fd, buffer + total_received, 1, 0);
        if (received < 0) {
            if (errno == EINTR) continue;
            return -1;
        }
        if (received == 0) return -1;
        total_received++;
        if (total_received >= delimiter_length &&
            memcmp(buffer + total_received - delimiter_length,
                   delimiter, delimiter_length) == 0) {
            total_received -= delimiter_length;
            buffer[total_received] = '\0';
            return 0;
        }
    }
    buffer[total_received] = '\0';
    return -1;
}

int client_receive_response(int control_fd)
{
    char response[4096];
    if (recv_until_terminator(control_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;
    int code;
    if (sscanf(response, "%d", &code) != 1 || code < 100 || code > 599)
        return -1;
    return code;
}

int client_exchange(int control_fd, const char *request)
{
    if (request == NULL || send_all(control_fd, request, strlen(request)) < 0)
        return -1;
    return client_receive_response(control_fd);
}

int send_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "rb");
    if (file == NULL) return -1;

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;
    while (remaining > 0) {
        size_t chunk_size = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        size_t bytes_read = fread(buffer, 1, chunk_size, file);
        if (bytes_read != chunk_size || send_all(socket_fd, buffer, bytes_read) < 0) {
            if (bytes_read != chunk_size && !ferror(file)) errno = EIO;
            result = -1;
            break;
        }
        remaining -= bytes_read;
    }
    if (fclose(file) != 0) result = -1;
    return result;
}

int recv_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "wb");
    if (file == NULL) return -1;

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;
    while (remaining > 0) {
        size_t chunk_size = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        if (recv_all(socket_fd, buffer, chunk_size) < 0 ||
            fwrite(buffer, 1, chunk_size, file) != chunk_size) {
            result = -1;
            break;
        }
        remaining -= chunk_size;
    }
    if (fclose(file) != 0) result = -1;
    return result;
}

void parse_response(const char *buf, size_t length, int *code, char *body)
{
    if (code == NULL || body == NULL) return;

    *code = -1;
    body[0] = '\0';
    if (buf == NULL || length < 4 ||
        !isdigit((unsigned char)buf[0]) ||
        !isdigit((unsigned char)buf[1]) ||
        !isdigit((unsigned char)buf[2]) || buf[3] != ' ') {
        return;
    }

    size_t header_end = 0;
    while (header_end + 1 < length && !(buf[header_end] == '\r' && buf[header_end + 1] == '\n')) {
        ++header_end;
    }

    *code = (buf[0] - '0') * 100 +
            (buf[1] - '0') * 10 +
            (buf[2] - '0');

    /* No CRLF after the status line means the response has no body. */
    if (header_end + 1 >= length) return;

    size_t body_start = header_end + 2;
    size_t body_length = length - body_start;
    memcpy(body, buf + body_start, body_length);
    body[body_length] = '\0';
}

