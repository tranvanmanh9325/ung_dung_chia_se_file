#include "net_io.h"
#include "protocol.h"

#include <errno.h>
#include <string.h>
#include <sys/socket.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

void net_stream_init(net_stream_t *s)
{
    if (s == NULL) {
        return;
    }
    s->len = 0;
}

/* Nap du lieu moi nhan tu recv() vao cuoi bo dem luong TCP */
int net_stream_feed(net_stream_t *s, const char *data, size_t n)
{
    if (s == NULL || (n > 0 && data == NULL)) {
        return -1;
    }
    if (n == 0) {
        return 0;
    }
    if (n > NET_STREAM_BUF_SIZE - s->len) {
        return -1;
    }

    memcpy(s->buf + s->len, data, n);
    s->len += n;
    return 0;
}

/* Tach 1 dong ket thuc bang '\n' (bo '\r' truoc do) va don phan con du ve dau buffer */
int net_stream_next_line(net_stream_t *s, char *out_line, size_t out_size)
{
    if (s == NULL || out_line == NULL || out_size == 0) {
        return -1;
    }

    char *nl = memchr(s->buf, '\n', s->len);
    if (nl == NULL) {
        if (s->len >= NET_STREAM_BUF_SIZE || s->len > out_size ||
            (s->len == out_size && s->buf[out_size - 1] != '\r')) {
            return -1;
        }
        return 0;
    }

    size_t nl_idx = (size_t)(nl - s->buf);
    size_t line_len = nl_idx;
    if (line_len > 0 && s->buf[line_len - 1] == '\r') {
        line_len--;
    }

    if (line_len >= out_size) {
        return -1;
    }

    memcpy(out_line, s->buf, line_len);
    out_line[line_len] = '\0';

    size_t consumed = nl_idx + 1;
    size_t remaining = s->len - consumed;
    if (remaining > 0) {
        memmove(s->buf, s->buf + consumed, remaining);
    }
    s->len = remaining;
    return 1;
}

ssize_t net_send_all(int fd, const void *buf, size_t len)
{
    if (fd < 0 || (len > 0 && buf == NULL)) {
        return -1;
    }

    const char *ptr = (const char *)buf;
    size_t total = 0;

    while (total < len) {
        ssize_t n = send(fd, ptr + total, len - total, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        total += (size_t)n;
    }

    return (ssize_t)total;
}

ssize_t net_recv_exact(int fd, void *buf, size_t len)
{
    if (fd < 0 || (len > 0 && buf == NULL)) {
        return -1;
    }
    if (len == 0) {
        return 0;
    }

    char *ptr = (char *)buf;
    size_t total = 0;

    while (total < len) {
        ssize_t n = recv(fd, ptr + total, len - total, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return 0;
        }
        total += (size_t)n;
    }

    return (ssize_t)total;
}

int net_send_response(int fd, int code, const char *message, const char *data)
{
    char line[PROTO_MAX_LINE_LEN];
    int len = proto_format_response(line, sizeof(line), code, message, data);
    if (len < 0) {
        return -1;
    }
    return (net_send_all(fd, line, (size_t)len) == (ssize_t)len) ? 0 : -1;
}

int net_read_line_blocking(int fd, net_stream_t *s, char *out_line, size_t out_size)
{
    if (fd < 0 || s == NULL || out_line == NULL || out_size == 0) {
        return -1;
    }

    int rc = net_stream_next_line(s, out_line, out_size);
    if (rc != 0) {
        return rc;
    }

    for (;;) {
        size_t avail = NET_STREAM_BUF_SIZE - s->len;
        if (avail == 0) {
            return -1;
        }

        char tmp[4096];
        size_t to_read = avail < sizeof(tmp) ? avail : sizeof(tmp);
        ssize_t n = recv(fd, tmp, to_read, 0);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return 0;
        }

        if (net_stream_feed(s, tmp, (size_t)n) < 0) {
            return -1;
        }

        rc = net_stream_next_line(s, out_line, out_size);
        if (rc != 0) {
            return rc;
        }
    }
}
