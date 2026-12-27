/* examples/mesh/proba_blockcard.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Comprehensive verification & adversarial red-team suite for Exsecutor's
 * fixed-block memory-card persistent storage engine (exsc_blockcard +
 * blockcard.exsc) and its integration as EXSC_MESH_STORE_BLOCKCARD:
 *   1. Pure Exsecutor blockcard.exsc rounding, FAT, chain, and slot-selection rules.
 *   2. Strict block rounding-up (1B/10B = 1 full block, 5 reserved system blocks / 64).
 *   3. Non-contiguous fragmented block allocation & multi-block chain readback.
 *   4. Corrupted data block detection & permanent bad-block quarantine (0xFFFE).
 *   5. Atomic crash recovery (torn Slot A dir/FAT -> fallback to intact Slot B),
 *      mismatched commit_gen rejection, and FAT tampering red-team (cycles,
 *      out-of-range pointers, system-block overwrite).
 *   6. Live 3-node loopback UDP mesh using EXSC_MESH_STORE_BLOCKCARD:
 *      bootstrap -> peer-map sync -> encrypted traffic -> durable revocation ->
 *      crash & full disk restart -> active peers resume while revoked stays blocked.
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
#include "exsc_blockcard.h"
#include "blockcard.h"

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

#define CHECK(cond, msg) do { \
    g_checks++; \
    if (!(cond)) { \
        fprintf(stderr, "FAIL [%s:%d]: %s\n", __FILE__, __LINE__, (msg)); \
        g_fails++; \
    } \
} while (0)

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

static void put_le32_local(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
    p[2] = (uint8_t)((v >> 16) & 0xFFU);
    p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static void put_le64_local(uint8_t *p, uint64_t v)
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

static void put_le16_local(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)(v & 0xFFU);
    p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static uint32_t local_crc32(const uint8_t *data, size_t len)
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

static int file_pwrite(const char *path, off_t off, const uint8_t *buf, size_t len)
{
    int fd = open(path, O_RDWR | O_CLOEXEC);
    ssize_t n;
    if (fd < 0) return -1;
    n = pwrite(fd, buf, len, off);
    (void)fsync(fd);
    (void)close(fd);
    return (n == (ssize_t)len) ? 0 : -1;
}

static int file_pread(const char *path, off_t off, uint8_t *buf, size_t len)
{
    int fd = open(path, O_RDONLY | O_CLOEXEC);
    ssize_t n;
    if (fd < 0) return -1;
    n = pread(fd, buf, len, off);
    (void)close(fd);
    return (n == (ssize_t)len) ? 0 : -1;
}

/* ---- 1. Pure Exsecutor blockcard.exsc unit tests ---- */
static void test_exsc_core(void)
{
    uint16_t fat[EXSC_BC_MAX_BLOCKS];
    uint32_t i;

    /* Strict rounding-up */
    CHECK(exs_tabula_truncos_computa(0, 4064) == 0, "0 bytes -> 0 blocks");
    CHECK(exs_tabula_truncos_computa(1, 4064) == 1, "1 byte -> 1 full block");
    CHECK(exs_tabula_truncos_computa(10, 4064) == 1, "10 bytes -> 1 full block");
    CHECK(exs_tabula_truncos_computa(4064, 4064) == 1, "4064 bytes -> 1 full block");
    CHECK(exs_tabula_truncos_computa(4065, 4064) == 2, "4065 bytes -> 2 blocks");
    CHECK(exs_tabula_truncos_computa(8128, 4064) == 2, "8128 bytes -> 2 blocks");
    CHECK(exs_tabula_truncos_computa(8129, 4064) == 3, "8129 bytes -> 3 blocks");
    CHECK(exs_tabula_truncos_computa(100, 0) == 0, "div by 0 guard -> 0");

    /* Dual A/B slot selection */
    CHECK(exs_tabula_eligere_locum(0, 10, 0, 20) == 0, "neither slot valid -> 0");
    CHECK(exs_tabula_eligere_locum(1, 5, 0, 99) == 1, "only A valid -> 1");
    CHECK(exs_tabula_eligere_locum(0, 99, 1, 5) == 2, "only B valid -> 2");
    CHECK(exs_tabula_eligere_locum(1, 8, 1, 7) == 1, "both valid, A > B -> 1");
    CHECK(exs_tabula_eligere_locum(1, 7, 1, 8) == 2, "both valid, B > A -> 2");

    /* FAT validation */
    memset(fat, 0, sizeof(fat));
    for (i = 0; i < 5; i++) fat[i] = EXSC_BC_FAT_SYSTEM;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 0, "clean 64-block FAT valid");
    CHECK(exs_tabula_numera_liberos((unsigned char *)fat, 64) == 59, "59 free user blocks");
    CHECK(exs_tabula_numera_malos((unsigned char *)fat, 64) == 0, "0 bad blocks initially");

    /* Tamper system block */
    fat[2] = EXSC_BC_FAT_FREE;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 1, "system block overwrite rejected");
    fat[2] = EXSC_BC_FAT_SYSTEM;

    /* Out-of-range pointer & system pointer & self-loop */
    fat[5] = 64;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 2, "out-of-range FAT next rejected");
    fat[5] = 3;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 2, "FAT pointing into system block rejected");
    fat[5] = 5;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 2, "FAT self-loop rejected");

    /* 2-node cycle */
    fat[5] = 6;
    fat[6] = 5;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 3, "FAT 2-node cycle rejected");
    CHECK(exs_tabula_catena_proba((unsigned char *)fat, 64, 5, 2) != 0, "chain validator rejects cycle");

    /* Valid fragmented chain 5 -> 9 -> 7 -> EOF */
    fat[5] = 9;
    fat[6] = EXSC_BC_FAT_BAD;
    fat[9] = 7;
    fat[7] = EXSC_BC_FAT_EOF;
    CHECK(exs_tabula_fat_proba((unsigned char *)fat, 64) == 0, "valid fragmented chain + bad block");
    CHECK(exs_tabula_numera_malos((unsigned char *)fat, 64) == 1, "counts 1 bad block");
    CHECK(exs_tabula_numera_liberos((unsigned char *)fat, 64) == 55, "55 free blocks left");
    CHECK(exs_tabula_catena_proba((unsigned char *)fat, 64, 5, 3) == 0, "chain length 3 valid");
    CHECK(exs_tabula_catena_proba((unsigned char *)fat, 64, 5, 2) != 0, "wrong expected length rejected");
}

/* ---- 2. Strict rounding-up, permissions, symlink defense & grid inspection ---- */
static void test_rounding_and_grid(const char *tmp_dir)
{
    char card_path[512], link_path[512];
    struct stat sb;
    exsc_blockcard_t card;
    exsc_bc_stats_t stats;
    uint8_t grid[64];
    uint8_t one_byte[1] = { 0x42 };
    uint8_t ten_bytes[10] = "0123456789";
    uint8_t full_blk[EXSC_BC_DATA_PAYLOAD];
    uint8_t over_blk[EXSC_BC_DATA_PAYLOAD + 1];
    uint8_t rd[EXSC_BC_DATA_PAYLOAD + 16];
    size_t rd_len = 0;
    uint32_t i;

    (void)snprintf(card_path, sizeof(card_path), "%s/round.card", tmp_dir);
    (void)snprintf(link_path, sizeof(link_path), "%s/link.card", tmp_dir);
    (void)unlink(card_path);
    (void)unlink(link_path);

    CHECK(exsc_blockcard_format(tmp_dir, card_path, 64) == EXSC_BC_OK, "format 64-block card");
    CHECK(stat(card_path, &sb) == 0 && (sb.st_mode & 0777) == 0600, "card file created with mode 0600");
    CHECK(sb.st_size == (off_t)(64 * 4096), "card file is exact 256 KiB (64 x 4096)");

    /* Symlink rejection */
    CHECK(symlink(card_path, link_path) == 0, "create symlink for defense test");
    CHECK(exsc_blockcard_open(&card, link_path, 0) == EXSC_BC_ERR_SYMLINK, "open rejects symlink");
    CHECK(exsc_blockcard_format(tmp_dir, link_path, 64) == EXSC_BC_ERR_SYMLINK, "format rejects symlink");
    (void)unlink(link_path);

    CHECK(exsc_blockcard_open(&card, card_path, 0) == EXSC_BC_OK, "open formatted card");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK, "stats on empty card");
    CHECK(stats.total_blocks == 64 && stats.system_blocks == 5 &&
          stats.used_blocks == 0 && stats.free_blocks == 59 &&
          stats.bad_blocks == 0 && stats.active_slot == 1 && stats.commit_gen == 1,
          "8x8 grid: 5 system blocks + 59 free user blocks");

    CHECK(exsc_blockcard_inspect_grid(&card, grid, sizeof(grid)) == EXSC_BC_OK, "inspect empty grid");
    for (i = 0; i < 5; i++) CHECK(grid[i] == EXSC_BC_BLK_SYSTEM, "blocks 0..4 are SYSTEM");
    for (i = 5; i < 64; i++) CHECK(grid[i] == EXSC_BC_BLK_FREE, "blocks 5..63 are FREE");

    /* 1-byte and 10-byte entries each consume 1 full block */
    CHECK(exsc_blockcard_put(&card, "tiny1", one_byte, sizeof(one_byte)) == EXSC_BC_OK, "put 1-byte entry");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK && stats.used_blocks == 1 && stats.free_blocks == 58,
          "1-byte entry consumes 1 full block");

    CHECK(exsc_blockcard_put(&card, "tiny10", ten_bytes, sizeof(ten_bytes)) == EXSC_BC_OK, "put 10-byte entry");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK && stats.used_blocks == 2 && stats.free_blocks == 57,
          "10-byte entry consumes 1 full block");

    memset(full_blk, 0xA5, sizeof(full_blk));
    memset(over_blk, 0x5A, sizeof(over_blk));
    CHECK(exsc_blockcard_put(&card, "exact1", full_blk, sizeof(full_blk)) == EXSC_BC_OK, "put 4064-byte entry");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK && stats.used_blocks == 3 && stats.free_blocks == 56,
          "4064-byte entry consumes exactly 1 block");

    CHECK(exsc_blockcard_put(&card, "over1", over_blk, sizeof(over_blk)) == EXSC_BC_OK, "put 4065-byte entry");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK && stats.used_blocks == 5 && stats.free_blocks == 54,
          "4065-byte entry consumes 2 blocks");

    /* Verify exact readback */
    CHECK(exsc_blockcard_get(&card, "tiny10", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == 10 && memcmp(rd, ten_bytes, 10) == 0, "readback tiny10 exact");
    CHECK(exsc_blockcard_get(&card, "over1", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == sizeof(over_blk) && memcmp(rd, over_blk, sizeof(over_blk)) == 0, "readback over1 exact");

    exsc_blockcard_close(&card);
    (void)unlink(card_path);
}

/* ---- 3. Non-contiguous fragmented allocation & bad-block quarantine ---- */
static void test_fragmentation_and_quarantine(const char *tmp_dir)
{
    char card_path[512];
    exsc_blockcard_t card;
    exsc_bc_stats_t stats;
    uint8_t grid[64];
    uint8_t bufA[500];
    uint8_t bufB[EXSC_BC_DATA_PAYLOAD + 500];   /* 2 blocks */
    uint8_t bufC[500];
    uint8_t bufD[EXSC_BC_DATA_PAYLOAD * 4 - 100]; /* 4 blocks */
    uint8_t rd[EXSC_BC_DATA_PAYLOAD * 4];
    size_t rd_len = 0;
    uint16_t corrupt_blk = 0;
    uint32_t quarantined = 0;
    uint8_t flipped = 0;
    uint32_t i;

    for (i = 0; i < sizeof(bufA); i++) bufA[i] = (uint8_t)(i ^ 0x11);
    for (i = 0; i < sizeof(bufB); i++) bufB[i] = (uint8_t)(i ^ 0x22);
    for (i = 0; i < sizeof(bufC); i++) bufC[i] = (uint8_t)(i ^ 0x33);
    for (i = 0; i < sizeof(bufD); i++) bufD[i] = (uint8_t)((i * 7U + 3U) & 0xFFU);

    (void)snprintf(card_path, sizeof(card_path), "%s/frag.card", tmp_dir);
    (void)unlink(card_path);

    CHECK(exsc_blockcard_format(tmp_dir, card_path, 64) == EXSC_BC_OK, "format frag card");
    CHECK(exsc_blockcard_open(&card, card_path, 0) == EXSC_BC_OK, "open frag card");

    /* Allocate A (blk 5), B (blks 6,7), C (blk 8) */
    CHECK(exsc_blockcard_put(&card, "A", bufA, sizeof(bufA)) == EXSC_BC_OK, "put A (1 blk)");
    CHECK(exsc_blockcard_put(&card, "B", bufB, sizeof(bufB)) == EXSC_BC_OK, "put B (2 blks)");
    CHECK(exsc_blockcard_put(&card, "C", bufC, sizeof(bufC)) == EXSC_BC_OK, "put C (1 blk)");

    /* Delete B -> creates non-contiguous hole at blocks 6 & 7 between A(5) and C(8) */
    CHECK(exsc_blockcard_delete(&card, "B") == EXSC_BC_OK, "delete B creates 2-block hole");
    CHECK(card.fat[5] == EXSC_BC_FAT_EOF && card.fat[6] == EXSC_BC_FAT_FREE &&
          card.fat[7] == EXSC_BC_FAT_FREE && card.fat[8] == EXSC_BC_FAT_EOF,
          "hole at blocks 6,7 between used blocks 5 and 8");

    /* Write 4-block D -> chains across hole: 6 -> 7 -> 9 -> 10 -> EOF */
    CHECK(exsc_blockcard_put(&card, "D", bufD, sizeof(bufD)) == EXSC_BC_OK, "put 4-block D across hole");
    CHECK(card.fat[6] == 7 && card.fat[7] == 9 && card.fat[9] == 10 && card.fat[10] == EXSC_BC_FAT_EOF,
          "non-contiguous fragmented FAT chain 6 -> 7 -> 9 -> 10 -> EOF");

    /* Reopen from disk and verify exact readback of A, C, and fragmented D */
    exsc_blockcard_close(&card);
    CHECK(exsc_blockcard_open(&card, card_path, 0) == EXSC_BC_OK, "reopen frag card");
    CHECK(exsc_blockcard_get(&card, "A", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == sizeof(bufA) && memcmp(rd, bufA, sizeof(bufA)) == 0, "A exact after reopen");
    CHECK(exsc_blockcard_get(&card, "C", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == sizeof(bufC) && memcmp(rd, bufC, sizeof(bufC)) == 0, "C exact after reopen");
    CHECK(exsc_blockcard_get(&card, "D", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == sizeof(bufD) && memcmp(rd, bufD, sizeof(bufD)) == 0, "fragmented D exact after reopen");

    /* Flip 1 bit in block 9 (middle of D's chain) on disk */
    CHECK(file_pread(card_path, (off_t)(9 * 4096 + 100), &flipped, 1) == 0, "read byte in block 9");
    flipped ^= 0x01U;
    CHECK(file_pwrite(card_path, (off_t)(9 * 4096 + 100), &flipped, 1) == 0, "flip 1 bit in block 9");

    /* Read must detect CRC-32 corruption and report block 9 */
    CHECK(exsc_blockcard_get(&card, "D", rd, sizeof(rd), &rd_len, &corrupt_blk) == EXSC_BC_ERR_CORRUPT,
          "corrupted data block detected via CRC-32");
    CHECK(corrupt_blk == 9, "reported exact corrupted block index 9");

    /* Reject marking system blocks 0..4 as bad */
    CHECK(exsc_blockcard_mark_bad(&card, 0) == EXSC_BC_ERR_SYSTEM_BLK, "cannot mark superblock bad");
    CHECK(exsc_blockcard_mark_bad(&card, 4) == EXSC_BC_ERR_SYSTEM_BLK, "cannot mark system FAT block bad");

    /* Scrub detects block 9, quarantines it (0xFFFE), drops D, frees siblings 6,7,10 */
    CHECK(exsc_blockcard_scrub(&card, &quarantined) == EXSC_BC_OK && quarantined == 1,
          "scrub quarantined 1 corrupted block");
    CHECK(card.fat[9] == EXSC_BC_FAT_BAD, "block 9 permanently marked EXSC_BC_FAT_BAD (0xFFFE)");
    CHECK(exsc_blockcard_stats(&card, &stats) == EXSC_BC_OK &&
          stats.bad_blocks == 1 && stats.used_blocks == 2 && stats.free_blocks == 56,
          "stats reflect 1 bad, 2 used (A,C), 56 free");
    CHECK(exsc_blockcard_inspect_grid(&card, grid, sizeof(grid)) == EXSC_BC_OK &&
          grid[9] == EXSC_BC_BLK_BAD, "grid reports block 9 as BAD");

    /* Fill remaining 56 free blocks to capacity; block 9 MUST never be allocated! */
    for (i = 0; i < 56; i++) {
        char nm[32];
        uint8_t b = (uint8_t)i;
        (void)snprintf(nm, sizeof(nm), "fill_%02u", i);
        CHECK(exsc_blockcard_put(&card, nm, &b, 1) == EXSC_BC_OK, "fill remaining free block");
    }
    {
        uint8_t extra = 0xFF;
        CHECK(exsc_blockcard_put(&card, "overflow", &extra, 1) == EXSC_BC_ERR_NO_SPACE,
              "card full: quarantined block 9 never allocated");
    }
    CHECK(card.fat[9] == EXSC_BC_FAT_BAD, "block 9 still BAD at 100% capacity");

    /* Reopen from disk and confirm permanent quarantine persisted */
    exsc_blockcard_close(&card);
    CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_OK, "reopen full card read-only");
    CHECK(card.fat[9] == EXSC_BC_FAT_BAD, "block 9 quarantine survives disk reopen");
    exsc_blockcard_close(&card);
    (void)unlink(card_path);
}

/* ---- 4. Atomic crash recovery & FAT tampering red-team ---- */
static void test_crash_recovery_and_tampering(const char *tmp_dir)
{
    char card_path[512];
    exsc_blockcard_t card;
    uint8_t saved_slot_a_dir[EXSC_BC_BLOCK_SIZE];
    uint8_t saved_slot_a_fat[EXSC_BC_BLOCK_SIZE];
    uint8_t saved_slot_b_fat[EXSC_BC_BLOCK_SIZE];
    uint8_t junk[EXSC_BC_BLOCK_SIZE];
    uint8_t rd[64];
    size_t rd_len = 0;

    (void)snprintf(card_path, sizeof(card_path), "%s/crash.card", tmp_dir);
    (void)unlink(card_path);

    CHECK(exsc_blockcard_format(tmp_dir, card_path, 64) == EXSC_BC_OK, "format crash card");
    CHECK(exsc_blockcard_open(&card, card_path, 0) == EXSC_BC_OK, "open crash card");

    /* gen 1 (Slot A, empty) -> put v1 -> gen 2 (Slot B) -> update v2 -> gen 3 (Slot A) */
    CHECK(exsc_blockcard_put(&card, "cfg", (const uint8_t *)"version_1", 9) == EXSC_BC_OK, "commit v1 -> Slot B (gen 2)");
    CHECK(card.active_slot == 2 && card.commit_gen == 2, "active slot is B, gen 2");
    CHECK(exsc_blockcard_put(&card, "cfg", (const uint8_t *)"version_2", 9) == EXSC_BC_OK, "commit v2 -> Slot A (gen 3)");
    CHECK(card.active_slot == 1 && card.commit_gen == 3, "active slot is A, gen 3");
    exsc_blockcard_close(&card);

    /* Save intact Slot A (Blocks 1, 3) and Slot B FAT (Block 4) */
    CHECK(file_pread(card_path, 1 * 4096, saved_slot_a_dir, 4096) == 0, "save Slot A dir");
    CHECK(file_pread(card_path, 3 * 4096, saved_slot_a_fat, 4096) == 0, "save Slot A fat");
    CHECK(file_pread(card_path, 4 * 4096, saved_slot_b_fat, 4096) == 0, "save Slot B fat");

    /* Case A: Tear/corrupt active Slot A directory (Block 1) -> fallback to intact Slot B (v1) */
    memset(junk, 0xDE, sizeof(junk));
    CHECK(file_pwrite(card_path, 1 * 4096, junk, 4096) == 0, "tear Slot A dir");
    CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_OK, "mount recovers via intact Slot B");
    CHECK(card.active_slot == 2 && card.commit_gen == 2, "fell back to Slot B gen 2");
    CHECK(exsc_blockcard_get(&card, "cfg", rd, sizeof(rd), &rd_len, NULL) == EXSC_BC_OK &&
          rd_len == 9 && memcmp(rd, "version_1", 9) == 0, "v1 intact with zero data loss");
    exsc_blockcard_close(&card);

    /* Restore Slot A dir; Case B: Tear active Slot A FAT (Block 3) -> fallback to Slot B */
    CHECK(file_pwrite(card_path, 1 * 4096, saved_slot_a_dir, 4096) == 0, "restore Slot A dir");
    CHECK(file_pwrite(card_path, 3 * 4096, junk, 4096) == 0, "tear Slot A fat");
    CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_OK, "mount recovers when Slot A FAT torn");
    CHECK(card.active_slot == 2 && card.commit_gen == 2, "fell back to Slot B gen 2 on torn FAT");
    exsc_blockcard_close(&card);

    /* Case C: Mismatched commit_gen between Slot A Dir (gen 3) and Slot A FAT (gen 99, valid CRC) */
    {
        uint8_t bad_fat[4096];
        memcpy(bad_fat, saved_slot_a_fat, 4096);
        put_le64_local(bad_fat + 8, UINT64_C(99));
        put_le32_local(bad_fat + 4092, local_crc32(bad_fat, 4092));
        CHECK(file_pwrite(card_path, 3 * 4096, bad_fat, 4096) == 0, "write mismatched-gen Slot A FAT");
        CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_OK, "mismatched Slot A rejected -> falls back to B");
        CHECK(card.active_slot == 2 && card.commit_gen == 2, "Slot B chosen when Slot A gen mismatched");
        exsc_blockcard_close(&card);
    }

    /* Case D: Corrupt Slot B too, then test FAT tampering on Slot A (valid CRC, bad FAT) */
    CHECK(file_pwrite(card_path, 4 * 4096, junk, 4096) == 0, "invalidate Slot B FAT");

    /* D1: FAT cycle in Slot A */
    {
        uint8_t cyc_fat[4096];
        memcpy(cyc_fat, saved_slot_a_fat, 4096);
        put_le16_local(cyc_fat + 32 + 5 * 2, 6);
        put_le16_local(cyc_fat + 32 + 6 * 2, 5);
        put_le32_local(cyc_fat + 4092, local_crc32(cyc_fat, 4092));
        CHECK(file_pwrite(card_path, 3 * 4096, cyc_fat, 4096) == 0, "inject FAT cycle with valid CRC");
        CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_ERR_CORRUPT, "mount rejects FAT cycle");
    }

    /* D2: Out-of-range pointer in Slot A */
    {
        uint8_t oor_fat[4096];
        memcpy(oor_fat, saved_slot_a_fat, 4096);
        put_le16_local(oor_fat + 32 + 5 * 2, 500);
        put_le32_local(oor_fat + 4092, local_crc32(oor_fat, 4092));
        CHECK(file_pwrite(card_path, 3 * 4096, oor_fat, 4096) == 0, "inject out-of-range FAT pointer");
        CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_ERR_CORRUPT, "mount rejects out-of-range FAT pointer");
    }

    /* D3: System-block overwrite in Slot A */
    {
        uint8_t sys_fat[4096];
        memcpy(sys_fat, saved_slot_a_fat, 4096);
        put_le16_local(sys_fat + 32 + 0 * 2, EXSC_BC_FAT_FREE);
        put_le32_local(sys_fat + 4092, local_crc32(sys_fat, 4092));
        CHECK(file_pwrite(card_path, 3 * 4096, sys_fat, 4096) == 0, "inject system-block FAT overwrite");
        CHECK(exsc_blockcard_open(&card, card_path, 1) == EXSC_BC_ERR_CORRUPT, "mount rejects system-block overwrite");
    }

    (void)unlink(card_path);
}

/* ---- 5. Full 3-node loopback UDP mesh with EXSC_MESH_STORE_BLOCKCARD ---- */
static void rm_node_dir(const char *dir)
{
    char p[512];
    (void)snprintf(p, sizeof(p), "%s/node.exsk", dir); (void)unlink(p);
    (void)snprintf(p, sizeof(p), "%s/mesh.card", dir); (void)unlink(p);
    (void)rmdir(dir);
}

static void test_three_node_mesh_blockcard(unsigned char *cap, const char *tmp_dir)
{
    char dir_a[512], dir_b[512], dir_c[512], card_a[560];
    uint8_t kek_a[32], kek_b[32], kek_c[32];
    exsc_endpoint_t bind0, ep_a, ep_b, ep_c;
    exsc_mesh_node_t *alice = (exsc_mesh_node_t *)calloc(1, sizeof(*alice));
    exsc_mesh_node_t *bob   = (exsc_mesh_node_t *)calloc(1, sizeof(*bob));
    exsc_mesh_node_t *carol = (exsc_mesh_node_t *)calloc(1, sizeof(*carol));
    char ha[65], hb[65], hc[65];
    char json[2048];
    struct stat sb;
    uint64_t sid_before = 0, sid_after = 0;
    int tries;

    memset(kek_a, 0x31, 32);
    memset(kek_b, 0x32, 32);
    memset(kek_c, 0x33, 32);
    (void)snprintf(dir_a, sizeof(dir_a), "%s/bc_node_a", tmp_dir);
    (void)snprintf(dir_b, sizeof(dir_b), "%s/bc_node_b", tmp_dir);
    (void)snprintf(dir_c, sizeof(dir_c), "%s/bc_node_c", tmp_dir);
    (void)snprintf(card_a, sizeof(card_a), "%s/mesh.card", dir_a);
    rm_node_dir(dir_a); rm_node_dir(dir_b); rm_node_dir(dir_c);

    CHECK(exsc_addr_parse("127.0.0.1", 9, 0, EXSC_ADDR_POLICY_NUMERIC_ONLY, EXSC_ADDR_FLAG_ALLOW_PORT_ZERO, &bind0) == EXSC_MESH_OK, "parse loopback bind ep");

    /* Start 3 nodes using EXSC_MESH_STORE_BLOCKCARD */
    CHECK(exsc_mesh_node_start_from_disk_with_backend(
              alice, cap, dir_a, kek_a, 1, EXSC_MESH_STORE_BLOCKCARD, &bind0, NULL) == EXSC_CTRL_OK,
          "start alice with BLOCKCARD backend");
    CHECK(exsc_mesh_node_start_from_disk_with_backend(
              bob,   cap, dir_b, kek_b, 1, EXSC_MESH_STORE_BLOCKCARD, &bind0, NULL) == EXSC_CTRL_OK,
          "start bob with BLOCKCARD backend");
    CHECK(exsc_mesh_node_start_from_disk_with_backend(
              carol, cap, dir_c, kek_c, 1, EXSC_MESH_STORE_BLOCKCARD, &bind0, NULL) == EXSC_CTRL_OK,
          "start carol with BLOCKCARD backend");

    CHECK(stat(card_a, &sb) == 0 && (sb.st_mode & 0777) == 0600 && sb.st_size == (off_t)(64 * 4096),
          "alice created 0600 256 KiB mesh.card");
    CHECK(alice->state.restart_generation == 1 && bob->state.restart_generation == 1,
          "initial restart_generation == 1 on BlockCard");

    ep_a = exsc_mesh_worker_local_endpoint(&alice->worker);
    ep_b = exsc_mesh_worker_local_endpoint(&bob->worker);
    ep_c = exsc_mesh_worker_local_endpoint(&carol->worker);
    hex32(alice->key.pub_key, ha);
    hex32(bob->key.pub_key, hb);
    hex32(carol->key.pub_key, hc);

    /* Apply canonical JSON peer-map to all 3 nodes */
    (void)snprintf(json, sizeof(json),
        "{\"version\":1,\"epoch\":1,\"peers\":["
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false}],"
        "\"revoked\":[]}",
        ha, (unsigned)ep_a.port, hb, (unsigned)ep_b.port, hc, (unsigned)ep_c.port);

    CHECK(exsc_mesh_node_apply_peermap_json(alice, json, strlen(json)) == EXSC_CTRL_OK, "alice applies peermap to BlockCard");
    CHECK(exsc_mesh_node_apply_peermap_json(bob,   json, strlen(json)) == EXSC_CTRL_OK, "bob applies peermap to BlockCard");
    CHECK(exsc_mesh_node_apply_peermap_json(carol, json, strlen(json)) == EXSC_CTRL_OK, "carol applies peermap to BlockCard");

    /* Establish Alice <-> Bob and Alice <-> Carol over loopback UDP */
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, bob->key.pub_key) == EXSC_MESH_OK, "alice initiates bob");
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, carol->key.pub_key) == EXSC_MESH_OK, "alice initiates carol");

    for (tries = 0; tries < 100; tries++) {
        exsc_peer_snapshot_t sb_snap, sc_snap;
        memset(&sb_snap, 0, sizeof(sb_snap));
        memset(&sc_snap, 0, sizeof(sc_snap));
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb_snap);
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, carol->key.pub_key, &sc_snap);
        if (sb_snap.state == EXSC_PEER_ESTABLISHED && sc_snap.state == EXSC_PEER_ESTABLISHED) break;
        sleep_ms(10);
    }
    {
        exsc_peer_snapshot_t sb_snap, sc_snap;
        memset(&sb_snap, 0, sizeof(sb_snap));
        memset(&sc_snap, 0, sizeof(sc_snap));
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb_snap) == EXSC_MESH_OK &&
              sb_snap.state == EXSC_PEER_ESTABLISHED, "alice<->bob established");
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, carol->key.pub_key, &sc_snap) == EXSC_MESH_OK &&
              sc_snap.state == EXSC_PEER_ESTABLISHED, "alice<->carol established");
    }

    pthread_mutex_lock(&alice->worker.mgr_lock);
    {
        int32_t idx = exsc_session_mgr_find_by_pubkey(&alice->mgr, bob->key.pub_key);
        if (idx >= 0) sid_before = alice->mgr.peers[idx].sess.wire_session_id;
    }
    pthread_mutex_unlock(&alice->worker.mgr_lock);
    CHECK(sid_before != 0, "alice<->bob wire_session_id non-zero before restart");

    /* Send encrypted message Alice -> Bob */
    {
        const uint8_t msg[] = "blockcard-mesh-ping-1";
        exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
        CHECK(exsc_mesh_worker_enqueue_send(&alice->worker, bob->key.pub_key, msg, sizeof(msg)) == EXSC_MESH_OK,
              "alice sends encrypted msg to bob");
        CHECK(rx != NULL && exsc_mesh_worker_pop_rx(&bob->worker, rx, 1000) == EXSC_MESH_OK &&
              rx->len == sizeof(msg) && memcmp(rx->data, msg, sizeof(msg)) == 0,
              "bob receives encrypted msg before restart");
        free(rx);
    }

    /* Durably revoke Carol on Alice & Bob (persisted to mesh.card) */
    CHECK(exsc_mesh_node_revoke_peer_durable(alice, carol->key.pub_key, 99) == EXSC_CTRL_OK,
          "alice durably revokes carol on BlockCard");
    CHECK(exsc_mesh_node_revoke_peer_durable(bob, carol->key.pub_key, 99) == EXSC_CTRL_OK,
          "bob durably revokes carol on BlockCard");

    /* Simulate crash & full disk restart of Alice and Bob strictly from mesh.card */
    exsc_mesh_node_destroy(alice);
    exsc_mesh_node_destroy(bob);

    CHECK(exsc_mesh_node_start_from_disk_with_backend(
              alice, cap, dir_a, kek_a, 0, EXSC_MESH_STORE_BLOCKCARD, &ep_a, NULL) == EXSC_CTRL_OK,
          "restart alice strictly from mesh.card");
    CHECK(exsc_mesh_node_start_from_disk_with_backend(
              bob,   cap, dir_b, kek_b, 0, EXSC_MESH_STORE_BLOCKCARD, &ep_b, NULL) == EXSC_CTRL_OK,
          "restart bob strictly from mesh.card");

    CHECK(alice->state.restart_generation == 2 && bob->state.restart_generation == 2,
          "restart_generation bumped to 2 on BlockCard");
    CHECK(exsc_mesh_state_is_revoked(&alice->state, carol->key.pub_key),
          "alice remembers carol revocation from mesh.card");
    CHECK(exsc_mesh_state_is_revoked(&bob->state, carol->key.pub_key),
          "bob remembers carol revocation from mesh.card");

    /* Attempt to resurrect Carol via a higher-epoch peer-map JSON -> MUST remain revoked! */
    (void)snprintf(json, sizeof(json),
        "{\"version\":1,\"epoch\":99,\"peers\":["
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false},"
        "{\"pubkey\":\"%s\",\"host\":\"127.0.0.1\",\"port\":%u,\"pinned\":false}],"
        "\"revoked\":[]}",
        hb, (unsigned)ep_b.port, hc, (unsigned)ep_c.port);
    CHECK(exsc_mesh_node_apply_peermap_json(alice, json, strlen(json)) == EXSC_CTRL_OK,
          "apply higher-epoch peermap attempting to re-add carol");
    CHECK(exsc_mesh_state_is_revoked(&alice->state, carol->key.pub_key),
          "revoked carol CANNOT be resurrected on BlockCard");

    /* Re-establish fresh Noise_KK session between restarted Alice & Bob */
    CHECK(exsc_mesh_worker_enqueue_init(&alice->worker, bob->key.pub_key) == EXSC_MESH_OK,
          "restarted alice re-initiates bob");
    for (tries = 0; tries < 100; tries++) {
        exsc_peer_snapshot_t sb_snap;
        memset(&sb_snap, 0, sizeof(sb_snap));
        (void)exsc_mesh_worker_peer_snapshot(&alice->worker, bob->key.pub_key, &sb_snap);
        if (sb_snap.state == EXSC_PEER_ESTABLISHED) break;
        sleep_ms(10);
    }
    pthread_mutex_lock(&alice->worker.mgr_lock);
    {
        int32_t idx = exsc_session_mgr_find_by_pubkey(&alice->mgr, bob->key.pub_key);
        if (idx >= 0) sid_after = alice->mgr.peers[idx].sess.wire_session_id;
    }
    pthread_mutex_unlock(&alice->worker.mgr_lock);
    CHECK(sid_after != 0 && sid_after != sid_before, "fresh Noise_KK session after BlockCard restart");

    /* Verify resumed encrypted traffic Alice -> Bob */
    {
        const uint8_t msg2[] = "blockcard-mesh-post-restart";
        exsc_mesh_rx_item_t *rx = (exsc_mesh_rx_item_t *)calloc(1, sizeof(*rx));
        CHECK(exsc_mesh_worker_enqueue_send(&alice->worker, bob->key.pub_key, msg2, sizeof(msg2)) == EXSC_MESH_OK,
              "alice sends encrypted msg after restart");
        CHECK(rx != NULL && exsc_mesh_worker_pop_rx(&bob->worker, rx, 1000) == EXSC_MESH_OK &&
              rx->len == sizeof(msg2) && memcmp(rx->data, msg2, sizeof(msg2)) == 0,
              "bob receives encrypted msg after BlockCard restart");
        free(rx);
    }

    /* Verify Carol's handshake/traffic to restarted Alice is permanently rejected */
    (void)exsc_mesh_worker_enqueue_init(&carol->worker, alice->key.pub_key);
    sleep_ms(80);
    {
        exsc_peer_snapshot_t sc_snap;
        memset(&sc_snap, 0, sizeof(sc_snap));
        CHECK(exsc_mesh_worker_peer_snapshot(&alice->worker, carol->key.pub_key, &sc_snap) == EXSC_MESH_OK &&
              sc_snap.state == EXSC_PEER_REVOKED,
              "revoked carol stays permanently rejected by restarted alice");
    }

    exsc_mesh_node_destroy(alice);
    exsc_mesh_node_destroy(bob);
    exsc_mesh_node_destroy(carol);
    free(alice);
    free(bob);
    free(carol);
    rm_node_dir(dir_a); rm_node_dir(dir_b); rm_node_dir(dir_c);
}

int main(void)
{
    unsigned char cap_storage[EXSC_CRYPTO_CAP_SIZE];
    char tmp_dir[] = "/tmp/exsc_bc_XXXXXX";

    memset(cap_storage, 0, sizeof(cap_storage));
    if (mkdtemp(tmp_dir) == NULL) {
        perror("mkdtemp");
        return 1;
    }
    CHECK(exsc_crypto_init(cap_storage, 1) == EXSC_CRYPTO_OK, "crypto cap init");

    test_exsc_core();
    test_rounding_and_grid(tmp_dir);
    test_fragmentation_and_quarantine(tmp_dir);
    test_crash_recovery_and_tampering(tmp_dir);
    test_three_node_mesh_blockcard(cap_storage, tmp_dir);

    CHECK(exsc_crypto_revoke(cap_storage) == EXSC_CRYPTO_OK, "crypto cap revoke");
    (void)rmdir(tmp_dir);
    printf("pass: %llu, fail: %llu\n",
           (unsigned long long)(g_checks - g_fails),
           (unsigned long long)g_fails);
    return (g_fails == 0) ? 0 : 1;
}
