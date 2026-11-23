#ifndef FILESHARE_PROTOCOL_H
#define FILESHARE_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>

#define PROTO_DEFAULT_PORT     2121
#define PROTO_MAX_LINE_LEN     4096
#define PROTO_MAX_ARGS         8
#define PROTO_ARG_MAX_LEN      512
#define PROTO_DATA_CHUNK_SIZE  65536

typedef enum {
    /* General */
    RESP_CONN_OK             = 200,
    RESP_DISCONNECTED        = 201,
    RESP_SERVER_ERROR        = 500,
    RESP_BAD_COMMAND         = 501,
    RESP_INVALID_SYNTAX      = 502,
    RESP_INVALID_USERNAME    = 503,
    RESP_INVALID_PASSWORD    = 504,
    RESP_NOT_IMPLEMENTED     = 505,

    /* Auth & Account Management */
    RESP_REGISTER_OK         = 210,
    RESP_LOGIN_OK            = 211,
    RESP_LOGOUT_OK           = 212,
    RESP_PROFILE_OK          = 213,
    RESP_PASSWORD_CHANGED    = 214,
    RESP_USER_EXISTED        = 510,
    RESP_AUTH_FAILED         = 511,
    RESP_USERNAME_MISSING    = 512,
    RESP_PASSWORD_MISSING    = 513,
    RESP_ALREADY_AUTH        = 514,

    /* Passive & Connection Control */
    RESP_PASV_OK             = 227,
    RESP_CONN_LIMIT          = 405,

    /* Session */
    RESP_SESSION_EXPIRED     = 450,
    RESP_SESSION_NOT_FOUND   = 451,
    RESP_SESSION_INVALID     = 452,

    /* Access Control (Groups & Files) */
    RESP_GROUP_NOT_FOUND     = 511,
    RESP_GROUP_ACCESS_DENIED = 515,
    RESP_NOT_GROUP_OWNER     = 516,
    RESP_FILE_ACCESS_DENIED  = 533,
    RESP_DIR_ACCESS_DENIED   = 534,
    RESP_FILE_NOT_GROUP_OWNER = 535
} proto_status_t;

typedef struct {
    char cmd[32];
    int argc;
    char argv[PROTO_MAX_ARGS][PROTO_ARG_MAX_LEN];
} proto_command_t;

/**
 * Phan tich mot dong lenh "COMMAND arg1 arg2 ..." thanh proto_command_t.
 * Chuyen cmd sang chu hoa; tra ve 0 neu hop le, -1 neu rong hoac loi cu phap.
 */
int proto_parse_line(const char *line, proto_command_t *out_cmd);

/**
 * Dinh dang response "CODE MESSAGE\r\n" hoac "CODE MESSAGE DATA\r\n".
 * Tra ve so byte da ghi (khong tinh '\0'), hoac -1 neu buffer khong du.
 */
int proto_format_response(char *buf,
                          size_t buf_size,
                          int code,
                          const char *message,
                          const char *data);

/**
 * Kiem tra username hop le: do dai 3..63, chi gom chu cai, so, '_', '-', '.'.
 */
bool proto_is_valid_username(const char *name);

/**
 * Kiem tra mat khau hop le: do dai 6..128, khong chua khoang trang hoac ky tu dieu khien.
 */
bool proto_is_valid_password(const char *pw);

#endif /* FILESHARE_PROTOCOL_H */
