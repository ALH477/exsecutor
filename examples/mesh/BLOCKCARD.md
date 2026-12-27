<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Exsecutor BlockCard On-Disk Format (`EXBC`)

`exsc_blockcard` is an optional fixed-block persistent storage backend for
`examples/mesh/` modeled on the GameCube/Wii memory-card layout: uniform blocks,
5 reserved system blocks at the front, dual A/B metadata slots for crash-safe
Copy-on-Write commits, non-contiguous block chains, and permanent bad-block
quarantine.

## Geometry

- **Block size**: `4096` bytes (`EXSC_BC_BLOCK_SIZE`).
- **Data block header**: `32` bytes (`EXSC_BC_DATA_HDR_LEN`).
- **Usable payload per data block**: `4064` bytes (`EXSC_BC_DATA_PAYLOAD`).
- **Total blocks**: `16..1024` (default `64` blocks = `256 KiB`, an 8x8 grid of
  `5` reserved system blocks + `59` user data blocks).
- **Strict rounding rule**: any non-zero entry of `N` bytes occupies
  `ceil(N / 4064)` whole blocks (`exs_tabula_truncos_computa` in `blockcard.exsc`).

## Reserved System Blocks (`0..4`)

| Block | Role | Notes |
| --- | --- | --- |
| `0` | Superblock | Magic `"EXBC"`, version, block geometry, 16-byte card UUID, CRC-32. |
| `1` | Directory Slot A | Up to `63` fixed named entries (`<= 31` chars), `commit_gen`, CRC-32. |
| `2` | Directory Slot B | Alternating directory slot for atomic A/B flips. |
| `3` | FAT Slot A | `16`-bit block-allocation table paired with Directory Slot A (`commit_gen`, CRC-32). |
| `4` | FAT Slot B | Alternating FAT slot paired with Directory Slot B. |

## FAT Sentinel Values

- `0x0000` (`EXSC_BC_FAT_FREE`): free user block.
- `0xFFFD` (`EXSC_BC_FAT_SYSTEM`): reserved system block (`0..4`).
- `0xFFFE` (`EXSC_BC_FAT_BAD`): permanently quarantined corrupted block.
- `0xFFFF` (`EXSC_BC_FAT_EOF`): end of block chain.
- `5 .. total_blocks - 1`: next block index in a non-contiguous chain.

## Atomic Commit & Recovery

1. New or updated entry data is written only into currently `FREE` blocks, then
   `fsync()`'d.
2. The inactive `(Directory, FAT)` slot pair is written with `commit_gen + 1`
   and valid CRC-32 checksums, then `fsync()`'d.
3. On mount, `exs_tabula_eligere_locum` selects the valid A/B pair with the
   highest `commit_gen` whose Directory and FAT CRCs both verify and share the
   same generation. A torn write in the newer slot cleanly falls back to the
   intact previous slot.
4. Any data block failing CRC-32 verification returns `EXSC_BC_ERR_CORRUPT` and
   can be permanently quarantined (`0xFFFE`) via `exsc_blockcard_mark_bad` or
   `exsc_blockcard_scrub`.
