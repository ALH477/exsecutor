# ADR 0023: Explicit clocks (`horologium`)

- **Status:** Accepted
- **Date:** 2026-12-26
- **Spec:** §4.3, §4.6, §4.7, §10.3

## Context

Exsecutor's foundational rule (§1) forbids any operation from implicitly reading
the host clock. Spec §4.6 reserves the `horologium` capability atom (ordinal 4),
and `backend_fasmg/program.inc` already emits `EXS_POTESTAS_HOROLOGIUM`, but
no derivation method, capability-bearing clock type, or prelude routine existed.
Downstream services (e.g. orchestrators, schedulers, protocol timeouts, and
telemetry) need both monotonic intervals/sleep and UTC wall-clock timestamps
without ever confusing the two or leaking clock syscalls into programs that do
not declare `horologium`.

## Decision

1. **Atom derivation on `Christus`.** `m.horologium() -> horologium` (prelude
   symbol `exsrt_christus_horologium`, total under §4.7) derives the `horologium`
   atom from `Christus` at `initium`.

2. **Two distinct opaque capability-bearing types (mark `{horologium}`).**
   Monotonic and wall/UTC clocks are separate nominal types with NO visible
   field rows (matching `Lector` and `Directorium`, ADR 0017 R3):
   - `Horologium` (16 bytes, monotonic clock):
     - `Horologium.monotonicum(h: horologium) -> Horologium` (associated)
     - `c.nunc_ns() -> u64` — reads `CLOCK_MONOTONIC` via `clock_gettime(228)`
       and returns monotonic nanoseconds (`tv_sec * 1_000_000_000 + tv_nsec`).
     - `c.dormi_ns(ns: u64) -> u64` — sleeps for `ns` nanoseconds via
       `nanosleep(35)`, retrying on `EINTR` with the kernel-returned remaining
       timespec. `ns == 0` returns `0` with no syscall. Returns `0` on full
       sleep, or remaining nanoseconds on unrecoverable error.
   - `HorologiumMurale` (16 bytes, wall/UTC clock):
     - `HorologiumMurale.murale(h: horologium) -> HorologiumMurale` (associated)
     - `w.epocha_ns() -> u64` — reads `CLOCK_REALTIME` via `clock_gettime(228)`
       and returns UTC nanoseconds since Unix epoch (`1970-01-01T00:00:00Z`).

   Each read routine hardcodes its kernel clock id (`CLOCK_MONOTONIC = 1` for
   `nunc_ns`, `CLOCK_REALTIME = 0` for `epocha_ns`) rather than trusting memory
   in the handle. Helpers taking `(c: Horologium) poscit sicut c` can read
   monotonic time and sleep, and CANNOT obtain the raw `horologium` atom or
   mint a `HorologiumMurale`.

3. **Closed syscall gating and audit.**
   - `compiler/x86_64/prelude/horologium.asm` sits behind
     `if EXS_POTESTAS_HOROLOGIUM` and is copied into `OUT` by
     `backend_fasmg/program.inc` ONLY when `BFA_POTESTAS_HOROLOGIUM` is set in
     the program's capability mask. Programs without `horologium` produce
     byte-identical output and gain zero clock syscalls.
   - `tools/syscall-audit.sh` (`POTESTATES_TABLE['horologium']`) and
     `flake.nix` (`guardTable.horologium`) admit `clock_gettime(228)` and
     `nanosleep(35)` under `horologium`.
   - `build/exsc` itself stays strictly on its 9-syscall allowlist.

4. **Backend parity.** `tests/c/exsrt_shim.c` mirrors all six prelude symbols
   using POSIX `clock_gettime` and `nanosleep`, checked by the differential
   suite under `tests/programs/horologium/`.

5. **Checker verifier fix.** `checker/verify.inc` previously dropped bit 31
   with `btr r13, 31` and compared the prelude row index against
   `ast_decl_count`. With prelude rows now reaching 32, a small program with
   fewer than 26 AST declarations referencing `Horologium` trapped with
   SIGILL. `__chk_v_path` now branches on carry (`jc .prelude_decl`) and
   validates prelude indices against `1..CHK_TY_PRE_COUNT`.

## Consequences

- No ambient clock exists anywhere in Exsecutor; calling `nunc_ns()` or
  `epocha_ns()` without a capability receiver fails at compile time
  (`EXS-E0301`).
- Monotonic and wall clocks cannot be confused at compile time (`EXS-E0303` /
  `EXS-E0305`).
- Programs that do not use `horologium` are unaffected byte-for-byte.
