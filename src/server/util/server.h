#ifndef FILESHARE_SERVER_H
#define FILESHARE_SERVER_H

#include <signal.h>
#include <stddef.h>
#include <stdint.h>

#include "../db/db_types.h"
#include "router.h"
#include "session.h"

typedef struct {
    int listen_fd;
    uint16_t port;
    int wakeup_pipe[2];
    volatile sig_atomic_t running;
    ServerContext ctx;
    SessionManager sessions;
} FileShareServer;

int server_init(FileShareServer *srv,
                uint16_t port,
                size_t max_clients,
                int idle_timeout_sec,
                PGconn *db,
                const char *storage_root);

int server_run(FileShareServer *srv);
void server_stop(FileShareServer *srv);
void server_destroy(FileShareServer *srv);

#endif /* FILESHARE_SERVER_H */
