/* examples/mesh/exsc_mesh_control.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_mesh_control.h"
#include "exsc_crypto_openssl.h"

#include <arpa/inet.h>
#include <limits.h>
#include <openssl/crypto.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const uint8_t CTRL_MAGIC[4] = { 'E', 'X', 'M', 'C' };

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static uint16_t get_le16(const uint8_t *p)
{
    return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
}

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

static int hex_nibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
    if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
    return -1;
}

static int decode_hex32(const char *s, size_t len, uint8_t out[32])
{
    size_t i;
    if (len != 64U) {
        return -1;
    }
    for (i = 0; i < 32U; i++) {
        int hi = hex_nibble(s[i * 2U]);
        int lo = hex_nibble(s[i * 2U + 1U]);
        if (hi < 0 || lo < 0) {
            return -1;
        }
        out[i] = (uint8_t)((hi << 4) | lo);
    }
    return 0;
}

static void encode_hex32(const uint8_t in[32], char out[65])
{
    static const char HEX[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < 32U; i++) {
        out[i * 2U]      = HEX[(in[i] >> 4) & 0x0FU];
        out[i * 2U + 1U] = HEX[in[i] & 0x0FU];
    }
    out[64] = '\0';
}

/* ---- Strict UTF-8 validation (RFC 3629; rejects NUL, overlong, surrogates) ---- */
static int validate_utf8_strict(const uint8_t *s, size_t len)
{
    size_t i = 0;
    while (i < len) {
        uint8_t c = s[i];
        if (c == 0x00U) {
            return -1;
        }
        if (c < 0x80U) {
            i += 1U;
        } else if ((c & 0xE0U) == 0xC0U) {
            if (i + 1U >= len) return -1;
            if ((s[i + 1U] & 0xC0U) != 0x80U) return -1;
            if (c < 0xC2U) return -1; /* overlong */
            i += 2U;
        } else if ((c & 0xF0U) == 0xE0U) {
            uint32_t cp;
            if (i + 2U >= len) return -1;
            if ((s[i + 1U] & 0xC0U) != 0x80U || (s[i + 2U] & 0xC0U) != 0x80U) return -1;
            cp = ((uint32_t)(c & 0x0FU) << 12) |
                 ((uint32_t)(s[i + 1U] & 0x3FU) << 6) |
                 (uint32_t)(s[i + 2U] & 0x3FU);
            if (cp < 0x800U || (cp >= 0xD800U && cp <= 0xDFFFU)) return -1;
            i += 3U;
        } else if ((c & 0xF8U) == 0xF0U) {
            uint32_t cp;
            if (i + 3U >= len) return -1;
            if ((s[i + 1U] & 0xC0U) != 0x80U ||
                (s[i + 2U] & 0xC0U) != 0x80U ||
                (s[i + 3U] & 0xC0U) != 0x80U) return -1;
            cp = ((uint32_t)(c & 0x07U) << 18) |
                 ((uint32_t)(s[i + 1U] & 0x3FU) << 12) |
                 ((uint32_t)(s[i + 2U] & 0x3FU) << 6) |
                 (uint32_t)(s[i + 3U] & 0x3FU);
            if (cp < 0x10000U || cp > 0x10FFFFU) return -1;
            i += 4U;
        } else {
            return -1;
        }
    }
    return 0;
}

/* ---- Strict bounded canonical JSON parser ---- */

typedef struct {
    const char *s;
    size_t      len;
    size_t      pos;
    uint32_t    depth;
} json_cur_t;

static void json_skip_ws(json_cur_t *c)
{
    while (c->pos < c->len) {
        char ch = c->s[c->pos];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            c->pos++;
        } else {
            break;
        }
    }
}

static uint64_t json_expect_char(json_cur_t *c, char expected)
{
    json_skip_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != expected) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    c->pos++;
    return EXSC_CTRL_OK;
}

static uint64_t json_parse_string(json_cur_t *c, char *out, size_t cap, size_t *out_len)
{
    size_t n = 0;
    json_skip_ws(c);
    if (c->pos >= c->len || c->s[c->pos] != '"') {
        return EXSC_CTRL_ERR_FORMAT;
    }
    c->pos++;
    while (c->pos < c->len) {
        unsigned char ch = (unsigned char)c->s[c->pos++];
        if (ch == '"') {
            if (n >= cap) {
                return EXSC_CTRL_ERR_BOUNDS;
            }
            out[n] = '\0';
            if (out_len != NULL) {
                *out_len = n;
            }
            return EXSC_CTRL_OK;
        }
        if (ch < 0x20U) {
            return EXSC_CTRL_ERR_FORMAT; /* unescaped control char forbidden by RFC 8259 */
        }
        if (ch == '\\') {
            /* Strict peer-map strings (keys, hex, IP literals) do not allow escapes */
            return EXSC_CTRL_ERR_FORMAT;
        }
        if (n + 1U >= cap) {
            return EXSC_CTRL_ERR_BOUNDS;
        }
        out[n++] = (char)ch;
    }
    return EXSC_CTRL_ERR_FORMAT;
}

static uint64_t json_parse_u64(json_cur_t *c, uint64_t *out)
{
    uint64_t v = 0;
    size_t start;
    json_skip_ws(c);
    if (c->pos >= c->len) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    start = c->pos;
    if (c->s[c->pos] < '0' || c->s[c->pos] > '9') {
        return EXSC_CTRL_ERR_FORMAT;
    }
    if (c->s[c->pos] == '0' && c->pos + 1U < c->len &&
        c->s[c->pos + 1U] >= '0' && c->s[c->pos + 1U] <= '9') {
        return EXSC_CTRL_ERR_FORMAT; /* leading zero forbidden */
    }
    while (c->pos < c->len && c->s[c->pos] >= '0' && c->s[c->pos] <= '9') {
        uint64_t d = (uint64_t)(c->s[c->pos] - '0');
        if (v > (UINT64_MAX - d) / 10U) {
            return EXSC_CTRL_ERR_BOUNDS;
        }
        v = v * 10U + d;
        c->pos++;
    }
    if (c->pos == start) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    /* Reject fractional/exponent suffixes for strict integer fields */
    if (c->pos < c->len && (c->s[c->pos] == '.' || c->s[c->pos] == 'e' || c->s[c->pos] == 'E')) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    *out = v;
    return EXSC_CTRL_OK;
}

static uint64_t json_parse_bool(json_cur_t *c, uint8_t *out)
{
    json_skip_ws(c);
    if (c->pos + 4U <= c->len && memcmp(c->s + c->pos, "true", 4) == 0) {
        c->pos += 4U;
        *out = 1U;
        return EXSC_CTRL_OK;
    }
    if (c->pos + 5U <= c->len && memcmp(c->s + c->pos, "false", 5) == 0) {
        c->pos += 5U;
        *out = 0U;
        return EXSC_CTRL_OK;
    }
    return EXSC_CTRL_ERR_FORMAT;
}

static uint64_t json_parse_peer_obj(json_cur_t *c, uint64_t epoch, exsc_store_peer_t *out)
{
    uint32_t seen_mask = 0; /* bit0=pubkey, bit1=host, bit2=port, bit3=pinned */
    char host_buf[260];
    size_t host_len = 0;
    uint64_t port_val = 0;
    uint8_t pinned_val = 0;
    uint64_t rc;

    if (++c->depth > EXSC_CTRL_MAX_JSON_DEPTH) {
        return EXSC_CTRL_ERR_DEPTH;
    }
    rc = json_expect_char(c, '{');
    if (rc != EXSC_CTRL_OK) return rc;

    memset(out, 0, sizeof(*out));
    memset(host_buf, 0, sizeof(host_buf));

    json_skip_ws(c);
    if (c->pos < c->len && c->s[c->pos] == '}') {
        return EXSC_CTRL_ERR_SCHEMA; /* missing required fields */
    }

    for (;;) {
        char key[32];
        size_t klen = 0;
        rc = json_parse_string(c, key, sizeof(key), &klen);
        if (rc != EXSC_CTRL_OK) return rc;
        rc = json_expect_char(c, ':');
        if (rc != EXSC_CTRL_OK) return rc;

        if (klen == 6 && memcmp(key, "pubkey", 6) == 0) {
            char hex[80];
            size_t hlen = 0;
            if (seen_mask & 1U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 1U;
            rc = json_parse_string(c, hex, sizeof(hex), &hlen);
            if (rc != EXSC_CTRL_OK) return rc;
            if (decode_hex32(hex, hlen, out->static_pub) != 0) {
                return EXSC_CTRL_ERR_FORMAT;
            }
        } else if (klen == 4 && memcmp(key, "host", 4) == 0) {
            if (seen_mask & 2U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 2U;
            rc = json_parse_string(c, host_buf, sizeof(host_buf), &host_len);
            if (rc != EXSC_CTRL_OK) return rc;
        } else if (klen == 4 && memcmp(key, "port", 4) == 0) {
            if (seen_mask & 4U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 4U;
            rc = json_parse_u64(c, &port_val);
            if (rc != EXSC_CTRL_OK) return rc;
            if (port_val == 0 || port_val > 65535U) {
                return EXSC_CTRL_ERR_ADDR;
            }
        } else if (klen == 6 && memcmp(key, "pinned", 6) == 0) {
            if (seen_mask & 8U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 8U;
            rc = json_parse_bool(c, &pinned_val);
            if (rc != EXSC_CTRL_OK) return rc;
        } else {
            return EXSC_CTRL_ERR_SCHEMA;
        }

        json_skip_ws(c);
        if (c->pos >= c->len) return EXSC_CTRL_ERR_FORMAT;
        if (c->s[c->pos] == ',') {
            c->pos++;
            continue;
        }
        if (c->s[c->pos] == '}') {
            c->pos++;
            break;
        }
        return EXSC_CTRL_ERR_FORMAT;
    }

    c->depth--;
    if ((seen_mask & 7U) != 7U) {
        return EXSC_CTRL_ERR_SCHEMA; /* pubkey, host, port required */
    }
    /* Strict numeric-only address policy (ZERO DNS) */
    if (exsc_addr_parse(host_buf, host_len, (uint16_t)port_val,
                        EXSC_ADDR_POLICY_NUMERIC_ONLY, EXSC_ADDR_FLAG_NONE,
                        &out->endpoint) != EXSC_MESH_OK) {
        return EXSC_CTRL_ERR_ADDR;
    }
    out->pinned = pinned_val;
    out->added_epoch = epoch;
    return EXSC_CTRL_OK;
}

uint64_t exsc_peermap_parse_json(
    const char *json,
    size_t json_len,
    exsc_peermap_t *out)
{
    json_cur_t cur;
    uint32_t seen_mask = 0; /* bit0=version, bit1=epoch, bit2=peers, bit3=revoked */
    uint64_t rc;
    uint32_t i, j;

    if (json == NULL || out == NULL || json_len == 0) {
        return EXSC_CTRL_ERR_ARG;
    }
    if (json_len > EXSC_CTRL_MAX_JSON_LEN) {
        return EXSC_CTRL_ERR_BOUNDS;
    }
    if (validate_utf8_strict((const uint8_t *)json, json_len) != 0) {
        return EXSC_CTRL_ERR_UTF8;
    }

    memset(out, 0, sizeof(*out));
    cur.s = json;
    cur.len = json_len;
    cur.pos = 0;
    cur.depth = 1;

    rc = json_expect_char(&cur, '{');
    if (rc != EXSC_CTRL_OK) return rc;

    json_skip_ws(&cur);
    if (cur.pos < cur.len && cur.s[cur.pos] == '}') {
        return EXSC_CTRL_ERR_SCHEMA;
    }

    for (;;) {
        char key[32];
        size_t klen = 0;
        rc = json_parse_string(&cur, key, sizeof(key), &klen);
        if (rc != EXSC_CTRL_OK) return rc;
        rc = json_expect_char(&cur, ':');
        if (rc != EXSC_CTRL_OK) return rc;

        if (klen == 7 && memcmp(key, "version", 7) == 0) {
            uint64_t ver = 0;
            if (seen_mask & 1U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 1U;
            rc = json_parse_u64(&cur, &ver);
            if (rc != EXSC_CTRL_OK) return rc;
            if (ver != EXSC_CTRL_PROTO_VERSION) {
                return EXSC_CTRL_ERR_VERSION;
            }
            out->version = (uint32_t)ver;
        } else if (klen == 5 && memcmp(key, "epoch", 5) == 0) {
            if (seen_mask & 2U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 2U;
            rc = json_parse_u64(&cur, &out->epoch);
            if (rc != EXSC_CTRL_OK) return rc;
        } else if (klen == 5 && memcmp(key, "peers", 5) == 0) {
            if (seen_mask & 4U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 4U;
            if (++cur.depth > EXSC_CTRL_MAX_JSON_DEPTH) return EXSC_CTRL_ERR_DEPTH;
            rc = json_expect_char(&cur, '[');
            if (rc != EXSC_CTRL_OK) return rc;
            json_skip_ws(&cur);
            if (cur.pos < cur.len && cur.s[cur.pos] == ']') {
                cur.pos++;
            } else {
                for (;;) {
                    if (out->peer_count >= EXSC_STORE_MAX_PEERS) {
                        return EXSC_CTRL_ERR_BOUNDS;
                    }
                    rc = json_parse_peer_obj(&cur, out->epoch, &out->peers[out->peer_count]);
                    if (rc != EXSC_CTRL_OK) return rc;
                    out->peer_count++;
                    json_skip_ws(&cur);
                    if (cur.pos >= cur.len) return EXSC_CTRL_ERR_FORMAT;
                    if (cur.s[cur.pos] == ',') {
                        cur.pos++;
                        continue;
                    }
                    if (cur.s[cur.pos] == ']') {
                        cur.pos++;
                        break;
                    }
                    return EXSC_CTRL_ERR_FORMAT;
                }
            }
            cur.depth--;
        } else if (klen == 7 && memcmp(key, "revoked", 7) == 0) {
            if (seen_mask & 8U) return EXSC_CTRL_ERR_DUP_KEY;
            seen_mask |= 8U;
            if (++cur.depth > EXSC_CTRL_MAX_JSON_DEPTH) return EXSC_CTRL_ERR_DEPTH;
            rc = json_expect_char(&cur, '[');
            if (rc != EXSC_CTRL_OK) return rc;
            json_skip_ws(&cur);
            if (cur.pos < cur.len && cur.s[cur.pos] == ']') {
                cur.pos++;
            } else {
                for (;;) {
                    char hex[80];
                    size_t hlen = 0;
                    if (out->revoked_count >= EXSC_STORE_MAX_REVOKED) {
                        return EXSC_CTRL_ERR_BOUNDS;
                    }
                    rc = json_parse_string(&cur, hex, sizeof(hex), &hlen);
                    if (rc != EXSC_CTRL_OK) return rc;
                    if (decode_hex32(hex, hlen, out->revoked[out->revoked_count]) != 0) {
                        return EXSC_CTRL_ERR_FORMAT;
                    }
                    out->revoked_count++;
                    json_skip_ws(&cur);
                    if (cur.pos >= cur.len) return EXSC_CTRL_ERR_FORMAT;
                    if (cur.s[cur.pos] == ',') {
                        cur.pos++;
                        continue;
                    }
                    if (cur.s[cur.pos] == ']') {
                        cur.pos++;
                        break;
                    }
                    return EXSC_CTRL_ERR_FORMAT;
                }
            }
            cur.depth--;
        } else {
            return EXSC_CTRL_ERR_SCHEMA;
        }

        json_skip_ws(&cur);
        if (cur.pos >= cur.len) return EXSC_CTRL_ERR_FORMAT;
        if (cur.s[cur.pos] == ',') {
            cur.pos++;
            continue;
        }
        if (cur.s[cur.pos] == '}') {
            cur.pos++;
            break;
        }
        return EXSC_CTRL_ERR_FORMAT;
    }

    /* Reject ANY trailing non-whitespace junk */
    json_skip_ws(&cur);
    if (cur.pos != cur.len) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    if ((seen_mask & 7U) != 7U) {
        return EXSC_CTRL_ERR_SCHEMA;
    }

    /* Update added_epoch on parsed peers in case "peers" appeared before "epoch" */
    for (i = 0; i < out->peer_count; i++) {
        out->peers[i].added_epoch = out->epoch;
        for (j = i + 1U; j < out->peer_count; j++) {
            if (CRYPTO_memcmp(out->peers[i].static_pub, out->peers[j].static_pub, 32) == 0) {
                return EXSC_CTRL_ERR_DUP_KEY;
            }
        }
    }
    return EXSC_CTRL_OK;
}

uint64_t exsc_peermap_to_json(
    const exsc_peermap_t *map,
    char *out,
    size_t cap,
    size_t *out_len)
{
    size_t pos = 0;
    uint32_t i;
    int n;

    if (map == NULL || out == NULL || cap < 64) {
        return EXSC_CTRL_ERR_ARG;
    }
    n = snprintf(out + pos, cap - pos,
                 "{\"version\":%u,\"epoch\":%llu,\"peers\":[",
                 map->version ? map->version : (unsigned)EXSC_CTRL_PROTO_VERSION,
                 (unsigned long long)map->epoch);
    if (n <= 0 || (size_t)n >= cap - pos) return EXSC_CTRL_ERR_BOUNDS;
    pos += (size_t)n;

    for (i = 0; i < map->peer_count; i++) {
        char hex[65];
        char ip[INET6_ADDRSTRLEN];
        const exsc_store_peer_t *p = &map->peers[i];
        encode_hex32(p->static_pub, hex);
        if (p->endpoint.family == AF_INET) {
            const struct sockaddr_in *sin = (const struct sockaddr_in *)&p->endpoint.ss;
            if (inet_ntop(AF_INET, &sin->sin_addr, ip, sizeof(ip)) == NULL) {
                return EXSC_CTRL_ERR_ADDR;
            }
        } else if (p->endpoint.family == AF_INET6) {
            const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&p->endpoint.ss;
            if (inet_ntop(AF_INET6, &sin6->sin6_addr, ip, sizeof(ip)) == NULL) {
                return EXSC_CTRL_ERR_ADDR;
            }
        } else {
            return EXSC_CTRL_ERR_ADDR;
        }
        n = snprintf(out + pos, cap - pos,
                     "%s{\"pubkey\":\"%s\",\"host\":\"%s\",\"port\":%u,\"pinned\":%s}",
                     (i > 0) ? "," : "",
                     hex, ip, (unsigned)p->endpoint.port,
                     p->pinned ? "true" : "false");
        if (n <= 0 || (size_t)n >= cap - pos) return EXSC_CTRL_ERR_BOUNDS;
        pos += (size_t)n;
    }

    n = snprintf(out + pos, cap - pos, "],\"revoked\":[");
    if (n <= 0 || (size_t)n >= cap - pos) return EXSC_CTRL_ERR_BOUNDS;
    pos += (size_t)n;

    for (i = 0; i < map->revoked_count; i++) {
        char hex[65];
        encode_hex32(map->revoked[i], hex);
        n = snprintf(out + pos, cap - pos, "%s\"%s\"", (i > 0) ? "," : "", hex);
        if (n <= 0 || (size_t)n >= cap - pos) return EXSC_CTRL_ERR_BOUNDS;
        pos += (size_t)n;
    }

    n = snprintf(out + pos, cap - pos, "]}");
    if (n <= 0 || (size_t)n >= cap - pos) return EXSC_CTRL_ERR_BOUNDS;
    pos += (size_t)n;

    if (out_len != NULL) {
        *out_len = pos;
    }
    return EXSC_CTRL_OK;
}

/* ---- Canonical binary control wire codec ---- */

int exsc_ctrl_is_control_frame(const uint8_t *buf, size_t len)
{
    return (buf != NULL && len >= 4U && memcmp(buf, CTRL_MAGIC, 4) == 0);
}

static void write_ctrl_hdr(
    uint8_t *out,
    uint8_t msg_type,
    uint64_t epoch,
    uint64_t seq,
    uint64_t restart_gen,
    uint32_t body_len)
{
    memcpy(out, CTRL_MAGIC, 4);
    out[4] = EXSC_CTRL_PROTO_VERSION;
    out[5] = msg_type;
    put_le16(out + 6, 0U);
    put_le64(out + 8, epoch);
    put_le64(out + 16, seq);
    put_le64(out + 24, restart_gen);
    put_le32(out + 32, body_len);
}

static void encode_ep_20(const exsc_endpoint_t *ep, uint8_t out[20])
{
    memset(out, 0, 20);
    put_le16(out + 0, ep->family);
    put_le16(out + 2, ep->port);
    if (ep->family == AF_INET) {
        const struct sockaddr_in *sin = (const struct sockaddr_in *)&ep->ss;
        memcpy(out + 4, &sin->sin_addr, 4);
    } else if (ep->family == AF_INET6) {
        const struct sockaddr_in6 *sin6 = (const struct sockaddr_in6 *)&ep->ss;
        memcpy(out + 4, &sin6->sin6_addr, 16);
    }
}

static int decode_ep_20(const uint8_t in[20], exsc_endpoint_t *ep)
{
    uint16_t fam = get_le16(in + 0);
    uint16_t port = get_le16(in + 2);
    memset(ep, 0, sizeof(*ep));
    if (port == 0) {
        return -1;
    }
    ep->family = fam;
    ep->port = port;
    if (fam == AF_INET) {
        struct sockaddr_in *sin = (struct sockaddr_in *)&ep->ss;
        sin->sin_family = AF_INET;
        sin->sin_port = htons(port);
        memcpy(&sin->sin_addr, in + 4, 4);
        ep->len = (socklen_t)sizeof(struct sockaddr_in);
        return 0;
    }
    if (fam == AF_INET6) {
        struct sockaddr_in6 *sin6 = (struct sockaddr_in6 *)&ep->ss;
        sin6->sin6_family = AF_INET6;
        sin6->sin6_port = htons(port);
        memcpy(&sin6->sin6_addr, in + 4, 16);
        ep->len = (socklen_t)sizeof(struct sockaddr_in6);
        return 0;
    }
    return -1;
}

uint64_t exsc_ctrl_encode_announce(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    uint64_t key_generation, const exsc_endpoint_t *listen_ep,
    uint8_t *out, size_t cap, size_t *out_len)
{
    const uint32_t body_len = 36U;
    if (listen_ep == NULL || out == NULL || out_len == NULL) return EXSC_CTRL_ERR_ARG;
    if (cap < EXSC_CTRL_HDR_LEN + body_len) return EXSC_CTRL_ERR_BOUNDS;
    write_ctrl_hdr(out, EXSC_CTRL_MSG_BOOTSTRAP_ANNOUNCE, epoch, seq, restart_gen, body_len);
    put_le64(out + EXSC_CTRL_HDR_LEN + 0, epoch);
    put_le64(out + EXSC_CTRL_HDR_LEN + 8, key_generation);
    encode_ep_20(listen_ep, out + EXSC_CTRL_HDR_LEN + 16);
    *out_len = EXSC_CTRL_HDR_LEN + body_len;
    return EXSC_CTRL_OK;
}

uint64_t exsc_ctrl_encode_sync(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    const exsc_peermap_t *map,
    uint8_t *out, size_t cap, size_t *out_len)
{
    size_t body_len;
    size_t pos;
    uint32_t i;
    if (map == NULL || out == NULL || out_len == NULL) return EXSC_CTRL_ERR_ARG;
    if (map->peer_count > EXSC_STORE_MAX_PEERS || map->revoked_count > EXSC_STORE_MAX_REVOKED) {
        return EXSC_CTRL_ERR_BOUNDS;
    }
    body_len = 8U + (size_t)map->peer_count * 56U + (size_t)map->revoked_count * 32U;
    if (EXSC_CTRL_HDR_LEN + body_len > cap || EXSC_CTRL_HDR_LEN + body_len > EXSC_CTRL_MAX_FRAME_LEN) {
        return EXSC_CTRL_ERR_BOUNDS;
    }
    write_ctrl_hdr(out, EXSC_CTRL_MSG_PEERMAP_SYNC, epoch, seq, restart_gen, (uint32_t)body_len);
    pos = EXSC_CTRL_HDR_LEN;
    put_le32(out + pos, map->peer_count);
    put_le32(out + pos + 4, map->revoked_count);
    pos += 8U;
    for (i = 0; i < map->peer_count; i++) {
        memcpy(out + pos, map->peers[i].static_pub, 32);
        encode_ep_20(&map->peers[i].endpoint, out + pos + 32);
        out[pos + 52] = map->peers[i].pinned ? 1U : 0U;
        out[pos + 53] = 0; out[pos + 54] = 0; out[pos + 55] = 0;
        pos += 56U;
    }
    for (i = 0; i < map->revoked_count; i++) {
        memcpy(out + pos, map->revoked[i], 32);
        pos += 32U;
    }
    *out_len = pos;
    return EXSC_CTRL_OK;
}

uint64_t exsc_ctrl_encode_revoke(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    const uint8_t target_pub[32], uint64_t revoked_epoch, uint32_t reason_code,
    uint8_t *out, size_t cap, size_t *out_len)
{
    const uint32_t body_len = 44U;
    if (target_pub == NULL || out == NULL || out_len == NULL) return EXSC_CTRL_ERR_ARG;
    if (cap < EXSC_CTRL_HDR_LEN + body_len) return EXSC_CTRL_ERR_BOUNDS;
    write_ctrl_hdr(out, EXSC_CTRL_MSG_PEER_REVOKE, epoch, seq, restart_gen, body_len);
    memcpy(out + EXSC_CTRL_HDR_LEN, target_pub, 32);
    put_le64(out + EXSC_CTRL_HDR_LEN + 32, revoked_epoch);
    put_le32(out + EXSC_CTRL_HDR_LEN + 40, reason_code);
    *out_len = EXSC_CTRL_HDR_LEN + body_len;
    return EXSC_CTRL_OK;
}

uint64_t exsc_ctrl_encode_heartbeat(
    uint64_t epoch, uint64_t seq, uint64_t restart_gen,
    uint64_t uptime_ms, uint32_t active_peers, uint32_t revoked_peers,
    uint8_t *out, size_t cap, size_t *out_len)
{
    const uint32_t body_len = 24U;
    if (out == NULL || out_len == NULL) return EXSC_CTRL_ERR_ARG;
    if (cap < EXSC_CTRL_HDR_LEN + body_len) return EXSC_CTRL_ERR_BOUNDS;
    write_ctrl_hdr(out, EXSC_CTRL_MSG_HEARTBEAT, epoch, seq, restart_gen, body_len);
    put_le64(out + EXSC_CTRL_HDR_LEN + 0, uptime_ms);
    put_le64(out + EXSC_CTRL_HDR_LEN + 8, epoch);
    put_le32(out + EXSC_CTRL_HDR_LEN + 16, active_peers);
    put_le32(out + EXSC_CTRL_HDR_LEN + 20, revoked_peers);
    *out_len = EXSC_CTRL_HDR_LEN + body_len;
    return EXSC_CTRL_OK;
}

uint64_t exsc_ctrl_decode(
    const uint8_t *buf,
    size_t len,
    exsc_ctrl_msg_t *out)
{
    const uint8_t *body;
    uint32_t blen;

    if (buf == NULL || out == NULL) return EXSC_CTRL_ERR_ARG;
    if (len < EXSC_CTRL_HDR_LEN || len > EXSC_CTRL_MAX_FRAME_LEN) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    if (memcmp(buf, CTRL_MAGIC, 4) != 0) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    memset(out, 0, sizeof(*out));
    out->version     = buf[4];
    out->msg_type    = buf[5];
    out->flags       = get_le16(buf + 6);
    out->epoch       = get_le64(buf + 8);
    out->seq         = get_le64(buf + 16);
    out->restart_gen = get_le64(buf + 24);
    out->body_len    = get_le32(buf + 32);

    if (out->version != EXSC_CTRL_PROTO_VERSION) {
        return EXSC_CTRL_ERR_VERSION;
    }
    if (out->flags != 0U) {
        return EXSC_CTRL_ERR_FORMAT;
    }
    if ((size_t)out->body_len != len - EXSC_CTRL_HDR_LEN) {
        return EXSC_CTRL_ERR_FORMAT; /* trailing junk or truncation */
    }

    body = buf + EXSC_CTRL_HDR_LEN;
    blen = out->body_len;

    switch (out->msg_type) {
    case EXSC_CTRL_MSG_BOOTSTRAP_ANNOUNCE:
        if (blen != 36U) return EXSC_CTRL_ERR_FORMAT;
        out->u.announce.peer_map_epoch = get_le64(body + 0);
        out->u.announce.key_generation = get_le64(body + 8);
        if (decode_ep_20(body + 16, &out->u.announce.listen_ep) != 0) {
            return EXSC_CTRL_ERR_ADDR;
        }
        return EXSC_CTRL_OK;

    case EXSC_CTRL_MSG_PEERMAP_SYNC: {
        uint32_t pc, rc_cnt, i;
        size_t expected;
        size_t pos = 8U;
        if (blen < 8U) return EXSC_CTRL_ERR_FORMAT;
        pc = get_le32(body + 0);
        rc_cnt = get_le32(body + 4);
        if (pc > EXSC_STORE_MAX_PEERS || rc_cnt > EXSC_STORE_MAX_REVOKED) {
            return EXSC_CTRL_ERR_BOUNDS;
        }
        expected = 8U + (size_t)pc * 56U + (size_t)rc_cnt * 32U;
        if (blen != expected) return EXSC_CTRL_ERR_FORMAT;
        out->u.sync.map.version = EXSC_CTRL_PROTO_VERSION;
        out->u.sync.map.epoch = out->epoch;
        out->u.sync.map.peer_count = pc;
        out->u.sync.map.revoked_count = rc_cnt;
        for (i = 0; i < pc; i++) {
            exsc_store_peer_t *p = &out->u.sync.map.peers[i];
            memcpy(p->static_pub, body + pos, 32);
            if (decode_ep_20(body + pos + 32, &p->endpoint) != 0) {
                return EXSC_CTRL_ERR_ADDR;
            }
            if (body[pos + 52] > 1U || body[pos + 53] != 0 ||
                body[pos + 54] != 0 || body[pos + 55] != 0) {
                return EXSC_CTRL_ERR_FORMAT;
            }
            p->pinned = body[pos + 52];
            p->added_epoch = out->epoch;
            pos += 56U;
        }
        for (i = 0; i < rc_cnt; i++) {
            memcpy(out->u.sync.map.revoked[i], body + pos, 32);
            pos += 32U;
        }
        return EXSC_CTRL_OK;
    }

    case EXSC_CTRL_MSG_PEER_REVOKE:
        if (blen != 44U) return EXSC_CTRL_ERR_FORMAT;
        memcpy(out->u.revoke.target_pub, body, 32);
        out->u.revoke.revoked_epoch = get_le64(body + 32);
        out->u.revoke.reason_code   = get_le32(body + 40);
        return EXSC_CTRL_OK;

    case EXSC_CTRL_MSG_HEARTBEAT:
        if (blen != 24U) return EXSC_CTRL_ERR_FORMAT;
        out->u.heartbeat.uptime_ms      = get_le64(body + 0);
        out->u.heartbeat.peer_map_epoch = get_le64(body + 8);
        out->u.heartbeat.active_peers   = get_le32(body + 16);
        out->u.heartbeat.revoked_peers  = get_le32(body + 20);
        return EXSC_CTRL_OK;

    default:
        return EXSC_CTRL_ERR_FORMAT;
    }
}

/* ---- Persistent Mesh Node ---- */

static uint64_t check_and_update_ctrl_replay(
    exsc_mesh_node_t *node,
    const uint8_t sender_pub[32],
    uint64_t restart_gen,
    uint64_t seq)
{
    uint32_t i;
    for (i = 0; i < node->track_count; i++) {
        if (CRYPTO_memcmp(node->tracks[i].peer_pub, sender_pub, 32) == 0) {
            exsc_ctrl_peer_track_t *t = &node->tracks[i];
            if (restart_gen < t->last_restart_gen) {
                return EXSC_CTRL_ERR_REPLAY;
            }
            if (restart_gen == t->last_restart_gen && seq <= t->last_seq) {
                return EXSC_CTRL_ERR_REPLAY;
            }
            t->last_restart_gen = restart_gen;
            t->last_seq = seq;
            return EXSC_CTRL_OK;
        }
    }
    if (node->track_count >= EXSC_MESH_MAX_PEERS) {
        return EXSC_CTRL_ERR_BOUNDS;
    }
    {
        exsc_ctrl_peer_track_t *t = &node->tracks[node->track_count++];
        memset(t, 0, sizeof(*t));
        t->seen = 1U;
        memcpy(t->peer_pub, sender_pub, 32);
        t->last_restart_gen = restart_gen;
        t->last_seq = seq;
    }
    return EXSC_CTRL_OK;
}

static uint64_t apply_peermap_internal(exsc_mesh_node_t *node, const exsc_peermap_t *map)
{
    uint32_t i;
    uint64_t rc;

    if (map->epoch < node->state.peer_map_epoch) {
        return EXSC_CTRL_ERR_EPOCH_DOWNGRADE;
    }

    /* 1. Apply revocations FIRST (monotonic; never self-revoke) */
    for (i = 0; i < map->revoked_count; i++) {
        if (CRYPTO_memcmp(map->revoked[i], node->key.pub_key, 32) == 0) {
            continue;
        }
        (void)exsc_mesh_state_revoke_peer(&node->state, map->revoked[i], map->epoch, 1U);
        pthread_mutex_lock(&node->worker.mgr_lock);
        (void)exsc_session_mgr_add_revoked_peer(&node->mgr, map->revoked[i]);
        pthread_mutex_unlock(&node->worker.mgr_lock);
    }

    /* 2. Apply active peers (never resurrect revoked peers; skip self) */
    for (i = 0; i < map->peer_count; i++) {
        const exsc_store_peer_t *p = &map->peers[i];
        if (CRYPTO_memcmp(p->static_pub, node->key.pub_key, 32) == 0) {
            continue;
        }
        if (exsc_mesh_state_is_revoked(&node->state, p->static_pub)) {
            continue; /* Monotonic revocation invariant */
        }
        rc = exsc_mesh_state_upsert_peer(&node->state, p->static_pub, &p->endpoint, p->pinned, map->epoch);
        if (rc != EXSC_STORE_OK && rc != EXSC_STORE_ERR_REVOKED) {
            return EXSC_CTRL_ERR_STORE;
        }
        pthread_mutex_lock(&node->worker.mgr_lock);
        if (exsc_session_mgr_find_by_pubkey(&node->mgr, p->static_pub) < 0) {
            (void)exsc_session_mgr_add_peer(&node->mgr, p->static_pub, &p->endpoint, p->pinned, NULL);
        }
        pthread_mutex_unlock(&node->worker.mgr_lock);
    }

    node->state.peer_map_epoch = map->epoch;
    if (exsc_mesh_store_commit_with_backend(node->store_backend, node->dir_path, node->db_path, &node->state) != EXSC_STORE_OK) {
        return EXSC_CTRL_ERR_STORE;
    }
    return EXSC_CTRL_OK;
}

uint64_t exsc_mesh_node_start_from_disk(
    exsc_mesh_node_t *node,
    unsigned char *crypto_cap,
    const char *dir_path,
    const uint8_t kek32[32],
    int create_if_missing,
    const exsc_endpoint_t *bind_ep,
    const exsc_mesh_config_t *cfg)
{
    return exsc_mesh_node_start_from_disk_with_backend(
        node, crypto_cap, dir_path, kek32, create_if_missing,
        EXSC_MESH_STORE_STREAMDB, bind_ep, cfg);
}

uint64_t exsc_mesh_node_start_from_disk_with_backend(
    exsc_mesh_node_t *node,
    unsigned char *crypto_cap,
    const char *dir_path,
    const uint8_t kek32[32],
    int create_if_missing,
    exsc_mesh_store_backend_t backend,
    const exsc_endpoint_t *bind_ep,
    const exsc_mesh_config_t *cfg)
{
    uint64_t rc;
    uint32_t i;
    int n1, n2;
    const char *db_file;

    if (node == NULL || crypto_cap == NULL || dir_path == NULL ||
        kek32 == NULL || bind_ep == NULL) {
        return EXSC_CTRL_ERR_ARG;
    }
    if (backend != EXSC_MESH_STORE_STREAMDB && backend != EXSC_MESH_STORE_BLOCKCARD) {
        return EXSC_CTRL_ERR_ARG;
    }
    memset(node, 0, sizeof(*node));
    node->crypto_cap = crypto_cap;
    node->store_backend = backend;

    if (strlen(dir_path) >= sizeof(node->dir_path)) {
        return EXSC_CTRL_ERR_ARG;
    }
    strcpy(node->dir_path, dir_path);
    db_file = (backend == EXSC_MESH_STORE_BLOCKCARD) ? "mesh.card" : "mesh.streamdb";
    n1 = snprintf(node->key_path, sizeof(node->key_path), "%s/node.exsk", dir_path);
    n2 = snprintf(node->db_path, sizeof(node->db_path), "%s/%s", dir_path, db_file);
    if (n1 <= 0 || (size_t)n1 >= sizeof(node->key_path) ||
        n2 <= 0 || (size_t)n2 >= sizeof(node->db_path)) {
        return EXSC_CTRL_ERR_ARG;
    }

    rc = create_if_missing ? exsc_keystore_ensure_dir(dir_path)
                           : exsc_keystore_verify_dir(dir_path);
    if (rc != EXSC_KS_OK) {
        return EXSC_CTRL_ERR_KEYSTORE;
    }

    rc = exsc_keystore_load(crypto_cap, dir_path, node->key_path, kek32, &node->key);
    if (rc != EXSC_KS_OK) {
        if (!create_if_missing || rc != EXSC_KS_ERR_IO) {
            return EXSC_CTRL_ERR_KEYSTORE;
        }
        rc = exsc_keystore_generate(crypto_cap, 1U, &node->key);
        if (rc != EXSC_KS_OK) return EXSC_CTRL_ERR_KEYSTORE;
        rc = exsc_keystore_save_atomic(crypto_cap, dir_path, node->key_path, kek32, &node->key);
        if (rc != EXSC_KS_OK) {
            exsc_mesh_key_destroy(&node->key);
            return EXSC_CTRL_ERR_KEYSTORE;
        }
    }

    /* Open persistent store (StreamDB v3 or BlockCard) and atomically bump restart_generation */
    rc = exsc_mesh_store_open_with_backend(backend, dir_path, node->db_path,
                                           node->key.pub_key, node->key.generation,
                                           &node->state);
    if (rc != EXSC_STORE_OK) {
        exsc_mesh_key_destroy(&node->key);
        return EXSC_CTRL_ERR_STORE;
    }

    rc = exsc_session_mgr_init(&node->mgr, crypto_cap, node->key.priv_key, cfg);
    if (rc != EXSC_MESH_OK) {
        exsc_mesh_key_destroy(&node->key);
        return EXSC_CTRL_ERR_NET;
    }

    /* Reconstruct SessionManager state from durable StreamDB v3:
     * revoked tombstones FIRST, then active peers. */
    for (i = 0; i < node->state.revoked_count; i++) {
        (void)exsc_session_mgr_add_revoked_peer(&node->mgr, node->state.revoked[i].static_pub);
    }
    for (i = 0; i < node->state.peer_count; i++) {
        const exsc_store_peer_t *p = &node->state.peers[i];
        if (!exsc_mesh_state_is_revoked(&node->state, p->static_pub)) {
            (void)exsc_session_mgr_add_peer(&node->mgr, p->static_pub, &p->endpoint, p->pinned, NULL);
        }
    }

    rc = exsc_mesh_worker_init(&node->worker, crypto_cap, &node->mgr, bind_ep);
    if (rc != EXSC_MESH_OK) {
        exsc_session_mgr_destroy(&node->mgr);
        exsc_mesh_key_destroy(&node->key);
        return EXSC_CTRL_ERR_NET;
    }
    rc = exsc_mesh_worker_start(&node->worker);
    if (rc != EXSC_MESH_OK) {
        exsc_mesh_worker_destroy(&node->worker);
        exsc_session_mgr_destroy(&node->mgr);
        exsc_mesh_key_destroy(&node->key);
        return EXSC_CTRL_ERR_NET;
    }

    node->magic = EXSC_MESH_NODE_MAGIC;
    return EXSC_CTRL_OK;
}

uint64_t exsc_mesh_node_apply_peermap_json(
    exsc_mesh_node_t *node,
    const char *json,
    size_t json_len)
{
    exsc_peermap_t *map;
    uint64_t rc;
    if (node == NULL || node->magic != EXSC_MESH_NODE_MAGIC) {
        return EXSC_CTRL_ERR_ARG;
    }
    map = (exsc_peermap_t *)calloc(1, sizeof(*map));
    if (map == NULL) {
        return EXSC_CTRL_ERR_STORE;
    }
    rc = exsc_peermap_parse_json(json, json_len, map);
    if (rc == EXSC_CTRL_OK) {
        rc = apply_peermap_internal(node, map);
    }
    free(map);
    return rc;
}

uint64_t exsc_mesh_node_revoke_peer_durable(
    exsc_mesh_node_t *node,
    const uint8_t target_pub[32],
    uint32_t reason_code)
{
    uint64_t rc;
    if (node == NULL || node->magic != EXSC_MESH_NODE_MAGIC || target_pub == NULL) {
        return EXSC_CTRL_ERR_ARG;
    }
    if (CRYPTO_memcmp(node->key.pub_key, target_pub, 32) == 0) {
        return EXSC_CTRL_ERR_SELF;
    }

    /* 1. Immediately tear down and zeroize live Noise_KK session */
    pthread_mutex_lock(&node->worker.mgr_lock);
    (void)exsc_session_mgr_add_revoked_peer(&node->mgr, target_pub);
    pthread_mutex_unlock(&node->worker.mgr_lock);

    /* 2. Record durable monotonic tombstone and commit to StreamDB v3 BEFORE returning */
    node->state.peer_map_epoch += 1U;
    rc = exsc_mesh_state_revoke_peer(&node->state, target_pub,
                                     node->state.peer_map_epoch, reason_code);
    if (rc != EXSC_STORE_OK) {
        return EXSC_CTRL_ERR_STORE;
    }
    if (exsc_mesh_store_commit_with_backend(node->store_backend, node->dir_path, node->db_path, &node->state) != EXSC_STORE_OK) {
        return EXSC_CTRL_ERR_STORE;
    }
    return EXSC_CTRL_OK;
}

uint64_t exsc_mesh_node_handle_control(
    exsc_mesh_node_t *node,
    const uint8_t sender_pub[32],
    const uint8_t *frame,
    size_t frame_len,
    exsc_ctrl_msg_t *decoded_out)
{
    exsc_ctrl_msg_t *msg;
    uint64_t rc;

    if (node == NULL || node->magic != EXSC_MESH_NODE_MAGIC ||
        sender_pub == NULL || frame == NULL) {
        return EXSC_CTRL_ERR_ARG;
    }
    if (exsc_mesh_state_is_revoked(&node->state, sender_pub)) {
        return EXSC_CTRL_ERR_REVOKED;
    }

    msg = (exsc_ctrl_msg_t *)calloc(1, sizeof(*msg));
    if (msg == NULL) {
        return EXSC_CTRL_ERR_STORE;
    }

    rc = exsc_ctrl_decode(frame, frame_len, msg);
    if (rc != EXSC_CTRL_OK) {
        free(msg);
        return rc;
    }

    rc = check_and_update_ctrl_replay(node, sender_pub, msg->restart_gen, msg->seq);
    if (rc != EXSC_CTRL_OK) {
        free(msg);
        return rc;
    }

    switch (msg->msg_type) {
    case EXSC_CTRL_MSG_BOOTSTRAP_ANNOUNCE:
    case EXSC_CTRL_MSG_HEARTBEAT:
        rc = EXSC_CTRL_OK;
        break;

    case EXSC_CTRL_MSG_PEERMAP_SYNC:
        rc = apply_peermap_internal(node, &msg->u.sync.map);
        break;

    case EXSC_CTRL_MSG_PEER_REVOKE:
        if (CRYPTO_memcmp(msg->u.revoke.target_pub, node->key.pub_key, 32) == 0) {
            rc = EXSC_CTRL_ERR_SELF;
            break;
        }
        if (msg->u.revoke.revoked_epoch < node->state.peer_map_epoch) {
            rc = EXSC_CTRL_ERR_EPOCH_DOWNGRADE;
            break;
        }
        rc = exsc_mesh_node_revoke_peer_durable(node, msg->u.revoke.target_pub,
                                                msg->u.revoke.reason_code);
        break;

    default:
        rc = EXSC_CTRL_ERR_FORMAT;
        break;
    }

    if (rc == EXSC_CTRL_OK && decoded_out != NULL) {
        *decoded_out = *msg;
    }
    free(msg);
    return rc;
}

uint64_t exsc_mesh_node_send_control(
    exsc_mesh_node_t *node,
    const uint8_t peer_pub[32],
    const uint8_t *frame,
    size_t frame_len)
{
    uint64_t rc;
    if (node == NULL || node->magic != EXSC_MESH_NODE_MAGIC ||
        peer_pub == NULL || frame == NULL) {
        return EXSC_CTRL_ERR_ARG;
    }
    rc = exsc_mesh_worker_enqueue_send(&node->worker, peer_pub, frame, frame_len);
    return (rc == EXSC_MESH_OK) ? EXSC_CTRL_OK : EXSC_CTRL_ERR_NET;
}

void exsc_mesh_node_destroy(exsc_mesh_node_t *node)
{
    if (node == NULL || node->magic != EXSC_MESH_NODE_MAGIC) {
        return;
    }
    exsc_mesh_worker_destroy(&node->worker);
    exsc_session_mgr_destroy(&node->mgr);
    exsc_mesh_key_destroy(&node->key);
    OPENSSL_cleanse(node, sizeof(*node));
}

/* ---- Flat C ABI wrappers for Exsecutor externus("C") ---- */

uint64_t exsc_mesh_ctrl_abi_validate_json(
    unsigned char *cap,
    const unsigned char *json,
    uint64_t json_len)
{
    unsigned char probe[4];
    exsc_peermap_t *map;
    uint64_t rc;

    if (cap == NULL || exsc_crypto_random_bytes(cap, probe, sizeof(probe)) != EXSC_CRYPTO_OK) {
        return EXSC_CTRL_ERR_CAP;
    }
    OPENSSL_cleanse(probe, sizeof(probe));
    if (json == NULL || json_len == 0 || json_len > EXSC_CTRL_MAX_JSON_LEN) {
        return EXSC_CTRL_ERR_ARG;
    }
    map = (exsc_peermap_t *)calloc(1, sizeof(*map));
    if (map == NULL) {
        return EXSC_CTRL_ERR_STORE;
    }
    rc = exsc_peermap_parse_json((const char *)json, (size_t)json_len, map);
    free(map);
    return rc;
}

uint64_t exsc_mesh_ctrl_abi_selftest(unsigned char *cap)
{
    static const char SAMPLE[] =
        "{\"version\":1,\"epoch\":3,\"peers\":["
        "{\"pubkey\":\"0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20\","
        "\"host\":\"127.0.0.1\",\"port\":51820,\"pinned\":false}],"
        "\"revoked\":[]}";
    unsigned char probe[4];
    exsc_peermap_t *map;
    char roundtrip[1024];
    size_t rt_len = 0;
    uint8_t frame[512];
    size_t flen = 0;
    exsc_ctrl_msg_t *dec;
    uint64_t rc;

    if (cap == NULL || exsc_crypto_random_bytes(cap, probe, sizeof(probe)) != EXSC_CRYPTO_OK) {
        return EXSC_CTRL_ERR_CAP;
    }
    OPENSSL_cleanse(probe, sizeof(probe));

    map = (exsc_peermap_t *)calloc(1, sizeof(*map));
    dec = (exsc_ctrl_msg_t *)calloc(1, sizeof(*dec));
    if (map == NULL || dec == NULL) {
        free(map);
        free(dec);
        return EXSC_CTRL_ERR_STORE;
    }

    rc = exsc_peermap_parse_json(SAMPLE, sizeof(SAMPLE) - 1U, map);
    if (rc == EXSC_CTRL_OK) {
        rc = exsc_peermap_to_json(map, roundtrip, sizeof(roundtrip), &rt_len);
    }
    if (rc == EXSC_CTRL_OK && (rt_len != sizeof(SAMPLE) - 1U || memcmp(roundtrip, SAMPLE, rt_len) != 0)) {
        rc = EXSC_CTRL_ERR_FORMAT;
    }
    if (rc == EXSC_CTRL_OK) {
        rc = exsc_ctrl_encode_sync(3U, 1U, 1U, map, frame, sizeof(frame), &flen);
    }
    if (rc == EXSC_CTRL_OK) {
        rc = exsc_ctrl_decode(frame, flen, dec);
    }
    if (rc == EXSC_CTRL_OK && (dec->msg_type != EXSC_CTRL_MSG_PEERMAP_SYNC || dec->u.sync.map.peer_count != 1U)) {
        rc = EXSC_CTRL_ERR_FORMAT;
    }

    free(map);
    free(dec);
    return rc;
}
