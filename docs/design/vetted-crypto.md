# Vetted Standard Cryptography Integration

- **Status:** Implemented (`examples/cryptographia/`, ADR 0026)
- **Spec:** §4.1, §5.3, §9.3, §9.5, §18.1

## Thesis

Exsecutor programs **never hand-roll cryptographic primitives**. Constant-time
field arithmetic, side-channel hardened AES/GCM/ChaCha20/Poly1305/Curve25519
implementations, and FIPS/IETF conformance belong in vetted, widely audited
system cryptography libraries such as **OpenSSL 3 `libcrypto`** (or
`libsodium`).

Exsecutor's job is to own:

1. **Capability discipline (§4.1):** no ambient cryptography. Callers must hold
   an explicit `tentor` capability handle initialized at the trust boundary.
2. **Protocol state and fixed bounds:** Exsecutor code handles framing, message
   lengths, error propagation, and state transitions.
3. **Explicit C ABI seam (§5.3):** `externus("C", abi: sysv_amd64)` imports
   named, audited C11 shim functions; `exsc --emitte c` and `exsc --emitte h`
   emit the portable C11 translation unit and its checked header face.

Meanwhile, `exsc` itself stays completely untouched on its closed 9-syscall
allowlist (§9.3, §18.1).

## Trust Boundary (`exsc_crypto_openssl.c`)

The C11 shim is intentionally small (~360 LOC) and enforces five invariants
before delegating to OpenSSL 3 EVP:

1. **Explicit initialization & no ambient config:** `exsc_crypto_init` calls
   `OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL)` (avoiding implicit
   reads of `/etc/ssl/openssl.cnf`) and verifies `RAND_status() == 1` before
   stamping the `tentor` capability handle.
2. **Capability enforcement & revocation:** every `exsc_crypto_*` entry point
   validates `cap->sigillum == EXSC_CRYPTO_CAP_MAGIC && cap->fons != 0` and
   returns `EXSC_CRYPTO_ERR_CAP (1)` otherwise. `exsc_crypto_revoke` wipes the
   capability struct with `OPENSSL_cleanse`.
3. **Integer-overflow and NULL guards:** every pointer is checked before use,
   and every variable length is bounded by `EXSC_CRYPTO_MAX_LEN = 1 GiB`
   (well below `INT_MAX`) before casting to OpenSSL's `int` length parameters.
4. **Fail-closed AEAD decryption:** on any authentication failure in
   `exsc_crypto_aes256_gcm_open` or `exsc_crypto_chacha20_poly1305_open`, the
   shim wipes `pt_out` with `OPENSSL_cleanse` before returning
   `EXSC_CRYPTO_ERR_AUTH (4)`, preventing unauthenticated plaintext release.
5. **RFC 7748 low-order point rejection:** `exsc_crypto_x25519` checks the
   derived shared secret against all-zero bytes via `CRYPTO_memcmp` and wipes
   `shared_out` before returning `EXSC_CRYPTO_ERR_LOW_ORDER (5)`.

## Nix & Cross-Compilation

`flake.nix` extends `lib.buildExsecutorCProgram` with optional
`buildInputs ? [ ]`, `ldflags ? [ ]`, and multi-file `host` support (all
backwards-compatible with existing callers). Downstream consumers targeting
`riscv64-linux` or `aarch64-linux` pass `pkgs = pkgsCross.<arch>` and
`buildInputs = [ pkgs.openssl ]` so `exsc` runs natively on `x86_64-linux`
while the C11 compiler links the target architecture's `libcrypto`.
