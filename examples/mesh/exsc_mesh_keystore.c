/* examples/mesh/exsc_mesh_keystore.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_mesh_keystore.h"
#include "exsc_crypto_openssl.h"

#include <errno.h>
#include <fcntl.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

static const uint8_t KS_MAGIC[4] = { 'E', 'X', 'S', 'K' };
static const char    KS_HKDF_INFO[] = "exsecutor-mesh-keystore-v1";

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static uint32_t get_le32(const uint8_t *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void put_le64(uint8_t *p, uint64_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
    p[4] = (uint8_t)((v >> 32) & 0xFFU);
    p[5] = (uint8_t)((v >> 40) & 0xFFU);
    p[6] = (uint8_t)((v >> 48) & 0xFFU);
    p[7] = (uint8_t)((v >> 56) & 0xFFU);
}

static uint64_t get_le64(const uint8_t *p)
{
    return (uint64_t)p[0]
         | ((uint64_t)p[1] << 8)
         | ((uint64_t)p[2] << 16)
         | ((uint64_t)p[3] << 24)
         | ((uint64_t)p[4] << 32)
         | ((uint64_t)p[5] << 40)
         | ((uint64_t)p[6] << 48)
         | ((uint64_t)p[7] << 56);
}

static int write_all(int fd, const uint8_t *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = write(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static int read_all(int fd, uint8_t *buf, size_t len)
{
    size_t off = 0;
    while (off < len) {
        ssize_t n = read(fd, buf + off, len - off);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        off += (size_t)n;
    }
    return 0;
}

static int fsync_dir(const char *dir_path)
{
    int dfd = open(dir_path, O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    int rc;
    if (dfd < 0) {
        return -1;
    }
    rc = fsync(dfd);
    (void)close(dfd);
    return rc;
}

uint64_t exsc_keystore_verify_dir(const char *dir_path)
{
    struct stat st;
    if (dir_path == NULL || dir_path[0] == '\0') {
        return EXSC_KS_ERR_ARG;
    }
    if (lstat(dir_path, &st) != 0) {
        return EXSC_KS_ERR_IO;
    }
    if (S_ISLNK(st.st_mode)) {
        return EXSC_KS_ERR_SYMLINK;
    }
    if (!S_ISDIR(st.st_mode)) {
        return EXSC_KS_ERR_TYPE;
    }
    if ((st.st_mode & 0077U) != 0) {
        return EXSC_KS_ERR_PERM;
    }
    return EXSC_KS_OK;
}

uint64_t exsc_keystore_ensure_dir(const char *dir_path)
{
    if (dir_path == NULL || dir_path[0] == '\0') {
        return EXSC_KS_ERR_ARG;
    }
    if (mkdir(dir_path, 0700) != 0 && errno != EEXIST) {
        return EXSC_KS_ERR_IO;
    }
    return exsc_keystore_verify_dir(dir_path);
}

uint64_t exsc_keystore_generate(
    unsigned char *crypto_cap,
    uint64_t generation,
    exsc_mesh_key_t *out)
{
    uint64_t rc;
    if (crypto_cap == NULL || out == NULL) {
        return EXSC_KS_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    rc = exsc_crypto_random_bytes(crypto_cap, out->priv_key, 32);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(out, sizeof(*out));
        return (rc == EXSC_CRYPTO_ERR_CAP) ? EXSC_KS_ERR_CAP : EXSC_KS_ERR_CRYPTO;
    }
    rc = exsc_crypto_x25519_pubkey(crypto_cap, out->priv_key, out->pub_key);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(out, sizeof(*out));
        return EXSC_KS_ERR_CRYPTO;
    }
    out->magic = EXSC_MESH_KEY_MAGIC;
    out->generation = generation;
    out->flags = 0;
    out->mlocked = (mlock(out, sizeof(*out)) == 0) ? 1U : 0U;
    return EXSC_KS_OK;
}

void exsc_mesh_key_destroy(exsc_mesh_key_t *key)
{
    uint32_t was_locked;
    if (key == NULL) {
        return;
    }
    was_locked = key->mlocked;
    OPENSSL_cleanse(key, sizeof(*key));
    if (was_locked) {
        (void)munlock(key, sizeof(*key));
    }
}

uint64_t exsc_keystore_save_atomic(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    const exsc_mesh_key_t *key)
{
    uint64_t rc;
    uint8_t env[EXSC_KEYSTORE_FILE_SIZE];
    uint8_t aead_key[32];
    uint8_t pt[36];
    uint8_t kek_copy[32];
    uint8_t info_buf[sizeof(KS_HKDF_INFO) - 1U];
    uint8_t rand_tag[8];
    char tmp_path[512];
    struct stat st;
    int fd = -1;
    int n;

    if (crypto_cap == NULL || dir_path == NULL || file_path == NULL ||
        kek32 == NULL || key == NULL) {
        return EXSC_KS_ERR_ARG;
    }
    if (key->magic != EXSC_MESH_KEY_MAGIC) {
        return EXSC_KS_ERR_ARG;
    }

    rc = exsc_keystore_verify_dir(dir_path);
    if (rc != EXSC_KS_OK) {
        return rc;
    }

    /* If target already exists, refuse symlinks or non-regular files. */
    if (lstat(file_path, &st) == 0) {
        if (S_ISLNK(st.st_mode)) {
            return EXSC_KS_ERR_SYMLINK;
        }
        if (!S_ISREG(st.st_mode)) {
            return EXSC_KS_ERR_TYPE;
        }
        if ((st.st_mode & 0077U) != 0) {
            return EXSC_KS_ERR_PERM;
        }
    }

    memset(env, 0, sizeof(env));
    memset(aead_key, 0, sizeof(aead_key));
    memset(pt, 0, sizeof(pt));
    memcpy(kek_copy, kek32, 32);
    memcpy(info_buf, KS_HKDF_INFO, sizeof(info_buf));

    memcpy(env + 0, KS_MAGIC, 4);
    put_le32(env + 4, EXSC_KEYSTORE_VERSION);
    put_le64(env + 8, key->generation);

    rc = exsc_crypto_random_bytes(crypto_cap, env + 16, 16); /* salt */
    if (rc != EXSC_CRYPTO_OK) {
        rc = (rc == EXSC_CRYPTO_ERR_CAP) ? EXSC_KS_ERR_CAP : EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }
    rc = exsc_crypto_random_bytes(crypto_cap, env + 32, 12); /* nonce */
    if (rc != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }
    memcpy(env + 44, key->pub_key, 32);

    rc = exsc_crypto_hkdf_blake2s256_derive(
        crypto_cap,
        env + 16, 16,
        kek_copy, 32,
        info_buf, (uint64_t)sizeof(info_buf),
        aead_key, 32);
    if (rc != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }

    memcpy(pt, key->priv_key, 32);
    put_le32(pt + 32, key->flags);

    /* AAD = header[0..76): magic || version || generation || salt || nonce || pub_key */
    rc = exsc_crypto_chacha20_poly1305_seal(
        crypto_cap,
        aead_key,
        env + 32,
        env, 76,
        pt, sizeof(pt),
        env + 76,
        env + 112);
    if (rc != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }

    rc = exsc_crypto_random_bytes(crypto_cap, rand_tag, sizeof(rand_tag));
    if (rc != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }

    n = snprintf(tmp_path, sizeof(tmp_path), "%s/.exsk.%02x%02x%02x%02x%02x%02x%02x%02x.tmp",
                 dir_path,
                 rand_tag[0], rand_tag[1], rand_tag[2], rand_tag[3],
                 rand_tag[4], rand_tag[5], rand_tag[6], rand_tag[7]);
    if (n <= 0 || (size_t)n >= sizeof(tmp_path)) {
        rc = EXSC_KS_ERR_ARG;
        goto cleanup;
    }

    fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        rc = EXSC_KS_ERR_IO;
        goto cleanup;
    }
    if (fchmod(fd, 0600) != 0) {
        rc = EXSC_KS_ERR_PERM;
        goto fail_unlink;
    }
    if (write_all(fd, env, sizeof(env)) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto fail_unlink;
    }
    if (fsync(fd) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto fail_unlink;
    }
    if (close(fd) != 0) {
        fd = -1;
        rc = EXSC_KS_ERR_IO;
        goto fail_unlink;
    }
    fd = -1;

    if (rename(tmp_path, file_path) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto fail_unlink;
    }
    if (fsync_dir(dir_path) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto cleanup;
    }

    rc = EXSC_KS_OK;
    goto cleanup;

fail_unlink:
    if (fd >= 0) {
        (void)close(fd);
    }
    (void)unlink(tmp_path);

cleanup:
    OPENSSL_cleanse(env, sizeof(env));
    OPENSSL_cleanse(aead_key, sizeof(aead_key));
    OPENSSL_cleanse(pt, sizeof(pt));
    OPENSSL_cleanse(kek_copy, sizeof(kek_copy));
    OPENSSL_cleanse(rand_tag, sizeof(rand_tag));
    return rc;
}

uint64_t exsc_keystore_load(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    exsc_mesh_key_t *out)
{
    uint64_t rc;
    uint8_t env[EXSC_KEYSTORE_FILE_SIZE];
    uint8_t aead_key[32];
    uint8_t pt[36];
    uint8_t kek_copy[32];
    uint8_t derived_pub[32];
    uint8_t info_buf[sizeof(KS_HKDF_INFO) - 1U];
    struct stat st;
    int fd = -1;
    uint32_t ver;

    if (crypto_cap == NULL || dir_path == NULL || file_path == NULL ||
        kek32 == NULL || out == NULL) {
        return EXSC_KS_ERR_ARG;
    }
    memset(out, 0, sizeof(*out));
    memset(env, 0, sizeof(env));
    memset(aead_key, 0, sizeof(aead_key));
    memset(pt, 0, sizeof(pt));
    memset(derived_pub, 0, sizeof(derived_pub));
    memcpy(kek_copy, kek32, 32);
    memcpy(info_buf, KS_HKDF_INFO, sizeof(info_buf));

    rc = exsc_keystore_verify_dir(dir_path);
    if (rc != EXSC_KS_OK) {
        goto cleanup;
    }

    fd = open(file_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        rc = (errno == ELOOP) ? EXSC_KS_ERR_SYMLINK : EXSC_KS_ERR_IO;
        goto cleanup;
    }
    if (fstat(fd, &st) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto cleanup;
    }
    if (!S_ISREG(st.st_mode)) {
        rc = EXSC_KS_ERR_TYPE;
        goto cleanup;
    }
    if ((st.st_mode & 0077U) != 0) {
        rc = EXSC_KS_ERR_PERM;
        goto cleanup;
    }
    if (st.st_size != (off_t)EXSC_KEYSTORE_FILE_SIZE) {
        rc = EXSC_KS_ERR_FORMAT;
        goto cleanup;
    }
    if (read_all(fd, env, sizeof(env)) != 0) {
        rc = EXSC_KS_ERR_IO;
        goto cleanup;
    }

    if (memcmp(env, KS_MAGIC, 4) != 0) {
        rc = EXSC_KS_ERR_FORMAT;
        goto cleanup;
    }
    ver = get_le32(env + 4);
    if (ver != EXSC_KEYSTORE_VERSION) {
        rc = EXSC_KS_ERR_VERSION;
        goto cleanup;
    }

    rc = exsc_crypto_hkdf_blake2s256_derive(
        crypto_cap,
        env + 16, 16,
        kek_copy, 32,
        info_buf, (uint64_t)sizeof(info_buf),
        aead_key, 32);
    if (rc != EXSC_CRYPTO_OK) {
        rc = (rc == EXSC_CRYPTO_ERR_CAP) ? EXSC_KS_ERR_CAP : EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }

    rc = exsc_crypto_chacha20_poly1305_open(
        crypto_cap,
        aead_key,
        env + 32,
        env, 76,
        env + 76, 36,
        env + 112,
        pt);
    if (rc != EXSC_CRYPTO_OK) {
        rc = (rc == EXSC_CRYPTO_ERR_AUTH) ? EXSC_KS_ERR_AUTH : EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }

    rc = exsc_crypto_x25519_pubkey(crypto_cap, pt, derived_pub);
    if (rc != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_CRYPTO;
        goto cleanup;
    }
    if (exsc_crypto_const_eq(crypto_cap, derived_pub, env + 44, 32) != EXSC_CRYPTO_OK) {
        rc = EXSC_KS_ERR_AUTH;
        goto cleanup;
    }

    out->magic = EXSC_MESH_KEY_MAGIC;
    out->generation = get_le64(env + 8);
    out->flags = get_le32(pt + 32);
    memcpy(out->priv_key, pt, 32);
    memcpy(out->pub_key, derived_pub, 32);
    out->mlocked = (mlock(out, sizeof(*out)) == 0) ? 1U : 0U;
    rc = EXSC_KS_OK;

cleanup:
    if (fd >= 0) {
        (void)close(fd);
    }
    if (rc != EXSC_KS_OK) {
        OPENSSL_cleanse(out, sizeof(*out));
    }
    OPENSSL_cleanse(env, sizeof(env));
    OPENSSL_cleanse(aead_key, sizeof(aead_key));
    OPENSSL_cleanse(pt, sizeof(pt));
    OPENSSL_cleanse(kek_copy, sizeof(kek_copy));
    OPENSSL_cleanse(derived_pub, sizeof(derived_pub));
    return rc;
}

uint64_t exsc_keystore_rotate(
    unsigned char *crypto_cap,
    const char *dir_path,
    const char *file_path,
    const uint8_t kek32[32],
    exsc_mesh_key_t *key_io)
{
    exsc_mesh_key_t next_key;
    uint64_t rc;

    if (crypto_cap == NULL || dir_path == NULL || file_path == NULL ||
        kek32 == NULL || key_io == NULL || key_io->magic != EXSC_MESH_KEY_MAGIC) {
        return EXSC_KS_ERR_ARG;
    }

    rc = exsc_keystore_generate(crypto_cap, key_io->generation + 1U, &next_key);
    if (rc != EXSC_KS_OK) {
        return rc;
    }
    rc = exsc_keystore_save_atomic(crypto_cap, dir_path, file_path, kek32, &next_key);
    if (rc != EXSC_KS_OK) {
        exsc_mesh_key_destroy(&next_key);
        return rc;
    }

    exsc_mesh_key_destroy(key_io);
    *key_io = next_key;
    key_io->mlocked = (mlock(key_io, sizeof(*key_io)) == 0) ? 1U : 0U;
    OPENSSL_cleanse(&next_key, sizeof(next_key));
    return EXSC_KS_OK;
}
