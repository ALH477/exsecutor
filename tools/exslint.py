#!/usr/bin/env python3
# tools/exslint.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""exslint -- low-noise static checks for Exsecutor (.exsc) source.

A separate, zero-dependency Python 3 tool.  It shares its tokenizer with
tools/exsfmt.py, so comments and string literals are never mistaken for code.

Default rules (high signal):

  EXS-L001  trailing whitespace (spaces or tabs at the end of a line)
  EXS-L002  tab character in indentation or between tokens
  EXS-L003  carriage return (spec section 8.1: LF only, EXS-E0106)
  EXS-L004  missing final newline
  EXS-L005  legacy root capability name Mundus used as a name; it was renamed
            to Christus and is now an unresolved name (EXS-E0301)

Rules enabled by --strict:

  EXS-L006  a poscit row on a function not named initium names the root
            Christus; helpers conventionally take the narrower atom they use
  EXS-L007  empty block { } with no comment inside it
  EXS-L008  mutabilis binding that is never assigned, never indexed or
            field-assigned, and never passed on or borrowed, in a file that
            declares each such name only once

Usage:
  exslint.py [--strict] [--format text|json] FILE...
Directories are searched recursively for *.exsc.
Exit status: 0 no findings, 1 findings, 2 usage or read error.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from typing import Dict, List, Optional, Tuple

sys.path.insert(0, os.path.dirname(os.path.realpath(__file__)))
import exsfmt  # noqa: E402  (same directory)

STRICT = {"EXS-L006", "EXS-L007", "EXS-L008"}


class Finding:
    def __init__(self, path: str, line: int, col: int, code: str, msg: str) -> None:
        self.path, self.line, self.col, self.code, self.msg = path, line, col, code, msg

    def text(self) -> str:
        return f"{self.path}:{self.line}:{self.col}: {self.code} {self.msg}"

    def obj(self) -> Dict[str, object]:
        return {"path": self.path, "line": self.line, "column": self.col,
                "code": self.code, "message": self.msg, "strict": self.code in STRICT}


def _line_col(src: str, off: int) -> Tuple[int, int]:
    line = src.count("\n", 0, off) + 1
    col = off - (src.rfind("\n", 0, off) + 1) + 1
    return line, col


def _protected_spans(toks: List[exsfmt.Tok]) -> List[Tuple[int, int]]:
    """Spans of strings and comments, where whitespace is content."""
    return [(t.start, t.end) for t in toks if t.kind in ("string", "comment")]


def _in_spans(spans: List[Tuple[int, int]], off: int) -> bool:
    return any(a <= off < b for a, b in spans)


def lint_source(src: str, path: str = "<input>", strict: bool = False) -> List[Finding]:
    out: List[Finding] = []
    # Tokenize with CRLF folded so offsets inside lines agree with src.
    norm = src.replace("\r\n", "\n").replace("\r", "\n")
    toks = exsfmt.tokenize(norm)
    spans = _protected_spans(toks)

    pos = src.find("\r")
    while pos >= 0:
        line, col = _line_col(src, pos)
        out.append(Finding(path, line, col, "EXS-L003",
                           "carriage return; Exsecutor source is LF only (EXS-E0106), and exsfmt converts it"))
        pos = src.find("\r", pos + 1)

    # Map an offset in src to the offset in norm (each CR before it is removed).
    removed = []
    cnt = 0
    for ch in src:
        removed.append(cnt)
        if ch == "\r":
            cnt += 1
    removed.append(cnt)

    def prot(off: int) -> bool:
        return _in_spans(spans, off - removed[off])

    offset = 0
    for idx, ln in enumerate(src.split("\n")):
        lineno = idx + 1
        body = ln[:-1] if ln.endswith("\r") else ln
        stripped = body.rstrip(" \t")
        if len(stripped) < len(body):
            if not prot(offset + len(body) - 1):
                out.append(Finding(path, lineno, len(stripped) + 1, "EXS-L001", "trailing whitespace"))
        for c, ch in enumerate(body):
            if ch == "\t" and not prot(offset + c):
                out.append(Finding(path, lineno, c + 1, "EXS-L002",
                                   "tab character; use spaces (exsfmt expands leading tabs to four spaces)"))
                break
        offset += len(ln) + 1

    if src and not src.endswith("\n"):
        last = src.split("\n")[-1]
        out.append(Finding(path, src.count("\n") + 1, len(last) + 1, "EXS-L004", "missing final newline"))

    for t in toks:
        if t.kind == "word" and t.text == "Mundus":
            line, col = _line_col(norm, t.start)
            out.append(Finding(path, line, col, "EXS-L005",
                               "Mundus was renamed to Christus and is an unresolved name (EXS-E0301); write Christus"))

    if strict:
        out.extend(_strict_rules(norm, toks, path))

    out.sort(key=lambda f: (f.line, f.col, f.code))
    return out


def _is_p(t: Optional[exsfmt.Tok], *texts: str) -> bool:
    return t is not None and t.kind == "punct" and t.text in texts


def _strict_rules(src: str, toks: List[exsfmt.Tok], path: str) -> List[Finding]:
    out: List[Finding] = []
    code = [t for t in toks if t.kind != "comment"]

    # EXS-L007: empty blocks.  A comment between the braces counts as content.
    for i in range(len(toks) - 1):
        if _is_p(toks[i], "{") and _is_p(toks[i + 1], "}"):
            line, col = _line_col(src, toks[i].start)
            out.append(Finding(path, line, col, "EXS-L007",
                               "empty block with no comment explaining why it is empty"))

    # EXS-L006: poscit ... Christus on a function whose name is not initium.
    for i, t in enumerate(code):
        if not (t.kind == "word" and t.text == "functio"):
            continue
        if i + 1 >= len(code) or code[i + 1].kind != "word":
            continue
        name = code[i + 1].text
        j = i + 2
        depth = 0
        row_start = None
        while j < len(code):
            c = code[j]
            if _is_p(c, "(", "["):
                depth += 1
            elif _is_p(c, ")", "]"):
                depth -= 1
            elif depth <= 0 and _is_p(c, "{", ";"):
                break
            elif depth <= 0 and c.kind == "word" and c.text == "poscit":
                row_start = j
            j += 1
        if row_start is None or name == "initium":
            continue
        for c in code[row_start + 1:j]:
            if c.kind == "word" and c.text == "Christus":
                line, col = _line_col(src, c.start)
                out.append(Finding(path, line, col, "EXS-L006",
                                   f"'{name}' declares poscit Christus, the whole root; "
                                   "take the narrower atom it uses, or a sicut row"))
                break

    out.extend(_unused_mutabilis(src, code, path))
    return out


def _unused_mutabilis(src: str, code: List[exsfmt.Tok], path: str) -> List[Finding]:
    """EXS-L008, only where the answer is certain.

    A `mutabilis NAME` binding is reported only if, in the whole file:
      * NAME is bound exactly once (so nothing shadows it),
      * no parameter, field or other declaration is written `NAME:`,
      * NAME is never the target of an assignment (NAME =, NAME[..] =,
        NAME.f =, (*NAME) ... =),
      * NAME is never borrowed or passed on (&NAME, &mutabilis NAME, or NAME
        as a call argument),
      * the file declares no lambda and no refero, which could capture it or
        write it indirectly.
    Anything less certain is left alone.
    """
    out: List[Finding] = []
    if any(t.kind == "word" and t.text == "refero" for t in code):
        return out
    for i, t in enumerate(code):
        if t.kind == "word" and t.text == "functio" and i + 1 < len(code) and _is_p(code[i + 1], "("):
            return out

    bindings: Dict[str, int] = {}
    for i, t in enumerate(code):
        if t.kind == "word" and t.text in ("firma", "mutabilis") and i + 1 < len(code) \
                and code[i + 1].kind == "word" and not (i > 0 and _is_p(code[i - 1], "&")):
            bindings[code[i + 1].text] = bindings.get(code[i + 1].text, 0) + 1
        if t.kind == "word" and t.text in ("per", "quisque") and i + 1 < len(code) and code[i + 1].kind == "word":
            bindings[code[i + 1].text] = bindings.get(code[i + 1].text, 0) + 1

    for i, t in enumerate(code):
        if not (t.kind == "word" and t.text == "mutabilis"):
            continue
        if i > 0 and _is_p(code[i - 1], "&"):
            continue
        if i + 1 >= len(code) or code[i + 1].kind != "word":
            continue
        prev = code[i - 1] if i else None
        if not (prev is None or _is_p(prev, "{", "}", ";")
                or (prev.kind == "word" and prev.text == "publica")):
            continue
        name = code[i + 1].text
        if bindings.get(name, 0) != 1:
            continue
        # Module-level mutabilis is EXS-E0500 itself; not this rule's business.
        depth = 0
        for c in code[:i]:
            if _is_p(c, "{"):
                depth += 1
            elif _is_p(c, "}"):
                depth -= 1
        if depth <= 0:
            continue
        declared_typed = False
        for k, c in enumerate(code):
            if k == i + 1:
                continue  # the binding's own annotation, `mutabilis NAME: T`
            if c.kind == "word" and c.text == name and k + 1 < len(code) and _is_p(code[k + 1], ":"):
                nn = code[k + 2] if k + 2 < len(code) else None
                if not (nn is not None and nn.kind == "word" and nn.text in ("maior", "minor", "nativus")):
                    declared_typed = True
        if declared_typed:
            continue

        mutated = False
        for k, c in enumerate(code):
            if not (c.kind == "word" and c.text == name) or k == i + 1:
                continue
            p = code[k - 1] if k else None
            nx = code[k + 1] if k + 1 < len(code) else None
            if _is_p(p, "&") or _is_p(p, "*"):
                mutated = True
                break
            if _is_p(p, "(", ",") or _is_p(nx, ")", ","):
                mutated = True
                break
            # Walk a postfix chain NAME[..].f[..] and see whether '=' follows.
            m = k + 1
            depth = 0
            while m < len(code):
                d = code[m]
                if _is_p(d, "[", "("):
                    depth += 1
                elif _is_p(d, "]", ")"):
                    if depth == 0:
                        break
                    depth -= 1
                elif depth == 0 and not (d.kind == "word" and m > k + 1 and _is_p(code[m - 1], ".")) \
                        and not _is_p(d, "."):
                    break
                m += 1
            if m < len(code) and _is_p(code[m], "="):
                mutated = True
                break
            # (*NAME).f = ...: the name sits inside parentheses after '*'.
            if _is_p(p, "(") :
                mutated = True
                break
        if not mutated:
            line, col = _line_col(src, code[i + 1].start)
            out.append(Finding(path, line, col, "EXS-L008",
                               f"'{name}' is declared mutabilis but is never assigned or mutably borrowed; "
                               "firma would do"))
    return out


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(prog="exslint",
                                 description="Low-noise static checks for Exsecutor (.exsc) source.")
    ap.add_argument("--strict", action="store_true", help="also run the strict rules EXS-L006..L008")
    ap.add_argument("--format", choices=("text", "json"), default="text")
    ap.add_argument("paths", nargs="+", metavar="FILE", help=".exsc files or directories")
    args = ap.parse_args(argv)

    findings: List[Finding] = []
    status = 0
    files = exsfmt.iter_files(args.paths)
    if not files:
        print("exslint: no .exsc files", file=sys.stderr)
        return 2
    for path in files:
        try:
            with open(path, "rb") as fh:
                src = fh.read().decode("utf-8")
        except (OSError, UnicodeDecodeError) as e:
            print(f"exslint: {path}: {e}", file=sys.stderr)
            status = 2
            continue
        findings.extend(lint_source(src, path, args.strict))
    if args.format == "json":
        print(json.dumps([f.obj() for f in findings], indent=2, ensure_ascii=False))
    else:
        for f in findings:
            print(f.text())
    if status:
        return 2
    return 1 if findings else 0


if __name__ == "__main__":
    sys.exit(main())
