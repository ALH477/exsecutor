#!/usr/bin/env bash
# tools/exsc-qemu.sh -- Interim wrapper to run the freestanding x86-64 exsc
# binary on non-x86_64 Linux hosts (aarch64, riscv64) via qemu-user (Refs #27).
#
# Environment overrides:
#   EXSC_BIN         Path to the x86-64 exsc binary (default: <repo>/build/exsc)
#   EXSC_QEMU        Path to qemu-x86_64 binary (default: qemu-x86_64 or qemu-x86_64-static on PATH)
#   EXSC_FORCE_QEMU  Set to 1 to force qemu-user even on an x86_64 host (for CI smoke tests)
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
EXSC_BIN="${EXSC_BIN:-$REPO_ROOT/build/exsc}"

if [[ ! -x "$EXSC_BIN" ]]; then
  echo "exsc-qemu: x86-64 exsc binary not found or not executable at: $EXSC_BIN" >&2
  echo "exsc-qemu: build it on x86_64 (make all) or pass EXSC_BIN=/path/to/exsc" >&2
  exit 2
fi

ARCH="$(uname -m)"
if [[ "$ARCH" == "x86_64" && "${EXSC_FORCE_QEMU:-0}" != "1" ]]; then
  exec "$EXSC_BIN" "$@"
fi

QEMU="${EXSC_QEMU:-}"
if [[ -z "$QEMU" ]]; then
  if command -v qemu-x86_64 >/dev/null 2>&1; then
    QEMU="$(command -v qemu-x86_64)"
  elif command -v qemu-x86_64-static >/dev/null 2>&1; then
    QEMU="$(command -v qemu-x86_64-static)"
  else
    echo "exsc-qemu: host is $ARCH and neither qemu-x86_64 nor qemu-x86_64-static is on PATH" >&2
    exit 2
  fi
fi

exec "$QEMU" "$EXSC_BIN" "$@"
