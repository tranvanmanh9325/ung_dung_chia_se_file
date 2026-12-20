#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <pthread.h>
#include <errno.h>
#include <sodium.h>
#include <netinet/in.h>
#include "../../common/constants.h"
#include "server_utils.h"

int hash_password(const char *raw_password, char *hash) {
    if (raw_password == NULL || hash == NULL) {
        errno = EINVAL;
        return -1;
    }

    if (sodium_init() < 0) {
        return -1;
    }

    return crypto_pwhash_str(
        hash,
        raw_password,
        strlen(raw_password),
        crypto_pwhash_OPSLIMIT_INTERACTIVE,
        crypto_pwhash_MEMLIMIT_INTERACTIVE
    );
}

int start_passive_listener(int client_fd) {
    (void)client_fd;
    struct sockaddr_in addr = {0};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);

    int data_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (data_fd < 0) {
        return -1;
    }

    int reuse_address = 1;
    if (setsockopt(data_fd, SOL_SOCKET, SO_REUSEADDR, &reuse_address, sizeof(reuse_address)) < 0) {
        close(data_fd);
        return -1;
    }

    int bound = 0;
    for (int port = PASSIVE_PORT_MIN; port <= PASSIVE_PORT_MAX; ++port) {
        addr.sin_port = htons((unsigned short)port);
        if (bind(data_fd, (struct sockaddr *)&addr, sizeof(addr)) == 0) {
            bound = 1;
            break;
        }
        if (errno != EADDRINUSE) {
            close(data_fd);
            return -1;
        }
    }

    if (!bound) {
        errno = EADDRINUSE;
        close(data_fd);
        return -1;
    }

    if (listen(data_fd, 1) < 0) {
        close(data_fd);
        return -1;
    }

    return data_fd;
}

int accept_passive_connection(int listener_fd) {
    const struct timeval timeout = { .tv_sec = 60 };
    int data_fd = -1;
    if (setsockopt(listener_fd, SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0) {
        do {
            data_fd = accept(listener_fd, NULL, NULL);
        } while (data_fd < 0 && errno == EINTR);
    }
    int err = errno;
    close(listener_fd);
    if (data_fd < 0) errno = err;
    return data_fd;
}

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


int count_sessions(Session** head, pthread_mutex_t* session_mutex) {
    if (head == NULL || session_mutex == NULL) {
        return 0;
    }

    int count = 0;

    pthread_mutex_lock(session_mutex);

    Session* current = *head;

    while (current != NULL) {
        count++;
        current = current->next;
    }

    pthread_mutex_unlock(session_mutex);

    return count;
}

int send_all(int socket_fd, const void *data, size_t length) {
    const char *ptr = (const char *)data;
    size_t total_sent = 0;

    while (total_sent < length) {
        ssize_t sent = send(socket_fd, ptr + total_sent, length - total_sent, MSG_NOSIGNAL);

        if (sent < 0) {
            if (errno == EINTR) continue;
            return -1;
        }

        if (sent == 0) {
            errno = EPIPE;
            return -1;
        }

        total_sent += sent;
    }

    return 0;
}

int recv_all(int socket_fd, void *buffer, size_t length) {
    char *ptr = buffer;
    size_t total = 0;
    while (total < length) {
        ssize_t n = recv(socket_fd, ptr + total, length - total, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) return -1;
        if (n == 0) {
            errno = ECONNRESET;
            return -1;
        }
        total += (size_t)n;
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

        if (received == 0) {
            errno = ECONNRESET;
            return -1;
        }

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

// Send file from filepath
int send_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "rb");
    if (file == NULL) {
        return -1;
    }

    unsigned char buffer[64 * 1024];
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

    int err = errno;
    if (fclose(file) != 0 && result == 0) return -1;
    if (result < 0) errno = err;
    return result;
}

// Receive file, write into the file at filepath
int recv_file(int socket_fd, const char *filepath, size_t size) {
    if (filepath == NULL) {
        errno = EINVAL;
        return -1;
    }

    FILE *file = fopen(filepath, "wb");
    if (file == NULL) {
        return -1;
    }

    unsigned char buffer[64 * 1024];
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

    int err = errno;
    if (fclose(file) != 0 && result == 0) return -1;
    if (result < 0) errno = err;
    return result;
}
