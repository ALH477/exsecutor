#!/usr/bin/env python3
# tools/lisp/expander.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""Lisp macro expander and compile-time evaluator for Exsecutor Lisp (.exsl)."""

from __future__ import annotations

import os
from dataclasses import dataclass
from typing import Any, Callable, Dict, List, Optional, Sequence, Set, Tuple

from reader import (
    FloatLit,
    Form,
    IntLit,
    SList,
    SVec,
    Span,
    StrLit,
    Sym,
    escape_exsc_string,
    read_forms,
)


class ExpandError(Exception):
    def __init__(self, message: str, span: Optional[Span] = None):
        prefix = f"{span}: " if span is not None else ""
        super().__init__(f"{prefix}macro error: {message}")
        self.message = message
        self.span = span


class _Env:
    def __init__(self, bindings: Optional[Dict[str, Any]] = None, parent: Optional["_Env"] = None):
        self.bindings: Dict[str, Any] = dict(bindings) if bindings else {}
        self.parent = parent

    def lookup(self, name: str, span: Optional[Span] = None) -> Any:
        env: Optional[_Env] = self
        while env is not None:
            if name in env.bindings:
                return env.bindings[name]
            env = env.parent
        raise ExpandError(f"unbound compile-time symbol '{name}'", span)

    def define(self, name: str, value: Any) -> None:
        self.bindings[name] = value


@dataclass
class _Closure:
    params: Tuple[str, ...]
    rest_param: Optional[str]
    body: Tuple[Form, ...]
    env: _Env
    name: str = "<lambda>"


@dataclass
class _Macro:
    name: str
    params: Tuple[str, ...]
    rest_param: Optional[str]
    body: Tuple[Form, ...]
    env: _Env
    span: Span


def _is_truthy(val: Any) -> bool:
    if val is False or val is None:
        return False
    if isinstance(val, SList) and len(val.items) == 0:
        return False
    if isinstance(val, Sym) and val.name == "false":
        return False
    return True


def _to_form(val: Any, span: Span) -> Form:
    """Convert a compile-time value back into an AST Form."""
    if isinstance(val, (Sym, IntLit, FloatLit, StrLit, SList, SVec)):
        return val
    if isinstance(val, bool):
        return Sym("true" if val else "false", span)
    if isinstance(val, int):
        return IntLit(str(val), val, span)
    if isinstance(val, float):
        return FloatLit(repr(val), val, span)
    if isinstance(val, str):
        return StrLit(escape_exsc_string(val), val, span)
    if isinstance(val, (list, tuple)):
        return SList(tuple(_to_form(x, span) for x in val), span)
    raise ExpandError(f"cannot splice value of type {type(val).__name__} into code", span)


def _as_list_items(val: Any, span: Span, who: str) -> Tuple[Any, ...]:
    if isinstance(val, SList):
        return val.items
    if isinstance(val, (list, tuple)):
        return tuple(val)
    raise ExpandError(f"{who}: expected list, got {val!r}", span)


def _as_num(val: Any, span: Span, who: str) -> int | float:
    if isinstance(val, IntLit):
        return val.value
    if isinstance(val, FloatLit):
        return val.value
    if isinstance(val, (int, float)) and not isinstance(val, bool):
        return val
    raise ExpandError(f"{who}: expected number, got {val!r}", span)


def _as_str(val: Any, span: Span, who: str) -> str:
    if isinstance(val, StrLit):
        return val.value
    if isinstance(val, str):
        return val
    raise ExpandError(f"{who}: expected string, got {val!r}", span)


def _as_sym_name(val: Any, span: Span, who: str) -> str:
    if isinstance(val, Sym):
        return val.name
    raise ExpandError(f"{who}: expected symbol, got {val!r}", span)


def _parse_params(param_form: Form, who: str) -> Tuple[Tuple[str, ...], Optional[str]]:
    if not isinstance(param_form, SList):
        raise ExpandError(f"{who}: parameter list must be a list", param_form.span)
    params: List[str] = []
    rest_param: Optional[str] = None
    items = param_form.items
    i = 0
    while i < len(items):
        p = items[i]
        if not isinstance(p, Sym):
            raise ExpandError(f"{who}: parameter name must be a symbol", p.span)
        if p.name in ("&rest", "."):
            if i + 1 >= len(items) or i + 2 != len(items):
                raise ExpandError(f"{who}: '{p.name}' must be followed by exactly one rest parameter", p.span)
            rp = items[i + 1]
            if not isinstance(rp, Sym):
                raise ExpandError(f"{who}: rest parameter must be a symbol", rp.span)
            rest_param = rp.name
            break
        params.append(p.name)
        i += 1
    return tuple(params), rest_param


def _equal(a: Any, b: Any) -> bool:
    if type(a) is type(b):
        if isinstance(a, Sym):
            return a.name == b.name
        if isinstance(a, IntLit):
            return a.value == b.value
        if isinstance(a, FloatLit):
            return a.value == b.value
        if isinstance(a, StrLit):
            return a.value == b.value
        if isinstance(a, SList):
            return len(a.items) == len(b.items) and all(_equal(x, y) for x, y in zip(a.items, b.items))
        if isinstance(a, SVec):
            return len(a.items) == len(b.items) and all(_equal(x, y) for x, y in zip(a.items, b.items))
        return a == b
    # Cross-compare raw Python int/str/bool with Form wrappers
    if isinstance(a, IntLit) and isinstance(b, int) and not isinstance(b, bool):
        return a.value == b
    if isinstance(b, IntLit) and isinstance(a, int) and not isinstance(a, bool):
        return a == b.value
    if isinstance(a, StrLit) and isinstance(b, str):
        return a.value == b
    if isinstance(b, StrLit) and isinstance(a, str):
        return a == b.value
    return False


class Expander:
    def __init__(
        self,
        max_depth: int = 256,
        include_dirs: Optional[Sequence[str]] = None,
        *,
        max_steps: int = 1_000_000,
        max_nodes: int = 1_000_000,
        source_root: Optional[str] = None,
        form_transform: Optional[Callable[[Sequence[Form]], List[Form]]] = None,
    ):
        self.max_depth = max_depth
        self.include_dirs = list(include_dirs) if include_dirs else []
        # Total work budget: every compile-time evaluation step, macro
        # expansion and constructed node is charged against these counters,
        # so exponential expansion (billion laughs) fails fast instead of
        # exhausting memory. Depth alone does not bound tree size.
        self.max_steps = max_steps
        self.max_nodes = max_nodes
        self._steps = 0
        self._nodes = 0
        # Directory that (include ...) paths must stay inside (after symlink
        # resolution). None means: derive from the including file.
        self.source_root = os.path.realpath(source_root) if source_root else None
        self.form_transform = form_transform
        self.macros: Dict[str, _Macro] = {}
        self._gensym_counter = 0
        self._active_includes: Set[str] = set()
        self.env = self._make_root_env()

    def _charge_step(self, span: Optional[Span] = None, n: int = 1) -> None:
        self._steps += n
        if self._steps > self.max_steps:
            raise ExpandError(
                f"macro expansion step budget exceeded ({self.max_steps})",
                span,
            )

    def _charge_nodes(self, n: int, span: Optional[Span] = None) -> None:
        self._nodes += n
        if self._nodes > self.max_nodes:
            raise ExpandError(
                f"macro expansion node budget exceeded ({self.max_nodes})",
                span,
            )

    def gensym(self, prefix: str = "g", span: Optional[Span] = None) -> Sym:
        self._gensym_counter += 1
        safe = "".join(c if (c.isalnum() or c == "_") else "_" for c in prefix)
        if not safe or safe[0].isdigit():
            safe = "g_" + safe
        return Sym(f"__exsl_{safe}_{self._gensym_counter}", span or Span("<gensym>", 0, 0))

    def _make_root_env(self) -> _Env:
        env = _Env()
        env.define("true", True)
        env.define("false", False)
        env.define("nil", SList((), Span("<builtin>", 0, 0)))

        def b_car(args, sp):
            if len(args) != 1:
                raise ExpandError("car expects 1 argument", sp)
            items = _as_list_items(args[0], sp, "car")
            if not items:
                raise ExpandError("car on empty list", sp)
            return items[0]

        def b_cdr(args, sp):
            if len(args) != 1:
                raise ExpandError("cdr expects 1 argument", sp)
            items = _as_list_items(args[0], sp, "cdr")
            if not items:
                raise ExpandError("cdr on empty list", sp)
            return SList(items[1:], sp)

        def b_cadr(args, sp):
            if len(args) != 1:
                raise ExpandError("cadr expects 1 argument", sp)
            items = _as_list_items(args[0], sp, "cadr")
            if len(items) < 2:
                raise ExpandError("cadr on list of length < 2", sp)
            return items[1]

        def b_caddr(args, sp):
            if len(args) != 1:
                raise ExpandError("caddr expects 1 argument", sp)
            items = _as_list_items(args[0], sp, "caddr")
            if len(items) < 3:
                raise ExpandError("caddr on list of length < 3", sp)
            return items[2]

        def b_cons(args, sp):
            if len(args) != 2:
                raise ExpandError("cons expects 2 arguments", sp)
            head = _to_form(args[0], sp)
            tail = _as_list_items(args[1], sp, "cons")
            self._charge_nodes(len(tail) + 1, sp)
            return SList((head,) + tuple(_to_form(x, sp) for x in tail), sp)

        def b_list(args, sp):
            self._charge_nodes(len(args), sp)
            return SList(tuple(_to_form(x, sp) for x in args), sp)

        def b_append(args, sp):
            out: List[Form] = []
            for a in args:
                for item in _as_list_items(a, sp, "append"):
                    out.append(_to_form(item, sp))
            self._charge_nodes(len(out), sp)
            return SList(tuple(out), sp)

        def b_reverse(args, sp):
            if len(args) != 1:
                raise ExpandError("reverse expects 1 argument", sp)
            items = _as_list_items(args[0], sp, "reverse")
            return SList(tuple(_to_form(x, sp) for x in reversed(items)), sp)

        def b_length(args, sp):
            if len(args) != 1:
                raise ExpandError("length expects 1 argument", sp)
            a = args[0]
            if isinstance(a, (SList, SVec)):
                return len(a.items)
            if isinstance(a, StrLit):
                return len(a.value)
            if isinstance(a, (list, tuple, str)):
                return len(a)
            raise ExpandError(f"length: expected list, vector, or string, got {a!r}", sp)

        def b_nth(args, sp):
            if len(args) != 2:
                raise ExpandError("nth expects 2 arguments", sp)
            items = _as_list_items(args[0], sp, "nth")
            idx = int(_as_num(args[1], sp, "nth"))
            if idx < 0 or idx >= len(items):
                raise ExpandError(f"nth: index {idx} out of range (len {len(items)})", sp)
            return items[idx]

        def b_null_p(args, sp):
            if len(args) != 1:
                raise ExpandError("null? expects 1 argument", sp)
            a = args[0]
            return (isinstance(a, SList) and len(a.items) == 0) or (isinstance(a, (list, tuple)) and len(a) == 0)

        def b_pair_p(args, sp):
            if len(args) != 1:
                raise ExpandError("pair? expects 1 argument", sp)
            a = args[0]
            return (isinstance(a, SList) and len(a.items) > 0) or (isinstance(a, (list, tuple)) and len(a) > 0)

        def b_list_p(args, sp):
            if len(args) != 1:
                raise ExpandError("list? expects 1 argument", sp)
            return isinstance(args[0], (SList, list, tuple))

        def b_symbol_p(args, sp):
            if len(args) != 1:
                raise ExpandError("symbol? expects 1 argument", sp)
            return isinstance(args[0], Sym)

        def b_number_p(args, sp):
            if len(args) != 1:
                raise ExpandError("number? expects 1 argument", sp)
            a = args[0]
            return isinstance(a, (IntLit, FloatLit)) or (isinstance(a, (int, float)) and not isinstance(a, bool))

        def b_string_p(args, sp):
            if len(args) != 1:
                raise ExpandError("string? expects 1 argument", sp)
            return isinstance(args[0], (StrLit, str))

        def b_vector_p(args, sp):
            if len(args) != 1:
                raise ExpandError("vector? expects 1 argument", sp)
            return isinstance(args[0], SVec)

        def b_eq_p(args, sp):
            if len(args) != 2:
                raise ExpandError("eq? expects 2 arguments", sp)
            return _equal(args[0], args[1])

        def b_not(args, sp):
            if len(args) != 1:
                raise ExpandError("not expects 1 argument", sp)
            return not _is_truthy(args[0])

        def b_add(args, sp):
            acc: int | float = 0
            for a in args:
                acc = acc + _as_num(a, sp, "+")
            return acc

        def b_sub(args, sp):
            if not args:
                raise ExpandError("- expects at least 1 argument", sp)
            nums = [_as_num(a, sp, "-") for a in args]
            if len(nums) == 1:
                return -nums[0]
            acc = nums[0]
            for x in nums[1:]:
                acc = acc - x
            return acc

        def b_mul(args, sp):
            acc: int | float = 1
            for a in args:
                acc = acc * _as_num(a, sp, "*")
                if isinstance(acc, int) and acc.bit_length() > 1_000_000:
                    raise ExpandError("integer too large in macro evaluation", sp)
            return acc

        def b_div(args, sp):
            if len(args) != 2:
                raise ExpandError("/ expects 2 arguments", sp)
            a = _as_num(args[0], sp, "/")
            b = _as_num(args[1], sp, "/")
            if b == 0:
                raise ExpandError("division by zero in macro evaluation", sp)
            if isinstance(a, int) and isinstance(b, int):
                return a // b
            return a / b

        def b_mod(args, sp):
            if len(args) != 2:
                raise ExpandError("mod expects 2 arguments", sp)
            a = int(_as_num(args[0], sp, "mod"))
            b = int(_as_num(args[1], sp, "mod"))
            if b == 0:
                raise ExpandError("modulo by zero in macro evaluation", sp)
            return a % b

        def make_cmp(op_name: str, fn: Callable[[Any, Any], bool]):
            def _cmp(args, sp):
                if len(args) != 2:
                    raise ExpandError(f"{op_name} expects 2 arguments", sp)
                return fn(_as_num(args[0], sp, op_name), _as_num(args[1], sp, op_name))
            return _cmp

        def b_map(args, sp):
            if len(args) != 2:
                raise ExpandError("map expects 2 arguments (fn list)", sp)
            fn = args[0]
            items = _as_list_items(args[1], sp, "map")
            return SList(tuple(_to_form(self._apply(fn, [x], sp), sp) for x in items), sp)

        def b_filter(args, sp):
            if len(args) != 2:
                raise ExpandError("filter expects 2 arguments (pred list)", sp)
            fn = args[0]
            items = _as_list_items(args[1], sp, "filter")
            out = [_to_form(x, sp) for x in items if _is_truthy(self._apply(fn, [x], sp))]
            return SList(tuple(out), sp)

        def b_fold(args, sp):
            if len(args) != 3:
                raise ExpandError("fold expects 3 arguments (fn init list)", sp)
            fn, acc, items = args[0], args[1], _as_list_items(args[2], sp, "fold")
            for x in items:
                acc = self._apply(fn, [acc, x], sp)
            return acc

        def b_apply(args, sp):
            if len(args) != 2:
                raise ExpandError("apply expects 2 arguments (fn arg-list)", sp)
            fn = args[0]
            items = list(_as_list_items(args[1], sp, "apply"))
            return self._apply(fn, items, sp)

        def b_vec_to_list(args, sp):
            if len(args) != 1 or not isinstance(args[0], SVec):
                raise ExpandError("vec->list expects 1 vector", sp)
            return SList(args[0].items, sp)

        def b_list_to_vec(args, sp):
            if len(args) != 1:
                raise ExpandError("list->vec expects 1 list", sp)
            items = _as_list_items(args[0], sp, "list->vec")
            return SVec(tuple(_to_form(x, sp) for x in items), sp)

        def b_concat_sym(args, sp):
            parts: List[str] = []
            for a in args:
                if isinstance(a, Sym):
                    parts.append(a.name)
                elif isinstance(a, StrLit):
                    parts.append(a.value)
                elif isinstance(a, IntLit):
                    parts.append(str(a.value))
                elif isinstance(a, (str, int)):
                    parts.append(str(a))
                else:
                    raise ExpandError(f"concat-sym: cannot stringify {a!r}", sp)
            name = "".join(parts)
            if not name:
                raise ExpandError("concat-sym: empty symbol name", sp)
            return Sym(name, sp)

        def b_sym_to_str(args, sp):
            if len(args) != 1:
                raise ExpandError("sym->str expects 1 argument", sp)
            s = _as_sym_name(args[0], sp, "sym->str")
            return StrLit(escape_exsc_string(s), s, sp)

        def b_str_to_sym(args, sp):
            if len(args) != 1:
                raise ExpandError("str->sym expects 1 argument", sp)
            s = _as_str(args[0], sp, "str->sym")
            if not s:
                raise ExpandError("str->sym: empty string", sp)
            return Sym(s, sp)

        def b_num_to_str(args, sp):
            if len(args) != 1:
                raise ExpandError("num->str expects 1 argument", sp)
            s = str(_as_num(args[0], sp, "num->str"))
            return StrLit(s, s, sp)

        def b_str_concat(args, sp):
            s = "".join(_as_str(a, sp, "str-concat") for a in args)
            self._charge_nodes(len(s) // 16 + 1, sp)
            return StrLit(escape_exsc_string(s), s, sp)

        def b_gensym(args, sp):
            if len(args) > 1:
                raise ExpandError("gensym expects 0 or 1 argument", sp)
            prefix = "g"
            if len(args) == 1:
                if isinstance(args[0], Sym):
                    prefix = args[0].name
                else:
                    prefix = _as_str(args[0], sp, "gensym")
            return self.gensym(prefix, sp)

        def b_error(args, sp):
            msg = " ".join(_as_str(a, sp, "error") if isinstance(a, (StrLit, str)) else repr(a) for a in args)
            raise ExpandError(msg or "macro error", sp)

        builtins = {
            "car": b_car,
            "cdr": b_cdr,
            "cadr": b_cadr,
            "caddr": b_caddr,
            "cons": b_cons,
            "list": b_list,
            "append": b_append,
            "reverse": b_reverse,
            "length": b_length,
            "nth": b_nth,
            "null?": b_null_p,
            "pair?": b_pair_p,
            "list?": b_list_p,
            "symbol?": b_symbol_p,
            "number?": b_number_p,
            "string?": b_string_p,
            "vector?": b_vector_p,
            "eq?": b_eq_p,
            "equal?": b_eq_p,
            "not": b_not,
            "+": b_add,
            "-": b_sub,
            "*": b_mul,
            "/": b_div,
            "mod": b_mod,
            "=": make_cmp("=", lambda a, b: a == b),
            "<": make_cmp("<", lambda a, b: a < b),
            "<=": make_cmp("<=", lambda a, b: a <= b),
            ">": make_cmp(">", lambda a, b: a > b),
            ">=": make_cmp(">=", lambda a, b: a >= b),
            "map": b_map,
            "filter": b_filter,
            "fold": b_fold,
            "apply": b_apply,
            "vec->list": b_vec_to_list,
            "list->vec": b_list_to_vec,
            "concat-sym": b_concat_sym,
            "sym->str": b_sym_to_str,
            "str->sym": b_str_to_sym,
            "num->str": b_num_to_str,
            "str-concat": b_str_concat,
            "gensym": b_gensym,
            "error": b_error,
        }
        for k, v in builtins.items():
            env.define(k, v)
        return env

    # ------------------------------------------------------------------
    # Top-level expansion
    # ------------------------------------------------------------------

    def expand_program(self, forms: Sequence[Form], base_dir: Optional[str] = None) -> List[Form]:
        out: List[Form] = []
        for form in forms:
            self._expand_top_level(form, out, base_dir, depth=0)
        return out

    def load_file(self, path: str, *, apply_transform: bool = True) -> List[Form]:
        real = os.path.realpath(path)
        if real in self._active_includes:
            raise ExpandError(f"cyclic include detected: {path}")
        self._active_includes.add(real)
        try:
            with open(real, "r", encoding="utf-8") as f:
                text = f.read()
            forms = read_forms(text, filename=path)
            if apply_transform and self.form_transform is not None:
                forms = self.form_transform(forms)
            return self.expand_program(forms, base_dir=os.path.dirname(real))
        finally:
            self._active_includes.remove(real)

    def _expand_top_level(
        self,
        form: Form,
        out: List[Form],
        base_dir: Optional[str],
        depth: int,
    ) -> None:
        self._charge_step(form.span)
        if depth > self.max_depth:
            raise ExpandError(
                f"macro expansion depth exceeded ({self.max_depth})",
                form.span,
            )

        if isinstance(form, SList) and form.items and isinstance(form.items[0], Sym):
            head = form.items[0].name
            if head == "defmacro":
                self._register_macro(form)
                return
            if head == "define":
                self._register_define(form)
                return
            if head == "include":
                self._handle_include(form, out, base_dir)
                return
            if head == "splice":
                for sub in form.items[1:]:
                    self._expand_top_level(sub, out, base_dir, depth + 1)
                return
            if head in self.macros:
                expanded = self._invoke_macro(self.macros[head], form.items[1:], form.span)
                self._expand_top_level(expanded, out, base_dir, depth + 1)
                return

        out.append(self.expand_form(form, depth=depth))

    def _register_macro(self, form: SList) -> None:
        if len(form.items) < 4:
            raise ExpandError("defmacro expects (defmacro name (params...) body...)", form.span)
        name_form = form.items[1]
        if not isinstance(name_form, Sym):
            raise ExpandError("defmacro name must be a symbol", name_form.span)
        params, rest_param = _parse_params(form.items[2], f"defmacro {name_form.name}")
        body = form.items[3:]
        self.macros[name_form.name] = _Macro(
            name=name_form.name,
            params=params,
            rest_param=rest_param,
            body=body,
            env=self.env,
            span=form.span,
        )

    def _register_define(self, form: SList) -> None:
        if len(form.items) < 3:
            raise ExpandError("define expects (define name expr) or (define (name params...) body...)", form.span)
        target = form.items[1]
        if isinstance(target, Sym):
            if len(form.items) != 3:
                raise ExpandError("define expects exactly one value expression", form.span)
            val = self._eval(form.items[2], self.env)
            self.env.define(target.name, val)
        elif isinstance(target, SList) and target.items and isinstance(target.items[0], Sym):
            fn_name = target.items[0].name
            param_list = SList(target.items[1:], target.span)
            params, rest_param = _parse_params(param_list, f"define {fn_name}")
            closure = _Closure(params=params, rest_param=rest_param, body=form.items[2:], env=self.env, name=fn_name)
            self.env.define(fn_name, closure)
        else:
            raise ExpandError("malformed define target", target.span)

    @staticmethod
    def _within(path: str, root: str) -> bool:
        try:
            return os.path.commonpath([path, root]) == root
        except ValueError:
            return False

    def _handle_include(self, form: SList, out: List[Form], base_dir: Optional[str]) -> None:
        if len(form.items) != 2 or not isinstance(form.items[1], StrLit):
            raise ExpandError('include expects (include "relative/path.exsl")', form.span)
        rel = form.items[1].value
        if "\0" in rel:
            raise ExpandError("include path contains a NUL byte", form.span)
        if not rel:
            raise ExpandError("include path is empty", form.span)
        if os.path.isabs(rel) or rel.startswith(("/", "\\")) or (len(rel) > 1 and rel[1] == ":"):
            raise ExpandError(f"include path must be relative, not absolute: {rel}", form.span)

        root = self.source_root
        if root is None:
            root = os.path.realpath(base_dir) if base_dir else os.path.realpath(os.getcwd())
        trusted = [os.path.realpath(d) for d in self.include_dirs]

        # Lexical containment of the request itself, before touching the filesystem.
        if base_dir:
            lexical = os.path.normpath(os.path.join(base_dir, rel))
            if not self._within(lexical, root) and not any(
                self._within(lexical, os.path.normpath(d)) for d in self.include_dirs
            ):
                raise ExpandError(
                    f"include path escapes the source root ({root}): {rel}", form.span
                )

        candidates: List[Tuple[str, List[str]]] = []
        if base_dir:
            candidates.append((os.path.join(base_dir, rel), [root]))
        for d in self.include_dirs:
            candidates.append((os.path.join(d, rel), [os.path.realpath(d)]))
        chosen: Optional[str] = None
        escaped: Optional[str] = None
        for c, allowed in candidates:
            if not os.path.isfile(c):
                continue
            real = os.path.realpath(c)
            # Resolve symlinks, then require the real target to stay inside the
            # source root (or inside the trusted library directory it was found in).
            if any(self._within(real, a) for a in allowed) or any(self._within(real, t) for t in trusted):
                chosen = real
                break
            escaped = real
        if chosen is None:
            if escaped is not None:
                raise ExpandError(
                    f"include path escapes the source root ({root}) via symlink: {rel}", form.span
                )
            raise ExpandError(f"included file not found: {rel}", form.span)
        included = self.load_file(chosen)
        out.extend(included)

    # ------------------------------------------------------------------
    # Recursive form expansion
    # ------------------------------------------------------------------

    def expand_form(self, form: Form, depth: int = 0) -> Form:
        self._charge_step(form.span)
        if depth > self.max_depth:
            raise ExpandError(
                f"macro expansion depth exceeded ({self.max_depth})",
                form.span,
            )

        if isinstance(form, SVec):
            return SVec(tuple(self.expand_form(x, depth) for x in form.items), form.span)

        if not isinstance(form, SList) or not form.items:
            return form

        head = form.items[0]
        if isinstance(head, Sym):
            name = head.name
            if name == "quote":
                return form
            if name == "raw-exsc":
                return form
            if name in self.macros:
                expanded = self._invoke_macro(self.macros[name], form.items[1:], form.span)
                return self.expand_form(expanded, depth + 1)

            # Avoid macro-expanding parameter/field binder lists in core declarations
            if name in ("fn", "defun") and len(form.items) >= 3:
                return self._expand_fn_like(form, depth)
            if name == "pub" and len(form.items) >= 2:
                # Support (pub fn ...) as well as (pub (fn ...))
                if isinstance(form.items[1], Sym) and form.items[1].name in ("fn", "defun"):
                    inner = SList(form.items[1:], form.span)
                    exp_inner = self._expand_fn_like(inner, depth)
                    assert isinstance(exp_inner, SList)
                    return SList((head,) + exp_inner.items, form.span)
                if isinstance(form.items[1], Sym) and form.items[1].name in self.macros:
                    inner = SList(form.items[1:], form.span)
                    exp_inner = self.expand_form(inner, depth)
                    return SList((head, exp_inner), form.span)
            if name == "lambda" and len(form.items) >= 3:
                # (lambda (params...) [-> Type] body...)
                return self._expand_lambda(form, depth)
            if name in ("struct", "enum", "type", "cap-set"):
                return form

        return SList(tuple(self.expand_form(x, depth) for x in form.items), form.span)

    def _expand_fn_like(self, form: SList, depth: int) -> SList:
        # (fn name (params...) [-> RetType] [(requires ...)] body...)
        items = list(form.items)
        out: List[Form] = [items[0], items[1], items[2]]  # fn, name, params
        i = 3
        if i + 1 < len(items) and isinstance(items[i], Sym) and items[i].name == "->":
            out.append(items[i])
            out.append(items[i + 1])
            i += 2
        if i < len(items) and isinstance(items[i], SList) and items[i].items and isinstance(items[i].items[0], Sym) and items[i].items[0].name == "requires":
            out.append(items[i])
            i += 1
        while i < len(items):
            out.append(self.expand_form(items[i], depth))
            i += 1
        return SList(tuple(out), form.span)

    def _expand_lambda(self, form: SList, depth: int) -> SList:
        items = list(form.items)
        out: List[Form] = [items[0], items[1]]  # lambda, params
        i = 2
        if i + 1 < len(items) and isinstance(items[i], Sym) and items[i].name == "->":
            out.append(items[i])
            out.append(items[i + 1])
            i += 2
        while i < len(items):
            out.append(self.expand_form(items[i], depth))
            i += 1
        return SList(tuple(out), form.span)

    def _invoke_macro(self, macro: _Macro, raw_args: Tuple[Form, ...], call_span: Span) -> Form:
        local = _Env(parent=macro.env)
        if macro.rest_param is None:
            if len(raw_args) != len(macro.params):
                raise ExpandError(
                    f"macro '{macro.name}' expects {len(macro.params)} argument(s), got {len(raw_args)}",
                    call_span,
                )
            for p, a in zip(macro.params, raw_args):
                local.define(p, a)
        else:
            if len(raw_args) < len(macro.params):
                raise ExpandError(
                    f"macro '{macro.name}' expects at least {len(macro.params)} argument(s), got {len(raw_args)}",
                    call_span,
                )
            for p, a in zip(macro.params, raw_args[: len(macro.params)]):
                local.define(p, a)
            local.define(macro.rest_param, SList(raw_args[len(macro.params) :], call_span))

        result: Any = None
        for expr in macro.body:
            result = self._eval(expr, local)
        return _to_form(result, call_span)

    # ------------------------------------------------------------------
    # Compile-time Lisp evaluator (for macro bodies and define helpers)
    # ------------------------------------------------------------------

    def _eval(self, form: Form, env: _Env) -> Any:
        self._charge_step(getattr(form, "span", None))
        if isinstance(form, IntLit):
            return form.value
        if isinstance(form, FloatLit):
            return form.value
        if isinstance(form, StrLit):
            return form
        if isinstance(form, Sym):
            return env.lookup(form.name, form.span)
        if isinstance(form, SVec):
            return SVec(tuple(_to_form(self._eval(x, env), form.span) for x in form.items), form.span)

        assert isinstance(form, SList)
        if not form.items:
            return form

        head = form.items[0]
        if isinstance(head, Sym):
            op = head.name
            if op == "quote":
                if len(form.items) != 2:
                    raise ExpandError("quote expects 1 argument", form.span)
                return form.items[1]
            if op == "quasiquote":
                if len(form.items) != 2:
                    raise ExpandError("quasiquote expects 1 argument", form.span)
                return self._eval_quasiquote(form.items[1], env, level=1)
            if op == "if":
                if len(form.items) not in (3, 4):
                    raise ExpandError("if expects 2 or 3 arguments", form.span)
                cond = self._eval(form.items[1], env)
                if _is_truthy(cond):
                    return self._eval(form.items[2], env)
                if len(form.items) == 4:
                    return self._eval(form.items[3], env)
                return SList((), form.span)
            if op == "cond":
                for clause in form.items[1:]:
                    if not isinstance(clause, SList) or len(clause.items) < 2:
                        raise ExpandError("cond clause must be (test body...)", clause.span)
                    test = clause.items[0]
                    if isinstance(test, Sym) and test.name == "else":
                        res = None
                        for b in clause.items[1:]:
                            res = self._eval(b, env)
                        return res
                    if _is_truthy(self._eval(test, env)):
                        res = None
                        for b in clause.items[1:]:
                            res = self._eval(b, env)
                        return res
                return SList((), form.span)
            if op == "and":
                res: Any = True
                for sub in form.items[1:]:
                    res = self._eval(sub, env)
                    if not _is_truthy(res):
                        return res
                return res
            if op == "or":
                res = False
                for sub in form.items[1:]:
                    res = self._eval(sub, env)
                    if _is_truthy(res):
                        return res
                return res
            if op in ("let", "let*"):
                if len(form.items) < 3 or not isinstance(form.items[1], SList):
                    raise ExpandError(f"{op} expects ({op} ((k v)...) body...)", form.span)
                local = _Env(parent=env)
                eval_env = env if op == "let" else local
                pairs: List[Tuple[str, Any]] = []
                for binding in form.items[1].items:
                    if not isinstance(binding, SList) or len(binding.items) != 2 or not isinstance(binding.items[0], Sym):
                        raise ExpandError(f"{op} binding must be (name expr)", binding.span)
                    val = self._eval(binding.items[1], eval_env)
                    if op == "let*":
                        local.define(binding.items[0].name, val)
                    else:
                        pairs.append((binding.items[0].name, val))
                if op == "let":
                    for k, v in pairs:
                        local.define(k, v)
                res = None
                for body_expr in form.items[2:]:
                    res = self._eval(body_expr, local)
                return res
            if op == "begin":
                res = SList((), form.span)
                for sub in form.items[1:]:
                    res = self._eval(sub, env)
                return res
            if op in ("lambda", "fn"):
                if len(form.items) < 3:
                    raise ExpandError(f"{op} expects ({op} (params...) body...)", form.span)
                params, rest_param = _parse_params(form.items[1], op)
                return _Closure(params=params, rest_param=rest_param, body=form.items[2:], env=env)
            if op == "define":
                # Local define inside macro body
                target = form.items[1]
                if isinstance(target, Sym) and len(form.items) == 3:
                    val = self._eval(form.items[2], env)
                    env.define(target.name, val)
                    return val
                raise ExpandError("malformed local define", form.span)

        fn = self._eval(head, env)
        args = [self._eval(a, env) for a in form.items[1:]]
        return self._apply(fn, args, form.span)

    def _apply(self, fn: Any, args: List[Any], span: Span) -> Any:
        if callable(fn):
            return fn(args, span)
        if isinstance(fn, _Closure):
            local = _Env(parent=fn.env)
            if fn.rest_param is None:
                if len(args) != len(fn.params):
                    raise ExpandError(
                        f"function '{fn.name}' expects {len(fn.params)} argument(s), got {len(args)}",
                        span,
                    )
                for p, a in zip(fn.params, args):
                    local.define(p, a)
            else:
                if len(args) < len(fn.params):
                    raise ExpandError(
                        f"function '{fn.name}' expects at least {len(fn.params)} argument(s), got {len(args)}",
                        span,
                    )
                for p, a in zip(fn.params, args[: len(fn.params)]):
                    local.define(p, a)
                local.define(fn.rest_param, SList(tuple(_to_form(x, span) for x in args[len(fn.params) :]), span))
            res = None
            for expr in fn.body:
                res = self._eval(expr, local)
            return res
        raise ExpandError(f"attempt to call non-function: {fn!r}", span)

    def _eval_quasiquote(self, form: Form, env: _Env, level: int) -> Form:
        self._charge_step(getattr(form, "span", None))
        self._charge_nodes(1, getattr(form, "span", None))
        if isinstance(form, SVec):
            out: List[Form] = []
            for item in form.items:
                if (
                    level == 1
                    and isinstance(item, SList)
                    and len(item.items) == 2
                    and isinstance(item.items[0], Sym)
                    and item.items[0].name == "unquote-splicing"
                ):
                    spliced = self._eval(item.items[1], env)
                    for s in _as_list_items(spliced, item.span, "unquote-splicing"):
                        out.append(_to_form(s, item.span))
                else:
                    out.append(self._eval_quasiquote(item, env, level))
            return SVec(tuple(out), form.span)

        if not isinstance(form, SList) or not form.items:
            return form

        head = form.items[0]
        if isinstance(head, Sym):
            if head.name == "unquote":
                if len(form.items) != 2:
                    raise ExpandError("unquote expects 1 argument", form.span)
                if level == 1:
                    return _to_form(self._eval(form.items[1], env), form.span)
                return SList((head, self._eval_quasiquote(form.items[1], env, level - 1)), form.span)
            if head.name == "quasiquote":
                if len(form.items) != 2:
                    raise ExpandError("quasiquote expects 1 argument", form.span)
                return SList((head, self._eval_quasiquote(form.items[1], env, level + 1)), form.span)
            if head.name == "unquote-splicing" and level == 1:
                raise ExpandError("unquote-splicing is only valid inside a list or vector", form.span)

        out_items: List[Form] = []
        for item in form.items:
            if (
                level == 1
                and isinstance(item, SList)
                and len(item.items) == 2
                and isinstance(item.items[0], Sym)
                and item.items[0].name == "unquote-splicing"
            ):
                spliced = self._eval(item.items[1], env)
                for s in _as_list_items(spliced, item.span, "unquote-splicing"):
                    out_items.append(_to_form(s, item.span))
            else:
                out_items.append(self._eval_quasiquote(item, env, level))
        return SList(tuple(out_items), form.span)
