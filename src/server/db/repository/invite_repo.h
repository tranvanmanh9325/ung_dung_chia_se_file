#ifndef INVITE_REPO_H
#define INVITE_REPO_H

#include <libpq-fe.h>
#include "models.h"

/* Invitation operations */

long create_invite(
    PGconn *conn,
    long owner_id,
    long group_id,
    long invitee_id
);

int get_all_pending_invites(
    PGconn *conn,
    long user_id,
    Invite **invites,
    int* count
);

int process_invite(
    PGconn* conn,
    long group_id,
    long user_id,
    const char* action
);

/* Invitation authorization checks */

int check_invite_exists(
    PGconn *conn,
    long owner_id,
    long group_id,
    long invitee_id
);

#endif /* INVITE_REPO_H */