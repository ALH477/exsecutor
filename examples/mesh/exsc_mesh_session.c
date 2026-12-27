/* examples/mesh/exsc_mesh_session.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Multi-peer Noise_KK SessionManager implementation.
 */
#define _GNU_SOURCE

#include "exsc_mesh_session.h"
#include "exsc_crypto_openssl.h"

#include <openssl/crypto.h>
#include <stdlib.h>
#include <string.h>

#define SID_EMPTY     0U
#define SID_OCCUPIED  1U
#define SID_TOMBSTONE 2U

static const uint8_t MESH_PROLOGUE[] = "EXSC-MESH-V1";

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0] |
           ((uint32_t)p[1] << 8) |
           ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
}

static uint32_t hash_sid(uint32_t sid)
{
    sid ^= sid >> 16;
    sid *= UINT32_C(0x7FEB352D);
    sid ^= sid >> 15;
    sid *= UINT32_C(0x846CA68B);
    sid ^= sid >> 16;
    return sid & (EXSC_MESH_SID_BUCKETS - 1U);
}

static void sid_table_insert(
    exsc_session_mgr_t *mgr,
    uint32_t sid,
    uint16_t peer_idx,
    uint8_t is_prev)
{
    uint32_t idx = hash_sid(sid);
    uint32_t first_tomb = EXSC_MESH_SID_BUCKETS;
    uint32_t i;

    for (i = 0; i < EXSC_MESH_SID_BUCKETS; i++) {
        uint32_t slot = (idx + i) & (EXSC_MESH_SID_BUCKETS - 1U);
        exsc_sid_bucket_t *b = &mgr->sid_table[slot];
        if (b->state == SID_OCCUPIED &&
            b->wire_session_id == sid &&
            b->peer_idx == peer_idx &&
            b->is_prev == is_prev) {
            return;
        }
        if (b->state == SID_TOMBSTONE && first_tomb == EXSC_MESH_SID_BUCKETS) {
            first_tomb = slot;
        }
        if (b->state == SID_EMPTY) {
            uint32_t dst = (first_tomb != EXSC_MESH_SID_BUCKETS) ? first_tomb : slot;
            mgr->sid_table[dst].state = SID_OCCUPIED;
            mgr->sid_table[dst].wire_session_id = sid;
            mgr->sid_table[dst].peer_idx = peer_idx;
            mgr->sid_table[dst].is_prev = is_prev;
            return;
        }
    }
    if (first_tomb != EXSC_MESH_SID_BUCKETS) {
        mgr->sid_table[first_tomb].state = SID_OCCUPIED;
        mgr->sid_table[first_tomb].wire_session_id = sid;
        mgr->sid_table[first_tomb].peer_idx = peer_idx;
        mgr->sid_table[first_tomb].is_prev = is_prev;
    }
}

static void sid_table_remove_peer(
    exsc_session_mgr_t *mgr,
    uint16_t peer_idx,
    int only_prev)
{
    uint32_t i;
    for (i = 0; i < EXSC_MESH_SID_BUCKETS; i++) {
        exsc_sid_bucket_t *b = &mgr->sid_table[i];
        if (b->state == SID_OCCUPIED && b->peer_idx == peer_idx) {
            if (!only_prev || b->is_prev) {
                b->state = SID_TOMBSTONE;
                b->wire_session_id = 0;
                b->peer_idx = 0;
                b->is_prev = 0;
            }
        }
    }
}

static void sid_table_mark_active_as_prev(
    exsc_session_mgr_t *mgr,
    uint16_t peer_idx)
{
    uint32_t i;
    for (i = 0; i < EXSC_MESH_SID_BUCKETS; i++) {
        exsc_sid_bucket_t *b = &mgr->sid_table[i];
        if (b->state == SID_OCCUPIED && b->peer_idx == peer_idx && b->is_prev == 0) {
            b->is_prev = 1;
        }
    }
}

static uint64_t compute_next_retry_ns(
    exsc_session_mgr_t *mgr,
    uint32_t retry_count,
    uint64_t now_ns)
{
    uint32_t shift = retry_count > 20U ? 20U : retry_count;
    uint64_t delay = mgr->cfg.retry_base_ns;
    uint64_t jitter = 0;
    uint64_t rand_val = 0;

    if (delay == 0) {
        delay = UINT64_C(50000000);
    }
    if (delay <= (UINT64_MAX >> shift)) {
        delay <<= shift;
    } else {
        delay = mgr->cfg.retry_max_ns;
    }
    if (mgr->cfg.retry_max_ns > 0 && delay > mgr->cfg.retry_max_ns) {
        delay = mgr->cfg.retry_max_ns;
    }

    if (delay >= 4 &&
        exsc_crypto_random_bytes(mgr->crypto_cap, (unsigned char *)&rand_val, sizeof(rand_val)) == EXSC_CRYPTO_OK) {
        jitter = rand_val % (delay / 4);
    }
    return now_ns + delay + jitter;
}

static uint64_t maybe_roam_endpoint(
    exsc_mesh_peer_t *peer,
    const exsc_endpoint_t *src_ep)
{
    if (src_ep == NULL || src_ep->family == 0) {
        return EXSC_MESH_OK;
    }
    if (peer->allowed_endpoint_pinned &&
        !exsc_endpoint_equal(&peer->allowed_endpoint, src_ep)) {
        return EXSC_MESH_ERR_ENDPOINT_PINNED;
    }
    if (!peer->has_endpoint || !exsc_endpoint_equal(&peer->endpoint, src_ep)) {
        if (peer->has_endpoint) {
            peer->roam_count += 1;
        }
        peer->endpoint = *src_ep;
        peer->has_endpoint = 1;
    }
    return EXSC_MESH_OK;
}

static void install_new_session(
    exsc_session_mgr_t *mgr,
    uint32_t peer_idx,
    const exsc_noise_session_t *new_sess,
    uint64_t now_ns)
{
    exsc_mesh_peer_t *peer = &mgr->peers[peer_idx];

    /* Retire any previous draining session first. */
    if (peer->prev_sess_active) {
        sid_table_remove_peer(mgr, (uint16_t)peer_idx, 1);
        exsc_noise_session_destroy(&peer->prev_sess);
        peer->prev_sess_active = 0;
        peer->prev_sess_expire_ns = 0;
    }

    /* Move current active session to prev_sess for graceful drain. */
    if (peer->sess_active) {
        peer->prev_sess = peer->sess;
        peer->prev_sess_active = 1;
        peer->prev_sess_expire_ns = now_ns + mgr->cfg.prev_sess_drain_ns;
        sid_table_mark_active_as_prev(mgr, (uint16_t)peer_idx);
        OPENSSL_cleanse(&peer->sess, sizeof(peer->sess));
        peer->sess_active = 0;
    }

    peer->sess = *new_sess;
    peer->sess_active = 1;
    peer->state = EXSC_PEER_ESTABLISHED;
    peer->retry_count = 0;
    peer->next_retry_ns = 0;
    peer->last_handshake_ns = now_ns;
    peer->epoch_start_ns = now_ns;
    peer->epoch_tx_pkts = 0;

    sid_table_insert(mgr, peer->sess.wire_session_id, (uint16_t)peer_idx, 0);
}

void exsc_mesh_config_default(exsc_mesh_config_t *cfg)
{
    if (cfg == NULL) {
        return;
    }
    memset(cfg, 0, sizeof(*cfg));
    cfg->max_retries        = 5U;
    cfg->auto_rekey         = 1U;
    cfg->retry_base_ns      = UINT64_C(50000000);      /* 50 ms */
    cfg->retry_max_ns       = UINT64_C(2000000000);    /* 2 s */
    cfg->rekey_soft_pkts    = UINT64_C(1000000);
    cfg->rekey_hard_pkts    = UINT64_C(2000000);
    cfg->rekey_soft_age_ns  = UINT64_C(120000000000);  /* 120 s */
    cfg->rekey_hard_age_ns  = UINT64_C(180000000000);  /* 180 s */
    cfg->prev_sess_drain_ns = UINT64_C(5000000000);    /* 5 s */
}

uint64_t exsc_session_mgr_init(
    exsc_session_mgr_t *mgr,
    unsigned char *crypto_cap,
    const uint8_t local_s_priv32[32],
    const exsc_mesh_config_t *cfg)
{
    uint64_t rc;

    if (mgr == NULL || local_s_priv32 == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (crypto_cap == NULL) {
        return EXSC_MESH_ERR_CAP;
    }

    OPENSSL_cleanse(mgr, sizeof(*mgr));
    mgr->crypto_cap = crypto_cap;
    memcpy(mgr->local_s_priv, local_s_priv32, 32);

    rc = exsc_crypto_x25519_pubkey(crypto_cap, mgr->local_s_priv, mgr->local_s_pub);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(mgr, sizeof(*mgr));
        return EXSC_MESH_ERR_CRYPTO;
    }

    if (cfg != NULL) {
        mgr->cfg = *cfg;
    } else {
        exsc_mesh_config_default(&mgr->cfg);
    }

    mgr->magic = EXSC_MESH_MGR_MAGIC;
    return EXSC_MESH_OK;
}

void exsc_session_mgr_destroy(exsc_session_mgr_t *mgr)
{
    uint32_t i;
    if (mgr == NULL) {
        return;
    }
    if (mgr->magic == EXSC_MESH_MGR_MAGIC) {
        for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
            exsc_mesh_peer_t *p = &mgr->peers[i];
            if (p->in_use) {
                if (p->hs_active) {
                    exsc_noise_hs_destroy(&p->hs);
                }
                if (p->sess_active) {
                    exsc_noise_session_destroy(&p->sess);
                }
                if (p->prev_sess_active) {
                    exsc_noise_session_destroy(&p->prev_sess);
                }
            }
        }
    }
    OPENSSL_cleanse(mgr, sizeof(*mgr));
}

int32_t exsc_session_mgr_find_by_pubkey(
    const exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32])
{
    uint32_t i;
    if (mgr == NULL || peer_pub32 == NULL || mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return -1;
    }
    for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
        if (mgr->peers[i].in_use &&
            CRYPTO_memcmp(mgr->peers[i].static_pub, peer_pub32, 32) == 0) {
            return (int32_t)i;
        }
    }
    return -1;
}

int32_t exsc_session_mgr_find_by_sid(
    const exsc_session_mgr_t *mgr,
    uint32_t wire_session_id,
    int *is_prev_out)
{
    uint32_t idx;
    uint32_t i;

    if (mgr == NULL || mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return -1;
    }
    idx = hash_sid(wire_session_id);
    for (i = 0; i < EXSC_MESH_SID_BUCKETS; i++) {
        uint32_t slot = (idx + i) & (EXSC_MESH_SID_BUCKETS - 1U);
        const exsc_sid_bucket_t *b = &mgr->sid_table[slot];
        if (b->state == SID_EMPTY) {
            return -1;
        }
        if (b->state == SID_OCCUPIED && b->wire_session_id == wire_session_id) {
            if (is_prev_out != NULL) {
                *is_prev_out = (int)b->is_prev;
            }
            return (int32_t)b->peer_idx;
        }
    }
    return -1;
}

int32_t exsc_session_mgr_find_by_endpoint(
    const exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *ep)
{
    uint32_t i;
    if (mgr == NULL || ep == NULL || mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return -1;
    }
    for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
        if (mgr->peers[i].in_use && mgr->peers[i].has_endpoint &&
            exsc_endpoint_equal(&mgr->peers[i].endpoint, ep)) {
            return (int32_t)i;
        }
    }
    return -1;
}

uint64_t exsc_session_mgr_add_peer(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32],
    const exsc_endpoint_t *initial_ep,
    int pin_endpoint,
    uint32_t *peer_idx_out)
{
    uint32_t i;

    if (mgr == NULL || peer_pub32 == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    if (CRYPTO_memcmp(mgr->local_s_pub, peer_pub32, 32) == 0) {
        return EXSC_MESH_ERR_ARG; /* Cannot add self as peer */
    }
    if (exsc_session_mgr_find_by_pubkey(mgr, peer_pub32) >= 0) {
        return EXSC_MESH_ERR_DUPLICATE;
    }
    if (pin_endpoint && initial_ep == NULL) {
        return EXSC_MESH_ERR_ARG;
    }

    for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
        if (!mgr->peers[i].in_use) {
            exsc_mesh_peer_t *p = &mgr->peers[i];
            memset(p, 0, sizeof(*p));
            p->in_use = 1;
            p->state = EXSC_PEER_IDLE;
            memcpy(p->static_pub, peer_pub32, 32);
            if (initial_ep != NULL) {
                p->endpoint = *initial_ep;
                p->has_endpoint = 1;
                if (pin_endpoint) {
                    p->allowed_endpoint = *initial_ep;
                    p->allowed_endpoint_pinned = 1;
                }
            }
            mgr->peer_count += 1;
            if (peer_idx_out != NULL) {
                *peer_idx_out = i;
            }
            return EXSC_MESH_OK;
        }
    }
    return EXSC_MESH_ERR_FULL;
}

uint64_t exsc_session_mgr_revoke_peer(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32])
{
    int32_t idx;
    exsc_mesh_peer_t *peer;

    if (mgr == NULL || peer_pub32 == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    idx = exsc_session_mgr_find_by_pubkey(mgr, peer_pub32);
    if (idx < 0) {
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];

    sid_table_remove_peer(mgr, (uint16_t)idx, 0);

    if (peer->hs_active) {
        exsc_noise_hs_destroy(&peer->hs);
        peer->hs_active = 0;
    }
    if (peer->sess_active) {
        exsc_noise_session_destroy(&peer->sess);
        peer->sess_active = 0;
    }
    if (peer->prev_sess_active) {
        exsc_noise_session_destroy(&peer->prev_sess);
        peer->prev_sess_active = 0;
    }

    peer->state = EXSC_PEER_REVOKED;
    peer->next_retry_ns = 0;
    peer->retry_count = 0;
    return EXSC_MESH_OK;
}

uint64_t exsc_session_mgr_add_revoked_peer(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32])
{
    int32_t existing;
    uint32_t i;

    if (mgr == NULL || peer_pub32 == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    if (CRYPTO_memcmp(mgr->local_s_pub, peer_pub32, 32) == 0) {
        return EXSC_MESH_ERR_ARG;
    }
    existing = exsc_session_mgr_find_by_pubkey(mgr, peer_pub32);
    if (existing >= 0) {
        return exsc_session_mgr_revoke_peer(mgr, peer_pub32);
    }
    for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
        if (!mgr->peers[i].in_use) {
            exsc_mesh_peer_t *p = &mgr->peers[i];
            memset(p, 0, sizeof(*p));
            p->in_use = 1;
            p->state = EXSC_PEER_REVOKED;
            memcpy(p->static_pub, peer_pub32, 32);
            mgr->peer_count += 1;
            return EXSC_MESH_OK;
        }
    }
    return EXSC_MESH_ERR_FULL;
}

static int hs_init_e_seen(const exsc_mesh_peer_t *peer, const uint8_t e_pub32[32])
{
    uint32_t i;
    uint32_t n = peer->seen_hs_init_count;
    if (n > EXSC_MESH_HS_REPLAY_CACHE) {
        n = EXSC_MESH_HS_REPLAY_CACHE;
    }
    for (i = 0; i < n; i++) {
        if (CRYPTO_memcmp(peer->seen_hs_init_e[i], e_pub32, 32) == 0) {
            return 1;
        }
    }
    return 0;
}

static void hs_init_e_record(exsc_mesh_peer_t *peer, const uint8_t e_pub32[32])
{
    uint32_t slot = peer->seen_hs_init_cursor % EXSC_MESH_HS_REPLAY_CACHE;
    memcpy(peer->seen_hs_init_e[slot], e_pub32, 32);
    peer->seen_hs_init_cursor = (slot + 1U) % EXSC_MESH_HS_REPLAY_CACHE;
    if (peer->seen_hs_init_count < EXSC_MESH_HS_REPLAY_CACHE) {
        peer->seen_hs_init_count += 1U;
    }
}

static uint64_t build_hs_init_for_peer(
    exsc_session_mgr_t *mgr,
    uint32_t peer_idx,
    uint64_t now_ns,
    exsc_mesh_out_pkt_t *out_pkt)
{
    exsc_mesh_peer_t *peer = &mgr->peers[peer_idx];
    uint64_t rc;
    uint64_t msg_len = 0;

    if (!peer->has_endpoint) {
        return EXSC_MESH_ERR_STATE;
    }
    if (peer->hs_active) {
        exsc_noise_hs_destroy(&peer->hs);
        peer->hs_active = 0;
    }

    rc = exsc_noise_kk_init(
        mgr->crypto_cap, &peer->hs, EXSC_NOISE_ROLE_INITIATOR,
        mgr->local_s_priv, peer->static_pub,
        MESH_PROLOGUE, sizeof(MESH_PROLOGUE) - 1);
    if (rc != EXSC_NOISE_OK) {
        return EXSC_MESH_ERR_CRYPTO;
    }

    out_pkt->data[0] = EXSC_MESH_HS_MAGIC0;
    out_pkt->data[1] = EXSC_MESH_HS_MAGIC1;
    out_pkt->data[2] = EXSC_MESH_MSG_HS_INIT;
    out_pkt->data[3] = 0;
    memcpy(out_pkt->data + 4, mgr->local_s_pub, 32);

    rc = exsc_noise_kk_write_message(
        mgr->crypto_cap, &peer->hs, NULL, 0,
        out_pkt->data + EXSC_MESH_HS_HDR_LEN,
        EXSC_MESH_MAX_PKT_LEN - EXSC_MESH_HS_HDR_LEN,
        &msg_len);
    if (rc != EXSC_NOISE_OK) {
        exsc_noise_hs_destroy(&peer->hs);
        return EXSC_MESH_ERR_CRYPTO;
    }

    peer->hs_active = 1;
    peer->state = EXSC_PEER_HANDSHAKE_INIT_SENT;
    peer->next_retry_ns = compute_next_retry_ns(mgr, peer->retry_count, now_ns);
    peer->last_tx_ns = now_ns;

    out_pkt->dst = peer->endpoint;
    out_pkt->len = EXSC_MESH_HS_HDR_LEN + (size_t)msg_len;
    out_pkt->peer_idx = peer_idx;
    return EXSC_MESH_OK;
}

uint64_t exsc_session_mgr_initiate(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32],
    uint64_t now_ns,
    exsc_mesh_out_pkt_t *out_pkt)
{
    int32_t idx;
    exsc_mesh_peer_t *peer;

    if (mgr == NULL || peer_pub32 == NULL || out_pkt == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    idx = exsc_session_mgr_find_by_pubkey(mgr, peer_pub32);
    if (idx < 0) {
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        mgr->revoked_drops += 1;
        return EXSC_MESH_ERR_REVOKED;
    }

    peer->retry_count = 0;
    return build_hs_init_for_peer(mgr, (uint32_t)idx, now_ns, out_pkt);
}

uint64_t exsc_session_mgr_rekey_peer(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32],
    uint64_t now_ns)
{
    int32_t idx;
    exsc_mesh_peer_t *peer;
    uint64_t rc;

    if (mgr == NULL || peer_pub32 == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    idx = exsc_session_mgr_find_by_pubkey(mgr, peer_pub32);
    if (idx < 0) {
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        return EXSC_MESH_ERR_REVOKED;
    }
    if (!peer->sess_active) {
        return EXSC_MESH_ERR_STATE;
    }

    rc = exsc_noise_session_rekey_send(mgr->crypto_cap, &peer->sess);
    if (rc != EXSC_NOISE_OK) {
        return EXSC_MESH_ERR_CRYPTO;
    }
    peer->state = EXSC_PEER_REKEYING;
    peer->epoch_start_ns = now_ns;
    peer->epoch_tx_pkts = 0;
    return EXSC_MESH_OK;
}

uint64_t exsc_session_mgr_send(
    exsc_session_mgr_t *mgr,
    const uint8_t peer_pub32[32],
    const uint8_t *pt,
    size_t pt_len,
    uint64_t now_ns,
    exsc_mesh_out_pkt_t *out_pkt)
{
    int32_t idx;
    exsc_mesh_peer_t *peer;
    uint64_t pkt_len = 0;
    uint64_t rc;
    uint64_t age_ns;

    if (mgr == NULL || peer_pub32 == NULL || out_pkt == NULL || (pt == NULL && pt_len > 0)) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    if (pt_len > EXSC_MESH_MAX_PKT_LEN - EXSC_NOISE_PKT_OVERHEAD) {
        return EXSC_MESH_ERR_BOUNDS;
    }

    idx = exsc_session_mgr_find_by_pubkey(mgr, peer_pub32);
    if (idx < 0) {
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        mgr->revoked_drops += 1;
        return EXSC_MESH_ERR_REVOKED;
    }
    if (!peer->sess_active || !peer->has_endpoint) {
        return EXSC_MESH_ERR_STATE;
    }

    age_ns = (now_ns >= peer->epoch_start_ns) ? (now_ns - peer->epoch_start_ns) : 0;

    /* Hard threshold enforcement */
    if ((mgr->cfg.rekey_hard_pkts > 0 && peer->epoch_tx_pkts >= mgr->cfg.rekey_hard_pkts) ||
        (mgr->cfg.rekey_hard_age_ns > 0 && age_ns >= mgr->cfg.rekey_hard_age_ns)) {
        if (!mgr->cfg.auto_rekey) {
            return EXSC_MESH_ERR_REKEY_REQUIRED;
        }
    }

    /* Soft threshold auto-rekey */
    if (mgr->cfg.auto_rekey &&
        ((mgr->cfg.rekey_soft_pkts > 0 && peer->epoch_tx_pkts >= mgr->cfg.rekey_soft_pkts) ||
         (mgr->cfg.rekey_soft_age_ns > 0 && age_ns >= mgr->cfg.rekey_soft_age_ns))) {
        rc = exsc_noise_session_rekey_send(mgr->crypto_cap, &peer->sess);
        if (rc != EXSC_NOISE_OK) {
            return EXSC_MESH_ERR_CRYPTO;
        }
        peer->state = EXSC_PEER_REKEYING;
        peer->epoch_start_ns = now_ns;
        peer->epoch_tx_pkts = 0;
    }

    rc = exsc_noise_packet_seal(
        mgr->crypto_cap, &peer->sess,
        pt, (uint64_t)pt_len,
        out_pkt->data, EXSC_MESH_MAX_PKT_LEN, &pkt_len);
    if (rc != EXSC_NOISE_OK) {
        return EXSC_MESH_ERR_CRYPTO;
    }

    peer->epoch_tx_pkts += 1;
    peer->last_tx_ns = now_ns;
    out_pkt->dst = peer->endpoint;
    out_pkt->len = (size_t)pkt_len;
    out_pkt->peer_idx = (uint32_t)idx;
    return EXSC_MESH_OK;
}

static uint64_t handle_hs_init(
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *src_ep,
    const uint8_t *pkt,
    size_t pkt_len,
    uint64_t now_ns,
    exsc_recv_kind_t *kind_out,
    uint32_t *peer_idx_out,
    exsc_mesh_out_pkt_t *reply_pkt_out)
{
    int32_t idx;
    exsc_mesh_peer_t *peer;
    exsc_noise_hs_t tmp_hs;
    exsc_noise_session_t new_sess;
    uint8_t dummy_pt[64];
    uint64_t dummy_len = 0;
    uint64_t resp_len = 0;
    uint64_t rc;

    if (pkt_len < EXSC_MESH_HS_HDR_LEN + 32U) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    idx = exsc_session_mgr_find_by_pubkey(mgr, pkt + 4);
    if (idx < 0) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        mgr->revoked_drops += 1;
        return EXSC_MESH_ERR_REVOKED;
    }

    /* Simultaneous handshake tie-breaker: smaller pubkey stays initiator. */
    if (peer->state == EXSC_PEER_HANDSHAKE_INIT_SENT &&
        memcmp(mgr->local_s_pub, peer->static_pub, 32) < 0) {
        *kind_out = EXSC_RECV_NONE;
        if (peer_idx_out != NULL) {
            *peer_idx_out = (uint32_t)idx;
        }
        return EXSC_MESH_OK;
    }

    /* H1 hardening: reject replayed HS_INIT ephemeral pubkeys before touching
     * any session state (blocks HS_INIT replay session-eviction DoS). */
    if (hs_init_e_seen(peer, pkt + EXSC_MESH_HS_HDR_LEN)) {
        peer->replay_drop_count += 1;
        return EXSC_MESH_ERR_REPLAY;
    }

    /* Authenticate on a transactional temporary handshake state first so
     * spoofed/invalid HS_INIT packets NEVER touch peer state or endpoint! */
    memset(&tmp_hs, 0, sizeof(tmp_hs));
    rc = exsc_noise_kk_init(
        mgr->crypto_cap, &tmp_hs, EXSC_NOISE_ROLE_RESPONDER,
        mgr->local_s_priv, peer->static_pub,
        MESH_PROLOGUE, sizeof(MESH_PROLOGUE) - 1);
    if (rc != EXSC_NOISE_OK) {
        return EXSC_MESH_ERR_CRYPTO;
    }

    rc = exsc_noise_kk_read_message(
        mgr->crypto_cap, &tmp_hs,
        pkt + EXSC_MESH_HS_HDR_LEN, pkt_len - EXSC_MESH_HS_HDR_LEN,
        dummy_pt, sizeof(dummy_pt), &dummy_len);
    OPENSSL_cleanse(dummy_pt, sizeof(dummy_pt));
    if (rc != EXSC_NOISE_OK) {
        exsc_noise_hs_destroy(&tmp_hs);
        peer->auth_fail_count += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    /* Endpoint policy check AFTER authentication */
    rc = maybe_roam_endpoint(peer, src_ep);
    if (rc != EXSC_MESH_OK) {
        exsc_noise_hs_destroy(&tmp_hs);
        return rc;
    }

    if (reply_pkt_out == NULL) {
        exsc_noise_hs_destroy(&tmp_hs);
        return EXSC_MESH_ERR_ARG;
    }

    reply_pkt_out->data[0] = EXSC_MESH_HS_MAGIC0;
    reply_pkt_out->data[1] = EXSC_MESH_HS_MAGIC1;
    reply_pkt_out->data[2] = EXSC_MESH_MSG_HS_RESP;
    reply_pkt_out->data[3] = 0;
    memcpy(reply_pkt_out->data + 4, mgr->local_s_pub, 32);

    rc = exsc_noise_kk_write_message(
        mgr->crypto_cap, &tmp_hs, NULL, 0,
        reply_pkt_out->data + EXSC_MESH_HS_HDR_LEN,
        EXSC_MESH_MAX_PKT_LEN - EXSC_MESH_HS_HDR_LEN,
        &resp_len);
    if (rc != EXSC_NOISE_OK) {
        exsc_noise_hs_destroy(&tmp_hs);
        return EXSC_MESH_ERR_CRYPTO;
    }

    memset(&new_sess, 0, sizeof(new_sess));
    rc = exsc_noise_kk_split(mgr->crypto_cap, &tmp_hs, &new_sess);
    exsc_noise_hs_destroy(&tmp_hs);
    if (rc != EXSC_NOISE_OK) {
        exsc_noise_session_destroy(&new_sess);
        return EXSC_MESH_ERR_CRYPTO;
    }

    if (peer->hs_active) {
        exsc_noise_hs_destroy(&peer->hs);
        peer->hs_active = 0;
    }

    hs_init_e_record(peer, pkt + EXSC_MESH_HS_HDR_LEN);
    install_new_session(mgr, (uint32_t)idx, &new_sess, now_ns);
    OPENSSL_cleanse(&new_sess, sizeof(new_sess));
    peer->last_rx_ns = now_ns;
    peer->last_tx_ns = now_ns;

    reply_pkt_out->dst = peer->endpoint;
    reply_pkt_out->len = EXSC_MESH_HS_HDR_LEN + (size_t)resp_len;
    reply_pkt_out->peer_idx = (uint32_t)idx;
    *kind_out = EXSC_RECV_HANDSHAKE_REPLY;
    if (peer_idx_out != NULL) {
        *peer_idx_out = (uint32_t)idx;
    }
    return EXSC_MESH_OK;
}

static uint64_t handle_hs_resp(
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *src_ep,
    const uint8_t *pkt,
    size_t pkt_len,
    uint64_t now_ns,
    exsc_recv_kind_t *kind_out,
    uint32_t *peer_idx_out)
{
    int32_t idx;
    exsc_mesh_peer_t *peer;
    exsc_noise_session_t new_sess;
    uint8_t dummy_pt[64];
    uint64_t dummy_len = 0;
    uint64_t rc;

    if (pkt_len <= EXSC_MESH_HS_HDR_LEN) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    idx = exsc_session_mgr_find_by_pubkey(mgr, pkt + 4);
    if (idx < 0) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_NOT_FOUND;
    }
    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        mgr->revoked_drops += 1;
        return EXSC_MESH_ERR_REVOKED;
    }
    if (!peer->hs_active || peer->state != EXSC_PEER_HANDSHAKE_INIT_SENT) {
        peer->auth_fail_count += 1;
        return EXSC_MESH_ERR_STATE;
    }

    /* H2 hardening: operate on a transactional copy of peer->hs so a pinned-
     * endpoint rejection after authentication never leaves peer->hs wedged. */
    {
        exsc_noise_hs_t tmp_hs = peer->hs;
        rc = exsc_noise_kk_read_message(
            mgr->crypto_cap, &tmp_hs,
            pkt + EXSC_MESH_HS_HDR_LEN, pkt_len - EXSC_MESH_HS_HDR_LEN,
            dummy_pt, sizeof(dummy_pt), &dummy_len);
        OPENSSL_cleanse(dummy_pt, sizeof(dummy_pt));
        if (rc != EXSC_NOISE_OK) {
            exsc_noise_hs_destroy(&tmp_hs);
            peer->auth_fail_count += 1;
            return EXSC_MESH_ERR_AUTH;
        }

        rc = maybe_roam_endpoint(peer, src_ep);
        if (rc != EXSC_MESH_OK) {
            exsc_noise_hs_destroy(&tmp_hs);
            return rc;
        }

        memset(&new_sess, 0, sizeof(new_sess));
        rc = exsc_noise_kk_split(mgr->crypto_cap, &tmp_hs, &new_sess);
        exsc_noise_hs_destroy(&tmp_hs);
        exsc_noise_hs_destroy(&peer->hs);
        peer->hs_active = 0;
    }
    if (rc != EXSC_NOISE_OK) {
        exsc_noise_session_destroy(&new_sess);
        return EXSC_MESH_ERR_CRYPTO;
    }

    install_new_session(mgr, (uint32_t)idx, &new_sess, now_ns);
    OPENSSL_cleanse(&new_sess, sizeof(new_sess));
    peer->last_rx_ns = now_ns;

    *kind_out = EXSC_RECV_HANDSHAKE_COMPLETE;
    if (peer_idx_out != NULL) {
        *peer_idx_out = (uint32_t)idx;
    }
    return EXSC_MESH_OK;
}

static uint64_t handle_transport(
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *src_ep,
    const uint8_t *pkt,
    size_t pkt_len,
    uint64_t now_ns,
    exsc_recv_kind_t *kind_out,
    uint32_t *peer_idx_out,
    uint8_t *pt_out,
    size_t pt_cap,
    size_t *pt_len_out)
{
    uint32_t sid;
    uint32_t pkt_epoch;
    int is_prev = 0;
    int32_t idx;
    exsc_mesh_peer_t *peer;
    exsc_noise_session_t *sess;
    uint64_t out_len = 0;
    uint64_t rc;

    if (pkt_len < EXSC_NOISE_PKT_OVERHEAD) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    sid = get_le32(pkt + 4);
    pkt_epoch = get_le32(pkt + 8);

    idx = exsc_session_mgr_find_by_sid(mgr, sid, &is_prev);
    if (idx < 0) {
        mgr->unknown_sid_drops += 1;
        return EXSC_MESH_ERR_NOT_FOUND;
    }

    peer = &mgr->peers[idx];
    if (peer->state == EXSC_PEER_REVOKED) {
        mgr->revoked_drops += 1;
        return EXSC_MESH_ERR_REVOKED;
    }

    sess = is_prev ? (peer->prev_sess_active ? &peer->prev_sess : NULL)
                   : (peer->sess_active ? &peer->sess : NULL);
    if (sess == NULL) {
        mgr->unknown_sid_drops += 1;
        return EXSC_MESH_ERR_NOT_FOUND;
    }

    /* H3 hardening: if peer's endpoint is pinned, reject non-pinned source
     * addresses before advancing the replay window or staging candidate keys.
     * Unpinned endpoint roaming still occurs strictly AFTER AEAD auth. */
    if (peer->allowed_endpoint_pinned && src_ep != NULL && src_ep->family != 0 &&
        !exsc_endpoint_equal(&peer->allowed_endpoint, src_ep)) {
        return EXSC_MESH_ERR_ENDPOINT_PINNED;
    }

    /* Candidate-key staging for next epoch (committed ONLY after AEAD auth). */
    if (pkt_epoch == sess->recv.epoch + 1U && !sess->recv.has_candidate) {
        (void)exsc_noise_session_stage_recv_rekey(mgr->crypto_cap, sess);
    }

    rc = exsc_noise_packet_open(
        mgr->crypto_cap, sess,
        pkt, (uint64_t)pkt_len,
        pt_out, (uint64_t)pt_cap, &out_len);
    if (rc != EXSC_NOISE_OK) {
        if (rc == EXSC_NOISE_ERR_REPLAY) {
            peer->replay_drop_count += 1;
            return EXSC_MESH_ERR_REPLAY;
        }
        peer->auth_fail_count += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    /* AEAD succeeded! Now enforce/apply authenticated endpoint roaming. */
    rc = maybe_roam_endpoint(peer, src_ep);
    if (rc != EXSC_MESH_OK) {
        if (pt_out != NULL && out_len > 0) {
            OPENSSL_cleanse(pt_out, (size_t)out_len);
        }
        return rc;
    }

    if (peer->state == EXSC_PEER_REKEYING) {
        peer->state = EXSC_PEER_ESTABLISHED;
    }
    peer->last_rx_ns = now_ns;

    if (pt_len_out != NULL) {
        *pt_len_out = (size_t)out_len;
    }
    if (peer_idx_out != NULL) {
        *peer_idx_out = (uint32_t)idx;
    }
    *kind_out = EXSC_RECV_DATA;
    return EXSC_MESH_OK;
}

uint64_t exsc_session_mgr_recv(
    exsc_session_mgr_t *mgr,
    const exsc_endpoint_t *src_ep,
    const uint8_t *pkt,
    size_t pkt_len,
    uint64_t now_ns,
    exsc_recv_kind_t *kind_out,
    uint32_t *peer_idx_out,
    uint8_t *pt_out,
    size_t pt_cap,
    size_t *pt_len_out,
    exsc_mesh_out_pkt_t *reply_pkt_out)
{
    if (mgr == NULL || pkt == NULL || kind_out == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }
    *kind_out = EXSC_RECV_NONE;
    if (pt_len_out != NULL) {
        *pt_len_out = 0;
    }
    if (pkt_len < 4) {
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    /* Mesh handshake envelope ("MS") */
    if (pkt[0] == EXSC_MESH_HS_MAGIC0 && pkt[1] == EXSC_MESH_HS_MAGIC1) {
        if (pkt[2] == EXSC_MESH_MSG_HS_INIT && pkt[3] == 0) {
            return handle_hs_init(mgr, src_ep, pkt, pkt_len, now_ns,
                                  kind_out, peer_idx_out, reply_pkt_out);
        }
        if (pkt[2] == EXSC_MESH_MSG_HS_RESP && pkt[3] == 0) {
            return handle_hs_resp(mgr, src_ep, pkt, pkt_len, now_ns,
                                  kind_out, peer_idx_out);
        }
        mgr->malformed_drops += 1;
        return EXSC_MESH_ERR_AUTH;
    }

    /* Noise_KK framed transport packet (LE 0x4E4B -> bytes 0x4B, 0x4E) */
    if (pkt[0] == 0x4BU && pkt[1] == 0x4EU) {
        return handle_transport(mgr, src_ep, pkt, pkt_len, now_ns,
                                kind_out, peer_idx_out,
                                pt_out, pt_cap, pt_len_out);
    }

    mgr->malformed_drops += 1;
    return EXSC_MESH_ERR_AUTH;
}

uint64_t exsc_session_mgr_tick(
    exsc_session_mgr_t *mgr,
    uint64_t now_ns,
    exsc_mesh_out_pkt_t *out_pkts,
    size_t max_out,
    size_t *out_count)
{
    uint32_t i;
    size_t count = 0;

    if (mgr == NULL || out_count == NULL) {
        return EXSC_MESH_ERR_ARG;
    }
    if (mgr->magic != EXSC_MESH_MGR_MAGIC) {
        return EXSC_MESH_ERR_STATE;
    }

    for (i = 0; i < EXSC_MESH_MAX_PEERS; i++) {
        exsc_mesh_peer_t *p = &mgr->peers[i];
        if (!p->in_use) {
            continue;
        }

        /* Drain expired old sessions and zeroize their keys. */
        if (p->prev_sess_active && now_ns >= p->prev_sess_expire_ns) {
            sid_table_remove_peer(mgr, (uint16_t)i, 1);
            exsc_noise_session_destroy(&p->prev_sess);
            p->prev_sess_active = 0;
            p->prev_sess_expire_ns = 0;
        }

        /* Handshake retry / backoff */
        if (p->state == EXSC_PEER_HANDSHAKE_INIT_SENT &&
            p->next_retry_ns > 0 && now_ns >= p->next_retry_ns) {
            if (p->retry_count >= mgr->cfg.max_retries) {
                if (p->hs_active) {
                    exsc_noise_hs_destroy(&p->hs);
                    p->hs_active = 0;
                }
                p->state = EXSC_PEER_IDLE;
                p->next_retry_ns = 0;
                p->retry_exhausted_count += 1;
            } else if (out_pkts != NULL && count < max_out) {
                p->retry_count += 1;
                if (build_hs_init_for_peer(mgr, i, now_ns, &out_pkts[count]) == EXSC_MESH_OK) {
                    count += 1;
                }
            }
        }
    }

    *out_count = count;
    return EXSC_MESH_OK;
}

/* ---- Flat C ABI wrappers for Exsecutor externus("C") ---- */

uint64_t exsc_mesh_abi_check_addr(
    unsigned char *cap,
    const unsigned char *host,
    uint64_t host_len,
    uint64_t port,
    uint64_t policy,
    uint64_t flags)
{
    exsc_endpoint_t ep;
    if (cap == NULL) {
        return EXSC_MESH_ERR_CAP;
    }
    if (port > 65535U) {
        return EXSC_MESH_ERR_ADDR_POLICY;
    }
    return exsc_addr_parse(
        (const char *)host, (size_t)host_len,
        (uint16_t)port, (uint32_t)policy, (uint32_t)flags, &ep);
}

uint64_t exsc_mesh_abi_selftest_lifecycle(unsigned char *cap)
{
    exsc_session_mgr_t *mgr_a = NULL;
    exsc_session_mgr_t *mgr_b = NULL;
    exsc_mesh_out_pkt_t *pkt = NULL;
    exsc_mesh_out_pkt_t *reply = NULL;
    uint8_t sk_a[32], sk_b[32];
    exsc_endpoint_t ep_a, ep_b, ep_rogue, ep_b2;
    exsc_recv_kind_t kind = EXSC_RECV_NONE;
    uint32_t pidx = 0;
    uint8_t pt_buf[128];
    size_t pt_len = 0;
    uint64_t now_ns = UINT64_C(1000000000);
    uint64_t rc = EXSC_MESH_ERR_STATE;

    if (cap == NULL) {
        return EXSC_MESH_ERR_CAP;
    }

    mgr_a = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_a));
    mgr_b = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_b));
    pkt   = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt));
    reply = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*reply));
    if (mgr_a == NULL || mgr_b == NULL || pkt == NULL || reply == NULL) {
        rc = EXSC_MESH_ERR_BOUNDS;
        goto cleanup;
    }

    if (exsc_crypto_random_bytes(cap, sk_a, 32) != EXSC_CRYPTO_OK ||
        exsc_crypto_random_bytes(cap, sk_b, 32) != EXSC_CRYPTO_OK) {
        rc = EXSC_MESH_ERR_CRYPTO;
        goto cleanup;
    }

    if (exsc_addr_parse("127.0.0.1", 9, 40001, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_a) != EXSC_MESH_OK ||
        exsc_addr_parse("127.0.0.1", 9, 40002, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b) != EXSC_MESH_OK ||
        exsc_addr_parse("127.0.0.1", 9, 40099, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_rogue) != EXSC_MESH_OK ||
        exsc_addr_parse("127.0.0.1", 9, 40003, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b2) != EXSC_MESH_OK) {
        rc = EXSC_MESH_ERR_ADDR_FORMAT;
        goto cleanup;
    }

    if (exsc_session_mgr_init(mgr_a, cap, sk_a, NULL) != EXSC_MESH_OK ||
        exsc_session_mgr_init(mgr_b, cap, sk_b, NULL) != EXSC_MESH_OK) {
        rc = EXSC_MESH_ERR_CRYPTO;
        goto cleanup;
    }

    if (exsc_session_mgr_add_peer(mgr_a, mgr_b->local_s_pub, &ep_b, 0, NULL) != EXSC_MESH_OK ||
        exsc_session_mgr_add_peer(mgr_b, mgr_a->local_s_pub, &ep_a, 0, NULL) != EXSC_MESH_OK) {
        rc = EXSC_MESH_ERR_STATE;
        goto cleanup;
    }

    /* Handshake A -> B -> A */
    if (exsc_session_mgr_initiate(mgr_a, mgr_b->local_s_pub, now_ns, pkt) != EXSC_MESH_OK) {
        rc = 101; goto cleanup;
    }
    if (exsc_session_mgr_recv(mgr_b, &ep_a, pkt->data, pkt->len, now_ns,
                              &kind, &pidx, NULL, 0, NULL, reply) != EXSC_MESH_OK ||
        kind != EXSC_RECV_HANDSHAKE_REPLY) {
        rc = 102; goto cleanup;
    }
    if (exsc_session_mgr_recv(mgr_a, &ep_b, reply->data, reply->len, now_ns,
                              &kind, &pidx, NULL, 0, NULL, NULL) != EXSC_MESH_OK ||
        kind != EXSC_RECV_HANDSHAKE_COMPLETE) {
        rc = 103; goto cleanup;
    }

    /* Transport B -> A, then spoofed tamper from rogue must NOT roam */
    if (exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)"hello-mesh", 10, now_ns, pkt) != EXSC_MESH_OK) {
        rc = 104; goto cleanup;
    }
    pkt->data[pkt->len - 1] ^= 0xFF; /* tamper tag */
    if (exsc_session_mgr_recv(mgr_a, &ep_rogue, pkt->data, pkt->len, now_ns,
                              &kind, &pidx, pt_buf, sizeof(pt_buf), &pt_len, NULL) != EXSC_MESH_ERR_AUTH) {
        rc = 105; goto cleanup;
    }
    if (!exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b)) {
        rc = 106; goto cleanup; /* Route was hijacked! */
    }
    pkt->data[pkt->len - 1] ^= 0xFF; /* restore valid tag, now from new port ep_b2 */
    if (exsc_session_mgr_recv(mgr_a, &ep_b2, pkt->data, pkt->len, now_ns,
                              &kind, &pidx, pt_buf, sizeof(pt_buf), &pt_len, NULL) != EXSC_MESH_OK ||
        pt_len != 10 || memcmp(pt_buf, "hello-mesh", 10) != 0) {
        rc = 107; goto cleanup;
    }
    if (!exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b2)) {
        rc = 108; goto cleanup; /* Authenticated roam failed! */
    }

    /* Revocation */
    if (exsc_session_mgr_revoke_peer(mgr_a, mgr_b->local_s_pub) != EXSC_MESH_OK) {
        rc = 109; goto cleanup;
    }
    if (exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"no", 2, now_ns, pkt) != EXSC_MESH_ERR_REVOKED) {
        rc = 110; goto cleanup;
    }

    rc = EXSC_MESH_OK;

cleanup:
    OPENSSL_cleanse(sk_a, sizeof(sk_a));
    OPENSSL_cleanse(sk_b, sizeof(sk_b));
    if (mgr_a != NULL) { exsc_session_mgr_destroy(mgr_a); free(mgr_a); }
    if (mgr_b != NULL) { exsc_session_mgr_destroy(mgr_b); free(mgr_b); }
    if (pkt != NULL)   { OPENSSL_cleanse(pkt, sizeof(*pkt)); free(pkt); }
    if (reply != NULL) { OPENSSL_cleanse(reply, sizeof(*reply)); free(reply); }
    return rc;
}
