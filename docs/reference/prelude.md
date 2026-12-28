<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Prelude API Reference

This is the reference for the names Exsecutor provides to every module
without a declaration: the root capability `Christus`, the capability atoms,
the prelude types, and their methods and associated functions. It describes
`main` at `9bd1b6c` (`v0.4.0`).

**Sources.** Every signature below is copied from the checker's own prelude
table, `compiler/x86_64/checker/types/prim.inc`, and cross-checked against
the declaration table `compiler/x86_64/prelude/interface.inc` (part B, rows
0–88) and the capability marks in `compiler/x86_64/checker/rows/compute.inc`
(`chk_row_pre_marks`). Behaviour notes cite spec
`docs/spec/exsecutor-spec-v0.4.md` §4.6, §4.7, §5.1 and §11, and the ADRs
named in each section. For a first program, start with
[Getting started](../getting-started.md).

## How to read a signature

- A method's first parameter is its receiver (spec §8.6 decision 8). So
  `functio scribe(s: Scriptor, t: textus) -> mensura` is called `s.scribe(t)`.
- An **associated function** has no receiver and is called on the type:
  `Scriptor.ad_exitum(a)`, `Directorium.ad_radicem(a, via)`,
  `Operarius.parere(f, opifex, arg)`.
- Every prelude function row has an empty capability row of its own. The
  authority a call uses is the receiver's mark, or an atom passed explicitly
  as an argument (spec §4.2, §4.6). A function that uses a `Scriptor` `s`
  writes `poscit sicut s` to forward that authority.
- Rows marked `[OPEN]` in the tables are provisional, usually because the
  prelude's I/O still returns a count where spec §11 asks for
  `eventus<_, erratum>`. The signature shown is the one the compiler
  implements today.
- A prelude type's fields are not reachable by name. `s.a`, `s.descriptor`,
  `d.a` and the like are `EXS-E0305`, and so is any name that is not one of
  the type's rows (spec §4.6).

## Contents

1. [The root: `Christus`](#1-the-root-christus)
2. [Capability atoms](#2-capability-atoms)
3. [Primitive types](#3-primitive-types)
4. [`eventus<T, E>` and `erratum`](#4-eventust-e-and-erratum)
5. [`ambitus`: `Scriptor` and `Lector`](#5-ambitus-scriptor-and-lector)
6. [`archivum`: `Directorium`, `Lectorium`, `Scriptorium`](#6-archivum-directorium-lectorium-scriptorium)
7. [`horologium`: `Horologium` and `HorologiumMurale`](#7-horologium-horologium-and-horologiummurale)
8. [`fortuna`](#8-fortuna)
9. [`rete`: `Auscultator`, `Connexio`, `Datagramma`](#9-rete-auscultator-connexio-datagramma)
10. [`Filum`: `Operarius`, `Atomicus`, `Claustrum`, `Signum`, `Reactor`](#10-filum-operarius-atomicus-claustrum-signum-reactor)
11. [Text: `textus` and `octeti`](#11-text-textus-and-octeti)
12. [`alloc`](#12-alloc)
13. [Deterministic float math and bit-casts](#13-deterministic-float-math-and-bit-casts)

## 1. The root: `Christus`

`Christus` is the only root capability. A program receives it once, as the
parameter of its entry point (spec §4.1 rule 2, §4.7):

```exsecutor
publica functio initium(m: Christus) -> u8 { … }
```

Every other capability is derived from that value by a method call:

| signature | call | result |
|---|---|---|
| `functio ambitus(m: Christus) -> ambitus` | `m.ambitus()` | the `ambitus` atom |
| `functio archivum(m: Christus) -> archivum` | `m.archivum()` | the `archivum` atom |
| `functio horologium(m: Christus) -> horologium` | `m.horologium()` | the `horologium` atom |
| `functio fortuna(m: Christus) -> fortuna` | `m.fortuna()` | the `fortuna` atom |
| `functio rete(m: Christus) -> rete` | `m.rete()` | the `rete` atom |
| `functio filum(m: Christus) -> Filum` | `m.filum()` | the `Filum` atom |

These six are exactly the members the checker accepts on a `Christus`
receiver (`checker/types/member.inc`, `__chk_ty_pre_member`). The row
`functio alloc(m: Christus, n: mensura) -> alloc` exists in the table but is
not reachable; see [§12](#12-alloc).

A derived atom is usually bound for the scope with `sub`:

```exsecutor
firma h = m.horologium();
sub horologium = h;
```

## 2. Capability atoms

The capability namespace, as the compiler's atom table spells it
(`compiler/x86_64/ast/kinds.inc`, `ast_cap_names`, ordinals 1–13):

| atom | meaning | derived from `Christus` by |
|---|---|---|
| `Christus` | the root | received by `initium` |
| `alloc` | allocation | not reachable from source today ([§12](#12-alloc)) |
| `sermo` | human language / locale | no derivation on `Christus` |
| `horologium` | clocks | `m.horologium()` |
| `archivum` | filesystem | `m.archivum()` |
| `rete` | network | `m.rete()` |
| `fortuna` | randomness | `m.fortuna()` |
| `ambitus` | process environment and standard streams | `m.ambitus()` |
| `Filum` | threads, atomics, mutexes, reactor | `m.filum()` |
| `machina` | a separate compute device (spec §5.5) | no derivation on `Christus` |
| `Crudum` | raw pointers, unchecked casts, manual lifetimes | no derivation on `Christus` |
| `nucleus` | kernel host (ADR 0021) | no derivation on `Christus` |
| `guardia` | LSM authority (ADR 0021) | no derivation on `Christus` |

Spec §4.6 and §8.4 list the first eleven. `nucleus` and `guardia` were added
by ADR 0021. Atoms are identifiers in the capability namespace, not reserved
words (§8.4).

## 3. Primitive types

From the primitive table in `checker/types/prim.inc` (part 1) and spec §5:

| type | notes |
|---|---|
| `u1`–`u8`, `u16`, `u24`, `u32`, `u40`, `u48`, `u56`, `u64` | unsigned bit types (spec §5.2, §8.6); `u12` does not parse (`EXS-E0201`) |
| `i1`–`i8`, `i16`, `i24`, `i32`, `i40`, `i48`, `i56`, `i64` | signed integers, the same width set; `i12` is `EXS-E0301` |
| `f32`, `f64` | floating point (spec §5.4) |
| `mensura` | the target's own pointer width: 64 bits, or 32 on `mips64-none-o64` |
| `textus` | UTF-8 text, a two-word view (pointer and byte length) |
| `octeti`, `scalares`, `grapha` | byte, scalar-value and grapheme views; distinct types, not coercing views |
| `unit` | the empty value |
| `refero<T>`, `refero_communis<T>` | reference types (spec §6.4) |
| `acies<T, N>` | an array of `N` elements of `T`, extent in the type (spec §5.4) |
| `eventus<T, E>` | the prelude's sum type, [§4](#4-eventust-e-and-erratum) |

`octetus` (singular) is not a type; `*octetus` is `EXS-E0301`.

## 4. `eventus<T, E>` and `erratum`

Spec §11 and `docs/design/sum-types.md` D5:

```exsecutor
typus eventus<T, E> = casus prosperum(T),
                     casus adversum(E);
structura erratum { numerus: u16 }
```

Both are ordinary declarations that every module can name without declaring
them; a module's own declaration of one of these names shadows the prelude's
(spec §12). `eventus` is always written with two arguments:
`eventus<mensura>` and a bare `eventus` are `EXS-E0304`. Results are taken
apart with `discerne`:

```exsecutor
discerne d.lege_ex("lectio.txt") {
    casus prosperum(r) { /* r: Lectorium */ }
    casus adversum(e) { /* e.numerus: the kernel errno, or the prelude's own */ }
}
```

## 5. `ambitus`: `Scriptor` and `Lector`

Standard input, output and error belong to `ambitus` (spec §4.6).

### `Scriptor`

`structura Scriptor { a: ambitus, descriptor: i32 }`, capability-bearing,
mark `{ambitus}`. The fields are layout only and cannot be named.

| signature | call | notes |
|---|---|---|
| `functio ad_exitum(a: ambitus) -> Scriptor` | `Scriptor.ad_exitum(a)` | associated; standard output; total |
| `functio scribe(s: Scriptor, t: textus) -> mensura` | `s.scribe(t)` | writes a `textus`; `[OPEN]`, returns the count |
| `functio scribe_octeto(s: Scriptor, b: u8) -> mensura` | `s.scribe_octeto(b)` | writes one raw byte; `[OPEN]`, returns 1, or 0 on failure |
| `functio scribe_octetos(s: Scriptor, b: &acies<u8, 0>, n: mensura) -> mensura` | `s.scribe_octetos(b, n)` | writes `n` bytes from `b`; `[OPEN]` |

### `Lector`

`structura Lector { a: ambitus, descriptor: i32 }`, capability-bearing, mark
`{ambitus}`.

| signature | call | notes |
|---|---|---|
| `functio ab_introitu(a: ambitus) -> Lector` | `Lector.ab_introitu(a)` | associated; standard input |
| `functio lege_octeto(l: Lector) -> u16` | `l.lege_octeto()` | one byte, 0–255, or **256** at end of input or on a read error; `[OPEN]` |
| `functio lege_octetos(l: Lector, b: &mutabilis acies<u8, 0>, n: mensura) -> mensura` | `l.lege_octetos(b, n)` | reads fully into `b`; returns the count, and `count < n` means end of input or error; `[OPEN]` |

The buffer parameters `&acies<u8, 0>` and `&mutabilis acies<u8, 0>` accept a
byte array of any extent, but only for prelude rows. A literal `n` past the
end of the buffer is `EXS-E0312`; a non-literal `n` is not checked. A
`&mutabilis` argument needs a `mutabilis` root (ADR 0016).

## 6. `archivum`: `Directorium`, `Lectorium`, `Scriptorium`

ADR 0017. Holding `archivum` does not let a program name a file; it lets the
program derive a `Directorium`, and every path is resolved beneath it with
`openat2(2)` and `RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS | RESOLVE_NO_XDEV`.
All three types are capability-bearing with mark `{archivum}` and have no
field rows.

### `Directorium`

| signature | call | notes |
|---|---|---|
| `functio ad_radicem(a: archivum, via: textus) -> eventus<Directorium, erratum>` | `Directorium.ad_radicem(a, via)` | associated; `via` is absolute; `[OPEN]` spelling |
| `functio infra(d: Directorium, via: textus) -> eventus<Directorium, erratum>` | `d.infra(via)` | a directory beneath `d` |
| `functio lege_ex(d: Directorium, via: textus) -> eventus<Lectorium, erratum>` | `d.lege_ex(via)` | an existing regular file, to read |
| `functio crea(d: Directorium, via: textus) -> eventus<Scriptorium, erratum>` | `d.crea(via)` | a new file (`O_EXCL`, mode `0600`), to write |

### `Lectorium`

| signature | call | notes |
|---|---|---|
| `functio exlege_octeto(r: Lectorium) -> eventus<u16, erratum>` | `r.exlege_octeto()` | one byte, `256` at end of file; `adversum` on an error |

### `Scriptorium`

| signature | call | notes |
|---|---|---|
| `functio inscribe(w: Scriptorium, t: textus) -> eventus<mensura, erratum>` | `w.inscribe(t)` | writes a whole `textus` |
| `functio inscribe_octeto(w: Scriptorium, b: u8) -> eventus<mensura, erratum>` | `w.inscribe_octeto(b)` | writes one raw byte |

Neither write reports a short count as success. `erratum.numerus` is the
kernel's errno, or the prelude's own `EINVAL` for a relative root, an
interior NUL or a non-regular file, and `ENAMETOOLONG` for a path of 4096
bytes or more. There is no `close`, and no `mkdirat`, `unlinkat`,
`getdents64`, rewrite or append (spec §4.6).

From `tests/programs/archivum_radix/`:

```exsecutor
firma a = m.archivum();
sub archivum = a;
discerne Directorium.ad_radicem(a, "/tmp/exsecutor-radix") {
    casus prosperum(d) { /* d.infra("sub"), d.lege_ex(...), d.crea(...) */ }
    casus adversum(e) { redde 1; }
}
```

## 7. `horologium`: `Horologium` and `HorologiumMurale`

ADR 0023. Both clock types are capability-bearing with mark `{horologium}`
and no field rows.

| signature | call | notes |
|---|---|---|
| `functio monotonicum(h: horologium) -> Horologium` | `Horologium.monotonicum(h)` | associated; the monotonic clock |
| `functio nunc_ns(c: Horologium) -> u64` | `c.nunc_ns()` | monotonic nanoseconds |
| `functio dormi_ns(c: Horologium, ns: u64) -> u64` | `c.dormi_ns(ns)` | sleeps `ns` nanoseconds |
| `functio murale(h: horologium) -> HorologiumMurale` | `HorologiumMurale.murale(h)` | associated; the wall/UTC clock |
| `functio epocha_ns(w: HorologiumMurale) -> u64` | `w.epocha_ns()` | nanoseconds since the Unix epoch |

From `tests/programs/horologium/`:

```exsecutor
firma h = m.horologium();
sub horologium = h;
firma c = Horologium.monotonicum(h);
firma w = HorologiumMurale.murale(h);
```

## 8. `fortuna`

ADR 0024. `m.fortuna() -> fortuna` is total and idempotent. The operations
are methods on the atom itself.

| signature | call | notes |
|---|---|---|
| `functio imple_octetos(f: fortuna, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` | `f.imple_octetos(b, n)` | fills `n` bytes of `b` from the OS CSPRNG (`getrandom(2)`); `EXS-E0306` if not mutable, `EXS-E0312` for a literal `n` past the end |
| `functio alea_u64(f: fortuna) -> u64` | `f.alea_u64()` | traps on a fatal non-`EINTR` kernel failure rather than returning zeros |
| `functio alea_u32(f: fortuna) -> u32` | `f.alea_u32()` | same |

## 9. `rete`: `Auscultator`, `Connexio`, `Datagramma`

ADR 0025. IPv4 only. The three handle types are opaque and
capability-bearing with mark `{rete}`. Addresses are `u32` in host order
(`127.0.0.1` is `2130706433`), and port `0` asks for an ephemeral port.
Every operation returns `eventus<_, erratum>`.

### `Auscultator` (TCP listener)

| signature | call | notes |
|---|---|---|
| `functio ausculta(r: rete, ip: u32, portus: u16) -> eventus<Auscultator, erratum>` | `Auscultator.ausculta(r, ip, portus)` | associated; `socket`, `SO_REUSEADDR`, `bind`, `listen` |
| `functio portus(l: Auscultator) -> eventus<u16, erratum>` | `l.portus()` | the bound port, host byte order |
| `functio accipe(l: Auscultator) -> eventus<Connexio, erratum>` | `l.accipe()` | accepts a connection |
| `functio paratus(l: Auscultator, ms: u32) -> eventus<u8, erratum>` | `l.paratus(ms)` | `poll` for `POLLIN`, timeout in ms |
| `functio claude(l: Auscultator) -> eventus<u8, erratum>` | `l.claude()` | closes |

### `Connexio` (TCP stream)

| signature | call | notes |
|---|---|---|
| `functio connecte(r: rete, ip: u32, portus: u16) -> eventus<Connexio, erratum>` | `Connexio.connecte(r, ip, portus)` | associated |
| `functio mitte(c: Connexio, b: &acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` | `c.mitte(b, n)` | sends `n` bytes |
| `functio recipe(c: Connexio, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` | `c.recipe(b, n)` | receives up to `n` bytes; `0` is a clean EOF |
| `functio paratus(c: Connexio, ms: u32) -> eventus<u8, erratum>` | `c.paratus(ms)` | |
| `functio claude(c: Connexio) -> eventus<u8, erratum>` | `c.claude()` | |

### `Datagramma` (UDP socket)

| signature | call | notes |
|---|---|---|
| `functio liga(r: rete, ip: u32, portus: u16) -> eventus<Datagramma, erratum>` | `Datagramma.liga(r, ip, portus)` | associated; binds |
| `functio portus(u: Datagramma) -> eventus<u16, erratum>` | `u.portus()` | |
| `functio mitte_ad(u: Datagramma, b: &acies<u8, 0>, n: mensura, ip: u32, portus: u16) -> eventus<mensura, erratum>` | `u.mitte_ad(b, n, ip, portus)` | sends one datagram |
| `functio recipe_ex(u: Datagramma, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` | `u.recipe_ex(b, n)` | receives one datagram |
| `functio paratus(u: Datagramma, ms: u32) -> eventus<u8, erratum>` | `u.paratus(ms)` | |
| `functio claude(u: Datagramma) -> eventus<u8, erratum>` | `u.claude()` | |

`tests/programs/rete_loopback/` runs all three over the loopback interface.

## 10. `Filum`: `Operarius`, `Atomicus`, `Claustrum`, `Signum`, `Reactor`

ADR 0027. The atom is spelled `Filum`; the derivation is `m.filum()`. The
five types are opaque, capability-bearing, with mark `{Filum}`. Handles are
shared between threads by passing a `u64` key as the worker's argument and
reopening it with the matching `aperi_*` function. Calling a `Filum`
operation without holding or declaring `Filum` is `EXS-E0421`.

### `Operarius` (thread)

| signature | call | notes |
|---|---|---|
| `functio parere(f: Filum, opifex: functio(Filum, u64) -> u64, arg: u64) -> eventus<Operarius, erratum>` | `Operarius.parere(f, opifex, arg)` | associated; starts a top-level worker function |
| `functio iunge(o: Operarius) -> eventus<u64, erratum>` | `o.iunge()` | waits for the thread and returns the worker's result |

### `Atomicus` (64-bit atomic cell)

| signature | call | notes |
|---|---|---|
| `functio crea_atomicum(f: Filum, init: u64) -> eventus<Atomicus, erratum>` | `Atomicus.crea_atomicum(f, init)` | associated |
| `functio clavis_atomici(a: Atomicus) -> u64` | `a.clavis_atomici()` | the key to share |
| `functio aperi_atomicum(f: Filum, k: u64) -> eventus<Atomicus, erratum>` | `Atomicus.aperi_atomicum(f, k)` | associated; reopens by key |
| `functio lege_atomicum(a: Atomicus) -> u64` | `a.lege_atomicum()` | |
| `functio pone_atomicum(a: Atomicus, v: u64) -> unit` | `a.pone_atomicum(v)` | |
| `functio adde_atomicum(a: Atomicus, d: u64) -> u64` | `a.adde_atomicum(d)` | |
| `functio commuta_atomicum(a: Atomicus, exspectatum: u64, novum: u64) -> u64` | `a.commuta_atomicum(exspectatum, novum)` | compare and swap |
| `functio libera_atomicum(a: Atomicus) -> unit` | `a.libera_atomicum()` | |

### `Claustrum` (futex mutex)

| signature | call | notes |
|---|---|---|
| `functio crea_claustrum(f: Filum) -> eventus<Claustrum, erratum>` | `Claustrum.crea_claustrum(f)` | associated |
| `functio clavis_claustri(c: Claustrum) -> u64` | `c.clavis_claustri()` | |
| `functio aperi_claustrum(f: Filum, k: u64) -> eventus<Claustrum, erratum>` | `Claustrum.aperi_claustrum(f, k)` | associated |
| `functio obsera(c: Claustrum) -> unit` | `c.obsera()` | lock |
| `functio resera(c: Claustrum) -> unit` | `c.resera()` | unlock |
| `functio libera_claustrum(c: Claustrum) -> unit` | `c.libera_claustrum()` | |

### `Signum` (`eventfd2` wakeup)

| signature | call | notes |
|---|---|---|
| `functio crea_signum(f: Filum) -> eventus<Signum, erratum>` | `Signum.crea_signum(f)` | associated |
| `functio clavis_signi(s: Signum) -> u64` | `s.clavis_signi()` | |
| `functio aperi_signum(f: Filum, k: u64) -> eventus<Signum, erratum>` | `Signum.aperi_signum(f, k)` | associated |
| `functio signa(s: Signum, v: u64) -> eventus<u64, erratum>` | `s.signa(v)` | |
| `functio hauri(s: Signum) -> eventus<u64, erratum>` | `s.hauri()` | |
| `functio claude_signum(s: Signum) -> unit` | `s.claude_signum()` | |

### `Reactor` (`epoll` poller)

| signature | call | notes |
|---|---|---|
| `functio crea_reactorem(f: Filum) -> eventus<Reactor, erratum>` | `Reactor.crea_reactorem(f)` | associated |
| `functio inscribe_signum(r: Reactor, s: Signum, tag: u64) -> eventus<u64, erratum>` | `r.inscribe_signum(s, tag)` | registers `s` with `tag` |
| `functio exime_signum(r: Reactor, s: Signum) -> eventus<u64, erratum>` | `r.exime_signum(s)` | deregisters `s` |
| `functio expecta(r: Reactor, timeout_ms: i32) -> eventus<u64, erratum>` | `r.expecta(timeout_ms)` | waits for an event |
| `functio claude_reactorem(r: Reactor) -> unit` | `r.claude_reactorem()` | |

Double-join, stale keys and reuse attempts return
`adversum(erratum { numerus: 22 })` (`EINVAL`); double-close and double-free
are idempotent, and use after close returns `EBADF` (9). The handle pools are
bounded (64 threads, atomics, mutexes and signals, 32 reactors); exhaustion
returns `adversum(ENOMEM)` (ADR 0027). Worked programs:
`tests/programs/filum_opifices/`, `filum_reactor/`, `filum_adversaria/`.

## 11. Text: `textus` and `octeti`

Spec §5.1. These four rows are in the checker's table in
`checker/types/prim.inc` only; `prelude/interface.inc` has no record of them.

| signature | call | status on `main` |
|---|---|---|
| `functio octeti(t: textus) -> octeti` | `t.octeti()` | types and runs (`tests/programs/textus_octeti/`) |
| `functio numerus(b: octeti) -> mensura` | `b.numerus()` | types and runs; the byte count |
| `functio plica_unicode(t: textus) -> textus` | `t.plica_unicode()` | the checker accepts it, but requesting an artifact (`-o`, either backend) is refused with `EXS-E0305` and exit 1, and no artifact is written: the runtime has no UTF-8 case folder (`docs/design/lowering.md`). Without `-o` the front end still exits 0 |
| `functio plica_sermone(t: textus, s: sermo) -> textus` | `t.plica_sermone(sermo)` | same as `plica_unicode`; the `sermo` capability travels as the argument. Called without `sermo` in scope it is the checker's `EXS-E0421` |

`t.scalares()` and `t.grapha()` have no prelude row and are `EXS-E0305`.
`numerus` is defined on `octeti` only. An `octeti` view can be indexed by
byte, `v[i]` giving a `u8`; `t[i]` on a `textus` is `EXS-E0311`.

## 12. `alloc`

| signature | status |
|---|---|
| `functio alloc(m: Christus, n: mensura) -> alloc` | `[OPEN]`: the surface spelling and the unit of `n` are undecided (`prelude/interface.inc` row 6). On `main`, `m.alloc(64)` is `EXS-E0305`. |

The runtime has arena routines (`exsrt_alloc_novum` and friends,
`compiler/x86_64/prelude/README.md`), but no source spelling reaches them
today. `poscit alloc` can still be written in a row.


## 13. Deterministic float math and bit-casts

Spec §5.4. These rows live in the checker's table in `checker/types/prim.inc`
and lower inline to pure SSA IR (`fsqrt`, `fabs`, `fmin`, `fmax`, `ffloor`,
`fceil`, `ftrunci`, `fsin`, `fcos`, `fatan2`, `fexp`, `fln`, `bitcast`, plus
`fmax`+`fmin` for `clampa` and non-contracted `fmul`+`fadd` for `fma`) with
bit-for-bit identical IEEE-754 results on both the freestanding SSE2 `fasmg`
backend and the C11 backend (`--emitte c`), with zero `libm` dependency.
`f32` transcendentals widen to `f64`, execute the identical `f64` kernel, and
round back to `f32` (canonicalizing NaN to `0x7fc00000`).

### `f32`

| signature | call | semantics |
|---|---|---|
| `functio radix(x: f32) -> f32` | `x.radix()` | IEEE-754 correctly-rounded square root (`sqrtss` / `__builtin_sqrtf`, same IR as `radix_quadrata x`; `radix` remains an ordinary identifier) |
| `functio abs(x: f32) -> f32` | `x.abs()` | exact IEEE-754 sign-bit clear (`-0.0 -> +0.0`, `-Inf -> +Inf`, `-NaN -> +NaN`) |
| `functio min(x: f32, alter: f32) -> f32` | `x.min(y)` | IEEE-754-2019 `minimum`: NaN-propagating, `-0.0 < +0.0` |
| `functio max(x: f32, alter: f32) -> f32` | `x.max(y)` | IEEE-754-2019 `maximum`: NaN-propagating, `-0.0 < +0.0` |
| `functio pavimentum(x: f32) -> f32` | `x.pavimentum()` | round to integral toward `-Inf` (floor), bit-exact |
| `functio tectum(x: f32) -> f32` | `x.tectum()` | round to integral toward `+Inf` (ceil), bit-exact |
| `functio trunca(x: f32) -> f32` | `x.trunca()` | round to integral toward zero (trunc), bit-exact |
| `functio clampa(x: f32, lo: f32, hi: f32) -> f32` | `x.clampa(lo, hi)` | `x.max(lo).min(hi)`: NaN-propagating, `-0.0 < +0.0` |
| `functio fma(x: f32, a: f32, b: f32) -> f32` | `x.fma(a, b)` | deterministic non-contracted `(x * a) + b` (two IEEE-754 roundings; matches the SSE2 baseline with no FMA3 contraction) |
| `functio sinus(x: f32) -> f32` | `x.sinus()` | deterministic sine (3-part Cody-Waite for `|x| < 2^19`, Payne-Hanek for `|x| >= 2^19`; `<= 1 ULP`) |
| `functio cosinus(x: f32) -> f32` | `x.cosinus()` | deterministic cosine (same range reduction as `sinus`; `<= 1 ULP`) |
| `functio atan2(y: f32, x: f32) -> f32` | `y.atan2(x)` | deterministic four-quadrant `atan2(y, x)` (receiver is `y`, argument is `x`; IEEE-754 edge cases; `<= 1 ULP`) |
| `functio exp(x: f32) -> f32` | `x.exp()` | deterministic base-*e* exponential (subnormal-safe; `<= 1 ULP`) |
| `functio ln(x: f32) -> f32` | `x.ln()` | deterministic natural logarithm (subnormal-safe; `<= 1 ULP`; `±0 -> -Inf`, negative -> qNaN) |
| `functio octeti_u32(x: f32) -> u32` | `x.octeti_u32()` | raw IEEE-754 binary32 bit pattern |

### `f64`

| signature | call | semantics |
|---|---|---|
| `functio radix(x: f64) -> f64` | `x.radix()` | IEEE-754 correctly-rounded square root (`sqrtsd` / `__builtin_sqrt`) |
| `functio abs(x: f64) -> f64` | `x.abs()` | exact IEEE-754 sign-bit clear |
| `functio min(x: f64, alter: f64) -> f64` | `x.min(y)` | IEEE-754-2019 `minimum`: NaN-propagating, `-0.0 < +0.0` |
| `functio max(x: f64, alter: f64) -> f64` | `x.max(y)` | IEEE-754-2019 `maximum`: NaN-propagating, `-0.0 < +0.0` |
| `functio pavimentum(x: f64) -> f64` | `x.pavimentum()` | round to integral toward `-Inf` (floor), bit-exact |
| `functio tectum(x: f64) -> f64` | `x.tectum()` | round to integral toward `+Inf` (ceil), bit-exact |
| `functio trunca(x: f64) -> f64` | `x.trunca()` | round to integral toward zero (trunc), bit-exact |
| `functio clampa(x: f64, lo: f64, hi: f64) -> f64` | `x.clampa(lo, hi)` | `x.max(lo).min(hi)`: NaN-propagating, `-0.0 < +0.0` |
| `functio fma(x: f64, a: f64, b: f64) -> f64` | `x.fma(a, b)` | deterministic non-contracted `(x * a) + b` (two IEEE-754 roundings; matches the SSE2 baseline with no FMA3 contraction) |
| `functio sinus(x: f64) -> f64` | `x.sinus()` | deterministic sine (3-part Cody-Waite for `|x| < 2^19`, Payne-Hanek for `|x| >= 2^19`; `<= 6 ULP` near multiples of `pi/2`, `<= 1 ULP` on large arguments up to `DBL_MAX`) |
| `functio cosinus(x: f64) -> f64` | `x.cosinus()` | deterministic cosine (same range reduction as `sinus`) |
| `functio atan2(y: f64, x: f64) -> f64` | `y.atan2(x)` | deterministic four-quadrant `atan2(y, x)` (receiver is `y`, argument is `x`; IEEE-754 edge cases; `<= 3 ULP`) |
| `functio exp(x: f64) -> f64` | `x.exp()` | deterministic base-*e* exponential (subnormal-safe; `<= 2 ULP`) |
| `functio ln(x: f64) -> f64` | `x.ln()` | deterministic natural logarithm (subnormal-safe; `<= 1 ULP`; `±0 -> -Inf`, negative -> qNaN) |
| `functio octeti_u64(x: f64) -> u64` | `x.octeti_u64()` | raw IEEE-754 binary64 bit pattern |

### `u32` and `u64` bit-casts

| signature | call | semantics |
|---|---|---|
| `functio ad_f32(b: u32) -> f32` | `b.ad_f32()` | reinterpret raw IEEE-754 binary32 bits as `f32` |
| `functio ad_f64(b: u64) -> f64` | `b.ad_f64()` | reinterpret raw IEEE-754 binary64 bits as `f64` |

Worked differential tests: `tests/programs/float_math_intrinsics/` and `tests/programs/float_transcendentals/`.
