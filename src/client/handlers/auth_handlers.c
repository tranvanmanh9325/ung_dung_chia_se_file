#include "client_handler.h"

#include <stdio.h>
#include <string.h>

#include "../../common/protocol.h"

static void sync_session_from_whoami(ClientSession *sess, const char *resp)
{
    long uid = 0, gid = 0, eid = 0;
    char name[65] = {0}, dir[1024] = {0};
    const char *p = strstr(resp, "id=");
    if (p != NULL && sscanf(p, "id=%ld name=%64s group=%ld entry=%ld dir=%1023s",
                            &uid, name, &gid, &eid, dir) >= 4) {
        sess->user_id = uid;
        snprintf(sess->username, sizeof(sess->username), "%s", name);
        sess->logged_in = true;
        sess->current_group_id = gid;
        sess->current_entry_id = eid;
        if (dir[0] != '\0') {
            snprintf(sess->current_dir, sizeof(sess->current_dir), "%s", dir);
        }
    }
}

int client_handle_register(ClientSession *sess)
{
    char u[128], p[256], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Username: ", u, sizeof(u)) ||
        !client_prompt("Password: ", p, sizeof(p))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "REGISTER %s %s\r\n", u, p);
    return client_exec_simple(sess, cmd);
}

int client_handle_login(ClientSession *sess)
{
    char u[128], p[256], cmd[PROTO_MAX_LINE_LEN], resp[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Username: ", u, sizeof(u)) ||
        !client_prompt("Password: ", p, sizeof(p))) {
        return 1;
    }

    snprintf(cmd, sizeof(cmd), "LOGIN %s %s\r\n", u, p);
    if (client_send_and_read(sess, cmd, resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);

    if (client_parse_code(resp) == RESP_LOGIN_OK) {
        sess->logged_in = true;
        snprintf(sess->username, sizeof(sess->username), "%.64s", u);
        if (client_send_and_read(sess, "WHOAMI\r\n", resp, sizeof(resp)) > 0 &&
            client_parse_code(resp) == RESP_PROFILE_OK) {
            sync_session_from_whoami(sess, resp);
        }
    }
    return 0;
}

int client_handle_logout(ClientSession *sess)
{
    char resp[PROTO_MAX_LINE_LEN];
    if (client_send_and_read(sess, "LOGOUT\r\n", resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    if (client_parse_code(resp) == RESP_LOGOUT_OK) {
        sess->logged_in = false;
        sess->user_id = 0;
        sess->username[0] = '\0';
        sess->current_group_id = 0;
        sess->current_entry_id = 0;
        snprintf(sess->current_dir, sizeof(sess->current_dir), "/");
    }
    return 0;
}

int client_handle_whoami(ClientSession *sess)
{
    char resp[PROTO_MAX_LINE_LEN];
    if (client_send_and_read(sess, "WHOAMI\r\n", resp, sizeof(resp)) <= 0) {
        return 1;
    }
    printf("<< %s\n", resp);
    if (client_parse_code(resp) == RESP_PROFILE_OK) {
        sync_session_from_whoami(sess, resp);
    }
    return 0;
}

int client_handle_change_password(ClientSession *sess)
{
    char old_p[256], new_p[256], cmd[PROTO_MAX_LINE_LEN];
    if (!client_prompt("Old password: ", old_p, sizeof(old_p)) ||
        !client_prompt("New password: ", new_p, sizeof(new_p))) {
        return 1;
    }
    snprintf(cmd, sizeof(cmd), "CHANGE_PASSWORD %s %s\r\n", old_p, new_p);
    return client_exec_simple(sess, cmd);
}

int client_handle_quit(ClientSession *sess)
{
    (void)client_exec_simple(sess, "QUIT\r\n");
    return 1;
}
