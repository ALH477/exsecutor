<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->
# `tools/theca/rt` — theca Phase 0: a freestanding wasm32 runtime shim

This is **Phase 0** of the RFC `docs/design/theca-sandbox-package-manager.md`: freestanding C implementations of `exsrt_abortus`, the `Christus` → `ambitus` derivation and the `ambitus` streams, with 32-bit-pointer record layouts, calling host imports from a module named `"theca"`. `exsc` is unchanged: no new syscall, flag, `--hospes` row or backend.

## What is here

| File | Role |
|---|---|
| `theca_rt.h` | 32-bit-pointer record layouts (`ExsAmbitus`, `ExsScriptor`, `ExsLector`, `ExsTextus`) with `_Static_assert`s on sizes and offsets; declarations of the `"theca"` host imports and of the `exsrt_*` surface |
| `theca_rt.c` | the implementations |
| `../build-wasm32.sh` | emit, compile, link and audit (below) |
| `../inspect-imports.py` | parses a core module's Import Section (section id 2) and checks it against the table below and a grant |

## Build route

```
exsc aedifica --hospes mips64-none-o64 --emitte c SOURCE... -o unit.c
clang --target=wasm32 -ffreestanding -nostdlib -std=c11 -O2 -c unit.c
clang --target=wasm32 -ffreestanding -nostdlib -std=c11 -O2 -c tools/theca/rt/theca_rt.c
wasm-ld --no-entry --gc-sections --export=<each exs_* the unit defines> unit.o theca_rt.o -o module.wasm
python3 tools/theca/inspect-imports.py [--concede core,Christus,ambitus] module.wasm
```

The `mips64-none-o64` row is used because it is the existing `--hospes` row whose `mensura` and pointers are 32 bits, so its emission asserts `sizeof(void *) == 4` and compiles for `wasm32`. The `x86_64-linux` emission asserts 8 and does not (RFC, section 0).

`--export-all` is deliberately not used: it makes every shim routine an export root, so `--gc-sections` keeps routines the module never calls, and their host imports stay in the module. Exporting only the unit's own `exs_*` functions lets unused shim routines and their imports be dropped, so the import section reflects what the module can reach.

## Record layouts (32-bit pointers)

The prelude's byte offsets do not move with pointer width. A pointer field keeps its 8-byte slot; on the 32-bit row only its low 4 bytes are written. The shim therefore spells pointer fields as `uint32_t` plus 4 bytes of padding, rather than `void *`, which is 4 bytes on wasm32 and would move the following field.

| Record | Layout | Size |
|---|---|---|
| `ExsAmbitus` | `in` i32 @0, `out` i32 @4, `err` i32 @8, `argc` u64 @16, `argv` ptr32 @24, `envp` ptr32 @32 | 40 |
| `ExsScriptor`, `ExsLector` | `a` ptr32 @0, `descriptor` i32 @8 | 16 |
| `ExsTextus` | `ptr` ptr32 @0, `len` u64 @8 | 16 |

These are the offsets in `compiler/x86_64/prelude/interface.inc` part A and `prelude_data.asm`. The 64-bit-pointer spelling in `tests/c/exsrt_shim.c` fails its own asserts under `clang --target=wasm32` (RFC gap G5).

## Host imports — module `"theca"`

Every call out of the guest is one of these, declared with `__attribute__((import_module("theca"), import_name("...")))`. There is no WASI import. The RFC's Seat 2 table calls the host module `exsecutor`; Phase 0 uses `"theca"`, and the audit requires every import to come from `"theca"`.

| Import | Signature (wasm) | Atom | Used by |
|---|---|---|---|
| `abortus` | `(i32 kind) -> ()` | `core` | `exsrt_abortus`, which then executes `__builtin_trap()`. The host is expected to report `exsecutor: abortus N`, the line both backends write |
| `christus_ambitus` | `() -> i32` | `Christus` | `exsrt_christus_ambitus`. Zero means refused, and the shim traps with kind 5. A host that does not grant `ambitus` simply does not link this import, so refusal happens before guest code runs |
| `ambitus_scribe` | `(i32 fd, i32 ptr, i32 len) -> i32` | `ambitus` | `exsrt_scriptor_scribe`, `exsrt_scriptor_scribe_octeto`, `exsrt_scriptor_scribe_octetos`. `fd` is the record's descriptor (1 = stdout, 2 = stderr). Returns bytes written, ≤ 0 ends the loop |
| `ambitus_lege` | `(i32 fd, i32 ptr, i32 len) -> i32` | `ambitus` | `exsrt_lector_lege_octeto`, `exsrt_lector_lege_octetos`. `fd` 0 = stdin. Returns bytes read, 0 at end of input, < 0 on error |

`exsrt_scriptor_ad_exitum` and `exsrt_lector_ab_introitu` make no host call: they fill a 16-byte record from the `ambitus` record.

`inspect-imports.py` maps each import to its atom with this table. It fails a module if any import is from another module (including `wasi_snapshot_preview1`), is not a function, is not in this table, or belongs to an atom not named by `--concede` (default `core,Christus,ambitus`).

## Not in Phase 0

The shim deliberately does not define `exsrt_alloc_*`, or the `archivum`, `horologium`, `fortuna`, `rete` and `Filum` surfaces. A module that reaches one fails to link with an undefined `exsrt_*` symbol. The RFC refuses `rete` and `Filum` in v1; `archivum` (read-only preopens), `horologium` and `fortuna` belong to later phases.

## Running it

```
tools/theca/build-wasm32.sh
tools/theca/build-wasm32.sh --concede core,Christus,ambitus path/to/a.exsc path/to/b.exsc,path/to/c.exsc
```

With no arguments the script builds the hello world (`examples/saluta.exsc`, `examples/imprime.exsc`, `examples/initium.exsc` as one unit), `saluta` and `imprime` alone, and the pure modules `arithmetica`, `lector`, `octeti`, `basis64`, `phi_loops`, `float_division`, `acies_float8` and `copia_magna` from `tests/programs/`. `examples/initium.exsc` alone does not compile, because it calls `saluta` and `imprime_gutenbergio` from the other two files. Output goes to `build/theca/` (ignored by git). `CLANG`, `WASM_LD` and `EXSC` override tool paths.

## Honest limits

- **Nothing is executed.** The check is compile, link and an audit of the binary's import section. There is no wasm runtime on the machine this was built on. The RFC's Phase 0 differential test against the `mips64-none-o64` C emission run natively or emulated (stdout, exit status, trap kind) is **not** done, so the shim's behaviour at run time is untested.
- The import audit shows which host functions a module can call. It does not show that the host implements them correctly.
- `mensura` is 32 bits in these modules, so arithmetic traps at 2^32 rather than 2^64 (ADR 0015). The differential oracle, when it exists, must be the `mips64-none-o64` emission, not the x86-64 reference backend.
