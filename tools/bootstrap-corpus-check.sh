#!/usr/bin/env bash
# tools/bootstrap-corpus-check.sh -- differential corpus parity gate between
# reference build/exsc (--emitte c) and self-hosted exsc-bootstrap across
# tests/programs/.
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXSC_BIN="${EXSC_BIN:-$ROOT/build/exsc}"
CC="${CC:-gcc}"
BOOT_C="$ROOT/compiler/bootstrap/exsc_bootstrap.c"
HOST="$ROOT/compiler/bootstrap/exsc_host.c"
SHIM="$ROOT/tests/c/exsrt_shim.c"

if [ ! -x "$EXSC_BIN" ]; then
  echo "FAIL: reference compiler not found at $EXSC_BIN (run 'make all' first)" >&2
  exit 1
fi

WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT

BOOT_BIN="${EXSC_BOOT:-$WORKDIR/exsc-bootstrap}"
if [ ! -x "$BOOT_BIN" ]; then
  "$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$BOOT_C" "$HOST" -o "$BOOT_BIN"
fi

total=0
ref_accepted=0
ref_rejected=0
matched=0
diverged=0
boot_unsupported=0
boot_c11_err=0
both_rejected=0
false_accept=0

matched_list=()
diverged_list=()
boot_c11_err_list=()
false_accept_list=()

echo "== bootstrap-corpus-check: reference (exsc --emitte c) vs exsc-bootstrap =="

for dir in "$ROOT"/tests/programs/*/; do
  [ -d "$dir" ] || continue
  name="$(basename "$dir")"
  total=$((total + 1))

  testfile="$dir/TEST"
  sources_val=""
  stdin_val=""
  externus_val=""
  if [ -f "$testfile" ]; then
    testline="$(grep -m1 '^TEST:' "$testfile" || true)"
    for tok in $testline; do
      case "$tok" in
        sources=*) sources_val="${tok#sources=}" ;;
        stdin=*) stdin_val="${tok#stdin=}" ;;
        externus-host=*) externus_val="${tok#externus-host=}" ;;
      esac
    done
  fi

  srcs=()
  if [ -n "$sources_val" ]; then
    IFS=',' read -r -a raw_srcs <<< "$sources_val"
    for s in "${raw_srcs[@]}"; do
      srcs+=("$ROOT/$s")
    done
  else
    while IFS= read -r f; do
      srcs+=("$f")
    done < <(find "$dir" -maxdepth 1 -type f -name '*.exsc' | sort)
  fi

  if [ "${#srcs[@]}" -eq 0 ]; then
    continue
  fi

  ref_c="$WORKDIR/${name}_ref.c"
  boot_c="$WORKDIR/${name}_boot.c"
  rm -f "$ref_c" "$boot_c"

  set +e
  "$EXSC_BIN" aedifica --hospes x86_64-linux --emitte c "${srcs[@]}" -o "$ref_c" >/dev/null 2>&1
  ref_cc_rc=$?
  "$BOOT_BIN" aedifica --hospes x86_64-linux --emitte c "${srcs[@]}" -o "$boot_c" >/dev/null 2>&1
  boot_cc_rc=$?
  set -e

  if [ "$ref_cc_rc" -ne 0 ]; then
    ref_rejected=$((ref_rejected + 1))
    if [ "$boot_cc_rc" -eq 0 ]; then
      false_accept=$((false_accept + 1))
      false_accept_list+=("$name")
    else
      both_rejected=$((both_rejected + 1))
    fi
    continue
  fi

  ref_accepted=$((ref_accepted + 1))
  if [ "$boot_cc_rc" -ne 0 ]; then
    boot_unsupported=$((boot_unsupported + 1))
    continue
  fi

  # Both compilers accepted the unit: compile both C11 outputs and compare behavior.
  ref_bin="$WORKDIR/${name}_ref"
  boot_bin="$WORKDIR/${name}_boot"
  extra_c=()
  if [ -n "$externus_val" ]; then
    extra_c+=("$ROOT/$externus_val")
  fi

  set +e
  "$CC" -std=c11 -O2 -Wno-unused-function "$ref_c" "$SHIM" "${extra_c[@]}" -lm -o "$ref_bin" 2>"$WORKDIR/${name}_ref_cc.err"
  ref_link_rc=$?
  "$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$boot_c" "$SHIM" "${extra_c[@]}" -lm -o "$boot_bin" 2>"$WORKDIR/${name}_boot_cc.err"
  boot_link_rc=$?
  set -e

  if [ "$ref_link_rc" -ne 0 ]; then
    # Reference C11 did not link (e.g., needs special harness); skip runtime comparison.
    boot_unsupported=$((boot_unsupported + 1))
    continue
  fi

  if [ "$boot_link_rc" -ne 0 ]; then
    boot_c11_err=$((boot_c11_err + 1))
    boot_c11_err_list+=("$name")
    continue
  fi

  stdin_path="/dev/null"
  if [ -n "$stdin_val" ] && [ -f "$ROOT/$stdin_val" ]; then
    stdin_path="$ROOT/$stdin_val"
  fi

  set +e
  timeout 10s "$ref_bin" < "$stdin_path" > "$WORKDIR/${name}_ref.out" 2> "$WORKDIR/${name}_ref.err"
  ref_run_rc=$?
  timeout 10s "$boot_bin" < "$stdin_path" > "$WORKDIR/${name}_boot.out" 2> "$WORKDIR/${name}_boot.err"
  boot_run_rc=$?
  set -e

  mismatch=""
  if [ "$ref_run_rc" -ne "$boot_run_rc" ]; then
    mismatch="exit code ref=$ref_run_rc vs boot=$boot_run_rc"
  elif ! cmp -s "$WORKDIR/${name}_ref.out" "$WORKDIR/${name}_boot.out"; then
    mismatch="stdout differs"
  else
    ref_abort="$(grep -o 'exsecutor: abortus [0-9]*' "$WORKDIR/${name}_ref.err" | head -n 1 || true)"
    boot_abort="$(grep -o 'exsecutor: abortus [0-9]*' "$WORKDIR/${name}_boot.err" | head -n 1 || true)"
    if [ "$ref_abort" != "$boot_abort" ]; then
      mismatch="trap kind ref='$ref_abort' vs boot='$boot_abort'"
    fi
  fi

  if [ -n "$mismatch" ]; then
    diverged=$((diverged + 1))
    diverged_list+=("$name: $mismatch")
  else
    matched=$((matched + 1))
    matched_list+=("$name")
  fi
done

echo "  scanned:             $total programs"
echo "  reference accepted:  $ref_accepted"
echo "  reference rejected:  $ref_rejected (both rejected: $both_rejected, boot false-accept: $false_accept)"
echo "  parity matched:      $matched / $ref_accepted reference-accepted programs matched"
echo "  boot unsupported:    $boot_unsupported (ref accepted, boot rejected; + $boot_c11_err C11 compile errors)"
echo "  behavioral diverged: $diverged"

if [ "${#matched_list[@]}" -gt 0 ]; then
  echo "  matched programs:    ${matched_list[*]}"
fi
if [ "${#boot_c11_err_list[@]}" -gt 0 ]; then
  echo "  boot C11 errors:     ${boot_c11_err_list[*]}"
fi
if [ "${#false_accept_list[@]}" -gt 0 ]; then
  echo "  boot false-accepts:  ${false_accept_list[*]}"
fi
if [ "${#diverged_list[@]}" -gt 0 ]; then
  echo "FAIL: behavioral divergences detected between reference exsc and exsc-bootstrap:" >&2
  for d in "${diverged_list[@]}"; do
    echo "  - $d" >&2
  done
  exit 1
fi

# Locked baseline after the false-accept fixes, the 1 MiB source cap, and
# module-level `firma` constants: no corpus program the reference rejects may
# be accepted by exsc-bootstrap, and accepted-program parity must not fall
# below the measured 41 / 213.
MIN_MATCHED=41
if [ "$false_accept" -ne 0 ]; then
  echo "FAIL: exsc-bootstrap falsely accepted $false_accept program(s) the reference rejected" >&2
  exit 1
fi
if [ "$matched" -lt "$MIN_MATCHED" ]; then
  echo "FAIL: bootstrap parity $matched / $ref_accepted is below the locked baseline $MIN_MATCHED" >&2
  exit 1
fi

echo "PASS: bootstrap-corpus-check ($matched / $ref_accepted reference-accepted programs matched, 0 divergences, 0 false accepts)"
