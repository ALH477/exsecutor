/* examples/mesh/exsc_mesh_net.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Source-address-aware non-blocking UDP networking, epoll + eventfd event
 * polling, monotonic clock capability helper, and strict numeric-only
 * address/DNS policy for Exsecutor's Noise_KK mesh stack.
 */
#ifndef EXSC_MESH_NET_H
#define EXSC_MESH_NET_H

#include <stddef.h>
#include <stdint.h>
#include <sys/socket.h>
#include <netinet/in.h>

/* ---- Error codes (shared across mesh_net, mesh_session, mesh_worker) ---- */
#define EXSC_MESH_OK                  UINT64_C(0)
#define EXSC_MESH_ERR_ARG             UINT64_C(1)
#define EXSC_MESH_ERR_CAP             UINT64_C(2)
#define EXSC_MESH_ERR_DNS_DENIED      UINT64_C(3)
#define EXSC_MESH_ERR_ADDR_FORMAT     UINT64_C(4)
#define EXSC_MESH_ERR_ADDR_POLICY     UINT64_C(5)
#define EXSC_MESH_ERR_IO              UINT64_C(6)
#define EXSC_MESH_ERR_WOULD_BLOCK     UINT64_C(7)
#define EXSC_MESH_ERR_BOUNDS          UINT64_C(8)
#define EXSC_MESH_ERR_STATE           UINT64_C(9)
#define EXSC_MESH_ERR_NOT_FOUND       UINT64_C(10)
#define EXSC_MESH_ERR_FULL            UINT64_C(11)
#define EXSC_MESH_ERR_DUPLICATE       UINT64_C(12)
#define EXSC_MESH_ERR_REVOKED         UINT64_C(13)
#define EXSC_MESH_ERR_AUTH            UINT64_C(14)
#define EXSC_MESH_ERR_REPLAY          UINT64_C(15)
#define EXSC_MESH_ERR_ENDPOINT_PINNED UINT64_C(16)
#define EXSC_MESH_ERR_CRYPTO          UINT64_C(17)
#define EXSC_MESH_ERR_RETRY_EXHAUSTED UINT64_C(18)
#define EXSC_MESH_ERR_REKEY_REQUIRED  UINT64_C(19)
#define EXSC_MESH_ERR_QUEUE_FULL      UINT64_C(20)

/* ---- Address / DNS policy ---- */
#define EXSC_ADDR_POLICY_NUMERIC_ONLY UINT32_C(0) /* Default: inet_pton only, ZERO DNS */
#define EXSC_ADDR_POLICY_DNS_OPT_IN   UINT32_C(1) /* Explicit opt-in only */

#define EXSC_ADDR_FLAG_NONE              UINT32_C(0)
#define EXSC_ADDR_FLAG_ALLOW_PORT_ZERO   UINT32_C(1U << 0) /* For ephemeral local bind */
#define EXSC_ADDR_FLAG_ALLOW_UNSPECIFIED UINT32_C(1U << 1) /* 0.0.0.0 / :: */
#define EXSC_ADDR_FLAG_ALLOW_MULTICAST   UINT32_C(1U << 2) /* 224.0.0.0/4, ff00::/8 */

#define EXSC_ADDR_MAX_HOST_LEN        253U

/* ---- Endpoint ---- */
typedef struct {
    struct sockaddr_storage ss;
    socklen_t len;
    uint16_t  family;
    uint16_t  port;
} exsc_endpoint_t;

/* ---- Non-blocking source-address-aware UDP socket ---- */
#define EXSC_UDP_SOCK_MAGIC UINT64_C(0x4558534355445031) /* "EXSCUDP1" */

typedef struct {
    uint64_t        magic;
    int             fd;
    int             pad;
    exsc_endpoint_t local_ep;
} exsc_udp_socket_t;

/* ---- epoll + eventfd poller ---- */
#define EXSC_POLLER_MAGIC   UINT64_C(0x45585343504F4C31) /* "EXSCPOL1" */

#define EXSC_POLL_NONE      UINT32_C(0)
#define EXSC_POLL_UDP_READ  UINT32_C(1U << 0)
#define EXSC_POLL_WAKE      UINT32_C(1U << 1)
#define EXSC_POLL_TIMEOUT   UINT32_C(1U << 2)
#define EXSC_POLL_ERROR     UINT32_C(1U << 3)

typedef struct {
    uint64_t magic;
    int      epfd;
    int      wakefd;
    int      udp_fd;
    int      pad;
} exsc_poller_t;

/* ---- Address parsing & policy enforcement ---- */
uint64_t exsc_addr_parse(
    const char *host,
    size_t host_len,
    uint16_t port,
    uint32_t policy,
    uint32_t flags,
    exsc_endpoint_t *out);

int exsc_endpoint_equal(const exsc_endpoint_t *a, const exsc_endpoint_t *b);

uint64_t exsc_endpoint_format(const exsc_endpoint_t *ep, char *buf, size_t cap);

/* ---- UDP socket API ---- */
uint64_t exsc_udp_open(const exsc_endpoint_t *bind_ep, exsc_udp_socket_t *out);

uint64_t exsc_udp_recvfrom(
    exsc_udp_socket_t *sock,
    uint8_t *buf,
    size_t cap,
    size_t *out_len,
    exsc_endpoint_t *src_out);

uint64_t exsc_udp_sendto(
    exsc_udp_socket_t *sock,
    const exsc_endpoint_t *dst,
    const uint8_t *buf,
    size_t len);

void exsc_udp_close(exsc_udp_socket_t *sock);

/* ---- epoll + eventfd poller API ---- */
uint64_t exsc_poller_init(exsc_poller_t *poller, int udp_fd);

uint64_t exsc_poller_wait(
    exsc_poller_t *poller,
    int timeout_ms,
    uint32_t *events_out);

uint64_t exsc_poller_wake(exsc_poller_t *poller);

void exsc_poller_destroy(exsc_poller_t *poller);

/* ---- Monotonic clock helper (host-side capability bridge) ---- */
uint64_t exsc_monotonic_ns(void);

#endif /* EXSC_MESH_NET_H */
