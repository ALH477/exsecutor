/* examples/mesh/exsc_mesh_store.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Persistent, crash-safe, atomic mesh state storage built directly on
 * Exsecutor's StreamDB v3 container format (examples/streamdb/lector_streamdb.exsc):
 *   - Dual alternating 128-byte header slots with CRC-32/ISO-HDLC verification.
 *   - Reversed radix trie + sorted 16-byte UUID index + per-document CRC-32.
 *   - Reads and crash-recovery fallback execute the pure Exsecutor StreamDB v3
 *     reader compiled via `exsc --emitte c`.
 *   - Dual-slot append commits (preserving previous valid commit slot) and
 *     atomic snapshot compaction (temp file + fsync + rename + dir fsync).
 *   - Monotonic revocation tombstones (once revoked, never resurrected).
 */
#ifndef EXSC_MESH_STORE_H
#define EXSC_MESH_STORE_H

#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"

#include <stddef.h>
#include <stdint.h>

#define EXSC_STORE_OK              UINT64_C(0)
#define EXSC_STORE_ERR_ARG         UINT64_C(1)
#define EXSC_STORE_ERR_IO          UINT64_C(2)
#define EXSC_STORE_ERR_SYMLINK     UINT64_C(3)
#define EXSC_STORE_ERR_CORRUPT     UINT64_C(4)
#define EXSC_STORE_ERR_CAPACITY    UINT64_C(5)
#define EXSC_STORE_ERR_FULL        UINT64_C(6)
#define EXSC_STORE_ERR_REVOKED     UINT64_C(7)
#define EXSC_STORE_ERR_NOT_FOUND   UINT64_C(8)

#define EXSC_STORE_MAX_PEERS       EXSC_MESH_MAX_PEERS
#define EXSC_STORE_MAX_REVOKED     64U
#define EXSC_STREAMDB_CAPACITAS    65536U

typedef struct {
    uint8_t         static_pub[32];
    exsc_endpoint_t endpoint;
    uint8_t         pinned;
    uint8_t         pad[7];
    uint64_t        added_epoch;
} exsc_store_peer_t;

typedef struct {
    uint8_t  static_pub[32];
    uint64_t revoked_epoch;
    uint64_t revoked_gen;
    uint32_t reason_code;
    uint32_t pad;
} exsc_store_revoked_t;

typedef struct {
    uint64_t             commit_seq;
    uint64_t             restart_generation;
    uint64_t             peer_map_epoch;
    uint64_t             key_generation;
    uint8_t              local_pub[32];
    uint32_t             peer_count;
    uint32_t             revoked_count;
    exsc_store_peer_t    peers[EXSC_STORE_MAX_PEERS];
    exsc_store_revoked_t revoked[EXSC_STORE_MAX_REVOKED];
} exsc_mesh_state_t;

void exsc_mesh_state_init(exsc_mesh_state_t *st, const uint8_t local_pub32[32], uint64_t key_gen);

int exsc_mesh_state_is_revoked(const exsc_mesh_state_t *st, const uint8_t pub32[32]);

uint64_t exsc_mesh_state_upsert_peer(
    exsc_mesh_state_t *st,
    const uint8_t pub32[32],
    const exsc_endpoint_t *ep,
    int pinned,
    uint64_t epoch);

uint64_t exsc_mesh_state_revoke_peer(
    exsc_mesh_state_t *st,
    const uint8_t pub32[32],
    uint64_t revoked_epoch,
    uint32_t reason_code);

/* Load and verify a StreamDB v3 file using examples/streamdb/lector_streamdb.exsc. */
uint64_t exsc_mesh_store_load(
    const char *db_path,
    exsc_mesh_state_t *out,
    uint64_t *selected_slot_out);

/* Commit via dual-slot append when space allows, or automatic atomic compaction. */
uint64_t exsc_mesh_store_commit(
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st);

/* Force atomic snapshot compaction (temp file + fsync + rename + dir fsync). */
uint64_t exsc_mesh_store_compact(
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st);

/* Open existing DB (or create fresh), increment restart_generation, commit atomically. */
uint64_t exsc_mesh_store_open_and_bump(
    const char *dir_path,
    const char *db_path,
    const uint8_t local_pub32[32],
    uint64_t key_gen,
    exsc_mesh_state_t *out);

typedef enum {
    EXSC_MESH_STORE_STREAMDB  = 0,
    EXSC_MESH_STORE_BLOCKCARD = 1
} exsc_mesh_store_backend_t;

/* Backend-aware storage API (StreamDB v3 default, or fixed-block BlockCard). */
uint64_t exsc_mesh_store_load_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *db_path,
    exsc_mesh_state_t *out,
    uint64_t *selected_slot_out);

uint64_t exsc_mesh_store_commit_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st);

uint64_t exsc_mesh_store_open_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *dir_path,
    const char *db_path,
    const uint8_t local_pub32[32],
    uint64_t key_gen,
    exsc_mesh_state_t *out);

#endif /* EXSC_MESH_STORE_H */
