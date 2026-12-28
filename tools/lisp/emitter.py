#!/usr/bin/env python3
# tools/lisp/emitter.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""English-to-Latin .exsc emitter for expanded Exsecutor Lisp forms."""

from __future__ import annotations

from typing import Dict, List, Optional, Sequence

from reader import FloatLit, Form, IntLit, SList, SVec, Span, StrLit, Sym


class EmitError(Exception):
    def __init__(self, message: str, span: Optional[Span] = None):
        prefix = f"{span}: " if span is not None else ""
        super().__init__(f"{prefix}emit error: {message}")
        self.message = message
        self.span = span


# English -> Latin type and capability-atom aliases.
# Latin spellings pass through unchanged.
TYPE_ALIASES: Dict[str, str] = {
    "str": "textus",
    "usize": "mensura",
    "bytes": "octeti",
    "bool": "u1",
    "World": "Christus",
    "Writer": "Scriptor",
    "Reader": "Lector",
    "Dir": "Directorium",
    "FileReader": "Lectorium",
    "FileWriter": "Scriptorium",
    "env": "ambitus",
    "fs": "archivum",
    "clock": "horologium",
    "net": "rete",
    "rand": "fortuna",
    "locale": "sermo",
    "Thread": "Filum",
    "device": "machina",
    "Raw": "Crudum",
    "Error": "erratum",
}

CAP_ALIASES: Dict[str, str] = {
    "World": "Christus",
    "env": "ambitus",
    "fs": "archivum",
    "clock": "horologium",
    "net": "rete",
    "rand": "fortuna",
    "locale": "sermo",
    "Thread": "Filum",
    "device": "machina",
    "Raw": "Crudum",
}

ENDIAN_ALIASES: Dict[str, str] = {
    "big": "maior",
    "little": "minor",
    "native": "nativus",
    "maior": "maior",
    "minor": "minor",
    "nativus": "nativus",
}

SHAPE_ALIASES: Dict[str, str] = {
    "ordered": "ordinata",
    "tree": "arborea",
    "ordinata": "ordinata",
    "arborea": "arborea",
}

CMP_OPS: Dict[str, str] = {
    "<": "lt",
    "<=": "le",
    ">": "gt",
    ">=": "ge",
    "==": "eq",
    "=": "eq",
    "!=": "ne",
    "lt": "lt",
    "le": "le",
    "gt": "gt",
    "ge": "ge",
    "eq": "eq",
    "ne": "ne",
}

BIT_OPS: Dict[str, str] = {
    "bit-and": "atque",
    "&": "atque",
    "atque": "atque",
    "bit-or": "sive",
    "|": "sive",
    "sive": "sive",
    "bit-xor": "aut",
    "^": "aut",
    "aut": "aut",
    "shl": "sursum",
    "<<": "sursum",
    "sursum": "sursum",
    "shr": "deorsum",
    ">>": "deorsum",
    "deorsum": "deorsum",
}

ARITH_OPS = {"+", "+%", "+|", "-", "-%", "-|", "*", "/", "%", "residuum"}


def _ascii_alnum(ch: str) -> bool:
    return ("a" <= ch <= "z") or ("A" <= ch <= "Z") or ("0" <= ch <= "9")


def _ascii_ident_start(ch: str) -> bool:
    return ("a" <= ch <= "z") or ("A" <= ch <= "Z") or ch == "_"


def check_string_raw(raw: str, span: Optional[Span] = None) -> str:
    """Verify the inner text of a string literal cannot terminate the literal
    or start a new line in the emitted .exsc."""
    i = 0
    n = len(raw)
    while i < n:
        ch = raw[i]
        if ch == "\\":
            if i + 1 >= n:
                raise EmitError("string literal ends with a lone backslash", span)
            esc = raw[i + 1]
            if esc in "nrt\\\"0":
                i += 2
                continue
            if esc == "u":
                if i + 2 >= n or raw[i + 2] != "{":
                    raise EmitError("invalid \\u escape in string literal", span)
                j = raw.find("}", i + 3)
                if j < 0:
                    raise EmitError("unterminated \\u{...} escape in string literal", span)
                digits = raw[i + 3 : j]
                if not (1 <= len(digits) <= 6) or any(d not in "0123456789abcdefABCDEF" for d in digits):
                    raise EmitError("invalid \\u{...} escape in string literal", span)
                cp = int(digits, 16)
                if cp > 0x10FFFF or 0xD800 <= cp <= 0xDFFF:
                    raise EmitError("invalid Unicode scalar in \\u{...} escape", span)
                i = j + 1
                continue
            raise EmitError(f"unknown escape '\\{esc}' in string literal", span)
        if ch == '"':
            raise EmitError("unescaped quote in string literal", span)
        if ch in "\n\r" or (ord(ch) < 0x20 and ch != "\t") or ord(ch) == 0x7F:
            raise EmitError("raw control character in string literal", span)
        i += 1
    return raw


def check_number_raw(raw: str, span: Optional[Span] = None) -> str:
    """Only ASCII numeric literal text may be emitted verbatim."""
    body = raw[1:] if raw.startswith("-") else raw
    if not body:
        raise EmitError(f"invalid numeric literal '{raw}'", span)
    allowed = set("0123456789abcdefABCDEF.xX+-")
    if any(c not in allowed for c in body):
        raise EmitError(f"invalid numeric literal '{raw}'", span)
    if not any("0" <= c <= "9" for c in body):
        raise EmitError(f"invalid numeric literal '{raw}'", span)
    return raw


REDUCE_OPS = {
    "+", "+%", "+|", "-", "-%", "-|", "*", "/", "%", "residuum",
    "atque", "sive", "aut", "bit-and", "bit-or", "bit-xor", "&", "|", "^",
}


def mangle_ident(name: str, span: Optional[Span] = None) -> str:
    """Translate Lisp kebab-case identifiers into valid Exsecutor identifiers."""
    if "." in name:
        parts = name.split(".")
        return ".".join(mangle_ident(p, span) for p in parts)
    if name in TYPE_ALIASES:
        return TYPE_ALIASES[name]
    out = name.replace("-", "_")
    if out.endswith("?"):
        out = out[:-1] + "_q"
    elif out.endswith("!"):
        out = out[:-1] + "_b"
    if not out or not _ascii_ident_start(out[0]):
        raise EmitError(f"invalid identifier '{name}'", span)
    for ch in out:
        if not (_ascii_alnum(ch) or ch == "_"):
            raise EmitError(f"invalid character '{ch}' in identifier '{name}'", span)
    return out


def mangle_raw_ident(name: str, span: Optional[Span] = None) -> str:
    """Mangle a variable/field/function name without applying type aliases."""
    if "." in name:
        parts = name.split(".")
        return ".".join(mangle_raw_ident(p, span) for p in parts)
    out = name.replace("-", "_")
    if out.endswith("?"):
        out = out[:-1] + "_q"
    elif out.endswith("!"):
        out = out[:-1] + "_b"
    if not out or not _ascii_ident_start(out[0]):
        raise EmitError(f"invalid identifier '{name}'", span)
    for ch in out:
        if not (_ascii_alnum(ch) or ch == "_"):
            raise EmitError(f"invalid character '{ch}' in identifier '{name}'", span)
    return out


class Emitter:
    def __init__(self, line_comments: bool = False):
        self.line_comments = line_comments
        self._lines: List[str] = []

    def emit_program(self, forms: Sequence[Form]) -> str:
        self._lines = []
        for idx, form in enumerate(forms):
            if idx > 0:
                self._lines.append("")
            self._emit_item(form, public=False, annotations=[])
        return "\n".join(self._lines) + ("\n" if self._lines else "")

    def _emit_line_comment(self, span: Span, indent: int) -> None:
        if self.line_comments and span.line > 0:
            pad = " " * indent
            safe_file = "".join(
                c if (0x20 <= ord(c) < 0x7F) else "_" for c in span.file
            )
            self._lines.append(f"{pad}// exsl:{safe_file}:{span.line}")

    # ------------------------------------------------------------------
    # Top-level items
    # ------------------------------------------------------------------

    def _emit_item(self, form: Form, public: bool, annotations: List[str]) -> None:
        if not isinstance(form, SList) or not form.items or not isinstance(form.items[0], Sym):
            raise EmitError("top-level item must be a list starting with a keyword", form.span)

        head = form.items[0].name
        items = form.items

        if head == "splice":
            for sub in items[1:]:
                self._emit_item(sub, public=public, annotations=list(annotations))
            return

        if head == "raw-exsc":
            raise EmitError("raw-exsc is not allowed: verbatim .exsc would bypass emitter checks", form.span)

        if head == "pub":
            if len(items) < 2:
                raise EmitError("pub expects a declaration", form.span)
            if len(items) == 2 and isinstance(items[1], SList):
                self._emit_item(items[1], public=True, annotations=annotations)
            else:
                # Shorthand: (pub fn ...) or (pub struct ...)
                self._emit_item(SList(items[1:], form.span), public=True, annotations=annotations)
            return

        if head in ("annotate", "@"):
            if len(items) != 3 or not isinstance(items[1], Sym):
                raise EmitError(f"{head} expects ({head} name decl)", form.span)
            self._emit_item(items[2], public=public, annotations=annotations + [mangle_raw_ident(items[1].name, items[1].span)])
            return

        self._emit_line_comment(form.span, 0)
        for ann in annotations:
            self._lines.append(f"@{ann}")

        pub_prefix = "publica " if public else ""

        if head in ("fn", "defun"):
            self._emit_fn(items, pub_prefix, indent=0)
        elif head == "struct":
            self._emit_struct(items, pub_prefix)
        elif head == "type":
            self._emit_type_alias(items, pub_prefix)
        elif head == "enum":
            self._emit_enum(items, pub_prefix)
        elif head == "interface":
            self._emit_interface(items, pub_prefix)
        elif head == "impl":
            self._emit_impl(items, pub_prefix)
        elif head == "cap-set":
            self._emit_cap_set(items, pub_prefix)
        elif head == "extern":
            self._emit_extern(items, pub_prefix)
        elif head == "const":
            self._emit_const(items, pub_prefix)
        else:
            raise EmitError(f"unknown top-level form '{head}'", form.span)

    def _emit_fn_signature(self, items: Sequence[Form], pub_prefix: str, is_public: bool) -> tuple[str, int]:
        # items: (fn|defun|fn-sig name-or-(name T...) (params...) [-> RetType] [(requires ...)] ...)
        if len(items) < 3:
            raise EmitError("fn expects at least name and parameter list", items[0].span)
        name_form = items[1]
        if isinstance(name_form, Sym):
            fn_name = "initium" if (is_public and name_form.name == "main") else mangle_raw_ident(name_form.name, name_form.span)
            gen_str = ""
        elif isinstance(name_form, SList) and name_form.items and isinstance(name_form.items[0], Sym):
            base = name_form.items[0].name
            fn_name = "initium" if (is_public and base == "main") else mangle_raw_ident(base, name_form.items[0].span)
            gen_str = self._emit_generic_params(name_form.items[1:])
        else:
            raise EmitError("fn name must be a symbol or (name GenericParams...)", name_form.span)

        params_str = self._emit_param_list(items[2])
        i = 3
        ret_str = ""
        if i + 1 < len(items) and isinstance(items[i], Sym) and items[i].name == "->":
            ret_str = f" -> {self._emit_type(items[i + 1])}"
            i += 2
        row_str = ""
        if i < len(items) and isinstance(items[i], SList) and items[i].items and isinstance(items[i].items[0], Sym) and items[i].items[0].name == "requires":
            row_str = " " + self._emit_decl_row(items[i])
            i += 1
        return f"{pub_prefix}functio {fn_name}{gen_str}({params_str}){ret_str}{row_str}", i

    def _emit_fn(self, items: Sequence[Form], pub_prefix: str, indent: int) -> None:
        pad = " " * indent
        sig, body_idx = self._emit_fn_signature(items, pub_prefix, is_public=bool(pub_prefix))
        self._lines.append(f"{pad}{sig} {{")
        for stmt in items[body_idx:]:
            self._emit_stmt(stmt, indent + 4)
        self._lines.append(f"{pad}}}")

    def _emit_generic_params(self, params: Sequence[Form]) -> str:
        parts: List[str] = []
        for p in params:
            if isinstance(p, Sym):
                parts.append(mangle_raw_ident(p.name, p.span))
            elif isinstance(p, SList) and len(p.items) == 2 and isinstance(p.items[0], Sym):
                parts.append(f"{mangle_raw_ident(p.items[0].name, p.items[0].span)}: {self._emit_type(p.items[1])}")
            else:
                raise EmitError("generic parameter must be T or (T Type)", p.span)
        return "<" + ", ".join(parts) + ">"

    def _emit_param_list(self, form: Form) -> str:
        if not isinstance(form, SList):
            raise EmitError("parameter list must be a list", form.span)
        parts: List[str] = []
        for p in form.items:
            if not isinstance(p, SList) or len(p.items) != 2 or not isinstance(p.items[0], Sym):
                raise EmitError("parameter must be (name Type)", p.span)
            pname = mangle_raw_ident(p.items[0].name, p.items[0].span)
            ptype = self._emit_type(p.items[1])
            parts.append(f"{pname}: {ptype}")
        return ", ".join(parts)

    def _emit_decl_row(self, form: SList) -> str:
        args = form.items[1:]
        if not args or (len(args) == 1 and isinstance(args[0], SList) and len(args[0].items) == 0):
            return "poscit {}"
        parts: List[str] = []
        for a in args:
            if isinstance(a, SList) and len(a.items) == 2 and isinstance(a.items[0], Sym) and a.items[0].name in ("as", "sicut") and isinstance(a.items[1], Sym):
                parts.append(f"sicut {mangle_raw_ident(a.items[1].name, a.items[1].span)}")
            elif isinstance(a, Sym):
                parts.append(CAP_ALIASES.get(a.name, mangle_raw_ident(a.name, a.span)))
            else:
                raise EmitError("invalid capability row item in requires", a.span)
        return "poscit " + ", ".join(parts)

    def _emit_struct(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) < 2:
            raise EmitError("struct expects a name", items[0].span)
        name_form = items[1]
        if isinstance(name_form, Sym):
            sname = mangle_raw_ident(name_form.name, name_form.span)
            gen_str = ""
        elif isinstance(name_form, SList) and name_form.items and isinstance(name_form.items[0], Sym):
            sname = mangle_raw_ident(name_form.items[0].name, name_form.items[0].span)
            gen_str = self._emit_generic_params(name_form.items[1:])
        else:
            raise EmitError("struct name must be a symbol or (Name GenericParams...)", name_form.span)
        self._lines.append(f"{pub_prefix}structura {sname}{gen_str} {{")
        for f in items[2:]:
            if not isinstance(f, SList) or len(f.items) != 2 or not isinstance(f.items[0], Sym):
                raise EmitError("struct field must be (name Type)", f.span)
            fname = mangle_raw_ident(f.items[0].name, f.items[0].span)
            ftype = self._emit_type(f.items[1])
            self._lines.append(f"    {fname}: {ftype}")
        self._lines.append("}")

    def _emit_type_alias(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) != 3:
            raise EmitError("type expects (type Name TargetType)", items[0].span)
        name_form = items[1]
        if isinstance(name_form, Sym):
            tname = mangle_raw_ident(name_form.name, name_form.span)
            gen_str = ""
        elif isinstance(name_form, SList) and name_form.items and isinstance(name_form.items[0], Sym):
            tname = mangle_raw_ident(name_form.items[0].name, name_form.items[0].span)
            gen_str = self._emit_generic_params(name_form.items[1:])
        else:
            raise EmitError("type name must be a symbol or (Name GenericParams...)", name_form.span)
        self._lines.append(f"{pub_prefix}typus {tname}{gen_str} = {self._emit_type(items[2])};")

    def _emit_enum(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) < 3:
            raise EmitError("enum expects (enum Name (case ...) ...)", items[0].span)
        name_form = items[1]
        if isinstance(name_form, Sym):
            ename = mangle_raw_ident(name_form.name, name_form.span)
            gen_str = ""
        elif isinstance(name_form, SList) and name_form.items and isinstance(name_form.items[0], Sym):
            ename = mangle_raw_ident(name_form.items[0].name, name_form.items[0].span)
            gen_str = self._emit_generic_params(name_form.items[1:])
        else:
            raise EmitError("enum name must be a symbol or (Name GenericParams...)", name_form.span)
        variants: List[str] = []
        for v in items[2:]:
            if not isinstance(v, SList) or len(v.items) < 2 or not isinstance(v.items[0], Sym) or v.items[0].name not in ("case", "casus"):
                raise EmitError("enum variant must be (case Name [Types...])", v.span)
            if not isinstance(v.items[1], Sym):
                raise EmitError("enum variant name must be a symbol", v.items[1].span)
            vname = mangle_raw_ident(v.items[1].name, v.items[1].span)
            if len(v.items) == 2:
                variants.append(f"casus {vname}")
            else:
                payload = ", ".join(self._emit_type(t) for t in v.items[2:])
                variants.append(f"casus {vname}({payload})")
        self._lines.append(f"{pub_prefix}typus {ename}{gen_str} = " + ", ".join(variants) + ";")

    def _emit_interface(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) < 2 or not isinstance(items[1], Sym):
            raise EmitError("interface expects (interface Name members...)", items[0].span)
        iname = mangle_raw_ident(items[1].name, items[1].span)
        self._lines.append(f"{pub_prefix}interfacies {iname} {{")
        for m in items[2:]:
            if not isinstance(m, SList) or not m.items or not isinstance(m.items[0], Sym):
                raise EmitError("interface member must be fn-sig or fn", m.span)
            mh = m.items[0].name
            if mh == "fn-sig":
                sig, _ = self._emit_fn_signature(m.items, "", is_public=False)
                self._lines.append(f"    {sig}")
            elif mh in ("fn", "defun"):
                self._emit_fn(m.items, "", indent=4)
            else:
                raise EmitError(f"unexpected interface member '{mh}'", m.span)
        self._lines.append("}")

    def _emit_impl(self, items: Sequence[Form], pub_prefix: str) -> None:
        # (impl Trait for Type [(requires ...)] (fn ...)...)
        if len(items) < 4 or not isinstance(items[1], Sym) or not (isinstance(items[2], Sym) and items[2].name in ("for", "in")):
            raise EmitError("impl expects (impl Trait for Type [(requires ...)] (fn ...)...)", items[0].span)
        trait_name = mangle_raw_ident(items[1].name, items[1].span)
        target_ty = self._emit_type(items[3])
        i = 4
        row_str = ""
        if i < len(items) and isinstance(items[i], SList) and items[i].items and isinstance(items[i].items[0], Sym) and items[i].items[0].name == "requires":
            row_str = " " + self._emit_decl_row(items[i])
            i += 1
        self._lines.append(f"{pub_prefix}interfacies {trait_name} in {target_ty}{row_str} {{")
        for m in items[i:]:
            if not isinstance(m, SList) or not m.items or not isinstance(m.items[0], Sym) or m.items[0].name not in ("fn", "defun"):
                raise EmitError("impl member must be (fn ...)", m.span)
            self._emit_fn(m.items, "", indent=4)
        self._lines.append("}")

    def _emit_cap_set(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) != 3 or not isinstance(items[1], Sym) or not isinstance(items[2], SList):
            raise EmitError("cap-set expects (cap-set Name (cap1 cap2 ...))", items[0].span)
        cname = mangle_raw_ident(items[1].name, items[1].span)
        caps = [CAP_ALIASES.get(c.name, mangle_raw_ident(c.name, c.span)) if isinstance(c, Sym) else self._bad_cap(c) for c in items[2].items]
        self._lines.append(f"{pub_prefix}potestas {cname} = {{ {', '.join(caps)} }}")

    def _bad_cap(self, form: Form) -> str:
        raise EmitError("capability name must be a symbol", form.span)

    def _emit_extern(self, items: Sequence[Form], pub_prefix: str) -> None:
        # (extern "lib" (abi c) (fn-sig ...)...)
        if len(items) < 3 or not isinstance(items[1], StrLit) or not isinstance(items[2], SList) or len(items[2].items) != 2:
            raise EmitError('extern expects (extern "lib" (abi c) sigs...)', items[0].span)
        k, v = items[2].items
        if not (isinstance(k, Sym) and isinstance(v, Sym)):
            raise EmitError("extern ABI clause must be (abi name)", items[2].span)
        lib = check_string_raw(items[1].raw, items[1].span)
        abi_kw = mangle_raw_ident(k.name, k.span)
        abi_name = mangle_raw_ident(v.name, v.span)
        self._lines.append(f'{pub_prefix}externus("{lib}", {abi_kw}: {abi_name}) {{')
        for m in items[3:]:
            if not isinstance(m, SList) or not m.items or not isinstance(m.items[0], Sym):
                raise EmitError("extern member must be fn-sig or (pub fn-sig ...)", m.span)
            if m.items[0].name == "pub":
                sig, _ = self._emit_fn_signature(m.items[1:], "publica ", is_public=True)
            else:
                sig, _ = self._emit_fn_signature(m.items, "", is_public=False)
            self._lines.append(f"    {sig}")
        self._lines.append("}")

    def _emit_const(self, items: Sequence[Form], pub_prefix: str) -> None:
        if len(items) == 4 and isinstance(items[1], Sym):
            cname = mangle_raw_ident(items[1].name, items[1].span)
            cty = self._emit_type(items[2])
            cval = self._emit_expr(items[3])
            self._lines.append(f"{pub_prefix}firma {cname}: {cty} = {cval};")
        elif len(items) == 3 and isinstance(items[1], Sym):
            cname = mangle_raw_ident(items[1].name, items[1].span)
            cval = self._emit_expr(items[2])
            self._lines.append(f"{pub_prefix}firma {cname} = {cval};")
        else:
            raise EmitError("const expects (const Name [Type] Expr)", items[0].span)

    # ------------------------------------------------------------------
    # Statements
    # ------------------------------------------------------------------

    def _emit_stmt(self, form: Form, indent: int) -> None:
        pad = " " * indent
        if not isinstance(form, SList) or not form.items:
            self._lines.append(f"{pad}{self._emit_expr(form)};")
            return

        head = form.items[0]
        if not isinstance(head, Sym):
            self._lines.append(f"{pad}{self._emit_expr(form)};")
            return

        op = head.name
        items = form.items

        if op == "splice":
            for sub in items[1:]:
                self._emit_stmt(sub, indent)
            return

        if op == "raw-exsc":
            raise EmitError("raw-exsc is not allowed: verbatim .exsc would bypass emitter checks", form.span)

        self._emit_line_comment(form.span, indent)

        if op in ("let", "let-mut", "var"):
            kw = "firma" if op == "let" else "mutabilis"
            if len(items) not in (2, 3):
                raise EmitError(f"{op} expects ({op} name [expr]) or ({op} (name Type) [expr])", form.span)
            lhs = items[1]
            if isinstance(lhs, Sym):
                vname = mangle_raw_ident(lhs.name, lhs.span)
                ty_part = ""
            elif isinstance(lhs, SList) and len(lhs.items) == 2 and isinstance(lhs.items[0], Sym):
                vname = mangle_raw_ident(lhs.items[0].name, lhs.items[0].span)
                ty_part = f": {self._emit_type(lhs.items[1])}"
            else:
                raise EmitError(f"{op} target must be name or (name Type)", lhs.span)
            if len(items) == 3:
                val = self._emit_expr(items[2])
                self._lines.append(f"{pad}{kw} {vname}{ty_part} = {val};")
            else:
                self._lines.append(f"{pad}{kw} {vname}{ty_part};")
            return

        if op == "let*":
            if len(items) < 2 or not isinstance(items[1], SList):
                raise EmitError("let* expects (let* ((name [Type] expr)...) body...)", form.span)
            self._lines.append(f"{pad}{{")
            for b in items[1].items:
                if not isinstance(b, SList) or len(b.items) not in (2, 3):
                    raise EmitError("let* binding must be (name expr) or ((name Type) expr) or (name Type expr)", b.span)
                if len(b.items) == 3 and isinstance(b.items[0], Sym):
                    vname = mangle_raw_ident(b.items[0].name, b.items[0].span)
                    vty = self._emit_type(b.items[1])
                    vval = self._emit_expr(b.items[2])
                    self._lines.append(f"{pad}    firma {vname}: {vty} = {vval};")
                else:
                    self._emit_stmt(SList((Sym("let", b.span), b.items[0], b.items[1]), b.span), indent + 4)
            for s in items[2:]:
                self._emit_stmt(s, indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op == "set!":
            if len(items) != 3:
                raise EmitError("set! expects (set! target expr)", form.span)
            self._lines.append(f"{pad}{self._emit_expr(items[1])} = {self._emit_expr(items[2])};")
            return

        if op == "with-cap":
            if len(items) < 3 or not isinstance(items[1], Sym):
                raise EmitError("with-cap expects (with-cap Path expr [body...])", form.span)
            path = CAP_ALIASES.get(items[1].name, mangle_raw_ident(items[1].name, items[1].span))
            val = self._emit_expr(items[2], no_struct_lit=True)
            if len(items) == 3:
                self._lines.append(f"{pad}sub {path} = {val};")
            else:
                self._lines.append(f"{pad}sub {path} = {val} {{")
                for s in items[3:]:
                    self._emit_stmt(s, indent + 4)
                self._lines.append(f"{pad}}}")
            return

        if op == "return":
            if len(items) == 1:
                self._lines.append(f"{pad}redde;")
            elif len(items) == 2:
                self._lines.append(f"{pad}redde {self._emit_expr(items[1])};")
            else:
                raise EmitError("return expects 0 or 1 expression", form.span)
            return

        if op == "break":
            if len(items) != 1:
                raise EmitError("break takes no arguments", form.span)
            self._lines.append(f"{pad}rumpe;")
            return

        if op == "continue":
            if len(items) != 1:
                raise EmitError("continue takes no arguments", form.span)
            self._lines.append(f"{pad}perge;")
            return

        if op in ("begin", "do"):
            self._lines.append(f"{pad}{{")
            for s in items[1:]:
                self._emit_stmt(s, indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op == "if":
            if len(items) not in (3, 4):
                raise EmitError("if expects (if cond then [else])", form.span)
            cond = self._emit_expr(items[1], no_struct_lit=True)
            self._lines.append(f"{pad}si {cond} {{")
            self._emit_branch_body(items[2], indent + 4)
            if len(items) == 4:
                self._lines.append(f"{pad}}} aliter {{")
                self._emit_branch_body(items[3], indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op == "if-chain":
            if len(items) < 2:
                raise EmitError("if-chain expects at least one clause", form.span)
            for idx, clause in enumerate(items[1:]):
                if not isinstance(clause, SList) or len(clause.items) < 2:
                    raise EmitError("if-chain clause must be (cond body...) or (else body...)", clause.span)
                test = clause.items[0]
                if isinstance(test, Sym) and test.name == "else":
                    if idx != len(items) - 2:
                        raise EmitError("else clause in if-chain must be last", clause.span)
                    self._lines.append(f"{pad}}} aliter {{")
                    for s in clause.items[1:]:
                        self._emit_stmt(s, indent + 4)
                else:
                    cond = self._emit_expr(test, no_struct_lit=True)
                    if idx == 0:
                        self._lines.append(f"{pad}si {cond} {{")
                    else:
                        self._lines.append(f"{pad}}} sin {cond} {{")
                    for s in clause.items[1:]:
                        self._emit_stmt(s, indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op == "while":
            if len(items) < 3:
                raise EmitError("while expects (while cond [:bound N] body...)", form.span)
            cond = self._emit_expr(items[1], no_struct_lit=True)
            i = 2
            bound_str = ""
            if i + 1 < len(items) and isinstance(items[i], Sym) and items[i].name in (":bound", ":terminus"):
                bound_str = f" terminus {self._emit_expr(items[i + 1], no_struct_lit=True)}"
                i += 2
            self._lines.append(f"{pad}dum {cond}{bound_str} {{")
            for s in items[i:]:
                self._emit_stmt(s, indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op in ("for", "for-each"):
            kw = "per" if op == "for" else "quisque"
            if len(items) < 4 or not isinstance(items[1], Sym):
                raise EmitError(f"{op} expects ({op} var iter [:reduce ...] [:shape ...] body...)", form.span)
            vname = mangle_raw_ident(items[1].name, items[1].span)
            it_expr = self._emit_expr(items[2], no_struct_lit=True)
            i = 3
            clauses: List[str] = []
            while i < len(items) and isinstance(items[i], Sym) and items[i].name in (":reduce", ":shape"):
                tag = items[i].name
                if tag == ":reduce":
                    if i + 1 >= len(items) or not isinstance(items[i + 1], SList) or len(items[i + 1].items) != 2:
                        raise EmitError(":reduce expects (acc op)", items[i].span)
                    acc_f, op_f = items[i + 1].items
                    if not (isinstance(acc_f, Sym) and isinstance(op_f, Sym)):
                        raise EmitError(":reduce expects (acc op) symbols", items[i + 1].span)
                    if op_f.name not in REDUCE_OPS:
                        raise EmitError(f"unsupported reduction operator '{op_f.name}'", op_f.span)
                    clauses.append(f"contrahe {mangle_raw_ident(acc_f.name, acc_f.span)}: {op_f.name}")
                    i += 2
                elif tag == ":shape":
                    if i + 1 >= len(items) or not isinstance(items[i + 1], Sym):
                        raise EmitError(":shape expects ordered or tree", items[i].span)
                    sh = SHAPE_ALIASES.get(items[i + 1].name)
                    if sh is None:
                        raise EmitError(f"unknown reduction shape '{items[i + 1].name}'", items[i + 1].span)
                    if i + 2 < len(items) and isinstance(items[i + 2], IntLit):
                        clauses.append(f"forma {sh} {check_number_raw(items[i + 2].raw, items[i + 2].span)}")
                        i += 3
                    else:
                        clauses.append(f"forma {sh}")
                        i += 2
            clause_str = (" " + " ".join(clauses)) if clauses else ""
            self._lines.append(f"{pad}{kw} {vname} in {it_expr}{clause_str} {{")
            for s in items[i:]:
                self._emit_stmt(s, indent + 4)
            self._lines.append(f"{pad}}}")
            return

        if op == "match":
            if len(items) < 3:
                raise EmitError("match expects (match expr (case pat body...) ... [(else body...)])", form.span)
            scrut = self._emit_expr(items[1], no_struct_lit=True)
            self._lines.append(f"{pad}discerne {scrut} {{")
            for arm in items[2:]:
                if not isinstance(arm, SList) or not arm.items or not isinstance(arm.items[0], Sym):
                    raise EmitError("match arm must be (case pat body...) or (else body...)", arm.span)
                ah = arm.items[0].name
                if ah in ("else", "aliter"):
                    self._lines.append(f"{pad}    aliter {{")
                    for s in arm.items[1:]:
                        self._emit_stmt(s, indent + 8)
                    self._lines.append(f"{pad}    }}")
                elif ah in ("case", "casus"):
                    if len(arm.items) < 2:
                        raise EmitError("match case arm requires a pattern", arm.span)
                    pat = self._emit_pattern(arm.items[1])
                    self._lines.append(f"{pad}    casus {pat} {{")
                    for s in arm.items[2:]:
                        self._emit_stmt(s, indent + 8)
                    self._lines.append(f"{pad}    }}")
                else:
                    raise EmitError(f"unexpected match arm '{ah}'", arm.span)
            self._lines.append(f"{pad}}}")
            return

        # Expression statement
        self._lines.append(f"{pad}{self._emit_expr(form)};")

    def _emit_branch_body(self, form: Form, indent: int) -> None:
        if isinstance(form, SList) and form.items and isinstance(form.items[0], Sym) and form.items[0].name in ("do", "begin", "splice"):
            for s in form.items[1:]:
                self._emit_stmt(s, indent)
        else:
            self._emit_stmt(form, indent)

    def _emit_pattern(self, form: Form) -> str:
        if isinstance(form, (IntLit, FloatLit)):
            return check_number_raw(form.raw, form.span)
        if isinstance(form, StrLit):
            return f'"{check_string_raw(form.raw, form.span)}"'
        if isinstance(form, Sym):
            if form.name == "true":
                return "1"
            if form.name == "false":
                return "0"
            return mangle_raw_ident(form.name, form.span)
        if isinstance(form, SList) and form.items and isinstance(form.items[0], Sym):
            ctor = mangle_raw_ident(form.items[0].name, form.items[0].span)
            binds: List[str] = []
            for b in form.items[1:]:
                if not isinstance(b, Sym):
                    raise EmitError("constructor pattern binding must be a symbol", b.span)
                binds.append(mangle_raw_ident(b.name, b.span))
            return f"{ctor}({', '.join(binds)})"
        raise EmitError("invalid match pattern", form.span)

    # ------------------------------------------------------------------
    # Types
    # ------------------------------------------------------------------

    def _emit_type(self, form: Form) -> str:
        if isinstance(form, IntLit):
            return check_number_raw(form.raw, form.span)
        if isinstance(form, Sym):
            return mangle_ident(form.name, form.span)
        if not isinstance(form, SList) or not form.items or not isinstance(form.items[0], Sym):
            raise EmitError("invalid type expression", form.span)

        head = form.items[0].name
        args = form.items[1:]

        if head == "array":
            if len(args) != 2:
                raise EmitError("array type expects (array ElemType Len)", form.span)
            return f"acies<{self._emit_type(args[0])}, {self._emit_type(args[1])}>"
        if head == "result":
            if len(args) != 2:
                raise EmitError("result type expects (result OkType ErrType)", form.span)
            return f"eventus<{self._emit_type(args[0])}, {self._emit_type(args[1])}>"
        if head == "ref":
            if len(args) != 1:
                raise EmitError("ref type expects (ref T)", form.span)
            return f"&{self._emit_type(args[0])}"
        if head == "mut-ref":
            if len(args) != 1:
                raise EmitError("mut-ref type expects (mut-ref T)", form.span)
            return f"&mutabilis {self._emit_type(args[0])}"
        if head == "ptr":
            if len(args) != 1:
                raise EmitError("ptr type expects (ptr T)", form.span)
            return f"*{self._emit_type(args[0])}"
        if head == "rc":
            if len(args) != 1:
                raise EmitError("rc type expects (rc T)", form.span)
            return f"refero<{self._emit_type(args[0])}>"
        if head == "endian":
            if len(args) != 2 or not isinstance(args[1], Sym) or args[1].name not in ENDIAN_ALIASES:
                raise EmitError("endian type expects (endian T big|little|native)", form.span)
            return f"{self._emit_type(args[0])}:{ENDIAN_ALIASES[args[1].name]}"
        if head == "at":
            if len(args) != 2 or not isinstance(args[1], Sym):
                raise EmitError("at type expects (at T device)", form.span)
            return f"{self._emit_type(args[0])} apud {mangle_raw_ident(args[1].name, args[1].span)}"
        if head == "dyn":
            if len(args) not in (1, 2):
                raise EmitError("dyn type expects (dyn Trait [(requires ...)])", form.span)
            base = f"dyn {self._emit_type(args[0])}"
            if len(args) == 2:
                if not isinstance(args[1], SList) or not args[1].items or not isinstance(args[1].items[0], Sym) or args[1].items[0].name != "requires":
                    raise EmitError("dyn second argument must be (requires ...)", args[1].span)
                caps = [CAP_ALIASES.get(c.name, mangle_raw_ident(c.name, c.span)) if isinstance(c, Sym) else self._bad_cap(c) for c in args[1].items[1:]]
                base += f" poscit {{ {', '.join(caps)} }}"
            return base
        if head == "fn-type":
            # (fn-type (T1 T2) -> R [(requires ...)])
            if len(args) < 3 or not isinstance(args[0], SList) or not (isinstance(args[1], Sym) and args[1].name == "->"):
                raise EmitError("fn-type expects (fn-type (T1 ...) -> Ret [(requires ...)])", form.span)
            ps = ", ".join(self._emit_type(t) for t in args[0].items)
            rt = self._emit_type(args[2])
            res = f"functio({ps}) -> {rt}"
            if len(args) == 4:
                if not isinstance(args[3], SList) or not args[3].items or not isinstance(args[3].items[0], Sym) or args[3].items[0].name != "requires":
                    raise EmitError("fn-type fourth argument must be (requires ...)", args[3].span)
                caps = [CAP_ALIASES.get(c.name, mangle_raw_ident(c.name, c.span)) if isinstance(c, Sym) else self._bad_cap(c) for c in args[3].items[1:]]
                res += f" poscit {{ {', '.join(caps)} }}"
            return res
        if head == "generic":
            if len(args) < 2 or not isinstance(args[0], Sym):
                raise EmitError("generic type expects (generic Name Arg1 ...)", form.span)
            gname = mangle_ident(args[0].name, args[0].span)
            gargs = ", ".join(self._emit_type(a) for a in args[1:])
            return f"{gname}<{gargs}>"

        # Generic shorthand: (MyType A B) -> MyType<A, B>
        gname = mangle_ident(head, form.items[0].span)
        gargs = ", ".join(self._emit_type(a) for a in args)
        return f"{gname}<{gargs}>"

    # ------------------------------------------------------------------
    # Expressions
    # ------------------------------------------------------------------

    def _emit_expr(self, form: Form, no_struct_lit: bool = False) -> str:
        if isinstance(form, IntLit):
            return check_number_raw(form.raw, form.span)
        if isinstance(form, FloatLit):
            return check_number_raw(form.raw, form.span)
        if isinstance(form, StrLit):
            return f'"{check_string_raw(form.raw, form.span)}"'
        if isinstance(form, Sym):
            if form.name == "true":
                return "1"
            if form.name == "false":
                return "0"
            return mangle_ident(form.name, form.span)
        if isinstance(form, SVec):
            elems = ", ".join(self._emit_expr(x) for x in form.items)
            return f"[{elems}]"

        assert isinstance(form, SList)
        if not form.items:
            raise EmitError("empty list is not a valid expression", form.span)

        head = form.items[0]
        args = form.items[1:]

        if isinstance(head, Sym):
            op = head.name

            if op == "raw-exsc":
                raise EmitError("raw-exsc is not allowed: verbatim .exsc would bypass emitter checks", form.span)

            # Unary / variadic arithmetic
            if op == "-" and len(args) == 1:
                return f"(-{self._emit_expr(args[0])})"
            if op in ARITH_OPS:
                if len(args) < 2:
                    raise EmitError(f"operator '{op}' expects at least 2 operands", form.span)
                exsc_op = "residuum" if op == "%" else op
                acc = self._emit_expr(args[0])
                for a in args[1:]:
                    acc = f"({acc} {exsc_op} {self._emit_expr(a)})"
                return acc

            if op in CMP_OPS:
                if len(args) != 2:
                    raise EmitError(f"comparison '{op}' expects 2 operands", form.span)
                return f"({self._emit_expr(args[0])} {CMP_OPS[op]} {self._emit_expr(args[1])})"

            if op in BIT_OPS:
                if len(args) < 2:
                    raise EmitError(f"bitwise operator '{op}' expects at least 2 operands", form.span)
                exsc_op = BIT_OPS[op]
                acc = self._emit_expr(args[0])
                for a in args[1:]:
                    acc = f"({acc} {exsc_op} {self._emit_expr(a)})"
                return acc

            if op in ("and", "or"):
                if len(args) < 2:
                    raise EmitError(f"logical '{op}' expects at least 2 operands", form.span)
                exsc_op = "et" if op == "and" else "vel"
                acc = self._emit_expr(args[0])
                for a in args[1:]:
                    acc = f"({acc} {exsc_op} {self._emit_expr(a)})"
                return acc

            if op == "not":
                if len(args) != 1:
                    raise EmitError("not expects 1 operand", form.span)
                return f"({self._emit_expr(args[0])} eq 0)"

            if op in ("sqrt", "radix_quadrata"):
                if len(args) != 1:
                    raise EmitError("sqrt expects 1 operand", form.span)
                return f"(radix_quadrata {self._emit_expr(args[0])})"

            if op in ("as", "sicut"):
                if len(args) != 2:
                    raise EmitError("as expects (as expr Type)", form.span)
                return f"({self._emit_expr(args[0])} sicut {self._emit_type(args[1])})"

            if op == "addr":
                if len(args) != 1:
                    raise EmitError("addr expects 1 operand", form.span)
                return f"(&{self._emit_expr(args[0])})"

            if op == "deref":
                if len(args) != 1:
                    raise EmitError("deref expects 1 operand", form.span)
                return f"(*{self._emit_expr(args[0])})"

            if op == "try":
                if len(args) != 1:
                    raise EmitError("try expects 1 operand", form.span)
                return f"({self._emit_expr(args[0])}?)"

            if op == "range":
                if len(args) != 2:
                    raise EmitError("range expects (range start end)", form.span)
                return f"{self._emit_expr(args[0])}..{self._emit_expr(args[1])}"

            if op in ("index", "nth"):
                if len(args) != 2:
                    raise EmitError(f"{op} expects ({op} target idx)", form.span)
                return f"{self._emit_expr(args[0])}[{self._emit_expr(args[1])}]"

            if op == ".":
                if len(args) < 2:
                    raise EmitError(". expects (. obj field) or (. obj (method args...))", form.span)
                cur = self._emit_expr(args[0])
                for step in args[1:]:
                    if isinstance(step, Sym):
                        cur = f"{cur}.{mangle_raw_ident(step.name, step.span)}"
                    elif isinstance(step, SList) and step.items and isinstance(step.items[0], Sym):
                        mname = mangle_raw_ident(step.items[0].name, step.items[0].span)
                        margs = ", ".join(self._emit_expr(a) for a in step.items[1:])
                        cur = f"{cur}.{mname}({margs})"
                    else:
                        raise EmitError("invalid member access step in '.'", step.span)
                return cur

            if op == "call-method":
                if len(args) < 2 or not isinstance(args[1], Sym):
                    raise EmitError("call-method expects (call-method obj method args...)", form.span)
                obj = self._emit_expr(args[0])
                mname = mangle_raw_ident(args[1].name, args[1].span)
                margs = ", ".join(self._emit_expr(a) for a in args[2:])
                return f"{obj}.{mname}({margs})"

            if op == "make":
                if len(args) < 1 or not isinstance(args[0], Sym):
                    raise EmitError("make expects (make StructName (field val)...)", form.span)
                sname = mangle_raw_ident(args[0].name, args[0].span)
                inits: List[str] = []
                for f in args[1:]:
                    if not isinstance(f, SList) or len(f.items) != 2 or not isinstance(f.items[0], Sym):
                        raise EmitError("struct initializer must be (field expr)", f.span)
                    fname = mangle_raw_ident(f.items[0].name, f.items[0].span)
                    inits.append(f"{fname}: {self._emit_expr(f.items[1])}")
                lit = f"{sname} {{ {', '.join(inits)} }}"
                return f"({lit})" if no_struct_lit else lit

            if op == "array-lit":
                elems = ", ".join(self._emit_expr(x) for x in args)
                return f"[{elems}]"

            if op == "array-repeat":
                if len(args) != 2:
                    raise EmitError("array-repeat expects (array-repeat val count)", form.span)
                return f"[{self._emit_expr(args[0])}; {self._emit_expr(args[1])}]"

            if op == "lambda":
                if len(args) < 2:
                    raise EmitError("lambda expects (lambda (params...) [-> Ret] body...)", form.span)
                ps = self._emit_param_list(args[0])
                i = 1
                ret = ""
                if i + 1 < len(args) and isinstance(args[i], Sym) and args[i].name == "->":
                    ret = f" -> {self._emit_type(args[i + 1])}"
                    i += 2
                sub = Emitter(line_comments=self.line_comments)
                for s in args[i:]:
                    sub._emit_stmt(s, 4)
                if not sub._lines:
                    return f"functio({ps}){ret} {{ }}"
                body = "\n".join(sub._lines)
                return f"functio({ps}){ret} {{\n{body}\n}}"

            if op == "call-generic":
                if len(args) < 2 or not isinstance(args[0], Sym) or not isinstance(args[1], SList):
                    raise EmitError("call-generic expects (call-generic fn (T1 ...) args...)", form.span)
                fname = mangle_ident(args[0].name, args[0].span)
                gargs = ", ".join(self._emit_type(t) for t in args[1].items)
                cargs = ", ".join(self._emit_expr(a) for a in args[2:])
                return f"{fname}<{gargs}>({cargs})"

            if op == "call":
                if len(args) < 1:
                    raise EmitError("call expects (call callee args...)", form.span)
                callee = self._emit_expr(args[0])
                cargs = ", ".join(self._emit_expr(a) for a in args[1:])
                return f"{callee}({cargs})"

            # Regular function call
            callee = mangle_ident(op, head.span)
            cargs = ", ".join(self._emit_expr(a) for a in args)
            return f"{callee}({cargs})"

        # Indirect call: ((expr) args...)
        callee = self._emit_expr(head)
        cargs = ", ".join(self._emit_expr(a) for a in args)
        return f"({callee})({cargs})"
