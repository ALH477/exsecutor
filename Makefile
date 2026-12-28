# Exsecutor compiler build.
#
# Build closure is exactly one tool: fasmg. If this Makefile ever grows a
# second build-path dependency, that is a bug -- see docs/spec §18.1.

FASMG   ?= fasmg
# fasmg resolves `include '...'` two ways: relative to the including file
# first, then via the INCLUDE-listed directories. vendor/fasmg-x86 is where
# the x86-64 instruction-set and ELF64-writer macro packages live (fasmg
# itself is architecture-neutral and ships none of that) -- see
# vendor/fasmg-x86/PROVENANCE.md. `nix develop` sets this to the repo's
# vendor/fasmg-x86 too; this default lets plain `make` work the same way
# outside the devShell, as long as `fasmg` is on PATH.
# Absolute, deliberately. tools/reproduce.sh builds from several different
# working directories on purpose (§9.3: output must not depend on cwd), and a
# relative INCLUDE resolves against whichever directory the child happens to
# be in -- fasmg then reports 'source file not found' for format/format.inc.
# The toolchain's location is fixed; only the source's location varies.
INCLUDE ?= $(CURDIR)/vendor/fasmg-x86
export INCLUDE

SRC     = compiler/x86_64/exsc.asm
OUT     = build/exsc

.PHONY: all clean test test-device test-lisp test-penus fmt fmt-check lint test-fmt audit reproduce smoke spec-check map-order-probe bootstrap bootstrap-redteam bootstrap-corpus mesh-cross-arch check

all: $(OUT)

# Every .inc and .bin under compiler/ is a real prerequisite: exsc.asm is a
# few dozen lines of `include`, and the ~30 files it pulls in are where all
# the code lives. Without this, editing lexer/lex.inc and running `make`
# silently reuses a stale binary -- which happened, and cost a wrong
# conclusion about whether a lexer fix had worked. fasmg has no depfile
# support, so this is a wildcard rather than generated deps. The .in tail is
# backend_c/prologue.c.in: prologue edits are code edits (Stage 5's vector
# typedefs proved a stale binary follows without it). The .asm tail is the
# runtime prelude, compiler/x86_64/prelude/prelude{,_data}.asm, which exsc
# carries with fasmg's `file` and copies into every OUT: without it, `make`
# after a prelude edit kept a binary that emitted the OLD prelude, and a
# program built with it tested nothing that had changed (found while
# buffering the standard streams, runtime.md 2.4 as amended).
EXSC_SRCS = $(shell find compiler -name '*.inc' -o -name '*.bin' -o -name '*.in' -o -name '*.asm' 2>/dev/null)

$(OUT): $(SRC) $(EXSC_SRCS) | build
	$(FASMG) $(SRC) $@
	chmod +x $@

build:
	mkdir -p build

# The compiler does not exist yet. tests/run.sh, tools/syscall-audit.sh and
# tools/reproduce.sh are all written to degrade honestly without it -- they
# exercise the fixtures in tests/unit/ and say plainly what they could not
# check. A hard `$(OUT)` prerequisite defeats that: make fails during
# dependency resolution ("No rule to make target 'compiler/x86_64/exsc.asm'")
# before any script runs, so the honest degradation is unreachable. Depend on
# the compiler only once there is a compiler to depend on.
ifneq ($(wildcard $(SRC)),)
  EXSC_DEP = $(OUT)
else
  EXSC_DEP =
endif

test: $(EXSC_DEP)
	tests/run.sh

# Self-hosted C11 bootstrap compiler (Issue #27, ADR 0028).
# Runs Stage 0 -> Stage 1 -> Stage 2 == Stage 3 fixed-point verification.
bootstrap: $(EXSC_DEP)
	FASMG=$(FASMG) tools/bootstrap-verify.sh

# Red-team security & ASan/UBSan audit of the bootstrapped compiler.
bootstrap-redteam: $(EXSC_DEP)
	tools/bootstrap-redteam.sh

# Differential corpus parity gate (reference exsc --emitte c vs exsc-bootstrap).
bootstrap-corpus: $(EXSC_DEP)
	tools/bootstrap-corpus-check.sh

# Live multi-process Noise_KK mesh E2E (StreamDB + BlockCard) & cross-arch proof.
mesh-cross-arch: $(EXSC_DEP)
	examples/mesh/proba_cross_arch.sh

# Lisp frontend (.exsl -> .exsc) unit and fasmg/C11 differential tests.
test-lisp: $(EXSC_DEP)
	python3 tools/lisp/exsl.py --check-dict all
	python3 -m unittest -v tools/lisp/test_exsl.py tools/lisp/test_dicts.py

# Formatter and linter for .exsc source (tools/exsfmt.py, tools/exslint.py).
# Separate Python 3 tools; exsc itself is unchanged. `fmt` rewrites the
# tracked .exsc files in place, `fmt-check` only reports, `lint` runs the
# default rules. None of them is a prerequisite of `check`: some fixtures
# deliberately hold the violations they test (CRLF, the legacy Mundus name).
EXSC_SOURCES = $(shell git ls-files '*.exsc' 2>/dev/null)

fmt:
	python3 tools/exsfmt.py $(EXSC_SOURCES)

fmt-check:
	python3 tools/exsfmt.py --check $(EXSC_SOURCES)

lint:
	python3 tools/exslint.py $(EXSC_SOURCES)

test-fmt: $(EXSC_DEP)
	python3 -m unittest -v tools/test_exsfmt_lint.py

# penus, the static package manager prototype (tools/penus/), including
# `penus aedifica`, which builds a locked package with build/exsc and fasmg.
test-penus: $(EXSC_DEP)
	python3 -m unittest discover -s tools/penus -p 'test_*.py' -v

# The device phase needs an AMD GPU and the ROCm runtime -- hardware, not a
# flake input -- so it is a separate target rather than part of `test`.
# With the flag given, a missing runtime or agent FAILS the phase.
test-device: $(EXSC_DEP)
	tests/run.sh --device=amdgcn

# §9.3: "No network access, ever, at any phase." Verified, not promised.
#
# Degrades the same way the other scripts do. With no compiler to audit, the
# useful thing is still available: --self-test assembles the tests/unit/
# fixtures and asserts the audit ACCEPTS the clean one and REJECTS the socket
# one, which proves the audit catches what it claims before there is any exsc
# to point it at. Passing a nonexistent $(OUT) instead just exits 2 and checks
# nothing. flake.nix's `audit` check has always used --self-test; this brings
# `make audit` into line with it.
audit: $(EXSC_DEP)
ifneq ($(wildcard $(SRC)),)
	tools/syscall-audit.sh $(OUT)
else
	tools/syscall-audit.sh --self-test
endif

# §9.3: byte-identical output under divergent ambient conditions.
reproduce: $(EXSC_DEP)
	tools/reproduce.sh

# Read-only spec integrity: §13 registry vs. diag/codes.inc, citation
# validity, evidence-marker discipline. No toolchain needed, so it is safe to
# run anywhere and cheap enough to run often.
spec-check:
	tools/spec-check.sh

# rt/map.inc's insertion-order guarantee, checked against two real memory
# layouts rather than asserted. Needs fasmg and the probe fixtures.
map-order-probe:
	tools/rt-map-order-probe.sh

# Everything that can be checked without a compiler, in one target. These were
# each invoked by nothing before -- not make, not flake.nix, not run.sh -- and
# a check that is never run is indistinguishable from one that does not exist.
check: spec-check test audit map-order-probe

# Assembles a tiny known-good fixture through the fasmg+INCLUDE toolchain, so
# the toolchain itself can be checked before compiler/x86_64/exsc.asm exists.
# Dependency-free beyond fasmg + coreutils.
smoke: | build
	$(FASMG) tests/unit/smoke.asm build/smoke
	chmod +x build/smoke
	build/smoke

clean:
	rm -rf build
