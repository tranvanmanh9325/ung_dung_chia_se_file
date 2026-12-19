#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <pthread.h>
#include <errno.h>
#include <unistd.h>
#include "../../common/constants.h"
#include "client_utils.h"

int open_passive_connection(int control_fd)
{
    char response[128];
    unsigned int ip1, ip2, ip3, ip4;
    unsigned int port1, port2;

    if (recv_until_terminator(control_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    sscanf(response,
               "264 Passive Data Connection Ready\r\n%u|%u|%u|%u|%u|%u",
               &ip1, &ip2, &ip3, &ip4, &port1, &port2);

    struct sockaddr_in data_address = {0};
    data_address.sin_family = AF_INET;
    data_address.sin_port = htons((unsigned short)(port1 * 256 + port2));

    char ip_address[16];
    snprintf(ip_address, sizeof(ip_address), "%u.%u.%u.%u",
             ip1, ip2, ip3, ip4);
    if (inet_pton(AF_INET, ip_address, &data_address.sin_addr) != 1) {
        return -1;
    }

    int data_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (data_fd < 0) {
        return -1;
    }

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

        total_received += (size_t)received;
    }

    return 0;
}

int recv_until_terminator(
    int socket_fd,
    char* buffer,
    size_t capacity,
    const char *delimiter
) {
    if (buffer == NULL || delimiter == NULL || capacity < 2)
        return -1;

    char *ptr = (char *)buffer;
    size_t total_received = 0;
    size_t delimiter_length = strlen(delimiter);

    if (delimiter_length == 0 || delimiter_length >= capacity)
        return -1;

    while (total_received < capacity - 1) {
        ssize_t received = recv(
            socket_fd,
            ptr + total_received,
            1,
            0
        );

        if (received < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }

        if (received == 0)
            return -1;

        total_received++;

        if (total_received >= delimiter_length &&
            memcmp(ptr + total_received - delimiter_length,
                delimiter, delimiter_length) == 0) {

            total_received -= delimiter_length;
            ptr[total_received] = '\0';

            return 0;
        }
    }

    ptr[total_received] = '\0';
    return -1;
}

int send_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "rb");
    if (file == NULL) {
        return -1;
    }

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;

    while (remaining > 0) {
        size_t chunk_size = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        size_t bytes_read = fread(buffer, 1, chunk_size, file);
        if (bytes_read != chunk_size) {
            if (ferror(file) == 0) {
                errno = EIO; /* The file ended before the requested size. */
            }
            result = -1;
            break;
        }

        if (send_all(socket_fd, buffer, bytes_read) < 0) {
            result = -1;
            break;
        }
        remaining -= bytes_read;
    }

    if (fclose(file) != 0) {
        result = -1;
    }
    return result;
}

int recv_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "wb");
    if (file == NULL) {
        return -1;
    }

    unsigned char buffer[BUFFER_SIZE * 4];
    size_t remaining = size;
    int result = 0;

    while (remaining > 0) {
        size_t chunk_size = remaining < sizeof(buffer) ? remaining : sizeof(buffer);
        if (recv_all(socket_fd, buffer, chunk_size) < 0) {
            result = -1;
            break;
        }

        if (fwrite(buffer, 1, chunk_size, file) != chunk_size) {
            result = -1;
            break;
        }
        remaining -= chunk_size;
    }

    if (fclose(file) != 0) {
        result = -1;
    }
    return result;
}
