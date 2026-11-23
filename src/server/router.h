#ifndef FILESHARE_ROUTER_H
#define FILESHARE_ROUTER_H

#include "db/db_types.h"
#include "session.h"

typedef struct {
    PGconn *db;
    SessionManager *sessions;
    const char *storage_root;
} ServerContext;

/**
 * Phan tich va dieu phoi mot dong lenh tu client.
 * Thuc hien kiem tra phien & phan quyen tap trung truoc khi goi handler.
 * Tra ve 0 de giu ket noi, 1 neu can dong ket noi (vi du lenh QUIT).
 */
int router_dispatch(ServerContext *ctx, Session *s, const char *raw_line);

#endif /* FILESHARE_ROUTER_H */
