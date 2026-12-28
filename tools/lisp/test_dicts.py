#!/usr/bin/env python3
# tools/lisp/test_dicts.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Unit, cross-language parity, and adversarial red-team tests for tools/lisp/dictionary.py."""

from __future__ import annotations

import copy
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unicodedata
import unittest

_HERE = os.path.dirname(os.path.realpath(__file__))
_REPO = os.path.realpath(os.path.join(_HERE, "..", ".."))
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

import dictionary as D
from exsl import compile_exsl_file, compile_exsl_source


def _load_raw_en() -> dict:
    with open(os.path.join(D.DICTS_DIR, "en.json"), "r", encoding="utf-8") as f:
        return json.load(f)


class BuiltinDictionaryTests(unittest.TestCase):
    def test_all_builtin_dicts_valid_and_bijective(self):
        langs = D.list_builtin_langs()
        self.assertEqual(langs, ["en", "es", "fr", "la"])
        expected_count = len(D.CANONICAL_KEYS)
        self.assertGreaterEqual(expected_count, 100)
        for code in langs:
            d = D.load_builtin_dictionary(code)
            self.assertEqual(d.lang, code)
            self.assertEqual(d.entry_count, expected_count)
            self.assertEqual(len(d.canonical_to_surface), expected_count)
            self.assertEqual(len(d.surface_to_canonical), expected_count)
            # Strict bijection check
            for c, s in d.canonical_to_surface.items():
                self.assertEqual(d.surface_to_canonical[s], c)

    def test_canonical_drift_check_passes(self):
        D.verify_canonical_drift()

    def test_cli_list_langs_and_check_dict(self):
        exsl_py = os.path.join(_HERE, "exsl.py")
        p1 = subprocess.run([sys.executable, exsl_py, "--list-langs"], capture_output=True, text=True, check=True)
        for code in ("en", "es", "fr", "la"):
            self.assertIn(f"{code}\t", p1.stdout)
        p2 = subprocess.run([sys.executable, exsl_py, "--check-dict", "all"], capture_output=True, text=True, check=True)
        self.assertIn("OK canonical drift check", p2.stdout)


class CrossLanguageParityTests(unittest.TestCase):
    """Write a non-trivial program in en, la, es, fr; assert byte-identical .exsc and runtime parity."""

    PROG_EN = """
(defmacro double-add (a b)
  `(+ (* ,a 2) ,b))

(struct Pair (a u64) (b u64))

(enum Kind
  (case none)
  (case pair Pair))

(fn eval-kind ((k Kind)) -> u64
  (match k
    (case none (return 0))
    (case (pair p) (return (double-add (. p a) (. p b))))))

(fn bump ((p (mut-ref Pair)) (dx u64)) -> u64
  (set! (. (deref p) a) (+ (. (deref p) a) dx))
  (return (. (deref p) a)))

(fn greet ((w Writer) (msg str)) -> usize
  (requires env)
  (return (write-str w msg)))

(defmain (world)
  (let a (world-env world))
  (let out (writer-stdout a))
  (let-mut (pt Pair) (make Pair (a 10) (b 5)))
  (let (nx u64) (bump pt 3))
  (when (!= nx 13) (return 1))
  (when (!= (eval-kind (pair pt)) 31) (return 2))
  (let-mut (acc usize) 0)
  (for-range i 0 5
    (+= acc (bit-or (shl i 1) 1)))
  (when (!= acc 25) (return 3))
  (let-mut (k u64) 0)
  (while (< k 3) :bound 10
    (inc! k))
  (when (not (== k 3)) (return 4))
  (with-cap env a
    (let _w (greet out "parity: ok\n")))
  (return 0))
"""

    PROG_LA = """
(defmacro double-add (a b)
  `(+ (* ,a 2) ,b))

(structura Pair (a u64) (b u64))

(summa Kind
  (casus none)
  (casus pair Pair))

(functio eval-kind ((k Kind)) -> u64
  (discerne k
    (casus none (redde 0))
    (casus (pair p) (redde (double-add (. p a) (. p b))))))

(functio bump ((p (mut-ref Pair)) (dx u64)) -> u64
  (muta! (. (derefer p) a) (+ (. (derefer p) a) dx))
  (redde (. (derefer p) a)))

(functio greet ((w Scriptor) (msg textus)) -> mensura
  (poscit ambitus)
  (redde (scribe-textum w msg)))

(definitium (world)
  (sit a (christus-ambitus world))
  (sit out (scriptor-exitus a))
  (sit-mutabilis (pt Pair) (crea Pair (a 10) (b 5)))
  (sit (nx u64) (bump pt 3))
  (quando (!= nx 13) (redde 1))
  (quando (!= (eval-kind (pair pt)) 31) (redde 2))
  (sit-mutabilis (acc mensura) 0)
  (pro-spatio i 0 5
    (+= acc (sive (sursum i 1) 1)))
  (quando (!= acc 25) (redde 3))
  (sit-mutabilis (k u64) 0)
  (dum (< k 3) :terminus 10
    (auge! k))
  (quando (non (== k 3)) (redde 4))
  (cum ambitus a
    (sit _w (greet out "parity: ok\n")))
  (redde 0))
"""

    PROG_ES = """
(defmacro double-add (a b)
  `(+ (* ,a 2) ,b))

(estructura Pair (a u64) (b u64))

(enumeracion Kind
  (caso none)
  (caso pair Pair))

(funcion eval-kind ((k Kind)) -> u64
  (emparejar k
    (caso none (retornar 0))
    (caso (pair p) (retornar (double-add (. p a) (. p b))))))

(funcion bump ((p (ref-mut Pair)) (dx u64)) -> u64
  (asignar! (. (desref p) a) (+ (. (desref p) a) dx))
  (retornar (. (desref p) a)))

(funcion greet ((w Escritor) (msg texto)) -> medida
  (requiere entorno)
  (retornar (escribir-texto w msg)))

(definicio (world)
  (sea a (mundo-entorno world))
  (sea out (escritor-salida a))
  (sea-mut (pt Pair) (crear Pair (a 10) (b 5)))
  (sea (nx u64) (bump pt 3))
  (cuando (!= nx 13) (retornar 1))
  (cuando (!= (eval-kind (pair pt)) 31) (retornar 2))
  (sea-mut (acc medida) 0)
  (para-rango i 0 5
    (+= acc (bit-o (desp-izq i 1) 1)))
  (cuando (!= acc 25) (retornar 3))
  (sea-mut (k u64) 0)
  (mientras (< k 3) :limite 10
    (inc! k))
  (cuando (no (== k 3)) (retornar 4))
  (con-cap entorno a
    (sea _w (greet out "parity: ok\n")))
  (retornar 0))
"""

    PROG_FR = """
(defmacro double-add (a b)
  `(+ (* ,a 2) ,b))

(structure Pair (a u64) (b u64))

(enumeration Kind
  (cas none)
  (cas pair Pair))

(fonction eval-kind ((k Kind)) -> u64
  (filtrer k
    (cas none (retourner 0))
    (cas (pair p) (retourner (double-add (. p a) (. p b))))))

(fonction bump ((p (ref-mut Pair)) (dx u64)) -> u64
  (affecter! (. (deref p) a) (+ (. (deref p) a) dx))
  (retourner (. (deref p) a)))

(fonction greet ((w Ecrivain) (msg texte)) -> taille
  (requiert env)
  (retourner (ecrire-texte w msg)))

(defdebut (world)
  (soit a (monde-env world))
  (soit out (ecrivain-sortie a))
  (soit-mut (pt Pair) (creer Pair (a 10) (b 5)))
  (soit (nx u64) (bump pt 3))
  (quand (!= nx 13) (retourner 1))
  (quand (!= (eval-kind (pair pt)) 31) (retourner 2))
  (soit-mut (acc taille) 0)
  (pour-intervalle i 0 5
    (+= acc (bit-ou (dec-gauche i 1) 1)))
  (quand (!= acc 25) (retourner 3))
  (soit-mut (k u64) 0)
  (tant-que (< k 3) :borne 10
    (inc! k))
  (quand (non (== k 3)) (retourner 4))
  (avec-cap env a
    (soit _w (greet out "parity: ok\n")))
  (retourner 0))
"""

    def test_four_languages_emit_byte_identical_exsc_and_run_both_backends(self):
        exsc_en = compile_exsl_source(self.PROG_EN, filename="p.exsl", lang="en")
        exsc_la = compile_exsl_source(self.PROG_LA, filename="p.exsl", lang="la")
        exsc_es = compile_exsl_source(self.PROG_ES, filename="p.exsl", lang="es")
        exsc_fr = compile_exsl_source(self.PROG_FR, filename="p.exsl", lang="fr")
        self.assertEqual(exsc_en, exsc_la)
        self.assertEqual(exsc_en, exsc_es)
        self.assertEqual(exsc_en, exsc_fr)

        exsc_bin = os.path.join(_REPO, "build", "exsc")
        fasmg_bin = shutil.which("fasmg")
        gcc_bin = shutil.which("gcc")
        if not (os.path.isfile(exsc_bin) and fasmg_bin and gcc_bin):
            self.skipTest("build/exsc, fasmg, or gcc not available")

        with tempfile.TemporaryDirectory() as td:
            src_path = os.path.join(td, "parity.exsc")
            asm_path = os.path.join(td, "parity.asm")
            elf_path = os.path.join(td, "parity.elf")
            c_path = os.path.join(td, "parity.c")
            c_bin = os.path.join(td, "parity.c.bin")
            with open(src_path, "w", encoding="utf-8") as f:
                f.write(exsc_en)

            subprocess.run([exsc_bin, "aedifica", "--hospes", "x86_64-linux", src_path, "-o", asm_path], check=True)
            env = dict(os.environ)
            env["INCLUDE"] = os.path.join(_REPO, "vendor", "fasmg-x86")
            subprocess.run([fasmg_bin, asm_path, elf_path], env=env, check=True, capture_output=True)
            os.chmod(elf_path, 0o755)
            r_asm = subprocess.run([elf_path], capture_output=True, text=True, check=True)

            subprocess.run([exsc_bin, "aedifica", "--hospes", "x86_64-linux", "--emitte", "c", src_path, "-o", c_path], check=True)
            shim_path = os.path.join(_REPO, "tests", "c", "exsrt_shim.c")
            subprocess.run([gcc_bin, "-std=c11", "-O2", "-fsanitize=undefined", c_path, shim_path, "-o", c_bin], check=True)
            r_c = subprocess.run([c_bin], capture_output=True, text=True, check=True)

            self.assertEqual(r_asm.stdout, "parity: ok\n")
            self.assertEqual(r_c.stdout, "parity: ok\n")
            self.assertEqual(r_asm.returncode, 0)
            self.assertEqual(r_c.returncode, 0)

    def test_translate_roundtrip_all_examples_and_compile_parity(self):
        d_en = D.load_builtin_dictionary("en")
        d_es = D.load_builtin_dictionary("es")
        d_fr = D.load_builtin_dictionary("fr")
        d_la = D.load_builtin_dictionary("la")
        for name in ("hello.exsl", "structs_enums.exsl", "macros_demo.exsl"):
            path = os.path.join(_HERE, "examples", name)
            with open(path, "r", encoding="utf-8") as f:
                src_en = f.read()
            src_es = D.translate_source(src_en, d_en, d_es, filename=name)
            src_fr = D.translate_source(src_es, d_es, d_fr, filename=name)
            src_la = D.translate_source(src_fr, d_fr, d_la, filename=name)
            roundtrip = D.translate_source(src_la, d_la, d_en, filename=name)
            self.assertEqual(roundtrip, src_en, f"roundtrip mismatch for {name}")

            # Every intermediate translated source must compile to identical .exsc
            exsc_en = compile_exsl_source(src_en, filename=name, lang="en")
            exsc_es = compile_exsl_source(src_es, filename=name, lang="es")
            exsc_fr = compile_exsl_source(src_fr, filename=name, lang="fr")
            exsc_la = compile_exsl_source(src_la, filename=name, lang="la")
            self.assertEqual(exsc_en, exsc_es, f"en vs es emit mismatch for {name}")
            self.assertEqual(exsc_en, exsc_fr, f"en vs fr emit mismatch for {name}")
            self.assertEqual(exsc_en, exsc_la, f"en vs la emit mismatch for {name}")

    def test_custom_unicode_nfc_dict_and_include_in_spanish(self):
        with tempfile.TemporaryDirectory() as td:
            # Custom dictionary with NFC accented Spanish tokens
            raw = _load_raw_en()
            raw["lang"] = "es-custom"
            raw["name"] = "Spanish Custom"
            raw["native_name"] = "Español Personalizado"
            raw["categories"]["declarations"]["fn"] = unicodedata.normalize("NFC", "funci\u00f3n")
            raw["categories"]["statements"]["return"] = "devolver"
            dict_path = os.path.join(td, "custom.json")
            with open(dict_path, "w", encoding="utf-8") as f:
                json.dump(raw, f, ensure_ascii=False)
            src = "(funci\u00f3n suma ((x u64)) -> u64 (devolver (+ x 1)))"
            got = compile_exsl_source(src, dict_path=dict_path)
            want = compile_exsl_source("(fn suma ((x u64)) -> u64 (return (+ x 1)))", lang="en")
            self.assertEqual(got, want)

            # Spanish (incluir "helper.exsl") transforms included file under es
            helper = os.path.join(td, "helper.exsl")
            main_f = os.path.join(td, "main.exsl")
            with open(helper, "w", encoding="utf-8") as f:
                f.write("(funcion doble ((x u64)) -> u64 (retornar (* x 2)))\n")
            with open(main_f, "w", encoding="utf-8") as f:
                f.write('(incluir "helper.exsl")\n(definicio (w) (retornar (como (doble 3) u8)))\n')
            got_inc = compile_exsl_file(main_f, lang="es")
            self.assertIn("functio doble", got_inc)
            self.assertIn("publica functio initium", got_inc)


class RedTeamDictionaryTests(unittest.TestCase):
    """Adversarial / fail-closed tests covering every security & strictness invariant."""

    def _assert_dict_err(self, code: str, fn, *args, **kwargs):
        with self.assertRaises(D.DictionaryError) as ctx:
            fn(*args, **kwargs)
        self.assertEqual(ctx.exception.code, code, f"expected {code}, got {ctx.exception}")

    def test_reject_path_traversal_and_bad_lang_tags(self):
        for bad in ("../../etc/passwd", "../en", "en/../../x", "en\x00", "/etc/passwd", "EN", "e", "", "a_b", "en..fr"):
            self._assert_dict_err("EXSL-D0001", D.load_builtin_dictionary, bad)

    def test_reject_duplicate_json_keys(self):
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "dup.json")
            with open(p, "w", encoding="utf-8") as f:
                f.write('{"schema_version": 1, "schema_version": 1}')
            self._assert_dict_err("EXSL-D0004", D.load_dictionary_file, p)

    def test_reject_deep_json_nesting_dos(self):
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "deep.json")
            with open(p, "w", encoding="utf-8") as f:
                f.write("{" * 40 + "}" * 40)
            self._assert_dict_err("EXSL-D0004", D.load_dictionary_file, p)

    def test_reject_oversized_dictionary_file(self):
        with tempfile.TemporaryDirectory() as td:
            p = os.path.join(td, "big.json")
            with open(p, "wb") as f:
                f.write(b" " * (D.MAX_DICT_BYTES + 16))
            self._assert_dict_err("EXSL-D0002", D.load_dictionary_file, p)

    def test_reject_bom_invalid_utf8_crlf_and_non_nfc_file(self):
        with tempfile.TemporaryDirectory() as td:
            raw_bytes = json.dumps(_load_raw_en()).encode("utf-8")
            # UTF-8 BOM
            p_bom = os.path.join(td, "bom.json")
            with open(p_bom, "wb") as f:
                f.write(b"\xef\xbb\xbf" + raw_bytes)
            self._assert_dict_err("EXSL-D0003", D.load_dictionary_file, p_bom)
            # Invalid UTF-8
            p_utf8 = os.path.join(td, "utf8.json")
            with open(p_utf8, "wb") as f:
                f.write(b"\xff\xfe{}")
            self._assert_dict_err("EXSL-D0003", D.load_dictionary_file, p_utf8)
            # CRLF
            p_crlf = os.path.join(td, "crlf.json")
            with open(p_crlf, "wb") as f:
                f.write(raw_bytes + b"\r\n")
            self._assert_dict_err("EXSL-D0003", D.load_dictionary_file, p_crlf)
            # Non-NFC decomposed combining acute accent
            p_nfc = os.path.join(td, "nfc.json")
            bad_data = _load_raw_en()
            bad_data["categories"]["declarations"]["fn"] = "funcio\u0301n"
            with open(p_nfc, "w", encoding="utf-8") as f:
                json.dump(bad_data, f, ensure_ascii=False)
            self._assert_dict_err("EXSL-D0003", D.load_dictionary_file, p_nfc)

    def test_reject_schema_version_missing_extra_categories_and_keys(self):
        base = _load_raw_en()
        # Wrong schema_version (including bool True which is subclass of int)
        for bad_v in (0, 2, "1", True, None):
            d = copy.deepcopy(base)
            d["schema_version"] = bad_v
            self._assert_dict_err("EXSL-D0005", D.validate_dictionary_data, d)
        # Unknown top-level key
        d = copy.deepcopy(base)
        d["extra_field"] = "nope"
        self._assert_dict_err("EXSL-D0005", D.validate_dictionary_data, d)
        # Missing category
        d = copy.deepcopy(base)
        del d["categories"]["keywords"]
        self._assert_dict_err("EXSL-D0006", D.validate_dictionary_data, d)
        # Extra category
        d = copy.deepcopy(base)
        d["categories"]["bogus"] = {}
        self._assert_dict_err("EXSL-D0006", D.validate_dictionary_data, d)
        # Missing canonical key
        d = copy.deepcopy(base)
        del d["categories"]["declarations"]["fn"]
        self._assert_dict_err("EXSL-D0007", D.validate_dictionary_data, d)
        # Extra canonical key
        d = copy.deepcopy(base)
        d["categories"]["declarations"]["invented-form"] = "invented"
        self._assert_dict_err("EXSL-D0007", D.validate_dictionary_data, d)

    def test_reject_bijectivity_collisions_within_and_across_categories(self):
        base = _load_raw_en()
        # Same-category collision
        d1 = copy.deepcopy(base)
        d1["categories"]["statements"]["break"] = "return"
        self._assert_dict_err("EXSL-D0009", D.validate_dictionary_data, d1)
        # Cross-category collision (declarations vs types)
        d2 = copy.deepcopy(base)
        d2["categories"]["types"]["str"] = "fn"
        self._assert_dict_err("EXSL-D0009", D.validate_dictionary_data, d2)
        # Cross-category collision (capabilities vs statements)
        d3 = copy.deepcopy(base)
        d3["categories"]["capabilities"]["env"] = "let"
        self._assert_dict_err("EXSL-D0009", D.validate_dictionary_data, d3)

    def test_reject_malicious_unicode_control_bidi_homoglyph_and_injection_tokens(self):
        bad_tokens = [
            "",
            123,
            None,
            "a" * 65,
            "fn\x00x",            # NUL
            "fn\x07x",            # C0 BEL
            "fn\x7fx",            # DEL
            "fn\u0085x",          # C1 NEL
            "fn\u202ex",          # BiDi RLO (Trojan Source)
            "fn\u2066x",          # BiDi LRI
            "fn\u200fx",          # BiDi RLM
            "fn\u061cx",          # Arabic Letter Mark
            "fn\u200bx",          # Zero-width space
            "fn\u200dx",          # Zero-width joiner
            "fn\ufeffx",          # BOM / ZWNBSP
            "funcio\u0301n",      # Non-NFC combining mark
            "funci\u043en",       # Mixed-script Latin + Cyrillic o
            "foo; exit",          # Lisp comment/space injection
            "a(b)",               # Paren injection
            "a[b]",               # Bracket injection
            "a\"b",               # Quote injection
            "a\\b",              # Backslash injection
            "//comment",          # C/Exsecutor comment injection
            "/*comment*/",        # Block comment injection
            "a\nb",               # Newline injection
            "a b",                # Space injection
            "42",                 # Integer literal
            "3.14",               # Float literal
            "+",                  # Reserved punctuation
            ":bad-non-kw",        # Leading colon in non-keyword
            "a&b",                # Ampersand in non-&rest
        ]
        base = _load_raw_en()
        for tok in bad_tokens:
            d = copy.deepcopy(base)
            d["categories"]["declarations"]["fn"] = tok
            self._assert_dict_err("EXSL-D0008", D.validate_dictionary_data, d)

        # Keyword missing leading colon
        d_kw = copy.deepcopy(base)
        d_kw["categories"]["keywords"][":bound"] = "bound"
        self._assert_dict_err("EXSL-D0008", D.validate_dictionary_data, d_kw)

        # &rest missing leading ampersand
        d_rest = copy.deepcopy(base)
        d_rest["categories"]["macros"]["&rest"] = "rest"
        self._assert_dict_err("EXSL-D0008", D.validate_dictionary_data, d_rest)

    def test_strict_foreign_keyword_rejection(self):
        # Writing English keywords under --lang es must fail closed with EXSL-D0011
        self._assert_dict_err(
            "EXSL-D0011",
            compile_exsl_source,
            "(fn foo ((x u64)) -> u64 (return x))",
            lang="es",
        )
        self._assert_dict_err(
            "EXSL-D0011",
            compile_exsl_source,
            "(struct Point (x u64))",
            lang="la",
        )

    def test_translate_rejects_user_identifier_collision_with_target_keyword(self):
        d_en = D.load_builtin_dictionary("en")
        d_es = D.load_builtin_dictionary("es")
        # "para" is a normal user identifier in English, but is the Spanish keyword for "for"
        src = "(fn f ((para u64)) -> u64 (return para))"
        self._assert_dict_err("EXSL-D0011", D.translate_source, src, d_en, d_es)

    def test_ambient_locale_env_vars_are_completely_ignored(self):
        exsl_py = os.path.join(_HERE, "exsl.py")
        hello = os.path.join(_HERE, "examples", "hello.exsl")
        env_clean = {k: v for k, v in os.environ.items() if not k.startswith(("LC_", "LANG"))}
        env_hostile = dict(env_clean)
        env_hostile.update({
            "LANG": "es_ES.UTF-8",
            "LC_ALL": "fr_FR.UTF-8",
            "LC_MESSAGES": "la_VA.UTF-8",
            "LANGUAGE": "es:fr:la",
        })
        p_clean = subprocess.run([sys.executable, exsl_py, hello], env=env_clean, capture_output=True, text=True, check=True)
        p_hostile = subprocess.run([sys.executable, exsl_py, hello], env=env_hostile, capture_output=True, text=True, check=True)
        self.assertEqual(p_clean.stdout, p_hostile.stdout)


if __name__ == "__main__":
    unittest.main()
