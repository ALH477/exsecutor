/* examples/mesh/mesh_node_e2e.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Standalone OS-process Noise_KK encrypted UDP mesh node runner for live
 * multi-process and cross-architecture E2E integration proofs.
 *
 * Usage:
 *   mesh_node_e2e <dir> <kek_hex64> <streamdb|blockcard> <create:0|1> <port:0|N>
 *
 * Startup line on stdout:
 *   READY pub=<hex64> port=<u16> gen=<u64> backend=<streamdb|blockcard>
 *
 * Line-oriented command protocol on stdin (flushed line-by-line responses):
 *   PEERMAP <json>
 *   INIT <peer_pub_hex64>
 *   SEND <peer_pub_hex64> <ascii_payload>
 *   SEND_CTRL_HB <peer_pub_hex64> <epoch> <seq>
 *   CAPTURE_SEND <peer_pub_hex64> <ascii_payload>
 *   REPLAY_RAW <dst_port> <hex_bytes>
 *   RECV <timeout_ms>
 *   RECV_CTRL <timeout_ms>
 *   EXPECT_NO_RX <timeout_ms>
 *   REVOKE <peer_pub_hex64> <reason_u32>
 *   IS_REVOKED <peer_pub_hex64>
 *   PEER_STATE <peer_pub_hex64>
 *   QUIT
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_crypto_openssl.h"
#include "exsc_noise_kk.h"
#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"
#include "exsc_mesh_worker.h"
#include "exsc_mesh_keystore.h"
#include "exsc_mesh_store.h"
#include "exsc_mesh_control.h"
#include "exsc_blockcard.h"

#include <errno.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "FATAL: exsrt_abortus(%u)\n", kind);
    abort();
}

static void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

static void to_hex(const uint8_t *in, size_t len, char *out)
{
    static const char H[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < len; i++) {
        out[i * 2]     = H[(in[i] >> 4) & 0x0FU];
        out[i * 2 + 1] = H[in[i] & 0x0FU];
    }
    out[len * 2] = '\0';
}

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int from_hex(const char *hex, uint8_t *out, size_t max_bytes, size_t *out_len)
{
    size_t slen = strlen(hex);
    size_t i;
    if ((slen & 1U) != 0 || (slen / 2U) > max_bytes) return -1;
    for (i = 0; i < slen / 2U; i++) {
        int hi = hex_nibble(hex[i * 2]);
        int lo = hex_nibble(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    if (out_len) *out_len = slen / 2U;
    return 0;
}

static int parse_pub32(const char *hex, uint8_t pub[32])
{
    size_t n = 0;
    if (strlen(hex) != 64) return -1;
    if (from_hex(hex, pub, 32, &n) != 0 || n != 32) return -1;
    return 0;
}

static void strip_newline(char *s)
{
    size_t n = strlen(s);
    while (n > 0 && (s[n - 1] == '\n' || s[n - 1] == '\r')) {
        s[--n] = '\0';
    }
}

int main(int argc, char **argv)
{
    unsigned char cap_storage[EXSC_CRYPTO_CAP_SIZE];
    uint8_t kek[32];
    exsc_mesh_store_backend_t backend;
    const char *backend_name;
    int create_if_missing;
    unsigned long port_ul;
    exsc_endpoint_t bind_ep, local_ep;
    exsc_mesh_node_t *node = NULL;
    char pub_hex[65];
    char line[16384];
    int exit_code = 0;

    if (argc != 6) {
        fprintf(stderr, "usage: %s <dir> <kek_hex64> <streamdb|blockcard> <create:0|1> <port:0|N>\n", argv[0]);
        return 2;
    }

    if (parse_pub32(argv[2], kek) != 0) {
        fprintf(stderr, "ERR bad kek hex\n");
        return 2;
    }

    if (strcmp(argv[3], "streamdb") == 0) {
        backend = EXSC_MESH_STORE_STREAMDB;
        backend_name = "streamdb";
    } else if (strcmp(argv[3], "blockcard") == 0) {
        backend = EXSC_MESH_STORE_BLOCKCARD;
        backend_name = "blockcard";
    } else {
        fprintf(stderr, "ERR unknown backend: %s\n", argv[3]);
        return 2;
    }

    create_if_missing = (atoi(argv[4]) != 0) ? 1 : 0;
    port_ul = strtoul(argv[5], NULL, 10);
    if (port_ul > 65535UL) {
        fprintf(stderr, "ERR bad port\n");
        return 2;
    }

    memset(cap_storage, 0, sizeof(cap_storage));
    if (exsc_crypto_init(cap_storage, 1) != EXSC_CRYPTO_OK) {
        fprintf(stderr, "ERR crypto_init\n");
        return 1;
    }

    if (exsc_addr_parse("127.0.0.1", 9, (uint16_t)port_ul,
                        EXSC_ADDR_POLICY_NUMERIC_ONLY,
                        EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &bind_ep) != EXSC_MESH_OK) {
        fprintf(stderr, "ERR addr_parse\n");
        (void)exsc_crypto_revoke(cap_storage);
        return 1;
    }

    node = (exsc_mesh_node_t *)calloc(1, sizeof(*node));
    if (!node) {
        fprintf(stderr, "ERR oom\n");
        (void)exsc_crypto_revoke(cap_storage);
        return 1;
    }

    {
        uint64_t rc = exsc_mesh_node_start_from_disk_with_backend(
            node, cap_storage, argv[1], kek, create_if_missing, backend, &bind_ep, NULL);
        if (rc != EXSC_CTRL_OK) {
            fprintf(stderr, "ERR start rc=%llu\n", (unsigned long long)rc);
            free(node);
            (void)exsc_crypto_revoke(cap_storage);
            return 1;
        }
    }

    local_ep = exsc_mesh_worker_local_endpoint(&node->worker);
    to_hex(node->key.pub_key, 32, pub_hex);
    printf("READY pub=%s port=%u gen=%llu backend=%s\n",
           pub_hex,
           (unsigned)local_ep.port,
           (unsigned long long)node->state.restart_generation,
           backend_name);
    fflush(stdout);

    while (fgets(line, sizeof(line), stdin) != NULL) {
        strip_newline(line);
        if (line[0] == '\0') continue;

        if (strncmp(line, "PEERMAP ", 8) == 0) {
            const char *json = line + 8;
            uint64_t rc = exsc_mesh_node_apply_peermap_json(node, json, strlen(json));
            if (rc != EXSC_CTRL_OK) {
                printf("ERR peermap rc=%llu\n", (unsigned long long)rc);
                exit_code = 1;
            } else {
                printf("OK peermap epoch=%llu peers=%u revoked=%u\n",
                       (unsigned long long)node->state.peer_map_epoch,
                       (unsigned)node->state.peer_count,
                       (unsigned)node->state.revoked_count);
            }
            fflush(stdout);
        } else if (strncmp(line, "INIT ", 5) == 0) {
            uint8_t peer_pub[32];
            int tries;
            uint64_t sid = 0;
            exsc_peer_snapshot_t snap;
            if (parse_pub32(line + 5, peer_pub) != 0) {
                printf("ERR bad_pub\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            if (exsc_mesh_worker_enqueue_init(&node->worker, peer_pub) != EXSC_MESH_OK) {
                printf("ERR enqueue_init\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            memset(&snap, 0, sizeof(snap));
            for (tries = 0; tries < 300; tries++) {
                (void)exsc_mesh_worker_peer_snapshot(&node->worker, peer_pub, &snap);
                if (snap.state == EXSC_PEER_ESTABLISHED) break;
                sleep_ms(10);
            }
            if (snap.state == EXSC_PEER_ESTABLISHED) {
                pthread_mutex_lock(&node->worker.mgr_lock);
                {
                    int32_t idx = exsc_session_mgr_find_by_pubkey(&node->mgr, peer_pub);
                    if (idx >= 0) sid = node->mgr.peers[idx].sess.wire_session_id;
                }
                pthread_mutex_unlock(&node->worker.mgr_lock);
                printf("OK established sid=%llu\n", (unsigned long long)sid);
            } else {
                printf("ERR init_timeout state=%u\n", (unsigned)snap.state);
                exit_code = 1;
            }
            fflush(stdout);
        } else if (strncmp(line, "SEND ", 5) == 0) {
            char phex[65];
            uint8_t peer_pub[32];
            const char *payload;
            if (strlen(line + 5) < 66 || line[5 + 64] != ' ') {
                printf("ERR bad_send_args\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            memcpy(phex, line + 5, 64);
            phex[64] = '\0';
            payload = line + 5 + 65;
            if (parse_pub32(phex, peer_pub) != 0) {
                printf("ERR bad_pub\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            {
                uint64_t rc = exsc_mesh_worker_enqueue_send(
                    &node->worker, peer_pub, (const uint8_t *)payload, strlen(payload));
                if (rc != EXSC_MESH_OK) {
                    printf("ERR send rc=%llu\n", (unsigned long long)rc);
                    exit_code = 1;
                } else {
                    printf("OK sent\n");
                }
            }
            fflush(stdout);
        } else if (strncmp(line, "SEND_CTRL_HB ", 13) == 0) {
            char phex[65];
            unsigned long long epoch = 0, seq = 0;
            uint8_t peer_pub[32];
            uint8_t frame[256];
            size_t flen = 0;
            if (sscanf(line + 13, "%64s %llu %llu", phex, &epoch, &seq) != 3 ||
                parse_pub32(phex, peer_pub) != 0) {
                printf("ERR bad_ctrl_args\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            if (exsc_ctrl_encode_heartbeat(
                    (uint64_t)epoch, (uint64_t)seq, node->state.restart_generation,
                    1234, node->state.peer_count, node->state.revoked_count,
                    frame, sizeof(frame), &flen) != EXSC_CTRL_OK) {
                printf("ERR encode_hb\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            if (exsc_mesh_node_send_control(node, peer_pub, frame, flen) != EXSC_CTRL_OK) {
                printf("ERR send_ctrl\n");
                exit_code = 1;
            } else {
                printf("OK ctrl_sent\n");
            }
            fflush(stdout);
        } else if (strncmp(line, "CAPTURE_SEND ", 13) == 0) {
            char phex[65];
            uint8_t peer_pub[32];
            const char *payload;
            exsc_mesh_out_pkt_t *pkt = NULL;
            uint64_t rc;
            if (strlen(line + 13) < 66 || line[13 + 64] != ' ') {
                printf("ERR bad_capture_args\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            memcpy(phex, line + 13, 64);
            phex[64] = '\0';
            payload = line + 13 + 65;
            if (parse_pub32(phex, peer_pub) != 0) {
                printf("ERR bad_pub\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            pkt = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt));
            if (!pkt) {
                printf("ERR oom\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            pthread_mutex_lock(&node->worker.mgr_lock);
            rc = exsc_session_mgr_send(
                &node->mgr, peer_pub, (const uint8_t *)payload, strlen(payload),
                exsc_monotonic_ns(), pkt);
            pthread_mutex_unlock(&node->worker.mgr_lock);
            if (rc != EXSC_MESH_OK) {
                printf("ERR mgr_send rc=%llu\n", (unsigned long long)rc);
                exit_code = 1;
            } else if (exsc_udp_sendto(&node->worker.sock, &pkt->dst, pkt->data, pkt->len) != EXSC_MESH_OK) {
                printf("ERR udp_sendto\n");
                exit_code = 1;
            } else {
                char *hex = (char *)malloc(pkt->len * 2U + 1U);
                if (!hex) {
                    printf("ERR oom\n");
                    exit_code = 1;
                } else {
                    to_hex(pkt->data, pkt->len, hex);
                    printf("OK captured hex=%s\n", hex);
                    free(hex);
                }
            }
            free(pkt);
            fflush(stdout);
        } else if (strncmp(line, "REPLAY_RAW ", 11) == 0) {
            unsigned long dst_port = 0;
            const char *sp = strchr(line + 11, ' ');
            exsc_endpoint_t dst_ep;
            uint8_t raw[EXSC_MESH_MAX_PKT_LEN];
            size_t raw_len = 0;
            if (!sp) {
                printf("ERR bad_replay_args\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            dst_port = strtoul(line + 11, NULL, 10);
            if (dst_port == 0 || dst_port > 65535UL ||
                from_hex(sp + 1, raw, sizeof(raw), &raw_len) != 0 || raw_len == 0) {
                printf("ERR bad_replay_hex\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            if (exsc_addr_parse("127.0.0.1", 9, (uint16_t)dst_port,
                                EXSC_ADDR_POLICY_NUMERIC_ONLY,
                                EXSC_ADDR_FLAG_NONE, &dst_ep) != EXSC_MESH_OK ||
                exsc_udp_sendto(&node->worker.sock, &dst_ep, raw, raw_len) != EXSC_MESH_OK) {
                printf("ERR replay_send\n");
                exit_code = 1;
            } else {
                printf("OK replayed len=%zu\n", raw_len);
            }
            fflush(stdout);
        } else if (strncmp(line, "RECV ", 5) == 0) {
            int timeout_ms = atoi(line + 5);
            exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
            if (!rx) {
                printf("ERR oom\n");
                exit_code = 1;
            } else {
                uint64_t rc = exsc_mesh_worker_pop_rx(&node->worker, rx, timeout_ms);
                if (rc != EXSC_MESH_OK) {
                    printf("ERR recv rc=%llu\n", (unsigned long long)rc);
                    exit_code = 1;
                } else {
                    char fhex[65];
                    to_hex(rx->peer_pub, 32, fhex);
                    if (rx->len < sizeof(rx->data)) rx->data[rx->len] = '\0';
                    printf("OK rx from=%s len=%zu data=%.*s\n",
                           fhex, rx->len, (int)rx->len, (const char *)rx->data);
                }
                free(rx);
            }
            fflush(stdout);
        } else if (strncmp(line, "RECV_CTRL ", 10) == 0) {
            int timeout_ms = atoi(line + 10);
            exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
            exsc_ctrl_msg_t *msg = (exsc_ctrl_msg_t *)calloc(1, sizeof(*msg));
            if (!rx || !msg) {
                printf("ERR oom\n");
                exit_code = 1;
            } else {
                uint64_t rc = exsc_mesh_worker_pop_rx(&node->worker, rx, timeout_ms);
                if (rc != EXSC_MESH_OK) {
                    printf("ERR recv_ctrl_rx rc=%llu\n", (unsigned long long)rc);
                    exit_code = 1;
                } else {
                    rc = exsc_mesh_node_handle_control(node, rx->peer_pub, rx->data, rx->len, msg);
                    if (rc != EXSC_CTRL_OK) {
                        printf("ERR handle_ctrl rc=%llu\n", (unsigned long long)rc);
                        exit_code = 1;
                    } else {
                        printf("OK ctrl type=%u epoch=%llu seq=%llu gen=%llu\n",
                               (unsigned)msg->msg_type,
                               (unsigned long long)msg->epoch,
                               (unsigned long long)msg->seq,
                               (unsigned long long)msg->restart_gen);
                    }
                }
            }
            free(msg);
            free(rx);
            fflush(stdout);
        } else if (strncmp(line, "EXPECT_NO_RX ", 13) == 0) {
            int timeout_ms = atoi(line + 13);
            exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
            if (!rx) {
                printf("ERR oom\n");
                exit_code = 1;
            } else {
                uint64_t rc = exsc_mesh_worker_pop_rx(&node->worker, rx, timeout_ms);
                if (rc == EXSC_MESH_ERR_WOULD_BLOCK) {
                    printf("OK no_rx\n");
                } else {
                    printf("ERR unexpected_rx rc=%llu len=%zu\n",
                           (unsigned long long)rc, rx->len);
                    exit_code = 1;
                }
                free(rx);
            }
            fflush(stdout);
        } else if (strncmp(line, "REVOKE ", 7) == 0) {
            char phex[65];
            unsigned int reason = 0;
            uint8_t peer_pub[32];
            if (sscanf(line + 7, "%64s %u", phex, &reason) != 2 ||
                parse_pub32(phex, peer_pub) != 0) {
                printf("ERR bad_revoke_args\n");
                exit_code = 1;
                fflush(stdout);
                continue;
            }
            {
                uint64_t rc = exsc_mesh_node_revoke_peer_durable(node, peer_pub, (uint32_t)reason);
                if (rc != EXSC_CTRL_OK) {
                    printf("ERR revoke rc=%llu\n", (unsigned long long)rc);
                    exit_code = 1;
                } else {
                    printf("OK revoked\n");
                }
            }
            fflush(stdout);
        } else if (strncmp(line, "IS_REVOKED ", 11) == 0) {
            uint8_t peer_pub[32];
            if (parse_pub32(line + 11, peer_pub) != 0) {
                printf("ERR bad_pub\n");
                exit_code = 1;
            } else {
                printf("OK is_revoked=%d\n", exsc_mesh_state_is_revoked(&node->state, peer_pub) ? 1 : 0);
            }
            fflush(stdout);
        } else if (strncmp(line, "PEER_STATE ", 11) == 0) {
            uint8_t peer_pub[32];
            exsc_peer_snapshot_t snap;
            if (parse_pub32(line + 11, peer_pub) != 0) {
                printf("ERR bad_pub\n");
                exit_code = 1;
            } else {
                memset(&snap, 0, sizeof(snap));
                if (exsc_mesh_worker_peer_snapshot(&node->worker, peer_pub, &snap) != EXSC_MESH_OK) {
                    printf("ERR peer_snapshot\n");
                    exit_code = 1;
                } else {
                    printf("OK peer_state=%u\n", (unsigned)snap.state);
                }
            }
            fflush(stdout);
        } else if (strcmp(line, "QUIT") == 0) {
            printf("OK quit\n");
            fflush(stdout);
            break;
        } else {
            printf("ERR unknown_cmd\n");
            exit_code = 1;
            fflush(stdout);
        }
    }

    exsc_mesh_node_destroy(node);
    free(node);
    OPENSSL_cleanse(kek, sizeof(kek));
    (void)exsc_crypto_revoke(cap_storage);
    return exit_code;
}
