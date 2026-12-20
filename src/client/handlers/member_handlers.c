#include "member_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int handle_list_all_members(int server_fd, long group_id, User **members, size_t *count)
{
    if (server_fd < 0 || group_id <= 0 || members == NULL || count == NULL) return -1;
    *members = NULL;
    *count = 0;

    char request[64], response[BUFFER_SIZE], body[BUFFER_SIZE];
    int length = snprintf(request, sizeof(request), "MEMBER_LIST %ld\r\n", group_id);
    if (length < 0 || (size_t)length >= sizeof(request) ||
        send_all(server_fd, request, (size_t)length) < 0 ||
        recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) return -1;

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != 230 || body[0] == '\0') return code;

    size_t capacity = 4;
    User *items = calloc(capacity, sizeof(*items));
    if (items == NULL) return -1;
    char *row_save = NULL;
    char *row = strtok_r(body, "\r\n", &row_save);
    while (row != NULL) {
        char *field_save = NULL;
        char *id = strtok_r(row, "|", &field_save);
        char *name = strtok_r(NULL, "|", &field_save);
        char *role = strtok_r(NULL, "|", &field_save);
        if (id == NULL || name == NULL || role == NULL) { free(items); return -1; }
        if (*count == capacity) {
            capacity *= 2;
            User *larger = realloc(items, capacity * sizeof(*items));
            if (larger == NULL) { free(items); return -1; }
            items = larger;
        }
        items[*count].id = strtol(id, NULL, 10);
        snprintf(items[*count].name, sizeof(items[*count].name), "%s", name);
        snprintf(items[*count].role, sizeof(items[*count].role), "%s", role);
        ++*count;
        row = strtok_r(NULL, "\r\n", &row_save);
    }
    *members = items;
    return code;
}

int handle_remove_member(int server_fd, long group_id, long user_id)
{
    if (server_fd < 0 || group_id <= 0 || user_id <= 0) return -1;
    char request[96];
    int length = snprintf(request, sizeof(request), "GROUP_REMOVE %ld %ld\r\n", group_id, user_id);
    if (length < 0 || (size_t)length >= sizeof(request)) return -1;
    return client_exchange(server_fd, request);
}
