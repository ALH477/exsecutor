#!/usr/bin/env bash
# tools/theca/build-wasm32.sh -- theca Phase 0: build wasm32 core modules from
# Exsecutor sources and audit their import sections.
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
#
#   exsc aedifica --hospes mips64-none-o64 --emitte c   (32-bit mensura, pointers)
#     -> clang --target=wasm32 -ffreestanding -nostdlib  (the unit, and rt/theca_rt.c)
#     -> wasm-ld --no-entry --gc-sections                (one core module)
#     -> tools/theca/inspect-imports.py                  (imports only from "theca")
#
# usage: tools/theca/build-wasm32.sh [--concede ATOM[,ATOM...]] [--out DIR] [CASE...]
#   CASE is one source path, or several paths joined by commas (spec 12: the
#   files named form one compilation unit). With no CASE, a default set is
#   built: the hello world (examples/saluta + imprime + initium), each of
#   those three files alone, and several pure tests/programs modules.
#
# WHAT THIS PROVES: the modules compile, link, and import only "theca" host
# functions within the grant. It does NOT run them: no wasm runtime is
# required or used. The RFC's differential test against the mips64-none-o64
# emission (stdout, exit status, trap kind) needs a runtime and is not done here.
#
# exsc is not modified. Tool overrides: EXSC, CLANG, WASM_LD, FASMG.

set -u

ROOT=$(cd "$(dirname "$0")/../.." && pwd)
cd "$ROOT" || exit 2

CONCEDE="core,Christus,ambitus"
OUT="build/theca"
CASES=()
while [ $# -gt 0 ]; do
  case "$1" in
    --concede) CONCEDE="$2"; shift 2 ;;
    --concede=*) CONCEDE="${1#--concede=}"; shift ;;
    --out) OUT="$2"; shift 2 ;;
    -h|--help) sed -n '2,24p' "$0"; exit 0 ;;
    *) CASES+=("$1"); shift ;;
  esac
done

if [ ${#CASES[@]} -eq 0 ]; then
  CASES=(
    "examples/saluta.exsc,examples/imprime.exsc,examples/initium.exsc"
    "examples/saluta.exsc"
    "examples/imprime.exsc"
    "tests/programs/arithmetica/arithmetica.exsc"
    "tests/programs/lector/lector.exsc"
    "tests/programs/octeti/octeti.exsc"
    "tests/programs/basis64/basis64.exsc"
    "tests/programs/phi_loops/phi_loops.exsc"
    "tests/programs/float_division/float_division.exsc"
    "tests/programs/acies_float8/acies_float8.exsc"
    "tests/programs/copia_magna/copia_magna.exsc"
  )
fi

find_tool() {
  # $1: override value, $2: name on PATH, rest: nix store glob basenames
  local override="$1" name="$2"; shift 2
  if [ -n "$override" ]; then echo "$override"; return; fi
  if command -v "$name" >/dev/null 2>&1; then command -v "$name"; return; fi
  local g
  for g in "$@"; do
    local f
    for f in /nix/store/*-"$g"/bin/"$name"; do
      [ -x "$f" ] && { echo "$f"; return; }
    done
  done
  echo ""
}

CLANG=$(find_tool "${CLANG:-}" clang clang-21.1.8 clang-21.1.7)
WASM_LD=$(find_tool "${WASM_LD:-}" wasm-ld lld-21.1.8 lld-21.1.7)
EXSC="${EXSC:-build/exsc}"

if [ -z "$CLANG" ] || [ -z "$WASM_LD" ]; then
  echo "build-wasm32: need clang and wasm-ld (set CLANG / WASM_LD)" >&2
  exit 2
fi
command -v python3 >/dev/null 2>&1 || { echo "build-wasm32: need python3" >&2; exit 2; }

if [ ! -x "$EXSC" ]; then
  echo "build-wasm32: building $EXSC"
  make >/dev/null || { echo "build-wasm32: make failed" >&2; exit 2; }
fi

mkdir -p "$OUT"
echo "build-wasm32: exsc=$EXSC"
echo "build-wasm32: clang=$("$CLANG" --version | head -1)"
echo "build-wasm32: wasm-ld=$("$WASM_LD" --version | head -1)"
echo "build-wasm32: concede=$CONCEDE"
echo "build-wasm32: NOTE compile, link and import-section audit only; no module is executed (no wasm runtime is used)"

CFLAGS=(--target=wasm32 -ffreestanding -nostdlib -std=c11 -O2 -Wall -Wextra
        -ffunction-sections -fdata-sections)

"$CLANG" "${CFLAGS[@]}" -Werror -c tools/theca/rt/theca_rt.c -o "$OUT/theca_rt.o" || {
  echo "build-wasm32: theca_rt.c failed to compile" >&2; exit 1; }
echo "build-wasm32: tools/theca/rt/theca_rt.c compiled for wasm32 (-ffreestanding -nostdlib -Werror)"

pass=0
fail=0
for case in "${CASES[@]}"; do
  IFS=, read -r -a srcs <<< "$case"
  label=$(basename "${srcs[${#srcs[@]}-1]}" .exsc)
  [ ${#srcs[@]} -gt 1 ] && label="$label+${#srcs[@]}files"
  unit="$OUT/$label.c"

  if ! "$EXSC" aedifica --hospes mips64-none-o64 --emitte c "${srcs[@]}" -o "$unit" >/dev/null 2>"$OUT/$label.emit.err"; then
    echo "$case: FAIL exsc --emitte c"; sed 's/^/  /' "$OUT/$label.emit.err"; fail=$((fail+1)); continue
  fi
  if ! grep -q '_Static_assert(sizeof(void \*) == 4' "$unit"; then
    echo "$case: FAIL emitted unit does not assert 32-bit pointers"; fail=$((fail+1)); continue
  fi
  if ! "$CLANG" "${CFLAGS[@]}" -c "$unit" -o "$OUT/$label.o" 2>"$OUT/$label.cc.err"; then
    echo "$case: FAIL clang --target=wasm32"; sed 's/^/  /' "$OUT/$label.cc.err"; fail=$((fail+1)); continue
  fi

  # Export every function the unit defines (exs_*), so --gc-sections keeps
  # what the module can reach and drops shim routines it never calls. Their
  # host imports go with them, so the import section reflects use.
  exports=()
  while read -r sym; do
    exports+=("--export=$sym")
  done < <(grep -E '^[A-Za-z_][A-Za-z0-9_ *]*\bexs_[A-Za-z0-9_]*\([^;]*\)$' "$unit" \
           | sed -E 's/^.*\b(exs_[A-Za-z0-9_]*)\(.*$/\1/' | sort -u)

  wasm="$OUT/$label.wasm"
  if ! "$WASM_LD" --no-entry --gc-sections "${exports[@]}" "$OUT/$label.o" "$OUT/theca_rt.o" \
        -o "$wasm" 2>"$OUT/$label.ld.err"; then
    echo "$case: FAIL wasm-ld (undefined runtime symbol outside the Phase 0 {Christus, ambitus} surface?)"; sed 's/^/  /' "$OUT/$label.ld.err"; fail=$((fail+1)); continue
  fi
  bytes=$(wc -c < "$wasm" | tr -d ' ')
  if python3 tools/theca/inspect-imports.py --concede "$CONCEDE" "$wasm" > "$OUT/$label.audit.txt" 2>&1; then
    echo "$case: PASS linked $bytes bytes, ${#exports[@]} export(s); $(sed 's/^[^:]*: //' "$OUT/$label.audit.txt" | head -1)"
    pass=$((pass+1))
  else
    echo "$case: FAIL import audit"; sed 's/^/  /' "$OUT/$label.audit.txt"; fail=$((fail+1))
  fi
done

echo "build-wasm32: $pass passed, $fail failed (compile + link + import audit; not executed)"
[ "$fail" -eq 0 ]
