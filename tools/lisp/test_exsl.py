#!/usr/bin/env python3
# tools/lisp/test_exsl.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Unit and end-to-end differential test suite for tools/lisp (Exsecutor Lisp)."""

from __future__ import annotations

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.realpath(__file__))
REPO_ROOT = os.path.realpath(os.path.join(HERE, "..", ".."))
if HERE not in sys.path:
    sys.path.insert(0, HERE)

from emitter import EmitError
from expander import ExpandError
from exsl import compile_exsl_file, compile_exsl_source
from reader import FloatLit, IntLit, ReadError, SList, SVec, StrLit, Sym, read_forms


class ReaderTests(unittest.TestCase):
    def test_atoms_and_literals(self) -> None:
        forms = read_forms("foo 42 18446744073709551615 0xff -7 3.1415926535897932 1e-300")
        self.assertEqual(len(forms), 7)
        self.assertIsInstance(forms[0], Sym)
        self.assertEqual(forms[0].name, "foo")
        self.assertIsInstance(forms[1], IntLit)
        self.assertEqual(forms[1].value, 42)
        self.assertEqual(forms[2].value, 18446744073709551615)
        self.assertEqual(forms[2].raw, "18446744073709551615")
        self.assertEqual(forms[3].value, 255)
        self.assertEqual(forms[3].raw, "0xff")
        self.assertEqual(forms[4].value, -7)
        self.assertIsInstance(forms[5], FloatLit)
        self.assertEqual(forms[5].raw, "3.1415926535897932")
        self.assertIsInstance(forms[6], FloatLit)
        self.assertEqual(forms[6].raw, "1e-300")

    def test_strings_and_escapes(self) -> None:
        forms = read_forms(r'"a\nb\tc\r\"d\"\\e\0\u{41}\u{1F600}"')
        self.assertEqual(len(forms), 1)
        s = forms[0]
        self.assertIsInstance(s, StrLit)
        self.assertEqual(s.raw, r'a\nb\tc\r\"d\"\\e\0\u{41}\u{1F600}')
        self.assertEqual(s.value, 'a\nb\tc\r"d"\\e\x00A\U0001F600')

    def test_quotes_vectors_comments_spans(self) -> None:
        src = "; header comment\n'(1 [2 3]) `(a ,b ,@c)\n"
        forms = read_forms(src, filename="t.exsl")
        self.assertEqual(len(forms), 2)
        self.assertEqual(forms[0].span.file, "t.exsl")
        self.assertEqual(forms[0].span.line, 2)
        self.assertEqual(forms[0].span.col, 1)
        self.assertIsInstance(forms[0], SList)
        self.assertEqual(forms[0].items[0].name, "quote")
        inner = forms[0].items[1]
        self.assertIsInstance(inner, SList)
        self.assertIsInstance(inner.items[1], SVec)

    def test_read_errors(self) -> None:
        for bad in [
            "(a b",
            "[1 2",
            ")",
            '"unterminated',
            r'"bad \q escape"',
            r'"bad \u{}"',
            r'"bad \u{110000}"',
            "0xZZ",
        ]:
            with self.subTest(bad=bad):
                with self.assertRaises(ReadError):
                    read_forms(bad)


class ExpanderTests(unittest.TestCase):
    def test_defmacro_rest_and_splicing(self) -> None:
        src = """
        (defmacro my-block (x &rest stmts)
          `(fn demo ((,x u64)) -> u64
             ,@stmts))
        (my-block n (let y (+ n 1)) (return y))
        """
        out = compile_exsl_source(src, use_stdlib=False)
        self.assertIn("functio demo(n: u64) -> u64 {", out)
        self.assertIn("firma y = (n + 1);", out)
        self.assertIn("redde y;", out)

    def test_gensym_hygiene(self) -> None:
        src = """
        (defmacro bind-twice (val)
          (let ((t (gensym "tmp")))
            `(splice (let ,t ,val) (let ,(gensym "tmp") ,t))))
        (fn f () -> u64
          (bind-twice 1)
          (bind-twice 2)
          (return 0))
        """
        out = compile_exsl_source(src, use_stdlib=False)
        self.assertIn("__exsl_tmp_1", out)
        self.assertIn("__exsl_tmp_2", out)
        self.assertIn("__exsl_tmp_3", out)
        self.assertIn("__exsl_tmp_4", out)

    def test_compile_time_helpers_map_filter_fold(self) -> None:
        src = """
        (define (sum-list xs)
          (fold (lambda (a b) (+ a b)) 0 xs))
        (defmacro sum-const (name &rest nums)
          `(const ,name u64 ,(sum-list nums)))
        (sum-const TOTAL 10 20 30 40)
        """
        out = compile_exsl_source(src, use_stdlib=False)
        self.assertEqual(out.strip(), "firma TOTAL: u64 = 100;")

    def test_include_and_cycle_detection(self) -> None:
        with tempfile.TemporaryDirectory() as td:
            lib = os.path.join(td, "lib.exsl")
            main_f = os.path.join(td, "main.exsl")
            with open(lib, "w", encoding="utf-8") as f:
                f.write("(defmacro answer () `42)\n")
            with open(main_f, "w", encoding="utf-8") as f:
                f.write('(include "lib.exsl")\n(fn get () -> u64 (return (answer)))\n')
            out = compile_exsl_file(main_f, use_stdlib=False)
            self.assertIn("redde 42;", out)

            cyc_a = os.path.join(td, "a.exsl")
            cyc_b = os.path.join(td, "b.exsl")
            with open(cyc_a, "w", encoding="utf-8") as f:
                f.write('(include "b.exsl")\n')
            with open(cyc_b, "w", encoding="utf-8") as f:
                f.write('(include "a.exsl")\n')
            with self.assertRaises(ExpandError):
                compile_exsl_file(cyc_a, use_stdlib=False)

    def test_infinite_macro_depth_limit(self) -> None:
        src = """
        (defmacro loop (x) `(loop ,x))
        (fn f () -> u64 (return (loop 1)))
        """
        with self.assertRaises(ExpandError) as ctx:
            compile_exsl_source(src, use_stdlib=False, max_depth=32)
        self.assertIn("depth exceeded", str(ctx.exception))

    def test_macro_error_builtin(self) -> None:
        src = """
        (defmacro fail-now () (error "intentional macro failure"))
        (fail-now)
        """
        with self.assertRaises(ExpandError) as ctx:
            compile_exsl_source(src, use_stdlib=False)
        self.assertIn("intentional macro failure", str(ctx.exception))


class EmitterTests(unittest.TestCase):
    def test_determinism_and_line_comments(self) -> None:
        src = "(pub fn main ((m World)) -> u8 (return 0))\n"
        a = compile_exsl_source(src, filename="det.exsl", line_comments=True)
        b = compile_exsl_source(src, filename="det.exsl", line_comments=True)
        self.assertEqual(a, b)
        self.assertIn("// exsl:det.exsl:1", a)
        self.assertIn("publica functio initium(m: Mundus) -> u8 {", a)

    def test_expand_only_mode(self) -> None:
        src = "(fn f ((x u64)) -> u64 (when (== x 0) (return 1)) (return x))\n"
        expanded = compile_exsl_source(src, expand_only=True)
        self.assertIn("(if (== x 0) (do (return 1)))", expanded)

    def test_surface_constructs(self) -> None:
        src = """
        (cap-set IO (env fs))
        (type Byte u8)
        (interface Show
          (fn-sig show ((s Show)) -> u8))
        (struct Box (val (endian u32 big)))
        (impl Show for Box (requires env)
          (fn show ((s Box)) -> u8 (return 0)))
        (fn loops ((n usize)) -> usize
          (let-mut (acc usize) 0)
          (for-each i (range 0 n) :reduce (acc +) :shape tree
            (set! acc (+ acc i)))
          (return acc))
        """
        out = compile_exsl_source(src, use_stdlib=False)
        self.assertIn("potestas IO = { ambitus, archivum }", out)
        self.assertIn("typus Byte = u8;", out)
        self.assertIn("interfacies Show {", out)
        self.assertIn("val: u32:maior", out)
        self.assertIn("interfacies Show in Box poscit ambitus {", out)
        self.assertIn("quisque i in 0..n contrahe acc: + forma arborea {", out)

    def test_emit_error_on_unknown_top_level(self) -> None:
        with self.assertRaises(EmitError):
            compile_exsl_source("(not-a-form 1 2)", use_stdlib=False)


class DifferentialBackendTests(unittest.TestCase):
    """End-to-end tests compiling .exsl -> .exsc -> BOTH fasmg and C11 backends."""

    @classmethod
    def setUpClass(cls) -> None:
        cls.exsc = os.path.join(REPO_ROOT, "build", "exsc")
        cls.shim = os.path.join(REPO_ROOT, "tests", "c", "exsrt_shim.c")
        cls.include_dir = os.path.join(REPO_ROOT, "vendor", "fasmg-x86")
        cls.fasmg = shutil.which("fasmg")
        if cls.fasmg is None:
            candidate = "/workspace/nix/store/80n8zjni6nc3lbnf86xp5pzih4fhpbzp-fasmg-l8vn/bin/fasmg"
            if os.path.isfile(candidate):
                cls.fasmg = candidate
        cls.gcc = shutil.which("gcc") or shutil.which("cc")
        cls.audit_script = os.path.join(REPO_ROOT, "tools", "syscall-audit.sh")

    def _compile_and_diff(
        self,
        exsl_source: str,
        *,
        expected_stdout: bytes,
        expected_exit: int = 0,
        audit_binary: bool = False,
    ) -> None:
        if not os.path.isfile(self.exsc):
            self.skipTest(f"exsc binary not built at {self.exsc}")
        if not self.fasmg:
            self.skipTest("fasmg not found on PATH")
        if not self.gcc:
            self.skipTest("gcc/cc not found on PATH")

        exsc_text = compile_exsl_source(exsl_source, filename="diff_test.exsl")

        with tempfile.TemporaryDirectory() as td:
            exsc_path = os.path.join(td, "prog.exsc")
            asm_path = os.path.join(td, "prog.asm")
            fasmg_bin = os.path.join(td, "prog_fasmg")
            c_path = os.path.join(td, "prog.c")
            c_bin = os.path.join(td, "prog_c")

            with open(exsc_path, "w", encoding="utf-8") as f:
                f.write(exsc_text)

            r1 = subprocess.run(
                [self.exsc, "aedifica", "--hospes", "x86_64-linux", exsc_path, "-o", asm_path],
                capture_output=True,
                text=True,
            )
            self.assertEqual(r1.returncode, 0, f"exsc fasmg failed:\n{r1.stderr}\n--- exsc ---\n{exsc_text}")

            env = dict(os.environ)
            env["INCLUDE"] = self.include_dir
            r_asm = subprocess.run([self.fasmg, asm_path, fasmg_bin], env=env, capture_output=True, text=True)
            self.assertEqual(r_asm.returncode, 0, f"fasmg failed:\n{r_asm.stderr}")
            os.chmod(fasmg_bin, 0o755)

            if audit_binary and os.path.isfile(self.audit_script):
                r_aud = subprocess.run(
                    [self.audit_script, "--potestates", "Mundus,ambitus", fasmg_bin],
                    capture_output=True,
                    text=True,
                )
                self.assertEqual(r_aud.returncode, 0, f"syscall-audit failed:\n{r_aud.stdout}\n{r_aud.stderr}")

            run_fasmg = subprocess.run([fasmg_bin], capture_output=True)

            r2 = subprocess.run(
                [self.exsc, "aedifica", "--hospes", "x86_64-linux", exsc_path, "--emitte", "c", "-o", c_path],
                capture_output=True,
                text=True,
            )
            self.assertEqual(r2.returncode, 0, f"exsc --emitte c failed:\n{r2.stderr}")

            r_cc = subprocess.run(
                [self.gcc, "-std=c11", "-O2", "-fsanitize=undefined", c_path, self.shim, "-o", c_bin],
                capture_output=True,
                text=True,
            )
            self.assertEqual(r_cc.returncode, 0, f"gcc failed:\n{r_cc.stderr}")

            run_c = subprocess.run([c_bin], capture_output=True)

            self.assertEqual(run_fasmg.returncode, expected_exit)
            self.assertEqual(run_c.returncode, expected_exit)
            self.assertEqual(run_fasmg.stdout, expected_stdout)
            self.assertEqual(run_c.stdout, expected_stdout)
            self.assertEqual(run_fasmg.stdout, run_c.stdout)

    def test_example_hello(self) -> None:
        with open(os.path.join(HERE, "examples", "hello.exsl"), "r", encoding="utf-8") as f:
            src = f.read()
        self._compile_and_diff(src, expected_stdout=b"Hello from Exsecutor Lisp!\n", expected_exit=0, audit_binary=True)

    def test_example_macros_demo(self) -> None:
        with open(os.path.join(HERE, "examples", "macros_demo.exsl"), "r", encoding="utf-8") as f:
            src = f.read()
        self._compile_and_diff(src, expected_stdout=b"macros_demo: ok\n", expected_exit=0, audit_binary=True)

    def test_example_structs_enums(self) -> None:
        with open(os.path.join(HERE, "examples", "structs_enums.exsl"), "r", encoding="utf-8") as f:
            src = f.read()
        self._compile_and_diff(src, expected_stdout=b"structs_enums: ok\n", expected_exit=0, audit_binary=True)

    def test_custom_dsl_macro_and_8_params(self) -> None:
        src = """
        (defmacro def-scored-enum (type-name fn-name &rest entries)
          (let ((variants (map (lambda (e) `(case ,(car e))) entries))
                (arms     (map (lambda (e) `(case ,(car e) (return ,(cadr e)))) entries)))
            `(splice
               (enum ,type-name ,@variants)
               (fn ,fn-name ((v ,type-name)) -> u64
                 (match v ,@arms)))))

        (def-scored-enum Priority priority-weight
          (low 1)
          (medium 5)
          (high 20))

        (fn sum8 ((a u64) (b u64) (c u64) (d u64) (e u64) (f u64) (g u64) (h u64)) -> u64
          (return (+ a b c d e f g h)))

        (defmain (world)
          (let out (writer-stdout (world-env world)))
          (let (w u64) (+ (priority-weight low) (priority-weight medium) (priority-weight high)))
          (let (s u64) (sum8 1 2 3 4 5 6 7 8))
          (let (rem u64) (% s 10))
          (let (bits u64) (bit-xor (bit-and 0xff 0x0f) (shr (shl 3 2) 1)))
          (when (and (== w 26) (== s 36) (== rem 6) (== bits 9))
            (print! out "dsl+8params: ok\n")
            (return 42))
          (return 1))
        """
        self._compile_and_diff(src, expected_stdout=b"dsl+8params: ok\n", expected_exit=42, audit_binary=True)


if __name__ == "__main__":
    unittest.main()
