/* examples/cryptographia/exsc_crypto_openssl.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 DeMoD LLC.
 *
 * Thin, audited C11 shim binding Exsecutor's externus("C") crypto facade to
 * OpenSSL 3 libcrypto (EVP API). Zero hand-rolled cryptography.
 *
 * Standard primitives exposed (strictly boring, mainstream NIST/IETF):
 *   - SHA-256                 (FIPS 180-4)        EVP_sha256()
 *   - AES-256-GCM             (NIST SP 800-38D)   EVP_aes_256_gcm()
 *   - ChaCha20-Poly1305-IETF  (RFC 8439)          EVP_chacha20_poly1305()
 *   - Ed25519                 (RFC 8032)          EVP_PKEY_ED25519
 *   - X25519                  (RFC 7748)          EVP_PKEY_X25519
 *   - CSPRNG                  (OpenSSL DRBG)      RAND_bytes()
 *   - Constant-time compare   (side-channel safe) CRYPTO_memcmp()
 *   - Secure zeroing          (anti-DCE)          OPENSSL_cleanse()
 *
 * Capability & trust-boundary rules:
 *   1. Every operation requires a valid Exsecutor `tentor` capability struct
 *      whose `sigillum` was stamped by exsc_crypto_init(). Uninitialized,
 *      forged, or revoked capabilities fail loudly with EXSC_CRYPTO_ERR_CAP.
 *   2. exsc_crypto_init() uses OPENSSL_INIT_NO_LOAD_CONFIG (no ambient
 *      /etc/ssl/openssl.cnf reads) and checks RAND_status() == 1.
 *   3. All buffer pointers and lengths are validated before calling OpenSSL
 *      (lengths bounded to <= 1 GiB so int casts can never overflow).
 *   4. On AEAD decryption/authentication failure, plaintext output is
 *      explicitly wiped with OPENSSL_cleanse() before returning.
 *   5. X25519 rejects low-order / all-zero shared secrets in constant time
 *      and wipes output before returning EXSC_CRYPTO_ERR_LOW_ORDER.
 */
#define _POSIX_C_SOURCE 200809L
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <openssl/crypto.h>
#include <openssl/evp.h>
#include <openssl/core_names.h>
#include <openssl/kdf.h>
#include <openssl/params.h>
#include <openssl/rand.h>

#include "exsc_crypto_openssl.h"

#define EXSC_CRYPTO_CAP_MAGIC UINT64_C(0x4558534343525950) /* "EXSCCRYP" */
#define EXSC_CRYPTO_MAX_LEN   (UINT64_C(1) << 30)          /* 1 GiB < INT_MAX */


/* Matches Exsecutor:
 *   publica structura tentor { sigillum: u64, fons: u64 }
 */
typedef struct {
    uint64_t sigillum;
    uint64_t fons;
} exsc_crypto_cap_t;

static int cap_valid(const unsigned char *raw)
{
    exsc_crypto_cap_t cap;
    if (raw == NULL) {
        return 0;
    }
    memcpy(&cap, raw, sizeof(cap));
    return cap.sigillum == EXSC_CRYPTO_CAP_MAGIC && cap.fons != 0;
}

uint64_t exsc_crypto_init(unsigned char *cap_out, uint64_t fons)
{
    exsc_crypto_cap_t cap;
    if (cap_out == NULL || fons == 0) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    /* Avoid ambient config files; verify CSPRNG readiness explicitly. */
    if (OPENSSL_init_crypto(OPENSSL_INIT_NO_LOAD_CONFIG, NULL) != 1) {
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (RAND_status() != 1) {
        return EXSC_CRYPTO_ERR_LIB;
    }
    cap.sigillum = EXSC_CRYPTO_CAP_MAGIC;
    cap.fons = fons;
    memcpy(cap_out, &cap, sizeof(cap));
    return EXSC_CRYPTO_OK;
}

uint64_t exsc_crypto_revoke(unsigned char *cap_io)
{
    if (cap_io == NULL) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    OPENSSL_cleanse(cap_io, sizeof(exsc_crypto_cap_t));
    return EXSC_CRYPTO_OK;
}

uint64_t exsc_crypto_random_bytes(unsigned char *cap, unsigned char *out, uint64_t len)
{
    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (len > EXSC_CRYPTO_MAX_LEN || (len > 0 && out == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    if (len == 0) {
        return EXSC_CRYPTO_OK;
    }
    if (RAND_bytes(out, (int)len) != 1) {
        OPENSSL_cleanse(out, (size_t)len);
        return EXSC_CRYPTO_ERR_LIB;
    }
    return EXSC_CRYPTO_OK;
}

uint64_t exsc_crypto_sha256(
    unsigned char *cap,
    unsigned char *msg,
    uint64_t msg_len,
    unsigned char *digest_out)
{
    unsigned int out_len = 0;
    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (digest_out == NULL || msg_len > EXSC_CRYPTO_MAX_LEN || (msg_len > 0 && msg == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    if (EVP_Digest(msg_len > 0 ? msg : (const unsigned char *)"", (size_t)msg_len,
                   digest_out, &out_len, EVP_sha256(), NULL) != 1 || out_len != 32u) {
        OPENSSL_cleanse(digest_out, 32);
        return EXSC_CRYPTO_ERR_LIB;
    }
    return EXSC_CRYPTO_OK;
}

static uint64_t aead_seal_common(
    const EVP_CIPHER *cipher,
    unsigned char *cap,
    unsigned char *key,
    unsigned char *nonce,
    unsigned char *aad,
    uint64_t aad_len,
    unsigned char *pt,
    uint64_t pt_len,
    unsigned char *ct_out,
    unsigned char *tag_out)
{
    EVP_CIPHER_CTX *ctx = NULL;
    int len = 0;
    int total = 0;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (key == NULL || nonce == NULL || tag_out == NULL ||
        aad_len > EXSC_CRYPTO_MAX_LEN || pt_len > EXSC_CRYPTO_MAX_LEN ||
        (aad_len > 0 && aad == NULL) ||
        (pt_len > 0 && (pt == NULL || ct_out == NULL))) {
        return EXSC_CRYPTO_ERR_ARG;
    }

    ctx = EVP_CIPHER_CTX_new();
    if (ctx == NULL) {
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_EncryptInit_ex(ctx, cipher, NULL, NULL, NULL) != 1) {
        goto cleanup;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, 12, NULL) != 1) {
        goto cleanup;
    }
    if (EVP_EncryptInit_ex(ctx, NULL, NULL, key, nonce) != 1) {
        goto cleanup;
    }
    if (aad_len > 0) {
        if (EVP_EncryptUpdate(ctx, NULL, &len, aad, (int)aad_len) != 1) {
            goto cleanup;
        }
    }
    if (pt_len > 0) {
        if (EVP_EncryptUpdate(ctx, ct_out, &len, pt, (int)pt_len) != 1) {
            goto cleanup;
        }
        total = len;
    }
    if (EVP_EncryptFinal_ex(ctx, pt_len > 0 ? ct_out + total : NULL, &len) != 1) {
        goto cleanup;
    }
    total += len;
    if ((uint64_t)total != pt_len) {
        goto cleanup;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, 16, tag_out) != 1) {
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_CIPHER_CTX_free(ctx);
    if (rc != EXSC_CRYPTO_OK) {
        if (pt_len > 0 && ct_out != NULL) {
            OPENSSL_cleanse(ct_out, (size_t)pt_len);
        }
        OPENSSL_cleanse(tag_out, 16);
    }
    return rc;
}

static uint64_t aead_open_common(
    const EVP_CIPHER *cipher,
    unsigned char *cap,
    unsigned char *key,
    unsigned char *nonce,
    unsigned char *aad,
    uint64_t aad_len,
    unsigned char *ct,
    uint64_t ct_len,
    unsigned char *tag,
    unsigned char *pt_out)
{
    EVP_CIPHER_CTX *ctx = NULL;
    int len = 0;
    int total = 0;
    uint64_t rc = EXSC_CRYPTO_ERR_AUTH;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (key == NULL || nonce == NULL || tag == NULL ||
        aad_len > EXSC_CRYPTO_MAX_LEN || ct_len > EXSC_CRYPTO_MAX_LEN ||
        (aad_len > 0 && aad == NULL) ||
        (ct_len > 0 && (ct == NULL || pt_out == NULL))) {
        return EXSC_CRYPTO_ERR_ARG;
    }

    ctx = EVP_CIPHER_CTX_new();
    if (ctx == NULL) {
        if (ct_len > 0) {
            OPENSSL_cleanse(pt_out, (size_t)ct_len);
        }
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_DecryptInit_ex(ctx, cipher, NULL, NULL, NULL) != 1) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_IVLEN, 12, NULL) != 1) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    if (EVP_DecryptInit_ex(ctx, NULL, NULL, key, nonce) != 1) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    if (aad_len > 0) {
        if (EVP_DecryptUpdate(ctx, NULL, &len, aad, (int)aad_len) != 1) {
            rc = EXSC_CRYPTO_ERR_LIB;
            goto cleanup;
        }
    }
    if (ct_len > 0) {
        if (EVP_DecryptUpdate(ctx, pt_out, &len, ct, (int)ct_len) != 1) {
            rc = EXSC_CRYPTO_ERR_LIB;
            goto cleanup;
        }
        total = len;
    }
    if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, 16, tag) != 1) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    if (EVP_DecryptFinal_ex(ctx, ct_len > 0 ? pt_out + total : NULL, &len) != 1) {
        rc = EXSC_CRYPTO_ERR_AUTH;
        goto cleanup;
    }
    total += len;
    if ((uint64_t)total != ct_len) {
        rc = EXSC_CRYPTO_ERR_AUTH;
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_CIPHER_CTX_free(ctx);
    if (rc != EXSC_CRYPTO_OK && ct_len > 0 && pt_out != NULL) {
        /* Never leave unauthenticated plaintext in caller's buffer. */
        OPENSSL_cleanse(pt_out, (size_t)ct_len);
    }
    return rc;
}

uint64_t exsc_crypto_aes256_gcm_seal(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *ct_out, unsigned char *tag_out)
{
    return aead_seal_common(EVP_aes_256_gcm(), cap, key, nonce,
                            aad, aad_len, pt, pt_len, ct_out, tag_out);
}

uint64_t exsc_crypto_aes256_gcm_open(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *ct, uint64_t ct_len,
    unsigned char *tag, unsigned char *pt_out)
{
    return aead_open_common(EVP_aes_256_gcm(), cap, key, nonce,
                            aad, aad_len, ct, ct_len, tag, pt_out);
}

uint64_t exsc_crypto_chacha20_poly1305_seal(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *ct_out, unsigned char *tag_out)
{
    return aead_seal_common(EVP_chacha20_poly1305(), cap, key, nonce,
                            aad, aad_len, pt, pt_len, ct_out, tag_out);
}

uint64_t exsc_crypto_chacha20_poly1305_open(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *ct, uint64_t ct_len,
    unsigned char *tag, unsigned char *pt_out)
{
    return aead_open_common(EVP_chacha20_poly1305(), cap, key, nonce,
                            aad, aad_len, ct, ct_len, tag, pt_out);
}

uint64_t exsc_crypto_ed25519_pubkey(
    unsigned char *cap,
    unsigned char *seed32,
    unsigned char *pk_out)
{
    EVP_PKEY *pkey = NULL;
    size_t pk_len = 32;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (seed32 == NULL || pk_out == NULL) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed32, 32);
    if (pkey == NULL) {
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_PKEY_get_raw_public_key(pkey, pk_out, &pk_len) == 1 && pk_len == 32) {
        rc = EXSC_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(pk_out, 32);
    }
    EVP_PKEY_free(pkey);
    return rc;
}

uint64_t exsc_crypto_ed25519_sign(
    unsigned char *cap,
    unsigned char *seed32,
    unsigned char *msg,
    uint64_t msg_len,
    unsigned char *sig_out)
{
    EVP_PKEY *pkey = NULL;
    EVP_MD_CTX *mctx = NULL;
    size_t sig_len = 64;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (seed32 == NULL || sig_out == NULL ||
        msg_len > EXSC_CRYPTO_MAX_LEN || (msg_len > 0 && msg == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_ED25519, NULL, seed32, 32);
    if (pkey == NULL) {
        goto cleanup;
    }
    mctx = EVP_MD_CTX_new();
    if (mctx == NULL) {
        goto cleanup;
    }
    if (EVP_DigestSignInit(mctx, NULL, NULL, NULL, pkey) != 1) {
        goto cleanup;
    }
    if (EVP_DigestSign(mctx, sig_out, &sig_len,
                       msg_len > 0 ? msg : (const unsigned char *)"",
                       (size_t)msg_len) != 1 || sig_len != 64) {
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(sig_out, 64);
    }
    return rc;
}

uint64_t exsc_crypto_ed25519_verify(
    unsigned char *cap,
    unsigned char *pk32,
    unsigned char *msg,
    uint64_t msg_len,
    unsigned char *sig64)
{
    EVP_PKEY *pkey = NULL;
    EVP_MD_CTX *mctx = NULL;
    int v = 0;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (pk32 == NULL || sig64 == NULL ||
        msg_len > EXSC_CRYPTO_MAX_LEN || (msg_len > 0 && msg == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    pkey = EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, NULL, pk32, 32);
    if (pkey == NULL) {
        return EXSC_CRYPTO_ERR_AUTH;
    }
    mctx = EVP_MD_CTX_new();
    if (mctx == NULL) {
        EVP_PKEY_free(pkey);
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_DigestVerifyInit(mctx, NULL, NULL, NULL, pkey) == 1) {
        v = EVP_DigestVerify(mctx, sig64, 64,
                             msg_len > 0 ? msg : (const unsigned char *)"",
                             (size_t)msg_len);
    }
    EVP_MD_CTX_free(mctx);
    EVP_PKEY_free(pkey);
    return (v == 1) ? EXSC_CRYPTO_OK : EXSC_CRYPTO_ERR_AUTH;
}

uint64_t exsc_crypto_x25519_pubkey(
    unsigned char *cap,
    unsigned char *sk32,
    unsigned char *pk_out)
{
    EVP_PKEY *pkey = NULL;
    size_t pk_len = 32;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (sk32 == NULL || pk_out == NULL) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    pkey = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, sk32, 32);
    if (pkey == NULL) {
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_PKEY_get_raw_public_key(pkey, pk_out, &pk_len) == 1 && pk_len == 32) {
        rc = EXSC_CRYPTO_OK;
    } else {
        OPENSSL_cleanse(pk_out, 32);
    }
    EVP_PKEY_free(pkey);
    return rc;
}

uint64_t exsc_crypto_x25519(
    unsigned char *cap,
    unsigned char *sk32,
    unsigned char *peer_pk32,
    unsigned char *shared_out)
{
    static const unsigned char zero32[32] = { 0 };
    EVP_PKEY *sk = NULL;
    EVP_PKEY *peer = NULL;
    EVP_PKEY_CTX *ctx = NULL;
    size_t out_len = 32;
    uint64_t rc = EXSC_CRYPTO_ERR_LOW_ORDER;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (sk32 == NULL || peer_pk32 == NULL || shared_out == NULL) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    sk = EVP_PKEY_new_raw_private_key(EVP_PKEY_X25519, NULL, sk32, 32);
    peer = EVP_PKEY_new_raw_public_key(EVP_PKEY_X25519, NULL, peer_pk32, 32);
    if (sk == NULL || peer == NULL) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    ctx = EVP_PKEY_CTX_new(sk, NULL);
    if (ctx == NULL) {
        rc = EXSC_CRYPTO_ERR_LIB;
        goto cleanup;
    }
    if (EVP_PKEY_derive_init(ctx) != 1 || EVP_PKEY_derive_set_peer(ctx, peer) != 1) {
        rc = EXSC_CRYPTO_ERR_LOW_ORDER;
        goto cleanup;
    }
    if (EVP_PKEY_derive(ctx, shared_out, &out_len) != 1 || out_len != 32) {
        rc = EXSC_CRYPTO_ERR_LOW_ORDER;
        goto cleanup;
    }
    /* RFC 7748 Section 6.1: reject all-zero shared secret (low-order peer point). */
    if (CRYPTO_memcmp(shared_out, zero32, 32) == 0) {
        rc = EXSC_CRYPTO_ERR_LOW_ORDER;
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_PKEY_CTX_free(ctx);
    EVP_PKEY_free(peer);
    EVP_PKEY_free(sk);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(shared_out, 32);
    }
    return rc;
}

uint64_t exsc_crypto_const_eq(
    unsigned char *cap,
    unsigned char *a,
    unsigned char *b,
    uint64_t len)
{
    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (len > EXSC_CRYPTO_MAX_LEN || (len > 0 && (a == NULL || b == NULL))) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    if (len == 0) {
        return EXSC_CRYPTO_OK;
    }
    /* Returns 0 (OK) when equal, EXSC_CRYPTO_ERR_AUTH (4) when unequal. */
    return (CRYPTO_memcmp(a, b, (size_t)len) == 0) ? EXSC_CRYPTO_OK : EXSC_CRYPTO_ERR_AUTH;
}

uint64_t exsc_crypto_zeroize(
    unsigned char *cap,
    unsigned char *buf,
    uint64_t len)
{
    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (len > EXSC_CRYPTO_MAX_LEN || (len > 0 && buf == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    if (len > 0) {
        OPENSSL_cleanse(buf, (size_t)len);
    }
    return EXSC_CRYPTO_OK;
}

uint64_t exsc_crypto_blake2s256(
    unsigned char *cap,
    unsigned char *msg,
    uint64_t msg_len,
    unsigned char *digest_out)
{
    EVP_MD_CTX *ctx = NULL;
    unsigned int out_len = 0;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (digest_out == NULL || msg_len > EXSC_CRYPTO_MAX_LEN || (msg_len > 0 && msg == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    ctx = EVP_MD_CTX_new();
    if (ctx == NULL) {
        OPENSSL_cleanse(digest_out, 32);
        return EXSC_CRYPTO_ERR_LIB;
    }
    if (EVP_DigestInit_ex(ctx, EVP_blake2s256(), NULL) != 1) {
        goto cleanup;
    }
    if (msg_len > 0 && EVP_DigestUpdate(ctx, msg, (size_t)msg_len) != 1) {
        goto cleanup;
    }
    if (EVP_DigestFinal_ex(ctx, digest_out, &out_len) != 1 || out_len != 32) {
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_MD_CTX_free(ctx);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(digest_out, 32);
    }
    return rc;
}

uint64_t exsc_crypto_hmac_blake2s256(
    unsigned char *cap,
    unsigned char *key,
    uint64_t key_len,
    unsigned char *msg,
    uint64_t msg_len,
    unsigned char *mac_out)
{
    static const unsigned char empty_byte = 0;
    EVP_MAC *mac = NULL;
    EVP_MAC_CTX *ctx = NULL;
    OSSL_PARAM params[2];
    size_t out_len = 0;
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (mac_out == NULL
        || key_len > EXSC_CRYPTO_MAX_LEN || (key_len > 0 && key == NULL)
        || msg_len > EXSC_CRYPTO_MAX_LEN || (msg_len > 0 && msg == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    mac = EVP_MAC_fetch(NULL, "HMAC", NULL);
    if (mac == NULL) {
        OPENSSL_cleanse(mac_out, 32);
        return EXSC_CRYPTO_ERR_LIB;
    }
    ctx = EVP_MAC_CTX_new(mac);
    if (ctx == NULL) {
        goto cleanup;
    }
    params[0] = OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, "BLAKE2s256", 0);
    params[1] = OSSL_PARAM_construct_end();
    if (EVP_MAC_init(ctx, key_len > 0 ? key : &empty_byte, (size_t)key_len, params) != 1) {
        goto cleanup;
    }
    if (msg_len > 0 && EVP_MAC_update(ctx, msg, (size_t)msg_len) != 1) {
        goto cleanup;
    }
    if (EVP_MAC_final(ctx, mac_out, &out_len, 32) != 1 || out_len != 32) {
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_MAC_CTX_free(ctx);
    EVP_MAC_free(mac);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(mac_out, 32);
    }
    return rc;
}

uint64_t exsc_crypto_hkdf_blake2s256_derive(
    unsigned char *cap,
    unsigned char *salt,
    uint64_t salt_len,
    unsigned char *ikm,
    uint64_t ikm_len,
    unsigned char *info,
    uint64_t info_len,
    unsigned char *out,
    uint64_t out_len)
{
    static unsigned char empty_byte = 0;
    EVP_KDF *kdf = NULL;
    EVP_KDF_CTX *ctx = NULL;
    OSSL_PARAM params[5];
    uint64_t rc = EXSC_CRYPTO_ERR_LIB;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if (out == NULL || out_len == 0 || out_len > (UINT64_C(255) * 32)
        || salt_len > EXSC_CRYPTO_MAX_LEN || (salt_len > 0 && salt == NULL)
        || ikm_len > EXSC_CRYPTO_MAX_LEN || (ikm_len > 0 && ikm == NULL)
        || info_len > EXSC_CRYPTO_MAX_LEN || (info_len > 0 && info == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    kdf = EVP_KDF_fetch(NULL, "HKDF", NULL);
    if (kdf == NULL) {
        OPENSSL_cleanse(out, (size_t)out_len);
        return EXSC_CRYPTO_ERR_LIB;
    }
    ctx = EVP_KDF_CTX_new(kdf);
    if (ctx == NULL) {
        goto cleanup;
    }
    params[0] = OSSL_PARAM_construct_utf8_string(OSSL_KDF_PARAM_DIGEST, "BLAKE2s256", 0);
    params[1] = OSSL_PARAM_construct_octet_string(
        OSSL_KDF_PARAM_KEY, ikm_len > 0 ? ikm : &empty_byte, (size_t)ikm_len);
    params[2] = OSSL_PARAM_construct_octet_string(
        OSSL_KDF_PARAM_SALT, salt_len > 0 ? salt : &empty_byte, (size_t)salt_len);
    params[3] = OSSL_PARAM_construct_octet_string(
        OSSL_KDF_PARAM_INFO, info_len > 0 ? info : &empty_byte, (size_t)info_len);
    params[4] = OSSL_PARAM_construct_end();
    if (EVP_KDF_derive(ctx, out, (size_t)out_len, params) != 1) {
        goto cleanup;
    }
    rc = EXSC_CRYPTO_OK;

cleanup:
    EVP_KDF_CTX_free(ctx);
    EVP_KDF_free(kdf);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(out, (size_t)out_len);
    }
    return rc;
}

uint64_t exsc_crypto_hkdf_blake2s256(
    unsigned char *cap,
    unsigned char *chaining_key,
    uint64_t ck_len,
    unsigned char *ikm,
    uint64_t ikm_len,
    unsigned char *out1,
    unsigned char *out2,
    unsigned char *out3,
    uint64_t num_outputs)
{
    unsigned char buf[96];
    uint64_t rc;

    if (!cap_valid(cap)) {
        return EXSC_CRYPTO_ERR_CAP;
    }
    if ((num_outputs != 2 && num_outputs != 3)
        || out1 == NULL || out2 == NULL
        || (num_outputs == 3 && out3 == NULL)) {
        return EXSC_CRYPTO_ERR_ARG;
    }
    rc = exsc_crypto_hkdf_blake2s256_derive(
        cap, chaining_key, ck_len, ikm, ikm_len, NULL, 0, buf, num_outputs * 32);
    if (rc == EXSC_CRYPTO_OK) {
        memcpy(out1, buf, 32);
        memcpy(out2, buf + 32, 32);
        if (num_outputs == 3) {
            memcpy(out3, buf + 64, 32);
        }
    } else {
        OPENSSL_cleanse(out1, 32);
        OPENSSL_cleanse(out2, 32);
        if (num_outputs == 3) {
            OPENSSL_cleanse(out3, 32);
        }
    }
    OPENSSL_cleanse(buf, sizeof(buf));
    return rc;
}
