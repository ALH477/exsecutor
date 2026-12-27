/* examples/noise_kk/exsc_noise_kk.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Audited C11 implementation of Noise_KK_25519_ChaChaPoly_BLAKE2s built
 * strictly on Exsecutor's OpenSSL 3 libcrypto shim (exsc_crypto_openssl.c).
 * Zero hand-rolled cryptography.
 */
#define _POSIX_C_SOURCE 200809L
#include "exsc_noise_kk.h"
#include "exsc_crypto_openssl.h"

#include <openssl/crypto.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

_Static_assert(sizeof(exsc_noise_hs_t) <= EXSC_NOISE_HS_BUF_SIZE,
               "exsc_noise_hs_t exceeds EXSC_NOISE_HS_BUF_SIZE");
_Static_assert(sizeof(exsc_noise_session_t) <= EXSC_NOISE_SESS_BUF_SIZE,
               "exsc_noise_session_t exceeds EXSC_NOISE_SESS_BUF_SIZE");

static const char NOISE_PROTOCOL_NAME[] = "Noise_KK_25519_ChaChaPoly_BLAKE2s";
static const char NOISE_SID_INFO[]      = "exsecutor-noise-kk-session-id-v1";

/* ---- Little-endian serialization helpers ---- */

static void put_le16(unsigned char *p, uint16_t v)
{
    p[0] = (unsigned char)(v & 0xffU);
    p[1] = (unsigned char)((v >> 8) & 0xffU);
}

static uint16_t get_le16(const unsigned char *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

static void put_le32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xffU);
    p[1] = (unsigned char)((v >> 8) & 0xffU);
    p[2] = (unsigned char)((v >> 16) & 0xffU);
    p[3] = (unsigned char)((v >> 24) & 0xffU);
}

static uint32_t get_le32(const unsigned char *p)
{
    return (uint32_t)p[0]
         | ((uint32_t)p[1] << 8)
         | ((uint32_t)p[2] << 16)
         | ((uint32_t)p[3] << 24);
}

static void put_le64(unsigned char *p, uint64_t v)
{
    for (unsigned i = 0; i < 8; i++) {
        p[i] = (unsigned char)((v >> (i * 8)) & 0xffU);
    }
}

static uint64_t get_le64(const unsigned char *p)
{
    uint64_t v = 0;
    for (unsigned i = 0; i < 8; i++) {
        v |= ((uint64_t)p[i]) << (i * 8);
    }
    return v;
}

static void make_noise_nonce(unsigned char nonce12[12], uint64_t n)
{
    nonce12[0] = 0;
    nonce12[1] = 0;
    nonce12[2] = 0;
    nonce12[3] = 0;
    put_le64(nonce12 + 4, n);
}

static uint64_t map_crypto_err(uint64_t rc)
{
    switch (rc) {
    case EXSC_CRYPTO_OK:            return EXSC_NOISE_OK;
    case EXSC_CRYPTO_ERR_CAP:       return EXSC_NOISE_ERR_CAP;
    case EXSC_CRYPTO_ERR_ARG:       return EXSC_NOISE_ERR_ARG;
    case EXSC_CRYPTO_ERR_AUTH:      return EXSC_NOISE_ERR_AUTH;
    case EXSC_CRYPTO_ERR_LOW_ORDER: return EXSC_NOISE_ERR_LOW_ORDER;
    default:                        return EXSC_NOISE_ERR_CRYPTO;
    }
}

/* ---- SymmetricState helpers (Noise spec §5.2) ---- */

/* MixHash(data): h = BLAKE2s256(h || data) */
static uint64_t mix_hash(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *data,
    uint64_t data_len)
{
    unsigned char stack_buf[256];
    unsigned char *buf = stack_buf;
    unsigned char heap_fallback[32 + EXSC_NOISE_MAX_MSG_LEN];
    uint64_t rc;

    if (data_len > EXSC_NOISE_MAX_MSG_LEN) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    if (32 + data_len > sizeof(stack_buf)) {
        buf = heap_fallback;
    }
    memcpy(buf, hs->h, 32);
    if (data_len > 0) {
        memcpy(buf + 32, data, (size_t)data_len);
    }
    rc = exsc_crypto_blake2s256(cap, buf, 32 + data_len, hs->h);
    OPENSSL_cleanse(buf, (size_t)(32 + data_len));
    return map_crypto_err(rc);
}

/* MixKey(ikm): (ck, temp_k) = HKDF(ck, ikm, 2); k = temp_k; n = 0; has_k = 1 */
static uint64_t mix_key(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *ikm,
    uint64_t ikm_len)
{
    unsigned char new_ck[32];
    unsigned char new_k[32];
    uint64_t rc;

    rc = exsc_crypto_hkdf_blake2s256(
        cap, hs->ck, 32, (unsigned char *)ikm, ikm_len, new_ck, new_k, NULL, 2);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(new_ck, sizeof(new_ck));
        OPENSSL_cleanse(new_k, sizeof(new_k));
        return map_crypto_err(rc);
    }
    memcpy(hs->ck, new_ck, 32);
    memcpy(hs->k, new_k, 32);
    hs->n = 0;
    hs->has_k = 1;
    OPENSSL_cleanse(new_ck, sizeof(new_ck));
    OPENSSL_cleanse(new_k, sizeof(new_k));
    return EXSC_NOISE_OK;
}

/* Noise spec §4.2: REKEY(k) = ENCRYPT(k, maxnonce, zerolen, zeros_32)[:32] */
static uint64_t noise_rekey_key(
    unsigned char *cap,
    const unsigned char key_in[32],
    unsigned char key_out[32])
{
    unsigned char nonce[12];
    unsigned char zeros[32];
    unsigned char tag[16];
    uint64_t rc;

    memset(zeros, 0, sizeof(zeros));
    make_noise_nonce(nonce, UINT64_MAX);
    rc = exsc_crypto_chacha20_poly1305_seal(
        cap, (unsigned char *)key_in, nonce, NULL, 0, zeros, 32, key_out, tag);
    OPENSSL_cleanse(tag, sizeof(tag));
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(key_out, 32);
    }
    return map_crypto_err(rc);
}

/* EncryptAndHash(plaintext) during handshake */
static uint64_t encrypt_and_hash(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *pt,
    uint64_t pt_len,
    unsigned char *out,
    uint64_t *out_len)
{
    unsigned char nonce[12];
    uint64_t rc;

    if (!hs->has_k) {
        if (pt_len > 0) {
            memcpy(out, pt, (size_t)pt_len);
        }
        *out_len = pt_len;
        return mix_hash(cap, hs, out, pt_len);
    }
    if (hs->n == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }
    make_noise_nonce(nonce, hs->n);
    rc = exsc_crypto_chacha20_poly1305_seal(
        cap, hs->k, nonce, hs->h, 32,
        (unsigned char *)pt, pt_len, out, out + pt_len);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(out, (size_t)(pt_len + EXSC_NOISE_TAG_LEN));
        return map_crypto_err(rc);
    }
    hs->n += 1;
    *out_len = pt_len + EXSC_NOISE_TAG_LEN;
    return mix_hash(cap, hs, out, *out_len);
}

/* DecryptAndHash(ciphertext) during handshake */
static uint64_t decrypt_and_hash(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *ct,
    uint64_t ct_len,
    unsigned char *pt_out,
    uint64_t *pt_len_out)
{
    unsigned char nonce[12];
    uint64_t pt_len;
    uint64_t rc;

    if (!hs->has_k) {
        if (ct_len > 0) {
            memcpy(pt_out, ct, (size_t)ct_len);
        }
        *pt_len_out = ct_len;
        return mix_hash(cap, hs, ct, ct_len);
    }
    if (ct_len < EXSC_NOISE_TAG_LEN) {
        return EXSC_NOISE_ERR_FORMAT;
    }
    if (hs->n == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }
    pt_len = ct_len - EXSC_NOISE_TAG_LEN;
    make_noise_nonce(nonce, hs->n);
    rc = exsc_crypto_chacha20_poly1305_open(
        cap, hs->k, nonce, hs->h, 32,
        (unsigned char *)ct, pt_len, (unsigned char *)(ct + pt_len), pt_out);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        if (pt_len > 0) {
            OPENSSL_cleanse(pt_out, (size_t)pt_len);
        }
        return map_crypto_err(rc);
    }
    hs->n += 1;
    *pt_len_out = pt_len;
    return mix_hash(cap, hs, ct, ct_len);
}

/* ---- 128-bit sliding-window anti-replay helpers ---- */

static uint64_t replay_check(const exsc_noise_replay_t *r, uint64_t nonce)
{
    uint64_t diff;
    if (nonce == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }
    if (!r->initialized) {
        return EXSC_NOISE_OK;
    }
    if (nonce > r->highest) {
        return EXSC_NOISE_OK;
    }
    diff = r->highest - nonce;
    if (diff >= EXSC_NOISE_REPLAY_WINDOW) {
        return EXSC_NOISE_ERR_REPLAY;
    }
    if (diff < 64) {
        if ((r->bitmap_lo & (UINT64_C(1) << diff)) != 0) {
            return EXSC_NOISE_ERR_REPLAY;
        }
    } else {
        if ((r->bitmap_hi & (UINT64_C(1) << (diff - 64))) != 0) {
            return EXSC_NOISE_ERR_REPLAY;
        }
    }
    return EXSC_NOISE_OK;
}

static void replay_accept(exsc_noise_replay_t *r, uint64_t nonce)
{
    if (!r->initialized) {
        r->initialized = 1;
        r->highest = nonce;
        r->bitmap_lo = UINT64_C(1);
        r->bitmap_hi = 0;
        return;
    }
    if (nonce > r->highest) {
        uint64_t shift = nonce - r->highest;
        if (shift >= EXSC_NOISE_REPLAY_WINDOW) {
            r->bitmap_lo = UINT64_C(1);
            r->bitmap_hi = 0;
        } else if (shift >= 64) {
            r->bitmap_hi = r->bitmap_lo << (shift - 64);
            r->bitmap_lo = UINT64_C(1);
        } else {
            r->bitmap_hi = (r->bitmap_hi << shift) | (r->bitmap_lo >> (64 - shift));
            r->bitmap_lo = (r->bitmap_lo << shift) | UINT64_C(1);
        }
        r->highest = nonce;
    } else {
        uint64_t diff = r->highest - nonce;
        if (diff < 64) {
            r->bitmap_lo |= (UINT64_C(1) << diff);
        } else if (diff < EXSC_NOISE_REPLAY_WINDOW) {
            r->bitmap_hi |= (UINT64_C(1) << (diff - 64));
        }
    }
}

/* ---- Handshake Public API ---- */

uint64_t exsc_noise_kk_init(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    uint64_t role,
    const unsigned char *local_s_priv32,
    const unsigned char *remote_s_pub32,
    const unsigned char *prologue,
    uint64_t prologue_len)
{
    uint64_t rc;
    const unsigned char *init_s_pub;
    const unsigned char *resp_s_pub;

    if (hs == NULL || local_s_priv32 == NULL || remote_s_pub32 == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (role != EXSC_NOISE_ROLE_INITIATOR && role != EXSC_NOISE_ROLE_RESPONDER) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (prologue_len > 0 && prologue == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (prologue_len > EXSC_NOISE_MAX_MSG_LEN) {
        return EXSC_NOISE_ERR_BOUNDS;
    }

    OPENSSL_cleanse(hs, sizeof(*hs));
    hs->role = (uint32_t)role;

    /* Protocol name is 33 bytes (> 32), so h = HASH(protocol_name), ck = h */
    rc = exsc_crypto_blake2s256(
        cap, (unsigned char *)NOISE_PROTOCOL_NAME, sizeof(NOISE_PROTOCOL_NAME) - 1, hs->h);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(hs, sizeof(*hs));
        return map_crypto_err(rc);
    }
    memcpy(hs->ck, hs->h, 32);

    /* MixHash(prologue) */
    rc = mix_hash(cap, hs, prologue, prologue_len);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(hs, sizeof(*hs));
        return rc;
    }

    /* Derive local static public key from local static private key */
    memcpy(hs->s_priv, local_s_priv32, 32);
    rc = exsc_crypto_x25519_pubkey(cap, hs->s_priv, hs->s_pub);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(hs, sizeof(*hs));
        return map_crypto_err(rc);
    }
    memcpy(hs->rs_pub, remote_s_pub32, 32);

    /* KK pre-messages: -> s (initiator static), <- s (responder static) */
    if (role == EXSC_NOISE_ROLE_INITIATOR) {
        init_s_pub = hs->s_pub;
        resp_s_pub = hs->rs_pub;
        hs->phase = EXSC_NOISE_HS_WRITE_M1;
    } else {
        init_s_pub = hs->rs_pub;
        resp_s_pub = hs->s_pub;
        hs->phase = EXSC_NOISE_HS_READ_M1;
    }

    rc = mix_hash(cap, hs, init_s_pub, 32);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(hs, sizeof(*hs));
        return rc;
    }
    rc = mix_hash(cap, hs, resp_s_pub, 32);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(hs, sizeof(*hs));
        return rc;
    }

    hs->magic = EXSC_NOISE_HS_MAGIC;
    return EXSC_NOISE_OK;
}

#ifdef EXSC_NOISE_TEST_HOOKS
uint64_t exsc_noise_kk_set_ephemeral_for_test(
    exsc_noise_hs_t *hs,
    const unsigned char *ephemeral_priv32)
{
    if (hs == NULL || ephemeral_priv32 == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (hs->magic != EXSC_NOISE_HS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (hs->phase == EXSC_NOISE_HS_FINALIZED || hs->has_e) {
        return EXSC_NOISE_ERR_STATE;
    }
    memcpy(hs->test_e_priv, ephemeral_priv32, 32);
    hs->has_test_e = 1;
    return EXSC_NOISE_OK;
}
#endif

static uint64_t generate_ephemeral(unsigned char *cap, exsc_noise_hs_t *hs)
{
    uint64_t rc;
#ifdef EXSC_NOISE_TEST_HOOKS
    if (hs->has_test_e) {
        memcpy(hs->e_priv, hs->test_e_priv, 32);
        OPENSSL_cleanse(hs->test_e_priv, 32);
        hs->has_test_e = 0;
    } else
#endif
    {
        rc = exsc_crypto_random_bytes(cap, hs->e_priv, 32);
        if (rc != EXSC_CRYPTO_OK) {
            OPENSSL_cleanse(hs->e_priv, 32);
            return map_crypto_err(rc);
        }
    }
    rc = exsc_crypto_x25519_pubkey(cap, hs->e_priv, hs->e_pub);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(hs->e_priv, 32);
        OPENSSL_cleanse(hs->e_pub, 32);
        return map_crypto_err(rc);
    }
    hs->has_e = 1;
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_kk_write_message(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *payload,
    uint64_t payload_len,
    unsigned char *msg_out,
    uint64_t msg_cap,
    uint64_t *msg_len_out)
{
    unsigned char dh[32];
    uint64_t ct_len = 0;
    uint64_t needed;
    uint64_t rc;

    if (hs == NULL || msg_out == NULL || msg_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (hs->magic != EXSC_NOISE_HS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (payload_len > 0 && payload == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (payload_len > EXSC_NOISE_MAX_MSG_LEN - 32 - EXSC_NOISE_TAG_LEN) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    needed = 32 + payload_len + EXSC_NOISE_TAG_LEN;
    if (msg_cap < needed) {
        return EXSC_NOISE_ERR_BOUNDS;
    }

    if (hs->phase == EXSC_NOISE_HS_WRITE_M1) {
        /* -> e, es, ss */
        rc = generate_ephemeral(cap, hs);
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }
        memcpy(msg_out, hs->e_pub, 32);
        rc = mix_hash(cap, hs, hs->e_pub, 32);
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* es = DH(e, rs) */
        rc = exsc_crypto_x25519(cap, hs->e_priv, hs->rs_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            OPENSSL_cleanse(dh, sizeof(dh));
            return map_crypto_err(rc);
        }
        rc = mix_key(cap, hs, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* ss = DH(s, rs) */
        rc = exsc_crypto_x25519(cap, hs->s_priv, hs->rs_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            OPENSSL_cleanse(dh, sizeof(dh));
            return map_crypto_err(rc);
        }
        rc = mix_key(cap, hs, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* EncryptAndHash(payload) */
        rc = encrypt_and_hash(cap, hs, payload, payload_len, msg_out + 32, &ct_len);
        if (rc != EXSC_NOISE_OK) {
            OPENSSL_cleanse(msg_out, (size_t)needed);
            return rc;
        }
        *msg_len_out = 32 + ct_len;
        hs->phase = EXSC_NOISE_HS_READ_M2;
        return EXSC_NOISE_OK;
    }

    if (hs->phase == EXSC_NOISE_HS_WRITE_M2) {
        /* <- e, ee, se */
        if (!hs->has_re) {
            return EXSC_NOISE_ERR_STATE;
        }
        rc = generate_ephemeral(cap, hs);
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }
        memcpy(msg_out, hs->e_pub, 32);
        rc = mix_hash(cap, hs, hs->e_pub, 32);
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* ee = DH(e, re) */
        rc = exsc_crypto_x25519(cap, hs->e_priv, hs->re_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            OPENSSL_cleanse(dh, sizeof(dh));
            return map_crypto_err(rc);
        }
        rc = mix_key(cap, hs, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* se = DH(e, rs) for responder (initiator's s with responder's e) */
        rc = exsc_crypto_x25519(cap, hs->e_priv, hs->rs_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            OPENSSL_cleanse(dh, sizeof(dh));
            return map_crypto_err(rc);
        }
        rc = mix_key(cap, hs, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }

        /* EncryptAndHash(payload) */
        rc = encrypt_and_hash(cap, hs, payload, payload_len, msg_out + 32, &ct_len);
        if (rc != EXSC_NOISE_OK) {
            OPENSSL_cleanse(msg_out, (size_t)needed);
            return rc;
        }
        *msg_len_out = 32 + ct_len;
        hs->phase = EXSC_NOISE_HS_READY_SPLIT;
        return EXSC_NOISE_OK;
    }

    return EXSC_NOISE_ERR_STATE;
}

uint64_t exsc_noise_kk_read_message(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *msg,
    uint64_t msg_len,
    unsigned char *payload_out,
    uint64_t payload_cap,
    uint64_t *payload_len_out)
{
    exsc_noise_hs_t snap;
    unsigned char dh[32];
    uint64_t pt_len = 0;
    uint64_t expected_pt_len;
    uint64_t rc;

    if (hs == NULL || msg == NULL || payload_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (hs->magic != EXSC_NOISE_HS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (msg_len < 32 + EXSC_NOISE_TAG_LEN || msg_len > EXSC_NOISE_MAX_MSG_LEN) {
        return EXSC_NOISE_ERR_FORMAT;
    }
    expected_pt_len = msg_len - 32 - EXSC_NOISE_TAG_LEN;
    if (expected_pt_len > payload_cap || (expected_pt_len > 0 && payload_out == NULL)) {
        return EXSC_NOISE_ERR_BOUNDS;
    }

    /* Operate on a transactional snapshot so failed/tampered messages never
     * corrupt handshake state. */
    memcpy(&snap, hs, sizeof(snap));

    if (snap.phase == EXSC_NOISE_HS_READ_M1) {
        /* -> e, es, ss */
        memcpy(snap.re_pub, msg, 32);
        snap.has_re = 1;
        rc = mix_hash(cap, &snap, snap.re_pub, 32);
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        /* es = DH(s, re) for responder */
        rc = exsc_crypto_x25519(cap, snap.s_priv, snap.re_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            rc = map_crypto_err(rc);
            goto fail;
        }
        rc = mix_key(cap, &snap, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        /* ss = DH(s, rs) */
        rc = exsc_crypto_x25519(cap, snap.s_priv, snap.rs_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            rc = map_crypto_err(rc);
            goto fail;
        }
        rc = mix_key(cap, &snap, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        rc = decrypt_and_hash(cap, &snap, msg + 32, msg_len - 32, payload_out, &pt_len);
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }
        snap.phase = EXSC_NOISE_HS_WRITE_M2;
        memcpy(hs, &snap, sizeof(snap));
        OPENSSL_cleanse(&snap, sizeof(snap));
        *payload_len_out = pt_len;
        return EXSC_NOISE_OK;
    }

    if (snap.phase == EXSC_NOISE_HS_READ_M2) {
        /* <- e, ee, se */
        if (!snap.has_e) {
            rc = EXSC_NOISE_ERR_STATE;
            goto fail;
        }
        memcpy(snap.re_pub, msg, 32);
        snap.has_re = 1;
        rc = mix_hash(cap, &snap, snap.re_pub, 32);
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        /* ee = DH(e, re) */
        rc = exsc_crypto_x25519(cap, snap.e_priv, snap.re_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            rc = map_crypto_err(rc);
            goto fail;
        }
        rc = mix_key(cap, &snap, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        /* se = DH(s, re) for initiator */
        rc = exsc_crypto_x25519(cap, snap.s_priv, snap.re_pub, dh);
        if (rc != EXSC_CRYPTO_OK) {
            rc = map_crypto_err(rc);
            goto fail;
        }
        rc = mix_key(cap, &snap, dh, 32);
        OPENSSL_cleanse(dh, sizeof(dh));
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }

        rc = decrypt_and_hash(cap, &snap, msg + 32, msg_len - 32, payload_out, &pt_len);
        if (rc != EXSC_NOISE_OK) {
            goto fail;
        }
        snap.phase = EXSC_NOISE_HS_READY_SPLIT;
        memcpy(hs, &snap, sizeof(snap));
        OPENSSL_cleanse(&snap, sizeof(snap));
        *payload_len_out = pt_len;
        return EXSC_NOISE_OK;
    }

    rc = EXSC_NOISE_ERR_STATE;
fail:
    OPENSSL_cleanse(dh, sizeof(dh));
    OPENSSL_cleanse(&snap, sizeof(snap));
    return rc;
}

uint64_t exsc_noise_kk_split(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    exsc_noise_session_t *sess_out)
{
    unsigned char k1[32];
    unsigned char k2[32];
    uint64_t rc;

    if (hs == NULL || sess_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (hs->magic != EXSC_NOISE_HS_MAGIC || hs->phase != EXSC_NOISE_HS_READY_SPLIT) {
        return EXSC_NOISE_ERR_STATE;
    }

    OPENSSL_cleanse(sess_out, sizeof(*sess_out));

    /* Noise §5.2 Split(): (k1, k2) = HKDF(ck, zerolen, 2) */
    rc = exsc_crypto_hkdf_blake2s256(cap, hs->ck, 32, NULL, 0, k1, k2, NULL, 2);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(k1, sizeof(k1));
        OPENSSL_cleanse(k2, sizeof(k2));
        return map_crypto_err(rc);
    }

    sess_out->role = hs->role;
    memcpy(sess_out->handshake_hash, hs->h, 32);

    /* Derive 256-bit Session ID + wire 32-bit Session ID bound to transcript hash h */
    rc = exsc_crypto_hkdf_blake2s256_derive(
        cap, hs->h, 32, hs->h, 32,
        (unsigned char *)NOISE_SID_INFO, sizeof(NOISE_SID_INFO) - 1,
        sess_out->session_id, 32);
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(k1, sizeof(k1));
        OPENSSL_cleanse(k2, sizeof(k2));
        OPENSSL_cleanse(sess_out, sizeof(*sess_out));
        return map_crypto_err(rc);
    }
    sess_out->wire_session_id = get_le32(sess_out->session_id);
    sess_out->init_to_resp_sid = get_le64(sess_out->session_id);
    sess_out->resp_to_init_sid = get_le64(sess_out->session_id + 8);

    if (hs->role == EXSC_NOISE_ROLE_INITIATOR) {
        memcpy(sess_out->send.key, k1, 32);
        memcpy(sess_out->recv.key, k2, 32);
    } else {
        memcpy(sess_out->send.key, k2, 32);
        memcpy(sess_out->recv.key, k1, 32);
    }
    sess_out->magic = EXSC_NOISE_SESS_MAGIC;

    OPENSSL_cleanse(k1, sizeof(k1));
    OPENSSL_cleanse(k2, sizeof(k2));

    /* Zeroize all handshake secrets and permanently mark finalized. */
    OPENSSL_cleanse(hs, sizeof(*hs));
    hs->phase = EXSC_NOISE_HS_FINALIZED;
    return EXSC_NOISE_OK;
}

void exsc_noise_hs_destroy(exsc_noise_hs_t *hs)
{
    if (hs != NULL) {
        OPENSSL_cleanse(hs, sizeof(*hs));
    }
}

void exsc_noise_session_destroy(exsc_noise_session_t *sess)
{
    if (sess != NULL) {
        OPENSSL_cleanse(sess, sizeof(*sess));
    }
}

/* ---- Raw Noise Transport (exact Noise spec §5.1 / Python noiseprotocol interop) ---- */

uint64_t exsc_noise_transport_encrypt_raw(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pt,
    uint64_t pt_len,
    unsigned char *ct_out,
    uint64_t ct_cap,
    uint64_t *ct_len_out)
{
    unsigned char nonce[12];
    uint64_t rc;

    if (sess == NULL || ct_out == NULL || ct_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (pt_len > 0 && pt == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (pt_len > EXSC_NOISE_MAX_MSG_LEN - EXSC_NOISE_TAG_LEN
        || ct_cap < pt_len + EXSC_NOISE_TAG_LEN) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    if (sess->send.next_nonce == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }

    make_noise_nonce(nonce, sess->send.next_nonce);
    rc = exsc_crypto_chacha20_poly1305_seal(
        cap, sess->send.key, nonce, NULL, 0,
        (unsigned char *)pt, pt_len, ct_out, ct_out + pt_len);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(ct_out, (size_t)(pt_len + EXSC_NOISE_TAG_LEN));
        return map_crypto_err(rc);
    }
    sess->send.next_nonce += 1;
    *ct_len_out = pt_len + EXSC_NOISE_TAG_LEN;
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_transport_decrypt_raw(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *ct,
    uint64_t ct_len,
    unsigned char *pt_out,
    uint64_t pt_cap,
    uint64_t *pt_len_out)
{
    unsigned char nonce[12];
    uint64_t pt_len;
    uint64_t rc;

    if (sess == NULL || ct == NULL || pt_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (ct_len < EXSC_NOISE_TAG_LEN || ct_len > EXSC_NOISE_MAX_MSG_LEN) {
        return EXSC_NOISE_ERR_FORMAT;
    }
    pt_len = ct_len - EXSC_NOISE_TAG_LEN;
    if (pt_len > pt_cap || (pt_len > 0 && pt_out == NULL)) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    if (sess->recv.next_nonce == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }

    make_noise_nonce(nonce, sess->recv.next_nonce);
    rc = exsc_crypto_chacha20_poly1305_open(
        cap, sess->recv.key, nonce, NULL, 0,
        (unsigned char *)ct, pt_len, (unsigned char *)(ct + pt_len), pt_out);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        if (pt_len > 0) {
            OPENSSL_cleanse(pt_out, (size_t)pt_len);
        }
        return map_crypto_err(rc);
    }
    sess->recv.next_nonce += 1;
    *pt_len_out = pt_len;
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_session_rekey_raw_send(unsigned char *cap, exsc_noise_session_t *sess)
{
    unsigned char next_key[32];
    uint64_t rc;

    if (sess == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    rc = noise_rekey_key(cap, sess->send.key, next_key);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(next_key, sizeof(next_key));
        return rc;
    }
    OPENSSL_cleanse(sess->send.key, 32);
    memcpy(sess->send.key, next_key, 32);
    OPENSSL_cleanse(next_key, sizeof(next_key));
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_session_rekey_raw_recv(unsigned char *cap, exsc_noise_session_t *sess)
{
    unsigned char next_key[32];
    uint64_t rc;

    if (sess == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    rc = noise_rekey_key(cap, sess->recv.key, next_key);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(next_key, sizeof(next_key));
        return rc;
    }
    OPENSSL_cleanse(sess->recv.key, 32);
    memcpy(sess->recv.key, next_key, 32);
    OPENSSL_cleanse(next_key, sizeof(next_key));
    return EXSC_NOISE_OK;
}

/* ---- Framed UDP-Safe Transport (explicit nonces, replay, epochs, commit-after-auth) ---- */

uint64_t exsc_noise_packet_seal(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pt,
    uint64_t pt_len,
    unsigned char *pkt_out,
    uint64_t pkt_cap,
    uint64_t *pkt_len_out)
{
    unsigned char nonce[12];
    uint16_t flags = 0;
    uint64_t needed;
    uint64_t rc;

    if (sess == NULL || pkt_out == NULL || pkt_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (pt_len > 0 && pt == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (pt_len > EXSC_NOISE_MAX_MSG_LEN - EXSC_NOISE_PKT_OVERHEAD) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    needed = EXSC_NOISE_PKT_OVERHEAD + pt_len;
    if (pkt_cap < needed) {
        return EXSC_NOISE_ERR_BOUNDS;
    }
    if (sess->send.next_nonce == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }

    if (sess->send.epoch > 0 && sess->send.next_nonce == 0) {
        flags = EXSC_NOISE_FLAG_REKEY;
    }

    /* 20-byte authenticated header */
    put_le16(pkt_out + 0, EXSC_NOISE_PKT_MAGIC);
    put_le16(pkt_out + 2, flags);
    put_le32(pkt_out + 4, sess->wire_session_id);
    put_le32(pkt_out + 8, sess->send.epoch);
    put_le64(pkt_out + 12, sess->send.next_nonce);

    make_noise_nonce(nonce, sess->send.next_nonce);
    rc = exsc_crypto_chacha20_poly1305_seal(
        cap, sess->send.key, nonce,
        pkt_out, EXSC_NOISE_PKT_HDR_LEN,
        (unsigned char *)pt, pt_len,
        pkt_out + EXSC_NOISE_PKT_HDR_LEN,
        pkt_out + EXSC_NOISE_PKT_HDR_LEN + pt_len);
    OPENSSL_cleanse(nonce, sizeof(nonce));
    if (rc != EXSC_CRYPTO_OK) {
        OPENSSL_cleanse(pkt_out, (size_t)needed);
        return map_crypto_err(rc);
    }

    sess->send.next_nonce += 1;
    *pkt_len_out = needed;
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_packet_open(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pkt,
    uint64_t pkt_len,
    unsigned char *pt_out,
    uint64_t pt_cap,
    uint64_t *pt_len_out)
{
    uint16_t magic;
    uint16_t flags;
    uint32_t sid;
    uint32_t epoch;
    uint64_t seq_nonce;
    uint64_t pt_len;
    unsigned char nonce[12];
    uint64_t rc;

    if (sess == NULL || pkt == NULL || pt_len_out == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (pkt_len < EXSC_NOISE_PKT_OVERHEAD || pkt_len > EXSC_NOISE_MAX_MSG_LEN) {
        return EXSC_NOISE_ERR_FORMAT;
    }

    pt_len = pkt_len - EXSC_NOISE_PKT_OVERHEAD;
    if (pt_len > pt_cap || (pt_len > 0 && pt_out == NULL)) {
        return EXSC_NOISE_ERR_BOUNDS;
    }

    magic = get_le16(pkt + 0);
    flags = get_le16(pkt + 2);
    sid = get_le32(pkt + 4);
    epoch = get_le32(pkt + 8);
    seq_nonce = get_le64(pkt + 12);

    if (magic != EXSC_NOISE_PKT_MAGIC || (flags & ~EXSC_NOISE_FLAG_REKEY) != 0) {
        return EXSC_NOISE_ERR_FORMAT;
    }
    if (sid != sess->wire_session_id) {
        return EXSC_NOISE_ERR_SESSION_ID;
    }
    if (seq_nonce == UINT64_MAX) {
        return EXSC_NOISE_ERR_NONCE_LIMIT;
    }

    /* Case A: Active epoch */
    if (epoch == sess->recv.epoch) {
        rc = replay_check(&sess->recv.replay, seq_nonce);
        if (rc != EXSC_NOISE_OK) {
            return rc;
        }
        make_noise_nonce(nonce, seq_nonce);
        rc = exsc_crypto_chacha20_poly1305_open(
            cap, sess->recv.key, nonce,
            (unsigned char *)pkt, EXSC_NOISE_PKT_HDR_LEN,
            (unsigned char *)(pkt + EXSC_NOISE_PKT_HDR_LEN), pt_len,
            (unsigned char *)(pkt + EXSC_NOISE_PKT_HDR_LEN + pt_len),
            pt_out);
        OPENSSL_cleanse(nonce, sizeof(nonce));
        if (rc != EXSC_CRYPTO_OK) {
            if (pt_len > 0) {
                OPENSSL_cleanse(pt_out, (size_t)pt_len);
            }
            return map_crypto_err(rc);
        }
        /* Advance replay window ONLY AFTER AEAD authentication succeeds. */
        replay_accept(&sess->recv.replay, seq_nonce);
        *pt_len_out = pt_len;
        return EXSC_NOISE_OK;
    }

    /* Case B: Next epoch (epoch == recv.epoch + 1) -> candidate-key commit-after-auth */
    if (sess->recv.epoch < UINT32_MAX && epoch == sess->recv.epoch + 1) {
        unsigned char derived_cand[32] = { 0 };
        unsigned char *cand_ptr;

        if (sess->recv.has_candidate && sess->recv.cand_epoch == epoch) {
            cand_ptr = sess->recv.cand_key;
        } else {
            rc = noise_rekey_key(cap, sess->recv.key, derived_cand);
            if (rc != EXSC_NOISE_OK) {
                OPENSSL_cleanse(derived_cand, sizeof(derived_cand));
                return rc;
            }
            cand_ptr = derived_cand;
        }

        make_noise_nonce(nonce, seq_nonce);
        rc = exsc_crypto_chacha20_poly1305_open(
            cap, cand_ptr, nonce,
            (unsigned char *)pkt, EXSC_NOISE_PKT_HDR_LEN,
            (unsigned char *)(pkt + EXSC_NOISE_PKT_HDR_LEN), pt_len,
            (unsigned char *)(pkt + EXSC_NOISE_PKT_HDR_LEN + pt_len),
            pt_out);
        OPENSSL_cleanse(nonce, sizeof(nonce));
        if (rc != EXSC_CRYPTO_OK) {
            if (pt_len > 0) {
                OPENSSL_cleanse(pt_out, (size_t)pt_len);
            }
            OPENSSL_cleanse(derived_cand, sizeof(derived_cand));
            /* Active key, epoch, and replay window remain 100% untouched! */
            return map_crypto_err(rc);
        }

        /* AEAD succeeded under candidate key: COMMIT candidate key now! */
        OPENSSL_cleanse(sess->recv.key, 32);
        memcpy(sess->recv.key, cand_ptr, 32);
        OPENSSL_cleanse(derived_cand, sizeof(derived_cand));
        OPENSSL_cleanse(sess->recv.cand_key, 32);
        sess->recv.has_candidate = 0;
        sess->recv.cand_epoch = 0;
        sess->recv.epoch = epoch;

        memset(&sess->recv.replay, 0, sizeof(sess->recv.replay));
        replay_accept(&sess->recv.replay, seq_nonce);
        *pt_len_out = pt_len;
        return EXSC_NOISE_OK;
    }

    return EXSC_NOISE_ERR_EPOCH;
}

uint64_t exsc_noise_session_rekey_send(unsigned char *cap, exsc_noise_session_t *sess)
{
    unsigned char next_key[32];
    uint64_t rc;

    if (sess == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (sess->send.epoch == UINT32_MAX) {
        return EXSC_NOISE_ERR_EPOCH;
    }
    rc = noise_rekey_key(cap, sess->send.key, next_key);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(next_key, sizeof(next_key));
        return rc;
    }
    OPENSSL_cleanse(sess->send.key, 32);
    memcpy(sess->send.key, next_key, 32);
    OPENSSL_cleanse(next_key, sizeof(next_key));
    sess->send.epoch += 1;
    sess->send.next_nonce = 0;
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_session_stage_recv_rekey(unsigned char *cap, exsc_noise_session_t *sess)
{
    unsigned char next_key[32];
    uint64_t rc;

    if (sess == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    if (sess->magic != EXSC_NOISE_SESS_MAGIC) {
        return EXSC_NOISE_ERR_STATE;
    }
    if (sess->recv.epoch == UINT32_MAX) {
        return EXSC_NOISE_ERR_EPOCH;
    }
    rc = noise_rekey_key(cap, sess->recv.key, next_key);
    if (rc != EXSC_NOISE_OK) {
        OPENSSL_cleanse(next_key, sizeof(next_key));
        return rc;
    }
    memcpy(sess->recv.cand_key, next_key, 32);
    OPENSSL_cleanse(next_key, sizeof(next_key));
    sess->recv.cand_epoch = sess->recv.epoch + 1;
    sess->recv.has_candidate = 1;
    return EXSC_NOISE_OK;
}

/* ---- Flat C ABI wrappers for Exsecutor externus("C") ---- */

uint64_t exsc_noise_abi_init(
    unsigned char *cap, unsigned char *hs_buf, uint64_t role,
    unsigned char *local_s_priv32, unsigned char *remote_s_pub32)
{
    exsc_noise_hs_t hs;
    uint64_t rc;
    if (hs_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    rc = exsc_noise_kk_init(cap, &hs, role, local_s_priv32, remote_s_pub32, NULL, 0);
    if (rc == EXSC_NOISE_OK) {
        memcpy(hs_buf, &hs, sizeof(hs));
    } else {
        OPENSSL_cleanse(hs_buf, EXSC_NOISE_HS_BUF_SIZE);
    }
    OPENSSL_cleanse(&hs, sizeof(hs));
    return rc;
}

uint64_t exsc_noise_abi_write_msg(
    unsigned char *cap, unsigned char *hs_buf,
    unsigned char *payload, uint64_t payload_len,
    unsigned char *msg_out, uint64_t msg_cap, uint64_t *msg_len_out)
{
    exsc_noise_hs_t hs;
    uint64_t rc;
    if (hs_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&hs, hs_buf, sizeof(hs));
    rc = exsc_noise_kk_write_message(cap, &hs, payload, payload_len, msg_out, msg_cap, msg_len_out);
    memcpy(hs_buf, &hs, sizeof(hs));
    OPENSSL_cleanse(&hs, sizeof(hs));
    return rc;
}

uint64_t exsc_noise_abi_read_msg(
    unsigned char *cap, unsigned char *hs_buf,
    unsigned char *msg, uint64_t msg_len,
    unsigned char *payload_out, uint64_t payload_cap, uint64_t *payload_len_out)
{
    exsc_noise_hs_t hs;
    uint64_t rc;
    if (hs_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&hs, hs_buf, sizeof(hs));
    rc = exsc_noise_kk_read_message(cap, &hs, msg, msg_len, payload_out, payload_cap, payload_len_out);
    memcpy(hs_buf, &hs, sizeof(hs));
    OPENSSL_cleanse(&hs, sizeof(hs));
    return rc;
}

uint64_t exsc_noise_abi_split(
    unsigned char *cap, unsigned char *hs_buf, unsigned char *sess_buf)
{
    exsc_noise_hs_t hs;
    exsc_noise_session_t sess;
    uint64_t rc;
    if (hs_buf == NULL || sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&hs, hs_buf, sizeof(hs));
    rc = exsc_noise_kk_split(cap, &hs, &sess);
    memcpy(hs_buf, &hs, sizeof(hs));
    if (rc == EXSC_NOISE_OK) {
        memcpy(sess_buf, &sess, sizeof(sess));
    } else {
        OPENSSL_cleanse(sess_buf, EXSC_NOISE_SESS_BUF_SIZE);
    }
    OPENSSL_cleanse(&hs, sizeof(hs));
    OPENSSL_cleanse(&sess, sizeof(sess));
    return rc;
}

uint64_t exsc_noise_abi_seal(
    unsigned char *cap, unsigned char *sess_buf,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *pkt_out, uint64_t pkt_cap, uint64_t *pkt_len_out)
{
    exsc_noise_session_t sess;
    uint64_t rc;
    if (sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    rc = exsc_noise_packet_seal(cap, &sess, pt, pt_len, pkt_out, pkt_cap, pkt_len_out);
    memcpy(sess_buf, &sess, sizeof(sess));
    OPENSSL_cleanse(&sess, sizeof(sess));
    return rc;
}

uint64_t exsc_noise_abi_open(
    unsigned char *cap, unsigned char *sess_buf,
    unsigned char *pkt, uint64_t pkt_len,
    unsigned char *pt_out, uint64_t pt_cap, uint64_t *pt_len_out)
{
    exsc_noise_session_t sess;
    uint64_t rc;
    if (sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    rc = exsc_noise_packet_open(cap, &sess, pkt, pkt_len, pt_out, pt_cap, pt_len_out);
    memcpy(sess_buf, &sess, sizeof(sess));
    OPENSSL_cleanse(&sess, sizeof(sess));
    return rc;
}

uint64_t exsc_noise_abi_rekey_send(unsigned char *cap, unsigned char *sess_buf)
{
    exsc_noise_session_t sess;
    uint64_t rc;
    if (sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    rc = exsc_noise_session_rekey_send(cap, &sess);
    memcpy(sess_buf, &sess, sizeof(sess));
    OPENSSL_cleanse(&sess, sizeof(sess));
    return rc;
}

uint64_t exsc_noise_abi_stage_recv_rekey(unsigned char *cap, unsigned char *sess_buf)
{
    exsc_noise_session_t sess;
    uint64_t rc;
    if (sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    rc = exsc_noise_session_stage_recv_rekey(cap, &sess);
    memcpy(sess_buf, &sess, sizeof(sess));
    OPENSSL_cleanse(&sess, sizeof(sess));
    return rc;
}

uint64_t exsc_noise_abi_get_session_id(unsigned char *sess_buf, unsigned char *sid_out32)
{
    exsc_noise_session_t sess;
    if (sess_buf == NULL || sid_out32 == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    if (sess.magic != EXSC_NOISE_SESS_MAGIC) {
        OPENSSL_cleanse(&sess, sizeof(sess));
        return EXSC_NOISE_ERR_STATE;
    }
    memcpy(sid_out32, sess.session_id, 32);
    OPENSSL_cleanse(&sess, sizeof(sess));
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_abi_get_epoch_recv(unsigned char *sess_buf)
{
    exsc_noise_session_t sess;
    uint64_t epoch;
    if (sess_buf == NULL) {
        return UINT64_MAX;
    }
    memcpy(&sess, sess_buf, sizeof(sess));
    if (sess.magic != EXSC_NOISE_SESS_MAGIC) {
        OPENSSL_cleanse(&sess, sizeof(sess));
        return UINT64_MAX;
    }
    epoch = (uint64_t)sess.recv.epoch;
    OPENSSL_cleanse(&sess, sizeof(sess));
    return epoch;
}

uint64_t exsc_noise_abi_destroy_hs(unsigned char *hs_buf)
{
    if (hs_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    OPENSSL_cleanse(hs_buf, EXSC_NOISE_HS_BUF_SIZE);
    return EXSC_NOISE_OK;
}

uint64_t exsc_noise_abi_destroy_sess(unsigned char *sess_buf)
{
    if (sess_buf == NULL) {
        return EXSC_NOISE_ERR_ARG;
    }
    OPENSSL_cleanse(sess_buf, EXSC_NOISE_SESS_BUF_SIZE);
    return EXSC_NOISE_OK;
}
