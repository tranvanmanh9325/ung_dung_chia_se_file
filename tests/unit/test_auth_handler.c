#include "../fs_handler_test.h"
#include "../fs_test_dir.h"
#include "../../src/server/handlers/auth_handlers.h"
#include "../../src/server/util/logger.h"
#include "../../src/server/db/repository/user_repo.h"

static void database_errors(TestClient *c, PGconn *conn)
{
    int fd = c->sv[0];
    bool found;
    User user;
    assert(get_user_by_id(conn, 0, &user, &found) == -1);
    assert(update_username(conn, 99999, "missing", &found) == 0 && !found);
    assert(change_password(conn, 99999, FS_TEST_PASSWORD) == -1);
    login_as(c, 99999);
    handle_whoami(fd, &c->head, conn, &c->mutex);
    reply_is(c, "452 Session Invalid");
    handle_update_username(fd, &c->head, "missing", conn, &c->mutex);
    reply_is(c, "500 Server Error");
    handle_change_password(fd, &c->head, FS_TEST_PASSWORD, "new", conn, &c->mutex);
    reply_is(c, "500 Server Error");
    login_as(c, 1);
    handle_whoami(fd, &c->head, NULL, &c->mutex);
    reply_is(c, "500 Server Error");
    handle_update_username(fd, &c->head, "has space", conn, &c->mutex);
    reply_is(c, "512 Username Missing");
    handle_update_username(fd, &c->head, "new", NULL, &c->mutex);
    reply_is(c, "500 Server Error");
    handle_change_password(fd, &c->head, NULL, "", conn, &c->mutex);
    reply_is(c, "513 Password Missing");
    handle_change_password(fd, &c->head, NULL, "new", NULL, &c->mutex);
    reply_is(c, "500 Server Error");

    sql(conn, "BEGIN");
    sql(conn, "SET LOCAL search_path = pg_catalog");
#define DB_ERROR(call) do { \
        sql(conn, "SAVEPOINT failed_query"); \
        call; \
        reply_is(c, "500 Server Error"); \
        assert(PQtransactionStatus(conn) == PQTRANS_INERROR); \
        sql(conn, "ROLLBACK TO failed_query"); \
        sql(conn, "RELEASE failed_query"); \
    } while (0)
    DB_ERROR(handle_register(fd, &c->head, "db_error", FS_TEST_PASSWORD, conn, &c->mutex));
    DB_ERROR(handle_whoami(fd, &c->head, conn, &c->mutex));
    DB_ERROR(handle_update_username(fd, &c->head, "new", conn, &c->mutex));
    DB_ERROR(handle_change_password(fd, &c->head, NULL, "new", conn, &c->mutex));
    login_as(c, 0);
    DB_ERROR(handle_login(fd, &c->head, "owner", FS_TEST_PASSWORD, conn, &c->mutex));
    sql(conn, "ROLLBACK");
    sql(conn, "BEGIN");
    sql(conn, "ALTER TABLE users ADD CHECK (name NOT IN ('refused','renamed')) NOT VALID");
    DB_ERROR(handle_register(fd, &c->head, "refused", FS_TEST_PASSWORD, conn, &c->mutex));
    login_as(c, 1);
    DB_ERROR(handle_update_username(fd, &c->head, "renamed", conn, &c->mutex));
    sql(conn, "ROLLBACK");
#undef DB_ERROR
    assert(check_username_exist(conn, "refused", &found) == 0 && !found);
    assert(get_user_by_id(conn, 1, &user, &found) == 0 && found && !strcmp(user.name, "owner"));
}

int main(void)
{
    PGconn *conn=test_db();
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp,"auth");
    assert(logger_init("logs/server.log")==0);
    TestClient c;
    start_client(&c);
    int fd=c.sv[0];
    handle_whoami(fd,&c.head,conn,&c.mutex);
    reply_is(&c,"515 User Not Authenticated");
    handle_register(fd,&c.head,NULL,FS_TEST_PASSWORD,conn,&c.mutex);
    reply_is(&c,"512 Username Missing");
    handle_register(fd,&c.head,"auth_user","",conn,&c.mutex);
    reply_is(&c,"513 Password Missing");
    handle_register(fd,&c.head,"auth_user",FS_TEST_PASSWORD,NULL,&c.mutex);
    reply_is(&c,"500 Server Error");
    handle_register(fd,&c.head,"auth_user",FS_TEST_PASSWORD,conn,&c.mutex);
    reply_is(&c,"210 Register Successful");
    handle_register(fd,&c.head,"auth_user",FS_TEST_PASSWORD,conn,&c.mutex);
    reply_is(&c,"510 User Existed");
    handle_login(fd,&c.head,"auth_user","different-test-pass",conn,&c.mutex);
    reply_is(&c,"511 Authentication Failed");
    handle_login(fd,&c.head,"auth_user",FS_TEST_PASSWORD,conn,&c.mutex);
    reply_is(&c,"211 Login Successful");
    handle_login(fd,&c.head,"auth_user",FS_TEST_PASSWORD,conn,&c.mutex);
    reply_is(&c,"514 Already Authenticated");
    handle_update_username(fd,&c.head,"owner",conn,&c.mutex);
    reply_is(&c,"516 Username Already Taken");
    handle_change_password(fd,&c.head,"different-test-pass","new-test-pass",conn,&c.mutex);
    reply_is(&c,"511 Authentication Failed");
    handle_change_password(fd,&c.head,FS_TEST_PASSWORD,"new-test-pass",conn,&c.mutex);
    reply_is(&c,"215 Password Changed");
    handle_whoami(fd, NULL, conn, &c.mutex);
    reply_is(&c,"452 Session Invalid");
    Session *no_session = NULL;
    handle_login(fd, &no_session, "owner", FS_TEST_PASSWORD, conn, &c.mutex);
    reply_is(&c,"452 Session Invalid");
    handle_whoami(fd, &no_session, conn, &c.mutex);
    reply_is(&c,"452 Session Invalid");
    handle_login(fd, &c.head, "", FS_TEST_PASSWORD, conn, &c.mutex);
    reply_is(&c,"512 Username Missing");
    handle_login(fd, &c.head, "owner", "", conn, &c.mutex);
    reply_is(&c,"513 Password Missing");
    handle_login(fd, &c.head, "owner", FS_TEST_PASSWORD, NULL, &c.mutex);
    reply_is(&c,"500 Server Error");
    database_errors(&c, conn);
    stop_client(&c);
    logger_close();
    db_disconnect(conn);
    fs_test_rmdir(tmp);
    puts("PASS: test_auth_handler");
}
