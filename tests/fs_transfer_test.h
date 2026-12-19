#ifndef FS_TRANSFER_TEST_H
#define FS_TRANSFER_TEST_H

#include "fs_handler_test.h"
#include "fs_tcp.h"
#include "../src/server/handlers/file_handlers.h"

static inline void start_transfer_client(TestClient *cli)
{
    int listener = socket(AF_INET, SOCK_STREAM, 0);
    assert(listener >= 0);
    struct sockaddr_in addr = loopback(0);
    socklen_t len = sizeof(addr);
    assert(bind(listener, (struct sockaddr *)&addr, len) == 0);
    assert(listen(listener, 1) == 0);
    assert(getsockname(listener, (struct sockaddr *)&addr, &len) == 0);
    cli->sv[1] = connect_test_server(ntohs(addr.sin_port));
    assert(cli->sv[1] >= 0);
    cli->sv[0] = accept(listener, NULL, NULL);
    assert(cli->sv[0] >= 0 && close(listener) == 0);
    init_test_client(cli);
}

typedef struct {
    TestClient *cli;
    PGconn *conn;
    const char *upload;
    long value;
} TransferCall;

static inline void *run_transfer(void *arg)
{
    TransferCall *call = arg;
    TestClient *cli = call->cli;
    if (call->upload)
        handle_upload_file(cli->sv[0], &cli->head, call->conn, 1, call->upload, 0, (size_t)call->value);
    else
        handle_download_file(cli->sv[0], &cli->head, call->conn, call->value);
    return NULL;
}

#endif
