/* examples/mesh/proba.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Comprehensive verification & adversarial red-team test suite for Exsecutor's
 * Phase 2 Noise_KK mesh stack:
 *   1. Exsecutor mesh_transport.exsc capability-gated self-test.
 *   2. Strict DNS / numeric-address policy red-team suite.
 *   3. Deterministic SessionManager unit & adversarial suite (replay flood,
 *      out-of-order window, unknown wire_session_id DoS flood, spoofed-IP
 *      route hijacking, monotonic exponential backoff + jitter + max retry cap,
 *      soft/hard rekey thresholds + commit-after-auth, graceful old-session
 *      drain, peer revocation + OPENSSL_cleanse zeroization audit).
 *   4. Live 3-peer loopback UDP mesh test (A, B, C) with concurrent Noise_KK
 *      handshakes, multi-peer routing, simulated packet drop + automatic retry
 *      recovery, authenticated UDP endpoint roaming vs rogue-port hijack
 *      rejection, live rekey under traffic, live revocation, and clean worker
 *      shutdown under load (verified under ASan+UBSan and ThreadSanitizer).
 */
#define _GNU_SOURCE

#include "exsc_crypto_openssl.h"
#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"
#include "exsc_mesh_worker.h"
#include "mesh_transport.h"

#include <arpa/inet.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "FATAL: exsrt_abortus(%u)\n", kind);
    abort();
}

static int g_checks = 0;
static int g_fails = 0;

#define CHECK(cond, msg) do {                                               g_checks++;                                                             if (!(cond)) {                                                              fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, msg);         g_fails++;                                                          }                                                                   } while (0)

static int mem_is_all_zero(const void *p, size_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    size_t i;
    uint8_t acc = 0;
    for (i = 0; i < n; i++) {
        acc |= b[i];
    }
    return acc == 0;
}

static void sleep_ms(int ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&ts, NULL);
}

static int wait_peer_established(
    exsc_mesh_worker_t *w,
    const uint8_t peer_pub[32],
    int timeout_ms)
{
    int elapsed = 0;
    while (elapsed < timeout_ms) {
        exsc_peer_snapshot_t snap;
        if (exsc_mesh_worker_peer_snapshot(w, peer_pub, &snap) == EXSC_MESH_OK &&
            (snap.state == EXSC_PEER_ESTABLISHED || snap.state == EXSC_PEER_REKEYING)) {
            return 1;
        }
        sleep_ms(5);
        elapsed += 5;
    }
    return 0;
}

/* ---- 1. Address & DNS policy red-team suite ---- */
static void test_addr_policy(void)
{
    exsc_endpoint_t ep;
    char oversized[300];
    char fmt[64];

    /* Valid IPv4 & IPv6 literals */
    CHECK(exsc_addr_parse("127.0.0.1", 9, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_OK,
          "valid IPv4 loopback");
    CHECK(ep.family == AF_INET && ep.port == 51820, "IPv4 family & port");
    CHECK(exsc_endpoint_format(&ep, fmt, sizeof(fmt)) == EXSC_MESH_OK &&
          strcmp(fmt, "127.0.0.1:51820") == 0, "format IPv4");

    CHECK(exsc_addr_parse("::1", 3, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_OK,
          "valid IPv6 loopback");
    CHECK(ep.family == AF_INET6 && ep.port == 51820, "IPv6 family & port");
    CHECK(exsc_addr_parse("[::1]", 5, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_OK,
          "valid bracketed IPv6 loopback");

    /* Strict DNS / hostname denial under default NUMERIC_ONLY */
    CHECK(exsc_addr_parse("localhost", 9, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_DNS_DENIED,
          "reject localhost under NUMERIC_ONLY");
    CHECK(exsc_addr_parse("example.com", 11, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_DNS_DENIED,
          "reject example.com under NUMERIC_ONLY");
    CHECK(exsc_addr_parse("mesh-node-1.internal", 20, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_DNS_DENIED,
          "reject internal hostname under NUMERIC_ONLY");

    /* Embedded NUL, whitespace, control bytes, empty, oversized */
    CHECK(exsc_addr_parse("127.0.0.1\0evil", 14, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_FORMAT,
          "reject embedded NUL");
    CHECK(exsc_addr_parse(" 127.0.0.1", 10, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_FORMAT,
          "reject leading space");
    CHECK(exsc_addr_parse("127.0.0.1\n", 10, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_FORMAT,
          "reject trailing newline");
    CHECK(exsc_addr_parse("", 0, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_FORMAT,
          "reject empty host");
    memset(oversized, '1', sizeof(oversized));
    CHECK(exsc_addr_parse(oversized, sizeof(oversized), 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_FORMAT,
          "reject oversized host (>253)");

    /* Policy flags: port 0, unspecified, multicast */
    CHECK(exsc_addr_parse("127.0.0.1", 9, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_POLICY,
          "reject port 0 by default");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY, EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &ep) == EXSC_MESH_OK,
          "allow port 0 when explicitly flagged");
    CHECK(exsc_addr_parse("0.0.0.0", 7, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_POLICY,
          "reject 0.0.0.0 by default");
    CHECK(exsc_addr_parse("::", 2, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_POLICY,
          "reject :: by default");
    CHECK(exsc_addr_parse("224.0.0.1", 9, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_POLICY,
          "reject IPv4 multicast by default");
    CHECK(exsc_addr_parse("ff02::1", 7, 51820, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_ERR_ADDR_POLICY,
          "reject IPv6 multicast by default");
}

/* ---- 2. Deterministic SessionManager adversarial & lifecycle suite ---- */
static void test_session_manager_adversarial(unsigned char *cap)
{
    exsc_session_mgr_t *mgr_a = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_a));
    exsc_session_mgr_t *mgr_b = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_b));
    exsc_mesh_out_pkt_t *pkt = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt));
    exsc_mesh_out_pkt_t *reply = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*reply));
    exsc_mesh_out_pkt_t *pkts_ooo = (exsc_mesh_out_pkt_t *)calloc(8, sizeof(*pkts_ooo));
    exsc_mesh_config_t cfg;
    uint8_t sk_a[32], sk_b[32];
    exsc_endpoint_t ep_a, ep_b, ep_rogue, ep_b_roam;
    exsc_recv_kind_t kind = EXSC_RECV_NONE;
    uint32_t pidx = 0;
    uint8_t pt[128];
    size_t pt_len = 0;
    uint64_t now_ns = UINT64_C(10000000000);
    size_t out_cnt = 0;
    int i;

    CHECK(exsc_crypto_random_bytes(cap, sk_a, 32) == EXSC_CRYPTO_OK, "gen sk_a");
    CHECK(exsc_crypto_random_bytes(cap, sk_b, 32) == EXSC_CRYPTO_OK, "gen sk_b");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 50001, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_a) == EXSC_MESH_OK, "ep_a");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 50002, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b) == EXSC_MESH_OK, "ep_b");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 59999, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_rogue) == EXSC_MESH_OK, "ep_rogue");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 50022, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b_roam) == EXSC_MESH_OK, "ep_b_roam");

    exsc_mesh_config_default(&cfg);
    cfg.max_retries = 3;
    cfg.retry_base_ns = UINT64_C(10000000);   /* 10 ms */
    cfg.retry_max_ns  = UINT64_C(100000000);  /* 100 ms */
    cfg.rekey_soft_pkts = 10;                 /* trigger rekey quickly in test */
    cfg.rekey_hard_pkts = 20;
    cfg.prev_sess_drain_ns = UINT64_C(500000000); /* 500 ms */

    CHECK(exsc_session_mgr_init(mgr_a, cap, sk_a, &cfg) == EXSC_MESH_OK, "init mgr_a");
    CHECK(exsc_session_mgr_init(mgr_b, cap, sk_b, &cfg) == EXSC_MESH_OK, "init mgr_b");
    CHECK(exsc_session_mgr_add_peer(mgr_a, mgr_b->local_s_pub, &ep_b, 0, NULL) == EXSC_MESH_OK, "add B to A");
    CHECK(exsc_session_mgr_add_peer(mgr_a, mgr_b->local_s_pub, &ep_b, 0, NULL) == EXSC_MESH_ERR_DUPLICATE, "reject dup peer");
    CHECK(exsc_session_mgr_add_peer(mgr_a, mgr_a->local_s_pub, &ep_a, 0, NULL) == EXSC_MESH_ERR_ARG, "reject self as peer");
    CHECK(exsc_session_mgr_add_peer(mgr_b, mgr_a->local_s_pub, &ep_a, 0, NULL) == EXSC_MESH_OK, "add A to B");

    /* 2a. Exponential backoff + jitter + max retry exhaustion */
    CHECK(exsc_session_mgr_initiate(mgr_a, mgr_b->local_s_pub, now_ns, pkt) == EXSC_MESH_OK, "init handshake");
    CHECK(mgr_a->peers[0].state == EXSC_PEER_HANDSHAKE_INIT_SENT, "state INIT_SENT");
    {
        uint64_t t1 = mgr_a->peers[0].next_retry_ns;
        CHECK(t1 >= now_ns + cfg.retry_base_ns && t1 <= now_ns + cfg.retry_base_ns + cfg.retry_base_ns / 4,
              "first retry delay within [base, 1.25*base]");
        /* Before deadline: tick produces 0 packets */
        CHECK(exsc_session_mgr_tick(mgr_a, t1 - 1, pkts_ooo, 8, &out_cnt) == EXSC_MESH_OK && out_cnt == 0,
              "no premature retry");
        /* Retry 1, 2, 3 */
        for (i = 0; i < 3; i++) {
            now_ns = mgr_a->peers[0].next_retry_ns;
            CHECK(exsc_session_mgr_tick(mgr_a, now_ns, pkts_ooo, 8, &out_cnt) == EXSC_MESH_OK && out_cnt == 1,
                  "retry packet emitted");
        }
        /* Next tick past max_retries transitions back to IDLE */
        now_ns = mgr_a->peers[0].next_retry_ns;
        CHECK(exsc_session_mgr_tick(mgr_a, now_ns, pkts_ooo, 8, &out_cnt) == EXSC_MESH_OK && out_cnt == 0,
              "max retries exhausted -> no packet");
        CHECK(mgr_a->peers[0].state == EXSC_PEER_IDLE && mgr_a->peers[0].retry_exhausted_count == 1,
              "state returned to IDLE after max retries");
    }

    /* 2b. Complete handshake A -> B -> A */
    CHECK(exsc_session_mgr_initiate(mgr_a, mgr_b->local_s_pub, now_ns, pkt) == EXSC_MESH_OK, "re-initiate");
    CHECK(exsc_session_mgr_recv(mgr_b, &ep_a, pkt->data, pkt->len, now_ns,
                                &kind, &pidx, NULL, 0, NULL, reply) == EXSC_MESH_OK &&
          kind == EXSC_RECV_HANDSHAKE_REPLY, "B handles HS_INIT");
    CHECK(exsc_session_mgr_recv(mgr_a, &ep_b, reply->data, reply->len, now_ns,
                                &kind, &pidx, NULL, 0, NULL, NULL) == EXSC_MESH_OK &&
          kind == EXSC_RECV_HANDSHAKE_COMPLETE, "A handles HS_RESP");
    CHECK(mgr_a->peers[0].state == EXSC_PEER_ESTABLISHED && mgr_b->peers[0].state == EXSC_PEER_ESTABLISHED,
          "both peers ESTABLISHED");

    /* 2c. Unknown wire_session_id DoS flood (1000 bogus packets) */
    for (i = 0; i < 1000; i++) {
        uint8_t bogus[64];
        memset(bogus, 0, sizeof(bogus));
        bogus[0] = 0x4B; bogus[1] = 0x4E; /* "NK" magic */
        bogus[4] = (uint8_t)(i & 0xFF);
        bogus[5] = (uint8_t)((i >> 8) & 0xFF);
        bogus[6] = 0xDE; bogus[7] = 0xAD;
        CHECK(exsc_session_mgr_recv(mgr_a, &ep_rogue, bogus, sizeof(bogus), now_ns,
                                    &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_ERR_NOT_FOUND,
              "unknown SID rejected");
    }
    CHECK(mgr_a->unknown_sid_drops >= 1000, "unknown_sid_drops counter tracked");
    CHECK(exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b), "DoS flood did not touch peer endpoint");

    /* 2d. Out-of-order delivery + Replay flood rejection */
    for (i = 0; i < 5; i++) {
        char msg[16];
        snprintf(msg, sizeof(msg), "ooo-%d", i);
        CHECK(exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)msg, strlen(msg), now_ns, &pkts_ooo[i]) == EXSC_MESH_OK,
              "seal OOO pkt");
    }
    /* Deliver out of order: 4, 2, 0, 3, 1 */
    {
        int order[5] = {4, 2, 0, 3, 1};
        for (i = 0; i < 5; i++) {
            int k = order[i];
            CHECK(exsc_session_mgr_recv(mgr_a, &ep_b, pkts_ooo[k].data, pkts_ooo[k].len, now_ns,
                                        &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_OK &&
                  kind == EXSC_RECV_DATA, "accept OOO packet within window");
        }
        /* Replay all 5 packets -> all MUST be rejected with EXSC_MESH_ERR_REPLAY */
        for (i = 0; i < 5; i++) {
            CHECK(exsc_session_mgr_recv(mgr_a, &ep_b, pkts_ooo[i].data, pkts_ooo[i].len, now_ns,
                                        &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_ERR_REPLAY,
                  "reject replayed packet");
        }
        CHECK(mgr_a->peers[0].replay_drop_count == 5, "replay_drop_count == 5");
    }

    /* 2e. Spoofed source-IP route hijack attempt vs Authenticated Roaming */
    CHECK(exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)"roam-test", 9, now_ns, pkt) == EXSC_MESH_OK,
          "seal roam packet");
    pkt->data[pkt->len - 1] ^= 0x01; /* corrupt tag */
    CHECK(exsc_session_mgr_recv(mgr_a, &ep_rogue, pkt->data, pkt->len, now_ns,
                                &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_ERR_AUTH,
          "reject tampered packet from rogue IP");
    CHECK(exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b) && mgr_a->peers[0].roam_count == 0,
          "spoofed packet did NOT hijack route");

    pkt->data[pkt->len - 1] ^= 0x01; /* restore valid tag, now from ep_b_roam */
    CHECK(exsc_session_mgr_recv(mgr_a, &ep_b_roam, pkt->data, pkt->len, now_ns,
                                &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_OK &&
          pt_len == 9 && memcmp(pt, "roam-test", 9) == 0,
          "accept authenticated packet from new port");
    CHECK(exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b_roam) && mgr_a->peers[0].roam_count == 1,
          "authenticated roaming updated peer endpoint");

    /* 2f. Soft-threshold auto-rekey & candidate-key commit-after-auth */
    {
        uint32_t old_epoch = mgr_b->peers[0].sess.send.epoch;
        for (i = 0; i < 12; i++) {
            char m[32];
            snprintf(m, sizeof(m), "rekey-msg-%d", i);
            CHECK(exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)m, strlen(m), now_ns, pkt) == EXSC_MESH_OK,
                  "send through soft rekey threshold");
            CHECK(exsc_session_mgr_recv(mgr_a, &ep_b_roam, pkt->data, pkt->len, now_ns,
                                        &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_OK &&
                  pt_len == strlen(m) && memcmp(pt, m, pt_len) == 0,
                  "recv across epoch transition (commit-after-auth)");
        }
        CHECK(mgr_b->peers[0].sess.send.epoch > old_epoch && mgr_a->peers[0].sess.recv.epoch > old_epoch,
              "both send & recv epochs advanced after soft threshold");
    }

    /* 2g. Graceful old-session drain on re-handshake */
    {
        exsc_mesh_out_pkt_t old_in_flight;
        CHECK(exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)"in-flight-old", 13, now_ns, &old_in_flight) == EXSC_MESH_OK,
              "capture in-flight packet on old session");
        /* Re-handshake B -> A */
        CHECK(exsc_session_mgr_initiate(mgr_b, mgr_a->local_s_pub, now_ns, pkt) == EXSC_MESH_OK, "re-handshake init");
        CHECK(exsc_session_mgr_recv(mgr_a, &ep_b_roam, pkt->data, pkt->len, now_ns,
                                    &kind, &pidx, NULL, 0, NULL, reply) == EXSC_MESH_OK &&
              kind == EXSC_RECV_HANDSHAKE_REPLY, "A accepts re-handshake, keeps prev_sess");
        CHECK(mgr_a->peers[0].prev_sess_active == 1, "prev_sess active for drain");
        /* Old in-flight packet still decrypts cleanly during drain window! */
        CHECK(exsc_session_mgr_recv(mgr_a, &ep_b_roam, old_in_flight.data, old_in_flight.len, now_ns,
                                    &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_OK &&
              pt_len == 13 && memcmp(pt, "in-flight-old", 13) == 0,
              "in-flight packet on old session drained cleanly");
        /* Advance monotonic clock past drain window -> prev_sess zeroized & removed */
        now_ns += cfg.prev_sess_drain_ns + 1;
        CHECK(exsc_session_mgr_tick(mgr_a, now_ns, pkts_ooo, 8, &out_cnt) == EXSC_MESH_OK, "tick expires prev_sess");
        CHECK(mgr_a->peers[0].prev_sess_active == 0 &&
              mem_is_all_zero(&mgr_a->peers[0].prev_sess, sizeof(mgr_a->peers[0].prev_sess)),
              "expired prev_sess zeroized");
    }

    /* 2h. Peer revocation & zeroization */
    CHECK(exsc_session_mgr_revoke_peer(mgr_a, mgr_b->local_s_pub) == EXSC_MESH_OK, "revoke peer B");
    CHECK(mgr_a->peers[0].state == EXSC_PEER_REVOKED, "peer B state REVOKED");
    CHECK(mem_is_all_zero(&mgr_a->peers[0].sess, sizeof(mgr_a->peers[0].sess)) &&
          mem_is_all_zero(&mgr_a->peers[0].hs, sizeof(mgr_a->peers[0].hs)),
          "revoked peer keys zeroized via OPENSSL_cleanse");
    CHECK(exsc_session_mgr_initiate(mgr_a, mgr_b->local_s_pub, now_ns, pkt) == EXSC_MESH_ERR_REVOKED,
          "revoked peer cannot re-initiate");
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"x", 1, now_ns, pkt) == EXSC_MESH_ERR_REVOKED,
          "revoked peer cannot send");
    /* Revoked peer's incoming HS_INIT must be rejected */
    CHECK(exsc_session_mgr_initiate(mgr_b, mgr_a->local_s_pub, now_ns, pkt) == EXSC_MESH_OK, "B tries HS_INIT");
    CHECK(exsc_session_mgr_recv(mgr_a, &ep_b_roam, pkt->data, pkt->len, now_ns,
                                &kind, &pidx, NULL, 0, NULL, reply) == EXSC_MESH_ERR_REVOKED,
          "A rejects HS_INIT from revoked peer B");

    /* 2i. Destroy zeroization audit */
    exsc_session_mgr_destroy(mgr_a);
    exsc_session_mgr_destroy(mgr_b);
    CHECK(mem_is_all_zero(mgr_a, sizeof(*mgr_a)), "mgr_a completely zeroized on destroy");
    CHECK(mem_is_all_zero(mgr_b, sizeof(*mgr_b)), "mgr_b completely zeroized on destroy");

    OPENSSL_cleanse(sk_a, sizeof(sk_a));
    OPENSSL_cleanse(sk_b, sizeof(sk_b));
    free(mgr_a);
    free(mgr_b);
    free(pkt);
    free(reply);
    free(pkts_ooo);
}

/* ---- 3. Live 3-peer loopback UDP mesh test (ASan+UBSan & TSan!) ---- */
static void test_live_3peer_udp_mesh(unsigned char *cap)
{
    exsc_session_mgr_t *mgr[3];
    exsc_mesh_worker_t *wrk[3];
    uint8_t sk[3][32];
    exsc_endpoint_t bind_ep, ep[3];
    exsc_mesh_config_t cfg;
    exsc_mesh_rx_item_t rx;
    exsc_peer_snapshot_t snap;
    int i, j;

    CHECK(exsc_addr_parse("127.0.0.1", 9, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY,
                          EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &bind_ep) == EXSC_MESH_OK,
          "bind 127.0.0.1:0");

    exsc_mesh_config_default(&cfg);
    cfg.retry_base_ns = UINT64_C(25000000); /* 25 ms fast retry for live drop test */
    cfg.retry_max_ns  = UINT64_C(200000000);
    cfg.max_retries   = 6;
    cfg.rekey_soft_pkts = 1000;

    for (i = 0; i < 3; i++) {
        mgr[i] = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr[i]));
        wrk[i] = (exsc_mesh_worker_t *)calloc(1, sizeof(*wrk[i]));
        CHECK(exsc_crypto_random_bytes(cap, sk[i], 32) == EXSC_CRYPTO_OK, "gen node sk");
        CHECK(exsc_session_mgr_init(mgr[i], cap, sk[i], &cfg) == EXSC_MESH_OK, "init node mgr");
        CHECK(exsc_mesh_worker_init(wrk[i], cap, mgr[i], &bind_ep) == EXSC_MESH_OK, "init node worker");
        ep[i] = exsc_mesh_worker_local_endpoint(wrk[i]);
        CHECK(ep[i].port != 0, "ephemeral UDP port assigned");
    }

    /* Full 3-node mesh peering: A<->B, B<->C, A<->C */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            if (i != j) {
                CHECK(exsc_session_mgr_add_peer(mgr[i], mgr[j]->local_s_pub, &ep[j], 0, NULL) == EXSC_MESH_OK,
                      "add mesh peer");
            }
        }
    }

    /* Inject 1 packet drop on Node B BEFORE starting workers to prove live
     * UDP handshake retry/backoff recovery! */
    atomic_store_explicit(&wrk[1]->drop_next_rx, 1, memory_order_release);

    for (i = 0; i < 3; i++) {
        CHECK(exsc_mesh_worker_start(wrk[i]) == EXSC_MESH_OK, "start worker thread");
    }

    /* Initiate all 3 links concurrently: A->B (first HS_INIT dropped!), B->C, A->C */
    CHECK(exsc_mesh_worker_enqueue_init(wrk[0], mgr[1]->local_s_pub) == EXSC_MESH_OK, "A->B init");
    CHECK(exsc_mesh_worker_enqueue_init(wrk[1], mgr[2]->local_s_pub) == EXSC_MESH_OK, "B->C init");
    CHECK(exsc_mesh_worker_enqueue_init(wrk[0], mgr[2]->local_s_pub) == EXSC_MESH_OK, "A->C init");

    /* Wait for all 6 directed peer states to become ESTABLISHED */
    for (i = 0; i < 3; i++) {
        for (j = 0; j < 3; j++) {
            if (i != j) {
                CHECK(wait_peer_established(wrk[i], mgr[j]->local_s_pub, 2000),
                      "live 3-peer Noise_KK handshake established");
            }
        }
    }
    CHECK(atomic_load_explicit(&wrk[1]->rx_dropped_total, memory_order_acquire) == 1,
          "confirmed 1 UDP packet dropped and recovered via retry/backoff");

    /* Bidirectional encrypted routing across all 3 pairs */
    CHECK(exsc_mesh_worker_enqueue_send(wrk[0], mgr[1]->local_s_pub, (const uint8_t *)"A-to-B", 6) == EXSC_MESH_OK, "send A->B");
    CHECK(exsc_mesh_worker_enqueue_send(wrk[1], mgr[2]->local_s_pub, (const uint8_t *)"B-to-C", 6) == EXSC_MESH_OK, "send B->C");
    CHECK(exsc_mesh_worker_enqueue_send(wrk[2], mgr[0]->local_s_pub, (const uint8_t *)"C-to-A", 6) == EXSC_MESH_OK, "send C->A");

    CHECK(exsc_mesh_worker_pop_rx(wrk[1], &rx, 1000) == EXSC_MESH_OK &&
          rx.len == 6 && memcmp(rx.data, "A-to-B", 6) == 0 &&
          memcmp(rx.peer_pub, mgr[0]->local_s_pub, 32) == 0, "B recv A-to-B");
    CHECK(exsc_mesh_worker_pop_rx(wrk[2], &rx, 1000) == EXSC_MESH_OK &&
          rx.len == 6 && memcmp(rx.data, "B-to-C", 6) == 0 &&
          memcmp(rx.peer_pub, mgr[1]->local_s_pub, 32) == 0, "C recv B-to-C");
    CHECK(exsc_mesh_worker_pop_rx(wrk[0], &rx, 1000) == EXSC_MESH_OK &&
          rx.len == 6 && memcmp(rx.data, "C-to-A", 6) == 0 &&
          memcmp(rx.peer_pub, mgr[2]->local_s_pub, 32) == 0, "A recv C-to-A");

    /* ---- Live Authenticated UDP Endpoint Roaming + Rogue Hijack Rejection ---- */
    {
        exsc_udp_socket_t rogue_sock;
        uint8_t spoof_pkt[64];
        exsc_endpoint_t ep_b_old = ep[1];
        exsc_endpoint_t ep_b_new;

        /* 1. Rogue UDP socket sends forged packet claiming B's wire_session_id to A */
        CHECK(exsc_mesh_worker_peer_snapshot(wrk[0], mgr[1]->local_s_pub, &snap) == EXSC_MESH_OK, "snap A->B");
        CHECK(exsc_udp_open(&bind_ep, &rogue_sock) == EXSC_MESH_OK, "open rogue UDP socket");
        memset(spoof_pkt, 0xAA, sizeof(spoof_pkt));
        spoof_pkt[0] = 0x4B; spoof_pkt[1] = 0x4E; /* "NK" magic */
        spoof_pkt[2] = 0; spoof_pkt[3] = 0;
        spoof_pkt[4] = (uint8_t)(snap.wire_session_id & 0xFF);
        spoof_pkt[5] = (uint8_t)((snap.wire_session_id >> 8) & 0xFF);
        spoof_pkt[6] = (uint8_t)((snap.wire_session_id >> 16) & 0xFF);
        spoof_pkt[7] = (uint8_t)((snap.wire_session_id >> 24) & 0xFF);
        CHECK(exsc_udp_sendto(&rogue_sock, &ep[0], spoof_pkt, sizeof(spoof_pkt)) == EXSC_MESH_OK, "rogue sends spoof");
        sleep_ms(40);
        exsc_udp_close(&rogue_sock);

        CHECK(exsc_mesh_worker_peer_snapshot(wrk[0], mgr[1]->local_s_pub, &snap) == EXSC_MESH_OK, "snap A->B after rogue");
        CHECK(exsc_endpoint_equal(&snap.endpoint, &ep_b_old) && snap.roam_count == 0 && snap.auth_fail_count >= 1,
              "live rogue UDP packet rejected & did NOT hijack route");

        /* 2. Node B migrates to a brand-new local UDP port while keeping its session */
        CHECK(exsc_mesh_worker_rebind_and_restart(wrk[1], &bind_ep) == EXSC_MESH_OK, "B rebinds to new UDP port");
        ep_b_new = exsc_mesh_worker_local_endpoint(wrk[1]);
        CHECK(ep_b_new.port != ep_b_old.port, "B has brand-new UDP port");

        /* B sends authenticated packet from new port -> A must roam & reply to new port! */
        CHECK(exsc_mesh_worker_enqueue_send(wrk[1], mgr[0]->local_s_pub, (const uint8_t *)"B-roamed", 8) == EXSC_MESH_OK,
              "B sends from new port");
        CHECK(exsc_mesh_worker_pop_rx(wrk[0], &rx, 1000) == EXSC_MESH_OK &&
              rx.len == 8 && memcmp(rx.data, "B-roamed", 8) == 0 &&
              exsc_endpoint_equal(&rx.src_ep, &ep_b_new), "A received B-roamed from new port");

        CHECK(exsc_mesh_worker_peer_snapshot(wrk[0], mgr[1]->local_s_pub, &snap) == EXSC_MESH_OK, "snap A->B after roam");
        CHECK(exsc_endpoint_equal(&snap.endpoint, &ep_b_new) && snap.roam_count == 1,
              "A updated B's endpoint after AEAD auth");

        /* A replies to B -> must reach B on its NEW port! */
        CHECK(exsc_mesh_worker_enqueue_send(wrk[0], mgr[1]->local_s_pub, (const uint8_t *)"A-found-B", 9) == EXSC_MESH_OK,
              "A replies to B's roamed port");
        CHECK(exsc_mesh_worker_pop_rx(wrk[1], &rx, 1000) == EXSC_MESH_OK &&
              rx.len == 9 && memcmp(rx.data, "A-found-B", 9) == 0,
              "B received A's reply on its new UDP port");
    }

    /* ---- Live Rekey under traffic (A <-> B) ---- */
    CHECK(exsc_mesh_worker_rekey_peer(wrk[0], mgr[1]->local_s_pub) == EXSC_MESH_OK, "A initiates live rekey");
    CHECK(exsc_mesh_worker_enqueue_send(wrk[0], mgr[1]->local_s_pub, (const uint8_t *)"epoch-1-pkt", 11) == EXSC_MESH_OK,
          "A sends on epoch 1");
    CHECK(exsc_mesh_worker_pop_rx(wrk[1], &rx, 1000) == EXSC_MESH_OK &&
          rx.len == 11 && memcmp(rx.data, "epoch-1-pkt", 11) == 0,
          "B commits candidate key after auth & delivers epoch-1-pkt");
    CHECK(exsc_mesh_worker_peer_snapshot(wrk[1], mgr[0]->local_s_pub, &snap) == EXSC_MESH_OK &&
          snap.recv_epoch == 1, "B recv_epoch == 1");

    /* ---- Live Peer Revocation (A revokes C) ---- */
    CHECK(exsc_mesh_worker_revoke_peer(wrk[0], mgr[2]->local_s_pub) == EXSC_MESH_OK, "A revokes C");
    CHECK(exsc_mesh_worker_enqueue_send(wrk[2], mgr[0]->local_s_pub, (const uint8_t *)"from-revoked-C", 14) == EXSC_MESH_OK,
          "C tries sending to A after revocation");
    CHECK(exsc_mesh_worker_pop_rx(wrk[0], &rx, 80) == EXSC_MESH_ERR_WOULD_BLOCK,
          "A dropped packet from revoked peer C");
    CHECK(exsc_mesh_worker_peer_snapshot(wrk[0], mgr[2]->local_s_pub, &snap) == EXSC_MESH_OK &&
          snap.state == EXSC_PEER_REVOKED, "C state is REVOKED on A");

    /* ---- Clean worker shutdown under active load ---- */
    for (i = 0; i < 16; i++) {
        (void)exsc_mesh_worker_enqueue_send(wrk[0], mgr[1]->local_s_pub, (const uint8_t *)"load", 4);
        (void)exsc_mesh_worker_enqueue_send(wrk[1], mgr[0]->local_s_pub, (const uint8_t *)"load", 4);
    }
    for (i = 0; i < 3; i++) {
        exsc_mesh_worker_destroy(wrk[i]);
        exsc_session_mgr_destroy(mgr[i]);
        OPENSSL_cleanse(sk[i], 32);
        free(wrk[i]);
        free(mgr[i]);
    }
}


/* ---- 5. Pinned-endpoint, hard-rekey refusal, tie-breaker & IPv6 UDP ---- */
static void test_extra_edge_cases(unsigned char *cap)
{
    exsc_session_mgr_t *mgr_a = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_a));
    exsc_session_mgr_t *mgr_b = (exsc_session_mgr_t *)calloc(1, sizeof(*mgr_b));
    exsc_mesh_out_pkt_t *pkt_a = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt_a));
    exsc_mesh_out_pkt_t *pkt_b = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt_b));
    exsc_mesh_out_pkt_t *reply = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*reply));
    exsc_mesh_config_t cfg;
    uint8_t sk_a[32], sk_b[32];
    exsc_endpoint_t ep_a, ep_b, ep_other;
    exsc_recv_kind_t kind = EXSC_RECV_NONE;
    uint32_t pidx = 0;
    uint8_t pt[64];
    size_t pt_len = 0;
    uint64_t now_ns = UINT64_C(20000000000);

    CHECK(exsc_crypto_random_bytes(cap, sk_a, 32) == EXSC_CRYPTO_OK, "extra sk_a");
    CHECK(exsc_crypto_random_bytes(cap, sk_b, 32) == EXSC_CRYPTO_OK, "extra sk_b");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 51001, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_a) == EXSC_MESH_OK, "extra ep_a");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 51002, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b) == EXSC_MESH_OK, "extra ep_b");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 51099, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_other) == EXSC_MESH_OK, "extra ep_other");

    exsc_mesh_config_default(&cfg);
    cfg.auto_rekey = 0;
    cfg.rekey_hard_pkts = 3;

    CHECK(exsc_session_mgr_init(mgr_a, cap, sk_a, &cfg) == EXSC_MESH_OK, "extra init A");
    CHECK(exsc_session_mgr_init(mgr_b, cap, sk_b, &cfg) == EXSC_MESH_OK, "extra init B");
    /* Pin B's endpoint on A */
    CHECK(exsc_session_mgr_add_peer(mgr_a, mgr_b->local_s_pub, &ep_b, 1, NULL) == EXSC_MESH_OK, "pin B on A");
    CHECK(exsc_session_mgr_add_peer(mgr_b, mgr_a->local_s_pub, &ep_a, 0, NULL) == EXSC_MESH_OK, "add A on B");

    /* Simultaneous handshake tie-breaker */
    CHECK(exsc_session_mgr_initiate(mgr_a, mgr_b->local_s_pub, now_ns, pkt_a) == EXSC_MESH_OK, "sim init A");
    CHECK(exsc_session_mgr_initiate(mgr_b, mgr_a->local_s_pub, now_ns, pkt_b) == EXSC_MESH_OK, "sim init B");
    {
        exsc_recv_kind_t ka = EXSC_RECV_NONE, kb = EXSC_RECV_NONE;
        exsc_mesh_out_pkt_t *rep_a = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*rep_a));
        exsc_mesh_out_pkt_t *rep_b = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*rep_b));
        CHECK(exsc_session_mgr_recv(mgr_a, &ep_b, pkt_b->data, pkt_b->len, now_ns, &ka, &pidx, NULL, 0, NULL, rep_a) == EXSC_MESH_OK,
              "sim A recv B init");
        CHECK(exsc_session_mgr_recv(mgr_b, &ep_a, pkt_a->data, pkt_a->len, now_ns, &kb, &pidx, NULL, 0, NULL, rep_b) == EXSC_MESH_OK,
              "sim B recv A init");
        CHECK((ka == EXSC_RECV_HANDSHAKE_REPLY && kb == EXSC_RECV_NONE) ||
              (kb == EXSC_RECV_HANDSHAKE_REPLY && ka == EXSC_RECV_NONE),
              "exactly one side yields on simultaneous handshake");
        if (ka == EXSC_RECV_HANDSHAKE_REPLY) {
            CHECK(exsc_session_mgr_recv(mgr_b, &ep_a, rep_a->data, rep_a->len, now_ns, &kb, &pidx, NULL, 0, NULL, NULL) == EXSC_MESH_OK &&
                  kb == EXSC_RECV_HANDSHAKE_COMPLETE, "winner B completes handshake");
        } else {
            CHECK(exsc_session_mgr_recv(mgr_a, &ep_b, rep_b->data, rep_b->len, now_ns, &ka, &pidx, NULL, 0, NULL, NULL) == EXSC_MESH_OK &&
                  ka == EXSC_RECV_HANDSHAKE_COMPLETE, "winner A completes handshake");
        }
        free(rep_a);
        free(rep_b);
    }

    /* Pinned endpoint rejects roaming even on authenticated packet */
    CHECK(exsc_session_mgr_send(mgr_b, mgr_a->local_s_pub, (const uint8_t *)"pin", 3, now_ns, pkt_b) == EXSC_MESH_OK, "B send pin");
    CHECK(exsc_session_mgr_recv(mgr_a, &ep_other, pkt_b->data, pkt_b->len, now_ns,
                                &kind, &pidx, pt, sizeof(pt), &pt_len, NULL) == EXSC_MESH_ERR_ENDPOINT_PINNED,
          "pinned endpoint rejects packet from non-pinned port");
    CHECK(exsc_endpoint_equal(&mgr_a->peers[0].endpoint, &ep_b), "pinned endpoint unchanged");

    /* Hard rekey limit refusal when auto_rekey == 0 */
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"1", 1, now_ns, pkt_a) == EXSC_MESH_OK, "hard pkt 1");
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"2", 1, now_ns, pkt_a) == EXSC_MESH_OK, "hard pkt 2");
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"3", 1, now_ns, pkt_a) == EXSC_MESH_OK, "hard pkt 3");
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"4", 1, now_ns, pkt_a) == EXSC_MESH_ERR_REKEY_REQUIRED,
          "4th packet refused at hard rekey threshold");
    CHECK(exsc_session_mgr_rekey_peer(mgr_a, mgr_b->local_s_pub, now_ns) == EXSC_MESH_OK, "manual rekey clears hard limit");
    CHECK(exsc_session_mgr_send(mgr_a, mgr_b->local_s_pub, (const uint8_t *)"4", 1, now_ns, pkt_a) == EXSC_MESH_OK,
          "send succeeds after manual rekey");

    /* IPv6 loopback non-blocking UDP socket round-trip (if kernel enables ::1) */
    {
        exsc_endpoint_t bind6;
        exsc_udp_socket_t s1, s2;
        if (exsc_addr_parse("::1", 3, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY, EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &bind6) == EXSC_MESH_OK &&
            exsc_udp_open(&bind6, &s1) == EXSC_MESH_OK) {
            if (exsc_udp_open(&bind6, &s2) == EXSC_MESH_OK) {
                uint8_t buf[16];
                size_t got = 0;
                exsc_endpoint_t src6;
                CHECK(exsc_udp_sendto(&s1, &s2.local_ep, (const uint8_t *)"ipv6ok", 6) == EXSC_MESH_OK, "IPv6 UDP sendto");
                sleep_ms(5);
                CHECK(exsc_udp_recvfrom(&s2, buf, sizeof(buf), &got, &src6) == EXSC_MESH_OK &&
                      got == 6 && memcmp(buf, "ipv6ok", 6) == 0 &&
                      exsc_endpoint_equal(&src6, &s1.local_ep), "IPv6 UDP recvfrom captures exact source");
                exsc_udp_close(&s2);
            }
            exsc_udp_close(&s1);
        }
    }

    exsc_session_mgr_destroy(mgr_a);
    exsc_session_mgr_destroy(mgr_b);
    OPENSSL_cleanse(sk_a, 32);
    OPENSSL_cleanse(sk_b, 32);
    free(mgr_a);
    free(mgr_b);
    free(pkt_a);
    free(pkt_b);
    free(reply);
}

int main(void)
{
    unsigned char cap[16];
    uint64_t exsc_rc;

    memset(cap, 0, sizeof(cap));
    CHECK(exsc_crypto_init(cap, 1) == EXSC_CRYPTO_OK, "init crypto cap");

    /* 1. Exsecutor .exsc self-test */
    exsc_rc = exs_applica_probas();
    CHECK(exsc_rc == 0, "Exsecutor mesh_transport.exsc applica_probas() == 0");

    /* 2. Address & DNS policy red-team suite */
    test_addr_policy();

    /* 3. Deterministic SessionManager adversarial suite */
    test_session_manager_adversarial(cap);

    /* 4. Live 3-peer loopback UDP mesh + roaming + retry + rekey + revocation */
    test_live_3peer_udp_mesh(cap);

    /* 5. Pinned-endpoint, hard-rekey refusal, tie-breaker & IPv6 UDP */
    test_extra_edge_cases(cap);

    CHECK(exsc_crypto_revoke(cap) == EXSC_CRYPTO_OK, "revoke crypto cap");

    if (g_fails != 0) {
        fprintf(stderr, "mesh: %d/%d checks FAILED\n", g_fails, g_checks);
        return 1;
    }
    printf("%d/%d checks passed (exsc + policy + adversarial + live 3-peer UDP mesh)\n", g_checks, g_checks);
    return 0;
}
