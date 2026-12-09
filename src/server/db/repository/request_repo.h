#ifndef REQUEST_REPO_H
#define REQUEST_REPO_H

#include <stdbool.h>
#include <libpq-fe.h>

#include "models.h"

/* Join request operations */

long create_request(
    PGconn *conn,
    long requester_id,
    long group_id
);

int get_all_pending_requests(
    PGconn *conn,
    long group_id,
    Request **requests
);

int process_request(
    PGconn *conn,
    long request_id,
    long group_id,
    const char *action
);

/* Request authorization checks */

int check_request_exists(
    PGconn *conn,
    long requester_id,
    long group_id,
    bool *exists
);

#endif /* REQUEST_REPO_H */