/* examples/mesh/exsc_mesh_worker.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Capability-safe UDP + epoll worker thread implementation.
 */
#define _GNU_SOURCE

#include "exsc_mesh_worker.h"

#include <errno.h>
#include <openssl/crypto.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static int tx_pop(exsc_mesh_tx_queue_t *q, exsc_mesh_tx_item_t *out)
{
    int got = 0;
    pthread_mutex_lock(&q->lock);
    if (q->count > 0) {
        *out = q->items[q->head];
        q->head = (q->head + 1U) % EXSC_MESH_QUEUE_CAP;
        q->count -= 1U;
        got = 1;
    }
    pthread_mutex_unlock(&q->lock);
    return got;
}

static uint64_t tx_push(exsc_mesh_tx_queue_t *q, const exsc_mesh_tx_item_t *item)
{
    uint64_t rc = EXSC_MESH_OK;
    pthread_mutex_lock(&q->lock);
    if (q->count >= EXSC_MESH_QUEUE_CAP) {
        rc = EXSC_MESH_ERR_QUEUE_FULL;
    } else {
        q->items[q->tail] = *item;
        q->tail = (q->tail + 1U) % EXSC_MESH_QUEUE_CAP;
        q->count += 1U;
    }
    pthread_mutex_unlock(&q->lock);
    return rc;
}

static void rx_push(exsc_mesh_rx_queue_t *q, const exsc_mesh_rx_item_t *item)
{
    pthread_mutex_lock(&q->lock);
    if (q->count < EXSC_MESH_QUEUE_CAP) {
        q->items[q->tail] = *item;
        q->tail = (q->tail + 1U) % EXSC_MESH_QUEUE_CAP;
        q->count += 1U;
        pthread_cond_broadcast(&q->cond);
    }
    pthread_mutex_unlock(&q->lock);
}

static void *worker_thread_main(void *arg)
{
    exsc_mesh_worker_t *w = (exsc_mesh_worker_t *)arg;
    exsc_mesh_out_pkt_t *out_pkt = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*out_pkt));
    exsc_mesh_out_pkt_t *reply_pkt = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*reply_pkt));
    exsc_mesh_out_pkt_t *tick_pkts = (exsc_mesh_out_pkt_t *)calloc(8, sizeof(*tick_pkts));
    uint8_t *rx_buf = (uint8_t *)calloc(1, EXSC_MESH_MAX_PKT_LEN);
    exsc_mesh_tx_item_t *tx_item = (exsc_mesh_tx_item_t *)calloc(1, sizeof(*tx_item));
    exsc_mesh_rx_item_t *rx_item = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx_item));

    if (out_pkt == NULL || reply_pkt == NULL || tick_pkts == NULL ||
        rx_buf == NULL || tx_item == NULL || rx_item == NULL) {
        goto done;
    }

    while (atomic_load_explicit(&w->stop_flag, memory_order_acquire) == 0) {
        uint64_t now_ns = exsc_monotonic_ns();
        uint32_t events = 0;
        size_t tick_count = 0;
        size_t i;

        /* 1. Drain outbound queue (non-nested locks; sendto with zero locks held) */
        while (tx_pop(&w->tx_q, tx_item)) {
            uint64_t rc;
            now_ns = exsc_monotonic_ns();
            pthread_mutex_lock(&w->mgr_lock);
            if (tx_item->is_handshake_init) {
                rc = exsc_session_mgr_initiate(w->mgr, tx_item->peer_pub, now_ns, out_pkt);
            } else {
                rc = exsc_session_mgr_send(w->mgr, tx_item->peer_pub,
                                           tx_item->data, tx_item->len, now_ns, out_pkt);
            }
            pthread_mutex_unlock(&w->mgr_lock);
            if (rc == EXSC_MESH_OK) {
                (void)exsc_udp_sendto(&w->sock, &out_pkt->dst, out_pkt->data, out_pkt->len);
            }
        }

        /* 2. Drain inbound UDP socket until WOULD_BLOCK */
        for (;;) {
            size_t rx_len = 0;
            exsc_endpoint_t src_ep;
            exsc_recv_kind_t kind = EXSC_RECV_NONE;
            uint32_t peer_idx = 0;
            size_t pt_len = 0;
            uint64_t rc;
            uint64_t drop_rem;

            rc = exsc_udp_recvfrom(&w->sock, rx_buf, EXSC_MESH_MAX_PKT_LEN, &rx_len, &src_ep);
            if (rc != EXSC_MESH_OK) {
                break;
            }

            /* Optional fault-injection for packet-drop retry tests */
            drop_rem = atomic_load_explicit(&w->drop_next_rx, memory_order_relaxed);
            while (drop_rem > 0) {
                if (atomic_compare_exchange_weak_explicit(
                        &w->drop_next_rx, &drop_rem, drop_rem - 1,
                        memory_order_acq_rel, memory_order_relaxed)) {
                    atomic_fetch_add_explicit(&w->rx_dropped_total, 1, memory_order_relaxed);
                    drop_rem = UINT64_MAX; /* sentinel: dropped */
                    break;
                }
            }
            if (drop_rem == UINT64_MAX) {
                continue;
            }

            now_ns = exsc_monotonic_ns();
            memset(rx_item, 0, sizeof(*rx_item));
            pthread_mutex_lock(&w->mgr_lock);
            rc = exsc_session_mgr_recv(
                w->mgr, &src_ep, rx_buf, rx_len, now_ns,
                &kind, &peer_idx,
                rx_item->data, EXSC_MESH_MSG_MAX, &pt_len,
                reply_pkt);
            if (rc == EXSC_MESH_OK && kind == EXSC_RECV_DATA && peer_idx < EXSC_MESH_MAX_PEERS) {
                memcpy(rx_item->peer_pub, w->mgr->peers[peer_idx].static_pub, 32);
            }
            pthread_mutex_unlock(&w->mgr_lock);

            if (rc == EXSC_MESH_OK) {
                if (kind == EXSC_RECV_HANDSHAKE_REPLY) {
                    (void)exsc_udp_sendto(&w->sock, &reply_pkt->dst, reply_pkt->data, reply_pkt->len);
                } else if (kind == EXSC_RECV_DATA) {
                    rx_item->src_ep = src_ep;
                    rx_item->len = pt_len;
                    rx_push(&w->rx_q, rx_item);
                }
            }
        }

        /* 3. Monotonic timer tick (handshake retries & old-session drain) */
        now_ns = exsc_monotonic_ns();
        pthread_mutex_lock(&w->mgr_lock);
        (void)exsc_session_mgr_tick(w->mgr, now_ns, tick_pkts, 8, &tick_count);
        pthread_mutex_unlock(&w->mgr_lock);
        for (i = 0; i < tick_count; i++) {
            (void)exsc_udp_sendto(&w->sock, &tick_pkts[i].dst, tick_pkts[i].data, tick_pkts[i].len);
        }

        if (atomic_load_explicit(&w->stop_flag, memory_order_acquire) != 0) {
            break;
        }

        /* 4. Sleep in epoll_wait until UDP readable, wakeup eventfd, or 10ms tick */
        (void)exsc_poller_wait(&w->poller, 10, &events);
    }

done:
    if (out_pkt)   { OPENSSL_cleanse(out_pkt, sizeof(*out_pkt)); free(out_pkt); }
    if (reply_pkt) { OPENSSL_cleanse(reply_pkt, sizeof(*reply_pkt)); free(reply_pkt); }
    if (tick_pkts) { OPENSSL_cleanse(tick_pkts, 8 * sizeof(*tick_pkts)); free(tick_pkts); }
    if (rx_buf)    { OPENSSL_cleanse(rx_buf, EXSC_MESH_MAX_PKT_LEN); free(rx_buf); }
    if (tx_item)   { OPENSSL_cleanse(tx_item, sizeof(*tx_item)); free(tx_item); }
    if (rx_item)   { OPENSSL_cleanse(rx_item, sizeof(*rx_item)); free(rx_item); }
    return NULL;
}

uint64_t exsc_mesh_worker_init(
    exsc_mesh_worker_t *w,
    unsigned char *crypto_cap,
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *bind_ep)
{
    uint64_t rc;

    if (w == NULL || mgr == NULL || bind_ep == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (crypto_cap == NULL) {
        return EXSC_MESH_ERR_CAP;
    }

    memset(w, 0, sizeof(*w));
    w->crypto_cap = crypto_cap;
    w->mgr = mgr;
    atomic_init(&w->stop_flag, 0);
    atomic_init(&w->running, 0);
    atomic_init(&w->drop_next_rx, 0);
    atomic_init(&w->rx_dropped_total, 0);

    rc = exsc_udp_open(bind_ep, &w->sock);
    if (rc != EXSC_MESH_OK) {
        return rc;
    }
    rc = exsc_poller_init(&w->poller, w->sock.fd);
    if (rc != EXSC_MESH_OK) {
        exsc_udp_close(&w->sock);
        return rc;
    }

    pthread_mutex_init(&w->mgr_lock, NULL);
    pthread_mutex_init(&w->tx_q.lock, NULL);
    pthread_mutex_init(&w->rx_q.lock, NULL);
    pthread_cond_init(&w->rx_q.cond, NULL);

    w->magic = EXSC_MESH_WORKER_MAGIC;
    return EXSC_MESH_OK;
}

uint64_t exsc_mesh_worker_start(exsc_mesh_worker_t *w)
{
    if (w == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    if (atomic_load_explicit(&w->running, memory_order_acquire) != 0) {
        return EXSC_MESH_ERR_STATE;
    }
    atomic_store_explicit(&w->stop_flag, 0, memory_order_release);
    if (pthread_create(&w->thread, NULL, worker_thread_main, w) != 0) {
        return EXSC_MESH_ERR_IO;
    }
    atomic_store_explicit(&w->running, 1, memory_order_release);
    return EXSC_MESH_OK;
}

void exsc_mesh_worker_stop(exsc_mesh_worker_t *w)
{
    if (w == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return;
    }
    if (atomic_exchange_explicit(&w->running, 0, memory_order_acq_rel) != 0) {
        atomic_store_explicit(&w->stop_flag, 1, memory_order_release);
        (void)exsc_poller_wake(&w->poller);
        (void)pthread_join(w->thread, NULL);
    }
}

uint64_t exsc_mesh_worker_rebind_and_restart(
    exsc_mesh_worker_t *w,
    const exsc_endpoint_t *new_bind_ep)
{
    uint64_t rc;
    if (w == NULL || new_bind_ep == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    exsc_mesh_worker_stop(w);
    exsc_poller_destroy(&w->poller);
    exsc_udp_close(&w->sock);

    rc = exsc_udp_open(new_bind_ep, &w->sock);
    if (rc != EXSC_MESH_OK) {
        return rc;
    }
    rc = exsc_poller_init(&w->poller, w->sock.fd);
    if (rc != EXSC_MESH_OK) {
        exsc_udp_close(&w->sock);
        return rc;
    }
    return exsc_mesh_worker_start(w);
}

void exsc_mesh_worker_destroy(exsc_mesh_worker_t *w)
{
    if (w == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return;
    }
    exsc_mesh_worker_stop(w);
    exsc_poller_destroy(&w->poller);
    exsc_udp_close(&w->sock);
    pthread_cond_destroy(&w->rx_q.cond);
    pthread_mutex_destroy(&w->rx_q.lock);
    pthread_mutex_destroy(&w->tx_q.lock);
    pthread_mutex_destroy(&w->mgr_lock);
    OPENSSL_cleanse(w, sizeof(*w));
}

exsc_endpoint_t exsc_mesh_worker_local_endpoint(const exsc_mesh_worker_t *w)
{
    exsc_endpoint_t empty;
    memset(&empty, 0, sizeof(empty));
    if (w == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return empty;
    }
    return w->sock.local_ep;
}

uint64_t exsc_mesh_worker_enqueue_init(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32])
{
    exsc_mesh_tx_item_t item;
    uint64_t rc;

    if (w == NULL || peer_pub32 == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    memset(&item, 0, sizeof(item));
    memcpy(item.peer_pub, peer_pub32, 32);
    item.is_handshake_init = 1;
    rc = tx_push(&w->tx_q, &item);
    if (rc == EXSC_MESH_OK) {
        (void)exsc_poller_wake(&w->poller);
    }
    return rc;
}

uint64_t exsc_mesh_worker_enqueue_send(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32],
    const uint8_t *data,
    size_t len)
{
    exsc_mesh_tx_item_t item;
    uint64_t rc;

    if (w == NULL || peer_pub32 == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    if (len > EXSC_MESH_MSG_MAX || (len > 0 && data == NULL)) {
        return EXSC_MESH_ERR_BOUNDS;
    }
    memset(&item, 0, sizeof(item));
    memcpy(item.peer_pub, peer_pub32, 32);
    if (len > 0) {
        memcpy(item.data, data, len);
    }
    item.len = len;
    item.is_handshake_init = 0;
    rc = tx_push(&w->tx_q, &item);
    if (rc == EXSC_MESH_OK) {
        (void)exsc_poller_wake(&w->poller);
    }
    return rc;
}

uint64_t exsc_mesh_worker_pop_rx(
    exsc_mesh_worker_t *w,
    exsc_mesh_rx_item_t *out_item,
    int timeout_ms)
{
    struct timespec ts;
    int wait_rc = 0;

    if (w == NULL || out_item == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }

    clock_gettime(CLOCK_REALTIME, &ts);
    ts.tv_sec += timeout_ms / 1000;
    ts.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts.tv_nsec >= 1000000000L) {
        ts.tv_sec += 1;
        ts.tv_nsec -= 1000000000L;
    }

    pthread_mutex_lock(&w->rx_q.lock);
    while (w->rx_q.count == 0 && wait_rc != ETIMEDOUT) {
        wait_rc = pthread_cond_timedwait(&w->rx_q.cond, &w->rx_q.lock, &ts);
    }
    if (w->rx_q.count > 0) {
        *out_item = w->rx_q.items[w->rx_q.head];
        w->rx_q.head = (w->rx_q.head + 1U) % EXSC_MESH_QUEUE_CAP;
        w->rx_q.count -= 1U;
        pthread_mutex_unlock(&w->rx_q.lock);
        return EXSC_MESH_OK;
    }
    pthread_mutex_unlock(&w->rx_q.lock);
    return EXSC_MESH_ERR_WOULD_BLOCK;
}

uint64_t exsc_mesh_worker_peer_snapshot(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32],
    exsc_peer_snapshot_t *out_snap)
{
    int32_t idx;
    if (w == NULL || peer_pub32 == NULL || out_snap == NULL ||
        w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    memset(out_snap, 0, sizeof(*out_snap));
    pthread_mutex_lock(&w->mgr_lock);
    idx = exsc_session_mgr_find_by_pubkey(w->mgr, peer_pub32);
    if (idx >= 0) {
        const exsc_mesh_peer_t *p = &w->mgr->peers[idx];
        out_snap->state = p->state;
        out_snap->endpoint = p->endpoint;
        out_snap->has_endpoint = p->has_endpoint;
        out_snap->roam_count = p->roam_count;
        out_snap->auth_fail_count = p->auth_fail_count;
        out_snap->replay_drop_count = p->replay_drop_count;
        if (p->sess_active) {
            out_snap->send_epoch = p->sess.send.epoch;
            out_snap->recv_epoch = p->sess.recv.epoch;
            out_snap->wire_session_id = p->sess.wire_session_id;
        }
        pthread_mutex_unlock(&w->mgr_lock);
        return EXSC_MESH_OK;
    }
    pthread_mutex_unlock(&w->mgr_lock);
    return EXSC_MESH_ERR_NOT_FOUND;
}

uint64_t exsc_mesh_worker_revoke_peer(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32])
{
    uint64_t rc;
    if (w == NULL || peer_pub32 == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    pthread_mutex_lock(&w->mgr_lock);
    rc = exsc_session_mgr_revoke_peer(w->mgr, peer_pub32);
    pthread_mutex_unlock(&w->mgr_lock);
    return rc;
}

uint64_t exsc_mesh_worker_rekey_peer(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub32[32])
{
    uint64_t rc;
    if (w == NULL || peer_pub32 == NULL || w->magic != EXSC_MESH_WORKER_MAGIC) {
        return EXSC_MESH_ERR_ARG;
    }
    pthread_mutex_lock(&w->mgr_lock);
    rc = exsc_session_mgr_rekey_peer(w->mgr, peer_pub32, exsc_monotonic_ns());
    pthread_mutex_unlock(&w->mgr_lock);
    return rc;
}
