/* examples/noise_kk/interop_cli.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Line-oriented hex CLI driver for live bidirectional Noise_KK interoperability
 * testing against Python noiseprotocol (compiled with -DEXSC_NOISE_TEST_HOOKS).
 */
#define _POSIX_C_SOURCE 200809L
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "exsc_crypto_openssl.h"
#include "exsc_noise_kk.h"

static int hex_val(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static int from_hex(const char *s, unsigned char *out, size_t max_out, size_t *out_len)
{
    size_t slen = strlen(s);
    if (strcmp(s, "-") == 0) {
        *out_len = 0;
        return 0;
    }
    if ((slen & 1U) != 0 || slen / 2 > max_out) {
        return -1;
    }
    for (size_t i = 0; i < slen / 2; i++) {
        int hi = hex_val(s[2 * i]);
        int lo = hex_val(s[2 * i + 1]);
        if (hi < 0 || lo < 0) return -1;
        out[i] = (unsigned char)((hi << 4) | lo);
    }
    *out_len = slen / 2;
    return 0;
}

static void print_hex(const unsigned char *buf, size_t len)
{
    if (len == 0) {
        putchar('-');
        return;
    }
    for (size_t i = 0; i < len; i++) {
        printf("%02x", buf[i]);
    }
}

int main(void)
{
    unsigned char cap[16] = { 0 };
    exsc_noise_hs_t hs;
    exsc_noise_session_t sess;
    char line[4096];

    memset(&hs, 0, sizeof(hs));
    memset(&sess, 0, sizeof(sess));

    if (exsc_crypto_init(cap, 1) != EXSC_CRYPTO_OK) {
        fprintf(stderr, "init cap failed\n");
        return 1;
    }

    while (fgets(line, sizeof(line), stdin) != NULL) {
        char cmd[64], a1[1024], a2[1024], a3[1024], a4[1024];
        int n = sscanf(line, "%63s %1023s %1023s %1023s %1023s", cmd, a1, a2, a3, a4);
        if (n < 1) continue;

        if (strcmp(cmd, "INIT") == 0 && n == 5) {
            uint64_t role = (strcmp(a1, "I") == 0) ? EXSC_NOISE_ROLE_INITIATOR : EXSC_NOISE_ROLE_RESPONDER;
            unsigned char s_priv[32], rs_pub[32], prol[512];
            size_t sl = 0, rsl = 0, pl = 0;
            if (from_hex(a2, s_priv, 32, &sl) != 0 || sl != 32
                || from_hex(a3, rs_pub, 32, &rsl) != 0 || rsl != 32
                || from_hex(a4, prol, sizeof(prol), &pl) != 0) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_kk_init(cap, &hs, role, s_priv, rs_pub, pl ? prol : NULL, pl);
            printf(rc == 0 ? "OK\n" : "ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "SET_E") == 0 && n == 2) {
            unsigned char e_priv[32];
            size_t el = 0;
            if (from_hex(a1, e_priv, 32, &el) != 0 || el != 32) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_kk_set_ephemeral_for_test(&hs, e_priv);
            printf(rc == 0 ? "OK\n" : "ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "WRITE_MSG") == 0 && n == 2) {
            unsigned char pt[512], msg[1024];
            size_t pl = 0;
            uint64_t ml = 0;
            if (from_hex(a1, pt, sizeof(pt), &pl) != 0) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_kk_write_message(cap, &hs, pl ? pt : NULL, pl, msg, sizeof(msg), &ml);
            if (rc == 0) { printf("OK "); print_hex(msg, (size_t)ml); printf("\n"); }
            else printf("ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "READ_MSG") == 0 && n == 2) {
            unsigned char msg[1024], pt[512];
            size_t ml = 0;
            uint64_t pl = 0;
            if (from_hex(a1, msg, sizeof(msg), &ml) != 0) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_kk_read_message(cap, &hs, msg, ml, pt, sizeof(pt), &pl);
            if (rc == 0) { printf("OK "); print_hex(pt, (size_t)pl); printf("\n"); }
            else printf("ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "SPLIT") == 0) {
            uint64_t rc = exsc_noise_kk_split(cap, &hs, &sess);
            if (rc == 0) { printf("OK "); print_hex(sess.handshake_hash, 32); printf("\n"); }
            else printf("ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "ENC") == 0 && n == 2) {
            unsigned char pt[512], ct[1024];
            size_t pl = 0;
            uint64_t cl = 0;
            if (from_hex(a1, pt, sizeof(pt), &pl) != 0) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_transport_encrypt_raw(cap, &sess, pl ? pt : NULL, pl, ct, sizeof(ct), &cl);
            if (rc == 0) { printf("OK "); print_hex(ct, (size_t)cl); printf("\n"); }
            else printf("ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "DEC") == 0 && n == 2) {
            unsigned char ct[1024], pt[512];
            size_t cl = 0;
            uint64_t pl = 0;
            if (from_hex(a1, ct, sizeof(ct), &cl) != 0) {
                printf("ERR ARG\n"); fflush(stdout); continue;
            }
            uint64_t rc = exsc_noise_transport_decrypt_raw(cap, &sess, ct, cl, pt, sizeof(pt), &pl);
            if (rc == 0) { printf("OK "); print_hex(pt, (size_t)pl); printf("\n"); }
            else printf("ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "REKEY_SEND") == 0) {
            uint64_t rc = exsc_noise_session_rekey_raw_send(cap, &sess);
            printf(rc == 0 ? "OK\n" : "ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "REKEY_RECV") == 0) {
            uint64_t rc = exsc_noise_session_rekey_raw_recv(cap, &sess);
            printf(rc == 0 ? "OK\n" : "ERR %llu\n", (unsigned long long)rc);
        } else if (strcmp(cmd, "QUIT") == 0) {
            break;
        } else {
            printf("ERR CMD\n");
        }
        fflush(stdout);
    }

    exsc_noise_hs_destroy(&hs);
    exsc_noise_session_destroy(&sess);
    exsc_crypto_revoke(cap);
    return 0;
}
