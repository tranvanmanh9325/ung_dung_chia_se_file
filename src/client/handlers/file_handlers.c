#include "file_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"

#include <errno.h>
#include <stdio.h>
#include <sys/stat.h>
#include <string.h>
#include <unistd.h>

int handle_upload_file(int server_fd, long group_id, const char *filename,
                       long parent_id, const char *local_path, size_t filesize)
{
    if (server_fd < 0 || group_id <= 0 || filename == NULL || parent_id < 0 || local_path == NULL)
        return -1;

    char request[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "UPLOAD %ld %ld %s %zu\r\n",
                          group_id, parent_id, filename, filesize);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        send_all(server_fd, request, (size_t)length) < 0) return -1;

    int data_fd = open_passive_connection(server_fd);
    if (data_fd < 0) return -1;

    int code = client_receive_response(server_fd);
    if (code != 260) { close(data_fd); return code; }
    code = client_receive_response(server_fd);
    if (code != 261) { close(data_fd); return code; }

    if (send_file(data_fd, local_path, filesize) < 0) {
        close(data_fd);
        return -1;
    }
    close(data_fd);
    return client_receive_response(server_fd);
}

int handle_download_file(int server_fd, long entry_id, const char *local_path, size_t *filesize)
{
    if (server_fd < 0 || entry_id <= 0 || local_path == NULL || filesize == NULL) return -1;
    *filesize = 0;

    size_t local_path_length = strlen(local_path);
    if (local_path_length == 0 || local_path[local_path_length - 1] == '/') return -1;

    char parent_path[BUFFER_SIZE];
    int path_length = snprintf(parent_path, sizeof(parent_path), "%s", local_path);
    if (path_length < 0 || (size_t)path_length >= sizeof(parent_path)) return -1;

    char *last_slash = strrchr(parent_path, '/');
    if (last_slash != NULL) {
        *last_slash = '\0';
        if (parent_path[0] != '\0') {
            char *cursor = parent_path;
            if (*cursor == '/') ++cursor;
            for (;;) {
                if (*cursor == '/' || *cursor == '\0') {
                    char separator = *cursor;
                    *cursor = '\0';
                    if (parent_path[0] != '\0') {
                        if (mkdir(parent_path, 0755) < 0 && errno != EEXIST) return -1;
                    }
                    if (separator == '\0') break;
                    *cursor = separator;
                }
                ++cursor;
            }
        }
    }

    char request[64];
    int length = snprintf(request, sizeof(request), "DOWNLOAD %ld\r\n", entry_id);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        send_all(server_fd, request, (size_t)length) < 0) return -1;

    int data_fd = open_passive_connection(server_fd);
    if (data_fd < 0) return -1;

    int code = client_receive_response(server_fd);
    if (code != 260) { close(data_fd); return code; }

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
    if (server_fd < 0 || file_id <= 0 || new_name == NULL) return -1;
    char request[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "RENAME %ld %s\r\n", file_id, new_name);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_delete_file(int server_fd, long file_id)
{
    if (server_fd < 0 || file_id <= 0) return -1;
    char request[64];
    int length = snprintf(request, sizeof(request), "DELETE %ld\r\n", file_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_copy_file(int server_fd, long file_id, long destination_directory_id)
{
    if (server_fd < 0 || file_id <= 0 || destination_directory_id < 0) return -1;
    char request[96];
    int length = snprintf(request, sizeof(request), "COPY %ld %ld\r\n", file_id, destination_directory_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_move_file(int server_fd, long file_id, long destination_directory_id)
{
    if (server_fd < 0 || file_id <= 0 || destination_directory_id < 0) return -1;
    char request[96];
    int length = snprintf(request, sizeof(request), "MOVE %ld %ld\r\n", file_id, destination_directory_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}
