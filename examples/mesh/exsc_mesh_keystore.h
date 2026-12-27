/* examples/mesh/exsc_mesh_keystore.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Production encrypted-at-rest key storage for Exsecutor's Noise_KK mesh:
 *   - Strict 0700 directory and 0600 regular-file enforcement.
 *   - Symlink rejection via O_NOFOLLOW + lstat/fstat.
 *   - Atomic creation/rotation via O_CREAT|O_EXCL, fsync, rename, dir fsync.
 *   - ChaCha20-Poly1305 AEAD envelope keyed via HKDF-BLAKE2s256 from an
 *     explicit caller-provided 32-byte KEK capability (zero ambient env vars).
 *   - Best-effort mlock() + mandatory OPENSSL_cleanse() on every exit path.
 */
#ifndef EXSC_MESH_KEYSTORE_H
#define EXSC_MESH_KEYSTORE_H

#include <stddef.h>
#include <stdint.h>

#define EXSC_KS_OK              UINT64_C(0)
#define EXSC_KS_ERR_ARG         UINT64_C(1)
#define EXSC_KS_ERR_CAP         UINT64_C(2)
#define EXSC_KS_ERR_PERM        UINT64_C(3)
#define EXSC_KS_ERR_SYMLINK     UINT64_C(4)
#define EXSC_KS_ERR_TYPE        UINT64_C(5)
#define EXSC_KS_ERR_IO          UINT64_C(6)
#define EXSC_KS_ERR_FORMAT      UINT64_C(7)
#define EXSC_KS_ERR_VERSION     UINT64_C(8)
#define EXSC_KS_ERR_AUTH        UINT64_C(9)
#define EXSC_KS_ERR_CRYPTO      UINT64_C(10)

#define EXSC_KEYSTORE_VERSION   UINT32_C(1)
#define EXSC_KEYSTORE_FILE_SIZE 128U
#define EXSC_MESH_KEY_MAGIC     UINT64_C(0x455853434B455931) /* "EXSCKEY1" */

typedef struct {
    uint64_t magic;
    uint64_t generation;
    uint32_t flags;
    uint32_t mlocked;
    uint8_t  priv_key[32];
    uint8_t  pub_key[32];
} exsc_mesh_key_t;

uint64_t exsc_keystore_ensure_dir(const char *dir_path);
uint64_t exsc_keystore_verify_dir(const char *dir_path);

uint64_t exsc_keystore_generate(
    unsigned char *crypto_cap,
    uint64_t generation,
    exsc_mesh_key_t *out);

uint64_t exsc_keystore_save_atomic(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    const exsc_mesh_key_t *key);

uint64_t exsc_keystore_load(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    exsc_mesh_key_t *out);

uint64_t exsc_keystore_rotate(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    exsc_mesh_key_t *key_io);

void exsc_mesh_key_destroy(exsc_mesh_key_t *key);

#endif /* EXSC_MESH_KEYSTORE_H */
