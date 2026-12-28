# 0027. Native Threading and Async Event Loop under `Filum`

Date: 2026-12-26
Status: Accepted

## Context

Spec §4.6 reserves the `Filum` capability atom for threads, and §4.1–§4.7 require that no program spawn threads or drive an ambient event loop without an explicit capability in its function signatures. Until now, `Filum` admitted no prelude routines and no syscalls in `tools/syscall-audit.sh`.

Real downstream programs (audio orchestrators, concurrent workers, and non-blocking I/O loops) need:
1. OS threads with explicit argument/result passing and race-free stack cleanup.
2. Safe synchronization primitives (64-bit atomics and a futex-backed mutex).
3. An explicit non-blocking event-loop poller and wakeup source that compose cooperatively without hidden runtime threads or hidden heap allocations.

## Decision

### 1. Explicit capability derivation and opaque handles

Programs derive `Filum` explicitly from `Christus` via `m.filum()`. All five prelude concurrency types are opaque 16-byte capability-bearing structs carrying mark `{Filum}` with no exposed fields (preventing handle forgery):

- `Operarius` — OS thread handle (`Operarius.parere`, `o.iunge`).
- `Atomicus` — 64-bit cache-line-aligned atomic cell (`crea_atomicum`, `clavis_atomici`, `aperi_atomicum`, `lege_atomicum`, `pone_atomicum`, `adde_atomicum`, `commuta_atomicum`, `libera_atomicum`).
- `Claustrum` — futex-backed mutex (`crea_claustrum`, `clavis_claustri`, `aperi_claustrum`, `obsera`, `resera`, `libera_claustrum`).
- `Signum` — non-blocking async wakeup source backed by `eventfd2` (`crea_signum`, `clavis_signi`, `aperi_signum`, `signa`, `hauri`, `claude_signum`).
- `Reactor` — explicit non-blocking event poller backed by `epoll` (`crea_reactorem`, `inscribe_signum`, `exime_signum`, `expecta`, `claude_reactorem`).

Calling any `Filum` operation without holding or declaring `poscit Filum` is rejected at compile time with `EXS-E0421`.

### 2. First-class function addresses (`BFA_OP_FADDR`) and capability-safe workers

`Operarius.parere` takes a top-level worker function of type `functio(Filum, u64) -> u64` (empty capability row `poscit {}`). Lowering emits `BFA_OP_FADDR` (IR opcode 66), which lowers to `lea rax, [bfausr_<name>]` in fasmg and `(unsigned char *)(uintptr_t)&<name>` in C11. Structural `AST_TY_FN` comparison in `__chk_ty_same` ensures identical function signatures match while still rejecting workers that carry undeclared ambient capability rows.

### 3. Race-free thread join and generation-tagged handles

- In `compiler/x86_64/prelude/filum.asm`, `Operarius.parere` allocates a 64 KiB stack via `mmap` and spawns via `clone` with `CLONE_VM|CLONE_FS|CLONE_FILES|CLONE_SIGHAND|CLONE_THREAD|CLONE_SYSVSEM|CLONE_CHILD_CLEARTID`.
- `Operarius.iunge` waits on `slot.ctid` using shared `FUTEX_WAIT` (matching the kernel's `CLONE_CHILD_CLEARTID` wake key) before calling `munmap`, guaranteeing the child thread has completely exited before its stack is unmapped.
- Every handle encodes `(gen << 32) | (slot_idx + 1)`, and state transitions (`LIVE -> JOINING/CLOSING`) use a single 64-bit `lock cmpxchg` on `(gen, state)`. Double-join, stale/invalid keys, and post-reuse ABA attempts deterministically return `adversum(erratum { numerus: 22 })` (`EINVAL`). Double-close/double-free is idempotent, and post-close I/O returns `EBADF` (9).

### 4. Closed syscall surface and zero leakage

`compiler/x86_64/prelude/filum.asm` and `compiler/x86_64/prelude/filum_data.asm` are copied into emitted programs **only** when `potestates` contains `BFA_POTESTAS_FILUM`. Programs without `Filum` emit byte-identical output with zero concurrency syscalls. `tools/syscall-audit.sh` (`POTESTATES_TABLE['Filum']`) and `flake.nix` (`guardTable.Filum`) admit exactly: `read(0)`, `write(1)`, `close(3)`, `mmap(9)`, `munmap(11)`, `clone(56)`, `exit(60)`, `futex(202)`, `epoll_wait(232)`, `epoll_ctl(233)`, `eventfd2(290)`, `epoll_create1(291)`. The compiler binary `exsc` itself remains strictly on its closed 9-syscall allowlist.

### 5. Parity with C11

`tests/c/exsrt_shim.c` implements the identical surface using `<pthread.h>`, `<stdatomic.h>`, `<sys/epoll.h>`, and `<sys/eventfd.h>`, verified differentially against the fasmg backend under `gcc` `-O0`/`-O2` with UBSan and TSan.

## Consequences

- `Filum` programs can run parallel OS threads, lock-free atomics, futex mutexes, and non-blocking cooperative event loops with byte-for-byte parity between fasmg x86-64 and C11.
- Handle pools are bounded (64 threads/atomics/mutexes/signals, 32 reactors), avoiding hidden heap allocations; slot exhaustion returns `adversum(ENOMEM)`.
