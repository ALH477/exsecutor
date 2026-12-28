; compiler/x86_64/checker/types/types.inc
; SPDX-License-Identifier: GPL-3.0-or-later
; Copyright (C) 2026 DeMoD LLC.
;
; DO NOT ALTER OR REMOVE COPYRIGHT NOTICES OR THIS FILE HEADER.
;
; This code is free software; you can redistribute it and/or modify it under
; the terms of the GNU General Public License as published by the Free
; Software Foundation, either version 3 of the License, or (at your option)
; any later version.
;
; This code is distributed in the hope that it will be useful, but WITHOUT
; ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
; FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
; more details.
;
; You should have received a copy of the GNU General Public License along
; with this code. If not, see <https://www.gnu.org/licenses/>.
;
; Code produced by this compiler is not covered by the GPL --
; see Exception A in LICENSE.EXCEPTION.
; -----------------------------------------------------------------------------
; STAGE 2, PASS 2 -- TYPES. `docs/design/checker.md` section 2.2's second
; deliverable and section 6's `checker-types` row. THE AGGREGATION POINT of
; `checker/types/`: this file is the last link of the module's own chain
; (`prim.inc <- sig.inc <- this file`) and the one `rows/rowdefs.inc` names.
;
; WHAT IT FILLS (checker.md section 2.2's table): `Ast.types`, `Node.ty`,
; `Decl.ty`, `Member.d`, `konst`, `own`, `memory_resident` -- and, on the way
; out, `CHK_S_TYPES` in `ChkCtx.stages`, which is what un-gates passes 3 and 4
; in `checker/checker.inc`.
;
; WHAT IT RAISES: `E0301` `E0302` `E0303` `E0304` `E0305` `E0306` `E0307`
; `E0308` `E0309` `E0311` `E0343` `E0423` `E0424` `E0511` `E0520`, all through
; `chk_raise` with `CHK_P_TYPES` so that `chk_flush` orders the whole
; checker's output by (pass, node index) at once. No code is invented and none
; is renumbered (CLAUDE.md); every one is in spec §13.
;
; ---------------------------------------------------------------------------
; ONE RECURSIVE DESCENT, NOT A LOOP OVER NODE IDS -- and that IS a departure
; from checker.md section 2.2, which says node ids are postorder "so every
; child is typed before its parent without a second visit". True, and not
; sufficient: three of this pass's obligations are properties of the ENCLOSING
; construct, not of the node --
;
;   - an integer literal takes the EXPECTED type (section 2.3), which flows
;     DOWN from a parent an ascending loop has not reached yet;
;   - `redde` is checked against the enclosing function's result, and `rumpe`
;     and `perge` against whether there is an enclosing loop at all (§8.5);
;   - `EXS-E0341`/`EXS-E0342` are about being INSIDE a `contrahe` iteration.
;
; A loop over ids would need a side table for each. A descent carries them in
; four `ChkTyWork` fields, and the postorder guarantee is still what makes the
; descent one visit per node.
;
; ---------------------------------------------------------------------------
; PENDING INTEGER LITERALS. `__chk_ty_expr` answers **0** for an `INT` literal
; whose width nothing has supplied yet -- checker.md section 2.3: "Integer
; literals take the *expected* type: the other operand of a `Binary`, the
; annotation, the parameter, the result at `redde`, the range partner." 0 is
; not a type id, so a caller that has an expectation calls `__chk_ty_expect`
; and a caller that does not propagates the 0 upward. Anything still 0 when
; the expression is finished is `EXS-E0308` ("literal cannot be typed"), which
; is also what a literal that does not FIT its width gets. `konst[node]` holds
; the value once the width is known (typed-ast.md section 2.2).
;
; ---------------------------------------------------------------------------
; WHAT IS `[OPEN]` HERE, stated rather than left to be discovered:
;
;   - `EXS-E0332` IS UNREACHABLE, and checker.md section 2.6 already said it
;     would be: "until §8.6 admits it nothing produces a brand and `E0332` is
;     designed but unreachable". Confirmed against the grammar as built --
;     `'` is not a spec §8.4 token, `cst/parse.inc` has no production that
;     yields a brand, and `AST_TY_BRAND` is interned by nothing in this tree.
;     No brand type is ever constructed, so no two brands can differ, so the
;     rule has no case. The mechanism section 2.6 designs (a `GenericParam`
;     bound to a value parameter) needs one `TypeArg` form the grammar does
;     not have. Fixture deliberately NOT written: a fixture that cannot fail
;     is the vacuous kind tests/run.sh's floor exists to catch.
;   - GENERIC INSTANTIATION. The impl map is built and `chk_ty_findimpl`
;     answers it, but `Call.d` is filled only for a call whose callee is a
;     generic function with an explicit `GenericArgs` list; substitution of
;     `T := Left` through the result type (section 2.7's "recursion over the
;     type table with a small ordinal -> type-id vector") is not implemented.
;     A generic body still type-checks against the interface, which is the
;     half section 2.7 says must never consult an impl.
;   - PATTERNS. `Discerne`/`Casus` type the scrutinee, each arm's block, and
;     each arm's pattern AGAINST the scrutinee's type, as the right operand
;     of `s eq p` (stmt.inc's `.discerne`). Spec §8.6's `Pattern` is a
;     `Literal` or a `Path`; what a `Path` pattern MEANS beyond "a value of
;     the scrutinee's type" (a binding? a constant? a variant of a sum type
;     the language does not have?) is not decided anywhere, and the lowering
;     admits only a `firma` with a literal initializer (lowering.md,
;     `discerne`; a `mutabilis` or a parameter traps there, for want of a
;     spec §13 code to refuse it with here). Duplicate `casus` values and a
;     missing `aliter` are not diagnosed: spec §8.5's exhaustiveness
;     presupposes an enumeration §8.6 lists as `[OPEN]`.
;   - DEFINITE ASSIGNMENT is the straight-line form only: a binding declared
;     with an annotation and no initializer is unassigned until an `Assign`
;     names it, and a read before that is `EXS-E0307`. An assignment inside a
;     `si` arm counts as an assignment, which ACCEPTS programs a path-sensitive
;     analysis would reject. The unsound direction is deliberate for now --
;     rejecting on a path-insensitive approximation would reject correct
;     programs, which is worse -- and it is the shape spec §13's own note
;     ("read on some path before any assignment") asks for.
;   - `own[node]` is set on a `Call` yielding `ref`/`refc` and nowhere else.
;     Spec §6.3's ownership rules are Stage 3's; this is the one case IR 2.9's
;     `retain`/`release` insertion cannot get from the type alone.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md §4.1-§4.7, §5.1-§5.5, §6.4, §7.1,
; §8.5, §8.6, §9.1, §9.5, §12, §13.
; -----------------------------------------------------------------------------

include 'sig.inc'
; The ONE rt/ file a module above rt/ reaches for, and dec754.inc's own
; header records why that does not break the D1 invariant (modules above
; rt/ include no rt/ file, lower/ssa.inc's header): it defines one PROC
; and includes only the two macro-only files (macros/proc.inc,
; macros/assert.inc -- the shared/unicode arrangement, safe to reach any
; number of times), so no struct and no second label can collide with
; this chain. The float literal's expectation settles through it:
; `__chk_ty_fits` calls `dec754_bits` below.
include '../../rt/dec754.inc'

; =============================================================================
; expressions
; =============================================================================

; __chk_ty_expr(w, n) -> rax = the expression's type id, or 0 when it is an
; integer literal still waiting for an expected type. Node 0 answers `unit`.
proc __chk_ty_expr, chkt_wp2, chkt_np2
	uses	rbx, r12, r13, r14
	locals
		slot chkt_kp, dq
		slot chkt_ap, dq
		slot chkt_bp, dq
		slot chkt_cp, dq
		slot chkt_dp, dq
		slot chkt_up, dq
	endl
	mov	rbx, [chkt_wp2]
	mov	r12, [chkt_np2]
	test	r12, r12
	jnz	.have
	mov	rdi, rbx
	call	__chk_ty_unit
	return
  .have:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.kind]
	mov	[chkt_kp], rcx
	movzx	ecx, word [rax + AstNode.aux]
	mov	[chkt_up], rcx
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_ap], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bp], rcx
	mov	ecx, [rax + AstNode.c]
	mov	[chkt_cp], rcx
	mov	ecx, [rax + AstNode.d]
	mov	[chkt_dp], rcx

	mov	rcx, [chkt_kp]
	cmp	rcx, AST_LIT
	je	.lit
	cmp	rcx, AST_PATH
	je	.path
	cmp	rcx, AST_MEMBER
	je	.member
	cmp	rcx, AST_CALL
	je	.call
	cmp	rcx, AST_BINARY
	je	.binary
	cmp	rcx, AST_UNARY
	je	.unary
	cmp	rcx, AST_CAST
	je	.cast
	cmp	rcx, AST_INDEX
	je	.index
	cmp	rcx, AST_TRY
	je	.try
	cmp	rcx, AST_LAMBDA
	je	.lambda
	cmp	rcx, AST_STRUCTLIT
	je	.structlit
	cmp	rcx, AST_ARRAYLIT
	je	.arraylit
	cmp	rcx, AST_ARRAYREP
	je	.arraylit
	cmp	rcx, AST_ERROR
	je	.err
	; Anything else in expression position answers `unit`, AND THIS ARM IS A
	; LEAF ON PURPOSE. It used to call `__chk_ty_stmt`, whose own fallback
	; calls back here -- so a node kind NEITHER routine handled made the two
	; call each other until the stack ran out. Measured: `exsc` segfaulted
	; outright on tests/diagnostics/c20_nested_named_functio.exsc, whose
	; block holds an `AST_FN` (spec §8.6's peek makes a nested named
	; `functio` a diagnostic and `cst/parse.inc` parses it anyway, so there
	; is no `Error` node to stop on). `__chk_ty_stmt` now names the item
	; kinds explicitly; this arm no longer completes a cycle.
	mov	rdi, rbx
	call	__chk_ty_unit
	jmp	.out
  .err:
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out

  ; ---- literals ------------------------------------------------------------
  .lit:
	cmp	qword [chkt_up], AST_LIT_STRING
	jne	.lit_num
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	jmp	.out
  .lit_num:
	cmp	qword [chkt_up], AST_LIT_FLOAT
	je	.lit_float
  .lit_int:
	; the VALUE now, the WIDTH later -- see this file's header
	mov	rdi, rbx
	mov	rsi, r12
	call	chk_ty_litval
	test	rdx, rdx
	jz	.lit_bad
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	mov	rdx, rax
	call	ast_konst_set
	xor	eax, eax		; PENDING
	return
  .lit_float:
	; A FLOAT is pending exactly as an INT is, and the packed pair
	; standing in for its value is the same bargain with one more step:
	; `chk_ty_floatval` packs the literal as mantissa M (<= 15 digits, so
	; < 2^50) in the low fifty bits and decimal exponent E in
	; [-4096, 4095] in the next thirteen -- a form NO width has been
	; applied to yet. The expectation's `__chk_ty_fits` is what calls
	; rt/dec754.inc's `dec754_bits` on it and OVERWRITES `konst` with the
	; IEEE bits, so the value the lowering sees is width-converted. A
	; text with more than fifteen significant digits, or an exponent
	; outside the pack range, fails HERE -- E0308 before dec754 ever
	; runs, which is what keeps dec754's buffer bounds an argument from
	; the input contract rather than a runtime check.
	mov	rdi, rbx
	mov	rsi, r12
	call	chk_ty_floatval
	test	rcx, rcx
	jz	.lit_bad
	xor	eax, eax		; PENDING (M, E re-read in __chk_ty_fits)
	return
  .lit_bad:
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out

  ; ---- names ---------------------------------------------------------------
  .path:
	; a bare variant -- `ordinata` -- is a CONSTRUCTOR (sum.inc), typed
	; with no expectation here; `__chk_ty_want` is where one arrives
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_isctor
	test	rax, rax
	jnz	.ctor
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_path_expr
	jmp	.out
  .ctor:
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_ty_ctor
	jmp	.out

  .member:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_member
	jmp	.out

  .call:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_isctor
	test	rax, rax
	jnz	.ctor
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_call
	jmp	.out

  ; ---- operators -----------------------------------------------------------
  .binary:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_binary
	jmp	.out

  .unary:
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	__chk_ty_expr
	mov	r13, rax
	cmp	qword [chkt_up], AST_U_ADDR
	je	.u_addr
	cmp	qword [chkt_up], AST_U_DEREF
	je	.u_deref
	cmp	qword [chkt_up], AST_U_SQRT
	je	.u_sqrt
	; `-e` -- the operand's own type, and a pending literal stays pending;
	; except that a settled `acies` operand is EXS-E0305 AT THE OPERATOR.
	; The stage 5 settlement is "`+ - * /` whole-acy only, else E0305" and
	; unary minus is an operator -- and the IR has no vector-negate opcode,
	; so a typed Unary(acies) would reach the lowerer as a node nothing can
	; lower (stage 5.2a, closed with `__chk_ty_aciesbin`). The error type is
	; admitted silently, as everywhere (no cascade).
	test	r13, r13
	jz	.un_out				; pending: expectation's to judge
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	jne	.un_out
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out
  .un_out:
	mov	rax, r13
	jmp	.out
  .u_sqrt:
	; `radix e` -- spec §5.4: `f32 -> f32`, `f64 -> f64`, and EVERYTHING
	; ELSE is `EXS-E0305` at the operator. There is no implicit conversion
	; in this language (§5.2), so an integer operand is a mistake and not a
	; promotion: `radix 2` does not mean `radix 2.0`.
	;
	; An `acies` is refused here for the reason unary minus refuses one
	; above -- the IR has no vector square root, so a typed Unary(acies)
	; would reach the lowerer as a node nothing can lower. Refusing on
	; "not AST_TY_FLOAT" covers that case and every other non-float at
	; once.
	;
	; A PENDING operand passes through unjudged, exactly as `-e` does: the
	; expectation settles it and this arm has no expectation to settle it
	; against. That means `radix 2` with an integer expectation is caught
	; when the literal settles and not here. Consistent with the rest of
	; this file rather than better than it.
	test	r13, r13
	jz	.un_out
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FLOAT
	je	.un_out
	cmp	rax, AST_TY_ERROR
	je	.un_out			; already diagnosed; no cascade
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out
  .u_addr:
	; `&e` -- typed-ast.md section 2.5's `borrow`
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r12
	call	__chk_ty_settled
	mov	r13, rax
	; spec §5.2: "`&` is not taken of a field of a `@transitus` type: it is
	; `EXS-E0305`". A sub-byte field has no address, and an ordered one's
	; address would be a `&u16:maior` -- a value carrying an order, which
	; D2 rules out. Judged after the operand is typed, so `Member.d` is
	; this pass's answer; the borrow is still built, over the operand's
	; (order-free) type, so nothing above this node cascades.
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	__chk_ty_wirefield
	test	eax, eax
	jz	.u_addr_ok
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
  .u_addr_ok:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_BORROW
	mov	rdx, r13
	xor	rcx, rcx
	call	ast_type_una
	jmp	.out
  .u_deref:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r12
	call	__chk_ty_settled
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_PTR
	je	.u_elem
	cmp	rax, AST_TY_BORROW
	je	.u_elem
	cmp	rax, AST_TY_REF
	je	.u_elem
	cmp	rax, AST_TY_REFC
	je	.u_elem
	cmp	rax, AST_TY_ERROR
	je	.u_err
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
  .u_err:
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out
  .u_elem:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.a
	call	__chk_ty_field
	jmp	.out

  .cast:
	; `e sicut T` (spec §8.6 decision 4). The target type is the answer.
	; Whether two SCALAR types are related is checker.md class E and still
	; `[OPEN]` -- see this file's header. Whether two AGGREGATES are is not:
	; spec §5.2 admits exactly one pair, a `@transitus` struct and
	; `acies<u8, sizeof>`, and every other aggregate `sicut` is `EXS-E0305`
	; (member.inc's `__chk_ty_castagg`). Nor is a cast that touches a
	; reference, a capability atom, a function type or a sum: only numeric
	; scalars, one type to itself and `dyn` pass `__chk_ty_castrel`, and the
	; rest is `EXS-E0305` (spec §5.2, a whitelist). A `sicut dyn I poscit {P}`
	; cast's bound is pass 3's `EXS-E0510`, which reads the interned `dyn`
	; type this builds.
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	__chk_ty_expr
	mov	r13, rax			; the source, or 0 for a pending literal
	mov	rdi, rbx
	mov	rsi, [chkt_bp]
	call	chk_ty_of_node
	mov	r14, rax			; the target
	cmp	r14, 1
	je	.cast_out			; AST_TY_ERROR: already diagnosed
	test	r13, r13
	jz	.cast_pending		; a pending literal: settled to the target below
	cmp	r13, 1
	je	.cast_out			; AST_TY_ERROR: already diagnosed
	; THE TARGET IS TESTED FIRST WHEN IT IS `dyn`, and only then, because
	; this block's own comment above already says what the answer is: a
	; trait-object cast's verdict is pass 3's `EXS-E0510` and nothing else.
	; The dispatch below reads the SOURCE's kind, so a struct source sent
	; every `dyn` cast into `__chk_ty_castagg` -- which knows exactly one
	; aggregate pair (spec §5.2's `@transitus` struct and `acies<u8,
	; sizeof>`) and refused everything else. `EXS-E0305` at the very span
	; `EXS-E0510` correctly fires at: two diagnostics for one construct, and
	; the wrong one first. §14 entry 12's header recorded it as a Stage 2
	; gap; this is the one line that closes it.
	;
	; A `dyn` SOURCE is deliberately NOT exempted. Casting a trait object to
	; something else is not §4.4's construction rule, has no `EXS-E0510` to
	; defer to, and `dyn` -> `acies<u8, sizeof>` is exactly the laundering
	; §5.2's one admitted pair must not be stretched to cover.
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_kindof
	cmp	rax, AST_TY_DYN
	je	.cast_out
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	je	.cast_agg
	cmp	rax, AST_TY_ACIES
	je	.cast_agg
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	je	.cast_agg
	cmp	rax, AST_TY_ACIES
	jne	.cast_rel
  .cast_agg:
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	mov	rcx, r14
	call	__chk_ty_castagg
	jmp	.cast_out
  .cast_rel:
	; NEITHER SIDE AN AGGREGATE: `__chk_ty_castrel` judges it (member.inc).
	; Until it existed this arm accepted every pair the aggregate test did
	; not catch, so `&d sicut &archivum` -- a `Directorium` reference
	; reinterpreted as the raw atom -- was `sub`-able, and so were a
	; function type's row stripped and an atom forged from an integer.
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	mov	rcx, r14
	call	__chk_ty_castrel
	jmp	.cast_out
  .cast_pending:
	; A PENDING INTEGER OR FLOAT LITERAL ON THE LEFT OF `sicut` -- `7 sicut
	; u8`. Spec §8.4: the cast's TARGET is an expectation like any other, so
	; the literal settles to it when the two are of one class and is
	; `EXS-E0308` when they are not, which is the same answer `firma x: f32
	; = 1;` already draws from `__chk_ty_fits` (an INT literal is not a
	; float value, a FLOAT literal is not an integer, and neither is a
	; `textus` or a struct). `__chk_ty_expect` is the whole rule: it is
	; recursive, so `(1 + 2) sicut u8` settles BOTH literals, and it also
	; carries the does-it-FIT half -- `300 sicut u8` is `EXS-E0308` at the
	; literal, not a silent truncation the target would have hidden.
	;
	; SETTLE ONLY FOR NUMERIC TARGETS. `0 sicut archivum` is `EXS-E0305`
	; (a capability atom is never cast to or from anything, §5.2), not
	; `EXS-E0308` -- settling the literal to `archivum` first would raise
	; the wrong code at the wrong span. The guard is the target's kind:
	; integer, float or `mensura` settles; anything else (a capability
	; atom, a reference, a function type, a struct, `textus`, `dyn`)
	; falls through to `__chk_ty_castrel`, which refuses the pair with
	; the code the construct deserves (`EXS-E0305`). The literal stays
	; unsettled on that path, which is fine: the diagnostic stops the
	; lowering from running, so `__lwr_lit`'s rassert is never reached.
	; (`7 sicut textus` draws `EXS-E0305` from `__chk_ty_castrel`, not
	; `EXS-E0308` from `__chk_ty_fits` -- both are refusals, but the span
	; and the code differ, and the relational one names what is wrong.)
	;
	; WHAT THIS FIXES, measured before it was written: every one of
	; `7 sicut u8`, `7 sicut f32`, `1.5 sicut u8` and `300 sicut u8`
	; type-checked CLEAN, because this arm answered the target and left the
	; literal's own `Node.ty` at 0 -- and `-o` then reached `__lwr_lit`,
	; whose `__lwr_nty` rasserts on an untyped node: `exsc ... -o` died with
	; SIGILL on a four-line program the checker had just accepted. That is
	; the "a program that type-checks and then traps the compiler" class
	; docs/design/sum-types.md D4 names for `?`, reached through the cast
	; instead. The answer is still the target (`.cast_out`); what changed is
	; that the source is settled on the way there.
	;
	; THE TARGET SURVIVES THE CALL. `__chk_ty_expect` declares `uses rbx,
	; r12, r13` -- the macro pushes and pops those -- but r14 is not in
	; that list, so it is saved and restored here.
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_kindof
	cmp	rax, AST_TY_INT
	je	.do_settle
	cmp	rax, AST_TY_FLOAT
	je	.do_settle
	cmp	rax, AST_TY_MENSURA
	je	.do_settle
	; Non-numeric target: route through the relational check so the
	; refusal is `EXS-E0305` at the cast, not a missing diagnostic that
	; would let the lowering run on an unsettled literal and SIGILL.
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	mov	rcx, r14
	call	__chk_ty_castrel
	jmp	.cast_out
  .do_settle:
	push	r14
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	mov	rdx, r14
	call	__chk_ty_expect
	pop	r14
  .cast_out:
	mov	rax, r14
	jmp	.out

  .index:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_index
	jmp	.out

  .try:
	; `e?` -- REFUSED, on every operand, as `EXS-E0305` at the `?`.
	; docs/design/sum-types.md D4: "Until D4 is implemented, the checker's
	; present arm should refuse `?` rather than unwrap it." This arm used to
	; require the builtin `eventus` kind and answer its first argument --
	; an unconditional unwrap with no error branch, which the lowering then
	; refused by name (`rassert`), so a program that type-checked trapped
	; the compiler. `eventus` is now the prelude's sum (D5), so no operand
	; has that kind any more; and D4's meaning -- the `prosperum` payload,
	; or an early `redde` of the `adversum` from a function returning the
	; same `E` -- is not built. `EXS-E0305` is the code this arm already
	; raised for a non-`eventus` operand (D4: "that half is settled by the
	; tree"); no code is spent on a temporary state. The operand is still
	; typed, so nothing under it goes untyped.
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r12
	call	__chk_ty_settled
	cmp	rax, 1
	je	.try_err			; the error type: already said
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
  .try_err:
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out

  .lambda:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_lambda
	jmp	.out

  .structlit:
	; `Path { f: e, ... }` -- spec §8.6, member.inc's `__chk_ty_structlit`
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_structlit
	jmp	.out

  .arraylit:
	; `[e1, …, en]` and `[e; N]` -- spec §8.6. THIS position supplies no
	; expectation; a position that does comes through `__chk_ty_want`,
	; which hands it to the same routine before this one is reached.
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_ty_arraylit
	jmp	.out

  .out:
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_setty
	mov	rax, r13
	return
endp

; __chk_ty_settled(w, t, n) -> rax = `t`, or -- when `t` is 0, a literal
; nothing gave a width -- `EXS-E0308` at `n` and the error type.
; The one place a PENDING literal becomes a diagnostic.
;
; THE ERROR TYPE IS WHAT COMES BACK, and until wire-codec.md's M6 it was not:
; `rax` was `__chk_ty_setty`'s leftover (whatever `ast_node_ty` left there),
; so a caller that went on to classify the answer classified junk. Found by
; `per i in 3 { }`, which raised this routine's E0308 and then an E0305 from
; `__chk_ty_for` judging that junk "not iterable" -- two diagnostics for one
; mistake. tests/unit/chk_ty_transitus.asm's row c13 pins exactly one.
proc __chk_ty_settled, chkt_wS2, chkt_tS2, chkt_nS2
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wS2]
	mov	rax, [chkt_tS2]
	test	rax, rax
	jnz	.out
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, [chkt_nS2]
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r12, rax
	mov	rdi, rbx
	mov	rsi, [chkt_nS2]
	mov	rdx, r12
	call	__chk_ty_setty
	mov	rax, r12
  .out:
	return
endp

; __chk_ty_expect(w, n, t) -> rax = node `n`'s type once expectation `t` has
; been pushed into it.
;
; RECURSIVE, because a pending literal can be arbitrarily deep inside an
; expression every one of whose leaves is pending: `1 + 2` has no type of its
; own until its context supplies one, and `redde 1 + 2;` in a `-> u8` function
; must give BOTH literals `u8`. So expectation descends through `Binary` and
; `Unary` nodes that are themselves still pending, and stops at anything with
; a type.
;
; A literal that does not FIT the expected width is `EXS-E0308` -- the second
; half of checker.md class H, and the reason `konst` is written before the
; width is known rather than after.
proc __chk_ty_expect, chkt_wX, chkt_nX, chkt_tX
	uses	rbx, r12, r13
	locals
		slot chkt_kX, dq
		slot chkt_bX, dq
	endl
	mov	rbx, [chkt_wX]
	mov	r12, [chkt_nX]
	test	r12, r12
	jz	.out0
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_ty
	test	rax, rax
	jnz	.out			; already typed: expectation is checked
					; by the caller, never imposed
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	mov	[chkt_kX], rax
	cmp	rax, AST_LIT
	je	.lit
	cmp	rax, AST_BINARY
	je	.bin
	cmp	rax, AST_UNARY
	je	.un
	jmp	.out0

  .lit:
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_tX]
	xor	rcx, rcx			; a bare literal: not negated
	call	__chk_ty_fits
	test	eax, eax
	jz	.nofit
	mov	rax, [chkt_tX]
	jmp	.set
  .nofit:
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.set

  .bin:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.a]
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bX], rcx
	movzx	ecx, word [rax + AstNode.aux]
	; A PENDING binary takes the expectation as the type BOTH operands
	; will get, so every admissibility rule `__chk_ty_binary`'s `.settled`
	; arm applies is judged HERE, once, on that type, at the operator's
	; node -- never per operand, so a rule that fails does not also blame
	; the literals inside for taking the type it refused. Three groups:
	;
	;   * the wrapped and saturating forms with a FLOAT expectation --
	;     `.arith`'s rule (spec §5.4 gives a float no overflow
	;     behaviour), the raise site that was MISSING until this wave
	;     (lower/expr.inc's comment claimed the checker refused it and
	;     nothing did; `1.5 +% 2.5` type-checked and lowered as plain
	;     addition);
	;   * `aut`/`sursum`/`deorsum` -- the original `.bitop` rule, an
	;     unsigned type or `EXS-E0305` (`__chk_ty_unsigned`);
	;   * `/` and `residuum` -- `__chk_ty_divadm`'s rule on the
	;     expectation: an integer or `mensura` for either, a float for `/`
	;     alone (`/` was FLOAT-ONLY here until §5.4's 2026-09-25
	;     amendment, which is why `firma q: u8 = 6 / 3;` used to be
	;     `EXS-E0305` and is now clean).
	;
	; Each failed group replaces the expectation with the error type
	; before `.bin_push` hands it down, so nothing inside gets a second
	; diagnostic; the error expectation itself is always admitted (no
	; cascade, typed-ast.md section 2.2).
	;
	; THIS CHAIN IS AN ALLOWLIST WITH NO DEFAULT-DENY, and that asymmetry is
	; left standing on purpose rather than by oversight. An operator no arm
	; below names falls through to `.bin_push` and has its expectation pushed
	; into both operands with NO admissibility test at all -- which is right
	; for the comparisons (they legitimately have no rule) and is how
	; `atque`/`sive` went unchecked in the pending case for a whole wave:
	; `firma q: i8 = 1 atque 2;` compiled clean on signed operands and
	; emitted `and`, while its settled twin in `__chk_ty_binary` had a loud
	; `rassert` and had been failing all along. The quiet one outlived the
	; loud one. Fixing the asymmetry needs a decision about what the DEFAULT
	; is, and that decision is not made here; recording it in the code is,
	; because until now it existed only in commit `a2ce158`'s message and a
	; message is not where the next person reading this chain looks.
	cmp	ecx, AST_OP_ADDW
	je	.bin_wchk
	cmp	ecx, AST_OP_ADDS
	je	.bin_wchk
	cmp	ecx, AST_OP_SUBW
	je	.bin_wchk
	cmp	ecx, AST_OP_SUBS
	je	.bin_wchk
	jmp	.bin_aut
  .bin_wchk:
	mov	rdi, rbx
	mov	rsi, [chkt_tX]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FLOAT
	jne	.bin_aut
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_tX], rax
	jmp	.bin_push
  .bin_aut:
	; `aut` `sursum` `deorsum` (17..19) and, since §5.4's 2026-09-25
	; amendment, `atque` `sive` (22..23) -- the bitwise words, one rule,
	; `__chk_ty_unsigned` on the expectation that is about to settle both
	; sides. THE TWO RANGES ARE NOT CONTIGUOUS: `/` (20) and `residuum`
	; (21) sit between them in ast/kinds.inc, because that list is appended
	; to and never reordered (its header says why), so this is two range
	; tests and not one. A single `cmp ecx, AST_OP_BOR / jbe` would hand
	; `/` and `residuum` the unsigned rule and refuse `i32 / i32`.
	;
	; THE FALL-THROUGH THIS CLOSES WAS A REAL DEFECT, not a gap waiting on
	; a decision. Until this edit the second test read `ja .bin_div`, so
	; `atque` and `sive` -- above `deorsum`, and not `/` or `residuum` when
	; `.bin_div` looked -- reached `.bin_push` with NO admissibility test at
	; all: an expectation of any kind was pushed down to both operands and
	; the pending case of a bitwise word was simply unchecked. It was quiet
	; where `__chk_ty_binary`'s `rassert` was loud, which is why it outlived
	; the loud one; `tests/unit/chk_ty_bitops.asm`'s pending rows (a float
	; and a signed expectation under `atque`/`sive`) are what now hold it
	; shut, and they fail against the old code with zero diagnostics.
	cmp	ecx, AST_OP_AUT
	jb	.bin_div
	cmp	ecx, AST_OP_DEORSUM
	jbe	.bin_bitadm
	cmp	ecx, AST_OP_BAND
	jb	.bin_div
	cmp	ecx, AST_OP_BOR
	ja	.bin_div
  .bin_bitadm:
	mov	rdi, rbx
	mov	rsi, [chkt_tX]
	call	__chk_ty_unsigned
	test	eax, eax
	jnz	.bin_push
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_tX], rax
	jmp	.bin_push
  .bin_div:
	; `/` and `residuum` (§5.4's 2026-09-25 amendment). ONE rule for both,
	; `__chk_ty_divadm`, which is also `__chk_ty_binary`'s: an integer or
	; `mensura` expectation for either, a float one for `/` alone.
	; `rcx` still holds the operator -- the two arms above it either did
	; not run or ran no call -- and is handed on as the third argument, so
	; the asymmetry lives in one place rather than being restated here.
	;
	; `1 / 2` with a `u8` expectation now PUSHES `u8` down and types both
	; literals (it was EXS-E0305 at the operator until the amendment), and
	; `1.5 / 2.5` with a `u8` expectation is two EXS-E0308 at the
	; literals instead of one EXS-E0305 here: the operand kind is no
	; longer what is wrong with it, the literal CLASS is (§8.4 admits no
	; coercion between classes, `__chk_ty_fits`), and that is the same
	; answer `1.5 + 2.5` at `u8` has always given.
	cmp	ecx, AST_OP_DIV
	je	.bin_divadm
	cmp	ecx, AST_OP_REM
	jne	.bin_push
  .bin_divadm:
	mov	rdi, rbx
	mov	rsi, [chkt_tX]
	mov	rdx, rcx
	call	__chk_ty_divadm
	test	eax, eax
	jnz	.bin_push
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_tX], rax
  .bin_push:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_tX]
	call	__chk_ty_expect
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	mov	rdx, [chkt_tX]
	call	__chk_ty_expect
	mov	rax, [chkt_tX]
	jmp	.set

  .un:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]	; the unary operator
	mov	edx, [rax + AstNode.a]		; the operand
	mov	[chkt_bX], rdx
	cmp	ecx, AST_U_NEG
	jne	.un_prop
	; `-<operand>`: if the operand is an INT literal, its VALUE is negated,
	; so the signed range it must fit admits `2^(w-1)` (i8::MIN) and refuses
	; a bare positive of that magnitude -- `__chk_ty_fits`'s `neg` argument.
	; Anything else (a non-literal, a float literal) falls through to the
	; ordinary propagation, where the sign makes no difference to the check.
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_LIT
	jne	.un_prop
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_LIT_INT
	jne	.un_prop
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	mov	rdx, [chkt_tX]
	mov	rcx, 1				; negated
	call	__chk_ty_fits
	test	eax, eax
	jz	.un_nofit
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	mov	rdx, [chkt_tX]
	call	__chk_ty_setty			; type the operand literal
	mov	rax, [chkt_tX]
	jmp	.set
  .un_nofit:
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, [chkt_bX]
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	mov	rdx, r13
	call	__chk_ty_setty
	mov	rax, r13
	jmp	.set
  .un_prop:
	mov	rdi, rbx
	mov	rsi, [chkt_bX]
	mov	rdx, [chkt_tX]
	call	__chk_ty_expect
	mov	rax, [chkt_tX]

  .set:
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_setty
	mov	rax, r13
	return
  .out0:
	xor	eax, eax
	return
  .out:
	return
endp

; __chk_ty_fits(w, litnode, t) -> eax = 1 if the literal's value fits type `t`.
;
; The LITERAL'S OWN CLASS decides the arm as much as the type does, and the
; two never cross: an INT literal takes an `int` or `mensura`, a FLOAT
; literal takes a float, and `firma x: f32 = 1;` / `firma y: u8 = 1.5;` are
; both `EXS-E0308` -- spec §8.4 settled no suffixes and no coercion between
; literal classes, and a silent conversion here would be one. A literal is
; not a `textus` and not a struct either, and answering 0 here is what turns
; `firma s: textus = 3;` into `EXS-E0308` at the literal rather than a silent
; retype. The error type fits everything (no cascade, typed-ast.md
; section 2.2).
;
; THE FLOAT ARM IS WHERE A LITERAL BECOMES BITS. `__chk_ty_expr`'s
; `.lit_float` left the packed decimal pair in `konst` -- mantissa M
; (fifteen digits or fewer, so < 2^50) in the low fifty bits, decimal
; exponent E + 4096 above them -- and this arm unpacks it, hands it to
; rt/dec754.inc's `dec754_bits` (the one correctly-rounded step, integer
; arithmetic only; the why is that file's header) and OVERWRITES `konst`
; with the IEEE pattern that comes back. The lowering's `lwr_fconst` then
; reads raw bits, so the value the IR carries is converted, never packed.
;
; Two answers dec754 can give are `EXS-E0308` rather than a value, both
; spec §8.4's "a literal is finite" reading:
;   * the Inf pattern -- the literal is above the finite range of the
;     width (`1e309` as f64). Not caught earlier: the pack range admits
;     E up to 4095 precisely so THIS check is the one that fires, and
;     Inf stays reachable only by arithmetic;
;   * zero from a NONZERO mantissa -- every digit was significant and
;     the value still vanished (`1e-338` as f64): a precision hole, not
;     a value. A literal that IS zero (`0.0`, `0e-3`) packs M = 0 and is
;     legal; a SUBNORMAL is legal too -- it kept a bit (5e-324 -> 1).
; `chkt_negG` != 0 means the literal is the operand of a unary minus, so its
; value is NEGATED (`.un` in `__chk_ty_expect`). For a signed type that moves
; the admitted bound from `[0, 2^(w-1))` to `[0, 2^(w-1)]`: `-128: i8` is
; i8::MIN and fits, while a bare `128: i8` or `2147483648: i32` is OUT of
; range and is now `EXS-E0308` -- the signed path used to admit the magnitude
; `2^(w-1)` either way (a "known approximation"), so `i64 = 2^63` type-checked
; and the emitter's canonical iconst then reinterpreted the pattern as
; i64::MIN and RAN, a silent wrong value. The negated MIN still type-checks;
; whether the LOWERING can emit it for a sub-64 width is a separate, unfixed
; limitation (it lowers `-e` as `0 - e`, and `iconst iN 2^(w-1)` is not
; canonical) recorded in `docs/design/lowering.md`.
proc __chk_ty_fits, chkt_wG, chkt_nG, chkt_tG, chkt_negG
	uses	rbx, r12, r13, r14
	locals
		slot chkt_sG, dq
		slot chkt_cG, dq		; the literal's class
		slot chkt_mG, dq		; the float arm's mantissa
		slot chkt_wdG, dq		; ... and the target's width. NOT
						; `chkt_wG`: that is this routine's
						; FIRST PARAMETER, and `slot` binds
						; its name as a redefinable `=`
						; constant (macros/proc.inc), so a
						; slot by the same name silently
						; rebinds every later `[chkt_wG]`
						; -- including the one two lines
						; below that loads the work
						; pointer -- onto the local
						; instead, and the checker SEGVs
						; on the first call. Found by
						; running, on `redde 1.5;`
	endl
	mov	rbx, [chkt_wG]
	mov	r12, [chkt_nG]
	mov	r13, [chkt_tG]
	; the literal's class, read once -- both arms below ask it
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	mov	[chkt_cG], rcx
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ERROR
	je	.yes			; no cascade (typed-ast.md section 2.2)
	cmp	rax, AST_TY_FLOAT
	je	.floty
	cmp	rax, AST_TY_INT
	je	.int
	cmp	rax, AST_TY_MENSURA
	je	.mens
	xor	eax, eax
	return

  .floty:
	cmp	qword [chkt_cG], AST_LIT_FLOAT
	jne	.no			; an INT literal is not a float value
	; parse (M, E) directly from the literal text (up to 17 significant digits,
	; M < 2^57, E in [-4096, 4095]; issue #22)
	mov	rdi, rbx
	mov	rsi, r12
	call	chk_ty_floatval
	test	rcx, rcx
	jz	.no
	mov	[chkt_mG], rax			; the mantissa M
	mov	[chkt_sG], rdx			; the decimal exponent E
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.width
	call	__chk_ty_field
	mov	[chkt_wdG], rax
	mov	rdi, [chkt_mG]
	mov	rsi, [chkt_sG]
	mov	rdx, [chkt_wdG]
	call	dec754_bits
	; Inf: dec754's own per-width constants, so this cannot drift from
	; what that routine answers
	cmp	qword [chkt_wdG], 64
	jne	.f32inf
	mov	rcx, D75_F64_INF
	jmp	.chkinf
  .f32inf:
	mov	rcx, D75_F32_INF
  .chkinf:
	cmp	rax, rcx
	je	.no
	; zero from a nonzero mantissa: underflow ate every digit
	test	rax, rax
	jnz	.flok
	cmp	qword [chkt_mG], 0
	jne	.no
  .flok:
	; the bits are the value now -- overwrite the packed pair
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	mov	rdx, rax
	call	ast_konst_set
	jmp	.yes

  .mens:
	cmp	qword [chkt_cG], AST_LIT_INT
	jne	.no			; a float's packed pair is not a value
	mov	r14d, [rbx + ChkTyWork.wpb]
	xor	ecx, ecx		; unsigned
	jmp	.range
  .int:
	cmp	qword [chkt_cG], AST_LIT_INT
	jne	.no
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.width
	call	__chk_ty_field
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_signkind
	mov	rcx, rax

  .range:
	; `konst` already holds the value (`__chk_ty_expr`'s `.lit_int`).
	; A `push` across a `call` would leave `rsp` 8 off SysV's sixteen
	; (docs/asm-conventions.md 2), so the sign travels in a slot.
	mov	[chkt_sG], rcx
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_konst_get
	mov	rcx, [chkt_sG]
	test	rcx, rcx
	jnz	.signed
	; unsigned: value < 2^width. 64 is handled first, because `shl` by 64
	; is a no-op on x86 rather than a zero.
	cmp	r14, 64
	jae	.yes
	mov	rcx, r14
	mov	rdx, 1
	shl	rdx, cl
	cmp	rax, rdx
	jb	.yes
	jmp	.no
  .signed:
	; signed: a POSITIVE literal is in `[0, 2^(w-1))` (max `2^(w-1) - 1`); a
	; NEGATED one (`chkt_negG` != 0) is in `[0, 2^(w-1)]`, so i8::MIN = -128
	; fits and a bare `128: i8` does not. The magnitude is what reaches here
	; (the sign is the `Unary` above the literal, spec §5.2), so the sign
	; decides which bound, not which comparison value.
	;
	; NO `cmp w, 64 / jae .yes` SHORTCUT HERE, unlike the unsigned path above:
	; a signed type's bound is `2^(w-1)`, so `w-1` is at most 63 and `shl` is
	; always well-defined. The shortcut WOULD be a bug -- it admitted every
	; 64-bit pattern as an `i64`, so `i64 = 2^63` (and up to 2^64-1) type-
	; checked and then ran as a reinterpreted i64::MIN. The unsigned path
	; keeps the shortcut because there `2^w` with `w = 64` is the `shl` that
	; is a no-op on x86, and every 64-bit value genuinely is a `u64`.
	mov	rcx, r14
	dec	rcx
	mov	rdx, 1
	shl	rdx, cl				; 2^(w-1)
	cmp	rax, rdx
	jb	.yes				; value < 2^(w-1): fits either way
	ja	.no				; value > 2^(w-1): never
	cmp	qword [chkt_negG], 0		; value == 2^(w-1): only if negated
	jne	.yes
	jmp	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_signkind(w, t) -> eax = 1 if type `t` is a SIGNED integer.
proc __chk_ty_signkind, chkt_wH, chkt_tH
	locals
	endl
	mov	rsi, [chkt_tH]
	test	rsi, rsi
	jz	.no
	mov	rdi, [chkt_wH]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rax, [rdi + Ast.types.len]
	cmp	rsi, rax
	ja	.no
	call	ast_type_at
	movzx	eax, byte [rax + AstType.sign]
	cmp	eax, AST_SIGN_I
	jne	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_want(w, n, t) -- type expression `n` and require it to be `t`.
; `EXS-E0303` at `n` on a mismatch. Compatibility is EQUALITY OF INTERNED IDS
; (checker.md section 1.5: "No implicit conversion anywhere"), with the ERROR
; type compatible with everything so that one failure does not cascade.
proc __chk_ty_want, chkt_wW, chkt_nW, chkt_tW
	uses	rbx, r12, r13
	locals
		slot chkt_yW, dq
	endl
	mov	rbx, [chkt_wW]
	mov	r12, [chkt_nW]
	mov	r13, [chkt_tW]
	; AN ARRAY LITERAL TAKES THE EXPECTATION BEFORE IT IS TYPED, because
	; what the expectation has to reach is its ELEMENTS -- see
	; `__chk_ty_arraylit`'s header. Everything else is typed first and
	; compared after, which is what the rest of this routine does.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_arraykind
	test	eax, eax
	jz	.ctorq
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_ty
	test	rax, rax
	jnz	.plain			; typed already: compare, never re-type
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_arraylit
	mov	[chkt_yW], rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_ty_setty
	mov	rax, [chkt_yW]
	jmp	.have
  .ctorq:
	; A CONSTRUCTOR TAKES THE EXPECTATION TOO: a generic sum's type
	; arguments come from it when the constructor does not write them
	; (sum.inc's header, D5).
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_isctor
	test	rax, rax
	jz	.plain
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_ty
	test	rax, rax
	jnz	.plain
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_ctor
	mov	[chkt_yW], rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_ty_setty
	mov	rax, [chkt_yW]
	jmp	.have
  .plain:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_expr
	test	rax, rax
	jnz	.have
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_expect
  .have:
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r12
	call	__chk_ty_settled
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r13
	mov	rcx, r12
	call	__chk_ty_same
	return
endp

; __chk_ty_same(w, got, want, n) -> rax = `got`; `EXS-E0303` at `n` when the
; two interned ids differ and neither is the error type. Function types
; (`AST_TY_FN`) are compared structurally on (width, row, params+result) because
; `AstType.a` is an `Ast.extra` offset and two identical signatures intern at
; different offsets.
proc __chk_ty_same, chkt_wY, chkt_gY, chkt_tY, chkt_nY
	uses	rbx, r12, r13, r14
	locals
		slot chkt_a1Y, dd
		slot chkt_a2Y, dd
		slot chkt_n1Y, dd
		slot chkt_r1Y, dd
		slot chkt_iY,  dd
	endl
	mov	rbx, [chkt_wY]
	mov	r12, [chkt_gY]
	mov	r13, [chkt_tY]
	cmp	r12, r13
	je	.out
	cmp	r12, 1
	je	.out			; AST_TY_ERROR: already diagnosed
	cmp	r13, 1
	je	.out
	test	r13, r13
	jz	.out
	; Structural check for two AST_TY_FN types (same width, row, params+result)
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_FN
	jne	.mismatch
	mov	ecx, [rax + AstType.a]
	mov	[chkt_a1Y], ecx
	mov	ecx, [rax + AstType.width]
	mov	[chkt_n1Y], ecx
	mov	ecx, [rax + AstType.b]
	mov	[chkt_r1Y], ecx
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_FN
	jne	.mismatch
	mov	ecx, [rax + AstType.width]
	cmp	ecx, [chkt_n1Y]
	jne	.mismatch
	mov	ecx, [rax + AstType.b]
	cmp	ecx, [chkt_r1Y]
	jne	.mismatch
	mov	ecx, [rax + AstType.a]
	mov	[chkt_a2Y], ecx
	mov	dword [chkt_iY], 0
  .fnloop:
	mov	eax, [chkt_iY]
	cmp	eax, [chkt_n1Y]
	ja	.out			; checked 0..nparams (params + result)
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_a1Y]
	add	esi, eax
	call	ast_extra_at
	mov	r14d, eax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_a2Y]
	add	esi, [chkt_iY]
	call	ast_extra_at
	cmp	eax, r14d
	jne	.mismatch
	inc	dword [chkt_iY]
	jmp	.fnloop
  .mismatch:
	mov	rdi, rbx
	mov	rsi, 303
	mov	rdx, [chkt_nY]
	call	__chk_ty_raise
  .out:
	mov	rax, r12
	return
endp

; =============================================================================
; spec §4.2: `sicut` is the only row polymorphism
; =============================================================================
; checker.md section 2.1 rule 3 is TWO claims, and only the second was built:
; *"A parameter named by `sicut f` accepts an argument of any row and
; substitutes it (spec §4.2, positionally: `RowItem.d` = ordinal); every other
; parameter's row must be EQUAL."* `__chk_ty_same` above is the second claim --
; equality of interned ids, rows included, which is what makes a row part of the
; calling convention with no adapter thunk (checker.md section 1.5). These three
; routines are the first, and they are reached from exactly one place:
; `__chk_ty_call`'s argument loop, for an argument whose parameter the callee's
; own declared row names with `sicut`.
;
; §14 entry 10 is the case. `applica(v: f32, f: functio(f32) -> f32) -> f32
; poscit alloc, sicut f` is §4.2's own worked example of a HOF written
; CORRECTLY; `exterior` forwarding `nocens` (which needs `rete`) into it is the
; violation, and it is `EXS-E0421` at `exterior`, raised by pass 3 after
; substitution. Before this, the call ALSO got `EXS-E0303` here, because
; `nocens`'s type carries the row `{rete}` and `f`'s parameter type carries the
; empty one. Two codes for one fault; measured.
;
; NOT A SUBSET TEST, AND NOT A COERCION. The argument's row is not compared
; against anything at this call site -- it TRAVELS, into pass 3's substitution
; of ordinal `i` by argument `i`'s row (checker.md section 2.3), which is where
; the authority becomes visible to `exterior`'s own declared row. What is
; compared here is everything else about the two function types: parameter
; count, parameter type ids, result type id.

; __chk_ty_issicut(w, fnty, ord) -> rax = 1 when `fnty` is a function type
; whose declared row names parameter `ord` with `sicut`.
;
; The row is `AstType.b`; `__chk_row_masks` (checker/rows/intern.inc) turns a
; row id into an eleven-bit atom mask and a 64-bit ORDINAL mask, and an ordinal
; item is exactly a `sicut` item (`chk_row_of_node`'s `.sicut` arm sets
; `CHK_ROW_ORD`). A forward call into `rows/` from `types/`, like the
; `chk_row_of_node` and `chk_row_empty` calls sig.inc already makes.
proc __chk_ty_issicut, chkt_wSC, chkt_tSC, chkt_oSC
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wSC]
	mov	rdi, rbx
	mov	rsi, [chkt_tSC]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	jne	.no
	mov	rax, [chkt_oSC]
	mov	rcx, CHK_ROW_ORD_MAX
	cmp	rax, rcx
	jae	.no			; `bt` on a register takes the shift
					; modulo 64, so an ordinal this pass
					; could never have interned must not
					; reach it
	mov	rdi, rbx
	mov	rsi, [chkt_tSC]
	mov	rdx, AstType.b
	call	__chk_ty_field
	test	rax, rax
	jz	.no			; row 0 reads as the empty row
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	__chk_row_masks		; rdx = the ordinal mask
	mov	rcx, [chkt_oSC]
	bt	rdx, rcx
	jnc	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_fneqnorow(w, got, want) -> rax = 1 when both are function types with
; the same parameter count, the same parameter type ids and the same result
; type id -- whatever their rows.
;
; ELEMENT BY ELEMENT, NOT BY RE-INTERNING WITH THE OTHER'S ROW, and that is
; forced rather than chosen: `ast_type_intern`'s key is all sixteen bytes of
; `AstType`, `AstType.a` of an `fn` type is an `Ast.extra` OFFSET, and
; `ast_list_emit` appends a fresh run for every list it emits. Two structurally
; identical function types written in two places therefore already have two
; ids, so substituting a row and comparing ids would answer "different" for
; every pair. That is a defect of its own, wider than `sicut` -- see
; checker.md's findings -- and this routine is written so as not to depend on
; the answer to it.
proc __chk_ty_fneqnorow, chkt_wFQ, chkt_gFQ, chkt_tFQ
	uses	rbx, r12
	locals
		slot chkt_nFQ, dq
		slot chkt_iFQ, dq
		slot chkt_aFQ, dq
		slot chkt_bFQ, dq
	endl
	mov	rbx, [chkt_wFQ]
	mov	rdi, rbx
	mov	rsi, [chkt_gFQ]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	jne	.no
	mov	rdi, rbx
	mov	rsi, [chkt_tFQ]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	jne	.no
	mov	rdi, rbx
	mov	rsi, [chkt_gFQ]
	mov	rdx, AstType.width
	call	__chk_ty_field
	mov	[chkt_nFQ], rax
	mov	rdi, rbx
	mov	rsi, [chkt_tFQ]
	mov	rdx, AstType.width
	call	__chk_ty_field
	cmp	rax, [chkt_nFQ]
	jne	.no
	mov	rdi, rbx
	mov	rsi, [chkt_gFQ]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	[chkt_aFQ], rax
	mov	rdi, rbx
	mov	rsi, [chkt_tFQ]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	[chkt_bFQ], rax
	mov	qword [chkt_iFQ], 0
  .item:
	mov	rax, [chkt_iFQ]
	cmp	rax, [chkt_nFQ]		; the parameters, then the RESULT, which
	ja	.yes			; `chk_ty_sigs` pushes at index n
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_aFQ]
	add	rsi, [chkt_iFQ]
	call	ast_extra_at
	mov	r12, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_bFQ]
	add	rsi, [chkt_iFQ]
	call	ast_extra_at
	cmp	rax, r12
	jne	.no
	inc	qword [chkt_iFQ]
	jmp	.item
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_wantsicut(w, n, t) -> rax = `n`'s type. `__chk_ty_want`, except that
; a function type equal to `t` apart from its row is accepted.
;
; An ARRAY LITERAL argument goes through `__chk_ty_want` unchanged: it needs the
; expectation before it is typed (that routine's header), it can never be a
; function value, and so the ordinary diagnostic is the right one for it.
proc __chk_ty_wantsicut, chkt_wSW, chkt_nSW, chkt_tSW
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wSW]
	mov	r12, [chkt_nSW]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_arraykind
	test	eax, eax
	jz	.plain
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_tSW]
	call	__chk_ty_want
	return
  .plain:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_expr
	test	rax, rax
	jnz	.have
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_tSW]
	call	__chk_ty_expect
  .have:
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r12
	call	__chk_ty_settled
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_tSW]
	call	__chk_ty_fneqnorow
	test	eax, eax
	jnz	.out
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_tSW]
	mov	rcx, r12
	call	__chk_ty_same
  .out:
	mov	rax, r13
	return
endp

; __chk_ty_path_expr(w, n) -> rax = the type a `Path` in EXPRESSION position
; denotes. `Path.d` is pass 1's answer, or -- for a prelude name -- this pass's
; tagged one.
proc __chk_ty_path_expr, chkt_wA, chkt_nA
	uses	rbx, r12, r13, r14
	locals
		slot chkt_sA, dq
		slot chkt_yA, dq
	endl
	mov	rbx, [chkt_wA]
	mov	r12, [chkt_nA]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	[chkt_sA], rax
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]

	test	r13, r13
	jnz	.have
	; pass 1 already raised `EXS-E0301` here (its `__chk_path`, expression
	; position) -- unless the name is the prelude's, which pass 1 could not
	; know. `chk_ty_prelude_lookup` is the hook it left; if the wiring in
	; `chk_prelude_lookup` is in place this branch never sees a prelude
	; name, and if it is not, this is where the difference shows.
	mov	rdi, rbx
	mov	rsi, [chkt_sA]
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	rdi, rbx
	mov	rsi, rcx
	lea	rdx, [chk_ty_pre_names]
	mov	rcx, CHK_TY_PRE_NAMES_LEN
	call	__chk_ty_pool
	mov	r14, rax			; the row, before the type test
	mov	rdi, rax
	call	__chk_ty_pre_is_type		; `Scriptor` or `Lector` (prim.inc)
	test	eax, eax
	jz	.unres
	mov	r13d, r14d
	or	r13d, CHK_TY_PRELUDE
	mov	rdi, rbx
	mov	rsi, [chkt_sA]
	mov	rdx, r13
	call	__chk_ty_setd
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_setd
	jmp	.have
  .unres:
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.setseg

  .have:
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jz	.decl
	mov	rdi, rbx
	mov	rsi, r13
	and	rsi, CHK_TY_PRE_MASK
	call	chk_ty_prelude_type
	jmp	.setseg

  .decl:
	; spec §5.4 / `EXS-E0341`: an accumulator is WRITE-ONLY inside its own
	; iteration. `__chk_ty_assign` types its target without coming through
	; here, so every path that reaches this point is a READ.
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	r14d, byte [rax + AstDecl.kind]
	mov	eax, [rax + AstDecl.ty]
	mov	[chkt_yA], rax		; a slot, not a `push`: two `call`s follow
					; and SysV wants `rsp` 16-aligned at each
	cmp	r14d, AST_D_ACCUM
	jne	.notacc
	cmp	dword [rbx + ChkTyWork.wcon], 0
	je	.notacc
	; ... AND ONLY INSIDE ITS OWN ITERATION. `wcon` counts every enclosing
	; `contrahe` loop, so on its own it makes a read of an INNER loop's
	; finished accumulator -- the outer loop contributing the inner result,
	; which is the whole point of nesting two of them -- a spurious
	; `EXS-E0341`. The declaration's type is the discriminator:
	; `__chk_ty_forfin` replaces the `red` handle with F the moment the
	; accumulator's own loop closes, so `red` means "still open".
	mov	rdi, rbx
	mov	rsi, [chkt_yA]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_RED
	jne	.notacc
	mov	rdi, rbx
	mov	rsi, 341
	mov	rdx, r12
	call	__chk_ty_raise
	; and the read ANSWERS THE ERROR TYPE, not the handle. `red` is not a
	; type any operator admits, so answering it made one illegal read cascade
	; into an `EXS-E0303` at every operand beside it and a third at whatever
	; the enclosing statement wanted -- three codes for one edit, which
	; spec §8.3's "one class each" argues against. Error in, silence after:
	; typed-ast.md section 2.2's rule, which is why the error type is id 1.
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_yA], rax
  .notacc:
	; `EXS-E0307`, definite assignment (spec §13's note): a binding declared
	; without an initializer and read before any assignment.
	cmp	r14d, AST_D_BINDING
	jne	.notdef
	lea	rdi, [rbx + ChkTyWork.wdef]
	mov	rsi, r13
	call	vec_get
	movzx	ecx, byte [rax]
	cmp	ecx, CHK_TY_D_UNSET
	jne	.notdef
	mov	rdi, rbx
	mov	rsi, 307
	mov	rdx, r12
	call	__chk_ty_raise
	lea	rdi, [rbx + ChkTyWork.wdef]
	mov	rsi, r13
	call	vec_get
	mov	byte [rax], CHK_TY_D_SET	; report once, not once per read
  .notdef:
	mov	rax, [chkt_yA]
	test	rax, rax
	jnz	.setseg
	mov	rdi, rbx
	call	__chk_ty_err

  .setseg:
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, [chkt_sA]
	mov	rdx, r14
	call	__chk_ty_setty
	mov	rax, r14
	return
endp

; __chk_ty_index(w, n) -> rax = the type of `base[i]`.
;
; `EXS-E0311` IS FIRST AND THE INDEX IS NOT TYPED. checker.md section 2.6:
; "`t[0]` with `t: textus` is `EXS-E0311` at the `Index` node BEFORE the index
; is typed" -- spec §5.1's whole point is that `textus` has no integer index at
; all, so a diagnostic about the index would be about the wrong thing.
proc __chk_ty_index, chkt_wN, chkt_nN
	uses	rbx, r12, r13, r14
	locals
		slot chkt_aN, dq
		slot chkt_bN, dq
	endl
	mov	rbx, [chkt_wN]
	mov	r12, [chkt_nN]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_aN], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bN], rcx

	mov	rdi, rbx
	mov	rsi, [chkt_aN]
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_aN]
	call	__chk_ty_settled
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	mov	r14, rax

	cmp	r14, AST_TY_TEXTUS
	je	.e0311
	cmp	r14, AST_TY_ACIES
	je	.acies
	cmp	r14, AST_TY_OCTETI
	je	.octeti
	cmp	r14, AST_TY_ERROR
	je	.err
	; spec §5.1: `octeti` `scalares` `grapha` are VIEWS with methods, not
	; indexable aggregates; nothing else in §5 defines `[]` at all.
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	jmp	.err

  .e0311:
	mov	rdi, rbx
	mov	rsi, 311
	mov	rdx, r12
	call	__chk_ty_raise
	; and the index is NOT typed -- see this routine's header
	mov	rdi, rbx
	call	__chk_ty_err
	return

  .acies:
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, [chkt_bN]
	mov	rdx, r14
	call	__chk_ty_want
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.a
	call	__chk_ty_field
	return

  .octeti:
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, [chkt_bN]
	mov	rdx, r14
	call	__chk_ty_want
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	return

  .err:
	mov	rdi, rbx
	mov	rsi, [chkt_bN]
	call	__chk_ty_expr
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_arraylit(w, n, want) -> rax = the type of an array literal, in
; either of spec §8.6's two forms, given the EXPECTED type `want` (0 where the
; position supplies none).
;
; WHY THE EXPECTATION IS AN ARGUMENT AND NOT A LATER CHECK. Everywhere else in
; this pass an expectation reaches a pending literal through
; `__chk_ty_expect`, which descends `Lit`, `Binary` and `Unary`. An array
; literal is none of those and its ELEMENTS are what the expectation has to
; reach: `firma a: acies<u8, 3> = [1, 2, 3];` must type three `u8`s, and
; `firma a: acies<u8, 3> = [1, x, 3];` with `x: u16` must be `EXS-E0303` AT
; `x` -- the offending element -- and not one mismatch at the whole literal.
; So `__chk_ty_want` hands the expectation in here BEFORE the literal is
; typed, and `__chk_ty_expr` passes 0 for a position that has none.
;
; THE ELEMENT TYPE, in the order the rules apply:
;   1. the expected type's element type, if the expectation is an `acies`;
;   2. otherwise the first element whose type is SETTLED -- every other
;      element is then checked against it (`EXS-E0303` at that element) and
;      every pending one takes it, exactly as the other operand of a `Binary`
;      does;
;   3. otherwise nothing settles it and the literal is `EXS-E0308` at itself,
;      for the same reason a lone `1` in a position with no expectation is:
;      "literal cannot be typed".
;
; THE COUNT IS PART OF THE TYPE (spec §5.4), so a length mismatch needs no
; rule of its own: the literal's type is `acies<T, n>` with `n` the number of
; elements written, and `__chk_ty_want`'s `__chk_ty_same` reports the
; difference from `acies<T, 17>` as `EXS-E0303` by id inequality, like any
; other pair of types.
;
; ADMITTED ELEMENT TYPES are the integer types (`uN`, `iN`, `mensura`), the
; float types (`f32`/`f64`, with the float wave) and `@transitus` structs;
; anything else -- a `textus`, a plain struct, an `acies` (so a nested
; `[[1, 2], [3, 4]]` is refused today), a reference -- is `EXS-E0305` at the
; literal, once. The restriction is what the lowering can actually store
; element by element; widening it is a lowering change first and a checker
; change second -- which is the order the float admission went in.
proc __chk_ty_arraylit, chkt_wAL, chkt_nAL, chkt_qAL
	uses	rbx, r12, r13, r14
	locals
		slot chkt_kAL, dq	; the node kind
		slot chkt_oAL, dq	; the element list offset / the element
		slot chkt_cAL, dq	; the element count
		slot chkt_eAL, dq	; the element type
		slot chkt_iAL, dq
		slot chkt_xAL, dq
	endl
	mov	rbx, [chkt_wAL]
	mov	r12, [chkt_nAL]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.kind]
	mov	[chkt_kAL], rcx
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_oAL], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_cAL], rcx
	mov	qword [chkt_eAL], 0

	; ---- what the position expects ---------------------------------------
	cmp	qword [chkt_qAL], 0
	je	.count
	cmp	qword [chkt_qAL], 1
	je	.count			; the error type: no cascade
	mov	rdi, rbx
	mov	rsi, [chkt_qAL]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	je	.wantacies
	; `firma x: u8 = [1, 2];` -- the expectation is not an array at all.
	; `EXS-E0303` here, at the literal, rather than the `EXS-E0308` the
	; element rule would give: nothing about the ELEMENTS is wrong.
	mov	rdi, rbx
	mov	rsi, 303
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_eAL], rax
	jmp	.count
  .wantacies:
	mov	rdi, rbx
	mov	rsi, [chkt_qAL]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	[chkt_eAL], rax

	; ---- the repeat form's count ------------------------------------------
  .count:
	cmp	qword [chkt_kAL], AST_ARRAYREP
	jne	.list
	mov	rdi, rbx
	mov	rsi, [chkt_cAL]
	call	__chk_ty_kind
	cmp	rax, AST_LIT
	jne	.rep_bad
	mov	rdi, rbx
	mov	rsi, [chkt_cAL]
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_LIT_INT
	jne	.rep_bad
	mov	rdi, rbx
	mov	rsi, [chkt_cAL]
	call	chk_ty_litval
	test	rdx, rdx
	jz	.rep_bad
	; a count of 0, or one past what `AstType.width` holds, is a literal
	; this position cannot be typed with -- `EXS-E0308`, spec §13's
	; "literal cannot be typed or does not fit its width". `[]` is refused
	; by the parser and `[e; 0]` is the same array.
	test	rax, rax
	jz	.rep_bad
	cmp	rax, 0x7FFFFFFF
	ja	.rep_bad
	mov	[chkt_cAL], rax
	mov	qword [chkt_xAL], 1	; one element expression, `a`
	jmp	.elems
  .rep_bad:
	mov	rdi, rbx
	mov	rsi, [chkt_cAL]
	call	__chk_ty_kind
	cmp	rax, AST_ERROR
	je	.rep_quiet		; the parser already said so
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, [chkt_cAL]
	call	__chk_ty_raise
  .rep_quiet:
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_eAL], rax
	mov	qword [chkt_cAL], 1
	mov	qword [chkt_xAL], 1
	jmp	.elems

  .list:
	; `[]` -- the parser reported it (`EXS-E0201`); nothing more is owed
	cmp	qword [chkt_cAL], 0
	jne	.list_ok
	mov	rdi, rbx
	call	__chk_ty_err
	return
  .list_ok:
	mov	qword [chkt_xAL], 0	; the elements are a list at `a`

	; ---- the elements ------------------------------------------------------
  .elems:
	cmp	qword [chkt_eAL], 0
	jne	.known
	; No expectation: the first SETTLED element decides.
	mov	qword [chkt_iAL], 0
  .scan:
	mov	rax, [chkt_iAL]
	cmp	rax, [chkt_cAL]
	jae	.scanned
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_iAL]
	call	__chk_ty_elemat
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_expr
	test	rax, rax
	jz	.scan_next
	cmp	qword [chkt_eAL], 0
	jne	.scan_next
	mov	[chkt_eAL], rax
  .scan_next:
	inc	qword [chkt_iAL]
	cmp	qword [chkt_xAL], 0
	jne	.scanned		; the repeat form has ONE element
	jmp	.scan
  .scanned:
	cmp	qword [chkt_eAL], 0
	jne	.settle
	; every element still pending, and nothing to settle them with
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	[chkt_eAL], rax
  .settle:
	; second walk: a pending element takes the type, a settled one is
	; compared with it (`EXS-E0303` at the element)
	mov	qword [chkt_iAL], 0
  .settle_one:
	mov	rax, [chkt_iAL]
	cmp	rax, [chkt_cAL]
	jae	.admit
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_iAL]
	call	__chk_ty_elemat
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_ty
	mov	r14, rax
	test	r14, r14
	jnz	.settle_cmp
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_eAL]
	call	__chk_ty_expect
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r13
	call	__chk_ty_settled
	jmp	.settle_next
  .settle_cmp:
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, [chkt_eAL]
	mov	rcx, r13
	call	__chk_ty_same
  .settle_next:
	inc	qword [chkt_iAL]
	cmp	qword [chkt_xAL], 0
	jne	.admit			; the repeat form has ONE element
	jmp	.settle_one
	; An expectation was supplied: every element is typed against it
	; directly, so a mismatch lands on the element.
  .known:
	mov	qword [chkt_iAL], 0
  .known_one:
	mov	rax, [chkt_iAL]
	cmp	rax, [chkt_cAL]
	jae	.admit
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkt_iAL]
	call	__chk_ty_elemat
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_eAL]
	call	__chk_ty_want
	inc	qword [chkt_iAL]
	cmp	qword [chkt_xAL], 0
	jne	.admit
	jmp	.known_one

	; ---- the element type, and the answer ----------------------------------
  .admit:
	mov	rdi, rbx
	mov	rsi, [chkt_eAL]
	call	__chk_ty_elemadm
	test	eax, eax
	jnz	.build
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	return
  .build:
	cmp	qword [chkt_eAL], 1
	je	.err			; the error type: no `acies` of it
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_ACIES
	mov	rdx, [chkt_eAL]
	mov	rcx, [chkt_cAL]
	call	ast_type_una
	return
  .err:
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_elemat(w, n, i) -> rax = element `i` of array literal `n`: the
; `i`th entry of the list for `[e1, …, en]`, and `a` itself -- once -- for
; `[e; N]`, whose single element expression is evaluated once however large
; the count is (spec §8.6).
proc __chk_ty_elemat, chkt_wEA, chkt_nEA, chkt_iEA
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wEA]
	mov	r12, [chkt_nEA]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.kind]
	mov	edx, [rax + AstNode.a]
	cmp	ecx, AST_ARRAYREP
	je	.one
	mov	rdi, [rbx + ChkTyWork.wtre]
	lea	rsi, [rdx]
	add	rsi, [chkt_iEA]
	call	ast_extra_at
	return
  .one:
	mov	rax, rdx
	return
endp

; __chk_ty_rootmut(w, n) -> eax = 1 if the PLACE `n` may be written through,
; judged on the binding at its root: `a[i] = v` and `s.f = v` write `a` and
; `s`, so a `firma` root is `EXS-E0306` exactly as `a = v` on the same binding
; is (spec §4.1 rule 7). `__chk_ty_isplace` (member.inc) answers a different
; question -- whether the target is a place at all -- and answered `yes` for a
; `firma` array's element, which is how `firma a: acies<u16, 4> = [0; 4];
; a[2] = y;` type-checked until array literals gave anyone a way to write one.
;
; A DEREFERENCE STOPS THE WALK, and answers "writable": `*p = v` writes what
; `p` points at, not `p`, and `firma p: *u8` is an immutable POINTER to a
; mutable place.
;
; `[OPEN]`: a PARAMETER root is still writable here. Spec §6.3 rule 3 makes
; parameters borrowed and `docs/design/ssa-ir.md` 2.9 makes an aggregate
; argument read-only to the callee, so `functio f(v: acies<u8, 2>) { v[0] = 1;
; }` should be refused too -- but that is a rule about parameters, not about
; array literals, it needs its own reading of §6.3, and no fixture in this
; tree exercises it either way. Widening this routine is that change, not
; this one.
proc __chk_ty_rootmut, chkt_wRM, chkt_nRM
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wRM]
	mov	r12, [chkt_nRM]
  .walk:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_MEMBER
	je	.down
	cmp	rax, AST_INDEX
	je	.down
	cmp	rax, AST_PATH
	je	.path
	cmp	rax, AST_UNARY
	je	.unary
	jmp	.yes			; anything `__chk_ty_isplace` already
					; refused
  .unary:
	; A DEREFERENCE stops the walk, because `*p = v` writes what `p` points
	; at and not `p` -- `firma p: *u8` is an immutable POINTER to a mutable
	; place. That is right for `*T`, and it was wrong for `&T`: an
	; IMMUTABLE borrow points at a place the callee may not write, so
	; `(*v)[0] = 1` through a `&acies<u8, 4>` was accepted and made
	; `&mutabilis` decoration rather than a permission (measured while
	; landing ADR 0016 decision 1).
	;
	; So: a deref through a path whose declaration is an immutable borrow is
	; refused; everything else still stops the walk and answers writable.
	; A deref of anything that is not a plain path keeps the old answer,
	; which is the conservative direction and is `[OPEN]` -- there is no way
	; to write one today that reaches here.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_U_DEREF
	jne	.yes
	mov	r12d, [rax + AstNode.a]		; the dereferenced operand
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_PATH
	jne	.yes
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.yes
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.yes
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.ty]
	test	ecx, ecx
	jz	.yes
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, ecx
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_BORROW
	jne	.yes
	cmp	byte [rax + AstType.sign], 0
	je	.no			; an immutable borrow
	jmp	.yes
  .down:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	r12, rcx
	jmp	.walk
  .path:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.yes			; unresolved: pass 1 said so already
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.yes
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_BINDING
	je	.binding
	; A PARAMETER root is not writable. This closes the `[OPEN]` in this
	; routine's own header, and it closes a defect rather than merely
	; tightening a rule: until this line, `firma b: acies<u8, 4> = [65; 4];
	; imple(b);` where `imple` does `v[0] = 90` COMPILED AND MUTATED `b`
	; (measured at e8de1aa -- it printed the 90). The direct write
	; `b[0] = 90` on the same binding was already `EXS-E0306`, so
	; immutability was enforced on the syntax of an assignment and not on
	; the storage, and any function taking an aggregate could launder a
	; write to a `firma` binding through a call.
	;
	; ADR 0016 decision 2. The rule that makes this the right answer is
	; `docs/design/ssa-ir.md` section 2.9's -- an aggregate parameter is a
	; `ptr` to caller-owned storage the callee reads and never writes -- and
	; NOT spec section 6.3 decision 3, which six places in this tree cite
	; for it and which is one sentence about retains.
	;
	; ADR 0016's `&mutabilis T` is the marked exception, and when it lands
	; this becomes a test of the parameter's type rather than a flat refusal.
	; It is a flat refusal first, deliberately: the defect is worth closing
	; on its own, and a fix that waits for a feature is a fix that ships late.
	cmp	ecx, AST_D_PARAM
	jne	.yes
	; A parameter is writable only when its type is a MUTABLE borrow,
	; `&mutabilis T` (ADR 0016 decision 1). Every other parameter answers
	; "no", which is the defect fix above.
	mov	ecx, [rax + AstDecl.ty]
	test	ecx, ecx
	jz	.no			; untyped: pass 2 said so already
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, ecx
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_BORROW
	jne	.no
	cmp	byte [rax + AstType.sign], 0
	je	.no			; `&T` -- an IMMUTABLE borrow
	jmp	.yes
  .binding:
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_MUTABILIS
	jz	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_rootdecl(w, n) -> rax = the declaration id at the root of place `n`,
; or 0 when it has none (unresolved, a prelude reference, or an expression that
; is not a place at all).
;
; This is `__chk_ty_rootmut`'s spine and NOT a refactor of it. That routine
; fuses the walk with a verdict, and its dereference arm deliberately stops and
; answers rather than continuing -- eleven rows of
; `tests/unit/chk_ty_param_write.asm` pin exactly that behaviour. Duplicating
; seven instructions is cheaper than risking them, and the two answer different
; questions: "may this be written through" there, "which binding is this"
; here.
;
; A DEREFERENCE CONTINUES THE WALK here, which is the one deliberate
; difference: `EXS-E0310` asks whether two arguments name the same storage, and
; `(*p)[0]` and `*p` both name what `p` points at, so `p` is the root of both.
; ADR 0016 decision 5 records that the rule compares root bindings and sees
; neither offsets nor aliasing through a `refero`.
proc __chk_ty_rootdecl, chkt_wRD, chkt_nRD
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wRD]
	mov	r12, [chkt_nRD]
  .walk:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_MEMBER
	je	.down
	cmp	rax, AST_INDEX
	je	.down
	cmp	rax, AST_UNARY
	je	.unary
	cmp	rax, AST_PATH
	je	.path
	jmp	.none
  .down:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	r12, rcx
	jmp	.walk
  .unary:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_U_DEREF
	jne	.none
	mov	ecx, [rax + AstNode.a]
	mov	r12, rcx
	jmp	.walk
  .path:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.d]
	test	ecx, ecx
	jz	.none			; unresolved: pass 1 said so already
	mov	rdi, rcx
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.none			; a prelude reference is not a binding
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	eax, [rax + AstNode.d]
	return
  .none:
	xor	eax, eax
	return
endp

; __chk_ty_mutroot(w, n) -> eax = 1 if place `n`'s root is a `mutabilis`
; BINDING. A parameter root can never satisfy this: `ast/from_cst.inc`'s
; `.param` arm builds a `Decl` with no flags at all, so `AST_F_MUTABILIS` is
; never set on one. That is deliberate for now and makes re-borrowing -- passing
; a `&mutabilis` parameter onward as another `&mutabilis` argument -- a
; refusal; ADR 0016 does not discuss re-borrowing and this is the conservative
; direction. `[OPEN]`
proc __chk_ty_mutroot, chkt_wMR, chkt_nMR
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wMR]
	mov	rdi, rbx
	mov	rsi, [chkt_nMR]
	call	__chk_ty_rootdecl
	test	eax, eax
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, eax
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_BINDING
	jne	.no
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_MUTABILIS
	jz	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_arraykind(w, n) -> eax = 1 if node `n` is an array literal in
; either form. The one question `__chk_ty_want` asks before it types anything.
proc __chk_ty_arraykind, chkt_wAK, chkt_nAK
	locals
	endl
	mov	rdi, [chkt_wAK]
	mov	rsi, [chkt_nAK]
	call	__chk_ty_kind
	cmp	rax, AST_ARRAYLIT
	je	.yes
	cmp	rax, AST_ARRAYREP
	je	.yes
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; __chk_ty_elemadm(w, t) -> eax = 1 if `t` may be an array literal's element
; type: an integer (`uN`/`iN`), a float (`f32`/`f64`, admitted with the float
; wave -- `__lwr_lit` now lowers a float element the same way it lowers one
; anywhere else, so the lowering can store it element by element, which is
; the restriction's whole reason), `mensura`, a `@transitus` struct, or the
; error type (no cascade). A `@transitus` struct OF FLOATS is still not
; expressible -- that is rows/layout.inc's field-kind rule (spec §5.2), a
; property of the STRUCT and not of the element position, and it fires before
; this routine is ever asked. See `__chk_ty_arraylit`'s header for why the
; set is this narrow.
proc __chk_ty_elemadm, chkt_wEM, chkt_tEM
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wEM]
	mov	r12, [chkt_tEM]
	test	r12, r12
	jz	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_INT
	je	.yes
	cmp	rax, AST_TY_FLOAT
	je	.yes
	cmp	rax, AST_TY_MENSURA
	je	.yes
	cmp	rax, AST_TY_ERROR
	je	.yes
	cmp	rax, AST_TY_STRUCT
	jne	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	mov	r12d, [rax + AstType.a]		; the struct's declaration
	mov	rdi, r12
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.no				; the prelude's `Scriptor`
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_TRANSITUS
	jz	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_unsigned(w, t) -> eax = 1 if type `t` may be an operand of `aut`,
; `sursum` or `deorsum`: an UNSIGNED INTEGER (spec §5.4, "Unsigned operands
; only. An `iN`, a float, or anything else on either side is `EXS-E0305`").
;
; WHICH TYPES THAT IS, and the one reading it took:
;   - `uN` at every admitted width, `u1` included -- `AST_TY_INT` with
;     `AST_SIGN_U`. A byte-ordered `u16:maior` is still an unsigned integer
;     and is admitted here; whether a VALUE can carry an order at all is
;     spec §5.2's (D2: "no value has one"), and mixing it with a plain `u16`
;     is `EXS-E0303` by id inequality like any other pairing.
;   - `mensura`. Spec §5.2 calls it "`mensura` (`usize`)" -- an unsigned
;     integer of the target's width -- and nothing in §5.4 carves it out.
;     It keeps its own kind (prim.inc, `__chk_ty_mensura`), so admitting it
;     is a separate line and not a consequence of the `uN` test; and because
;     it is its own id, `n sursum 1` types the `1` as `mensura` and
;     `n aut x` with `x: u64` is `EXS-E0303`, which is §5.2's "explicit
;     widening that names the target assumption" doing its job.
;   - the ERROR type, so that one failure does not cascade (typed-ast.md
;     section 2.2).
; Everything else -- `iN`, `f32`/`f64`, `textus`, pointers, aggregates,
; `unit` -- answers 0.
proc __chk_ty_unsigned, chkt_wU2, chkt_tU2
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wU2]
	mov	r12, [chkt_tU2]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_MENSURA
	je	.yes
	cmp	rax, AST_TY_ERROR
	je	.yes
	cmp	rax, AST_TY_INT
	jne	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_signkind
	test	eax, eax
	jnz	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_bitadm(w, t, n) -> eax = 1 if `EXS-E0305` was raised at `n`.
; One operand's ADMISSIBILITY, judged on the type it has ON ITS OWN. A pending
; literal (`t` = 0) has no type of its own yet and is not judged here: it will
; take the other side's, and blaming it for that would put a second
; diagnostic on an expression spec §5.4 says gets one.
proc __chk_ty_bitadm, chkt_wQ2, chkt_tQ2, chkt_nQ2
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wQ2]
	cmp	qword [chkt_tQ2], 0
	je	.ok
	mov	rdi, rbx
	mov	rsi, [chkt_tQ2]
	call	__chk_ty_unsigned
	test	eax, eax
	jnz	.ok
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, [chkt_nQ2]
	call	__chk_ty_raise
	mov	eax, 1
	return
  .ok:
	xor	eax, eax
	return
endp

; __chk_ty_divadm(w, t, op) -> eax = 1 if type `t` may be an operand of `op`,
; where `op` is `AST_OP_DIV` (`/`) or `AST_OP_REM` (`residuum`). Spec §5.4 as
; amended 2026-09-25, which gave `/` its integer reading and `residuum` its
; first one.
;
; `/` ADMITS ONE KIND MORE THAN `residuum` DOES, and that asymmetry is the
; whole content of this routine:
;   - `uN` and `iN` at every admitted width (`u1` included) and `mensura` are
;     admitted by BOTH. The integer quotient and remainder are the amendment;
;     `mensura` is an unsigned integer -- spec §5.2 calls it `usize` -- and
;     nothing in §5.4 carves it out, exactly as `__chk_ty_unsigned` admits it
;     for the bit operators. It keeps its own id, so `n / 10` types the `10`
;     as `mensura` and `n / x` with `x: u64` is `EXS-E0303`.
;   - `f32`/`f64` are admitted by `/` ALONE -- the float wave's IEEE-754
;     quotient, unchanged by the amendment. §5.4 defines the remainder as the
;     INTEGER one ("the remainder, of type `T`, with the sign of the
;     dividend", in the paragraph that names `uN`, `iN` and `mensura`), the IR
;     has no `frem` opcode for it to lower to (backend_fasmg/ir.inc's opcode
;     list), and a float remainder that silently truncated its operands would
;     be an invention rather than a reading. So `x residuum y` on two floats
;     is `EXS-E0305`, at the operator, and stays that until §5.4 says
;     otherwise.
;   - the ERROR type, so that one failure does not cascade (typed-ast.md
;     section 2.2).
; Everything else -- `textus`, pointers, aggregates, `unit` -- answers 0. An
; `acies` never reaches here: `__chk_ty_binary`'s `.settled` routes one to
; `__chk_ty_aciesbin` before the pairing rule, and that routine's own operator
; list is `+ - * /` on a FLOAT element (a `residuum` on an acies is its
; `EXS-E0305` at the operator, and an integer-element `/` likewise).
proc __chk_ty_divadm, chkt_wDV, chkt_tDV, chkt_oDV
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wDV]
	mov	r12, [chkt_tDV]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ERROR
	je	.yes
	cmp	rax, AST_TY_MENSURA
	je	.yes
	cmp	rax, AST_TY_INT
	je	.yes
	cmp	rax, AST_TY_FLOAT
	jne	.no
	cmp	qword [chkt_oDV], AST_OP_DIV
	jne	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_aciesbin(w, op, lt, rt, n) -> rax = the type of a binary operator
; application KNOWN to have an `acies` operand, or the error type after
; raising `EXS-E0305` AT THE OPERATOR `n`. `.settled` routes here before the
; pairing check, because nothing in this routine is the pairing rule's: the
; plan's settlement (stage 5.2a) makes the WHOLE-ACIES arithmetic operators
; `+ - * /` elementwise on two `acies<T, N>` of the SAME float element type
; and the SAME lane count N in {2, 4, 8}, result the same acies -- and makes
; "everything else" one diagnostic at the operator, not `EXS-E0303` at the
; right operand the way any other mismatched pair reports. In detail:
;
;   - a lane-count mismatch (`acies<f32, 4>` with `acies<f32, 8>`), an
;     element mismatch (`acies<f32, 8>` with `acies<f64, 8>`), a lane count
;     outside {2, 4, 8} (`acies<f32, 3>`), a NON-FLOAT element (`acies<u8,
;     4>` `acies<i64, 8>`), a MIXED pair (acies with a scalar -- no implicit
;     broadcast; `[s; N]`, spec §8.6, is the broadcast story), and ANY OTHER
;     OPERATOR on any acies (the wrapped and saturating spellings included:
;     `.wchk` judged a float and an acies of floats slipped through -- the
;     slip this wave closes) -- all are E0305 at the operator, once.
;   - the ERROR type on either side is admitted silently (no cascade,
;     typed-ast.md section 2.2), as in `.wchk` and `.div`.
;
; An operator that does not reach `.settled` keeps its own arm's answer:
; `aut`/`sursum`/`deorsum` already refuse an acies per operand, at the
; operand, in `.bitop` (`__chk_ty_bitadm` -- anything but an unsigned
; integer, judged on its own). What reaches here is exactly the ops that
; survive to the pairing rule.
proc __chk_ty_aciesbin, chkt_wV, chkt_oV, chkt_bV, chkt_cV, chkt_nV
	uses	rbx, r12, r13, r14
	locals
		slot chkt_xV, dq	; the left's lane count / element id, held
					; across the right's `__chk_ty_field` call
					; (rcx does not survive one)
	endl
	mov	rbx, [chkt_wV]
	mov	r13, [chkt_bV]
	mov	r14, [chkt_cV]
	mov	r12, [chkt_nV]
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ERROR
	je	.passthrough			; no cascade
	cmp	rax, AST_TY_ACIES
	jne	.bad				; one side only: no broadcast
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ERROR
	je	.passthrough			; no cascade
	cmp	rax, AST_TY_ACIES
	jne	.bad				; ditto, acies on the left
	; the operator: exactly `+ - * /` are defined on a whole acy
	mov	rcx, [chkt_oV]
	cmp	rcx, AST_OP_ADD
	je	.shape
	cmp	rcx, AST_OP_SUB
	je	.shape
	cmp	rcx, AST_OP_MUL
	je	.shape
	cmp	rcx, AST_OP_DIV
	je	.shape
	jmp	.bad
  .shape:
	; both `acies` now: the element types and the lane counts must each be
	; ONE (interning carries both in the id, and the diagnostic the plan
	; assigns to a mismatch is the operator's, not the pairing rule's)
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.width
	call	__chk_ty_field
	cmp	rax, 2
	je	.nok
	cmp	rax, 4
	je	.nok
	cmp	rax, 8
	jne	.bad
  .nok:
	mov	[chkt_xV], rax
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, AstType.width
	call	__chk_ty_field
	cmp	rax, [chkt_xV]
	jne	.bad				; a lane-count mismatch
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	[chkt_xV], rax
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, AstType.a
	call	__chk_ty_field
	cmp	rax, [chkt_xV]
	jne	.bad				; an element-type mismatch
	mov	rdi, rbx
	mov	rsi, [chkt_xV]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FLOAT
	jne	.bad				; elementwise ops are float-only
  .passthrough:
	mov	rax, r13
	return
  .bad:
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_binary(w, n) -> rax = the type of a binary operator application.
proc __chk_ty_binary, chkt_wB, chkt_nB
	uses	rbx, r12, r13, r14
	locals
		slot chkt_aB, dq
		slot chkt_bB, dq
		slot chkt_oB, dq
		slot chkt_lB, dq
		slot chkt_rB, dq
		slot chkt_xB, dq
	endl
	mov	rbx, [chkt_wB]
	mov	r12, [chkt_nB]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	mov	[chkt_oB], rcx
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_aB], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bB], rcx

	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	call	__chk_ty_expr
	mov	[chkt_lB], rax
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	call	__chk_ty_expr
	mov	[chkt_rB], rax

	; `aut` `sursum` `deorsum` and -- since §5.4's 2026-09-25 amendment --
	; `atque` `sive` have rules of their own and are checked in their own
	; arm, BEFORE a pending literal adopts anything: see `.bitop`, whose
	; rule 1 judges each operand on the type it has ON ITS OWN, which an
	; adoption would have erased. `aut` `sursum` `deorsum` used to fall
	; through to `.arith` below because they did not exist; an op this
	; routine does not name must never land there by default.
	;
	; TWO RANGES, NOT ONE, and for the reason ast/kinds.inc's header gives:
	; that list is APPENDED to so nothing already numbered moves, so the
	; five bitwise words are 17..19 and 22..23 with `/` (20) and `residuum`
	; (21) between them. Merging the tests into `AST_OP_AUT .. AST_OP_BOR`
	; would send the quotient and the remainder to `.bitop` and refuse
	; `i32 / i32` as a signed operand of a bit operator -- the one mistake
	; this shape is arranged to make impossible.
	;
	; `atque` and `sive` REACH `.bitop` RATHER THAN HAVING AN ARM: §5.4 says
	; they are "arithmetic on unsigned integers under exactly the rules
	; `aut` has", so a second arm would be a second copy of one rule, and
	; the two copies would drift. What distinguishes the three words is the
	; IR opcode alone (lower/expr.inc, `.aut`/`.band`/`.bor`), which is
	; where their difference actually lives.
	mov	rcx, [chkt_oB]
	cmp	rcx, AST_OP_AUT
	jb	.not_bitop
	cmp	rcx, AST_OP_DEORSUM
	jbe	.bitop
	cmp	rcx, AST_OP_BAND
	jb	.not_bitop
	cmp	rcx, AST_OP_BOR
	jbe	.bitop
  .not_bitop:

	; one side pending, the other settled: the settled one is the expectation
	cmp	qword [chkt_lB], 0
	jne	.l_ok
	cmp	qword [chkt_rB], 0
	je	.both_pending
	mov	rdi, rbx
	mov	rsi, [chkt_rB]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	je	.mixed
	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	mov	rdx, [chkt_rB]
	call	__chk_ty_expect
	mov	[chkt_lB], rax
  .l_ok:
	cmp	qword [chkt_rB], 0
	jne	.settled
	mov	rdi, rbx
	mov	rsi, [chkt_lB]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	je	.mixed
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	mov	rdx, [chkt_lB]
	call	__chk_ty_expect
	mov	[chkt_rB], rax
	jmp	.settled

  .mixed:
	; an `acies` SETTLED on one side of a binary while the other side is
	; still pending -- `v + 1.5`, `1.5 + v`, `v + 1 + 2` -- is the
	; settlement's "no implicit broadcast" case (stage 5.2a), the same
	; shape `.settled`'s `__chk_ty_aciesbin` refuses once BOTH sides are
	; typed, and getting there through `__chk_ty_expect` would misreport
	; it as `EXS-E0308` at a literal that was never asked to be an acies.
	; So: `EXS-E0305` AT THE OPERATOR here, and the pending side is given
	; the error type rather than the acies (`.bit_bad`'s idiom), so
	; nothing inside it raises again or is left untyped.
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r13, rax
	cmp	qword [chkt_lB], 0
	jne	.mixed_r
	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	mov	rdx, r13
	call	__chk_ty_expect
  .mixed_r:
	cmp	qword [chkt_rB], 0
	jne	.mixed_out
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	mov	rdx, r13
	call	__chk_ty_expect
  .mixed_out:
	mov	rax, r13
	return

  .both_pending:
	; `1 + 2` in a position that supplies no expectation. The result is
	; PENDING too, so an enclosing `redde` or annotation can still settle
	; both -- `__chk_ty_expect`'s `.bin` arm is the other half of this.
	mov	rcx, [chkt_oB]
	cmp	rcx, AST_OP_VEL
	je	.logical
	cmp	rcx, AST_OP_ET
	je	.logical
	cmp	rcx, AST_OP_LT
	jb	.pend
	cmp	rcx, AST_OP_NE
	jbe	.cmp_bad
  .pend:
	xor	eax, eax
	return
  .cmp_bad:
	mov	rdi, rbx
	mov	rsi, 308
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	return

  .settled:
	mov	r13, [chkt_lB]
	mov	r14, [chkt_rB]
	; an `acies` on either side routes the WHOLE question to its own gate
	; before the pairing rule runs: a mismatched pair (a lane count or an
	; element that differs -- two interned ids) would otherwise report
	; `EXS-E0303` at the right operand, and the whole-acy settlement
	; (stage 5.2a) makes every acies binary failure `EXS-E0305` at the
	; operator, `__chk_ty_aciesbin`'s header enumerates them.
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	je	.acy_route
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	jne	.pair
  .acy_route:
	mov	rdi, rbx
	mov	rsi, [chkt_oB]
	mov	rdx, r13
	mov	rcx, r14
	mov	r8, r12
	call	__chk_ty_aciesbin
	return
  .pair:
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, r13
	mov	rcx, [chkt_bB]
	call	__chk_ty_same		; both operands, one type (spec §4.5)

	mov	rcx, [chkt_oB]
	cmp	rcx, AST_OP_VEL
	je	.logical
	cmp	rcx, AST_OP_ET
	je	.logical
	cmp	rcx, AST_OP_LT
	jb	.arith
	cmp	rcx, AST_OP_NE
	jbe	.relational
	cmp	rcx, AST_OP_RANGE
	je	.range
	; `.bitop` took 17..19 AND 22..23 before anything here ran, `.div` takes
	; 20 and `.rem` 21 below, so what reaches `.arith` is exactly the
	; integer arithmetic block of ast/kinds.inc -- 10..16 -- and an op
	; appended after `AST_OP_BOR` traps here instead of being typed as `+`.
	; THE RASSERT IS NOT RETIRED BY EITHER SETTLEMENT, only stepped past:
	; widening it to `AST_OP_MAX` would make the NEXT operator appended to
	; that list silently arithmetic, which is precisely the failure the
	; list's header exists to prevent. Each new operator peels itself off
	; by value, as `/`, `residuum`, `atque` and `sive` do.
	;
	; NOTHING VALID REACHES IT ANY MORE, which is the point: with 17..23 all
	; peeled, `rcx le AST_OP_MUL` holds for every operator the CST can
	; produce today, so no program a user can write trips it. It is a guard
	; on the NEXT edit to ast/kinds.inc, not on this one -- and that is the
	; difference between a `rassert` and a diagnostic (§8.3: a `rassert` is
	; a compiler bug reaching the user, never a message for them).
	cmp	rcx, AST_OP_DIV
	je	.div
	cmp	rcx, AST_OP_REM
	je	.rem
	rassert	rcx le AST_OP_MUL
  .arith:
	; `+ +% +| - -% -| *` -- the operand type, unchanged. No `acies`
	; operand ever reaches this arm: `.settled` routes one to
	; `__chk_ty_aciesbin` before the pairing rule (the whole-acy
	; settlement, stage 5.2a -- before it, an acies SLIPPED through here:
	; `.arith` admitted it as the operand type, `.wchk` judged a bare
	; float only, and `.div`'s non-float check refused it; the two arith
	; slips are what the gate closes). What remains is the plain scalar
	; rule -- except that
	; THE WRAPPED AND SATURATING FORMS ARE NOT DEFINED ON A FLOAT: spec
	; §5.4 gives a float no overflow behaviour (the quotient in `.div`
	; is never-traps for the same reason), so `a +% b` on f32/f64 is
	; EXS-E0305 at the operator, once. RAISE SITE ADDED BY THE FLOAT
	; WAVE: until it, this arm admitted every type at every spelling --
	; lower/expr.inc's comment said the checker refused a float here,
	; and nothing anywhere did, so `x +% y` on floats silently lowered as
	; plain addition. The operand type is one type here (the pairing
	; rule above), so one diagnostic at the operator is the whole bill.
	cmp	rcx, AST_OP_ADDW
	je	.wchk
	cmp	rcx, AST_OP_ADDS
	je	.wchk
	cmp	rcx, AST_OP_SUBW
	je	.wchk
	cmp	rcx, AST_OP_SUBS
	je	.wchk
	jmp	.plain
  .wchk:
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FLOAT
	jne	.plain
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	return
  .plain:
	mov	rax, r13
	return
  .div:
	; `/` -- the quotient, on two FLOATS (the float wave's IEEE-754
	; division) or, since §5.4's 2026-09-25 amendment, on two INTEGERS
	; (truncated toward zero; the lowering is ADR 0012's definition, and
	; the trap on a zero divisor and on T_MIN / -1 is the run time's, not
	; a typing rule -- nothing here can see either operand's value). The
	; operand rule itself is `__chk_ty_divadm`, shared with `.rem` below
	; and with `__chk_ty_expect`'s `.bin_div`, which judges the pending
	; case on the expectation before either literal takes it.
	;
	; An `acies` operand is decided upstream (`__chk_ty_aciesbin` --
	; `acies<f32, N>`/`acies<f64, N>` with N in {2, 4, 8} are ADMITTED
	; there, elementwise), so an inadmissible operand here is always a
	; SCALAR one: a `textus`, a pointer, an aggregate, `unit`. It is
	; EXS-E0305 AT THE OPERATOR, never at an operand: the pairing rule
	; above already made the two one type, so neither is wrong on its own
	; -- `x / 2` with `x: textus` would double-blame. The error type is
	; admitted silently (no cascade), and the result of a legal division
	; is the operand type, like every other arithmetic op.
	;
	; WHAT THIS ARM STOPPED REFUSING is the whole of the amendment: it
	; used to demand `AST_TY_FLOAT` here, so `6 / 3` at `u8` was
	; EXS-E0305 and the integer quotient was unreachable from source at
	; all. tests/unit/chk_ty_intdiv.asm's accepted rows are that
	; refusal's grave, and chk_ty_floatops.asm's two `/` rows changed
	; their expectation in the same commit.
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AST_OP_DIV
	call	__chk_ty_divadm
	test	eax, eax
	jnz	.div_ok
	jmp	.div_bad
  .rem:
	; `a residuum b` -- the remainder, §5.4's 2026-09-25 amendment, INTEGER
	; operands only (`__chk_ty_divadm` says why a float is not one). Same
	; shape as `.div` in every other respect: the pairing rule above made
	; the two operands one type, the result IS that type, and a bad operand
	; is one EXS-E0305 at the operator.
	;
	; The sign of the result and the trap on a zero divisor and on
	; T_MIN / -1 are run-time properties of the emitted code
	; (backend_fasmg/emit.inc's `__bfa_emit_divrem`, which ADR 0012 makes
	; the definition; tests/ir/rem_sign.ir, trap_rem_zero.ir,
	; trap_rem_minneg1.ir). NOTHING HERE DIAGNOSES THEM: a divisor is an
	; expression, this pass has no value for it (`konst` is set on
	; literals only), and a rule that caught `x residuum 0` while missing
	; `x residuum (y - y)` would be a rule the type system cannot keep.
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AST_OP_REM
	call	__chk_ty_divadm
	test	eax, eax
	jnz	.div_ok
  .div_bad:
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	return
  .div_ok:
	mov	rax, r13
	return
  .relational:
	mov	rdi, rbx
	call	__chk_ty_u1
	return
  .range:
	; `a..b` -- spec §8.5's iteration bound; the element type is the
	; operands'. Used by `per i in a..b` and by `sectio(0..ubi)`.
	mov	rax, r13
	return

  .logical:
	; spec §8.6 levels 9 and 8: `vel` and `et` are over `u1`, which spec
	; §5.1 makes the boolean. (This said "level 4/5", which is where
	; multiplication and addition are.)
	mov	rdi, rbx
	call	__chk_ty_u1
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	mov	rdx, r13
	call	__chk_ty_wantty
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	mov	rdx, r13
	call	__chk_ty_wantty
	mov	rax, r13
	return

  .bitop:
	; `a aut b`, `a atque b`, `a sive b`, `a sursum n`, `a deorsum n` --
	; spec §5.4, Integers, and docs/design/wire-codec.md D1. `atque` and
	; `sive` joined the arm with §5.4's 2026-09-25 amendment, which defines
	; them as "arithmetic on unsigned integers under exactly the rules `aut`
	; has above", so they are five words at ONE rule and not two rules that
	; happen to agree; the whole of their difference is the IR opcode
	; (lower/expr.inc). The spec cites this fixture as the one that
	; exercises the rules: tests/unit/chk_ty_bitops.asm. Four rules,
	; IN THIS ORDER:
	;
	;   1. ADMISSIBILITY, per operand, on the type it has on its own:
	;      anything but an unsigned integer is `EXS-E0305` AT THAT OPERAND
	;      (`__chk_ty_bitadm`). Both operands are judged, so `x aut y` with
	;      two `i8`s is two diagnostics, one at each thing that is wrong on
	;      its own; `u8 aut i8` is one, at the `i8`.
	;   2. If either failed, STOP: no pairing check (spec §5.4 -- "`u8 aut
	;      i8` is `EXS-E0305` at the `i8`, not `EXS-E0303`"), a pending side
	;      is quietly given the error type so nothing inside it is left
	;      untyped, and the result is the error type.
	;   3. A pending literal takes the other side's type, as for `+` --
	;      `c sursum 1` with `c: u16` types the `1` as `u16`. Both pending
	;      stays pending, and `__chk_ty_expect`'s `.bin` arm judges the
	;      expectation that settles it, since that is the type both sides
	;      will then have.
	;   4. PAIRING: the two operands are ONE type, the shift count included,
	;      else `EXS-E0303` at the right operand (`__chk_ty_same`, as for
	;      every other binary). The result is the left operand's type.
	;
	; A literal count >= the width is NOT diagnosed: it traps at run time
	; like `255 + 1` in `u8` (wire-codec.md section 7 -- IR 6 lists the
	; constant-folded trap as open and unnumbered, and no §13 code exists).
	mov	qword [chkt_xB], 0
	mov	rdi, rbx
	mov	rsi, [chkt_lB]
	mov	rdx, [chkt_aB]
	call	__chk_ty_bitadm
	or	[chkt_xB], rax
	mov	rdi, rbx
	mov	rsi, [chkt_rB]
	mov	rdx, [chkt_bB]
	call	__chk_ty_bitadm
	or	[chkt_xB], rax
	cmp	qword [chkt_xB], 0
	jne	.bit_bad

	cmp	qword [chkt_lB], 0
	jne	.bit_l
	cmp	qword [chkt_rB], 0
	jne	.bit_ladopt
	xor	eax, eax		; both pending: so is the result
	return
  .bit_ladopt:
	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	mov	rdx, [chkt_rB]
	call	__chk_ty_expect
	mov	[chkt_lB], rax
  .bit_l:
	cmp	qword [chkt_rB], 0
	jne	.bit_pair
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	mov	rdx, [chkt_lB]
	call	__chk_ty_expect
	mov	[chkt_rB], rax
  .bit_pair:
	mov	rdi, rbx
	mov	rsi, [chkt_rB]
	mov	rdx, [chkt_lB]
	mov	rcx, [chkt_bB]
	call	__chk_ty_same
	mov	rax, [chkt_lB]
	return

  .bit_bad:
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r13, rax
	cmp	qword [chkt_lB], 0
	jne	.bit_bad_r
	mov	rdi, rbx
	mov	rsi, [chkt_aB]
	mov	rdx, r13
	call	__chk_ty_expect
  .bit_bad_r:
	cmp	qword [chkt_rB], 0
	jne	.bit_bad_out
	mov	rdi, rbx
	mov	rsi, [chkt_bB]
	mov	rdx, r13
	call	__chk_ty_expect
  .bit_bad_out:
	mov	rax, r13
	return
endp

; __chk_ty_wantty(w, n, t) -- an already-typed node must be `t`. Used where
; the operand has been typed once already and re-typing it would double every
; diagnostic inside it.
proc __chk_ty_wantty, chkt_wV, chkt_nV, chkt_tV
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wV]
	mov	rdi, rbx
	mov	rsi, [chkt_nV]
	call	__chk_ty_ty
	test	rax, rax
	jnz	.have
	mov	rdi, rbx
	mov	rsi, [chkt_nV]
	mov	rdx, [chkt_tV]
	call	__chk_ty_expect
  .have:
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_tV]
	mov	rcx, [chkt_nV]
	call	__chk_ty_same
	return
endp

include 'member.inc'
include 'stmt.inc'
include 'sum.inc'

; =============================================================================
; the pass
; =============================================================================

; chk_types(chk_c) -- STAGE 2, PASS 2. `checker/checker.inc` calls this
; between `chk_resolve` and `chk_rows`, and the `CHK_S_TYPES` bit this ORs in
; on the way out is what un-gates passes 3 and 4 there.
proc chk_types, chkt_c9
	uses	rbx, r12, r13
	locals
		slot chkt_w9, dq
	endl
	mov	rbx, [chkt_c9]

	mov	rdi, [rbx + ChkCtx.arena]
	mov	rsi, sizeof.ChkTyWork
	call	arena_alloc
	mov	[chkt_w9], rax
	mov	rdi, rax
	mov	rsi, rbx
	call	chk_ty_work_init
	mov	r12, [chkt_w9]

	; the side tables (`own`, `konst`, `layout`) -- typed-ast.md section
	; 2.2. Pass 4 allocates them too if pass 2 did not, and `ast_side_alloc`
	; traps on a second call, so both sites test the flag.
	mov	r13, [r12 + ChkTyWork.wtre]
	mov	eax, [r13 + Ast.sides]
	test	eax, eax
	jnz	.have_sides
	mov	rdi, r13
	call	ast_side_alloc
  .have_sides:

	mov	rdi, r12
	call	chk_ty_sigs		; phases A-E

	mov	rdi, r12
	call	__chk_ty_defsetup

	mov	rdi, r12
	call	__chk_ty_bodies		; the one walk

	mov	rdi, r12
	call	__chk_ty_entry		; spec §4.7's `initium`, signature half

	mov	rdi, r12
	call	__chk_ty_memres		; `AST_F_MEMRES` (ssa-ir.md 2.5)

	or	dword [rbx + ChkCtx.stages], CHK_S_TYPES
	return
endp

; __chk_ty_bodies(w) -- the walk. Every `Fn` and every module-level `Binding`,
; in DECLARATION order, so that diagnostics come out in an order that is a
; function of the source alone (checker.md section 4).
proc __chk_ty_bodies, chkt_wZ
	uses	rbx, r12, r13, r14
	locals
		slot chkt_nZ, dq
	endl
	mov	rbx, [chkt_wZ]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nZ], rax
	mov	r12, 1
  .decl:
	cmp	r12, [chkt_nZ]
	ja	.out
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	r14d, byte [rax + AstDecl.kind]
	mov	r13d, [rax + AstDecl.node]
	mov	ecx, [rax + AstDecl.parent]
	cmp	r14d, AST_D_FN
	je	.fn
	cmp	r14d, AST_D_MEMBER
	je	.fn
	cmp	r14d, AST_D_BINDING
	je	.binding
	jmp	.next

  .fn:
	test	r13, r13
	jz	.next
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_body
	jmp	.next

  .binding:
	; only a MODULE-level binding; one inside a function is reached through
	; that function's block, in statement order, which is where definite
	; assignment and shadowing are meaningful.
	test	ecx, ecx
	jnz	.next
	test	r13, r13
	jz	.next
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_stmt
  .next:
	inc	r12
	jmp	.decl
  .out:
	return
endp

; __chk_ty_body(w, d, fnnode) -- one function body, with the enclosing-function
; state saved and restored around it.
proc __chk_ty_body, chkt_wC, chkt_dC, chkt_fC
	uses	rbx, r12, r13, r14
	locals
		slot chkt_sC, dq
		slot chkt_vR, dq
		slot chkt_vF, dq
		slot chkt_vD, dq
		slot chkt_bC, dq
	endl
	mov	rbx, [chkt_wC]
	mov	r12, [chkt_fC]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_sC], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bC], rcx
	cmp	qword [chkt_bC], 0
	je	.out			; an interface member or an `externus`
					; signature: no body to type

	mov	eax, [rbx + ChkTyWork.wres]
	mov	[chkt_vR], rax
	mov	eax, [rbx + ChkTyWork.wfnd]
	mov	[chkt_vF], rax
	mov	eax, [rbx + ChkTyWork.wredd]
	mov	[chkt_vD], rax

	mov	rdi, rbx
	mov	rsi, [chkt_dC]
	call	__chk_ty_result
	mov	r13, rax
	mov	[rbx + ChkTyWork.wres], r13d
	mov	eax, [chkt_dC]
	mov	[rbx + ChkTyWork.wfnd], eax
	mov	dword [rbx + ChkTyWork.wredd], 0

	mov	rdi, rbx
	mov	rsi, [chkt_bC]
	call	__chk_ty_stmt

	; `EXS-E0307` -- spec §8.5, checker.md class G: "a non-`unit` function
	; that can fall off its end". The straight-line form: a body that
	; contains no `redde` at all cannot produce a value. A body whose LAST
	; statement is not a `redde` but which returns on every branch is
	; accepted; a full reachability analysis needs the CFG, which is Stage
	; 3's (`docs/design/lowering.md`), and is `[OPEN]`.
	mov	rdi, rbx
	call	__chk_ty_unit
	cmp	r13, rax
	je	.restore
	cmp	dword [rbx + ChkTyWork.wredd], 0
	jne	.restore
	cmp	r13, 1
	je	.restore		; the error type: already diagnosed
	mov	rdi, rbx
	mov	rsi, 307
	mov	rdx, r12
	call	__chk_ty_raise

  .restore:
	mov	rax, [chkt_vR]
	mov	[rbx + ChkTyWork.wres], eax
	mov	rax, [chkt_vF]
	mov	[rbx + ChkTyWork.wfnd], eax
	mov	rax, [chkt_vD]
	mov	[rbx + ChkTyWork.wredd], eax
  .out:
	return
endp

; __chk_ty_result(w, d) -> rax = the RESULT type of function declaration `d`,
; read off its interned `fn` type: `a` is the `extra` run of `width` parameter
; types followed by the result (ast/types.inc's `ast_type_fn`).
proc __chk_ty_result, chkt_wT, chkt_dT
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wT]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_dT]
	call	ast_decl_at
	mov	r12d, [rax + AstDecl.ty]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	jne	.none
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.width
	call	__chk_ty_field
	add	r13, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_extra_at
	return
  .none:
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_entry(w) -- spec §4.7 / `EXS-E0424`, the SIGNATURE half.
;
; Pass 1 raised `E0424` for "two `initium`" and for "none where a program was
; asked for"; §4.7 also pins the shape -- `publica functio initium(m: Christus)
; -> u8` -- and that needs types, so it is here. `ChkCtx.mainid` is the first
; `initium` pass 1 found; 0 means the module has none, which pass 1 has already
; reported or deliberately not (a module with no `initium` is a LIBRARY).
proc __chk_ty_entry, chkt_wU
	uses	rbx, r12, r13, r14
	locals
		slot chkt_tU, dq
	endl
	mov	rbx, [chkt_wU]
	mov	r12, [rbx + ChkTyWork.wcx]
	mov	r12d, [r12 + ChkCtx.mainid]
	test	r12, r12
	jz	.out
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_FN
	jne	.out
	mov	r14d, [rax + AstDecl.node]
	movzx	ecx, byte [rax + AstDecl.flags]
	mov	r13d, [rax + AstDecl.ty]
	test	ecx, AST_F_PUBLICA
	jz	.bad

	; exactly one parameter, of type `Christus`
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.width
	call	__chk_ty_field
	cmp	rax, 1
	jne	.bad
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_extra_at
	mov	[chkt_tU], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	cmp	rax, [chkt_tU]
	jne	.bad

	; the result is `u8`
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_resultof
	mov	[chkt_tU], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	cmp	rax, [chkt_tU]
	jne	.bad
	jmp	.out
  .bad:
	mov	rdi, rbx
	mov	rsi, 424
	mov	rdx, r14
	call	__chk_ty_raise
  .out:
	return
endp

; __chk_ty_resultof(w, fnty) -> rax = the result type of an `fn` type id.
proc __chk_ty_resultof, chkt_wQ, chkt_tQ
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wQ]
	mov	rdi, rbx
	mov	rsi, [chkt_tQ]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	jne	.none
	mov	rdi, rbx
	mov	rsi, [chkt_tQ]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	r12, rax
	mov	rdi, rbx
	mov	rsi, [chkt_tQ]
	mov	rdx, AstType.width
	call	__chk_ty_field
	add	r12, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_extra_at
	return
  .none:
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_memres(w) -- `AST_F_MEMRES`, ssa-ir.md 2.5's memory_resident:
; a declaration whose type is NOT a scalar, or whose address was taken (pass
; 1's `AST_F_ADDRTAKEN`). Stage 3 reads it to decide what needs a stack slot.
proc __chk_ty_memres, chkt_wM
	uses	rbx, r12, r13
	locals
		slot chkt_nM, dq
	endl
	mov	rbx, [chkt_wM]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nM], rax
	mov	r12, 1
  .decl:
	cmp	r12, [chkt_nM]
	ja	.out
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.flags]
	mov	r13d, [rax + AstDecl.ty]
	test	ecx, AST_F_ADDRTAKEN
	jnz	.set
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_INT
	je	.next
	cmp	rax, AST_TY_FLOAT
	je	.next
	cmp	rax, AST_TY_MENSURA
	je	.next
	cmp	rax, AST_TY_PTR
	je	.next
	cmp	rax, AST_TY_REF
	je	.next
	cmp	rax, AST_TY_REFC
	je	.next
	cmp	rax, AST_TY_BORROW
	je	.next
	cmp	rax, AST_TY_CAP
	je	.next
	test	rax, rax
	jz	.next			; no type at all -- nothing to place
	cmp	rax, AST_TY_FN
	je	.next
  .set:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	mov	rdx, AST_F_MEMRES
	call	ast_decl_flag
  .next:
	inc	r12
	jmp	.decl
  .out:
	return
endp
