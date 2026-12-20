#include "dir_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int handle_list_directory(int server_fd, long group_id, long dir_id, Entry **entries, size_t *count)
{
    if (server_fd < 0 || group_id <= 0 || dir_id < 0 || entries == NULL || count == NULL) return -1;
    *entries = NULL;
    *count = 0;

    char request[96], response[BUFFER_SIZE], body[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "LIST %ld %ld\r\n", group_id, dir_id);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        send_all(server_fd, request, (size_t)length) < 0 ||
        recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) return -1;

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != 249 || body[0] == '\0') return code;

    size_t capacity = 8;
    Entry *items = calloc(capacity, sizeof(*items));
    if (items == NULL) return -1;
    char *row_save = NULL;
    char *row = strtok_r(body, "\r\n", &row_save);
    while (row != NULL) {
        char *field_save = NULL;
        char *id = strtok_r(row, "|", &field_save);
        char *name = strtok_r(NULL, "|", &field_save);
        char *type = strtok_r(NULL, "|", &field_save);
        char *size = strtok_r(NULL, "|", &field_save);
        char *uploaded_at = strtok_r(NULL, "|", &field_save);
        char *uploader_id = strtok_r(NULL, "|", &field_save);
        if (id == NULL || name == NULL || type == NULL || size == NULL ||
            uploaded_at == NULL || uploader_id == NULL) { free(items); return -1; }
        if (*count == capacity) {
            capacity *= 2;
            Entry *larger = realloc(items, capacity * sizeof(*items));
            if (larger == NULL) { free(items); return -1; }
            items = larger;
        }
        items[*count].id = strtol(id, NULL, 10);
        items[*count].size = (size_t)strtoull(size, NULL, 10);
        items[*count].uploader_id = strtol(uploader_id, NULL, 10);
        items[*count].group_id = group_id;
        items[*count].parent_id = dir_id;
        snprintf(items[*count].name, sizeof(items[*count].name), "%s", name);
        snprintf(items[*count].type, sizeof(items[*count].type), "%s", type);
        snprintf(items[*count].uploaded_at, sizeof(items[*count].uploaded_at), "%s", uploaded_at);
        ++*count;
        row = strtok_r(NULL, "\r\n", &row_save);
    }
    *entries = items;
    return code;
}

int handle_make_directory(int server_fd, long group_id, long parent_id,
                          const char *name, long *directory_id)
{
    if (server_fd < 0 || group_id <= 0 || parent_id < 0 || name == NULL || directory_id == NULL) return -1;
    *directory_id = 0;
    char request[BUFFER_SIZE], response[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "MKDIR %ld %ld %s\r\n", group_id, parent_id, name);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        send_all(server_fd, request, (size_t)length) < 0 ||
        recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) return -1;

    int code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &code, body);
    if (code == 240) {
        long id;
        if (sscanf(response, "240 Directory Created %ld", &id) != 1 || id <= 0) return -1;
        *directory_id = id;
    }
    return code;
}

int handle_rename_directory(int server_fd, long directory_id, const char *new_name)
{
    if (server_fd < 0 || directory_id <= 0 || new_name == NULL) return -1;
    char request[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "RENAME_DIR %ld %s\r\n", directory_id, new_name);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_delete_directory(int server_fd, long directory_id)
{
    if (server_fd < 0 || directory_id <= 0) return -1;
    char request[64];
    int length = snprintf(request, sizeof(request), "RMDIR %ld\r\n", directory_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_copy_directory(int server_fd, long directory_id, long new_parent_id)
{
    if (server_fd < 0 || directory_id <= 0 || new_parent_id < 0) return -1;
    char request[96];
    int length = snprintf(request, sizeof(request), "COPY_DIR %ld %ld\r\n", directory_id, new_parent_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}

int handle_move_directory(int server_fd, long directory_id, long new_parent_id)
{
    if (server_fd < 0 || directory_id <= 0 || new_parent_id < 0) return -1;
    char request[96];
    int length = snprintf(request, sizeof(request), "MOVE_DIR %ld %ld\r\n", directory_id, new_parent_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}
