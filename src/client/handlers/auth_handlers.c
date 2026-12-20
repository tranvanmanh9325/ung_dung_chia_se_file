#include "auth_handlers.h"
#include "../util/client_utils.h"
#include "../../common/constants.h"

#include <stdio.h>
#include <string.h>

int handle_register(int server_fd, const char *username, const char *password)
{
    if (server_fd < 0 || username == NULL || password == NULL) return -1;

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request), "REGISTER %s %s\r\n", username, password);

    if (send_all(server_fd, request, (size_t)request_length) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    return response_code;
}

int handle_login(int server_fd, const char *username, const char *password)
{
    if (server_fd < 0 || username == NULL || password == NULL) return -1;

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "LOGIN %s %s\r\n", username, password);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) return -1;
    if (send_all(server_fd, request, (size_t)request_length) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    return response_code;
}

int handle_logout(int server_fd)
{
    if (server_fd < 0) return -1;

    const char request[] = "LOGOUT\r\n";
    if (send_all(server_fd, request, sizeof(request) - 1) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    return response_code;
}

int handle_whoami(int server_fd, User *user)
{
    if (server_fd < 0 || user == NULL) return -1;
    *user = (User){0};

    const char request[] = "WHOAMI\r\n";
    if (send_all(server_fd, request, sizeof(request) - 1) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    if (response_code != 213) return response_code;

    char *id_line_end = strstr(body, "\r\n");
    if (id_line_end == NULL) return -1;
    *id_line_end = '\0';
    if (strncmp(body, "ID|", 3) != 0) return -1;

    char *id_end = NULL;
    long id = strtol(body + 3, &id_end, 10);
    if (id_end == body + 3 || *id_end != '\0' || id <= 0) return -1;

    char *name_line = id_line_end + 2;
    if (strncmp(name_line, "Name|", 5) != 0) return -1;
    char *name = name_line + 5;
    size_t name_length = strcspn(name, "\r\n");
    if (name_length == 0 || name_length >= sizeof(user->name)) return -1;

    user->id = id;
    name[name_length] = '\0';
    strcpy(user->name, name);
    return response_code;
}

int handle_change_username(int server_fd, const char *new_username, char *updated_username, size_t updated_username_size)
{
    if (server_fd < 0 || new_username == NULL || updated_username == NULL ||
        updated_username_size == 0) return -1;
    updated_username[0] = '\0';

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "CHANGE_USERNAME %s\r\n", new_username);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) return -1;
    if (send_all(server_fd, request, (size_t)request_length) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    if (response_code != 214) return response_code;

    size_t name_length = strlen(body);
    if (name_length == 0 || name_length >= updated_username_size) return -1;
    strcpy(updated_username, body);
    return response_code;
}

int handle_change_password(int server_fd, const char *old_password, const char *new_password)
{
    if (server_fd < 0 || old_password == NULL || new_password == NULL) return -1;

    char request[BUFFER_SIZE];
    int request_length = snprintf(request, sizeof(request),
                                  "CHANGE_PASSWORD %s %s\r\n",
                                  old_password, new_password);
    if (request_length < 0 || (size_t)request_length >= sizeof(request)) return -1;
    if (send_all(server_fd, request, (size_t)request_length) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    return response_code;
}

int handle_quit(int server_fd)
{
    if (server_fd < 0) return -1;

    const char request[] = "QUIT\r\n";
    if (send_all(server_fd, request, sizeof(request) - 1) < 0) return -1;

    char response[BUFFER_SIZE];
    if (recv_until_terminator(server_fd, response, sizeof(response), "\r\n\r\n") < 0)
        return -1;

    int response_code;
    char body[BUFFER_SIZE];
    parse_response(response, strlen(response), &response_code, body);
    return response_code;
}
