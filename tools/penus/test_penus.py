#!/usr/bin/env python3
# tools/penus/test_penus.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Tests for tools/penus/penus.py (stdlib unittest only)."""

import io
import os
import shutil
import socket
import subprocess
import sys
import tarfile
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import penus  # noqa: E402

PENUS = os.path.join(HERE, "penus.py")


def run(*args):
    cp = subprocess.run([sys.executable, PENUS] + list(args), stdout=subprocess.PIPE,
                        stderr=subprocess.PIPE, text=True)
    return cp.returncode, cp.stdout, cp.stderr


def write(path, text, mode=None):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, "w", encoding="utf-8") as f:
        f.write(text)
    if mode is not None:
        os.chmod(path, mode)


MANIFEST_FULL = """// ego.exsc fixture
ego norma.textus {
    versio    "0.4.1"
    licentia  "LGPL-3.0-or-later"

    fontes {
        norma.nucleus  sha256-1a2b3c
        unicode.data   sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855
    }

    hospites [ x86_64-linux, aarch64-linux, riscv64-linux, wasm32-wasi, none-eabi ]
    acceleratores [ ]
    potestates { ambitus, archivum }
    numeri {
        rotundatio    ad_parem
        reassociatio  vetita
        contractio    explicita
        subnormales   conservata
    }

    publica typus       textus
    publica structura   lector
    publica interfacies legibilis
    publica interfacies legibilis in textus
    publica functio     lege(l: lector) -> lectus
    exitus [ lib, dev, doc ]
}
"""


class Base(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.mkdtemp(prefix="penus-test-")

    def tearDown(self):
        # restore permissions so rmtree works
        for root, dirs, files in os.walk(self.tmp):
            for d in dirs:
                try:
                    os.chmod(os.path.join(root, d), 0o755)
                except OSError:
                    pass
        shutil.rmtree(self.tmp, ignore_errors=True)

    def p(self, *parts):
        return os.path.join(self.tmp, *parts)

    def make_dep(self, name="dep", caps="{ }", body="functio f() -> u8 { redde 1; }\n"):
        d = self.p(name)
        write(os.path.join(d, "ego.exsc"), "ego %s {\n  versio \"0.1.0\"\n  potestates %s\n}\n" % (name, caps))
        write(os.path.join(d, "lib.exsc"), body)
        return d

    def make_app(self, caps="{ ambitus }", fontes="", src=None, sources=None):
        a = self.p("app")
        write(os.path.join(a, "ego.exsc"),
              'ego app {\n  versio "0.4.0"\n  licentia "GPL-3.0-or-later"\n'
              "  fontes {\n%s  }\n  hospites [ x86_64-linux ]\n  potestates %s\n}\n" % (fontes, caps))
        write(os.path.join(a, "main.exsc"),
              src if src is not None else "functio m() -> u8 poscit ambitus { redde 0; }\n")
        if sources is not None:
            write(os.path.join(a, "penus.fontes"), sources)
        return a


class TestHash(Base):
    def test_format(self):
        d = self.p("t")
        write(os.path.join(d, "a.txt"), "hello\n")
        h = penus.tree_hash(d)
        self.assertRegex(h, r"\Asha256-[0-9a-f]{64}\Z")

    def test_deterministic_independent_of_creation_order(self):
        a = self.p("a")
        b = self.p("b")
        for name in ("z.txt", "m/y.txt", "a.txt", "m/b.txt"):
            write(os.path.join(a, name), name)
        for name in ("m/b.txt", "a.txt", "m/y.txt", "z.txt"):
            write(os.path.join(b, name), name)
        self.assertEqual(penus.tree_hash(a), penus.tree_hash(b))
        rc, out, _ = run("hash", a)
        self.assertEqual(rc, 0)
        self.assertEqual(out.strip(), penus.tree_hash(b))

    def test_root_name_does_not_matter(self):
        write(self.p("one", "f"), "x")
        write(self.p("two", "f"), "x")
        self.assertEqual(penus.tree_hash(self.p("one")), penus.tree_hash(self.p("two")))

    def test_content_change_changes_hash(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "one")
        h1 = penus.tree_hash(d)
        write(os.path.join(d, "a"), "two")
        self.assertNotEqual(h1, penus.tree_hash(d))

    def test_mode_change_changes_hash(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "same", 0o644)
        h1 = penus.tree_hash(d)
        os.chmod(os.path.join(d, "a"), 0o755)
        self.assertNotEqual(h1, penus.tree_hash(d))

    def test_path_matters(self):
        write(self.p("a", "x", "f"), "same")
        write(self.p("b", "y", "f"), "same")
        self.assertNotEqual(penus.tree_hash(self.p("a")), penus.tree_hash(self.p("b")))

    def test_empty_dir_matters(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "x")
        h1 = penus.tree_hash(d)
        os.makedirs(os.path.join(d, "empty"))
        self.assertNotEqual(h1, penus.tree_hash(d))

    def test_length_is_delimited(self):
        # "ab" + "c" vs "a" + "bc" in differently named layouts cannot collide
        write(self.p("a", "f"), "abc")
        write(self.p("b", "f"), "ab")
        write(self.p("b", "g"), "c")
        self.assertNotEqual(penus.tree_hash(self.p("a")), penus.tree_hash(self.p("b")))

    def test_lockfile_and_git_excluded(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "x")
        h1 = penus.tree_hash(d)
        write(os.path.join(d, "ego.clausum"), "anything")
        write(os.path.join(d, ".git", "HEAD"), "ref")
        self.assertEqual(h1, penus.tree_hash(d))

    def test_symlink_rejected(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "x")
        os.symlink("a", os.path.join(d, "link"))
        with self.assertRaises(penus.PenusError):
            penus.tree_hash(d)
        rc, _, err = run("hash", d)
        self.assertEqual(rc, 1)
        self.assertIn("symlink", err)

    def test_symlink_escape_rejected(self):
        outside = self.p("outside")
        write(os.path.join(outside, "secret"), "s")
        d = self.p("t")
        write(os.path.join(d, "a"), "x")
        os.symlink("../outside", os.path.join(d, "escape"))
        rc, _, err = run("hash", d)
        self.assertEqual(rc, 1)
        self.assertIn("symlink", err)
        os.symlink(outside, self.p("rootlink"))
        rc, _, err = run("hash", self.p("rootlink"))
        self.assertEqual(rc, 1)

    def test_non_utf8_path_rejected(self):
        d = self.p("t")
        write(os.path.join(d, "a"), "x")
        bad = os.path.join(os.fsencode(d), b"bad\xff")
        try:
            fd = os.open(bad, os.O_WRONLY | os.O_CREAT, 0o644)
            os.close(fd)
        except OSError:
            self.skipTest("filesystem refuses non-UTF-8 names")
        rc, _, err = run("hash", d)
        self.assertEqual(rc, 1)
        self.assertIn("non-UTF-8", err)

    def test_fifo_rejected(self):
        d = self.p("t")
        os.makedirs(d)
        os.mkfifo(os.path.join(d, "pipe"))
        rc, _, err = run("hash", d)
        self.assertEqual(rc, 1)
        self.assertIn("not a regular file", err)

    def test_not_a_directory(self):
        write(self.p("f"), "x")
        rc, _, _ = run("hash", self.p("f"))
        self.assertEqual(rc, 1)


class TestManifest(Base):
    def test_full_manifest(self):
        m = penus.parse_manifest(MANIFEST_FULL)
        self.assertEqual(m.name, "norma.textus")
        self.assertEqual(m.versio, "0.4.1")
        self.assertEqual(m.licentia, "LGPL-3.0-or-later")
        self.assertEqual(m.fontes["norma.nucleus"], "sha256-1a2b3c")
        self.assertEqual(m.potestates, ["ambitus", "archivum"])
        self.assertEqual(m.hospites, ["x86_64-linux", "aarch64-linux", "riscv64-linux", "wasm32-wasi", "none-eabi"])

    def test_minimal(self):
        m = penus.parse_manifest("ego modulus { potestates { } }")
        self.assertEqual(m.potestates, [])

    def test_missing_potestates_is_none(self):
        m = penus.parse_manifest('ego m { versio "1" }')
        self.assertIsNone(m.potestates)

    def test_rejects_unknown_entry(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest('ego m { bogus "1" }')

    def test_rejects_unterminated(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest('ego m { versio "0.4"')

    def test_rejects_missing_ego(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest("modulus { }")

    def test_rejects_unknown_atom(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest("ego m { potestates { network } }")

    def test_rejects_duplicate_entry(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest("ego m { potestates { } potestates { rete } }")

    def test_rejects_trailing(self):
        with self.assertRaises(penus.PenusError):
            penus.parse_manifest("ego m { } ego n { }")

    def test_comment_and_string_braces(self):
        m = penus.parse_manifest('ego m { // }\n licentia "}" potestates { rete } }')
        self.assertEqual(m.potestates, ["rete"])


class TestScan(unittest.TestCase):
    def scan(self, s):
        return penus.scan_source(s, "t.exsc")

    def test_bare_row(self):
        self.assertEqual(self.scan("functio f() -> u8 poscit rete, archivum { }")[0], {"rete", "archivum"})

    def test_row_ends_without_comma(self):
        self.assertEqual(self.scan("functio f() -> u8 poscit rete { rete; }")[0], {"rete"})

    def test_braced_row(self):
        self.assertEqual(self.scan("typus F = functio() -> u8 poscit { rete, horologium };")[0],
                         {"rete", "horologium"})

    def test_empty_rows(self):
        self.assertEqual(self.scan("functio f() -> u8 poscit {} { }")[0], set())
        self.assertEqual(self.scan("typus F = functio() -> u8 poscit { };")[0], set())

    def test_sicut_row_variable(self):
        self.assertEqual(self.scan("functio f(s: Scriptor) -> u8 poscit sicut s { }")[0], set())
        self.assertEqual(self.scan("functio f(s: Scriptor) -> u8 poscit sicut rete, ambitus { }")[0], {"ambitus"})

    def test_comments_ignored(self):
        self.assertEqual(self.scan("// poscit rete\nfunctio f() {} // externus(\"C\")\n")[0], set())
        self.assertFalse(self.scan("// externus(\"C\")\n")[1])

    def test_strings_ignored(self):
        atoms, ext = self.scan('firma s: textus = "poscit rete externus";')
        self.assertEqual(atoms, set())
        self.assertFalse(ext)

    def test_multiline_string_ignored(self):
        atoms, ext = self.scan('firma s: textus = "line\nposcit rete\nexternus";\n')
        self.assertEqual(atoms, set())
        self.assertFalse(ext)

    def test_externus(self):
        self.assertTrue(self.scan('externus("C", abi: sysv_amd64) { functio strlen(s: *octetus) -> mensura }')[1])
        self.assertTrue(self.scan("externus { }")[1])

    def test_unknown_item_marked(self):
        self.assertEqual(self.scan("functio f() poscit netwerk { }")[0], {"?netwerk"})

    def test_identifier_containing_poscit(self):
        self.assertEqual(self.scan("firma poscitx: u8 = 1;")[0], set())


class TestLockVerify(Base):
    def test_lock_and_verify(self):
        dep = self.make_dep()
        h = penus.tree_hash(dep)
        app = self.make_app(fontes="    dep %s\n" % h, sources='dep local "../dep"\n')
        rc, out, err = run("lock", app)
        self.assertEqual(rc, 0, err)
        lock = open(os.path.join(app, "ego.clausum")).read()
        self.assertIn("penus-clausum 1", lock)
        self.assertIn("fons dep local \"../dep\" - " + h, lock)
        rc, out, err = run("verify", app)
        self.assertEqual(rc, 0, err)
        rc2, out2, _ = run("lock", app)
        self.assertEqual(open(os.path.join(app, "ego.clausum")).read(), lock)

    def test_lock_is_deterministic(self):
        dep = self.make_dep()
        app = self.make_app(sources='dep local "../dep"\n')
        run("lock", app)
        a = open(os.path.join(app, "ego.clausum")).read()
        os.remove(os.path.join(app, "ego.clausum"))
        run("lock", app)
        self.assertEqual(a, open(os.path.join(app, "ego.clausum")).read())

    def test_default_local_sibling(self):
        self.make_dep()
        app = self.make_app(fontes="    dep\n")
        # default location is <name> beside the package: app/dep
        shutil.move(self.p("dep"), self.p("app", "dep"))
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 0, err)

    def test_offline_verify_uses_no_network(self):
        dep = self.make_dep()
        app = self.make_app(sources='dep local "../dep"\n')
        self.assertEqual(run("lock", app)[0], 0)
        guard = self.p("guard")
        os.makedirs(guard)
        write(os.path.join(guard, "sitecustomize.py"),
              "import socket\n"
              "def _no(*a, **k):\n"
              "    raise RuntimeError('network access attempted')\n"
              "socket.socket = _no\n"
              "socket.create_connection = _no\n"
              "socket.getaddrinfo = _no\n")
        env = dict(os.environ, PYTHONPATH=guard)
        cp = subprocess.run([sys.executable, PENUS, "verify", "--offline", app],
                            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        self.assertEqual(cp.returncode, 0, cp.stderr)
        self.assertIn("offline", cp.stdout)
        # sanity: the guard really blocks sockets
        cp2 = subprocess.run([sys.executable, "-c", "import socket; socket.socket()"],
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        self.assertNotEqual(cp2.returncode, 0)

    def test_verify_without_lock_fails(self):
        app = self.make_app()
        rc, _, err = run("verify", app)
        self.assertEqual(rc, 1)
        self.assertIn("no ego.clausum", err)

    def test_hash_tampering_dependency(self):
        dep = self.make_dep()
        app = self.make_app(sources='dep local "../dep"\n')
        self.assertEqual(run("lock", app)[0], 0)
        write(os.path.join(dep, "lib.exsc"), "functio f() -> u8 { redde 2; }\n")
        rc, _, err = run("verify", "--offline", app)
        self.assertEqual(rc, 1)
        self.assertIn("hash mismatch", err)
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)

    def test_hash_tampering_lockfile(self):
        app = self.make_app()
        self.assertEqual(run("lock", app)[0], 0)
        lp = os.path.join(app, "ego.clausum")
        s = open(lp).read()
        import re
        s2 = re.sub(r"arbor sha256-[0-9a-f]", lambda m: m.group(0)[:-1] + ("0" if m.group(0)[-1] != "0" else "1"), s)
        self.assertNotEqual(s, s2)
        open(lp, "w").write(s2)
        rc, _, err = run("verify", app)
        self.assertEqual(rc, 1)
        self.assertIn("hash mismatch", err)

    def test_source_change_after_lock(self):
        app = self.make_app()
        self.assertEqual(run("lock", app)[0], 0)
        write(os.path.join(app, "main.exsc"), "functio m() -> u8 poscit ambitus { redde 1; }\n")
        rc, _, err = run("verify", app)
        self.assertEqual(rc, 1)
        self.assertIn("hash mismatch", err)

    def test_manifest_pin_mismatch(self):
        self.make_dep()
        app = self.make_app(fontes="    dep sha256-%s\n" % ("0" * 64), sources='dep local "../dep"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("hash mismatch", err)

    def test_short_pin_rejected(self):
        self.make_dep()
        app = self.make_app(fontes="    dep sha256-1a2b3c\n", sources='dep local "../dep"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("exact pin", err)

    def test_remote_location_refused(self):
        app = self.make_app(sources='dep git "https://example.invalid/dep.git" "%s"\n' % ("a" * 40))
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("network", err)

    def test_git_dependency(self):
        if shutil.which("git") is None:
            self.skipTest("git not installed")
        repo = self.make_dep("grepo")
        env = dict(os.environ, GIT_AUTHOR_NAME="t", GIT_AUTHOR_EMAIL="t@e", GIT_COMMITTER_NAME="t",
                   GIT_COMMITTER_EMAIL="t@e")
        subprocess.run(["git", "init", "-q", repo], check=True, env=env)
        subprocess.run(["git", "-C", repo, "add", "."], check=True, env=env)
        subprocess.run(["git", "-C", repo, "-c", "commit.gpgsign=false", "commit", "-q", "-m", "x"],
                       check=True, env=env)
        rev = subprocess.run(["git", "-C", repo, "rev-parse", "HEAD"], check=True,
                             stdout=subprocess.PIPE, text=True).stdout.strip()
        app = self.make_app(sources='grepo git "../grepo" "%s"\n' % rev)
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 0, err)
        lock = open(os.path.join(app, "ego.clausum")).read()
        self.assertIn("fons grepo git \"../grepo\" " + rev, lock)
        self.assertEqual(run("verify", "--offline", app)[0], 0)
        # unpinned git is refused
        write(os.path.join(app, "penus.fontes"), 'grepo git "../grepo"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("commit id", err)

    def _tar(self, path, members):
        with tarfile.open(path, "w") as tf:
            for name, data, kind in members:
                ti = tarfile.TarInfo(name)
                if kind == "sym":
                    ti.type = tarfile.SYMTYPE
                    ti.linkname = data
                    tf.addfile(ti)
                else:
                    b = data.encode()
                    ti.size = len(b)
                    ti.mode = 0o644
                    tf.addfile(ti, io.BytesIO(b))

    def test_tarball_dependency(self):
        t = self.p("dep.tar")
        self._tar(t, [("ego.exsc", 'ego dep { versio "0.1" potestates { } }\n', "f"),
                      ("lib.exsc", "functio f() -> u8 { redde 1; }\n", "f")])
        app = self.make_app(sources='dep tarball "../dep.tar" "%s"\n' % penus.file_hash(t))
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 0, err)
        self.assertIn("fons dep tarball", open(os.path.join(app, "ego.clausum")).read())
        self.assertEqual(run("verify", "--offline", app)[0], 0)
        # tamper the archive
        self._tar(t, [("ego.exsc", 'ego dep { versio "0.2" potestates { } }\n', "f")])
        rc, _, err = run("verify", app)
        self.assertEqual(rc, 1)
        self.assertIn("mismatch", err)

    def test_tarball_path_traversal_rejected(self):
        t = self.p("evil.tar")
        self._tar(t, [("../escape.txt", "x", "f")])
        app = self.make_app(sources='dep tarball "../evil.tar"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("traversal", err)
        self.assertFalse(os.path.exists(self.p("escape.txt")))

    def test_tarball_symlink_rejected(self):
        t = self.p("sym.tar")
        self._tar(t, [("link", "/etc/passwd", "sym")])
        app = self.make_app(sources='dep tarball "../sym.tar"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("symlink", err)

    def test_symlink_dependency_rejected(self):
        dep = self.make_dep()
        os.symlink(dep, self.p("deplink"))
        app = self.make_app(sources='dep local "../deplink"\n')
        rc, _, err = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertIn("symlink", err)


class TestAudit(Base):
    def test_ok(self):
        app = self.make_app()
        rc, out, err = run("audit", app)
        self.assertEqual(rc, 0, err)
        self.assertIn("postulata { ambitus }", out)

    def test_undeclared_rete(self):
        app = self.make_app(src="functio m() -> u8 poscit rete { redde 0; }\n")
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("rete", err)

    def test_undeclared_archivum(self):
        app = self.make_app(src="functio m() -> u8 poscit archivum, ambitus { redde 0; }\n")
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("archivum", err)

    def test_undeclared_externus_crudum_escalation(self):
        app = self.make_app(caps="{ ambitus, archivum, rete }",
                            src='externus("C", abi: sysv_amd64) { functio strlen(s: *octetus) -> mensura }\n')
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("Crudum", err)
        rc, _, _ = run("lock", app)
        self.assertEqual(rc, 1)
        self.assertFalse(os.path.exists(os.path.join(app, "ego.clausum")))

    def test_declared_crudum_allows_all(self):
        app = self.make_app(caps="{ Crudum }",
                            src='externus("C") { }\nfunctio m() -> u8 poscit rete { redde 0; }\n')
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 0, err)

    def test_externus_in_string_or_comment_not_escalation(self):
        app = self.make_app(src='// externus("C")\nfirma s: textus = "externus poscit rete";\n'
                                "functio m() -> u8 poscit ambitus { redde 0; }\n")
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 0, err)

    def test_missing_ceiling_fails_closed(self):
        app = self.p("app")
        write(os.path.join(app, "ego.exsc"), 'ego app { versio "1" }\n')
        write(os.path.join(app, "main.exsc"), "functio m() poscit rete { }\n")
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("no potestates", err)

    def test_unknown_row_item_fails_closed(self):
        app = self.make_app(src="functio m() poscit netwerk { }\n")
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("netwerk", err)

    def test_dependency_escalation(self):
        self.make_dep(caps="{ }", body="functio f() -> u8 poscit rete { redde 1; }\n")
        app = self.make_app(sources='dep local "../dep"\n')
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("dependency dep", err)

    def test_symlink_in_sources_rejected(self):
        app = self.make_app()
        write(self.p("elsewhere.exsc"), "functio x() poscit rete {}\n")
        os.symlink(self.p("elsewhere.exsc"), os.path.join(app, "linked.exsc"))
        rc, _, err = run("audit", app)
        self.assertEqual(rc, 1)
        self.assertIn("symlink", err)

    def test_lock_ceiling_tamper(self):
        app = self.make_app(src="functio m() -> u8 poscit ambitus { redde 0; }\n")
        self.assertEqual(run("lock", app)[0], 0)
        lp = os.path.join(app, "ego.clausum")
        s = open(lp).read().replace("postulata { ambitus }", "postulata { }")
        open(lp, "w").write(s)
        rc, _, err = run("verify", app)
        self.assertEqual(rc, 1)
        self.assertIn("postulata", err)


class TestNix(Base):
    def test_nix_fod(self):
        self.make_dep()
        app = self.make_app(sources='dep local "../dep"\n')
        self.assertEqual(run("lock", app)[0], 0)
        rc, out, err = run("nix-fod", os.path.join(app, "ego.clausum"))
        self.assertEqual(rc, 0, err)
        self.assertIn('sha256 = "%s";' % penus.tree_hash(self.p("dep")), out)
        rc, out2, _ = run("nix-fod", os.path.join(app, "ego.clausum"))
        self.assertEqual(out, out2)
        nix = shutil.which("nix-instantiate")
        if nix:
            f = self.p("fod.nix")
            write(f, out)
            cp = subprocess.run([nix, "--parse", f], stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.assertEqual(cp.returncode, 0, cp.stderr)

    def test_nix_fod_rejects_garbage(self):
        f = self.p("bad.clausum")
        write(f, "not a lockfile\n")
        rc, _, _ = run("nix-fod", f)
        self.assertEqual(rc, 1)


class TestCli(unittest.TestCase):
    def test_usage(self):
        rc, _, _ = run()
        self.assertEqual(rc, 2)
        rc, _, _ = run("bogus")
        self.assertEqual(rc, 2)

    def test_no_network_imports(self):
        src = open(PENUS, encoding="utf-8").read()
        for mod in ("socket", "urllib", "http", "ftplib"):
            self.assertNotIn("import " + mod, src)


if __name__ == "__main__":
    unittest.main()
