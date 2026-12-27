#!/usr/bin/env python3
# tools/lisp/exsl.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Exsecutor Lisp (.exsl) frontend and macro expander.

Translates pluggable human-language S-expressions (English, Latin, Spanish,
French, or any strict custom dictionary) and user-defined Lisp macros into
valid Latin Exsecutor (.exsc) source, and optionally invokes exsc to compile
via the fasmg x86-64 backend or the C11 backend (--emitte c).

Locale is ALWAYS explicit (--lang / --dict); OS locale environment variables
(LANG, LC_ALL, LC_MESSAGES) are never consulted.
"""

from __future__ import annotations

import argparse
import os
import subprocess
import sys
import tempfile
from typing import List, Optional

# Allow running as `python3 tools/lisp/exsl.py` from any working directory.
_HERE = os.path.dirname(os.path.realpath(__file__))
if _HERE not in sys.path:
    sys.path.insert(0, _HERE)

from dictionary import (
    Dictionary,
    DictionaryError,
    canonicalize_forms,
    list_builtin_langs,
    load_builtin_dictionary,
    load_dictionary_file,
    resolve_dictionary,
    translate_source,
    verify_canonical_drift,
)
from emitter import EmitError, Emitter
from expander import ExpandError, Expander
from reader import ReadError, format_form, read_forms


STDLIB_PATH = os.path.join(_HERE, "stdlib.exsl")


def compile_exsl_source(
    source: str,
    filename: str = "<input>",
    *,
    base_dir: Optional[str] = None,
    use_stdlib: bool = True,
    line_comments: bool = False,
    max_depth: int = 256,
    expand_only: bool = False,
    max_steps: int = 1_000_000,
    max_nodes: int = 1_000_000,
    source_root: Optional[str] = None,
    lang: Optional[str] = None,
    dict_path: Optional[str] = None,
    dictionary: Optional[Dictionary] = None,
) -> str:
    """Read, canonicalize via dictionary, macro-expand, and emit .exsc."""
    active_dict = dictionary if dictionary is not None else resolve_dictionary(lang=lang, dict_path=dict_path)
    if source_root is None:
        source_root = base_dir if base_dir else os.getcwd()

    def _transform(raw_forms):
        return canonicalize_forms(raw_forms, active_dict, strict_foreign=True)

    expander = Expander(
        max_depth=max_depth,
        include_dirs=[_HERE],
        max_steps=max_steps,
        max_nodes=max_nodes,
        source_root=source_root,
        form_transform=_transform,
    )
    if use_stdlib and os.path.isfile(STDLIB_PATH):
        expander.load_file(STDLIB_PATH, apply_transform=False)
    try:
        forms = read_forms(source, filename=filename)
        forms = _transform(forms)
        expanded = expander.expand_program(forms, base_dir=base_dir)
    except RecursionError as exc:
        raise ExpandError("compile-time recursion too deep") from exc
    if expand_only:
        return "\n".join(format_form(f) for f in expanded) + ("\n" if expanded else "")
    emitter = Emitter(line_comments=line_comments)
    return emitter.emit_program(expanded)


def compile_exsl_file(
    input_path: str,
    *,
    use_stdlib: bool = True,
    line_comments: bool = False,
    max_depth: int = 256,
    expand_only: bool = False,
    max_steps: int = 1_000_000,
    max_nodes: int = 1_000_000,
    lang: Optional[str] = None,
    dict_path: Optional[str] = None,
    dictionary: Optional[Dictionary] = None,
) -> str:
    with open(input_path, "r", encoding="utf-8") as f:
        source = f.read()
    return compile_exsl_source(
        source,
        filename=input_path,
        base_dir=os.path.dirname(os.path.realpath(input_path)),
        use_stdlib=use_stdlib,
        line_comments=line_comments,
        max_depth=max_depth,
        expand_only=expand_only,
        max_steps=max_steps,
        max_nodes=max_nodes,
        lang=lang,
        dict_path=dict_path,
        dictionary=dictionary,
    )


def _run_exsc(
    exsc_bin: str,
    exsc_source: str,
    hospes: str,
    *,
    emit_c_out: Optional[str] = None,
    emit_asm_out: Optional[str] = None,
) -> int:
    with tempfile.NamedTemporaryFile("w", suffix=".exsc", encoding="utf-8", delete=False) as tf:
        tf.write(exsc_source)
        tmp_exsc = tf.name
    try:
        cmd: List[str] = [exsc_bin, "aedifica", "--hospes", hospes, tmp_exsc]
        if emit_c_out is not None:
            cmd.extend(["--emitte", "c", "-o", emit_c_out])
        elif emit_asm_out is not None:
            cmd.extend(["-o", emit_asm_out])
        proc = subprocess.run(cmd)
        return proc.returncode
    finally:
        if os.path.exists(tmp_exsc):
            os.unlink(tmp_exsc)


def _resolve_target_dict(spec: str) -> Dictionary:
    """Resolve a target language code or .json file path for --translate-to."""
    if os.path.isfile(spec) or spec.endswith(".json") or "/" in spec or "\\" in spec:
        return load_dictionary_file(spec)
    return load_builtin_dictionary(spec)


def _cmd_list_langs() -> int:
    for code in list_builtin_langs():
        d = load_builtin_dictionary(code)
        print(f"{d.lang}\t{d.name}\t{d.native_name}\t{d.entry_count} entries")
    return 0


def _cmd_check_dict(target: str) -> int:
    if target == "all":
        verify_canonical_drift()
        langs = list_builtin_langs()
        if not langs:
            raise DictionaryError("EXSL-D0002", "no built-in dictionaries found")
        for code in langs:
            d = load_builtin_dictionary(code)
            print(f"OK {d.lang} ({d.name} / {d.native_name}): {d.entry_count} entries")
        print(f"OK canonical drift check ({len(langs)} built-in dictionaries verified)")
        return 0
    d = _resolve_target_dict(target)
    verify_canonical_drift()
    print(f"OK {d.lang} ({d.name} / {d.native_name}): {d.entry_count} entries")
    return 0


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        prog="exsl",
        description="Lisp frontend and macro expander for Exsecutor (.exsl -> .exsc).",
    )
    parser.add_argument("input", nargs="?", help="Input .exsl source file (or '-' for stdin)")
    parser.add_argument("-o", "--output", help="Write emitted .exsc (or expanded/translated Lisp) to file instead of stdout")
    lang_group = parser.add_mutually_exclusive_group()
    lang_group.add_argument("--lang", help="Explicit input surface language code (default: en; never reads OS locale)")
    lang_group.add_argument("--dict", dest="dict_path", metavar="PATH", help="Explicit custom dictionary JSON file")
    parser.add_argument("--list-langs", action="store_true", help="List built-in verified human-language dictionaries and exit")
    parser.add_argument("--check-dict", metavar="TARGET", help="Strictly validate a dictionary file, language code, or 'all' and exit")
    parser.add_argument("--translate-to", metavar="LANG_OR_PATH", help="Translate input .exsl to another verified language/dictionary")
    parser.add_argument("--expand", action="store_true", help="Print macro-expanded S-expressions instead of .exsc")
    parser.add_argument("--no-stdlib", action="store_true", help="Do not load tools/lisp/stdlib.exsl")
    parser.add_argument("--line-comments", action="store_true", help="Emit // exsl:<file>:<line> mapping comments")
    parser.add_argument("--max-depth", type=int, default=256, help="Maximum macro expansion depth (default: 256)")
    parser.add_argument("--exsc", default="build/exsc", help="Path to exsc compiler binary (default: build/exsc)")
    parser.add_argument("--hospes", default="x86_64-linux", help="Target triple for --compile-* (default: x86_64-linux)")
    parser.add_argument("--compile-asm", metavar="OUT.asm", help="Translate and invoke exsc to emit fasmg assembly")
    parser.add_argument("--compile-c", metavar="OUT.c", help="Translate and invoke exsc --emitte c to emit C11")

    args = parser.parse_args(argv)

    try:
        if args.list_langs:
            return _cmd_list_langs()
        if args.check_dict:
            return _cmd_check_dict(args.check_dict)
    except (DictionaryError, OSError, ValueError) as exc:
        print(f"exsl: {exc}", file=sys.stderr)
        return 1

    if not args.input:
        parser.error("the following arguments are required: input")

    try:
        src_dict = resolve_dictionary(lang=args.lang, dict_path=args.dict_path)
        if args.translate_to:
            if args.expand or args.compile_asm or args.compile_c:
                print("exsl: --translate-to cannot be combined with --expand or --compile-*", file=sys.stderr)
                return 2
            dst_dict = _resolve_target_dict(args.translate_to)
            if args.input == "-":
                source = sys.stdin.read()
                filename = "<stdin>"
            else:
                with open(args.input, "r", encoding="utf-8") as f:
                    source = f.read()
                filename = args.input
            result = translate_source(source, src_dict, dst_dict, filename=filename)
            if args.output:
                with open(args.output, "w", encoding="utf-8") as f:
                    f.write(result)
            else:
                sys.stdout.write(result)
            return 0

        if args.input == "-":
            source = sys.stdin.read()
            result = compile_exsl_source(
                source,
                filename="<stdin>",
                base_dir=os.getcwd(),
                use_stdlib=not args.no_stdlib,
                line_comments=args.line_comments,
                max_depth=args.max_depth,
                expand_only=args.expand,
                dictionary=src_dict,
            )
        else:
            result = compile_exsl_file(
                args.input,
                use_stdlib=not args.no_stdlib,
                line_comments=args.line_comments,
                max_depth=args.max_depth,
                expand_only=args.expand,
                dictionary=src_dict,
            )
    except (DictionaryError, ReadError, ExpandError, EmitError, OSError, ValueError) as exc:
        print(f"exsl: {exc}", file=sys.stderr)
        return 1

    if args.compile_asm or args.compile_c:
        if args.expand:
            print("exsl: --expand cannot be combined with --compile-asm / --compile-c", file=sys.stderr)
            return 2
        if args.output:
            with open(args.output, "w", encoding="utf-8") as f:
                f.write(result)
        return _run_exsc(
            args.exsc,
            result,
            args.hospes,
            emit_c_out=args.compile_c,
            emit_asm_out=args.compile_asm,
        )

    if args.output:
        with open(args.output, "w", encoding="utf-8") as f:
            f.write(result)
    else:
        sys.stdout.write(result)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
