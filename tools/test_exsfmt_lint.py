#!/usr/bin/env python3
# tools/test_exsfmt_lint.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Unit tests for tools/exsfmt.py and tools/exslint.py.

Run: python3 -m unittest -v tools/test_exsfmt_lint.py   (or: make test-fmt)
"""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.realpath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)

import exsfmt  # noqa: E402
import exslint  # noqa: E402

FMT = os.path.join(HERE, "exsfmt.py")
LINT = os.path.join(HERE, "exslint.py")
EXSC = os.path.join(ROOT, "build", "exsc")


def run(tool, *args, stdin=None, cwd=ROOT):
    return subprocess.run([sys.executable, tool, *args], input=stdin,
                          capture_output=True, cwd=cwd)


def exsc_files(*dirs):
    out = []
    for d in dirs:
        for base, _, names in os.walk(os.path.join(ROOT, d)):
            for n in sorted(names):
                if n.endswith(".exsc"):
                    out.append(os.path.join(base, n))
    return sorted(out)


SALUTA = "publica functio saluta() -> textus {\n    redde \"Ave\";\n}\n"


class FormatterTests(unittest.TestCase):
    def fmt(self, s):
        return exsfmt.format_source(s)

    def test_already_formatted_is_unchanged(self):
        self.assertEqual(self.fmt(SALUTA), SALUTA)

    def test_indentation_follows_braces(self):
        src = "functio f() -> u8 {\nredde 0;\n}\n"
        self.assertEqual(self.fmt(src), "functio f() -> u8 {\n    redde 0;\n}\n")

    def test_nested_and_closing_braces(self):
        src = ("functio f() -> u8 {\n  si a {\n        dum b {\n  redde 1;\n}\n  }\n"
               "        redde 0;\n  }\n")
        want = ("functio f() -> u8 {\n    si a {\n        dum b {\n            redde 1;\n"
                "        }\n    }\n    redde 0;\n}\n")
        self.assertEqual(self.fmt(src), want)

    def test_else_on_closing_line(self):
        src = "functio f() -> u8 {\n  si a {\n  redde 1;\n  } aliter {\n  redde 0;\n  }\n}\n"
        want = "functio f() -> u8 {\n    si a {\n        redde 1;\n    } aliter {\n        redde 0;\n    }\n}\n"
        self.assertEqual(self.fmt(src), want)

    def test_continuation_keeps_relative_alignment(self):
        src = ("functio f(\n      a: u8,\n      b: u8) -> u8 {\n"
               "    firma t = [\n        1, 2,\n        3, 4];\n    redde t[0];\n}\n")
        self.assertEqual(self.fmt(src), src)

    def test_continuation_moves_with_its_statement(self):
        src = ("functio f() -> u8 {\n  firma t = [\n      1, 2,\n      3, 4];\n"
               "  redde t[0];\n}\n")
        want = ("functio f() -> u8 {\n    firma t = [\n        1, 2,\n        3, 4];\n"
                "    redde t[0];\n}\n")
        self.assertEqual(self.fmt(src), want)

    def test_leading_tabs_become_spaces(self):
        src = "functio f() -> u8 {\n\tredde 0;\n}\n"
        self.assertEqual(self.fmt(src), "functio f() -> u8 {\n    redde 0;\n}\n")

    def test_trailing_whitespace_removed(self):
        src = "functio f() -> u8 {   \n    redde 0;\t\n}  \n"
        self.assertEqual(self.fmt(src), "functio f() -> u8 {\n    redde 0;\n}\n")

    def test_final_newline_added(self):
        self.assertEqual(self.fmt("functio f() -> u8 {\n    redde 0;\n}"),
                         "functio f() -> u8 {\n    redde 0;\n}\n")

    def test_crlf_converted(self):
        src = "functio f() -> u8 {\r\n    redde 0;\r\n}\r\n"
        self.assertEqual(self.fmt(src), "functio f() -> u8 {\n    redde 0;\n}\n")

    def test_lone_cr_converted(self):
        self.assertEqual(self.fmt("a;\rb;\n"), "a;\nb;\n")

    def test_single_line_block_spacing(self):
        self.assertEqual(self.fmt("si n eq 0 {redde 1;}\n"), "si n eq 0 { redde 1; }\n")
        self.assertEqual(self.fmt("si n eq 0 { redde 1; }\n"), "si n eq 0 { redde 1; }\n")

    def test_empty_block_spacing(self):
        self.assertEqual(self.fmt("poscit {}\n"), "poscit { }\n")
        self.assertEqual(self.fmt("aliter { }\n"), "aliter { }\n")

    def test_space_before_brace_and_after_close(self):
        self.assertEqual(self.fmt("si a{\n}\n"), "si a {\n}\n")
        self.assertEqual(self.fmt("}aliter {\n"), "} aliter {\n")

    def test_comments_preserved_verbatim(self):
        src = ("//   spaced   comment   \n"
               "functio f() -> u8 { // trailing  { not a brace\n"
               "    redde 0;\n"
               "}\n")
        out = self.fmt(src)
        self.assertIn("//   spaced   comment\n", out)  # trailing ws on the comment goes
        self.assertIn("// trailing  { not a brace", out)

    def test_comment_only_line_keeps_alignment(self):
        src = ("functio f() -> u8 {\n    redde 0;   // note\n"
               "                   // continued\n}\n")
        self.assertEqual(self.fmt(src), src)

    def test_braces_in_comments_do_not_change_depth(self):
        src = "functio f() -> u8 {\n    // {\n    redde 0;\n}\n"
        self.assertEqual(self.fmt(src), src)

    def test_string_contents_preserved(self):
        src = 'firma s = "a  b\\tc\\n{  }   ";\n'
        self.assertEqual(self.fmt(src), src)

    def test_escaped_quote_in_string(self):
        src = 'firma s = "say \\"hi\\"  now";\n'
        self.assertEqual(self.fmt(src), src)

    def test_unicode_escape_with_braces(self):
        src = 'firma s = "\\u{7b}\\u{7D}";\n'
        self.assertEqual(self.fmt(src), src)

    def test_multiline_string_is_verbatim(self):
        src = ('publica functio saluta() -> textus {\n'
               '    redde "Ave, mundus.\n\nEx silentio  surgit forma.\n   indented";\n}\n')
        self.assertEqual(self.fmt(src), src)

    def test_trailing_space_inside_multiline_string_kept(self):
        src = 'firma s = "a   \nb";\n'
        self.assertEqual(self.fmt(src), src)

    def test_operators_preserved(self):
        src = ("functio f(a: &mutabilis u8) -> u8 {\n"
               "    firma x = 1 +% 2 -| 3 * 4 / 5 % 6;\n"
               "    firma y = x | 1 ^ 2 << 3 >> 1;\n"
               "    firma z = (*a) .. 3;\n"
               "    per i in 0..n { }\n"
               "    firma w = a -> b;\n"
               "    redde x;\n}\n")
        out = self.fmt(src)
        for op in ("+%", "-|", "%", "|", "^", "<<", ">>", "..", "->", "(*a)"):
            self.assertIn(op, out)
        self.assertEqual(exsfmt.token_signature(out), exsfmt.token_signature(src))

    def test_shift_not_split(self):
        toks = exsfmt.tokenize("a << b >> c < d > e")
        self.assertEqual([t.text for t in toks], ["a", "<<", "b", ">>", "c", "<", "d", ">", "e"])

    def test_float_and_range_tokens(self):
        toks = exsfmt.tokenize("1.5 0..n 1e-3 0x1e5")
        self.assertEqual([t.text for t in toks], ["1.5", "0", "..", "n", "1e-3", "0x1e5"])

    def test_empty_file(self):
        self.assertEqual(self.fmt(""), "")

    def test_idempotent_on_snippets(self):
        for s in (SALUTA, "si a{\nredde 1;}\n", "x\r\n", "\t\tredde 0;  ",
                  'firma s = "m\nl";\n'):
            once = self.fmt(s)
            self.assertEqual(self.fmt(once), once)

    def test_idempotent_and_token_preserving_on_repository(self):
        files = exsc_files("examples", "tests", "compiler", "datasets", "prototypes", "tools")
        self.assertGreater(len(files), 100)
        for f in files:
            with open(f, encoding="utf-8") as fh:
                src = fh.read()
            once = exsfmt.format_source(src)
            self.assertEqual(exsfmt.format_source(once), once, f)
            self.assertEqual(exsfmt.token_signature(once), exsfmt.token_signature(src), f)

    def test_examples_check_mode_reports_only_real_differences(self):
        files = exsc_files("examples")
        r = run(FMT, "--check", *files)
        self.assertIn(r.returncode, (0, 1), r.stderr.decode())
        for line in r.stdout.decode().splitlines():
            path = line[len("would reformat "):]
            with open(path, encoding="utf-8") as fh:
                src = fh.read()
            self.assertNotEqual(exsfmt.format_source(src), src, path)

    def test_cli_check_exit_codes(self):
        with tempfile.TemporaryDirectory() as d:
            good = os.path.join(d, "good.exsc")
            bad = os.path.join(d, "bad.exsc")
            with open(good, "w") as fh:
                fh.write(SALUTA)
            with open(bad, "w") as fh:
                fh.write("functio f() -> u8 {\nredde 0;\n}\n")
            self.assertEqual(run(FMT, "--check", good).returncode, 0)
            r = run(FMT, "--check", bad)
            self.assertEqual(r.returncode, 1)
            self.assertIn(b"would reformat", r.stdout)
            with open(bad) as fh:
                self.assertEqual(fh.read(), "functio f() -> u8 {\nredde 0;\n}\n")
            r = run(FMT, "--diff", bad)
            self.assertEqual(r.returncode, 1)
            self.assertIn(b"+    redde 0;", r.stdout)
            self.assertEqual(run(FMT, bad).returncode, 0)
            with open(bad) as fh:
                self.assertEqual(fh.read(), "functio f() -> u8 {\n    redde 0;\n}\n")
            self.assertEqual(run(FMT, "--check", bad).returncode, 0)
            self.assertEqual(run(FMT, "--check", os.path.join(d, "missing.exsc")).returncode, 2)

    def test_cli_stdin(self):
        r = run(FMT, "-", stdin=b"functio f() -> u8 {\nredde 0;\n}\n")
        self.assertEqual(r.returncode, 0)
        self.assertEqual(r.stdout, b"functio f() -> u8 {\n    redde 0;\n}\n")

    def test_cli_directory(self):
        with tempfile.TemporaryDirectory() as d:
            os.mkdir(os.path.join(d, "sub"))
            p = os.path.join(d, "sub", "x.exsc")
            with open(p, "w") as fh:
                fh.write("functio f() -> u8 {\nredde 0; }\n")
            self.assertEqual(run(FMT, "--check", d).returncode, 1)


@unittest.skipUnless(os.path.exists(EXSC), "build/exsc not built")
class CompilePreservationTests(unittest.TestCase):
    def compile(self, files):
        with tempfile.TemporaryDirectory() as d:
            out = os.path.join(d, "out.s")
            r = subprocess.run([EXSC, "aedifica", "--hospes", "x86_64-linux", *files, "-o", out],
                               capture_output=True, cwd=ROOT)
            data = None
            if os.path.exists(out):
                with open(out, "rb") as fh:
                    data = fh.read()
            return r.returncode, data

    def test_formatted_saluta_compiles_identically(self):
        srcs = [os.path.join(ROOT, "examples", n)
                for n in ("saluta.exsc", "imprime.exsc", "initium.exsc")]
        rc0, before = self.compile(srcs)
        self.assertEqual(rc0, 0)
        with tempfile.TemporaryDirectory() as d:
            fmtd = []
            for s in srcs:
                with open(s, encoding="utf-8") as fh:
                    text = fh.read()
                p = os.path.join(d, os.path.basename(s))
                with open(p, "w", encoding="utf-8") as fh:
                    fh.write(exsfmt.format_source(text))
                fmtd.append(p)
            rc1, after = self.compile(fmtd)
        self.assertEqual(rc1, 0)
        self.assertEqual(before, after)

    def test_messily_indented_saluta_formats_and_compiles_identically(self):
        srcs = [os.path.join(ROOT, "examples", n)
                for n in ("saluta.exsc", "imprime.exsc", "initium.exsc")]
        rc0, before = self.compile(srcs)
        self.assertEqual(rc0, 0)
        with tempfile.TemporaryDirectory() as d:
            fmtd = []
            for s in srcs:
                with open(s, encoding="utf-8") as fh:
                    text = fh.read()
                # Re-indent code lines only; lines inside the multi-line
                # greeting literal are its value and stay as written.
                messy = text.replace("\npublica ", "\n    publica ").replace("\n    ", "\n\t")
                p = os.path.join(d, os.path.basename(s))
                with open(p, "w", encoding="utf-8") as fh:
                    fh.write(exsfmt.format_source(messy))
                fmtd.append(p)
            rc1, after = self.compile(fmtd)
        self.assertEqual(rc1, 0)
        self.assertEqual(before, after)

    def test_formatted_examples_still_compile(self):
        checked = 0
        for f in exsc_files("examples"):
            rc0, before = self.compile([f])
            if rc0 != 0:
                continue  # part of a multi-file unit; covered by the unit sweep in review
            with open(f, encoding="utf-8") as fh:
                text = fh.read()
            with tempfile.TemporaryDirectory() as d:
                p = os.path.join(d, os.path.basename(f))
                with open(p, "w", encoding="utf-8") as fh:
                    fh.write(exsfmt.format_source(text))
                rc1, after = self.compile([p])
            self.assertEqual(rc1, 0, f)
            self.assertEqual(before, after, f)
            checked += 1
        self.assertGreater(checked, 0)


def codes(src, strict=False):
    return [f.code for f in exslint.lint_source(src, "t.exsc", strict)]


class LinterTests(unittest.TestCase):
    def test_clean_file(self):
        self.assertEqual(codes(SALUTA), [])

    def test_trailing_whitespace(self):
        self.assertEqual(codes("redde 0;  \n"), ["EXS-L001"])

    def test_trailing_whitespace_inside_multiline_string_is_value(self):
        self.assertEqual(codes('firma s = "a   \nb";\n'), [])

    def test_tab(self):
        self.assertEqual(codes("\tredde 0;\n"), ["EXS-L002"])

    def test_tab_inside_string_or_comment_ignored(self):
        self.assertEqual(codes('firma s = "a\tb";\n// c\td\n'), [])

    def test_carriage_return(self):
        self.assertIn("EXS-L003", codes("redde 0;\r\n"))

    def test_missing_final_newline(self):
        self.assertEqual(codes("redde 0;"), ["EXS-L004"])

    def test_empty_file_ok(self):
        self.assertEqual(codes(""), [])

    def test_mundus_identifier(self):
        f = exslint.lint_source("publica functio initium(m: Mundus) -> u8 {\n    redde 0;\n}\n")
        self.assertEqual([x.code for x in f], ["EXS-L005"])
        self.assertEqual((f[0].line, f[0].col), (1, 28))
        self.assertIn("Christus", f[0].msg)

    def test_mundus_in_comment_or_string_ignored(self):
        self.assertEqual(codes('// Mundus\nfirma s = "Mundus";\n'), [])

    def test_strict_rules_off_by_default(self):
        src = "functio k() -> u8 poscit Christus {\n    casus 1 { }\n    redde 0;\n}\n"
        self.assertEqual(codes(src), [])

    def test_poscit_christus_on_helper(self):
        src = "functio k() -> u8 poscit Christus {\n    redde 0;\n}\n"
        self.assertEqual(codes(src, strict=True), ["EXS-L006"])

    def test_poscit_christus_not_flagged_for_initium(self):
        src = "functio initium() -> u8 poscit Christus {\n    redde 0;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_christus_parameter_is_not_a_row(self):
        src = "functio k(m: Christus) -> u8 {\n    redde 0;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_empty_block(self):
        self.assertEqual(codes("aliter {}\n", strict=True), ["EXS-L007"])
        self.assertEqual(codes("aliter { }\n", strict=True), ["EXS-L007"])

    def test_empty_block_with_comment_ok(self):
        self.assertEqual(codes("aliter { // nothing to do\n}\n", strict=True), [])

    def test_unused_mutabilis(self):
        src = "functio f() -> u8 {\n    mutabilis x: u8 = 1;\n    redde x;\n}\n"
        self.assertEqual(codes(src, strict=True), ["EXS-L008"])

    def test_assigned_mutabilis_ok(self):
        src = "functio f() -> u8 {\n    mutabilis x = 1;\n    x = 2;\n    redde x;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_index_assigned_mutabilis_ok(self):
        src = "functio f() -> u8 {\n    mutabilis x = 1;\n    x[0] = 2;\n    redde x[0];\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_field_assigned_mutabilis_ok(self):
        src = "functio f() -> u8 {\n    mutabilis x = 1;\n    x.n = 2;\n    redde x.n;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_passed_mutabilis_ok(self):
        src = "functio f() -> u8 {\n    mutabilis x = 1;\n    g(&mutabilis x);\n    redde x;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_deref_assigned_mutabilis_ok(self):
        src = "functio f() -> u8 {\n    mutabilis x = 1;\n    (*x).n = 2;\n    redde 0;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_shadowed_name_not_flagged(self):
        src = ("functio f() -> u8 {\n    mutabilis x = 1;\n    redde x;\n}\n"
               "functio g() -> u8 {\n    mutabilis x = 1;\n    x = 2;\n    redde x;\n}\n")
        self.assertEqual(codes(src, strict=True), [])

    def test_module_level_mutabilis_not_flagged(self):
        self.assertEqual(codes("mutabilis c: u64 = 0;\n", strict=True), [])

    def test_reference_type_mutabilis_not_a_binding(self):
        src = "functio f(p: &mutabilis u8) -> u8 {\n    redde 0;\n}\n"
        self.assertEqual(codes(src, strict=True), [])

    def test_repository_default_lint_only_known_fixture(self):
        found = []
        for f in exsc_files("examples", "tests", "compiler", "datasets", "prototypes", "tools"):
            # Binary read: text mode would translate CRLF away.
            with open(f, "rb") as fh:
                src = fh.read().decode("utf-8")
            for x in exslint.lint_source(src, os.path.relpath(f, ROOT)):
                found.append((x.path, x.code))
        # The only default-rule findings in the tree are fixtures and files
        # that really lack a final newline, hold the CRLF entry 20 tests, or
        # use the legacy Mundus name on purpose.
        self.assertEqual(found, [
            ("examples/pictura/pictura.exsc", "EXS-L004"),
            ("examples/pictura/triangulum.exsc", "EXS-L004"),
            ("tests/conformance/entry20_crlf.exsc", "EXS-L003"),
            ("tests/programs/float_constants/float_constants.exsc", "EXS-L004"),
            ("tests/programs/float_division/float_division.exsc", "EXS-L004"),
            ("tests/programs/radix_mundus_reiectus/initium.exsc", "EXS-L005"),
        ])

    def test_cli_exit_codes(self):
        with tempfile.TemporaryDirectory() as d:
            good = os.path.join(d, "good.exsc")
            bad = os.path.join(d, "bad.exsc")
            with open(good, "w") as fh:
                fh.write(SALUTA)
            with open(bad, "w") as fh:
                fh.write("redde 0;  \n")
            self.assertEqual(run(LINT, good).returncode, 0)
            r = run(LINT, bad)
            self.assertEqual(r.returncode, 1)
            self.assertIn(b"EXS-L001", r.stdout)
            r = run(LINT, "--format", "json", bad)
            self.assertEqual(r.returncode, 1)
            self.assertIn(b'"code": "EXS-L001"', r.stdout)
            self.assertEqual(run(LINT, os.path.join(d, "missing.exsc")).returncode, 2)
            self.assertEqual(run(LINT).returncode, 2)


if __name__ == "__main__":
    unittest.main()
