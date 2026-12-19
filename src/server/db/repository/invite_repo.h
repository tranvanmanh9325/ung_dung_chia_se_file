#ifndef INVITE_REPO_H
#define INVITE_REPO_H

#include <stdbool.h>
#include "../db_types.h"
#include "models.h"

int check_pending_invite_exists(PGconn *conn, long group_id, long invitee_id, bool *exists);
int create_group_invite(PGconn *conn, long group_id, long owner_id, long invitee_id, long *out_invite_id);
int list_pending_invites(PGconn *conn, long invitee_id, Invite **out_invites, int *out_count);
int process_group_invite(PGconn *conn, long group_id, long invitee_id, const char *action, bool *found);

#endif /* INVITE_REPO_H */
