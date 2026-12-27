/* examples/cryptographia/proba.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 DeMoD LLC.
 *
 * C11 host harness for examples/cryptographia/cryptographia.exsc.
 * Exercises:
 *   1. exs_applica_probas() -- full Exsecutor-side NIST/RFC vector + tamper suite
 *   2. Direct host-side boundary checks through the generated cryptographia.h
 *      and adversarial NULL / oversized-length / revoked-capability calls
 *      against exsc_crypto_openssl.c.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cryptographia.h"
#include "exsc_crypto_openssl.h"

/* Host-side adversarial boundary declarations (defined in exsc_crypto_openssl.c). */
uint64_t exsc_crypto_init(unsigned char *cap_out, uint64_t fons);
uint64_t exsc_crypto_revoke(unsigned char *cap_io);
uint64_t exsc_crypto_random_bytes(unsigned char *cap, unsigned char *out, uint64_t len);
uint64_t exsc_crypto_sha256(unsigned char *cap, unsigned char *msg, uint64_t msg_len, unsigned char *digest_out);
uint64_t exsc_crypto_aes256_gcm_seal(unsigned char *cap, unsigned char *key, unsigned char *nonce,
                                     unsigned char *aad, uint64_t aad_len,
                                     unsigned char *pt, uint64_t pt_len,
                                     unsigned char *ct_out, unsigned char *tag_out);
uint64_t exsc_crypto_aes256_gcm_open(unsigned char *cap, unsigned char *key, unsigned char *nonce,
                                     unsigned char *aad, uint64_t aad_len,
                                     unsigned char *ct, uint64_t ct_len,
                                     unsigned char *tag, unsigned char *pt_out);
uint64_t exsc_crypto_ed25519_verify(unsigned char *cap, unsigned char *pk32,
                                    unsigned char *msg, uint64_t msg_len, unsigned char *sig64);
uint64_t exsc_crypto_x25519(unsigned char *cap, unsigned char *sk32,
                            unsigned char *peer_pk32, unsigned char *shared_out);
uint64_t exsc_crypto_const_eq(unsigned char *cap, unsigned char *a, unsigned char *b, uint64_t len);
uint64_t exsc_crypto_zeroize(unsigned char *cap, unsigned char *buf, uint64_t len);

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "exsecutor: abortus %u\n", kind);
    exit(2);
    return 0; /* ADR 0020 */
}

static int check_eq(const char *name, uint64_t got, uint64_t want)
{
    if (got != want) {
        fprintf(stderr, "  [FAIL] %s: got %llu, expected %llu\n",
                name, (unsigned long long)got, (unsigned long long)want);
        return 1;
    }
    return 0;
}

static int run_host_boundary_audit(void)
{
    int fail = 0;
    unsigned char cap[16];
    unsigned char dig[32];
    unsigned char buf[128];
    unsigned char k32[32] = { 0 };
    unsigned char n12[12] = { 0 };
    unsigned char t16[16] = { 0 };
    unsigned char s64[64] = { 0 };
    const uint64_t huge = (UINT64_C(1) << 31);

    memset(cap, 0, sizeof(cap));
    memset(buf, 0, sizeof(buf));

    /* NULL / zero-fons init rejected */
    fail += check_eq("init(NULL, 1)", exsc_crypto_init(NULL, 1), 2);
    fail += check_eq("init(cap, 0)", exsc_crypto_init(cap, 0), 2);
    fail += check_eq("revoke(NULL)", exsc_crypto_revoke(NULL), 2);

    /* Uninitialized / NULL capability rejected */
    fail += check_eq("sha256(NULL cap)", exsc_crypto_sha256(NULL, buf, 0, dig), 1);
    fail += check_eq("sha256(uninit cap)", exsc_crypto_sha256(cap, buf, 0, dig), 1);

    /* Acquire valid capability through generated Exsecutor header */
    fail += check_eq("exs_cape_custodiam", exs_cape_custodiam(cap, 1), 0);

    /* NULL buffer arguments rejected */
    fail += check_eq("sha256(NULL digest)", exsc_crypto_sha256(cap, buf, 0, NULL), 2);
    fail += check_eq("sha256(NULL msg, len>0)", exsc_crypto_sha256(cap, NULL, 3, dig), 2);
    fail += check_eq("random(NULL, 16)", exsc_crypto_random_bytes(cap, NULL, 16), 2);
    fail += check_eq("aes_seal(NULL key)", exsc_crypto_aes256_gcm_seal(cap, NULL, n12, buf, 0, buf, 16, buf, t16), 2);
    fail += check_eq("aes_open(NULL tag)", exsc_crypto_aes256_gcm_open(cap, k32, n12, buf, 0, buf, 16, NULL, buf), 2);
    fail += check_eq("ed25519_verify(NULL pk)", exsc_crypto_ed25519_verify(cap, NULL, buf, 0, s64), 2);
    fail += check_eq("x25519(NULL peer)", exsc_crypto_x25519(cap, k32, NULL, dig), 2);
    fail += check_eq("const_eq(NULL a, len>0)", exsc_crypto_const_eq(cap, NULL, buf, 4), 2);
    fail += check_eq("zeroize(NULL, len>0)", exsc_crypto_zeroize(cap, NULL, 4), 2);

    /* Oversized (> 1 GiB / > INT_MAX) lengths rejected without int overflow */
    fail += check_eq("sha256(huge)", exsc_crypto_sha256(cap, buf, huge, dig), 2);
    fail += check_eq("sha256(UINT64_MAX)", exsc_crypto_sha256(cap, buf, UINT64_MAX, dig), 2);
    fail += check_eq("random(huge)", exsc_crypto_random_bytes(cap, buf, huge), 2);
    fail += check_eq("aes_seal(huge pt)", exsc_crypto_aes256_gcm_seal(cap, k32, n12, buf, 0, buf, huge, buf, t16), 2);
    fail += check_eq("aes_open(huge aad)", exsc_crypto_aes256_gcm_open(cap, k32, n12, buf, huge, buf, 0, t16, buf), 2);
    fail += check_eq("const_eq(huge)", exsc_crypto_const_eq(cap, buf, buf, huge), 2);
    fail += check_eq("zeroize(huge)", exsc_crypto_zeroize(cap, buf, huge), 2);

    /* Zero-length operations succeed cleanly */
    fail += check_eq("random(len=0)", exsc_crypto_random_bytes(cap, NULL, 0), 0);
    fail += check_eq("const_eq(len=0)", exsc_crypto_const_eq(cap, NULL, NULL, 0), 0);
    fail += check_eq("zeroize(len=0)", exsc_crypto_zeroize(cap, NULL, 0), 0);

    /* BLAKE2s / HMAC-BLAKE2s / HKDF-BLAKE2s boundary & adversarial checks */
    unsigned char o1[32], o2[32], o3[32], bad_cap[16] = { 0 };
    fail += check_eq("blake2s(NULL out)", exsc_crypto_blake2s256(cap, buf, 3, NULL), 2);
    fail += check_eq("blake2s(NULL msg, len>0)", exsc_crypto_blake2s256(cap, NULL, 3, dig), 2);
    fail += check_eq("blake2s(huge)", exsc_crypto_blake2s256(cap, buf, huge, dig), 2);
    fail += check_eq("blake2s(empty)", exsc_crypto_blake2s256(cap, NULL, 0, dig), 0);
    fail += check_eq("blake2s(empty)[0]==0x69", dig[0], 0x69);
    fail += check_eq("hmac_b2s(NULL out)", exsc_crypto_hmac_blake2s256(cap, buf, 3, buf, 3, NULL), 2);
    fail += check_eq("hmac_b2s(empty key+msg)", exsc_crypto_hmac_blake2s256(cap, NULL, 0, NULL, 0, dig), 0);
    fail += check_eq("hkdf_b2s(n=1)", exsc_crypto_hkdf_blake2s256(cap, dig, 32, buf, 3, o1, o2, o3, 1), 2);
    fail += check_eq("hkdf_b2s(n=4)", exsc_crypto_hkdf_blake2s256(cap, dig, 32, buf, 3, o1, o2, o3, 4), 2);
    fail += check_eq("hkdf_b2s(n=3, NULL out3)", exsc_crypto_hkdf_blake2s256(cap, dig, 32, buf, 3, o1, o2, NULL, 3), 2);
    fail += check_eq("hkdf_derive(len=0)", exsc_crypto_hkdf_blake2s256_derive(cap, dig, 32, buf, 3, NULL, 0, o1, 0), 2);
    fail += check_eq("hkdf_derive(huge)", exsc_crypto_hkdf_blake2s256_derive(cap, dig, 32, buf, 3, NULL, 0, o1, 256 * 32), 2);
    fail += check_eq("blake2s(bad cap)", exsc_crypto_blake2s256(bad_cap, buf, 3, dig), 1);
    fail += check_eq("hmac_b2s(bad cap)", exsc_crypto_hmac_blake2s256(bad_cap, buf, 3, buf, 3, dig), 1);
    fail += check_eq("hkdf_b2s(bad cap)", exsc_crypto_hkdf_blake2s256(bad_cap, dig, 32, buf, 3, o1, o2, o3, 2), 1);

    /* End-to-end call through generated Exsecutor face: SHA-256("abc") & BLAKE2s("abc") */
    buf[0] = 'a'; buf[1] = 'b'; buf[2] = 'c';
    fail += check_eq("exs_plica_sha256('abc')", exs_plica_sha256(cap, buf, 3, dig), 0);
    fail += check_eq("sha256('abc')[0]==0xba", dig[0], 0xba);
    fail += check_eq("sha256('abc')[31]==0xad", dig[31], 0xad);
    fail += check_eq("exs_plica_blake2s('abc')", exs_plica_blake2s(cap, buf, 3, dig), 0);
    fail += check_eq("blake2s('abc')[0]==0x50", dig[0], 0x50);
    fail += check_eq("blake2s('abc')[31]==0x82", dig[31], 0x82);

    /* Revoke through generated Exsecutor face and verify rejection */
    fail += check_eq("exs_solve_custodiam", exs_solve_custodiam(cap), 0);
    fail += check_eq("sha256 after revoke", exs_plica_sha256(cap, buf, 3, dig), 1);

    return fail;
}

int main(void)
{
    uint64_t rc = exs_applica_probas();
    if (rc != 0) {
        fprintf(stderr, "cryptographia: exs_applica_probas FAILED with code %llu\n",
                (unsigned long long)rc);
        return 1;
    }
    int host_fail = run_host_boundary_audit();
    if (host_fail != 0) {
        fprintf(stderr, "cryptographia: host boundary audit FAILED (%d checks)\n", host_fail);
        return 1;
    }
    printf("cryptographia: PASS (SHA-256, AES-256-GCM, ChaCha20-Poly1305, Ed25519, X25519, tamper/low-order/bounds/capability audits)\n");
    return 0;
}
