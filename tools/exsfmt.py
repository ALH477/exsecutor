#!/usr/bin/env python3
# tools/exsfmt.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""exsfmt -- a deterministic formatter for Exsecutor (.exsc) source.

A separate, zero-dependency Python 3 tool: exsc itself is not touched, and
its forma subcommand stays the stub it is in v0.4.0.

What it changes, and nothing else:

  * CRLF and lone CR become LF.  Spec section 8.1: "LF only. CRLF is
    EXS-E0106. The formatter converts; the compiler does not."
  * Leading tabs become four spaces each.
  * The indentation of a line that opens a statement or declaration becomes
    four spaces per enclosing { } block (plus four more when that line is
    inside an unclosed ( or [).  Continuation lines keep their own offset
    from the line that began the statement, so hand-aligned tables, wrapped
    signatures and wrapped expressions keep their alignment.
  * A single-line { ... } block gets one space inside each brace
    (si n eq 0 {redde 1;} becomes si n eq 0 { redde 1; }), a { that follows
    a word, ), ] or > gets a space before it, and a } followed by a word
    gets a space after it (}aliter { becomes } aliter {).
  * Trailing spaces and tabs are removed, except on lines that end inside a
    multi-line string literal, whose bytes are its value.
  * A missing final newline is added.

Everything else -- comments, string literals and their escape sequences,
operators, the author's line breaks and the spacing between tokens on a line
-- is copied byte for byte.  The token sequence of the output is checked
against the token sequence of the input before anything is written, so
formatting cannot change what a program means.

Usage:
  exsfmt.py FILE...            rewrite each file in place
  exsfmt.py --check FILE...    list files that would change; exit 1 if any
  exsfmt.py --diff FILE...     print unified diffs; exit 1 if any
  exsfmt.py -                  format standard input to standard output
Directories are searched recursively for *.exsc.
"""

from __future__ import annotations

import argparse
import difflib
import os
import sys
from typing import Dict, List, Optional, Tuple

# Two-character punctuators first (maximal munch, as compiler/x86_64/lexer/lex.inc).
_PUNCT2 = ("..", "->", "-%", "-|", "+%", "+|", "<<", ">>")
_PUNCT1 = set("&*:.?<>-+/%|^}{()[],;=")

OPENERS = {"(", "["}
CLOSERS = {")": "(", "]": "["}


class Tok:
    __slots__ = ("kind", "text", "start", "end")

    def __init__(self, kind: str, text: str, start: int, end: int) -> None:
        self.kind = kind  # word, number, string, comment, annot, punct, other
        self.text = text
        self.start = start
        self.end = end


def _is_digit(c: str) -> bool:
    return "0" <= c <= "9"


def _is_hex(c: str) -> bool:
    return _is_digit(c) or "a" <= c <= "f" or "A" <= c <= "F"


def _is_ident_start(c: str) -> bool:
    return c == "_" or c.isalpha() or ord(c) >= 0x80


def _is_ident_continue(c: str) -> bool:
    return c == "_" or c.isalnum() or ord(c) >= 0x80


def normalize_newlines(src: str) -> str:
    """CRLF and lone CR -> LF (spec section 8.1: the formatter converts)."""
    return src.replace("\r\n", "\n").replace("\r", "\n")


def tokenize(src: str) -> List[Tok]:
    """Split source into tokens, dropping whitespace.  Never fails: a
    character the compiler's lexer would reject becomes an 'other' token and
    is preserved."""
    toks: List[Tok] = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c in " \t\n\f\v":
            i += 1
            continue
        start = i
        if c == "/" and i + 1 < n and src[i + 1] == "/":
            j = src.find("\n", i)
            if j < 0:
                j = n
            toks.append(Tok("comment", src[i:j], i, j))
            i = j
            continue
        if c == '"':
            i += 1
            while i < n:
                d = src[i]
                if d == "\\":
                    # A backslash escapes the next character for delimiting;
                    # a \u{...} escape holds no quote, so skipping one
                    # character is exact for finding the end of the literal.
                    i += 2
                    continue
                if d == '"':
                    i += 1
                    break
                i += 1
            i = min(i, n)
            toks.append(Tok("string", src[start:i], start, i))
            continue
        if c == "@":
            i += 1
            while i < n and _is_ident_continue(src[i]):
                i += 1
            toks.append(Tok("annot", src[start:i], start, i))
            continue
        if _is_digit(c):
            if c == "0" and i + 2 < n and src[i + 1] == "x" and _is_hex(src[i + 2]):
                i += 2
                while i < n and _is_hex(src[i]):
                    i += 1
            else:
                while i < n and _is_digit(src[i]):
                    i += 1
                if i + 1 < n and src[i] == "." and _is_digit(src[i + 1]):
                    i += 2
                    while i < n and _is_digit(src[i]):
                        i += 1
                if i < n and src[i] == "e":
                    j = i + 1
                    if j < n and src[j] in "+-":
                        j += 1
                    if j < n and _is_digit(src[j]):
                        i = j
                        while i < n and _is_digit(src[i]):
                            i += 1
            toks.append(Tok("number", src[start:i], start, i))
            continue
        if _is_ident_start(c):
            i += 1
            while i < n and _is_ident_continue(src[i]):
                i += 1
            toks.append(Tok("word", src[start:i], start, i))
            continue
        if src[i:i + 2] in _PUNCT2:
            toks.append(Tok("punct", src[i:i + 2], i, i + 2))
            i += 2
            continue
        if c in _PUNCT1 or c == "/":
            toks.append(Tok("punct", c, i, i + 1))
            i += 1
            continue
        toks.append(Tok("other", c, i, i + 1))
        i += 1
    return toks


def token_signature(src: str) -> List[Tuple[str, str]]:
    """The token sequence, for checking that formatting preserved it."""
    return [(t.kind, t.text) for t in tokenize(normalize_newlines(src))]


def _line_starts(src: str) -> List[int]:
    starts = [0]
    p = src.find("\n")
    while p >= 0:
        starts.append(p + 1)
        p = src.find("\n", p + 1)
    return starts


def _line_of(starts: List[int], off: int) -> int:
    lo, hi = 0, len(starts) - 1
    while lo < hi:
        mid = (lo + hi + 1) // 2
        if starts[mid] <= off:
            lo = mid
        else:
            hi = mid - 1
    return lo


def _width(ws: str) -> int:
    return sum(4 if ch == "\t" else 1 for ch in ws)


def _is_punct(t: Optional[Tok], *texts: str) -> bool:
    return t is not None and t.kind == "punct" and t.text in texts


def _brace_pairs_on_line(line_toks: List[Tok], starts: List[int]) -> Tuple[set, set]:
    """Indices (within line_toks) of { and } whose partner is on the same line."""
    opens: set = set()
    closes: set = set()
    stack: List[int] = []
    for idx, t in enumerate(line_toks):
        if _is_punct(t, "{"):
            stack.append(idx)
        elif _is_punct(t, "}") and stack:
            o = stack.pop()
            opens.add(o)
            closes.add(idx)
    del starts
    return opens, closes


def _respaces(line_toks: List[Tok], gaps: List[str]) -> List[str]:
    """Return the gap before each token, adjusted by the brace rules.
    gaps[k] is the whitespace between line_toks[k-1] and line_toks[k]
    (gaps[0] is unused)."""
    opens, closes = _brace_pairs_on_line(line_toks, [])
    out = list(gaps)
    for k in range(1, len(line_toks)):
        prev, cur = line_toks[k - 1], line_toks[k]
        if k in closes or (k - 1) in opens:
            out[k] = " "
        elif _is_punct(cur, "{") and (
            prev.kind in ("word", "number", "string") or _is_punct(prev, ")", "]", ">")
        ):
            if out[k] == "":
                out[k] = " "
        elif _is_punct(prev, "}") and (cur.kind == "word" or _is_punct(cur, "{")):
            if out[k] == "":
                out[k] = " "
    return out


def format_source(src: str) -> str:
    src = normalize_newlines(src)
    if src == "":
        return ""
    toks = tokenize(src)
    starts = _line_starts(src)
    nlines = len(starts)

    def line_end(li: int) -> int:
        return starts[li + 1] - 1 if li + 1 < nlines else len(src)

    # Lines that begin inside a multi-line string literal are its value.
    inside_start = [False] * nlines
    ends_inside = [False] * nlines
    for t in toks:
        if t.kind == "string" and "\n" in t.text:
            a = _line_of(starts, t.start)
            b = _line_of(starts, t.end - 1)
            for li in range(a + 1, b + 1):
                inside_start[li] = True
            for li in range(a, b):
                ends_inside[li] = True

    toks_by_line: Dict[int, List[Tok]] = {}
    for t in toks:
        toks_by_line.setdefault(_line_of(starts, t.start), []).append(t)

    out: List[str] = []
    brace = 0
    brackets: List[str] = []
    prev_continues = False
    anchor_old = 0
    anchor_new = 0

    def advance(t: Tok, continues: bool) -> bool:
        nonlocal brace
        if _is_punct(t, "{"):
            brace += 1
        elif _is_punct(t, "}"):
            brace = max(brace - 1, 0)
        elif t.kind == "punct" and t.text in OPENERS:
            brackets.append(t.text)
        elif t.kind == "punct" and t.text in CLOSERS:
            if brackets and brackets[-1] == CLOSERS[t.text]:
                brackets.pop()
        if t.kind == "comment":
            return continues
        return not _is_punct(t, ";", "{", "}")

    for li in range(nlines):
        ls, le = starts[li], line_end(li)
        raw = src[ls:le]
        ltoks = toks_by_line.get(li, [])
        if li == nlines - 1 and raw == "" and src.endswith("\n"):
            break  # the empty piece after the final newline

        if inside_start[li]:
            out.append(raw)
            for t in ltoks:
                prev_continues = advance(t, prev_continues)
            continue

        k = 0
        while k < len(raw) and raw[k] in " \t":
            k += 1
        if k == len(raw):
            out.append("")  # blank (or whitespace-only) line
            continue

        old_w = _width(raw[:k])
        first = ltoks[0] if ltoks else None
        starts_close = _is_punct(first, "}")
        is_cont = prev_continues and not starts_close

        if not is_cont:
            lead_close = 0
            for t in ltoks:
                if _is_punct(t, "}"):
                    lead_close += 1
                else:
                    break
            level = max(brace - lead_close, 0)
            new_w = 4 * level
            if first is not None and first.kind == "comment":
                # A comment-only line keeps its own indentation (tabs
                # expanded), so aligned comment columns and comments that
                # continue a trailing comment stay where the author put them.
                new_w = old_w
            anchor_old, anchor_new = old_w, new_w
        else:
            new_w = max(old_w + (anchor_new - anchor_old), 0)

        # Rebuild the content: tokens beginning on this line, with the
        # whitespace that preceded each of them.
        pieces: List[str] = []
        if ltoks:
            gaps: List[str] = [""]
            cursor = ls + k
            ok = True
            for t in ltoks:
                if t.start < cursor:
                    ok = False
                    break
                gaps.append(src[cursor:t.start])
                cursor = t.end
            if ok:
                gaps = gaps[1:]
                gaps = _respaces(ltoks, ["", *gaps][1:] if gaps else [])
                for idx, t in enumerate(ltoks):
                    pieces.append(gaps[idx] if idx > 0 else "")
                    # A multi-line string is emitted only up to the end of
                    # this line; its later lines are copied verbatim.
                    pieces.append(t.text if t.end <= le else src[t.start:le])
                    if t.kind == "string" and "\n" in t.text:
                        # copy the rest of the literal verbatim
                        pass
                content = "".join(pieces)
                last = ltoks[-1]
                if last.end > le:
                    # multi-line string starting on this line: its text is
                    # already included whole; the following lines are copied
                    # verbatim by inside_start.
                    pass
                else:
                    tail = src[cursor:le]
                    if not ends_inside[li]:
                        tail = tail.rstrip(" \t")
                    content += tail
            else:
                content = raw[k:]
        else:
            content = raw[k:]
            if not ends_inside[li]:
                content = content.rstrip(" \t")

        if not ends_inside[li]:
            # a trailing comment's trailing whitespace
            content = content.rstrip(" \t") if not _content_ends_in_string(ltoks, le) else content
        out.append(" " * new_w + content)

        for t in ltoks:
            prev_continues = advance(t, prev_continues)

    text = "\n".join(out)
    if not text.endswith("\n"):
        text += "\n"
    return text


def _content_ends_in_string(ltoks: List[Tok], le: int) -> bool:
    return bool(ltoks) and ltoks[-1].kind == "string" and ltoks[-1].end > le


def iter_files(paths: List[str]) -> List[str]:
    files: List[str] = []
    for p in paths:
        if os.path.isdir(p):
            for root, dirs, names in os.walk(p):
                dirs.sort()
                for nm in sorted(names):
                    if nm.endswith(".exsc"):
                        files.append(os.path.join(root, nm))
        else:
            files.append(p)
    return files


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(
        prog="exsfmt",
        description="Deterministic formatter for Exsecutor (.exsc) source.")
    mode = ap.add_mutually_exclusive_group()
    mode.add_argument("--check", action="store_true",
                      help="do not write; list files that would change, exit 1 if any")
    mode.add_argument("--diff", action="store_true",
                      help="do not write; print unified diffs, exit 1 if any")
    ap.add_argument("paths", nargs="+", metavar="FILE",
                    help=".exsc files or directories, or - for stdin")
    args = ap.parse_args(argv)

    if args.paths == ["-"]:
        data = sys.stdin.buffer.read().decode("utf-8")
        sys.stdout.buffer.write(format_source(data).encode("utf-8"))
        return 0

    changed = 0
    status = 0
    for path in iter_files(args.paths):
        try:
            with open(path, "rb") as fh:
                src = fh.read().decode("utf-8")
        except (OSError, UnicodeDecodeError) as e:
            print(f"exsfmt: {path}: {e}", file=sys.stderr)
            status = 2
            continue
        new = format_source(src)
        if token_signature(new) != token_signature(src):
            print(f"exsfmt: {path}: internal error: token sequence would change; not written",
                  file=sys.stderr)
            status = 2
            continue
        if new == src:
            continue
        changed += 1
        if args.check:
            print(f"would reformat {path}")
        elif args.diff:
            sys.stdout.writelines(difflib.unified_diff(
                src.splitlines(True), new.splitlines(True),
                fromfile=path, tofile=path + " (formatted)"))
        else:
            with open(path, "wb") as fh:
                fh.write(new.encode("utf-8"))
            print(f"formatted {path}")
    if status == 2:
        return 2
    if (args.check or args.diff) and changed:
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
