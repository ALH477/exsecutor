#!/usr/bin/env bash
# examples/mesh/proba_c.sh -- verify Exsecutor's multi-peer Noise_KK mesh
# transport (Phase 2) and StreamDB-backed control/keystore stack (Phase 3)
# under ASan+UBSan (-O0/-O2) and ThreadSanitizer (-O2).
#
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
set -euo pipefail

here="$(cd "$(dirname "$0")" && pwd)"
root="$(cd "$here/../.." && pwd)"
exsc="$root/build/exsc"
crypto_dir="$root/examples/cryptographia"
noise_dir="$root/examples/noise_kk"
streamdb_dir="$root/examples/streamdb"

[ -x "$exsc" ] || { echo "FAIL: $exsc missing -- run 'make' first"; exit 1; }

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT

fail=0

# ---- 1. Deterministic --emitte c and --emitte h for mesh_transport.exsc ----
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/mesh_transport.exsc" -o "$work/mesh_transport.c" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/mesh_transport.exsc" -o "$work/mesh_transport.2.c" >/dev/null 2>&1
if cmp -s "$work/mesh_transport.c" "$work/mesh_transport.2.c"; then
  echo "  [ok]   mesh_transport --emitte c emitted twice, byte-identical ($(wc -c < "$work/mesh_transport.c") bytes)"
else
  echo "  [FAIL] mesh_transport --emitte c not deterministic"; fail=1
fi

"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/mesh_transport.exsc" -o "$work/mesh_transport.h" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/mesh_transport.exsc" -o "$work/mesh_transport.2.h" >/dev/null 2>&1
if cmp -s "$work/mesh_transport.h" "$work/mesh_transport.2.h"; then
  echo "  [ok]   mesh_transport --emitte h emitted twice, byte-identical ($(wc -c < "$work/mesh_transport.h") bytes)"
else
  echo "  [FAIL] mesh_transport --emitte h not deterministic"; fail=1
fi

if cmp -s "$work/mesh_transport.h" "$here/mesh_transport.h"; then
  echo "  [ok]   mesh_transport.h matches fresh --emitte h byte-for-byte"
else
  echo "  [FAIL] mesh_transport.h drifted from --emitte h"; fail=1
fi

# ---- 2. Deterministic --emitte c and --emitte h for mesh_control.exsc ----
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/mesh_control.exsc" -o "$work/mesh_control.c" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/mesh_control.exsc" -o "$work/mesh_control.2.c" >/dev/null 2>&1
if cmp -s "$work/mesh_control.c" "$work/mesh_control.2.c"; then
  echo "  [ok]   mesh_control --emitte c emitted twice, byte-identical ($(wc -c < "$work/mesh_control.c") bytes)"
else
  echo "  [FAIL] mesh_control --emitte c not deterministic"; fail=1
fi

"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/mesh_control.exsc" -o "$work/mesh_control.h" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/mesh_control.exsc" -o "$work/mesh_control.2.h" >/dev/null 2>&1
if cmp -s "$work/mesh_control.h" "$work/mesh_control.2.h"; then
  echo "  [ok]   mesh_control --emitte h emitted twice, byte-identical ($(wc -c < "$work/mesh_control.h") bytes)"
else
  echo "  [FAIL] mesh_control --emitte h not deterministic"; fail=1
fi

if cmp -s "$work/mesh_control.h" "$here/mesh_control.h"; then
  echo "  [ok]   mesh_control.h matches fresh --emitte h byte-for-byte"
else
  echo "  [FAIL] mesh_control.h drifted from --emitte h"; fail=1
fi

# ---- 3. Emit pure Exsecutor StreamDB v3 reader (examples/streamdb/lector_streamdb.exsc) ----
"$exsc" aedifica --hospes x86_64-linux --emitte c "$streamdb_dir/lector_streamdb.exsc" -o "$work/lector_streamdb.c" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte h "$streamdb_dir/lector_streamdb.exsc" -o "$work/lector_streamdb.h" >/dev/null 2>&1
echo "  [ok]   examples/streamdb/lector_streamdb.exsc emitted to C11 ($(wc -c < "$work/lector_streamdb.c") bytes)"

# ---- 3b. Deterministic --emitte c and --emitte h for blockcard.exsc ----
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/blockcard.exsc" -o "$work/blockcard.c" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte c "$here/blockcard.exsc" -o "$work/blockcard.2.c" >/dev/null 2>&1
if cmp -s "$work/blockcard.c" "$work/blockcard.2.c"; then
  echo "  [ok]   blockcard --emitte c emitted twice, byte-identical ($(wc -c < "$work/blockcard.c") bytes)"
else
  echo "  [FAIL] blockcard --emitte c not deterministic"; fail=1
fi

"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/blockcard.exsc" -o "$work/blockcard.h" >/dev/null 2>&1
"$exsc" aedifica --hospes x86_64-linux --emitte h "$here/blockcard.exsc" -o "$work/blockcard.2.h" >/dev/null 2>&1
if cmp -s "$work/blockcard.h" "$work/blockcard.2.h"; then
  echo "  [ok]   blockcard --emitte h emitted twice, byte-identical ($(wc -c < "$work/blockcard.h") bytes)"
else
  echo "  [FAIL] blockcard --emitte h not deterministic"; fail=1
fi

if cmp -s "$work/blockcard.h" "$here/blockcard.h"; then
  echo "  [ok]   blockcard.h matches fresh --emitte h byte-for-byte"
else
  echo "  [FAIL] blockcard.h drifted from --emitte h"; fail=1
fi

# ---- 4. Compile & run under ASan+UBSan (-O0, -O2) and TSan (-O2) ----
probe_san() {
  local cc="$1" san="$2"
  echo 'int main(void){return 0;}' | "$cc" -x c -std=c11 -pthread $san - -o "$work/probe" >/dev/null 2>&1     && "$work/probe" >/dev/null 2>&1
}

ccs=(gcc)
if [ -n "${CC:-}" ]; then
  ccs=("$CC")
fi

srcs_p2=(
  "$work/mesh_transport.c"
  "$crypto_dir/exsc_crypto_openssl.c"
  "$noise_dir/exsc_noise_kk.c"
  "$here/exsc_mesh_net.c"
  "$here/exsc_mesh_session.c"
  "$here/exsc_mesh_worker.c"
  "$here/proba.c"
)

srcs_p3=(
  "$work/mesh_control.c"
  "$work/lector_streamdb.c"
  "$crypto_dir/exsc_crypto_openssl.c"
  "$noise_dir/exsc_noise_kk.c"
  "$here/exsc_mesh_net.c"
  "$here/exsc_mesh_session.c"
  "$here/exsc_mesh_worker.c"
  "$here/exsc_mesh_keystore.c"
  "$here/exsc_blockcard.c"
  "$work/blockcard.c"
  "$here/exsc_mesh_store.c"
  "$here/exsc_mesh_control.c"
  "$here/proba_control.c"
)

srcs_p4=(
  "$crypto_dir/exsc_crypto_openssl.c"
  "$noise_dir/exsc_noise_kk.c"
  "$here/exsc_mesh_net.c"
  "$here/exsc_mesh_session.c"
  "$here/exsc_mesh_worker.c"
  "$here/exsc_mesh_keystore.c"
  "$here/exsc_blockcard.c"
  "$work/blockcard.c"
  "$here/exsc_mesh_store.c"
  "$here/exsc_mesh_control.c"
  "$work/lector_streamdb.c"
  "$work/mesh_control.c"
  "$here/proba_blockcard.c"
)

incs=(-I "$work" -I "$here" -I "$noise_dir" -I "$crypto_dir")

for cc in "${ccs[@]}"; do
  command -v "$cc" >/dev/null 2>&1 || { echo "  [FAIL] $cc: not on PATH"; fail=1; continue; }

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
    out2="$work/proba_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          "${san_flags[@]}" "${incs[@]}" "${srcs_p2[@]}"          -lcrypto -o "$out2"        && "$out2" >"$work/run2.out" 2>&1; then
      echo "  [ok]   [transport] $cc $opt [$san_label]: $(cat "$work/run2.out")"
    else
      echo "  [FAIL] [transport] $cc $opt [$san_label]"; cat "$work/run2.out" 2>/dev/null || true; fail=1
    fi

    out3="$work/proba_ctrl_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          "${san_flags[@]}" "${incs[@]}" "${srcs_p3[@]}"          -lcrypto -o "$out3"        && "$out3" >"$work/run3.out" 2>&1; then
      echo "  [ok]   [control]   $cc $opt [$san_label]: $(cat "$work/run3.out")"
    else
      echo "  [FAIL] [control]   $cc $opt [$san_label]"; cat "$work/run3.out" 2>/dev/null || true; fail=1
    fi

    out4="$work/proba_bc_$(basename "$cc")_${opt#-}"
    if "$cc" -std=c11 "$opt" -pthread \
         -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter \
         "${san_flags[@]}" "${incs[@]}" "${srcs_p4[@]}" \
         -lcrypto -o "$out4" \
       && "$out4" >"$work/run4.out" 2>&1; then
      echo "  [ok]   [blockcard] $cc $opt [$san_label]: $(cat "$work/run4.out")"
    else
      echo "  [FAIL] [blockcard] $cc $opt [$san_label]"; cat "$work/run4.out" 2>/dev/null || true; fail=1
    fi
  done

  if probe_san "$cc" "-fsanitize=thread"; then
    tsan2="$work/proba_tsan_$(basename "$cc")"
    if "$cc" -std=c11 -O2 -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          -fsanitize=thread -fno-sanitize-recover=all -fno-omit-frame-pointer          "${incs[@]}" "${srcs_p2[@]}"          -lcrypto -o "$tsan2"        && TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" "$tsan2" >"$work/tsan2.out" 2>&1; then
      echo "  [ok]   [transport] $cc -O2 [tsan]: $(cat "$work/tsan2.out")"
    else
      echo "  [FAIL] [transport] $cc -O2 [tsan]"; cat "$work/tsan2.out" 2>/dev/null || true; fail=1
    fi

    tsan3="$work/proba_ctrl_tsan_$(basename "$cc")"
    if "$cc" -std=c11 -O2 -pthread          -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter          -fsanitize=thread -fno-sanitize-recover=all -fno-omit-frame-pointer          "${incs[@]}" "${srcs_p3[@]}"          -lcrypto -o "$tsan3"        && TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" "$tsan3" >"$work/tsan3.out" 2>&1; then
      echo "  [ok]   [control]   $cc -O2 [tsan]: $(cat "$work/tsan3.out")"
    else
      echo "  [FAIL] [control]   $cc -O2 [tsan]"; cat "$work/tsan3.out" 2>/dev/null || true; fail=1
    fi

    tsan4="$work/proba_bc_tsan_$(basename "$cc")"
    if "$cc" -std=c11 -O2 -pthread \
         -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter \
         -fsanitize=thread -fno-sanitize-recover=all -fno-omit-frame-pointer \
         "${incs[@]}" "${srcs_p4[@]}" \
         -lcrypto -o "$tsan4" \
       && TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1" "$tsan4" >"$work/tsan4.out" 2>&1; then
      echo "  [ok]   [blockcard] $cc -O2 [tsan]: $(cat "$work/tsan4.out")"
    else
      echo "  [FAIL] [blockcard] $cc -O2 [tsan]"; cat "$work/tsan4.out" 2>/dev/null || true; fail=1
    fi
  else
    echo "  [skip] $cc -O2 [tsan] (libtsan not usable)"
  fi
done

[ "$fail" -eq 0 ] || { echo "mesh: FAIL"; exit 1; }
echo "mesh: ALL CHECKS PASSED"
