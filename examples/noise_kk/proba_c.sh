#!/usr/bin/env bash
# examples/noise_kk/proba_c.sh -- end-to-end, red-team, production-isolation,
# and live Python noiseprotocol interoperability verification for Noise_KK.
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
exsc="$root/build/exsc"
crypto_dir="$root/examples/cryptographia"
[ -x "$exsc" ] || { echo "proba_c: $exsc missing -- run 'make all'" >&2; exit 2; }

ccs=("$@")
if [ ${#ccs[@]} -eq 0 ]; then
  for c in gcc clang; do
    command -v "$c" >/dev/null 2>&1 && ccs+=("$c")
  done
fi
[ ${#ccs[@]} -gt 0 ] || { echo "proba_c: no C compiler found" >&2; exit 2; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
fail=0

emit() { "$exsc" aedifica --hospes x86_64-linux --emitte "$3" "$1" -o "$2" >/dev/null 2>&1; }

for k in c h; do
  emit "$here/noise_kk.exsc" "$work/noise_kk.gen.$k" "$k"
  emit "$here/noise_kk.exsc" "$work/again.gen.$k" "$k"
  if [ -s "$work/noise_kk.gen.$k" ] && cmp -s "$work/noise_kk.gen.$k" "$work/again.gen.$k"; then
    echo "  [ok]   --emitte $k emitted twice, byte-identical ($(wc -c <"$work/noise_kk.gen.$k") bytes)"
  else
    echo "  [FAIL] --emitte $k: two emissions differ or wrote nothing"; fail=1
  fi
done

if [ -f "$here/noise_kk.h" ]; then
  if cmp -s "$here/noise_kk.h" "$work/noise_kk.gen.h"; then
    echo "  [ok]   noise_kk.h matches fresh --emitte h byte-for-byte"
  else
    echo "  [FAIL] noise_kk.h drifted from --emitte h"; diff -u "$here/noise_kk.h" "$work/noise_kk.gen.h" | head -30; fail=1
  fi
fi

probe_san() {
  local cc=$1
  printf 'int main(void){return 0;}\n' >"$work/san_probe.c"
  if "$cc" -fsanitize=address,undefined -fno-sanitize-recover=all "$work/san_probe.c" -o "$work/san_probe" >/dev/null 2>&1      && "$work/san_probe" >/dev/null 2>&1; then
    echo "asan+ubsan"
  elif "$cc" -fsanitize=undefined -fno-sanitize-recover=all "$work/san_probe.c" -o "$work/san_probe" >/dev/null 2>&1      && "$work/san_probe" >/dev/null 2>&1; then
    echo "ubsan"
  else
    echo "none"
  fi
}

for cc in "${ccs[@]}"; do
  command -v "$cc" >/dev/null 2>&1 || { echo "  [FAIL] $cc: not on PATH"; fail=1; continue; }
  san_mode="$(probe_san "$cc")"
  san_flags=()
  if [ "$san_mode" = "asan+ubsan" ]; then
    san_flags=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
  elif [ "$san_mode" = "ubsan" ]; then
    san_flags=(-fsanitize=undefined -fno-sanitize-recover=all)
  fi

  # 1. Production build (NO EXSC_NOISE_TEST_HOOKS): verify test hook symbol is ABSENT
  prod_bin="$work/proba_prod_$(basename "$cc")"
  if "$cc" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter        "${san_flags[@]}"        -I "$work" -I "$here" -I "$crypto_dir"        "$work/noise_kk.gen.c"        "$crypto_dir/exsc_crypto_openssl.c"        "$here/exsc_noise_kk.c"        "$here/proba.c"        -lcrypto -o "$prod_bin"      && "$prod_bin" >"$work/run_prod.out" 2>&1; then
    if nm -u "$prod_bin" 2>/dev/null | grep -q exsc_noise_kk_set_ephemeral_for_test        || nm "$prod_bin" 2>/dev/null | grep -q exsc_noise_kk_set_ephemeral_for_test; then
      echo "  [FAIL] $cc prod build leaked test hook symbol!"; fail=1
    else
      echo "  [ok]   $cc -O2 prod [$san_mode, no test hooks]: $(cat "$work/run_prod.out")"
    fi
  else
    echo "  [FAIL] $cc -O2 prod [$san_mode]"; cat "$work/run_prod.out" 2>/dev/null || true; fail=1
  fi

  # 2. Test-hooks build (-DEXSC_NOISE_TEST_HOOKS) at -O0 and -O2
  for opt in -O0 -O2; do
    out="$work/proba_hooks_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -DEXSC_NOISE_TEST_HOOKS          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          "${san_flags[@]}"          -I "$work" -I "$here" -I "$crypto_dir"          "$work/noise_kk.gen.c"          "$crypto_dir/exsc_crypto_openssl.c"          "$here/exsc_noise_kk.c"          "$here/proba.c"          -lcrypto -o "$out"        && "$out" >"$work/run.out" 2>&1; then
      echo "  [ok]   $cc $opt hooks [$san_mode]: $(cat "$work/run.out")"
    else
      echo "  [FAIL] $cc $opt hooks [$san_mode]"; cat "$work/run.out" 2>/dev/null || true; fail=1
    fi
  done
done

# 3. Live Python noiseprotocol interoperability (when noiseprotocol is available)
PY_BIN="${NOISE_PYTHON:-python3}"
if "$PY_BIN" -c "import noise" >/dev/null 2>&1; then
  cli_bin="$work/interop_cli"
  "${ccs[0]}" -std=c11 -O2 -DEXSC_NOISE_TEST_HOOKS     -Wall -Wextra -Werror     -I "$here" -I "$crypto_dir"     "$crypto_dir/exsc_crypto_openssl.c"     "$here/exsc_noise_kk.c"     "$here/interop_cli.c"     -lcrypto -o "$cli_bin"
  if "$PY_BIN" "$here/interop_test.py" "$cli_bin" >"$work/interop.out" 2>&1; then
    echo "  [ok]   live Python interop: $(cat "$work/interop.out")"
  else
    echo "  [FAIL] live Python interop"; cat "$work/interop.out" 2>/dev/null || true; fail=1
  fi
else
  echo "  [skip] live Python interop (noiseprotocol not installed in $PY_BIN; pass NOISE_PYTHON=/path/to/python)"
fi

[ "$fail" -eq 0 ] || { echo "noise_kk: FAIL"; exit 1; }
echo "noise_kk: ALL CHECKS PASSED"
