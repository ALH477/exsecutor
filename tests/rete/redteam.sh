#!/usr/bin/env bash
# tests/rete/redteam.sh -- Adversarial & capability-soundness audit for `rete` (ADR 0023).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EXSC="${EXSC:-$ROOT/build/exsc}"
FASMG="${FASMG:-fasmg}"
export INCLUDE="${INCLUDE:-$ROOT/vendor/fasmg-x86}"

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

check_reject() {
  local name="$1" expected="$2" src="$3"
  printf '%s
' "$src" >"$TMP/$name.exsc"
  local out rc
  set +e
  out="$("$EXSC" aedifica --hospes x86_64-linux "$TMP/$name.exsc" -o "$TMP/$name.asm" 2>&1)"
  rc=$?
  set -e
  if [[ "$rc" -ne 1 ]]; then
    echo "FAIL [$name]: expected exit 1 ($expected), got rc=$rc"
    echo "$out"
    exit 1
  fi
  if ! grep -q "$expected" <<<"$out"; then
    echo "FAIL [$name]: expected diagnostic $expected, got:"
    echo "$out"
    exit 1
  fi
  echo "PASS [$name]: rejected with $expected"
}

check_reject "01_no_cap_ausculta" "EXS-E0421" '
functio sine_rete() -> u8 {
    discerne Auscultator.ausculta(rete, 2130706433, 0) {
        casus prosperum(l) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde sine_rete(); }'

check_reject "02_sicut_handle_cannot_mint_rete" "EXS-E0421" '
functio furta(l: Auscultator) -> u8 poscit sicut l {
    discerne Connexio.connecte(rete, 2130706433, 80) {
        casus prosperum(c) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "03_sub_rete_from_handle" "EXS-E0303" '
functio furta(l: Auscultator) -> u8 poscit sicut l {
    sub rete = l;
    redde 0;
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "04_sub_rete_from_int" "EXS-E0303" '
publica functio initium(m: Christus) -> u8 {
    firma x: u32 = 0;
    sub rete = x;
    redde 0;
}'

check_reject "05_cast_int_to_rete" "EXS-E0305" '
publica functio initium(m: Christus) -> u8 {
    firma r = 0 sicut rete;
    redde 0;
}'

check_reject "06_cast_handle_ref_to_rete_ref" "EXS-E0305" '
functio furta(l: Auscultator) -> u8 poscit sicut l {
    firma p = &l sicut &rete;
    redde 0;
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "07_hidden_field_auscultator_descriptor" "EXS-E0305" '
functio furta(l: Auscultator) -> i32 poscit sicut l {
    redde l.descriptor;
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "08_hidden_field_connexio_r" "EXS-E0305" '
functio furta(c: Connexio) -> u8 poscit sicut c {
    firma r = c.r;
    redde 0;
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "09_hidden_field_datagramma_descriptor" "EXS-E0305" '
functio furta(u: Datagramma) -> i32 poscit sicut u {
    redde u.descriptor;
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "10_type_confusion_auscultator_as_connexio" "EXS-E0305" '
functio furta(l: Auscultator) -> u8 poscit sicut l {
    firma b: acies<u8, 4> = [1, 2, 3, 4];
    discerne l.mitte(b, 4) {
        casus prosperum(n) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "11_oversized_mitte_bounds" "EXS-E0312" '
functio furta(c: Connexio) -> u8 poscit sicut c {
    firma b: acies<u8, 8> = [0; 8];
    discerne c.mitte(b, 9) {
        casus prosperum(n) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "12_oversized_recipe_bounds" "EXS-E0312" '
functio furta(c: Connexio) -> u8 poscit sicut c {
    mutabilis b: acies<u8, 8> = [0; 8];
    discerne c.recipe(b, 9) {
        casus prosperum(n) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "13_oversized_mitte_ad_bounds" "EXS-E0312" '
functio furta(u: Datagramma) -> u8 poscit sicut u {
    firma b: acies<u8, 4> = [0; 4];
    discerne u.mitte_ad(b, 5, 2130706433, 1234) {
        casus prosperum(n) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

check_reject "14_immutable_buf_to_recipe" "EXS-E0306" '
functio furta(c: Connexio) -> u8 poscit sicut c {
    firma b: acies<u8, 8> = [0; 8];
    discerne c.recipe(b, 4) {
        casus prosperum(n) { redde 0; }
        casus adversum(e) { redde 1; }
    }
}
publica functio initium(m: Christus) -> u8 { redde 0; }'

# Syscall audit checks
"$ROOT/tools/syscall-audit.sh" "$EXSC" >/dev/null
echo "PASS [audit_exsc]: build/exsc strictly on closed 9-syscall allowlist"

"$EXSC" aedifica --hospes x86_64-linux "$ROOT/tests/programs/string_escapes/string_escapes.exsc" -o "$TMP/nonnet.asm" 2>/dev/null
if grep -q "bfausr_exsrt_auscultator_ausculta" "$TMP/nonnet.asm"; then
  echo "FAIL [no_leak]: non-network program contains rete.asm!"
  exit 1
fi
"$FASMG" "$TMP/nonnet.asm" "$TMP/nonnet.bin" >/dev/null
"$ROOT/tools/syscall-audit.sh" --potestates Christus,ambitus "$TMP/nonnet.bin" >/dev/null
echo "PASS [no_leak]: non-network binary has zero rete.asm routines and zero socket syscalls"

"$EXSC" aedifica --hospes x86_64-linux "$ROOT/tests/programs/rete_loopback/rete_loopback.exsc" -o "$TMP/net.asm" 2>/dev/null
"$FASMG" "$TMP/net.asm" "$TMP/net.bin" >/dev/null
"$ROOT/tools/syscall-audit.sh" --potestates Christus,rete "$TMP/net.bin" >/dev/null
if "$ROOT/tools/syscall-audit.sh" --potestates Christus,ambitus "$TMP/net.bin" >/dev/null 2>&1; then
  echo "FAIL [audit_iff]: network binary passed audit without rete!"
  exit 1
fi
echo "PASS [audit_iff]: network binary passes with rete and fails without rete"

echo "ALL RED-TEAM CHECKS PASSED (17/17)"
