/* examples/mesh/proba_control.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Phase 3 verification & adversarial red-team suite:
 *   1. Exsecutor mesh_control.exsc capability facade (exs_applica_regimen).
 *   2. Strict canonical JSON peer-map parser/serializer + fuzz/malformed suite.
 *   3. Canonical control protocol wire codec + anti-replay/anti-downgrade suite.
 *   4. Production keystore (0700/0600, O_NOFOLLOW, AEAD tamper, rotation, cleanse).
 *   5. StreamDB v3 crash-recovery & atomicity via examples/streamdb/lector_streamdb.exsc.
 *   6. SessionManager adversarial audit regressions (H1, H2, H3).
 *   7. Live 3-node loopback UDP mesh: bootstrap -> sync -> encrypted traffic ->
 *      durable peer revocation -> simulated crash & full disk restart ->
 *      fresh re-handshake & resumed traffic while revoked peer stays blocked.
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_crypto_openssl.h"
#include "exsc_noise_kk.h"
#include "exsc_mesh_net.h"
#include "exsc_mesh_session.h"
#include "exsc_mesh_worker.h"
#include "exsc_mesh_keystore.h"
#include "exsc_mesh_store.h"
#include "exsc_mesh_control.h"
#include "mesh_control.h"
#include "lector_streamdb.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

static void sleep_ms(long ms)
{
    struct timespec ts;
    ts.tv_sec = ms / 1000;
    ts.tv_nsec = (ms % 1000) * 1000000L;
    (void)nanosleep(&ts, NULL);
}

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "FATAL: exsrt_abortus(%u)\n", kind);
    abort();
}

static uint64_t g_checks = 0;
static uint64_t g_fails  = 0;

#define CHECK(cond, msg) do {     g_checks++;     if (!(cond)) {         fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg));         g_fails++;     } } while (0)

static void hex32(const uint8_t in[32], char out[65])
{
    static const char H[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < 32; i++) {
        out[i * 2]     = H[(in[i] >> 4) & 0x0FU];
        out[i * 2 + 1] = H[in[i] & 0x0FU];
    }
    out[64] = '\0';
}

static void rm_rf_dir(const char *dir)
{
    char cmd[512];
    (void)snprintf(cmd, sizeof(cmd), "%s/node.exsk", dir);      (void)unlink(cmd);
    (void)snprintf(cmd, sizeof(cmd), "%s/mesh.streamdb", dir);  (void)unlink(cmd);
    (void)snprintf(cmd, sizeof(cmd), "%s/link.exsk", dir);      (void)unlink(cmd);
    (void)snprintf(cmd, sizeof(cmd), "%s/link.streamdb", dir);  (void)unlink(cmd);
    (void)snprintf(cmd, sizeof(cmd), "%s/target.exsk", dir);    (void)unlink(cmd);
    (void)rmdir(dir);
}

/* ---- 1. Strict Canonical JSON Adversarial Suite ---- */
static void test_canonical_json(void)
{
    exsc_peermap_t *map = (exsc_peermap_t *)calloc(1, sizeof(*map));
    exsc_peermap_t *map2 = (exsc_peermap_t *)calloc(1, sizeof(*map2));
    char out1[2048], out2[2048];
    size_t len1 = 0, len2 = 0;

    const char *valid =
        "{\"version\":1,\"epoch\":7,\"peers\":["
        "{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\","
        "\"host\":\"127.0.0.1\",\"port\":51820,\"pinned\":true},"
        "{\"pubkey\":\"2222222222222222222222222222222222222222222222222222222222222222\","
        "\"host\":\"::1\",\"port\":51821,\"pinned\":false}],"
        "\"revoked\":[\"3333333333333333333333333333333333333333333333333333333333333333\"]}";

    CHECK(exsc_peermap_parse_json(valid, strlen(valid), map) == EXSC_CTRL_OK, "valid canonical json parses");
    CHECK(map->version == 1 && map->epoch == 7 && map->peer_count == 2 && map->revoked_count == 1, "parsed fields match");
    CHECK(map->peers[0].pinned == 1 && map->peers[1].pinned == 0, "pinned flags match");

    CHECK(exsc_peermap_to_json(map, out1, sizeof(out1), &len1) == EXSC_CTRL_OK, "serialize canonical json");
    CHECK(len1 == strlen(valid) && memcmp(out1, valid, len1) == 0, "canonical json byte-exact round-trip");
    CHECK(exsc_peermap_parse_json(out1, len1, map2) == EXSC_CTRL_OK, "re-parse canonical json");
    CHECK(exsc_peermap_to_json(map2, out2, sizeof(out2), &len2) == EXSC_CTRL_OK, "re-serialize canonical json");
    CHECK(len1 == len2 && memcmp(out1, out2, len1) == 0, "idempotent serialization");

    /* Duplicate key in root */
    {
        const char *dup = "{\"version\":1,\"version\":1,\"epoch\":1,\"peers\":[]}";
        CHECK(exsc_peermap_parse_json(dup, strlen(dup), map) == EXSC_CTRL_ERR_DUP_KEY, "reject duplicate root key");
    }
    /* Duplicate key in peer object */
    {
        const char *dup = "{\"version\":1,\"epoch\":1,\"peers\":[{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\",\"host\":\"127.0.0.2\",\"port\":51820}]}";
        CHECK(exsc_peermap_parse_json(dup, strlen(dup), map) == EXSC_CTRL_ERR_DUP_KEY, "reject duplicate peer key");
    }
    /* Duplicate peer pubkey in peers array */
    {
        const char *dup = "{\"version\":1,\"epoch\":1,\"peers\":["
            "{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\",\"port\":51820},"
            "{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\",\"port\":51821}]}";
        CHECK(exsc_peermap_parse_json(dup, strlen(dup), map) == EXSC_CTRL_ERR_DUP_KEY, "reject duplicate peer pubkey");
    }
    /* Unknown key */
    {
        const char *unk = "{\"version\":1,\"epoch\":1,\"peers\":[],\"extra\":1}";
        CHECK(exsc_peermap_parse_json(unk, strlen(unk), map) == EXSC_CTRL_ERR_SCHEMA, "reject unknown root key");
    }
    /* Unknown version */
    {
        const char *ver = "{\"version\":2,\"epoch\":1,\"peers\":[]}";
        CHECK(exsc_peermap_parse_json(ver, strlen(ver), map) == EXSC_CTRL_ERR_VERSION, "reject unknown version");
    }
    /* Trailing junk */
    {
        const char *junk = "{\"version\":1,\"epoch\":1,\"peers\":[]} trailing";
        CHECK(exsc_peermap_parse_json(junk, strlen(junk), map) == EXSC_CTRL_ERR_FORMAT, "reject trailing junk");
    }
    /* DNS hostname MUST be rejected (numeric-only policy) */
    {
        const char *dns = "{\"version\":1,\"epoch\":1,\"peers\":[{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"mesh.example.com\",\"port\":51820}]}";
        CHECK(exsc_peermap_parse_json(dns, strlen(dns), map) == EXSC_CTRL_ERR_ADDR, "reject DNS hostname in peer map");
    }
    /* Port 0 and Port 65536 rejected */
    {
        const char *p0 = "{\"version\":1,\"epoch\":1,\"peers\":[{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\",\"port\":0}]}";
        const char *p65 = "{\"version\":1,\"epoch\":1,\"peers\":[{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\",\"port\":65536}]}";
        CHECK(exsc_peermap_parse_json(p0, strlen(p0), map) == EXSC_CTRL_ERR_ADDR, "reject port 0");
        CHECK(exsc_peermap_parse_json(p65, strlen(p65), map) == EXSC_CTRL_ERR_ADDR, "reject port 65536");
    }
    /* Invalid UTF-8: overlong, surrogate, embedded NUL */
    {
        const char overlong[] = { '{', '"', (char)0xC0, (char)0xAF, '"', ':', '1', '}' };
        const char surrogate[] = { '{', '"', (char)0xED, (char)0xA0, (char)0x80, '"', ':', '1', '}' };
        const char nul_in[] = { '{', '"', 'a', '\0', '"', ':', '1', '}' };
        CHECK(exsc_peermap_parse_json(overlong, sizeof(overlong), map) == EXSC_CTRL_ERR_UTF8, "reject overlong UTF-8");
        CHECK(exsc_peermap_parse_json(surrogate, sizeof(surrogate), map) == EXSC_CTRL_ERR_UTF8, "reject UTF-16 surrogate");
        CHECK(exsc_peermap_parse_json(nul_in, sizeof(nul_in), map) == EXSC_CTRL_ERR_UTF8, "reject embedded NUL");
    }
    /* Leading zero, float, negative, escape injection, oversized */
    {
        const char *lz = "{\"version\":01,\"epoch\":1,\"peers\":[]}";
        const char *fl = "{\"version\":1,\"epoch\":1.5,\"peers\":[]}";
        const char *neg = "{\"version\":1,\"epoch\":-1,\"peers\":[]}";
        const char *esc = "{\"version\":1,\"epoch\":1,\"peers\":[{\"pubkey\":\"1111111111111111111111111111111111111111111111111111111111111111\",\"host\":\"127.0.0.1\\n\",\"port\":51820}]}";
        CHECK(exsc_peermap_parse_json(lz, strlen(lz), map) == EXSC_CTRL_ERR_FORMAT, "reject leading zero");
        CHECK(exsc_peermap_parse_json(fl, strlen(fl), map) == EXSC_CTRL_ERR_FORMAT, "reject float epoch");
        CHECK(exsc_peermap_parse_json(neg, strlen(neg), map) == EXSC_CTRL_ERR_FORMAT, "reject negative epoch");
        CHECK(exsc_peermap_parse_json(esc, strlen(esc), map) == EXSC_CTRL_ERR_FORMAT, "reject backslash escape");
        CHECK(exsc_peermap_parse_json(valid, EXSC_CTRL_MAX_JSON_LEN + 1U, map) == EXSC_CTRL_ERR_BOUNDS, "reject oversized json");
    }

    free(map);
    free(map2);
}

/* ---- 2. Control Wire Codec Adversarial Suite ---- */
static void test_control_codec(void)
{
    uint8_t buf[512];
    size_t flen = 0;
    exsc_ctrl_msg_t *msg = (exsc_ctrl_msg_t *)calloc(1, sizeof(*msg));
    exsc_endpoint_t ep;
    uint8_t pub[32];
    memset(pub, 0xAB, sizeof(pub));

    CHECK(exsc_addr_parse("127.0.0.1", 9, 52000, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep) == EXSC_MESH_OK, "parse ep");

    /* Announce round-trip */
    CHECK(exsc_ctrl_encode_announce(5, 1, 2, 3, &ep, buf, sizeof(buf), &flen) == EXSC_CTRL_OK, "encode announce");
    CHECK(exsc_ctrl_is_control_frame(buf, flen), "detect control magic");
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_OK, "decode announce");
    CHECK(msg->msg_type == EXSC_CTRL_MSG_BOOTSTRAP_ANNOUNCE && msg->epoch == 5 && msg->restart_gen == 2 && msg->u.announce.key_generation == 3, "announce fields");

    /* Revoke round-trip */
    CHECK(exsc_ctrl_encode_revoke(6, 2, 2, pub, 6, 42, buf, sizeof(buf), &flen) == EXSC_CTRL_OK, "encode revoke");
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_OK, "decode revoke");
    CHECK(msg->msg_type == EXSC_CTRL_MSG_PEER_REVOKE && memcmp(msg->u.revoke.target_pub, pub, 32) == 0 && msg->u.revoke.reason_code == 42, "revoke fields");

    /* Heartbeat round-trip */
    CHECK(exsc_ctrl_encode_heartbeat(6, 3, 2, 123456, 3, 1, buf, sizeof(buf), &flen) == EXSC_CTRL_OK, "encode heartbeat");
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_OK, "decode heartbeat");
    CHECK(msg->msg_type == EXSC_CTRL_MSG_HEARTBEAT && msg->u.heartbeat.uptime_ms == 123456, "heartbeat fields");

    /* Malformed: trailing byte, truncated, wrong version, non-zero flags, unknown type, bad magic */
    buf[flen] = 0x99;
    CHECK(exsc_ctrl_decode(buf, flen + 1, msg) == EXSC_CTRL_ERR_FORMAT, "reject trailing byte in control frame");
    CHECK(exsc_ctrl_decode(buf, flen - 1, msg) == EXSC_CTRL_ERR_FORMAT, "reject truncated control frame");
    buf[4] = 99;
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_ERR_VERSION, "reject unknown control version");
    buf[4] = EXSC_CTRL_PROTO_VERSION;
    buf[6] = 1;
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_ERR_FORMAT, "reject non-zero flags");
    buf[6] = 0;
    buf[5] = 0xFE;
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_ERR_FORMAT, "reject unknown msg_type");
    buf[0] = 'X';
    CHECK(exsc_ctrl_decode(buf, flen, msg) == EXSC_CTRL_ERR_FORMAT, "reject bad magic");

    free(msg);
}

/* ---- 3. Production Keystore Adversarial Suite ---- */
static void test_keystore_adversarial(unsigned char *cap)
{
    char dir[256], key_path[320], link_path[320], link_dir[320];
    uint8_t kek[32], wrong_kek[32];
    exsc_mesh_key_t k1, k2;
    struct stat st;
    uint8_t raw[EXSC_KEYSTORE_FILE_SIZE];
    int fd;

    (void)snprintf(dir, sizeof(dir), "/tmp/exsc_ks_test_%lu", (unsigned long)getpid());
    (void)snprintf(key_path, sizeof(key_path), "%s/node.exsk", dir);
    (void)snprintf(link_path, sizeof(link_path), "%s/link.exsk", dir);
    (void)snprintf(link_dir, sizeof(link_dir), "/tmp/exsc_ks_link_%lu", (unsigned long)getpid());
    rm_rf_dir(dir);
    (void)unlink(link_dir);

    memset(kek, 0x5A, sizeof(kek));
    memset(wrong_kek, 0x5B, sizeof(wrong_kek));

    CHECK(exsc_keystore_ensure_dir(dir) == EXSC_KS_OK, "create 0700 keystore dir");
    CHECK(exsc_keystore_generate(cap, 1, &k1) == EXSC_KS_OK, "generate X25519 keypair");
    CHECK(exsc_keystore_save_atomic(cap, dir, key_path, kek, &k1) == EXSC_KS_OK, "atomic save 0600 keystore");

    CHECK(lstat(key_path, &st) == 0 && (st.st_mode & 0777U) == 0600U, "keystore file mode is strictly 0600");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_OK, "load keystore with valid KEK");
    CHECK(memcmp(k1.priv_key, k2.priv_key, 32) == 0 && memcmp(k1.pub_key, k2.pub_key, 32) == 0 && k2.generation == 1, "loaded key matches");

    /* Wrong KEK */
    CHECK(exsc_keystore_load(cap, dir, key_path, wrong_kek, &k2) == EXSC_KS_ERR_AUTH, "reject wrong KEK");

    /* Bad file permissions: 0644, 0660, 0604 */
    CHECK(chmod(key_path, 0644) == 0, "chmod 0644");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_PERM, "reject 0644 key file");
    CHECK(chmod(key_path, 0660) == 0, "chmod 0660");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_PERM, "reject 0660 key file");
    CHECK(chmod(key_path, 0604) == 0, "chmod 0604");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_PERM, "reject 0604 key file");
    CHECK(chmod(key_path, 0600) == 0, "restore 0600");

    /* Bad directory permissions: 0755, 0770 */
    CHECK(chmod(dir, 0755) == 0, "chmod dir 0755");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_PERM, "reject 0755 key dir");
    CHECK(chmod(dir, 0770) == 0, "chmod dir 0770");
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_PERM, "reject 0770 key dir");
    CHECK(chmod(dir, 0700) == 0, "restore dir 0700");

    /* Symlink key file & symlink directory attacks */
    CHECK(symlink(key_path, link_path) == 0, "create key symlink");
    CHECK(exsc_keystore_load(cap, dir, link_path, kek, &k2) == EXSC_KS_ERR_SYMLINK, "reject symlink key file (O_NOFOLLOW)");
    CHECK(exsc_keystore_save_atomic(cap, dir, link_path, kek, &k1) == EXSC_KS_ERR_SYMLINK, "refuse atomic save over symlink");
    CHECK(symlink(dir, link_dir) == 0, "create dir symlink");
    CHECK(exsc_keystore_load(cap, link_dir, key_path, kek, &k2) == EXSC_KS_ERR_SYMLINK, "reject symlink key dir");
    (void)unlink(link_dir);
    (void)unlink(link_path);

    /* Tampered ciphertext, tampered AAD (generation & pubkey), truncated file */
    fd = open(key_path, O_RDONLY);
    CHECK(fd >= 0 && read(fd, raw, sizeof(raw)) == (ssize_t)sizeof(raw), "read raw keystore");
    if (fd >= 0) close(fd);

    /* Flip ciphertext byte */
    raw[80] ^= 0x01;
    fd = open(key_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) { (void)write(fd, raw, sizeof(raw)); close(fd); }
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_AUTH, "reject tampered ciphertext");
    raw[80] ^= 0x01;

    /* Flip AAD (generation byte) */
    raw[8] ^= 0x01;
    fd = open(key_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) { (void)write(fd, raw, sizeof(raw)); close(fd); }
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_AUTH, "reject tampered AAD generation");
    raw[8] ^= 0x01;

    /* Truncated file */
    fd = open(key_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) { (void)write(fd, raw, 64); close(fd); }
    CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_ERR_FORMAT, "reject truncated keystore");

    /* Restore and test atomic rotation + zeroization */
    CHECK(exsc_keystore_save_atomic(cap, dir, key_path, kek, &k1) == EXSC_KS_OK, "restore valid keystore");
    {
        uint8_t old_pub[32];
        memcpy(old_pub, k1.pub_key, 32);
        CHECK(exsc_keystore_rotate(cap, dir, key_path, kek, &k1) == EXSC_KS_OK, "atomic key rotation");
        CHECK(k1.generation == 2 && memcmp(old_pub, k1.pub_key, 32) != 0, "rotated key has gen 2 and new pubkey");
        CHECK(exsc_keystore_load(cap, dir, key_path, kek, &k2) == EXSC_KS_OK && k2.generation == 2 && memcmp(k1.pub_key, k2.pub_key, 32) == 0, "reloaded rotated key matches");
    }

    /* Verify zeroization */
    exsc_mesh_key_destroy(&k1);
    exsc_mesh_key_destroy(&k2);
    {
        uint8_t zeros[32];
        memset(zeros, 0, sizeof(zeros));
        CHECK(memcmp(k1.priv_key, zeros, 32) == 0 && k1.magic == 0, "OPENSSL_cleanse zeroized key");
    }

    rm_rf_dir(dir);
}

/* ---- 4. StreamDB v3 Crash-Recovery & Atomicity Suite ---- */
static void test_streamdb_crash_recovery(void)
{
    char dir[256], db_path[320], link_path[320];
    exsc_mesh_state_t *st = (exsc_mesh_state_t *)calloc(1, sizeof(*st));
    exsc_mesh_state_t *loaded = (exsc_mesh_state_t *)calloc(1, sizeof(*loaded));
    uint8_t local_pub[32], p1[32], p2[32];
    exsc_endpoint_t ep1, ep2;
    uint64_t slot = 999;
    struct stat sb;
    uint8_t *raw;
    int fd;
    uint32_t i;

    (void)snprintf(dir, sizeof(dir), "/tmp/exsc_sdb_test_%lu", (unsigned long)getpid());
    (void)snprintf(db_path, sizeof(db_path), "%s/mesh.streamdb", dir);
    (void)snprintf(link_path, sizeof(link_path), "%s/link.streamdb", dir);
    rm_rf_dir(dir);
    CHECK(exsc_keystore_ensure_dir(dir) == EXSC_KS_OK, "create streamdb test dir");

    memset(local_pub, 0x10, 32);
    memset(p1, 0x21, 32);
    memset(p2, 0x32, 32);
    CHECK(exsc_addr_parse("127.0.0.1", 9, 45001, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep1) == EXSC_MESH_OK, "ep1");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 45002, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep2) == EXSC_MESH_OK, "ep2");

    /* Commit #1 (slot 0) */
    exsc_mesh_state_init(st, local_pub, 1);
    st->restart_generation = 1;
    st->peer_map_epoch = 10;
    CHECK(exsc_mesh_state_upsert_peer(st, p1, &ep1, 0, 10) == EXSC_STORE_OK, "upsert p1");
    CHECK(exsc_mesh_store_commit(dir, db_path, st) == EXSC_STORE_OK, "commit #1");
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_OK, "load commit #1 via lector_streamdb.exsc");
    CHECK(slot == 0 && loaded->peer_count == 1 && loaded->peer_map_epoch == 10, "commit #1 verified in slot 0");

    /* Commit #2 (dual-slot append into slot 128) */
    st->peer_map_epoch = 11;
    CHECK(exsc_mesh_state_upsert_peer(st, p2, &ep2, 1, 11) == EXSC_STORE_OK, "upsert p2");
    CHECK(exsc_mesh_store_commit(dir, db_path, st) == EXSC_STORE_OK, "commit #2 dual-slot append");
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_OK, "load commit #2 via lector_streamdb.exsc");
    CHECK(slot == 128 && loaded->peer_count == 2 && loaded->peer_map_epoch == 11, "commit #2 verified in slot 128");

    /* Crash simulation A: corrupt newer header slot (slot 128) -> automatic fallback to slot 0! */
    CHECK(stat(db_path, &sb) == 0, "stat db");
    raw = (uint8_t *)calloc(1, (size_t)sb.st_size);
    fd = open(db_path, O_RDONLY);
    CHECK(fd >= 0 && read(fd, raw, (size_t)sb.st_size) == sb.st_size, "read raw db");
    if (fd >= 0) close(fd);

    raw[128 + 10] ^= 0xFF; /* flip byte in slot 1 */
    fd = open(db_path, O_WRONLY);
    if (fd >= 0) { (void)write(fd, raw, (size_t)sb.st_size); close(fd); }
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_OK, "lector_streamdb falls back to slot 0 on torn slot 1");
    CHECK(slot == 0 && loaded->peer_count == 1 && loaded->peer_map_epoch == 10, "recovered commit #1 cleanly");
    raw[128 + 10] ^= 0xFF; /* restore slot 1 */

    /* Crash simulation B: truncated tail (mid-commit-2) -> automatic fallback to slot 0! */
    fd = open(db_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) { (void)write(fd, raw, (size_t)sb.st_size - 40); close(fd); }
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_OK, "lector_streamdb falls back to slot 0 on truncated tail");
    CHECK(slot == 0 && loaded->peer_count == 1 && loaded->peer_map_epoch == 10, "recovered commit #1 after tail truncation");

    /* Crash simulation C: flip a payload byte inside commit #2's document -> CRC-32 catches it */
    fd = open(db_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) {
        uint8_t *tampered = (uint8_t *)malloc((size_t)sb.st_size);
        memcpy(tampered, raw, (size_t)sb.st_size);
        /* Flip byte in commit #1's data area (offset 264 = first doc payload) and corrupt slot 1 */
        tampered[264] ^= 0x01;
        tampered[128 + 4] ^= 0xFF;
        (void)write(fd, tampered, (size_t)sb.st_size);
        free(tampered);
        close(fd);
    }
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_ERR_CORRUPT, "lector_streamdb CRC32 rejects flipped payload byte");

    /* Crash simulation D: corrupt BOTH header slots -> clean refusal */
    raw[10] ^= 0xFF;
    raw[128 + 10] ^= 0xFF;
    fd = open(db_path, O_WRONLY | O_TRUNC);
    if (fd >= 0) { (void)write(fd, raw, (size_t)sb.st_size); close(fd); }
    CHECK(exsc_mesh_store_load(db_path, loaded, &slot) == EXSC_STORE_ERR_CORRUPT, "reject when both header slots corrupted");
    free(raw);

    /* Symlink refusal */
    CHECK(exsc_mesh_store_compact(dir, db_path, st) == EXSC_STORE_OK, "atomic compact recovery");
    CHECK(symlink(db_path, link_path) == 0, "create db symlink");
    CHECK(exsc_mesh_store_load(link_path, loaded, NULL) == EXSC_STORE_ERR_SYMLINK, "reject symlink streamdb");
    (void)unlink(link_path);

    /* Monotonic revocation + automatic compaction stress (60 commits crossing 64 KiB) */
    CHECK(exsc_mesh_state_revoke_peer(st, p2, 12, 99) == EXSC_STORE_OK, "revoke p2 in state");
    CHECK(exsc_mesh_state_upsert_peer(st, p2, &ep2, 0, 13) == EXSC_STORE_ERR_REVOKED, "monotonic revocation blocks resurrection");
    for (i = 0; i < 60; i++) {
        st->peer_map_epoch += 1;
        CHECK(exsc_mesh_store_commit(dir, db_path, st) == EXSC_STORE_OK, "commit loop (triggers automatic atomic compaction)");
    }
    CHECK(exsc_mesh_store_load(db_path, loaded, NULL) == EXSC_STORE_OK, "load after automatic compaction");
    CHECK(loaded->peer_count == 1 && loaded->revoked_count == 1 && exsc_mesh_state_is_revoked(loaded, p2), "compacted state preserves active peers & tombstones");

    free(st);
    free(loaded);
    rm_rf_dir(dir);
}

/* ---- 5. SessionManager Adversarial Audit Regressions (H1, H2, H3) ---- */
static void test_session_audit_hardening(unsigned char *cap)
{
    exsc_session_mgr_t *alice = (exsc_session_mgr_t *)calloc(1, sizeof(*alice));
    exsc_session_mgr_t *bob   = (exsc_session_mgr_t *)calloc(1, sizeof(*bob));
    exsc_mesh_out_pkt_t *hs1  = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*hs1));
    exsc_mesh_out_pkt_t *hs2  = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*hs2));
    exsc_mesh_out_pkt_t *pkt  = (exsc_mesh_out_pkt_t *)calloc(1, sizeof(*pkt));
    uint8_t a_priv[32], b_priv[32], pt_buf[128];
    exsc_endpoint_t ep_a, ep_b, ep_spoof;
    exsc_recv_kind_t kind = EXSC_RECV_NONE;
    uint32_t pidx = 0;
    size_t pt_len = 0;
    uint64_t now = 1000000000ULL;

    CHECK(exsc_crypto_random_bytes(cap, a_priv, 32) == EXSC_CRYPTO_OK, "a_priv");
    CHECK(exsc_crypto_random_bytes(cap, b_priv, 32) == EXSC_CRYPTO_OK, "b_priv");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 41001, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_a) == EXSC_MESH_OK, "ep_a");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 41002, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_b) == EXSC_MESH_OK, "ep_b");
    CHECK(exsc_addr_parse("127.0.0.1", 9, 49999, EXSC_ADDR_POLICY_NUMERIC_ONLY, 0, &ep_spoof) == EXSC_MESH_OK, "ep_spoof");

    CHECK(exsc_session_mgr_init(alice, cap, a_priv, NULL) == EXSC_MESH_OK, "alice init");
    CHECK(exsc_session_mgr_init(bob, cap, b_priv, NULL) == EXSC_MESH_OK, "bob init");
    /* Pin Bob's endpoint on Alice for H2 & H3 tests */
    CHECK(exsc_session_mgr_add_peer(alice, bob->local_s_pub, &ep_b, 1, NULL) == EXSC_MESH_OK, "alice adds pinned bob");
    CHECK(exsc_session_mgr_add_peer(bob, alice->local_s_pub, &ep_a, 0, NULL) == EXSC_MESH_OK, "bob adds alice");

    /* Alice initiates -> Bob responds */
    CHECK(exsc_session_mgr_initiate(alice, bob->local_s_pub, now, hs1) == EXSC_MESH_OK, "alice initiate");
    CHECK(exsc_session_mgr_recv(bob, &ep_a, hs1->data, hs1->len, now, &kind, &pidx, NULL, 0, NULL, hs2) == EXSC_MESH_OK && kind == EXSC_RECV_HANDSHAKE_REPLY, "bob accepts hs1");

    /* H2 regression: attacker forwards Bob's HS_RESP from spoofed endpoint -> MUST reject AND NOT wedge Alice's peer->hs! */
    CHECK(exsc_session_mgr_recv(alice, &ep_spoof, hs2->data, hs2->len, now, &kind, &pidx, NULL, 0, NULL, NULL) == EXSC_MESH_ERR_ENDPOINT_PINNED, "H2: spoofed HS_RESP rejected by pin");
    /* Legitimate HS_RESP from pinned ep_b MUST still succeed! */
    CHECK(exsc_session_mgr_recv(alice, &ep_b, hs2->data, hs2->len, now, &kind, &pidx, NULL, 0, NULL, NULL) == EXSC_MESH_OK && kind == EXSC_RECV_HANDSHAKE_COMPLETE, "H2: legitimate HS_RESP still completes (not wedged)");

    /* H1 regression: attacker replays captured hs1 to Bob TWICE -> Bob MUST reject with REPLAY and NOT evict active session! */
    CHECK(exsc_session_mgr_recv(bob, &ep_a, hs1->data, hs1->len, now + 1000, &kind, &pidx, NULL, 0, NULL, hs2) == EXSC_MESH_ERR_REPLAY, "H1: first replayed HS_INIT rejected");
    CHECK(exsc_session_mgr_recv(bob, &ep_a, hs1->data, hs1->len, now + 2000, &kind, &pidx, NULL, 0, NULL, hs2) == EXSC_MESH_ERR_REPLAY, "H1: second replayed HS_INIT rejected");

    /* Active session Alice -> Bob still works cleanly! */
    CHECK(exsc_session_mgr_send(alice, bob->local_s_pub, (const uint8_t *)"alive", 5, now + 3000, pkt) == EXSC_MESH_OK, "H1: alice sends on active session");
    CHECK(exsc_session_mgr_recv(bob, &ep_a, pkt->data, pkt->len, now + 3000, &kind, &pidx, pt_buf, sizeof(pt_buf), &pt_len, NULL) == EXSC_MESH_OK && kind == EXSC_RECV_DATA && pt_len == 5 && memcmp(pt_buf, "alive", 5) == 0, "H1: bob active session intact after HS_INIT replay");

    /* H3 regression: Bob sends transport pkt; attacker forwards it from ep_spoof -> rejected WITHOUT advancing replay window! */
    CHECK(exsc_session_mgr_send(bob, alice->local_s_pub, (const uint8_t *)"pin-ok", 6, now + 4000, pkt) == EXSC_MESH_OK, "H3: bob sends transport");
    CHECK(exsc_session_mgr_recv(alice, &ep_spoof, pkt->data, pkt->len, now + 4000, &kind, &pidx, pt_buf, sizeof(pt_buf), &pt_len, NULL) == EXSC_MESH_ERR_ENDPOINT_PINNED, "H3: spoofed transport rejected by pin");
    /* Legitimate delivery from pinned ep_b MUST still decrypt (replay window was NOT advanced)! */
    CHECK(exsc_session_mgr_recv(alice, &ep_b, pkt->data, pkt->len, now + 4000, &kind, &pidx, pt_buf, sizeof(pt_buf), &pt_len, NULL) == EXSC_MESH_OK && kind == EXSC_RECV_DATA && pt_len == 6 && memcmp(pt_buf, "pin-ok", 6) == 0, "H3: legitimate transport still decrypts after spoofed pin drop");

    exsc_session_mgr_destroy(alice);
    exsc_session_mgr_destroy(bob);
    OPENSSL_cleanse(a_priv, 32);
    OPENSSL_cleanse(b_priv, 32);
    free(alice); free(bob); free(hs1); free(hs2); free(pkt);
}

/* ---- 6. Live 3-Node Loopback UDP Mesh + Durable Revocation + Crash & Full Restart ---- */
static void test_three_node_persistent_mesh(unsigned char *cap)
{
    char dir_a[256], dir_b[256], dir_c[256];
    uint8_t kek_a[32], kek_b[32], kek_c[32];
    exsc_endpoint_t bind_lo;
    exsc_mesh_node_t *alice = (exsc_mesh_node_t *)calloc(1, sizeof(*alice));
    exsc_mesh_node_t *bob   = (exsc_mesh_node_t *)calloc(1, sizeof(*bob));
    exsc_mesh_node_t *carol = (exsc_mesh_node_t *)calloc(1, sizeof(*carol));
    exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
    char json_buf[2048];
    char ha[65], hb[65], hc[65];
    uint8_t frame[512];
    size_t flen = 0;
    exsc_endpoint_t ep_a, ep_b, ep_c;
    uint32_t sid_before = 0, sid_after = 0;
    int tries;

    (void)snprintf(dir_a, sizeof(dir_a), "/tmp/exsc_nodeA_%lu", (unsigned long)getpid());
    (void)snprintf(dir_b, sizeof(dir_b), "/tmp/exsc_nodeB_%lu", (unsigned long)getpid());
    (void)snprintf(dir_c, sizeof(dir_c), "/tmp/exsc_nodeC_%lu", (unsigned long)getpid());
    rm_rf_dir(dir_a); rm_rf_dir(dir_b); rm_rf_dir(dir_c);

    memset(kek_a, 0xA1, 32);
    memset(kek_b, 0xB2, 32);
    memset(kek_c, 0xC3, 32);

    CHECK(exsc_addr_parse("127.0.0.1", 9, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY, EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &bind_lo) == EXSC_MESH_OK, "ephemeral bind ep");

    /* Boot all 3 nodes from scratch (creates 0700 dirs, 0600 encrypted keystores, StreamDB v3) */
    CHECK(exsc_mesh_node_start_from_disk(alice, cap, dir_a, kek_a, 1, &bind_lo, NULL) == EXSC_CTRL_OK, "start alice from disk");
    CHECK(exsc_mesh_node_start_from_disk(bob,   cap, dir_b, kek_b, 1, &bind_lo, NULL) == EXSC_CTRL_OK, "start bob from disk");
    CHECK(exsc_mesh_node_start_from_disk(carol, cap, dir_c, kek_c, 1, &bind_lo, NULL) == EXSC_CTRL_OK, "start carol from disk");
    CHECK(alice->state.restart_generation == 1 && bob->state.restart_generation == 1 && carol->state.restart_generation == 1, "initial restart_generation == 1");

    ep_a = exsc_mesh_worker_local_endpoint(&alice->worker);
    ep_b = exsc_mesh_worker_local_endpoint(&bob->worker);
    ep_c = exsc_mesh_worker_local_endpoint(&carol->worker);

    hex32(alice->key.pub_key, ha);
    hex32(bob->key.pub_key, hb);
    hex32(carol->key.pub_key, hc);

    /* Bootstrap all 3 nodes via strict canonical JSON peer map (epoch 1) */
    (void)snprintf(json_buf, sizeof(json_buf),
        "{\"version\":1,\"epoch\":1,\"peers\":["
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false}],"
        "\"revoked\":[]}",
        ha, (unsigned)ep_a.port, hb, (unsigned)ep_b.port, hc, (unsigned)ep_c.port);

    CHECK(exsc_mesh_node_apply_peermap_json(alice, json_buf, strlen(json_buf)) == EXSC_CTRL_OK, "alice apply peermap");
    CHECK(exsc_mesh_node_apply_peermap_json(bob,   json_buf, strlen(json_buf)) == EXSC_CTRL_OK, "bob apply peermap");
    CHECK(exsc_mesh_node_apply_peermap_json(carol, json_buf, strlen(json_buf)) == EXSC_CTRL_OK, "carol apply peermap");

    /* Establish Noise_KK sessions: Alice <-> Bob, Alice <-> Carol */
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, bob->key.pub_key) == EXSC_MESH_OK, "alice init bob");
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, carol->key.pub_key) == EXSC_MESH_OK, "alice init carol");

    for (tries = 0; tries < 100; tries++) {
        exsc_peer_snapshot_t sb, sc;
        memset(&sb, 0, sizeof(sb)); memset(&sc, 0, sizeof(sc));
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb);
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, carol->key.pub_key, &sc);
        if (sb.state == EXSC_PEER_ESTABLISHED && sc.state == EXSC_PEER_ESTABLISHED) break;
        sleep_ms(10);
    }
    {
        exsc_peer_snapshot_t sb, sc;
        memset(&sb, 0, sizeof(sb)); memset(&sc, 0, sizeof(sc));
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb) == EXSC_MESH_OK && sb.state == EXSC_PEER_ESTABLISHED, "alice<->bob established");
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, carol->key.pub_key, &sc) == EXSC_MESH_OK && sc.state == EXSC_PEER_ESTABLISHED, "alice<->carol established");
    }

    /* Record Alice->Bob wire_session_id before crash/restart */
    pthread_mutex_lock(&alice->worker.mgr_lock);
    {
        int32_t idx = exsc_session_mgr_find_by_pubkey(&alice->mgr, bob->key.pub_key);
        if (idx >= 0) sid_before = alice->mgr.peers[idx].sess.wire_session_id;
    }
    pthread_mutex_unlock(&alice->worker.mgr_lock);

    /* Send authenticated BOOTSTRAP_ANNOUNCE from Alice -> Bob over encrypted UDP */
    CHECK(exsc_ctrl_encode_announce(1, 1, alice->state.restart_generation, alice->key.generation, &ep_a, frame, sizeof(frame), &flen) == EXSC_CTRL_OK, "encode alice announce");
    CHECK(exsc_mesh_node_send_control(alice, bob->key.pub_key, frame, flen) == EXSC_CTRL_OK, "send announce alice->bob");
    CHECK(exsc_mesh_worker_pop_rx(&bob->worker, rx, 2000) == EXSC_MESH_OK, "bob receives announce");
    CHECK(exsc_ctrl_is_control_frame(rx->data, rx->len), "bob detects control frame");
    CHECK(exsc_mesh_node_handle_control(bob, rx->peer_pub, rx->data, rx->len, NULL) == EXSC_CTRL_OK, "bob handles announce");
    /* Replay of same control frame MUST be rejected */
    CHECK(exsc_mesh_node_handle_control(bob, rx->peer_pub, rx->data, rx->len, NULL) == EXSC_CTRL_ERR_REPLAY, "bob rejects replayed control frame");

    /* Encrypted application traffic Alice <-> Carol works before revocation */
    CHECK(exsc_mesh_worker_enqueue_send(&carol->worker, alice->key.pub_key, (const uint8_t *)"hi-from-carol", 13) == EXSC_MESH_OK, "carol sends data");
    CHECK(exsc_mesh_worker_pop_rx(&alice->worker, rx, 2000) == EXSC_MESH_OK && rx->len == 13 && memcmp(rx->data, "hi-from-carol", 13) == 0, "alice receives carol data");

    /* DURABLE REVOCATION: Alice revokes Carol and broadcasts PEER_REVOKE to Bob */
    CHECK(exsc_mesh_node_revoke_peer_durable(alice, carol->key.pub_key, 7) == EXSC_CTRL_OK, "alice durably revokes carol");
    CHECK(exsc_ctrl_encode_revoke(alice->state.peer_map_epoch, 2, alice->state.restart_generation, carol->key.pub_key, alice->state.peer_map_epoch, 7, frame, sizeof(frame), &flen) == EXSC_CTRL_OK, "encode peer revoke");
    CHECK(exsc_mesh_node_send_control(alice, bob->key.pub_key, frame, flen) == EXSC_CTRL_OK, "alice sends PEER_REVOKE to bob");
    CHECK(exsc_mesh_worker_pop_rx(&bob->worker, rx, 2000) == EXSC_MESH_OK, "bob receives PEER_REVOKE");
    CHECK(exsc_mesh_node_handle_control(bob, rx->peer_pub, rx->data, rx->len, NULL) == EXSC_CTRL_OK, "bob applies durable PEER_REVOKE");
    CHECK(exsc_mesh_state_is_revoked(&bob->state, carol->key.pub_key), "carol revoked in bob streamdb state");

    /* Carol's packets to Alice are immediately dropped */
    CHECK(exsc_mesh_worker_enqueue_send(&carol->worker, alice->key.pub_key, (const uint8_t *)"ghost", 5) == EXSC_MESH_OK, "carol tries post-revoke send");
    CHECK(exsc_mesh_worker_pop_rx(&alice->worker, rx, 150) == EXSC_MESH_ERR_WOULD_BLOCK, "alice drops revoked carol packet");

    /* ---- SIMULATED CRASH & FULL RESTART FROM DISK (Alice & Bob) ---- */
    exsc_mesh_node_destroy(alice);
    exsc_mesh_node_destroy(bob);

    /* Restart Alice and Bob strictly from disk (create_if_missing = 0), bound to their saved ports */
    CHECK(exsc_mesh_node_start_from_disk(alice, cap, dir_a, kek_a, 0, &ep_a, NULL) == EXSC_CTRL_OK, "restart alice from disk (keystore + streamdb)");
    CHECK(exsc_mesh_node_start_from_disk(bob,   cap, dir_b, kek_b, 0, &ep_b, NULL) == EXSC_CTRL_OK, "restart bob from disk (keystore + streamdb)");
    CHECK(alice->state.restart_generation == 2 && bob->state.restart_generation == 2, "restart_generation bumped to 2");
    CHECK(exsc_mesh_state_is_revoked(&alice->state, carol->key.pub_key), "alice remembers carol revocation after restart");
    CHECK(exsc_mesh_state_is_revoked(&bob->state, carol->key.pub_key), "bob remembers carol revocation after restart");

    /* Re-establish fresh Noise_KK handshake between restarted Alice & Bob */
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, bob->key.pub_key) == EXSC_MESH_OK, "restarted alice re-initiates bob");
    for (tries = 0; tries < 100; tries++) {
        exsc_peer_snapshot_t sb;
        memset(&sb, 0, sizeof(sb));
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb);
        if (sb.state == EXSC_PEER_ESTABLISHED) break;
        sleep_ms(10);
    }
    {
        exsc_peer_snapshot_t sb;
        memset(&sb, 0, sizeof(sb));
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb) == EXSC_MESH_OK && sb.state == EXSC_PEER_ESTABLISHED, "restarted alice<->bob re-established");
    }

    pthread_mutex_lock(&alice->worker.mgr_lock);
    {
        int32_t idx = exsc_session_mgr_find_by_pubkey(&alice->mgr, bob->key.pub_key);
        if (idx >= 0) sid_after = alice->mgr.peers[idx].sess.wire_session_id;
    }
    pthread_mutex_unlock(&alice->worker.mgr_lock);
    CHECK(sid_after != 0 && sid_after != sid_before, "fresh Noise_KK wire_session_id after restart");

    /* Verify end-to-end encrypted traffic resumes after restart */
    CHECK(exsc_mesh_worker_enqueue_send(&alice->worker, bob->key.pub_key, (const uint8_t *)"post-restart-ok", 15) == EXSC_MESH_OK, "restarted alice sends to bob");
    CHECK(exsc_mesh_worker_pop_rx(&bob->worker, rx, 2000) == EXSC_MESH_OK && rx->len == 15 && memcmp(rx->data, "post-restart-ok", 15) == 0, "restarted bob receives encrypted traffic");

    /* Verify Carol STILL cannot reconnect or send traffic to restarted Alice */
    CHECK(exsc_mesh_worker_enqueue_init(&carol->worker, alice->key.pub_key) == EXSC_MESH_OK, "revoked carol tries re-handshake");
    sleep_ms(80);
    {
        uint64_t rev_drops = 0;
        pthread_mutex_lock(&alice->worker.mgr_lock);
        rev_drops = alice->mgr.revoked_drops;
        pthread_mutex_unlock(&alice->worker.mgr_lock);
        CHECK(rev_drops >= 1, "restarted alice dropped revoked carol handshake");
    }

    /* Stale epoch peer map rejected; higher-epoch peer map listing Carol STILL cannot resurrect Carol */
    CHECK(exsc_mesh_node_apply_peermap_json(alice, json_buf, strlen(json_buf)) == EXSC_CTRL_ERR_EPOCH_DOWNGRADE, "reject stale peer-map epoch");
    (void)snprintf(json_buf, sizeof(json_buf),
        "{\"version\":1,\"epoch\":99,\"peers\":["
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false}],"
        "\"revoked\":[]}",
        hb, (unsigned)ep_b.port, hc, (unsigned)ep_c.port);
    CHECK(exsc_mesh_node_apply_peermap_json(alice, json_buf, strlen(json_buf)) == EXSC_CTRL_OK, "apply epoch 99 peermap");
    CHECK(exsc_mesh_state_is_revoked(&alice->state, carol->key.pub_key), "monotonic revocation: carol NOT resurrected by epoch 99 snapshot");

    exsc_mesh_node_destroy(alice);
    exsc_mesh_node_destroy(bob);
    exsc_mesh_node_destroy(carol);
    free(alice); free(bob); free(carol); free(rx);
    rm_rf_dir(dir_a); rm_rf_dir(dir_b); rm_rf_dir(dir_c);
}

int main(void)
{
    unsigned char cap[EXSC_CRYPTO_CAP_SIZE];
    memset(cap, 0, sizeof(cap));

    CHECK(exs_applica_regimen() == 0, "Exsecutor mesh_control.exsc self-test");
    CHECK(exsc_crypto_init(cap, 1) == EXSC_CRYPTO_OK, "crypto cap init");

    test_canonical_json();
    test_control_codec();
    test_keystore_adversarial(cap);
    test_streamdb_crash_recovery();
    test_session_audit_hardening(cap);
    test_three_node_persistent_mesh(cap);

    CHECK(exsc_crypto_revoke(cap) == EXSC_CRYPTO_OK, "crypto cap revoke");

    if (g_fails != 0) {
        fprintf(stderr, "mesh_control: FAIL (%llu/%llu failed)\n",
                (unsigned long long)g_fails, (unsigned long long)g_checks);
        return 1;
    }
    printf("%llu/%llu checks passed (exsc + canonical-json + control + keystore + streamdb-crash + audit-H1/H2/H3 + 3-node-restart)\n",
           (unsigned long long)g_checks, (unsigned long long)g_checks);
    return 0;
}
