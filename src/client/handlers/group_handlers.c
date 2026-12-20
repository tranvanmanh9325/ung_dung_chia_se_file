#include "group_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"
#include "../../common/response_codes.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int handle_see_all_groups(int server_fd, Group **groups, size_t *count)
{
    if (server_fd < 0 || groups == NULL || count == NULL) {
        return -1;
    }

    *groups = NULL;
    *count = 0;

    const char request[] = "GROUP_LIST\r\n";
    char response[BUFFER_SIZE];
    char body[BUFFER_SIZE];

    if (send_all(server_fd, request, sizeof(request) - 1) < 0) {
        return -1;
    }
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_GROUP_LISTED || body[0] == '\0') {
        return code;
    }

    size_t row_count = 1;
    for (const char *cursor = body; *cursor != '\0'; ++cursor) {
        if (*cursor == '\n') {
            ++row_count;
        }
    }

    Group *result = calloc(row_count, sizeof(*result));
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
        char *owner_text = strtok_r(NULL, "|", &field_save);
        char *created_at = strtok_r(NULL, "|", &field_save);

        if (id_text == NULL || name == NULL || owner_text == NULL || created_at == NULL) {
            free(result);
            return -1;
        }

        result[index].id = strtol(id_text, NULL, 10);
        result[index].owner_id = strtol(owner_text, NULL, 10);
        snprintf(result[index].name, sizeof(result[index].name), "%s", name);
        snprintf(result[index].created_at, sizeof(result[index].created_at), "%s", created_at);
        index += 1;
        row = strtok_r(NULL, "\r\n", &row_save);
    }

    *groups = result;
    *count = index;
    return code;
}

int handle_create_group(int server_fd, const char *group_name, long *group_id)
{
    if (server_fd < 0 || group_name == NULL || group_id == NULL) {
        return -1;
    }

    *group_id = 0;

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "GROUP_CREATE %s\r\n", group_name);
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

    int code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &code, body);

    if (code != RESPONSE_CREATION_SUCCESSFUL) {
        return code;
    }

    char *end = NULL;
    long parsed_id = strtol(body, &end, 10);
    if (end == body || *end != '\0' || parsed_id <= 0) {
        return -1;
    }

    *group_id = parsed_id;
    return code;
}

int handle_search_group(int server_fd, const char *keyword, Group **groups, size_t *count)
{
    if (server_fd < 0 || keyword == NULL || groups == NULL || count == NULL) {
        return -1;
    }

    *groups = NULL;
    *count = 0;

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "SEARCH_GROUP %s\r\n", keyword);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    if (send_all(server_fd, request, (size_t)request_length) < 0) {
        return -1;
    }

    char response[BUFFER_SIZE];
    char body[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_SEARCH_GROUP_SUCCESS || body[0] == '\0') {
        return code;
    }

    size_t row_count = 1;
    for (const char *cursor = body; *cursor != '\0'; ++cursor) {
        if (*cursor == '\n') {
            ++row_count;
        }
    }

    Group *result = calloc(row_count, sizeof(*result));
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
        char *owner_text = strtok_r(NULL, "|", &field_save);
        char *created_at = strtok_r(NULL, "|", &field_save);

        if (id_text == NULL || name == NULL || owner_text == NULL || created_at == NULL) {
            free(result);
            return -1;
        }

        result[index].id = strtol(id_text, NULL, 10);
        result[index].owner_id = strtol(owner_text, NULL, 10);
        snprintf(result[index].name, sizeof(result[index].name), "%s", name);
        snprintf(result[index].created_at, sizeof(result[index].created_at), "%s", created_at);
        index += 1;
        row = strtok_r(NULL, "\r\n", &row_save);
    }

    *groups = result;
    *count = index;
    return code;
}

int handle_join_group(int server_fd, long group_id)
{
    if (server_fd < 0 || group_id <= 0) {
        return -1;
    }

    char request[64];
    int length = snprintf(request, sizeof(request), "GROUP_JOIN %ld\r\n", group_id);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_leave_group(int server_fd, long group_id)
{
    if (server_fd < 0 || group_id <= 0) {
        return -1;
    }

    char request[64];
    int length = snprintf(request, sizeof(request), "GROUP_LEAVE %ld\r\n", group_id);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_create_request(int server_fd, long group_id)
{
    if (server_fd < 0 || group_id <= 0) {
        return -1;
    }

    char request[64];
    int length = snprintf(request, sizeof(request), "GROUP_JOIN %ld\r\n", group_id);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_list_requests(int server_fd, long group_id, Request **requests, size_t *count)
{
    if (server_fd < 0 || group_id <= 0 || requests == NULL || count == NULL) {
        return -1;
    }

    *requests = NULL;
    *count = 0;

    char request[64];
    int request_length = snprintf(request, sizeof(request),
                                  "REQUEST_LIST %ld\r\n", group_id);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) {
        return -1;
    }

    if (send_all(server_fd, request, (size_t)request_length) < 0) {
        return -1;
    }

    char response[BUFFER_SIZE];
    char body[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_REQUEST_LISTED || body[0] == '\0') {
        return code;
    }

    size_t row_count = 1;
    for (const char *cursor = body; *cursor != '\0'; ++cursor) {
        if (*cursor == '\n') {
            ++row_count;
        }
    }

    Request *result = calloc(row_count, sizeof(*result));
    if (result == NULL) {
        return -1;
    }

    size_t index = 0;
    char *row_save = NULL;
    char *row = strtok_r(body, "\r\n", &row_save);
    while (row != NULL) {
        char *field_save = NULL;
        char *id_text = strtok_r(row, "|", &field_save);
        char *requester_text = strtok_r(NULL, "|", &field_save);
        char *group_text = strtok_r(NULL, "|", &field_save);
        char *status = strtok_r(NULL, "|", &field_save);
        char *created_at = strtok_r(NULL, "|", &field_save);

        if (id_text == NULL || requester_text == NULL || group_text == NULL ||
            status == NULL || created_at == NULL) {
            free(result);
            return -1;
        }

        result[index].id = strtol(id_text, NULL, 10);
        result[index].requester_id = strtol(requester_text, NULL, 10);
        result[index].group_id = strtol(group_text, NULL, 10);
        snprintf(result[index].status, sizeof(result[index].status), "%s", status);
        snprintf(result[index].created_at, sizeof(result[index].created_at), "%s", created_at);
        index += 1;
        row = strtok_r(NULL, "\r\n", &row_save);
    }

    *requests = result;
    *count = index;
    return code;
}

int handle_process_request(int server_fd, long group_id, long requester_id, const char *action)
{
    if (server_fd < 0 || group_id <= 0 || requester_id <= 0 || action == NULL) {
        return -1;
    }

    char request[128];
    int length = snprintf(request, sizeof(request),
                          "REQUEST_PROCESS %ld %ld %s\r\n",
                          group_id, requester_id, action);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_create_invite(int server_fd, long group_id, long invitee_id)
{
    if (server_fd < 0 || group_id <= 0 || invitee_id <= 0) {
        return -1;
    }

    char request[96];
    int length = snprintf(request, sizeof(request),
                          "INVITE %ld %ld\r\n", group_id, invitee_id);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}

int handle_list_invites(int server_fd, Invite **invites, size_t *count)
{
    if (server_fd < 0 || invites == NULL || count == NULL) {
        return -1;
    }

    *invites = NULL;
    *count = 0;

    const char request[] = "INVITE_LIST\r\n";
    char response[BUFFER_SIZE];
    char body[BUFFER_SIZE];

    if (send_all(server_fd, request, sizeof(request) - 1) < 0) {
        return -1;
    }
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0) {
        return -1;
    }

    int code;
    parse_response(response, strlen(response), &code, body);
    if (code != RESPONSE_INVITE_LISTED || body[0] == '\0') {
        return code;
    }

    size_t row_count = 1;
    for (const char *cursor = body; *cursor != '\0'; ++cursor) {
        if (*cursor == '\n') {
            ++row_count;
        }
    }

    Invite *result = calloc(row_count, sizeof(*result));
    if (result == NULL) {
        return -1;
    }

    size_t index = 0;
    char *row_save = NULL;
    char *row = strtok_r(body, "\r\n", &row_save);
    while (row != NULL) {
        char *field_save = NULL;
        char *id_text = strtok_r(row, "|", &field_save);
        char *group_text = strtok_r(NULL, "|", &field_save);
        char *owner_text = strtok_r(NULL, "|", &field_save);
        char *created_at = strtok_r(NULL, "|", &field_save);

        if (id_text == NULL || group_text == NULL || owner_text == NULL || created_at == NULL) {
            free(result);
            return -1;
        }

        result[index].id = strtol(id_text, NULL, 10);
        result[index].group_id = strtol(group_text, NULL, 10);
        result[index].owner_id = strtol(owner_text, NULL, 10);
        snprintf(result[index].created_at, sizeof(result[index].created_at), "%s", created_at);
        index += 1;
        row = strtok_r(NULL, "\r\n", &row_save);
    }

    *invites = result;
    *count = index;
    return code;
}

int handle_process_invite(int server_fd, long group_id, const char *action)
{
    if (server_fd < 0 || group_id <= 0 || action == NULL) {
        return -1;
    }

    char request[96];
    int length = snprintf(request, sizeof(request),
                          "INVITE_PROCESS %ld %s\r\n", group_id, action);
    if (length < 0 || (size_t)length >= sizeof(request)) {
        return -1;
    }

    return client_exchange(server_fd, request);
}
