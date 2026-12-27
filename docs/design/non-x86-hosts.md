# Running `exsc` on `aarch64` and `riscv64` Hosts (Interim `qemu-user` Path)

`exsc` is written in freestanding x86-64 assembly (`compiler/x86_64/`, ADR 0002),
statically linked with a closed 9-syscall Linux allowlist (`make audit`).
While native `aarch64`/`riscv64` compiler ports and self-hosting remain
long-term work tracked in issue #27, non-x86-64 Linux hosts can run the exact
audited x86-64 `exsc` binary today under `qemu-user` (`qemu-x86_64`).

## Why `qemu-user` Works Cleanly Here

- `exsc` has no dynamic linker (`PT_INTERP`), no libc, and invokes only 9
  standard Linux syscalls (`read`, `write`, `close`, `fstat`, `lseek`,
  `mmap`, `munmap`, `openat`, `exit_group`).
- The syscall audit continues to hold on the x86-64 binary itself.
- Emitted assembly and C11 (`--emitte c`) are byte-identical to native
  x86-64 execution, verified by `tools/test-qemu-host.sh`.

## Usage

```sh
# On an aarch64 or riscv64 Linux host (with qemu-x86_64 on PATH):
EXSC_BIN=/path/to/exsc tools/exsc-qemu.sh aedifica --hospes riscv64-linux --emitte c -o out.c src/main.exsc

# On an x86-64 host (for CI verification of the emulation path):
EXSC_FORCE_QEMU=1 tools/test-qemu-host.sh
```

## Trade-offs & Scope

- **Pros:** zero compiler changes, exact byte-for-byte parity, syscall audit
  preserved, works immediately on `aarch64-linux` and `riscv64-linux`.
- **Cons:** slower than native execution and adds `qemu-user` to the host
  tooling closure.
- **Status:** interim step only (Refs #27). Native host backends or a
  self-hosted compiler remain open in #27.

## Native C11 Bootstrap Path (ADR 0028)

`compiler/bootstrap/exsc_self.exsc` is a self-hosted Exsecutor → C11 compiler
written in Exsecutor and bootstrapped from Stage 0 (`build/exsc --emitte c`).
Its verified fixed-point C11 output (`compiler/bootstrap/exsc_bootstrap.c`) and
portable ISO C11 CLI host (`compiler/bootstrap/exsc_host.c`) build natively on
`x86_64-linux`, `aarch64-linux`, and `riscv64-linux` with no `qemu-user`:

```sh
# Native build on any 64-bit Linux host (x86_64, aarch64, riscv64):
cc -std=c11 -O2 -Wall -Wextra -Werror \
  compiler/bootstrap/exsc_bootstrap.c compiler/bootstrap/exsc_host.c \
  -o build/exsc-bootstrap

# Or via Nix flake:
nix build .#exsc-bootstrap

# Full Stage 0 -> Stage 1 -> Stage 2 == Stage 3 + red-team verification (x86_64):
make bootstrap
make bootstrap-redteam
```
