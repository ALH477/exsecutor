/* examples/mesh/proba_cross_core.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Zero-OpenSSL cross-architecture verification harness linking pure Exsecutor
 * C11 modules (blockcard.exsc + lector_streamdb.exsc) so the exact emitted C11
 * can be compiled and executed natively on x86_64-linux AND cross-compiled to
 * riscv64-linux (executed under qemu-riscv64) and aarch64-linux.
 */
#include "blockcard.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* StreamDB v3 reader symbols from examples/streamdb/lector_streamdb.exsc */
extern uint64_t exs_caput_elige(unsigned char *buf, uint64_t len);
extern uint64_t exs_indicem_numera(unsigned char *buf, uint64_t idx_off, uint64_t idx_len);

int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "FATAL: exsrt_abortus(%u)\n", kind);
    abort();
}

static uint64_t g_pass = 0;
static uint64_t g_fail = 0;

#define CHECK(cond, msg) do { \
    if (cond) { g_pass++; } \
    else { fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); g_fail++; } \
} while (0)

static void put_le16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static void put_le32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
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

static uint32_t crc32_iso(const uint8_t *data, size_t len)
{
    uint32_t c = UINT32_C(0xFFFFFFFF);
    size_t i;
    for (i = 0; i < len; i++) {
        int k;
        c ^= (uint32_t)data[i];
        for (k = 0; k < 8; k++) {
            uint32_t mask = (uint32_t)(-(int32_t)(c & 1U));
            c = (c >> 1) ^ (UINT32_C(0xEDB88320) & mask);
        }
    }
    return c ^ UINT32_C(0xFFFFFFFF);
}

static void test_blockcard_exsc(void)
{
    uint8_t fat[64 * 2];
    size_t i;

    /* Strict block rounding-up */
    CHECK(exs_tabula_truncos_computa(0, 4096) == 0, "0 bytes -> 0 blocks");
    CHECK(exs_tabula_truncos_computa(1, 4096) == 1, "1 byte -> 1 block");
    CHECK(exs_tabula_truncos_computa(4096, 4096) == 1, "4096 bytes -> 1 block");
    CHECK(exs_tabula_truncos_computa(4097, 4096) == 2, "4097 bytes -> 2 blocks");

    /* Dual-slot commit selection */
    CHECK(exs_tabula_eligere_locum(1, 10, 1, 11) == 2, "Slot B wins when gen 11 > 10");
    CHECK(exs_tabula_eligere_locum(1, 12, 1, 11) == 1, "Slot A wins when gen 12 > 11");
    CHECK(exs_tabula_eligere_locum(0, 99, 1, 5) == 2, "Fallback to Slot B when Slot A invalid");
    CHECK(exs_tabula_eligere_locum(0, 99, 0, 5) == 0, "0 when both slots invalid");

    /* Valid 64-block FAT: 5 reserved system blocks (0xFFFD), 1 bad block (0xFFFE), 2-block chain 5->6->0xFFFF */
    memset(fat, 0, sizeof(fat));
    for (i = 0; i < 5; i++) put_le16(fat + i * 2, 0xFFFDU);
    put_le16(fat + 5 * 2, 6U);
    put_le16(fat + 6 * 2, 0xFFFFU);
    put_le16(fat + 7 * 2, 0xFFFEU);

    CHECK(exs_tabula_fat_proba(fat, 64) == 0, "valid FAT passes");
    CHECK(exs_tabula_numera_liberos(fat, 64) == 56, "56 free data blocks");
    CHECK(exs_tabula_numera_malos(fat, 64) == 1, "1 quarantined bad block");
    CHECK(exs_tabula_catena_proba(fat, 64, 5, 2) == 0, "valid 2-block chain passes");

    /* Cycle detection */
    put_le16(fat + 6 * 2, 5U);
    CHECK(exs_tabula_fat_proba(fat, 64) != 0, "FAT cycle rejected");
}

static void test_streamdb_exsc(void)
{
    /* Minimal valid StreamDB v3 dual-header buffer (264 bytes: Slot 0 invalid, Slot 1 valid, 8-byte empty index) */
    uint8_t buf[264];
    uint8_t *slot1 = buf + 128;
    uint32_t crc;

    memset(buf, 0, sizeof(buf));
    /* Magic "STDB" + version 3 at slot1 (128-byte header slot, CRC-32 over [0..72)) */
    slot1[0] = 'S'; slot1[1] = 'T'; slot1[2] = 'D'; slot1[3] = 'B';
    put_le32(slot1 + 4, 3U);
    put_le64(slot1 + 8, 7U);     /* commit_seq = 7 */
    put_le64(slot1 + 16, 256U);  /* trie_off */
    put_le64(slot1 + 24, 0U);    /* trie_len */
    put_le32(slot1 + 32, 0U);    /* trie_crc */
    put_le64(slot1 + 40, 256U);  /* idx_off */
    put_le64(slot1 + 48, 8U);    /* idx_len (minimum 8-byte doc_count header) */
    put_le32(slot1 + 56, 0U);    /* idx_crc */
    put_le64(slot1 + 64, 264U);  /* data_end */
    crc = crc32_iso(slot1, 72);
    put_le32(slot1 + 72, crc);

    /* exs_caput_elige returns byte offset 0 (Slot 0), 128 (Slot 1), or 256 (none) */
    CHECK(exs_caput_elige(buf, sizeof(buf)) == 128, "StreamDB v3 selects valid Slot 1 (offset 128)");
    CHECK(exs_indicem_numera(buf, 256, 8) == 0, "StreamDB v3 empty index reports 0 docs");
    /* Corrupt slot 1 -> must return 256 (no valid slot) */
    slot1[10] ^= 0xFFU;
    CHECK(exs_caput_elige(buf, sizeof(buf)) == 256, "StreamDB v3 rejects corrupted dual-header CRC");
}

int main(void)
{
    test_blockcard_exsc();
    test_streamdb_exsc();
    printf("cross-core pass=%llu fail=%llu\n",
           (unsigned long long)g_pass, (unsigned long long)g_fail);
    return (g_fail == 0) ? 0 : 1;
}
