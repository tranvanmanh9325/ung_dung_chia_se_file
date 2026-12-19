#include "client_handler.h"

#include <stdio.h>
#include <stdlib.h>

#include "../../common/protocol.h"

int client_handle_group_create(ClientSession *sess)
{
    char name[128], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group name: ", name, sizeof(name))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_CREATE %s\r\n", name);
    return client_exec_simple(sess, cmd);
}

int client_handle_group_list(ClientSession *sess, bool all_groups)
{
    return client_run_pasv_list(sess, all_groups ? "GROUP_LIST ALL\r\n" : "GROUP_LIST\r\n", NULL);
}

int client_handle_group_select(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_SELECT %s\r\n", gid);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    if (client_parse_code(resp) == RESP_GROUP_SELECTED) {
        sess->current_group_id = atol(gid);
        sess->current_entry_id = 0;
        snprintf(sess->current_dir, sizeof(sess->current_dir), "/");
    }
    return 0;
}

int client_handle_group_info(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_INFO %s\r\n", gid);
    return client_exec_simple(sess, cmd);
}

int client_handle_member_list(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "MEMBER_LIST %s\r\n", gid);
    return client_run_pasv_list(sess, cmd, NULL);
}

int client_handle_group_join(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID to join: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_JOIN %s\r\n", gid);
    return client_exec_simple(sess, cmd);
}

int client_handle_request_list(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "REQUEST_LIST %s\r\n", gid);
    return client_run_pasv_list(sess, cmd, NULL);
}

int client_handle_request_process(ClientSession *sess)
{
    char gid[32], uid[32], action[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid)) ||
        !client_prompt("Requester User ID: ", uid, sizeof(uid)) ||
        !client_prompt("Action (ACCEPT/REJECT): ", action, sizeof(action))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "REQUEST_PROCESS %s %s %s\r\n", gid, uid, action);
    return client_exec_simple(sess, cmd);
}

int client_handle_invite(ClientSession *sess)
{
    char gid[32], uid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid)) ||
        !client_prompt("Invitee User ID: ", uid, sizeof(uid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "INVITE %s %s\r\n", gid, uid);
    return client_exec_simple(sess, cmd);
}

int client_handle_invite_list(ClientSession *sess)
{
    return client_run_pasv_list(sess, "INVITE_LIST\r\n", NULL);
}

int client_handle_invite_process(ClientSession *sess)
{
    char gid[32], action[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid)) ||
        !client_prompt("Action (ACCEPT/REJECT): ", action, sizeof(action))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "INVITE_PROCESS %s %s\r\n", gid, action);
    return client_exec_simple(sess, cmd);
}

int client_handle_group_leave(ClientSession *sess)
{
    char gid[32], cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID to leave: ", gid, sizeof(gid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_LEAVE %s\r\n", gid);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    if (client_parse_code(resp) == RESP_GROUP_LEFT && sess->current_group_id == atol(gid)) {
        sess->current_group_id = 0;
        sess->current_entry_id = 0;
        snprintf(sess->current_dir, sizeof(sess->current_dir), "/");
    }
    return 0;
}

int client_handle_group_remove(ClientSession *sess)
{
    char gid[32], uid[32], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Group ID: ", gid, sizeof(gid)) ||
        !client_prompt("Member User ID to remove: ", uid, sizeof(uid))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "GROUP_REMOVE %s %s\r\n", gid, uid);
    return client_exec_simple(sess, cmd);
}
