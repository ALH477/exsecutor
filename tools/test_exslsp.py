#!/usr/bin/env python3
# tools/test_exslsp.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Tests for tools/exslsp.py, the Exsecutor language server.

Run from the repository root:

    python3 -m unittest discover -s tools -p 'test_exslsp.py' -v

The diagnostic tests run the real compiler, found at $EXSC, build/exsc, or on
PATH; they are skipped, loudly, when there is none.
"""

import io
import json
import os
import pathlib
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent
sys.path.insert(0, str(HERE))

import exslsp  # noqa: E402

SERVER = str(HERE / "exslsp.py")


def find_exsc():
    return exslsp.find_exsc(None, [str(ROOT)])


EXSC = find_exsc()


def frame(msg):
    body = json.dumps(msg, ensure_ascii=False).encode("utf-8")
    return b"Content-Length: %d\r\n\r\n" % len(body) + body


def read_frames(data):
    stream = io.BytesIO(data)
    out = []
    while True:
        m = exslsp.read_message(stream)
        if m is None:
            return out
        out.append(m)


class Client:
    """Drives the server as a subprocess over stdio."""

    def __init__(self, args=(), env=None):
        e = dict(os.environ)
        if env:
            e.update(env)
        self.p = subprocess.Popen([sys.executable, SERVER, *args], stdin=subprocess.PIPE,
                                  stdout=subprocess.PIPE, stderr=subprocess.PIPE, env=e,
                                  cwd=str(ROOT))
        self.n = 0
        self.pending = []

    def send(self, msg):
        self.p.stdin.write(frame(msg))
        self.p.stdin.flush()

    def send_raw(self, data):
        self.p.stdin.write(data)
        self.p.stdin.flush()

    def recv(self):
        m = exslsp.read_message(self.p.stdout)
        if m is None:
            raise AssertionError("server closed stdout: %r" % self.p.stderr.read())
        return m

    def request(self, method, params=None):
        self.n += 1
        rid = self.n
        self.send({"jsonrpc": "2.0", "id": rid, "method": method, "params": params or {}})
        while True:
            m = self.recv()
            if m.get("id") == rid and ("result" in m or "error" in m):
                return m
            self.pending.append(m)

    def notify(self, method, params=None):
        self.send({"jsonrpc": "2.0", "method": method, "params": params or {}})

    def diagnostics_for(self, uri):
        for i, m in enumerate(self.pending):
            if m.get("method") == "textDocument/publishDiagnostics" and m["params"]["uri"] == uri:
                return self.pending.pop(i)["params"]
        while True:
            m = self.recv()
            if m.get("method") == "textDocument/publishDiagnostics" and m["params"]["uri"] == uri:
                return m["params"]
            self.pending.append(m)

    def initialize(self, caps=None, **kw):
        params = {"capabilities": caps or {}, "rootUri": ROOT.as_uri()}
        params.update(kw)
        r = self.request("initialize", params)
        self.notify("initialized")
        return r

    def open(self, uri, text):
        self.notify("textDocument/didOpen", {"textDocument": {
            "uri": uri, "languageId": "exsecutor", "version": 1, "text": text}})

    def close(self):
        try:
            self.request("shutdown")
            self.notify("exit")
            self.p.stdin.close()
            return self.p.wait(timeout=10)
        finally:
            if self.p.poll() is None:
                self.p.kill()
            self.p.stdout.close()
            self.p.stderr.close()


SAMPLE = """// sample
publica structura Punctum {
    x: u16
    y: u16
}

typus modus = casus ordinata, casus arborea(mensura);

potestas Hospes = { alloc, ambitus }

publica functio adde(a: u16, b: u16) -> u16 {
    firma summa: u16 = a + b;
    redde summa;
}

publica functio initium(m: Christus) -> u8 {
    firma p = adde(1, 2);
    redde 0;
}
"""


class FramingTests(unittest.TestCase):
    def test_roundtrip_utf8_counts_bytes(self):
        msg = {"jsonrpc": "2.0", "method": "x", "params": {"t": "\u00e9\U0001f600 Ave"}}
        data = exslsp.encode_message(msg)
        header, body = data.split(b"\r\n\r\n", 1)
        self.assertEqual(header, b"Content-Length: %d" % len(body))
        self.assertGreater(len(body), len(body.decode("utf-8")))
        self.assertEqual(exslsp.read_message(io.BytesIO(data)), msg)

    def test_multiple_messages_in_one_stream(self):
        msgs = [{"jsonrpc": "2.0", "id": i, "method": "m", "params": {"s": "\u00e9" * i}}
                for i in range(5)]
        data = b"".join(frame(m) for m in msgs)
        self.assertEqual(read_frames(data), msgs)

    def test_extra_headers_and_eof(self):
        body = b'{"jsonrpc":"2.0","method":"exit"}'
        data = b"Content-Type: application/vscode-jsonrpc; charset=utf-8\r\nContent-Length: %d\r\n\r\n" % len(body) + body
        self.assertEqual(read_frames(data), [{"jsonrpc": "2.0", "method": "exit"}])
        self.assertIsNone(exslsp.read_message(io.BytesIO(b"")))

    def test_server_handles_batched_multibyte_messages(self):
        c = Client(["--exsc", EXSC] if EXSC else [])
        try:
            text = "// \u00e9\U0001f600\npublica functio saluta() -> textus {\n    redde \"Ave\";\n}\n"
            batch = frame({"jsonrpc": "2.0", "id": 1, "method": "initialize",
                           "params": {"capabilities": {}, "rootUri": ROOT.as_uri()}})
            batch += frame({"jsonrpc": "2.0", "method": "initialized", "params": {}})
            batch += frame({"jsonrpc": "2.0", "method": "textDocument/didOpen", "params": {
                "textDocument": {"uri": "untitled:b", "languageId": "exsecutor",
                                 "version": 1, "text": text}}})
            batch += frame({"jsonrpc": "2.0", "id": 2, "method": "textDocument/documentSymbol",
                            "params": {"textDocument": {"uri": "untitled:b"}}})
            c.send_raw(batch)
            got = {}
            while len(got) < 2:
                m = c.recv()
                if "id" in m:
                    got[m["id"]] = m
            self.assertEqual(got[1]["result"]["serverInfo"]["name"], "exslsp")
            names = [s["name"] for s in got[2]["result"]]
            self.assertIn("saluta", names)
        finally:
            c.close()


class LifecycleTests(unittest.TestCase):
    def test_initialize_capabilities_and_shutdown_exit(self):
        c = Client()
        r = c.initialize()
        caps = r["result"]["capabilities"]
        self.assertTrue(caps["hoverProvider"])
        self.assertTrue(caps["definitionProvider"])
        self.assertTrue(caps["documentSymbolProvider"])
        self.assertIn("completionProvider", caps)
        self.assertEqual(caps["textDocumentSync"]["change"], 1)
        self.assertEqual(caps["positionEncoding"], "utf-16")
        s = c.request("shutdown")
        self.assertIsNone(s["result"])
        c.notify("exit")
        c.p.stdin.close()
        self.assertEqual(c.p.wait(timeout=10), 0)
        c.p.stdout.close()
        c.p.stderr.close()

    def test_utf8_encoding_negotiated(self):
        c = Client()
        try:
            r = c.initialize({"general": {"positionEncodings": ["utf-8", "utf-16"]}})
            self.assertEqual(r["result"]["capabilities"]["positionEncoding"], "utf-8")
        finally:
            c.close()

    def test_unknown_request_gets_method_not_found(self):
        c = Client()
        try:
            c.initialize()
            r = c.request("textDocument/rename", {})
            self.assertEqual(r["error"]["code"], -32601)
        finally:
            c.close()


@unittest.skipIf(EXSC is None, "no exsc binary (build it with `make`)")
class DiagnosticTests(unittest.TestCase):
    def test_clean_saluta_has_no_diagnostics(self):
        path = ROOT / "examples" / "saluta.exsc"
        c = Client(["--exsc", EXSC])
        try:
            c.initialize()
            uri = path.as_uri()
            c.open(uri, path.read_text(encoding="utf-8"))
            d = c.diagnostics_for(uri)
            self.assertEqual(d["diagnostics"], [])
        finally:
            c.close()

    def test_broken_snippet_reports_exs_error(self):
        text = "publica functio saluta() -> u8 {\n    redde x;\n}\n"
        c = Client(["--exsc", EXSC])
        try:
            c.initialize()
            uri = "untitled:broken.exsc"
            c.open(uri, text)
            diags = c.diagnostics_for(uri)["diagnostics"]
            codes = [d["code"] for d in diags]
            self.assertIn("EXS-E0301", codes)
            d = next(d for d in diags if d["code"] == "EXS-E0301")
            self.assertEqual(d["range"]["start"], {"line": 1, "character": 10})
            self.assertEqual(d["range"]["end"], {"line": 1, "character": 11})
            self.assertEqual(d["severity"], 1)
            self.assertEqual(d["source"], "exsc")
            self.assertIn("does not resolve", d["message"])
        finally:
            c.close()

    def test_utf16_columns_after_multibyte_text(self):
        text = "publica functio saluta() -> u8 {\n    firma s = \"\u00e9\U0001f600\"; redde x;\n}\n"
        c = Client(["--exsc", EXSC])
        try:
            c.initialize()
            uri = "untitled:utf.exsc"
            c.open(uri, text)
            diags = c.diagnostics_for(uri)["diagnostics"]
            d = next(d for d in diags if d["code"] == "EXS-E0301" and "resolve" in d["message"])
            line = text.split("\n")[1]
            col = len(line[:line.index("redde x") + 6].encode("utf-16-le")) // 2
            self.assertEqual(d["range"]["start"], {"line": 1, "character": col})
        finally:
            c.close()

    def test_change_and_close_update_diagnostics(self):
        bad = "publica functio saluta() -> u8 {\n    redde x;\n}\n"
        good = "publica functio saluta() -> u8 {\n    redde 0;\n}\n"
        c = Client(["--exsc", EXSC])
        try:
            c.initialize()
            uri = "untitled:chg.exsc"
            c.open(uri, bad)
            self.assertTrue(c.diagnostics_for(uri)["diagnostics"])
            c.notify("textDocument/didChange", {"textDocument": {"uri": uri, "version": 2},
                                               "contentChanges": [{"text": good}]})
            self.assertEqual(c.diagnostics_for(uri)["diagnostics"], [])
            c.notify("textDocument/didSave", {"textDocument": {"uri": uri}})
            self.assertEqual(c.diagnostics_for(uri)["diagnostics"], [])
            c.notify("textDocument/didClose", {"textDocument": {"uri": uri}})
            self.assertEqual(c.diagnostics_for(uri)["diagnostics"], [])
        finally:
            c.close()

    def test_exsc_from_environment(self):
        c = Client(env={"EXSC": EXSC})
        try:
            c.initialize()
            uri = "untitled:env.exsc"
            c.open(uri, "publica functio saluta() -> u8 {\n    redde x;\n}\n")
            codes = [d["code"] for d in c.diagnostics_for(uri)["diagnostics"]]
            self.assertIn("EXS-E0301", codes)
        finally:
            c.close()

    def test_legacy_mundus_is_reported_by_exsc(self):
        c = Client(["--exsc", EXSC])
        try:
            c.initialize()
            uri = "untitled:m.exsc"
            c.open(uri, "publica functio saluta(m: Mundus) -> u8 {\n    redde 0;\n}\n")
            msgs = " ".join(d["message"] for d in c.diagnostics_for(uri)["diagnostics"])
            self.assertIn("Mundus", msgs)
            self.assertIn("Christus", msgs)
        finally:
            c.close()


class NoCompilerTests(unittest.TestCase):
    def test_missing_exsc_flags_legacy_mundus(self):
        with tempfile.TemporaryDirectory() as td:
            c = Client(["--exsc", os.path.join(td, "no-such-exsc")],
                       env={"EXSC": os.path.join(td, "no-such-exsc"), "PATH": td})
            try:
                c.initialize(rootUri=pathlib.Path(td).as_uri())
                uri = "untitled:nomundus.exsc"
                c.open(uri, "// Mundus in a comment\npublica functio initium(m: Mundus) -> u8 {\n    redde 0;\n}\n")
                diags = c.diagnostics_for(uri)["diagnostics"]
                mundus = [d for d in diags if d.get("code") == "exslsp-mundus"]
                self.assertEqual(len(mundus), 1)
                self.assertEqual(mundus[0]["range"]["start"], {"line": 1, "character": 27})
                self.assertTrue(any("exsc not found" in d["message"] for d in diags))
            finally:
                c.close()


class FeatureTests(unittest.TestCase):
    URI = "untitled:sample.exsc"

    def setUp(self):
        self.c = Client(["--exsc", EXSC] if EXSC else [])
        self.c.initialize({"textDocument": {"documentSymbol": {
            "hierarchicalDocumentSymbolSupport": True}}})
        self.c.open(self.URI, SAMPLE)

    def tearDown(self):
        self.c.close()

    def pos_of(self, needle, occurrence=0):
        idx = -1
        for _ in range(occurrence + 1):
            idx = SAMPLE.index(needle, idx + 1)
        before = SAMPLE[:idx]
        return {"line": before.count("\n"),
                "character": len(before[before.rfind("\n") + 1:])}

    def test_document_symbols(self):
        r = self.c.request("textDocument/documentSymbol", {"textDocument": {"uri": self.URI}})
        syms = {s["name"]: s for s in r["result"]}
        self.assertEqual(set(syms), {"Punctum", "modus", "Hospes", "adde", "initium"})
        self.assertEqual(syms["Punctum"]["kind"], 23)
        self.assertEqual(syms["adde"]["kind"], 12)
        self.assertEqual(syms["modus"]["kind"], 5)
        p = syms["Punctum"]
        self.assertEqual(p["selectionRange"], {"start": {"line": 1, "character": 18},
                                              "end": {"line": 1, "character": 25}})
        self.assertEqual(p["range"]["start"]["line"], 1)
        self.assertEqual(p["range"]["end"], {"line": 4, "character": 1})
        self.assertEqual([f["name"] for f in p["children"]], ["x", "y"])
        self.assertEqual([f["name"] for f in syms["modus"]["children"]], ["ordinata", "arborea"])
        adde = syms["adde"]
        self.assertEqual(adde["range"]["start"]["line"], 10)
        self.assertEqual(adde["range"]["end"], {"line": 13, "character": 1})
        self.assertEqual([q["name"] for q in adde["children"]], ["a", "b"])
        self.assertEqual(adde["detail"], "publica functio adde(a: u16, b: u16) -> u16")

    def test_flat_document_symbols(self):
        c = Client(["--exsc", EXSC] if EXSC else [])
        try:
            c.initialize()
            c.open(self.URI, SAMPLE)
            r = c.request("textDocument/documentSymbol", {"textDocument": {"uri": self.URI}})
            names = [s["name"] for s in r["result"]]
            for n in ("Punctum", "modus", "Hospes", "adde", "initium", "x", "arborea"):
                self.assertIn(n, names)
            self.assertTrue(all("location" in s for s in r["result"]))
        finally:
            c.close()

    def hover(self, needle, occurrence=0):
        r = self.c.request("textDocument/hover", {"textDocument": {"uri": self.URI},
                                                  "position": self.pos_of(needle, occurrence)})
        return r["result"]

    def test_hover_keyword(self):
        h = self.hover("redde")
        self.assertIn("reserved keyword", h["contents"]["value"])
        self.assertIn("redde", h["contents"]["value"])

    def test_hover_capability_and_type(self):
        h = self.hover("Christus")
        self.assertIn("capability atom", h["contents"]["value"])
        h = self.hover("mensura")
        self.assertIn("primitive type", h["contents"]["value"])
        h = self.hover("u16")
        self.assertIn("unsigned 16-bit", h["contents"]["value"])

    def test_hover_document_symbol(self):
        h = self.hover("adde", 1)
        self.assertIn("publica functio adde(a: u16, b: u16) -> u16", h["contents"]["value"])

    def test_hover_unknown_is_null(self):
        self.assertIsNone(self.hover("summa"))

    def test_definition_of_function_and_type(self):
        r = self.c.request("textDocument/definition", {"textDocument": {"uri": self.URI},
                                                      "position": self.pos_of("adde", 1)})
        self.assertEqual(r["result"], [{"uri": self.URI, "range": {
            "start": {"line": 10, "character": 16}, "end": {"line": 10, "character": 20}}}])
        r = self.c.request("textDocument/definition", {"textDocument": {"uri": self.URI},
                                                      "position": self.pos_of("Punctum")})
        self.assertEqual(r["result"][0]["range"]["start"], {"line": 1, "character": 18})

    def test_definition_unknown_is_empty(self):
        r = self.c.request("textDocument/definition", {"textDocument": {"uri": self.URI},
                                                      "position": self.pos_of("summa")})
        self.assertEqual(r["result"], [])

    def test_completion(self):
        r = self.c.request("textDocument/completion", {"textDocument": {"uri": self.URI},
                                                      "position": {"line": 0, "character": 0}})
        labels = {i["label"] for i in r["result"]["items"]}
        for n in ("functio", "poscit", "mutabilis", "redde", "externus", "aliter",
                  "Christus", "ambitus", "archivum", "horologium", "fortuna", "rete",
                  "alloc", "Crudum", "i8", "u64", "f32", "f64", "textus", "octeti",
                  "mensura", "Punctum", "adde", "initium", "modus", "Scriptor"):
            self.assertIn(n, labels)


class ExternusSymbolTests(unittest.TestCase):
    def test_externus_members(self):
        src = (ROOT / "examples" / "cryptographia" / "cryptographia.exsc").read_text(encoding="utf-8")
        top, flat = exslsp.parse_declarations(src)
        ext = [d for d in top if d.kind == "externus"]
        self.assertEqual(len(ext), 1)
        names = [c.name for c in ext[0].children if c.kind == "functio"]
        self.assertEqual(names[0], "exsc_crypto_init")
        self.assertIn("exsc_crypto_zeroize", names)
        self.assertEqual(ext[0].children[0].signature,
                         "functio exsc_crypto_init(cap: &mutabilis tentor, fons: u64) -> u64")


class VocabularyTests(unittest.TestCase):
    def test_keywords_match_keywords_inc(self):
        import re
        text = (ROOT / "compiler/x86_64/lexer/keywords.inc").read_text(encoding="utf-8")
        kw = set(re.findall(r"^\tkw\s+(\w+),", text, re.M))
        self.assertEqual(len(kw), 31)
        self.assertEqual(kw, set(exslsp.KEYWORDS))

    def test_capability_atoms_match_kinds_inc(self):
        import re
        text = (ROOT / "compiler/x86_64/ast/kinds.inc").read_text(encoding="utf-8")
        pool = text.split("ast_cap_names:")[1].split("AST_CAP_NAMES_LEN")[0]
        caps = set(re.findall(r"db \d+,'(\w+)'", pool))
        self.assertEqual(caps, set(exslsp.CAPABILITIES))


if __name__ == "__main__":
    unittest.main()
