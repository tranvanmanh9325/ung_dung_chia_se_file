#define _POSIX_C_SOURCE 200809L
#include <signal.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/constants.h"
#include "../common/protocol.h"
#include "db/database.h"
#include "db/repository/user_repo.h"
#include "util/logger.h"
#include "util/server.h"

static FileShareServer g_server;
static volatile sig_atomic_t g_server_active = 0;

static void handle_signal(int sig)
{
    (void)sig;
    if (g_server_active) {
        server_stop(&g_server);
    }
}

static void print_usage(const char *prog)
{
    printf("Usage: %s [--port <port>] [--log <path>] [--storage <dir>] [--timeout <sec>] [--max-clients <n>] [--version]\n",
           prog);
}

int main(int argc, char **argv)
{
    uint16_t port = PROTO_DEFAULT_PORT;
    const char *env_port = getenv("SERVER_PORT");
    if (env_port != NULL && env_port[0] != '\0') {
        port = (uint16_t)atoi(env_port);
    }

    const char *log_path = LOG_FILE_PATH;
    const char *storage_root = FILE_STORAGE_ROOT;
    int timeout_sec = 1800;
    size_t max_clients = MAX_CONNECTIONS;

    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--version") == 0) {
            return puts("FileShare server") == EOF;
        } else if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = (uint16_t)atoi(argv[++i]);
        } else if (strcmp(argv[i], "--log") == 0 && i + 1 < argc) {
            log_path = argv[++i];
        } else if (strcmp(argv[i], "--storage") == 0 && i + 1 < argc) {
            storage_root = argv[++i];
        } else if (strcmp(argv[i], "--timeout") == 0 && i + 1 < argc) {
            timeout_sec = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--max-clients") == 0 && i + 1 < argc) {
            max_clients = (size_t)atol(argv[++i]);
        } else {
            fprintf(stderr, "Unknown or incomplete option: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    struct sigaction sa_ign;
    memset(&sa_ign, 0, sizeof(sa_ign));
    sa_ign.sa_handler = SIG_IGN;
    sigaction(SIGPIPE, &sa_ign, NULL);

    struct sigaction sa_stop;
    memset(&sa_stop, 0, sizeof(sa_stop));
    sa_stop.sa_handler = handle_signal;
    sigemptyset(&sa_stop.sa_mask);
    sigaction(SIGINT, &sa_stop, NULL);
    sigaction(SIGTERM, &sa_stop, NULL);

    if (logger_init(log_path, true) != 0) {
        fprintf(stderr, "Failed to open log file: %s\n", log_path);
        return 1;
    }

    if (user_repo_init() != 0) {
        fprintf(stderr, "Failed to initialize libsodium.\n");
        logger_close();
        return 1;
    }

    PGconn *db = db_connect();
    if (db == NULL) {
        fprintf(stderr, "Database connection failed.\n");
        logger_close();
        return 1;
    }

    if (server_init(&g_server, port, max_clients, timeout_sec, db, storage_root) != 0) {
        fprintf(stderr, "Failed to start server on port %u.\n", (unsigned int)port);
        db_disconnect(db);
        logger_close();
        return 1;
    }

    g_server_active = 1;
    printf("FileShare server listening on port %u (storage: %s, log: %s)\n",
           (unsigned int)g_server.port, storage_root, log_path);

    server_run(&g_server);

    g_server_active = 0;
    server_destroy(&g_server);
    db_disconnect(db);
    logger_close();
    return 0;
}
