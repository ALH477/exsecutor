# ADR 0025 — Native IPv4 networking capability (`rete`)

- **Status:** Accepted
- **Date:** 2026-12-26
- **Deciders:** Asher LeRoy (ALH477)

## Context

Exsecutor's capability set (§4.6) reserves `rete` for networking, and
`tools/syscall-audit.sh --potestates` already enforces the §10.3 iff: no
socket-family syscall is admitted in any compiled binary unless `rete` is in
its capability closure, while `exsc` itself stays strictly on its closed
nine-syscall allowlist (§9.3).

Until now `rete` had no derivation method on `Christus`, no prelude handle
types, and no runtime routines in either the fasmg x86-64 backend or the C11
differential shim.

## Decision

1. **Derivation on `Christus`.** `m.rete() -> rete` is total (matching
   `m.ambitus()` and `m.archivum()` in §4.7), returning an opaque carrier
   token. Every network operation that creates a socket takes an explicit
   `r: rete` parameter and returns `eventus<Handle, erratum>` so runtime
   failures (`ECONNREFUSED`, `EADDRINUSE`, `EACCES`, sandbox refusal) are
   handled as values rather than traps.
2. **Three opaque 16-byte capability-bearing handles** (mark `{rete}`, no
   exposed field rows — matching ADR 0017's `Directorium`/`Lectorium`/`Scriptorium`
   soundness rules R1–R3):
   - `Auscultator` (IPv4 TCP listener):
     - `Auscultator.ausculta(r: rete, ip: u32, portus: u16) -> eventus<Auscultator, erratum>`
       (`socket` with `SOCK_CLOEXEC`, `setsockopt(SO_REUSEADDR=1)`, `bind`, `listen`)
     - `l.portus() -> eventus<u16, erratum>` (`getsockname`, host byte order — supports ephemeral port `0`)
     - `l.accipe() -> eventus<Connexio, erratum>` (`accept4` with `SOCK_CLOEXEC`, retrying `EINTR`)
     - `l.paratus(ms: u32) -> eventus<u8, erratum>` (`poll` for `POLLIN`, timeout clamped to `0x7FFFFFFF`, `POLLNVAL -> EBADF`)
     - `l.claude() -> eventus<u8, erratum>` (`close`)
   - `Connexio` (IPv4 TCP stream):
     - `Connexio.connecte(r: rete, ip: u32, portus: u16) -> eventus<Connexio, erratum>`
     - `c.mitte(b: &acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` (`sendto` with `MSG_NOSIGNAL`)
     - `c.recipe(b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` (`recvfrom`, `0` = clean EOF)
     - `c.paratus(ms: u32) -> eventus<u8, erratum>`
     - `c.claude() -> eventus<u8, erratum>`
   - `Datagramma` (IPv4 UDP socket):
     - `Datagramma.liga(r: rete, ip: u32, portus: u16) -> eventus<Datagramma, erratum>`
     - `u.portus() -> eventus<u16, erratum>`
     - `u.mitte_ad(b: &acies<u8, 0>, n: mensura, ip: u32, portus: u16) -> eventus<mensura, erratum>`
     - `u.recipe_ex(b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>`
     - `u.paratus(ms: u32) -> eventus<u8, erratum>`
     - `u.claude() -> eventus<u8, erratum>`
3. **Closed syscall gating.** `compiler/x86_64/prelude/rete.asm` is embedded
   into `compiler/x86_64/backend_fasmg/program.inc` as data (never executed by
   `exsc`) and emitted into a compiled program's executable segment ONLY when
   `BFA_POTESTAS_RETE` is set in its capability mask. Programs that do not use
   `rete` emit zero bytes of `rete.asm` and zero socket syscalls.
   `tools/syscall-audit.sh` admits `close(3)`, `poll(7)`, and `SOCKET_FAMILY`
   under `--potestates ...rete`.
4. **Defense in depth.** Every handle-taking routine rejects negative
   descriptors with `EBADF` (9) before issuing any syscall; `paratus` clamps
   `ms` to `0x7FFFFFFF` so large `u32` values cannot become `poll(2)`'s
   infinite wait, and maps `POLLNVAL` to `EBADF`; `mitte` passes
   `MSG_NOSIGNAL` so writing to a closed peer returns `EPIPE` instead of
   killing the process with `SIGPIPE`.
5. **Exact fasmg / C11 parity.** `tests/c/exsrt_shim.c` implements the exact
   same routines with matching error codes and `eventus` layout. Both
   `tests/programs/rete_loopback/` and `tests/programs/rete_adversaria/` run
   through both backends under `tests/run.sh`.

## Consequences

- `build/exsc` retains its exact nine-syscall allowlist (`make audit` passes).
- Non-network binaries remain byte-for-byte free of socket syscalls.
- Checker verification (`compiler/x86_64/checker/verify.inc`) was fixed to
  bound prelude declaration indices (bit 31 set) against `CHK_TY_PRE_COUNT`
  rather than `ast_decl_count`, which previously trapped on minimal modules
  whose prelude row index exceeded their AST declaration count.
- IPv6, DNS resolution, non-blocking `O_NONBLOCK` sockets, and TLS remain
  out of scope for this ADR (`[OPEN]`).
