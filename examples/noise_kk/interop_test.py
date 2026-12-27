#!/usr/bin/env python3
# examples/noise_kk/interop_test.py
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
"""Live bidirectional interoperability test between Exsecutor's Noise_KK C11
implementation and Python's noiseprotocol (Noise_KK_25519_ChaChaPoly_BLAKE2s)."""

import os
import subprocess
import sys
from noise.connection import NoiseConnection, Keypair


def h(b: bytes) -> str:
    return b.hex() if b else "-"


def unhex(s: str) -> bytes:
    return b"" if s == "-" else bytes.fromhex(s)


class CPeer:
    def __init__(self, cli_path: str):
        self.proc = subprocess.Popen(
            [cli_path],
            stdin=subprocess.PIPE,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
        )

    def cmd(self, line: str) -> str:
        assert self.proc.stdin and self.proc.stdout
        self.proc.stdin.write(line + "\n")
        self.proc.stdin.flush()
        resp = self.proc.stdout.readline().strip()
        if not resp.startswith("OK"):
            raise RuntimeError(f"C peer failed on '{line}': {resp}")
        parts = resp.split(" ", 1)
        return parts[1] if len(parts) > 1 else ""

    def close(self):
        if self.proc.stdin:
            try:
                self.proc.stdin.write("QUIT\n")
                self.proc.stdin.flush()
            except BrokenPipeError:
                pass
        rc = self.proc.wait(timeout=5)
        if rc != 0:
            err = self.proc.stderr.read() if self.proc.stderr else ""
            raise RuntimeError(f"C peer exited with {rc}: {err}")


def make_py_keypair(priv: bytes | None = None):
    tmp = NoiseConnection.from_name(b"Noise_KK_25519_ChaChaPoly_BLAKE2s")
    if priv is None:
        priv = os.urandom(32)
    tmp.set_keypair_from_private_bytes(Keypair.STATIC, priv)
    return priv, tmp.noise_protocol.keypairs["s"].public_bytes


def run_c_initiator_vs_py_responder(cli_path: str, deterministic: bool, prologue: bytes):
    si_priv, si_pub = make_py_keypair(bytes(range(0, 32)) if deterministic else None)
    sr_priv, sr_pub = make_py_keypair(bytes(range(32, 64)) if deterministic else None)

    py_r = NoiseConnection.from_name(b"Noise_KK_25519_ChaChaPoly_BLAKE2s")
    py_r.set_as_responder()
    py_r.set_keypair_from_private_bytes(Keypair.STATIC, sr_priv)
    py_r.set_keypair_from_public_bytes(Keypair.REMOTE_STATIC, si_pub)
    if prologue:
        py_r.set_prologue(prologue)
    if deterministic:
        py_r.set_keypair_from_private_bytes(Keypair.EPHEMERAL, bytes(range(96, 128)))
    py_r.start_handshake()

    c_i = CPeer(cli_path)
    try:
        c_i.cmd(f"INIT I {h(si_priv)} {h(sr_pub)} {h(prologue)}")
        if deterministic:
            c_i.cmd(f"SET_E {h(bytes(range(64, 96)))}")

        m1 = unhex(c_i.cmd(f"WRITE_MSG {h(b'exsecutor-init-m1')}"))
        p1 = py_r.read_message(m1)
        assert p1 == b"exsecutor-init-m1", f"m1 payload mismatch: {p1!r}"

        m2 = py_r.write_message(b"python-resp-m2")
        p2 = unhex(c_i.cmd(f"READ_MSG {h(m2)}"))
        assert p2 == b"python-resp-m2", f"m2 payload mismatch: {p2!r}"

        c_hash = unhex(c_i.cmd("SPLIT"))
        py_hash = py_r.get_handshake_hash()
        assert c_hash == py_hash, f"handshake hash mismatch: {c_hash.hex()} vs {py_hash.hex()}"

        # Bidirectional transport before REKEY
        ct_i2r = unhex(c_i.cmd(f"ENC {h(b'c-to-py-0')}"))
        assert py_r.decrypt(ct_i2r) == b"c-to-py-0"
        ct_r2i = py_r.encrypt(b"py-to-c-0")
        assert unhex(c_i.cmd(f"DEC {h(ct_r2i)}")) == b"py-to-c-0"

        # Bidirectional REKEY + transport after REKEY
        c_i.cmd("REKEY_SEND")
        py_r.rekey_inbound_cipher()
        ct_i2r_2 = unhex(c_i.cmd(f"ENC {h(b'c-to-py-after-rekey')}"))
        assert py_r.decrypt(ct_i2r_2) == b"c-to-py-after-rekey"

        py_r.rekey_outbound_cipher()
        c_i.cmd("REKEY_RECV")
        ct_r2i_2 = py_r.encrypt(b"py-to-c-after-rekey")
        assert unhex(c_i.cmd(f"DEC {h(ct_r2i_2)}")) == b"py-to-c-after-rekey"
    finally:
        c_i.close()


def run_py_initiator_vs_c_responder(cli_path: str, deterministic: bool, prologue: bytes):
    si_priv, si_pub = make_py_keypair(bytes(range(10, 42)) if deterministic else None)
    sr_priv, sr_pub = make_py_keypair(bytes(range(50, 82)) if deterministic else None)

    py_i = NoiseConnection.from_name(b"Noise_KK_25519_ChaChaPoly_BLAKE2s")
    py_i.set_as_initiator()
    py_i.set_keypair_from_private_bytes(Keypair.STATIC, si_priv)
    py_i.set_keypair_from_public_bytes(Keypair.REMOTE_STATIC, sr_pub)
    if prologue:
        py_i.set_prologue(prologue)
    if deterministic:
        py_i.set_keypair_from_private_bytes(Keypair.EPHEMERAL, bytes(range(100, 132)))
    py_i.start_handshake()

    c_r = CPeer(cli_path)
    try:
        c_r.cmd(f"INIT R {h(sr_priv)} {h(si_pub)} {h(prologue)}")
        if deterministic:
            c_r.cmd(f"SET_E {h(bytes(range(140, 172)))}")

        m1 = py_i.write_message(b"python-init-m1")
        p1 = unhex(c_r.cmd(f"READ_MSG {h(m1)}"))
        assert p1 == b"python-init-m1"

        m2 = unhex(c_r.cmd(f"WRITE_MSG {h(b'exsecutor-resp-m2')}"))
        p2 = py_i.read_message(m2)
        assert p2 == b"exsecutor-resp-m2"

        c_hash = unhex(c_r.cmd("SPLIT"))
        py_hash = py_i.get_handshake_hash()
        assert c_hash == py_hash

        # Bidirectional transport + REKEY
        ct1 = py_i.encrypt(b"py-init-msg-1")
        assert unhex(c_r.cmd(f"DEC {h(ct1)}")) == b"py-init-msg-1"
        ct2 = unhex(c_r.cmd(f"ENC {h(b'c-resp-msg-1')}"))
        assert py_i.decrypt(ct2) == b"c-resp-msg-1"

        py_i.rekey_outbound_cipher()
        c_r.cmd("REKEY_RECV")
        ct3 = py_i.encrypt(b"py-init-post-rekey")
        assert unhex(c_r.cmd(f"DEC {h(ct3)}")) == b"py-init-post-rekey"

        c_r.cmd("REKEY_SEND")
        py_i.rekey_inbound_cipher()
        ct4 = unhex(c_r.cmd(f"ENC {h(b'c-resp-post-rekey')}"))
        assert py_i.decrypt(ct4) == b"c-resp-post-rekey"
    finally:
        c_r.close()


def main():
    if len(sys.argv) != 2:
        print(f"usage: {sys.argv[0]} <interop_cli_binary>", file=sys.stderr)
        sys.exit(2)
    cli = sys.argv[1]
    run_c_initiator_vs_py_responder(cli, deterministic=True, prologue=b"")
    run_c_initiator_vs_py_responder(cli, deterministic=False, prologue=b"exsecutor-mesh-v1")
    run_py_initiator_vs_c_responder(cli, deterministic=True, prologue=b"")
    run_py_initiator_vs_c_responder(cli, deterministic=False, prologue=b"exsecutor-mesh-v1")
    print("interop_test.py: PASS (4 live bidirectional Noise_KK sessions: C<->Python, deterministic+random, prologue, REKEY)")


if __name__ == "__main__":
    main()
