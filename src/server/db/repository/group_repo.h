#ifndef GROUP_REPO_H
#define GROUP_REPO_H

#include <stdbool.h>
#include "../db_types.h"
#include "models.h"

long create_group(PGconn *conn, const char *group_name, long owner_id);
void delete_group(PGconn *conn, long group_id, long owner_id);

int get_group_by_id(PGconn *conn, long group_id, Group *out_group, bool *found);
int list_groups_of_user(PGconn *conn, long user_id, Group **out_groups, int *out_count);
int list_all_groups(PGconn *conn, Group **out_groups, int *out_count);
int list_group_members(PGconn *conn, long group_id, User **out_members, int *out_count);
int remove_member_from_group(PGconn *conn, long group_id, long user_id, bool *removed);

/* Cac ham kiem tra quyen truy cap cho tang authz */
int check_group_exists(PGconn *conn, long group_id, bool *exists);
int check_group_member(PGconn *conn, long group_id, long user_id, bool *is_member);
int check_group_owner(PGconn *conn, long group_id, long user_id, bool *is_owner);

#endif /* GROUP_REPO_H */
