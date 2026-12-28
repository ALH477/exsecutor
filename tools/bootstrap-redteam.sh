#!/usr/bin/env bash
# tools/bootstrap-redteam.sh -- vigorous red-team security & sanitizer audit
# of the self-hosted bootstrap compiler (compiler/bootstrap/exsc_self.exsc +
# exsc_host.c) under ASan + UBSan.
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
EXSC_BIN="${EXSC_BIN:-$ROOT/build/exsc}"
CC="${CC:-gcc}"
SRC="$ROOT/compiler/bootstrap/exsc_self.exsc"
HOST="$ROOT/compiler/bootstrap/exsc_host.c"
SHIM="$ROOT/tests/c/exsrt_shim.c"

WORKDIR="$(mktemp -d)"
trap 'rm -rf "$WORKDIR"' EXIT

echo "== bootstrap-redteam: ASan + UBSan + adversarial corpus =="

"$EXSC_BIN" aedifica --hospes x86_64-linux --emitte c "$SRC" -o "$WORKDIR/stage1.c" >/dev/null 2>&1

# Build Stage 1 with ASan + UBSan
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-unused-function   -fsanitize=address,undefined -fno-omit-frame-pointer   "$WORKDIR/stage1.c" "$HOST" -o "$WORKDIR/exsc-stage1-san"

# Self-compile Stage 2 under ASan + UBSan!
"$WORKDIR/exsc-stage1-san" aedifica --hospes x86_64-linux --emitte c "$SRC" -o "$WORKDIR/stage2.c"

# Build Stage 2 with ASan + UBSan
"$CC" -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-unused-function   -fsanitize=address,undefined -fno-omit-frame-pointer   "$WORKDIR/stage2.c" "$HOST" -o "$WORKDIR/exsc-stage2-san"

# Verify Stage 2 -> Stage 3 under ASan + UBSan
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$SRC" -o "$WORKDIR/stage3.c"
cmp "$WORKDIR/stage2.c" "$WORKDIR/stage3.c"
echo "  [PASS] T0: Stage 1 & Stage 2 self-hosting fixed point under ASan+UBSan"

PASS=0
FAIL=0

expect_reject() {
  local name="$1"
  local expected_rc="$2"
  local file="$3"
  local out="$WORKDIR/bad_${PASS}.c"
  rm -f "$out"
  set +e
  "$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$file" -o "$out" >/dev/null 2>&1
  local rc=$?
  set -e
  if [ "$rc" -eq "$expected_rc" ] && [ ! -e "$out" ]; then
    echo "  [PASS] $name (rejected rc=$rc, no partial output)"
    PASS=$((PASS + 1))
  else
    echo "  [FAIL] $name (got rc=$rc expected $expected_rc, out_exists=$(test -e "$out" && echo yes || echo no))" >&2
    FAIL=$((FAIL + 1))
  fi
}

# T1: UTF-8 BOM at offset 0
printf '\xef\xbb\xbfpublica functio initium(m: Christus) -> u8 { redde 0; }\n' > "$WORKDIR/t1_bom.exsc"
expect_reject "T1: UTF-8 BOM at offset 0" 11 "$WORKDIR/t1_bom.exsc"

# T2: Embedded NUL byte
printf 'publica functio initium(m: Christus) -> u8 {\x00 redde 0; }\n' > "$WORKDIR/t2_nul.exsc"
expect_reject "T2: Embedded NUL byte" 12 "$WORKDIR/t2_nul.exsc"

# T3: C0 control byte (ESC 0x1B) and DEL (0x7F)
printf 'publica functio initium(m: Christus) -> u8 {\x1b redde 0; }\n' > "$WORKDIR/t3_ctrl.exsc"
expect_reject "T3a: C0 control byte 0x1B" 12 "$WORKDIR/t3_ctrl.exsc"
printf 'publica functio initium(m: Christus) -> u8 {\x7f redde 0; }\n' > "$WORKDIR/t3_del.exsc"
expect_reject "T3b: DEL byte 0x7F" 12 "$WORKDIR/t3_del.exsc"

# T4: Invalid UTF-8 (overlong C0 AF, surrogate ED A0 80, lone continuation 80)
printf 'publica functio initium(m: Christus) -> u8 { // \xc0\xaf\n redde 0; }\n' > "$WORKDIR/t4_overlong.exsc"
expect_reject "T4a: Overlong UTF-8 C0 AF" 13 "$WORKDIR/t4_overlong.exsc"
printf 'publica functio initium(m: Christus) -> u8 { // \xed\xa0\x80\n redde 0; }\n' > "$WORKDIR/t4_surrogate.exsc"
expect_reject "T4b: UTF-8 surrogate ED A0 80" 13 "$WORKDIR/t4_surrogate.exsc"
printf 'publica functio initium(m: Christus) -> u8 { // \x80\n redde 0; }\n' > "$WORKDIR/t4_cont.exsc"
expect_reject "T4c: Lone UTF-8 continuation 0x80" 13 "$WORKDIR/t4_cont.exsc"

# T5: Unterminated string literal & invalid escapes
printf 'publica functio initium(m: Christus) -> u8 { firma t: textus = "unterminated\n' > "$WORKDIR/t5_str.exsc"
expect_reject "T5a: Unterminated string literal" 16 "$WORKDIR/t5_str.exsc"
printf '%s\n' 'publica functio initium(m: Christus) -> u8 { firma t: textus = "\q"; redde 0; }' > "$WORKDIR/t5_esc.exsc"
expect_reject "T5b: Invalid escape sequence" 17 "$WORKDIR/t5_esc.exsc"
printf '%s\n' 'publica functio initium(m: Christus) -> u8 { firma t: textus = "\xZZ"; redde 0; }' > "$WORKDIR/t5_hex.exsc"
expect_reject "T5c: Invalid hex escape" 17 "$WORKDIR/t5_hex.exsc"

# T6: Unterminated block comment
printf '/* never closed
publica functio initium(m: Christus) -> u8 { redde 0; }\n' > "$WORKDIR/t6_cmt.exsc"
expect_reject "T6: Unterminated block comment" 15 "$WORKDIR/t6_cmt.exsc"

# T7: Deeply nested expressions (200 parens) & blocks (200 nested si)
python3 -c 'print("publica functio initium(m: Christus) -> u8 { redde " + "(" * 200 + "0" + ")" * 200 + "; }")' > "$WORKDIR/t7_expr.exsc"
expect_reject "T7a: Deeply nested expression (200 levels)" 32 "$WORKDIR/t7_expr.exsc"
python3 -c 'print("publica functio initium(m: Christus) -> u8 { firma x: u8 = 1; " + "si x eq 1 { " * 100 + "redde 0;" + " }" * 100 + " }")' > "$WORKDIR/t7_blk.exsc"
expect_reject "T7b: Deeply nested blocks (100 levels)" 32 "$WORKDIR/t7_blk.exsc"

# T8: Oversized input (> 1048576 bytes)
python3 -c 'print("// " + "A" * 1100000)' > "$WORKDIR/t8_big.exsc"
set +e
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$WORKDIR/t8_big.exsc" -o "$WORKDIR/t8_out.c" >/dev/null 2>&1
rc=$?
set -e
if [ "$rc" -eq 2 ] && [ ! -e "$WORKDIR/t8_out.c" ]; then
  echo "  [PASS] T8a: Oversized input rejected in CLI mode (rc=2)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T8a: Oversized input CLI rc=$rc" >&2
  FAIL=$((FAIL + 1))
fi
set +e
"$WORKDIR/exsc-stage2-san" < "$WORKDIR/t8_big.exsc" > "$WORKDIR/t8_filter.c" 2>/dev/null
rc=$?
set -e
if [ "$rc" -eq 10 ] && [ ! -s "$WORKDIR/t8_filter.c" ]; then
  echo "  [PASS] T8b: Oversized input rejected in filter mode (rc=10, 0 bytes)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T8b: Oversized input filter rc=$rc" >&2
  FAIL=$((FAIL + 1))
fi

# T9: Token exhaustion (> 131072 tokens)
python3 -c 'print("publica functio initium(m: Christus) -> u8 { redde " + "1+" * 70000 + "0; }")' > "$WORKDIR/t9_tok.exsc"
expect_reject "T9: Token limit exhaustion (>131072 tokens)" 14 "$WORKDIR/t9_tok.exsc"

# T10: Capability bypass attacks (EXS-E0401 -> rc 41)
cat > "$WORKDIR/t10a_cap.exsc" <<'EOF'
functio sneaky(a: ambitus) -> u8 {
    firma s = Scriptor.ad_exitum(a);
    redde 0;
}
publica functio initium(m: Christus) -> u8 { redde 0; }
EOF
expect_reject "T10a: Direct Scriptor.ad_exitum without poscit" 41 "$WORKDIR/t10a_cap.exsc"

cat > "$WORKDIR/t10b_cap.exsc" <<'EOF'
functio sneaky() -> u8 {
    firma s = Scriptor.ad_exitum(m.ambitus());
    firma _w = s.scribe_octeto(65);
    redde 0;
}
publica functio initium(m: Christus) -> u8 { redde 0; }
EOF
expect_reject "T10b: Direct scribe_octeto without poscit" 41 "$WORKDIR/t10b_cap.exsc"

cat > "$WORKDIR/t10c_cap.exsc" <<'EOF'
functio helper(s: Scriptor) -> u8 poscit sicut s {
    firma _w = s.scribe_octeto(65);
    redde 0;
}
functio bypass() -> u8 {
    firma s = Scriptor.ad_exitum(m.ambitus());
    redde helper(s);
}
publica functio initium(m: Christus) -> u8 { redde 0; }
EOF
expect_reject "T10c: Transitive capability escape without poscit" 41 "$WORKDIR/t10c_cap.exsc"

# T11: C11 keyword / libc symbol collision injection test
cat > "$WORKDIR/t11_c_inject.exsc" <<'EOF'
structura int {
    return: u64
    default: u64
}
functio printf(register: u64, sizeof: u64) -> u64 {
    firma main: u64 = register + sizeof;
    redde main;
}
publica functio initium(m: Christus) -> u8 {
    firma exit = int { return: 20, default: 22 };
    redde (printf(exit.return, exit.default)) sicut u8;
}
EOF
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$WORKDIR/t11_c_inject.exsc" -o "$WORKDIR/t11.c"
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined "$WORKDIR/t11.c" "$SHIM" -o "$WORKDIR/t11_bin"
set +e
"$WORKDIR/t11_bin"
rc=$?
set -e
if [ "$rc" -eq 42 ]; then
  echo "  [PASS] T11: C11 keyword/libc symbol collision safely isolated (exit 42)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T11: C11 keyword collision rc=$rc" >&2
  FAIL=$((FAIL + 1))
fi

# T12: Runtime traps (division by zero & out-of-bounds textus.octeti()[i])
cat > "$WORKDIR/t12a_div0.exsc" <<'EOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis d: u64 = 0;
    firma x: u64 = 10 / d;
    redde x sicut u8;
}
EOF
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$WORKDIR/t12a_div0.exsc" -o "$WORKDIR/t12a.c"
"$CC" -std=c11 -O1 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=undefined "$WORKDIR/t12a.c" "$SHIM" -o "$WORKDIR/t12a_bin"
set +e
"$WORKDIR/t12a_bin" 2>"$WORKDIR/t12a.err"
rc=$?
set -e
if [ "$rc" -ne 0 ] && grep -q "exsecutor: abortus 1" "$WORKDIR/t12a.err"; then
  echo "  [PASS] T12a: Division by zero traps cleanly via exsrt_abortus(1) (no UB)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T12a: div0 rc=$rc err=$(cat "$WORKDIR/t12a.err")" >&2
  FAIL=$((FAIL + 1))
fi

cat > "$WORKDIR/t12b_oob.exsc" <<'EOF'
publica functio initium(m: Christus) -> u8 {
    firma t: textus = "hi";
    firma v: octeti = t.octeti();
    redde v[99];
}
EOF
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$WORKDIR/t12b_oob.exsc" -o "$WORKDIR/t12b.c"
"$CC" -std=c11 -O1 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=address,undefined "$WORKDIR/t12b.c" "$SHIM" -o "$WORKDIR/t12b_bin"
set +e
"$WORKDIR/t12b_bin" 2>"$WORKDIR/t12b.err"
rc=$?
set -e
if [ "$rc" -ne 0 ] && grep -q "exsecutor: abortus 1" "$WORKDIR/t12b.err"; then
  echo "  [PASS] T12b: Out-of-bounds textus.octeti() traps cleanly via exsrt_abortus(1)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T12b: oob rc=$rc err=$(cat "$WORKDIR/t12b.err")" >&2
  FAIL=$((FAIL + 1))
fi

# T12c/T12d: Overflow, underflow, INT64_MIN / -1, overshift under UBSan (no UB, clean abortus 1)
check_rt_trap() {
  local label="$1"
  local file="$2"
  local tag="$3"
  "$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$file" -o "$WORKDIR/${tag}.c"
  "$CC" -std=c11 -O1 -Wall -Wextra -Werror -Wno-unused-function -fsanitize=undefined -fno-sanitize-recover=all "$WORKDIR/${tag}.c" "$SHIM" -o "$WORKDIR/${tag}_bin"
  set +e
  "$WORKDIR/${tag}_bin" 2>"$WORKDIR/${tag}.err"
  local rc=$?
  set -e
  if [ "$rc" -eq 132 ] && grep -q "exsecutor: abortus 1" "$WORKDIR/${tag}.err"; then
    echo "  [PASS] $label (exit 132, exsrt_abortus(1), zero UBSan)"
    PASS=$((PASS + 1))
  else
    echo "  [FAIL] $label rc=$rc err=$(cat "$WORKDIR/${tag}.err")" >&2
    FAIL=$((FAIL + 1))
  fi
}

cat > "$WORKDIR/t12c_add_ovf.exsc" <<'EOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 18446744073709551615;
    mutabilis b: u64 = 1;
    firma c: u64 = a + b;
    redde (c + 7) sicut u8;
}
EOF
check_rt_trap "T12c: u64::MAX + 1 traps cleanly under UBSan" "$WORKDIR/t12c_add_ovf.exsc" "t12c"

cat > "$WORKDIR/t12d_div_min.exsc" <<'EOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: i64 = -9223372036854775807 - 1;
    mutabilis b: i64 = -1;
    firma c: i64 = a / b;
    redde c sicut u8;
}
EOF
check_rt_trap "T12d: i64 INT64_MIN / -1 traps cleanly under UBSan" "$WORKDIR/t12d_div_min.exsc" "t12d"

cat > "$WORKDIR/t12e_shl_ovf.exsc" <<'EOF'
publica functio initium(m: Christus) -> u8 {
    mutabilis a: u64 = 1;
    mutabilis s: u64 = 64;
    firma c: u64 = a << s;
    redde c sicut u8;
}
EOF
check_rt_trap "T12e: u64 overshift traps cleanly under UBSan" "$WORKDIR/t12e_shl_ovf.exsc" "t12e"

# T13: CLI hardening (bad hospes, duplicate source, missing -o)
set +e
"$WORKDIR/exsc-stage2-san" aedifica --hospes sparc64-linux --emitte c "$SRC" -o "$WORKDIR/bad_h.c" >/dev/null 2>&1
rc1=$?
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$SRC" "$SRC" -o "$WORKDIR/dup.c" >/dev/null 2>&1
rc2=$?
"$WORKDIR/exsc-stage2-san" aedifica --hospes x86_64-linux --emitte c "$SRC" >/dev/null 2>&1
rc3=$?
set -e
if [ "$rc1" -eq 4 ] && [ "$rc2" -eq 4 ] && [ "$rc3" -eq 4 ]; then
  echo "  [PASS] T13: CLI hardening (bad --hospes, duplicate source, missing -o -> rc 4)"
  PASS=$((PASS + 1))
else
  echo "  [FAIL] T13: CLI hardening rc1=$rc1 rc2=$rc2 rc3=$rc3" >&2
  FAIL=$((FAIL + 1))
fi

echo "== red-team summary: $PASS passed, $FAIL failed =="
test "$FAIL" -eq 0
