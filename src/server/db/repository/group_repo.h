#ifndef GROUP_REPO_H
#define GROUP_REPO_H

#include <stdbool.h>
#include <libpq-fe.h>

#include "models.h"

/* Group operations */

long create_group(
    PGconn* conn,
    const char* group_name,
    long owner_id
);

int search_groups(
    PGconn* conn,
    const char* keyword,
    Group** groups,
    int* count
);

int delete_group(
    PGconn* conn,
    long group_id,
    long owner_id
);

/* Group membership operations */

int get_all_group_members(
    PGconn* conn,
    long group_id,
    User** members,
    int* count
);

int get_all_groups_of_user(
    PGconn* conn,
    long user_id,
    Group** groups,
    int* count
);

int remove_user_from_group(
    PGconn* conn,
    long user_id,
    long group_id
);

/* Group authorization checks */

int check_group_exists(
    PGconn* conn,
    long group_id,
    bool* exists
);

int check_group_member(
    PGconn *conn,
    long group_id,
    long user_id,
    bool* is_member
);

int check_group_owner(
    PGconn *conn,
    long group_id,
    long user_id,
    bool* is_owner
);

int create_group(PGconn *conn, const char *name, long owner_id);
void delete_group(PGconn *conn, long group_id);

#endif /* GROUP_REPO_H */
