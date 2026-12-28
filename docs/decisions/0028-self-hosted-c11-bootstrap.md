<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
<!-- SPDX-FileCopyrightText: 2026 DeMoD LLC -->

# ADR 0028: Self-Hosted C11 Compiler Bootstrap for ARM64 and RISC-V Hosts

- **Status:** Accepted
- **Date:** 2026-12-26
- **Refs:** Issue #27, ADR 0002, ADR 0012

## Context

The primary Exsecutor compiler (`exsc`, `compiler/x86_64/`) is written in freestanding x86-64 assembly (`fasmg`) with a closed 9-syscall allowlist (`make audit`). While `--emitte c` already cross-compiles Exsecutor *programs* to portable C11, running `exsc` itself on `aarch64-linux` or `riscv64-linux` hosts previously required `qemu-user` emulation (`docs/design/non-x86-hosts.md`).

To run a native Exsecutor compiler on ARM64 and RISC-V hosts without maintaining separate ~100k-line assembly backends per host architecture, we need a self-hosted Exsecutor → C11 compiler written in Exsecutor itself and bootstrapped through Stage 0 (`build/exsc --emitte c`).

## Decision

1. **Add `aarch64-linux` to `--hospes`** (`mensura = 64`, `--emitte c` only) in `compiler/x86_64/` (`DRV_HOSPES_AARCH64 = 4`, `BFC_HOSPES_AARCH64 = 4`) and `flake.nix`.
2. **Self-hosted compiler in Exsecutor (`compiler/bootstrap/exsc_self.exsc`)**:
   - Written in pure Exsecutor using only `{Christus, ambitus}` (`Lector` + `Scriptor`), zero heap allocation, and zero ambient state.
   - Implements a 2-pass compiler:
     - Pass 0: Spec §8.1 UTF-8 / BOM / control-byte gate + full lexer.
     - Pass 1: Pre-scan, recursive-descent parser with explicit depth limit (`48`), symbol resolution, and capability enforcement (`EXS-E0401`). Emits zero bytes on error.
     - Pass 2: Emits strict ISO C11 (`-std=c11 -Wall -Wextra -Werror`) compatible with `tests/c/exsrt_shim.c` and `compiler/bootstrap/exsc_host.c`, with namespace-prefixed user identifiers (`ExsU_`, `ExsF_`, `exs_u_`) and checked division/modulo/byte-indexing traps (`exsrt_abortus(1)`).
3. **Portable ISO C11 CLI host (`compiler/bootstrap/exsc_host.c`)**:
   - Implements `exsc-bootstrap aedifica --hospes <triple> --emitte c -o OUT SOURCE...` (and stdio filter mode) with zero architecture-specific code or non-ISO headers.
4. **Checked-in Stage 2 fixed-point C11 seed (`compiler/bootstrap/exsc_bootstrap.c`)**:
   - Produced by Stage 2 compiling `exsc_self.exsc` and verified byte-for-byte against Stage 3 and Stage 0 (`fasmg` + C11) by `tools/bootstrap-verify.sh`.
   - Allows native compilation on `aarch64-linux` and `riscv64-linux` (`packages.<system>.exsc-bootstrap` in `flake.nix`) with no `qemu-user` and no x86-64 host requirement.
   - `packages.x86_64-linux.exsc` retains its strict single-tool `[ fasmg ]` build closure and 9-syscall audit unchanged.

## Verification

- **Fixed-point parity**: Stage 0 (`fasmg` native x86-64 binary), Stage 1 (x86-64 C11), Stage 2 → Stage 3 (x86-64 C11), and cross-compiled static `riscv64-linux` ELF executed under `qemu-riscv64` all emit byte-for-byte identical C11 for `exsc_self.exsc`.
- **AArch64 codegen**: `clang --target=aarch64-linux-gnu -ffreestanding -std=c11 -O2 -Wall -Wextra -Werror -c` compiles both Stage 1 and Stage 2 emitted C11 cleanly to ARM64 ELF64 objects.
- **Red-team audit (`tools/bootstrap-redteam.sh`)**: 23 adversarial tests under ASan + UBSan covering BOM/NUL/C0/UTF-8 attacks, unterminated strings/comments, deep recursion DoS, buffer/token exhaustion, direct & transitive capability bypasses (`EXS-E0401`), C11 keyword/libc symbol collision injection, div-by-zero & OOB runtime traps, and CLI hardening.

## Scope & Limits

- `exsc-bootstrap` targets the C11 backend (`--emitte c`) for the self-hosted core language subset (structs, functions, `acies`, `&mutabilis`, `textus`/`octeti`, `Christus`/`ambitus`/`Scriptor`/`Lector`, control flow, arithmetic/bitwise/cast operators).
- It is a hosted C11 binary (links libc) and does not replace the freestanding x86-64 `fasmg` compiler or its 9-syscall audit; full language parity (sum types/`discerne`, `archivum`, `rete`, `filum`, floats) will expand incrementally in follow-up PRs.
