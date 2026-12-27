/* examples/cryptographia/exsc_crypto_openssl.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * C11 ABI declarations for Exsecutor's audited OpenSSL 3 libcrypto shim.
 */
#ifndef EXSC_CRYPTO_OPENSSL_H
#define EXSC_CRYPTO_OPENSSL_H

#include <stdint.h>

#define EXSC_CRYPTO_OK            UINT64_C(0)
#define EXSC_CRYPTO_ERR_CAP       UINT64_C(1)
#define EXSC_CRYPTO_ERR_ARG       UINT64_C(2)
#define EXSC_CRYPTO_ERR_LIB       UINT64_C(3)
#define EXSC_CRYPTO_ERR_AUTH      UINT64_C(4)
#define EXSC_CRYPTO_ERR_LOW_ORDER UINT64_C(5)

#define EXSC_CRYPTO_CAP_SIZE 16

uint64_t exsc_crypto_init(unsigned char *cap_out, uint64_t fons);
uint64_t exsc_crypto_revoke(unsigned char *cap_io);
uint64_t exsc_crypto_random_bytes(unsigned char *cap, unsigned char *out, uint64_t len);

uint64_t exsc_crypto_sha256(
    unsigned char *cap, unsigned char *msg, uint64_t msg_len, unsigned char *digest_out);

uint64_t exsc_crypto_blake2s256(
    unsigned char *cap, unsigned char *msg, uint64_t msg_len, unsigned char *digest_out);

uint64_t exsc_crypto_hmac_blake2s256(
    unsigned char *cap,
    unsigned char *key, uint64_t key_len,
    unsigned char *msg, uint64_t msg_len,
    unsigned char *mac_out);

uint64_t exsc_crypto_hkdf_blake2s256(
    unsigned char *cap,
    unsigned char *chaining_key, uint64_t ck_len,
    unsigned char *ikm, uint64_t ikm_len,
    unsigned char *out1, unsigned char *out2, unsigned char *out3,
    uint64_t num_outputs);

uint64_t exsc_crypto_hkdf_blake2s256_derive(
    unsigned char *cap,
    unsigned char *salt, uint64_t salt_len,
    unsigned char *ikm, uint64_t ikm_len,
    unsigned char *info, uint64_t info_len,
    unsigned char *out, uint64_t out_len);

uint64_t exsc_crypto_aes256_gcm_seal(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *ct_out, unsigned char *tag_out);

uint64_t exsc_crypto_aes256_gcm_open(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *ct, uint64_t ct_len,
    unsigned char *tag, unsigned char *pt_out);

uint64_t exsc_crypto_chacha20_poly1305_seal(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *ct_out, unsigned char *tag_out);

uint64_t exsc_crypto_chacha20_poly1305_open(
    unsigned char *cap, unsigned char *key, unsigned char *nonce,
    unsigned char *aad, uint64_t aad_len,
    unsigned char *ct, uint64_t ct_len,
    unsigned char *tag, unsigned char *pt_out);

uint64_t exsc_crypto_ed25519_pubkey(
    unsigned char *cap, unsigned char *seed32, unsigned char *pk_out);

uint64_t exsc_crypto_ed25519_sign(
    unsigned char *cap, unsigned char *seed32,
    unsigned char *msg, uint64_t msg_len, unsigned char *sig_out);

uint64_t exsc_crypto_ed25519_verify(
    unsigned char *cap, unsigned char *pk32,
    unsigned char *msg, uint64_t msg_len, unsigned char *sig64);

uint64_t exsc_crypto_x25519_pubkey(
    unsigned char *cap, unsigned char *sk32, unsigned char *pk_out);

uint64_t exsc_crypto_x25519(
    unsigned char *cap, unsigned char *sk32, unsigned char *peer_pk32, unsigned char *shared_out);

uint64_t exsc_crypto_const_eq(
    unsigned char *cap, unsigned char *a, unsigned char *b, uint64_t len);

uint64_t exsc_crypto_zeroize(
    unsigned char *cap, unsigned char *buf, uint64_t len);

#endif /* EXSC_CRYPTO_OPENSSL_H */
