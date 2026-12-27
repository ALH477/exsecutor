#!/usr/bin/env python3
# tools/lisp/dictionary.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Strict, bijective, explicit-locale dictionary system for Exsecutor Lisp (.exsl).

Design invariants:
  - Explicit locale only: NEVER reads LANG, LC_ALL, LC_MESSAGES, or OS locale.
  - Complete & bijective: every canonical entry in CANONICAL_SCHEMA must be
    mapped 1-to-1 to a globally unique surface token (zero missing keys, zero
    extra keys, zero collisions within or across categories).
  - Lexical & Unicode hygiene: UTF-8 without BOM, LF-only, NFC-normalized,
    zero NUL/C0/C1/BiDi/invisible format chars, zero Lisp delimiters or
    comment/injection tokens, and UTS #39 single-script enforcement per token.
  - Strict foreign-token rejection: when compiling under a language dictionary,
    foreign canonical keywords that have a different spelling in the active
    dictionary are rejected rather than silently accepted.
  - Canonical drift verification: cross-checks CANONICAL_SCHEMA against
    emitter.py and stdlib.exsl so compiler/frontend additions cannot drift.
"""

from __future__ import annotations

import json
import os
import re
import unicodedata
from dataclasses import dataclass
from typing import Any, Dict, FrozenSet, List, Mapping, Optional, Sequence, Set, Tuple

from reader import FloatLit, Form, IntLit, SList, SVec, Span, StrLit, Sym, read_forms

# ---------------------------------------------------------------------------
# Constants & limits
# ---------------------------------------------------------------------------

SCHEMA_VERSION = 1
MAX_DICT_BYTES = 262_144  # 256 KiB cap against memory/DoS payloads
MAX_JSON_DEPTH = 16
MAX_TOKEN_LEN = 64

_HERE = os.path.dirname(os.path.realpath(__file__))
DICTS_DIR = os.path.join(_HERE, "dicts")

# Strict ASCII BCP-47 language slug (blocks path traversal, NUL, spaces, etc.).
_LANG_TAG_RE = re.compile(r"^[a-z]{2,3}(?:-[A-Za-z0-9]{2,8})*$")

# Explicit BiDi controls / isolates (Trojan Source / CVE-2021-42574).
_BIDI_CODEPOINTS: FrozenSet[int] = frozenset({
    0x061C,  # ARABIC LETTER MARK
    0x200E,  # LEFT-TO-RIGHT MARK
    0x200F,  # RIGHT-TO-LEFT MARK
    0x202A,  # LEFT-TO-RIGHT EMBEDDING
    0x202B,  # RIGHT-TO-LEFT EMBEDDING
    0x202C,  # POP DIRECTIONAL FORMATTING
    0x202D,  # LEFT-TO-RIGHT OVERRIDE
    0x202E,  # RIGHT-TO-LEFT OVERRIDE
    0x2066,  # LEFT-TO-RIGHT ISOLATE
    0x2067,  # RIGHT-TO-LEFT ISOLATE
    0x2068,  # FIRST STRONG ISOLATE
    0x2069,  # POP DIRECTIONAL ISOLATE
})

# Characters that can never appear in a dictionary surface token.
_FORBIDDEN_CHARS: FrozenSet[str] = frozenset("()[]\";',`\\")

# Reserved universal Lisp punctuation that dictionaries may not claim.
_RESERVED_PUNCT: FrozenSet[str] = frozenset({
    ".", "->", "'", "`", ",", ",@",
    "+", "+%", "+|", "-", "-%", "-|", "*", "/", "%",
    "<", "<=", ">", ">=", "==", "=", "!=",
    "&", "|", "^", "<<", ">>", "+=", "-=",
})

# ---------------------------------------------------------------------------
# Canonical Schema (single source of truth for all translatable Lisp tokens)
# ---------------------------------------------------------------------------

CANONICAL_SCHEMA: Dict[str, Tuple[str, ...]] = {
    "declarations": (
        "pub",
        "fn",
        "fn-sig",
        "struct",
        "type",
        "enum",
        "interface",
        "impl",
        "cap-set",
        "extern",
        "const",
        "requires",
        "annotate",
    ),
    "statements": (
        "let",
        "let-mut",
        "let*",
        "set!",
        "with-cap",
        "return",
        "break",
        "continue",
        "do",
        "begin",
        "if",
        "if-chain",
        "else",
        "while",
        "for",
        "match",
        "case",
    ),
    "expressions": (
        "as",
        "addr",
        "deref",
        "try",
        "range",
        "index",
        "call",
        "call-method",
        "call-generic",
        "make",
        "array-lit",
        "array-repeat",
        "lambda",
        "splice",
        "raw-exsc",
    ),
    "operators": (
        "and",
        "or",
        "not",
        "bit-and",
        "bit-or",
        "bit-xor",
        "shl",
        "shr",
        "residuum",
        "sqrt",
        "lt",
        "le",
        "gt",
        "ge",
        "eq",
        "ne",
    ),
    "types": (
        "str",
        "usize",
        "bytes",
        "bool",
        "Writer",
        "Reader",
        "Dir",
        "FileReader",
        "FileWriter",
        "Error",
        "array",
        "result",
        "ref",
        "mut-ref",
        "ptr",
        "rc",
        "endian",
        "at",
        "dyn",
        "fn-type",
        "generic",
    ),
    "capabilities": (
        "World",
        "alloc",
        "env",
        "fs",
        "clock",
        "net",
        "rand",
        "locale",
        "Thread",
        "device",
        "Raw",
    ),
    "literals": (
        "true",
        "false",
        "main",
        "big",
        "little",
        "native",
        "ordered",
        "tree",
    ),
    "keywords": (
        ":bound",
        ":reduce",
        ":shape",
    ),
    "macros": (
        "defmacro",
        "define",
        "include",
        "quote",
        "quasiquote",
        "unquote",
        "unquote-splicing",
        "&rest",
        "when",
        "unless",
        "cond",
        "for-range",
        "inc!",
        "dec!",
        "swap!",
        "defmain",
        "world-env",
        "writer-stdout",
        "reader-stdin",
        "write-str",
        "print!",
        "write-byte!",
        "read-byte",
        "str-bytes",
        "len",
        "thread->",
        "thread->>",
    ),
}

CANONICAL_TO_CATEGORY: Dict[str, str] = {}
for _cat, _keys in CANONICAL_SCHEMA.items():
    for _k in _keys:
        if _k in CANONICAL_TO_CATEGORY:
            raise RuntimeError(f"internal error: duplicate canonical key '{_k}' in schema")
        CANONICAL_TO_CATEGORY[_k] = _cat

CANONICAL_KEYS: FrozenSet[str] = frozenset(CANONICAL_TO_CATEGORY.keys())

_HEAD_CATEGORIES: FrozenSet[str] = frozenset({
    "declarations",
    "statements",
    "expressions",
    "operators",
    "macros",
})

_NON_HEAD_ALLOWED_CANONICAL: FrozenSet[str] = (
    frozenset({"fn", "pub", "else", "for", "&rest", "requires", "case"})
    | frozenset(CANONICAL_SCHEMA["types"])
    | frozenset(CANONICAL_SCHEMA["capabilities"])
    | frozenset(CANONICAL_SCHEMA["literals"])
    | frozenset(CANONICAL_SCHEMA["keywords"])
)


# ---------------------------------------------------------------------------
# Exceptions
# ---------------------------------------------------------------------------

class DictionaryError(Exception):
    """Fail-closed dictionary validation or translation error with stable code."""

    def __init__(
        self,
        code: str,
        message: str,
        *,
        path: Optional[str] = None,
        key: Optional[str] = None,
        value: Optional[str] = None,
        span: Optional[Span] = None,
    ):
        parts: List[str] = []
        if span is not None:
            parts.append(str(span))
        elif path is not None:
            parts.append(path)
        parts.append(f"{code}: {message}")
        super().__init__(": ".join(parts))
        self.code = code
        self.message = message
        self.path = path
        self.key = key
        self.value = value
        self.span = span


# ---------------------------------------------------------------------------
# Validation helpers
# ---------------------------------------------------------------------------

def validate_lang_tag(lang: str) -> str:
    """Validate an explicit BCP-47 ASCII language tag; reject path traversal."""
    if not isinstance(lang, str) or not lang:
        raise DictionaryError("EXSL-D0001", "language tag must be a non-empty string")
    if "\0" in lang or "/" in lang or "\\" in lang or ".." in lang:
        raise DictionaryError("EXSL-D0001", f"invalid language tag {lang!r}: path characters forbidden")
    if not _LANG_TAG_RE.match(lang):
        raise DictionaryError(
            "EXSL-D0001",
            f"invalid language tag {lang!r}: must match ^[a-z]{{2,3}}(?:-[A-Za-z0-9]{{2,8}})*$",
        )
    return lang


def _looks_like_number(tok: str) -> bool:
    s = tok[1:] if tok.startswith("-") else tok
    if not s:
        return False
    if s.startswith(("0x", "0X")) and len(s) > 2 and all(c in "0123456789abcdefABCDEF" for c in s[2:]):
        return True
    if all(c in "0123456789" for c in s):
        return True
    if s[0] in "0123456789" and ("." in s or "e" in s or "E" in s):
        try:
            float(tok)
            return True
        except ValueError:
            return False
    return False


def _char_script(ch: str) -> Optional[str]:
    """Return coarse Unicode script name for letters, or None for common/neutral chars."""
    cat = unicodedata.category(ch)
    if not cat.startswith("L"):
        return None
    name = unicodedata.name(ch, "")
    if not name:
        return "UNKNOWN"
    first = name.split(" ", 1)[0]
    if first in ("MODIFIER", "COMBINING"):
        return None
    return first


def validate_surface_token(
    tok: Any,
    *,
    category: str,
    canonical_key: str,
    path: Optional[str] = None,
) -> str:
    """Enforce strict lexical, structural, and Unicode hygiene on a surface token."""
    if not isinstance(tok, str):
        raise DictionaryError(
            "EXSL-D0008",
            f"token for '{category}.{canonical_key}' must be a string, got {type(tok).__name__}",
            path=path,
            key=canonical_key,
        )
    if not tok:
        raise DictionaryError(
            "EXSL-D0008",
            f"token for '{category}.{canonical_key}' must not be empty",
            path=path,
            key=canonical_key,
        )
    if len(tok) > MAX_TOKEN_LEN:
        raise DictionaryError(
            "EXSL-D0008",
            f"token for '{category}.{canonical_key}' exceeds max length {MAX_TOKEN_LEN}",
            path=path,
            key=canonical_key,
            value=tok,
        )
    if unicodedata.normalize("NFC", tok) != tok:
        raise DictionaryError(
            "EXSL-D0008",
            f"token {tok!r} for '{category}.{canonical_key}' is not NFC-normalized",
            path=path,
            key=canonical_key,
            value=tok,
        )
    for ch in tok:
        cp = ord(ch)
        if cp == 0:
            raise DictionaryError(
                "EXSL-D0008",
                f"NUL byte forbidden in token for '{category}.{canonical_key}'",
                path=path,
                key=canonical_key,
                value=tok,
            )
        if cp < 0x20 or 0x7F <= cp <= 0x9F:
            raise DictionaryError(
                "EXSL-D0008",
                f"control character U+{cp:04X} forbidden in token for '{category}.{canonical_key}'",
                path=path,
                key=canonical_key,
                value=tok,
            )
        if cp in _BIDI_CODEPOINTS:
            raise DictionaryError(
                "EXSL-D0008",
                f"BiDi control character U+{cp:04X} forbidden in token for '{category}.{canonical_key}'",
                path=path,
                key=canonical_key,
                value=tok,
            )
        ucat = unicodedata.category(ch)
        if ucat in ("Cc", "Cf", "Cs", "Co", "Cn", "Zl", "Zp", "Zs") or ch.isspace():
            raise DictionaryError(
                "EXSL-D0008",
                f"invisible/whitespace/disallowed character U+{cp:04X} ({ucat}) in token for '{category}.{canonical_key}'",
                path=path,
                key=canonical_key,
                value=tok,
            )
        if ch in _FORBIDDEN_CHARS:
            raise DictionaryError(
                "EXSL-D0008",
                f"delimiter/syntax character {ch!r} forbidden in token for '{category}.{canonical_key}'",
                path=path,
                key=canonical_key,
                value=tok,
            )

    if "//" in tok or "/*" in tok or "*/" in tok:
        raise DictionaryError(
            "EXSL-D0008",
            f"comment delimiter forbidden in token {tok!r} for '{category}.{canonical_key}'",
            path=path,
            key=canonical_key,
            value=tok,
        )

    if tok in _RESERVED_PUNCT:
        raise DictionaryError(
            "EXSL-D0008",
            f"reserved punctuation {tok!r} cannot be used for '{category}.{canonical_key}'",
            path=path,
            key=canonical_key,
            value=tok,
        )

    if _looks_like_number(tok):
        raise DictionaryError(
            "EXSL-D0008",
            f"numeric literal {tok!r} cannot be used for '{category}.{canonical_key}'",
            path=path,
            key=canonical_key,
            value=tok,
        )

    if category == "keywords":
        if not tok.startswith(":") or len(tok) < 2 or ":" in tok[1:]:
            raise DictionaryError(
                "EXSL-D0008",
                f"keyword token {tok!r} for '{category}.{canonical_key}' must start with a single ':'",
                path=path,
                key=canonical_key,
                value=tok,
            )
    else:
        if tok.startswith(":"):
            raise DictionaryError(
                "EXSL-D0008",
                f"non-keyword token {tok!r} for '{category}.{canonical_key}' must not start with ':'",
                path=path,
                key=canonical_key,
                value=tok,
            )

    if canonical_key == "&rest":
        if not tok.startswith("&") or len(tok) < 2 or "&" in tok[1:]:
            raise DictionaryError(
                "EXSL-D0008",
                f"rest-parameter token {tok!r} must start with a single '&'",
                path=path,
                key=canonical_key,
                value=tok,
            )
    else:
        if "&" in tok:
            raise DictionaryError(
                "EXSL-D0008",
                f"token {tok!r} for '{category}.{canonical_key}' must not contain '&'",
                path=path,
                key=canonical_key,
                value=tok,
            )

    scripts: Set[str] = set()
    for ch in tok:
        sc = _char_script(ch)
        if sc is not None:
            scripts.add(sc)
    if len(scripts) > 1 and not scripts.issubset({"HIRAGANA", "KATAKANA", "CJK"}):
        raise DictionaryError(
            "EXSL-D0008",
            f"mixed-script token {tok!r} ({sorted(scripts)}) forbidden for '{category}.{canonical_key}'",
            path=path,
            key=canonical_key,
            value=tok,
        )

    return tok


def _check_json_depth(text: str, max_depth: int, path: Optional[str]) -> None:
    depth = 0
    in_str = False
    esc = False
    for ch in text:
        if in_str:
            if esc:
                esc = False
            elif ch == "\\":
                esc = True
            elif ch == '"':
                in_str = False
            continue
        if ch == '"':
            in_str = True
        elif ch in "{[":
            depth += 1
            if depth > max_depth:
                raise DictionaryError(
                    "EXSL-D0004",
                    f"JSON nesting depth exceeds limit {max_depth}",
                    path=path,
                )
        elif ch in "}]":
            depth -= 1


def _strict_json_loads(text: str, *, path: Optional[str] = None) -> Any:
    _check_json_depth(text, MAX_JSON_DEPTH, path)

    def _no_dup_pairs(pairs: List[Tuple[str, Any]]) -> Dict[str, Any]:
        obj: Dict[str, Any] = {}
        for k, v in pairs:
            if k in obj:
                raise DictionaryError(
                    "EXSL-D0004",
                    f"duplicate JSON key {k!r}",
                    path=path,
                    key=k,
                )
            obj[k] = v
        return obj

    try:
        return json.loads(text, object_pairs_hook=_no_dup_pairs)
    except DictionaryError:
        raise
    except (json.JSONDecodeError, RecursionError, ValueError) as exc:
        raise DictionaryError("EXSL-D0004", f"invalid JSON: {exc}", path=path) from exc


# ---------------------------------------------------------------------------
# Dictionary object
# ---------------------------------------------------------------------------

@dataclass(frozen=True)
class Dictionary:
    lang: str
    name: str
    native_name: str
    schema_version: int
    categories: Mapping[str, Mapping[str, str]]
    canonical_to_surface: Mapping[str, str]
    surface_to_canonical: Mapping[str, str]
    source_path: Optional[str] = None

    @property
    def entry_count(self) -> int:
        return len(self.canonical_to_surface)


def validate_dictionary_data(data: Any, *, path: Optional[str] = None) -> Dictionary:
    """Strictly validate a parsed dictionary object and return a frozen Dictionary."""
    if not isinstance(data, dict):
        raise DictionaryError("EXSL-D0005", "dictionary root must be a JSON object", path=path)

    required_top = {"schema_version", "lang", "name", "native_name", "categories"}
    optional_top = {"description"}
    actual_top = set(data.keys())
    missing_top = required_top - actual_top
    if missing_top:
        raise DictionaryError(
            "EXSL-D0005",
            f"missing required top-level field(s): {sorted(missing_top)}",
            path=path,
        )
    extra_top = actual_top - (required_top | optional_top)
    if extra_top:
        raise DictionaryError(
            "EXSL-D0005",
            f"unknown top-level field(s): {sorted(extra_top)}",
            path=path,
        )

    sv = data["schema_version"]
    if type(sv) is not int or sv != SCHEMA_VERSION:
        raise DictionaryError(
            "EXSL-D0005",
            f"unsupported schema_version {sv!r}; expected integer {SCHEMA_VERSION}",
            path=path,
        )

    lang = validate_lang_tag(data["lang"])
    name = data["name"]
    native_name = data["native_name"]
    if not isinstance(name, str) or not name.strip() or len(name) > 80:
        raise DictionaryError("EXSL-D0005", "field 'name' must be a non-empty string (<= 80 chars)", path=path)
    if not isinstance(native_name, str) or not native_name.strip() or len(native_name) > 80:
        raise DictionaryError("EXSL-D0005", "field 'native_name' must be a non-empty string (<= 80 chars)", path=path)
    if "description" in data and (not isinstance(data["description"], str) or len(data["description"]) > 512):
        raise DictionaryError("EXSL-D0005", "field 'description' must be a string (<= 512 chars)", path=path)

    raw_cats = data["categories"]
    if not isinstance(raw_cats, dict):
        raise DictionaryError("EXSL-D0006", "field 'categories' must be a JSON object", path=path)

    expected_cats = set(CANONICAL_SCHEMA.keys())
    actual_cats = set(raw_cats.keys())
    missing_cats = expected_cats - actual_cats
    if missing_cats:
        raise DictionaryError(
            "EXSL-D0006",
            f"missing category(ies): {sorted(missing_cats)}",
            path=path,
        )
    extra_cats = actual_cats - expected_cats
    if extra_cats:
        raise DictionaryError(
            "EXSL-D0006",
            f"unknown category(ies): {sorted(extra_cats)}",
            path=path,
        )

    c2s: Dict[str, str] = {}
    s2c: Dict[str, str] = {}
    s2origin: Dict[str, str] = {}
    validated_cats: Dict[str, Dict[str, str]] = {}

    for cat in CANONICAL_SCHEMA:
        mapping = raw_cats[cat]
        if not isinstance(mapping, dict):
            raise DictionaryError(
                "EXSL-D0006",
                f"category '{cat}' must be a JSON object",
                path=path,
            )
        expected_keys = set(CANONICAL_SCHEMA[cat])
        actual_keys = set(mapping.keys())
        missing_keys = expected_keys - actual_keys
        if missing_keys:
            raise DictionaryError(
                "EXSL-D0007",
                f"category '{cat}' missing canonical key(s): {sorted(missing_keys)}",
                path=path,
            )
        extra_keys = actual_keys - expected_keys
        if extra_keys:
            raise DictionaryError(
                "EXSL-D0007",
                f"category '{cat}' contains unknown canonical key(s): {sorted(extra_keys)}",
                path=path,
            )
        cat_out: Dict[str, str] = {}
        for ckey in CANONICAL_SCHEMA[cat]:
            stok = validate_surface_token(
                mapping[ckey],
                category=cat,
                canonical_key=ckey,
                path=path,
            )
            if stok in s2c:
                raise DictionaryError(
                    "EXSL-D0009",
                    f"bijectivity violation: surface token {stok!r} is assigned to both "
                    f"'{s2origin[stok]}' and '{cat}.{ckey}'",
                    path=path,
                    key=ckey,
                    value=stok,
                )
            cat_out[ckey] = stok
            c2s[ckey] = stok
            s2c[stok] = ckey
            s2origin[stok] = f"{cat}.{ckey}"
        validated_cats[cat] = cat_out

    return Dictionary(
        lang=lang,
        name=name,
        native_name=native_name,
        schema_version=sv,
        categories=validated_cats,
        canonical_to_surface=c2s,
        surface_to_canonical=s2c,
        source_path=path,
    )


def load_dictionary_file(path: str) -> Dictionary:
    """Read and strictly validate a dictionary JSON file from disk."""
    if not isinstance(path, str) or not path or "\0" in path:
        raise DictionaryError("EXSL-D0002", "invalid dictionary path")
    try:
        st = os.stat(path)
    except OSError as exc:
        raise DictionaryError("EXSL-D0002", f"cannot stat dictionary file: {exc}", path=path) from exc
    if not os.path.isfile(path):
        raise DictionaryError("EXSL-D0002", "dictionary path is not a regular file", path=path)
    if st.st_size > MAX_DICT_BYTES:
        raise DictionaryError(
            "EXSL-D0002",
            f"dictionary file size {st.st_size} exceeds maximum {MAX_DICT_BYTES} bytes",
            path=path,
        )
    try:
        with open(path, "rb") as f:
            raw = f.read(MAX_DICT_BYTES + 1)
    except OSError as exc:
        raise DictionaryError("EXSL-D0002", f"cannot read dictionary file: {exc}", path=path) from exc
    if len(raw) > MAX_DICT_BYTES:
        raise DictionaryError(
            "EXSL-D0002",
            f"dictionary file exceeds maximum {MAX_DICT_BYTES} bytes",
            path=path,
        )
    if raw.startswith(b"\xef\xbb\xbf"):
        raise DictionaryError("EXSL-D0003", "UTF-8 BOM is forbidden in dictionary files", path=path)
    try:
        text = raw.decode("utf-8")
    except UnicodeDecodeError as exc:
        raise DictionaryError("EXSL-D0003", f"dictionary file is not valid UTF-8: {exc}", path=path) from exc
    if "\r" in text:
        raise DictionaryError("EXSL-D0003", "CRLF/CR line endings are forbidden in dictionary files", path=path)
    if unicodedata.normalize("NFC", text) != text:
        raise DictionaryError("EXSL-D0003", "dictionary file is not NFC-normalized", path=path)

    data = _strict_json_loads(text, path=path)
    return validate_dictionary_data(data, path=path)


def list_builtin_langs() -> List[str]:
    """Return sorted BCP-47 codes of all built-in dictionaries in tools/lisp/dicts/."""
    if not os.path.isdir(DICTS_DIR):
        return []
    langs: List[str] = []
    for entry in sorted(os.listdir(DICTS_DIR)):
        if entry.endswith(".json"):
            code = entry[:-5]
            if _LANG_TAG_RE.match(code):
                langs.append(code)
    return langs


_BUILTIN_CACHE: Dict[str, Dictionary] = {}


def load_builtin_dictionary(lang: str) -> Dictionary:
    """Load and validate a built-in dictionary by strict BCP-47 tag."""
    code = validate_lang_tag(lang)
    if code in _BUILTIN_CACHE:
        return _BUILTIN_CACHE[code]
    dict_path = os.path.join(DICTS_DIR, f"{code}.json")
    real_dir = os.path.realpath(DICTS_DIR)
    real_path = os.path.realpath(dict_path)
    if os.path.commonpath([real_dir, real_path]) != real_dir:
        raise DictionaryError("EXSL-D0001", f"language tag {code!r} resolves outside dictionary directory")
    if not os.path.isfile(real_path):
        avail = ", ".join(list_builtin_langs())
        raise DictionaryError(
            "EXSL-D0002",
            f"unknown language {code!r}; available built-in languages: {avail}",
            path=dict_path,
        )
    d = load_dictionary_file(real_path)
    if d.lang != code:
        raise DictionaryError(
            "EXSL-D0005",
            f"filename language tag {code!r} does not match dictionary 'lang' field {d.lang!r}",
            path=real_path,
        )
    _BUILTIN_CACHE[code] = d
    return d


def resolve_dictionary(lang: Optional[str] = None, dict_path: Optional[str] = None) -> Dictionary:
    """Resolve an explicit dictionary from --lang or --dict (never ambient env)."""
    if lang is not None and dict_path is not None:
        raise DictionaryError("EXSL-D0001", "cannot specify both --lang and --dict")
    if dict_path is not None:
        return load_dictionary_file(dict_path)
    return load_builtin_dictionary(lang if lang is not None else "en")


# ---------------------------------------------------------------------------
# Canonical drift verification against emitter.py and stdlib.exsl
# ---------------------------------------------------------------------------

def verify_canonical_drift() -> None:
    """Cross-check CANONICAL_SCHEMA against emitter.py and stdlib.exsl."""
    import emitter as em

    types_and_caps = set(CANONICAL_SCHEMA["types"]) | set(CANONICAL_SCHEMA["capabilities"])
    for k in em.TYPE_ALIASES:
        if k not in types_and_caps:
            raise DictionaryError(
                "EXSL-D0010",
                f"canonical drift: emitter.TYPE_ALIASES key {k!r} missing from CANONICAL_SCHEMA",
            )
    caps = set(CANONICAL_SCHEMA["capabilities"])
    for k in em.CAP_ALIASES:
        if k not in caps:
            raise DictionaryError(
                "EXSL-D0010",
                f"canonical drift: emitter.CAP_ALIASES key {k!r} missing from CANONICAL_SCHEMA['capabilities']",
            )
    lits = set(CANONICAL_SCHEMA["literals"])
    for k in ("big", "little", "native"):
        if k not in em.ENDIAN_ALIASES or k not in lits:
            raise DictionaryError("EXSL-D0010", f"canonical drift: endian alias {k!r} out of sync")
    for k in ("ordered", "tree"):
        if k not in em.SHAPE_ALIASES or k not in lits:
            raise DictionaryError("EXSL-D0010", f"canonical drift: shape alias {k!r} out of sync")

    ops = set(CANONICAL_SCHEMA["operators"])
    for k in ("lt", "le", "gt", "ge", "eq", "ne"):
        if k not in em.CMP_OPS or k not in ops:
            raise DictionaryError("EXSL-D0010", f"canonical drift: comparison op {k!r} out of sync")
    for k in ("bit-and", "bit-or", "bit-xor", "shl", "shr"):
        if k not in em.BIT_OPS or k not in ops:
            raise DictionaryError("EXSL-D0010", f"canonical drift: bitwise op {k!r} out of sync")

    stdlib_path = os.path.join(_HERE, "stdlib.exsl")
    if os.path.isfile(stdlib_path):
        with open(stdlib_path, "r", encoding="utf-8") as f:
            std_forms = read_forms(f.read(), filename=stdlib_path)
        macros_set = set(CANONICAL_SCHEMA["macros"])
        for form in std_forms:
            if (
                isinstance(form, SList)
                and len(form.items) >= 2
                and isinstance(form.items[0], Sym)
                and form.items[0].name == "defmacro"
                and isinstance(form.items[1], Sym)
            ):
                mname = form.items[1].name
                if mname not in _RESERVED_PUNCT and mname not in macros_set:
                    raise DictionaryError(
                        "EXSL-D0010",
                        f"canonical drift: stdlib.exsl macro {mname!r} missing from CANONICAL_SCHEMA['macros']",
                    )


# ---------------------------------------------------------------------------
# Context-aware AST canonicalization (surface language -> canonical Lisp IR)
# ---------------------------------------------------------------------------

def _extract_param_names(params_form: Form, rest_surface: str) -> Set[str]:
    names: Set[str] = set()
    if not isinstance(params_form, SList):
        return names
    for item in params_form.items:
        if isinstance(item, Sym):
            if item.name != rest_surface and item.name != ".":
                names.add(item.name)
        elif isinstance(item, SList) and item.items and isinstance(item.items[0], Sym):
            names.add(item.items[0].name)
    return names


def _extract_pattern_vars(pat: Form) -> Set[str]:
    if isinstance(pat, SList) and len(pat.items) > 1:
        return {x.name for x in pat.items[1:] if isinstance(x, Sym)}
    return set()


def canonicalize_forms(
    forms: Sequence[Form],
    dictionary: Dictionary,
    *,
    strict_foreign: bool = True,
) -> List[Form]:
    """Translate parsed surface-language S-expressions into canonical Lisp forms."""
    s2c = dictionary.surface_to_canonical
    c2s = dictionary.canonical_to_surface
    rest_surface = c2s["&rest"]
    enforce_foreign = strict_foreign and dictionary.lang != "en"

    def _map_sym(sym: Sym, env: FrozenSet[str], *, is_head: bool) -> Sym:
        name = sym.name
        if name in env and not is_head:
            return sym
        if name in s2c:
            canon = s2c[name]
            if is_head or canon in _NON_HEAD_ALLOWED_CANONICAL:
                return Sym(canon, sym.span)
            return sym
        if enforce_foreign and name in CANONICAL_TO_CATEGORY and name not in env and name not in ("quote", "quasiquote", "unquote", "unquote-splicing"):
            expected = c2s[name]
            if expected != name:
                cat = CANONICAL_TO_CATEGORY[name]
                if (is_head and cat in _HEAD_CATEGORIES) or (not is_head and name in _NON_HEAD_ALLOWED_CANONICAL):
                    raise DictionaryError(
                        "EXSL-D0011",
                        f"foreign canonical token {name!r} is not valid in language "
                        f"{dictionary.lang!r}; use {expected!r}",
                        span=sym.span,
                        key=name,
                        value=expected,
                    )
        return sym

    def _walk_seq(seq: Sequence[Form], env: FrozenSet[str], *, in_quote: bool = False) -> Tuple[Form, ...]:
        cur_env = env
        out: List[Form] = []
        for item in seq:
            res = _walk(item, cur_env, in_quote=in_quote)
            out.append(res)
            # Track sequential statement-level (let x ...) / (let-mut (x T) ...) bindings
            if (
                not in_quote
                and isinstance(res, SList)
                and len(res.items) >= 3
                and isinstance(res.items[0], Sym)
                and res.items[0].name in ("let", "let-mut")
            ):
                tgt = res.items[1]
                if isinstance(tgt, Sym):
                    cur_env = cur_env | {tgt.name}
                elif isinstance(tgt, SList) and len(tgt.items) == 2 and isinstance(tgt.items[0], Sym):
                    cur_env = cur_env | {tgt.items[0].name}
        return tuple(out)

    def _walk_params(params: Form, env: FrozenSet[str]) -> Form:
        if not isinstance(params, SList):
            return _walk(params, env)
        out: List[Form] = []
        for p in params.items:
            if isinstance(p, SList) and len(p.items) == 2 and isinstance(p.items[0], Sym):
                out.append(SList((p.items[0], _walk(p.items[1], env)), p.span))
            else:
                out.append(_walk(p, env))
        return SList(tuple(out), params.span)

    def _walk(form: Form, env: FrozenSet[str], *, in_quote: bool = False) -> Form:
        if isinstance(form, (IntLit, FloatLit, StrLit)):
            return form
        if isinstance(form, Sym):
            if in_quote:
                return form
            return _map_sym(form, env, is_head=False)
        if isinstance(form, SVec):
            return SVec(tuple(_walk(x, env, in_quote=in_quote) for x in form.items), form.span)
        if isinstance(form, SList):
            if not form.items:
                return form
            first = form.items[0]
            if isinstance(first, Sym):
                if in_quote:
                    return SList(tuple(_walk(x, env, in_quote=True) for x in form.items), form.span)
                mapped_head = _map_sym(first, env, is_head=True)
                h = mapped_head.name

                if h == "raw-exsc":
                    return SList((mapped_head,) + form.items[1:], form.span)
                if h == "quote":
                    return SList((mapped_head,) + tuple(_walk(x, env, in_quote=True) for x in form.items[1:]), form.span)
                if h in ("quasiquote", "unquote", "unquote-splicing"):
                    return SList((mapped_head,) + tuple(_walk(x, env, in_quote=False) for x in form.items[1:]), form.span)

                if h == "pub" and len(form.items) >= 2 and isinstance(form.items[1], Sym):
                    sub = _walk(SList(form.items[1:], form.span), env)
                    assert isinstance(sub, SList)
                    return SList((mapped_head,) + sub.items, form.span)

                if h == "fn" and len(form.items) >= 3:
                    fname = form.items[1]
                    if isinstance(fname, Sym) and s2c.get(fname.name) == "main":
                        fname = Sym("main", fname.span)
                    params = form.items[2]
                    new_env = env | _extract_param_names(params, rest_surface)
                    body_items = _walk_seq(form.items[3:], new_env)
                    return SList((mapped_head, fname, _walk_params(params, env)) + body_items, form.span)

                if h == "defmain" and len(form.items) >= 2:
                    params = form.items[1]
                    new_env = env | _extract_param_names(params, rest_surface)
                    return SList((mapped_head, params) + _walk_seq(form.items[2:], new_env), form.span)

                if h == "lambda" and len(form.items) >= 2:
                    params = form.items[1]
                    new_env = env | _extract_param_names(params, rest_surface)
                    return SList((mapped_head, _walk_params(params, env)) + _walk_seq(form.items[2:], new_env), form.span)

                if h == "defmacro" and len(form.items) >= 3:
                    mname = form.items[1]
                    params = form.items[2]
                    new_env = env | _extract_param_names(params, rest_surface)
                    if isinstance(params, SList):
                        p_items = tuple(
                            Sym("&rest", p.span) if isinstance(p, Sym) and p.name == rest_surface else p
                            for p in params.items
                        )
                        params = SList(p_items, params.span)
                    return SList((mapped_head, mname, params) + _walk_seq(form.items[3:], new_env), form.span)

                if h == "define" and len(form.items) >= 3:
                    sig = form.items[1]
                    if isinstance(sig, SList) and sig.items:
                        new_env = env | _extract_param_names(SList(sig.items[1:], sig.span), rest_surface)
                        return SList((mapped_head, sig) + _walk_seq(form.items[2:], new_env), form.span)
                    return SList((mapped_head, sig) + _walk_seq(form.items[2:], env), form.span)

                if h in ("let", "let-mut") and len(form.items) >= 3:
                    target = form.items[1]
                    if isinstance(target, SList) and len(target.items) == 2 and isinstance(target.items[0], Sym):
                        new_target = SList((target.items[0], _walk(target.items[1], env)), target.span)
                        return SList((mapped_head, new_target) + tuple(_walk(x, env) for x in form.items[2:]), form.span)
                    if isinstance(target, SList) and all(isinstance(b, SList) and len(b.items) == 2 for b in target.items):
                        bound: Set[str] = set()
                        new_bindings: List[Form] = []
                        for b in target.items:
                            assert isinstance(b, SList)
                            if isinstance(b.items[0], Sym):
                                bound.add(b.items[0].name)
                            new_bindings.append(SList((b.items[0], _walk(b.items[1], env)), b.span))
                        new_env = env | bound
                        return SList(
                            (mapped_head, SList(tuple(new_bindings), target.span)) + _walk_seq(form.items[2:], new_env),
                            form.span,
                        )
                    return SList((mapped_head, target) + tuple(_walk(x, env) for x in form.items[2:]), form.span)

                if h in ("for", "for-range") and len(form.items) >= 3 and isinstance(form.items[1], Sym):
                    var = form.items[1]
                    new_env = env | {var.name}
                    return SList((mapped_head, var) + _walk_seq(form.items[2:], new_env), form.span)

                if h == "case" and len(form.items) >= 3:
                    pat = form.items[1]
                    new_env = env | _extract_pattern_vars(pat)
                    return SList((mapped_head, pat) + _walk_seq(form.items[2:], new_env), form.span)

                if h in ("do", "begin", "splice", "when", "unless", "while", "with-cap"):
                    return SList((mapped_head,) + _walk_seq(form.items[1:], env), form.span)

                if h == "struct" and len(form.items) >= 2:
                    out_s: List[Form] = [mapped_head, form.items[1]]
                    for fld in form.items[2:]:
                        if isinstance(fld, SList) and len(fld.items) == 2 and isinstance(fld.items[0], Sym):
                            out_s.append(SList((fld.items[0], _walk(fld.items[1], env)), fld.span))
                        else:
                            out_s.append(_walk(fld, env))
                    return SList(tuple(out_s), form.span)

                if h == "make" and len(form.items) >= 2:
                    out_m: List[Form] = [mapped_head, form.items[1]]
                    for fld in form.items[2:]:
                        if isinstance(fld, SList) and len(fld.items) == 2 and isinstance(fld.items[0], Sym):
                            out_m.append(SList((fld.items[0], _walk(fld.items[1], env)), fld.span))
                        else:
                            out_m.append(_walk(fld, env))
                    return SList(tuple(out_m), form.span)

                return SList((mapped_head,) + tuple(_walk(x, env) for x in form.items[1:]), form.span)

            return SList(tuple(_walk(x, env, in_quote=in_quote) for x in form.items), form.span)
        return form

    return list(_walk_seq(forms, frozenset()))


# ---------------------------------------------------------------------------
# Source-preserving bidirectional translator (--translate-to)
# ---------------------------------------------------------------------------

_DELIMS = set("()[]\";',` \t\r\n")


def _tokenize_with_spans(source: str) -> List[Tuple[int, int, str, str]]:
    tokens: List[Tuple[int, int, str, str]] = []
    n = len(source)
    i = 0
    while i < n:
        ch = source[i]
        if ch in " \t\r\n":
            j = i + 1
            while j < n and source[j] in " \t\r\n":
                j += 1
            tokens.append((i, j, "ws", source[i:j]))
            i = j
            continue
        if ch == ";":
            j = i + 1
            while j < n and source[j] != "\n":
                j += 1
            tokens.append((i, j, "comment", source[i:j]))
            i = j
            continue
        if ch == '"':
            j = i + 1
            while j < n:
                if source[j] == "\\" and j + 1 < n:
                    j += 2
                    continue
                if source[j] == '"':
                    j += 1
                    break
                j += 1
            tokens.append((i, j, "string", source[i:j]))
            i = j
            continue
        if ch == "," and i + 1 < n and source[i + 1] == "@":
            tokens.append((i, i + 2, "punct", ",@"))
            i += 2
            continue
        if ch in "()[]'`,":
            tokens.append((i, i + 1, "punct", ch))
            i += 1
            continue
        j = i + 1
        while j < n and source[j] not in _DELIMS:
            j += 1
        tokens.append((i, j, "atom", source[i:j]))
        i = j
    return tokens


def translate_source(
    source: str,
    src_dict: Dictionary,
    dst_dict: Dictionary,
    *,
    filename: str = "<input>",
) -> str:
    """Translate .exsl source between two verified dictionaries.

    Preserves all whitespace, indentation, comments, string literals, and
    numeric literals verbatim. Refuses to silently create a symbol collision
    when a user identifier in the source matches a reserved surface token in
    the target dictionary (raises EXSL-D0011).
    """
    read_forms(source, filename=filename)

    if src_dict.lang == dst_dict.lang and src_dict.canonical_to_surface == dst_dict.canonical_to_surface:
        return source

    src_s2c = src_dict.surface_to_canonical
    dst_c2s = dst_dict.canonical_to_surface
    dst_surfaces = set(dst_dict.surface_to_canonical.keys())

    tokens = _tokenize_with_spans(source)
    out: List[str] = []
    in_quote_depth = 0
    quote_pending = False

    for _start, _end, kind, text in tokens:
        if kind != "atom":
            if kind == "punct":
                if text == "'":
                    quote_pending = True
                elif text == "(":
                    if quote_pending:
                        in_quote_depth += 1
                        quote_pending = False
                    elif in_quote_depth > 0:
                        in_quote_depth += 1
                elif text == ")":
                    if in_quote_depth > 0:
                        in_quote_depth -= 1
            out.append(text)
            continue

        if quote_pending:
            quote_pending = False
            out.append(text)
            continue

        if in_quote_depth > 0:
            out.append(text)
            continue

        if _looks_like_number(text) or text in _RESERVED_PUNCT:
            out.append(text)
            continue

        if text in src_s2c:
            canon = src_s2c[text]
            out.append(dst_c2s[canon])
        else:
            if text in dst_surfaces:
                raise DictionaryError(
                    "EXSL-D0011",
                    f"user identifier {text!r} collides with target dictionary "
                    f"({dst_dict.lang!r}) token for canonical {dst_dict.surface_to_canonical[text]!r}",
                    path=filename,
                    value=text,
                )
            out.append(text)

    return "".join(out)
