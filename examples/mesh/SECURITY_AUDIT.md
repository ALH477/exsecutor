<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Independent Adversarial Security Audit — Exsecutor `Noise_KK` Mesh Stack

This document records an adversarial code and security review covering the full
Exsecutor encrypted UDP mesh stack:

- **Phase 1 — Cryptography & Noise**: `examples/cryptographia/exsc_crypto_openssl.{h,c}`,
  `examples/noise_kk/exsc_noise_kk.{h,c}`, `examples/noise_kk/noise_kk.exsc`
- **Phase 2 — Transport, SessionManager & Worker**: `examples/mesh/exsc_mesh_net.{h,c}`,
  `examples/mesh/exsc_mesh_session.{h,c}`, `examples/mesh/exsc_mesh_worker.{h,c}`,
  `examples/mesh/mesh_transport.exsc`
- **Phase 3 — Control Protocol, StreamDB v3 Persistence & Keystore**:
  `examples/mesh/exsc_mesh_keystore.{h,c}`, `examples/mesh/exsc_mesh_store.{h,c}`
  (linked directly with `examples/streamdb/lector_streamdb.exsc`),
  `examples/mesh/exsc_mesh_control.{h,c}`, `examples/mesh/mesh_control.exsc`

---

## 1. Threat Model & Trust Boundaries

| Adversary | Capabilities | Security Goals |
|-----------|--------------|----------------|
| **Active on-path network attacker** | Inject, drop, reorder, duplicate, replay, or tamper with any UDP datagram; spoof source IP/port. | Mutual static authentication (`Noise_KK`), confidentiality/integrity (ChaCha20-Poly1305), 128-bit sliding-window anti-replay, authenticated-only endpoint roaming, no session eviction via replayed handshakes, no unauthenticated DNS exfiltration. |
| **Compromised / revoked peer** | Possesses a previously authorized X25519 static keypair and previously captured control frames. | Immediate live session teardown + zeroization; durable monotonic revocation in StreamDB v3 surviving process restarts; impossible to resurrect via stale or higher-epoch peer-map snapshots. |
| **Host filesystem / crash adversary** | Power loss mid-write, truncated tails, torn header slots, flipped disk bytes, symlink race, overly permissive file/dir modes. | Crash-safe recovery via dual alternating StreamDB v3 header slots verified by `lector_streamdb.exsc`; CRC-32/ISO-HDLC integrity on headers, trie, index, and documents; strict `0700`/`0600` + `O_NOFOLLOW` keystore enforcement; AEAD-encrypted keys at rest with mandatory `OPENSSL_cleanse`. |
| **Malformed config / control injector** | Crafted JSON peer maps (duplicate keys, trailing junk, invalid UTF-8, deep nesting, DNS hostnames) or crafted control frames. | Strict canonical JSON parser rejecting duplicates/unknown keys/DNS/invalid UTF-8; exact-length canonical binary control codec with per-peer monotonic `(restart_gen, seq)` and epoch-floor checks. |

---

## 2. Findings Discovered & Fixed in This PR

### H1 (Medium-High): `HS_INIT` Replay Session-Eviction DoS — **FIXED**
- **Location**: `examples/mesh/exsc_mesh_session.c` (`handle_hs_init`)
- **Root Cause**: In `Noise_KK`, message 1 (`-> e, es, ss`) carries an empty payload and authenticates solely against static keys and the initiator's ephemeral key `e`. Previously, `handle_hs_init` authenticated any previously captured `HS_INIT` packet as fresh, installing a new session and demoting the legitimate active session into `prev_sess`. Two replays of an old `HS_INIT` evicted and destroyed the legitimate active session entirely.
- **Fix**: Added a per-peer 8-entry constant-time (`CRYPTO_memcmp`) ring buffer of recently accepted `HS_INIT` ephemeral public keys (`seen_hs_init_e`, sized by `EXSC_MESH_HS_REPLAY_CACHE` x 32 bytes) in `exsc_mesh_peer_t`. Replayed `HS_INIT` packets are rejected with `EXSC_MESH_ERR_REPLAY` before touching session state.
- **Regression Test**: `proba_control.c:test_session_audit_hardening` (replays captured `HS_INIT` twice and verifies both return `EXSC_MESH_ERR_REPLAY` while Alice↔Bob traffic continues uninterrupted).

### H2 (Medium): Non-Transactional `handle_hs_resp` State Wedge on Pinned Endpoints — **FIXED**
- **Location**: `examples/mesh/exsc_mesh_session.c` (`handle_hs_resp`)
- **Root Cause**: `handle_hs_resp` passed `&peer->hs` directly to `exsc_noise_kk_read_message` before calling `maybe_roam_endpoint`. If a peer's endpoint was pinned and an attacker forwarded a genuine `HS_RESP` from a spoofed source IP/port, `peer->hs` advanced to `EXSC_NOISE_HS_READY_SPLIT` before `maybe_roam_endpoint` returned `EXSC_MESH_ERR_ENDPOINT_PINNED`, leaving `peer->hs` wedged until retry timeout.
- **Fix**: `handle_hs_resp` now runs `exsc_noise_kk_read_message` on a local transactional copy `tmp_hs`, checks `maybe_roam_endpoint` before committing, and wipes `tmp_hs` with `exsc_noise_hs_destroy` (`OPENSSL_cleanse`) on every exit path.
- **Regression Test**: `proba_control.c:test_session_audit_hardening` (delivers valid `HS_RESP` from a spoofed port, verifies `EXSC_MESH_ERR_ENDPOINT_PINNED`, then delivers from the pinned port and verifies handshake completion).

### H3 (Low-Medium): Pinned-Endpoint Check Ordering in `handle_transport` — **FIXED**
- **Location**: `examples/mesh/exsc_mesh_session.c` (`handle_transport`)
- **Root Cause**: For peers with `allowed_endpoint_pinned == 1`, `exsc_noise_packet_open` executed before `maybe_roam_endpoint`. An attacker forwarding a legitimate captured transport packet from a spoofed source IP could advance the receiver's replay window before the pinned-endpoint check rejected the packet, causing the subsequent legitimate packet from the pinned IP to be dropped as a replay.
- **Fix**: Enforced the pinned-endpoint check before calling `exsc_noise_packet_open` (while keeping unpinned endpoint roaming strictly **after** AEAD authentication).
- **Regression Test**: `proba_control.c:test_session_audit_hardening` (forwards valid transport packet from spoofed port, verifies `EXSC_MESH_ERR_ENDPOINT_PINNED`, then delivers from pinned port and verifies clean decryption).

---

## 3. Attack Surfaces Audited & Verified Clean

1. **`exsc_crypto_openssl.c`**:
   - Length cap `EXSC_CRYPTO_MAX_LEN = 1 GiB < INT_MAX` prevents `uint64_t -> int` truncation in OpenSSL EVP calls.
   - All EVP contexts freed and all output buffers wiped with `OPENSSL_cleanse` on every error path.
   - Low-order X25519 shared secrets rejected.
2. **`exsc_noise_kk.c`**:
   - Exact `Noise_KK_25519_ChaChaPoly_BLAKE2s` transcript and key schedule verified against live Python `noiseprotocol`.
   - Transactional snapshot in `exsc_noise_kk_read_message` prevents state corruption on tampered handshake frames.
   - 128-bit sliding replay window and candidate rekey key commit **only** after Poly1305 AEAD verification succeeds.
   - Deterministic test hooks strictly gated behind `#ifdef EXSC_NOISE_TEST_HOOKS` (verified absent in production build).
3. **`exsc_mesh_net.c` & `exsc_mesh_worker.c`**:
   - Default `EXSC_ADDR_POLICY_NUMERIC_ONLY` uses `inet_pton` only (zero DNS lookups, rejects hostnames, embedded NUL, port 0, unspecified/multicast unless explicitly flagged).
   - Worker thread uses non-nested locks (`mgr_lock`, `tx_q.lock`, `rx_q.lock`), never holds locks across `sendto`/`recvfrom`/`epoll_wait`, and cleanses all heap/stack packet buffers on exit. Verified race-free under ThreadSanitizer.
4. **`exsc_mesh_keystore.c`**:
   - Enforces `0700` directory and `0600` regular file; rejects symlinks via `O_NOFOLLOW` + `lstat`/`fstat`.
   - Atomic create/rotate via `O_CREAT|O_EXCL|O_NOFOLLOW`, `fsync`, `rename`, and directory `fsync`.
   - ChaCha20-Poly1305 AEAD keyed via HKDF-BLAKE2s256 from explicit caller-provided KEK with 76-byte authenticated header AAD + post-decrypt X25519 pubkey consistency check.
5. **`exsc_mesh_store.c` + `examples/streamdb/lector_streamdb.exsc`**:
   - Every read executes the pure Exsecutor StreamDB v3 reader (`exs_caput_elige`, `exs_indicem_numera`, `exs_indicem_proba`, `exs_arbor_percurre`, `exs_documentum_quaere`, `exs_documentum_proba`).
   - Dual alternating header slots + automatic atomic snapshot compaction proven against torn header slots, truncated tails, flipped payload bytes, and double-header corruption.
6. **`exsc_mesh_control.c`**:
   - Strict canonical JSON parser rejects duplicate keys, unknown keys, unknown versions, trailing junk, overlong/surrogate/NUL UTF-8, escapes, floats/negatives, oversized inputs, and DNS hostnames.
   - Authenticated control frames enforce exact length, per-peer monotonic `(restart_gen, seq)`, monotonic peer-map epoch, and irreversible monotonic revocation.

---

## 4. Residual Limitations & Operational Notes

- **KEK Provisioning**: The keystore intentionally accepts an explicit 32-byte KEK capability from the caller and reads zero ambient environment variables. Production deployments should source the KEK from a hardware token, kernel keyring, or sealed secret store.
- **StreamDB v3 64 KiB Container Bound**: `examples/streamdb/lector_streamdb.exsc` fixes `capacitas = 65536` bytes (sufficient for 64 active peers + 64 revocation tombstones with automatic atomic compaction). Scaling beyond 64 peers requires raising `capacitas` in `lector_streamdb.exsc` or sharding by peer group.
- **Post-Quantum Key Exchange**: `Noise_KK_25519_ChaChaPoly_BLAKE2s` provides classical ~128-bit security; harvest-now-decrypt-later adversaries would require a hybrid PQ KEM extension (e.g., ML-KEM-768 + X25519).
- **Volumetric UDP DoS**: While invalid packets are rejected without mutating session state, volumetric packet floods should still be rate-limited at the host firewall / XDP layer.
- **`mlock()` Best-Effort**: `exsc_mesh_keystore` attempts `mlock()` on in-memory key structs and falls back cleanly when `RLIMIT_MEMLOCK` is low; production hosts should grant sufficient `MEMLOCK` quota or disable swap.

---

## 5. Reproduction Commands

```bash
# Build compiler & verify closed 9-syscall allowlist
make build/exsc
tools/syscall-audit.sh build/exsc

# Run full Phase 1, Phase 2, and Phase 3 suites (ASan+UBSan -O0/-O2 and TSan -O2)
examples/cryptographia/proba_c.sh
examples/noise_kk/proba_c.sh
examples/mesh/proba_c.sh

# Verify SPDX/REUSE licensing compliance
reuse lint
```
