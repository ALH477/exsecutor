<!-- SPDX-FileCopyrightText: 2026 DeMoD LLC -->
<!-- SPDX-License-Identifier: GPL-3.0-or-later -->

# `noise_kk` -- Noise_KK_25519_ChaChaPoly_BLAKE2s State Machine

Complete `Noise_KK_25519_ChaChaPoly_BLAKE2s` implementation for Exsecutor's
capability-gated mesh stack, built strictly on `examples/cryptographia/`
(OpenSSL 3 `libcrypto` EVP API — zero hand-rolled cryptography).

## Architecture & Features

- **Protocol**: `Noise_KK_25519_ChaChaPoly_BLAKE2s` (33-byte name hashed via
  `EVP_blake2s256()` per Noise spec §5.2; pre-messages `-> s`, `<- s`;
  message 1 `-> e, es, ss`; message 2 `<- e, ee, se`; `Split()` via
  `EVP_KDF` HKDF-BLAKE2s256).
- **Session IDs**: 256-bit `session_id` derived from handshake hash `h` via
  domain-separated HKDF-BLAKE2s256, plus a 32-bit authenticated `wire_session_id`.
- **Raw Noise Stream Transport**: Exact Noise §5.1/§4.2 transport & `REKEY(k)`
  for byte-for-byte interoperability with Python `noiseprotocol`.
- **Framed UDP-Safe Transport**:
  - 20-byte authenticated wire header (`magic`, `flags`, `wire_session_id`,
    `epoch`, explicit 64-bit sequence `nonce`) bound as AEAD AAD.
  - 128-packet sliding-window anti-replay bitmap, advanced **only after** AEAD
    authentication succeeds.
  - Epoch key rotation using Noise `REKEY(k)` with **candidate-key
    commit-after-authentication** (forged `epoch + 1` packets fail AEAD and
    never rotate active keys or disturb the replay window).
- **Zeroization**: `OPENSSL_cleanse` on handshake finalization, rekey, and
  teardown paths.
- **Test-Hook Isolation**: Deterministic ephemeral injection
  (`exsc_noise_kk_set_ephemeral_for_test`) is compiled **only** under
  `-DEXSC_NOISE_TEST_HOOKS` and is verified absent from production binaries.

## Running Locally

```sh
# Build + red-team + ASan/UBSan + live Python noiseprotocol interop
NOISE_PYTHON=/tmp/noise-venv/bin/python examples/noise_kk/proba_c.sh gcc
```
