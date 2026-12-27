/* examples/mesh/exsc_blockcard.h
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Fixed-block memory-card persistent storage engine (Nintendo GameCube/Wii
 * memory-card architecture):
 *   - Uniform 4096-byte blocks (configurable 16..1024 blocks; default 64 = 256 KiB,
 *     an 8x8 grid with 5 reserved system blocks + 59 user data blocks).
 *   - 5 Reserved System Blocks (Blocks 0..4):
 *       Block 0:     Superblock ("EXBC", version, geometry, card UUID, CRC-32)
 *       Blocks 1..2: Dual A/B Directory Slots (63 fixed named entries, commit_gen, CRC-32)
 *       Blocks 3..4: Dual A/B Block Allocation Table / FAT Slots (commit_gen, CRC-32)
 *   - Strict rounding-up rule: ceil(byte_len / 4064) whole blocks per entry.
 *   - Non-contiguous fragmented block chains with cycle detection.
 *   - Atomic Copy-on-Write commits: write data into FREE blocks -> fsync ->
 *     write inactive (Dir, FAT) slot pair with commit_gen+1 -> fsync.
 *   - Bad-block quarantine (0xFFFE) permanently locks out corrupted grid slots.
 *   - Core rounding, FAT validation, chain validation, and slot-selection policy
 *     execute pure Exsecutor code (examples/mesh/blockcard.exsc via --emitte c).
 */
#ifndef EXSC_BLOCKCARD_H
#define EXSC_BLOCKCARD_H

#include <stddef.h>
#include <stdint.h>

#define EXSC_BC_OK               UINT64_C(0)
#define EXSC_BC_ERR_ARG          UINT64_C(1)
#define EXSC_BC_ERR_IO           UINT64_C(2)
#define EXSC_BC_ERR_SYMLINK      UINT64_C(3)
#define EXSC_BC_ERR_CORRUPT      UINT64_C(4)
#define EXSC_BC_ERR_NO_SPACE     UINT64_C(5)
#define EXSC_BC_ERR_NOT_FOUND    UINT64_C(6)
#define EXSC_BC_ERR_CAPACITY     UINT64_C(7)
#define EXSC_BC_ERR_READ_ONLY    UINT64_C(8)
#define EXSC_BC_ERR_DIR_FULL     UINT64_C(9)
#define EXSC_BC_ERR_SYSTEM_BLK   UINT64_C(10)

#define EXSC_BC_BLOCK_SIZE       4096U
#define EXSC_BC_DATA_HDR_LEN     32U
#define EXSC_BC_DATA_PAYLOAD     (EXSC_BC_BLOCK_SIZE - EXSC_BC_DATA_HDR_LEN) /* 4064 */
#define EXSC_BC_SYSTEM_BLOCKS    5U
#define EXSC_BC_MIN_BLOCKS       16U
#define EXSC_BC_DEFAULT_BLOCKS   64U
#define EXSC_BC_MAX_BLOCKS       1024U
#define EXSC_BC_MAX_ENTRIES      63U
#define EXSC_BC_MAX_NAME_LEN     31U

#define EXSC_BC_FAT_FREE         UINT16_C(0x0000)
#define EXSC_BC_FAT_SYSTEM       UINT16_C(0xFFFD)
#define EXSC_BC_FAT_BAD          UINT16_C(0xFFFE)
#define EXSC_BC_FAT_EOF          UINT16_C(0xFFFF)

#define EXSC_BC_ENTRY_USED       UINT16_C(0x0001)

/* Per-block state for grid inspection */
#define EXSC_BC_BLK_SYSTEM       UINT8_C(0)
#define EXSC_BC_BLK_FREE         UINT8_C(1)
#define EXSC_BC_BLK_USED         UINT8_C(2)
#define EXSC_BC_BLK_BAD          UINT8_C(3)

typedef struct {
    char     name[EXSC_BC_MAX_NAME_LEN + 1];
    uint64_t byte_len;
    uint32_t block_count;
    uint16_t head_block;
    uint16_t flags;
    uint32_t entry_crc32;
} exsc_bc_dirent_t;

typedef struct {
    uint32_t total_blocks;
    uint32_t system_blocks;
    uint32_t used_blocks;
    uint32_t free_blocks;
    uint32_t bad_blocks;
    uint32_t entry_count;
    uint32_t active_slot;   /* 1 = Slot A (Blocks 1,3), 2 = Slot B (Blocks 2,4) */
    uint32_t block_size;
    uint32_t payload_per_block;
    uint64_t commit_gen;
} exsc_bc_stats_t;

typedef struct {
    int              fd;
    int              read_only;
    uint32_t         total_blocks;
    uint32_t         active_slot; /* 1 = A, 2 = B */
    uint64_t         commit_gen;
    uint8_t          card_uuid[16];
    uint32_t         entry_count;
    exsc_bc_dirent_t entries[EXSC_BC_MAX_ENTRIES];
    uint16_t         fat[EXSC_BC_MAX_BLOCKS];
} exsc_blockcard_t;

/* Atomically format and create a new fixed-block card image (0600, O_NOFOLLOW). */
uint64_t exsc_blockcard_format(
    const char *dir_path,
    const char *card_path,
    uint32_t total_blocks);

/* Open and mount an existing card image; falls back to intact A/B slot on tear. */
uint64_t exsc_blockcard_open(
    exsc_blockcard_t *card,
    const char *card_path,
    int read_only);

void exsc_blockcard_close(exsc_blockcard_t *card);

/* Atomically write or overwrite a named entry using Copy-on-Write into FREE blocks. */
uint64_t exsc_blockcard_put(
    exsc_blockcard_t *card,
    const char *name,
    const uint8_t *data,
    size_t len);

/* Read and verify a named entry (FAT chain + per-block CRC-32 + entry CRC-32).
 * On EXSC_BC_ERR_CORRUPT, if corrupt_block_out != NULL, writes the bad block index. */
uint64_t exsc_blockcard_get(
    const exsc_blockcard_t *card,
    const char *name,
    uint8_t *out,
    size_t cap,
    size_t *out_len,
    uint16_t *corrupt_block_out);

/* Atomically delete a named entry and free its blocks in the next commit slot. */
uint64_t exsc_blockcard_delete(
    exsc_blockcard_t *card,
    const char *name);

/* Permanently quarantine a corrupted user block (0xFFFE) and commit atomically. */
uint64_t exsc_blockcard_mark_bad(
    exsc_blockcard_t *card,
    uint16_t block_idx);

/* Scrub all allocated data blocks; quarantine any block failing CRC/header checks. */
uint64_t exsc_blockcard_scrub(
    exsc_blockcard_t *card,
    uint32_t *quarantined_out);

/* Inspect card summary statistics (delegates free/bad counting to blockcard.exsc). */
uint64_t exsc_blockcard_stats(
    const exsc_blockcard_t *card,
    exsc_bc_stats_t *out);

/* Populate per-block state array (EXSC_BC_BLK_SYSTEM/FREE/USED/BAD) for grid view. */
uint64_t exsc_blockcard_inspect_grid(
    const exsc_blockcard_t *card,
    uint8_t *states_out,
    size_t cap);

#endif /* EXSC_BLOCKCARD_H */
