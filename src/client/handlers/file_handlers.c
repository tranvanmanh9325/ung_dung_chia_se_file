#include "file_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"
#include "../../common/response_codes.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

int handle_upload_file(int server_fd, long group_id, const char *filename,
                       long parent_id, const char *local_path, size_t filesize)
{
    if (server_fd < 0 || group_id <= 0 || filename == NULL ||
        parent_id < 0 || local_path == NULL) {
        return -1;
    }

    FILE *source = fopen(local_path, "rb");
    if (source == NULL) {
        return -1;
    }
    fclose(source);

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "UPLOAD %ld %ld %s %zu\r\n",
                                  group_id, parent_id, filename, filesize);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }
    if (send_all(server_fd, request, (size_t)request_length) < 0) {
        return -1;
    }

    int passive_code;
    int data_fd = open_passive_connection(server_fd, &passive_code);
    if (data_fd < 0) {
        return passive_code > 0 ? passive_code : -1;
    }

    int code = client_receive_response(server_fd);
    if (code != RESPONSE_TRANSFER_READY) {
        close(data_fd);
        return code;
    }

    code = client_receive_response(server_fd);
    if (code != RESPONSE_TRANSFER_STARTED) {
        close(data_fd);
        return code;
    }

    if (send_file(data_fd, local_path, filesize) < 0) {
        shutdown(data_fd, SHUT_WR);
        close(data_fd);
        return client_receive_response(server_fd);
    }

    close(data_fd);
    return client_receive_response(server_fd);
}

int handle_download_file(int server_fd, long entry_id, const char *local_path,
                         size_t *filesize)
{
    if (server_fd < 0 || entry_id <= 0 || local_path == NULL || filesize == NULL) {
        return -1;
    }

    *filesize = 0;

    size_t path_length = strlen(local_path);
    if (path_length == 0 || local_path[path_length - 1] == '/') {
        return -1;
    }

    /* Create each parent directory before opening the destination file. */
    char parent_path[BUFFER_SIZE];
    int copied_length = snprintf(parent_path, sizeof(parent_path), "%s", local_path);
    if (copied_length < 0 || (size_t)copied_length >= sizeof(parent_path)) {
        return -1;
    }

    char *last_slash = strrchr(parent_path, '/');
    if (last_slash != NULL) {
        *last_slash = '\0';

        char *directory_end = parent_path;
        if (*directory_end == '/') {
            directory_end += 1;
        }

        while (*directory_end != '\0') {
            while (*directory_end != '/' && *directory_end != '\0') {
                directory_end += 1;
            }

            char separator = *directory_end;
            *directory_end = '\0';

            if (parent_path[0] != '\0' &&
                mkdir(parent_path, 0755) < 0 && errno != EEXIST) {
                return -1;
            }

            *directory_end = separator;
            if (separator == '\0') {
                break;
            }
            directory_end += 1;
        }
    }

    char request[64];
    int request_length = snprintf(request, sizeof(request),
                                  "DOWNLOAD %ld\r\n", entry_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }
    if (send_all(server_fd, request, (size_t)request_length) < 0) {
        return -1;
    }

    int passive_code;
    int data_fd = open_passive_connection(server_fd, &passive_code);
    if (data_fd < 0) {
        return passive_code > 0 ? passive_code : -1;
    }

    int code = client_receive_response(server_fd);
    if (code != RESPONSE_TRANSFER_READY) {
        close(data_fd);
        return code;
    }

    char response[128];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        close(data_fd);
        return -1;
    }
    if (sscanf(response, "261 Transfer Started %zu", filesize) != 1) {
        close(data_fd);
        return -1;
    }

    if (recv_file(data_fd, local_path, *filesize) < 0) {
        close(data_fd);
        return -1;
    }

    close(data_fd);
    return client_receive_response(server_fd);
}

int handle_rename_file(int server_fd, long file_id, const char *new_name)
{
    if (server_fd < 0 || file_id <= 0 || new_name == NULL) {
        return -1;
    }

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "RENAME %ld %s\r\n", file_id, new_name);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_delete_file(int server_fd, long file_id)
{
    if (server_fd < 0 || file_id <= 0) {
        return -1;
    }

    char request[64];
    int request_length = snprintf(request, sizeof(request),
                                  "DELETE %ld\r\n", file_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_copy_file(int server_fd, long file_id, long destination_directory_id)
{
    if (server_fd < 0 || file_id <= 0 || destination_directory_id < 0) {
        return -1;
    }

    char request[96];
    int request_length = snprintf(request, sizeof(request),
                                  "COPY %ld %ld\r\n",
                                  file_id, destination_directory_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_move_file(int server_fd, long file_id, long destination_directory_id)
{
    if (server_fd < 0 || file_id <= 0 || destination_directory_id < 0) {
        return -1;
    }

    char request[96];
    int request_length = snprintf(request, sizeof(request),
                                  "MOVE %ld %ld\r\n",
                                  file_id, destination_directory_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}
