/* examples/mesh/exsc_mesh_control.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Mesh bootstrap & control protocol, strict canonical JSON peer-map config
 * parser/serializer, and integrated persistent mesh node combining:
 *   - exsc_mesh_keystore (encrypted-at-rest 0600/0700 keys)
 *   - exsc_mesh_store    (StreamDB v3 crash-safe persistence via lector_streamdb.exsc)
 *   - exsc_mesh_session  (multi-peer Noise_KK SessionManager)
 *   - exsc_mesh_worker   (capability-safe epoll/eventfd UDP worker)
 */
#ifndef EXSC_MESH_CONTROL_H
#define EXSC_MESH_CONTROL_H

#include "exsc_mesh_keystore.h"
#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"
#include "exsc_mesh_store.h"
#include "exsc_mesh_worker.h"

#include <stddef.h>
#include <stdint.h>

#define EXSC_CTRL_OK                  UINT64_C(0)
#define EXSC_CTRL_ERR_ARG             UINT64_C(1)
#define EXSC_CTRL_ERR_CAP             UINT64_C(2)
#define EXSC_CTRL_ERR_FORMAT          UINT64_C(3)
#define EXSC_CTRL_ERR_UTF8            UINT64_C(4)
#define EXSC_CTRL_ERR_DEPTH           UINT64_C(5)
#define EXSC_CTRL_ERR_DUP_KEY         UINT64_C(6)
#define EXSC_CTRL_ERR_SCHEMA          UINT64_C(7)
#define EXSC_CTRL_ERR_VERSION         UINT64_C(8)
#define EXSC_CTRL_ERR_BOUNDS          UINT64_C(9)
#define EXSC_CTRL_ERR_REPLAY          UINT64_C(10)
#define EXSC_CTRL_ERR_EPOCH_DOWNGRADE UINT64_C(11)
#define EXSC_CTRL_ERR_REVOKED         UINT64_C(12)
#define EXSC_CTRL_ERR_SELF            UINT64_C(13)
#define EXSC_CTRL_ERR_ADDR            UINT64_C(14)
#define EXSC_CTRL_ERR_STORE           UINT64_C(15)
#define EXSC_CTRL_ERR_KEYSTORE        UINT64_C(16)
#define EXSC_CTRL_ERR_NET             UINT64_C(17)

#define EXSC_CTRL_PROTO_VERSION       UINT8_C(1)
#define EXSC_CTRL_HDR_LEN             36U
#define EXSC_CTRL_MAX_FRAME_LEN       EXSC_MESH_MSG_MAX
#define EXSC_CTRL_MAX_JSON_LEN        32768U
#define EXSC_CTRL_MAX_JSON_DEPTH      8U

/* Control message types (carried inside Noise_KK AEAD transport) */
#define EXSC_CTRL_MSG_BOOTSTRAP_ANNOUNCE UINT8_C(1)
#define EXSC_CTRL_MSG_PEERMAP_SYNC       UINT8_C(2)
#define EXSC_CTRL_MSG_PEER_REVOKE        UINT8_C(3)
#define EXSC_CTRL_MSG_HEARTBEAT          UINT8_C(4)

/* Parsed canonical peer-map configuration */
typedef struct {
    uint32_t          version;
    uint32_t          peer_count;
    uint32_t          revoked_count;
    uint32_t          pad;
    uint64_t          epoch;
    exsc_store_peer_t peers[EXSC_STORE_MAX_PEERS];
    uint8_t           revoked[EXSC_STORE_MAX_REVOKED][32];
} exsc_peermap_t;

/* Decoded control message header + typed payload */
typedef struct {
    uint8_t  version;
    uint8_t  msg_type;
    uint16_t flags;
    uint32_t body_len;
    uint64_t epoch;
    uint64_t seq;
    uint64_t restart_gen;
    union {
        struct {
            uint64_t        peer_map_epoch;
            uint64_t        key_generation;
            exsc_endpoint_t listen_ep;
        } announce;
        struct {
            exsc_peermap_t map;
        } sync;
        struct {
            uint8_t  target_pub[32];
            uint64_t revoked_epoch;
            uint32_t reason_code;
        } revoke;
        struct {
            uint64_t uptime_ms;
            uint64_t peer_map_epoch;
            uint32_t active_peers;
            uint32_t revoked_peers;
        } heartbeat;
    } u;
} exsc_ctrl_msg_t;

typedef struct {
    uint8_t  seen;
    uint8_t  pad[7];
    uint8_t  peer_pub[32];
    uint64_t last_restart_gen;
    uint64_t last_seq;
} exsc_ctrl_peer_track_t;

#define EXSC_MESH_NODE_MAGIC UINT64_C(0x455853434E4F4431) /* "EXSCNOD1" */

/* Integrated persistent Noise_KK mesh node */
typedef struct {
    uint64_t               magic;
    unsigned char         *crypto_cap;
    char                   dir_path[256];
    char                   key_path[320];
    char                   db_path[320];
    exsc_mesh_store_backend_t store_backend;
    exsc_mesh_key_t        key;
    exsc_mesh_state_t      state;
    exsc_session_mgr_t     mgr;
    exsc_mesh_worker_t     worker;
    uint64_t               tx_ctrl_seq;
    uint32_t               track_count;
    uint32_t               pad;
    exsc_ctrl_peer_track_t tracks[EXSC_MESH_MAX_PEERS];
} exsc_mesh_node_t;

/* ---- Strict canonical JSON peer-map parser & serializer ---- */
uint64_t exsc_peermap_parse_json(
    const char *json,
    size_t json_len,
    exsc_peermap_t *out);

uint64_t exsc_peermap_to_json(
    const exsc_peermap_t *map,
    char *out,
    size_t cap,
    size_t *out_len);

/* ---- Canonical binary control wire codec ---- */
int exsc_ctrl_is_control_frame(const uint8_t *buf, size_t len);

uint64_t exsc_ctrl_encode_announce(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    uint64_t key_generation, const exsc_endpoint_t *listen_ep,
    uint8_t *out, size_t cap, size_t *out_len);

uint64_t exsc_ctrl_encode_sync(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    const exsc_peermap_t *map,
    uint8_t *out, size_t cap, size_t *out_len);

uint64_t exsc_ctrl_encode_revoke(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    const uint8_t target_pub[32], uint64_t revoked_epoch, uint32_t reason_code,
    uint8_t *out, size_t cap, size_t *out_len);

uint64_t exsc_ctrl_encode_heartbeat(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    uint64_t uptime_ms, uint32_t active_peers, uint32_t revoked_peers,
    uint8_t *out, size_t cap, size_t *out_len);

uint64_t exsc_ctrl_decode(
    const uint8_t *buf,
    size_t len,
    exsc_ctrl_msg_t *out);

/* ---- Persistent mesh node lifecycle ---- */
uint64_t exsc_mesh_node_start_from_disk(
    exsc_mesh_node_t *node,
    unsigned char *crypto_cap,
    const char *dir_path,
    const uint8_t kek32[32],
    int create_if_missing,
    const exsc_endpoint_t *bind_ep,
    const exsc_mesh_config_t *cfg);

uint64_t exsc_mesh_node_start_from_disk_with_backend(
    exsc_mesh_node_t *node,
    unsigned char *crypto_cap,
    const char *dir_path,
    const uint8_t kek32[32],
    int create_if_missing,
    exsc_mesh_store_backend_t backend,
    const exsc_endpoint_t *bind_ep,
    const exsc_mesh_config_t *cfg);

uint64_t exsc_mesh_node_apply_peermap_json(
    exsc_mesh_node_t *node,
    const char *json,
    size_t json_len);

uint64_t exsc_mesh_node_revoke_peer_durable(
    exsc_mesh_node_t *node,
    const uint8_t target_pub[32],
    uint32_t reason_code);

uint64_t exsc_mesh_node_handle_control(
    exsc_mesh_node_t *node,
    const uint8_t sender_pub[32],
    const uint8_t *frame,
    size_t frame_len,
    exsc_ctrl_msg_t *decoded_out);

uint64_t exsc_mesh_node_send_control(
    exsc_mesh_node_t *node,
    const uint8_t peer_pub[32],
    const uint8_t *frame,
    size_t frame_len);

void exsc_mesh_node_destroy(exsc_mesh_node_t *node);

/* ---- Flat C ABI wrappers for Exsecutor externus("C") ---- */
uint64_t exsc_mesh_ctrl_abi_validate_json(
    unsigned char *cap,
    const unsigned char *json,
    uint64_t json_len);

uint64_t exsc_mesh_ctrl_abi_selftest(unsigned char *cap);

#endif /* EXSC_MESH_CONTROL_H */
