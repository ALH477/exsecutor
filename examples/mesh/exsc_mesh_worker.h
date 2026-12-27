/* examples/mesh/exsc_mesh_worker.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Capability-safe worker thread multiplexing source-address-aware UDP I/O,
 * epoll + eventfd wakeups, and a mutex-protected multi-peer SessionManager.
 * ZERO global mutable state; strict non-nested lock ordering; clean shutdown
 * verified race-free under ThreadSanitizer (-fsanitize=thread).
 */
#ifndef EXSC_MESH_WORKER_H
#define EXSC_MESH_WORKER_H

#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"

#include <pthread.h>
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>

#define EXSC_MESH_WORKER_MAGIC UINT64_C(0x45585343574F524B) /* "EXSCWORK" */
#define EXSC_MESH_QUEUE_CAP    64U
#define EXSC_MESH_MSG_MAX      1024U

typedef struct {
    uint8_t  peer_pub[32];
    uint8_t  data[EXSC_MESH_MSG_MAX];
    size_t   len;
    uint8_t  is_handshake_init;
    uint8_t  pad[7];
} exsc_mesh_tx_item_t;

typedef struct {
    uint8_t         peer_pub[32];
    exsc_endpoint_t src_ep;
    uint8_t         data[EXSC_MESH_MSG_MAX];
    size_t          len;
} exsc_mesh_rx_item_t;

typedef struct {
    pthread_mutex_t     lock;
    uint32_t            head;
    uint32_t            tail;
    uint32_t            count;
    uint32_t            pad;
    exsc_mesh_tx_item_t items[EXSC_MESH_QUEUE_CAP];
} exsc_mesh_tx_queue_t;

typedef struct {
    pthread_mutex_t     lock;
    pthread_cond_t      cond;
    uint32_t            head;
    uint32_t            tail;
    uint32_t            count;
    uint32_t            pad;
    exsc_mesh_rx_item_t items[EXSC_MESH_QUEUE_CAP];
} exsc_mesh_rx_queue_t;

typedef struct {
    exsc_peer_state_t state;
    uint32_t          send_epoch;
    uint32_t          recv_epoch;
    uint32_t          wire_session_id;
    exsc_endpoint_t   endpoint;
    uint8_t           has_endpoint;
    uint8_t           pad[7];
    uint64_t          roam_count;
    uint64_t          auth_fail_count;
    uint64_t          replay_drop_count;
} exsc_peer_snapshot_t;

/* Explicit capability-bounded worker context (no globals, no ambient state) */
typedef struct {
    uint64_t             magic;
    unsigned char       *crypto_cap;
    exsc_session_mgr_t  *mgr;
    pthread_mutex_t      mgr_lock;
    exsc_udp_socket_t    sock;
    exsc_poller_t        poller;
    exsc_mesh_tx_queue_t tx_q;
    exsc_mesh_rx_queue_t rx_q;
    _Atomic uint32_t     stop_flag;
    _Atomic uint32_t     running;
    _Atomic uint64_t     drop_next_rx; /* Test-only fault injection (0 in normal ops) */
    _Atomic uint64_t     rx_dropped_total;
    pthread_t            thread;
} exsc_mesh_worker_t;

uint64_t exsc_mesh_worker_init(
    exsc_mesh_worker_t *w,
    unsigned char *crypto_cap,
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *bind_ep);

uint64_t exsc_mesh_worker_start(exsc_mesh_worker_t *w);

void exsc_mesh_worker_stop(exsc_mesh_worker_t *w);

/* Stop worker, rebind UDP socket to a new endpoint/port while keeping the
 * exact same SessionManager & active sessions, and restart worker. */
uint64_t exsc_mesh_worker_rebind_and_restart(
    exsc_mesh_worker_t *w,
    const exsc_endpoint_t *new_bind_ep);

void exsc_mesh_worker_destroy(exsc_mesh_worker_t *w);

exsc_endpoint_t exsc_mesh_worker_local_endpoint(const exsc_mesh_worker_t *w);

uint64_t exsc_mesh_worker_enqueue_init(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32]);

uint64_t exsc_mesh_worker_enqueue_send(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32],
    const uint8_t *data,
    size_t len);

/* Pop next authenticated inbound message; waits up to timeout_ms. */
uint64_t exsc_mesh_worker_pop_rx(
    exsc_mesh_worker_t *w,
    exsc_mesh_rx_item_t *out_item,
    int timeout_ms);

uint64_t exsc_mesh_worker_peer_snapshot(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32],
    exsc_peer_snapshot_t *out_snap);

uint64_t exsc_mesh_worker_revoke_peer(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32]);

uint64_t exsc_mesh_worker_rekey_peer(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32]);

#endif /* EXSC_MESH_WORKER_H */
