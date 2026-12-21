#include "../fs_tcp.h"
#include "../../src/server/handlers/group_handlers.h"
#include "../../src/server/db/repository/group_repo.h"
#include "../../src/server/db/repository/invite_repo.h"
#include "../../src/server/db/repository/request_repo.h"

static void repository_cases(PGconn *db)
{
    bool found;
    Group *groups;
    int count;
    assert(create_group(db, NULL, 1) == -1);
    assert(delete_group(db, 1, 2) == -1);
    assert(delete_group(db, 0, 1) == -1);
    assert(check_group_exists(db, 1, &found) == 0 && found);
    assert(check_group_owner(db, 0, 1, &found) == -1);
    assert(check_group_member(db, 1, 0, &found) == -1);
    assert(remove_user_from_group(db, 0, 1) == -1);
    assert(remove_user_from_group(db, 3, 1) == -1);
    assert(search_groups(db, NULL, &groups, &count) == -1);
    assert(search_groups(db, "   ", &groups, &count) == -1);
    assert(search_groups(db, "  missing  ", &groups, &count) == 0 && !groups && !count);
    Request *requests;
    Invite *invites;
    assert(get_all_pending_requests(db, 0, &requests) == -1);
    assert(get_all_pending_requests(db, 1, &requests) == 0 && !requests);
    assert(create_request(db, 0, 1) == -1);
    assert(create_request(db, 3, 1) > 0 && create_request(db, 3, 1) == 0);
    assert(process_request(db, 1, 3, NULL) == -1);
    assert(process_request(db, 1, 3, "INVALID") == -1);
    assert(check_request_exists(db, 3, 1, NULL) == -1);
    assert(check_request_exists(db, 3, 1, &found) == 0 && found);
    assert(get_all_pending_invites(db, 0, &invites, &count) == -1);
    assert(get_all_pending_invites(db, 3, &invites, &count) == 0 && !invites && !count);
    assert(create_invite(db, 0, 1, 3) == -1);
    assert(create_invite(db, 1, 1, 3) > 0 && create_invite(db, 1, 1, 3) == 0);
    assert(process_invite(db, 0, 3, "ACCEPT") == -1);
    assert(process_invite(db, 1, 3, "INVALID") == -1);
    assert(check_invite_exists(db, 0, 3) == -1);
    assert(check_invite_exists(db, 1, 3) == 1);
}

int main(void)
{
    PGconn *db = test_db();
    bool pending;
    int link[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, link) == 0);
    struct timeval timeout = {.tv_sec = 2};
    assert(setsockopt(link[1], SOL_SOCKET, SO_RCVTIMEO, &timeout, sizeof(timeout)) == 0);
    pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
    Session session = {.client_fd = link[0], .user_id = 1, .logged_in = 1};
    Session *who = NULL;
    int fd = link[0];
    sql(db, "BEGIN");
    repository_cases(db);

#define RESPONSE(call, expected) do { call; tcp_expect(link[1], expected); } while (0)
#define ERROR(call) RESPONSE(call, "500 Server Error")
    ERROR(handle_see_all_groups(fd, &who, db, &lock));
    ERROR(handle_create_group(fd, &who, db, "no", &lock));
    ERROR(handle_search_group(fd, &who, db, "no", &lock));
    ERROR(handle_leave_group(fd, &who, 1, db, &lock));
    ERROR(handle_list_all_members(fd, &who, 1, db, &lock));
    ERROR(handle_create_request(fd, &who, 1, db, &lock));
    ERROR(handle_list_requests(fd, &who, 1, db, &lock));
    RESPONSE(handle_process_request(fd, &who, 1, 3, "ACCEPT", db, &lock), "451 Session Not Found");
    RESPONSE(handle_create_invite(fd, &who, 1, 3, db, &lock), "451 Session Not Found");
    RESPONSE(handle_list_invites(fd, &who, db, &lock), "451 Session Not Found");
    RESPONSE(handle_process_invite(fd, &who, 1, "ACCEPT", db, &lock), "451 Session Not Found");
    who = &session;
    RESPONSE(handle_create_group(fd, &who, db, "", &lock), "550 Group Name Missing");
    ERROR(handle_search_group(fd, &who, db, " ", &lock));

    // Mỗi lỗi SQL được cô lập trong savepoint, bảng thật giữ nguyên.
#define DB_ERROR(call) do { \
        sql(db, "SAVEPOINT query_error"); \
        ERROR(call); \
        assert(PQtransactionStatus(db) == PQTRANS_INERROR); \
        sql(db, "ROLLBACK TO query_error"); \
        sql(db, "RELEASE query_error"); \
    } while (0)
    sql(db, "SAVEPOINT no_groups");
    sql(db, "SET LOCAL search_path = pg_catalog");
    DB_ERROR(handle_see_all_groups(fd, &who, db, &lock));
    DB_ERROR(handle_create_group(fd, &who, db, "no", &lock));
    DB_ERROR(handle_search_group(fd, &who, db, "no", &lock));
    DB_ERROR(handle_leave_group(fd, &who, 1, db, &lock));
    DB_ERROR(handle_list_all_members(fd, &who, 1, db, &lock));
    DB_ERROR(handle_create_request(fd, &who, 1, db, &lock));
    DB_ERROR(handle_list_requests(fd, &who, 1, db, &lock));
    DB_ERROR(handle_process_request(fd, &who, 1, 3, "ACCEPT", db, &lock));
    DB_ERROR(handle_create_invite(fd, &who, 1, 3, db, &lock));
    DB_ERROR(handle_list_invites(fd, &who, db, &lock));
    DB_ERROR(handle_process_invite(fd, &who, 1, "ACCEPT", db, &lock));
    sql(db, "ROLLBACK TO no_groups");
    sql(db, "SAVEPOINT no_members");
    sql(db, "CREATE TEMP VIEW users_groups AS SELECT 0 AS unavailable");
    DB_ERROR(handle_leave_group(fd, &who, 1, db, &lock));
    DB_ERROR(handle_list_all_members(fd, &who, 1, db, &lock));
    DB_ERROR(handle_create_request(fd, &who, 1, db, &lock));
    DB_ERROR(handle_create_invite(fd, &who, 1, 3, db, &lock));
    sql(db, "ROLLBACK TO no_members");
    sql(db, "SAVEPOINT no_owner");
    sql(db, "CREATE TEMP VIEW groups AS SELECT id FROM public.groups");
    DB_ERROR(handle_leave_group(fd, &who, 1, db, &lock));
    DB_ERROR(handle_list_all_members(fd, &who, 1, db, &lock));
    DB_ERROR(handle_list_requests(fd, &who, 1, db, &lock));
    DB_ERROR(handle_process_request(fd, &who, 1, 3, "ACCEPT", db, &lock));
    DB_ERROR(handle_create_invite(fd, &who, 1, 3, db, &lock));
    sql(db, "ROLLBACK TO no_owner");
    sql(db, "SAVEPOINT no_requests");
    sql(db, "CREATE TEMP VIEW requests AS SELECT 0 AS unavailable");
    DB_ERROR(handle_list_requests(fd, &who, 1, db, &lock));
    DB_ERROR(handle_process_request(fd, &who, 1, 3, "ACCEPT", db, &lock));
    session.user_id = 3;
    DB_ERROR(handle_create_request(fd, &who, 1, db, &lock));
    session.user_id = 1;
    sql(db, "ROLLBACK TO no_requests");
    sql(db, "SAVEPOINT no_invites");
    sql(db, "CREATE TEMP VIEW invites AS SELECT 0 AS unavailable");
    DB_ERROR(handle_create_invite(fd, &who, 1, 3, db, &lock));
    DB_ERROR(handle_process_invite(fd, &who, 1, "ACCEPT", db, &lock));
    sql(db, "ROLLBACK TO no_invites");
    sql(db, "SAVEPOINT no_users");
    sql(db, "CREATE TEMP VIEW users AS SELECT 0 AS unavailable");
    DB_ERROR(handle_list_all_members(fd, &who, 1, db, &lock));
    DB_ERROR(handle_create_invite(fd, &who, 1, 3, db, &lock));
    sql(db, "ROLLBACK TO no_users");
    sql(db, "SAVEPOINT write_fault");
    sql(db, "ALTER TABLE requests ADD CHECK (requester_id <> 1) NOT VALID");
    sql(db, "ALTER TABLE invites ADD CHECK (invitee_id <> 1) NOT VALID");
    sql(db, "ALTER TABLE users_groups ADD CHECK (group_id <> 1) NOT VALID");
    session.user_id = 3;
    // Duyệt lời mời lỗi ở bước thêm thành viên, trạng thái vẫn PENDING.
    DB_ERROR(handle_process_invite(fd, &who, 1, "ACCEPT", db, &lock));
    session.user_id = 1;
    DB_ERROR(handle_create_request(fd, &who, 2, db, &lock));
    session.user_id = 3;
    DB_ERROR(handle_create_invite(fd, &who, 2, 1, db, &lock));
    sql(db, "ROLLBACK TO write_fault");
    sql(db, "SAVEPOINT delete_fault");
    sql(db, "CREATE FUNCTION pg_temp.reject_leave() RETURNS trigger LANGUAGE plpgsql "
            "AS $$ BEGIN RAISE EXCEPTION 'không xóa được lượt tham gia'; END $$");
    sql(db, "CREATE TRIGGER reject_leave BEFORE DELETE ON users_groups "
            "FOR EACH ROW EXECUTE FUNCTION pg_temp.reject_leave()");
    session.user_id = 2;
    DB_ERROR(handle_leave_group(fd, &who, 1, db, &lock));
    assert(check_group_member(db, 1, 2, &pending) == 0 && pending);
    session.user_id = 1;
    sql(db, "ROLLBACK TO delete_fault");
    assert(check_invite_exists(db, 1, 3) == 1);
    assert(check_request_exists(db, 3, 1, &pending) == 0 && pending);
    assert(session.logged_in && session.user_id == 1);
#undef DB_ERROR
#undef ERROR
#undef RESPONSE
    sql(db, "ROLLBACK");
    assert(close(link[0]) == 0 && close(link[1]) == 0);
    assert(pthread_mutex_destroy(&lock) == 0);
    db_disconnect(db);
    puts("PASS: test_group_db_errors");
}
