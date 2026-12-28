# ADR 0024: Explicit CSPRNG Capability (`fortuna`)

- **Status:** Accepted
- **Date:** 2026-12-26
- **Spec sections:** §4.1, §4.6, §4.7, §10.3, §11, §12, §13

## Context

Exsecutor's capability model (§4.1, §4.6) reserves `fortuna` (ordinal 7) as the
randomness capability atom, with no ambient randomness anywhere in the language
or runtime. Until now, `fortuna` was declared in the atom table
(`AST_CAP_FORTUNA = 7`, `BFA_POTESTAS_FORTUNA = 1 shl 6`, `EXS_POTESTAS_FORTUNA`)
and recognized by `ego --potestates`, but had no prelude derivation from `Christus`,
no runtime routines, and no admitted syscall in `tools/syscall-audit.sh`.

Cryptographic protocols, nonces, key generation, and networking stacks require
direct access to the operating system's CSPRNG with explicit capability
accounting and zero silent fallback to weak or zeroed bytes.

## Decision

1. **Explicit derivation from `Christus`.** Add `m.fortuna() -> fortuna`
   (`exsrt_christus_fortuna`), total and idempotent on `Christus` (§4.7), mirroring
   `m.ambitus()` and `m.archivum()`. The `fortuna` carrier is an opaque unforgeable
   token requiring no mutable storage in `prelude_data.asm`.

2. **Safe CSPRNG operations on `fortuna`.** Expose three prelude methods whose
   receiver is `fortuna`:
   - `f.imple_octetos(b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>`
     (`exsrt_fortuna_imple_octetos`): fills exactly `n` bytes of a mutable byte
     array using length-polymorphic `&mutabilis acies<u8, 0>` (requiring a
     `mutabilis` root via `EXS-E0306` and compile-time literal bounds checking via
     `EXS-E0312`). Returns `prosperum(n)` on full fill or `adversum(erratum)` on
     kernel error; `n == 0` issues no syscall and returns `prosperum(0)`.
   - `f.alea_u64() -> u64` (`exsrt_fortuna_alea_u64`): draws 8 random bytes directly
     from the OS CSPRNG. Traps via `exsrt_abort` / `exsrt_abortus(1)` on fatal
     non-EINTR kernel failure rather than returning zeroed bytes.
   - `f.alea_u32() -> u32` (`exsrt_fortuna_alea_u32`): draws 4 random bytes directly
     from the OS CSPRNG, trapping on fatal non-EINTR kernel failure.

3. **Kernel CSPRNG backing and parity.**
   - **fasmg x86-64 backend:** `compiler/x86_64/prelude/fortuna.asm`, gated on
     `EXS_POTESTAS_FORTUNA` and embedded by `backend_fasmg/program.inc` only when
     `BFA_POTESTAS_FORTUNA` is set in the program's capability closure. Issues
     Linux `getrandom(2)` (x86-64 syscall 318, `flags = 0`, blocking until the
     kernel CSPRNG is seeded), looping on short reads and `-EINTR`.
   - **C11 backend:** `tests/c/exsrt_shim.c` implements the same four `exsrt_*`
     symbols using `syscall(SYS_getrandom, ..., 0u)` on Linux (looping on short
     reads and `EINTR`) and `arc4random_buf` on BSD/macOS, with identical
     `eventus<mensura, erratum>` byte layout and trap behavior.

4. **Syscall audit gating.** `tools/syscall-audit.sh --potestates` admits
   `getrandom(318)` for `fortuna` and for no other atom. Programs that do not use
   `fortuna` never emit `fortuna.asm` and stay byte-for-byte identical. `exsc`
   itself remains strictly on its closed 9-syscall allowlist.

## Consequences

- Any function drawing cryptographic randomness must visibly receive `fortuna`
  (as a parameter or via `poscit fortuna`); ambient calls and forging attempts
  are rejected at compile time (`EXS-E0301`, `EXS-E0303`, `EXS-E0305`,
  `EXS-E0421`).
- Buffer-fill safety is enforced by `EXS-E0306` (mutability) and `EXS-E0312`
  (compile-time literal bounds).
- `tools/syscall-audit.sh --potestates` cryptographically ties the presence of
  `getrandom(318)` in a compiled ELF binary to the `fortuna` atom.
