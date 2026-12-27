/* examples/mesh/exsc_blockcard.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 */
#define _POSIX_C_SOURCE 200809L

#include "exsc_blockcard.h"
#include "blockcard.h"

#include <errno.h>
#include <fcntl.h>
#include <openssl/rand.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define BC_FORMAT_VERSION UINT32_C(1)

/* ---- Little-endian serialization helpers ---- */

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

/* CRC-32/ISO-HDLC (reflected polynomial 0xEDB88320) */
static uint32_t bc_crc32_update(uint32_t c, const uint8_t *data, size_t len)
{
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
    return c;
}

static uint32_t bc_crc32(const uint8_t *data, size_t len)
{
    return bc_crc32_update(UINT32_C(0xFFFFFFFF), data, len) ^ UINT32_C(0xFFFFFFFF);
}

static uint32_t bc_data_block_crc32(const uint8_t blk[EXSC_BC_BLOCK_SIZE])
{
    uint32_t c = UINT32_C(0xFFFFFFFF);
    c = bc_crc32_update(c, blk, 28U);
    c = bc_crc32_update(c, blk + 32U, EXSC_BC_BLOCK_SIZE - 32U);
    return c ^ UINT32_C(0xFFFFFFFF);
}

/* ---- Low-level POSIX I/O helpers ---- */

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
        done += (size_t)n;
    }
    return 0;
}

static int read_all_at(int fd, off_t off, uint8_t *buf, size_t len)
{
    size_t done = 0;
    while (done < len) {
        ssize_t n = pread(fd, buf + done, len - done, off + (off_t)done);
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
    int dfd = open(dir_path, O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    int rc;
    if (dfd < 0) {
        return -1;
    }
    rc = fsync(dfd);
    (void)close(dfd);
    return rc;
}

static int valid_entry_name(const char *name)
{
    size_t i, len;
    if (name == NULL || name[0] == '\0') {
        return 0;
    }
    len = strlen(name);
    if (len == 0 || len > EXSC_BC_MAX_NAME_LEN) {
        return 0;
    }
    for (i = 0; i < len; i++) {
        unsigned char ch = (unsigned char)name[i];
        if (ch < 0x20U || ch > 0x7EU) {
            return 0;
        }
    }
    return 1;
}

/* ---- Block encoding / decoding ---- */

static void encode_superblock(
    uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t total_blocks,
    const uint8_t card_uuid[16])
{
    memset(blk, 0, EXSC_BC_BLOCK_SIZE);
    blk[0] = 'E'; blk[1] = 'X'; blk[2] = 'B'; blk[3] = 'C';
    put_le32(blk + 4, BC_FORMAT_VERSION);
    put_le32(blk + 8, EXSC_BC_BLOCK_SIZE);
    put_le32(blk + 12, total_blocks);
    put_le32(blk + 16, EXSC_BC_SYSTEM_BLOCKS);
    put_le32(blk + 20, EXSC_BC_DATA_PAYLOAD);
    memcpy(blk + 24, card_uuid, 16);
    put_le32(blk + 40, bc_crc32(blk, 40U));
}

static int decode_superblock(
    const uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t *total_blocks_out,
    uint8_t card_uuid_out[16])
{
    uint32_t ver, bsz, tot, sys, pay, crc;
    if (blk[0] != 'E' || blk[1] != 'X' || blk[2] != 'B' || blk[3] != 'C') {
        return -1;
    }
    crc = get_le32(blk + 40);
    if (crc != bc_crc32(blk, 40U)) {
        return -1;
    }
    ver = get_le32(blk + 4);
    bsz = get_le32(blk + 8);
    tot = get_le32(blk + 12);
    sys = get_le32(blk + 16);
    pay = get_le32(blk + 20);
    if (ver != BC_FORMAT_VERSION ||
        bsz != EXSC_BC_BLOCK_SIZE ||
        sys != EXSC_BC_SYSTEM_BLOCKS ||
        pay != EXSC_BC_DATA_PAYLOAD ||
        tot < EXSC_BC_MIN_BLOCKS ||
        tot > EXSC_BC_MAX_BLOCKS) {
        return -1;
    }
    *total_blocks_out = tot;
    memcpy(card_uuid_out, blk + 24, 16);
    return 0;
}

static void encode_dir_slot(
    uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t slot, /* 1 = A, 2 = B */
    uint64_t commit_gen,
    uint32_t entry_count,
    const exsc_bc_dirent_t entries[EXSC_BC_MAX_ENTRIES])
{
    uint32_t i;
    memset(blk, 0, EXSC_BC_BLOCK_SIZE);
    blk[0] = 'B'; blk[1] = 'C'; blk[2] = 'D';
    blk[3] = (slot == 1U) ? 'A' : 'B';
    put_le32(blk + 4, BC_FORMAT_VERSION);
    put_le64(blk + 8, commit_gen);
    put_le32(blk + 16, entry_count);
    put_le32(blk + 20, 0U);

    for (i = 0; i < entry_count && i < EXSC_BC_MAX_ENTRIES; i++) {
        uint8_t *e = blk + 32U + (size_t)i * 64U;
        size_t nlen = strlen(entries[i].name);
        if (nlen > EXSC_BC_MAX_NAME_LEN) {
            nlen = EXSC_BC_MAX_NAME_LEN;
        }
        memcpy(e, entries[i].name, nlen);
        put_le64(e + 32, entries[i].byte_len);
        put_le32(e + 40, entries[i].block_count);
        put_le16(e + 44, entries[i].head_block);
        put_le16(e + 46, entries[i].flags);
        put_le32(e + 48, entries[i].entry_crc32);
    }
    put_le32(blk + 4092U, bc_crc32(blk, 4092U));
}

static int decode_dir_slot(
    const uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t expected_slot,
    uint64_t *commit_gen_out,
    uint32_t *entry_count_out,
    exsc_bc_dirent_t entries_out[EXSC_BC_MAX_ENTRIES])
{
    uint32_t ver, cnt, i;
    char tag = (expected_slot == 1U) ? 'A' : 'B';

    if (blk[0] != 'B' || blk[1] != 'C' || blk[2] != 'D' || blk[3] != (uint8_t)tag) {
        return -1;
    }
    if (get_le32(blk + 4092U) != bc_crc32(blk, 4092U)) {
        return -1;
    }
    ver = get_le32(blk + 4);
    cnt = get_le32(blk + 16);
    if (ver != BC_FORMAT_VERSION || cnt > EXSC_BC_MAX_ENTRIES) {
        return -1;
    }
    *commit_gen_out = get_le64(blk + 8);
    *entry_count_out = cnt;
    memset(entries_out, 0, sizeof(exsc_bc_dirent_t) * EXSC_BC_MAX_ENTRIES);

    for (i = 0; i < cnt; i++) {
        const uint8_t *e = blk + 32U + (size_t)i * 64U;
        uint32_t j;
        if (e[EXSC_BC_MAX_NAME_LEN] != 0U) {
            return -1;
        }
        memcpy(entries_out[i].name, e, EXSC_BC_MAX_NAME_LEN + 1U);
        if (!valid_entry_name(entries_out[i].name)) {
            return -1;
        }
        /* Reject duplicate entry names */
        for (j = 0; j < i; j++) {
            if (strcmp(entries_out[j].name, entries_out[i].name) == 0) {
                return -1;
            }
        }
        entries_out[i].byte_len    = get_le64(e + 32);
        entries_out[i].block_count = get_le32(e + 40);
        entries_out[i].head_block  = get_le16(e + 44);
        entries_out[i].flags       = get_le16(e + 46);
        entries_out[i].entry_crc32 = get_le32(e + 48);
        if ((entries_out[i].flags & EXSC_BC_ENTRY_USED) == 0U) {
            return -1;
        }
    }
    return 0;
}

static void encode_fat_slot(
    uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t slot, /* 1 = A, 2 = B */
    uint64_t commit_gen,
    uint32_t total_blocks,
    const uint16_t fat[EXSC_BC_MAX_BLOCKS])
{
    uint32_t i;
    uint32_t bad_cnt = (uint32_t)exs_tabula_numera_malos((unsigned char *)fat, (uint64_t)total_blocks);

    memset(blk, 0, EXSC_BC_BLOCK_SIZE);
    blk[0] = 'B'; blk[1] = 'C'; blk[2] = 'F';
    blk[3] = (slot == 1U) ? 'A' : 'B';
    put_le32(blk + 4, BC_FORMAT_VERSION);
    put_le64(blk + 8, commit_gen);
    put_le32(blk + 16, total_blocks);
    put_le32(blk + 20, bad_cnt);

    for (i = 0; i < total_blocks && i < EXSC_BC_MAX_BLOCKS; i++) {
        put_le16(blk + 32U + (size_t)i * 2U, fat[i]);
    }
    put_le32(blk + 4092U, bc_crc32(blk, 4092U));
}

static int decode_fat_slot(
    const uint8_t blk[EXSC_BC_BLOCK_SIZE],
    uint32_t expected_slot,
    uint32_t expected_total_blocks,
    uint64_t *commit_gen_out,
    uint16_t fat_out[EXSC_BC_MAX_BLOCKS])
{
    uint32_t ver, tot, i;
    char tag = (expected_slot == 1U) ? 'A' : 'B';

    if (blk[0] != 'B' || blk[1] != 'C' || blk[2] != 'F' || blk[3] != (uint8_t)tag) {
        return -1;
    }
    if (get_le32(blk + 4092U) != bc_crc32(blk, 4092U)) {
        return -1;
    }
    ver = get_le32(blk + 4);
    tot = get_le32(blk + 16);
    if (ver != BC_FORMAT_VERSION || tot != expected_total_blocks) {
        return -1;
    }
    *commit_gen_out = get_le64(blk + 8);
    memset(fat_out, 0, sizeof(uint16_t) * EXSC_BC_MAX_BLOCKS);
    for (i = 0; i < tot; i++) {
        fat_out[i] = get_le16(blk + 32U + (size_t)i * 2U);
    }
    return 0;
}

/* Cross-validate a decoded (Dir, FAT) pair using pure Exsecutor blockcard.exsc:
 * - commit_gen must match and be >= 1
 * - FAT must pass exs_tabula_fat_proba
 * - Every entry's block_count must match exs_tabula_truncos_computa
 * - Every entry's chain must pass exs_tabula_catena_proba
 * - No two entries may share a block, and no orphan allocated blocks may exist */
static int validate_slot_pair(
    uint32_t total_blocks,
    uint64_t dir_gen,
    uint64_t fat_gen,
    uint32_t entry_count,
    const exsc_bc_dirent_t entries[EXSC_BC_MAX_ENTRIES],
    const uint16_t fat[EXSC_BC_MAX_BLOCKS])
{
    uint8_t owned[EXSC_BC_MAX_BLOCKS];
    uint32_t i;

    if (dir_gen == 0U || dir_gen != fat_gen) {
        return -1;
    }
    if (exs_tabula_fat_proba((unsigned char *)fat, (uint64_t)total_blocks) != 0U) {
        return -1;
    }
    memset(owned, 0, sizeof(owned));

    for (i = 0; i < entry_count; i++) {
        uint64_t expected_blks = exs_tabula_truncos_computa(
            entries[i].byte_len, EXSC_BC_DATA_PAYLOAD);
        uint16_t cur;
        uint32_t step;

        if (expected_blks != (uint64_t)entries[i].block_count) {
            return -1;
        }
        if (exs_tabula_catena_proba(
                (unsigned char *)fat,
                (uint64_t)total_blocks,
                (uint64_t)entries[i].head_block,
                (uint64_t)entries[i].block_count) != 0U) {
            return -1;
        }

        cur = entries[i].head_block;
        for (step = 0; step < entries[i].block_count; step++) {
            if (cur < EXSC_BC_SYSTEM_BLOCKS || cur >= total_blocks) {
                return -1;
            }
            if (owned[cur]) {
                return -1; /* Cross-linked block! */
            }
            owned[cur] = 1U;
            cur = fat[cur];
        }
    }

    /* Ensure every allocated user block in FAT is owned by a directory entry */
    for (i = EXSC_BC_SYSTEM_BLOCKS; i < total_blocks; i++) {
        if (fat[i] != EXSC_BC_FAT_FREE && fat[i] != EXSC_BC_FAT_BAD) {
            if (!owned[i]) {
                return -1;
            }
        }
    }
    return 0;
}

/* Commit updated (entries, fat) to the INACTIVE (Dir, FAT) slot pair + fsync. */
static uint64_t commit_metadata_atomic(
    exsc_blockcard_t *card,
    uint32_t new_entry_count,
    const exsc_bc_dirent_t new_entries[EXSC_BC_MAX_ENTRIES],
    const uint16_t new_fat[EXSC_BC_MAX_BLOCKS])
{
    uint8_t dir_blk[EXSC_BC_BLOCK_SIZE];
    uint8_t fat_blk[EXSC_BC_BLOCK_SIZE];
    uint32_t next_slot = (card->active_slot == 1U) ? 2U : 1U;
    uint64_t next_gen  = card->commit_gen + 1U;
    off_t dir_off = (off_t)((next_slot == 1U) ? 1U : 2U) * (off_t)EXSC_BC_BLOCK_SIZE;
    off_t fat_off = (off_t)((next_slot == 1U) ? 3U : 4U) * (off_t)EXSC_BC_BLOCK_SIZE;

    if (validate_slot_pair(card->total_blocks, next_gen, next_gen,
                           new_entry_count, new_entries, new_fat) != 0) {
        return EXSC_BC_ERR_CORRUPT;
    }

    encode_dir_slot(dir_blk, next_slot, next_gen, new_entry_count, new_entries);
    encode_fat_slot(fat_blk, next_slot, next_gen, card->total_blocks, new_fat);

    if (write_all_at(card->fd, dir_off, dir_blk, EXSC_BC_BLOCK_SIZE) != 0 ||
        write_all_at(card->fd, fat_off, fat_blk, EXSC_BC_BLOCK_SIZE) != 0 ||
        fsync(card->fd) != 0) {
        return EXSC_BC_ERR_IO;
    }

    card->active_slot = next_slot;
    card->commit_gen  = next_gen;
    card->entry_count = new_entry_count;
    memcpy(card->entries, new_entries, sizeof(card->entries));
    memcpy(card->fat, new_fat, sizeof(card->fat));
    return EXSC_BC_OK;
}

/* ---- Public API ---- */

uint64_t exsc_blockcard_format(
    const char *dir_path,
    const char *card_path,
    uint32_t total_blocks)
{
    uint8_t blk[EXSC_BC_BLOCK_SIZE];
    uint8_t uuid[16];
    uint16_t fat[EXSC_BC_MAX_BLOCKS];
    exsc_bc_dirent_t entries[EXSC_BC_MAX_ENTRIES];
    char tmp_path[512];
    struct stat sb;
    int fd = -1;
    int n;
    uint32_t i;

    if (dir_path == NULL || card_path == NULL ||
        total_blocks < EXSC_BC_MIN_BLOCKS || total_blocks > EXSC_BC_MAX_BLOCKS) {
        return EXSC_BC_ERR_ARG;
    }
    if (lstat(card_path, &sb) == 0 && S_ISLNK(sb.st_mode)) {
        return EXSC_BC_ERR_SYMLINK;
    }
    if (RAND_bytes(uuid, (int)sizeof(uuid)) != 1) {
        return EXSC_BC_ERR_IO;
    }

    memset(entries, 0, sizeof(entries));
    memset(fat, 0, sizeof(fat));
    for (i = 0; i < EXSC_BC_SYSTEM_BLOCKS; i++) {
        fat[i] = EXSC_BC_FAT_SYSTEM;
    }
    for (i = EXSC_BC_SYSTEM_BLOCKS; i < total_blocks; i++) {
        fat[i] = EXSC_BC_FAT_FREE;
    }

    n = snprintf(tmp_path, sizeof(tmp_path), "%s/.blockcard.%lu.tmp",
                 dir_path, (unsigned long)getpid());
    if (n <= 0 || (size_t)n >= sizeof(tmp_path)) {
        return EXSC_BC_ERR_ARG;
    }
    (void)unlink(tmp_path);

    fd = open(tmp_path, O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0600);
    if (fd < 0) {
        return EXSC_BC_ERR_IO;
    }

    /* Block 0: Superblock */
    encode_superblock(blk, total_blocks, uuid);
    if (write_all_at(fd, 0, blk, EXSC_BC_BLOCK_SIZE) != 0) {
        goto fail;
    }
    /* Block 1: Dir Slot A (commit_gen = 1) */
    encode_dir_slot(blk, 1U, UINT64_C(1), 0U, entries);
    if (write_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 1, blk, EXSC_BC_BLOCK_SIZE) != 0) {
        goto fail;
    }
    /* Block 2: Dir Slot B (zeroed initially) */
    memset(blk, 0, EXSC_BC_BLOCK_SIZE);
    if (write_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 2, blk, EXSC_BC_BLOCK_SIZE) != 0) {
        goto fail;
    }
    /* Block 3: FAT Slot A (commit_gen = 1) */
    encode_fat_slot(blk, 1U, UINT64_C(1), total_blocks, fat);
    if (write_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 3, blk, EXSC_BC_BLOCK_SIZE) != 0) {
        goto fail;
    }
    /* Block 4..total_blocks-1: zeroed */
    memset(blk, 0, EXSC_BC_BLOCK_SIZE);
    for (i = 4U; i < total_blocks; i++) {
        if (write_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * (off_t)i, blk, EXSC_BC_BLOCK_SIZE) != 0) {
            goto fail;
        }
    }

    if (fsync(fd) != 0) {
        goto fail;
    }
    if (close(fd) != 0) {
        fd = -1;
        (void)unlink(tmp_path);
        return EXSC_BC_ERR_IO;
    }
    fd = -1;

    if (rename(tmp_path, card_path) != 0) {
        (void)unlink(tmp_path);
        return EXSC_BC_ERR_IO;
    }
    if (fsync_dir(dir_path) != 0) {
        return EXSC_BC_ERR_IO;
    }
    return EXSC_BC_OK;

fail:
    if (fd >= 0) {
        (void)close(fd);
    }
    (void)unlink(tmp_path);
    return EXSC_BC_ERR_IO;
}

uint64_t exsc_blockcard_open(
    exsc_blockcard_t *card,
    const char *card_path,
    int read_only)
{
    int fd = -1;
    int flags;
    struct stat st;
    uint8_t blk[EXSC_BC_BLOCK_SIZE];
    uint32_t total_blocks = 0;
    uint8_t uuid[16];

    uint64_t a_dir_gen = 0, a_fat_gen = 0;
    uint32_t a_cnt = 0;
    exsc_bc_dirent_t a_entries[EXSC_BC_MAX_ENTRIES];
    uint16_t a_fat[EXSC_BC_MAX_BLOCKS];
    int a_valid = 0;

    uint64_t b_dir_gen = 0, b_fat_gen = 0;
    uint32_t b_cnt = 0;
    exsc_bc_dirent_t b_entries[EXSC_BC_MAX_ENTRIES];
    uint16_t b_fat[EXSC_BC_MAX_BLOCKS];
    int b_valid = 0;

    uint64_t chosen;

    if (card == NULL || card_path == NULL) {
        return EXSC_BC_ERR_ARG;
    }
    memset(card, 0, sizeof(*card));
    card->fd = -1;

    flags = (read_only ? O_RDONLY : O_RDWR) | O_NOFOLLOW | O_CLOEXEC;
    fd = open(card_path, flags);
    if (fd < 0) {
        if (errno == ELOOP) {
            return EXSC_BC_ERR_SYMLINK;
        }
        return (errno == ENOENT) ? EXSC_BC_ERR_NOT_FOUND : EXSC_BC_ERR_IO;
    }
    if (fstat(fd, &st) != 0) {
        (void)close(fd);
        return EXSC_BC_ERR_IO;
    }
    if (!S_ISREG(st.st_mode)) {
        (void)close(fd);
        return EXSC_BC_ERR_CORRUPT;
    }

    /* Block 0: Superblock */
    if (read_all_at(fd, 0, blk, EXSC_BC_BLOCK_SIZE) != 0 ||
        decode_superblock(blk, &total_blocks, uuid) != 0) {
        (void)close(fd);
        return EXSC_BC_ERR_CORRUPT;
    }
    if (st.st_size != (off_t)total_blocks * (off_t)EXSC_BC_BLOCK_SIZE) {
        (void)close(fd);
        return EXSC_BC_ERR_CORRUPT;
    }

    /* Inspect Slot A: Blocks (1, 3) */
    if (read_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 1, blk, EXSC_BC_BLOCK_SIZE) == 0 &&
        decode_dir_slot(blk, 1U, &a_dir_gen, &a_cnt, a_entries) == 0 &&
        read_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 3, blk, EXSC_BC_BLOCK_SIZE) == 0 &&
        decode_fat_slot(blk, 1U, total_blocks, &a_fat_gen, a_fat) == 0 &&
        validate_slot_pair(total_blocks, a_dir_gen, a_fat_gen, a_cnt, a_entries, a_fat) == 0) {
        a_valid = 1;
    }

    /* Inspect Slot B: Blocks (2, 4) */
    if (read_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 2, blk, EXSC_BC_BLOCK_SIZE) == 0 &&
        decode_dir_slot(blk, 2U, &b_dir_gen, &b_cnt, b_entries) == 0 &&
        read_all_at(fd, (off_t)EXSC_BC_BLOCK_SIZE * 4, blk, EXSC_BC_BLOCK_SIZE) == 0 &&
        decode_fat_slot(blk, 2U, total_blocks, &b_fat_gen, b_fat) == 0 &&
        validate_slot_pair(total_blocks, b_dir_gen, b_fat_gen, b_cnt, b_entries, b_fat) == 0) {
        b_valid = 1;
    }

    /* Execute pure Exsecutor slot-selection policy */
    chosen = exs_tabula_eligere_locum(
        (uint64_t)a_valid, a_dir_gen,
        (uint64_t)b_valid, b_dir_gen);

    if (chosen == 0U) {
        (void)close(fd);
        return EXSC_BC_ERR_CORRUPT;
    }

    card->fd           = fd;
    card->read_only    = read_only ? 1 : 0;
    card->total_blocks = total_blocks;
    memcpy(card->card_uuid, uuid, 16);

    if (chosen == 1U) {
        card->active_slot = 1U;
        card->commit_gen  = a_dir_gen;
        card->entry_count = a_cnt;
        memcpy(card->entries, a_entries, sizeof(card->entries));
        memcpy(card->fat, a_fat, sizeof(card->fat));
    } else {
        card->active_slot = 2U;
        card->commit_gen  = b_dir_gen;
        card->entry_count = b_cnt;
        memcpy(card->entries, b_entries, sizeof(card->entries));
        memcpy(card->fat, b_fat, sizeof(card->fat));
    }
    return EXSC_BC_OK;
}

void exsc_blockcard_close(exsc_blockcard_t *card)
{
    if (card == NULL) {
        return;
    }
    if (card->fd >= 0) {
        (void)close(card->fd);
        card->fd = -1;
    }
}

uint64_t exsc_blockcard_put(
    exsc_blockcard_t *card,
    const char *name,
    const uint8_t *data,
    size_t len)
{
    uint64_t needed;
    uint64_t free_blks;
    uint16_t alloc_list[EXSC_BC_MAX_BLOCKS];
    uint32_t alloc_n = 0;
    uint32_t i;
    int existing_idx = -1;
    exsc_bc_dirent_t new_entries[EXSC_BC_MAX_ENTRIES];
    uint32_t new_entry_count;
    uint16_t new_fat[EXSC_BC_MAX_BLOCKS];
    uint64_t next_gen;
    uint32_t entry_crc;

    if (card == NULL || card->fd < 0 || !valid_entry_name(name) ||
        (len > 0U && data == NULL)) {
        return EXSC_BC_ERR_ARG;
    }
    if (card->read_only) {
        return EXSC_BC_ERR_READ_ONLY;
    }

    /* Strict rounding-up rule via pure Exsecutor blockcard.exsc */
    needed = exs_tabula_truncos_computa((uint64_t)len, EXSC_BC_DATA_PAYLOAD);
    free_blks = exs_tabula_numera_liberos((unsigned char *)card->fat, (uint64_t)card->total_blocks);
    if (needed > free_blks) {
        return EXSC_BC_ERR_NO_SPACE;
    }

    for (i = 0; i < card->entry_count; i++) {
        if (strcmp(card->entries[i].name, name) == 0) {
            existing_idx = (int)i;
            break;
        }
    }
    if (existing_idx < 0 && card->entry_count >= EXSC_BC_MAX_ENTRIES) {
        return EXSC_BC_ERR_DIR_FULL;
    }

    /* Select FREE blocks ONLY from the active FAT (Copy-on-Write: never overwrite live blocks).
     * Non-contiguous free blocks are naturally chained together. */
    for (i = EXSC_BC_SYSTEM_BLOCKS; i < card->total_blocks && alloc_n < (uint32_t)needed; i++) {
        if (card->fat[i] == EXSC_BC_FAT_FREE) {
            alloc_list[alloc_n++] = (uint16_t)i;
        }
    }
    if (alloc_n != (uint32_t)needed) {
        return EXSC_BC_ERR_NO_SPACE;
    }

    next_gen  = card->commit_gen + 1U;
    entry_crc = (len > 0U) ? bc_crc32(data, len) : bc_crc32((const uint8_t *)"", 0U);

    /* Phase 1: Write all new data blocks into FREE slots and fsync before metadata flip */
    for (i = 0; i < alloc_n; i++) {
        uint8_t blk[EXSC_BC_BLOCK_SIZE];
        size_t chunk_off = (size_t)i * EXSC_BC_DATA_PAYLOAD;
        size_t chunk_len = len - chunk_off;
        if (chunk_len > EXSC_BC_DATA_PAYLOAD) {
            chunk_len = EXSC_BC_DATA_PAYLOAD;
        }
        memset(blk, 0, sizeof(blk));
        blk[0] = 'B'; blk[1] = 'C'; blk[2] = 'D'; blk[3] = 'T';
        put_le32(blk + 4, (uint32_t)alloc_list[i]);
        put_le64(blk + 8, next_gen);
        put_le32(blk + 16, (uint32_t)chunk_len);
        put_le32(blk + 20, i);
        if (chunk_len > 0U) {
            memcpy(blk + 32U, data + chunk_off, chunk_len);
        }
        put_le32(blk + 28, bc_data_block_crc32(blk));

        if (write_all_at(card->fd,
                         (off_t)alloc_list[i] * (off_t)EXSC_BC_BLOCK_SIZE,
                         blk, EXSC_BC_BLOCK_SIZE) != 0) {
            return EXSC_BC_ERR_IO;
        }
    }
    if (alloc_n > 0U && fsync(card->fd) != 0) {
        return EXSC_BC_ERR_IO;
    }

    /* Phase 2: Build new Dir & FAT in memory */
    memcpy(new_entries, card->entries, sizeof(new_entries));
    new_entry_count = card->entry_count;
    memcpy(new_fat, card->fat, sizeof(new_fat));

    /* If updating an existing entry, free its old chain ONLY in the new FAT */
    if (existing_idx >= 0) {
        uint16_t cur = new_entries[existing_idx].head_block;
        uint32_t step;
        for (step = 0; step < new_entries[existing_idx].block_count; step++) {
            uint16_t nxt = new_fat[cur];
            new_fat[cur] = EXSC_BC_FAT_FREE;
            cur = nxt;
        }
    } else {
        existing_idx = (int)new_entry_count++;
    }

    /* Link newly written blocks into new_fat */
    for (i = 0; i < alloc_n; i++) {
        new_fat[alloc_list[i]] = (i + 1U < alloc_n) ? alloc_list[i + 1U] : EXSC_BC_FAT_EOF;
    }

    memset(&new_entries[existing_idx], 0, sizeof(new_entries[existing_idx]));
    strncpy(new_entries[existing_idx].name, name, EXSC_BC_MAX_NAME_LEN);
    new_entries[existing_idx].name[EXSC_BC_MAX_NAME_LEN] = '\0';
    new_entries[existing_idx].byte_len    = (uint64_t)len;
    new_entries[existing_idx].block_count = alloc_n;
    new_entries[existing_idx].head_block  = (alloc_n > 0U) ? alloc_list[0] : EXSC_BC_FAT_EOF;
    new_entries[existing_idx].flags       = EXSC_BC_ENTRY_USED;
    new_entries[existing_idx].entry_crc32 = entry_crc;

    /* Phase 3: Atomically commit inactive (Dir, FAT) slot pair + fsync */
    return commit_metadata_atomic(card, new_entry_count, new_entries, new_fat);
}

uint64_t exsc_blockcard_get(
    const exsc_blockcard_t *card,
    const char *name,
    uint8_t *out,
    size_t cap,
    size_t *out_len,
    uint16_t *corrupt_block_out)
{
    const exsc_bc_dirent_t *ent = NULL;
    uint32_t i;
    uint16_t cur;
    size_t written = 0;
    uint32_t crc;

    if (corrupt_block_out != NULL) {
        *corrupt_block_out = 0U;
    }
    if (card == NULL || card->fd < 0 || !valid_entry_name(name) || out_len == NULL) {
        return EXSC_BC_ERR_ARG;
    }

    for (i = 0; i < card->entry_count; i++) {
        if (strcmp(card->entries[i].name, name) == 0) {
            ent = &card->entries[i];
            break;
        }
    }
    if (ent == NULL) {
        return EXSC_BC_ERR_NOT_FOUND;
    }
    *out_len = (size_t)ent->byte_len;
    if (ent->byte_len > (uint64_t)cap) {
        return EXSC_BC_ERR_CAPACITY;
    }
    if (ent->byte_len > 0U && out == NULL) {
        return EXSC_BC_ERR_ARG;
    }

    if (exs_tabula_catena_proba(
            (unsigned char *)card->fat,
            (uint64_t)card->total_blocks,
            (uint64_t)ent->head_block,
            (uint64_t)ent->block_count) != 0U) {
        return EXSC_BC_ERR_CORRUPT;
    }

    cur = ent->head_block;
    for (i = 0; i < ent->block_count; i++) {
        uint8_t blk[EXSC_BC_BLOCK_SIZE];
        uint32_t bidx, dlen, seq, stored_crc;
        if (read_all_at(card->fd,
                        (off_t)cur * (off_t)EXSC_BC_BLOCK_SIZE,
                        blk, EXSC_BC_BLOCK_SIZE) != 0) {
            return EXSC_BC_ERR_IO;
        }
        bidx       = get_le32(blk + 4);
        dlen       = get_le32(blk + 16);
        seq        = get_le32(blk + 20);
        stored_crc = get_le32(blk + 28);

        if (blk[0] != 'B' || blk[1] != 'C' || blk[2] != 'D' || blk[3] != 'T' ||
            bidx != (uint32_t)cur ||
            seq != i ||
            dlen > EXSC_BC_DATA_PAYLOAD ||
            stored_crc != bc_data_block_crc32(blk) ||
            written + (size_t)dlen > (size_t)ent->byte_len) {
            if (corrupt_block_out != NULL) {
                *corrupt_block_out = cur;
            }
            return EXSC_BC_ERR_CORRUPT;
        }
        if (dlen > 0U) {
            memcpy(out + written, blk + 32U, dlen);
            written += (size_t)dlen;
        }
        cur = card->fat[cur];
    }

    if (written != (size_t)ent->byte_len) {
        return EXSC_BC_ERR_CORRUPT;
    }
    crc = (written > 0U) ? bc_crc32(out, written) : bc_crc32((const uint8_t *)"", 0U);
    if (crc != ent->entry_crc32) {
        return EXSC_BC_ERR_CORRUPT;
    }
    return EXSC_BC_OK;
}

uint64_t exsc_blockcard_delete(
    exsc_blockcard_t *card,
    const char *name)
{
    int idx = -1;
    uint32_t i;
    exsc_bc_dirent_t new_entries[EXSC_BC_MAX_ENTRIES];
    uint32_t new_entry_count;
    uint16_t new_fat[EXSC_BC_MAX_BLOCKS];
    uint16_t cur;

    if (card == NULL || card->fd < 0 || !valid_entry_name(name)) {
        return EXSC_BC_ERR_ARG;
    }
    if (card->read_only) {
        return EXSC_BC_ERR_READ_ONLY;
    }

    for (i = 0; i < card->entry_count; i++) {
        if (strcmp(card->entries[i].name, name) == 0) {
            idx = (int)i;
            break;
        }
    }
    if (idx < 0) {
        return EXSC_BC_ERR_NOT_FOUND;
    }

    memcpy(new_entries, card->entries, sizeof(new_entries));
    new_entry_count = card->entry_count;
    memcpy(new_fat, card->fat, sizeof(new_fat));

    cur = new_entries[idx].head_block;
    for (i = 0; i < new_entries[idx].block_count; i++) {
        uint16_t nxt = new_fat[cur];
        new_fat[cur] = EXSC_BC_FAT_FREE;
        cur = nxt;
    }

    if ((uint32_t)idx + 1U < new_entry_count) {
        memmove(&new_entries[idx], &new_entries[idx + 1],
                (new_entry_count - (uint32_t)idx - 1U) * sizeof(new_entries[0]));
    }
    new_entry_count -= 1U;
    memset(&new_entries[new_entry_count], 0, sizeof(new_entries[0]));

    return commit_metadata_atomic(card, new_entry_count, new_entries, new_fat);
}

uint64_t exsc_blockcard_mark_bad(
    exsc_blockcard_t *card,
    uint16_t block_idx)
{
    exsc_bc_dirent_t new_entries[EXSC_BC_MAX_ENTRIES];
    uint32_t new_entry_count = 0;
    uint16_t new_fat[EXSC_BC_MAX_BLOCKS];
    uint32_t i;

    if (card == NULL || card->fd < 0) {
        return EXSC_BC_ERR_ARG;
    }
    if (card->read_only) {
        return EXSC_BC_ERR_READ_ONLY;
    }
    if (block_idx < EXSC_BC_SYSTEM_BLOCKS) {
        return EXSC_BC_ERR_SYSTEM_BLK;
    }
    if (block_idx >= card->total_blocks) {
        return EXSC_BC_ERR_ARG;
    }
    if (card->fat[block_idx] == EXSC_BC_FAT_BAD) {
        return EXSC_BC_OK; /* Already permanently quarantined */
    }

    memset(new_entries, 0, sizeof(new_entries));
    memcpy(new_fat, card->fat, sizeof(new_fat));

    /* Drop any directory entry whose chain includes block_idx and free its healthy siblings */
    for (i = 0; i < card->entry_count; i++) {
        uint16_t cur = card->entries[i].head_block;
        uint32_t step;
        int hit = 0;
        for (step = 0; step < card->entries[i].block_count; step++) {
            if (cur == block_idx) {
                hit = 1;
                break;
            }
            cur = card->fat[cur];
        }
        if (hit) {
            cur = card->entries[i].head_block;
            for (step = 0; step < card->entries[i].block_count; step++) {
                uint16_t nxt = card->fat[cur];
                new_fat[cur] = (cur == block_idx) ? EXSC_BC_FAT_BAD : EXSC_BC_FAT_FREE;
                cur = nxt;
            }
        } else {
            new_entries[new_entry_count++] = card->entries[i];
        }
    }

    new_fat[block_idx] = EXSC_BC_FAT_BAD;
    return commit_metadata_atomic(card, new_entry_count, new_entries, new_fat);
}

uint64_t exsc_blockcard_scrub(
    exsc_blockcard_t *card,
    uint32_t *quarantined_out)
{
    uint8_t bad_map[EXSC_BC_MAX_BLOCKS];
    uint32_t newly_bad = 0;
    uint32_t i;

    if (quarantined_out != NULL) {
        *quarantined_out = 0U;
    }
    if (card == NULL || card->fd < 0) {
        return EXSC_BC_ERR_ARG;
    }
    if (card->read_only) {
        return EXSC_BC_ERR_READ_ONLY;
    }

    memset(bad_map, 0, sizeof(bad_map));

    for (i = 0; i < card->entry_count; i++) {
        const exsc_bc_dirent_t *ent = &card->entries[i];
        uint16_t cur = ent->head_block;
        uint32_t step;
        for (step = 0; step < ent->block_count; step++) {
            uint8_t blk[EXSC_BC_BLOCK_SIZE];
            uint32_t bidx, dlen, seq, stored_crc;
            if (read_all_at(card->fd,
                            (off_t)cur * (off_t)EXSC_BC_BLOCK_SIZE,
                            blk, EXSC_BC_BLOCK_SIZE) != 0) {
                return EXSC_BC_ERR_IO;
            }
            bidx       = get_le32(blk + 4);
            dlen       = get_le32(blk + 16);
            seq        = get_le32(blk + 20);
            stored_crc = get_le32(blk + 28);
            if (blk[0] != 'B' || blk[1] != 'C' || blk[2] != 'D' || blk[3] != 'T' ||
                bidx != (uint32_t)cur ||
                seq != step ||
                dlen > EXSC_BC_DATA_PAYLOAD ||
                stored_crc != bc_data_block_crc32(blk)) {
                if (!bad_map[cur]) {
                    bad_map[cur] = 1U;
                    newly_bad += 1U;
                }
            }
            cur = card->fat[cur];
        }
    }

    if (newly_bad > 0U) {
        for (i = EXSC_BC_SYSTEM_BLOCKS; i < card->total_blocks; i++) {
            if (bad_map[i]) {
                uint64_t rc = exsc_blockcard_mark_bad(card, (uint16_t)i);
                if (rc != EXSC_BC_OK) {
                    return rc;
                }
            }
        }
    }
    if (quarantined_out != NULL) {
        *quarantined_out = newly_bad;
    }
    return EXSC_BC_OK;
}

uint64_t exsc_blockcard_stats(
    const exsc_blockcard_t *card,
    exsc_bc_stats_t *out)
{
    uint32_t free_blks, bad_blks, user_blks;
    if (card == NULL || out == NULL || card->fd < 0) {
        return EXSC_BC_ERR_ARG;
    }
    free_blks = (uint32_t)exs_tabula_numera_liberos(
        (unsigned char *)card->fat, (uint64_t)card->total_blocks);
    bad_blks  = (uint32_t)exs_tabula_numera_malos(
        (unsigned char *)card->fat, (uint64_t)card->total_blocks);
    user_blks = card->total_blocks - EXSC_BC_SYSTEM_BLOCKS;

    memset(out, 0, sizeof(*out));
    out->total_blocks      = card->total_blocks;
    out->system_blocks     = EXSC_BC_SYSTEM_BLOCKS;
    out->free_blocks       = free_blks;
    out->bad_blocks        = bad_blks;
    out->used_blocks       = user_blks - free_blks - bad_blks;
    out->entry_count       = card->entry_count;
    out->active_slot       = card->active_slot;
    out->block_size        = EXSC_BC_BLOCK_SIZE;
    out->payload_per_block = EXSC_BC_DATA_PAYLOAD;
    out->commit_gen        = card->commit_gen;
    return EXSC_BC_OK;
}

uint64_t exsc_blockcard_inspect_grid(
    const exsc_blockcard_t *card,
    uint8_t *states_out,
    size_t cap)
{
    uint32_t i;
    if (card == NULL || states_out == NULL || card->fd < 0) {
        return EXSC_BC_ERR_ARG;
    }
    if (cap < (size_t)card->total_blocks) {
        return EXSC_BC_ERR_CAPACITY;
    }
    for (i = 0; i < card->total_blocks; i++) {
        uint16_t v = card->fat[i];
        if (i < EXSC_BC_SYSTEM_BLOCKS || v == EXSC_BC_FAT_SYSTEM) {
            states_out[i] = EXSC_BC_BLK_SYSTEM;
        } else if (v == EXSC_BC_FAT_FREE) {
            states_out[i] = EXSC_BC_BLK_FREE;
        } else if (v == EXSC_BC_FAT_BAD) {
            states_out[i] = EXSC_BC_BLK_BAD;
        } else {
            states_out[i] = EXSC_BC_BLK_USED;
        }
    }
    return EXSC_BC_OK;
}
