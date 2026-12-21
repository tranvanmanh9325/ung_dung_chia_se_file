#include <arpa/inet.h>
#include <assert.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#include "../../src/client/handlers/dir_handlers.h"
#include "../../src/client/util/client_utils.h"

static void expect_request(int fd, const char *request)
{
    char line[128];
    assert(recv_until_terminator(fd, line, sizeof(line), "\r\n") == 0);
    assert(strcmp(line, request) == 0);
}

static void list_and_mkdir(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    char reply[1024] = "249 Directory Listed\r\n";
    size_t used = strlen(reply);
    for (int i = 1; i <= 12; ++i) {
        int n = snprintf(reply + used, sizeof(reply) - used,
                         "%d|note%d|FILE|7|today|2\r\n", i, i);
        assert(n > 0 && (size_t)n < sizeof(reply) - used);
        used += (size_t)n;
    }
    assert(send_all(sv[0], reply, used) == 0);
    const char tail[] = "\r\n240 Directory Created 35\r\n\r\n";
    assert(send_all(sv[0], tail, sizeof(tail) - 1) == 0);
    Entry *entries;
    size_t count;
    assert(handle_list_directory(sv[1], 4, 0, &entries, &count) == 249 && count == 12);
    assert(entries[11].id == 12 && entries[11].size == 7 && entries[11].uploader_id == 2);
    assert(strcmp(entries[11].name, "note12") == 0);
    free(entries);
    long id;
    assert(handle_make_directory(sv[1], 4, 0, "docs", &id) == 240 && id == 35);
    expect_request(sv[0], "LIST 4 0");
    expect_request(sv[0], "MKDIR 4 0 docs");
    assert(close(sv[0]) == 0 && close(sv[1]) == 0);
}

static int listener(struct sockaddr_in *addr)
{
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    assert(fd >= 0);
    *addr = (struct sockaddr_in){ .sin_family=AF_INET, .sin_addr.s_addr=htonl(INADDR_LOOPBACK) };
    assert(bind(fd, (struct sockaddr *)addr, sizeof(*addr)) == 0 && listen(fd, 1) == 0);
    socklen_t len=sizeof(*addr);
    assert(getsockname(fd,(struct sockaddr *)addr,&len)==0);
    return fd;
}

static void passive(void)
{
    struct sockaddr_in addr;
    int ctl=listener(&addr), client=socket(AF_INET,SOCK_STREAM,0);
    assert(client>=0 && connect(client,(struct sockaddr *)&addr,sizeof(addr))==0);
    int peer=accept(ctl,NULL,NULL), passive=listener(&addr);
    assert(peer>=0);
    char frame[128];
    int n=snprintf(frame,sizeof(frame),"264 Passive Data Connection Ready\r\n%u\r\n\r\n",ntohs(addr.sin_port));
    assert(n>0 && (size_t)n<sizeof(frame) && send_all(peer,frame,(size_t)n)==0);
    int code;
    int data=open_passive_connection(client,&code);
    assert(data>=0);
    int accepted=accept(passive,NULL,NULL);
    assert(accepted>=0);
    assert(close(accepted)==0 && close(data)==0 && close(passive)==0);
    const char rejected[]="527 File Already Exists\r\n\r\n264 Passive Data Connection Ready\r\nbad\r\n\r\n";
    assert(send_all(peer,rejected,sizeof(rejected)-1)==0);
    assert(open_passive_connection(client,&code)<0 && code==527);
    assert(open_passive_connection(client,&code)<0 && errno==EPROTO);
    assert(close(peer)==0 && close(client)==0 && close(ctl)==0);
}

int main(void)
{
    list_and_mkdir();
    passive();
    puts("PASS: test_fs_client_cmd");
}
