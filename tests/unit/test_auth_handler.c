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
#include "../../src/server/util/activity_log.h"
#include "../../src/server/util/server_utils.h"

static void expect(int fd, const char *response)
{
    char buf[64];
    size_t n = strlen(response);
    assert(n <= sizeof(buf));
    assert(recv_all(fd, buf, n));
    assert(memcmp(buf, response, n) == 0);
}

static long test_auth(PGconn *conn)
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
    long user_id = s->user_id;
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
    return user_id;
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
    char path[] = "/tmp/fileshare_auth_log_XXXXXX";
    int fd = mkstemp(path);
    assert(fd >= 0);
    assert(close(fd) == 0);
    assert(activity_log_open(path) == 0);
    long user_id = test_auth(conn);
    activity_log_close();

    FILE *file = fopen(path, "r");
    assert(file != NULL);
    char log[4096];
    size_t n = fread(log, 1, sizeof(log) - 1, file);
    assert(feof(file) && !ferror(file));
    log[n] = '\0';
    assert(fclose(file) == 0);
    assert(unlink(path) == 0);
    assert(strstr(log, "test_pass") == NULL && strstr(log, "wrong_pass") == NULL);
    assert(strstr(log, " user=0 action=REGISTER target=0 group=0 status=510\n") != NULL);
    assert(strstr(log, " user=0 action=LOGIN target=0 group=0 status=511\n") != NULL);
    char line[128];
    snprintf(line, sizeof(line), " user=%ld action=REGISTER target=%ld group=0 status=210\n", user_id, user_id);
    assert(strstr(log, line) != NULL);
    snprintf(line, sizeof(line), " user=%ld action=LOGIN target=%ld group=0 status=211\n", user_id, user_id);
    assert(strstr(log, line) != NULL);
    snprintf(line, sizeof(line), " user=%ld action=LOGOUT target=%ld group=0 status=212\n", user_id, user_id);
    assert(strstr(log, line) != NULL);
    assert(db_execute(conn, "ROLLBACK", 0, NULL, &res) == DB_EXECUTE_SUCCESS);
    PQclear(res);
    db_disconnect(conn);
    puts("PASS: test_auth_handler");
    return 0;
}
