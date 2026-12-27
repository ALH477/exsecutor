/* examples/mesh/exsc_mesh_store.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_mesh_store.h"
#include "exsc_blockcard.h"
#include "lector_streamdb.h"

#include <errno.h>
#include <fcntl.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

/* Exact size of Exsecutor's Arbor struct on 64-bit targets:
 * numerus(8) + primus(2048*8) + numeri(2048*8) + habet(2048) +
 * claves(2048) + idm(2048*8) + idn(2048*8) = 69640 bytes. */
#define EXSC_SDB_ARBOR_BYTES   69640U
#define EXSC_SDB_MAX_DOCS      (1U + EXSC_STORE_MAX_PEERS + EXSC_STORE_MAX_REVOKED)
#define EXSC_SDB_TRIE_MAX_NODES 2048U

/* Record binary formats stored inside StreamDB v3 documents */
#define META_MAGIC0 'M'
#define META_MAGIC1 'S'
#define META_MAGIC2 'M'
#define META_MAGIC3 '1'
#define META_DOC_LEN 72U

#define PEER_MAGIC0 'M'
#define PEER_MAGIC1 'S'
#define PEER_MAGIC2 'P'
#define PEER_MAGIC3 '1'
#define PEER_DOC_LEN 68U

#define REV_MAGIC0  'M'
#define REV_MAGIC1  'S'
#define REV_MAGIC2  'R'
#define REV_MAGIC3  '1'
#define REV_DOC_LEN  56U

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

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

/* CRC-32/ISO-HDLC matching examples/streamdb/lector_streamdb.exsc */
static uint32_t sdb_crc32(const uint8_t *data, size_t len)
{
    uint32_t c = UINT32_C(0xFFFFFFFF);
    size_t i;
    for (i = 0; i < len; i++) {
        uint32_t b = data[i];
        int k;
        c ^= b;
        for (k = 0; k < 8; k++) {
            uint32_t mask = (uint32_t)(-(int32_t)(c & 1U));
            c = (c >> 1) ^ (UINT32_C(0xEDB88320) & mask);
        }
    }
    return c ^ UINT32_C(0xFFFFFFFF);
}

static int write_all_at(int fd, off_t off, const uint8_t *buf, size_t len)
{
    size_t done = 0;
    while (done < len) {
        ssize_t n = pwrite(fd, buf + done, len - done, off + (off_t)done);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (n == 0) {
            return -1;
        }
        done += (size_t)n;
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

/* ---- In-memory mesh state helpers ---- */

void exsc_mesh_state_init(exsc_mesh_state_t *st, const uint8_t local_pub32[32], uint64_t key_gen)
{
    if (st == NULL) {
        return;
    }
    memset(st, 0, sizeof(*st));
    if (local_pub32 != NULL) {
        memcpy(st->local_pub, local_pub32, 32);
    }
    st->key_generation = key_gen;
}

int exsc_mesh_state_is_revoked(const exsc_mesh_state_t *st, const uint8_t pub32[32])
{
    uint32_t i;
    if (st == NULL || pub32 == NULL) {
        return 0;
    }
    for (i = 0; i < st->revoked_count && i < EXSC_STORE_MAX_REVOKED; i++) {
        if (CRYPTO_memcmp(st->revoked[i].static_pub, pub32, 32) == 0) {
            return 1;
        }
    }
    return 0;
}

uint64_t exsc_mesh_state_upsert_peer(
    exsc_mesh_state_t *st,
    const uint8_t pub32[32],
    const exsc_endpoint_t *ep,
    int pinned,
    uint64_t epoch)
{
    uint32_t i;
    if (st == NULL || pub32 == NULL || ep == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    /* Monotonic revocation: NEVER resurrect a revoked peer! */
    if (exsc_mesh_state_is_revoked(st, pub32)) {
        return EXSC_STORE_ERR_REVOKED;
    }
    for (i = 0; i < st->peer_count && i < EXSC_STORE_MAX_PEERS; i++) {
        if (CRYPTO_memcmp(st->peers[i].static_pub, pub32, 32) == 0) {
            st->peers[i].endpoint = *ep;
            st->peers[i].pinned = pinned ? 1U : 0U;
            if (epoch > st->peers[i].added_epoch) {
                st->peers[i].added_epoch = epoch;
            }
            return EXSC_STORE_OK;
        }
    }
    if (st->peer_count >= EXSC_STORE_MAX_PEERS) {
        return EXSC_STORE_ERR_FULL;
    }
    {
        exsc_store_peer_t *p = &st->peers[st->peer_count++];
        memset(p, 0, sizeof(*p));
        memcpy(p->static_pub, pub32, 32);
        p->endpoint = *ep;
        p->pinned = pinned ? 1U : 0U;
        p->added_epoch = epoch;
    }
    return EXSC_STORE_OK;
}

uint64_t exsc_mesh_state_revoke_peer(
    exsc_mesh_state_t *st,
    const uint8_t pub32[32],
    uint64_t revoked_epoch,
    uint32_t reason_code)
{
    uint32_t i;
    if (st == NULL || pub32 == NULL) {
        return EXSC_STORE_ERR_ARG;
    }

    /* Remove from active peers if present */
    for (i = 0; i < st->peer_count; i++) {
        if (CRYPTO_memcmp(st->peers[i].static_pub, pub32, 32) == 0) {
            if (i + 1U < st->peer_count) {
                memmove(&st->peers[i], &st->peers[i + 1U],
                        (st->peer_count - i - 1U) * sizeof(st->peers[0]));
            }
            st->peer_count -= 1U;
            memset(&st->peers[st->peer_count], 0, sizeof(st->peers[0]));
            break;
        }
    }

    /* Already revoked? Keep tombstone monotonic (idempotent). */
    for (i = 0; i < st->revoked_count; i++) {
        if (CRYPTO_memcmp(st->revoked[i].static_pub, pub32, 32) == 0) {
            return EXSC_STORE_OK;
        }
    }

    if (st->revoked_count >= EXSC_STORE_MAX_REVOKED) {
        return EXSC_STORE_ERR_FULL;
    }
    {
        exsc_store_revoked_t *r = &st->revoked[st->revoked_count++];
        memset(r, 0, sizeof(*r));
        memcpy(r->static_pub, pub32, 32);
        r->revoked_epoch = revoked_epoch;
        r->revoked_gen = st->restart_generation;
        r->reason_code = reason_code;
    }
    return EXSC_STORE_OK;
}

/* ---- Document serialization ---- */

static void encode_meta(const exsc_mesh_state_t *st, uint8_t out[META_DOC_LEN])
{
    memset(out, 0, META_DOC_LEN);
    out[0] = META_MAGIC0; out[1] = META_MAGIC1; out[2] = META_MAGIC2; out[3] = META_MAGIC3;
    put_le32(out + 4, st->peer_count);
    put_le32(out + 8, st->revoked_count);
    put_le32(out + 12, 0U);
    put_le64(out + 16, st->restart_generation);
    put_le64(out + 24, st->peer_map_epoch);
    put_le64(out + 32, st->key_generation);
    memcpy(out + 40, st->local_pub, 32);
}

static int decode_meta(const uint8_t *buf, size_t len, exsc_mesh_state_t *st)
{
    uint32_t pc, rc;
    if (len != META_DOC_LEN) {
        return -1;
    }
    if (buf[0] != META_MAGIC0 || buf[1] != META_MAGIC1 ||
        buf[2] != META_MAGIC2 || buf[3] != META_MAGIC3) {
        return -1;
    }
    pc = get_le32(buf + 4);
    rc = get_le32(buf + 8);
    if (pc > EXSC_STORE_MAX_PEERS || rc > EXSC_STORE_MAX_REVOKED) {
        return -1;
    }
    st->peer_count = pc;
    st->revoked_count = rc;
    st->restart_generation = get_le64(buf + 16);
    st->peer_map_epoch = get_le64(buf + 24);
    st->key_generation = get_le64(buf + 32);
    memcpy(st->local_pub, buf + 40, 32);
    return 0;
}

static void encode_peer(const exsc_store_peer_t *p, uint8_t out[PEER_DOC_LEN])
{
    memset(out, 0, PEER_DOC_LEN);
    out[0] = PEER_MAGIC0; out[1] = PEER_MAGIC1; out[2] = PEER_MAGIC2; out[3] = PEER_MAGIC3;
    memcpy(out + 4, p->static_pub, 32);
    put_le16(out + 36, p->endpoint.family);
    put_le16(out + 38, p->endpoint.port);
    out[40] = p->pinned;
    /* [44..60) = 16-byte IPv4 (first 4B) or IPv6 address */
    if (p->endpoint.family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&p->endpoint.ss;
        memcpy(out + 44, &sin->sin_addr, 4);
    } else if (p->endpoint.family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&p->endpoint.ss;
        memcpy(out + 44, &sin6->sin6_addr, 16);
    }
    put_le64(out + 60, p->added_epoch);
}

static int decode_peer(const uint8_t *buf, size_t len, exsc_store_peer_t *p)
{
    uint16_t fam, port;
    if (len != PEER_DOC_LEN) {
        return -1;
    }
    if (buf[0] != PEER_MAGIC0 || buf[1] != PEER_MAGIC1 ||
        buf[2] != PEER_MAGIC2 || buf[3] != PEER_MAGIC3) {
        return -1;
    }
    memset(p, 0, sizeof(*p));
    memcpy(p->static_pub, buf + 4, 32);
    fam = get_le16(buf + 36);
    port = get_le16(buf + 38);
    p->pinned = buf[40] ? 1U : 0U;
    p->endpoint.family = fam;
    p->endpoint.port = port;
    if (fam == AF_INET) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&p->endpoint.ss;
        sin->sin_family = AF_INET;
        sin->sin_port = htons(port);
        memcpy(&sin->sin_addr, buf + 44, 4);
        p->endpoint.len = (socklen_t)sizeof(struct sockaddr_in);
    } else if (fam == AF_INET6) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&p->endpoint.ss;
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = htons(port);
        memcpy(&sin6->sin6_addr, buf + 44, 16);
        p->endpoint.len = (socklen_t)sizeof(struct sockaddr_in6);
    } else {
        return -1;
    }
    p->added_epoch = get_le64(buf + 60);
    return 0;
}

static void encode_revoked(const exsc_store_revoked_t *r, uint8_t out[REV_DOC_LEN])
{
    memset(out, 0, REV_DOC_LEN);
    out[0] = REV_MAGIC0; out[1] = REV_MAGIC1; out[2] = REV_MAGIC2; out[3] = REV_MAGIC3;
    memcpy(out + 4, r->static_pub, 32);
    put_le64(out + 36, r->revoked_epoch);
    put_le64(out + 44, r->revoked_gen);
    put_le32(out + 52, r->reason_code);
}

static int decode_revoked(const uint8_t *buf, size_t len, exsc_store_revoked_t *r)
{
    if (len != REV_DOC_LEN) {
        return -1;
    }
    if (buf[0] != REV_MAGIC0 || buf[1] != REV_MAGIC1 ||
        buf[2] != REV_MAGIC2 || buf[3] != REV_MAGIC3) {
        return -1;
    }
    memset(r, 0, sizeof(*r));
    memcpy(r->static_pub, buf + 4, 32);
    r->revoked_epoch = get_le64(buf + 36);
    r->revoked_gen = get_le64(buf + 44);
    r->reason_code = get_le32(buf + 52);
    return 0;
}

/* ---- StreamDB v3 Writer (exact match to examples/streamdb/lector_streamdb.exsc) ---- */

typedef struct {
    char     key[16];
    size_t   key_len;
    uint8_t  uuid[16];
    uint64_t payload_off;
    uint32_t payload_len;
    uint32_t payload_crc;
    uint8_t  payload[80];
} sdb_doc_t;

typedef struct sdb_trie_node {
    uint8_t  key_byte;
    uint8_t  has_val;
    uint8_t  uuid[16];
    uint32_t child_count;
    struct sdb_trie_node *children[256];
} sdb_trie_node_t;

static void trie_free(sdb_trie_node_t *n)
{
    uint32_t i;
    if (n == NULL) {
        return;
    }
    for (i = 0; i < n->child_count; i++) {
        trie_free(n->children[i]);
    }
    free(n);
}

/* Insert key REVERSED (last byte first), keeping children sorted ascending by key_byte. */
static int trie_insert_reversed(sdb_trie_node_t *root, const char *key, size_t klen, const uint8_t uuid[16])
{
    sdb_trie_node_t *cur = root;
    size_t i;
    for (i = klen; i > 0; i--) {
        uint8_t kb = (uint8_t)key[i - 1U];
        uint32_t lo = 0;
        sdb_trie_node_t *next = NULL;
        while (lo < cur->child_count && cur->children[lo]->key_byte < kb) {
            lo++;
        }
        if (lo < cur->child_count && cur->children[lo]->key_byte == kb) {
            next = cur->children[lo];
        } else {
            if (cur->child_count >= 256U) {
                return -1;
            }
            next = (sdb_trie_node_t *)calloc(1, sizeof(*next));
            if (next == NULL) {
                return -1;
            }
            next->key_byte = kb;
            if (lo < cur->child_count) {
                memmove(&cur->children[lo + 1U], &cur->children[lo],
                        (cur->child_count - lo) * sizeof(cur->children[0]));
            }
            cur->children[lo] = next;
            cur->child_count += 1U;
        }
        cur = next;
    }
    cur->has_val = 1U;
    memcpy(cur->uuid, uuid, 16);
    return 0;
}

static uint64_t trie_subtree_count(const sdb_trie_node_t *n)
{
    uint64_t total = n->has_val ? 1U : 0U;
    uint32_t i;
    for (i = 0; i < n->child_count; i++) {
        total += trie_subtree_count(n->children[i]);
    }
    return total;
}

/* Serialize reversed trie node:
 * u64 nchild, then nchild * (u8 key, node), then u8 tag,
 * then if tag==1: u64(16) + 16B uuid, then u64 subtree_count. */
static int trie_serialize(const sdb_trie_node_t *n, uint8_t *buf, size_t cap, size_t *pos)
{
    uint32_t i;
    uint64_t sc;
    if (*pos + 8U > cap) {
        return -1;
    }
    put_le64(buf + *pos, (uint64_t)n->child_count);
    *pos += 8U;

    for (i = 0; i < n->child_count; i++) {
        if (*pos + 1U > cap) {
            return -1;
        }
        buf[*pos] = n->children[i]->key_byte;
        *pos += 1U;
        if (trie_serialize(n->children[i], buf, cap, pos) != 0) {
            return -1;
        }
    }

    if (*pos + 1U > cap) {
        return -1;
    }
    buf[*pos] = n->has_val ? 1U : 0U;
    *pos += 1U;

    if (n->has_val) {
        if (*pos + 8U + 16U > cap) {
            return -1;
        }
        put_le64(buf + *pos, UINT64_C(16));
        *pos += 8U;
        memcpy(buf + *pos, n->uuid, 16);
        *pos += 16U;
    }

    if (*pos + 8U > cap) {
        return -1;
    }
    sc = trie_subtree_count(n);
    put_le64(buf + *pos, sc);
    *pos += 8U;
    return 0;
}

static int cmp_doc_uuid(const void *a, const void *b)
{
    const sdb_doc_t *da = (const sdb_doc_t *)a;
    const sdb_doc_t *db = (const sdb_doc_t *)b;
    return memcmp(da->uuid, db->uuid, 16);
}

static void build_header_slot(
    uint8_t slot[128],
    uint64_t commit_seq,
    uint64_t trie_off, uint64_t trie_len, uint32_t trie_crc,
    uint64_t idx_off, uint64_t idx_len, uint32_t idx_crc,
    uint64_t data_end)
{
    memset(slot, 0, 128);
    slot[0] = 'S'; slot[1] = 'T'; slot[2] = 'D'; slot[3] = 'B';
    put_le32(slot + 4, UINT32_C(3));
    put_le64(slot + 8, commit_seq);
    put_le64(slot + 16, trie_off);
    put_le64(slot + 24, trie_len);
    put_le32(slot + 32, trie_crc);
    put_le32(slot + 36, 0U);
    put_le64(slot + 40, idx_off);
    put_le64(slot + 48, idx_len);
    put_le32(slot + 56, idx_crc);
    put_le32(slot + 60, 0U);
    put_le64(slot + 64, data_end);
    put_le32(slot + 72, sdb_crc32(slot, 72));
}

/* Build documents + trie + index starting at base_off into buf[base_off..EXSC_STREAMDB_CAPACITAS). */
static uint64_t build_commit_payload(
    const exsc_mesh_state_t *st,
    uint64_t commit_seq,
    uint8_t *buf,
    size_t base_off,
    size_t *end_off_out,
    uint8_t header_out[128])
{
    sdb_doc_t *docs = NULL;
    sdb_trie_node_t *root = NULL;
    size_t doc_count = 0;
    size_t pos = base_off;
    size_t trie_off, trie_len, idx_off, idx_len;
    uint32_t trie_crc, idx_crc;
    uint32_t i;
    uint64_t rc = EXSC_STORE_OK;

    docs = (sdb_doc_t *)calloc(EXSC_SDB_MAX_DOCS, sizeof(*docs));
    root = (sdb_trie_node_t *)calloc(1, sizeof(*root));
    if (docs == NULL || root == NULL) {
        rc = EXSC_STORE_ERR_IO;
        goto cleanup;
    }

    /* 1. Metadata document ("m") */
    {
        sdb_doc_t *d = &docs[doc_count++];
        d->key[0] = 'm'; d->key[1] = '\0'; d->key_len = 1;
        memset(d->uuid, 0, 16);
        d->uuid[0] = 0x01;
        put_le64(d->uuid + 8, commit_seq);
        encode_meta(st, d->payload);
        d->payload_len = META_DOC_LEN;
    }

    /* 2. Active peer documents ("p00" .. "p3f") */
    for (i = 0; i < st->peer_count && i < EXSC_STORE_MAX_PEERS; i++) {
        sdb_doc_t *d = &docs[doc_count++];
        (void)snprintf(d->key, sizeof(d->key), "p%02x", i);
        d->key_len = 3;
        memset(d->uuid, 0, 16);
        d->uuid[0] = 0x02;
        d->uuid[1] = (uint8_t)i;
        put_le64(d->uuid + 8, commit_seq);
        encode_peer(&st->peers[i], d->payload);
        d->payload_len = PEER_DOC_LEN;
    }

    /* 3. Revoked tombstone documents ("r00" .. "r3f") */
    for (i = 0; i < st->revoked_count && i < EXSC_STORE_MAX_REVOKED; i++) {
        sdb_doc_t *d = &docs[doc_count++];
        (void)snprintf(d->key, sizeof(d->key), "r%02x", i);
        d->key_len = 3;
        memset(d->uuid, 0, 16);
        d->uuid[0] = 0x03;
        d->uuid[1] = (uint8_t)i;
        put_le64(d->uuid + 8, commit_seq);
        encode_revoked(&st->revoked[i], d->payload);
        d->payload_len = REV_DOC_LEN;
    }

    /* Write document records: [u32 size][u32 crc32(payload)][payload] */
    for (i = 0; i < (uint32_t)doc_count; i++) {
        sdb_doc_t *d = &docs[i];
        if (pos + 8U + d->payload_len > EXSC_STREAMDB_CAPACITAS) {
            rc = EXSC_STORE_ERR_CAPACITY;
            goto cleanup;
        }
        d->payload_crc = sdb_crc32(d->payload, d->payload_len);
        put_le32(buf + pos, d->payload_len);
        put_le32(buf + pos + 4, d->payload_crc);
        pos += 8U;
        d->payload_off = (uint64_t)pos;
        memcpy(buf + pos, d->payload, d->payload_len);
        pos += d->payload_len;

        if (trie_insert_reversed(root, d->key, d->key_len, d->uuid) != 0) {
            rc = EXSC_STORE_ERR_IO;
            goto cleanup;
        }
    }

    /* Write reversed trie blob */
    trie_off = pos;
    if (trie_serialize(root, buf, EXSC_STREAMDB_CAPACITAS, &pos) != 0) {
        rc = EXSC_STORE_ERR_CAPACITY;
        goto cleanup;
    }
    trie_len = pos - trie_off;
    trie_crc = sdb_crc32(buf + trie_off, trie_len);

    /* Sort documents by 16-byte UUID byte order and write index blob */
    qsort(docs, doc_count, sizeof(sdb_doc_t), cmp_doc_uuid);
    idx_off = pos;
    idx_len = 8U + doc_count * 32U;
    if (pos + idx_len > EXSC_STREAMDB_CAPACITAS) {
        rc = EXSC_STORE_ERR_CAPACITY;
        goto cleanup;
    }
    put_le64(buf + pos, (uint64_t)doc_count);
    pos += 8U;
    for (i = 0; i < (uint32_t)doc_count; i++) {
        memcpy(buf + pos, docs[i].uuid, 16);
        put_le64(buf + pos + 16, docs[i].payload_off);
        put_le32(buf + pos + 24, docs[i].payload_len);
        put_le32(buf + pos + 28, docs[i].payload_crc);
        pos += 32U;
    }
    idx_crc = sdb_crc32(buf + idx_off, idx_len);

    build_header_slot(
        header_out, commit_seq,
        (uint64_t)trie_off, (uint64_t)trie_len, trie_crc,
        (uint64_t)idx_off, (uint64_t)idx_len, idx_crc,
        (uint64_t)pos);
    *end_off_out = pos;

cleanup:
    trie_free(root);
    free(docs);
    return rc;
}

/* ---- Load via pure Exsecutor examples/streamdb/lector_streamdb.exsc ---- */

static int lookup_verified_doc(
    unsigned char *arbor,
    unsigned char *buf,
    size_t file_len,
    uint64_t idx_off,
    uint64_t doc_count,
    const char *key,
    size_t key_len,
    const uint8_t **payload_out,
    size_t *payload_len_out)
{
    unsigned char key_buf[1024];
    unsigned char indicium[32];
    uint64_t pos;
    uint64_t situs;
    uint32_t mag;

    if (key_len > sizeof(key_buf)) {
        return -1;
    }
    memset(key_buf, 0, sizeof(key_buf));
    memcpy(key_buf, key, key_len);

    pos = exs_documentum_quaere(arbor, buf, idx_off, doc_count, key_buf, (uint64_t)key_len);
    if (pos >= doc_count) {
        return -1;
    }
    exs_indicium_lege(indicium, buf, idx_off + 8U + pos * 32U);
    if (exs_documentum_proba(buf, (uint64_t)file_len, indicium) != 0) {
        return -1;
    }
    /* Read payload offset & length directly from the verified index slot on disk */
    situs = get_le64(buf + idx_off + 8U + pos * 32U + 16U);
    mag = get_le32(buf + idx_off + 8U + pos * 32U + 24U);
    if (situs > file_len || mag > file_len - situs) {
        return -1;
    }
    *payload_out = buf + situs;
    *payload_len_out = (size_t)mag;
    return 0;
}

uint64_t exsc_mesh_store_load(
    const char *db_path,
    exsc_mesh_state_t *out,
    uint64_t *selected_slot_out)
{
    int fd = -1;
    struct stat st;
    unsigned char *buf = NULL;
    unsigned char *arbor = NULL;
    size_t file_len = 0;
    size_t got = 0;
    uint64_t slot;
    uint64_t commit_seq, trie_off, trie_len, idx_off, idx_len;
    uint64_t doc_count, nodes;
    const uint8_t *payload = NULL;
    size_t payload_len = 0;
    exsc_mesh_state_t tmp;
    uint32_t i;
    uint64_t rc = EXSC_STORE_OK;

    if (db_path == NULL || out == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    memset(&tmp, 0, sizeof(tmp));

    fd = open(db_path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ELOOP) {
            return EXSC_STORE_ERR_SYMLINK;
        }
        return (errno == ENOENT) ? EXSC_STORE_ERR_NOT_FOUND : EXSC_STORE_ERR_IO;
    }
    if (fstat(fd, &st) != 0) {
        rc = EXSC_STORE_ERR_IO;
        goto cleanup;
    }
    if (!S_ISREG(st.st_mode)) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    if (st.st_size < 256 || st.st_size > (off_t)EXSC_STREAMDB_CAPACITAS) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    file_len = (size_t)st.st_size;

    buf = (unsigned char *)calloc(1, EXSC_STREAMDB_CAPACITAS);
    arbor = (unsigned char *)calloc(1, EXSC_SDB_ARBOR_BYTES);
    if (buf == NULL || arbor == NULL) {
        rc = EXSC_STORE_ERR_IO;
        goto cleanup;
    }
    while (got < file_len) {
        ssize_t n = read(fd, buf + got, file_len - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            rc = EXSC_STORE_ERR_IO;
            goto cleanup;
        }
        if (n == 0) {
            rc = EXSC_STORE_ERR_CORRUPT;
            goto cleanup;
        }
        got += (size_t)n;
    }

    /* Execute the pure Exsecutor StreamDB v3 reader (lector_streamdb.exsc) */
    slot = exs_caput_elige(buf, (uint64_t)file_len);
    if (slot != 0 && slot != 128) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    if (selected_slot_out != NULL) {
        *selected_slot_out = slot;
    }

    commit_seq = get_le64(buf + slot + 8);
    trie_off   = get_le64(buf + slot + 16);
    trie_len   = get_le64(buf + slot + 24);
    idx_off    = get_le64(buf + slot + 40);
    idx_len    = get_le64(buf + slot + 48);

    doc_count = exs_indicem_numera(buf, idx_off, idx_len);
    if (doc_count >= EXSC_STREAMDB_CAPACITAS) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    if (exs_indicem_proba(buf, idx_off, doc_count, (uint64_t)file_len) != 0) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    nodes = exs_arbor_percurre(arbor, buf, trie_off, trie_len);
    if (nodes == 0) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }

    /* 1. Read & verify metadata document "m" */
    if (lookup_verified_doc(arbor, buf, file_len, idx_off, doc_count,
                            "m", 1, &payload, &payload_len) != 0 ||
        decode_meta(payload, payload_len, &tmp) != 0) {
        rc = EXSC_STORE_ERR_CORRUPT;
        goto cleanup;
    }
    tmp.commit_seq = commit_seq;

    /* 2. Read & verify all revoked tombstones FIRST */
    for (i = 0; i < tmp.revoked_count; i++) {
        char k[16];
        (void)snprintf(k, sizeof(k), "r%02x", i);
        if (lookup_verified_doc(arbor, buf, file_len, idx_off, doc_count,
                                k, 3, &payload, &payload_len) != 0 ||
            decode_revoked(payload, payload_len, &tmp.revoked[i]) != 0) {
            rc = EXSC_STORE_ERR_CORRUPT;
            goto cleanup;
        }
    }

    /* 3. Read & verify all active peers (reject any overlap with revoked) */
    for (i = 0; i < tmp.peer_count; i++) {
        char k[16];
        (void)snprintf(k, sizeof(k), "p%02x", i);
        if (lookup_verified_doc(arbor, buf, file_len, idx_off, doc_count,
                                k, 3, &payload, &payload_len) != 0 ||
            decode_peer(payload, payload_len, &tmp.peers[i]) != 0) {
            rc = EXSC_STORE_ERR_CORRUPT;
            goto cleanup;
        }
        if (exsc_mesh_state_is_revoked(&tmp, tmp.peers[i].static_pub)) {
            rc = EXSC_STORE_ERR_CORRUPT;
            goto cleanup;
        }
    }

    *out = tmp;
    rc = EXSC_STORE_OK;

cleanup:
    if (fd >= 0) {
        (void)close(fd);
    }
    free(buf);
    free(arbor);
    return rc;
}

/* ---- Atomic snapshot compaction ---- */

uint64_t exsc_mesh_store_compact(
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st)
{
    uint8_t *buf = NULL;
    uint8_t hdr[128];
    size_t end_off = 0;
    uint64_t next_seq;
    uint64_t rc;
    char tmp_path[512];
    int n;
    int fd = -1;
    struct stat sb;

    if (dir_path == NULL || db_path == NULL || st == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    if (lstat(db_path, &sb) == 0 && S_ISLNK(sb.st_mode)) {
        return EXSC_STORE_ERR_SYMLINK;
    }

    buf = (uint8_t *)calloc(1, EXSC_STREAMDB_CAPACITAS);
    if (buf == NULL) {
        return EXSC_STORE_ERR_IO;
    }

    next_seq = st->commit_seq + 1U;
    rc = build_commit_payload(st, next_seq, buf, 256U, &end_off, hdr);
    if (rc != EXSC_STORE_OK) {
        goto cleanup;
    }
    /* Write header into slot 0 (commit_seq & 1 == 1 -> slot 0, or even -> slot 128) */
    memcpy(buf + ((next_seq & 1U) ? 0U : 128U), hdr, 128);

    n = snprintf(tmp_path, sizeof(tmp_path), "%s/.meshdb.%lu.%llu.tmp",
                 dir_path, (unsigned long)getpid(), (unsigned long long)next_seq);
    if (n <= 0 || (size_t)n >= sizeof(tmp_path)) {
        rc = EXSC_STORE_ERR_ARG;
        goto cleanup;
    }

    fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        rc = EXSC_STORE_ERR_IO;
        goto cleanup;
    }
    if (write_all_at(fd, 0, buf, end_off) != 0 || fsync(fd) != 0) {
        rc = EXSC_STORE_ERR_IO;
        (void)close(fd);
        (void)unlink(tmp_path);
        goto cleanup;
    }
    if (close(fd) != 0) {
        rc = EXSC_STORE_ERR_IO;
        (void)unlink(tmp_path);
        goto cleanup;
    }
    fd = -1;

    if (rename(tmp_path, db_path) != 0) {
        rc = EXSC_STORE_ERR_IO;
        (void)unlink(tmp_path);
        goto cleanup;
    }
    if (fsync_dir(dir_path) != 0) {
        rc = EXSC_STORE_ERR_IO;
        goto cleanup;
    }

    st->commit_seq = next_seq;
    rc = EXSC_STORE_OK;

cleanup:
    free(buf);
    return rc;
}

/* ---- Dual-slot append commit (with automatic compaction on capacity) ---- */

uint64_t exsc_mesh_store_commit(
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st)
{
    int fd = -1;
    struct stat sb;
    uint8_t *buf = NULL;
    uint8_t hdr[128];
    size_t cur_len = 0;
    size_t got = 0;
    size_t end_off = 0;
    uint64_t active_slot, next_slot, next_seq;
    uint64_t rc;

    if (dir_path == NULL || db_path == NULL || st == NULL) {
        return EXSC_STORE_ERR_ARG;
    }

    fd = open(db_path, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) {
        if (errno == ELOOP) {
            return EXSC_STORE_ERR_SYMLINK;
        }
        /* File doesn't exist yet -> create via atomic snapshot compaction */
        return exsc_mesh_store_compact(dir_path, db_path, st);
    }

    if (fstat(fd, &sb) != 0 || !S_ISREG(sb.st_mode) ||
        sb.st_size < 256 || sb.st_size >= (off_t)EXSC_STREAMDB_CAPACITAS) {
        (void)close(fd);
        return exsc_mesh_store_compact(dir_path, db_path, st);
    }
    cur_len = (size_t)sb.st_size;

    buf = (uint8_t *)calloc(1, EXSC_STREAMDB_CAPACITAS);
    if (buf == NULL) {
        (void)close(fd);
        return EXSC_STORE_ERR_IO;
    }
    while (got < cur_len) {
        ssize_t n = read(fd, buf + got, cur_len - got);
        if (n < 0) {
            if (errno == EINTR) {
                continue;
            }
            free(buf);
            (void)close(fd);
            return EXSC_STORE_ERR_IO;
        }
        if (n == 0) {
            break;
        }
        got += (size_t)n;
    }

    active_slot = exs_caput_elige(buf, (uint64_t)got);
    if (active_slot != 0 && active_slot != 128) {
        free(buf);
        (void)close(fd);
        return exsc_mesh_store_compact(dir_path, db_path, st);
    }

    /* Alternate header slot so the previous valid commit stays 100% intact
     * until the new data + new header slot are both fsync'd! */
    next_slot = (active_slot == 0) ? 128U : 0U;
    next_seq = get_le64(buf + active_slot + 8) + 1U;
    if (next_seq <= st->commit_seq) {
        next_seq = st->commit_seq + 1U;
    }

    rc = build_commit_payload(st, next_seq, buf, cur_len, &end_off, hdr);
    if (rc == EXSC_STORE_ERR_CAPACITY) {
        /* Container reached 64 KiB -> transparently perform atomic compaction */
        free(buf);
        (void)close(fd);
        return exsc_mesh_store_compact(dir_path, db_path, st);
    }
    if (rc != EXSC_STORE_OK) {
        free(buf);
        (void)close(fd);
        return rc;
    }

    /* Phase A: append documents + trie + index and fsync BEFORE touching header */
    if (write_all_at(fd, (off_t)cur_len, buf + cur_len, end_off - cur_len) != 0 ||
        fsync(fd) != 0) {
        free(buf);
        (void)close(fd);
        return EXSC_STORE_ERR_IO;
    }

    /* Phase B: write alternate 128-byte header slot and fsync */
    if (write_all_at(fd, (off_t)next_slot, hdr, 128U) != 0 ||
        fsync(fd) != 0) {
        free(buf);
        (void)close(fd);
        return EXSC_STORE_ERR_IO;
    }

    (void)close(fd);
    free(buf);
    st->commit_seq = next_seq;
    return EXSC_STORE_OK;
}

uint64_t exsc_mesh_store_open_and_bump(
    const char *dir_path,
    const char *db_path,
    const uint8_t local_pub32[32],
    uint64_t key_gen,
    exsc_mesh_state_t *out)
{
    uint64_t rc;
    if (dir_path == NULL || db_path == NULL || local_pub32 == NULL || out == NULL) {
        return EXSC_STORE_ERR_ARG;
    }

    rc = exsc_mesh_store_load(db_path, out, NULL);
    if (rc == EXSC_STORE_ERR_NOT_FOUND) {
        exsc_mesh_state_init(out, local_pub32, key_gen);
    } else if (rc != EXSC_STORE_OK) {
        return rc;
    }

    memcpy(out->local_pub, local_pub32, 32);
    out->key_generation = key_gen;
    out->restart_generation += 1U;
    return exsc_mesh_store_commit(dir_path, db_path, out);
}

/* ---- Fixed-block BlockCard backend (EXSC_MESH_STORE_BLOCKCARD) ---- */

#define BC_MESH_ENTRY_NAME "mesh_state"
#define BC_MESH_MAX_BLOB   (META_DOC_LEN + EXSC_STORE_MAX_REVOKED * REV_DOC_LEN + EXSC_STORE_MAX_PEERS * PEER_DOC_LEN)

static uint64_t map_bc_err(uint64_t bc_rc)
{
    switch (bc_rc) {
    case EXSC_BC_OK:           return EXSC_STORE_OK;
    case EXSC_BC_ERR_ARG:      return EXSC_STORE_ERR_ARG;
    case EXSC_BC_ERR_SYMLINK:  return EXSC_STORE_ERR_SYMLINK;
    case EXSC_BC_ERR_NOT_FOUND:return EXSC_STORE_ERR_NOT_FOUND;
    case EXSC_BC_ERR_CORRUPT:  return EXSC_STORE_ERR_CORRUPT;
    case EXSC_BC_ERR_NO_SPACE: return EXSC_STORE_ERR_FULL;
    case EXSC_BC_ERR_CAPACITY: return EXSC_STORE_ERR_CAPACITY;
    default:                   return EXSC_STORE_ERR_IO;
    }
}

static uint64_t blockcard_load_state(
    const char *card_path,
    exsc_mesh_state_t *out,
    uint64_t *selected_slot_out)
{
    exsc_blockcard_t card;
    uint8_t *blob = NULL;
    size_t blob_len = 0;
    size_t expected_len;
    size_t off;
    uint32_t i;
    exsc_mesh_state_t tmp;
    uint64_t rc;

    if (card_path == NULL || out == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    memset(&tmp, 0, sizeof(tmp));

    rc = exsc_blockcard_open(&card, card_path, 1);
    if (rc != EXSC_BC_OK) {
        return map_bc_err(rc);
    }

    blob = (uint8_t *)calloc(1, BC_MESH_MAX_BLOB);
    if (blob == NULL) {
        exsc_blockcard_close(&card);
        return EXSC_STORE_ERR_IO;
    }

    rc = exsc_blockcard_get(&card, BC_MESH_ENTRY_NAME, blob, BC_MESH_MAX_BLOB, &blob_len, NULL);
    if (rc != EXSC_BC_OK) {
        free(blob);
        exsc_blockcard_close(&card);
        return map_bc_err(rc);
    }
    if (selected_slot_out != NULL) {
        *selected_slot_out = (uint64_t)card.active_slot;
    }

    if (blob_len < META_DOC_LEN || decode_meta(blob, META_DOC_LEN, &tmp) != 0) {
        free(blob);
        exsc_blockcard_close(&card);
        return EXSC_STORE_ERR_CORRUPT;
    }
    expected_len = META_DOC_LEN
                 + (size_t)tmp.revoked_count * REV_DOC_LEN
                 + (size_t)tmp.peer_count * PEER_DOC_LEN;
    if (blob_len != expected_len) {
        free(blob);
        exsc_blockcard_close(&card);
        return EXSC_STORE_ERR_CORRUPT;
    }

    off = META_DOC_LEN;
    for (i = 0; i < tmp.revoked_count; i++) {
        if (decode_revoked(blob + off, REV_DOC_LEN, &tmp.revoked[i]) != 0) {
            free(blob);
            exsc_blockcard_close(&card);
            return EXSC_STORE_ERR_CORRUPT;
        }
        off += REV_DOC_LEN;
    }
    for (i = 0; i < tmp.peer_count; i++) {
        if (decode_peer(blob + off, PEER_DOC_LEN, &tmp.peers[i]) != 0 ||
            exsc_mesh_state_is_revoked(&tmp, tmp.peers[i].static_pub)) {
            free(blob);
            exsc_blockcard_close(&card);
            return EXSC_STORE_ERR_CORRUPT;
        }
        off += PEER_DOC_LEN;
    }

    tmp.commit_seq = card.commit_gen;
    *out = tmp;
    free(blob);
    exsc_blockcard_close(&card);
    return EXSC_STORE_OK;
}

static uint64_t blockcard_commit_state(
    const char *dir_path,
    const char *card_path,
    exsc_mesh_state_t *st)
{
    exsc_blockcard_t card;
    uint8_t *blob = NULL;
    size_t total_len;
    size_t off;
    uint32_t i;
    uint64_t rc;

    if (dir_path == NULL || card_path == NULL || st == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    if (st->peer_count > EXSC_STORE_MAX_PEERS || st->revoked_count > EXSC_STORE_MAX_REVOKED) {
        return EXSC_STORE_ERR_ARG;
    }

    rc = exsc_blockcard_open(&card, card_path, 0);
    if (rc == EXSC_BC_ERR_NOT_FOUND) {
        rc = exsc_blockcard_format(dir_path, card_path, EXSC_BC_DEFAULT_BLOCKS);
        if (rc != EXSC_BC_OK) {
            return map_bc_err(rc);
        }
        rc = exsc_blockcard_open(&card, card_path, 0);
    }
    if (rc != EXSC_BC_OK) {
        return map_bc_err(rc);
    }

    total_len = META_DOC_LEN
              + (size_t)st->revoked_count * REV_DOC_LEN
              + (size_t)st->peer_count * PEER_DOC_LEN;
    blob = (uint8_t *)calloc(1, total_len);
    if (blob == NULL) {
        exsc_blockcard_close(&card);
        return EXSC_STORE_ERR_IO;
    }

    encode_meta(st, blob);
    off = META_DOC_LEN;
    for (i = 0; i < st->revoked_count; i++) {
        encode_revoked(&st->revoked[i], blob + off);
        off += REV_DOC_LEN;
    }
    for (i = 0; i < st->peer_count; i++) {
        encode_peer(&st->peers[i], blob + off);
        off += PEER_DOC_LEN;
    }

    rc = exsc_blockcard_put(&card, BC_MESH_ENTRY_NAME, blob, total_len);
    if (rc == EXSC_BC_OK) {
        st->commit_seq = card.commit_gen;
    }
    free(blob);
    exsc_blockcard_close(&card);
    return map_bc_err(rc);
}

uint64_t exsc_mesh_store_load_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *db_path,
    exsc_mesh_state_t *out,
    uint64_t *selected_slot_out)
{
    if (backend == EXSC_MESH_STORE_BLOCKCARD) {
        return blockcard_load_state(db_path, out, selected_slot_out);
    }
    if (backend == EXSC_MESH_STORE_STREAMDB) {
        return exsc_mesh_store_load(db_path, out, selected_slot_out);
    }
    return EXSC_STORE_ERR_ARG;
}

uint64_t exsc_mesh_store_commit_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *dir_path,
    const char *db_path,
    exsc_mesh_state_t *st)
{
    if (backend == EXSC_MESH_STORE_BLOCKCARD) {
        return blockcard_commit_state(dir_path, db_path, st);
    }
    if (backend == EXSC_MESH_STORE_STREAMDB) {
        return exsc_mesh_store_commit(dir_path, db_path, st);
    }
    return EXSC_STORE_ERR_ARG;
}

uint64_t exsc_mesh_store_open_with_backend(
    exsc_mesh_store_backend_t backend,
    const char *dir_path,
    const char *db_path,
    const uint8_t local_pub32[32],
    uint64_t key_gen,
    exsc_mesh_state_t *out)
{
    uint64_t rc;
    if (dir_path == NULL || db_path == NULL || local_pub32 == NULL || out == NULL) {
        return EXSC_STORE_ERR_ARG;
    }
    if (backend != EXSC_MESH_STORE_STREAMDB && backend != EXSC_MESH_STORE_BLOCKCARD) {
        return EXSC_STORE_ERR_ARG;
    }

    rc = exsc_mesh_store_load_with_backend(backend, db_path, out, NULL);
    if (rc == EXSC_STORE_ERR_NOT_FOUND) {
        exsc_mesh_state_init(out, local_pub32, key_gen);
    } else if (rc != EXSC_STORE_OK) {
        return rc;
    }

    memcpy(out->local_pub, local_pub32, 32);
    out->key_generation = key_gen;
    out->restart_generation += 1U;
    return exsc_mesh_store_commit_with_backend(backend, dir_path, db_path, out);
}
