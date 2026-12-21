#include "../fs_test_dir.h"
#include "../fs_tcp.h"
#include "../../src/server/util/fs_utils.h"
#include <pthread.h>

static void command(int fd, const char *line, const char *expected)
{
    tcp_send(fd,line);
    tcp_expect(fd,expected);
}

static void prefix(int fd, const char *line, const char *expected, const char *body)
{
    char reply[1024];
    tcp_send(fd,line);
    assert(recv_until_terminator(fd,reply,sizeof(reply),"\r\n\r\n")==0);
    if (strncmp(reply,expected,strlen(expected)) || !strstr(reply,body))
        fprintf(stderr,"%s: expected %s and %s, got %s\n",line,expected,body,reply);
    assert(strncmp(reply,expected,strlen(expected))==0 && strstr(reply,body));
}

enum { BURST=3000 };
static void *send_burst(void *arg)
{
    int fd=*(int *)arg;
    const char request[]="WHOAMI\r\n";
    char block[BURST*(sizeof(request)-1)];
    for (size_t i=0;i<sizeof(block);i+=sizeof(request)-1)
        memcpy(block+i,request,sizeof(request)-1);
    assert(send_all(fd,block,sizeof(block))==0);
    return NULL;
}

static void framing(unsigned short port)
{
    int fd=connect_test_server(port);
    assert(fd>=0);
    command(fd,"REGISTER","512 Username Missing");
    command(fd,"REGISTER half_close","513 Password Missing");
    tcp_send(fd,"REGISTER half_close " FS_TEST_PASSWORD);
    assert(shutdown(fd,SHUT_WR)==0);
    tcp_expect(fd,"210 Register Successful");
    char b;
    assert(recv(fd,&b,1,0)==0 && close(fd)==0);

    fd=connect_test_server(port);
    assert(fd>=0);
    pthread_t sender;
    assert(pthread_create(&sender,NULL,send_burst,&fd)==0);
    for (int i=0;i<BURST;++i) tcp_expect(fd,"515 User Not Authenticated");
    assert(pthread_join(sender,NULL)==0);
    const char login[]="LOGIN half_close " FS_TEST_PASSWORD "\r\n";
    for (size_t i=0;i<sizeof(login)-1;++i) assert(send_all(fd,login+i,1)==0);
    tcp_expect(fd,"211 Login Successful");
    prefix(fd,"WHOAMI","213 User Information Retrieved","Name|half_close");
    command(fd,"CHANGE_USERNAME half_close_renamed","214 Username Changed\r\nhalf_close_renamed");
    command(fd,"LOGOUT","212 Logout Successful");
    command(fd,"LOGOUT","452 Session Invalid");
    assert(close(fd)==0);
}

static void startup_errors(const char *database)
{
    int guard = socket(AF_INET, SOCK_STREAM, 0);
    assert(guard >= 0);
    struct sockaddr_in addr = loopback(0);
    socklen_t len = sizeof(addr);
    assert(bind(guard, (struct sockaddr *)&addr, len) == 0 && listen(guard, 1) == 0);
    assert(getsockname(guard, (struct sockaddr *)&addr, &len) == 0);
    pid_t pid = fork();
    assert(pid >= 0);
    if (!pid) {
        char port[16];
        snprintf(port, sizeof(port), "%u", ntohs(addr.sin_port));
        assert(setenv("SERVER_PORT", port, 1) == 0 && close(guard) == 0);
        const char *exe = getenv("FS_TEST_SERVER");
        assert(exe);
        execl(exe, exe, (char *)NULL);
        _exit(127);
    }
    int status;
    assert(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 1);
    assert(close(guard) == 0);

    assert(setenv("DATABASE_URL", "host=/nonexistent dbname=" FS_TEST_DATABASE, 1) == 0);
    unsigned short port = start_test_server();
    int fd = connect_test_server(port);
    assert(fd >= 0);
    tcp_expect(fd, "500 Server Error");
    char byte;
    assert(recv(fd, &byte, 1, 0) == 0 && close(fd) == 0);
    stop_test_server();
    assert(setenv("DATABASE_URL", database, 1) == 0);
}

int main(void)
{
    PGconn *conn=test_db();
    enable_fixture_login(conn);
    char tmp[PATH_MAX];
    fs_test_mkdir(tmp,"server");
    startup_errors("dbname=" FS_TEST_DATABASE " connect_timeout=3");
    unsigned short port=start_test_server();
    framing(port);
    int owner=connect_test_server(port), member=connect_test_server(port), guest=connect_test_server(port);
    assert(owner>=0 && member>=0 && guest>=0);
    tcp_login_as(owner,"owner");
    tcp_login_as(member,"member");
    tcp_login_as(guest,"other");
    command(owner,"GROUP_CREATE integration","220 Creation Successful\r\n3");
    command(member,"GROUP_JOIN 3","221 Request Sent");
    command(member,"GROUP_JOIN 3","553 Group Request Existed");
    prefix(owner,"REQUEST_LIST 3","231 Request Listed","|2|3|PENDING|");
    command(owner,"REQUEST_PROCESS 3 2 ACCEPT","223 Request Processed");
    prefix(member,"GROUP_LIST","225 Group Listed","integration");
    prefix(guest,"SEARCH_GROUP integration","229 Search Success","integration");
    prefix(member,"MEMBER_LIST 3","230 Member Listed","member");
    command(owner,"INVITE 3 3","222 Invite Sent");
    prefix(guest,"INVITE_LIST","232 Invite Listed","|3|1|");
    command(guest,"INVITE_PROCESS 3 ACCEPT","224 Invite Processed");
    command(guest,"GROUP_LEAVE 3","227 Group Left");
    command(owner,"GROUP_REMOVE 3 2","228 Member Removed");
    command(member,"LIST 3 0","515 Group Access Denied");
    assert(close(guest)==0 && close(member)==0 && close(owner)==0);
    stop_test_server();
    db_disconnect(conn);
    assert(fs_remove_tree("root/3")==0 && rmdir("root")==0);
    assert(unlink("server-test.log")==0);
    fs_test_rmdir(tmp);
    puts("PASS: test_server_e2e");
}
