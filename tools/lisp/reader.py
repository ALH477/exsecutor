#!/usr/bin/env python3
# tools/lisp/reader.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""S-expression reader for the Exsecutor Lisp frontend (.exsl)."""

from __future__ import annotations

from dataclasses import dataclass
from typing import List, Tuple, Union


@dataclass(frozen=True)
class Span:
    file: str
    line: int
    col: int

    def __str__(self) -> str:
        return f"{self.file}:{self.line}:{self.col}"


class ReadError(Exception):
    def __init__(self, message: str, span: Span):
        super().__init__(f"{span}: read error: {message}")
        self.message = message
        self.span = span


@dataclass(frozen=True)
class Sym:
    name: str
    span: Span

    def __repr__(self) -> str:
        return self.name


@dataclass(frozen=True)
class IntLit:
    raw: str
    value: int
    span: Span

    def __repr__(self) -> str:
        return self.raw


@dataclass(frozen=True)
class FloatLit:
    raw: str
    value: float
    span: Span

    def __repr__(self) -> str:
        return self.raw


@dataclass(frozen=True)
class StrLit:
    raw: str    # Inner literal text preserving Exsecutor escapes
    value: str  # Decoded string value for macro-time operations
    span: Span

    def __repr__(self) -> str:
        return f'"{self.raw}"'


@dataclass(frozen=True)
class SList:
    items: Tuple["Form", ...]
    span: Span

    def __repr__(self) -> str:
        return "(" + " ".join(repr(x) for x in self.items) + ")"


@dataclass(frozen=True)
class SVec:
    items: Tuple["Form", ...]
    span: Span

    def __repr__(self) -> str:
        return "[" + " ".join(repr(x) for x in self.items) + "]"


Form = Union[Sym, IntLit, FloatLit, StrLit, SList, SVec]


_DELIMS = set("()[]\";',` \t\r\n")


def format_form(form: Form) -> str:
    """Deterministic S-expression printer (used by --expand)."""
    if isinstance(form, Sym):
        return form.name
    if isinstance(form, IntLit):
        return form.raw
    if isinstance(form, FloatLit):
        return form.raw
    if isinstance(form, StrLit):
        return f'"{form.raw}"'
    if isinstance(form, SList):
        return "(" + " ".join(format_form(x) for x in form.items) + ")"
    if isinstance(form, SVec):
        return "[" + " ".join(format_form(x) for x in form.items) + "]"
    raise TypeError(f"unexpected form: {type(form)!r}")


def escape_exsc_string(s: str) -> str:
    """Encode a Python string into Exsecutor string-literal inner text."""
    out: List[str] = []
    for ch in s:
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif ch == "\r":
            out.append("\\r")
        elif ch == "\t":
            out.append("\\t")
        elif ch == "\0":
            out.append("\\0")
        else:
            out.append(ch)
    return "".join(out)


class _Reader:
    def __init__(self, text: str, filename: str):
        self.text = text
        self.filename = filename
        self.n = len(text)
        self.pos = 0
        self.line = 1
        self.col = 1

    def span(self) -> Span:
        return Span(self.filename, self.line, self.col)

    def peek(self, offset: int = 0) -> str:
        idx = self.pos + offset
        if idx >= self.n:
            return ""
        return self.text[idx]

    def advance(self) -> str:
        ch = self.text[self.pos]
        self.pos += 1
        if ch == "\n":
            self.line += 1
            self.col = 1
        else:
            self.col += 1
        return ch

    def skip_ws_and_comments(self) -> None:
        while self.pos < self.n:
            ch = self.text[self.pos]
            if ch in " \t\r\n":
                self.advance()
            elif ch == ";":
                while self.pos < self.n and self.text[self.pos] != "\n":
                    self.advance()
            else:
                break

    def read_all(self) -> List[Form]:
        forms: List[Form] = []
        while True:
            self.skip_ws_and_comments()
            if self.pos >= self.n:
                break
            forms.append(self.read_form())
        return forms

    def read_form(self) -> Form:
        self.skip_ws_and_comments()
        if self.pos >= self.n:
            raise ReadError("unexpected end of input", self.span())

        sp = self.span()
        ch = self.peek()

        if ch == "(":
            return self.read_seq("(", ")", SList)
        if ch == "[":
            return self.read_seq("[", "]", SVec)
        if ch in ")]":
            raise ReadError(f"unexpected closing delimiter '{ch}'", sp)
        if ch == '"':
            return self.read_string()
        if ch == "'":
            self.advance()
            inner = self.read_form()
            return SList((Sym("quote", sp), inner), sp)
        if ch == "`":
            self.advance()
            inner = self.read_form()
            return SList((Sym("quasiquote", sp), inner), sp)
        if ch == ",":
            self.advance()
            if self.peek() == "@":
                self.advance()
                inner = self.read_form()
                return SList((Sym("unquote-splicing", sp), inner), sp)
            inner = self.read_form()
            return SList((Sym("unquote", sp), inner), sp)

        return self.read_atom()

    def read_seq(self, open_ch: str, close_ch: str, cls):
        sp = self.span()
        self.advance()  # consume open_ch
        items: List[Form] = []
        while True:
            self.skip_ws_and_comments()
            if self.pos >= self.n:
                raise ReadError(f"unterminated '{open_ch}', expected '{close_ch}'", sp)
            if self.peek() == close_ch:
                self.advance()
                return cls(tuple(items), sp)
            items.append(self.read_form())

    def read_string(self) -> StrLit:
        sp = self.span()
        self.advance()  # consume opening '"'
        raw_chars: List[str] = []
        val_chars: List[str] = []
        while self.pos < self.n:
            ch = self.advance()
            if ch == '"':
                return StrLit("".join(raw_chars), "".join(val_chars), sp)
            if ch == "\\":
                if self.pos >= self.n:
                    raise ReadError("unterminated escape in string literal", sp)
                esc_sp = self.span()
                esc = self.advance()
                if esc == "n":
                    raw_chars.append("\\n")
                    val_chars.append("\n")
                elif esc == "r":
                    raw_chars.append("\\r")
                    val_chars.append("\r")
                elif esc == "t":
                    raw_chars.append("\\t")
                    val_chars.append("\t")
                elif esc == "\\":
                    raw_chars.append("\\\\")
                    val_chars.append("\\")
                elif esc == '"':
                    raw_chars.append('\\"')
                    val_chars.append('"')
                elif esc == "0":
                    raw_chars.append("\\0")
                    val_chars.append("\0")
                elif esc == "u":
                    if self.peek() != "{":
                        raise ReadError("expected '{' after \\u in string literal", esc_sp)
                    self.advance()  # '{'
                    hex_digits: List[str] = []
                    while self.pos < self.n and self.peek() != "}":
                        hd = self.advance()
                        if hd not in "0123456789abcdefABCDEF":
                            raise ReadError(f"invalid hex digit '{hd}' in \\u{{...}} escape", esc_sp)
                        hex_digits.append(hd)
                    if self.pos >= self.n or self.peek() != "}":
                        raise ReadError("unterminated \\u{...} escape", esc_sp)
                    self.advance()  # '}'
                    if not (1 <= len(hex_digits) <= 6):
                        raise ReadError("\\u{...} escape must have 1 to 6 hex digits", esc_sp)
                    cp = int("".join(hex_digits), 16)
                    if cp > 0x10FFFF or (0xD800 <= cp <= 0xDFFF):
                        raise ReadError(f"invalid Unicode scalar value U+{cp:X}", esc_sp)
                    raw_chars.append(f"\\u{{{''.join(hex_digits)}}}")
                    val_chars.append(chr(cp))
                else:
                    raise ReadError(f"unknown string escape '\\{esc}'", esc_sp)
            elif ch == "\n":
                # A raw newline inside a literal is normalised to the \\n escape so
                # the emitted .exsc never carries a raw line break inside a string.
                raw_chars.append("\\n")
                val_chars.append("\n")
            elif ch == "\r":
                raw_chars.append("\\r")
                val_chars.append("\r")
            elif (ord(ch) < 0x20 and ch != "\t") or ord(ch) == 0x7f:
                raise ReadError("raw control character in string literal", sp)
            else:
                raw_chars.append(ch)
                val_chars.append(ch)
        raise ReadError("unterminated string literal", sp)

    def read_atom(self) -> Form:
        sp = self.span()
        chars: List[str] = []
        while self.pos < self.n and self.text[self.pos] not in _DELIMS:
            chars.append(self.advance())
        tok = "".join(chars)
        return _parse_atom(tok, sp)


def _parse_atom(tok: str, sp: Span) -> Form:
    # Hex integer: 0x... or -0x...
    if tok.startswith(("0x", "0X", "-0x", "-0X")):
        sign = -1 if tok.startswith("-") else 1
        body = tok[3:] if sign < 0 else tok[2:]
        if body and all(c in "0123456789abcdefABCDEF" for c in body):
            return IntLit(tok, sign * int(body, 16), sp)
        raise ReadError(f"malformed hex integer literal '{tok}'", sp)

    # Decimal integer
    body = tok[1:] if tok.startswith("-") else tok
    if body and all(c in "0123456789" for c in body):
        return IntLit(tok, int(tok, 10), sp)

    # Float literal: digits.digits([eE][+-]?digits)? or digits[eE][+-]?digits
    if _looks_like_float(tok):
        try:
            fval = float(tok)
        except ValueError as exc:
            raise ReadError(f"malformed float literal '{tok}': {exc}", sp) from exc
        return FloatLit(tok, fval, sp)

    return Sym(tok, sp)


def _looks_like_float(tok: str) -> bool:
    s = tok[1:] if tok.startswith("-") else tok
    if not s or s[0] not in "0123456789":
        return False
    has_dot = "." in s
    has_exp = "e" in s or "E" in s
    if not (has_dot or has_exp):
        return False
    # Validate strict decimal float grammar
    i = 0
    n = len(s)
    while i < n and s[i] in "0123456789":
        i += 1
    if i == 0:
        return False
    if i < n and s[i] == ".":
        i += 1
        frac_start = i
        while i < n and s[i] in "0123456789":
            i += 1
        if i == frac_start:
            return False
    if i < n and s[i] in "eE":
        i += 1
        if i < n and s[i] in "+-":
            i += 1
        exp_start = i
        while i < n and s[i] in "0123456789":
            i += 1
        if i == exp_start:
            return False
    return i == n


def read_forms(text: str, filename: str = "<input>") -> List[Form]:
    return _Reader(text, filename).read_all()
