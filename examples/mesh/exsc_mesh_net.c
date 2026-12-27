/* examples/mesh/exsc_mesh_net.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Source-address-aware non-blocking UDP networking, epoll + eventfd poller,
 * and strict numeric-only address/DNS policy implementation.
 */
#define _GNU_SOURCE

#include "exsc_mesh_net.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netdb.h>
#include <stdio.h>
#include <string.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <time.h>
#include <unistd.h>

static int is_ipv4_unspecified(const struct in_addr *a)
{
    return a->s_addr == htonl(INADDR_ANY);
}

static int is_ipv4_multicast(const struct in_addr *a)
{
    uint32_t h = ntohl(a->s_addr);
    return (h & UINT32_C(0xF0000000)) == UINT32_C(0xE0000000);
}

static int is_ipv6_unspecified(const struct in6_addr *a)
{
    return IN6_IS_ADDR_UNSPECIFIED(a) != 0;
}

static int is_ipv6_multicast(const struct in6_addr *a)
{
    return IN6_IS_ADDR_MULTICAST(a) != 0;
}

static uint64_t validate_endpoint_policy(const exsc_endpoint_t *ep, uint32_t flags)
{
    if (ep->port == 0 && (flags & EXSC_ADDR_FLAG_ALLOW_PORT_ZERO) == 0) {
        return EXSC_MESH_ERR_ADDR_POLICY;
    }
    if (ep->family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&ep->ss;
        if (is_ipv4_unspecified(&sin->sin_addr) &&
            (flags & EXSC_ADDR_FLAG_ALLOW_UNSPECIFIED) == 0) {
            return EXSC_MESH_ERR_ADDR_POLICY;
        }
        if (is_ipv4_multicast(&sin->sin_addr) &&
            (flags & EXSC_ADDR_FLAG_ALLOW_MULTICAST) == 0) {
            return EXSC_MESH_ERR_ADDR_POLICY;
        }
        return EXSC_MESH_OK;
    }
    if (ep->family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&ep->ss;
        if (is_ipv6_unspecified(&sin6->sin6_addr) &&
            (flags & EXSC_ADDR_FLAG_ALLOW_UNSPECIFIED) == 0) {
            return EXSC_MESH_ERR_ADDR_POLICY;
        }
        if (is_ipv6_multicast(&sin6->sin6_addr) &&
            (flags & EXSC_ADDR_FLAG_ALLOW_MULTICAST) == 0) {
            return EXSC_MESH_ERR_ADDR_POLICY;
        }
        return EXSC_MESH_OK;
    }
    return EXSC_MESH_ERR_ADDR_FORMAT;
}

static int looks_like_hostname(const char *s, size_t len)
{
    size_t i;
    int has_alpha = 0;
    for (i = 0; i < len; i++) {
        unsigned char c = (unsigned char)s[i];
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            has_alpha = 1;
        } else if (!((c >= '0' && c <= '9') || c == '.' || c == '-')) {
            return 0;
        }
    }
    return has_alpha;
}

uint64_t exsc_addr_parse(
    const char *host,
    size_t host_len,
    uint16_t port,
    uint32_t policy,
    uint32_t flags,
    exsc_endpoint_t *out)
{
    char buf[EXSC_ADDR_MAX_HOST_LEN + 1];
    size_t i;
    const char *parse_ptr = buf;
    size_t parse_len = host_len;
    struct in_addr v4;
    struct in6_addr v6;

    if (host == NULL || out == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (policy != EXSC_ADDR_POLICY_NUMERIC_ONLY &&
        policy != EXSC_ADDR_POLICY_DNS_OPT_IN) {
        return EXSC_MESH_ERR_ARG;
    }
    if (host_len == 0 || host_len > EXSC_ADDR_MAX_HOST_LEN) {
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }

    /* Strict hygiene: reject embedded NULs, whitespace, and control chars. */
    for (i = 0; i < host_len; i++) {
        unsigned char c = (unsigned char)host[i];
        if (c <= 0x20 || c >= 0x7F) {
            return EXSC_MESH_ERR_ADDR_FORMAT;
        }
    }

    memcpy(buf, host, host_len);
    buf[host_len] = '\0';

    /* Strip optional brackets for IPv6 literals like "[::1]". */
    if (parse_len >= 2 && buf[0] == '[' && buf[parse_len - 1] == ']') {
        buf[parse_len - 1] = '\0';
        parse_ptr = buf + 1;
        parse_len -= 2;
        if (parse_len == 0) {
            return EXSC_MESH_ERR_ADDR_FORMAT;
        }
    }

    memset(out, 0, sizeof(*out));

    /* 1. Try strict numeric IPv4 literal via inet_pton (never DNS). */
    if (inet_pton(AF_INET, parse_ptr, &v4) == 1) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&out->ss;
        sin->sin_family = AF_INET;
        sin->sin_port = htons(port);
        sin->sin_addr = v4;
        out->len = (socklen_t)sizeof(struct sockaddr_in);
        out->family = AF_INET;
        out->port = port;
        return validate_endpoint_policy(out, flags);
    }

    /* 2. Try strict numeric IPv6 literal via inet_pton (never DNS). */
    if (inet_pton(AF_INET6, parse_ptr, &v6) == 1) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&out->ss;
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = htons(port);
        sin6->sin6_addr = v6;
        out->len = (socklen_t)sizeof(struct sockaddr_in6);
        out->family = AF_INET6;
        out->port = port;
        return validate_endpoint_policy(out, flags);
    }

    /* 3. Not a numeric literal: enforce DNS policy strictly. */
    if (policy == EXSC_ADDR_POLICY_NUMERIC_ONLY) {
        if (looks_like_hostname(parse_ptr, parse_len)) {
            return EXSC_MESH_ERR_DNS_DENIED;
        }
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }

    /* Explicit DNS opt-in path (never reached under default NUMERIC_ONLY). */
    {
        struct addrinfo hints;
        struct addrinfo *res = NULL;
        char port_str[16];
        int gai_rc;

        memset(&hints, 0, sizeof(hints));
        hints.ai_family = AF_UNSPEC;
        hints.ai_socktype = SOCK_DGRAM;
        snprintf(port_str, sizeof(port_str), "%u", (unsigned)port);

        gai_rc = getaddrinfo(parse_ptr, port_str, &hints, &res);
        if (gai_rc != 0 || res == NULL) {
            return EXSC_MESH_ERR_ADDR_FORMAT;
        }
        if (res->ai_addrlen > sizeof(out->ss)) {
            freeaddrinfo(res);
            return EXSC_MESH_ERR_BOUNDS;
        }
        memcpy(&out->ss, res->ai_addr, res->ai_addrlen);
        out->len = (socklen_t)res->ai_addrlen;
        out->family = (uint16_t)res->ai_family;
        out->port = port;
        freeaddrinfo(res);
        return validate_endpoint_policy(out, flags);
    }
}

int exsc_endpoint_equal(const exsc_endpoint_t *a, const exsc_endpoint_t *b)
{
    if (a == NULL || b == NULL) {
        return 0;
    }
    if (a->family != b->family || a->port != b->port) {
        return 0;
    }
    if (a->family == AF_INET) {
        const struct sockaddr_in *sa = (const struct sockaddr_in *)&a->ss;
        const struct sockaddr_in *sb = (const struct sockaddr_in *)&b->ss;
        return sa->sin_addr.s_addr == sb->sin_addr.s_addr &&
               sa->sin_port == sb->sin_port;
    }
    if (a->family == AF_INET6) {
        const struct sockaddr_in6 *sa = (const struct sockaddr_in6 *)&a->ss;
        const struct sockaddr_in6 *sb = (const struct sockaddr_in6 *)&b->ss;
        return memcmp(&sa->sin6_addr, &sb->sin6_addr, sizeof(sa->sin6_addr)) == 0 &&
               sa->sin6_port == sb->sin6_port;
    }
    return 0;
}

uint64_t exsc_endpoint_format(const exsc_endpoint_t *ep, char *buf, size_t cap)
{
    char addr_str[INET6_ADDRSTRLEN];
    int n;

    if (ep == NULL || buf == NULL || cap < 8) {
        return EXSC_MESH_ERR_ARG;
    }
    if (ep->family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&ep->ss;
        if (inet_ntop(AF_INET, &sin->sin_addr, addr_str, sizeof(addr_str)) == NULL) {
            return EXSC_MESH_ERR_ADDR_FORMAT;
        }
        n = snprintf(buf, cap, "%s:%u", addr_str, (unsigned)ep->port);
    } else if (ep->family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&ep->ss;
        if (inet_ntop(AF_INET6, &sin6->sin6_addr, addr_str, sizeof(addr_str)) == NULL) {
            return EXSC_MESH_ERR_ADDR_FORMAT;
        }
        n = snprintf(buf, cap, "[%s]:%u", addr_str, (unsigned)ep->port);
    } else {
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }
    if (n < 0 || (size_t)n >= cap) {
        return EXSC_MESH_ERR_BOUNDS;
    }
    return EXSC_MESH_OK;
}

uint64_t exsc_udp_open(const exsc_endpoint_t *bind_ep, exsc_udp_socket_t *out)
{
    int fd;
    socklen_t slen;

    if (bind_ep == NULL || out == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (bind_ep->family != AF_INET && bind_ep->family != AF_INET6) {
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }

    memset(out, 0, sizeof(*out));
    out->fd = -1;

    fd = socket(bind_ep->family, SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return EXSC_MESH_ERR_IO;
    }

    if (bind_ep->family == AF_INET6) {
        int v6only = 1;
        (void)setsockopt(fd, IPPROTO_IPV6, IPV6_V6ONLY, &v6only, sizeof(v6only));
    }

    if (bind(fd, (const struct sockaddr *)&bind_ep->ss, bind_ep->len) != 0) {
        close(fd);
        return EXSC_MESH_ERR_IO;
    }

    slen = (socklen_t)sizeof(out->local_ep.ss);
    if (getsockname(fd, (struct sockaddr *)&out->local_ep.ss, &slen) != 0) {
        close(fd);
        return EXSC_MESH_ERR_IO;
    }
    out->local_ep.len = slen;
    out->local_ep.family = bind_ep->family;
    if (bind_ep->family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&out->local_ep.ss;
        out->local_ep.port = ntohs(sin->sin_port);
    } else {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&out->local_ep.ss;
        out->local_ep.port = ntohs(sin6->sin6_port);
    }

    out->fd = fd;
    out->magic = EXSC_UDP_SOCK_MAGIC;
    return EXSC_MESH_OK;
}

uint64_t exsc_udp_recvfrom(
    exsc_udp_socket_t *sock,
    uint8_t *buf,
    size_t cap,
    size_t *out_len,
    exsc_endpoint_t *src_out)
{
    struct sockaddr_storage ss;
    socklen_t slen = (socklen_t)sizeof(ss);
    ssize_t r;

    if (sock == NULL || buf == NULL || out_len == NULL || src_out == NULL || cap == 0) {
        return EXSC_MESH_ERR_ARG;
    }
    if (sock->magic != EXSC_UDP_SOCK_MAGIC || sock->fd < 0) {
        return EXSC_MESH_ERR_STATE;
    }

    memset(&ss, 0, sizeof(ss));
    r = recvfrom(sock->fd, buf, cap, 0, (struct sockaddr *)&ss, &slen);
    if (r < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return EXSC_MESH_ERR_WOULD_BLOCK;
        }
        return EXSC_MESH_ERR_IO;
    }

    memset(src_out, 0, sizeof(*src_out));
    memcpy(&src_out->ss, &ss, slen);
    src_out->len = slen;
    src_out->family = (uint16_t)ss.ss_family;
    if (ss.ss_family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&ss;
        src_out->port = ntohs(sin->sin_port);
    } else if (ss.ss_family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&ss;
        src_out->port = ntohs(sin6->sin6_port);
    } else {
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }

    *out_len = (size_t)r;
    return EXSC_MESH_OK;
}

uint64_t exsc_udp_sendto(
    exsc_udp_socket_t *sock,
    const exsc_endpoint_t *dst,
    const uint8_t *buf,
    size_t len)
{
    ssize_t w;

    if (sock == NULL || dst == NULL || (buf == NULL && len > 0)) {
        return EXSC_MESH_ERR_ARG;
    }
    if (sock->magic != EXSC_UDP_SOCK_MAGIC || sock->fd < 0) {
        return EXSC_MESH_ERR_STATE;
    }
    if (dst->family != sock->local_ep.family) {
        return EXSC_MESH_ERR_ADDR_FORMAT;
    }

    w = sendto(sock->fd, buf, len, MSG_NOSIGNAL,
               (const struct sockaddr *)&dst->ss, dst->len);
    if (w < 0) {
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            return EXSC_MESH_ERR_WOULD_BLOCK;
        }
        return EXSC_MESH_ERR_IO;
    }
    if ((size_t)w != len) {
        return EXSC_MESH_ERR_IO;
    }
    return EXSC_MESH_OK;
}

void exsc_udp_close(exsc_udp_socket_t *sock)
{
    if (sock == NULL) {
        return;
    }
    if (sock->magic == EXSC_UDP_SOCK_MAGIC && sock->fd >= 0) {
        close(sock->fd);
    }
    memset(sock, 0, sizeof(*sock));
    sock->fd = -1;
}

uint64_t exsc_poller_init(exsc_poller_t *poller, int udp_fd)
{
    int epfd = -1;
    int wakefd = -1;
    struct epoll_event ev;

    if (poller == NULL || udp_fd < 0) {
        return EXSC_MESH_ERR_ARG;
    }
    memset(poller, 0, sizeof(*poller));
    poller->epfd = -1;
    poller->wakefd = -1;
    poller->udp_fd = -1;

    epfd = epoll_create1(EPOLL_CLOEXEC);
    if (epfd < 0) {
        return EXSC_MESH_ERR_IO;
    }
    wakefd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (wakefd < 0) {
        close(epfd);
        return EXSC_MESH_ERR_IO;
    }

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.u32 = EXSC_POLL_UDP_READ;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, udp_fd, &ev) != 0) {
        close(wakefd);
        close(epfd);
        return EXSC_MESH_ERR_IO;
    }

    memset(&ev, 0, sizeof(ev));
    ev.events = EPOLLIN;
    ev.data.u32 = EXSC_POLL_WAKE;
    if (epoll_ctl(epfd, EPOLL_CTL_ADD, wakefd, &ev) != 0) {
        close(wakefd);
        close(epfd);
        return EXSC_MESH_ERR_IO;
    }

    poller->epfd = epfd;
    poller->wakefd = wakefd;
    poller->udp_fd = udp_fd;
    poller->magic = EXSC_POLLER_MAGIC;
    return EXSC_MESH_OK;
}

uint64_t exsc_poller_wait(
    exsc_poller_t *poller,
    int timeout_ms,
    uint32_t *events_out)
{
    struct epoll_event evs[4];
    int n;
    int i;
    uint32_t mask = EXSC_POLL_NONE;

    if (poller == NULL || events_out == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (poller->magic != EXSC_POLLER_MAGIC || poller->epfd < 0) {
        return EXSC_MESH_ERR_STATE;
    }

    do {
        n = epoll_wait(poller->epfd, evs, 4, timeout_ms);
    } while (n < 0 && errno == EINTR);

    if (n < 0) {
        return EXSC_MESH_ERR_IO;
    }
    if (n == 0) {
        *events_out = EXSC_POLL_TIMEOUT;
        return EXSC_MESH_OK;
    }

    for (i = 0; i < n; i++) {
        if (evs[i].events & (EPOLLERR | EPOLLHUP)) {
            mask |= EXSC_POLL_ERROR;
        }
        if (evs[i].data.u32 == EXSC_POLL_UDP_READ && (evs[i].events & EPOLLIN)) {
            mask |= EXSC_POLL_UDP_READ;
        } else if (evs[i].data.u32 == EXSC_POLL_WAKE && (evs[i].events & EPOLLIN)) {
            uint64_t val = 0;
            while (read(poller->wakefd, &val, sizeof(val)) == (ssize_t)sizeof(val)) {
                /* drain */
            }
            mask |= EXSC_POLL_WAKE;
        }
    }

    *events_out = mask;
    return EXSC_MESH_OK;
}

uint64_t exsc_poller_wake(exsc_poller_t *poller)
{
    uint64_t one = 1;
    ssize_t w;

    if (poller == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (poller->magic != EXSC_POLLER_MAGIC || poller->wakefd < 0) {
        return EXSC_MESH_ERR_STATE;
    }
    w = write(poller->wakefd, &one, sizeof(one));
    if (w < 0 && errno != EAGAIN) {
        return EXSC_MESH_ERR_IO;
    }
    return EXSC_MESH_OK;
}

void exsc_poller_destroy(exsc_poller_t *poller)
{
    if (poller == NULL) {
        return;
    }
    if (poller->magic == EXSC_POLLER_MAGIC) {
        if (poller->wakefd >= 0) {
            close(poller->wakefd);
        }
        if (poller->epfd >= 0) {
            close(poller->epfd);
        }
    }
    memset(poller, 0, sizeof(*poller));
    poller->epfd = -1;
    poller->wakefd = -1;
    poller->udp_fd = -1;
}

uint64_t exsc_monotonic_ns(void)
{
    struct timespec ts;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0) {
        return 0;
    }
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}
