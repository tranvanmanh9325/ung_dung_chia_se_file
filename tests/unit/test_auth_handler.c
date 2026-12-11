#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>

#include "../../src/common/constants.h"
#include "../../src/server/db/database.h"
#include "../../src/server/handlers/client_handler.h"
#include "../../src/server/util/server_utils.h"

static void expect(int fd, const char *response)
{
    char buf[64];
    size_t n = strlen(response);
    assert(n <= sizeof(buf));
    assert(recv_all(fd, buf, n));
    assert(memcmp(buf, response, n) == 0);
}

static void test_auth(PGconn *conn)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    struct timeval timeout = { .tv_sec = 2 };
    assert(setsockopt(sv[1], SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);

    char name[32];
    snprintf(name, sizeof(name), "auth_test_%d", PQbackendPID(conn));
    const char *password = "test_pass";
    handle_register(sv[0], conn, name, password);
    expect(sv[1], "500 Server Error\r\n");
    handle_login(sv[0], conn, name, password);
    expect(sv[1], "500 Server Error\r\n");
    handle_logout(sv[0]);
    expect(sv[1], "452 Session Invalid\r\n");

    Session *s = calloc(1, sizeof(*s));
    assert(s != NULL);
    s->client_fd = sv[0];
    add_session(s);

    char long_name[MAX_USERNAME_LENGTH + 2], long_pass[MAX_PASSWORD_LENGTH + 2];
    memset(long_name, 'x', sizeof(long_name) - 1);
    memset(long_pass, 'x', sizeof(long_pass) - 1);
    long_name[sizeof(long_name) - 1] = long_pass[sizeof(long_pass) - 1] = '\0';
    handle_register(sv[0], conn, NULL, password);
    expect(sv[1], "512 Username Missing\r\n");
    handle_register(sv[0], conn, name, "");
    expect(sv[1], "513 Password Missing\r\n");
    handle_register(sv[0], conn, long_name, password);
    expect(sv[1], "512 Username Missing\r\n");
    handle_register(sv[0], conn, name, long_pass);
    expect(sv[1], "513 Password Missing\r\n");
    handle_register(sv[0], NULL, name, password);
    expect(sv[1], "500 Server Error\r\n");
    handle_register(sv[0], conn, name, password);
    expect(sv[1], "210 Register Successful\r\n");
    assert(!s->logged_in && s->user_id == 0);
    handle_register(sv[0], conn, name, password);
    expect(sv[1], "510 User Existed\r\n");

    handle_login(sv[0], conn, "", password);
    expect(sv[1], "511 Authentication Failed\r\n");
    handle_login(sv[0], conn, name, NULL);
    expect(sv[1], "511 Authentication Failed\r\n");
    handle_login(sv[0], conn, name + 1, password);
    expect(sv[1], "511 Authentication Failed\r\n");
    handle_login(sv[0], conn, name, "wrong_pass");
    expect(sv[1], "511 Authentication Failed\r\n");
    handle_login(sv[0], NULL, name, password);
    expect(sv[1], "500 Server Error\r\n");
    assert(!s->logged_in && s->user_id == 0);
    handle_login(sv[0], conn, name, password);
    expect(sv[1], "211 Login Successful\r\n");
    assert(s->logged_in && s->user_id > 0);
    handle_login(sv[0], conn, name, password);
    expect(sv[1], "514 Already Authenticated\r\n");

    s->current_group_id = 10;
    s->current_entry_id = 20;
    strcpy(s->current_dir, "root/10/docs");
    handle_logout(sv[0]);
    expect(sv[1], "212 Logout Successful\r\n");
    assert(!s->logged_in && s->user_id == 0);
    assert(s->current_group_id == 0 && s->current_entry_id == 0);
    const char empty_dir[sizeof(s->current_dir)] = {0};
    assert(memcmp(s->current_dir, empty_dir, sizeof(empty_dir)) == 0);
    handle_logout(sv[0]);
    expect(sv[1], "452 Session Invalid\r\n");

    remove_session(sv[0]);
    assert(close(sv[0]) == 0);
    assert(close(sv[1]) == 0);
}

int main(void)
{
    assert(setenv("DATABASE_URL", "dbname=fileshare_test", 1) == 0);
    PGconn *conn = db_connect();
    if (conn == NULL) {
        puts("SKIP: test_auth_handler (fileshare_test)");
        return 0;
    }
    PGresult *res;
    assert(db_execute(conn, "BEGIN", 0, NULL, &res) == DB_EXECUTE_SUCCESS);
    PQclear(res);
    test_auth(conn);
    assert(db_execute(conn, "ROLLBACK", 0, NULL, &res) == DB_EXECUTE_SUCCESS);
    PQclear(res);
    db_disconnect(conn);
    puts("PASS: test_auth_handler");
    return 0;
}
