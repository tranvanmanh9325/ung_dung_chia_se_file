#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include "../../common/constants.h"
#include "server_utils.h"

int start_server(int port) {

    int server_fd = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (server_fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
        perror("setsockopt");
        close(server_fd);
        return -1;
    }

    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(server_fd, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
        perror("bind");
        close(server_fd);
        return -1;
    }

    if (listen(server_fd, MAX_CONNECTIONS) < 0) {
        perror("listen");
        close(server_fd);
        return -1;
    }

    printf("Server started on port %d....\n", port);
    return server_fd;

}


int add_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    Session *new_session = malloc(sizeof(Session));

    if (new_session == NULL) {
        perror("malloc");
        return -1;
    }

    new_session->client_fd = client_fd;
    new_session->user_id = -1;
    new_session->logged_in = 0;
    new_session->current_group_id = -1;
    new_session->current_entry_id = 0;
    new_session->current_dir[0] = '\0';
    new_session->next = NULL;

    pthread_mutex_lock(session_mutex);

    new_session->next = *head;
    *head = new_session;

    pthread_mutex_unlock(session_mutex);
    return 0;
}


void remove_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    pthread_mutex_lock(session_mutex);

    Session *current = *head;
    Session *previous = NULL;

    while (current != NULL) {
        if (current->client_fd == client_fd) {

            if (previous == NULL) {
                *head = current->next;
            } else {
                previous->next = current->next;
            }

            free(current);

            pthread_mutex_unlock(session_mutex);
            return;
        }

        previous = current;
        current = current->next;
    }

    pthread_mutex_unlock(session_mutex);
}


Session* get_session(Session **head, int client_fd, pthread_mutex_t *session_mutex) {
    pthread_mutex_lock(session_mutex);

    Session *current = *head;

    while (current != NULL) {
        if (current->client_fd == client_fd) {
            pthread_mutex_unlock(session_mutex);
            return current;
        }

        current = current->next;
    }

    pthread_mutex_unlock(session_mutex);

    return NULL;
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

/* Transfer exactly `size` bytes; the caller is responsible for framing the
 * size before invoking these helpers. */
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
