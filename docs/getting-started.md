<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Getting started with Exsecutor

This guide takes you from a fresh checkout to a running program, and then to
the two things that make Exsecutor different from most languages: declared
authority (`Christus` and `poscit`) and an audit of what a binary can ask the
operating system to do. Every command below was run against `main` at
`9bd1b6c` (`v0.4.0`). The built-in names a program can call are listed in the
[Prelude API Reference](reference/prelude.md).

The language's thesis, from the README:

> **Locale and target are capabilities, never ambient state.**

## 1. Get the compiler

The freestanding compiler `exsc` is x86-64 assembly. It is assembled by
`fasmg` and runs on `x86_64-linux`. Its build needs `fasmg` and the vendored
x86-64 macro package in `vendor/fasmg-x86/`, and nothing else.

```sh
git clone https://github.com/ALH477/exsecutor
cd exsecutor
nix develop        # or: direnv allow (.envrc is "use flake"); plain make works with fasmg on PATH
make all           # -> build/exsc
make audit         # the nine-syscall audit of that binary
```

Without a checkout, the flake builds the compiler directly:
`nix build github:ALH477/exsecutor` gives `result/bin/exsc` on `x86_64-linux`
(README, "Get it").

On an `aarch64-linux` or `riscv64-linux` host, the freestanding `exsc` cannot
run natively. There are two routes, both described in the README:

- The self-hosted C11 bootstrap compiler (ADR 0028), which emits C11 only:
  `nix build github:ALH477/exsecutor#exsc-bootstrap`, or, without Nix,
  `cc -std=c11 -O2 -Wall -Wextra -Werror compiler/bootstrap/exsc_bootstrap.c compiler/bootstrap/exsc_host.c -o exsc-bootstrap`.
- The freestanding x86-64 `exsc` under `qemu-user`: `packages.aarch64-linux.exsc`
  and `packages.riscv64-linux.exsc` wrap it, and `tools/exsc-qemu.sh` does the
  same outside Nix.

`exsc` with no arguments prints its usage, its options and its exit-status
table. `--hospes TRIPLE` is required on every compilation; there is no
default to the build platform (spec §9.5). The accepted triples are a closed
table:

| `--hospes` | `mensura` bits | backends |
|---|---|---|
| `x86_64-linux` | 64 | both |
| `riscv64-linux` | 64 | `--emitte c` only |
| `aarch64-linux` | 64 | `--emitte c` only |
| `mips64-none-o64` | 32 | `--emitte c` only |

## 2. Compile and run the hello world

The hello world is three files, and they are compiled together as one unit.
The order of the files on the command line is part of the input (spec §12).

- `examples/saluta.exsc` returns the greeting as a `textus`. It declares no
  `poscit`, so it cannot print.
- `examples/imprime.exsc` writes a `textus` through a `Scriptor` it is handed,
  and requires exactly what that writer requires: `poscit sicut s`.
- `examples/initium.exsc` is the entry point. It is the only one of the three
  that receives authority.

```exsecutor
publica functio initium(m: Christus) -> u8 {
    firma a = m.ambitus();
    sub ambitus = a;
    firma s = Scriptor.ad_exitum(a);
    imprime_gutenbergio(s, saluta());
    redde 0;
}
```

Compile with the reference backend, assemble the emitted fasmg text, and run:

```sh
build/exsc aedifica --hospes x86_64-linux \
    examples/saluta.exsc examples/imprime.exsc examples/initium.exsc -o hello.asm
INCLUDE=vendor/fasmg-x86 fasmg hello.asm hello && ./hello
```

`exsc` writes fasmg source, not a binary, and says so; it never assembles its
own output. The program writes the 101 bytes of `examples/saluta.expected`,
with no trailing newline, and exits 0:

```text
Ave, mundus.

Ex silentio surgit forma.
Ex signo nascitur vox.
Ex codice fit lumen.

Hodie incipimus.
```

To check a file without producing anything, leave out `-o`. To see the typed
AST, add `--emitte ast`:

```sh
build/exsc aedifica --hospes x86_64-linux --emitte ast examples/initium.exsc
build/exsc aedifica --hospes x86_64-linux --diagnostica json tests/conformance/entry20_crlf.exsc
```

## 3. `Christus` and `poscit`: authority is declared

Authority in Exsecutor is object-capability style (spec §4). The rules that
matter first:

1. Capability values cannot be forged: no literal, no cast, no default (§4.1 rule 1).
2. The only root is the `Christus` passed to `initium`. Every other capability
   is derived from it, explicitly (§4.1 rule 2, §4.7).
3. A capability is available in a scope only if it is bound by `sub`, received
   as a parameter, held in a field of the receiver, or captured by a closure.
   `poscit` means *drawn from the enclosing scope* (§4.1 rule 4).
4. `publica` functions declare their `poscit` row explicitly. Private functions
   infer it (§4.1 rule 5).

A program has exactly one `initium`, and it is `publica`:

```exsecutor
publica functio initium(m: Christus) -> u8 { … }
```

Its result is the process exit status. A module with no `initium` is a
library. On the reference backend, asking for `-o` on a module without
`initium` is `EXS-E0424`; under `--emitte c` such a module is accepted as a
library (§4.7).

Capabilities are derived by calling a method on the root. These six
derivations are accepted by the checker on `main`:

| call | gives | notes |
|---|---|---|
| `m.ambitus()` | `ambitus` | the process environment, including standard input, output and error (§4.6) |
| `m.archivum()` | `archivum` | the filesystem, reached only beneath a root directory (§4.6, ADR 0017) |
| `m.horologium()` | `horologium` | clocks (ADR 0023) |
| `m.fortuna()` | `fortuna` | cryptographic randomness (ADR 0024) |
| `m.rete()` | `rete` | IPv4 TCP and UDP (ADR 0025) |
| `m.filum()` | `Filum` | threads, atomics, mutexes, event loop (ADR 0027) |

`sub` binds a derived atom for the rest of the scope, as `sub ambitus = a;`
does in `initium`. The provider must have the atom's own capability type, or
the program gets `EXS-E0303` (§4.5).

`poscit sicut s` requires whatever authority the type of `s` carries (§4.2).
That is why `imprime_gutenbergio` works with a terminal writer and would work
with a file writer without changing its declaration.

The atom `alloc` has a prelude row, `functio alloc(m: Christus, n: mensura) -> alloc`,
marked `[OPEN]` in `compiler/x86_64/prelude/interface.inc` because its surface
spelling and the unit of `n` are undecided. On `main`, `m.alloc(64)` is
refused with `EXS-E0305`.

## 4. Emit portable C11

`--emitte c` selects the C11 backend. It requires `-o OUT` and writes one C11
translation unit:

```sh
build/exsc aedifica --hospes x86_64-linux --emitte c \
    examples/saluta.exsc examples/imprime.exsc examples/initium.exsc -o hello.c
```

The unit is a library: one definition per function, no entry point, and no
runtime. It imports `_Noreturn void exsrt_abortus(unsigned kind);` and the
`exsrt_*` prelude routines the program uses, which whoever links it supplies.
`exsc` never runs a C compiler itself.

The repository's differential tests link such a unit with
`tests/c/exsrt_shim.c`. That shim is a hosted, verification-only stand-in for
a runtime, not a shipped C prelude (its own header says so), but it is enough
to run the hello world:

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-cpp -Wno-#warnings \
    hello.c tests/c/exsrt_shim.c -o hello-c
./hello-c
```

This prints the same 101 bytes as the reference build. The same backend can
target the other rows of the `--hospes` table, for example
`--hospes aarch64-linux --emitte c` or `--hospes riscv64-linux --emitte c`.
`--emitte h` writes the unit's C header and `--emitte rs` its Rust
`extern "C"` block; both also require `-o`.

## 5. Audit the syscalls

`tools/syscall-audit.sh` disassembles an ELF64 x86-64 binary and checks every
`syscall` site.

Audit the compiler against its own closed set of nine syscalls:

```sh
tools/syscall-audit.sh build/exsc      # same as: make audit
```

Audit a compiled program against the syscalls its declared capability atoms
admit (spec §10.3):

```sh
tools/syscall-audit.sh --potestates Christus,ambitus hello
```

Both print `AUDIT: PASS` and exit 0 for the binaries built above. To prove the
audit rejects what it claims to, before trusting it:

```sh
tools/syscall-audit.sh --self-test
```

## 6. Keywords at a glance

The 31 reserved words, from `compiler/x86_64/lexer/keywords.inc` (generated
from spec §8.4):

| group | words |
|---|---|
| declaration | `publica` `functio` `structura` `typus` `interfacies` `potestas` `externus` |
| binding | `firma` `mutabilis` |
| capability | `poscit` `sub` `sicut` `dyn` |
| value flow | `redde` `apud` `refero` |
| condition | `si` `sin` `aliter` |
| iteration | `dum` `per` `quisque` `in` `terminus` |
| reduction | `contrahe` `forma` |
| selection | `discerne` `casus` |
| jump | `rumpe` `perge` |
| arithmetic | `radix_quadrata` |

Comparisons and connectives are words, and they are contextual: `lt` `le`
`gt` `ge` `eq` `ne` `et` `vel`, plus `aut` `sursum` `deorsum`, `residuum`
`atque` `sive` (§8.4).

## 7. Check your work

```sh
tests/run.sh            # unit fixtures + the §14 conformance suite (= make test)
tools/spec-check.sh     # spec integrity; needs no toolchain
make reproduce          # byte-identical builds under divergent ambient conditions
nix flake check         # the hermetic subset, in the Nix sandbox
```

## Where to go next

- [Prelude API Reference](reference/prelude.md): every built-in capability,
  type and method, with signatures.
- `docs/spec/exsecutor-spec-v0.4.md`: the specification, the source of truth.
- `examples/README.md`: each example explained.
- `docs/design/runtime.md` and `compiler/x86_64/prelude/README.md`: the runtime prelude.
- `docs/design/c-backend.md`: the C11 backend.
