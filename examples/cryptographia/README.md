# examples/cryptographia — Vetted Standard Cryptography Integration

Demonstrates how Exsecutor integrates with a real, vetted, standard cryptography
library (**OpenSSL 3 `libcrypto`**, EVP API) without ever hand-rolling
cryptography and without expanding `exsc`'s closed 9-syscall allowlist.

## Architecture

```
Exsecutor unit (cryptographia.exsc)
  ├── publica structura tentor       (explicit capability handle; no ambient state)
  ├── externus("C", abi: sysv_amd64) (explicit C ABI imports)
  └── publica functio ...            (§3.3–§3.4 morpheme-checked facade + test suite)
        │
        ▼  exsc --emitte c / --emitte h  (cryptographia.h)
Thin audited C11 shim (exsc_crypto_openssl.c)
  ├── Validates capability magic + non-zero entropy source on every call
  ├── Initializes OpenSSL with OPENSSL_INIT_NO_LOAD_CONFIG + RAND_status() == 1
  ├── Bounds-checks pointers and lengths (<= 1 GiB) before int casts
  ├── Wipes plaintext output with OPENSSL_cleanse() on any AEAD auth failure
  └── Rejects X25519 low-order / all-zero shared secrets in constant time
        │
        ▼  -lcrypto (OpenSSL 3 libcrypto)
```

## Standard Primitives Covered

Strictly boring, mainstream NIST/IETF standards only:

| Pillar | Standard | OpenSSL API | Verified Vectors |
|---|---|---|---|
| Hashing | SHA-256 (FIPS 180-4) | `EVP_sha256()` | NIST `"abc"` and `""` |
| Hashing | BLAKE2s-256 (RFC 7693) | `EVP_blake2s256()` | RFC 7693 `""` and `"abc"` |
| MAC / KDF | HMAC-BLAKE2s256 & HKDF-BLAKE2s256 (RFC 2104 / RFC 5869 / Noise §4.3) | `EVP_MAC` (`"HMAC"`), `EVP_KDF` (`"HKDF"`) | Standard HMAC + 2/3-output Noise HKDF vectors |
| AEAD | AES-256-GCM (NIST SP 800-38D) | `EVP_aes_256_gcm()` | NIST Test Case 14 + round-trip + 5 tamper attacks |
| AEAD | ChaCha20-Poly1305-IETF (RFC 8439) | `EVP_chacha20_poly1305()` | RFC 8439 Section 2.8.2 + round-trip + 5 tamper attacks |
| Signatures | Ed25519 (RFC 8032) | `EVP_PKEY_ED25519` | RFC 8032 Section 7.1 TV1 & TV2 + 3 tamper attacks |
| Key Exchange | X25519 (RFC 7748) | `EVP_PKEY_X25519` | RFC 7748 Section 6.1 Alice/Bob + 3 low-order rejections |
| Side-channel & memory | Constant-time compare & zeroing | `CRYPTO_memcmp`, `OPENSSL_cleanse` | 1-bit flip tests + secret buffer wipe check |
| Entropy | CSPRNG | `RAND_bytes` | Capability-gated non-zero distinct draws |

## Running Locally

```sh
# Requires build/exsc and OpenSSL 3 development headers (-lcrypto)
examples/cryptographia/proba_c.sh gcc
```

## Building via Nix (including Cross-Compilation)

`flake.nix` exposes `packages.x86_64-linux.cryptographia-c` built via
`lib.buildExsecutorCProgram` with `buildInputs = [ pkgs.openssl ]` and
`ldflags = [ "-lcrypto" ]`. For RISC-V cross-compilation, pass
`pkgs = nixpkgs.legacyPackages.x86_64-linux.pkgsCross.riscv64` and
`buildInputs = [ pkgs.openssl ]`: `exsc` runs natively on `x86_64-linux`
while the C11 unit and `exsc_crypto_openssl.c` cross-compile and link against
`riscv64` `libcrypto`.

## Swapping Libraries (e.g. libsodium)

The Exsecutor side (`cryptographia.exsc` and generated `cryptographia.h`)
depends only on the 15 `exsc_crypto_*` C ABI symbols. Replacing
`exsc_crypto_openssl.c` with a `libsodium` shim requires zero changes to
Exsecutor source code.
