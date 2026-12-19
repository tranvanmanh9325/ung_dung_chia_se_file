#include "client_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../common/protocol.h"

int client_handle_pwd(ClientSession *sess)
{
    return client_exec_simple(sess, "PWD\r\n");
}

int client_handle_cwd(ClientSession *sess)
{
    char did[32], cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Directory ID (0 for group root): ", did, sizeof(did))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "CWD %s\r\n", did);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    if (client_parse_code(resp) == RESP_DIR_CHANGED) {
        sess->current_entry_id = atol(did);
        const char *p = strstr(resp, "Directory Changed ");
        if (p != NULL) {
            snprintf(sess->current_dir, sizeof(sess->current_dir), "%s", p + 18);
        }
    }
    return 0;
}

int client_handle_list(ClientSession *sess, const char *opt_dir_id)
{
    char cmd[PROTO_MAX_LINE_LEN];
    if (opt_dir_id != NULL && opt_dir_id[0] != '\0') {
        snprintf(cmd, sizeof(cmd), "LIST %s\r\n", opt_dir_id);
    } else {
        snprintf(cmd, sizeof(cmd), "LIST\r\n");
    }
    return client_run_pasv_list(sess, cmd, "ID | TYPE | NAME | SIZE | UPLOADER_ID | UPLOADED_AT");
}

int client_handle_mkdir(ClientSession *sess)
{
    char pid[32], name[256], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Parent Directory ID (0 for root, empty for current): ", pid, sizeof(pid)) ||
        !client_prompt("New Directory Name: ", name, sizeof(name))) {
        return 1;
    }
    if (pid[0] == '\0') {
        snprintf(cmd, sizeof(cmd), "MKDIR %s\r\n", name);
    } else {
        snprintf(cmd, sizeof(cmd), "MKDIR %s %s\r\n", pid, name);
    }
    return client_exec_simple(sess, cmd);
}

int client_handle_rename_dir(ClientSession *sess)
{
    char did[32], name[256], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Directory ID: ", did, sizeof(did)) ||
        !client_prompt("New Directory Name: ", name, sizeof(name))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "RENAME_DIR %s %s\r\n", did, name);
    return client_exec_simple(sess, cmd);
}

int client_handle_rmdir(ClientSession *sess)
{
    char did[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Directory ID to delete: ", did, sizeof(did))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "RMDIR %s\r\n", did);
    return client_exec_simple(sess, cmd);
}

int client_handle_copy_dir(ClientSession *sess)
{
    char src[32], dst[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Source Directory ID: ", src, sizeof(src)) ||
        !client_prompt("Destination Parent Directory ID (0 for root): ", dst, sizeof(dst))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "COPY_DIR %s %s\r\n", src, dst);
    return client_exec_simple(sess, cmd);
}

int client_handle_move_dir(ClientSession *sess)
{
    char src[32], dst[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Source Directory ID: ", src, sizeof(src)) ||
        !client_prompt("Destination Parent Directory ID (0 for root): ", dst, sizeof(dst))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "MOVE_DIR %s %s\r\n", src, dst);
    return client_exec_simple(sess, cmd);
}
