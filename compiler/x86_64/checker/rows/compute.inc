; compiler/x86_64/checker/rows/compute.inc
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
; PASS 3 -- ROW COMPUTATION. `docs/design/checker.md` section 2.2's third
; deliverable: `draws(F)`, `row(F)`, `EXS-E0421`, the §4.4 ceiling
; (`EXS-E0510`), and capability-bearing propagation with `EXS-E0501`.
;
; `[UNTESTED]` ON REAL SOURCE, and that is not a hedge. This pass reads
; `Decl.ty` and `Node.ty`, which the TYPES pass fills; the types pass does not
; exist. Everything below is exercised on hand-built trees with those slots
; pre-filled (tests/unit/chk_row_e0421.asm, chk_row_e0510.asm), which is
; exactly the arrangement checker.md section 6 prescribes -- "hand-built trees
; ... make every pass testable without a parser". No `.exsc` file has reached
; it, and `chk_run` (checker/checker.inc) does not call it yet, for that
; reason.
;
; WHAT THE FIXTURES DO AND DO NOT COVER, because "there is a fixture" is not
; the same claim as "this line has run":
;
;   COVERED, each with a mutant that fails without it -- substitution across a
;   call, `EXS-E0421` at the drawing node in a declared function, the fixpoint
;   ITERATING (a three-function chain built in reverse node order, so a
;   one-round fixpoint gets the wrong answer), the capability-bearing
;   fixpoint through a struct field, `EXS-E0501` restricted to module level,
;   the ceiling at an impl head, at an impl method and at a `sicut dyn` cast,
;   the generic-operand case that consults the ceiling instead of an impl,
;   spec §4.2's amended table -- a `sicut` over a capability-BEARING struct
;   substituting its mark, the twin bearing nothing substituting the EMPTY
;   row, and the leftover ordinal that is `EXS-E0423` -- a PRELUDE-tagged
;   struct type's mark, and a PRELUDE-tagged callee `d` reaching `.indirect`
;   instead of `ast_decl_at` (both of the last two trapped before the bit-31
;   tests, and their mutants still do).
;
;   NO LONGER `[UNTESTED]` ON REAL SOURCE FOR ONE PATH. `examples/saluta.exsc
;   examples/imprime.exsc examples/initium.exsc` now type-checks clean through
;   `exsc aedifica`, and deleting `sub ambitus = a;` from `initium` makes it
;   `EXS-E0421` -- so the substituted mark is `{ambitus}` and the `sub` is
;   what satisfies it, measured rather than argued. Everything else below
;   stands.
;
;   NOT COVERED: `__chk_row_seed_draws` (it reads `ChkCtx.draws`, which only
;   `chk_resolve` fills, and these fixtures do not run pass 1 -- their trees
;   are resolved by hand); `__chk_row_prov` (no fixture declares a capability
;   PARAMETER or a `sub`); `*T` -> `Crudum`; the `Lambda` path through
;   `__chk_row_encmap`; and re-interning in `__chk_row_commit` (no fixture
;   sets `Decl.ty` on a function, which is the types pass's job). All
;   `[UNTESTED]`.
;
; FIXPOINT ITERATION, NOT SCCs, and checker.md section 2.3 gives the reason
; this file implements: spec §4.1 rule 5 infers private rows TRANSITIVELY and
; a call graph has cycles, so some cycle-tolerant scheme is required. The row
; is a pair of masks, the transfer is monotone union, the lattice height is
; at most 11 + 64 per function, and the least fixpoint is unique WHATEVER the
; visiting order -- so determinism is free, and there is no DFS, no
; index/lowlink array and no explicit stack to get right in assembly. Tarjan
; would buy asymptotic rounds and cost all three. Visiting order is
; declaration order because that is the order the use list is built in; the
; ANSWER does not depend on it, which is the property being bought.
;
; FOUR DEPARTURES FROM checker.md, each because that document designs against
; passes that do not exist yet. Recorded here rather than absorbed:
;
;  D1. PASS 3 DOES NOT MUTATE `TypeNode.b`. Section 2.2's table says pass 3
;      fills "fn/dyn `TypeNode.b`". It cannot: `Ast.types` is interned by
;      content through `Ast.typemap`, whose keys are arena COPIES of the
;      record (ast/types.inc), so writing a new row into a live `AstType`
;      would leave the map answering lookups with a key that no longer
;      matches its entry -- two structurally identical types would then get
;      two ids, and "type compatibility is equality of interned type ids"
;      (checker.md section 1.5) would quietly stop holding. This pass
;      RE-INTERNS instead: the inferred row goes into a fresh `fn` type and
;      the new id is written to `Decl.ty` and to the `Fn` node's `ty`. The
;      old id stays in the table, unreferenced, costing 16 bytes.
;  D2. PROVIDERS FOR A *CALL-INDUCED* DRAW COME FROM THE DECLARATION TABLE.
;      Pass 1 answers "who provides P here" with a walk over `ChkFrame.caps`,
;      and it does so for every DIRECT atom draw -- `chk_resolve` hands this
;      pass only the draws no frame satisfied (`ChkUse`, kind
;      `CHK_USE_DRAW`/`CHK_USE_CAPTURE`), which is why nothing here re-scans
;      `Path` nodes. But the frames are gone by the time pass 3 runs, and a
;      draw induced by a CALL -- an atom in the callee's row after
;      substitution -- was never looked up in them. For those, and only those,
;      this pass reads the declaration table instead: a `PARAM` of capability
;      type provides its atom for the whole of `F` (`wprov`, always in scope),
;      and every `SUB` whose `Decl.parent` is `F` provides its atom over its
;      own LEXICAL SCOPE -- the §4.5 frame walk the lowering does. The `sub`
;      term is therefore NODE-scoped, not function-scoped: `__chk_row_eff`
;      builds `weff[node]` = F's params plus the `sub`s of F whose lexical scope
;      covers `node`, where `sub P = e;` (statement form) scopes from just AFTER
;      the `sub` to the end of its enclosing block and `sub P = e { body }`
;      (block form) scopes to `body`, neither reaching the initializer `e`. The
;      fixpoint and `__chk_row_e0421` subtract that, not a flat function mask.
;      So the checker refuses, with EXS-E0421 and at the drawing node, exactly
;      what the lowering refuses across the whole `sub`-provision class: a draw
;      in a `sub`'s own `e` (self-provision, spec §4.1 rule 4), a call textually
;      BEFORE a `sub`, and a draw in a SIBLING branch. It is no longer the
;      flow-insensitive over-approximation it was when first written; the
;      per-function provider mask from pass 1 that would have been needed to
;      close that is not, because the lexical scope is computable here (`wblk`).
;      SAFETY (D2's contract, "accepts what a frame walk would reject, never the
;      reverse"): a `sub` whose enclosing block is not found falls back to the
;      whole function -- OVER-approximate, never over-reject.
;  D3. THE ENCLOSING FUNCTION OF A NODE IS COMPUTED HERE. No slot holds it
;      and no pass records it. It falls out of postorder for free: a
;      subtree's node ids are the contiguous range `[lo(X), X]`, `lo` is one
;      ascending linear pass because every child's id is smaller, and a
;      `Lambda` always has a smaller id than the `Fn` that contains it -- so
;      assigning innermost-first and never overwriting gives the right
;      answer in one more pass. This is a generic descent over `ast_roles`,
;      which section 1.3's "no generic walker exists" says does not exist;
;      it does now, and it is 40 lines because that table was built for it.
;  D4. THE DIAGNOSTIC SINK IS `ChkCtx`, NOT THE THREE ARGUMENTS SECTION 6
;      WRITES. `chk_raise` buffers a `ChkDiag` so that `chk_flush` can order
;      every pass's output by (pass, node index) at once -- section 4's rule,
;      which a pass writing straight into the caller's vector would break.
;      Passes 3 and 4 therefore take the context and nothing else, and each
;      ORs its `CHK_S_*` bit into `ChkCtx.stages` on the way out. `chk_layout`
;      takes ONE more argument, the target's pointer width; see its header.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md §4.1 (rules 4-7), §4.2
; (substitution), §4.3 (capability-bearing), §4.4 (the ceiling), §4.6.
; -----------------------------------------------------------------------------

include 'intern.inc'

; ---- what this module raises, and through what -------------------------------
; Six codes -- `E0421` `E0423` `E0501` `E0510` (pass 3), `E0321` `E0322`
; (pass 4) --
; all through `chk_raise` / `chk_raise_span` (checker/resolve/resolve.inc), so
; that `chk_flush` can put them in checker.md section 4's order: pass number
; first, node index second. Nothing here writes to an fd, formats a message or
; names a code in English (spec §8.3: tools match codes).
; ---- a use ----------------------------------------------------------------
; checker.md section 2.3: "the walk first builds a use list in walk order --
; `Use { fn, node, kind, target }` for every call, atom name, `*T`, lambda
; capture and `sub` -- and the fixpoint iterates the list, never the tree."
; Captures are D4; a `sub` is a PROVIDER, not a draw (section 2.3's "`sub P`
; does not itself contribute `P` to the row"), so it is in `wprov`, not here.
; An atom NAMED in expression position is NOT here: `chk_resolve` already
; looked it up in the frames, raised `EXS-E0421` itself when the enclosing
; row was declared, and appended a `ChkUse` when it was inferred. Re-scanning
; `Path` nodes would double-count every draw and report every violation twice.
; What is left is exactly the two things resolve.inc's `__chk_draw` header
; says need types:
CHK_ROW_U_RAW	= 1	; a `*T` anywhere -- spec §8.4 requires `Crudum`
CHK_ROW_U_CALL	= 2	; `target` = the `Call` node; the row is recomputed each
			; round, because a callee's own row is still moving

struct ChkRowUse
	field fnode,  dd	; the enclosing `Fn`/`Lambda` NODE
	field node,   dd	; the drawing node -- `EXS-E0421`'s span
	field ukind,  dd
	field target, dd
end struct
assert sizeof.ChkRowUse = 16

; ---- the scratch state -----------------------------------------------------
; checker.md section 5's second arena: "reset after pass 6 and never backing
; anything the tree points at". Every table here is a `Vec` indexed by a node
; or declaration id, sized once from a count that is final before pass 3
; starts, so nothing grows and `rt/arena.inc`'s no-growth rule is never
; tested.
struct ChkRowWork
	field wtree,  dq
	field wctx,   dq	; -> ChkCtx: the tree, the scratch arena, the sink
	field warena, dq
	wlo	Vec		; dd by node id -- the subtree's least node id
	wenc	Vec		; dd by node id -- enclosing `Fn`/`Lambda` node
	wblk	Vec		; dd by node id -- innermost enclosing `Block` node
	weff	Vec		; dd by node id -- the providers IN SCOPE at a node:
				; F's params plus the `sub`s of F whose LEXICAL
				; scope covers the node (D2, §4.5 frame walk)
	wbear	Vec		; dd by decl id -- capability-bearing atom mask
	wprov	Vec		; dd by decl id -- atoms F's PARAMETERS provide (D2);
				; `sub` providers are node-scoped in `weff`
	wrat	Vec		; dd by decl id -- F's DECLARED row atoms
	wror	Vec		; dq by decl id -- F's DECLARED row ordinals
	wdra	Vec		; dd by decl id -- F's drawn atoms (the lfp)
	wdro	Vec		; dq by decl id -- F's drawn ordinals (the lfp)
	wdcl	Vec		; db by decl id -- 1 iff F's row is DECLARED
	wlay	Vec		; db by decl id -- pass 4: 0 pending, 1 in
				; progress (a cycle), 2 laid out
	wuse	Vec		; ChkRowUse, in node order
	field wchg,   dq	; the fixpoint's change flag
	field wrnd,   dq	; rounds taken -- evidence, not decoration
	field wptr,   dd	; the target's pointer width in BITS (`--hospes`)
	field wpad,   dd
end struct

; A vec of `chkw_n` zeroed elements of `chkw_w` bytes, in the scratch arena.
proc __chk_row_zvec, chkw_v, chkw_ar, chkw_w, chkw_n
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkw_v]
	mov	r12, [chkw_n]
	mov	r13, [chkw_w]
	mov	rdi, rbx
	mov	rsi, [chkw_ar]
	mov	rdx, r13
	mov	rcx, r12
	call	vec_init
	mov	[rbx + Vec.len], r12
	mov	rdi, [rbx + Vec.data]
	mov	rcx, r12
	imul	rcx, r13
	xor	eax, eax
	cld
	test	rcx, rcx
	jz	.done
	rep	stosb
  .done:
	return
endp

; ---- initialisation --------------------------------------------------------
; The scratch tables live on `ChkCtx.arena` -- the checker's own, which
; `chk_run`'s caller may reset once every `Diag` has been rendered
; (resolve.inc's `ChkCtx` header) -- never on the tree's, because
; `arena_reset` there would invalidate the tree itself (rt/arena.inc).
;
; `chkw_pb` is the target's pointer width in bits, which pass 4 needs to make
; `mensura` concrete (spec §5.2, §9.5). It is an ARGUMENT and not read from
; anywhere: `--hospes` is a TRIPLE STRING in `DrvCtx.hospes` and nothing in
; this tree turns a triple into a width yet. `[OPEN]`, and it is the driver's.
proc chk_row_work_init, chkw_wk, chkw_cx, chkw_pb
	uses	rbx, r12, r13
	locals
		slot chkw_tr, dq
		slot chkw_ar, dq
	endl
	mov	rbx, [chkw_wk]
	mov	rdi, rbx
	mov	rcx, sizeof.ChkRowWork
	xor	eax, eax
	cld
	rep	stosb
	mov	rbx, [chkw_wk]
	mov	rax, [chkw_cx]
	mov	[rbx + ChkRowWork.wctx], rax
	mov	rcx, [rax + ChkCtx.tree]
	mov	[rbx + ChkRowWork.wtree], rcx
	mov	[chkw_tr], rcx
	mov	rcx, [rax + ChkCtx.arena]
	mov	[rbx + ChkRowWork.warena], rcx
	mov	[chkw_ar], rcx
	mov	rax, [chkw_pb]
	rassert	rax ge 8
	mov	rcx, 64
	rassert	rax le rcx
	mov	[rbx + ChkRowWork.wptr], eax

	mov	rdi, [chkw_tr]
	call	ast_node_count
	mov	r12, rax
	inc	r12			; ids are 1-based; index by id directly
	mov	rdi, [chkw_tr]
	call	ast_decl_count
	mov	r13, rax
	inc	r13

	lea	rdi, [rbx + ChkRowWork.wlo]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r12
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wenc]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r12
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wblk]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r12
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.weff]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r12
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wbear]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wprov]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wrat]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wror]
	mov	rsi, [chkw_ar]
	mov	rdx, 8
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wdra]
	mov	rsi, [chkw_ar]
	mov	rdx, 4
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wdro]
	mov	rsi, [chkw_ar]
	mov	rdx, 8
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wdcl]
	mov	rsi, [chkw_ar]
	mov	rdx, 1
	mov	rcx, r13
	call	__chk_row_zvec
	lea	rdi, [rbx + ChkRowWork.wlay]
	mov	rsi, [chkw_ar]
	mov	rdx, 1
	mov	rcx, r13
	call	__chk_row_zvec

	; The use list is the one table whose size is not known up front. One
	; entry per node is the ceiling -- a node contributes at most one use.
	lea	rdi, [rbx + ChkRowWork.wuse]
	mov	rsi, [chkw_ar]
	mov	rdx, sizeof.ChkRowUse
	mov	rcx, r12
	call	vec_init
	return
endp

; ---- raising ---------------------------------------------------------------
; Raise `chkw_cd` for pass `chkw_ps` against node `chkw_nd`'s span.
proc __chk_row_at, chkw_wk, chkw_ps, chkw_cd, chkw_nd
	uses	rbx
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	rdi, [rbx + ChkRowWork.wctx]
	mov	rsi, [chkw_ps]
	mov	rdx, [chkw_cd]
	mov	rcx, [chkw_nd]
	call	chk_raise
	return
endp

; The same, against declaration `chkw_dc`'s span, for the one case where the
; declaring node is absent. Sorts first within its pass (`ord` 0), which is
; where a diagnostic with no node belongs (resolve.inc's `chk_raise_span`).
proc __chk_row_atd, chkw_wk, chkw_ps, chkw_cd, chkw_dc
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	rdi, [rbx + ChkRowWork.wtree]
	mov	rsi, [chkw_dc]
	call	ast_decl_at
	lea	r12, [rax + AstDecl.span]
	mov	rdi, [rbx + ChkRowWork.wctx]
	mov	rsi, [chkw_ps]
	mov	rdx, [chkw_cd]
	xor	rcx, rcx
	mov	r8, r12
	call	chk_raise_span
	return
endp

; ---- small table accessors -------------------------------------------------
proc __chk_row_g4, chkw_v, chkw_i
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	mov	eax, [rax]
	return
endp

proc __chk_row_s4, chkw_v, chkw_i, chkw_x
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	mov	rcx, [chkw_x]
	mov	[rax], ecx
	return
endp

proc __chk_row_g8, chkw_v, chkw_i
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	mov	rax, [rax]
	return
endp

proc __chk_row_s8, chkw_v, chkw_i, chkw_x
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	mov	rcx, [chkw_x]
	mov	[rax], rcx
	return
endp

proc __chk_row_g1, chkw_v, chkw_i
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	movzx	eax, byte [rax]
	return
endp

proc __chk_row_s1, chkw_v, chkw_i, chkw_x
	locals
	endl
	mov	rdi, [chkw_v]
	mov	rsi, [chkw_i]
	call	vec_get
	mov	rcx, [chkw_x]
	mov	[rax], cl
	return
endp

; ---- D3: the enclosing function of every node ------------------------------
; `wlo[i]` = the least node id in `i`'s subtree. One ascending pass suffices
; because postorder puts every child before its parent (ast/node.inc), so a
; child's `wlo` is already final when its parent is reached. The children of a
; node are read from `ast_roles` -- the table ast/kinds.inc built so that
; ast/verify.inc "is a table walk rather than a switch with fifty arms", and
; the same argument applies here.
proc __chk_row_lomap, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_lo, dq
		slot chkw_op, 16
		slot chkw_kd, dq
		slot chkw_ax, dq
		slot chkw_sl, dq
		slot chkw_of, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .node:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	mov	[chkw_kd], rcx
	movzx	ecx, word [rax + AstNode.aux]
	mov	[chkw_ax], rcx
	mov	ecx, [rax + AstNode.a]
	mov	[chkw_op + 0], ecx
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_op + 4], ecx
	mov	ecx, [rax + AstNode.c]
	mov	[chkw_op + 8], ecx
	mov	ecx, [rax + AstNode.d]
	mov	[chkw_op + 12], ecx
	mov	[chkw_lo], r12
	mov	qword [chkw_sl], 0
  .slot:
	mov	rax, [chkw_sl]
	cmp	rax, 4
	jge	.store
	mov	rdi, [chkw_kd]
	mov	rsi, rax
	call	ast_role_of
	mov	r13, rax			; the role
	mov	rax, [chkw_sl]
	lea	rcx, [chkw_op]
	mov	eax, [rcx + rax*4]
	mov	r8, rax				; the slot's value
	cmp	r13, AST_R_NODE
	je	.child
	cmp	r13, AST_R_NODEQ
	je	.child
	cmp	r13, AST_R_ROWI
	je	.rowi
	cmp	r13, AST_R_LIST
	je	.list
	cmp	r13, AST_R_LIST2
	je	.list
	jmp	.slot_next
  .rowi:
	mov	rax, [chkw_ax]
	test	rax, AST_ROW_SICUT
	jnz	.slot_next			; an interner id, not a node
  .child:
	test	r8, r8
	jz	.slot_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, r8
	call	__chk_row_g4
	mov	rcx, [chkw_lo]
	cmp	rax, rcx
	jge	.slot_next
	mov	[chkw_lo], rax
	jmp	.slot_next
  .list:
	test	r8, r8
	jz	.slot_next
	mov	rax, [chkw_sl]
	inc	rax
	lea	rcx, [chkw_op]
	mov	eax, [rcx + rax*4]		; the count in the NEXT slot
	cmp	r13, AST_R_LIST2
	jne	.have_n
	add	rax, rax			; `Si` stores (cond, block) PAIRS
  .have_n:
	mov	r13, rax			; elements remaining
	mov	[chkw_of], r8			; r8 is caller-saved and the two
						; calls below clobber it
  .elem:
	test	r13, r13
	jz	.slot_next
	mov	rdi, r14
	mov	rsi, [chkw_of]
	call	ast_extra_at
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, rax
	call	__chk_row_g4
	mov	rcx, [chkw_lo]
	cmp	rax, rcx
	jge	.elem_next
	mov	[chkw_lo], rax
  .elem_next:
	inc	qword [chkw_of]
	dec	r13
	jmp	.elem
  .slot_next:
	inc	qword [chkw_sl]
	jmp	.slot
  .store:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, r12
	mov	rdx, [chkw_lo]
	call	__chk_row_s4
	inc	r12
	jmp	.node
  .done:
	return
endp

; `wenc[i]` = the innermost `Fn` or `Lambda` node containing `i`, or 0 at
; module level. Ascending order is innermost-first (a `Lambda` inside a
; function has the smaller id, by postorder), so "first writer wins" is
; "innermost wins" with no comparison.
proc __chk_row_encmap, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_j, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .node:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_FN
	je	.fn
	cmp	ecx, AST_LAMBDA
	je	.fn
	jmp	.next
  .fn:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, r12
	call	__chk_row_g4
	mov	[chkw_j], rax
  .fill:
	mov	rax, [chkw_j]
	cmp	rax, r12
	jg	.next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wenc
	mov	rsi, rax
	call	__chk_row_g4
	test	rax, rax
	jnz	.fill_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wenc
	mov	rsi, [chkw_j]
	mov	rdx, r12
	call	__chk_row_s4
  .fill_next:
	inc	qword [chkw_j]
	jmp	.fill
  .next:
	inc	r12
	jmp	.node
  .done:
	return
endp

; `wblk[i]` = the innermost `Block` node containing `i`, or 0 outside any
; block. Same shape as `__chk_row_encmap`: ascending node order is
; innermost-first (a nested block has the smaller id, by postorder), so "first
; writer wins" is "innermost wins" with no comparison. Used by `__chk_row_eff`
; to bound a statement-form `sub`'s lexical scope to the end of its own block.
proc __chk_row_blkmap, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_bj, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .node:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_BLOCK
	jne	.next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, r12
	call	__chk_row_g4
	mov	[chkw_bj], rax
  .fill:
	mov	rax, [chkw_bj]
	cmp	rax, r12
	jg	.next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wblk
	mov	rsi, rax
	call	__chk_row_g4
	test	rax, rax
	jnz	.fill_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wblk
	mov	rsi, [chkw_bj]
	mov	rdx, r12
	call	__chk_row_s4
  .fill_next:
	inc	qword [chkw_bj]
	jmp	.fill
  .next:
	inc	r12
	jmp	.node
  .done:
	return
endp

; ---- spec §4.3: the mark of each PRELUDE row -------------------------------
; One byte per row of `prelude/interface.inc` part B, indexed by
; `CHK_TY_PRE_* - 1`: the §4.6 ordinal (`AST_CAP_*`) of the atom that row's
; type bears, or 0 for none. Only a row that names a STRUCT is ever read --
; `__chk_row_tyatoms`'s `.pre` arm is the one consumer -- but the table covers
; every row so that adding a prelude struct is an edit here and nowhere else.
;
; THIS RESTATES A FACT IT CANNOT READ, and that is a defect, not a design.
; `interface.inc` part B row `EXS_IFACE_D_SCRIPTOR_A` declares
; `Scriptor.a : ambitus` with `EXS_IFACE_CAP_AMBITUS` in its `atom` byte, and
; row `EXS_IFACE_D_SCRIPTOR` carries `EXS_IFACE_F_CAPBEARING` -- but part B is
; emitted ONLY when the includer defines `EXS_IFACE_EMIT_DECLS`, which the
; compiler does not (checker/types/prim.inc takes that file for its constants
; alone). So the bytes are not in `exsc` to walk, and the mark has to be
; written down a second time. `interface.inc` itself asserts
; `EXS_IFACE_CAP_AMBITUS = AST_CAP_AMBITUS`, so the two spellings cannot drift
; apart silently; that the FACT can drift is reported, with the ask: a
; `chk_ty_prelude_mark(k)` in `checker/types/` would delete this table.
;
; Between two `proc` bodies and never fallen into -- the placement
; checker/types/prim.inc, diag/render.inc and ast/kinds.inc all use.
chk_row_pre_marks:
	db AST_CAP_AMBITUS	; 1 `structura Scriptor` -- mark {ambitus},
				;   through its field `a` (spec §4.3)
	db AST_CAP_AMBITUS	; 2 `Scriptor.a : ambitus`
	db 0			; 3 `Scriptor.descriptor : i32`
	db 0			; 4 `functio ambitus(m: Christus) -> ambitus`
	db 0			; 5 `functio ad_exitum(a: ambitus) -> Scriptor`
	db 0			; 6 `functio scribe(s: Scriptor, t: textus)`
	db 0			; 7 `functio alloc(m: Christus, n: mensura)`
	db 0			; 8 `functio scribe_octeto(s: Scriptor, b: u8)`
	db AST_CAP_AMBITUS	; 9 `structura Lector` -- mark {ambitus}, through
				;   its field `a`, exactly as row 1. `Lector`
				;   declares no FIELD row (interface.inc part A
				;   says why), so this byte is the only place the
				;   mark is written down -- which is the drift
				;   this header already reports, now with one
				;   fewer row to cross-read it against.
	db 0			; 10 `functio ab_introitu(a: ambitus) -> Lector`
	db 0			; 11 `functio lege_octeto(l: Lector) -> u16`
	db AST_CAP_ARCHIVUM	; 12 `structura Directorium` -- mark {archivum}
				;   (ADR 0017), with no FIELD row, `Lector`'s
				;   precedent: this byte is the mark
	db 0			; 13 `functio archivum(m: Christus) -> archivum`
	db 0			; 14 `functio ad_radicem(a: archivum, via: textus)`
	db 0			; 15 `functio infra(d: Directorium, via: textus)`
	db 0			; 16 `functio lege_ex(d: Directorium, via: textus)`
	db 0			; 17 `functio crea(d: Directorium, via: textus)`
	db AST_CAP_ARCHIVUM	; 18 `structura Lectorium` -- mark {archivum}
	db 0			; 19 `functio exlege_octeto(r: Lectorium)`
	db AST_CAP_ARCHIVUM	; 20 `structura Scriptorium` -- mark {archivum}
	db 0			; 21 `functio inscribe(w: Scriptorium, t: textus)`
	db 0			; 22 `functio inscribe_octeto(w: Scriptorium, b: u8)`
	db 0			; 23 `functio scribe_octetos(s: Scriptor, …)`
				;   spec §4.6: the bulk pair's write half.
				;   The authority is the RECEIVER's mark,
				;   drawn through `Scriptor`'s row 1, so
				;   this row bears nothing. A bulk write is
				;   not a larger authority than a one-byte
				;   write.
	db 0			; 24 `functio lege_octetos(l: Lector, …)`
				;   The mirror: the authority is the
				;   RECEIVER's mark, drawn through
				;   `Lector`'s row 9.
	db 0			; 25 `functio horologium(m: Christus) -> horologium`
	db AST_CAP_HOROLOGIUM	; 26 `structura Horologium` -- mark {horologium} (ADR 0023)
	db 0			; 27 `functio monotonicum(h: horologium) -> Horologium`
	db 0			; 28 `functio nunc_ns(c: Horologium) -> u64`
	db 0			; 29 `functio dormi_ns(c: Horologium, ns: u64) -> u64`
	db AST_CAP_HOROLOGIUM	; 30 `structura HorologiumMurale` -- mark {horologium} (ADR 0023)
	db 0			; 31 `functio murale(h: horologium) -> HorologiumMurale`
	db 0			; 32 `functio epocha_ns(w: HorologiumMurale) -> u64`
	db 0			; 33 `functio fortuna(m: Christus) -> fortuna` (ADR 0024)
	db 0			; 34 `functio imple_octetos(f: fortuna, …)`
	db 0			; 35 `functio alea_u64(f: fortuna) -> u64`
	db 0			; 36 `functio alea_u32(f: fortuna) -> u32`
	; ADR 0025: native IPv4 networking (`rete`)
	db 0			; 37 `functio rete(m: Christus) -> rete`
	db AST_CAP_RETE		; 38 `structura Auscultator` -- mark {rete}
	db 0			; 39 `functio ausculta(r: rete, ip: u32, portus: u16)`
	db 0			; 40 `functio portus(l: Auscultator)`
	db 0			; 41 `functio accipe(l: Auscultator)`
	db 0			; 42 `functio paratus(l: Auscultator, ms: u32)`
	db 0			; 43 `functio claude(l: Auscultator)`
	db AST_CAP_RETE		; 44 `structura Connexio` -- mark {rete}
	db 0			; 45 `functio connecte(r: rete, ip: u32, portus: u16)`
	db 0			; 46 `functio mitte(c: Connexio, b: &acies<u8, 0>, n: mensura)`
	db 0			; 47 `functio recipe(c: Connexio, b: &mutabilis acies<u8, 0>, n: mensura)`
	db 0			; 48 `functio paratus(c: Connexio, ms: u32)`
	db 0			; 49 `functio claude(c: Connexio)`
	db AST_CAP_RETE		; 50 `structura Datagramma` -- mark {rete}
	db 0			; 51 `functio liga(r: rete, ip: u32, portus: u16)`
	db 0			; 52 `functio portus(u: Datagramma)`
	db 0			; 53 `functio mitte_ad(u: Datagramma, b: &acies<u8, 0>, n: mensura, ip: u32, portus: u16)`
	db 0			; 54 `functio recipe_ex(u: Datagramma, b: &mutabilis acies<u8, 0>, n: mensura)`
	db 0			; 55 `functio paratus(u: Datagramma, ms: u32)`
	db 0			; 56 `functio claude(u: Datagramma)`
	; ADR 0027 -- Filum (rows 57..89)
	db 0			; 57 functio filum(m: Christus) -> Filum
	db AST_CAP_FILUM	; 58 structura Operarius -- mark {Filum}
	db 0			; 59 functio parere
	db 0			; 60 functio iunge
	db AST_CAP_FILUM	; 61 structura Atomicus -- mark {Filum}
	db 0			; 62 functio crea_atomicum
	db 0			; 63 functio clavis_atomici
	db 0			; 64 functio aperi_atomicum
	db 0			; 65 functio lege_atomicum
	db 0			; 66 functio pone_atomicum
	db 0			; 67 functio adde_atomicum
	db 0			; 68 functio commuta_atomicum
	db 0			; 69 functio libera_atomicum
	db AST_CAP_FILUM	; 70 structura Claustrum -- mark {Filum}
	db 0			; 71 functio crea_claustrum
	db 0			; 72 functio clavis_claustri
	db 0			; 73 functio aperi_claustrum
	db 0			; 74 functio obsera
	db 0			; 75 functio resera
	db 0			; 76 functio libera_claustrum
	db AST_CAP_FILUM	; 77 structura Signum -- mark {Filum}
	db 0			; 78 functio crea_signum
	db 0			; 79 functio clavis_signi
	db 0			; 80 functio aperi_signum
	db 0			; 81 functio signa
	db 0			; 82 functio hauri
	db 0			; 83 functio claude_signum
	db AST_CAP_FILUM	; 84 structura Reactor -- mark {Filum}
	db 0			; 85 functio crea_reactorem
	db 0			; 86 functio inscribe_signum
	db 0			; 87 functio exime_signum
	db 0			; 88 functio expecta
	db 0			; 89 functio claude_reactorem
assert $ - chk_row_pre_marks = CHK_TY_PRE_COUNT

; ---- spec §4.3: the atoms a TYPE bears -------------------------------------
; rax = the atom mask type `chkw_ty` bears. A struct's contribution is read
; from `wbear`, which is the fixpoint variable -- so this routine never
; recurses through a nominal type and a struct that points at itself
; terminates. The remaining recursion is through type CONSTRUCTORS
; (`ptr` `ref` `refc` `borrow` `acies` `eventus` `red`), which checker.md
; section 2.3 lists as the transitive paths and which the type table builds
; bottom-up; the depth bound is belt and braces.
proc __chk_row_tyatoms, chkw_wk, chkw_ty, chkw_dp
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	r12, [chkw_ty]
	test	r12, r12
	jz	.none
	mov	rax, [chkw_dp]
	mov	rcx, CHK_ROW_DEPTH_MAX
	rassert	rax le rcx
	mov	r13, [rbx + ChkRowWork.wtree]
	mov	rax, [r13 + Ast.types.len]
	rassert	r12 le rax
	mov	rdi, r13
	mov	rsi, r12
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_CAP
	je	.cap
	cmp	ecx, AST_TY_STRUCT
	je	.struc
	cmp	ecx, AST_TY_FN
	je	.row
	cmp	ecx, AST_TY_DYN
	je	.row
	cmp	ecx, AST_TY_PTR
	je	.inner
	cmp	ecx, AST_TY_REF
	je	.inner
	cmp	ecx, AST_TY_REFC
	je	.inner
	cmp	ecx, AST_TY_BORROW
	je	.inner
	cmp	ecx, AST_TY_ACIES
	je	.inner
	cmp	ecx, AST_TY_EVENTUS
	je	.inner
	cmp	ecx, AST_TY_RED
	je	.inner
  .none:
	xor	eax, eax
	return
  .cap:
	mov	r12d, [rax + AstType.a]		; the atom's DECLARATION
	mov	rdi, r13
	call	ast_cap_base
	rassert	rax ge 1
	mov	rcx, r12
	sub	rcx, rax
	rassert	rcx ge 0
	mov	rdx, AST_CAP_COUNT
	dec	rdx
	rassert	rcx le rdx
	mov	rax, 1
	shl	rax, cl
	return
  .struc:
	mov	esi, [rax + AstType.a]		; the struct's DECLARATION -- or,
						; bit 31 set, a PRELUDE reference
	bt	rsi, 31
	jc	.pre
	mov	rax, [r13 + Ast.decls.len]
	rassert	rsi le rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wbear
	call	__chk_row_g4
	return
  .pre:
	; A prelude struct has no `AstDecl` (checker/types/prim.inc's
	; `chk_ty_prelude_type`: "`Scriptor` HAS NO `AstDecl`, so its nominal
	; `struct` type cannot carry a declaration id in `a`"), so `wbear` has
	; no entry for it and the fixpoint above never saw its fields. Its mark
	; comes from the table below instead.
	and	esi, CHK_TY_PRE_MASK
	rassert	rsi ge 1
	mov	rax, CHK_TY_PRE_COUNT
	rassert	rsi le rax
	lea	rax, [chk_row_pre_marks]
	movzx	ecx, byte [rax + rsi - 1]
	test	ecx, ecx
	jz	.none
	dec	ecx
	mov	rax, 1
	shl	rax, cl
	return
  .row:
	mov	esi, [rax + AstType.b]
	mov	rdi, r13
	call	chk_row_atoms
	return
  .inner:
	mov	esi, [rax + AstType.a]
	mov	rdi, rbx
	mov	rdx, [chkw_dp]
	inc	rdx
	call	__chk_row_tyatoms
	return
endp

; ---- spec §4.3: the capability-bearing fixpoint ----------------------------
; "A type with a capability-typed field, transitively, is capability-bearing;
; the checker computes the mark." Iterated in DECLARATION order until nothing
; changes; the join is union, so the least fixpoint is unique and the order is
; a performance choice, not a semantic one (checker.md section 4).
;
; §4.3's "must be declared so" has no syntax in §8.6 -- checker.md finding 7 --
; so nothing is compared against a written mark; `AST_F_CAPBEAR` is set and
; the `ego` emitter reads it.
proc __chk_row_bear, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_m, dq
		slot chkw_n, dq
		slot chkw_i, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
  .round:
	mov	qword [rbx + ChkRowWork.wchg], 0
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.round_end
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_STRUCT
	jne	.decl_next
	mov	esi, [rax + AstDecl.node]
	test	rsi, rsi
	jz	.decl_next
	mov	rdi, r14
	call	ast_node_at
	mov	ecx, [rax + AstNode.a]
	mov	[chkw_i], rcx			; the field list's offset
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_n], rcx
	mov	qword [chkw_m], 0
  .field:
	cmp	qword [chkw_n], 0
	jle	.have_mask
	mov	rdi, r14
	mov	rsi, [chkw_i]
	call	ast_extra_at			; the `Field` node
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	esi, [rax + AstNode.d]		; its `Field` declaration
	test	rsi, rsi
	jz	.field_next
	mov	rdi, r14
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	mov	rdi, rbx
	xor	rdx, rdx
	call	__chk_row_tyatoms
	or	[chkw_m], rax
  .field_next:
	inc	qword [chkw_i]
	dec	qword [chkw_n]
	jmp	.field
  .have_mask:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wbear
	mov	rsi, r12
	call	__chk_row_g4
	mov	rcx, [chkw_m]
	cmp	rax, rcx
	je	.decl_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wbear
	mov	rsi, r12
	mov	rdx, [chkw_m]
	call	__chk_row_s4
	mov	qword [rbx + ChkRowWork.wchg], 1
  .decl_next:
	inc	r12
	jmp	.decl
  .round_end:
	inc	qword [rbx + ChkRowWork.wrnd]
	cmp	qword [rbx + ChkRowWork.wchg], 0
	jne	.round

	; ---- publish the flag ----
	mov	r12, 1
  .flag:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, rbx
	add	rdi, ChkRowWork.wbear
	mov	rsi, r12
	call	__chk_row_g4
	test	rax, rax
	jz	.flag_next
	mov	rdi, r14
	mov	rsi, r12
	mov	rdx, AST_F_CAPBEAR
	call	ast_decl_flag
  .flag_next:
	inc	r12
	jmp	.flag
  .done:
	return
endp

; ---- EXS-E0500 AND EXS-E0501, WHICHEVER -- ONE PER BINDING ------------------
; Spec §4.1 rule 7, verbatim: *"No module-level mutable state. (`EXS-E0500`;
; with a capability, `EXS-E0501`.)"* That parenthesis is ONE code chosen by
; whether the binding's type is capability-bearing (spec §4.3), not two codes
; that both fire, and the choice needs `Decl.ty` -- so this pass makes it and
; pass 1 says nothing (checker/resolve/resolve.inc's `.binding` arm records
; why). `mutabilis retis_globalis: rete;` (§14 entry 11) emitted BOTH codes
; while `E0500` was pass 1's; measured, and that is what this arm fixes.
;
; The three cases, and nothing else raises:
;
;   capability-bearing type, `firma` or `mutabilis`   `EXS-E0501`
;   not capability-bearing, `mutabilis`               `EXS-E0500`
;   not capability-bearing, `firma`                   nothing
;
; "Module-level" is `AstDecl.parent == 0` and `mutabilis` is
; `AST_F_MUTABILIS`, both already on the declaration -- no new `Decl.flags`
; bit (checker.md hazard H4 says there is none to spend). The span is the
; `Binding` node (checker.md section 2.4's table for both codes), moved onto
; the DECLARATION for `E0500` so that its required fix -- §8.3 promises one,
; `diag_fix_required` lists 500 -- starts exactly at the `mutabilis` keyword,
; which is what pass 1 did and what `tests/unit/chk_e0500_module_mutabilis.asm`
; pins.
proc __chk_row_e0501, chkw_wk
	uses	rbx, r12, r13, r14
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_BINDING
	jne	.next
	mov	ecx, [rax + AstDecl.parent]
	test	ecx, ecx
	jnz	.next				; not module level
	mov	r13d, [rax + AstDecl.node]
	mov	esi, [rax + AstDecl.ty]
	mov	rdi, rbx
	xor	rdx, rdx
	call	__chk_row_tyatoms
	test	rax, rax
	jnz	.cap
	; not capability-bearing: `EXS-E0500` iff the binding is `mutabilis`
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_MUTABILIS
	jz	.next
	test	r13, r13
	jz	.d500
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 500
	mov	rcx, r13
	call	__chk_row_at
	jmp	.fix500
  .d500:
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 500
	mov	rcx, r12
	call	__chk_row_atd
  .fix500:
	; rax = the buffered `ChkDiag` (`chk_raise`/`chk_raise_span` return it
	; and both wrappers pass it through). The caret moves onto the
	; declaration's span, and the fix is the one edit that span starts at:
	; `mutabilis` -> `firma` (resolve.inc's `CHK_MUTABILIS_LEN` and
	; `chk_lit_firma`, which that file keeps with the other `E05xx` text).
	mov	r13, rax
	mov	rdi, [rbx + ChkRowWork.wctx]
	mov	rsi, r13
	mov	rdx, r12
	call	__chk_at_decl
	mov	dword [r13 + ChkDiag.fkind], DIAG_FIX_REPLACE
	mov	eax, [r13 + ChkDiag.caret.file_id]
	mov	[r13 + ChkDiag.fx.file_id], eax
	mov	eax, [r13 + ChkDiag.caret.start]
	mov	[r13 + ChkDiag.fx.start], eax
	mov	dword [r13 + ChkDiag.fx.len], CHK_MUTABILIS_LEN
	lea	rcx, [chk_lit_firma]
	mov	[r13 + ChkDiag.ftxt], rcx
	mov	qword [r13 + ChkDiag.ftxtn], CHK_LIT_FIRMA_LEN
	jmp	.next
  .cap:
	test	r13, r13
	jz	.by_decl
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 501
	mov	rcx, r13
	call	__chk_row_at
	jmp	.next
  .by_decl:
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 501
	mov	rcx, r12
	call	__chk_row_atd
  .next:
	inc	r12
	jmp	.decl
  .done:
	return
endp

; ---- which declarations have a row -----------------------------------------
; rax = 1 for the four declaration kinds that carry an `fn` type and therefore
; a row (checker.md section 2.5: `Decl.ty` != 0 on `FN` `EXTERNFN` `MEMBER`
; `LAMBDA`, "an `fn` type whose `b` is the FINAL row"), else 0.
proc __chk_row_isfn, chkw_k
	locals
	endl
	mov	rax, [chkw_k]
	cmp	rax, AST_D_FN
	je	.yes
	cmp	rax, AST_D_MEMBER
	je	.yes
	cmp	rax, AST_D_EXTERNFN
	je	.yes
	cmp	rax, AST_D_LAMBDA
	je	.yes
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; rax = the `Sig` node of function declaration `chkw_d`, rdx = its `Fn` or
; `Lambda` node; 0/0 if it has neither. Both kinds put the `Sig` in `a`
; (typed-ast.md section 2.3).
proc __chk_row_sig, chkw_wk, chkw_d
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	rbx, [rbx + ChkRowWork.wtree]
	mov	rdi, rbx
	mov	rsi, [chkw_d]
	call	ast_decl_at
	mov	r12d, [rax + AstDecl.node]
	test	r12, r12
	jz	.none
	mov	rdi, rbx
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_FN
	je	.have
	cmp	ecx, AST_LAMBDA
	je	.have
  .none:
	xor	eax, eax
	xor	edx, edx
	return
  .have:
	mov	eax, [rax + AstNode.a]
	mov	rdx, r12
	return
endp

; ---- seeding: declared or inferred, and what the declaration says ----------
; Spec §4.1 rules 5 and 6, read as checker.md section 2.3 reads them (finding
; 10): a function is DECLARED when it writes a `poscit`, when it is
; `publica`, or when it has no body to infer from -- an `externus` signature
; and an interface member both fall in the third case, and rule 5's "infer
; from their bodies, transitively" cannot mean anything for a function that
; has none. Everything else is inferred.
proc __chk_row_seed, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_sg, dq
		slot chkw_fn, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	mov	rdi, rcx
	call	__chk_row_isfn
	test	rax, rax
	jz	.next
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_sig
	mov	[chkw_sg], rax
	mov	[chkw_fn], rdx
	test	rax, rax
	jz	.next

	; the `Sig`'s own row node, and the `Fn`'s flags
	mov	rdi, r14
	mov	rsi, [chkw_sg]
	call	ast_node_at
	mov	r13d, [rax + AstNode.d]		; `Row` node, or 0
	mov	rdi, r14
	mov	rsi, [chkw_fn]
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_LAMBDA
	je	.body_known			; a lambda has no `publica` and
						; always a body, so it is
						; inferred unless it writes a
						; `poscit` (spec §8.6 decision 2,
						; checker.md section 2.3)
	movzx	ecx, word [rax + AstNode.aux]
	test	ecx, AST_FN_PUBLICA
	jnz	.declared
	mov	ecx, [rax + AstNode.b]		; the body
	test	ecx, ecx
	jz	.declared			; nothing to infer from
  .body_known:
	test	r13, r13
	jnz	.declared
	jmp	.next				; inferred: the masks stay 0

  .declared:
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_of_node
	mov	r13, rax
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_atoms
	mov	rdi, rbx
	add	rdi, ChkRowWork.wrat
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_row_s4
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_ords
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_row_s8
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdcl
	mov	rsi, r12
	mov	rdx, 1
	call	__chk_row_s1
  .next:
	inc	r12
	jmp	.decl
  .done:
	return
endp

; ---- D2: PARAMETER providers, from the declaration table --------------------
; Spec §4.1 rule 4's "received as a parameter" way, read off `Ast.decls` rather
; than off pass 1's frames. A capability-typed `PARAM` of `F` provides its atom
; for the whole of `F`, unconditionally -- a parameter is in scope at every
; draw in the body. The OTHER declared provider, `sub P = e` (rule 4's "bound
; by `sub`"), is NOT registered here: it must be withheld from draws inside its
; own initializer `e` (the self-provision rule), which is a node-scoped fact,
; so `__chk_row_eff` handles it per node in `weff`. The third way (a field of
; the receiver) is deliberately NOT a provider: checker.md section 2.1 rule 2
; declines it, because reading it as one would make lookup search the
; receiver's fields and that is the kill criterion firing.
proc __chk_row_prov, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ad, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_PARAM
	jne	.next
  .maybe:
	mov	r13d, [rax + AstDecl.parent]
	test	r13, r13
	jz	.next
	mov	esi, [rax + AstDecl.ty]
	test	rsi, rsi
	jz	.next
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_CAP
	jne	.next
	mov	ecx, [rax + AstType.a]		; the atom's declaration
	mov	[chkw_ad], rcx
	mov	rdi, r14
	call	ast_cap_base
	rassert	rax ge 1
	mov	rcx, [chkw_ad]
	sub	rcx, rax
	rassert	rcx ge 0
	mov	rdx, AST_CAP_COUNT
	dec	rdx
	rassert	rcx le rdx
	mov	rax, 1
	shl	rax, cl
	mov	[chkw_ad], rax			; the atom's BIT, now
	mov	rdi, rbx
	add	rdi, ChkRowWork.wprov
	mov	rsi, r13
	call	__chk_row_g4
	or	rax, [chkw_ad]
	mov	rdi, rbx
	add	rdi, ChkRowWork.wprov
	mov	rsi, r13
	mov	rdx, rax
	call	__chk_row_s4
  .next:
	inc	r12
	jmp	.decl
  .done:
	return
endp

; ---- D2: the providers IN SCOPE at every node, by LEXICAL scope ------------
; `weff[N]` = the capability atoms a draw at node `N` may use: the PARAM
; providers of `N`'s enclosing function (always in scope, from `wprov`), PLUS
; every `sub` of that function whose LEXICAL SCOPE covers `N`. This mirrors the
; §4.5 frame walk the lowering does (resolve.inc's `.sub` arm and
; lower/stmt.inc's `__lwr_sub`): `sub P = e` binds `P`
;
;   - STATEMENT form (`sub P = e;`, `Sub.c == 0`): from JUST AFTER the `sub`
;     node to the END of its enclosing block (`wblk`). Nodes at or before the
;     `sub` -- its own initializer `e` among them, since `e` is in the `sub`'s
;     own subtree and so has a SMALLER id -- are out of scope, and so is
;     anything after the block; and
;   - BLOCK form (`sub P = e { body }`, `Sub.c != 0`): WITHIN `body` only
;     (`Sub.c`'s subtree). `e` (`Sub.b`) is a sibling subtree, before `body`,
;     so it is out of scope -- self-provision -- and later statements are too.
;
; So a `sub` does NOT provide to a draw in its own initializer (self-provision,
; spec §4.1 rule 4), to a call textually BEFORE it, or into a SIBLING branch --
; each of which the lowering also refuses. The fixpoint and `__chk_row_e0421`
; subtract `weff[drawing node]`, so the checker now matches the lowering across
; the whole `sub`-provision class, not just self-provision.
;
; WHY ADDITIVE, NOT `wprov & ~scope[N]`. Rebuilding the in-scope set by OR-ing
; each `sub` over its own scope -- rather than masking a self-`sub`'s atom out
; of a flat union -- is what keeps a draw covered by ANOTHER in-scope provider
; (a param, or a different `sub` whose scope does reach it) accepted. A `sub`
; inside a nested `Lambda` is NOT folded into the enclosing function: `wenc`
; attributes the `Lambda`'s body to the `Lambda`, and the scatter's `wenc`
; guard keeps a `sub` from leaking across that boundary, as `wprov`'s keying
; does for params.
;
; SAFETY (D2's contract -- accepts what a frame walk would reject, never the
; reverse): a `sub` whose enclosing block is not found (`wblk == 0`, which a
; real statement never is) falls back to the whole function -- an
; OVER-approximation, never an over-rejection.
proc __chk_row_eff, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ef_p,   dq	; the current `sub`'s atom bit
		slot chkw_ef_sn,  dq	; the `Sub` node
		slot chkw_ef_fn,  dq	; the enclosing function's `Fn` node
		slot chkw_ef_lo,  dq	; the `sub`'s lexical scope [lo, hi], node ids
		slot chkw_ef_hi,  dq
		slot chkw_ef_n,   dq	; the scatter index
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]

	; ---- base: each node inherits its enclosing function's PARAM mask ----
	mov	r12, 1
  .init:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.subs
	mov	rdi, rbx
	add	rdi, ChkRowWork.wenc
	mov	rsi, r12
	call	__chk_row_g4			; the node's enclosing `Fn`/`Lambda`
	test	rax, rax
	jz	.init_next			; module level: no provider in scope
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	esi, [rax + AstNode.d]		; that function's declaration
	test	rsi, rsi
	jz	.init_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wprov
	call	__chk_row_g4			; its PARAM providers
	mov	rdi, rbx
	add	rdi, ChkRowWork.weff
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_row_s4
  .init_next:
	inc	r12
	jmp	.init

	; ---- each capability `sub`: provide its atom over its LEXICAL scope ----
  .subs:
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_SUB
	jne	.decl_next
	mov	r13d, [rax + AstDecl.parent]
	test	r13, r13
	jz	.decl_next			; module level: nothing to scope to
	mov	esi, [rax + AstDecl.ty]
	test	rsi, rsi
	jz	.decl_next
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_CAP
	jne	.decl_next			; a `sub` of a non-atom provides nothing
	; the atom's bit (mirrors `__chk_row_prov`)
	mov	ecx, [rax + AstType.a]		; the atom's declaration
	mov	[chkw_ef_p], rcx
	mov	rdi, r14
	call	ast_cap_base
	rassert	rax ge 1
	mov	rcx, [chkw_ef_p]
	sub	rcx, rax
	rassert	rcx ge 0
	mov	rdx, AST_CAP_COUNT
	dec	rdx
	rassert	rcx le rdx
	mov	rax, 1
	shl	rax, cl
	mov	[chkw_ef_p], rax		; the atom's BIT, now
	; the `Sub` node, for its RHS slots
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.node]
	mov	[chkw_ef_sn], rcx
	test	rcx, rcx
	jz	.decl_next
	; the enclosing function's `Fn` node
	mov	rdi, r14
	mov	rsi, r13
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.node]
	mov	[chkw_ef_fn], rcx
	test	rcx, rcx
	jz	.decl_next
	; ---- the lexical scope [lo, hi] ----
	mov	rdi, r14
	mov	rsi, [chkw_ef_sn]
	call	ast_node_at
	mov	ecx, [rax + AstNode.c]		; the block-form body, or 0
	test	rcx, rcx
	jz	.stmtform
	; BLOCK form: the body `Sub.c`'s subtree [wlo[c], c]. `Sub.b` is a
	; sibling subtree, before `c`, so it is not in this range.
	mov	[chkw_ef_hi], rcx
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, rcx
	call	__chk_row_g4
	mov	[chkw_ef_lo], rax
	jmp	.scan_init
  .stmtform:
	; STATEMENT form: from just after the `sub` to the end of its
	; enclosing block. (sub, wblk[sub]] excludes the `sub`'s own subtree
	; -- its initializer included -- below, and anything after the block.
	mov	rdi, rbx
	add	rdi, ChkRowWork.wblk
	mov	rsi, [chkw_ef_sn]
	call	__chk_row_g4
	test	rax, rax
	jz	.stmt_fallback
	mov	[chkw_ef_hi], rax
	mov	rax, [chkw_ef_sn]
	inc	rax
	mov	[chkw_ef_lo], rax
	jmp	.scan_init
  .stmt_fallback:
	; no enclosing block (a statement always has one; belt and braces):
	; the whole function -- over-approximate, never over-reject.
	mov	rax, [chkw_ef_fn]
	mov	[chkw_ef_hi], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlo
	mov	rsi, [chkw_ef_fn]
	call	__chk_row_g4
	mov	[chkw_ef_lo], rax
  .scan_init:
	mov	rax, [chkw_ef_lo]
	mov	[chkw_ef_n], rax
  .scan:
	mov	rax, [chkw_ef_n]
	cmp	rax, [chkw_ef_hi]
	jg	.decl_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wenc
	mov	rsi, [chkw_ef_n]
	call	__chk_row_g4
	cmp	rax, [chkw_ef_fn]
	jne	.scan_next			; inside a nested lambda: not F's
	mov	rdi, rbx
	add	rdi, ChkRowWork.weff
	mov	rsi, [chkw_ef_n]
	call	__chk_row_g4
	or	rax, [chkw_ef_p]
	mov	rdi, rbx
	add	rdi, ChkRowWork.weff
	mov	rsi, [chkw_ef_n]
	mov	rdx, rax
	call	__chk_row_s4
  .scan_next:
	inc	qword [chkw_ef_n]
	jmp	.scan
  .decl_next:
	inc	r12
	jmp	.decl
  .done:
	return
endp

; ---- the use list ----------------------------------------------------------
; checker.md section 2.3's "what draws", MINUS the one pass 1 already
; accounted for. `chk_resolve` looked up every atom named in expression
; position against the frames and appended a `ChkUse` for each that no frame
; provided; `__chk_row_seed_draws`, below, folds those in. What is left, and
; what this list holds, is the two resolve.inc's `__chk_draw` header hands
; over: a call whose callee's row is non-empty after substitution, and a `*T`
; type anywhere (spec §8.4: a raw pointer requires `Crudum`).
;
; Built in NODE ORDER, which is the walk order the design specifies, so the
; list -- and every diagnostic that comes out of it -- is a function of the
; input alone.
proc __chk_row_uses, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_tg, dq
		slot chkw_uk, dq
		slot chkw_en, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .node:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_CALL
	je	.call
	cmp	ecx, AST_TYPTR
	je	.rawptr
	jmp	.next
  .rawptr:
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_PTR_RAW
	jne	.next
	mov	rdi, r14
	call	ast_cap_base
	test	rax, rax
	jz	.next
	add	rax, AST_CAP_CRUDUM - 1
	mov	rdx, CHK_ROW_U_RAW
	mov	rcx, rax
	jmp	.push
  .call:
	mov	rdx, CHK_ROW_U_CALL
	mov	rcx, r12
  .push:
	; rdx = the use kind, rcx = its target
	mov	[chkw_tg], rcx
	mov	[chkw_uk], rdx
	mov	rdi, rbx
	add	rdi, ChkRowWork.wenc
	mov	rsi, r12
	call	__chk_row_g4
	test	rax, rax
	jz	.next				; module level: nothing draws
	mov	[chkw_en], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wuse
	call	vec_push
	mov	rcx, [chkw_en]
	mov	[rax + ChkRowUse.fnode], ecx
	mov	[rax + ChkRowUse.node], r12d
	mov	rcx, [chkw_uk]
	mov	[rax + ChkRowUse.ukind], ecx
	mov	rcx, [chkw_tg]
	mov	[rax + ChkRowUse.target], ecx
  .next:
	inc	r12
	jmp	.node
  .done:
	return
endp

; ---- pass 1's draws, folded into the fixpoint's starting point -------------
; `chk_resolve` hands over every DIRECT atom draw that reached a function root
; unprovided in a function whose row is INFERRED (`CHK_USE_DRAW`), and every
; `Lambda` root such a draw crossed on its way out (`CHK_USE_CAPTURE` -- spec
; §4.1 rule 4's FOURTH way, the closure-capture hole §4.2 says was found by
; measurement). Both are contributions to `ChkUse.owner`'s row, and both are
; already provider-free, so they go straight into the drawn masks; the
; fixpoint then propagates them through calls.
;
; A draw in a DECLARED function never appears here: resolve raised `E0421` for
; it at the drawing node itself.
proc __chk_row_seed_draws, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ow, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wctx]
	xor	r12, r12
  .use:
	mov	rdi, r14
	call	chk_use_count
	cmp	r12, rax
	jge	.done
	mov	rdi, r14
	mov	rsi, r12
	call	chk_use_at
	mov	ecx, [rax + ChkUse.owner]
	mov	[chkw_ow], rcx
	test	rcx, rcx
	jz	.next				; module level: no row to join
	mov	r13d, [rax + ChkUse.ord]	; the §4.6 ordinal, 1..11
	rassert	r13 ge 1
	mov	rax, AST_CAP_COUNT
	rassert	r13 le rax
	dec	r13
	mov	rcx, r13
	mov	rax, 1
	shl	rax, cl
	mov	r13, rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, [chkw_ow]
	call	__chk_row_g4
	or	rax, r13
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, [chkw_ow]
	mov	rdx, rax
	call	__chk_row_s4
  .next:
	inc	r12
	jmp	.use
  .done:
	return
endp

; ---- what one use contributes ----------------------------------------------
; rax = atoms, rdx = ordinals. Recomputed every round rather than cached,
; because a CALL's contribution moves: the callee's own row is still being
; inferred, and reading it live is exactly what makes spec §4.1 rule 5's
; "transitively" work without a call-graph traversal.
;
; A DIRECT call reads the callee DECLARATION's current row, not the row frozen
; into its `fn` type by pass 2 -- the type still carries the seed. An
; INDIRECT call (through a value: a parameter of function type, an escaped
; closure) reads the row out of the value's TYPE, which is spec §4.2's whole
; point: "an escaped closure carries its captured authority in its own type."
proc __chk_row_contrib, chkw_wk, chkw_ui
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ab, 4 * 64
		slot chkw_ca, dq
		slot chkw_co, dq
		slot chkw_nx, dq
		slot chkw_ox, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	lea	rdi, [rbx + ChkRowWork.wuse]
	mov	rsi, [chkw_ui]
	call	vec_get
	mov	r12d, [rax + ChkRowUse.ukind]
	mov	r13d, [rax + ChkRowUse.target]
	cmp	r12, CHK_ROW_U_CALL
	je	.call

	; a `*T`: `target` is `Crudum`'s declaration outright (spec §8.4).
	mov	rdi, r14
	call	ast_cap_base
	rassert	rax ge 1
	mov	rcx, r13
	sub	rcx, rax
	rassert	rcx ge 0
	mov	rdx, AST_CAP_COUNT
	dec	rdx
	rassert	rcx le rdx
	mov	rax, 1
	shl	rax, cl
	xor	edx, edx
	return

  .call:
	mov	rdi, r14
	mov	rsi, r13
	call	ast_node_at
	mov	r12d, [rax + AstNode.a]		; the callee expression
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_nx], rcx			; the argument list's offset
	mov	ecx, [rax + AstNode.c]
	mov	[chkw_ox], rcx			; the argument count
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_callee
	mov	[chkw_ca], rax
	mov	[chkw_co], rdx

  .have_row:
	cmp	qword [chkw_co], 0
	je	.plain				; no ordinal: nothing to
						; substitute, and no row is
						; created for nothing
	; ---- spec §4.2's positional substitution ----
	mov	rax, [chkw_ox]
	mov	rcx, 64
	rassert	rax le rcx
	xor	r12, r12
  .arg:
	cmp	r12, [chkw_ox]
	jge	.args_done
	mov	rdi, r14
	mov	rsi, [chkw_nx]
	add	rsi, r12
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_row_argrow		; spec §4.2 as amended: EVERY
						; type's row, not just `fn`/`dyn`
						; -- and a lambda's LIVE row
	lea	rcx, [chkw_ab]
	mov	[rcx + r12*4], eax
	inc	r12
	jmp	.arg
  .args_done:
	mov	rdi, r14
	mov	rsi, [chkw_ca]
	mov	rdx, [chkw_co]
	call	chk_row_of_masks
	mov	r13, rax
	mov	rdi, r14
	mov	rsi, r13
	lea	rdx, [chkw_ab]
	mov	rcx, [chkw_ox]
	call	chk_row_subst
	mov	r13, rax
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_atoms
	mov	[chkw_ca], rax
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_ords
	mov	[chkw_co], rax
  .plain:
	mov	rax, [chkw_ca]
	mov	rdx, [chkw_co]
	return
endp

; ---- a lambda's LIVE row ------------------------------------------------------
; `__chk_row_lamof(wk, node)` -> rax = the declaration of the `Lambda` that
; expression `node` denotes, or 0: the lambda itself, or a path to a local
; whose initializer is one (followed through aliases, `firma j = k;`, to a
; fixed depth). A lambda's row is ALWAYS inferred (spec §8.6 decision 2), so
; its current row is `wdra`/`wdro` of that declaration -- what the fixpoint has
; drawn into it so far.
;
; WHY THIS EXISTS (ADR 0017, blocker 2). A call's contribution read the row
; out of the callee's TYPE, and an argument's substitution read the row of the
; argument's TYPE. For a lambda both are pass 2's, interned before any row
; existed, so both said `{}`: a lambda that drew `archivum` (or `ambitus`) was
; called, or handed to a `sicut` parameter, and contributed NOTHING. Inside
; `salva(d) poscit sicut d` that was accepted, though nothing in `salva`
; provides `archivum`. (The lowering then trapped -- on the lambda itself,
; which it refuses outright -- so no object was produced; the checker was
; still passing what its own rule refuses.) Spec §4.2 says a row travels with
; a function-typed value; for a lambda the live row is the value's row.
;
; `[OPEN]`, NOT CLOSED BY THIS: a lambda whose row reaches a parameter whose
; TYPE has an empty row (`apply(f: functio() -> u8)`), a lambda stored in a
; struct field or returned, and a `mutabilis` local reassigned to another
; lambda are not followed -- each still contributes the type's row. What
; stops those from yielding an object is the lowering, which refuses every
; lambda (`lwr_expr`), and, behind it, `lwr_unprovided` (lower/expr.inc), which
; answers an atom with no carrier as EXS-E0421 instead of trapping.
proc __chk_row_lamof, chkw_wk, chkw_lo
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ld, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, [chkw_lo]
	mov	qword [chkw_ld], 0
  .again:
	test	r12, r12
	jz	.none
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_LAMBDA
	je	.lam
	cmp	ecx, AST_PATH
	jne	.none
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.none
	bt	r13, 31
	jc	.none				; a prelude row, never a local
	mov	rax, [r14 + Ast.decls.len]
	cmp	r13, rax
	ja	.none
	mov	rdi, r14
	mov	rsi, r13
	call	ast_decl_at
	cmp	byte [rax + AstDecl.kind], AST_D_BINDING
	jne	.none
	mov	ecx, [rax + AstDecl.node]
	test	ecx, ecx
	jz	.none
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_BINDING
	jne	.none
	test	word [rax + AstNode.aux], AST_BIND_MUT
	jnz	.none				; reassignable: `[OPEN]` above
	mov	r12d, [rax + AstNode.b]		; the initializer
	inc	qword [chkw_ld]
	cmp	qword [chkw_ld], 8
	jbe	.again
  .none:
	xor	eax, eax
	return
  .lam:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_fdecl
	return
endp

; `__chk_row_argrow(wk, argn)` -> rax = the row argument node `argn`
; substitutes at a `sicut` position: a lambda's LIVE row (above), else the row
; its TYPE carries (`__chk_row_tyrow`, spec §4.2 as amended). 0 only when the
; argument has no type at all, which `__chk_row_tyrow` already means.
proc __chk_row_argrow, chkw_wk, chkw_an
	uses	rbx, r12, r13
	locals
		slot chkw_aa, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r13, [rbx + ChkRowWork.wtree]
	mov	rdi, rbx
	mov	rsi, [chkw_an]
	call	__chk_row_lamof
	test	rax, rax
	jz	.typed
	mov	r12, rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r12
	call	__chk_row_g4
	mov	[chkw_aa], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r12
	call	__chk_row_g8
	mov	rdx, rax
	mov	rdi, r13
	mov	rsi, [chkw_aa]
	call	chk_row_of_masks
	return
  .typed:
	mov	rdi, r13
	mov	rsi, [chkw_an]
	call	ast_node_at
	mov	esi, [rax + AstNode.ty]
	mov	rdi, rbx
	call	__chk_row_tyrow
	return
endp

; ---- the callee's row, before substitution ---------------------------------
; rax = atoms, rdx = ordinals of the row the callee expression `chkw_cx1`
; carries: a DIRECT call reads the callee DECLARATION's current row (declared
; or, for an inferred one, what the fixpoint has drawn so far); an INDIRECT
; call -- or a PRELUDE-tagged member -- reads the row out of the callee's
; TYPE. Factored out of `__chk_row_contrib` so that `__chk_row_sicutcov` reads
; exactly the row the contribution was substituted from, and not a second
; copy of the rule that could drift from it.
proc __chk_row_callee, chkw_wk, chkw_cx1
	uses	rbx, r12, r13, r14
	locals
		slot chkw_cca, dq
		slot chkw_cco, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, [chkw_cx1]
	mov	qword [chkw_cca], 0
	mov	qword [chkw_cco], 0

	; A LAMBDA, written here or held in a local, is read at its LIVE inferred
	; row, never at its type's -- the type was interned by pass 2 before any
	; row existed, so it says `{}` for a lambda that draws `archivum`. Reading
	; it made `k("/")` contribute nothing and laundered the draw past every
	; declared row (`__chk_row_lamof`'s header).
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_lamof
	test	rax, rax
	jz	.nolam
	mov	r13, rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r13
	call	__chk_row_g4
	mov	[chkw_cca], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r13
	call	__chk_row_g8
	mov	[chkw_cco], rax
	jmp	.cdone
  .nolam:
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_PATH
	je	.cnamed
	cmp	ecx, AST_MEMBER
	je	.cnamed
	jmp	.cindirect
  .cnamed:
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.cindirect
	bt	r13, 31
	jc	.cindirect			; a PRELUDE-tagged `d`
						; (checker/types/prim.inc's
						; `CHK_TY_PRELUDE`) names a row
						; of `prelude/interface.inc`,
						; NOT an `AstDecl` -- handing it
						; to `ast_decl_at` trapped its
						; bounds `rassert` on
						; `0x80000004` for `m.ambitus()`.
						; `.cindirect` reads the callee's
						; TYPE and reaches the same row.
	mov	rdi, r14
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	mov	rdi, rcx
	call	__chk_row_isfn
	test	rax, rax
	jz	.cindirect
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdcl
	mov	rsi, r13
	call	__chk_row_g1
	test	rax, rax
	jz	.cinferred
	mov	rdi, rbx
	add	rdi, ChkRowWork.wrat
	mov	rsi, r13
	call	__chk_row_g4
	mov	[chkw_cca], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, r13
	call	__chk_row_g8
	mov	[chkw_cco], rax
	jmp	.cdone
  .cinferred:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r13
	call	__chk_row_g4
	mov	[chkw_cca], rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r13
	call	__chk_row_g8
	mov	[chkw_cco], rax
	jmp	.cdone

  .cindirect:
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	mov	esi, [rax + AstNode.ty]
	mov	rdi, rbx
	call	__chk_row_rowofty
	test	rax, rax
	jz	.cdone
	mov	r13, rax
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_atoms
	mov	[chkw_cca], rax
	mov	rdi, r14
	mov	rsi, r13
	call	chk_row_ords
	mov	[chkw_cco], rax

  .cdone:
	mov	rax, [chkw_cca]
	mov	rdx, [chkw_cco]
	return
endp

; rax = the row id carried by type `chkw_t2` -- `AstType.b` of an `fn` or a
; `dyn` -- or 0 for every other type. Spec §4.2: "a capability row is part of
; a function TYPE."
proc __chk_row_rowofty, chkw_wk, chkw_t2
	uses	rbx
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	rbx, [rbx + ChkRowWork.wtree]
	mov	rsi, [chkw_t2]
	test	rsi, rsi
	jz	.none
	mov	rax, [rbx + Ast.types.len]
	rassert	rsi le rax
	mov	rdi, rbx
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_FN
	je	.have
	cmp	ecx, AST_TY_DYN
	je	.have
  .none:
	xor	eax, eax
	return
  .have:
	mov	eax, [rax + AstType.b]
	return
endp

; rax = THE ROW CARRIED BY TYPE `chkw_t4`, spec §4.2's table as amended --
; "what 'the row carried by a type' means, for every type that carries one":
;
;   `functio(A) -> B poscit {R}`   -> `{R}`, i.e. `AstType.b`
;   `dyn X poscit {P}`             -> `{P}`, i.e. `AstType.b`
;   a capability atom              -> that atom alone
;   a capability-BEARING type      -> its mark (§4.3)
;   anything else                  -> the EMPTY row
;
; The last four cases are one line, because `__chk_row_tyatoms` is already
; exactly that function: it answers the atom bit for an `AST_TY_CAP`, `wbear`
; for a struct, and recurses through `ptr`/`ref`/`refc`/`borrow`/`acies`/
; `eventus`/`red`, returning 0 for everything else. A mask of 0 interns as the
; empty row, which is a REAL row with a non-zero id (rowdefs.inc) -- so
; "anything else substitutes empty" and "the argument has no type at all" stay
; distinguishable, and only the second keeps the ordinal.
;
; 0 IS RETURNED FOR ONE INPUT ONLY: type id 0, which is "pass 2 recorded no
; type here". That is what `chk_row_subst`'s second leave-it-in-place case now
; means, and nothing else reaches it.
;
; WHERE THE MARK COMES FROM, since this is the question the amendment raises:
; nowhere new. The capability-bearing fixpoint (`__chk_row_bear`, which runs
; before the row fixpoint) already leaves the mask of every struct declaration
; in `wbear`, and `__chk_row_tyatoms` already reads it. No type-indexed table
; is built. The cost is that the mask is RECOMPUTED per argument per call per
; fixpoint round -- a walk of at most `CHK_ROW_DEPTH_MAX` type records ending
; in one `vec_get` -- plus one `chk_row_of_masks`, whose intern is a linear
; scan of `Ast.rows` (intern.inc: "rows are FEW"). Both are `[UNTESTED]` as
; costs; nothing has profiled pass 3.
proc __chk_row_tyrow, chkw_wk4, chkw_t4
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkw_wk4]
	mov	r13, [rbx + ChkRowWork.wtree]
	mov	r12, [chkw_t4]
	test	r12, r12
	jz	.none
	mov	rax, [r13 + Ast.types.len]
	rassert	r12 le rax
	mov	rdi, r13
	mov	rsi, r12
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_FN
	je	.written
	cmp	ecx, AST_TY_DYN
	je	.written
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_row_tyatoms
	mov	rdi, r13
	mov	rsi, rax
	xor	rdx, rdx
	call	chk_row_of_masks
	return
  .written:
	mov	eax, [rax + AstType.b]
	return
  .none:
	xor	eax, eax
	return
endp

; rax = the declaration a `Fn`/`Lambda` node introduces, or 0.
proc __chk_row_fdecl, chkw_wk, chkw_fn2
	uses	rbx
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	rbx, [rbx + ChkRowWork.wtree]
	mov	rsi, [chkw_fn2]
	test	rsi, rsi
	jz	.none
	mov	rdi, rbx
	call	ast_node_at
	mov	eax, [rax + AstNode.d]
	return
  .none:
	xor	eax, eax
	return
endp

; ---- the fixpoint ----------------------------------------------------------
; Iterate the use list, never the tree; union each use's contribution, minus
; the drawing function's providers, into that function's drawn masks; repeat
; until a round changes nothing. A DECLARED function's row does not grow --
; its declared row IS its row (spec §4.1 rule 5 governs only inferred ones) --
; so a declared function contributes nothing to its own masks here and the
; excess becomes `EXS-E0421` in the check loop below.
;
; Termination: the join is union over a lattice of height 11 + 64 per
; function, so the number of rounds is bounded by that times the function
; count, and in practice by the longest chain of new atoms. `wrnd` records
; what it actually took; checker.md section 2.3 guessed "two rounds on the
; probe cases by inspection", which the fixtures can now check instead of
; guess.
proc __chk_row_fix, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_f, dq
		slot chkw_na, dq
		slot chkw_no, dq
		slot chkw_nd, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
  .round:
	mov	qword [rbx + ChkRowWork.wchg], 0
	xor	r12, r12
  .use:
	lea	rax, [rbx + ChkRowWork.wuse]
	mov	rax, [rax + Vec.len]
	cmp	r12, rax
	jge	.round_end
	lea	rdi, [rbx + ChkRowWork.wuse]
	mov	rsi, r12
	call	vec_get
	mov	ecx, [rax + ChkRowUse.node]
	mov	[chkw_nd], rcx			; the drawing node, for `weff`
	mov	esi, [rax + ChkRowUse.fnode]
	mov	rdi, rbx
	call	__chk_row_fdecl
	mov	r13, rax
	test	r13, r13
	jz	.use_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdcl
	mov	rsi, r13
	call	__chk_row_g1
	test	rax, rax
	jnz	.use_next			; declared rows do not grow

	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_contrib
	mov	[chkw_na], rax
	mov	[chkw_no], rdx
	mov	rdi, rbx
	add	rdi, ChkRowWork.weff
	mov	rsi, [chkw_nd]
	call	__chk_row_g4
	not	rax
	and	[chkw_na], rax			; a provider IN SCOPE here is not drawn
						; (`weff`: a `sub` not covering its own
						; RHS -- D2 self-provision)

	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r13
	call	__chk_row_g4
	mov	rcx, [chkw_na]
	or	rcx, rax
	cmp	rcx, rax
	je	.ords
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r13
	mov	rdx, rcx
	call	__chk_row_s4
	mov	qword [rbx + ChkRowWork.wchg], 1
  .ords:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r13
	call	__chk_row_g8
	mov	rcx, [chkw_no]
	or	rcx, rax
	cmp	rcx, rax
	je	.use_next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r13
	mov	rdx, rcx
	call	__chk_row_s8
	mov	qword [rbx + ChkRowWork.wchg], 1
  .use_next:
	inc	r12
	jmp	.use
  .round_end:
	inc	qword [rbx + ChkRowWork.wrnd]
	cmp	qword [rbx + ChkRowWork.wchg], 0
	jne	.round
	return
endp

; ---- spec §4.2: a caller's own `sicut` covers what it forwards ---------------
; THE DEFECT §4.2 RECORDED, AND ITS FIX. A function declared `poscit sicut s`
; that calls another declared `poscit sicut s` with the same `s` was refused
; `EXS-E0421` (docs/design/wire-codec.md, finding 9): at the call, the callee's
; ordinal substitutes to the ATOMS of `s`'s type -- `Scriptor`'s mark,
; `{ambitus}` -- and `__chk_row_e0421` subtracted those atoms only from the
; caller's declared ATOMS (`wrat`), never from the mark its own `sicut s`
; denotes. Both rows are the same `{ambitus}`, so the draw was covered and the
; checker said otherwise.
;
; WHAT IS COVERED, AND WHY NOT MORE. The caller's `sicut` items are expanded
; to the atoms their parameters' types carry (`__chk_row_sicutx`) and those
; atoms may cover ONLY atoms that reached the contribution through SUBSTITUTION
; at an ELIGIBLE argument position (`__chk_row_eligible`):
;
;   - the argument is one of the caller's own `sicut` parameters, named
;     directly -- forwarding, of any type, a function-typed one included
;     (the authority is the very value the caller's caller paid for); or
;   - the argument's type is a `structura` -- a capability-bearing value
;     carries its authority INSIDE it (§4.3), so passing one needs no carrier,
;     and a `Directorium` derived beneath a `sicut d` parameter
;     (`d.infra(...)`) can be handed on.
;
; The CALLEE may be such a parameter too: `f(x)` inside a function declaring
; `sicut f` reads `f`'s type row, which travels inside the value -- without
; this, `prototypes/capcheck/cases/ok_closure_declared.exsc`'s `consumidor`,
; which §4.2 says must be accepted, was itself refused `EXS-E0421` at `f(x)`.
;
; Never covered: an atom in the callee's own DECLARED row (it is a hidden
; carrier argument the caller must hold, and a `sicut` item binds no carrier
; -- checker.md 2.1, "Bind"; `archivum-beneath.md` D6's R1), and an atom also
; brought in by an INELIGIBLE argument -- a named function passed as a value,
; whose closure would need the caller to hold that atom's carrier. That second
; exclusion is what keeps §4.2's closure-capture shape rejected and is where a
; looser fix would double-count: `exterior` in
; `prototypes/capcheck/cases/bad_closure_capture.exsc` writes no `sicut` at
; all, so nothing here applies to it; a caller that DOES write `sicut f` and
; then passes some OTHER function still has to declare that function's row.
; `tests/unit/chk_row_sicut_forward.asm` pins all of it, both directions.
;
; `__chk_row_sicutx(wk, F)` -> rax = the atoms the `sicut` items of declared
; function `F` denote: for each ordinal `k` in its declared row, the atoms of
; the row `__chk_row_tyrow` gives parameter `k`'s type. 0 when `F` declares no
; ordinal, or has no `fn` type recorded (a hand-built tree).
proc __chk_row_sicutx, chkw_wk, chkw_sxf
	uses	rbx, r12, r13, r14
	locals
		slot chkw_sxo, dq
		slot chkw_sxm, dq
		slot chkw_sxa, dq
		slot chkw_sxn, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	qword [chkw_sxm], 0
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, [chkw_sxf]
	call	__chk_row_g8
	mov	[chkw_sxo], rax
	test	rax, rax
	jz	.done
	mov	rdi, r14
	mov	rsi, [chkw_sxf]
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	test	esi, esi
	jz	.done
	mov	rax, [r14 + Ast.types.len]
	cmp	rsi, rax
	ja	.done
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_FN
	jne	.done
	mov	ecx, [rax + AstType.a]
	mov	[chkw_sxa], rcx			; the parameter types' offset
	mov	ecx, [rax + AstType.width]
	mov	[chkw_sxn], rcx			; how many there are
	xor	r12, r12
  .k:
	cmp	r12, [chkw_sxn]
	jae	.done
	cmp	r12, 64
	jae	.done
	mov	rax, [chkw_sxo]
	bt	rax, r12
	jnc	.knext
	mov	rdi, r14
	mov	rsi, [chkw_sxa]
	add	rsi, r12
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_row_tyrow
	test	rax, rax
	jz	.knext
	mov	rdi, r14
	mov	rsi, rax
	call	chk_row_atoms
	or	[chkw_sxm], rax
  .knext:
	inc	r12
	jmp	.k
  .done:
	mov	rax, [chkw_sxm]
	return
endp

; `__chk_row_eligible(wk, F, argn)` -> eax = 1 if the atoms argument node
; `argn` substitutes at a call inside `F` may be covered by `F`'s own `sicut`
; items (the header above: a directly named `sicut` parameter of `F`, or a
; value of `structura` type).
proc __chk_row_eligible, chkw_wk, chkw_elf, chkw_eln
	uses	rbx, r12, r13, r14
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	rdi, r14
	mov	rsi, [chkw_eln]
	call	ast_node_at
	mov	r12, rax
	mov	esi, [r12 + AstNode.ty]
	test	esi, esi
	jz	.path
	mov	rax, [r14 + Ast.types.len]
	cmp	rsi, rax
	ja	.path
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_STRUCT
	je	.yes
  .path:
	movzx	ecx, word [r12 + AstNode.kind]
	cmp	ecx, AST_PATH
	jne	.no
	mov	r13d, [r12 + AstNode.d]
	test	r13, r13
	jz	.no
	bt	r13, 31
	jc	.no				; a prelude row, never a parameter
	mov	rax, [r14 + Ast.decls.len]
	cmp	r13, rax
	ja	.no
	mov	rdi, r14
	mov	rsi, r13
	call	ast_decl_at
	cmp	byte [rax + AstDecl.kind], AST_D_PARAM
	jne	.no
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, [chkw_elf]
	jne	.no
	; its position among `F`'s parameters: the parameters of one function
	; are its PARAM declarations in declaration order, which is the order
	; the `Sig` lists them and the order an ordinal counts
	xor	r12, r12			; the index
	mov	rbx, [chkw_elf]
	inc	rbx
  .scan:
	cmp	rbx, r13
	jae	.found
	mov	rdi, r14
	mov	rsi, rbx
	call	ast_decl_at
	cmp	byte [rax + AstDecl.kind], AST_D_PARAM
	jne	.snext
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, [chkw_elf]
	jne	.snext
	inc	r12
  .snext:
	inc	rbx
	jmp	.scan
  .found:
	cmp	r12, 64
	jae	.no
	mov	rbx, [chkw_wk]
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, [chkw_elf]
	call	__chk_row_g8
	bt	rax, r12
	jnc	.no
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; `__chk_row_sicutcov(wk, ui, F)` -> rax = the atoms of use `ui`'s
; contribution that declared function `F`'s own `sicut` items cover: atoms
; substituted at an eligible argument position, that `F`'s `sicut` items
; denote, that the callee does not itself declare, and that no ineligible
; argument also brought in. 0 for a use that is not a call.
proc __chk_row_sicutcov, chkw_wk, chkw_cvu, chkw_cvf
	uses	rbx, r12, r13, r14
	locals
		slot chkw_cvx, dq	; F's sicut expansion
		slot chkw_cva, dq	; the callee's declared atoms
		slot chkw_cvo, dq	; the callee's ordinals
		slot chkw_cvb, dq	; argument list offset
		slot chkw_cvn, dq	; argument count
		slot chkw_cve, dq	; eligible substituted atoms
		slot chkw_cvi, dq	; ineligible substituted atoms
		slot chkw_cvg, dq	; the argument node
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	qword [chkw_cve], 0
	mov	qword [chkw_cvi], 0
	mov	rdi, rbx
	mov	rsi, [chkw_cvf]
	call	__chk_row_sicutx
	mov	[chkw_cvx], rax
	test	rax, rax
	jz	.none
	lea	rdi, [rbx + ChkRowWork.wuse]
	mov	rsi, [chkw_cvu]
	call	vec_get
	cmp	dword [rax + ChkRowUse.ukind], CHK_ROW_U_CALL
	jne	.none
	mov	esi, [rax + ChkRowUse.target]
	mov	rdi, r14
	call	ast_node_at
	mov	r12d, [rax + AstNode.a]		; the callee expression
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_cvb], rcx
	mov	ecx, [rax + AstNode.c]
	mov	[chkw_cvn], rcx
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_callee
	mov	[chkw_cva], rax
	mov	[chkw_cvo], rdx
	; the CALLEE itself may be one of `F`'s own `sicut` parameters -- a
	; call through it (`f(x)` in `applica`'s body). Its row is its type's,
	; and that authority travels inside the value (checker.md 2.8), so it
	; is coverable rather than a carrier `F` must hold.
	mov	rdi, rbx
	mov	rsi, [chkw_cvf]
	mov	rdx, r12
	call	__chk_row_eligible
	test	eax, eax
	jz	.args_start
	mov	rax, [chkw_cva]
	or	[chkw_cve], rax
	mov	qword [chkw_cva], 0		; nothing of it is a carrier
  .args_start:
	xor	r12, r12
  .arg:
	cmp	r12, [chkw_cvn]
	jae	.args_done
	cmp	r12, 64
	jae	.args_done
	mov	rax, [chkw_cvo]
	bt	rax, r12
	jnc	.anext
	mov	rdi, r14
	mov	rsi, [chkw_cvb]
	add	rsi, r12
	call	ast_extra_at
	mov	[chkw_cvg], rax
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_row_argrow		; the same row the contribution
						; substituted (`__chk_row_contrib`)
	test	rax, rax
	jz	.anext
	mov	rdi, r14
	mov	rsi, rax
	call	chk_row_atoms
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, [chkw_cvf]
	mov	rdx, [chkw_cvg]
	call	__chk_row_eligible
	test	eax, eax
	jz	.inel
	or	[chkw_cve], r13
	jmp	.anext
  .inel:
	or	[chkw_cvi], r13
  .anext:
	inc	r12
	jmp	.arg
  .args_done:
	mov	rax, [chkw_cve]
	and	rax, [chkw_cvx]
	mov	rcx, [chkw_cva]
	not	rcx
	and	rax, rcx
	mov	rcx, [chkw_cvi]
	not	rcx
	and	rax, rcx
	return
  .none:
	xor	eax, eax
	return
endp

; ---- EXS-E0421, and EXS-E0423 ----------------------------------------------
; "A draw with no provider in a declared function", spec §4.1-§4.2, AFTER the
; fixpoint (checker.md section 2.3) -- before it, a callee's inferred row is
; still incomplete and the diagnostic would depend on visiting order, which
; is exactly what the fixpoint exists to prevent. The span is the DRAWING
; node, so `applica(v, nocens)` is reported at the call, not at `nocens`.
;
; AN ORDINAL THAT SURVIVED SUBSTITUTION IS `EXS-E0423`, NOT `E0421`. This is a
; reversal, and the reason it was wrong before is that the two codes mean
; different things in spec §13: `E0421` is "undeclared capability (atom or
; row)" and `E0423` is "capability row item malformed". checker.md section
; 2.4's class L lists BOTH "`sicut` on a parameter whose type has no row" AND
; "a substituted row still carrying an ordinal" -- so the leftover ordinal is
; class L by name, and `intern.inc`'s `chk_row_subst` header, which always said
; the caller raises `E0423` for it, was the half of the tree that was right.
;
; §4.2 as amended is what makes the distinction real rather than pedantic.
; Before it, the common case of a leftover ordinal was `poscit sicut s` with
; `s` a capability-bearing `structura` -- a clause that meant something the
; checker could not compute, so folding it into "undeclared capability" was at
; least reporting a real loss of authority. Now that case SUBSTITUTES (§4.2's
; table, `__chk_row_tyrow`), and what is left over is only: an ordinal with no
; argument at that position (an arity error, class D, already reported), an
; argument on which pass 2 recorded no type at all, or an argument whose own
; row still names one of ITS parameters. None of the three is a capability the
; caller failed to declare; all three are a row item that cannot be resolved.
; `E0421`'s meaning would have to stretch to cover them, and §14 entry 10 --
; the laundering case, which is an ATOM after substitution -- is untouched
; either way.
;
; The two are raised INDEPENDENTLY: a use can leak an atom and an ordinal at
; once, and suppressing one behind the other would hide a finding to keep a
; count down. The span of both is the drawing node; checker.md section 2.4's
; span table has a row for `E0421` and none for `E0423`, and class L would
; rather point at the ARGUMENT -- derivable here for the `k < n` case only.
; `[OPEN]`, and recorded rather than guessed at.
proc __chk_row_e0421, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_ea, dq
		slot chkw_eo, dq
		slot chkw_nd, dq
	endl
	mov	rbx, [chkw_wk]
	xor	r12, r12
  .use:
	lea	rax, [rbx + ChkRowWork.wuse]
	mov	rax, [rax + Vec.len]
	cmp	r12, rax
	jge	.done
	lea	rdi, [rbx + ChkRowWork.wuse]
	mov	rsi, r12
	call	vec_get
	mov	ecx, [rax + ChkRowUse.node]
	mov	[chkw_nd], rcx
	mov	esi, [rax + ChkRowUse.fnode]
	mov	rdi, rbx
	call	__chk_row_fdecl
	mov	r13, rax
	test	r13, r13
	jz	.next
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdcl
	mov	rsi, r13
	call	__chk_row_g1
	test	rax, rax
	jz	.next				; inferred: it absorbed the draw

	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_contrib
	mov	[chkw_ea], rax
	mov	[chkw_eo], rdx
	mov	rdi, rbx
	add	rdi, ChkRowWork.weff
	mov	rsi, [chkw_nd]
	call	__chk_row_g4
	not	rax
	and	[chkw_ea], rax			; ... nor a provider IN SCOPE at the
						; drawing node (`weff`: a `sub` does not
						; cover a draw in its own RHS -- D2)
	mov	rdi, rbx
	add	rdi, ChkRowWork.wrat
	mov	rsi, r13
	call	__chk_row_g4
	not	rax
	and	[chkw_ea], rax			; ... nor is a declared one
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_row_sicutcov
	not	rax
	and	[chkw_ea], rax			; ... nor one the caller's own
						; `sicut` items denote, forwarded
						; (__chk_row_sicutcov's header)
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, r13
	call	__chk_row_g8
	not	rax
	and	[chkw_eo], rax
	cmp	qword [chkw_ea], 0
	je	.ords
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 421
	mov	rcx, [chkw_nd]
	call	__chk_row_at
  .ords:
	cmp	qword [chkw_eo], 0
	je	.next
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 423
	mov	rcx, [chkw_nd]
	call	__chk_row_at
  .next:
	inc	r12
	jmp	.use
  .done:
	return
endp

; ---- D1: the final row goes into the type, by RE-INTERNING -----------------
; checker.md section 2.5: `Decl.ty` on a function is "an `fn` type whose `b`
; is the FINAL row -- declared or inferred; 'the row is in the type' is
; literally where the lowering reads carriers". Writing `b` in place would
; corrupt `Ast.typemap` (this file's header, D1), so a fresh type is interned
; and the declaration and its node are repointed at it.
proc __chk_row_commit, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_t0, 16
		slot chkw_rw, dq
		slot chkw_nn2, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	mov	rdi, rcx
	call	__chk_row_isfn
	test	rax, rax
	jz	.next

	mov	rdi, rbx
	add	rdi, ChkRowWork.wdcl
	mov	rsi, r12
	call	__chk_row_g1
	test	rax, rax
	jnz	.declared
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdra
	mov	rsi, r12
	call	__chk_row_g4
	mov	r13, rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wdro
	mov	rsi, r12
	call	__chk_row_g8
	jmp	.have
  .declared:
	mov	rdi, rbx
	add	rdi, ChkRowWork.wrat
	mov	rsi, r12
	call	__chk_row_g4
	mov	r13, rax
	mov	rdi, rbx
	add	rdi, ChkRowWork.wror
	mov	rsi, r12
	call	__chk_row_g8
  .have:
	mov	rdi, r14
	mov	rsi, r13
	mov	rdx, rax
	call	chk_row_of_masks
	mov	[chkw_rw], rax

	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	mov	[chkw_nn2], rsi
	test	rsi, rsi
	jz	.next				; the types pass has not run
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_FN
	jne	.next
	mov	ecx, [rax + AstType.b]
	cmp	rcx, [chkw_rw]
	je	.next				; already the final row
	mov	rcx, [rax]			; COPY the record: interning
	mov	[chkw_t0], rcx			; pushes, and a push may move
	mov	rcx, [rax + 8]			; the block this points into
	mov	[chkw_t0 + 8], rcx
	mov	rcx, [chkw_rw]
	mov	[chkw_t0 + AstType.b], ecx
	mov	rdi, r14
	lea	rsi, [chkw_t0]
	call	ast_type_intern
	mov	[chkw_nn2], rax
	mov	rdi, r14
	mov	rsi, r12
	mov	rdx, rax
	call	ast_decl_ty
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	mov	esi, [rax + AstDecl.node]
	test	rsi, rsi
	jz	.next
	mov	rdi, r14
	mov	rdx, [chkw_nn2]
	call	ast_node_ty
  .next:
	inc	r12
	jmp	.decl
  .done:
	return
endp

; ---- spec §4.4: the ceiling ------------------------------------------------
; rax = the union of interface `chkw_if`'s members' DECLARED rows, as an atom
; mask. "A trait's declared rows are a ceiling on every implementation of it."
; Read off the `Sig` nodes, not off `Decl.ty`, so this works before the types
; pass exists.
proc __chk_row_ceil, chkw_wk, chkw_if
	uses	rbx, r12, r13, r14
	locals
		slot chkw_cm, dq
		slot chkw_ci, dq
		slot chkw_cn, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	qword [chkw_cm], 0
	mov	rsi, [chkw_if]
	test	rsi, rsi
	jz	.done
	mov	rdi, r14
	call	ast_decl_at
	mov	esi, [rax + AstDecl.node]
	test	rsi, rsi
	jz	.done
	mov	rdi, r14
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_IFACE
	jne	.done
	mov	ecx, [rax + AstNode.a]
	mov	[chkw_ci], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_cn], rcx
  .member:
	cmp	qword [chkw_cn], 0
	jle	.done
	mov	rdi, r14
	mov	rsi, [chkw_ci]
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_row_fnrow
	or	[chkw_cm], rax
	inc	qword [chkw_ci]
	dec	qword [chkw_cn]
	jmp	.member
  .done:
	mov	rax, [chkw_cm]
	return
endp

; rax = the atom mask of the row WRITTEN on `Fn` node `chkw_f2`'s signature.
; 0 both for "no `poscit`" and for "`poscit {}`", which is the same thing
; under spec §4.1 rule 6.
proc __chk_row_fnrow, chkw_wk, chkw_f2
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkw_wk]
	mov	r12, [rbx + ChkRowWork.wtree]
	mov	rdi, r12
	mov	rsi, [chkw_f2]
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_FN
	jne	.none
	mov	esi, [rax + AstNode.a]		; the `Sig`
	test	rsi, rsi
	jz	.none
	mov	rdi, r12
	call	ast_node_at
	mov	esi, [rax + AstNode.d]		; the `Row`, or 0
	mov	rdi, r12
	call	chk_row_of_node
	mov	rdi, r12
	mov	rsi, rax
	call	chk_row_atoms
	return
  .none:
	xor	eax, eax
	return
endp

; rax = an implementation's MARK: its head row union the capability-bearing
; atoms of its target type (checker.md section 2.3, "mark = head row ∪ the
; capability-bearing atoms of the target type").
proc __chk_row_implmark, chkw_wk, chkw_im
	uses	rbx, r12, r13
	locals
		slot chkw_mk, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r12, [rbx + ChkRowWork.wtree]
	mov	rdi, r12
	mov	rsi, [chkw_im]
	call	ast_node_at
	mov	esi, [rax + AstNode.a]		; the `ImplHead`
	test	rsi, rsi
	jz	.none
	mov	rdi, r12
	call	ast_node_at
	mov	r13, rax
	mov	esi, [r13 + AstNode.c]		; the head's `Row`, or 0
	mov	ecx, [r13 + AstNode.b]		; the target type node
	mov	[chkw_mk], rcx
	mov	rdi, r12
	call	chk_row_of_node
	mov	rdi, r12
	mov	rsi, rax
	call	chk_row_atoms
	mov	r13, rax
	mov	rsi, [chkw_mk]
	test	rsi, rsi
	jz	.have
	mov	rdi, r12
	call	ast_node_at
	mov	esi, [rax + AstNode.ty]
	mov	rdi, rbx
	xor	rdx, rdx
	call	__chk_row_tyatoms
	or	r13, rax
  .have:
	mov	rax, r13
	return
  .none:
	xor	eax, eax
	return
endp

; rax = the `Impl` NODE implementing interface `chkw_i2` for type id
; `chkw_t3`, or 0. A linear scan of `Ast.decls` in declaration order -- pass
; 2's impl map (checker.md section 2.7) is the types agent's and does not
; exist; the scan gives the same answer, in the same order, more slowly.
proc __chk_row_findimpl, chkw_wk, chkw_i2, chkw_t3
	uses	rbx, r12, r13, r14
	locals
		slot chkw_tn, dq
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .decl:
	mov	rdi, r14
	call	ast_decl_count
	cmp	r12, rax
	jg	.none
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_IMPL
	jne	.next
	mov	esi, [rax + AstDecl.node]
	test	rsi, rsi
	jz	.next
	mov	r13, rsi
	mov	rdi, r14
	call	ast_node_at
	mov	esi, [rax + AstNode.a]
	test	rsi, rsi
	jz	.next
	mov	rdi, r14
	call	ast_node_at			; the `ImplHead`
	mov	ecx, [rax + AstNode.b]		; the target type node
	mov	[chkw_tn], rcx			; a local, not a push: an odd
						; push before a call breaks
						; SysV's 16-byte alignment
	mov	esi, [rax + AstNode.a]		; the interface `Path`
	mov	rdi, r14
	call	ast_node_at
	mov	eax, [rax + AstNode.d]
	mov	rdx, [chkw_i2]
	cmp	rax, rdx
	jne	.next
	cmp	qword [chkw_tn], 0
	je	.next
	mov	rdi, r14
	mov	rsi, [chkw_tn]
	call	ast_node_at
	mov	eax, [rax + AstNode.ty]
	mov	rdx, [chkw_t3]
	cmp	rax, rdx
	jne	.next
	mov	rax, r13
	return
  .next:
	inc	r12
	jmp	.decl
  .none:
	xor	eax, eax
	return
endp

; rax = the atom mask of the row declared by interface `chkw_mif`'s member
; whose name is `chkw_mnm`; rdx = 1 if such a member was found, else 0 with
; rax = 0. checker.md section 2.3's per-member ceiling is "a member-level
; `poscit` ⊆ THE TRAIT MEMBER'S" -- a lookup by name in the interface's member
; range (section 2.7, `a method call on a: T` row), NOT the union of every
; member's row. Using the union (`__chk_row_ceil`) for the per-member check
; let one member's declared atom cover a *different* member's impl draw, which
; re-opened §4.4's generic-laundering hole for any trait with more than one
; member (a `<T: Trait>` call attributes only the trait member's own row, so an
; impl member exceeding ITS trait member launders the surplus undeclared).
proc __chk_row_memrow, chkw_wk, chkw_mif, chkw_mnm
	uses	rbx, r12, r13, r14
	locals
		slot chkw_mmi, dq	; member list offset
		slot chkw_mmc, dq	; member count
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	rsi, [chkw_mif]
	test	rsi, rsi
	jz	.none
	mov	rdi, r14
	call	ast_decl_at
	mov	esi, [rax + AstDecl.node]
	test	rsi, rsi
	jz	.none
	mov	rdi, r14
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_IFACE
	jne	.none
	mov	ecx, [rax + AstNode.a]		; the member list offset
	mov	[chkw_mmi], rcx
	mov	ecx, [rax + AstNode.b]		; how many
	mov	[chkw_mmc], rcx
  .loop:
	cmp	qword [chkw_mmc], 0
	jle	.none
	mov	rdi, r14
	mov	rsi, [chkw_mmi]
	call	ast_extra_at
	mov	r13, rax			; a trait member `Fn` node
	mov	rdi, r14
	mov	rsi, r13
	call	ast_node_at
	mov	ecx, [rax + AstNode.d]		; `Fn.d` -- the member's decl
	test	ecx, ecx
	jz	.lnext
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.name]
	cmp	ecx, [chkw_mnm]
	jne	.lnext
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_row_fnrow
	mov	rdx, 1
	return
  .lnext:
	inc	qword [chkw_mmi]
	dec	qword [chkw_mmc]
	jmp	.loop
  .none:
	xor	eax, eax
	xor	edx, edx
	return
endp

; ---- EXS-E0510 -------------------------------------------------------------
; Spec §4.4, all three sites checker.md section 2.3 names:
;
;   - at every `Impl`: mark ⊆ ceiling. This is the check §14 entry 24 needs
;     and the one spec §4.4 says was MISSING until `prototypes/gendict/`
;     measured it -- "an implementation reached solely through a generic
;     `<T: Trait>` was never checked against anything", because the rule was
;     stated only for `dyn` construction. Checking it at the declaration
;     closes the generic path and the `dyn`-laundering path at once.
;   - at every impl method that writes its own `poscit`: ⊆ the trait
;     member's.
;   - at `e sicut dyn I poscit {P}`: mark(the impl of `I` for `e`'s type)
;     ⊆ P; and, when `e`'s type is a generic parameter, ceiling(I) ⊆ P --
;     `bad_dyn_launder_via_generic.exsc`, rejected at the cast with no
;     instantiation needed.
proc __chk_row_e0510, chkw_wk
	uses	rbx, r12, r13, r14
	locals
		slot chkw_hd, dq
		slot chkw_id, dq
		slot chkw_bd, dq
		slot chkw_ml, dq
		slot chkw_mn, dq
		slot chkw_imr, dq	; the current impl member's written row
		slot chkw_mc2, dq	; the per-member ceiling for it
	endl
	mov	rbx, [chkw_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, 1
  .node:
	mov	rdi, r14
	call	ast_node_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r14
	mov	rsi, r12
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_IMPL
	je	.impl
	cmp	ecx, AST_CAST
	je	.cast
	jmp	.next

  ; ---------------- an implementation head ----------------
  .impl:
	mov	ecx, [rax + AstNode.a]
	mov	[chkw_hd], rcx			; the `ImplHead`
	mov	ecx, [rax + AstNode.b]
	mov	[chkw_ml], rcx			; the member list
	mov	ecx, [rax + AstNode.c]
	mov	[chkw_mn], rcx
	cmp	qword [chkw_hd], 0
	je	.next
	mov	rdi, r14
	mov	rsi, [chkw_hd]
	call	ast_node_at
	mov	esi, [rax + AstNode.a]		; the interface `Path`
	test	rsi, rsi
	jz	.next
	mov	rdi, r14
	call	ast_node_at
	mov	ecx, [rax + AstNode.d]
	mov	[chkw_id], rcx			; the interface's declaration
	test	rcx, rcx
	jz	.next
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_row_implmark
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, [chkw_id]
	call	__chk_row_ceil
	mov	[chkw_bd], rax
	not	rax
	and	rax, r13
	jz	.members
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 510
	mov	rcx, [chkw_hd]
	call	__chk_row_at

  .members:
	; each impl member's own written row against ITS trait member's -- the
	; corresponding member looked up BY NAME, not the union of every
	; member's row (checker.md 2.3; `__chk_row_memrow`'s header).
	cmp	qword [chkw_mn], 0
	jle	.next
	mov	rdi, r14
	mov	rsi, [chkw_ml]
	call	ast_extra_at
	mov	r13, rax			; the member `Fn` node
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_row_fnrow
	test	rax, rax
	jz	.member_next			; wrote none: nothing to check
	mov	[chkw_imr], rax
	; the per-member ceiling: the trait member of the same name. The impl
	; member's name is `Fn.d`'s `AstDecl.name`.
	mov	rdi, r14
	mov	rsi, r13
	call	ast_node_at
	mov	ecx, [rax + AstNode.d]
	test	ecx, ecx
	jz	.member_union			; no decl: fall back to the union
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.name]
	test	ecx, ecx
	jz	.member_union
	mov	rdi, rbx
	mov	rsi, [chkw_id]
	mov	rdx, rcx
	call	__chk_row_memrow
	test	rdx, rdx
	jz	.member_union			; the trait has no such member:
						; a separate error, so stay
						; conservative and use the union
	mov	[chkw_mc2], rax
	jmp	.member_test
  .member_union:
	mov	rax, [chkw_bd]
	mov	[chkw_mc2], rax
  .member_test:
	mov	rcx, [chkw_mc2]
	not	rcx
	mov	rax, [chkw_imr]
	and	rcx, rax
	jz	.member_next
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 510
	mov	rcx, r13
	call	__chk_row_at
  .member_next:
	inc	qword [chkw_ml]
	dec	qword [chkw_mn]
	jmp	.members

  ; ---------------- a `sicut dyn` cast ----------------
  .cast:
	mov	ecx, [rax + AstNode.b]		; the target TYPE node
	mov	[chkw_hd], rcx
	mov	ecx, [rax + AstNode.a]		; the expression
	mov	[chkw_ml], rcx
	test	rcx, rcx
	jz	.next
	cmp	qword [chkw_hd], 0
	je	.next
	mov	rdi, r14
	mov	rsi, [chkw_hd]
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_TYDYN
	jne	.next
	mov	esi, [rax + AstNode.b]		; the bound `Row`, or 0
	mov	ecx, [rax + AstNode.a]		; the interface `Path`
	mov	[chkw_id], rcx
	mov	rdi, r14
	call	chk_row_of_node
	mov	rdi, r14
	mov	rsi, rax
	call	chk_row_atoms
	mov	[chkw_bd], rax
	cmp	qword [chkw_id], 0
	je	.next
	mov	rdi, r14
	mov	rsi, [chkw_id]
	call	ast_node_at
	mov	ecx, [rax + AstNode.d]
	mov	[chkw_id], rcx
	test	rcx, rcx
	jz	.next

	mov	rdi, r14
	mov	rsi, [chkw_ml]
	call	ast_node_at
	mov	ecx, [rax + AstNode.ty]		; the expression's type
	mov	[chkw_ml], rcx
	test	rcx, rcx
	jz	.next				; the types pass has not run
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_PARAM
	je	.dyn_generic
	mov	rdi, rbx
	mov	rsi, [chkw_id]
	mov	rdx, [chkw_ml]
	call	__chk_row_findimpl
	test	rax, rax
	jz	.dyn_noimpl			; a CONCRETE source type that does
						; not implement the interface --
						; checker.md class N, `EXS-E0511`.
						; This was `jz .next` ("class N,
						; not ours"), but no other pass
						; raised it either, so `s sicut dyn
						; Foo` with no `interfacies Foo in S`
						; was accepted silently (it then
						; SIGILLed in the dyn lowering, which
						; is a separate [OPEN]). sig.inc's
						; E0511 fires only for a `dyn` over a
						; NON-interface; this is the sibling
						; case, a `dyn` over an interface the
						; source does not implement.
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_row_implmark
	jmp	.dyn_test
  .dyn_noimpl:
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 511
	mov	rcx, r12
	call	__chk_row_at
	jmp	.next
  .dyn_generic:
	; `e`'s type is a generic parameter bound to the interface: nothing is
	; instantiated, so the CEILING is what must fit inside the bound.
	mov	rdi, rbx
	mov	rsi, [chkw_id]
	call	__chk_row_ceil
  .dyn_test:
	mov	rcx, [chkw_bd]
	not	rcx
	and	rax, rcx
	jz	.next
	mov	rdi, rbx
	mov	rsi, CHK_P_ROWS
	mov	rdx, 510
	mov	rcx, r12
	call	__chk_row_at
  .next:
	inc	r12
	jmp	.node
  .done:
	return
endp

; ---- pass 3 ----------------------------------------------------------------
;     chk_rows(chk_c) -> rax = the number of diagnostics THIS pass buffered
;
; checker.md section 2.2's order, with the two fixpoints separated because
; they measure different things: capability-bearing is over STRUCT
; declarations and rows are over the use list, and neither reads the other's
; result. The scratch tables come from `ChkCtx.arena` and are abandoned when
; the caller resets it; nothing the tree points at is allocated here.
proc chk_rows, chkw_c2
	uses	rbx, r12, r13
	locals
	endl
	mov	r13, [chkw_c2]
	lea	rax, [r13 + ChkCtx.dbuf]
	mov	r12, [rax + Vec.len]		; the buffer's depth on entry

	mov	rdi, [r13 + ChkCtx.arena]
	mov	rsi, sizeof.ChkRowWork
	call	arena_alloc
	mov	rbx, rax
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, CHK_ROW_PTRBITS
	call	chk_row_work_init

	mov	rdi, rbx
	call	__chk_row_lomap
	mov	rdi, rbx
	call	__chk_row_encmap
	mov	rdi, rbx
	call	__chk_row_blkmap
	mov	rdi, rbx
	call	__chk_row_bear
	mov	rdi, rbx
	call	__chk_row_e0501
	mov	rdi, rbx
	call	__chk_row_seed
	mov	rdi, rbx
	call	__chk_row_prov
	mov	rdi, rbx
	call	__chk_row_eff
	mov	rdi, rbx
	call	__chk_row_seed_draws
	mov	rdi, rbx
	call	__chk_row_uses
	mov	rdi, rbx
	call	__chk_row_fix
	mov	rdi, rbx
	call	__chk_row_e0421
	mov	rdi, rbx
	call	__chk_row_e0510
	mov	rdi, rbx
	call	__chk_row_commit

	or	dword [r13 + ChkCtx.stages], CHK_S_ROWS
	lea	rax, [r13 + ChkCtx.dbuf]
	mov	rax, [rax + Vec.len]
	sub	rax, r12
	return
endp

