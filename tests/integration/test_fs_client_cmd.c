#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>
#include "../../src/client/fs_commands.h"
#include "../../src/client/util/client_utils.h"

static void test_menu(void)
{
    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    FILE *in = tmpfile(), *out = tmpfile();
    assert(in && out);
    assert(fputs("4\n0\n7\n3\n7\nbad name\n7\n", in) >= 0);
    rewind(in);
    assert(fflush(stdout) == 0);
    int old_in = dup(STDIN_FILENO), old_out = dup(STDOUT_FILENO);
    assert(old_in >= 0 && old_out >= 0);
    assert(dup2(fileno(in), STDIN_FILENO) >= 0 && dup2(fileno(out), STDOUT_FILENO) >= 0);

    const char replies[] = "249 Directory Listed\r\n7|x|FILE|3|today|1\r\n\r\n"
                           "246 File Deleted\r\n\r\n535 Not Group Owner\r\n\r\n";
    assert(send_all(sv[0], replies, sizeof(replies) - 1) == 0);
    assert(fs_run_command(sv[1], 8) == 0);
    assert(fs_run_command(sv[1], 11) == 0);
    assert(fs_run_command(sv[1], 11) == 0);
    assert(fs_run_command(sv[1], 10) == 0);
    assert(fs_run_command(sv[1], 12) < 0);
    assert(fs_run_command(sv[1], 6) < 0);
    assert(fflush(stdout) == 0);
    assert(dup2(old_in, STDIN_FILENO) >= 0 && dup2(old_out, STDOUT_FILENO) >= 0);
    close(old_in);
    close(old_out);
    clearerr(stdin);

    const char expected[] = "LIST 4 0\r\nDELETE 7\r\nDELETE 3\r\n";
    char buf[1024];
    assert(recv(sv[0], buf, sizeof(expected) - 1, MSG_WAITALL) == (ssize_t)(sizeof(expected) - 1));
    assert(memcmp(buf, expected, sizeof(expected) - 1) == 0);
    rewind(out);
    size_t n = fread(buf, 1, sizeof(buf) - 1, out);
    buf[n] = '\0';
    assert(strstr(buf, "7 | x | FILE | 3 | today | 1"));
    assert(strstr(buf, "246 File Deleted") && strstr(buf, "535 Not Group Owner"));
    assert(strstr(buf, "Tham số không hợp lệ"));
    assert(fclose(in) == 0 && fclose(out) == 0);
    assert(close(sv[0]) == 0 && close(sv[1]) == 0);
}

int main(void)
{
    char cmd[128];
    const char *args[] = {"42","0","notes"};
    assert(fs_build_command(9, args, cmd, sizeof(cmd)) == 0);
    assert(!strcmp(cmd, "MKDIR 42 0 notes\r\n"));
    assert(fs_build_command(8, args, cmd, sizeof(cmd)) == 0);
    assert(!strcmp(cmd, "LIST 42 0\r\n"));
    assert(fs_build_command(17, args, cmd, sizeof(cmd)) == 0);
    assert(!strcmp(cmd, "MOVE_DIR 42 0\r\n"));
    assert(fs_build_command(7, args, cmd, sizeof(cmd)) == -1);
    args[2] = "two words";
    assert(fs_build_command(9, args, cmd, sizeof(cmd)) == -1);
    args[0] = "99999999999999999999999999";
    assert(fs_build_command(8, args, cmd, sizeof(cmd)) == -1);
    args[0] = "42";
    assert(fs_build_command(11, args, cmd, 5) == -1);
    assert(fs_build_command(11, args, cmd, sizeof(cmd)) == 0);
    assert(!strcmp(cmd, "DELETE 42\r\n"));

    int sv[2];
    assert(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
    char full[32768] = "249 Directory Listed\r\n";
    size_t used = strlen(full);
    for (int i = 0; i < 500; ++i) {
        int n = snprintf(full + used, sizeof(full) - used,
                         "%d|file_%d|FILE|5|2026-12-19 10:00:00|1\r\n", i, i);
        assert(n > 0 && (size_t)n < sizeof(full) - used);
        used += (size_t)n;
    }
    assert(send_all(sv[0], full, used) == 0);
    const char tail[] = "\r\n500 Server Error\r\n\r\n";
    assert(send_all(sv[0], tail, sizeof(tail) - 1) == 0);
    char *reply = fs_read_response(sv[1]);
    assert(reply && strlen(reply) == used - 2 && memcmp(reply, full, used - 2) == 0);
    free(reply);
    reply = fs_read_response(sv[1]);
    assert(reply && !strcmp(reply, "500 Server Error"));
    free(reply);
    assert(close(sv[0]) == 0 && fs_read_response(sv[1]) == NULL && close(sv[1]) == 0);
    test_menu();
    puts("PASS: test_fs_client_cmd");
}
