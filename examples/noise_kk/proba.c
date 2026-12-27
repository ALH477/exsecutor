/* examples/noise_kk/proba.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Host + red-team adversarial verification suite for Noise_KK_25519_ChaChaPoly_BLAKE2s.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "exsc_crypto_openssl.h"
#include "exsc_noise_kk.h"
#include "noise_kk.h"

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "noise_kk: unexpected exsrt_abortus(%u)\n", kind);
    abort();
}

static int g_checks = 0;

static int check_eq(const char *name, uint64_t got, uint64_t want)
{
    g_checks++;
    if (got != want) {
        fprintf(stderr, "  FAIL [%s]: got=%llu want=%llu\n",
                name, (unsigned long long)got, (unsigned long long)want);
        return 1;
    }
    return 0;
}

static int check_mem(const char *name, const void *a, const void *b, size_t n)
{
    g_checks++;
    if (memcmp(a, b, n) != 0) {
        fprintf(stderr, "  FAIL [%s]: memory mismatch (%zu bytes)\n", name, n);
        return 1;
    }
    return 0;
}

static int check_zero(const char *name, const unsigned char *buf, size_t n)
{
    unsigned char acc = 0;
    g_checks++;
    for (size_t i = 0; i < n; i++) {
        acc |= buf[i];
    }
    if (acc != 0) {
        fprintf(stderr, "  FAIL [%s]: non-zero byte remained after zeroize\n", name);
        return 1;
    }
    return 0;
}

static void put_le64_buf(unsigned char *p, uint64_t v)
{
    for (unsigned i = 0; i < 8; i++) {
        p[i] = (unsigned char)((v >> (i * 8)) & 0xffU);
    }
}

static void put_le32_buf(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v & 0xffU);
    p[1] = (unsigned char)((v >> 8) & 0xffU);
    p[2] = (unsigned char)((v >> 16) & 0xffU);
    p[3] = (unsigned char)((v >> 24) & 0xffU);
}

static int run_handshake_pair(
    unsigned char *cap,
    const unsigned char si_priv[32], const unsigned char si_pub[32],
    const unsigned char sr_priv[32], const unsigned char sr_pub[32],
    exsc_noise_session_t *sess_i, exsc_noise_session_t *sess_r)
{
    exsc_noise_hs_t hs_i, hs_r;
    unsigned char m1[128], m2[128], out[64];
    uint64_t m1_len = 0, m2_len = 0, out_len = 0;
    int fail = 0;

    fail += check_eq("pair init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, sr_pub, NULL, 0), EXSC_NOISE_OK);
    fail += check_eq("pair init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, si_pub, NULL, 0), EXSC_NOISE_OK);
    fail += check_eq("pair w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"m1", 2, m1, sizeof(m1), &m1_len), EXSC_NOISE_OK);
    fail += check_eq("pair r_m1", exsc_noise_kk_read_message(cap, &hs_r, m1, m1_len, out, sizeof(out), &out_len), EXSC_NOISE_OK);
    fail += check_eq("pair w_m2", exsc_noise_kk_write_message(cap, &hs_r, (const unsigned char *)"m2", 2, m2, sizeof(m2), &m2_len), EXSC_NOISE_OK);
    fail += check_eq("pair r_m2", exsc_noise_kk_read_message(cap, &hs_i, m2, m2_len, out, sizeof(out), &out_len), EXSC_NOISE_OK);
    fail += check_eq("pair split_i", exsc_noise_kk_split(cap, &hs_i, sess_i), EXSC_NOISE_OK);
    fail += check_eq("pair split_r", exsc_noise_kk_split(cap, &hs_r, sess_r), EXSC_NOISE_OK);

    /* Verify handshake secrets were wiped on split */
    fail += check_zero("hs_i ck zeroed", hs_i.ck, 32);
    fail += check_zero("hs_i k zeroed", hs_i.k, 32);
    fail += check_zero("hs_i e_priv zeroed", hs_i.e_priv, 32);
    fail += check_zero("hs_r ck zeroed", hs_r.ck, 32);
    fail += check_zero("hs_r e_priv zeroed", hs_r.e_priv, 32);

    /* Reuse of finalized handshake must fail */
    fail += check_eq("reuse finalized split", exsc_noise_kk_split(cap, &hs_i, sess_i), EXSC_NOISE_ERR_STATE);
    fail += check_eq("reuse finalized write", exsc_noise_kk_write_message(cap, &hs_i, NULL, 0, m1, sizeof(m1), &m1_len), EXSC_NOISE_ERR_STATE);

    /* Handshake hashes and Session IDs must match */
    fail += check_mem("handshake_hash match", sess_i->handshake_hash, sess_r->handshake_hash, 32);
    fail += check_mem("session_id match", sess_i->session_id, sess_r->session_id, 32);
    fail += check_eq("wire_session_id match", sess_i->wire_session_id, sess_r->wire_session_id);
    return fail;
}

#ifdef EXSC_NOISE_TEST_HOOKS
static int test_deterministic_python_vector(unsigned char *cap)
{
    /* Reference outputs verified against Python noiseprotocol 0.3.1:
     * Noise_KK_25519_ChaChaPoly_BLAKE2s, si=0..31, sr=32..63, ei=64..95, er=96..127 */
    static const unsigned char exp_h[32] = {
        0x09,0x83,0xf8,0x91,0x72,0x10,0x96,0x03,0x63,0x37,0xe7,0xaf,0x27,0xe4,0x9b,0xf3,
        0x0c,0xc6,0x5f,0x62,0x1e,0x49,0xdb,0x79,0xf3,0x6b,0xb6,0x6f,0x05,0x5e,0x00,0x5b
    };
    static const unsigned char exp_m1[58] = {
        0x79,0xa6,0x31,0xee,0xde,0x1b,0xf9,0xc9,0x8f,0x12,0x03,0x2c,0xde,0xad,0xd0,0xe7,
        0xa0,0x79,0x39,0x8f,0xc7,0x86,0xb8,0x8c,0xc8,0x46,0xec,0x89,0xaf,0x85,0xa5,0x1a,
        0xd4,0x99,0x1a,0xcc,0x2a,0x20,0x9c,0xb0,0x77,0x22,0x3f,0x1a,0x87,0x94,0xc2,0x46,
        0x66,0x98,0x12,0x5c,0xe0,0x62,0xd7,0xe2,0x7c,0x64
    };
    static const unsigned char exp_m2[58] = {
        0x67,0x5d,0xd5,0x74,0xed,0x77,0x89,0x31,0x0b,0x3d,0x2e,0x76,0x81,0xf3,0x79,0x0b,
        0x46,0x6c,0x77,0x3b,0x15,0x21,0xfe,0xcf,0x36,0x57,0x79,0x58,0x37,0x1e,0xa5,0x2f,
        0xd1,0x43,0x4e,0xd3,0x80,0x96,0xd0,0x40,0x18,0xcf,0x1b,0x77,0x82,0x5b,0x30,0x32,
        0x47,0x5a,0x3e,0x49,0xc4,0x7f,0x1e,0xb4,0xb9,0x50
    };
    static const unsigned char exp_ct1[27] = {
        0x25,0x7d,0x96,0x09,0x5b,0xbf,0x46,0x36,0x0f,0x8d,0x2a,0x1f,0x82,0x3c,0xf2,0x17,
        0xf0,0x24,0x42,0xdb,0x58,0x2e,0xf4,0x1d,0x4f,0xc8,0x64
    };
    static const unsigned char exp_ct2[27] = {
        0x03,0xaa,0xbc,0x73,0xf9,0x3c,0xf9,0x88,0xb7,0xb9,0x64,0x73,0x9f,0xc8,0xe9,0x67,
        0x21,0x97,0x49,0x67,0x61,0xa4,0x26,0xf8,0x8e,0xd7,0x13
    };
    unsigned char si[32], sr[32], ei[32], er[32], si_pub[32], sr_pub[32];
    exsc_noise_hs_t hs_i, hs_r;
    exsc_noise_session_t sess_i, sess_r;
    unsigned char m1[128], m2[128], out[128], ct[128];
    uint64_t len = 0;
    int fail = 0;

    for (unsigned i = 0; i < 32; i++) {
        si[i] = (unsigned char)i;
        sr[i] = (unsigned char)(i + 32);
        ei[i] = (unsigned char)(i + 64);
        er[i] = (unsigned char)(i + 96);
    }
    fail += check_eq("det pub si", exsc_crypto_x25519_pubkey(cap, si, si_pub), 0);
    fail += check_eq("det pub sr", exsc_crypto_x25519_pubkey(cap, sr, sr_pub), 0);

    fail += check_eq("det init i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si, sr_pub, NULL, 0), 0);
    fail += check_eq("det init r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr, si_pub, NULL, 0), 0);
    fail += check_eq("det set ei", exsc_noise_kk_set_ephemeral_for_test(&hs_i, ei), 0);
    fail += check_eq("det set er", exsc_noise_kk_set_ephemeral_for_test(&hs_r, er), 0);

    fail += check_eq("det w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"hello-kk-1", 10, m1, sizeof(m1), &len), 0);
    fail += check_eq("det m1 len", len, 58);
    fail += check_mem("det m1 bytes", m1, exp_m1, 58);

    fail += check_eq("det r_m1", exsc_noise_kk_read_message(cap, &hs_r, m1, len, out, sizeof(out), &len), 0);
    fail += check_mem("det p1", out, "hello-kk-1", 10);

    fail += check_eq("det w_m2", exsc_noise_kk_write_message(cap, &hs_r, (const unsigned char *)"hello-kk-2", 10, m2, sizeof(m2), &len), 0);
    fail += check_eq("det m2 len", len, 58);
    fail += check_mem("det m2 bytes", m2, exp_m2, 58);

    fail += check_eq("det r_m2", exsc_noise_kk_read_message(cap, &hs_i, m2, len, out, sizeof(out), &len), 0);
    fail += check_mem("det p2", out, "hello-kk-2", 10);

    fail += check_eq("det split i", exsc_noise_kk_split(cap, &hs_i, &sess_i), 0);
    fail += check_eq("det split r", exsc_noise_kk_split(cap, &hs_r, &sess_r), 0);
    fail += check_mem("det h", sess_i.handshake_hash, exp_h, 32);
    fail += check_mem("det h r", sess_r.handshake_hash, exp_h, 32);

    fail += check_eq("det enc1", exsc_noise_transport_encrypt_raw(cap, &sess_i, (const unsigned char *)"transport-1", 11, ct, sizeof(ct), &len), 0);
    fail += check_eq("det ct1 len", len, 27);
    fail += check_mem("det ct1 bytes", ct, exp_ct1, 27);
    fail += check_eq("det dec1", exsc_noise_transport_decrypt_raw(cap, &sess_r, ct, len, out, sizeof(out), &len), 0);
    fail += check_mem("det pt1", out, "transport-1", 11);

    fail += check_eq("det rekey send", exsc_noise_session_rekey_raw_send(cap, &sess_i), 0);
    fail += check_eq("det rekey recv", exsc_noise_session_rekey_raw_recv(cap, &sess_r), 0);
    fail += check_eq("det enc2", exsc_noise_transport_encrypt_raw(cap, &sess_i, (const unsigned char *)"after-rekey", 11, ct, sizeof(ct), &len), 0);
    fail += check_eq("det ct2 len", len, 27);
    fail += check_mem("det ct2 bytes", ct, exp_ct2, 27);
    fail += check_eq("det dec2", exsc_noise_transport_decrypt_raw(cap, &sess_r, ct, len, out, sizeof(out), &len), 0);
    fail += check_mem("det pt2", out, "after-rekey", 11);

    exsc_noise_session_destroy(&sess_i);
    exsc_noise_session_destroy(&sess_r);
    return fail;
}
#endif

static int run_redteam_suite(void)
{
    unsigned char cap[16] = { 0 };
    unsigned char bad_cap[16] = { 0 };
    unsigned char si_priv[32], si_pub[32], sr_priv[32], sr_pub[32], wrong_priv[32], wrong_pub[32];
    int fail = 0;

    fail += check_eq("init cap", exsc_crypto_init(cap, 1), 0);
    fail += check_eq("rand si", exsc_crypto_random_bytes(cap, si_priv, 32), 0);
    fail += check_eq("rand sr", exsc_crypto_random_bytes(cap, sr_priv, 32), 0);
    fail += check_eq("rand wrong", exsc_crypto_random_bytes(cap, wrong_priv, 32), 0);
    fail += check_eq("pub si", exsc_crypto_x25519_pubkey(cap, si_priv, si_pub), 0);
    fail += check_eq("pub sr", exsc_crypto_x25519_pubkey(cap, sr_priv, sr_pub), 0);
    fail += check_eq("pub wrong", exsc_crypto_x25519_pubkey(cap, wrong_priv, wrong_pub), 0);

#ifdef EXSC_NOISE_TEST_HOOKS
    fail += test_deterministic_python_vector(cap);
#endif

    /* 1. Capability enforcement */
    {
        exsc_noise_hs_t hs;
        fail += check_eq("bad cap init", exsc_noise_kk_init(bad_cap, &hs, EXSC_NOISE_ROLE_INITIATOR, si_priv, sr_pub, NULL, 0), EXSC_NOISE_ERR_CAP);
    }

    /* 2. Wrong responder static key & wrong initiator static key rejection */
    {
        exsc_noise_hs_t hs_i, hs_r;
        unsigned char m1[128], out[64];
        uint64_t m1_len = 0, out_len = 0;
        fail += check_eq("wrong_rs init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, wrong_pub, NULL, 0), 0);
        fail += check_eq("wrong_rs init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, si_pub, NULL, 0), 0);
        fail += check_eq("wrong_rs w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"hi", 2, m1, sizeof(m1), &m1_len), 0);
        fail += check_eq("wrong_rs r_m1 rejected", exsc_noise_kk_read_message(cap, &hs_r, m1, m1_len, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);

        /* Wrong initiator static key expected by responder */
        fail += check_eq("wrong_is init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, sr_pub, NULL, 0), 0);
        fail += check_eq("wrong_is init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, wrong_pub, NULL, 0), 0);
        fail += check_eq("wrong_is w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"hi", 2, m1, sizeof(m1), &m1_len), 0);
        fail += check_eq("wrong_is r_m1 rejected", exsc_noise_kk_read_message(cap, &hs_r, m1, m1_len, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);

        /* Prologue mismatch rejection */
        fail += check_eq("prol init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, sr_pub, (const unsigned char *)"pA", 2), 0);
        fail += check_eq("prol init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, si_pub, (const unsigned char *)"pB", 2), 0);
        fail += check_eq("prol w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"hi", 2, m1, sizeof(m1), &m1_len), 0);
        fail += check_eq("prol r_m1 rejected", exsc_noise_kk_read_message(cap, &hs_r, m1, m1_len, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);

        exsc_noise_hs_destroy(&hs_i);
        exsc_noise_hs_destroy(&hs_r);
    }

    /* 3. Tampered handshake m1 & m2 + transactional rollback check */
    {
        exsc_noise_hs_t hs_i, hs_r;
        exsc_noise_session_t sess_i, sess_r;
        unsigned char m1[128], m2[128], bad[128], out[64];
        uint64_t m1_len = 0, m2_len = 0, out_len = 0;

        fail += check_eq("tamp init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, sr_pub, NULL, 0), 0);
        fail += check_eq("tamp init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, si_pub, NULL, 0), 0);
        fail += check_eq("tamp w_m1", exsc_noise_kk_write_message(cap, &hs_i, (const unsigned char *)"msg1", 4, m1, sizeof(m1), &m1_len), 0);

        /* Flip ephemeral byte, payload byte, tag byte */
        size_t flips[3] = { 0, 32, (size_t)(m1_len - 1) };
        for (int k = 0; k < 3; k++) {
            memcpy(bad, m1, (size_t)m1_len);
            bad[flips[k]] ^= 0x01;
            fail += check_eq("tamp m1 rejected", exsc_noise_kk_read_message(cap, &hs_r, bad, m1_len, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);
        }
        /* Handshake state must still accept the genuine m1 (no corruption) */
        fail += check_eq("tamp m1 rollback ok", exsc_noise_kk_read_message(cap, &hs_r, m1, m1_len, out, sizeof(out), &out_len), 0);
        fail += check_eq("tamp w_m2", exsc_noise_kk_write_message(cap, &hs_r, (const unsigned char *)"msg2", 4, m2, sizeof(m2), &m2_len), 0);

        for (int k = 0; k < 3; k++) {
            memcpy(bad, m2, (size_t)m2_len);
            bad[flips[k]] ^= 0x01;
            fail += check_eq("tamp m2 rejected", exsc_noise_kk_read_message(cap, &hs_i, bad, m2_len, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);
        }
        fail += check_eq("tamp m2 rollback ok", exsc_noise_kk_read_message(cap, &hs_i, m2, m2_len, out, sizeof(out), &out_len), 0);
        fail += check_eq("tamp split i", exsc_noise_kk_split(cap, &hs_i, &sess_i), 0);
        fail += check_eq("tamp split r", exsc_noise_kk_split(cap, &hs_r, &sess_r), 0);
        exsc_noise_session_destroy(&sess_i);
        exsc_noise_session_destroy(&sess_r);
    }

    /* 4. Low-order / all-zero X25519 public key rejection */
    {
        static const unsigned char low_order_keys[3][32] = {
            { 0 }, /* all-zero */
            { 1, 0 }, /* point of order 2 */
            { 0xe0,0xeb,0x7a,0x7c,0x3b,0x41,0xb8,0xae,0x16,0x56,0xe3,0xfa,0xf1,0x9f,0xc4,0x6a,
              0xda,0x09,0x8d,0xeb,0x9c,0x32,0xb1,0xfd,0x86,0x62,0x05,0x16,0x5f,0x49,0xb8,0x00 }
        };
        for (int k = 0; k < 3; k++) {
            exsc_noise_hs_t hs_i, hs_r;
            unsigned char m1[64], out[64];
            uint64_t m1_len = 0, out_len = 0;
            /* Low-order remote static key */
            fail += check_eq("low_order init_i", exsc_noise_kk_init(cap, &hs_i, EXSC_NOISE_ROLE_INITIATOR, si_priv, low_order_keys[k], NULL, 0), 0);
            fail += check_eq("low_order w_m1 rejected", exsc_noise_kk_write_message(cap, &hs_i, NULL, 0, m1, sizeof(m1), &m1_len), EXSC_NOISE_ERR_LOW_ORDER);
            exsc_noise_hs_destroy(&hs_i);

            /* Low-order ephemeral key injected into message 1 */
            fail += check_eq("low_order init_r", exsc_noise_kk_init(cap, &hs_r, EXSC_NOISE_ROLE_RESPONDER, sr_priv, si_pub, NULL, 0), 0);
            memset(m1, 0, sizeof(m1));
            memcpy(m1, low_order_keys[k], 32);
            fail += check_eq("low_order re in m1 rejected", exsc_noise_kk_read_message(cap, &hs_r, m1, 48, out, sizeof(out), &out_len), EXSC_NOISE_ERR_LOW_ORDER);
            exsc_noise_hs_destroy(&hs_r);
        }
    }

    /* 5. Anti-replay sliding window (128 packets), out-of-order, forged high-nonce, UINT64_MAX */
    {
        exsc_noise_session_t sess_i, sess_r;
        fail += run_handshake_pair(cap, si_priv, si_pub, sr_priv, sr_pub, &sess_i, &sess_r);

        unsigned char pkts[140][64];
        uint64_t lens[140];
        unsigned char out[64];
        uint64_t out_len = 0;

        for (unsigned n = 0; n < 140; n++) {
            unsigned char pt[4] = { (unsigned char)n, 0xAA, 0x55, (unsigned char)(n ^ 0xFF) };
            fail += check_eq("seal seq", exsc_noise_packet_seal(cap, &sess_i, pt, 4, pkts[n], sizeof(pkts[n]), &lens[n]), 0);
        }

        /* Out-of-order delivery within window: 5, 2, 0, 4, 1, 3 */
        unsigned order[6] = { 5, 2, 0, 4, 1, 3 };
        for (int k = 0; k < 6; k++) {
            unsigned n = order[k];
            fail += check_eq("ooo valid", exsc_noise_packet_open(cap, &sess_r, pkts[n], lens[n], out, sizeof(out), &out_len), 0);
            fail += check_eq("ooo byte", out[0], n);
        }
        /* Duplicates rejected */
        fail += check_eq("dup 5", exsc_noise_packet_open(cap, &sess_r, pkts[5], lens[5], out, sizeof(out), &out_len), EXSC_NOISE_ERR_REPLAY);
        fail += check_eq("dup 0", exsc_noise_packet_open(cap, &sess_r, pkts[0], lens[0], out, sizeof(out), &out_len), EXSC_NOISE_ERR_REPLAY);

        /* Forged high-nonce packet (nonce=9999) MUST NOT advance replay window! */
        unsigned char forged[64];
        memcpy(forged, pkts[6], (size_t)lens[6]);
        put_le64_buf(forged + 12, 9999);
        fail += check_eq("forged high nonce rejected", exsc_noise_packet_open(cap, &sess_r, forged, lens[6], out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);
        fail += check_eq("window highest unchanged", sess_r.recv.replay.highest, 5);

        /* Legitimate nonce 6 still opens cleanly */
        fail += check_eq("legit 6 after forged", exsc_noise_packet_open(cap, &sess_r, pkts[6], lens[6], out, sizeof(out), &out_len), 0);

        /* Jump to nonce 135 -> highest=135; window covers [8..135] */
        fail += check_eq("jump 135", exsc_noise_packet_open(cap, &sess_r, pkts[135], lens[135], out, sizeof(out), &out_len), 0);
        fail += check_eq("edge 8 inside window", exsc_noise_packet_open(cap, &sess_r, pkts[8], lens[8], out, sizeof(out), &out_len), 0);
        fail += check_eq("edge 7 behind window", exsc_noise_packet_open(cap, &sess_r, pkts[7], lens[7], out, sizeof(out), &out_len), EXSC_NOISE_ERR_REPLAY);

        /* UINT64_MAX nonce rejected on both seal and open */
        memcpy(forged, pkts[9], (size_t)lens[9]);
        put_le64_buf(forged + 12, UINT64_MAX);
        fail += check_eq("open UINT64_MAX rejected", exsc_noise_packet_open(cap, &sess_r, forged, lens[9], out, sizeof(out), &out_len), EXSC_NOISE_ERR_NONCE_LIMIT);

        sess_i.send.next_nonce = UINT64_MAX;
        fail += check_eq("seal UINT64_MAX rejected", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"x", 1, forged, sizeof(forged), &out_len), EXSC_NOISE_ERR_NONCE_LIMIT);

        exsc_noise_session_destroy(&sess_i);
        exsc_noise_session_destroy(&sess_r);
    }

    /* 6. Epochs, REKEY, and Candidate-Key Commit-After-Authentication */
    {
        exsc_noise_session_t sess_i, sess_r;
        unsigned char p0[64], p1[64], p2[64], bad[64], out[64];
        uint64_t l0 = 0, l1 = 0, l2 = 0, out_len = 0;

        fail += run_handshake_pair(cap, si_priv, si_pub, sr_priv, sr_pub, &sess_i, &sess_r);

        /* Epoch 0 packet */
        fail += check_eq("e0 seal", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"e0", 2, p0, sizeof(p0), &l0), 0);
        fail += check_eq("e0 open", exsc_noise_packet_open(cap, &sess_r, p0, l0, out, sizeof(out), &out_len), 0);

        /* Another epoch 0 packet sealed before rekey */
        unsigned char p0_late[64];
        uint64_t l0_late = 0;
        fail += check_eq("e0 late seal", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"late", 4, p0_late, sizeof(p0_late), &l0_late), 0);

        /* Initiator rotates to epoch 1; responder stages candidate key */
        fail += check_eq("rekey send 0->1", exsc_noise_session_rekey_send(cap, &sess_i), 0);
        fail += check_eq("stage recv 0->1", exsc_noise_session_stage_recv_rekey(cap, &sess_r), 0);
        fail += check_eq("e1 seal", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"e1", 2, p1, sizeof(p1), &l1), 0);

        /* Attacker sends forged epoch-1 packet -> MUST fail AND MUST NOT commit! */
        memcpy(bad, p1, (size_t)l1);
        bad[l1 - 1] ^= 0x80;
        fail += check_eq("forged e1 rejected", exsc_noise_packet_open(cap, &sess_r, bad, l1, out, sizeof(out), &out_len), EXSC_NOISE_ERR_AUTH);
        fail += check_eq("epoch still 0 after forged e1", sess_r.recv.epoch, 0);

        /* Late valid epoch-0 packet still opens because epoch 1 has NOT committed */
        fail += check_eq("late e0 still accepted", exsc_noise_packet_open(cap, &sess_r, p0_late, l0_late, out, sizeof(out), &out_len), 0);
        fail += check_mem("late e0 pt", out, "late", 4);

        /* Valid epoch-1 packet authenticates AND commits epoch 1 */
        fail += check_eq("valid e1 commits", exsc_noise_packet_open(cap, &sess_r, p1, l1, out, sizeof(out), &out_len), 0);
        fail += check_eq("epoch now 1", sess_r.recv.epoch, 1);
        fail += check_zero("cand_key wiped after commit", sess_r.recv.cand_key, 32);

        /* Old epoch 0 now rejected; skip-ahead epoch 3 rejected */
        fail += check_eq("old e0 rejected", exsc_noise_packet_open(cap, &sess_r, p0, l0, out, sizeof(out), &out_len), EXSC_NOISE_ERR_EPOCH);
        memcpy(bad, p1, (size_t)l1);
        put_le32_buf(bad + 8, 3);
        fail += check_eq("skip e3 rejected", exsc_noise_packet_open(cap, &sess_r, bad, l1, out, sizeof(out), &out_len), EXSC_NOISE_ERR_EPOCH);

        /* On-demand candidate derivation (without explicit stage) for epoch 1->2 */
        fail += check_eq("rekey send 1->2", exsc_noise_session_rekey_send(cap, &sess_i), 0);
        fail += check_eq("e2 seal", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"e2", 2, p2, sizeof(p2), &l2), 0);
        fail += check_eq("e2 open commits", exsc_noise_packet_open(cap, &sess_r, p2, l2, out, sizeof(out), &out_len), 0);
        fail += check_eq("epoch now 2", sess_r.recv.epoch, 2);

        /* Wrong session ID, truncated packets, bad magic, destroyed session */
        memcpy(bad, p2, (size_t)l2);
        bad[4] ^= 0x01;
        fail += check_eq("wrong session_id", exsc_noise_packet_open(cap, &sess_r, bad, l2, out, sizeof(out), &out_len), EXSC_NOISE_ERR_SESSION_ID);

        memcpy(bad, p2, (size_t)l2);
        bad[0] ^= 0x01;
        fail += check_eq("bad magic", exsc_noise_packet_open(cap, &sess_r, bad, l2, out, sizeof(out), &out_len), EXSC_NOISE_ERR_FORMAT);

        fail += check_eq("trunc 0", exsc_noise_packet_open(cap, &sess_r, p2, 0, out, sizeof(out), &out_len), EXSC_NOISE_ERR_FORMAT);
        fail += check_eq("trunc 35", exsc_noise_packet_open(cap, &sess_r, p2, 35, out, sizeof(out), &out_len), EXSC_NOISE_ERR_FORMAT);

        exsc_noise_session_destroy(&sess_i);
        exsc_noise_session_destroy(&sess_r);
        fail += check_zero("sess_i wiped", (const unsigned char *)&sess_i, sizeof(sess_i));
        fail += check_eq("destroyed seal rejected", exsc_noise_packet_seal(cap, &sess_i, (const unsigned char *)"x", 1, p0, sizeof(p0), &l0), EXSC_NOISE_ERR_STATE);
    }

    fail += check_eq("revoke cap", exsc_crypto_revoke(cap), 0);
    return fail;
}

int main(void)
{
    uint64_t rc = exs_applica_probas();
    if (rc != 0) {
        fprintf(stderr, "noise_kk: exs_applica_probas FAILED with code %llu\n",
                (unsigned long long)rc);
        return 1;
    }
    int fail = run_redteam_suite();
    if (fail != 0) {
        fprintf(stderr, "noise_kk: red-team suite FAILED (%d failures)\n", fail);
        return 1;
    }
    printf("noise_kk: PASS (%d host/red-team checks + Exsecutor self-test)\n", g_checks);
    return 0;
}
