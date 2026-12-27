#!/usr/bin/env bash
# examples/mesh/proba_c.sh -- end-to-end, adversarial, ASan+UBSan, and
# ThreadSanitizer (TSan) verification for Exsecutor's Phase 2 Noise_KK mesh.
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
exsc="$root/build/exsc"
crypto_dir="$root/examples/cryptographia"
noise_dir="$root/examples/noise_kk"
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
  emit "$here/mesh_transport.exsc" "$work/mesh_transport.gen.$k" "$k"
  emit "$here/mesh_transport.exsc" "$work/again.gen.$k" "$k"
  if [ -s "$work/mesh_transport.gen.$k" ] && cmp -s "$work/mesh_transport.gen.$k" "$work/again.gen.$k"; then
    echo "  [ok]   --emitte $k emitted twice, byte-identical ($(wc -c <"$work/mesh_transport.gen.$k") bytes)"
  else
    echo "  [FAIL] --emitte $k: two emissions differ or wrote nothing"; fail=1
  fi
done

if [ -f "$here/mesh_transport.h" ]; then
  if cmp -s "$here/mesh_transport.h" "$work/mesh_transport.gen.h"; then
    echo "  [ok]   mesh_transport.h matches fresh --emitte h byte-for-byte"
  else
    echo "  [FAIL] mesh_transport.h drifted from --emitte h"; diff -u "$here/mesh_transport.h" "$work/mesh_transport.gen.h" | head -30; fail=1
  fi
fi

probe_san() {
  local cc=$1 flag=$2
  printf 'int main(void){return 0;}\n' >"$work/san_probe.c"
  "$cc" $flag -fno-sanitize-recover=all "$work/san_probe.c" -pthread -o "$work/san_probe" >/dev/null 2>&1     && "$work/san_probe" >/dev/null 2>&1
}

srcs=(
  "$work/mesh_transport.gen.c"
  "$crypto_dir/exsc_crypto_openssl.c"
  "$noise_dir/exsc_noise_kk.c"
  "$here/exsc_mesh_net.c"
  "$here/exsc_mesh_session.c"
  "$here/exsc_mesh_worker.c"
  "$here/proba.c"
)
incs=(-I "$work" -I "$here" -I "$noise_dir" -I "$crypto_dir")

for cc in "${ccs[@]}"; do
  command -v "$cc" >/dev/null 2>&1 || { echo "  [FAIL] $cc: not on PATH"; fail=1; continue; }

  # 1. ASan + UBSan at -O0 and -O2
  san_flags=()
  san_label="none"
  if probe_san "$cc" "-fsanitize=address,undefined"; then
    san_flags=(-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer)
    san_label="asan+ubsan"
  elif probe_san "$cc" "-fsanitize=undefined"; then
    san_flags=(-fsanitize=undefined -fno-sanitize-recover=all)
    san_label="ubsan"
  fi

  for opt in -O0 -O2; do
    out="$work/proba_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          "${san_flags[@]}" "${incs[@]}" "${srcs[@]}"          -lcrypto -o "$out"        && "$out" >"$work/run.out" 2>&1; then
      echo "  [ok]   $cc $opt [$san_label]: $(cat "$work/run.out")"
    else
      echo "  [FAIL] $cc $opt [$san_label]"; cat "$work/run.out" 2>/dev/null || true; fail=1
    fi
  done

  # 2. ThreadSanitizer (-fsanitize=thread) at -O2
  if probe_san "$cc" "-fsanitize=thread"; then
    tsan_out="$work/proba_tsan_$(basename "$cc")"
    if "$cc" -std=c11 -O2 -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          -fsanitize=thread -fno-sanitize-recover=all -fno-omit-frame-pointer          "${incs[@]}" "${srcs[@]}"          -lcrypto -o "$tsan_out"        && TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" "$tsan_out" >"$work/tsan.out" 2>&1; then
      echo "  [ok]   $cc -O2 [tsan]: $(cat "$work/tsan.out")"
    else
      echo "  [FAIL] $cc -O2 [tsan]"; cat "$work/tsan.out" 2>/dev/null || true; fail=1
    fi
  else
    echo "  [skip] $cc -O2 [tsan] (libtsan not usable)"
  fi
done

[ "$fail" -eq 0 ] || { echo "mesh: FAIL"; exit 1; }
echo "mesh: ALL CHECKS PASSED"
