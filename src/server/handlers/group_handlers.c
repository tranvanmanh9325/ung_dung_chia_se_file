#define _POSIX_C_SOURCE 200809L
#include "client_handler.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "../../common/net_io.h"
#include "../db/repository/group_repo.h"
#include "../db/repository/invite_repo.h"
#include "../db/repository/request_repo.h"
#include "../db/repository/user_repo.h"
#include "../util/authz.h"
#include "../util/logger.h"
#include "../util/server_utils.h"

static int parse_action_word(const char *arg, const char **out_status)
{
    if (arg == NULL || out_status == NULL) {
        return -1;
    }
    if (strcasecmp(arg, "ACCEPT") == 0 || strcasecmp(arg, "ACCEPTED") == 0) {
        *out_status = "ACCEPTED";
        return 0;
    }
    if (strcasecmp(arg, "REJECT") == 0 || strcasecmp(arg, "REJECTED") == 0) {
        *out_status = "REJECTED";
        return 0;
    }
    return -1;
}

int handle_group_create(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc == 0) {
        return reply_and_log(s, LOG_WARN, "GROUP_CREATE", 0, 0,
                             RESP_GROUP_NAME_MISSING, "Group Name Missing", NULL);
    }
    if (cmd->argc != 1) {
        return net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL), 0;
    }

    const char *name = cmd->argv[0];
    if (strlen(name) >= 64 || !authz_is_safe_name(name)) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", "Invalid group name");
        return 0;
    }

    /* Tao nhom trong DB va tao thu muc luu tru vat ly root/<group_id> */
    long gid = create_group(ctx->db, name, s->user_id);
    if (gid <= 0) {
        return reply_and_log(s, LOG_ERROR, "GROUP_CREATE", 0, 0,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }

    char disk_dir[1024];
    if (fs_build_group_root_disk_path(ctx->storage_root, gid, disk_dir, sizeof(disk_dir)) != 0 ||
        fs_mkdir_p(disk_dir) != 0) {
        delete_group(ctx->db, gid, s->user_id);
        return reply_and_log(s, LOG_ERROR, "GROUP_CREATE", gid, gid,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }

    char data[600];
    snprintf(data, sizeof(data), "id=%ld name=%s", gid, name);
    return reply_and_log(s, LOG_INFO, "GROUP_CREATE", gid, gid,
                         RESP_GROUP_CREATED, "Creation Successful", data);
}

int handle_group_list(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    bool list_all = false;
    if (cmd->argc == 1 && strcasecmp(cmd->argv[0], "ALL") == 0) {
        list_all = true;
    } else if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    Group *groups = NULL;
    int count = 0;
    int rc = list_all ? list_all_groups(ctx->db, &groups, &count)
                      : list_groups_of_user(ctx->db, s->user_id, &groups, &count);
    if (rc != 0) {
        return reply_and_log(s, LOG_ERROR, "GROUP_LIST", 0, 0,
                             RESP_SERVER_ERROR, "Server Error", NULL);
    }

    ListBuilder lb;
    list_builder_init(&lb, count, s->pasv_listen_fd < 0);

    for (int i = 0; i < count; ++i) {
        const char *role = "MEMBER";
        if (groups[i].owner_id == s->user_id) {
            role = "OWNER";
        } else if (list_all) {
            bool is_mem = false;
            if (check_group_member(ctx->db, groups[i].id, s->user_id, &is_mem) == 0 && !is_mem) {
                role = "NOT_JOINED";
            }
        }

        char line[256], item[160];
        snprintf(line, sizeof(line), "%ld|%s|%s|%ld\n",
                 groups[i].id, groups[i].name, role, groups[i].owner_id);
        snprintf(item, sizeof(item), "%ld:%s(%s)", groups[i].id, groups[i].name, role);
        if (list_builder_add(&lb, line, item) != 0) {
            list_builder_free(&lb);
            free(groups);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    }

    send_list_over_data_or_inline(s, RESP_GROUP_LISTED, "Group Listed", &lb);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "GROUP_LIST", 0, (long)count,
               RESP_GROUP_LISTED, list_all ? "Listed all groups" : "Listed joined groups");

    list_builder_free(&lb);
    free(groups);
    return 0;
}

int handle_group_info(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0;
    if (cmd->argc != 1 || parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    Group g;
    bool found = false;
    if (get_group_by_id(ctx->db, gid, &g, &found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }

    char data[512];
    snprintf(data, sizeof(data), "id=%ld name=%s owner_id=%ld dir=%s",
             g.id, g.name, g.owner_id, g.dir_path);
    return reply_and_log(s, LOG_INFO, "GROUP_INFO", g.id, g.id,
                         RESP_GROUP_INFO_OK, "Group Information Retrieved", data);
}

int handle_group_select(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc != 1) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    long gid = 0;
    if (parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }

    int err_code = 0;
    const char *err_msg = NULL;
    if (authz_check_group_permission(ctx->db, s, gid, AUTHZ_GROUP_MEMBER, false,
                                     &err_code, &err_msg) != 0) {
        net_send_response(s->control_fd, err_code, err_msg, NULL);
        return 0;
    }

    Group g;
    bool found = false;
    if (get_group_by_id(ctx->db, gid, &g, &found) != 0 || !found) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }

    /* Chuyen session sang nhom moi va reset ve thu muc goc "/" */
    s->current_group_id = gid;
    s->current_entry_id = 0;
    snprintf(s->current_directory, sizeof(s->current_directory), "/");

    char data[256];
    snprintf(data, sizeof(data), "id=%ld name=%s", g.id, g.name);
    return reply_and_log(s, LOG_INFO, "GROUP_SELECT", gid, gid,
                         RESP_GROUP_SELECTED, "Group Selected", data);
}

int handle_member_list(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0;
    if (cmd->argc != 1 || parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    User *members = NULL;
    int count = 0;
    if (list_group_members(ctx->db, gid, &members, &count) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    ListBuilder lb;
    list_builder_init(&lb, count, s->pasv_listen_fd < 0);

    for (int i = 0; i < count; ++i) {
        const char *role = members[i].is_owner ? "OWNER" : "MEMBER";
        char line[256], item[160];
        snprintf(line, sizeof(line), "%ld|%s|%s\n", members[i].id, members[i].name, role);
        snprintf(item, sizeof(item), "%ld:%s(%s)", members[i].id, members[i].name, role);
        if (list_builder_add(&lb, line, item) != 0) {
            list_builder_free(&lb);
            free(members);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    }

    send_list_over_data_or_inline(s, RESP_MEMBER_LISTED, "Member Listed", &lb);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "MEMBER_LIST", gid, (long)count,
               RESP_MEMBER_LISTED, "Listed group members");

    list_builder_free(&lb);
    free(members);
    return 0;
}

int handle_group_join(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc < 1 || cmd->argc > 2) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    long gid = 0;
    if (parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }

    bool exists = false, is_member = false, req_exists = false;
    if (check_group_exists(ctx->db, gid, &exists) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!exists) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }
    if (check_group_member(ctx->db, gid, s->user_id, &is_member) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (is_member) {
        net_send_response(s->control_fd, RESP_GROUP_ALREADY_JOINED, "Group Already Joined", NULL);
        return 0;
    }
    if (check_pending_request_exists(ctx->db, gid, s->user_id, &req_exists) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (req_exists) {
        net_send_response(s->control_fd, RESP_GROUP_REQUEST_EXISTED, "Group Request Existed", NULL);
        return 0;
    }

    long req_id = 0;
    const char *msg = (cmd->argc == 2) ? cmd->argv[1] : "";
    if (create_join_request(ctx->db, gid, s->user_id, msg, &req_id) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[128];
    snprintf(data, sizeof(data), "id=%ld group_id=%ld", req_id, gid);
    return reply_and_log(s, LOG_INFO, "GROUP_JOIN", gid, req_id,
                         RESP_REQUEST_SENT, "Request Sent", data);
}

int handle_request_list(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0;
    if (cmd->argc != 1 || parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    Request *reqs = NULL;
    int count = 0;
    if (list_pending_requests(ctx->db, gid, &reqs, &count) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    ListBuilder lb;
    list_builder_init(&lb, count, s->pasv_listen_fd < 0);

    for (int i = 0; i < count; ++i) {
        char line[320], item[160];
        snprintf(line, sizeof(line), "%ld|%ld|%s|%s\n",
                 reqs[i].id, reqs[i].requester_id, reqs[i].requester_name, reqs[i].created_at);
        snprintf(item, sizeof(item), "%ld:%s(req_id=%ld)",
                 reqs[i].requester_id, reqs[i].requester_name, reqs[i].id);
        if (list_builder_add(&lb, line, item) != 0) {
            list_builder_free(&lb);
            free(reqs);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    }

    send_list_over_data_or_inline(s, RESP_REQUEST_LISTED, "Request Listed", &lb);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "REQUEST_LIST", gid, (long)count,
               RESP_REQUEST_LISTED, "Listed pending join requests");

    list_builder_free(&lb);
    free(reqs);
    return 0;
}

int handle_request_process(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0, req_uid = 0;
    const char *status = NULL;
    if (cmd->argc != 3 ||
        parse_id_arg(cmd->argv[0], false, &gid) != 0 ||
        parse_id_arg(cmd->argv[1], false, &req_uid) != 0 ||
        parse_action_word(cmd->argv[2], &status) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    bool found = false;
    if (process_join_request(ctx->db, gid, req_uid, status, &found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_GROUP_REQUEST_NOT_FOUND, "Group Request Not Found", NULL);
        return 0;
    }

    char data[128];
    snprintf(data, sizeof(data), "group_id=%ld user_id=%ld status=%s", gid, req_uid, status);
    return reply_and_log(s, LOG_INFO, "REQUEST_PROCESS", gid, req_uid,
                         RESP_REQUEST_PROCESSED, "Request Processed", data);
}

int handle_invite(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0, invitee_id = 0;
    if (cmd->argc != 2 ||
        parse_id_arg(cmd->argv[0], false, &gid) != 0 ||
        parse_id_arg(cmd->argv[1], false, &invitee_id) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    if (invitee_id == s->user_id) {
        net_send_response(s->control_fd, RESP_CANNOT_INVITE_SELF, "Cannot Invite Self", NULL);
        return 0;
    }

    User target;
    bool user_found = false, is_member = false, inv_exists = false;
    if (get_user_by_id(ctx->db, invitee_id, &target, &user_found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!user_found) {
        net_send_response(s->control_fd, RESP_GROUP_MEMBER_NOT_FOUND, "Group Member Not Found", "Target user not found");
        return 0;
    }
    if (check_group_member(ctx->db, gid, invitee_id, &is_member) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (is_member) {
        net_send_response(s->control_fd, RESP_GROUP_ALREADY_JOINED, "Group Already Joined", NULL);
        return 0;
    }
    if (check_pending_invite_exists(ctx->db, gid, invitee_id, &inv_exists) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (inv_exists) {
        net_send_response(s->control_fd, RESP_GROUP_INVITE_EXISTED, "Group Invite Existed", NULL);
        return 0;
    }

    long inv_id = 0;
    if (create_group_invite(ctx->db, gid, s->user_id, invitee_id, &inv_id) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    char data[128];
    snprintf(data, sizeof(data), "id=%ld group_id=%ld user_id=%ld", inv_id, gid, invitee_id);
    return reply_and_log(s, LOG_INFO, "INVITE", gid, invitee_id,
                         RESP_INVITE_SENT, "Invite Sent", data);
}

int handle_invite_list(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    if (cmd->argc != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    Invite *invites = NULL;
    int count = 0;
    if (list_pending_invites(ctx->db, s->user_id, &invites, &count) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }

    ListBuilder lb;
    list_builder_init(&lb, count, s->pasv_listen_fd < 0);

    for (int i = 0; i < count; ++i) {
        char line[384], item[192];
        snprintf(line, sizeof(line), "%ld|%ld|%s|%ld|%s|%s\n",
                 invites[i].id, invites[i].group_id, invites[i].group_name,
                 invites[i].owner_id, invites[i].owner_name, invites[i].created_at);
        snprintf(item, sizeof(item), "group=%ld:%s(by=%s)",
                 invites[i].group_id, invites[i].group_name, invites[i].owner_name);
        if (list_builder_add(&lb, line, item) != 0) {
            list_builder_free(&lb);
            free(invites);
            net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
            return 0;
        }
    }

    send_list_over_data_or_inline(s, RESP_INVITE_LISTED, "Invite Listed", &lb);
    logger_log(LOG_INFO, s->client_addr, s->user_id, "INVITE_LIST", 0, (long)count,
               RESP_INVITE_LISTED, "Listed pending invites");

    list_builder_free(&lb);
    free(invites);
    return 0;
}

int handle_invite_process(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0;
    const char *status = NULL;
    if (cmd->argc != 2 ||
        parse_id_arg(cmd->argv[0], false, &gid) != 0 ||
        parse_action_word(cmd->argv[1], &status) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    bool exists = false, found = false;
    if (check_group_exists(ctx->db, gid, &exists) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!exists) {
        net_send_response(s->control_fd, RESP_GROUP_NOT_FOUND, "Group Not Found", NULL);
        return 0;
    }
    if (process_group_invite(ctx->db, gid, s->user_id, status, &found) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!found) {
        net_send_response(s->control_fd, RESP_GROUP_INVITE_NOT_FOUND, "Group Invite Not Found", NULL);
        return 0;
    }

    char data[128];
    snprintf(data, sizeof(data), "group_id=%ld status=%s", gid, status);
    return reply_and_log(s, LOG_INFO, "INVITE_PROCESS", gid, s->user_id,
                         RESP_INVITE_PROCESSED, "Invite Processed", data);
}

int handle_group_leave(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0;
    if (cmd->argc != 1 || parse_id_arg(cmd->argv[0], false, &gid) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    bool is_owner = false, removed = false;
    if (check_group_owner(ctx->db, gid, s->user_id, &is_owner) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (is_owner) {
        net_send_response(s->control_fd, RESP_CANNOT_LEAVE_OWNED_GROUP, "Cannot Leave Owned Group", NULL);
        return 0;
    }
    if (remove_member_from_group(ctx->db, gid, s->user_id, &removed) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!removed) {
        net_send_response(s->control_fd, RESP_GROUP_ACCESS_DENIED, "Group Access Denied", NULL);
        return 0;
    }

    if (s->current_group_id == gid) {
        s->current_group_id = 0;
        s->current_entry_id = 0;
        snprintf(s->current_directory, sizeof(s->current_directory), "/");
    }

    return reply_and_log(s, LOG_INFO, "GROUP_LEAVE", gid, s->user_id,
                         RESP_GROUP_LEFT, "Group Left", NULL);
}

int handle_group_remove(ServerContext *ctx, Session *s, const proto_command_t *cmd)
{
    long gid = 0, target_uid = 0;
    if (cmd->argc != 2 ||
        parse_id_arg(cmd->argv[0], false, &gid) != 0 ||
        parse_id_arg(cmd->argv[1], false, &target_uid) != 0) {
        net_send_response(s->control_fd, RESP_INVALID_SYNTAX, "Invalid Syntax", NULL);
        return 0;
    }

    if (target_uid == s->user_id) {
        net_send_response(s->control_fd, RESP_CANNOT_REMOVE_SELF, "Cannot Remove Self", NULL);
        return 0;
    }

    bool target_is_owner = false, removed = false;
    if (check_group_owner(ctx->db, gid, target_uid, &target_is_owner) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (target_is_owner) {
        net_send_response(s->control_fd, RESP_CANNOT_REMOVE_OWNER, "Cannot Remove Owner", NULL);
        return 0;
    }
    if (remove_member_from_group(ctx->db, gid, target_uid, &removed) != 0) {
        net_send_response(s->control_fd, RESP_SERVER_ERROR, "Server Error", NULL);
        return 0;
    }
    if (!removed) {
        net_send_response(s->control_fd, RESP_GROUP_MEMBER_NOT_FOUND, "Group Member Not Found", NULL);
        return 0;
    }

    /* Neu thanh vien bi xoa dang online trong nhom nay thi xoa trang thai nhom hien tai */
    session_clear_group_for_user(ctx->sessions, target_uid, gid);

    char data[128];
    snprintf(data, sizeof(data), "group_id=%ld user_id=%ld", gid, target_uid);
    return reply_and_log(s, LOG_INFO, "GROUP_REMOVE", gid, target_uid,
                         RESP_MEMBER_REMOVED, "Member Removed", data);
}
