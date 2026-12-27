#!/usr/bin/env python3
# tools/lisp/exsl.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Exsecutor Lisp (.exsl) frontend and macro expander.

Translates English S-expressions and user-defined Lisp macros into valid
Latin Exsecutor (.exsc) source, and optionally invokes exsc to compile via
the fasmg x86-64 backend or the C11 backend (--emitte c).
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
) -> str:
    """Read, macro-expand, and emit .exsc (or expanded S-expressions)."""
    if source_root is None:
        source_root = base_dir if base_dir else os.getcwd()
    expander = Expander(
        max_depth=max_depth,
        include_dirs=[_HERE],
        max_steps=max_steps,
        max_nodes=max_nodes,
        source_root=source_root,
    )
    if use_stdlib and os.path.isfile(STDLIB_PATH):
        expander.load_file(STDLIB_PATH)
    try:
        forms = read_forms(source, filename=filename)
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


def main(argv: Optional[List[str]] = None) -> int:
    parser = argparse.ArgumentParser(
        prog="exsl",
        description="Lisp frontend and macro expander for Exsecutor (.exsl -> .exsc).",
    )
    parser.add_argument("input", help="Input .exsl source file (or '-' for stdin)")
    parser.add_argument("-o", "--output", help="Write emitted .exsc (or expanded Lisp) to file instead of stdout")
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
            )
        else:
            result = compile_exsl_file(
                args.input,
                use_stdlib=not args.no_stdlib,
                line_comments=args.line_comments,
                max_depth=args.max_depth,
                expand_only=args.expand,
            )
    except (ReadError, ExpandError, EmitError, OSError, ValueError) as exc:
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
