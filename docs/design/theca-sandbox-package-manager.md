# RFC: `theca` — a secondary, architecture-agnostic, JIT-sandboxed package runner for Exsecutor

Status: design RFC, not yet implemented. Grounded in `ALH477/exsecutor` `main` (`7971bd4`, PR #59, `Mundus` -> `Christus`).

<p align="left">
<img src="../images/trvthnvke-emblem.svg" alt="The TrvthNvke emblem: a trefoil whose hub is a seal" width="48" height="48">
<a href="https://github.com/ALH477/TrvthNvke"><img src="../images/trvthnvke-badge.svg" alt="gated by TrvthNvke" width="161" height="20"></a>
</p>

**TrvthNvke.** This RFC is gated by [TrvthNvke](https://github.com/ALH477/TrvthNvke) (policy: `.trvthnvke.toml`). The emblem and badge above are byte-exact copies of the official graphics `docs/assets/trvthnvke-emblem.svg` and `docs/assets/trvthnvke-badge.svg` from `ALH477/TrvthNvke` at `43bd6ff`, kept in `docs/images/`. The claims below are checked by `trvthnvke verify`; they cover this document's grounding and those graphics, not the design itself, which is unimplemented.

<!-- truth:claim
id: theca-rfc-grounding
kind: file_contains
path: docs/design/theca-sandbox-package-manager.md
pattern: Grounded in `ALH477/exsecutor` `main` (`7971bd4`
-->
The status line of `docs/design/theca-sandbox-package-manager.md` grounds this RFC in `ALH477/exsecutor` `main` (`7971bd4`).
<!-- truth:end -->

<!-- truth:claim
id: theca-trvthnvke-emblem
kind: file_exists
path: docs/images/trvthnvke-emblem.svg
-->
The emblem is committed at `docs/images/trvthnvke-emblem.svg`.
<!-- truth:end -->

<!-- truth:claim
id: theca-trvthnvke-badge
kind: file_exists
path: docs/images/trvthnvke-badge.svg
-->
The badge is committed at `docs/images/trvthnvke-badge.svg`.
<!-- truth:end -->

<!-- truth:claim
id: theca-trvthnvke-policy
kind: file_contains
path: .trvthnvke.toml
pattern: docs/design/theca-sandbox-package-manager.md
-->
`.trvthnvke.toml` lists this RFC among the documents the gate reads.
<!-- truth:end -->

## 0. Verdict

Yes, as a **secondary** tool. `theca` (Latin *theca*, "case, sheath"; the name is unused anywhere in the tree) is a host-side runner and package manager. It **manages** a WebAssembly sandbox; it does not live inside one. It distributes one portable artifact, a core WebAssembly module, and runs it under an embeddable engine. `penus` stays the primary static source/build package manager. `exsc` gains no syscall, no flag and no backend in Phases 0–2.

Three repo facts change the shape of the earlier sketch ("`exsc --emitte c` -> `wasm32-wasi`"):

1. **`--emitte c` is library mode only.** It writes one C11 translation unit of functions. There is no `main`, no runtime and no prelude. The unit imports `exsrt_abortus` plus whichever `exsrt_*` prelude routines the module calls (`docs/design/c-backend.md` D1; spec §9.2). Whole-program C mode, "a freestanding C prelude and raw syscalls per architecture", is still `[OPEN]`. So a WASM target needs a **new C runtime shim** that implements the `exsrt_*` surface on WASI or on host imports. Today that surface exists only as the verification-only, Linux/libc `tests/c/exsrt_shim.c`.
2. **`wasm32` cannot compile today's 64-bit emission.** `--hospes x86_64-linux` output carries `_Static_assert(sizeof(void *) == 8, ...)`. Measured with clang 21.1.8: `--target=wasm32` and `--target=wasm32-wasi` both fail on that assert for `examples/saluta`. `--hospes wasm32-wasi` is rejected by `exsc` (exit 4, "not a value this build accepts").
3. **Two routes do compile, measured:**
   - **wasm64 (memory64):** the `x86_64-linux` emission of `saluta` and of 11 `tests/programs` modules (`arithmetica`, `acies_float8`, `horologium`, `fortuna`, `archivum_radix`, `rete_loopback`, `filum_opifices`, `filum_reactor`, `eventus`, `copia_magna`, `float_division`) compiled with `clang --target=wasm64 -ffreestanding -std=c11 -O2`. `saluta` linked with `wasm-ld -mwasm64` against stub `exsrt_*` definitions and produced a 1,435-byte module whose memory has flags=4 (64-bit).
   - **wasm32:** the `--hospes mips64-none-o64` emission, which asserts `sizeof(void *) == 4`, compiled with `--target=wasm32` for the same modules and linked to a 1,231-byte module.
   - Neither route was **executed**. There is no wasm runtime and no wasi-libc/wasi-sdk in the box's nix store, and the stubbed prelude does no I/O. Treat this as "compiles and links", not "runs correctly".

Recommendation: **wasm32 core module, built from the 32-bit-`mensura` emission**, as the v1 artifact. memory64 stays an option (see Seat 1).

## Seat 1 — Portable artifact and JIT runtime

### WASM vs a custom Exsecutor bytecode VM

| | WASM via `--emitte c` | Direct WASM backend in `exsc` | Custom bytecode VM |
|---|---|---|---|
| Work before first run | C shim for `exsrt_*` + wasm toolchain outside `exsc` | New backend in fasmg assembly, plus a `--hospes` row | New ISA, verifier, interpreter, and a JIT or interpreter per host arch |
| Sandbox properties | Bounds-checked linear memory, structured control flow, no raw jumps; mature engines | Same | Must be re-earned and re-audited |
| Toolchain trust | Adds clang/lld + wasm engine to the *package build*, not to `exsc` | `exsc` emits wasm text/binary itself | Self-contained |
| Fit with spec | §9.2 already names C as the "reach" backend; §10.1 already lists `wasm32-wasi` in `hospites` | Cleaner later | Against "keep the language small" |

Decision: WASM through the existing C backend first. A direct backend is Phase 3 at most. A custom VM is rejected: it duplicates WASM's verifier and sandbox for no capability gain.

### Host engines across x86_64, aarch64, riscv64 (checked Dec 2026)

- **Wasmtime / Cranelift.** The Cranelift README lists four backends: x86-64, aarch64, s390x and riscv64, and says all of them support Wasm MVP. Wasmtime's stability tiers put `x86_64-unknown-linux-gnu` at Tier 1 and `aarch64-unknown-linux-gnu` at Tier 2 (missing continuous fuzzing). `riscv64gc-unknown-linux-gnu` is Tier 2, missing a full-time maintainer. The **Pulley** interpreter is Tier 2 and is described as the baseline that works on all platforms. Caveat from the same page: on riscv64 the SIMD proposals need the V extension, otherwise engine creation fails unless they are disabled. Latest release seen: 52.0.1 (Dec 22, 2026).
- **WAMR.** The README lists RISCV64 among supported architectures (interpreter/AOT). The fast-JIT codegen directory `core/iwasm/fast-jit/cg/` contains only `x86-64`, so **fast JIT is x86-64 only**. `build_wamr.md` says SIMD is silently disabled on RISCV64. LLVM JIT on riscv64 was **not confirmed**.
- **Wasmer.** Its docs table "Backend support by ISA" marks Cranelift, LLVM and Singlepass as supported on riscv64gc. A 2025 PR (#5711) describes Singlepass riscv64 as rudimentary, with unwinding still a TODO. Treat Wasmer riscv64 as supported but less proven.

Decision: **embed Wasmtime** (C API, so the host can be C or Rust), with Cranelift JIT on x86_64/aarch64/riscv64 and **Pulley as the no-JIT fallback**. Pulley needs no writable-executable memory. WAMR is the small-footprint alternative, but on riscv64 it means interpreter or AOT, not fast JIT. AOT `cwasm` artifacts are architecture-specific, so they may be a local cache only and never the distributed identity.

### Where the package manager sits

`theca` is a host process outside `exsc`. For each run it:
1. verifies the artifact hash (and signature, if policy requires one);
2. reads the capability grant;
3. creates a fresh engine and store with memory, table and fuel limits;
4. links **only** the host functions that the grant admits;
5. instantiates the module and calls its entry.

The package manager never runs inside the guest. Fetching, the lockfile and signature checks are host code. A guest never receives network or filesystem authority in order to install anything.

Isolation from `exsc`: `theca` lives under `tools/theca/`, like `tools/lisp/`. It does not link into `exsc`, and `make audit` keeps checking `exsc`'s nine syscalls (`read write close fstat lseek mmap munmap openat exit_group`, `compiler/x86_64/rt/sys.inc`). The wasm toolchain and engine are build-platform tools, the same status `docs/design/c-backend.md` D1 gives a C compiler: never invoked by `exsc`, because `execve` is on no allowlist.

## Seat 2 — Capability security and syscall audit

### Mapping `Christus` and `poscit` onto host imports

Principle: the guest imports `exsrt_*` prelude routines, or host functions with the same signatures. It never imports raw WASI. `theca` defines a host module named `exsecutor`, and an import is linked only if its atom is granted. An ungranted import is a link error before instantiation, so refusal happens before any guest code runs. The static side mirrors `tools/syscall-audit.sh --potestates`: list the module's imports and check them against the grant.

| Atom (§4.6) | Native program syscalls (prelude README table) | `exsrt_*` surface (undefined symbols seen in wasm probes) | Host implementation in `theca` |
|---|---|---|---|
| core | `exit_group`, `write` to fd 2 | `exsrt_abortus` | trap -> `exsecutor: abortus N`, same line as both backends |
| `Christus` | none of its own | `exsrt_christus_{ambitus,archivum,horologium,fortuna,rete,filum}` | return an opaque token only if that atom is granted; otherwise the derivation fails |
| `ambitus` | `read`, `write` | `exsrt_scriptor_*`, `exsrt_lector_*` | host stdio only; argv/envp only if explicitly passed |
| `alloc` | `mmap`, `munmap` | `exsrt_alloc_*` (the test shim deliberately does not define them) | guest linear memory / `memory.grow`, capped by the store limiter; no host call |
| `archivum` | `openat2` (with site rules), `close`, `fstat`, `lseek`, `read`, `write` | `exsrt_directorium_*`, `exsrt_lectorium_*`, `exsrt_scriptorium_*` | preopened directory handles; see the beneath gap below |
| `horologium` | `clock_gettime`, `nanosleep` | `exsrt_horologium_*` | host monotonic/wall clock; **deny by default** for generators, or pin to `--epoch` for determinism |
| `fortuna` | `getrandom` | `exsrt_fortuna_*` | host CSPRNG |
| `rete` | socket family, `close`, `poll` | `exsrt_auscultator_*`, `exsrt_connexio_*`, `exsrt_datagramma_*`, `exsrt_rete_*` | **not in v1**; host sockets behind explicit grants later |
| `Filum` | `clone`, `futex`, `epoll*`, `eventfd2`, ... | `exsrt_operarius_*`, `exsrt_atomicus_*`, `exsrt_claustrum_*`, `exsrt_signum_*`, `exsrt_reactor_*` | **not in v1**; needs the wasm threads proposal. Pulley does not support threads |
| `sermo`, `machina` | `[OPEN]` | none | refuse |
| `Crudum` | `[OPEN]`; spec §5.2 says nothing implements `Crudum` yet | n/a | refuse any package whose computed closure has `Crudum` |

**`archivum` beneath gap.** The native prelude opens only with `openat2` and `RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS | RESOLVE_NO_XDEV`, and has no `openat` fallback (spec §4.6; `tests/c/exsrt_shim.c` `EXS_RESOLVE_SUB`). WASI's path resolution is not the same contract. `theca` must enforce beneath/no-symlink-escape in its own host code, or ship `archivum` as read-only preopens first. Do not claim parity until a differential test shows it.

**Grants are the consumer's, never the package's.** The effective grant is the intersection of what the consumer allows and what the package's **computed** closure needs. The closure is recomputed from source by `exsc ego --potestates`, never trusted from a hand-written `ego.exsc` (spec §10.2: the ego is generated, and `ego.exsc` is not parsed yet). §9.4 already requires that sandboxed generators "may not declare `Crudum`", which makes generators the first natural `theca` workload.

### Runtime defences

- **W^X.** A JIT writes code and then executes it, so the `theca` process cannot run under a strict W^X policy. `examples/potestas/potestas.exsc` already encodes this: `wx_cogitur` returns 0 for the wasm tier, "the unit hosts Cranelift, which must publish code". Options: Pulley (no executable pages); AOT-compile in a helper and map the result read-execute; or accept JIT and record the concession the way `wx_conceditur` does. Guest linear memory is never executable.
- **JIT spray / Spectre.** Use the engine's bounds-check and guard-page defaults, keep constant-time code out of scope, and run one guest per store. Do not co-locate mutually distrusting guests in one process if Spectre is in the threat model.
- **Memory and time.** Set store limits on memory, tables and instances. Use fuel for deterministic budgets (generators, §14's seeded determinism) and epoch interruption for wall-clock timeouts. Note that epoch interruption does not break a blocking `memory.atomic.wait`, which is one more reason to leave threads out of v1.
- **`externus("C")` / FFI.** Forbidden in sandbox packages by default. The closed ABI set is `sysv_amd64`, `aapcs64`, `lp64d` (spec §5.3), and none of them is a wasm ABI. A C dependency is admissible only if it is itself compiled to wasm and linked into the module, or exposed as an explicit host capability bridge that is named in the grant. Native objects count as `Crudum (⇒ ALL)` (§10.3).

### Supply chain

- Identity is **SHA-256 of the canonical artifact bytes**: the stripped `.wasm` as published. Nix-style `sha256-` spelling matches §10.1's illustration.
- Optional **Ed25519** signature over a domain-separated message: `"exsecutor-theca-v1\0" || sha256 || manifest-digest`. Ed25519 is already in the vetted set (ADR 0026). Nothing exotic.
- The build is not assumed reproducible across clang versions. The lockfile pins the **artifact** hash, and optionally the source hash plus the toolchain identity, so a rebuild can be compared.
- §9.6 applies: cache keys use the full content hash, never the interface hash.

## Seat 3 — Packaging, manifest interop, cross-arch, Nix

### Artifact layout

```
<name>-<versio>.theca        (deterministic ustar, sorted names, mtime 0)
  ego.exsc                   generated manifest (source of truth, §10)
  modulus.wasm               wasm32 core module
  potestates.txt             computed closure from `exsc ego --potestates`
  mensura.txt                "32" (records the pointer width the module was built for)
  signatura.ed25519          optional
```

The package hash is the SHA-256 of the archive bytes.

### Interop with `penus`

- One source of truth: `ego.exsc`. A library is built natively by `penus` or published as a `.theca`. The `hospites` list says which; `wasm32-wasi` is already listed in §10.1.
- `penus`'s proposed `ego.clausum` lockfile gains an optional artifact line: `<name> theca sha256-… [ed25519:…]`. Source pins stay as they are.
- Blocker shared with `penus`: `exsc` does not parse `ego.exsc` (the `HASH` token is `[OPEN]`, §8.4/§10.2), there is no import statement (§8.5 item 5), and cross-module closure resolution does not exist. `penus` and `ego.clausum` do not appear anywhere in the tree yet. Single-module packages (several files form one module, §12) work before that lands; multi-dependency packages do not.

### Concrete gaps between today's C output and runtime and WASM

| # | Gap | Evidence |
|---|---|---|
| G1 | No `wasm32-wasi` `--hospes` row | `exsc` exit 4; spec §9.5 lists it as not accepted |
| G2 | 64-bit emission refuses wasm32 | `_Static_assert(sizeof(void *) == 8)` fails under clang `--target=wasm32[-wasi]` |
| G3 | No C runtime for programs; library mode only | c-backend D1; the only `exsrt_*` implementation is `tests/c/exsrt_shim.c`, marked VERIFICATION-ONLY |
| G4 | The shim is Linux/libc-bound | includes `unistd.h`, `pthread.h`, `sys/epoll.h`, `sys/syscall.h`, `sys/socket.h`; calls `syscall(SYS_openat2)`, `syscall(SYS_getrandom)`, `clock_gettime`, `nanosleep`, `socket`/`bind`/`accept4`/..., `pthread_create`, `epoll_*`, `eventfd` |
| G5 | Record layouts assume 64-bit pointers | `ExsAmbitus` 40 bytes, `Scriptor`/`Lector`/`ExsManubrium` 16 bytes, descriptor at 8. The shim's asserts fail on wasm32 and pass on wasm64 |
| G6 | No libc sysroot for wasm on the box | clang 21.1.8 has wasm32/wasm64 backends, but `unistd.h` is missing for both wasm targets; no wasi-sdk in `/nix/store` |
| G7 | `mensura` is 32-bit on wasm32 | Programs whose results depend on `mensura` width or on addresses stored in records differ from x86-64. Differential oracle must be the `mips64-none-o64` emission, not the reference backend |
| G8 | Threads, sockets | need wasm threads / host sockets; out of v1 |
| G9 | memory64 + WASI | wasm64-wasi exists only as a non-standard fork effort; wasi-sdk issue #212 notes the component model does not yet specify memory64, which blocks wasm64-wasip2 |
| G10 | Spec drift | §9.5 says `aarch64-linux` is not accepted, but this build's usage error lists `aarch64-linux (--emitte c only)`, and its emission is byte-identical to `x86_64-linux`'s |

Emitted code itself is portable: the prologue avoids `__int128` on purpose (division-based overflow checks), uses `vector_size` (compiled on both wasm targets in `acies_float8`), uses `__builtin_memcpy`, and has no inline asm.

**wasm32 vs wasm64.** wasm32 has the widest runtime support and standard WASI, but needs 32-bit record layouts in the shim and a 32-bit `mensura`. wasm64 keeps 64-bit layouts and `mensura`, and compiled and linked here, but its WASI story is non-standard. Choose wasm32 for v1 and keep wasm64 as a Phase 3 evaluation. Either way `theca` should use its **own** host imports rather than WASI libc, which sidesteps most of G6 and G9.

### CLI sketch

`theca obsigna` (build a `.theca` from source via `exsc --emitte c` + clang/wasm-ld), `theca recense` (verify hashes, signatures, imports vs declared closure), `theca curre --concede ambitus,... [--fuel N] [--interpres]`, `theca advehe <url>` (fetch by hash). Fetching is separate from running, and running is offline.

## Phased roadmap

- **Phase 0: WASM C runtime shim.** `tools/theca/rt/`: freestanding C implementations of `exsrt_abortus`, the `Christus` derivations and `ambitus` streams, with 32-bit-pointer record layouts, calling `theca` host imports. Build `--hospes mips64-none-o64 --emitte c` -> `clang --target=wasm32` -> `wasm-ld`. Differential test against the mips64-none-o64 C emission run natively/emulated, on stdout, exit status and trap kind. No `exsc` change.
- **Phase 1: single-module runner.** Embed Wasmtime with Cranelift, plus Pulley fallback. Link imports by grant, set memory limits and fuel, refuse `Crudum`, `externus`, `rete` and `Filum`. Run the import audit. CI on x86_64, plus aarch64/riscv64 through qemu-user or native boards.
- **Phase 2: package manager.** `.theca` archive, SHA-256 identity, optional Ed25519, lockfile interop with `penus`'s `ego.clausum`, Nix adapter (fixed-output fetch of the archive, then `theca curre`). `archivum` read-only preopens with beneath enforcement. Sandboxed §9.4 generators as the first workload. Multi-module packages wait on the `HASH` token, the `ego.exsc` reader and closure resolution.
- **Phase 3: optional hardening.** Evaluate wasm64/memory64, a direct WASM backend in `exsc`, a real `wasm32-wasi` `--hospes` row, `rete`/`Filum`, and riscv64 JIT behaviour on real hardware (V-extension SIMD caveat).

## Honest limits

- Nothing was executed under a wasm runtime. The evidence is compile and link only.
- `theca` adds a large trusted computing base (clang, lld, a wasm engine) outside `exsc`. That is acceptable only because it stays secondary.
- Capability enforcement at the import boundary is only as good as the host implementations. `archivum` beneath-semantics is the hardest one.
