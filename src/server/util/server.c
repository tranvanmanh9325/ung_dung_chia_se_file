#include "server.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "../../common/net_io.h"
#include "../../common/protocol.h"
#include "logger.h"
#include "server_utils.h"

static int set_fd_nonblock(int fd)
{
    int flags = fcntl(fd, F_GETFL, 0);
    if (flags < 0) {
        return -1;
    }
    return fcntl(fd, F_SETFL, flags | O_NONBLOCK);
}

static void format_client_addr(const struct sockaddr_in *addr, char *out, size_t out_size)
{
    char ip[INET_ADDRSTRLEN] = "0.0.0.0";
    inet_ntop(AF_INET, &addr->sin_addr, ip, sizeof(ip));
    snprintf(out, out_size, "%s:%u", ip, (unsigned int)ntohs(addr->sin_port));
}

int server_init(FileShareServer *srv,
                uint16_t port,
                size_t max_clients,
                int idle_timeout_sec,
                PGconn *db,
                const char *storage_root)
{
    if (srv == NULL) {
        return -1;
    }

    memset(srv, 0, sizeof(*srv));
    srv->listen_fd = -1;
    srv->wakeup_pipe[0] = -1;
    srv->wakeup_pipe[1] = -1;

    const char *root = (storage_root != NULL && storage_root[0] != '\0') ? storage_root : "root";
    if (fs_mkdir_p(root) != 0) {
        return -1;
    }

    if (session_manager_init(&srv->sessions, max_clients, idle_timeout_sec) != 0) {
        return -1;
    }

    int lfd = socket(AF_INET, SOCK_STREAM, 0);
    if (lfd < 0) {
        session_manager_destroy(&srv->sessions);
        return -1;
    }

    int opt = 1;
    setsockopt(lfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    if (set_fd_nonblock(lfd) < 0) {
        close(lfd);
        session_manager_destroy(&srv->sessions);
        return -1;
    }

    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_ANY);
    addr.sin_port = htons(port);

    if (bind(lfd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        listen(lfd, 64) < 0) {
        close(lfd);
        session_manager_destroy(&srv->sessions);
        return -1;
    }

    socklen_t alen = sizeof(addr);
    if (getsockname(lfd, (struct sockaddr *)&addr, &alen) == 0) {
        srv->port = ntohs(addr.sin_port);
    } else {
        srv->port = port;
    }

    if (pipe(srv->wakeup_pipe) < 0) {
        close(lfd);
        session_manager_destroy(&srv->sessions);
        return -1;
    }
    set_fd_nonblock(srv->wakeup_pipe[0]);
    set_fd_nonblock(srv->wakeup_pipe[1]);

    srv->listen_fd = lfd;
    srv->ctx.db = db;
    srv->ctx.sessions = &srv->sessions;
    srv->ctx.storage_root = root;
    srv->running = 1;

    logger_log(LOG_INFO, "server", 0, "SERVER_START", 0, (long)srv->port,
               RESP_CONN_OK, "TCP FileShare server initialized");
    return 0;
}

static void handle_accept(FileShareServer *srv)
{
    for (;;) {
        struct sockaddr_in cli_addr;
        socklen_t cli_len = sizeof(cli_addr);
        int cfd = accept(srv->listen_fd, (struct sockaddr *)&cli_addr, &cli_len);
        if (cfd < 0) {
            if (errno == EINTR) {
                continue;
            }
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                break;
            }
            break;
        }

        struct timeval tv;
        tv.tv_sec = 5;
        tv.tv_usec = 0;
        setsockopt(cfd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

        char addr_str[64];
        format_client_addr(&cli_addr, addr_str, sizeof(addr_str));

        Session *s = session_create(&srv->sessions, cfd, addr_str);
        if (s == NULL) {
            net_send_response(cfd, RESP_CONN_LIMIT, "Connection Limit Reached", NULL);
            logger_log(LOG_WARN, addr_str, 0, "CONNECT", 0, 0,
                       RESP_CONN_LIMIT, "Rejected connection: max clients reached");
            close(cfd);
            continue;
        }

        net_send_response(cfd, RESP_CONN_OK, "Connection Successful", NULL);
        logger_log(LOG_INFO, addr_str, 0, "CONNECT", 0, (long)cfd,
                   RESP_CONN_OK, "Client connected");
    }
}

/* Doc du lieu non-blocking vao stream va rut tung dong lenh hoan chinh truoc khi doc tiep */
static void handle_client_readable(FileShareServer *srv, int cfd)
{
    Session *s = session_find_by_fd(&srv->sessions, cfd);
    if (s == NULL) {
        return;
    }

    bool should_close = false;

    for (;;) {
        size_t avail = NET_STREAM_BUF_SIZE - s->stream.len;
        if (avail == 0) {
            net_send_response(cfd, RESP_INVALID_SYNTAX, "Invalid Syntax", "Line too long");
            logger_log(LOG_WARN, s->client_addr, s->user_id, "RECV", 0, 0,
                       RESP_INVALID_SYNTAX, "Input buffer overflow");
            should_close = true;
            break;
        }

        char tmp[4096];
        size_t to_read = avail < sizeof(tmp) ? avail : sizeof(tmp);
        ssize_t n = recv(cfd, tmp, to_read, MSG_DONTWAIT);
        if (n > 0) {
            if (net_stream_feed(&s->stream, tmp, (size_t)n) < 0) {
                net_send_response(cfd, RESP_INVALID_SYNTAX, "Invalid Syntax", "Line too long");
                should_close = true;
                break;
            }
        } else if (n == 0) {
            logger_log(LOG_INFO, s->client_addr, s->user_id, "DISCONNECT",
                       s->current_group_id, s->user_id, RESP_DISCONNECTED,
                       "Client closed connection");
            should_close = true;
        } else if (errno == EINTR) {
            continue;
        } else if (errno == EAGAIN || errno == EWOULDBLOCK) {
            break;
        } else {
            logger_log(LOG_WARN, s->client_addr, s->user_id, "DISCONNECT",
                       s->current_group_id, s->user_id, RESP_DISCONNECTED,
                       "Socket read error");
            should_close = true;
        }

        /* Drain all complete lines before reading more from socket */
        char line[PROTO_MAX_LINE_LEN];
        for (;;) {
            int rc = net_stream_next_line(&s->stream, line, sizeof(line));
            if (rc < 0) {
                net_send_response(cfd, RESP_INVALID_SYNTAX, "Invalid Syntax", "Line too long");
                should_close = true;
                break;
            }
            if (rc == 0) {
                break;
            }
            session_touch(s, time(NULL));
            if (router_dispatch(&srv->ctx, s, line) != 0) {
                should_close = true;
                break;
            }
        }

        if (should_close) {
            break;
        }
    }

    if (should_close) {
        session_remove(&srv->sessions, cfd);
    }
}

static void sweep_expired_sessions(FileShareServer *srv)
{
    if (srv->sessions.idle_timeout_sec <= 0) {
        return;
    }

    time_t now = time(NULL);
    int expired_fds[128];
    size_t n_expired = 0;

    pthread_mutex_lock(&srv->sessions.lock);
    for (Session *cur = srv->sessions.head; cur != NULL && n_expired < 128; cur = cur->next) {
        if (session_is_expired(cur, now, srv->sessions.idle_timeout_sec)) {
            expired_fds[n_expired++] = cur->control_fd;
        }
    }
    pthread_mutex_unlock(&srv->sessions.lock);

    for (size_t i = 0; i < n_expired; ++i) {
        Session *s = session_find_by_fd(&srv->sessions, expired_fds[i]);
        if (s != NULL) {
            net_send_response(s->control_fd, RESP_SESSION_EXPIRED, "Session Expired", NULL);
            logger_log(LOG_WARN, s->client_addr, s->user_id, "SESSION_EXPIRED",
                       s->current_group_id, s->user_id, RESP_SESSION_EXPIRED,
                       "Idle session timed out");
            session_remove(&srv->sessions, expired_fds[i]);
        }
    }
}

int server_run(FileShareServer *srv)
{
    if (srv == NULL || srv->listen_fd < 0) {
        return -1;
    }

    size_t cap = 64;
    struct pollfd *fds = calloc(cap, sizeof(struct pollfd));
    if (fds == NULL) {
        return -1;
    }

    while (srv->running) {
        pthread_mutex_lock(&srv->sessions.lock);
        size_t need = 2 + srv->sessions.count;
        if (need > cap) {
            struct pollfd *grown = realloc(fds, need * sizeof(struct pollfd));
            if (grown == NULL) {
                pthread_mutex_unlock(&srv->sessions.lock);
                free(fds);
                return -1;
            }
            fds = grown;
            cap = need;
        }

        /* Sap xep mang pollfd: fds[0] = listen_fd, fds[1] = wakeup_pipe, fds[2..] = cac client */
        nfds_t nfds = 0;
        fds[nfds].fd = srv->listen_fd;
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;

        fds[nfds].fd = srv->wakeup_pipe[0];
        fds[nfds].events = POLLIN;
        fds[nfds].revents = 0;
        nfds++;

        for (Session *cur = srv->sessions.head; cur != NULL; cur = cur->next) {
            fds[nfds].fd = cur->control_fd;
            fds[nfds].events = POLLIN;
            fds[nfds].revents = 0;
            nfds++;
        }
        pthread_mutex_unlock(&srv->sessions.lock);

        /* Cho su kien I/O toi da 500ms roi kiem tra phien het han */
        int ready = poll(fds, nfds, 500);
        if (ready < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        if (fds[1].revents & POLLIN) {
            char drain[64];
            while (read(srv->wakeup_pipe[0], drain, sizeof(drain)) > 0) {
            }
            if (!srv->running) {
                break;
            }
        }

        if (fds[0].revents & POLLIN) {
            handle_accept(srv);
        }

        for (nfds_t i = 2; i < nfds; ++i) {
            if (fds[i].revents == 0) {
                continue;
            }
            if (fds[i].revents & POLLIN) {
                handle_client_readable(srv, fds[i].fd);
            } else if (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                Session *s = session_find_by_fd(&srv->sessions, fds[i].fd);
                if (s != NULL) {
                    logger_log(LOG_INFO, s->client_addr, s->user_id, "DISCONNECT",
                               s->current_group_id, s->user_id, RESP_DISCONNECTED,
                               "Peer hung up");
                    session_remove(&srv->sessions, fds[i].fd);
                }
            }
        }

        sweep_expired_sessions(srv);
    }

    free(fds);
    logger_log(LOG_INFO, "server", 0, "SERVER_STOP", 0, (long)srv->port,
               RESP_DISCONNECTED, "Server stopped gracefully");
    return 0;
}

void server_stop(FileShareServer *srv)
{
    if (srv == NULL) {
        return;
    }
    srv->running = 0;
    if (srv->wakeup_pipe[1] >= 0) {
        char byte = 'q';
        ssize_t ignored = write(srv->wakeup_pipe[1], &byte, 1);
        (void)ignored;
    }
}

void server_destroy(FileShareServer *srv)
{
    if (srv == NULL) {
        return;
    }
    session_manager_destroy(&srv->sessions);
    if (srv->listen_fd >= 0) {
        close(srv->listen_fd);
        srv->listen_fd = -1;
    }
    if (srv->wakeup_pipe[0] >= 0) {
        close(srv->wakeup_pipe[0]);
        srv->wakeup_pipe[0] = -1;
    }
    if (srv->wakeup_pipe[1] >= 0) {
        close(srv->wakeup_pipe[1]);
        srv->wakeup_pipe[1] = -1;
    }
}
