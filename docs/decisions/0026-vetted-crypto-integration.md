# ADR 0026: Vetted standard cryptography integration via audited C11 shim

- **Status:** Accepted
- **Date:** 2026-12-26
- **Spec:** §4.1, §5.3, §9.3, §9.5, §18.1

## Context

Exsecutor applications (including DeMoD's orchestrator and MonarchyOS tooling)
require standard cryptographic primitives: SHA-256 hashing, authenticated
encryption (AES-256-GCM and ChaCha20-Poly1305-IETF), Ed25519 digital
signatures, X25519 key exchange, constant-time comparison, secure memory
zeroing, and CSPRNG entropy.

Implementing cryptography in-tree or inside `exsc`'s runtime prelude would
violate two core principles:

1. **Never hand-roll cryptography:** side-channel resistance, assembly
   acceleration, and ongoing CVE maintenance belong in a vetted standard
   library (OpenSSL 3 `libcrypto` or `libsodium`).
2. **Compiler purity (§9.3, §18.1):** `exsc`'s build closure is `{fasmg}` and
   its syscall allowlist is closed at 9 syscalls; cryptographic libraries must
   never enter `exsc`'s build or runtime closure.

## Decision

1. **Vetted library behind `externus("C")`:** Exsecutor integrates standard
   cryptography through an explicit capability-bearing Exsecutor facade
   (`examples/cryptographia/cryptographia.exsc`) and a thin, audited C11 shim
   (`examples/cryptographia/exsc_crypto_openssl.c`) linking OpenSSL 3
   `libcrypto` via the EVP API.
2. **Strictly boring, mainstream NIST/IETF standards:** SHA-256 (FIPS 180-4),
   AES-256-GCM (NIST SP 800-38D), ChaCha20-Poly1305-IETF (RFC 8439), Ed25519
   (RFC 8032), X25519 (RFC 7748), `CRYPTO_memcmp`, `OPENSSL_cleanse`, and
   `RAND_bytes`. No custom or experimental constructions.
3. **Explicit capability & fail-closed shim invariants:** Every operation takes
   an initialized `tentor` capability handle stamped by `exsc_crypto_init`
   (`OPENSSL_INIT_NO_LOAD_CONFIG` + `RAND_status() == 1`); AEAD open failures
   wipe plaintext output with `OPENSSL_cleanse`; X25519 rejects low-order /
   all-zero shared secrets in constant time; lengths are bounded to `<= 1 GiB`.
4. **Nix C-program linkage:** `lib.buildExsecutorCProgram` accepts optional
   `buildInputs`, `ldflags`, and list-valued `host` sources so native and
   cross-compiled (`pkgsCross.riscv64`) Exsecutor C11 programs can link
   `pkgs.openssl` cleanly without affecting `exsc`'s build closure.

## Consequences

- `build/exsc` is unchanged and keeps its exact 9-syscall allowlist.
- `examples/cryptographia/proba_c.sh` verifies deterministic `--emitte c` /
  `--emitte h` output, NIST/RFC test vectors, and adversarial tamper/misuse
  cases under ASan + UBSan.
- Swapping OpenSSL for `libsodium` requires only a drop-in C shim implementing
  the same `exsc_crypto_*` ABI; Exsecutor source code does not change.
