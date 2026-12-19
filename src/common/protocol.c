#include "protocol.h"

#include <ctype.h>
#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool is_ws(char c)
{
    return c == ' ' || c == '\t';
}

int proto_parse_line(const char *line, proto_command_t *out_cmd)
{
    if (line == NULL || out_cmd == NULL) {
        return -1;
    }

    memset(out_cmd, 0, sizeof(*out_cmd));

    /* Kiem tra khong chua ky tu dieu khien gay loi dong */
    for (size_t i = 0; line[i] != '\0'; ++i) {
        unsigned char c = (unsigned char)line[i];
        if ((c < 0x20 && c != '\t') || c == 0x7F) {
            return -1;
        }
    }

    const char *p = line;
    while (*p != '\0' && is_ws(*p)) {
        ++p;
    }
    if (*p == '\0') {
        return -1;
    }

    /* Doc ten lenh va chuyen sang chu hoa */
    size_t cmd_len = 0;
    while (*p != '\0' && !is_ws(*p)) {
        if (cmd_len + 1 >= sizeof(out_cmd->cmd)) {
            return -1;
        }
        out_cmd->cmd[cmd_len++] = (char)toupper((unsigned char)*p);
        ++p;
    }
    out_cmd->cmd[cmd_len] = '\0';

    /* Doc cac tham so tiep theo */
    while (*p != '\0') {
        while (*p != '\0' && is_ws(*p)) {
            ++p;
        }
        if (*p == '\0') {
            break;
        }
        if (out_cmd->argc >= PROTO_MAX_ARGS) {
            return -1;
        }

        size_t arg_len = 0;
        while (*p != '\0' && !is_ws(*p)) {
            if (arg_len + 1 >= PROTO_ARG_MAX_LEN) {
                return -1;
            }
            out_cmd->argv[out_cmd->argc][arg_len++] = *p;
            ++p;
        }
        out_cmd->argv[out_cmd->argc][arg_len] = '\0';
        out_cmd->argc++;
    }

    return 0;
}

int proto_format_response(char *buf,
                          size_t buf_size,
                          int code,
                          const char *message,
                          const char *data)
{
    if (buf == NULL || buf_size == 0 || message == NULL) {
        return -1;
    }

    int written;
    if (data != NULL && data[0] != '\0') {
        written = snprintf(buf, buf_size, "%d %s %s\r\n", code, message, data);
    } else {
        written = snprintf(buf, buf_size, "%d %s\r\n", code, message);
    }

    if (written < 0 || (size_t)written >= buf_size) {
        return -1;
    }
    return written;
}

bool proto_is_valid_username(const char *name)
{
    if (name == NULL) {
        return false;
    }
    size_t len = strlen(name);
    if (len < 3 || len >= 64) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (!isalnum(c) && c != '_' && c != '-' && c != '.') {
            return false;
        }
    }
    return true;
}

bool proto_is_valid_password(const char *pw)
{
    if (pw == NULL) {
        return false;
    }
    size_t len = strlen(pw);
    if (len < 6 || len > 128) {
        return false;
    }
    for (size_t i = 0; i < len; ++i) {
        unsigned char c = (unsigned char)pw[i];
        if (isspace(c) || iscntrl(c)) {
            return false;
        }
    }
    return true;
}

int proto_parse_int64(const char *str, int64_t *out_val)
{
    if (str == NULL || str[0] == '\0' || out_val == NULL) {
        return -1;
    }
    for (size_t i = 0; str[i] != '\0'; ++i) {
        if (!isdigit((unsigned char)str[i])) {
            return -1;
        }
    }
    errno = 0;
    char *end = NULL;
    long long v = strtoll(str, &end, 10);
    if (errno == ERANGE || end == NULL || *end != '\0' || v < 0) {
        return -1;
    }
    *out_val = (int64_t)v;
    return 0;
}
