#ifndef INVITE_REPO_H
#define INVITE_REPO_H

#include <libpq-fe.h>
#include "models.h"

/* Invitation operations */

/* Returns a positive invite ID, 0 if a pending invite already exists, or -1 on error. */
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

/* Returns 1 if a pending invite exists, 0 if not, or -1 on error. */

int check_invite_exists(
    PGconn *conn,
    long group_id,
    long invitee_id
);

#endif /* INVITE_REPO_H */
