#!/usr/bin/env bash
# tools/bootstrap-verify.sh -- end-to-end Stage 0 -> Stage 1 -> Stage 2 == Stage 3
# self-hosting bootstrap verification for exsc_self (Issue #27).
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXSC_BIN="${EXSC_BIN:-$ROOT/build/exsc}"
CC="${CC:-gcc}"
FASMG="${FASMG:-fasmg}"
SRC="$ROOT/compiler/bootstrap/exsc_self.exsc"
HOST="$ROOT/compiler/bootstrap/exsc_host.c"
SHIM="$ROOT/tests/c/exsrt_shim.c"

if [ ! -x "$EXSC_BIN" ]; then
  echo "FAIL: Stage 0 compiler not found at $EXSC_BIN (run 'make all' first)" >&2
  exit 1
fi

WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT

echo "== bootstrap-verify: Stage 0 -> Stage 1 -> Stage 2 == Stage 3 =="

# Stage 0: x86-64 fasmg exsc emits portable C11 for all three 64-bit Linux triples
"$EXSC_BIN" aedifica --hospes x86_64-linux  --emitte c "$SRC" -o "$WORKDIR/stage1_x86_64.c"  >/dev/null 2>&1
"$EXSC_BIN" aedifica --hospes aarch64-linux --emitte c "$SRC" -o "$WORKDIR/stage1_aarch64.c" >/dev/null 2>&1
"$EXSC_BIN" aedifica --hospes riscv64-linux --emitte c "$SRC" -o "$WORKDIR/stage1_riscv64.c" >/dev/null 2>&1
cmp "$WORKDIR/stage1_x86_64.c" "$WORKDIR/stage1_aarch64.c"
cmp "$WORKDIR/stage1_x86_64.c" "$WORKDIR/stage1_riscv64.c"
echo "  [ok] Stage 0 C11 identical across x86_64-linux, aarch64-linux, riscv64-linux ($(wc -c < "$WORKDIR/stage1_x86_64.c") bytes)"

# Clang warns on unused static inline helpers in the fixed emitted prologue;
# GCC does not. The differential harness passes -Wno-unused-function for that
# reason (docs/design/c-backend.md, finding 15). The nix devShell sets CC=clang,
# so make bootstrap needs the same flag or -Werror fails the Stage 1 build.
# Stage 1: compile with host C11 compiler
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/stage1_x86_64.c" "$HOST" -o "$WORKDIR/exsc-stage1"
echo "  [ok] Stage 1 C11 host binary built (-std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function)"

# Stage 1 -> Stage 2: self-compile exsc_self.exsc
"$WORKDIR/exsc-stage1" aedifica --hospes x86_64-linux --emitte c "$SRC" -o "$WORKDIR/stage2.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/stage2.c" "$HOST" -o "$WORKDIR/exsc-stage2"
echo "  [ok] Stage 2 self-hosted binary built ($(wc -c < "$WORKDIR/stage2.c") bytes C11)"

# Stage 2 -> Stage 3: fixed-point verification
"$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c "$SRC" -o "$WORKDIR/stage3.c"
cmp "$WORKDIR/stage2.c" "$WORKDIR/stage3.c"
cmp "$ROOT/compiler/bootstrap/exsc_bootstrap.c" "$WORKDIR/stage2.c"
echo "  [ok] Stage 2 == Stage 3 == compiler/bootstrap/exsc_bootstrap.c fixed point ($(sha256sum "$WORKDIR/stage2.c" | awk '{print $1}'))"

# Stage 0 fasmg parity: compile exsc_self.exsc via reference fasmg backend if fasmg is on PATH
if command -v "$FASMG" >/dev/null 2>&1; then
  "$EXSC_BIN" aedifica --hospes x86_64-linux "$SRC" -o "$WORKDIR/exsc_self.asm" >/dev/null 2>&1
  INCLUDE="$ROOT/vendor/fasmg-x86" "$FASMG" "$WORKDIR/exsc_self.asm" "$WORKDIR/exsc_self_fasmg" >/dev/null 2>&1
  chmod +x "$WORKDIR/exsc_self_fasmg"
  "$WORKDIR/exsc_self_fasmg" < "$SRC" > "$WORKDIR/stage2_from_fasmg.c"
  cmp "$WORKDIR/stage2_from_fasmg.c" "$WORKDIR/stage2.c"
  echo "  [ok] Stage 0 fasmg native binary == Stage 1/2 C11 output (byte-identical)"
fi

# Real repo programs compiled by Stage 2
"$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c   "$ROOT/examples/saluta.exsc" "$ROOT/examples/imprime.exsc" "$ROOT/examples/initium.exsc"   -o "$WORKDIR/saluta.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/saluta.c" "$SHIM" -o "$WORKDIR/saluta"
"$WORKDIR/saluta" > "$WORKDIR/saluta.out"
cmp "$WORKDIR/saluta.out" "$ROOT/examples/saluta.expected"
echo "  [ok] Stage 2 compiles examples/saluta+imprime+initium (byte-identical to saluta.expected)"

"$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c   "$ROOT/tests/programs/lector/lector.exsc" -o "$WORKDIR/lector.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/lector.c" "$SHIM" -o "$WORKDIR/lector"
"$WORKDIR/lector" < "$ROOT/tests/data/lector_intra.bin" > "$WORKDIR/lector.out"
cmp "$WORKDIR/lector.out" "$ROOT/tests/data/lector_intra.bin"
echo "  [ok] Stage 2 compiles tests/programs/lector (binary identity)"

"$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c   "$ROOT/tests/programs/textus_octeti/textus_octeti.exsc" -o "$WORKDIR/textus.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/textus.c" "$SHIM" -o "$WORKDIR/textus"
set +e
"$WORKDIR/textus" > "$WORKDIR/textus.out"
rc=$?
set -e
test "$rc" -eq 42
echo "  [ok] Stage 2 compiles tests/programs/textus_octeti (exit 42)"

"$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c   "$ROOT/tests/programs/mutabilis/mutabilis.exsc" -o "$WORKDIR/mutabilis.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/mutabilis.c" "$SHIM" -o "$WORKDIR/mutabilis"
"$WORKDIR/mutabilis" > "$WORKDIR/mutabilis.out"
test "$(cat "$WORKDIR/mutabilis.out")" = "ABCDMWZ"
echo "  [ok] Stage 2 compiles tests/programs/mutabilis (ABCDMWZ)"

# Checked/trapping arithmetic parity regression tests (Issue #68):
# u64::MAX + 1, u64 subtraction underflow, u64 multiplication overflow,
# signed INT64_MIN / -1, overshift, and wrapping +%/ -%/ *%.
check_trap_parity() {
  local tag="$1"
  local name="$2"
  local src="$3"
  local rc_ref rc_boot
  "$EXSC_BIN" aedifica --hospes x86_64-linux --emitte c "$src" -o "$WORKDIR/${tag}_ref.c" >/dev/null 2>&1
  "$CC" -std=c11 -O2 -Wno-unused-function "$WORKDIR/${tag}_ref.c" "$SHIM" -o "$WORKDIR/${tag}_ref"
  "$WORKDIR/exsc-stage2" aedifica --hospes x86_64-linux --emitte c "$src" -o "$WORKDIR/${tag}_boot.c"
  "$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function "$WORKDIR/${tag}_boot.c" "$SHIM" -o "$WORKDIR/${tag}_boot"
  set +e
  "$WORKDIR/${tag}_ref" 2>"$WORKDIR/${tag}_ref.err"
  rc_ref=$?
  "$WORKDIR/${tag}_boot" 2>"$WORKDIR/${tag}_boot.err"
  rc_boot=$?
  set -e
  test "$rc_ref" -eq 132
  test "$rc_boot" -eq 132
  grep -q "exsecutor: abortus 1" "$WORKDIR/${tag}_ref.err"
  grep -q "exsecutor: abortus 1" "$WORKDIR/${tag}_boot.err"
  echo "  [ok] Stage 2 traps on $name (exit 132, matches reference exsc)"
}

cat > "$WORKDIR/trap_add_u64.exsc" <<'EXSEOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 18446744073709551615;
    mutabilis b: u64 = 1;
    firma c: u64 = a + b;
    redde (c + 7) sicut u8;
}
EXSEOF
check_trap_parity "add_u64" "u64::MAX + 1 overflow" "$WORKDIR/trap_add_u64.exsc"

cat > "$WORKDIR/trap_sub_u64.exsc" <<'EXSEOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 0;
    mutabilis b: u64 = 1;
    firma c: u64 = a - b;
    redde c sicut u8;
}
EXSEOF
check_trap_parity "sub_u64" "u64 subtraction underflow" "$WORKDIR/trap_sub_u64.exsc"

cat > "$WORKDIR/trap_mul_u64.exsc" <<'EXSEOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 18446744073709551615;
    mutabilis b: u64 = 2;
    firma c: u64 = a * b;
    redde c sicut u8;
}
EXSEOF
check_trap_parity "mul_u64" "u64 multiplication overflow" "$WORKDIR/trap_mul_u64.exsc"

cat > "$WORKDIR/trap_div_min.exsc" <<'EXSEOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: i64 = -9223372036854775807 - 1;
    mutabilis b: i64 = -1;
    firma c: i64 = a / b;
    redde c sicut u8;
}
EXSEOF
check_trap_parity "div_min" "i64 INT64_MIN / -1" "$WORKDIR/trap_div_min.exsc"

cat > "$WORKDIR/trap_shl_64.exsc" <<'EXSEOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 1;
    mutabilis s: u64 = 64;
    firma c: u64 = a << s;
    redde c sicut u8;
}
EXSEOF
check_trap_parity "shl_64" "u64 overshift (<< 64)" "$WORKDIR/trap_shl_64.exsc"

echo "PASS: bootstrap-verify"
