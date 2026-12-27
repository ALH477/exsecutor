#!/usr/bin/env bash
# examples/mesh/proba_cross_arch.sh
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
#
# Live multi-process Noise_KK encrypted UDP mesh E2E proof (StreamDB + BlockCard
# persistence across full OS process restarts, wire replay rejection, durable
# revocation) + cross-architecture verification on riscv64-linux (qemu-riscv64)
# and aarch64-linux.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
EXSC="${EXSC:-$ROOT/build/exsc}"
CC="${CC:-gcc}"

if [ ! -x "$EXSC" ]; then
  echo "FAIL: $EXSC not found (run 'make all' first)" >&2
  exit 1
fi

WORK="$(mktemp -d)"
cleanup() {
  # Terminate any leftover child processes
  jobs -p | xargs -r kill 2>/dev/null 2>&1 || true
  rm -rf "$WORK"
}
trap cleanup EXIT

echo "== mesh cross-arch & live multi-process E2E proof =="

# 1. Emit C11 from pure Exsecutor sources for all 64-bit Linux targets and confirm byte parity
for triple in x86_64-linux aarch64-linux riscv64-linux; do
  "$EXSC" aedifica --hospes "$triple" --emitte c "$ROOT/examples/mesh/blockcard.exsc" -o "$WORK/blockcard_${triple}.c" >/dev/null 2>&1
  "$EXSC" aedifica --hospes "$triple" --emitte c "$ROOT/examples/streamdb/lector_streamdb.exsc" -o "$WORK/lector_streamdb_${triple}.c" >/dev/null 2>&1
  "$EXSC" aedifica --hospes "$triple" --emitte c "$ROOT/examples/mesh/mesh_control.exsc" -o "$WORK/mesh_control_${triple}.c" >/dev/null 2>&1
  "$EXSC" aedifica --hospes "$triple" --emitte c "$ROOT/examples/mesh/mesh_transport.exsc" -o "$WORK/mesh_transport_${triple}.c" >/dev/null 2>&1
done
for mod in blockcard lector_streamdb mesh_control mesh_transport; do
  cmp "$WORK/${mod}_x86_64-linux.c" "$WORK/${mod}_aarch64-linux.c"
  cmp "$WORK/${mod}_x86_64-linux.c" "$WORK/${mod}_riscv64-linux.c"
done
"$EXSC" aedifica --hospes x86_64-linux --emitte h "$ROOT/examples/streamdb/lector_streamdb.exsc" -o "$WORK/lector_streamdb.h" >/dev/null 2>&1
echo "  [ok] C11 emission byte-identical across x86_64-linux, aarch64-linux, riscv64-linux (4 modules)"

INCS=(
  -I"$ROOT/examples/cryptographia"
  -I"$ROOT/examples/noise_kk"
  -I"$ROOT/examples/mesh"
  -I"$WORK"
)
E2E_SRCS=(
  "$ROOT/examples/cryptographia/exsc_crypto_openssl.c"
  "$ROOT/examples/noise_kk/exsc_noise_kk.c"
  "$ROOT/examples/mesh/exsc_mesh_net.c"
  "$ROOT/examples/mesh/exsc_mesh_session.c"
  "$ROOT/examples/mesh/exsc_mesh_worker.c"
  "$ROOT/examples/mesh/exsc_mesh_keystore.c"
  "$ROOT/examples/mesh/exsc_mesh_store.c"
  "$ROOT/examples/mesh/exsc_blockcard.c"
  "$ROOT/examples/mesh/exsc_mesh_control.c"
  "$WORK/lector_streamdb_x86_64-linux.c"
  "$WORK/blockcard_x86_64-linux.c"
  "$ROOT/examples/mesh/mesh_node_e2e.c"
)

# Helper: run full multi-process live Noise_KK UDP mesh E2E scenario
# Args: <label> <node_a_cmd> <node_b_cmd> <node_c_cmd>
run_live_mesh_e2e() {
  local label="$1"
  local cmd_a="$2"
  local cmd_b="$3"
  local cmd_c="$4"

  local run_dir="$WORK/run_${label//[^a-zA-Z0-9_]/_}"
  mkdir -p "$run_dir"
  local dir_a="$run_dir/node_a"
  local dir_b="$run_dir/node_b"
  local dir_c="$run_dir/node_c"
  local kek_a="1111111111111111111111111111111111111111111111111111111111111111"
  local kek_b="2222222222222222222222222222222222222222222222222222222222222222"
  local kek_c="3333333333333333333333333333333333333333333333333333333333333333"

  # Use python3 as a tiny deterministic pipe orchestrator for the 3 independent OS processes
  python3 - "$label" "$cmd_a" "$cmd_b" "$cmd_c" "$dir_a" "$dir_b" "$dir_c" "$kek_a" "$kek_b" "$kek_c" <<'PYEOF'
import json, os, shlex, stat, subprocess, sys

label, cmd_a, cmd_b, cmd_c, dir_a, dir_b, dir_c, kek_a, kek_b, kek_c = sys.argv[1:]

def start_node(cmd_str, ndir, kek, backend, create, port):
    argv = shlex.split(cmd_str) + [ndir, kek, backend, str(create), str(port)]
    p = subprocess.Popen(argv, stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, bufsize=1)
    line = p.stdout.readline().strip()
    if not line.startswith("READY "):
        err = p.stderr.read()
        raise RuntimeError(f"[{label}] node failed to start: stdout={line!r} stderr={err!r}")
    info = dict(kv.split("=", 1) for kv in line.split()[1:])
    return p, info

def rpc(p, cmd):
    p.stdin.write(cmd + "\n")
    p.stdin.flush()
    resp = p.stdout.readline().strip()
    if not resp.startswith("OK "):
        raise RuntimeError(f"[{label}] cmd={cmd!r} failed: resp={resp!r}")
    return resp

def close_node(p):
    rpc(p, "QUIT")
    p.stdin.close()
    rc = p.wait(timeout=15)
    err = p.stderr.read()
    if rc != 0:
        raise RuntimeError(f"[{label}] node exited {rc}: stderr={err!r}")

# Phase 1: Launch 3 independent OS processes (Node A = StreamDB, Node B = BlockCard, Node C = StreamDB)
pa, ia = start_node(cmd_a, dir_a, kek_a, "streamdb", 1, 0)
pb, ib = start_node(cmd_b, dir_b, kek_b, "blockcard", 1, 0)
pc, ic = start_node(cmd_c, dir_c, kek_c, "streamdb", 1, 0)

try:
    assert ia["gen"] == "1" and ib["gen"] == "1", f"expected initial gen=1: {ia} {ib}"
    assert ia["backend"] == "streamdb" and ib["backend"] == "blockcard"

    # Verify strict 0700 dir and 0600 key/store file permissions
    for d, store_file in [(dir_a, "mesh.streamdb"), (dir_b, "mesh.card")]:
        assert (stat.S_IMODE(os.stat(d).st_mode) == 0o700), f"bad dir mode on {d}"
        assert (stat.S_IMODE(os.stat(os.path.join(d, "node.exsk")).st_mode) == 0o600), f"bad key mode in {d}"
        assert (stat.S_IMODE(os.stat(os.path.join(d, store_file)).st_mode) == 0o600), f"bad store mode in {d}"

    peermap = json.dumps({
        "version": 1,
        "epoch": 1,
        "peers": [
            {"pubkey": ia["pub"], "host": "127.0.0.1", "port": int(ia["port"]), "pinned": False},
            {"pubkey": ib["pub"], "host": "127.0.0.1", "port": int(ib["port"]), "pinned": False},
            {"pubkey": ic["pub"], "host": "127.0.0.1", "port": int(ic["port"]), "pinned": False},
        ],
        "revoked": []
    }, separators=(",", ":"))

    rpc(pa, f"PEERMAP {peermap}")
    rpc(pb, f"PEERMAP {peermap}")
    rpc(pc, f"PEERMAP {peermap}")

    # Phase 2: Live Noise_KK handshakes across independent OS processes
    r_ab = rpc(pa, f"INIT {ib['pub']}")
    sid_before = dict(kv.split("=", 1) for kv in r_ab.split()[2:])["sid"]
    assert int(sid_before) != 0
    rpc(pa, f"INIT {ic['pub']}")

    # Bidirectional encrypted application traffic A <-> B
    rpc(pa, f"SEND {ib['pub']} hello-from-streamdb-a")
    rx_b = rpc(pb, "RECV 2000")
    assert "data=hello-from-streamdb-a" in rx_b, f"unexpected rx_b: {rx_b}"

    rpc(pb, f"SEND {ia['pub']} reply-from-blockcard-b")
    rx_a = rpc(pa, "RECV 2000")
    assert "data=reply-from-blockcard-b" in rx_a, f"unexpected rx_a: {rx_a}"

    # Encrypted control frame (HEARTBEAT) A -> B
    rpc(pa, f"SEND_CTRL_HB {ib['pub']} 1 1")
    ctrl_b = rpc(pb, "RECV_CTRL 2000")
    assert "type=4 epoch=1 seq=1 gen=1" in ctrl_b, f"unexpected ctrl_b: {ctrl_b}"

    # Capture a real on-the-wire encrypted Noise_KK UDP frame A -> B, verify delivery once, then replay -> dropped!
    cap_resp = rpc(pa, f"CAPTURE_SEND {ib['pub']} replay-probe-frame")
    captured_hex = dict(kv.split("=", 1) for kv in cap_resp.split()[2:])["hex"]
    rx_cap = rpc(pb, "RECV 2000")
    assert "data=replay-probe-frame" in rx_cap, f"unexpected rx_cap: {rx_cap}"

    rpc(pa, f"REPLAY_RAW {ib['port']} {captured_hex}")
    rpc(pb, "EXPECT_NO_RX 150")

    # Phase 3: Durable peer revocation of Node C on both StreamDB (A) and BlockCard (B)
    rpc(pa, f"REVOKE {ic['pub']} 42")
    rpc(pb, f"REVOKE {ic['pub']} 42")

    # Graceful shutdown of A and B (OS processes exit completely)
    close_node(pa); pa = None
    close_node(pb); pb = None

    # Phase 4: Full OS process restart reloading encrypted keys + StreamDB / BlockCard from disk
    pa2, ia2 = start_node(cmd_a, dir_a, kek_a, "streamdb", 0, ia["port"])
    pb2, ib2 = start_node(cmd_b, dir_b, kek_b, "blockcard", 0, ib["port"])
    pa, pb = pa2, pb2

    assert ia2["pub"] == ia["pub"], "Node A static pubkey changed across restart"
    assert ib2["pub"] == ib["pub"], "Node B static pubkey changed across restart"
    assert ia2["gen"] == "2", f"Node A StreamDB restart_generation expected 2, got {ia2['gen']}"
    assert ib2["gen"] == "2", f"Node B BlockCard restart_generation expected 2, got {ib2['gen']}"

    assert "is_revoked=1" in rpc(pa, f"IS_REVOKED {ic['pub']}")
    assert "is_revoked=1" in rpc(pb, f"IS_REVOKED {ic['pub']}")

    # Replay pre-restart captured UDP frame to restarted Node B -> MUST be dropped!
    rpc(pa, f"REPLAY_RAW {ib2['port']} {captured_hex}")
    rpc(pb, "EXPECT_NO_RX 150")

    # Re-establish fresh Noise_KK session after restart -> wire_session_id must be fresh
    r_ab2 = rpc(pa, f"INIT {ib2['pub']}")
    sid_after = dict(kv.split("=", 1) for kv in r_ab2.split()[2:])["sid"]
    assert int(sid_after) != 0 and sid_after != sid_before, f"session id not fresh: {sid_before} -> {sid_after}"

    # Post-restart encrypted app + control messaging
    rpc(pa, f"SEND {ib2['pub']} post-restart-streamdb-to-blockcard")
    rx_b2 = rpc(pb, "RECV 2000")
    assert "data=post-restart-streamdb-to-blockcard" in rx_b2, f"unexpected rx_b2: {rx_b2}"

    rpc(pb, f"SEND_CTRL_HB {ia2['pub']} 2 1")
    ctrl_a2 = rpc(pa, "RECV_CTRL 2000")
    assert "type=4 epoch=2 seq=1 gen=2" in ctrl_a2, f"unexpected ctrl_a2: {ctrl_a2}"

    # Revoked Node C cannot re-establish with restarted Node A
    rpc(pc, f"SEND {ia2['pub']} should-be-dropped-from-revoked-c")
    rpc(pa, "EXPECT_NO_RX 150")
    assert "peer_state=4" in rpc(pa, f"PEER_STATE {ic['pub']}")

    print(f"  [ok] live multi-process Noise_KK E2E [{label}]: StreamDB(gen=1->2) <-> BlockCard(gen=1->2), replay dropped, revocation persisted")
finally:
    for p in (pa, pb, pc):
        if p is not None and p.poll() is None:
            try:
                close_node(p)
            except Exception:
                p.kill()
PYEOF
}

# 2. Build & run live multi-process E2E mesh under host CC (-O2, ASan+UBSan, TSan)
"$CC" -std=c11 -O2 -pthread -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter   "${INCS[@]}" "${E2E_SRCS[@]}" -lcrypto -o "$WORK/mesh_node_e2e"
run_live_mesh_e2e "x86_64-O2" "$WORK/mesh_node_e2e" "$WORK/mesh_node_e2e" "$WORK/mesh_node_e2e"

if "$CC" -std=c11 -O2 -pthread -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter      -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer      "${INCS[@]}" "${E2E_SRCS[@]}" -lcrypto -o "$WORK/mesh_node_e2e_asan" 2>/dev/null 2>&1; then
  ASAN_OPTIONS="detect_leaks=1:halt_on_error=1" UBSAN_OPTIONS="print_stacktrace=1:halt_on_error=1"     run_live_mesh_e2e "x86_64-asan-ubsan" "$WORK/mesh_node_e2e_asan" "$WORK/mesh_node_e2e_asan" "$WORK/mesh_node_e2e_asan"
else
  echo "  [skip] x86_64 ASan+UBSan (sanitizer runtime unavailable)"
fi

if "$CC" -std=c11 -O2 -pthread -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter      -fsanitize=thread -fno-sanitize-recover=all -fno-omit-frame-pointer      "${INCS[@]}" "${E2E_SRCS[@]}" -lcrypto -o "$WORK/mesh_node_e2e_tsan" 2>/dev/null 2>&1; then
  TSAN_OPTIONS="halt_on_error=1:second_deadlock_stack=1"     run_live_mesh_e2e "x86_64-tsan" "$WORK/mesh_node_e2e_tsan" "$WORK/mesh_node_e2e_tsan" "$WORK/mesh_node_e2e_tsan"
else
  echo "  [skip] x86_64 TSan (libtsan unavailable)"
fi

# 3. Native x86_64 pure-Exsecutor core check (BlockCard + StreamDB)
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter   -I"$ROOT/examples/mesh"   "$WORK/blockcard_x86_64-linux.c" "$WORK/lector_streamdb_x86_64-linux.c" "$ROOT/examples/mesh/proba_cross_core.c"   -o "$WORK/proba_cross_core_x86_64"
x86_core_out="$("$WORK/proba_cross_core_x86_64")"
echo "  [ok] x86_64 pure-Exsecutor core: $x86_core_out"

# 4. Cross-architecture riscv64-linux verification (auto-discover toolchain + qemu-riscv64)
RISCV64_CC="${RISCV64_CC:-$(command -v riscv64-unknown-linux-gnu-gcc 2>/dev/null 2>&1 || ls -d /workspace/nix/store/*riscv64-unknown-linux-gnu-gcc-wrapper*/bin/riscv64-unknown-linux-gnu-gcc 2>/dev/null 2>&1 | tail -n1 || true)}"
QEMU_RISCV64="${QEMU_RISCV64:-$(command -v qemu-riscv64 2>/dev/null 2>&1 || ls -d /workspace/nix/store/*qemu-user*/bin/qemu-riscv64 2>/dev/null 2>&1 | tail -n1 || true)}"

if [ -n "$RISCV64_CC" ] && [ -x "$RISCV64_CC" ] && [ -n "$QEMU_RISCV64" ] && [ -x "$QEMU_RISCV64" ]; then
  # 4a. Pure-Exsecutor BlockCard + StreamDB + mesh_control + mesh_transport on riscv64
  "$RISCV64_CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter     -I"$ROOT/examples/mesh"     "$WORK/blockcard_riscv64-linux.c" "$WORK/lector_streamdb_riscv64-linux.c" "$ROOT/examples/mesh/proba_cross_core.c"     -o "$WORK/proba_cross_core_riscv64"
  rv_core_out="$("$QEMU_RISCV64" "$WORK/proba_cross_core_riscv64")"
  test "$rv_core_out" = "$x86_core_out"
  echo "  [ok] riscv64 (qemu-riscv64) pure-Exsecutor core: $rv_core_out (matches x86_64)"

  "$RISCV64_CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter     -c "$WORK/mesh_control_riscv64-linux.c" -o "$WORK/mesh_control_rv64.o"
  "$RISCV64_CC" -std=c11 -O2 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter     -c "$WORK/mesh_transport_riscv64-linux.c" -o "$WORK/mesh_transport_rv64.o"
  echo "  [ok] riscv64 C11 object build clean (mesh_control.exsc + mesh_transport.exsc)"

  # 4b. Bootstrapped C11 exsc compiler running natively inside qemu-riscv64!
  "$RISCV64_CC" -std=c11 -O2 -Wall -Wextra -Werror     "$ROOT/compiler/bootstrap/exsc_bootstrap.c" "$ROOT/compiler/bootstrap/exsc_host.c"     -o "$WORK/exsc_rv64"
  "$QEMU_RISCV64" "$WORK/exsc_rv64" aedifica --hospes riscv64-linux --emitte c     "$ROOT/compiler/bootstrap/exsc_self.exsc" -o "$WORK/self_from_rv64.c"
  cmp "$ROOT/compiler/bootstrap/exsc_bootstrap.c" "$WORK/self_from_rv64.c"
  echo "  [ok] riscv64 (qemu-riscv64) bootstrapped exsc fixed-point == exsc_bootstrap.c (byte-identical)"

  "$QEMU_RISCV64" "$WORK/exsc_rv64" aedifica --hospes riscv64-linux --emitte c     "$ROOT/examples/saluta.exsc" "$ROOT/examples/imprime.exsc" "$ROOT/examples/initium.exsc"     -o "$WORK/saluta_from_rv64.c"
  "$RISCV64_CC" -std=c11 -O2 -Wall -Wextra -Werror     "$WORK/saluta_from_rv64.c" "$ROOT/tests/c/exsrt_shim.c" -o "$WORK/saluta_rv64"
  "$QEMU_RISCV64" "$WORK/saluta_rv64" > "$WORK/saluta_rv64.out"
  cmp "$WORK/saluta_rv64.out" "$ROOT/examples/saluta.expected"
  echo "  [ok] riscv64 (qemu-riscv64) bootstrapped exsc compiles & runs examples/saluta (byte-identical)"

  # 4c. Optional live x86_64 <-> riscv64 Noise_KK UDP mesh if cross-OpenSSL is provided
  if [ -n "${RISCV64_OPENSSL_PREFIX:-}" ] && [ -f "${RISCV64_OPENSSL_PREFIX}/lib/libcrypto.a" ]; then
    "$RISCV64_CC" -std=c11 -O2 -pthread -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter       -I"${RISCV64_OPENSSL_PREFIX}/include" "${INCS[@]}" "${E2E_SRCS[@]}"       "${RISCV64_OPENSSL_PREFIX}/lib/libcrypto.a" -o "$WORK/mesh_node_e2e_rv64"
    run_live_mesh_e2e "x86_64-vs-riscv64" "$WORK/mesh_node_e2e" "$QEMU_RISCV64 $WORK/mesh_node_e2e_rv64" "$WORK/mesh_node_e2e"
  fi
else
  echo "  [skip] riscv64 cross-arch execution (riscv64-unknown-linux-gnu-gcc or qemu-riscv64 not found)"
fi

# 5. Cross-architecture aarch64-linux verification
CLANG="${CLANG:-$(command -v clang 2>/dev/null 2>&1 || ls -d /workspace/nix/store/*clang-wrapper*/bin/clang 2>/dev/null 2>&1 | tail -n1 || true)}"
if [ -n "$CLANG" ] && [ -x "$CLANG" ]; then
  for mod in blockcard lector_streamdb mesh_control mesh_transport; do
    "$CLANG" --target=aarch64-linux-gnu -ffreestanding -std=c11 -O2 -Wall -Wextra -Werror       -Wno-unused-function -Wno-unused-parameter       -c "$WORK/${mod}_aarch64-linux.c" -o "$WORK/${mod}_aarch64.o"
  done
  "$CLANG" --target=aarch64-linux-gnu -ffreestanding -std=c11 -O2 -Wall -Wextra -Werror     -c "$ROOT/compiler/bootstrap/exsc_bootstrap.c" -o "$WORK/exsc_bootstrap_aarch64.o"
  echo "  [ok] aarch64-linux-gnu C11 codegen clean via clang (4 mesh/store modules + exsc_bootstrap.c)"
else
  echo "  [skip] aarch64-linux-gnu clang codegen check (clang not found)"
fi

echo "PASS: mesh cross-arch & live multi-process E2E proof"
