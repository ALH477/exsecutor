<!--
SPDX-License-Identifier: GPL-3.0-or-later
SPDX-FileCopyrightText: 2026 DeMoD LLC
-->

# Governance

This document says who decides what in Exsecutor, under what licence, what a
pull request must pass, how to report a security problem, and how a language
or tooling change is proposed. `CONTRIBUTING.md` is the detailed guide to
working in the tree; this document does not replace it.

## Maintainers

Exsecutor is maintained by Asher LeRoy (`ALH477`), founder of DeMoD LLC,
which holds the copyright in the project's own work (`AUTHORS`).
`SECURITY.md` describes it as one person's project. The maintainer reviews
and merges changes, decides releases, and makes the final call on language
and tooling proposals. There is no separate committee.

Work inside the tree is split into exclusive directory scopes
(`.claude/agents/README.md`, `CONTRIBUTING.md` "Scopes are exclusive").
That is a working arrangement, not a transfer of decision authority.

## Licence

The project's own work is **GPL-3.0-or-later** (`LICENSE`), with the
additional permissions in `LICENSE.EXCEPTION` and the grants in
`LICENSE.GRANTS` (three files are also offered under LGPL-3.0-only).
`vendor/` keeps its own licences: `vendor/fasmg-x86/` is third-party
BSD-3-Clause, and DeMoD LLC's HydraMesh, HydraModem and StreamDB copies are
LGPL-3.0-only or LGPL-2.1-or-later as their `PROVENANCE.md` files record.
The two TrvthNvke graphics in `docs/images/` are Apache-2.0. `REUSE.toml`
records the holder and licence of every file, and the licence texts are in
`LICENSES/`. BSD-3-Clause applies only to the vendored fasmg, not to
Exsecutor itself.

Outside contributions will require a contributor licence agreement with
DeMoD LLC. Until that agreement is published, pull requests from outside
contributors are not merged (`CONTRIBUTING.md`, "Copyright and outside
contributions").

## Pull requests

A change is ready when the checks below are green and the commit message says
what was run, with the numbers (`CONTRIBUTING.md`, "Evidence"). These are
the checks `.github/workflows/ci.yml`, `.github/workflows/trvthnvke.yml`
and the `reuse` job run:

| check | what it holds |
|---|---|
| `make all` | the compiler builds |
| `make audit` | `build/exsc` uses only the nine allowed syscalls |
| `make reproduce` | output is byte-identical across directories, times, locales and hostnames |
| `tests/run.sh` | unit, conformance, program and differential fixtures, above their floors |
| `tools/spec-check.sh` | generated tables match the specification; evidence markers are well formed |
| `tools/syscall-audit.sh --self-test` | the audit itself still catches what it claims to |
| `nix flake check` | the flake builds and its checks pass |
| `reuse lint` | every file has a declared copyright and licence (REUSE 3.3) |
| `trvthnvke verify --fail --receipt --json` | bound claims in gated documents still hold |

A pull request also follows the rules in `CONTRIBUTING.md`: no new syscall,
no invented or renumbered error code, fixtures proven non-vacuous by
mutation, and the fasmg and C11 backends kept in parity.

## Security

Report a vulnerability through a **GitHub security advisory** on this
repository (the "Security" tab, "Report a vulnerability"). Do not open a
public issue, and do not use any email address found in the tree.
`SECURITY.md` defines what counts as a security report here: above all, a
program or the compiler reaching ambient state that the audit or the type
system did not show. It also says what to expect from a one-person project.

## Proposing a change

- **Language and tooling proposals** start as a design document under
  `docs/design/`, with a status line saying whether it is a proposal, partly
  built, or built. `docs/design/` documents are hypotheses until code runs;
  unbuilt claims carry `[OPEN]` or `[UNTESTED]`. Discussion happens on the
  pull request or an issue.
- **A decision that binds the project** is recorded as an ADR in
  `docs/decisions/`. ADRs are numbered sequentially and never edited into a
  new decision; a changed decision gets a new ADR that supersedes the old one.
- **A change to the language** amends `docs/spec/` in the same change, with
  the reason in the commit message. A new error code is a spec amendment to
  §13 first.
- **A new lexicon root** follows the coinage process in §3.9 and
  `CONTRIBUTING.md`, "Proposing a root coinage", and is reviewed by someone
  other than its proposer.
- **Stability.** Whether a proposal breaks the surface, and which version it
  may land in, is judged by `docs/STABILITY.md`.
