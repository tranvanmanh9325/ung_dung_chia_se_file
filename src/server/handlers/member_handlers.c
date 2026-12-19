#include "fs_commands.h"
#include "../db/repository/group_repo.h"
#include "../util/fs_utils.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *remove_member(PGconn *conn, long user, long group, long target)
{
    const char *error = "500 Server Error";
    bool ok;
    if (!user) return "515 User Not Authenticated";
    if (group <= 0 || target <= 0) return error;
    if (check_group_exists(conn, group, &ok) < 0) return error;
    if (!ok) return "551 Group Not Found";
    if (check_group_owner(conn, group, user, &ok) < 0) return error;
    if (!ok) return "516 Not Group Owner";
    if (check_group_member(conn, group, target, &ok) < 0) return error;
    if (!ok) return "519 Group Member Not Found";
    if (check_group_owner(conn, group, target, &ok) < 0) return error;
    if (ok) return "521 Cannot Remove Owner";
    if (remove_user_from_group(conn, target, group) < 0) return error;
    return "228 Member Removed";
}

void handle_remove_member(int fd, Session **head, long group, long target,
                          PGconn *conn, pthread_mutex_t *mutex)
{
    long user = fs_user(head, fd, mutex);
    const char *reply = remove_member(conn, user, group, target);
    fs_send_status(fd, reply);
    fs_log(user, "GROUP_REMOVE", target, group, (int)strtol(reply, NULL, 10));
}

int try_dispatch_member_cmd(int fd, Session **head, PGconn *conn, pthread_mutex_t *mutex,
                            const char *command, const char *line)
{
    if (strcmp(command, "GROUP_REMOVE") != 0) return 0;
    char group[32], user[32], extra;
    if (sscanf(line, "%*31s %31s %31s %c", group, user, &extra) != 2) {
        fs_send_status(fd, "500 Server Error");
    } else {
        handle_remove_member(fd, head, fs_read_id(group), fs_read_id(user), conn, mutex);
    }
    return 1;
}
