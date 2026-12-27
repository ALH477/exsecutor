<!-- examples/mesh/README.md -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- SPDX-FileCopyrightText: 2026 DeMoD LLC -->

# `examples/mesh/` — Multi-Peer `Noise_KK` SessionManager & UDP Polling

Phase 2 of Exsecutor's `Noise_KK` mesh stack, built directly on top of
`examples/cryptographia/` (OpenSSL 3 `libcrypto`) and `examples/noise_kk/`
(`Noise_KK_25519_ChaChaPoly_BLAKE2s`).

## Components

- **`exsc_mesh_net.{h,c}`**:
  - **Strict numeric-only address/DNS policy**: `EXSC_ADDR_POLICY_NUMERIC_ONLY`
    is the default (`inet_pton` for IPv4/IPv6 literals only — zero ambient
    `getaddrinfo` / DNS calls). Rejects hostnames (`EXSC_MESH_ERR_DNS_DENIED`),
    embedded NULs, whitespace/control chars, oversized strings, port 0,
    unspecified (`0.0.0.0`/`::`), and multicast addresses unless explicitly
    permitted by policy flags.
  - **Source-address-aware UDP**: unconnected non-blocking UDP sockets
    (`SOCK_DGRAM | SOCK_NONBLOCK | SOCK_CLOEXEC`) using `recvfrom`/`sendto`
    with `sockaddr_storage` (IPv4 and IPv6).
  - **Event polling**: `epoll_create1(EPOLL_CLOEXEC)` +
    `eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC)` wakeup without busy-spinning.
- **`exsc_mesh_session.{h,c}`**:
  - **Multi-peer `SessionManager`**: bounded peer table (`EXSC_MESH_MAX_PEERS = 64`)
    with per-peer state machine (`IDLE`, `HANDSHAKE_INIT_SENT`, `ESTABLISHED`,
    `REKEYING`, `REVOKED`).
  - **Peer routing**: O(1) open-addressed `wire_session_id` hash table for
    inbound transport packets, constant-time static pubkey lookup for outbound
    sends and handshake routing, and endpoint lookup.
  - **Monotonic retry & backoff**: explicit `now_ns` parameter (zero ambient
    `time()`), exponential backoff with CSPRNG jitter and max-retry cap.
  - **Authenticated endpoint roaming**: peer UDP endpoints are updated *only*
    after AEAD authentication succeeds; unauthenticated spoofed packets never
    hijack routes.
  - **Session/key lifecycle**: soft/hard rekey thresholds, candidate-key
    commit-after-authentication, graceful old-session drain, immediate peer
    revocation, and mandatory `OPENSSL_cleanse` zeroization on revoke/destroy.
- **`exsc_mesh_worker.{h,c}`**:
  - **Capability-safe worker thread**: zero global mutable state, explicit
    capability context, bounded mutex-protected TX/RX ring queues, strict
    non-nested lock discipline, clean `eventfd` wakeup + `pthread_join` shutdown.
- **`mesh_transport.exsc` & `mesh_transport.h`**:
  - Exsecutor capability-gated facade and self-test emitted via
    `build/exsc aedifica --hospes x86_64-linux --emitte {c,h}`.

## Verification

```sh
examples/mesh/proba_c.sh gcc
```

Runs deterministic `--emitte c`/`--emitte h` checks, Exsecutor self-tests,
DNS/address policy red-team tests, adversarial `SessionManager` tests, and a
live 3-peer loopback UDP mesh test (concurrent handshakes, packet drop + retry
recovery, authenticated UDP roaming vs rogue hijack rejection, live rekey, live
revocation, clean shutdown under load) under **ASan+UBSan** (`-O0`, `-O2`) and
**ThreadSanitizer** (`-O2`, zero data races).

---

## Phase 3: Persistent Control Protocol, StreamDB v3 Storage, Production Keystore & Audit

- **Production Keystore (`exsc_mesh_keystore.{h,c}`)**: Encrypted-at-rest X25519 static keys using ChaCha20-Poly1305 AEAD keyed via HKDF-BLAKE2s256 from an explicit caller-provided 32-byte KEK capability (zero ambient env vars). Strictly enforces `0700` key directories, `0600` regular files, `O_NOFOLLOW` symlink rejection, atomic create/rotate (`O_CREAT|O_EXCL` + `fsync` + `rename` + dir `fsync`), best-effort `mlock()`, and mandatory `OPENSSL_cleanse()`.
- **StreamDB v3 Persistence (`exsc_mesh_store.{h,c}`)**: Writes genuine StreamDB v3 containers (dual alternating 128-byte header slots, reversed radix trie, sorted 16-byte UUID index, CRC-32/ISO-HDLC everywhere) and executes the pure Exsecutor reader (`examples/streamdb/lector_streamdb.exsc` compiled via `exsc --emitte c`) on every load and crash-recovery fallback. Supports dual-slot append commits, automatic atomic snapshot compaction, monotonic revocation tombstones, and persistent `restart_generation` bumping on every restart.
- **Bootstrap / Control Protocol & Canonical JSON (`exsc_mesh_control.{h,c}`, `mesh_control.exsc`)**: Strict zero-dependency canonical JSON peer-map parser/serializer (no duplicate keys, no trailing junk, strict UTF-8, numeric-only IP policy) and canonical binary control messages (`BOOTSTRAP_ANNOUNCE`, `PEERMAP_SYNC`, `PEER_REVOKE`, `HEARTBEAT`) carried inside encrypted `Noise_KK` transport with per-peer `(restart_gen, seq)` anti-replay and monotonic epoch/revocation enforcement.
- **Independent Adversarial Security Audit (`SECURITY_AUDIT.md`)**: Documents the threat model, attack surfaces audited across Phases 1–3, three concrete hardening fixes landed in `exsc_mesh_session.c` (H1–H3), residual limitations, and full reproduction commands.

---

## Optional Fixed-Block Memory-Card Storage (`EXSC_MESH_STORE_BLOCKCARD`)

In addition to the default StreamDB v3 backend (`EXSC_MESH_STORE_STREAMDB`),
mesh nodes can persist their state onto a fixed-block, GameCube/Wii
memory-card-style storage image (`mesh.card`, mode `0600`, `O_NOFOLLOW`):

- **Pure Exsecutor Core (`blockcard.exsc`, `blockcard.h`)**: Zero-I/O,
  zero-capability pure Exsecutor module compiled via `exsc --emitte {c,h}`.
  Implements the strict block rounding-up rule (`exs_tabula_truncos_computa`),
  dual A/B slot selection (`exs_tabula_eligere_locum`), free/bad-block
  accounting (`exs_tabula_numera_liberos`, `exs_tabula_numera_malos`), full
  FAT invariant & cycle verification (`exs_tabula_fat_proba`), and per-entry
  visited-bitmap chain validation (`exs_tabula_catena_proba`).
- **Fixed-Block Engine (`exsc_blockcard.{h,c}`)**:
  - **Uniform 4096-byte blocks** (configurable 16..1024 blocks; default 64
    blocks = 256 KiB, an 8×8 grid with **5 reserved system blocks** + **59 user
    data blocks**).
  - **Blocks 0..4 (Reserved System Blocks)**:
    - **Block 0 (Superblock)**: `"EXBC"` magic, version, geometry, 16-byte
      card UUID, CRC-32/ISO-HDLC.
    - **Blocks 1 & 2 (Dual A/B Directory Slots)**: up to 63 named entries
      (name, byte_len, block_count, head_block, entry_crc32), monotonic
      `commit_gen`, slot CRC-32.
    - **Blocks 3 & 4 (Dual A/B FAT Slots)**: 16-bit entries (`0x0000` FREE,
      `0xFFFD` RESERVED_SYSTEM, `0xFFFE` CORRUPTED/BAD, `0xFFFF` EOF, or
      `5..total_blocks-1` next block), matching `commit_gen`, slot CRC-32.
  - **Atomic Copy-on-Write Commits**: New/updated data blocks (4064-byte
    payload + 32-byte header with block index, chain sequence, and full-block
    CRC-32) are written strictly into currently `FREE` blocks and `fsync()`d
    before flipping the inactive `(Dir, FAT)` slot pair with `commit_gen + 1`
    and `fsync()`. On mount, any torn/corrupted newest slot cleanly falls back
    to the intact previous slot.
  - **Strict Rounding, Fragmentation & Bad-Block Quarantine**: Every non-zero
    entry consumes `ceil(byte_len / 4064)` full blocks, chains freely across
    non-contiguous free blocks, detects bit-flips via CRC-32, and permanently
    quarantines corrupted blocks (`0xFFFE`) via `exsc_blockcard_mark_bad()` /
    `exsc_blockcard_scrub()` so they are never reallocated. Grid state is
    inspectable via `exsc_blockcard_stats()` and `exsc_blockcard_inspect_grid()`.
- **Pluggable Backend API (`exsc_mesh_store.{h,c}`, `exsc_mesh_control.{h,c}`)**:
  Pass `EXSC_MESH_STORE_BLOCKCARD` to `exsc_mesh_store_open_with_backend()`,
  `exsc_mesh_store_commit_with_backend()`, `exsc_mesh_store_load_with_backend()`,
  or `exsc_mesh_node_start_from_disk_with_backend()`. Existing StreamDB v3 APIs
  remain 100% backwards-compatible and default.
