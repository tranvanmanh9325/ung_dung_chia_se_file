#include "member_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"
#include "../../common/response_codes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int handle_list_all_members(int server_fd, long group_id, User **members, size_t *count)
{
    if (server_fd < 0 || group_id <= 0 || members == NULL || count == NULL) {
        return -1;
    }

    *members = NULL;
    *count = 0;

    char request[64];
    int request_length = snprintf(request, sizeof(request),
                                  "MEMBER_LIST %ld\r\n", group_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }
    if (send_all(server_fd, request, (size_t)request_length) < 0) {
        return -1;
    }

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    char body[BUFFER_SIZE];
    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_MEMBER_LISTED || body[0] == '\0') {
        return code;
    }

    size_t row_count = 1;
    for (const char *cursor = body; *cursor != '\0'; cursor += 1) {
        if (*cursor == '\n') {
            row_count += 1;
        }
    }

    User *result = calloc(row_count, sizeof(*result));
    if (result == NULL) {
        return -1;
    }

    size_t index = 0;
    char *row_save = NULL;
    char *row = strtok_r(body, "\r\n", &row_save);
    while (row != NULL) {
        char *field_save = NULL;
        char *id_text = strtok_r(row, "|", &field_save);
        char *name = strtok_r(NULL, "|", &field_save);
        char *role = strtok_r(NULL, "|", &field_save);

        if (id_text == NULL || name == NULL || role == NULL) {
            free(result);
            return -1;
        }

        result[index].id = strtol(id_text, NULL, 10);
        snprintf(result[index].name, sizeof(result[index].name), "%s", name);
        snprintf(result[index].role, sizeof(result[index].role), "%s", role);

        index += 1;
        row = strtok_r(NULL, "\r\n", &row_save);
    }

    *members = result;
    *count = index;
    return code;
}

int handle_remove_member(int server_fd, long group_id, long user_id)
{
    if (server_fd < 0 || group_id <= 0 || user_id <= 0) {
        return -1;
    }

    char request[96];
    int request_length = snprintf(request, sizeof(request),
                                  "GROUP_REMOVE %ld %ld\r\n", group_id, user_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}
