#ifndef REQUEST_REPO_H
#define REQUEST_REPO_H

#include <stdbool.h>
#include "../db_types.h"
#include "models.h"

int check_pending_request_exists(PGconn *conn, long group_id, long requester_id, bool *exists);
int create_join_request(PGconn *conn, long group_id, long requester_id, const char *message, long *out_request_id);
int list_pending_requests(PGconn *conn, long group_id, Request **out_requests, int *out_count);
int process_join_request(PGconn *conn, long group_id, long requester_id, const char *action, bool *found);

#endif /* REQUEST_REPO_H */
