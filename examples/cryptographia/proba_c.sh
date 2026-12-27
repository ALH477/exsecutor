#!/usr/bin/env bash
# examples/cryptographia/proba_c.sh -- end-to-end + red-team verification
# of Exsecutor's vetted standard cryptography integration (OpenSSL libcrypto).
#
#   1. Emits C and H twice with build/exsc and checks byte-identical determinism.
#   2. Checks that the generated header matches the committed cryptographia.h.
#   3. Compiles & runs with every C compiler given (default: gcc clang when present)
#      at -O0 and -O2, with -Wall -Wextra -Werror and ASan/UBSan when supported.
#
# Usage: examples/cryptographia/proba_c.sh [CC...]
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
exsc="$root/build/exsc"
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
  emit "$here/cryptographia.exsc" "$work/cryptographia.gen.$k" "$k"
  emit "$here/cryptographia.exsc" "$work/again.gen.$k" "$k"
  if [ -s "$work/cryptographia.gen.$k" ] && cmp -s "$work/cryptographia.gen.$k" "$work/again.gen.$k"; then
    echo "  [ok]   --emitte $k emitted twice, byte-identical ($(wc -c <"$work/cryptographia.gen.$k") bytes)"
  else
    echo "  [FAIL] --emitte $k: two emissions differ or wrote nothing"; fail=1
  fi
done

if [ -f "$here/cryptographia.h" ]; then
  if cmp -s "$here/cryptographia.h" "$work/cryptographia.gen.h"; then
    echo "  [ok]   cryptographia.h matches fresh --emitte h byte-for-byte"
  else
    echo "  [FAIL] cryptographia.h drifted from --emitte h"; diff -u "$here/cryptographia.h" "$work/cryptographia.gen.h" | head -30; fail=1
  fi
fi

# Probe whether a compiler supports -fsanitize=address,undefined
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
    san_flags=(-fsanitize=address,undefined -fno-sanitize-recover=all)
  elif [ "$san_mode" = "ubsan" ]; then
    san_flags=(-fsanitize=undefined -fno-sanitize-recover=all)
  fi
  for opt in -O0 -O2; do
    out="$work/proba_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -ffp-contract=off -fno-fast-math         -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter         "${san_flags[@]}"         -I "$work" -I "$here"         "$work/cryptographia.gen.c"         "$here/exsc_crypto_openssl.c"         "$here/proba.c"         -lcrypto -o "$out"       && "$out" >"$work/run.out" 2>&1; then
      echo "  [ok]   $cc $opt [$san_mode]: $(cat "$work/run.out")"
    else
      echo "  [FAIL] $cc $opt [$san_mode]"; cat "$work/run.out" 2>/dev/null || true; fail=1
    fi
  done
done

[ "$fail" -eq 0 ] || { echo "cryptographia: FAIL"; exit 1; }
echo "cryptographia: ALL CHECKS PASSED"
