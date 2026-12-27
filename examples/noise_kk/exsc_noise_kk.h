/* examples/noise_kk/exsc_noise_kk.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Complete Noise_KK_25519_ChaChaPoly_BLAKE2s state machine built strictly on
 * Exsecutor's audited OpenSSL 3 libcrypto shim (exsc_crypto_openssl.c).
 *
 * Features:
 *   - Exact Noise_KK_25519_ChaChaPoly_BLAKE2s handshake (pre-messages -> s, <- s;
 *     msg1 -> e, es, ss; msg2 <- e, ee, se; Split() + handshake hash h).
 *   - Derived 256-bit Session ID + 32-bit authenticated wire Session ID.
 *   - Raw Noise stream transport (byte-for-byte interop with Python noiseprotocol,
 *     including Noise §4.2 REKEY(k)).
 *   - Framed UDP-safe transport with 20-byte authenticated header (magic, flags,
 *     session_id, epoch, explicit 64-bit sequence nonce), 128-bit sliding-window
 *     anti-replay protection (advanced ONLY after AEAD authentication),
 *     epoch rotation, and candidate-key commit-after-authentication.
 *   - Mandatory OPENSSL_cleanse zeroization on handshake finalization, rekey,
 *     and destroy paths.
 *   - Deterministic ephemeral-key injection compiled ONLY when
 *     EXSC_NOISE_TEST_HOOKS is explicitly defined (never present in production).
 */
#ifndef EXSC_NOISE_KK_H
#define EXSC_NOISE_KK_H

#include <stddef.h>
#include <stdint.h>

#define EXSC_NOISE_OK               UINT64_C(0)
#define EXSC_NOISE_ERR_CAP          UINT64_C(1)
#define EXSC_NOISE_ERR_ARG          UINT64_C(2)
#define EXSC_NOISE_ERR_CRYPTO       UINT64_C(3)
#define EXSC_NOISE_ERR_AUTH         UINT64_C(4)
#define EXSC_NOISE_ERR_LOW_ORDER    UINT64_C(5)
#define EXSC_NOISE_ERR_STATE        UINT64_C(6)
#define EXSC_NOISE_ERR_BOUNDS       UINT64_C(7)
#define EXSC_NOISE_ERR_REPLAY       UINT64_C(8)
#define EXSC_NOISE_ERR_NONCE_LIMIT  UINT64_C(9)
#define EXSC_NOISE_ERR_SESSION_ID   UINT64_C(10)
#define EXSC_NOISE_ERR_EPOCH        UINT64_C(11)
#define EXSC_NOISE_ERR_FORMAT       UINT64_C(12)

#define EXSC_NOISE_ROLE_INITIATOR   UINT64_C(0)
#define EXSC_NOISE_ROLE_RESPONDER   UINT64_C(1)

#define EXSC_NOISE_KEY_LEN          32
#define EXSC_NOISE_HASH_LEN         32
#define EXSC_NOISE_TAG_LEN          16
#define EXSC_NOISE_SID_LEN          32
#define EXSC_NOISE_PKT_HDR_LEN      20
#define EXSC_NOISE_PKT_OVERHEAD     (EXSC_NOISE_PKT_HDR_LEN + EXSC_NOISE_TAG_LEN)
#define EXSC_NOISE_MAX_MSG_LEN      65535
#define EXSC_NOISE_REPLAY_WINDOW    128

#define EXSC_NOISE_PKT_MAGIC        UINT16_C(0x4E4B) /* "NK" */
#define EXSC_NOISE_FLAG_REKEY       UINT16_C(0x0001)

/* Handshake state machine phases */
#define EXSC_NOISE_HS_UNINIT        UINT32_C(0)
#define EXSC_NOISE_HS_WRITE_M1      UINT32_C(1)
#define EXSC_NOISE_HS_READ_M1       UINT32_C(2)
#define EXSC_NOISE_HS_WRITE_M2      UINT32_C(3)
#define EXSC_NOISE_HS_READ_M2       UINT32_C(4)
#define EXSC_NOISE_HS_READY_SPLIT   UINT32_C(5)
#define EXSC_NOISE_HS_FINALIZED     UINT32_C(6)

#define EXSC_NOISE_HS_MAGIC         UINT64_C(0x4E4F4953454B4B48) /* "NOISEKKH" */
#define EXSC_NOISE_SESS_MAGIC       UINT64_C(0x4E4F4953454B4B53) /* "NOISEKKS" */

typedef struct {
    uint64_t magic;
    uint32_t role;
    uint32_t phase;
    uint8_t  has_k;
    uint8_t  has_e;
    uint8_t  has_re;
    uint8_t  has_test_e;
    uint32_t reserved;
    uint64_t n;
    uint8_t  ck[32];
    uint8_t  h[32];
    uint8_t  k[32];
    uint8_t  s_priv[32];
    uint8_t  s_pub[32];
    uint8_t  rs_pub[32];
    uint8_t  e_priv[32];
    uint8_t  e_pub[32];
    uint8_t  re_pub[32];
    uint8_t  test_e_priv[32];
} exsc_noise_hs_t;

typedef struct {
    uint8_t  initialized;
    uint8_t  pad[7];
    uint64_t highest;
    uint64_t bitmap_lo; /* offsets 0..63  from highest (bit 0 == highest) */
    uint64_t bitmap_hi; /* offsets 64..127 from highest */
} exsc_noise_replay_t;

typedef struct {
    uint8_t  key[32];
    uint64_t next_nonce;
    uint32_t epoch;
    uint8_t  has_candidate;
    uint8_t  pad[3];
    uint32_t cand_epoch;
    uint32_t pad2;
    uint8_t  cand_key[32];
    exsc_noise_replay_t replay;
} exsc_noise_dir_t;

typedef struct {
    uint64_t magic;
    uint32_t role;
    uint32_t wire_session_id;
    uint64_t init_to_resp_sid;
    uint64_t resp_to_init_sid;
    uint8_t  handshake_hash[32];
    uint8_t  session_id[32];
    exsc_noise_dir_t send;
    exsc_noise_dir_t recv;
} exsc_noise_session_t;

/* Compile-time size bounds so Exsecutor stack buffers can hold structs safely. */
#define EXSC_NOISE_HS_BUF_SIZE      512
#define EXSC_NOISE_SESS_BUF_SIZE    512

/* ---- Handshake API ---- */

uint64_t exsc_noise_kk_init(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    uint64_t role,
    const unsigned char *local_s_priv32,
    const unsigned char *remote_s_pub32,
    const unsigned char *prologue,
    uint64_t prologue_len);

#ifdef EXSC_NOISE_TEST_HOOKS
/* TEST-ONLY: inject deterministic 32-byte ephemeral private key before writing
 * message 1 (initiator) or message 2 (responder). Never compiled in production. */
uint64_t exsc_noise_kk_set_ephemeral_for_test(
    exsc_noise_hs_t *hs,
    const unsigned char *ephemeral_priv32);
#endif

uint64_t exsc_noise_kk_write_message(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *payload,
    uint64_t payload_len,
    unsigned char *msg_out,
    uint64_t msg_cap,
    uint64_t *msg_len_out);

uint64_t exsc_noise_kk_read_message(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    const unsigned char *msg,
    uint64_t msg_len,
    unsigned char *payload_out,
    uint64_t payload_cap,
    uint64_t *payload_len_out);

uint64_t exsc_noise_kk_split(
    unsigned char *cap,
    exsc_noise_hs_t *hs,
    exsc_noise_session_t *sess_out);

void exsc_noise_hs_destroy(exsc_noise_hs_t *hs);
void exsc_noise_session_destroy(exsc_noise_session_t *sess);

/* ---- Raw Noise Transport API (exact Noise spec / Python noiseprotocol interop) ---- */

uint64_t exsc_noise_transport_encrypt_raw(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pt,
    uint64_t pt_len,
    unsigned char *ct_out,
    uint64_t ct_cap,
    uint64_t *ct_len_out);

uint64_t exsc_noise_transport_decrypt_raw(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *ct,
    uint64_t ct_len,
    unsigned char *pt_out,
    uint64_t pt_cap,
    uint64_t *pt_len_out);

uint64_t exsc_noise_session_rekey_raw_send(unsigned char *cap, exsc_noise_session_t *sess);
uint64_t exsc_noise_session_rekey_raw_recv(unsigned char *cap, exsc_noise_session_t *sess);

/* ---- Framed UDP-Safe Transport API (explicit nonces, replay window, epochs, commit-after-auth) ---- */

uint64_t exsc_noise_packet_seal(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pt,
    uint64_t pt_len,
    unsigned char *pkt_out,
    uint64_t pkt_cap,
    uint64_t *pkt_len_out);

uint64_t exsc_noise_packet_open(
    unsigned char *cap,
    exsc_noise_session_t *sess,
    const unsigned char *pkt,
    uint64_t pkt_len,
    unsigned char *pt_out,
    uint64_t pt_cap,
    uint64_t *pt_len_out);

uint64_t exsc_noise_session_rekey_send(unsigned char *cap, exsc_noise_session_t *sess);
uint64_t exsc_noise_session_stage_recv_rekey(unsigned char *cap, exsc_noise_session_t *sess);

/* ---- Flat C ABI wrappers for Exsecutor externus("C") (fixed-size byte buffers) ---- */

uint64_t exsc_noise_abi_init(
    unsigned char *cap, unsigned char *hs_buf, uint64_t role,
    unsigned char *local_s_priv32, unsigned char *remote_s_pub32);

uint64_t exsc_noise_abi_write_msg(
    unsigned char *cap, unsigned char *hs_buf,
    unsigned char *payload, uint64_t payload_len,
    unsigned char *msg_out, uint64_t msg_cap, uint64_t *msg_len_out);

uint64_t exsc_noise_abi_read_msg(
    unsigned char *cap, unsigned char *hs_buf,
    unsigned char *msg, uint64_t msg_len,
    unsigned char *payload_out, uint64_t payload_cap, uint64_t *payload_len_out);

uint64_t exsc_noise_abi_split(
    unsigned char *cap, unsigned char *hs_buf, unsigned char *sess_buf);

uint64_t exsc_noise_abi_seal(
    unsigned char *cap, unsigned char *sess_buf,
    unsigned char *pt, uint64_t pt_len,
    unsigned char *pkt_out, uint64_t pkt_cap, uint64_t *pkt_len_out);

uint64_t exsc_noise_abi_open(
    unsigned char *cap, unsigned char *sess_buf,
    unsigned char *pkt, uint64_t pkt_len,
    unsigned char *pt_out, uint64_t pt_cap, uint64_t *pt_len_out);

uint64_t exsc_noise_abi_rekey_send(unsigned char *cap, unsigned char *sess_buf);
uint64_t exsc_noise_abi_stage_recv_rekey(unsigned char *cap, unsigned char *sess_buf);
uint64_t exsc_noise_abi_get_session_id(unsigned char *sess_buf, unsigned char *sid_out32);
uint64_t exsc_noise_abi_get_epoch_recv(unsigned char *sess_buf);
uint64_t exsc_noise_abi_destroy_hs(unsigned char *hs_buf);
uint64_t exsc_noise_abi_destroy_sess(unsigned char *sess_buf);

#endif /* EXSC_NOISE_KK_H */
