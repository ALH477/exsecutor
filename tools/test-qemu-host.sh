#!/usr/bin/env bash
# tools/test-qemu-host.sh -- CI-style smoke test proving that running exsc
# through tools/exsc-qemu.sh under qemu-x86_64 produces byte-identical fasmg
# and C11 output to native execution (Refs #27).
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
EXSC_BIN="${EXSC_BIN:-$REPO_ROOT/build/exsc}"
FIXTURE="$REPO_ROOT/tests/programs/arithmetica/arithmetica.exsc"

TMPDIR="$(mktemp -d)"
trap 'rm -rf "$TMPDIR"' EXIT

echo "== qemu-host smoke test =="
"$EXSC_BIN" aedifica --hospes x86_64-linux -o "$TMPDIR/native.asm" "$FIXTURE" >/dev/null 2>&1
EXSC_FORCE_QEMU=1 EXSC_BIN="$EXSC_BIN" "$SCRIPT_DIR/exsc-qemu.sh"   aedifica --hospes x86_64-linux -o "$TMPDIR/qemu.asm" "$FIXTURE" >/dev/null 2>&1
cmp "$TMPDIR/native.asm" "$TMPDIR/qemu.asm"
echo "  [ok]   fasmg output byte-identical under qemu-x86_64 ($(wc -c < "$TMPDIR/qemu.asm") bytes)"

"$EXSC_BIN" aedifica --hospes riscv64-linux --emitte c -o "$TMPDIR/native.c" "$FIXTURE" >/dev/null 2>&1
EXSC_FORCE_QEMU=1 EXSC_BIN="$EXSC_BIN" "$SCRIPT_DIR/exsc-qemu.sh"   aedifica --hospes riscv64-linux --emitte c -o "$TMPDIR/qemu.c" "$FIXTURE" >/dev/null 2>&1
cmp "$TMPDIR/native.c" "$TMPDIR/qemu.c"
echo "  [ok]   C11 (--hospes riscv64-linux) output byte-identical under qemu-x86_64 ($(wc -c < "$TMPDIR/qemu.c") bytes)"

echo "PASS: qemu-host smoke test"
