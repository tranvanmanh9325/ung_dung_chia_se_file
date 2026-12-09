#ifndef GROUP_REPO_H
#define GROUP_REPO_H

#include <stdbool.h>
#include "models.h"
#include <pthread.h>

long create_group(PGconn *conn, const char* group_name, long owner_id); // Returns the new group's ID
int delete_group(PGconn *conn, long group_id, long owner_id);
int get_all_group_members(PGconn *conn, long group_id, User **members);
int get_all_groups_of_user(PGconn *conn, long user_id, Group **groups);
int get_all_pending_requests(PGconn *conn, long group_id, Request **requests);
int process_request(PGconn *conn, long request_id, const char *action);
int remove_user_from_group(PGconn *conn, long user_id, long group_id);

/* Cac ham kiem tra quyen truy cap cho tang authz */
int check_group_exists(PGconn *conn, long group_id, bool *exists);
int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member);
int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner);

#endif /* GROUP_REPO_H */
