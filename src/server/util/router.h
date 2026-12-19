#ifndef FILESHARE_ROUTER_H
#define FILESHARE_ROUTER_H

#include "../db/db_types.h"
#include "session.h"

typedef struct {
    PGconn *db;
    SessionManager *sessions;
    const char *storage_root;
} ServerContext;

int router_dispatch(ServerContext *ctx, Session *s, const char *raw_line);

#endif /* FILESHARE_ROUTER_H */
