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
