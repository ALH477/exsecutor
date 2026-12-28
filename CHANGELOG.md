<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Changelog

All notable changes to Exsecutor are recorded here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow
[Semantic Versioning](https://semver.org/).

## [0.4.0] - 2026-12-27

The first release of Exsecutor and its compiler, `exsc`. It is a pre-1.0
release, numbered to match the language specification it implements,
`docs/spec/exsecutor-spec-v0.4.md`.

### Language and object-capability model

- Locale and target are capabilities, never ambient state: no operation may
  implicitly read the host locale, encoding, byte order, pointer width, clock
  or environment. A dependency on a human language or a machine appears in a
  signature, or the program does not compile (`docs/spec/exsecutor-spec-v0.4.md`).
- Authority is object-capability style. The program's whole authority enters
  once, as the `Christus` parameter of `initium`, and every other capability is
  derived from it explicitly. Functions declare the authority they use in
  explicit `poscit` rows, which travel with function types and
  capability-bearing types.
- A Latin lexicon: keywords are Latin, and every public name must decompose
  into a prefix, a root and a suffix drawn from a versioned, checked morpheme
  table (`lexicon.norma`).
- Surface syntax added while porting DeMoD's orchestrator: `%`, `|`, `&`, `^`,
  `<<` and `>>` as exact aliases of `residuum`, `sive`, `atque`, `aut`,
  `sursum` and `deorsum`; string-literal escapes `\n`, `\r`, `\t`, `\\`,
  `\"`, `\0` and `\u{H...}` (ADR 0022); `textus.octeti()` byte views with
  `numerus()` and byte indexing; full 17-digit `f64` literals; more than six
  integer (or eight float) arguments passed on the SysV AMD64 stack by the
  fasmg backend; a call may read a scalar `(*a).field` while passing `a` as
  `&mutabilis` (`EXS-E0310` relaxed); `aliter si` without braces as a spelling
  of `sin`.

### Compiler

- `exsc` (`build/exsc`), written in freestanding x86-64 assembly and assembled
  by fasmg, with no libc and a closed nine-syscall allowlist, checked by
  `make audit` and `tools/syscall-audit.sh --self-test`.
- Reproducible builds: the emitted output is a pure function of its inputs,
  checked by `make reproduce`.
- A portable C11 backend (`exsc aedifica --emitte c`), kept in byte-for-byte
  parity with the fasmg backend by the test suite.
- `--hospes` accepts `x86_64-linux`, `riscv64-linux`, `aarch64-linux` and
  `mips64-none-o64`; every row except `x86_64-linux` is `--emitte c` only.
- A self-hosted C11 bootstrap compiler (`compiler/bootstrap/`: `exsc_self.exsc`
  and the `exsc_bootstrap.c` it emits for itself), checked to a fixed point by
  `make bootstrap` and exercised by `make bootstrap-redteam`. It lets
  `aarch64-linux` and `riscv64-linux` hosts compile Exsecutor to C11 natively
  (ADR 0028).
- Official Nix flake outputs for `x86_64-linux`, `aarch64-linux` and
  `riscv64-linux`, including `lib.${system}.buildExsecutorCProgram`, so
  downstream flakes build from `.exsc` sources without committing generated C.
- `tools/exsc-qemu.sh` runs the freestanding x86-64 `exsc` under `qemu-user`.

### Capabilities

- `ambitus`: standard streams, `Scriptor` and `Lector`.
- `archivum`: scoped filesystem access, `Directorium`, `Lectorium` and
  `Scriptorium`.
- `horologium`: monotonic and UTC clocks, `Horologium` and `HorologiumMurale`
  (ADR 0023).
- `fortuna`: the OS CSPRNG (ADR 0024).
- `rete`: native IPv4 TCP and UDP sockets, `Auscultator`, `Connexio` and
  `Datagramma` (ADR 0025).
- `filum`: OS threads, 64-bit atomics, a futex mutex, an `eventfd` wakeup and
  an `epoll` reactor (ADR 0027).

### Frontends and libraries

- A Lisp frontend (`tools/lisp/`) that translates Lisp-style `.exsl` source,
  with macros, into Latin `.exsc`. Its dictionaries (`en`, `la`, `es`, `fr`)
  are strict one-to-one mappings, and the input language is always chosen
  explicitly with `--lang` or `--dict`; the OS locale is never read.
- Vetted cryptography (`examples/cryptographia/`) through OpenSSL 3
  `libcrypto` behind an `externus("C")` shim: SHA-256, AES-256-GCM,
  ChaCha20-Poly1305, Ed25519 and X25519 (ADR 0026).
- A `Noise_KK` encrypted UDP mesh: `examples/noise_kk/` implements
  `Noise_KK_25519_ChaChaPoly_BLAKE2s`, and `examples/mesh/` builds a
  multi-peer session manager, encrypted keystore and control protocol on it,
  with persistent state in StreamDB v3 containers and an optional fixed-block
  BlockCard storage backend.
- Pure, total DCF trust-boundary gates: `examples/dcf_net_gate/`,
  `examples/dcfid_gate/`, `examples/dcfs_gate/` and
  `examples/watchdawg_gate/`.

### Breaking changes

- The root capability was renamed from `Mundus` to `Christus`, with no alias
  (#59). Code that names `Mundus` as the root capability type, in an
  `initium` signature or in a `poscit` row, no longer compiles; `Mundus` is
  rejected with `EXS-E0301` and a message that quotes one of eight verses.
  `tools/syscall-audit.sh --potestates` likewise takes `Christus`. Derived
  capability methods and types are unchanged.

### Known pre-1.0 limits

- This release is already used downstream: DeMoD builds its orchestrator
  (`audio-stack/orchestrator-exsc`) from `.exsc` sources through this flake,
  Monarchy packages the compiler and builds programs from this repository and
  its own `.exsc` sources, and kiln links the StreamDB reader into an N64 ROM
  (see README, "Where Exsecutor is used downstream").
- The `lsp` and `forma` (formatter) subcommands are not implemented; both exit
  4 and say so. `lsp` is marked `[OPEN]` Deferred in spec §18.2.
- There is no 1.0 stability guarantee yet: before 1.0 the language and the
  command line may still change between releases, as the `Mundus` to
  `Christus` rename above did. The stability freeze is intentionally left for
  1.0.

[0.4.0]: https://github.com/ALH477/exsecutor/releases/tag/v0.4.0
