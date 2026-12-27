; compiler/x86_64/checker/rows/layout.inc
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
; PASS 4 -- LAYOUT. `docs/design/checker.md` section 2.2's fourth deliverable:
; `Ast.layout`, indexed by declaration id (typed-ast.md section 2.8), and the
; two `@transitus` diagnostics.
;
; FIELDS ARE PACKED, ALIGNMENT 1, ALWAYS. Spec §5.2, as amended in 4edb704:
; *"offset = sum of the preceding widths"*. That amendment settled a real
; contradiction rather than picking a convention -- checker.md finding 13
; showed §5.2's two examples could not both be right, because `DeModFrame`'s
; `cursus: u16:maior` sits at byte 15 directly after a `u24` at byte 12 and
; that reading is certified against 246 vectors, while `Capitulum`'s `reserva`
; comment implied natural alignment and is certified against nothing. So
; `EXS-E0322` fires on the BIT-WIDTH rules 2 and 4 and on nothing else: under
; packing there is no gap between whole-byte fields to call implicit padding.
;
; The same packing is applied to NON-`@transitus` structs, and that is a
; reading, not a quotation: §5.2's sentence says "always" but sits in a
; section about wire types, and §8.6 gives no other layout rule anywhere. The
; alternative -- natural alignment in process, packing on the wire -- would be
; a second rule with no spec text behind it and a second set of offsets for
; the lowering to get wrong. Recorded so that the owner can overrule it with
; one sentence rather than by reading this file.
;
; ON REAL SOURCE: `tests/unit/chk_row_layout_src.asm` runs every field kind
; this file can be handed, in and out of `@transitus`, through the whole
; front end, and reads the layout back. It exists because the fixtures that
; build `Decl.ty` by hand (`chk_row_layout.asm`, `chk_row_layout_kind.asm`,
; which lay out the two structs §5.2 itself uses -- `Capitulum` and
; `DeModFrame` -- and each field kind once) never saw the type pass 2
; actually builds for `Scriptor`, and `structura T { x: Scriptor }` trapped
; here (`.prestruc`, below).
;
; Spec: docs/spec/exsecutor-spec-v0.4.md §5.2 (byte order, `@transitus`, the
; four bit-width rules), §5.5 (placement), §9.5 (`--hospes` fixes `mensura`).
; -----------------------------------------------------------------------------

include 'compute.inc'

; ---- the width of a type, in BITS ------------------------------------------
; rax = width in bits, rdx = the type's `AST_ORD_*` byte order.
;
; `mensura` and every pointer take the TARGET's pointer width, which is
; `chk_row_work_init`'s `chkw_pb` -- spec §9.5 fixes `--hospes` first,
; precisely so that "`mensura` is concrete" (typed-ast.md section 2.8) is a
; statement about a compilation and never about the build machine.
;
; A kind with no fixed width -- `textus` `octeti` `scalares` `grapha`
; `eventus` `iface` `dyn` `fn` `param` `brand` `red` -- answers width 0 (and
; its real byte order, for the check below) and is `[UNIMPLEMENTED]`: spec
; §5.1 gives the four text types no representation, §6.5 leaves refcount
; representation to §6, and a NON-`@transitus` struct that contains one
; therefore gets a layout that is wrong rather than absent. In a
; `@transitus` type it is rejected outright -- spec §5.2, "The one aggregate
; cast": "every field of a `@transitus` type is an unsigned integer...
; nothing else" -- so `__chk_lay_struct` below never lets a width-0 field's
; wrong offset become observable: unannotated, it is `EXS-E0321` ("an
; unannotated non-integer field is `:nativus`... already `EXS-E0321`");
; explicitly ordered, `EXS-E0309` ("an annotation not applicable to the
; type"). A width-0 field used to be silently treated as an admitted
; sub-8-bit integer (rule 3's exemption applied to width <= 8 without
; excluding width == 0) and passed unrejected; that was the bug, not the
; rule -- this file's `EXS-E0322` and `EXS-E0321` fixture predates the fix
; and only ever exercised whole-byte-or-wider `uN` fields. The first fix
; excluded width 0 only, which still admitted a NON-integer of width 1-8
; (`acies<u8, 1>`, a nested one-`u8` struct); the exemption is now decided
; by KIND, `AST_TY_INT` alone.
;
; `Scriptor` is the one struct with no `AstDecl`, and it is SIZED, not
; width 0: `.prestruc` below.
;
; A SUM TYPE (`AST_TY_SUM`, docs/design/sum-types.md D6) is sized too: its
; `typus` declaration is laid out on demand by `__chk_lay_sum`, below, and
; `.sum` reads the size back exactly as `.struc` does. `eventus` IS that
; document's prelude `typus` now (D5, compiler/x86_64/prelude/eventus.inc), so
; its instances are sums sized here; the builtin `AST_TY_EVENTUS` kind below
; is unreachable from source -- a declaration is found before the primitive
; table -- and keeps its width 0 only for a hand-built tree.
proc __chk_lay_ty, chkl_wk, chkl_ty, chkl_dp
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkl_wk]
	mov	r13, [rbx + ChkRowWork.wtree]
	mov	r12, [chkl_ty]
	test	r12, r12
	jz	.none
	mov	rax, [chkl_dp]
	mov	rcx, CHK_ROW_DEPTH_MAX
	rassert	rax le rcx
	mov	rax, [r13 + Ast.types.len]
	rassert	r12 le rax
	mov	rdi, r13
	mov	rsi, r12
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_INT
	je	.plain
	cmp	ecx, AST_TY_FLOAT
	je	.plain
	cmp	ecx, AST_TY_MENSURA
	je	.word
	cmp	ecx, AST_TY_PTR
	je	.word
	cmp	ecx, AST_TY_REF
	je	.word
	cmp	ecx, AST_TY_REFC
	je	.word
	cmp	ecx, AST_TY_BORROW
	je	.word
	cmp	ecx, AST_TY_STRUCT
	je	.struc
	cmp	ecx, AST_TY_ACIES
	je	.acies
	cmp	ecx, AST_TY_SUM
	je	.sum
	; a kind `__chk_lay_ty` cannot size -- `textus` `octeti` `scalares`
	; `grapha` `eventus` `iface` `dyn` `fn` `param` `brand` `red`, and
	; anything else outside this switch -- has no fixed WIDTH, but its
	; declared byte ORDER is real: the `@transitus` field check below
	; (`__chk_lay_struct`) must be able to tell `t: textus` (order
	; `:nativus` by default, `EXS-E0321`) from `t: textus:maior` (order
	; explicit, `EXS-E0309` -- an annotation not applicable to a
	; non-integer type) apart, and could not while this path discarded
	; the order along with the width.
	movzx	edx, byte [rax + AstType.order]
	xor	eax, eax
	return
  .none:
	xor	eax, eax
	xor	edx, edx
	return
  .plain:
	movzx	edx, byte [rax + AstType.order]
	mov	eax, [rax + AstType.width]
	return
  .word:
	movzx	edx, byte [rax + AstType.order]
	mov	eax, [rbx + ChkRowWork.wptr]
	return
  .struc:
	mov	r12d, [rax + AstType.a]		; the struct's DECLARATION -- or,
						; bit 31 set, a PRELUDE reference
	bt	r12, 31
	jc	.prestruc
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_struct
	; A struct still marked IN PROGRESS here is one that reached itself
	; -- an infinite type, the types pass's diagnostic. Its entry is not
	; written yet, so it is answered as width 0 EXPLICITLY rather than
	; read: reading it gave 0 on the compiler's single run of this pass
	; and the previous run's size on any second run over the same tree,
	; which is what a fixture does (`tests/unit/chk_row_layout_sum.asm`,
	; check 8, found it on the sum arm below; the struct arm had the same
	; latent read).
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	call	__chk_row_g1
	cmp	rax, 2
	jne	.cycle
	mov	rdi, r13
	mov	rsi, r12
	call	ast_layout_at
	mov	eax, [rax + AstLayout.off]	; a struct's SIZE, in bytes
	shl	rax, 3
	xor	edx, edx
	return
  .cycle:
	xor	eax, eax
	xor	edx, edx
	return
  .prestruc:
	; A PRELUDE STRUCT -- `Scriptor`, `Lector`, or ADR 0017's `Directorium`,
	; `Lectorium`, `Scriptorium`. None has an `AstDecl`
	; (checker/types/prim.inc's `chk_ty_prelude_type` interns it as an
	; `AST_TY_STRUCT` whose `a` is `CHK_TY_PRELUDE or k`), so the `.struc`
	; arm above cannot lay it out: it used to hand the TAGGED value to
	; `__chk_lay_struct` as a declaration id, and `__chk_row_g1`'s bounds
	; `rassert` trapped on `0x80000001` -- `exsc aedifica` on
	; `structura T { x: Scriptor }`, with or without `@transitus`, died
	; with SIGILL. Its size is `prelude/interface.inc`'s, the same constant
	; `lower/ty.inc`'s `.prestruct` reads for a `slot` and the prelude blob
	; is assembled from, so the layout and the lowering cannot disagree.
	; Order `:nativus`, as for every struct: a struct cannot carry one.
	; One arm per prelude STRUCT row, keyed by the row index rather than by
	; the one row that used to exist: `Lector` (`prelude/interface.inc` row
	; 8) is the second, and a struct holding one lays out exactly as a
	; struct holding a `Scriptor` does. A row that is not a struct is a
	; checker bug, not a program error -- `chk_ty_prelude_type` interns only
	; those two as `AST_TY_STRUCT` -- so it keeps the `rassert`
	; (asm-conventions.md 1.3's channel for a violated internal contract).
	; The sizes are `interface.inc`'s, the same constants `lower/ty.inc`'s
	; `.prestruct` reads for a `slot` and the blob is assembled from, so
	; layout and lowering cannot disagree.
	and	r12d, CHK_TY_PRE_MASK
	cmp	r12d, CHK_TY_PRE_LECTOR
	je	.prelector
	cmp	r12d, CHK_TY_PRE_DIRECTORIUM
	je	.predir
	cmp	r12d, CHK_TY_PRE_LECTORIUM
	je	.prelectorium
	cmp	r12d, CHK_TY_PRE_SCRIPTORIUM
	je	.prescriptorium
	cmp	r12d, CHK_TY_PRE_HOROLOGIUM
	je	.prehorologium
	cmp	r12d, CHK_TY_PRE_HOROLOGIUM_MURALE
	je	.prehorologium_murale
	cmp	r12d, CHK_TY_PRE_AUSCULTATOR
	je	.prerete
	cmp	r12d, CHK_TY_PRE_CONNEXIO
	je	.prerete
	cmp	r12d, CHK_TY_PRE_DATAGRAMMA
	je	.prerete
	cmp	r12d, CHK_TY_PRE_OPERARIUS
	je	.prefilum
	cmp	r12d, CHK_TY_PRE_ATOMICUS
	je	.prefilum
	cmp	r12d, CHK_TY_PRE_CLAUSTRUM
	je	.prefilum
	cmp	r12d, CHK_TY_PRE_SIGNUM
	je	.prefilum
	cmp	r12d, CHK_TY_PRE_REACTOR
	je	.prefilum
	rassert	r12 eq CHK_TY_PRE_SCRIPTOR
	mov	eax, EXS_IFACE_SCRIPTOR_SIZE * 8
	xor	edx, edx
	return
  .prelector:
	mov	eax, EXS_IFACE_LECTOR_SIZE * 8
	xor	edx, edx
	return
  ; ADR 0017's three, the same record: an `eventus<Directorium, erratum>`
  ; lays its payload out through here (`__chk_lay_suminst` substitutes `T`)
  .predir:
	mov	eax, EXS_IFACE_DIRECTORIUM_SIZE * 8
	xor	edx, edx
	return
  .prelectorium:
	mov	eax, EXS_IFACE_LECTORIUM_SIZE * 8
	xor	edx, edx
	return
  .prescriptorium:
	mov	eax, EXS_IFACE_SCRIPTORIUM_SIZE * 8
	xor	edx, edx
	return
  .prehorologium:
	mov	eax, EXS_IFACE_HOROLOGIUM_SIZE * 8
	xor	edx, edx
	return
  .prehorologium_murale:
	mov	eax, EXS_IFACE_HOROLOGIUM_MURALE_SIZE * 8
	xor	edx, edx
	return
  .prerete:
	mov	eax, EXS_IFACE_AUSCULTATOR_SIZE * 8
	xor	edx, edx
	return
  .prefilum:
	mov	eax, EXS_IFACE_FILUM_HANDLE_SIZE * 8
	xor	edx, edx
	return
  .acies:
	mov	r12d, [rax + AstType.width]	; the LANE COUNT (spec §5.4)
	mov	esi, [rax + AstType.a]
	mov	rdi, rbx
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_ty
	imul	rax, r12
	return
  .sum:
	; a sum's size is its `typus` declaration's entry, written by
	; `__chk_lay_sum` (sum-types.md D6) -- pulled forward here exactly as a
	; struct named before its declaration is, and laid out once. An
	; INSTANCE of a generic sum (`b` != 0, `eventus<mensura, erratum>`) has
	; no declaration of its own to hold a size: its payloads are the
	; declaration's with the arguments substituted, so it is sized here,
	; on demand, by `__chk_lay_suminst`.
	mov	ecx, [rax + AstType.b]
	test	ecx, ecx
	jz	.sum_decl
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_suminst
	xor	edx, edx
	return
  .sum_decl:
	mov	r12d, [rax + AstType.a]		; the `typus` DECLARATION
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_sum
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	call	__chk_row_g1
	cmp	rax, 2
	jne	.cycle				; reached itself: width 0, as
						; `.struc` says
	mov	rdi, r13
	mov	rsi, r12
	call	ast_layout_at
	mov	eax, [rax + AstLayout.off]	; the sum's SIZE, in bytes
	shl	rax, 3
	xor	edx, edx
	return
endp

; ---- is this field list parser debris? --------------------------------------
;     __chk_lay_debris(wk, extra index of the first `Field`, field count)
;         -> rax = 1 if any field's TYPE cannot have come from admissible
;                    source, so nothing this pass would say about the struct
;                    is a statement about the program
;
; WHAT IT LOOKS FOR, AND WHY NOT AN `Error` NODE. checker.md hazard H3 reads
; "the walk gives an `Error` node type id 1 and says nothing; a pass that
; diagnoses it duplicates the parser," and the obvious fix for §14 entry 22
; was to test for that type id. MEASURED, AND IT IS NOT WHAT `u4:maior`
; PRODUCES. `cst/parse.inc`'s `.order` arm raises `EXS-E0201` and then keeps
; the suffix in the tree on purpose -- "the token is still put in the tree --
; losing it would cost the round trip, and the diagnostic is the deliverable,
; not the shape" is that file's rule for the whole bit-width family -- so
; there is no `CST_ERROR`, no `AST_ERROR` and no type id 1 anywhere in entry
; 22's tree. `build/exsc ... --emitte ast` on it prints a fully formed
; `t 15 int 0 1 0 4 0 0`: an `AST_TY_INT` of width 4 carrying
; `AST_ORD_MAIOR`. That shape is the detection, because spec §5.2 rule 3 says
; byte order "is not part of the grammar at or below" eight bits -- a
; sub-byte integer with an explicit order cannot be written, so a field
; carrying one came from recovery and its declared width is not the
; programmer's. The test is width < 8 exactly, not <= 8, because that is the
; condition `__cst_core_type` raises `EXS-E0201` on (`cmp r13d, 8 / jae`), and
; a detection wider than the parser's diagnostic would silence a struct the
; parser said nothing about. (`u8:maior` is `[OPEN]` on both sides: §5.2 rule
; 3's "at or below" covers it and the parser admits it. Reported, not widened
; here -- cst/ is not this agent's tree.)
;
; AND NOTHING ELSE -- IN PARTICULAR NOT "THE FIELD'S TYPE IS THE ERROR TYPE".
; That was the first version of this routine and `tests/unit/
; chk_row_layout_src.asm`'s case c22 refuted it: `@transitus structura T<X> {
; x: X }` asserts `{EXS-E0301, EXS-E0321}`, both of them, deliberately -- a
; field whose TYPE NAME does not resolve is still a field this pass must call
; `:nativus`, because `E0301` is a resolution diagnostic and not a parse one,
; so suppressing `E0321` behind it withholds a rule the program really does
; break. A field with no declaration, or one pass 2 never typed, is skipped
; for its width but does not silence the struct, for the same reason. Whether
; a `Field` whose type is genuinely an `AST_ERROR` node exists at all is
; `[OPEN]`: nothing measured in this tree produces one, and until something
; does, widening the test here would be a guess dressed as H3.
proc __chk_lay_debris, chkl_wk2, chkl_ix2, chkl_nx2
	uses	rbx, r12, r13, r14
	locals
		slot chkl_j,   dq
		slot chkl_m,   dq
		slot chkl_fd2, dq
	endl
	mov	rbx, [chkl_wk2]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	rax, [chkl_ix2]
	mov	[chkl_j], rax
	mov	rax, [chkl_nx2]
	mov	[chkl_m], rax
  .field:
	cmp	qword [chkl_m], 0
	jle	.clean
	mov	rdi, r14
	mov	rsi, [chkl_j]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	ecx, [rax + AstNode.d]
	test	ecx, ecx
	jz	.next
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	test	esi, esi
	jz	.next
	mov	[chkl_fd2], rsi
	mov	rax, [r14 + Ast.types.len]
	cmp	rsi, rax
	ja	.next
	mov	rdi, r14
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_INT
	jne	.next
	movzx	ecx, byte [rax + AstType.order]
	cmp	ecx, AST_ORD_NATIVUS
	je	.next
	mov	eax, [rax + AstType.width]
	cmp	eax, 8
	jb	.debris			; spec §5.2 rule 3: unwritable
  .next:
	inc	qword [chkl_j]
	dec	qword [chkl_m]
	jmp	.field
  .clean:
	xor	eax, eax
	return
  .debris:
	mov	eax, 1
	return
endp

; ---- one struct ------------------------------------------------------------
; Idempotent: a struct reached twice (a field naming one declared later, then
; the decl-order loop reaching it) is laid out once. A struct that reaches
; ITSELF is a cycle -- an infinite type, which is a class-C error the types
; pass raises -- and is broken here with a zero width rather than a trap,
; because pass 4 must not be the pass that decides a program is malformed
; when a code exists for it elsewhere.
proc __chk_lay_struct, chkl_wk, chkl_sd, chkl_dp
	uses	rbx, r12, r13, r14
	locals
		slot chkl_bits, dq
		slot chkl_i,    dq
		slot chkl_n,    dq
		slot chkl_tr,   dq
		slot chkl_fd,   dq
		slot chkl_w,    dq
		slot chkl_or,   dq
		slot chkl_sn,   dq
		slot chkl_ft,   dq
		slot chkl_kd,   dq
	endl
	mov	rbx, [chkl_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, [chkl_sd]
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	call	__chk_row_g1
	test	rax, rax
	jnz	.done				; laid out, or a cycle
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	mov	rdx, 1
	call	__chk_row_s1

	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.flags]
	and	ecx, AST_F_TRANSITUS
	mov	[chkl_tr], rcx
	mov	ecx, [rax + AstDecl.node]
	mov	[chkl_sn], rcx
	mov	qword [chkl_bits], 0
	mov	qword [chkl_i], 0
	mov	qword [chkl_n], 0
	test	rcx, rcx
	jz	.finish
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_node_at
	mov	ecx, [rax + AstNode.a]
	mov	[chkl_i], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkl_n], rcx

	; ---- PARSER DEBRIS: lay the struct out, say nothing about it --------
	; Spec §5.2 rule 3 admits exactly one code for `campus: u4:maior`
	; ("`u4:maior` does not parse, so it is EXS-E0201... Neither needs a new
	; code" -- ONE fires, not both), and §14 entry 22 measured two. Clearing
	; the `@transitus` bit is the whole of the fix: every §5.2 check below
	; (`EXS-E0321`, `EXS-E0309`, rule 2 and rule 4's `EXS-E0322`) is gated on
	; it, while the offsets are not -- packing is alignment 1 for every
	; struct (this file's header), so the `Ast.layout` entries this struct
	; gets are byte-identical either way and only the diagnostics go away.
	; Filling them anyway matters because `chk_verify` wants an entry per
	; `STRUCT` and `FIELD` decl (checker.md section 3) and pass 4 must not
	; leave a hole behind a diagnostic some other pass raised.
	cmp	qword [chkl_tr], 0
	je	.field
	mov	rdi, rbx
	mov	rsi, [chkl_i]
	mov	rdx, [chkl_n]
	call	__chk_lay_debris
	test	eax, eax
	jz	.field
	mov	qword [chkl_tr], 0

  .field:
	cmp	qword [chkl_n], 0
	jle	.finish
	mov	rdi, r14
	mov	rsi, [chkl_i]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	r13, rax			; the `Field` NODE pointer
	mov	ecx, [r13 + AstNode.d]
	mov	[chkl_fd], rcx			; its declaration
	test	rcx, rcx
	jz	.field_next
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	mov	[chkl_ft], rsi			; the field's TYPE id, for the
						; kind check below -- `chkl_or`
						; already carries its order, but
						; `__chk_lay_ty` never returns
						; kind
	mov	rdi, rbx
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_ty
	mov	[chkl_w], rax
	mov	[chkl_or], rdx

	; ---- spec §5.2 rules 2 and 3, and "every field of a `@transitus`
	; type is an unsigned integer... nothing else" (§5.2, "The one
	; aggregate cast"), `@transitus` only ----
	cmp	qword [chkl_tr], 0
	je	.record
	mov	rdi, r14
	mov	rsi, [chkl_ft]
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	mov	[chkl_kd], rcx
	cmp	ecx, AST_TY_INT
	jne	.ckorder			; not an integer: never exempt
						; from the order check below --
						; rule 3's "at or below eight
						; bits" describes a real
						; sub-byte or whole-byte
						; INTEGER. This test used to be
						; `width == 0`, which caught
						; `textus` and the atoms but let
						; every non-integer of width 1-8
						; through clean: `acies<u8, 1>`
						; and a nested one-`u8` struct in
						; a `@transitus` struct both
						; checked with no diagnostic,
						; against §5.2's "no `acies`, and
						; no nested struct"
						; (`tests/unit/chk_row_layout_src.asm`)
	mov	rax, [chkl_w]
	cmp	rax, 8
	jle	.record				; §5.2 rule 3: byte order is
						; not part of the grammar at or
						; below eight bits
  .ckorder:
	cmp	qword [chkl_or], AST_ORD_NATIVUS
	jne	.annotated
	; unannotated: rule 3's ":nativus by default" is `EXS-E0321`,
	; whether the field is `u16` (multi-byte, this check's original
	; case) or `textus` / a nested struct / an `acies` (width 0, or
	; order forced to `AST_ORD_NATIVUS` by `__chk_lay_ty`'s `.struc` --
	; a struct-typed field can never itself carry an order). §5.2, "The
	; one aggregate cast": "an unannotated non-integer field is
	; `:nativus` by rule 3 and is `EXS-E0321`."
	mov	rdi, rbx
	mov	rsi, 321
	mov	rdx, [chkl_i]
	call	__chk_lay_atfield
	jmp	.rule2
  .annotated:
	; explicitly ordered. §5.2, "The one aggregate cast": an order
	; annotation applies only to an `AST_TY_INT` field -- `textus:maior`
	; is `EXS-E0309`, "an annotation not applicable to the type."
	; `checker/types/sig.inc`'s `__chk_ty_suffix` already raises this
	; same code for the same reason at every type position in real
	; source (Pass 2, before `Decl.ty` exists); this pass's fixtures
	; build `Decl.ty` by hand and never run Pass 2 (this file's own
	; header), so this is not a second diagnostic for one source
	; annotation -- it is this pass's own check of input Pass 2 never
	; saw. A SIGNED `iN:maior` is still `AST_TY_INT` and is NOT rejected
	; here: the enforcement text ("an order annotation on a type that is
	; not an integer... EXS-E0309") distinguishes only integer from
	; non-integer and never revisits signedness against "every field...
	; is an unsigned integer," so whether a signed, explicitly-ordered
	; field belongs in a `@transitus` struct is `[OPEN]` -- this pass
	; does not invent a code for it.
	cmp	qword [chkl_kd], AST_TY_INT
	je	.rule2
	mov	rdi, rbx
	mov	rsi, 309
	mov	rdx, [chkl_i]
	call	__chk_lay_atfield
  .rule2:
	mov	rax, [chkl_bits]
	and	rax, 7
	jnz	.rule2_bad
	mov	rax, [chkl_w]
	and	rax, 7
	jz	.record
  .rule2_bad:
	mov	rdi, rbx
	mov	rsi, 322
	mov	rdx, [chkl_i]
	call	__chk_lay_atfield

  .record:
	mov	rdi, r14
	mov	rsi, [chkl_fd]
	call	ast_layout_at
	mov	rcx, [chkl_bits]
	shr	rcx, 3
	mov	[rax + AstLayout.off], ecx
	mov	rcx, [chkl_bits]
	and	rcx, 7
	mov	[rax + AstLayout.bitoff], cl
	mov	rcx, [chkl_w]
	cmp	rcx, 255
	jle	.wfits
	xor	rcx, rcx			; an aggregate field: the width
						; is in the TYPE, and typed-ast.md
						; section 2.8's `width u8` cannot
						; hold it (finding, this file's
						; report)
  .wfits:
	mov	[rax + AstLayout.width], cl
	mov	rcx, [chkl_or]
	mov	[rax + AstLayout.order], cl
	mov	byte [rax + AstLayout.algn], 1
	mov	rcx, [chkl_w]
	add	[chkl_bits], rcx
  .field_next:
	inc	qword [chkl_i]
	dec	qword [chkl_n]
	jmp	.field

  .finish:
	; ---- spec §5.2 rule 4: the declared widths must sum to whole bytes --
	cmp	qword [chkl_tr], 0
	je	.size
	mov	rax, [chkl_bits]
	and	rax, 7
	jz	.size
	cmp	qword [chkl_sn], 0
	je	.size
	mov	rdi, rbx
	mov	rsi, CHK_P_LAYOUT
	mov	rdx, 322
	mov	rcx, [chkl_sn]
	call	__chk_row_at
  .size:
	mov	rdi, r14
	mov	rsi, r12
	call	ast_layout_at
	mov	rcx, [chkl_bits]
	add	rcx, 7
	shr	rcx, 3
	mov	[rax + AstLayout.off], ecx	; a struct's SIZE, in bytes
	mov	byte [rax + AstLayout.bitoff], 0
	mov	byte [rax + AstLayout.width], 0
	mov	byte [rax + AstLayout.order], AST_ORD_NATIVUS
	mov	byte [rax + AstLayout.algn], 1	; PACKED (spec §5.2, 4edb704)
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	mov	rdx, 2
	call	__chk_row_s1
  .done:
	return
endp

; ---- one sum type ----------------------------------------------------------
;     __chk_lay_sum(wk, typus decl, depth)
;
; docs/design/sum-types.md D6, the rule this pass implements for a `typus`
; whose body is a `SumBody`: TAG, THEN THE LARGEST PAYLOAD, PACKED.
;
;   - The tag is at byte 0 and is the variant's index in declaration order.
;     Its width is the smallest of 1, 2 or 4 bytes that holds the variant
;     count (one byte up to 256 variants), and it is never elided: a
;     one-variant sum is still a byte, because a value with no bytes has no
;     address and spec §5.5's placement rules speak of addresses.
;   - Every payload starts at the byte after the tag. A payload's elements
;     pack in source order by the rule a struct's fields do (this file's
;     header: offset = sum of the preceding widths), the payload is rounded
;     up to whole bytes, and the sum's size is the tag plus the widest
;     payload. Alignment is 1, as for every aggregate here.
;   - Byte order is `:nativus`: a sum is an in-process type. Spec §5.2
;     admits nothing but unsigned integers into a `@transitus` struct, so a
;     sum-typed field there is `EXS-E0321`/`EXS-E0309` through
;     `__chk_lay_struct`'s existing kind test, with no rule of its own.
;
; What is written: the `typus` declaration's entry carries the SIZE (in
; `off`) and the alignment, as a struct's does; every `Variant` declaration's
; entry carries its payload's byte offset in `off` -- the tag width, the same
; for every variant, written per variant anyway so that the lowering reads
; `Ast.layout` and derives nothing (typed-ast.md section 2.8). Element
; offsets WITHIN a payload are not stored: payload elements have no
; declaration to index by, and under packing they are the running sum of
; `lwr_ty_size` over the preceding elements, which is how `acies` elements
; are already placed.
;
; Idempotent and cycle-breaking exactly as `__chk_lay_struct` is: a sum that
; reaches itself through a payload (`typus arbor = casus nodus(arbor)`) is an
; infinite type, gets width 0 for the inner occurrence, and is NOT diagnosed
; here -- D1 says the first implementation refuses it by name, and the place
; for that is the types pass, where `__chk_ty_typus` already raises
; `EXS-E0303` for an alias cycle. Until that arm exists a recursive sum lays
; out as tag + 0, which `tests/unit/chk_row_layout_sum.asm` pins as the
; cycle-break value and not as a size anyone may rely on.
;
; A payload type node pass 2 never typed (`AstNode.ty` = 0) contributes
; width 0 and is skipped, as a field with no declaration is above.
proc __chk_lay_sum, chkl_wk, chkl_sd, chkl_dp
	uses	rbx, r12, r13, r14
	locals
		slot chkl_vi,  dq
		slot chkl_vn,  dq
		slot chkl_nv,  dq
		slot chkl_max, dq
		slot chkl_tag, dq
		slot chkl_pi,  dq
		slot chkl_pn,  dq
		slot chkl_pb,  dq
		slot chkl_vd,  dq
	endl
	mov	rbx, [chkl_wk]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	r12, [chkl_sd]
	mov	rax, [chkl_dp]
	mov	rcx, CHK_ROW_DEPTH_MAX
	rassert	rax le rcx
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	call	__chk_row_g1
	test	rax, rax
	jnz	.done				; laid out, or a cycle
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	mov	rdx, 1
	call	__chk_row_s1

	mov	qword [chkl_nv], 0
	mov	qword [chkl_vi], 0
	mov	qword [chkl_max], 0
	mov	rdi, r14
	mov	rsi, r12
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.node]
	test	rcx, rcx
	jz	.count
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_node_at
	mov	ecx, [rax + AstNode.a]		; `Typus.a`: the `SumBody`
	test	rcx, rcx
	jz	.count
	mov	rdi, r14
	mov	rsi, rcx
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	rassert	rcx eq AST_SUMBODY		; the caller dispatched on it
	mov	ecx, [rax + AstNode.a]
	mov	[chkl_vi], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkl_nv], rcx
  .count:
	; the tag: the smallest of 1, 2, 4 bytes that holds the variant count
	mov	rax, [chkl_nv]
	mov	qword [chkl_tag], 1
	cmp	rax, 256
	jbe	.variants
	mov	qword [chkl_tag], 2
	cmp	rax, 65536
	jbe	.variants
	mov	qword [chkl_tag], 4
  .variants:
	mov	rax, [chkl_nv]
	mov	[chkl_vn], rax
  .variant:
	cmp	qword [chkl_vn], 0
	jle	.finish
	mov	rdi, r14
	mov	rsi, [chkl_vi]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	r13, rax			; the `Variant` node
	mov	ecx, [r13 + AstNode.d]
	mov	[chkl_vd], rcx
	mov	ecx, [r13 + AstNode.b]
	mov	[chkl_pi], rcx
	mov	ecx, [r13 + AstNode.c]
	mov	[chkl_pn], rcx
	mov	qword [chkl_pb], 0
  .payload:
	cmp	qword [chkl_pn], 0
	jle	.payload_done
	mov	rdi, r14
	mov	rsi, [chkl_pi]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	esi, [rax + AstNode.ty]		; pass 2's type of the element
	mov	rdi, rbx
	mov	rdx, [chkl_dp]
	inc	rdx
	call	__chk_lay_ty			; 0 for an untyped node
	add	[chkl_pb], rax
	inc	qword [chkl_pi]
	dec	qword [chkl_pn]
	jmp	.payload
  .payload_done:
	mov	rax, [chkl_pb]
	add	rax, 7
	shr	rax, 3				; whole bytes per payload
	cmp	rax, [chkl_max]
	jbe	.record
	mov	[chkl_max], rax
  .record:
	cmp	qword [chkl_vd], 0
	je	.variant_next
	mov	rdi, r14
	mov	rsi, [chkl_vd]
	call	ast_layout_at
	mov	rcx, [chkl_tag]
	mov	[rax + AstLayout.off], ecx	; the payload's byte offset
	mov	byte [rax + AstLayout.bitoff], 0
	mov	byte [rax + AstLayout.width], 0
	mov	byte [rax + AstLayout.order], AST_ORD_NATIVUS
	mov	byte [rax + AstLayout.algn], 1
  .variant_next:
	inc	qword [chkl_vi]
	dec	qword [chkl_vn]
	jmp	.variant

  .finish:
	mov	rdi, r14
	mov	rsi, r12
	call	ast_layout_at
	mov	rcx, [chkl_tag]
	add	rcx, [chkl_max]
	mov	[rax + AstLayout.off], ecx	; the sum's SIZE, in bytes
	mov	byte [rax + AstLayout.bitoff], 0
	mov	byte [rax + AstLayout.width], 0
	mov	byte [rax + AstLayout.order], AST_ORD_NATIVUS
	mov	byte [rax + AstLayout.algn], 1	; PACKED, as every aggregate
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, r12
	mov	rdx, 2
	call	__chk_row_s1
  .done:
	return
endp

; ---- the size of a generic sum's INSTANCE -----------------------------------
;     __chk_lay_suminst(wk, sum type, depth) -> rax = its width in BITS
;
; D6's rule, applied to the instance rather than the declaration: the tag
; (the declaration's, which depends only on the variant count), then the
; widest payload, each payload's elements packed and the payload rounded up
; to whole bytes. The element types are the declaration's payload nodes'
; types with the instance's arguments substituted -- `ast_sum_subst`
; (ast/types.inc), the same routine `lower/ty.inc` sizes a `slot` with, so the
; layout and the lowering cannot disagree about an instance's size. The
; declaration is laid out first, which is what writes its variants' payload
; offsets (the tag width) and marks it for the cycle test below.
proc __chk_lay_suminst, chkl_wk3, chkl_ty3, chkl_dp3
	uses	rbx, r12, r13, r14
	locals
		slot chkl_d3,   dq
		slot chkl_vi3,  dq
		slot chkl_vn3,  dq
		slot chkl_pi3,  dq
		slot chkl_pn3,  dq
		slot chkl_pb3,  dq
		slot chkl_mx3,  dq
		slot chkl_tg3,  dq
	endl
	mov	rbx, [chkl_wk3]
	mov	r14, [rbx + ChkRowWork.wtree]
	mov	rax, [chkl_dp3]
	mov	rcx, CHK_ROW_DEPTH_MAX
	rassert	rax le rcx
	mov	rdi, r14
	mov	rsi, [chkl_ty3]
	call	ast_type_at
	mov	ecx, [rax + AstType.a]
	mov	[chkl_d3], rcx
	mov	rdi, rbx
	mov	rsi, rcx
	mov	rdx, [chkl_dp3]
	call	__chk_lay_sum
	mov	rdi, rbx
	add	rdi, ChkRowWork.wlay
	mov	rsi, [chkl_d3]
	call	__chk_row_g1
	cmp	rax, 2
	jne	.cycle				; reached itself: the `.sum` arm's
						; cycle-break value, 0
	mov	rdi, r14
	mov	rsi, [chkl_d3]
	call	ast_sum_body
	test	rax, rax
	jz	.cycle
	mov	[chkl_vn3], rdx
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	ecx, [rax + AstNode.a]
	mov	[chkl_vi3], rcx
	mov	rdi, [chkl_vn3]
	call	ast_sum_tagw
	mov	[chkl_tg3], rax
	mov	qword [chkl_mx3], 0
  .variant:
	cmp	qword [chkl_vn3], 0
	jle	.finish
	mov	rdi, r14
	mov	rsi, [chkl_vi3]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	ecx, [rax + AstNode.b]
	mov	[chkl_pi3], rcx
	mov	ecx, [rax + AstNode.c]
	mov	[chkl_pn3], rcx
	mov	qword [chkl_pb3], 0
  .payload:
	cmp	qword [chkl_pn3], 0
	jle	.payload_done
	mov	rdi, r14
	mov	rsi, [chkl_pi3]
	call	ast_extra_at
	mov	rdi, r14
	mov	rsi, rax
	call	ast_node_at
	mov	edx, [rax + AstNode.ty]
	mov	rdi, r14
	mov	rsi, [chkl_ty3]
	call	ast_sum_subst
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkl_dp3]
	inc	rdx
	call	__chk_lay_ty
	add	[chkl_pb3], rax
	inc	qword [chkl_pi3]
	dec	qword [chkl_pn3]
	jmp	.payload
  .payload_done:
	mov	rax, [chkl_pb3]
	add	rax, 7
	shr	rax, 3
	cmp	rax, [chkl_mx3]
	jbe	.variant_next
	mov	[chkl_mx3], rax
  .variant_next:
	inc	qword [chkl_vi3]
	dec	qword [chkl_vn3]
	jmp	.variant
  .finish:
	mov	rax, [chkl_tg3]
	add	rax, [chkl_mx3]
	shl	rax, 3
	return
  .cycle:
	xor	eax, eax
	return
endp

; Raise `chkl_c2` against the `Field` node at `Ast.extra` index `chkl_ix`.
; The span is the FIELD, which is what checker.md section 2.4's table asks
; for and what makes the diagnostic point at the annotation the programmer
; must change.
proc __chk_lay_atfield, chkl_wk, chkl_c2, chkl_ix
	uses	rbx
	locals
	endl
	mov	rbx, [chkl_wk]
	mov	rdi, [rbx + ChkRowWork.wtree]
	mov	rsi, [chkl_ix]
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, CHK_P_LAYOUT
	mov	rdx, [chkl_c2]
	mov	rcx, rax
	call	__chk_row_at
	return
endp

; ---- pass 4 ----------------------------------------------------------------
;     chk_layout(chk_c, ptrbits) -> rax = the number of diagnostics THIS pass
;                                        buffered
;
; `ptrbits` is the TARGET's pointer width, from `--hospes`. It is an argument
; rather than a field of `ChkCtx` because nothing in this tree turns a target
; triple into a width yet -- `DrvCtx.hospes` is the string -- and spec §9.5
; forbids defaulting to the build platform, so the one place that knows must
; say. Requested as a `ChkCtx` field; `[OPEN]` until the driver can answer.
;
; Structs and sum `typus` declarations are laid out in DECLARATION order, and
; a field or payload naming one declared later pulls that one forward -- so
; the ORDER of the work is not declaration order, but the RESULT is, because
; each is laid out exactly once and its answer does not depend on when. An
; alias `typus` owns no layout: it is transparent (checker/types/sig.inc's
; `__chk_ty_typus`), and only a `typus` whose body is a `SumBody` is
; dispatched (sum-types.md D1/D6).
proc chk_layout, chkw_c2, chkw_b2
	uses	rbx, r12, r13, r14
	locals
	endl
	mov	r13, [chkw_c2]
	lea	rax, [r13 + ChkCtx.dbuf]
	mov	r14, [rax + Vec.len]

	mov	rdi, [r13 + ChkCtx.arena]
	mov	rsi, sizeof.ChkRowWork
	call	arena_alloc
	mov	rbx, rax
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkw_b2]
	call	chk_row_work_init

	mov	r13, [rbx + ChkRowWork.wtree]
	mov	eax, [r13 + Ast.sides]
	test	eax, eax
	jnz	.have_sides
	mov	rdi, r13
	call	ast_side_alloc
  .have_sides:
	mov	r12, 1
  .decl:
	mov	rdi, r13
	call	ast_decl_count
	cmp	r12, rax
	jg	.done
	mov	rdi, r13
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_STRUCT
	je	.struc
	cmp	ecx, AST_D_TYPUS
	jne	.next
	mov	ecx, [rax + AstDecl.node]
	test	rcx, rcx
	jz	.next
	mov	rdi, r13
	mov	rsi, rcx
	call	ast_node_at
	mov	ecx, [rax + AstNode.a]		; `Typus.a`: `SumBody` or `Ty*`
	test	rcx, rcx
	jz	.next
	mov	rdi, r13
	mov	rsi, rcx
	call	ast_node_at
	movzx	ecx, word [rax + AstNode.kind]
	cmp	ecx, AST_SUMBODY
	jne	.next
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_lay_sum
	jmp	.next
  .struc:
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_lay_struct
  .next:
	inc	r12
	jmp	.decl
  .done:
	mov	r13, [rbx + ChkRowWork.wctx]
	or	dword [r13 + ChkCtx.stages], CHK_S_LAYOUT
	lea	rax, [r13 + ChkCtx.dbuf]
	mov	rax, [rax + Vec.len]
	sub	rax, r14
	return
endp
