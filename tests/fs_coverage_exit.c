#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stddef.h>
#include <stdlib.h>
#include <sys/socket.h>

static volatile sig_atomic_t stopped;
static int control_listener;

static void stop(int sig)
{
    (void)sig;
    stopped = 1;
}

__attribute__((constructor)) static void setup(void)
{
    struct sigaction sa = { .sa_handler = stop };
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
}

int __real_accept(int fd, struct sockaddr *addr, socklen_t *len);
int __real_start_server(int port);

int __wrap_start_server(int port)
{
    control_listener = __real_start_server(port);
    return control_listener;
}

int __wrap_accept(int fd, struct sockaddr *addr, socklen_t *len)
{
    if (fd != control_listener) return __real_accept(fd, addr, len);
    /* Ghi gcov khi server test dừng. */
    struct pollfd p = { .fd = fd, .events = POLLIN };
    while (!stopped) {
        int ready = poll(&p, 1, 100);
        if (ready > 0 && !stopped) return __real_accept(fd, addr, len);
        if (ready < 0 && errno != EINTR) return -1;
    }
    exit(EXIT_SUCCESS);
}
