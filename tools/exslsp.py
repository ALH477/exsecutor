#!/usr/bin/env python3
# tools/exslsp.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""exslsp -- a zero-dependency Language Server Protocol server for Exsecutor.

Standard library only. Speaks JSON-RPC 2.0 with LSP "Content-Length" framing
over stdio, and changes nothing in the compiler: diagnostics come from the
real `exsc` binary, run as

    exsc aedifica --hospes TRIPLE --diagnostica json FILE

without `-o`, so only the front end and the checker run and no artifact is
written. Each JSON diagnostic carries "span": {"start", "len"} as BYTE
offsets into the UTF-8 source; those are converted to the client's position
encoding (UTF-16 by default, UTF-8 if the client offers it).

Supported requests: initialize, shutdown, textDocument/didOpen, didChange,
didSave, didClose, textDocument/documentSymbol, textDocument/hover,
textDocument/definition, textDocument/completion.

The vocabulary is the repository's own: the 31 reserved words of spec 8.4
(compiler/x86_64/lexer/keywords.inc), the capability atoms of
compiler/x86_64/ast/kinds.inc, and the primitive types of
compiler/x86_64/checker/types/prim.inc plus the bit-width integer types.
Declarations are `functio`, `structura`, `typus`, `interfacies`, `potestas`,
top-level `firma`/`mutabilis` bindings, and the functions of an `externus`
block and of an `interfacies` body.
"""

import argparse
import bisect
import json
import os
import shutil
import subprocess
import sys
import tempfile
import urllib.parse
import urllib.request

VERSION = "0.1.0"

# --- vocabulary ---------------------------------------------------------------

KEYWORDS = {
    "publica": ("declaration", "Marks a declaration as public. Public names are held to the morpheme table (spec 3); a public name that does not decompose is EXS-E0601."),
    "functio": ("declaration", "Declares a function: `functio nomen(p: T, ...) -> R [poscit ROW] { ... }`."),
    "structura": ("declaration", "Declares a product type: `structura Nomen { campus: T ... }`."),
    "typus": ("declaration", "Declares a type, including sum types: `typus modus = casus ordinata, casus arborea(mensura);`."),
    "interfacies": ("declaration", "Declares an interface, or an implementation: `interfacies I { ... }`, `interfacies I in S { ... }`."),
    "potestas": ("declaration", "Names a capability set: `potestas Hospes = { alloc, ambitus }`."),
    "externus": ("declaration", "Declares foreign functions: `externus(\"C\", abi: sysv_amd64) { functio ... }`.") ,
    "firma": ("binding", "Binds an immutable local: `firma x: T = e;`."),
    "mutabilis": ("binding", "Marks a binding or reference as mutable: `mutabilis x: T = e;`, `&mutabilis T`."),
    "poscit": ("capability", "Declares the capability row a function requires: `... -> mensura poscit sicut s`."),
    "sub": ("capability", "Binds a capability derived from another value: `sub ambitus = a;`."),
    "sicut": ("capability", "Conversion and capability-forwarding word: `x sicut f64`, `poscit sicut s` (the row travels with the value)."),
    "dyn": ("capability", "Trait object type: `dyn Path [<...>] [poscit {R}]`."),
    "redde": ("value flow", "Returns a value from a function: `redde e;`."),
    "apud": ("value flow", "Value-flow word (spec 8.4); also a type suffix in spec 8.6's `Type` grammar."),
    "refero": ("value flow", "Value-flow word (spec 8.4). `refero` and `refero_communis` are also primitive type names."),
    "si": ("condition", "Conditional: `si cond { ... }`."),
    "sin": ("condition", "Else-if branch of a conditional."),
    "aliter": ("condition", "Else branch: `... aliter { ... }`, or `aliter sin cond { ... }`."),
    "dum": ("iteration", "While loop: `dum cond { ... }`."),
    "per": ("iteration", "Counted loop: `per c in 0..40 { ... }`."),
    "quisque": ("iteration", "Iteration word (spec 8.4, iteration group)."),
    "in": ("iteration", "Separates the loop variable from its range: `per c in 0..40`."),
    "terminus": ("iteration", "Iteration word (spec 8.4, iteration group)."),
    "contrahe": ("reduction", "Reduction word (spec 8.4, reduction group)."),
    "forma": ("reduction", "Reduction word (spec 8.4, reduction group)."),
    "discerne": ("selection", "Selection on a sum type (spec 8.4, selection group)."),
    "casus": ("selection", "A case of a sum type or of a selection: `casus arborea(mensura)`.") ,
    "rumpe": ("jump", "Breaks out of the enclosing loop."),
    "perge": ("jump", "Continues with the next iteration of the enclosing loop."),
    "radix_quadrata": ("arithmetic", "Prefix square-root operator (spec 5.4). Reserved, not contextual, because a prefix operator cannot rely on operator position."),
}

CONTEXTUAL = {
    "lt": "Comparison (contextual operator word): less than.",
    "le": "Comparison (contextual operator word): less than or equal.",
    "gt": "Comparison (contextual operator word): greater than.",
    "ge": "Comparison (contextual operator word): greater than or equal.",
    "eq": "Comparison (contextual operator word): equal.",
    "ne": "Comparison (contextual operator word): not equal.",
    "et": "Logical conjunction (contextual operator word).",
    "vel": "Logical disjunction (contextual operator word).",
    "aut": "Bitwise exclusive or (contextual operator word); `^` is an exact alias.",
    "sursum": "Shift left (contextual operator word); `<<` is an exact alias.",
    "deorsum": "Shift right (contextual operator word); `>>` is an exact alias.",
    "residuum": "Remainder (contextual operator word); `%` is an exact alias.",
    "atque": "Bitwise and (contextual operator word).",
    "sive": "Bitwise or (contextual operator word); `|` is an exact alias.",
    "maior": "Byte order: big-endian (`u32:maior`).",
    "minor": "Byte order: little-endian.",
    "nativus": "Byte order: native.",
    "abi": "FFI: names the ABI in an `externus` block, e.g. `abi: sysv_amd64`.",
    "ordinata": "Reduction shape: ordered.",
    "arborea": "Reduction shape: tree.",
}

# compiler/x86_64/ast/kinds.inc ast_cap_names, ordinal order.
CAPABILITIES = {
    "Christus": "The root capability (spec 4.1, 4.7). A program's entry is `publica functio initium(m: Christus) -> u8`; every other capability is derived from this one value. It replaced the legacy name `Mundus`.",
    "alloc": "Capability atom: allocation.",
    "sermo": "Capability atom: `sermo` (spec 4.6).",
    "horologium": "Capability atom: clocks. Derived from `Christus` as `m.horologium()`.",
    "archivum": "Capability atom: the filesystem, reached only beneath a directory root (`Directorium.ad_radicem`).",
    "rete": "Capability atom: networking.",
    "fortuna": "Capability atom: randomness (CSPRNG).",
    "ambitus": "Capability atom: the process environment, including the standard streams (spec 4.6). Derived as `m.ambitus()`.",
    "Filum": "Capability atom: threads and concurrency.",
    "machina": "Capability atom: `machina` (spec 4.6).",
    "Crudum": "Capability atom: raw / unchecked access; raw pointers `*T` require `Crudum` (spec 5.3).",
    "nucleus": "Capability atom: the kernel host (ADR 0021).",
    "guardia": "Capability atom: LSM authority (ADR 0021).",
}

# compiler/x86_64/checker/types/prim.inc chk_ty_prim_names.
PRIM_TYPES = {
    "mensura": "Primitive type: the target's `usize`; its width is fixed by `--hospes` (64 on x86_64-linux, 32 on mips64-none-o64).",
    "textus": "Primitive type: UTF-8 text, a two-word view (pointer and byte length) over storage it does not own.",
    "octeti": "Primitive type: a view of raw bytes. Distinct from `textus`; no coercion.",
    "scalares": "Primitive type: a view of Unicode scalar values. Distinct from `textus`; no coercion.",
    "grapha": "Primitive type: a view of grapheme clusters. Distinct from `textus`; no coercion.",
    "unit": "Primitive type: the unit type.",
    "f32": "Primitive type: IEEE-754 binary32.",
    "f64": "Primitive type: IEEE-754 binary64.",
    "refero": "Primitive type: `refero`.",
    "refero_communis": "Primitive type: `refero_communis`.",
    "eventus": "Primitive type: a result, `eventus<T, E>`.",
    "acies": "Primitive type: a fixed-length array, `acies<T, N>`.",
}

PRELUDE = {
    "Scriptor": "Prelude type: a writer. `Scriptor.ad_exitum(a)` makes one for standard output from an `ambitus`.",
    "Lector": "Prelude type: a reader of standard input.",
    "Directorium": "Prelude type: a directory capability beneath which `archivum` paths resolve.",
    "Lectorium": "Prelude type: a file reader derived from a `Directorium`.",
    "Scriptorium": "Prelude type: a file writer derived from a `Directorium`.",
    "Horologium": "Prelude type: a monotonic clock.",
    "HorologiumMurale": "Prelude type: a wall clock.",
    "Auscultator": "Prelude type: a listening network socket.",
    "Connexio": "Prelude type: a network connection.",
    "Datagramma": "Prelude type: a datagram socket.",
    "Operarius": "Prelude type: a worker thread.",
    "Atomicus": "Prelude type: an atomic value.",
    "Claustrum": "Prelude type: a lock.",
    "Signum": "Prelude type: an event signal.",
    "Reactor": "Prelude type: an event reactor.",
}

for _w in (1, 2, 3, 4, 5, 6, 7, 8, 16, 24, 32, 40, 48, 56, 64):
    PRIM_TYPES["u%d" % _w] = "Bit-width type: unsigned %d-bit integer." % _w
    PRIM_TYPES["i%d" % _w] = "Bit-width type: signed %d-bit integer." % _w

DECL_KINDS = {
    "functio": 12,      # Function
    "structura": 23,    # Struct
    "typus": 5,         # Class (type declaration; sum types live here)
    "interfacies": 11,  # Interface
    "potestas": 11,
    "externus": 2,      # Module
    "firma": 14,        # Constant
    "mutabilis": 13,    # Variable
    "param": 13,
    "campus": 8,        # Field
    "casus": 22,        # EnumMember
}
COMPLETION_KIND = {"functio": 3, "structura": 22, "typus": 22, "interfacies": 8,
                   "potestas": 8, "externus": 9, "firma": 21, "mutabilis": 6,
                   "param": 6, "campus": 5, "casus": 20}

DECL_WORDS = ("functio", "structura", "typus", "interfacies", "potestas")


# --- source scanning ----------------------------------------------------------

class Tok:
    __slots__ = ("kind", "text", "start", "end")

    def __init__(self, kind, text, start, end):
        self.kind = kind  # 'id', 'str', 'p'
        self.text = text
        self.start = start
        self.end = end


def _is_ident_char(c):
    return c.isalnum() or c == "_"


def tokenize(src):
    """Tokenize Exsecutor source. Comments are dropped; each string literal is
    one token. Offsets are Python string indices."""
    toks = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c.isspace():
            i += 1
        elif src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j + 1
        elif c == '"':
            j = i + 1
            while j < n:
                if src[j] == "\\":
                    j += 2
                    continue
                if src[j] == '"':
                    j += 1
                    break
                j += 1
            toks.append(Tok("str", src[i:j], i, min(j, n)))
            i = j
        elif _is_ident_char(c):
            j = i + 1
            while j < n and _is_ident_char(src[j]):
                j += 1
            toks.append(Tok("id", src[i:j], i, j))
            i = j
        else:
            toks.append(Tok("p", c, i, i + 1))
            i += 1
    return toks


class Decl:
    def __init__(self, kind, name, name_start, name_end, start, container=None):
        self.kind = kind
        self.name = name
        self.name_start = name_start
        self.name_end = name_end
        self.start = start
        self.end = name_end
        self.container = container
        self.children = []
        self.signature = ""


def _is_p(t, chars):
    return t.kind == "p" and t.text in chars


def _match_forward(toks, i, open_ch, close_ch):
    depth = 0
    j = i
    while j < len(toks):
        t = toks[j]
        if _is_p(t, open_ch):
            depth += 1
        elif _is_p(t, close_ch):
            depth -= 1
            if depth == 0:
                return j
        j += 1
    return len(toks) - 1


def _decl_end(toks, i, limit=None):
    """Index of the last token of the declaration whose header ends before i.

    A declaration ends at its balanced `{ ... }` body, at a `;`, or just
    before the `}` that closes an enclosing block (an `externus` signature).
    """
    if limit is None:
        limit = len(toks)
    depth = 0
    j = i
    while j < limit:
        t = toks[j]
        if t.kind == "p":
            if t.text in "([":
                depth += 1
            elif t.text in ")]":
                if depth == 0:
                    return max(i - 1, j - 1)
                depth -= 1
            elif depth == 0 and t.text == "{":
                return min(_match_forward(toks, j, "{", "}"), limit - 1) if limit < len(toks) else _match_forward(toks, j, "{", "}")
            elif depth == 0 and t.text == ";":
                return j
            elif depth == 0 and t.text == "}":
                return max(i - 1, j - 1)
        j += 1
    return max(i - 1, limit - 1)


def _signature(src, start, end):
    text = src[start:end]
    brace = text.find("{")
    if brace >= 0:
        text = text[:brace]
    return " ".join(text.rstrip().rstrip(";").split())


def _brace_depth_zero(toks, i):
    depth = 0
    for t in toks[:i]:
        if _is_p(t, "{"):
            depth += 1
        elif _is_p(t, "}"):
            depth -= 1
    return depth == 0


def parse_declarations(src):
    """Return (top-level declarations with children, flat list of all)."""
    toks = tokenize(src)
    top, flat = [], []

    def add(d, parent):
        flat.append(d)
        (top if parent is None else parent.children).append(d)

    i, n = 0, len(toks)
    while i < n:
        t = toks[i]
        if t.kind != "id":
            i += 1
            continue
        k = i
        start = t.start
        if t.text == "publica" and k + 1 < n and toks[k + 1].kind == "id":
            k += 1
        word = toks[k].text
        if word in DECL_WORDS and k + 1 < n and toks[k + 1].kind == "id":
            name = toks[k + 1]
            d = Decl(word, name.text, name.start, name.end, start)
            last = _decl_end(toks, k + 2)
            d.end = max(toks[last].end, name.end)
            d.signature = _signature(src, start, d.end)
            add(d, None)
            if word == "functio":
                _params(toks, k + 2, last, d, add, src)
            elif word == "structura":
                _fields(toks, k + 2, last, d, add)
            elif word == "typus":
                _cases(toks, k + 2, last, d, add)
            elif word == "interfacies":
                _members(toks, k + 2, last, d, add, src)
            i = max(last + 1, k + 2)
            continue
        if word == "externus":
            j = k + 1
            while j < n and not _is_p(toks[j], "{") and not _is_p(toks[j], ";}"):
                j += 1
            if j < n and _is_p(toks[j], "{"):
                close = _match_forward(toks, j, "{", "}")
                d = Decl("externus", "externus", toks[k].start, toks[k].end, start)
                d.end = toks[close].end
                d.signature = _signature(src, start, toks[j].start)
                add(d, None)
                _members(toks, j, close, d, add, src)
                i = close + 1
                continue
        if word in ("firma", "mutabilis") and k + 1 < n and toks[k + 1].kind == "id" \
                and _brace_depth_zero(toks, i):
            name = toks[k + 1]
            d = Decl(word, name.text, name.start, name.end, start)
            last = _decl_end(toks, k + 2)
            d.end = max(toks[last].end, name.end)
            d.signature = _signature(src, start, d.end)
            add(d, None)
            i = max(last + 1, k + 2)
            continue
        i += 1
    return top, flat


def _params(toks, i, last, parent, add, src):
    j = i
    while j <= last and not _is_p(toks[j], "(;{"):
        j += 1
    if j > last or not _is_p(toks[j], "("):
        return
    close = min(_match_forward(toks, j, "(", ")"), last)
    depth = 0
    expect = True
    k = j + 1
    while k < close:
        t = toks[k]
        if t.kind == "p":
            if t.text in "([<":
                depth += 1
            elif t.text in ")]>":
                depth -= 1
            elif t.text == "," and depth == 0:
                expect = True
            k += 1
            continue
        if expect and t.kind == "id":
            expect = False
            if t.text == "mutabilis" and k + 1 < close and toks[k + 1].kind == "id":
                k += 1
                t = toks[k]
            if k + 1 < close and _is_p(toks[k + 1], ":"):
                m = k + 2
                dd = 0
                while m < close:
                    u = toks[m]
                    if u.kind == "p" and u.text in "([<":
                        dd += 1
                    elif u.kind == "p" and u.text in ")]>":
                        dd -= 1
                    elif u.kind == "p" and u.text == "," and dd == 0:
                        break
                    m += 1
                d = Decl("param", t.text, t.start, t.end, t.start, parent.name)
                ty = " ".join(src[toks[k + 1].end:toks[m - 1].end].split()) if m - 1 > k + 1 else ""
                d.signature = "%s: %s" % (t.text, ty)
                add(d, parent)
        k += 1


def _body_range(toks, i, last):
    j = i
    while j <= last and not _is_p(toks[j], "{;"):
        j += 1
    if j > last or not _is_p(toks[j], "{"):
        return None
    return j, min(_match_forward(toks, j, "{", "}"), last)


def _fields(toks, i, last, parent, add):
    r = _body_range(toks, i, last)
    if not r:
        return
    depth = 0
    for k in range(r[0] + 1, r[1]):
        t = toks[k]
        if t.kind == "p":
            if t.text in "([{":
                depth += 1
            elif t.text in ")]}":
                depth -= 1
            continue
        if depth == 0 and t.kind == "id" and k + 1 < r[1] and _is_p(toks[k + 1], ":"):
            prev = toks[k - 1]
            if prev.kind == "p" and prev.text in ":.<":
                continue
            if t.text == "publica":
                continue
            d = Decl("campus", t.text, t.start, t.end, t.start, parent.name)
            d.signature = "%s: %s" % (t.text, "")
            add(d, parent)


def _cases(toks, i, last, parent, add):
    for k in range(i, min(last, len(toks) - 1)):
        t = toks[k]
        if t.kind == "id" and t.text == "casus" and toks[k + 1].kind == "id":
            nm = toks[k + 1]
            add(Decl("casus", nm.text, nm.start, nm.end, t.start, parent.name), parent)


def _members(toks, i, last, parent, add, src):
    r = _body_range(toks, i, last)
    if not r:
        return
    k = r[0] + 1
    while k < r[1]:
        t = toks[k]
        kk = k + 1 if (t.kind == "id" and t.text == "publica") else k
        if kk + 1 < r[1] and toks[kk].kind == "id" and toks[kk].text == "functio" \
                and toks[kk + 1].kind == "id":
            nm = toks[kk + 1]
            d = Decl("functio", nm.text, nm.start, nm.end, t.start, parent.name)
            # An externus signature has no body and no `;`: it ends where the
            # next member starts, or at the block's closing brace.
            stop = r[1]
            depth = 0
            q = kk + 2
            while q < r[1]:
                u = toks[q]
                if u.kind == "p":
                    if u.text in "([{":
                        depth += 1
                    elif u.text in ")]}":
                        depth -= 1
                elif depth == 0 and u.kind == "id" and u.text in ("functio", "publica") \
                        and parent.kind == "externus":
                    stop = q
                    break
                q += 1
            end = min(_decl_end(toks, kk + 2, stop), stop - 1)
            d.end = max(toks[end].end, nm.end)
            d.signature = _signature(src, t.start, d.end)
            add(d, parent)
            _params(toks, kk + 2, end, d, add, src)
            k = end + 1
            continue
        k += 1


# --- positions ----------------------------------------------------------------

class Positions:
    """Maps Python string offsets to LSP positions in a chosen encoding."""

    def __init__(self, text, encoding="utf-16"):
        self.text = text
        self.encoding = encoding
        self.line_starts = [0]
        for idx, ch in enumerate(text):
            if ch == "\n":
                self.line_starts.append(idx + 1)
        width = []
        for ch in text:
            if encoding == "utf-8":
                width.append(len(ch.encode("utf-8")))
            elif encoding == "utf-32":
                width.append(1)
            else:
                width.append(2 if ord(ch) > 0xFFFF else 1)
        self.prefix = [0] * (len(text) + 1)
        acc = 0
        for idx, w in enumerate(width):
            self.prefix[idx] = acc
            acc += w
        self.prefix[len(text)] = acc

    def to_lsp(self, off):
        off = max(0, min(off, len(self.text)))
        line = bisect.bisect_right(self.line_starts, off) - 1
        ls = self.line_starts[line]
        return {"line": line, "character": self.prefix[off] - self.prefix[ls]}

    def from_lsp(self, pos):
        line = max(0, int(pos.get("line", 0)))
        ch = max(0, int(pos.get("character", 0)))
        if line >= len(self.line_starts):
            return len(self.text)
        start = self.line_starts[line]
        end = self.line_starts[line + 1] - 1 if line + 1 < len(self.line_starts) else len(self.text)
        off = start
        while off < end and self.prefix[off + 1] - self.prefix[start] <= ch:
            off += 1
        return off

    @staticmethod
    def byte_to_off(data, byte_off):
        byte_off = max(0, min(byte_off, len(data)))
        return len(data[:byte_off].decode("utf-8", "replace"))


def word_at(text, off):
    n = len(text)
    s = off
    while s > 0 and _is_ident_char(text[s - 1]):
        s -= 1
    e = off
    while e < n and _is_ident_char(text[e]):
        e += 1
    if s == e:
        return None
    return text[s:e], s, e


def uri_to_path(uri):
    if not uri or not uri.startswith("file:"):
        return None
    return urllib.request.url2pathname(urllib.parse.urlsplit(uri).path)


# --- diagnostics --------------------------------------------------------------

def find_exsc(explicit=None, roots=()):
    # An explicitly named compiler is authoritative: if it does not exist,
    # say so rather than silently running a different one.
    if explicit:
        if os.path.isfile(explicit) and os.access(explicit, os.X_OK):
            return os.path.abspath(explicit)
        return None
    env = os.environ.get("EXSC")
    if env:
        if os.path.isfile(env) and os.access(env, os.X_OK):
            return os.path.abspath(env)
        return None
    cands = []
    for r in roots:
        if r:
            cands.append(os.path.join(r, "build", "exsc"))
    here = os.path.dirname(os.path.abspath(__file__))
    cands.append(os.path.join(os.path.dirname(here), "build", "exsc"))
    cands.append(os.path.join(os.getcwd(), "build", "exsc"))
    for c in cands:
        if os.path.isfile(c) and os.access(c, os.X_OK):
            return os.path.abspath(c)
    return shutil.which("exsc")


def legacy_mundus(text, positions):
    out = []
    for t in tokenize(text):
        if t.kind == "id" and t.text == "Mundus":
            out.append({
                "range": {"start": positions.to_lsp(t.start), "end": positions.to_lsp(t.end)},
                "severity": 1,
                "code": "exslsp-mundus",
                "source": "exslsp",
                "message": "`Mundus` is the legacy root capability name; Exsecutor grants authority only through `Christus`. (exsc was not available to check this file.)",
            })
    return out


def run_exsc(exsc, text, path, hospes, timeout=30):
    """Run exsc on the document text. Returns (json diagnostics, problem)."""
    tmpdir = None
    data = text.encode("utf-8")
    try:
        same = False
        if path and os.path.isfile(path):
            try:
                with open(path, "rb") as f:
                    same = f.read() == data
            except OSError:
                same = False
        if same:
            target = os.path.abspath(path)
        else:
            tmpdir = tempfile.mkdtemp(prefix="exslsp-")
            base = os.path.basename(path) if path else "buffer.exsc"
            if not base.endswith(".exsc"):
                base += ".exsc"
            target = os.path.join(tmpdir, base)
            with open(target, "wb") as f:
                f.write(data)
        cmd = [exsc, "aedifica", "--hospes", hospes, "--diagnostica", "json", target]
        proc = subprocess.run(cmd, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              timeout=timeout)
    except (OSError, subprocess.TimeoutExpired) as exc:
        return [], "exsc failed to run: %s" % exc
    finally:
        if tmpdir:
            shutil.rmtree(tmpdir, ignore_errors=True)
    diags, other = [], []
    for line in proc.stderr.decode("utf-8", "replace").splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("{"):
            try:
                diags.append(json.loads(line))
                continue
            except ValueError:
                pass
        other.append(line)
    problem = None
    if proc.returncode not in (0, 1) or (proc.returncode == 1 and not diags):
        problem = "exsc exited %d%s" % (proc.returncode,
                                       (": " + " ".join(other)) if other else "")
    return diags, problem


def convert_diagnostics(raw, text, positions):
    data = text.encode("utf-8")
    out = []
    for d in raw:
        span = d.get("span") or {}
        if "start" in span:
            s_b = int(span.get("start", 0))
            e_b = s_b + max(int(span.get("len", 0)), 0)
            s = Positions.byte_to_off(data, s_b)
            e = Positions.byte_to_off(data, e_b)
        else:
            line = max(int(d.get("line", 1)) - 1, 0)
            col = max(int(d.get("col", 1)) - 1, 0)
            if line < len(positions.line_starts):
                ls = positions.line_starts[line]
                le = positions.line_starts[line + 1] - 1 if line + 1 < len(positions.line_starts) else len(text)
                lb = text[ls:le].encode("utf-8")
                s = ls + len(lb[:col].decode("utf-8", "replace"))
            else:
                s = len(text)
            e = s + 1
        if e <= s and s < len(text):
            e = s + 1
        msg = d.get("message") or ""
        if d.get("note"):
            msg += "\nnote: " + d["note"]
        sug = d.get("suggestion")
        if isinstance(sug, dict) and sug.get("text") is not None:
            msg += "\nsuggestion (%s): %s" % (sug.get("kind", ""),
                                          json.dumps(sug.get("text"), ensure_ascii=False))
        out.append({
            "range": {"start": positions.to_lsp(s), "end": positions.to_lsp(e)},
            "severity": 1,
            "code": d.get("code"),
            "source": "exsc",
            "message": msg,
        })
    return out


# --- server -------------------------------------------------------------------

class Document:
    def __init__(self, uri, text, version=None):
        self.uri = uri
        self.text = text
        self.version = version


def read_message(stream):
    """Read one Content-Length framed JSON-RPC message; None at EOF."""
    headers = {}
    saw_header = False
    while True:
        line = stream.readline()
        if not line:
            return None
        if line in (b"\r\n", b"\n"):
            if saw_header:
                break
            continue
        saw_header = True
        if b":" in line:
            k, v = line.split(b":", 1)
            headers[k.strip().lower()] = v.strip()
    if b"content-length" not in headers:
        raise ValueError("missing Content-Length")
    length = int(headers[b"content-length"])
    body = b""
    while len(body) < length:
        chunk = stream.read(length - len(body))
        if not chunk:
            return None
        body += chunk
    return json.loads(body.decode("utf-8"))


def encode_message(msg):
    body = json.dumps(msg, ensure_ascii=False).encode("utf-8")
    return b"Content-Length: %d\r\n\r\n" % len(body) + body


class Server:
    def __init__(self, stdin, stdout, exsc=None, hospes="x86_64-linux"):
        self.stdin = stdin
        self.stdout = stdout
        self.exsc_arg = exsc
        self.hospes = hospes
        self.docs = {}
        self.shutdown_requested = False
        self.encoding = "utf-16"
        self.roots = []
        self.hierarchical = False
        self.exsc = None
        self.exsc_searched = False

    def send(self, msg):
        self.stdout.write(encode_message(msg))
        self.stdout.flush()

    def respond(self, id_, result):
        self.send({"jsonrpc": "2.0", "id": id_, "result": result})

    def error(self, id_, code, message):
        self.send({"jsonrpc": "2.0", "id": id_, "error": {"code": code, "message": message}})

    def notify(self, method, params):
        self.send({"jsonrpc": "2.0", "method": method, "params": params})

    def serve(self):
        while True:
            try:
                msg = read_message(self.stdin)
            except (ValueError, UnicodeDecodeError):
                self.error(None, -32700, "parse error")
                continue
            if msg is None:
                return 0 if self.shutdown_requested else 1
            done = self.dispatch(msg)
            if done is not None:
                return done

    def dispatch(self, msg):
        method = msg.get("method")
        id_ = msg.get("id")
        params = msg.get("params") or {}
        is_request = "id" in msg
        try:
            if method == "initialize":
                self.respond(id_, self.on_initialize(params))
            elif method == "initialized":
                pass
            elif method == "shutdown":
                self.shutdown_requested = True
                self.respond(id_, None)
            elif method == "exit":
                return 0 if self.shutdown_requested else 1
            elif method == "textDocument/didOpen":
                td = params["textDocument"]
                self.docs[td["uri"]] = Document(td["uri"], td.get("text", ""), td.get("version"))
                self.publish(td["uri"])
            elif method == "textDocument/didChange":
                self.on_change(params)
            elif method == "textDocument/didSave":
                td = params["textDocument"]
                if params.get("text") is not None and td["uri"] in self.docs:
                    self.docs[td["uri"]].text = params["text"]
                self.publish(td["uri"])
            elif method == "textDocument/didClose":
                uri = params["textDocument"]["uri"]
                self.docs.pop(uri, None)
                self.notify("textDocument/publishDiagnostics", {"uri": uri, "diagnostics": []})
            elif method == "textDocument/documentSymbol":
                self.respond(id_, self.document_symbols(params))
            elif method == "textDocument/hover":
                self.respond(id_, self.hover(params))
            elif method == "textDocument/definition":
                self.respond(id_, self.definition(params))
            elif method == "textDocument/completion":
                self.respond(id_, self.completion(params))
            elif is_request:
                self.error(id_, -32601, "method not found: %s" % method)
        except Exception as exc:  # one bad request must not kill the server
            if is_request:
                self.error(id_, -32603, "internal error: %s" % exc)
        return None

    def on_initialize(self, params):
        caps = params.get("capabilities") or {}
        offered = (caps.get("general") or {}).get("positionEncodings") or []
        self.encoding = "utf-8" if "utf-8" in offered else "utf-16"
        self.hierarchical = bool(((caps.get("textDocument") or {}).get("documentSymbol") or {})
                                 .get("hierarchicalDocumentSymbolSupport"))
        roots = []
        for f in params.get("workspaceFolders") or []:
            p = uri_to_path(f.get("uri"))
            if p:
                roots.append(p)
        if params.get("rootUri"):
            p = uri_to_path(params["rootUri"])
            if p:
                roots.append(p)
        elif params.get("rootPath"):
            roots.append(params["rootPath"])
        self.roots = roots
        opts = params.get("initializationOptions") or {}
        if isinstance(opts, dict):
            if opts.get("exsc"):
                self.exsc_arg = opts["exsc"]
            if opts.get("hospes"):
                self.hospes = opts["hospes"]
        self.exsc = find_exsc(self.exsc_arg, self.roots)
        self.exsc_searched = True
        return {
            "capabilities": {
                "positionEncoding": self.encoding,
                "textDocumentSync": {"openClose": True, "change": 1,
                                     "save": {"includeText": True}},
                "documentSymbolProvider": True,
                "hoverProvider": True,
                "definitionProvider": True,
                "completionProvider": {"resolveProvider": False},
            },
            "serverInfo": {"name": "exslsp", "version": VERSION},
        }

    def on_change(self, params):
        uri = params["textDocument"]["uri"]
        doc = self.docs.get(uri)
        if doc is None:
            doc = self.docs[uri] = Document(uri, "")
        for ch in params.get("contentChanges") or []:
            if ch.get("range") is not None:
                pos = Positions(doc.text, self.encoding)
                s = pos.from_lsp(ch["range"]["start"])
                e = pos.from_lsp(ch["range"]["end"])
                doc.text = doc.text[:s] + ch.get("text", "") + doc.text[e:]
            else:
                doc.text = ch.get("text", "")
        doc.version = params["textDocument"].get("version", doc.version)
        self.publish(uri)

    def publish(self, uri):
        doc = self.docs.get(uri)
        if doc is None:
            return
        positions = Positions(doc.text, self.encoding)
        if not self.exsc_searched or self.exsc is None:
            self.exsc = find_exsc(self.exsc_arg, self.roots)
            self.exsc_searched = True
        diags = []
        if self.exsc:
            raw, problem = run_exsc(self.exsc, doc.text, uri_to_path(uri), self.hospes)
            diags = convert_diagnostics(raw, doc.text, positions)
            if problem:
                diags.append({
                    "range": {"start": {"line": 0, "character": 0},
                              "end": {"line": 0, "character": 0}},
                    "severity": 2, "source": "exslsp", "message": problem,
                })
        else:
            diags = legacy_mundus(doc.text, positions)
            diags.append({
                "range": {"start": {"line": 0, "character": 0},
                          "end": {"line": 0, "character": 0}},
                "severity": 2, "source": "exslsp",
                "message": "exsc not found (looked at --exsc, $EXSC, build/exsc, PATH); compiler diagnostics are unavailable.",
            })
        params = {"uri": uri, "diagnostics": diags}
        if doc.version is not None:
            params["version"] = doc.version
        self.notify("textDocument/publishDiagnostics", params)

    def _doc(self, params):
        return self.docs.get(params["textDocument"]["uri"])

    def document_symbols(self, params):
        doc = self._doc(params)
        if doc is None:
            return []
        pos = Positions(doc.text, self.encoding)
        top, flat = parse_declarations(doc.text)

        def rng(a, b):
            return {"start": pos.to_lsp(a), "end": pos.to_lsp(max(a, b))}

        if self.hierarchical:
            def conv(d):
                item = {
                    "name": d.name,
                    "kind": DECL_KINDS.get(d.kind, 13),
                    "detail": d.signature or d.kind,
                    "range": rng(d.start, d.end),
                    "selectionRange": rng(d.name_start, d.name_end),
                }
                if d.children:
                    item["children"] = [conv(c) for c in d.children]
                return item
            return [conv(d) for d in top]
        out = []
        for d in flat:
            item = {
                "name": d.name,
                "kind": DECL_KINDS.get(d.kind, 13),
                "location": {"uri": doc.uri, "range": rng(d.name_start, d.name_end)},
            }
            if d.container:
                item["containerName"] = d.container
            out.append(item)
        return out

    @staticmethod
    def lookup(word):
        if word in KEYWORDS:
            group, text = KEYWORDS[word]
            return "**%s** -- reserved keyword (%s)\n\n%s" % (word, group, text)
        if word in CAPABILITIES:
            return "**%s** -- capability atom\n\n%s" % (word, CAPABILITIES[word])
        if word in PRIM_TYPES:
            return "**%s** -- primitive type\n\n%s" % (word, PRIM_TYPES[word])
        if word in PRELUDE:
            return "**%s** -- prelude\n\n%s" % (word, PRELUDE[word])
        if word in CONTEXTUAL:
            return "**%s** -- contextual word\n\n%s" % (word, CONTEXTUAL[word])
        if word == "Mundus":
            return "**Mundus** -- legacy name\n\nRemoved as the root capability; use `Christus`."
        return None

    def hover(self, params):
        doc = self._doc(params)
        if doc is None:
            return None
        pos = Positions(doc.text, self.encoding)
        w = word_at(doc.text, pos.from_lsp(params["position"]))
        if not w:
            return None
        word, s, e = w
        parts = []
        _, flat = parse_declarations(doc.text)
        syms = [d for d in flat if d.name == word]
        labels = {"param": "parameter", "campus": "field", "casus": "case"}
        for d in syms[:3]:
            label = labels.get(d.kind, d.kind)
            parts.append("```exsecutor\n%s\n```\n(%s%s)" % (
                d.signature or d.name, label,
                (", in `%s`" % d.container) if d.container else ""))
        vocab = self.lookup(word)
        if vocab:
            parts.append(vocab)
        if not parts:
            return None
        return {
            "contents": {"kind": "markdown", "value": "\n\n---\n\n".join(parts)},
            "range": {"start": pos.to_lsp(s), "end": pos.to_lsp(e)},
        }

    def definition(self, params):
        doc = self._doc(params)
        if doc is None:
            return None
        pos = Positions(doc.text, self.encoding)
        w = word_at(doc.text, pos.from_lsp(params["position"]))
        if not w:
            return None
        _, flat = parse_declarations(doc.text)
        same = [d for d in flat if d.name == w[0]]
        cands = [d for d in same if d.kind != "param"] + [d for d in same if d.kind == "param"]
        return [{
            "uri": doc.uri,
            "range": {"start": pos.to_lsp(d.name_start), "end": pos.to_lsp(d.name_end)},
        } for d in cands]

    def completion(self, params):
        doc = self._doc(params)
        items, seen = [], set()

        def add(label, kind, detail):
            if label in seen:
                return
            seen.add(label)
            items.append({"label": label, "kind": kind, "detail": detail})

        if doc is not None:
            _, flat = parse_declarations(doc.text)
            for d in flat:
                add(d.name, COMPLETION_KIND.get(d.kind, 6), d.signature or d.kind)
        for k, (group, _) in KEYWORDS.items():
            add(k, 14, "keyword (%s)" % group)
        for k in CAPABILITIES:
            add(k, 21, "capability atom")
        for k in PRIM_TYPES:
            add(k, 22, "primitive type")
        for k in PRELUDE:
            add(k, 7, "prelude type")
        for k in CONTEXTUAL:
            add(k, 14, "contextual word")
        return {"isIncomplete": False, "items": items}


def main(argv=None):
    ap = argparse.ArgumentParser(description="Exsecutor language server (stdio).")
    ap.add_argument("--exsc", help="path to the exsc binary (default: $EXSC, build/exsc, PATH)")
    ap.add_argument("--hospes", default="x86_64-linux",
                    help="target triple passed to exsc aedifica --hospes (default: x86_64-linux)")
    ap.add_argument("--stdio", action="store_true", help="accepted for clients that pass it")
    ap.add_argument("--version", action="version", version="exslsp " + VERSION)
    args = ap.parse_args(argv)
    srv = Server(sys.stdin.buffer, sys.stdout.buffer, args.exsc, args.hospes)
    return srv.serve()


if __name__ == "__main__":
    sys.exit(main())
