<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Stability, versioning and deprecation

This document says what a version number of Exsecutor promises, what it does
not promise yet, and how a change that breaks existing programs is announced.
It describes the policy; `CHANGELOG.md` records what each release actually
changed. Where this document and the specification
(`docs/spec/exsecutor-spec-v0.4.md`) disagree about the language, the
specification wins and this document is corrected.

## Version numbers

Releases are tagged `vMAJOR.MINOR.PATCH` and follow
[Semantic Versioning 2.0.0](https://semver.org/), as `CHANGELOG.md` states.
`v0.4.0` (2026-12-27) is the first release. Its number matches the
specification it implements, `exsecutor-spec-v0.4.md`.

## Before 1.0: `0.y.z`

SemVer clause 4 applies: a `0.y` version is initial development, and anything
may change at any time. `CHANGELOG.md` says the same for this release: there
is no 1.0 stability guarantee yet, and the stability freeze is intentionally
left for 1.0.

What the project does commit to before 1.0:

- **Breaking changes are written down.** Every release that breaks existing
  source, command lines or emitted artifacts lists each break under a
  `### Breaking changes` heading in `CHANGELOG.md`, naming what stopped
  working and what replaces it. `v0.4.0` did this for the rename of the root
  capability from `Mundus` to `Christus` (#59): code naming `Mundus` as the
  root capability type no longer compiles and is rejected with `EXS-E0301`,
  and no alias was kept.
- **A breaking change bumps `MINOR`** (`0.4.x` to `0.5.0`). A `PATCH`
  release (`0.4.x`) is meant for fixes and additions that do not break
  existing programs. This is an intention, not a guarantee, until 1.0.
- **No deprecation window is promised.** A pre-1.0 break may remove the old
  form in the same release, as the `Mundus` rename did.
- **Downstream users pin a version.** DeMoD's orchestrator, Monarchy and kiln
  already build against this repository (`CHANGELOG.md`, "Known pre-1.0
  limits"); before 1.0 they should pin a tag or commit, not a range.

What does not change even before 1.0, because the specification already makes
it permanent:

- **Error codes.** Codes are permanent and are never renumbered (§8.3);
  diagnostic text may change. §13 is the only registry.
- **Registered roots.** A root registered under §3.9 is permanent: it may be
  deprecated, never reused for a different meaning (§3.9.4).
- **ADR and conformance-entry numbers** are never reused or renumbered
  (`docs/decisions/README.md`, `CONTRIBUTING.md`).

## The 1.0 stability surface

From `1.0.0`, the following are the public surface, and an incompatible
change to any of them requires a new major version:

1. **Surface syntax.** Source rules, keywords, operators and sigils, literals
   (including escapes), and the phrase grammar, as specified in §8 of the
   specification. A program that compiles on `1.0.0` keeps compiling, with
   the same meaning, on every later `1.x` release.
2. **Prelude types and capabilities.** The root capability `Christus` and
   the atoms derived from it (§4.6, §4.7), the capability-bearing prelude
   types and their methods (`Scriptor`, `Lector`, `Directorium`,
   `Horologium`, `Connexio`, and the rest of
   `compiler/x86_64/prelude/`), the built-in types, and `poscit` row
   semantics (§4).
3. **The `exsc` command line.** Subcommand names (§12), the option
   spellings `--hospes`, `-o`, `--env`, `--epoch`, `--diagnostica`
   and `--emitte` with their accepted values, the accepted `--hospes`
   rows, and the exit-status meanings (0 completed, 1 diagnostics, 2 usage
   error, 3 host or internal failure, 4 not implemented). Adding a new
   option, value or subcommand is not a break; removing or changing one is.
   A subcommand that exits 4 ("not implemented") in 1.0 may be implemented in
   a later `1.x` release.
4. **The C11 contract.** The `--emitte c` library unit, the `--emitte h`
   C header and the `--emitte rs` Rust `extern "C"` block
   (`docs/design/c-backend.md` D9): the names and signatures of the
   `publica` functions a unit defines, and the `exsrt_*` runtime symbols a
   unit imports, which the host supplies (`exsrt_abortus` and the capability
   runtime, as `tests/c/exsrt_shim.c` does for the tests).
5. **The compiler's nine-syscall allowlist.** `read(0) write(1) close(3)
   fstat(5) lseek(8) mmap(9) munmap(11) openat(257) exit_group(231)`, checked
   by `make audit`. The ceiling is never raised past these nine without a
   major version, and a socket-family syscall is never added (§9.3).
6. **Diagnostic codes**, which are already permanent (above).

Not part of the surface, before or after 1.0:

- the compiler's internals: assembly sources, the IR, the macro dialect, and
  the exact bytes of emitted fasmg or C text (those bytes are reproducible,
  `make reproduce`, but their layout is not an interface);
- the stage dumps `--emitte tokens`, `--emitte cst` and `--emitte ast`,
  which are debugging output (spec §18.2);
- `docs/design/` documents, `prototypes/`, and examples, except where an
  example is also a downstream dependency recorded in `CHANGELOG.md`;
- tools under `tools/` other than `exsc` itself, including the Lisp
  frontend (`tools/lisp/`), unless a later release says otherwise.

## Deprecation after 1.0

Once `1.0.0` ships:

- A feature on the stability surface that is to be removed is first
  **deprecated** in a `1.x` release. It keeps working for the rest of the
  `1.x` series, and where the compiler can tell, using it produces a
  warning diagnostic that names the replacement.
- It may be **removed only in the next major version** (`2.0.0` or later),
  and only if it was deprecated in an earlier release. So a deprecation lasts
  at least until the end of the major series it was announced in.
- A deprecated root or error code is never reused for another meaning.

## How breaking changes are communicated

- `CHANGELOG.md`, under `### Breaking changes` for the release, and under
  `### Deprecated` for a deprecation.
- The specification is amended in the same change, with the reason recorded
  (`CONTRIBUTING.md`, "The spec is the source of truth").
- A decision that changes an earlier one gets a new ADR that supersedes the
  old one; the old ADR is not rewritten (`docs/decisions/README.md`).
- The GitHub release notes for the tag point at the `CHANGELOG.md` entry.
