; compiler/x86_64/checker/types/member.inc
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
; PASS 2, PART 3 -- MEMBERS, CALLS AND LAMBDAS. Included by types.inc; never
; included directly (it is a section of that file, split only for length).
;
; SPEC §8.6 DECISION 8, IMPLEMENTED LITERALLY: `x.m(a)` is the member `m` with
; `x` as its FIRST argument. The tree has no receiver syntax and no `Self`
; (checker.md finding 6), so an interface member's or an impl method's first
; parameter IS the receiver, and the arity a call is checked against is
; `1 + written arguments`.
;
; THE FOUR SHAPES `x.m` CAN HAVE, and how each is told apart:
;
;   1. `x` is a VALUE and `m` a FIELD of its struct -- the field's type, and
;      `Member.d` is the `AST_D_FIELD` declaration.
;   2. `x` is a VALUE and `m` a METHOD -- an `AST_D_MEMBER` of an impl whose
;      target type is `x`'s, or of the interface a `param`/`dyn` receiver is
;      bound to. `Member.d` is that declaration; a call passes `x` first.
;   3. `x` is a TYPE NAME and `m` an ASSOCIATED function -- `Scriptor.ad_exitum(a)`
;      in `examples/initium.exsc`. No receiver value exists, so nothing is
;      prepended. The receiver `Path` is still annotated with the nominal type,
;      because checker.md section 2.5 requires `ty` != 0 on EVERY expression
;      node and that `Path` is one.
;   4. `m` is one of the prelude's (`m.ambitus()`, `Scriptor.ad_exitum`,
;      `s.scribe`). `Member.d` is the TAGGED prelude row (prim.inc) and its
;      type comes from `chk_ty_prelude_type`.
;
; PASS 1'S `Member.d` IS A HINT AND IS OVERWRITTEN. resolve.inc says so in its
; own header -- "The types pass OVERWRITES this slot; it is a hint, not an
; answer" -- and this file uses it only as the LAST resort, when the receiver's
; type yields nothing and the module declares exactly one member of that name.
;
; COST. Finding a method is a scan of `Ast.decls` for `AST_D_MEMBER`s of that
; name, bounded by the declaration count, once per member expression.
; That is not spec §16's kill criterion -- that criterion is about `sub`
; resolution needing a SEARCH, and this is a lookup with a unique answer -- but
; it is O(members x member-expressions) and is recorded as the first thing to
; index if a real module makes it hot. The index would be keyed (target type
; id, name id), which is exactly `ChkCtx.membs` plus a type, and is not built
; today because no module has been measured.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md §4.3, §5.1, §7.1, §8.6; docs/design/
; checker.md sections 2.5, 2.6, 2.7, findings 6 and 14; docs/design/runtime.md 2.2.
; -----------------------------------------------------------------------------

; __chk_ty_pre_assoc(k) -> eax = 1 if prelude row `k` is ASSOCIATED (called as
; `Type.name(...)`, no receiver). `prelude/interface.inc`'s
; `EXS_IFACE_F_ASSOCIATA`: today `Scriptor.ad_exitum` and
; `Lector.ab_introitu`, the two stream constructors, and
; `Directorium.ad_radicem`, the derivation of a root (ADR 0017).
proc __chk_ty_pre_assoc, chkt_kv
	locals
	endl
	mov	rax, [chkt_kv]
	cmp	rax, CHK_TY_PRE_AD_EXITUM
	je	.yes
	cmp	rax, CHK_TY_PRE_AB_INTROITU
	je	.yes
	cmp	rax, CHK_TY_PRE_AD_RADICEM
	je	.yes
	cmp	rax, CHK_TY_PRE_MONOTONICUM
	je	.yes
	cmp	rax, CHK_TY_PRE_MURALE
	je	.yes
	cmp	rax, CHK_TY_PRE_AUSCULTA
	je	.yes
	cmp	rax, CHK_TY_PRE_CONNECTE
	je	.yes
	cmp	rax, CHK_TY_PRE_LIGA
	je	.yes
	cmp	rax, CHK_TY_PRE_PARERE
	je	.yes
	cmp	rax, CHK_TY_PRE_CREA_ATM
	je	.yes
	cmp	rax, CHK_TY_PRE_APERI_ATM
	je	.yes
	cmp	rax, CHK_TY_PRE_CREA_CLS
	je	.yes
	cmp	rax, CHK_TY_PRE_APERI_CLS
	je	.yes
	cmp	rax, CHK_TY_PRE_CREA_SIG
	je	.yes
	cmp	rax, CHK_TY_PRE_APERI_SIG
	je	.yes
	cmp	rax, CHK_TY_PRE_CREA_RCT
	je	.yes
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; __chk_ty_closed_recv(w, t) -> eax = 1 if type `t` -- seen through any number
; of `&`, `&mutabilis`, `refero` and pointer layers -- is a PRELUDE
; CAPABILITY-BEARING type: one of the records whose type carries a TAGGED
; prelude reference instead of a declaration (`Scriptor`, `Lector`,
; `Directorium`, `Lectorium`, `Scriptorium`; `chk_ty_prelude_type`'s
; `.scriptor` and `.struct_pre`), or a capability atom (`AST_TY_CAP`: `Christus`
; and the ten others).
;
; THE MEMBERS OF SUCH A TYPE ARE A CLOSED SET: its own prelude rows, which
; `__chk_ty_pre_member` has already answered before this is asked. Nothing a
; source program declares can add one -- a name that is not one of those rows
; is not a member -- and `__chk_ty_member` ends in `EXS-E0305` for it without
; looking further. The "further" it would otherwise look is what this exists to
; stop: the impl scan, and above all the LAST-RESORT module-wide hint (pass
; 1's unique member of that name), which will bind `s.a` or `s.zzz` to ANY
; `interfacies` member the module happens to declare under that name. For a
; receiver with a source declaration that is a reasonable guess; for a prelude
; one it types a call the lowering then traps on, and `exsc` dies on SIGILL, exit
; 132, on a well-formed program (audit 2026-10-03 finding 5, found by review of
; its first fix, which removed the field rows and so let `s.a()` fall into the
; hint). WHICH `rassert` fires was not isolated -- `__lwr_call_user` carries
; several, and a call of a user impl method on a plain USER struct traps there
; too, a separate and older matter -- so no mechanism is claimed beyond the
; exit status.
;
; NOT `erratum`, NOT `eventus`: those are source-level prelude declarations
; with a real declaration id in `AstType.a` (prim.inc's `__chk_ty_pre_eventus`
; builds them over `__chk_ty_decl_type`), found by the ordinary scans, and
; `e.numerus` is a field read of one.
;
; The peel terminates: an interned type's operand is an id interned before it.
proc __chk_ty_closed_recv, chkt_wCR, chkt_tCR
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wCR]
	mov	r12, [chkt_tCR]
  .peel:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_CAP
	je	.yes
	cmp	rax, AST_TY_STRUCT
	je	.struct
	cmp	rax, AST_TY_BORROW
	je	.layer
	cmp	rax, AST_TY_REF
	je	.layer
	cmp	rax, AST_TY_REFC
	je	.layer
	cmp	rax, AST_TY_PTR
	jne	.no
  .layer:
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.a
	call	__chk_ty_field		; the pointee's type id
	mov	r12, rax
	test	r12, r12
	jnz	.peel
	jmp	.no
  .struct:
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.a
	call	__chk_ty_field		; a declaration id, or a TAGGED prelude row
	mov	rdi, rax
	call	__chk_ty_is_pre
	jmp	.out
  .yes:
	mov	eax, 1
	jmp	.out
  .no:
	xor	eax, eax
  .out:
	return
endp

; __chk_ty_pre_member(w, recvty, nameid) -> rax = the 1-based prelude row a
; member of `recvty` named `nameid` resolves to, or 0.
;
; Reachable this way: `Scriptor.scribe`, `Scriptor.scribe_octeto` and
; `Scriptor.ad_exitum` on a `Scriptor` (its FIELDS `a` and `descriptor` are
; not -- see `.scriptor` below);
; `Lector.lege_octeto` and `Lector.ab_introitu` on a `Lector`;
; `ad_radicem`, `infra`, `lege_ex`, `crea` on a `Directorium`, `exlege_octeto`
; on a `Lectorium`, `inscribe` and `inscribe_octeto` on a `Scriptorium`
; (ADR 0017); and `Christus.ambitus` and `Christus.archivum` on the capability
; `Christus` -- which is spec §4.7's "derivation is by method on the root,
; `m.ambitus()`".
;
; THE RECEIVER'S TYPE DECIDES, NOT THE NAME ALONE. `lege_octeto` on a
; `Scriptor` is no member at all (`EXS-E0305`), and so is `scribe_octeto` on a
; `Lector`: the name pool answers one row and that row's owner is compared
; against `recvty` below.
proc __chk_ty_pre_member, chkt_wPM, chkt_tPM, chkt_mPM
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wPM]
	mov	r12, [chkt_tPM]
	mov	rdi, rbx
	mov	rsi, [chkt_mPM]
	lea	rdx, [chk_ty_pre_names]
	mov	rcx, CHK_TY_PRE_NAMES_LEN
	call	__chk_ty_pool
	mov	r13, rax
	test	r13, r13
	jz	.no

	; `Christus` -> `ambitus`
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	cmp	rax, r12
	jne	.views
	cmp	r13, CHK_TY_PRE_AMBITUS
	je	.yes
	cmp	r13, CHK_TY_PRE_ARCHIVUM	; `m.archivum()`, spec 4.7: total
	je	.yes
	cmp	r13, CHK_TY_PRE_HOROLOGIUM_ATOM	; `m.horologium()`, spec 4.7: total
	je	.yes
	cmp	r13, CHK_TY_PRE_FORTUNA	; `m.fortuna()`, spec 4.6/4.7 (ADR 0024)
	je	.yes
	cmp	r13, CHK_TY_PRE_RETE		; `m.rete()`, spec 4.7: total
	je	.yes
	cmp	r13, CHK_TY_PRE_FILUM	; `m.filum()`, ADR 0027
	je	.yes
	jmp	.no

  ; ---- spec §5.1's text views: KEYED ON THE RECEIVER'S KIND ------------------
  ; THIS ARM EXISTS BECAUSE ITS RECEIVERS HAVE NO `AstDecl`. Every other member
  ; lookup in this file compares an interned nominal TYPE ID -- `Christus` above,
  ; `Scriptor` and `Lector` below -- because those have a declaration (or a
  ; tagged prelude reference standing in for one) and a type id per program.
  ; `textus` `octeti` `scalares` `grapha` are `AstType` KINDS with no fields
  ; (ast/kinds.inc), so there is no declaration to compare and no impl to scan:
  ; `__chk_ty_method`'s impl loop had nothing to loop over and every §5.1 text
  ; operation was `EXS-E0305`. The KIND is the key because the kind is all
  ; there is.
  ;
  ; AND THE KIND STILL DECIDES, which is the invariant this file's header
  ; states for the rows above and which must not weaken here: `numerus` on a
  ; `textus` is not a member (§5.1 writes it on the VIEWS), and `octeti` on an
  ; `octeti` is not either. The name pool answers one row; this arm asks
  ; whether that row belongs to this receiver.
  ;
  ; `scalares` AND `grapha` FALL THROUGH WITH NOTHING, deliberately and
  ; visibly. §5.1 gives them `numerus` exactly as `octeti` has it, but one
  ; prelude row is one `fn` type and a concrete receiver is compared by
  ; identity (`__chk_ty_call`'s `.args:`), so a single `numerus` row cannot
  ; serve three receiver types. Three rows per operation, or a
  ; receiver-polymorphic prelude form, is the fix; this wave shipped neither
  ; rather than half of one, so a `scalares` or `grapha` receiver still gets
  ; `EXS-E0305` -- which is what it got before, unchanged, and why §14 entry 2
  ; is still deferred. `[OPEN]`; prim.inc's `.fn_numerus` says the same.
  .views:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_TEXTUS
	je	.v_textus
	cmp	rax, AST_TY_OCTETI
	je	.v_octeti
	cmp	rax, AST_TY_SCALARES
	je	.no
	cmp	rax, AST_TY_GRAPHA
	je	.no
	cmp	rax, AST_TY_FLOAT
	je	.v_float
	cmp	rax, AST_TY_INT
	je	.v_int
	jmp	.scriptor
  .v_textus:
	cmp	r13, CHK_TY_PRE_PLICA_UNI
	je	.yes
	cmp	r13, CHK_TY_PRE_PLICA_SERM
	je	.yes
	cmp	r13, CHK_TY_PRE_OCTETI
	je	.yes
	jmp	.no
  .v_octeti:
	cmp	r13, CHK_TY_PRE_NUMERUS
	je	.yes
	jmp	.no

  .v_float:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	mov	ecx, [rax + AstType.width]
	cmp	ecx, 32
	je	.v_f32
	cmp	ecx, 64
	je	.v_f64
	jmp	.no
  .v_f32:
	cmp	r13, CHK_TY_PRE_F32_RADIX
	jb	.no
	cmp	r13, CHK_TY_PRE_F32_OCTETI_U32
	jbe	.yes
	cmp	r13, CHK_TY_PRE_F32_CLAMPA
	jb	.no
	cmp	r13, CHK_TY_PRE_F32_LN
	jbe	.yes
	jmp	.no
  .v_f64:
	cmp	r13, CHK_TY_PRE_F64_OCTETI_U64
	je	.yes
	cmp	r13, CHK_TY_PRE_F32_RADIX
	jb	.no
	cmp	r13, CHK_TY_PRE_F32_TRUNCA
	ja	.v_f64_trans
	add	r13, CHK_TY_PRE_F64_RADIX - CHK_TY_PRE_F32_RADIX
	jmp	.yes
  .v_f64_trans:
	cmp	r13, CHK_TY_PRE_F32_CLAMPA
	jb	.no
	cmp	r13, CHK_TY_PRE_F32_LN
	ja	.no
	add	r13, CHK_TY_PRE_F64_CLAMPA - CHK_TY_PRE_F32_CLAMPA
	jmp	.yes

  .v_int:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	movzx	edx, byte [rax + AstType.sign]
	cmp	edx, AST_SIGN_U
	jne	.no
	mov	ecx, [rax + AstType.width]
	cmp	ecx, 32
	je	.v_u32
	cmp	ecx, 64
	je	.v_u64
	jmp	.no
  .v_u32:
	cmp	r13, CHK_TY_PRE_U32_AD_F32
	je	.yes
	jmp	.no
  .v_u64:
	cmp	r13, CHK_TY_PRE_U64_AD_F64
	je	.yes
	jmp	.no

  ; ---- NO FIELD ROW IS A MEMBER OF `Scriptor` EITHER ---------------------------
  ; `Scriptor.a` and `Scriptor.descriptor` are rows 2 and 3 of this pool and
  ; this arm used to answer `.yes` for both, so `s.a` and `s.descriptor` TYPED
  ; (`ambitus`, `i32`) and then reached the lowering, whose `__lwr_member_read`
  ; has no case for a prelude field -- a prelude member carries `Member.d` == 0
  ; -- and `rassert`ed: `exsc` died on SIGILL, exit 132, on a well-formed
  ; program (audit 2026-10-03 finding 5). `Directorium`, `Lectorium` and
  ; `Scriptorium` below hide their fields (ADR 0017 R3), `Lector` never listed
  ; them, and `Scriptor` is brought into line: `s.a` falls through to
  ; `.fields`, where `__chk_ty_closed_recv` stops it as `EXS-E0305`, no new
  ; code. DROPPING THE ROWS ALONE WAS NOT ENOUGH, and the first version of this
  ; fix stopped there: with the rows gone `s.a` fell on to the last-resort
  ; module-wide hint, and a module declaring `interfacies Gx { functio a(self:
  ; Scriptor) -> u8 }` had `s.a()` bound to it, typed, and killed in the
  ; lowering -- a SIGILL where the field row had given a clean E0305. The rule
  ; is the closed set, not the removal.
  ;
  ; THE ROWS STAY. They are the type's layout facts (`chk_row_pre_marks`,
  ; `chk_ty_prelude_type`'s `.amb`/`.i32`, interface.inc's offset asserts) and
  ; the blob reads those fields by constant; only their reachability BY NAME
  ; from a source program is withdrawn. Nothing in the language read them: no
  ; example, fixture or program in the tree contains `s.a` or `s.descriptor`.
  .scriptor:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTOR
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.lector
	cmp	r13, CHK_TY_PRE_SCRIBE
	je	.yes
	cmp	r13, CHK_TY_PRE_SCRIBE_OCT
	je	.yes
	cmp	r13, CHK_TY_PRE_SCRIBE_OCTS
	je	.yes
	cmp	r13, CHK_TY_PRE_AD_EXITUM
	je	.yes
	jmp	.no

  .lector:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTOR
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.directorium
	cmp	r13, CHK_TY_PRE_LEGE_OCT
	je	.yes
	cmp	r13, CHK_TY_PRE_LEGE_OCTS
	je	.yes
	cmp	r13, CHK_TY_PRE_AB_INTROITU
	je	.yes
	jmp	.no

  ; ---- ADR 0017. NO FIELD ROW IS A MEMBER OF ANY OF THE THREE -- not `a`,
  ; not `descriptor` -- so `d.a` falls through to `.fields`, finds a prelude
  ; struct, and is EXS-E0305 (design D1, R3). The `Scriptor.a` row (2) is
  ; `Scriptor`'s and is compared against `recvty` like every other row here
  ; -- and, since the `.scriptor` arm above stopped answering it, it names no
  ; member of anything.
  .directorium:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DIRECTORIUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.lectorium
	cmp	r13, CHK_TY_PRE_AD_RADICEM
	je	.yes
	cmp	r13, CHK_TY_PRE_INFRA
	je	.yes
	cmp	r13, CHK_TY_PRE_LEGE_EX
	je	.yes
	cmp	r13, CHK_TY_PRE_CREA
	je	.yes
	jmp	.no
  .lectorium:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTORIUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.scriptorium
	cmp	r13, CHK_TY_PRE_EXLEGE_OCT
	je	.yes
	jmp	.no
  .scriptorium:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTORIUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.horologium
	cmp	r13, CHK_TY_PRE_INSCRIBE
	je	.yes
	cmp	r13, CHK_TY_PRE_INSCRIBE_OCT
	je	.yes
	jmp	.no
  .horologium:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.horologium_murale
	cmp	r13, CHK_TY_PRE_MONOTONICUM
	je	.yes
	cmp	r13, CHK_TY_PRE_NUNC_NS
	je	.yes
	cmp	r13, CHK_TY_PRE_DORMI_NS
	je	.yes
	jmp	.no
  .horologium_murale:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM_MURALE
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.fortuna
	cmp	r13, CHK_TY_PRE_MURALE
	je	.yes
	cmp	r13, CHK_TY_PRE_EPOCHA_NS
	je	.yes
	jmp	.no
  .fortuna:
	mov	rdi, rbx
	mov	rsi, AST_CAP_FORTUNA
	call	__chk_ty_atom
	cmp	rax, r12
	jne	.auscultator
	cmp	r13, CHK_TY_PRE_IMPLE_OCTS
	je	.yes
	cmp	r13, CHK_TY_PRE_ALEA_U64
	je	.yes
	cmp	r13, CHK_TY_PRE_ALEA_U32
	je	.yes
	jmp	.no
  .auscultator:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_AUSCULTATOR
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.connexio
	cmp	r13, CHK_TY_PRE_AUSCULTA
	je	.yes
	cmp	r13, CHK_TY_PRE_AUSC_PORTUS
	je	.yes
	cmp	r13, CHK_TY_PRE_ACCIPE
	je	.yes
	cmp	r13, CHK_TY_PRE_AUSC_PARATUS
	je	.yes
	cmp	r13, CHK_TY_PRE_AUSC_CLAUDE
	je	.yes
	jmp	.no
  .connexio:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_CONNEXIO
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.datagramma
	cmp	r13, CHK_TY_PRE_CONNECTE
	je	.yes
	cmp	r13, CHK_TY_PRE_MITTE
	je	.yes
	cmp	r13, CHK_TY_PRE_RECIPE
	je	.yes
	cmp	r13, CHK_TY_PRE_AUSC_PARATUS
	je	.conn_paratus
	cmp	r13, CHK_TY_PRE_AUSC_CLAUDE
	je	.conn_claude
	jmp	.no
  .conn_paratus:
	mov	r13, CHK_TY_PRE_CONN_PARATUS
	jmp	.yes
  .conn_claude:
	mov	r13, CHK_TY_PRE_CONN_CLAUDE
	jmp	.yes
  .datagramma:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.operarius
	cmp	r13, CHK_TY_PRE_LIGA
	je	.yes
	cmp	r13, CHK_TY_PRE_MITTE_AD
	je	.yes
	cmp	r13, CHK_TY_PRE_RECIPE_EX
	je	.yes
	cmp	r13, CHK_TY_PRE_AUSC_PORTUS
	je	.data_portus
	cmp	r13, CHK_TY_PRE_AUSC_PARATUS
	je	.data_paratus
	cmp	r13, CHK_TY_PRE_AUSC_CLAUDE
	je	.data_claude
	jmp	.no
  .data_portus:
	mov	r13, CHK_TY_PRE_DATA_PORTUS
	jmp	.yes
  .data_paratus:
	mov	r13, CHK_TY_PRE_DATA_PARATUS
	jmp	.yes
  .data_claude:
	mov	r13, CHK_TY_PRE_DATA_CLAUDE
	jmp	.yes
  .operarius:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_OPERARIUS
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.atomicus
	cmp	r13, CHK_TY_PRE_PARERE
	je	.yes
	cmp	r13, CHK_TY_PRE_IUNGE
	je	.yes
	jmp	.no
  .atomicus:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_ATOMICUS
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.claustrum
	cmp	r13, CHK_TY_PRE_CREA_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_CLAVIS_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_APERI_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_LEGE_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_PONE_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_ADDE_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_COMMUTA_ATM
	je	.yes
	cmp	r13, CHK_TY_PRE_LIBERA_ATM
	je	.yes
	jmp	.no
  .claustrum:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_CLAUSTRUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.signum
	cmp	r13, CHK_TY_PRE_CREA_CLS
	je	.yes
	cmp	r13, CHK_TY_PRE_CLAVIS_CLS
	je	.yes
	cmp	r13, CHK_TY_PRE_APERI_CLS
	je	.yes
	cmp	r13, CHK_TY_PRE_OBSERA
	je	.yes
	cmp	r13, CHK_TY_PRE_RESERA
	je	.yes
	cmp	r13, CHK_TY_PRE_LIBERA_CLS
	je	.yes
	jmp	.no
  .signum:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SIGNUM
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.reactor
	cmp	r13, CHK_TY_PRE_CREA_SIG
	je	.yes
	cmp	r13, CHK_TY_PRE_CLAVIS_SIG
	je	.yes
	cmp	r13, CHK_TY_PRE_APERI_SIG
	je	.yes
	cmp	r13, CHK_TY_PRE_SIGNA
	je	.yes
	cmp	r13, CHK_TY_PRE_HAURI
	je	.yes
	cmp	r13, CHK_TY_PRE_CLAUDE_SIG
	je	.yes
	jmp	.no
  .reactor:
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_REACTOR
	call	chk_ty_prelude_type
	cmp	rax, r12
	jne	.no
	cmp	r13, CHK_TY_PRE_CREA_RCT
	je	.yes
	cmp	r13, CHK_TY_PRE_INSCRIBE_SIG
	je	.yes
	cmp	r13, CHK_TY_PRE_EXIME_SIG
	je	.yes
	cmp	r13, CHK_TY_PRE_EXPECTA
	je	.yes
	cmp	r13, CHK_TY_PRE_CLAUDE_RCT
	je	.yes
	jmp	.no
  .yes:
	mov	rax, r13
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_typedecl_of(w, n) -> rax = the declaration or tagged prelude row a
; `Path` in expression position names WHEN THAT NAME IS A TYPE, else 0.
; This is how `Scriptor.ad_exitum(a)` is told from `s.scribe(t)`.
proc __chk_ty_typedecl_of, chkt_wTD, chkt_nTD
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wTD]
	mov	r12, [chkt_nTD]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_PATH
	jne	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.no
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.pre
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_STRUCT
	je	.yes
	cmp	ecx, AST_D_IFACE
	je	.yes
	cmp	ecx, AST_D_TYPUS
	je	.yes
	jmp	.no
  .pre:
	mov	rdi, r13
	and	rdi, CHK_TY_PRE_MASK
	call	__chk_ty_pre_is_type	; `Scriptor` or `Lector`, never a member row
	test	eax, eax
	jz	.no
  .yes:
	mov	rax, r13
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_field_of(w, structdecl, nameid) -> rax = the `AST_D_FIELD`
; declaration of that name, or 0. Fields are pushed in source order
; immediately after their struct (typed-ast.md section 2.4), so this is a scan
; of a contiguous range and not of the table.
proc __chk_ty_field_of, chkt_wFO, chkt_dFO, chkt_mFO
	uses	rbx, r12, r13
	locals
		slot chkt_nFO, dq
	endl
	mov	rbx, [chkt_wFO]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nFO], rax
	mov	r12, [chkt_dFO]
	inc	r12
  .scan:
	cmp	r12, [chkt_nFO]
	ja	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, [chkt_dFO]
	jne	.no			; the range ended
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_FIELD
	jne	.next
	mov	ecx, [rax + AstDecl.name]
	cmp	rcx, [chkt_mFO]
	je	.yes
  .next:
	inc	r12
	jmp	.scan
  .yes:
	mov	rax, r12
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_member_of(w, ownerdecl, nameid) -> rax = the `AST_D_MEMBER` of that
; name declared directly under `ownerdecl` (an interface or an impl), or 0.
proc __chk_ty_member_of, chkt_wMO, chkt_dMO, chkt_mMO
	uses	rbx, r12
	locals
		slot chkt_nMO, dq
	endl
	mov	rbx, [chkt_wMO]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nMO], rax
	mov	r12, 1
  .scan:
	cmp	r12, [chkt_nMO]
	ja	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_MEMBER
	jne	.next
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, [chkt_dMO]
	jne	.next
	mov	ecx, [rax + AstDecl.name]
	cmp	rcx, [chkt_mMO]
	je	.yes
  .next:
	inc	r12
	jmp	.scan
  .yes:
	mov	rax, r12
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_impl_target(w, impldecl) -> rax = the interned TARGET type of an
; implementation, read off its head's `Type` node (phase E typed it).
proc __chk_ty_impl_target, chkt_wIT, chkt_dIT
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wIT]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_dIT]
	call	ast_decl_at
	mov	r12d, [rax + AstDecl.node]
	test	r12, r12
	jz	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]		; `Impl.a` = `ImplHead`
	test	rcx, rcx
	jz	.no
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.b]		; the target `Type`
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_ty
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_method(w, recvty, nameid) -> rax = the `AST_D_MEMBER` declaration a
; method call on a receiver of type `recvty` resolves to, or 0.
;
; CHECKED AGAINST THE INTERFACE, NEVER AN IMPL, WHEN THE RECEIVER IS GENERIC --
; checker.md section 2.7: "No impl is ever consulted in a generic body (spec
; §7.1 compiles once)". A `param` receiver goes to its bound interface's member
; range and stops there; a `dyn I` receiver likewise; only a CONCRETE receiver
; consults the impl map.
proc __chk_ty_method, chkt_wME, chkt_tME, chkt_mME
	uses	rbx, r12, r13, r14
	locals
		slot chkt_nME, dq
	endl
	mov	rbx, [chkt_wME]
	mov	r12, [chkt_tME]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	mov	r13, rax
	cmp	r13, AST_TY_PARAM
	je	.bound
	cmp	r13, AST_TY_DYN
	je	.iface

	; ---- a concrete receiver: every impl whose target is this type ------
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nME], rax
	mov	r14, 1
  .scan:
	cmp	r14, [chkt_nME]
	ja	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r14
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_IMPL
	jne	.next
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_impl_target
	cmp	rax, r12
	jne	.next
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, [chkt_mME]
	call	__chk_ty_member_of
	test	rax, rax
	jnz	.out
  .next:
	inc	r14
	jmp	.scan

  .bound:
	; `T: Trait` -- `param.a` is the `GenericParam` declaration and its
	; `GenericParam.b` is the bound (ast/kinds.inc narrowing 1: optional).
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.a
	call	__chk_ty_field
	test	rax, rax
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_decl_at
	mov	r14d, [rax + AstDecl.node]
	test	r14, r14
	jz	.no
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.b]
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_ty
	mov	r12, rax
	; fall through with the bound's type
  .iface:
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, AstType.a
	call	__chk_ty_field		; the interface DECLARATION
	test	rax, rax
	jz	.no
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_mME]
	call	__chk_ty_member_of
	jmp	.out
  .no:
	xor	eax, eax
  .out:
	return
endp

; __chk_ty_member(w, n) -> rax = the type of a `Member` expression.
proc __chk_ty_member, chkt_wMB, chkt_nMB
	uses	rbx, r12, r13, r14
	locals
		slot chkt_rMB, dq	; the receiver node
		slot chkt_mMB, dq	; the member's name id
		slot chkt_tMB, dq	; the receiver's type
		slot chkt_zMB, dq	; the type declaration, for an associated call
	endl
	mov	rbx, [chkt_wMB]
	mov	r12, [chkt_nMB]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_rMB], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_mMB], rcx
	; shape 3: the receiver is a TYPE name
	mov	rdi, rbx
	mov	rsi, [chkt_rMB]
	call	__chk_ty_typedecl_of
	mov	[chkt_zMB], rax
	test	rax, rax
	jz	.value

	; annotate the receiver `Path` and its `Seg` with the nominal type, so
	; that checker.md section 2.5's "`ty` != 0 on every expression node"
	; holds for a path that denotes a type rather than a value
	mov	rdi, [chkt_zMB]
	call	__chk_ty_is_pre
	test	eax, eax
	jz	.assoc_decl
	mov	rdi, rbx
	mov	rsi, [chkt_zMB]
	and	rsi, CHK_TY_PRE_MASK
	call	chk_ty_prelude_type
	jmp	.assoc_ty
  .assoc_decl:
	mov	rdi, rbx
	mov	rsi, [chkt_zMB]
	call	__chk_ty_decl_type
  .assoc_ty:
	mov	r13, rax
	mov	[chkt_tMB], r13
	mov	rdi, rbx
	mov	rsi, [chkt_rMB]
	mov	rdx, r13
	call	__chk_ty_setty
	mov	rdi, rbx
	mov	rsi, [chkt_rMB]
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r13
	call	__chk_ty_setty
	jmp	.lookup

  .value:
	mov	rdi, rbx
	mov	rsi, [chkt_rMB]
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_rMB]
	call	__chk_ty_settled
	mov	[chkt_tMB], rax

  .lookup:
	; the prelude first: its rows are the only members whose owner has no
	; `AstDecl` to scan (prim.inc's header)
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	mov	rdx, [chkt_mMB]
	call	__chk_ty_pre_member
	test	rax, rax
	jz	.fields
	mov	r13, rax
	; `Member.d` stays 0 and the row goes in the side table -- prim.inc's
	; header records the pass-3 trap that forced the split.
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_ty_setd
	lea	rdi, [rbx + ChkTyWork.wpre]
	mov	rsi, r12
	call	vec_get
	mov	[rax], r13b
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	return

  .fields:
	; THE CLOSED SET. A prelude capability-bearing receiver -- `Scriptor`,
	; `Lector`, `Directorium`, `Lectorium`, `Scriptorium`, a capability atom
	; such as `Christus`, or a reference to one -- has exactly its own prelude
	; rows for members, and `__chk_ty_pre_member` has just answered them. A
	; name it did not answer is EXS-E0305, for the read `s.a` and the call
	; `s.a()` alike, and is NOT looked up in an impl or in pass 1's module-wide
	; hint below: that hint would bind it to any user `interfacies` member of
	; the same name, type the call, and hand the lowering one it traps on --
	; SIGILL, exit 132 (`__chk_ty_closed_recv`'s header). A field name
	; (`a`, `descriptor`), an unknown name and a colliding name are the same
	; case, and it is one rule rather than three.
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	call	__chk_ty_closed_recv
	test	eax, eax
	jnz	.nomember

	; a field of a source struct
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	jne	.methods
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	r13, rax
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.nomember		; unreachable behind the closed set above; a
					; TAGGED id must never reach `__chk_ty_field_of`
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_mMB]
	call	__chk_ty_field_of
	test	rax, rax
	jz	.methods
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_setd
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	mov	eax, [rax + AstDecl.ty]
	test	eax, eax
	jz	.field_err
	; spec §5.2, D2: a field declared `T:o` READS as `T` -- the order is the
	; place's, and this expression is a value. Writes come through here too
	; (stmt.inc's `__chk_ty_lvalue` types its target with `__chk_ty_expr`),
	; so `f.numerus = n` accepts a `u16` by the same line.
	mov	rdi, rbx
	mov	esi, eax
	call	__chk_ty_placeless
	jmp	.out
  .field_err:
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out

  .methods:
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	mov	rdx, [chkt_mMB]
	call	__chk_ty_method
	test	rax, rax
	jnz	.have_m
	; last resort: pass 1's unique module-wide candidate. It is a hint
	; (resolve.inc's header) and it is used only when the receiver's type
	; yielded nothing, so a program with one member of that name in the
	; whole module still checks while an ambiguous one does not.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]
	test	r13, r13
	jz	.nomember
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.nomember
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_MEMBER
	jne	.nomember
	mov	rax, r13
  .have_m:
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, r13
	call	__chk_ty_setd
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	mov	eax, [rax + AstDecl.ty]
	test	eax, eax
	jnz	.out
	mov	rdi, rbx
	call	__chk_ty_err
	jmp	.out

  .nomember:
	; checker.md class E: "member on a type without it". The `Member.d`
	; slot is cleared, because pass 1's candidate was wrong and leaving it
	; would tell Stage 3 a lie.
	mov	rdi, rbx
	mov	rsi, r12
	xor	rdx, rdx
	call	__chk_ty_setd
	mov	rdi, rbx
	mov	rsi, [chkt_tMB]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ERROR
	je	.err_quiet
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
  .err_quiet:
	mov	rdi, rbx
	call	__chk_ty_err
  .out:
	return
endp

; __chk_ty_recv(w, calleenode) -> rax = the receiver node to pass as argument
; 0, or 0 when the call has no implicit receiver.
;
; Spec §8.6 decision 8. A `Member` whose `d` is an `AST_D_MEMBER` or a
; non-associated prelude row takes its receiver first; a FIELD of function
; type, an ASSOCIATED function, and every non-`Member` callee do not.
proc __chk_ty_recv, chkt_wRC, chkt_nRC
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wRC]
	mov	r12, [chkt_nRC]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_MEMBER
	jne	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]
	mov	ecx, [rax + AstNode.a]
	; the prelude side table first: `Member.d` is 0 for a prelude member
	lea	rdi, [rbx + ChkTyWork.wpre]
	mov	rsi, r12
	mov	r12, rcx
	call	vec_get
	movzx	eax, byte [rax]
	test	eax, eax
	jz	.notpre
	mov	rdi, rax
	call	__chk_ty_pre_assoc
	test	eax, eax
	jnz	.no
	mov	rax, r12
	return
  .notpre:
	test	r13, r13
	jz	.no
  .decl:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_MEMBER
	jne	.no
	mov	rax, r12
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_borrowparam(w, argn, pty) -> eax = 1 if parameter type `pty` is a
; borrow that argument `argn` may be bound to, having raised `EXS-E0306` itself
; when it may not; 0 if `pty` is not a borrow at all and the caller should
; compare types the ordinary way.
;
; THE CALL SITE IS IMPLICIT (ADR 0016 decision 3): `imple(b)`, not
; `imple(&mutabilis b)`. An aggregate argument already passes by address with no
; sigil, so requiring one only here would be the language's single exception.
;
; THIS IS AN ACCEPTANCE RULE AND NOT A RETYPING, which is the hardest
; constraint in the milestone and the opposite of what "coerce" suggests. The
; argument node's `ty` stays `T`. If it became the borrow's id, `lwr_expr_arg`
; would see `lwr_ty_scalar = 1` for it and take the scalar path --
; `__lwr_path`'s `.slot` arm would emit a `lwr_load` of a `ptr` out of the
; array's first eight bytes and pass THAT as the argument. A silent miscompile
; with no `rassert` anywhere on the path. The mutation in this milestone's
; commit does exactly that and watches a program produce wrong bytes.
;
; AGGREGATES ONLY (decision 2 of this milestone's plan). `acies` and a
; `structura` are the two kinds an argument already passes as an address, so
; accepting them costs the lowering nothing. A scalar `&mutabilis u64` stays
; uncallable: `&scalar` needs `AST_F_ADDRTAKEN`, which is defined, tested once
; and set by nothing, so it would lower to the value rather than the address
; (ADR 0016's Open section). `textus` is excluded with the other non-aggregates
; -- it is two words and nothing asks for `&textus`. `[OPEN]`
proc __chk_ty_borrowparam, chkt_wBP, chkt_nBP, chkt_tBP
	uses	rbx, r12, r13
	locals
		slot chkt_iBP, dq	; the borrowed-of type
	endl
	mov	rbx, [chkt_wBP]
	mov	r12, [chkt_nBP]
	mov	r13, [chkt_tBP]
	test	r13, r13
	jz	.notborrow
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, r13d
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_BORROW
	jne	.notborrow
	mov	ecx, [rax + AstType.a]
	mov	[chkt_iBP], rcx
	movzx	ecx, byte [rax + AstType.sign]
	push	rcx			; the mutable bit, wanted after the
					; calls below
	; the borrowed-of type must be an aggregate
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_iBP]
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_ACIES
	je	.isagg
	cmp	ecx, AST_TY_STRUCT
	je	.isagg
	pop	rcx
	jmp	.notborrow		; a borrow of something this rule does
					; not cover: let `__chk_ty_same` speak
  .isagg:
	; type the argument, then require it to BE the borrowed-of type. The
	; argument keeps that type; nothing is rewritten.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r12
	call	__chk_ty_settled
	cmp	rax, [chkt_iBP]
	je	.matches
	pop	rcx
	jmp	.notborrow		; the wrong type entirely: `EXS-E0303`
					; from `__chk_ty_same`, as before
  .matches:
	pop	rcx
	test	ecx, ecx
	jz	.ok			; `&T` -- an immutable borrow asks nothing
					; of the argument beyond its type
	; `&mutabilis T` requires a `mutabilis` root (decision 3). `EXS-E0306`
	; and NOT also `EXS-E0303`: one diagnostic, the more specific code, the
	; rule `chk_ty_bitops.asm` states for `EXS-E0305` before `EXS-E0303`.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_mutroot
	test	eax, eax
	jnz	.ok
	mov	rdi, rbx
	mov	rsi, 306
	mov	rdx, r12
	call	__chk_ty_raise
  .ok:
	mov	eax, 1
	return
  .notborrow:
	xor	eax, eax
	return
endp

; __chk_ty_prerow(w, n) -> eax = the `CHK_TY_PRE_*` row `n` names if `n` is a
; prelude member, else 0. The gate on the rule below, and the reason it is a
; gate rather than a property of the type: `&acies<u8, 0>` must mean "any
; extent" ONLY when the prelude wrote it. A user-written parameter of that
; type keeps `__chk_ty_borrowparam`, which will accept nothing, because no
; array literal can produce a zero-extent `acies` (`[0; 0]` is `EXS-E0308`).
; Without this gate the amendment would hand every program unchecked length
; polymorphism, which is not what spec §13's `EXS-E0312` paragraph licenses.
proc __chk_ty_prerow, chkt_wPR, chkt_nPR
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wPR]
	mov	r12, [chkt_nPR]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_MEMBER
	jne	.no
	lea	rdi, [rbx + ChkTyWork.wpre]
	mov	rsi, r12
	call	vec_get
	movzx	eax, byte [rax]
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_bulkparam(w, argn, pty, lenn) -> eax = 1 if `pty` is §4.6's
; length-polymorphic buffer parameter and `argn` has been bound to it (having
; raised whatever it had to raise); 0 if `pty` is not that parameter at all
; and the caller should carry on to `__chk_ty_borrowparam`.
;
; `lenn` is the argument that FOLLOWS the buffer -- the `n` of
; `scribe_octetos(b, n)` -- or 0 when there is none. It is passed in because
; the extent lives on the buffer's type and the length lives on the next
; argument, and `EXS-E0312` is the one place the two meet.
;
; THIS IS `__chk_ty_borrowparam` WITH THE EXTENT COMPARISON REMOVED, and
; nothing else. That routine's `.isagg` requires the argument to BE the
; borrowed-of type, which is exactly what a prelude row cannot ask for: an
; `acies`'s extent is part of its type, so one row would serve one buffer
; size. Here the ELEMENT must match and the extent may be anything. Every
; other rule it applies is applied here too -- ADR 0016's `mutabilis` root
; for a mutable borrow, `EXS-E0306` and not also `EXS-E0303`, and above all
; THE ARGUMENT IS NOT RETYPED. Its `ty` stays `acies<u8, N>`; rewriting it to
; the borrow's id would make `lwr_ty_scalar` true for it and emit a
; `lwr_load` of a `ptr` out of the array's first eight bytes, which is
; `__chk_ty_borrowparam`'s own recorded miscompile.
;
; WHAT IT CANNOT CHECK, said here as well as in §13 because this is where a
; reader will look for it: `n` is related to the buffer's extent by nothing
; in the type system. A literal `n` past the end is `EXS-E0312`; any other
; expression is UNCHECKED and will read or write past the buffer. The fix is
; `octeti` as a real byte view (spec §11), not a cleverer rule here.
proc __chk_ty_bulkparam, chkt_wBK, chkt_nBK, chkt_tBK, chkt_lBK
	uses	rbx, r12, r13, r14
	locals
		slot chkt_iBK, dq	; the borrowed-of `acies<u8, 0>`
		slot chkt_eBK, dq	; its element type
		slot chkt_mBK, dq	; the mutable bit
		slot chkt_aBK, dq	; the argument's own type
	endl
	mov	rbx, [chkt_wBK]
	mov	r12, [chkt_nBK]
	mov	r13, [chkt_tBK]
	test	r13, r13
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, r13d
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_BORROW
	jne	.no
	mov	ecx, [rax + AstType.a]
	mov	[chkt_iBK], rcx
	movzx	ecx, byte [rax + AstType.sign]
	mov	[chkt_mBK], rcx
	; The borrowed-of must be an `acies` OF EXTENT ZERO. That zero is the
	; marker and the only one: `checker/types/prim.inc`'s
	; `__chk_ty_bulkbuf` is the sole thing in the tree that builds it.
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_iBK]
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_ACIES
	jne	.no
	cmp	dword [rax + AstType.width], 0
	jne	.no
	mov	ecx, [rax + AstType.a]
	mov	[chkt_eBK], rcx
	; Type the argument and require an `acies` of the SAME ELEMENT. The
	; extent is free; the element is not, so `acies<u16, 8>` is still
	; `EXS-E0303` from `__chk_ty_same` and not a silently reinterpreted
	; buffer.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r12
	call	__chk_ty_settled
	mov	[chkt_aBK], rax
	test	rax, rax
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_aBK]
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_ACIES
	jne	.no
	mov	ecx, [rax + AstType.a]
	cmp	rcx, [chkt_eBK]
	jne	.no
	mov	r14d, [rax + AstType.width]	; the argument's extent
	; `&mutabilis` wants a `mutabilis` root (ADR 0016 decision 3).
	cmp	qword [chkt_mBK], 0
	je	.len
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_mutroot
	test	eax, eax
	jnz	.len
	mov	rdi, rbx
	mov	rsi, 306
	mov	rdx, r12
	call	__chk_ty_raise
  .len:
	; EXS-E0312: the half of the length that a compiler can check. The
	; diagnostic is at the LENGTH, not at the buffer -- the length is the
	; argument that is wrong, and it is the one the reader must edit.
	cmp	qword [chkt_lBK], 0
	je	.ok
	mov	rdi, rbx
	mov	rsi, [chkt_lBK]
	call	__chk_ty_kind
	cmp	rax, AST_LIT
	jne	.ok			; not a literal: unchecked, by §13
	mov	rdi, rbx
	mov	rsi, [chkt_lBK]
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_LIT_INT
	jne	.ok
	mov	rdi, rbx
	mov	rsi, [chkt_lBK]
	call	chk_ty_litval
	test	rdx, rdx
	jz	.ok			; no value to compare: say nothing
	cmp	rax, r14
	jbe	.ok			; `n == extent` is the whole buffer
	mov	rdi, rbx
	mov	rsi, 312
	mov	rdx, [chkt_lBK]
	call	__chk_ty_raise
  .ok:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_ismutborrow(w, ty) -> eax = 1 if `ty` is `&mutabilis T`.
proc __chk_ty_ismutborrow, chkt_wMB, chkt_tMB
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wMB]
	cmp	qword [chkt_tMB], 0
	je	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_tMB]
	call	ast_type_at
	cmp	byte [rax + AstType.kind], AST_TY_BORROW
	jne	.no
	cmp	byte [rax + AstType.sign], 0
	je	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_isscalar(w, ty) -> eax = 1 if `ty` is a by-value scalar primitive
; (INT, FLOAT, MENSURA). A scalar argument is loaded into a value before the
; call and never aliases the callee's `&mutabilis` writes (issue #23).
proc __chk_ty_isscalar, chkt_wSC, chkt_tSC
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_wSC]
	cmp	qword [chkt_tSC], 0
	je	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	esi, [chkt_tSC]
	call	ast_type_at
	movzx	eax, byte [rax + AstType.kind]
	cmp	eax, AST_TY_INT
	je	.yes
	cmp	eax, AST_TY_FLOAT
	je	.yes
	cmp	eax, AST_TY_MENSURA
	je	.yes
  .no:
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; __chk_ty_sameroot(w, a, b) -> eax = 1 if places `a` and `b` have the same,
; resolved root declaration. The whole of `EXS-E0310`'s reasoning.
proc __chk_ty_sameroot, chkt_wSR, chkt_aSR, chkt_bSR
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wSR]
	mov	rdi, rbx
	mov	rsi, [chkt_aSR]
	call	__chk_ty_rootdecl
	test	eax, eax
	jz	.no
	mov	r12, rax
	mov	rdi, rbx
	mov	rsi, [chkt_bSR]
	call	__chk_ty_rootdecl
	cmp	eax, r12d
	jne	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_call(w, n) -> rax = the result type of a call.
proc __chk_ty_call, chkt_wCL, chkt_nCL
	uses	rbx, r12, r13, r14
	locals
		slot chkt_fCL, dq	; the callee node
		slot chkt_oCL, dq	; the argument list `extra` offset
		slot chkt_cCL, dq	; the WRITTEN argument count
		slot chkt_tCL, dq	; the callee's type
		slot chkt_rCL, dq	; the receiver node, or 0
		slot chkt_pCL, dq	; the parameter count
		slot chkt_eCL, dq	; the parameter list `extra` offset
		slot chkt_iCL, dq
		slot chkt_jCL, dq
		slot chkt_mCL, dq	; the mutable-borrow argument found, or 0
		slot chkt_kCL, dq	; the parameter ordinal of the argument
					; being checked (spec §4.2's `sicut`)
		slot chkt_lCL, dq	; the argument AFTER this one, or 0 --
					; §4.6's bulk buffer needs it, because
					; the extent is on the buffer's type
					; and the length is the next argument
	endl
	mov	rbx, [chkt_wCL]
	mov	r12, [chkt_nCL]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_fCL], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_oCL], rcx
	mov	ecx, [rax + AstNode.c]
	mov	[chkt_cCL], rcx

	mov	rdi, rbx
	mov	rsi, [chkt_fCL]
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_fCL]
	call	__chk_ty_settled
	mov	[chkt_tCL], rax

	mov	rdi, rbx
	mov	rsi, [chkt_fCL]
	call	__chk_ty_recv
	mov	[chkt_rCL], rax

	mov	rdi, rbx
	mov	rsi, [chkt_tCL]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_FN
	je	.isfn
	cmp	rax, AST_TY_ERROR
	je	.quiet
	; checker.md class E: "call of non-function"
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, r12
	call	__chk_ty_raise
  .quiet:
	mov	qword [chkt_iCL], 0
  .q_arg:
	mov	rax, [chkt_iCL]
	cmp	rax, [chkt_cCL]
	jae	.q_done
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oCL]
	add	rsi, [chkt_iCL]
	call	ast_extra_at
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r13
	call	__chk_ty_settled
	inc	qword [chkt_iCL]
	jmp	.q_arg
  .q_done:
	mov	rdi, rbx
	call	__chk_ty_err
	return

  .isfn:
	mov	rdi, rbx
	mov	rsi, [chkt_tCL]
	mov	rdx, AstType.width
	call	__chk_ty_field
	mov	[chkt_pCL], rax
	mov	rdi, rbx
	mov	rsi, [chkt_tCL]
	mov	rdx, AstType.a
	call	__chk_ty_field
	mov	[chkt_eCL], rax

	; ---- arity (spec §8.6, `EXS-E0304`) --------------------------------
	mov	r13, [chkt_cCL]
	cmp	qword [chkt_rCL], 0
	je	.have_n
	inc	r13			; the receiver is argument 0
  .have_n:
	cmp	r13, [chkt_pCL]
	je	.args
	mov	rdi, rbx
	mov	rsi, 304
	mov	rdx, r12
	call	__chk_ty_raise

  ; ---- the arguments -------------------------------------------------------
  ; Every written argument is typed whether or not the arity matched, so that
  ; a call with one argument too many still annotates the ones it does have
  ; (checker.md section 2.5's "`ty` != 0 on every expression node" is a
  ; post-condition of a CLEAN run, but a node left untyped after a diagnostic
  ; is still a node a later dump has to print).
  .args:
	; the receiver, if there is one
	cmp	qword [chkt_rCL], 0
	je	.written
	cmp	qword [chkt_pCL], 0
	je	.written
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_eCL]
	call	ast_extra_at
	mov	r14, rax
	; The receiver is parameter 0 and reaches `__chk_ty_same` rather than
	; `__chk_ty_want`, so it needs the borrow rule of its own or a
	; `&mutabilis` receiver would be compared instead of bound.
	mov	rdi, rbx
	mov	rsi, [chkt_rCL]
	mov	rdx, r14
	call	__chk_ty_borrowparam
	test	eax, eax
	jnz	.written
	; A RECEIVER REACHED THROUGH AN INTERFACE IS NOT COMPARED BY IDENTITY,
	; and there is one cause for both kinds that skip: `__chk_ty_method`'s
	; `.bound:` arm falls through into `.iface:`, so a `T: Trait` receiver
	; and a `dyn Trait` receiver BOTH find the member on the interface
	; declaration -- whose parameter 0 is spelled with the interface's own
	; name, meaning "the implementing type" (spec §8.6 decision 8: there is
	; no `self` and no `Self`). Comparing `T` against `Summable` is comparing
	; a type parameter against the interface that bounds it, which is exactly
	; what checker.md section 2.7 says is CORRECT resolution; it was
	; `EXS-E0303` at the receiver of every generic method call. §14 entry 24's
	; header recorded it as a Stage 2 generic-dispatch gap. Measured.
	;
	; WHAT THIS GIVES UP, said plainly rather than left to be discovered: a
	; MALFORMED interface member -- `combine(self: u32, …)` written inside the
	; `interfacies` -- is no longer caught at the call site, because the call
	; site is no longer where parameter 0's type is judged. It never should
	; have been: the rule is a declaration-site one, and it is owed in
	; `sig.inc`. docs/design/checker.md section 2.7 carries the named non-goal
	; and the design question. No code is invented for it here.
	;
	; `__chk_ty_borrowparam` above is untouched: a `&mutabilis` receiver is
	; BOUND, not compared, and that is a different rule reached first.
	mov	rdi, rbx
	mov	rsi, [chkt_rCL]
	call	__chk_ty_ty
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_PARAM
	je	.written
	cmp	rax, AST_TY_DYN
	je	.written
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	mov	rcx, [chkt_rCL]
	call	__chk_ty_same

  .written:
	mov	qword [chkt_iCL], 0
  .arg:
	mov	rax, [chkt_iCL]
	cmp	rax, [chkt_cCL]
	jae	.alias
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oCL]
	add	rsi, [chkt_iCL]
	call	ast_extra_at
	mov	r13, rax		; the argument node

	; the parameter this argument lands on
	mov	rax, [chkt_iCL]
	cmp	qword [chkt_rCL], 0
	je	.pidx
	inc	rax
  .pidx:
	mov	[chkt_kCL], rax		; the parameter ORDINAL, kept because
					; `sicut` names a parameter positionally
					; (spec §4.2) and the check below needs it
	cmp	rax, [chkt_pCL]
	jae	.arg_untyped
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_eCL]
	add	rsi, rax
	call	ast_extra_at
	mov	r14, rax		; the parameter type id
	; ---- spec §4.6: the bulk pair's length-polymorphic buffer -----------
	; Tried BEFORE the ordinary borrow rule, and only for a prelude
	; callee. `__chk_ty_bulkparam` returns 0 for every parameter that is
	; not `&acies<u8, 0>`, so a prelude call with ordinary parameters
	; falls straight through to the line this block used to be.
	mov	rdi, rbx
	mov	rsi, [chkt_fCL]
	call	__chk_ty_prerow
	test	eax, eax
	jz	.arg_borrow
	; the next WRITTEN argument, which is the length when this is a buffer
	mov	rax, [chkt_iCL]
	inc	rax
	cmp	rax, [chkt_cCL]
	jae	.arg_nolen
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oCL]
	add	rsi, rax
	call	ast_extra_at
	mov	[chkt_lCL], rax
	jmp	.arg_bulk
  .arg_nolen:
	mov	qword [chkt_lCL], 0
  .arg_bulk:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	mov	rcx, [chkt_lCL]
	call	__chk_ty_bulkparam
	test	eax, eax
	jnz	.arg_next
  .arg_borrow:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	call	__chk_ty_borrowparam
	test	eax, eax
	jnz	.arg_next
	; ---- spec §4.2: a `sicut`-named parameter is ROW-POLYMORPHIC ---------
	; checker.md section 2.1 rule 3: *"A parameter named by `sicut f` accepts
	; an argument of any row and substitutes it (spec §4.2, positionally:
	; `RowItem.d` = ordinal); every other parameter's row must be EQUAL."*
	; The second half was built and the first half was not, so §14 entry 10
	; -- `applica`, §4.2's own worked example of a HOF written CORRECTLY --
	; got `EXS-E0303` at `applica(v, nocens)` on top of the `EXS-E0421` its
	; caller has coming. Measured.
	mov	rdi, rbx
	mov	rsi, [chkt_tCL]
	mov	rdx, [chkt_kCL]
	call	__chk_ty_issicut
	test	eax, eax
	jz	.arg_want
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	call	__chk_ty_wantsicut
	jmp	.arg_next
  .arg_want:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	call	__chk_ty_want
	jmp	.arg_next
  .arg_untyped:
	; past the end of the parameter list -- `EXS-E0304` is already raised;
	; type it so that nothing downstream meets a `ty` of 0
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, r13
	call	__chk_ty_settled
  .arg_next:
	inc	qword [chkt_iCL]
	jmp	.arg

	; ---- `EXS-E0310`: two arguments of one call naming one storage ------
	; ADR 0016 decision 5. Today `f(b, b)` with one mutable output is
	; accepted and the callee reads through one name storage it is writing
	; through the other. The rule is SYNTACTIC and CONSERVATIVE: it compares
	; root bindings, and sees neither two offsets into one object nor
	; aliasing through a `refero` or a `*T`. `lowering.md`'s hazard H5 -- the
	; same question for the HIDDEN result pointer, `s = f(s)` -- is untouched
	; and stays `[OPEN]`.
	;
	; ONE diagnostic, not one per pair: the first aliased pair raises and
	; the scan stops. The span is the call, as `EXS-E0304` and `EXS-E0305`
	; use in this proc, because the fault is the call's shape rather than
	; either argument's.
  .alias:
	mov	qword [chkt_iCL], 0
  .al_i:
	mov	rax, [chkt_iCL]
	cmp	rax, [chkt_cCL]
	jae	.result
	; is the parameter this argument lands on a mutable borrow?
	mov	rax, [chkt_iCL]
	cmp	qword [chkt_rCL], 0
	je	.al_pidx
	inc	rax
  .al_pidx:
	cmp	rax, [chkt_pCL]
	jae	.al_next
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_eCL]
	add	rsi, rax
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_ismutborrow
	test	eax, eax
	jz	.al_next
	; argument `i` is a mutable borrow. Compare its root with the receiver's
	; and with every other written argument's.
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oCL]
	add	rsi, [chkt_iCL]
	call	ast_extra_at
	mov	[chkt_mCL], rax
	cmp	qword [chkt_rCL], 0
	je	.al_j0
	mov	rdi, rbx
	mov	rsi, [chkt_mCL]
	mov	rdx, [chkt_rCL]
	call	__chk_ty_sameroot
	test	eax, eax
	jnz	.al_bad
  .al_j0:
	mov	qword [chkt_jCL], 0
  .al_j:
	mov	rax, [chkt_jCL]
	cmp	rax, [chkt_cCL]
	jae	.al_next
	cmp	rax, [chkt_iCL]
	je	.al_jnext
	; Issue #23: if parameter j is a by-value scalar primitive (INT/FLOAT/MENSURA),
	; argument j is loaded before the call and cannot alias the mutable borrow.
	mov	rax, [chkt_jCL]
	cmp	qword [chkt_rCL], 0
	je	.al_jpidx
	inc	rax
  .al_jpidx:
	cmp	rax, [chkt_pCL]
	jae	.al_jchk
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_eCL]
	add	rsi, rax
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_isscalar
	test	eax, eax
	jnz	.al_jnext
  .al_jchk:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oCL]
	add	rsi, [chkt_jCL]
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, [chkt_mCL]
	mov	rdx, rax
	call	__chk_ty_sameroot
	test	eax, eax
	jnz	.al_bad
  .al_jnext:
	inc	qword [chkt_jCL]
	jmp	.al_j
  .al_next:
	inc	qword [chkt_iCL]
	jmp	.al_i
  .al_bad:
	mov	rdi, rbx
	mov	rsi, 310
	mov	rdx, r12
	call	__chk_ty_raise

  .result:
	; `Call.d` -- checker.md section 2.5: the chosen impls of a generic
	; instantiation, in generic-parameter order. Filled only when the callee
	; carries explicit `GenericArgs`; see types.inc's header for what is
	; `[OPEN]` about the rest.
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_callimpls

	mov	rdi, rbx
	mov	rsi, [chkt_tCL]
	call	__chk_ty_resultof
	mov	r13, rax

	; `own[node]` -- typed-ast.md section 2.2: does this expression yield an
	; OWNED reference? A call returning `refero`/`refero_communis` does; the
	; rest of spec §6.3's ownership is Stage 3's (types.inc's header).
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_REF
	je	.owned
	cmp	rax, AST_TY_REFC
	jne	.done
  .owned:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	mov	rdx, 1
	call	ast_own_set
  .done:
	mov	rax, r13
	return
endp

; __chk_ty_callimpls(w, n) -- `Call.d` for a generic instantiation.
;
; checker.md section 2.7: "At an instantiation `total<Left>(a, b)` the checker
; looks up the impl of `Summable` for `Left` in the impl map ... and records the
; impl decl in `Call.d`". `Call.d` is `AST_R_ANY` for exactly this (ast/
; kinds.inc, checker.md finding 4). What is recorded is an `Ast.extra` offset
; holding one impl declaration id per generic parameter, IN GENERIC-PARAMETER
; ORDER (section 2.7's "stable across impls"), so that Stage 3's dictionary
; layout reads a run and not a chain.
;
; ONLY AN EXPLICIT `GenericArgs` LIST IS HANDLED. Inferring `T` from the
; argument types is a unification, which checker.md section 2.3 excludes in as
; many words ("No unification variables"), and spec §7.1 does not say whether
; the arguments may be omitted. `[OPEN]`.
proc __chk_ty_callimpls, chkt_wCI, chkt_nCI
	uses	rbx, r12, r13, r14
	locals
		slot chkt_gCI, dq
		slot chkt_dCI, dq
		slot chkt_mCI, dq
		slot chkt_iCI, dq
	endl
	mov	rbx, [chkt_wCI]
	mov	r12, [chkt_nCI]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.a]		; the callee
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kind
	cmp	rax, AST_PATH
	jne	.out
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_seg0
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, r14
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.b]		; `Seg.b` = `GenericArgs`
	mov	[chkt_gCI], rcx
	test	rcx, rcx
	jz	.out
	mov	r14d, [rax + AstNode.d]		; the callee's declaration
	test	r14, r14
	jz	.out
	mov	rdi, r14
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.out

	; the callee's `Generics` node -- `Fn.c` (ast/kinds.inc)
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r14
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.node]
	test	rcx, rcx
	jz	.out
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.c]
	mov	[chkt_dCI], rcx
	test	rcx, rcx
	jz	.out
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_mCI], rcx			; the generic-parameter list
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_dCI], rcx			; how many

	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	r13, rax
	mov	qword [chkt_iCI], 0
  .gp:
	mov	rax, [chkt_iCI]
	cmp	rax, [chkt_dCI]
	jae	.emit
	; the bound of generic parameter i, and the type argument at i
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_mCI]
	add	rsi, [chkt_iCI]
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.b]		; `GenericParam.b` = the bound
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_ty
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, AstType.a
	call	__chk_ty_field			; the interface declaration
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, [chkt_gCI]
	mov	rdx, [chkt_iCI]
	call	__chk_ty_genarg
	mov	rdi, rbx
	mov	rsi, r14
	mov	rdx, rax
	call	chk_ty_findimpl
	test	rax, rax
	jnz	.push
	; checker.md class N: the interface is not implemented by the type
	mov	rdi, rbx
	mov	rsi, 511
	mov	rdx, r12
	call	__chk_ty_raise
	xor	eax, eax
  .push:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	inc	qword [chkt_iCI]
	jmp	.gp
  .emit:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, r12
	mov	rdx, rax
	call	__chk_ty_setd
  .out:
	return
endp

; __chk_ty_lambda(w, n) -> rax = a lambda's `fn` type.
;
; Spec §8.6 decision 2: parameter types are REQUIRED and the result is
; INFERRED from the first `redde` (checker.md section 2.3), so unlike a
; declared function this cannot be built before its body is typed. The row is
; always inferred too, so the type carries the EMPTY row and pass 3 re-interns
; it (`__chk_row_commit`).
proc __chk_ty_lambda, chkt_wLM, chkt_nLM
	uses	rbx, r12, r13, r14
	locals
		slot chkt_sLM, dq
		slot chkt_bLM, dq
		slot chkt_dLM, dq
		slot chkt_oLM, dq
		slot chkt_pLM, dq
		slot chkt_vR2, dq
		slot chkt_vF2, dq
		slot chkt_vI2, dq
		slot chkt_vN2, dq
		slot chkt_vD2, dq
	endl
	mov	rbx, [chkt_wLM]
	mov	r12, [chkt_nLM]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_sLM], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_bLM], rcx
	mov	ecx, [rax + AstNode.d]
	mov	[chkt_dLM], rcx

	mov	rdi, rbx
	mov	rsi, [chkt_sLM]
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_oLM], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_pLM], rcx
	mov	ecx, [rax + AstNode.c]
	mov	r14, rcx			; the declared result, or 0

	; the parameter types
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	r13, rax
	xor	rcx, rcx
	mov	[chkt_vN2], rcx
  .param:
	mov	rax, [chkt_vN2]
	cmp	rax, [chkt_pLM]
	jae	.result
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oLM]
	add	rsi, [chkt_vN2]
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_param
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	inc	qword [chkt_vN2]
	jmp	.param

  .result:
	; save the enclosing function's state
	mov	eax, [rbx + ChkTyWork.wres]
	mov	[chkt_vR2], rax
	mov	eax, [rbx + ChkTyWork.wfnd]
	mov	[chkt_vF2], rax
	mov	eax, [rbx + ChkTyWork.winfer]
	mov	[chkt_vI2], rax
	mov	eax, [rbx + ChkTyWork.wredd]
	mov	[chkt_vD2], rax

	mov	eax, [chkt_dLM]
	mov	[rbx + ChkTyWork.wfnd], eax
	mov	dword [rbx + ChkTyWork.wredd], 0
	test	r14, r14
	jz	.infer
	mov	rdi, rbx
	mov	rsi, r14
	call	chk_ty_of_node
	mov	[rbx + ChkTyWork.wres], eax
	mov	dword [rbx + ChkTyWork.winfer], 0
	jmp	.body
  .infer:
	mov	dword [rbx + ChkTyWork.wres], 0
	mov	dword [rbx + ChkTyWork.winfer], 1
	mov	dword [rbx + ChkTyWork.winf], 0

  .body:
	mov	rdi, rbx
	mov	rsi, [chkt_bLM]
	call	__chk_ty_stmt

	; the inferred result: the first `redde`'s type, `unit` if there was none
	cmp	dword [rbx + ChkTyWork.winfer], 0
	je	.have_res
	mov	eax, [rbx + ChkTyWork.winf]
	test	eax, eax
	jnz	.set_res
	mov	rdi, rbx
	call	__chk_ty_unit
  .set_res:
	mov	[rbx + ChkTyWork.wres], eax
  .have_res:
	mov	r14d, [rbx + ChkTyWork.wres]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r14
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_emit
	mov	r13, rax

	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, [chkt_pLM]
	call	__chk_ty_fn_empty
	mov	r13, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_dLM]
	mov	rdx, r13
	call	ast_decl_ty
	mov	rdi, rbx
	mov	rsi, [chkt_sLM]
	mov	rdx, r13
	call	__chk_ty_setty

	mov	rax, [chkt_vR2]
	mov	[rbx + ChkTyWork.wres], eax
	mov	rax, [chkt_vF2]
	mov	[rbx + ChkTyWork.wfnd], eax
	mov	rax, [chkt_vI2]
	mov	[rbx + ChkTyWork.winfer], eax
	mov	rax, [chkt_vD2]
	mov	[rbx + ChkTyWork.wredd], eax
	mov	rax, r13
	return
endp

; =============================================================================
; spec §5.2's places and spec §8.6's struct literal (docs/design/wire-codec.md
; D2, D3, D4; `[UNTESTED]` in the spec until tests/unit/chk_ty_structlit.asm,
; chk_ty_transitus.asm and lwr_transitus.asm run)
; =============================================================================

; __chk_ty_placeless(w, t) -> rax = `t` with its BYTE ORDER dropped: `u16` for
; `u16:maior`, `t` itself for anything that is not an ordered integer.
;
; SPEC §5.2, "Byte order belongs to places, not values": a field declared
; `T:o` is a place whose bytes lie in order `o`; a read from it has type `T`
; and a write to it accepts `T`. The declaration keeps `u16:maior` -- that is
; what `EXS-E0321` and the layout rules are stated over, and `sig.inc`'s
; "different ids" stays true of it -- but the EXPRESSION `f.numerus` is typed
; by this routine, so no value in a program ever carries an order. The
; alternative (an explicit `sicut` at every access) is the one D2 rejected.
proc __chk_ty_placeless, chkt_wPL, chkt_tPL
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wPL]
	mov	r12, [chkt_tPL]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_INT
	jne	.same
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.order]
	cmp	ecx, AST_ORD_NATIVUS
	je	.same
	movzx	esi, byte [rax + AstType.sign]
	mov	edx, [rax + AstType.width]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	return
  .same:
	mov	rax, r12
	return
endp

; __chk_ty_wirefield(w, n) -> eax = 1 if expression `n` is a `Member` naming a
; FIELD of a `@transitus` struct. Read after `n` has been typed, when
; `Member.d` is this pass's answer and not pass 1's hint.
proc __chk_ty_wirefield, chkt_wWF, chkt_nWF
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wWF]
	mov	r12, [chkt_nWF]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_MEMBER
	jne	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r12d, [rax + AstNode.d]
	test	r12, r12
	jz	.no
	mov	rdi, r12
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_FIELD
	jne	.no
	mov	esi, [rax + AstDecl.parent]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_TRANSITUS
	jz	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_wirebytes(w, sd) -> rax = the size in BYTES of `@transitus` struct
; declaration `sd`, 0 when it is not one the aggregate cast admits, or -1 when
; its widths do not sum to whole bytes.
;
; SPEC §5.2's CONDITION, CHECKED BY THE CAST ITSELF: "every field of `S` is an
; unsigned integer as just stated -- a condition the cast checks itself
; (`EXS-E0305` when it fails) rather than inheriting from the layout pass,
; because the cast is where a byte pattern becomes a value". So this walks the
; fields and answers 0 at the first that is not an `AST_TY_INT` with
; `AST_SIGN_U` -- a `textus`, a `refero`, a nested struct, an `iN`, a float.
;
; THE SIZE IS THE SUM OF THE DECLARED WIDTHS, because a `@transitus` layout is
; packed with no padding (spec §5.2, "offset = sum of the preceding widths"),
; so it is computed here in pass 2 rather than read from pass 4's
; `Ast.layout`, which does not exist yet when a body is typed
; (checker/checker.inc runs `chk_layout` after `chk_types`). The two cannot
; disagree for a struct that passes the condition: pass 4 lays out exactly
; these widths in exactly this order. A sum that is not a whole number of
; bytes is pass 4's `EXS-E0322` (rule 4); -1 tells the cast to add no second
; diagnostic to that one.
proc __chk_ty_wirebytes, chkt_wWB, chkt_dWB
	uses	rbx, r12, r13, r14
	locals
		slot chkt_nWB, dq
	endl
	mov	rbx, [chkt_wWB]
	mov	r12, [chkt_dWB]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_STRUCT
	jne	.no
	movzx	ecx, byte [rax + AstDecl.flags]
	test	ecx, AST_F_TRANSITUS
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_nWB], rax
	xor	r14, r14			; bits so far
	lea	r13, [r12 + 1]
  .field:
	cmp	r13, [chkt_nWB]
	ja	.sum
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, r12
	jne	.sum				; the struct's range ended
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_FIELD
	jne	.next
	mov	esi, [rax + AstDecl.ty]
	test	esi, esi
	jz	.no
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.kind]
	cmp	ecx, AST_TY_INT
	jne	.no
	movzx	ecx, byte [rax + AstType.sign]
	cmp	ecx, AST_SIGN_U
	jne	.no
	mov	ecx, [rax + AstType.width]
	add	r14, rcx
  .next:
	inc	r13
	jmp	.field
  .sum:
	test	r14, 7
	jnz	.partial
	mov	rax, r14
	shr	rax, 3
	return
  .partial:
	mov	rax, -1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_castagg(w, n, src, dst) -- spec §5.2's one aggregate cast, judged.
; Called for a `Cast` whose source or target type is an aggregate (a struct or
; an `acies`); raises `EXS-E0305` at the `Cast` unless the pair is a
; `@transitus` struct `S` and `acies<u8, N>` with `N` = `S`'s size in bytes,
; in either direction, and `S` meets the field condition. `EXS-E0305` is
; `types.inc`'s existing answer to "are these two types related" for a cast
; (docs/design/wire-codec.md section 4). Everything else aggregate -- two
; structs, the same struct twice, a struct and `acies<u8, N+1>`, a struct
; that is not `@transitus`, `acies<u16, N>` -- is refused: "No other aggregate
; `sicut` exists" (spec §5.2).
proc __chk_ty_castagg, chkt_wCA, chkt_nCA, chkt_sCA, chkt_tCA
	uses	rbx, r12, r13, r14
	locals
	endl
	mov	rbx, [chkt_wCA]
	; which side is the struct
	mov	rdi, rbx
	mov	rsi, [chkt_sCA]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	jne	.srcnot
	mov	r12, [chkt_sCA]			; the struct
	mov	r13, [chkt_tCA]			; the byte view
	jmp	.pair
  .srcnot:
	mov	r12, [chkt_tCA]
	mov	r13, [chkt_sCA]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	jne	.bad
  .pair:
	; the other side: `acies` of `u8` (`AST_TY_INT`, unsigned, eight bits,
	; no order), host placement
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_kindof
	cmp	rax, AST_TY_ACIES
	jne	.bad
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_type_at
	movzx	ecx, byte [rax + AstType.place]
	cmp	ecx, AST_PLACE_HOST
	jne	.bad
	mov	r14d, [rax + AstType.width]	; N
	mov	r13d, [rax + AstType.a]		; the element type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	cmp	rax, r13
	jne	.bad
	; the struct: `@transitus`, every field an unsigned integer, N bytes
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	call	ast_type_at
	mov	r12d, [rax + AstType.a]		; its declaration
	mov	rdi, r12
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.bad				; the prelude's `Scriptor`
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_wirebytes
	test	rax, rax
	jz	.bad
	cmp	rax, -1
	je	.out				; pass 4's EXS-E0322, not ours
	cmp	rax, r14
	jne	.bad
  .out:
	return
  .bad:
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, [chkt_nCA]
	call	__chk_ty_raise
	return
endp

; __chk_ty_castrel(w, n, src, dst) -- the cast that is NOT an aggregate cast,
; judged. `EXS-E0305` at the `Cast` unless one of these holds:
;
;   1. both types are NUMERIC SCALARS -- an integer, a float or `mensura`
;      (spec §5.2, §5.4). Whether two such types are related further than that
;      is checker.md class E and still `[OPEN]`; this routine changes nothing
;      there;
;   2. the two types are the SAME type id: a cast that converts nothing mints
;      nothing;
;   3. the target is `dyn`: a trait-object cast's verdict is pass 3's
;      `EXS-E0510` and nothing else (the dispatch's own comment);
;   4. the source is a PENDING literal (`src` = 0) and the target is one of 1:
;      the literal has no type yet and is an integer or a float by class.
;
; EVERYTHING ELSE IS REFUSED, and the list of what that covers is the point:
; a reference `&T`, `refero<T>` or `refc<T>` reinterpreted as another pointee
; (`&d sicut &archivum` took a `Directorium` and handed back the raw atom, and
; `sub archivum = *p` then bound it); an integer made into a reference or a
; reference into an integer; a capability atom made from, or made into, any
; other type (spec §4.1 rule 1: "No literal, no cast, no default"); a function
; type re-cast to another function type, which is the one way to take a row
; OFF a value (`g sicut functio(u8) -> u8` where `g` draws `archivum`); a sum
; carrying a `Directorium` re-cast to a sum that does not; a raw pointer `*T`.
; A WHITELIST ON PURPOSE: a type kind added later is refused until someone
; decides what a cast to or from it means, not accepted until someone notices.
;
; `Crudum` (spec §4.6: "raw pointers, unchecked casts, manual lifetimes") would
; license an unchecked reinterpret, and nothing implements that yet: this
; refuses outright, with or without the atom. `[OPEN]` -- when it is built, the
; gate belongs HERE and must still refuse a cast whose source or target is a
; capability atom or a capability-bearing type, which `Crudum` does not need.
proc __chk_ty_castrel, chkt_wCR, chkt_nCR, chkt_sCR, chkt_tCR
	uses	rbx, r13
	locals
	endl
	mov	rbx, [chkt_wCR]
	; the target's kind: `dyn` is pass 3's, a numeric scalar is r13 = 1
	xor	r13d, r13d
	mov	rdi, rbx
	mov	rsi, [chkt_tCR]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_DYN
	je	.out
	cmp	rax, AST_TY_INT
	je	.tnum
	cmp	rax, AST_TY_FLOAT
	je	.tnum
	cmp	rax, AST_TY_MENSURA
	jne	.tother
  .tnum:
	mov	r13d, 1
  .tother:
	mov	rax, [chkt_sCR]
	test	rax, rax
	jz	.pending
	cmp	rax, [chkt_tCR]
	je	.out				; the same type: converts nothing
	test	r13d, r13d
	jz	.bad
	mov	rdi, rbx
	mov	rsi, [chkt_sCR]
	call	__chk_ty_kindof
	cmp	rax, AST_TY_INT
	je	.out
	cmp	rax, AST_TY_FLOAT
	je	.out
	cmp	rax, AST_TY_MENSURA
	je	.out
	jmp	.bad
  .pending:
	test	r13d, r13d
	jnz	.out
  .bad:
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, [chkt_nCR]
	call	__chk_ty_raise
  .out:
	return
endp

; __chk_ty_isplace(w, n) -> eax = 1 if expression `n` names a PLACE that
; assignment may write through: a `Path`, a dereference, or a `Member` /
; `Index` whose base is itself such a place. Anything else at the root -- a
; call, a literal, a cast -- is a value, and `EXS-E0306`: spec §5.2's
; "`(f sicut acies<u8, 17>)[0] = 1` is `EXS-E0306`, a non-lvalue target",
; which the lvalue check could not see while it looked at the target node
; alone (stmt.inc's `__chk_ty_lvalue`).
proc __chk_ty_isplace, chkt_wIP, chkt_nIP
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wIP]
	mov	r12, [chkt_nIP]
  .walk:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_kind
	cmp	rax, AST_PATH
	je	.yes
	cmp	rax, AST_MEMBER
	je	.down
	cmp	rax, AST_INDEX
	je	.down
	cmp	rax, AST_UNARY
	jne	.no
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	movzx	ecx, word [rax + AstNode.aux]
	cmp	ecx, AST_U_DEREF
	je	.yes
	jmp	.no
  .down:
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	r12d, [rax + AstNode.a]
	jmp	.walk
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_structlit(w, n) -> rax = the type of a `StructLit` (spec §8.6).
;
; THE PATH MUST NAME A `structura` -- `EXS-E0305` at the path otherwise
; (wire-codec.md D3: "a `Path` that resolves to something that is not a
; `structura`"). Judged on pass 1's resolution BEFORE the path is typed as a
; type: a function or a binding name reaching `chk_ty_of_node` would be
; `EXS-E0309` ("not a type"), which is true and is not the rule this
; construct states. An unresolved name is typed anyway, so it gets the one
; `EXS-E0301` every other type position gives it.
;
; THEN EVERY INITIALISER, IN SOURCE ORDER: a name the struct does not declare
; is `EXS-E0301` at that initialiser; a name already given is `EXS-E0302`; a
; known name's value is typed AGAINST THE FIELD'S TYPE WITHOUT ITS ORDER (D2)
; -- so `numerus: 0x1234` gives the literal `u16` -- and `FieldInit.d` records
; the field for the lowering, which stores in declaration order. Last, a
; field no initialiser named is `EXS-E0304`, ONCE per literal at the literal:
; the diagnostic cannot name the field (§8.3's text is the code's), so one per
; missing field would be several identical lines. Missing fields are never
; zero-filled (spec §8.6).
;
; Once the path has failed, the initialisers are still typed -- against the
; error type, which accepts anything, so a literal among them does not add an
; `EXS-E0308` to the one diagnostic that matters.
proc __chk_ty_structlit, chkt_wSL, chkt_nSL
	uses	rbx, r12, r13, r14
	locals
		slot chkt_aSL, dq	; the TyPath (or whatever stands there)
		slot chkt_oSL, dq	; the FieldInit list
		slot chkt_cSL, dq	; its count
		slot chkt_tSL, dq	; the literal's type
		slot chkt_dSL, dq	; the struct's declaration
		slot chkt_iSL, dq
		slot chkt_fSL, dq	; the current FieldInit
		slot chkt_vSL, dq	; its value
		slot chkt_mSL, dq	; its name
		slot chkt_kSL, dq	; the field matched
		slot chkt_zSL, dq
	endl
	mov	rbx, [chkt_wSL]
	mov	r12, [chkt_nSL]
	mov	rdi, rbx
	mov	rsi, r12
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_aSL], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_oSL], rcx
	mov	ecx, [rax + AstNode.c]
	mov	[chkt_cSL], rcx

	; ---- the path --------------------------------------------------------
	mov	rdi, rbx
	mov	rsi, [chkt_aSL]
	call	__chk_ty_kind
	cmp	rax, AST_TYPATH
	jne	.notpath
	mov	rdi, rbx
	mov	rsi, [chkt_aSL]
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]		; the `Path`
	mov	rdi, rbx
	mov	rsi, rcx
	call	__chk_ty_seg0
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	r13d, [rax + AstNode.d]		; pass 1's declaration, or 0
	test	r13, r13
	jz	.astype
	mov	rdi, r13
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.astype				; `Scriptor`: refused below
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_STRUCT
	je	.astype
	cmp	ecx, AST_D_TYPUS
	je	.astype				; transparent: judged on what it names
	; a function, a binding, an interface, an atom ...
	mov	rdi, rbx
	call	__chk_ty_err
	mov	rdi, rbx
	mov	rsi, [chkt_aSL]
	mov	rdx, rax
	call	__chk_ty_setty
	jmp	.e0305
  .astype:
	mov	rdi, rbx
	mov	rsi, [chkt_aSL]
	call	chk_ty_of_node
	mov	[chkt_tSL], rax
	cmp	rax, 1
	je	.failed				; already diagnosed (E0301)
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_kindof
	cmp	rax, AST_TY_STRUCT
	jne	.e0305
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_tSL]
	call	ast_type_at
	mov	ecx, [rax + AstType.a]
	mov	[chkt_dSL], rcx
	mov	rdi, rcx
	call	__chk_ty_is_pre
	test	eax, eax
	jnz	.e0305				; the prelude's `Scriptor` has no
						; declared fields to name
	jmp	.inits
  .notpath:
	; `a.B { ... }` -- the parser admits the suffix after `. IDENT`, and the
	; operand is then a `Member`. Nothing in this language gives a name a
	; namespace (sig.inc's `__chk_ty_path_type`: a multi-segment type path
	; names nothing), so it is not a `structura`.
	mov	rdi, rbx
	mov	rsi, [chkt_aSL]
	call	__chk_ty_expr
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, [chkt_aSL]
	call	__chk_ty_settled
  .e0305:
	mov	rdi, rbx
	mov	rsi, 305
	mov	rdx, [chkt_aSL]
	call	__chk_ty_raise
  .failed:
	; type every value against the error type, then answer it
	mov	qword [chkt_iSL], 0
  .f_loop:
	mov	rax, [chkt_iSL]
	cmp	rax, [chkt_cSL]
	jae	.f_done
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oSL]
	add	rsi, [chkt_iSL]
	call	ast_extra_at
	mov	[chkt_fSL], rax
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_vSL], rcx
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r14, rax
	mov	rdi, rbx
	mov	rsi, [chkt_vSL]
	mov	rdx, r14
	call	__chk_ty_want
	mov	rdi, rbx
	mov	rsi, [chkt_fSL]
	mov	rdx, r14
	call	__chk_ty_setty
	inc	qword [chkt_iSL]
	jmp	.f_loop
  .f_done:
	mov	rdi, rbx
	call	__chk_ty_err
	return

	; ---- the initialisers, in source order ---------------------------------
  .inits:
	mov	qword [chkt_iSL], 0
  .i_loop:
	mov	rax, [chkt_iSL]
	cmp	rax, [chkt_cSL]
	jae	.i_done
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oSL]
	add	rsi, [chkt_iSL]
	call	ast_extra_at
	mov	[chkt_fSL], rax
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	mov	[chkt_mSL], rcx
	mov	ecx, [rax + AstNode.b]
	mov	[chkt_vSL], rcx
	mov	rdi, rbx
	mov	rsi, [chkt_dSL]
	mov	rdx, [chkt_mSL]
	call	__chk_ty_field_of
	mov	[chkt_kSL], rax
	test	rax, rax
	jnz	.known
	; EXS-E0301: the name does not resolve in the struct's scope
	mov	rdi, rbx
	mov	rsi, 301
	mov	rdx, [chkt_fSL]
	call	__chk_ty_raise
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r14, rax
	jmp	.value
  .known:
	; EXS-E0302: the same name earlier in this literal
	xor	r13, r13
  .dup:
	cmp	r13, [chkt_iSL]
	jae	.nodup
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oSL]
	add	rsi, r13
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.a]
	cmp	rcx, [chkt_mSL]
	je	.isdup
	inc	r13
	jmp	.dup
  .isdup:
	mov	rdi, rbx
	mov	rsi, 302
	mov	rdx, [chkt_fSL]
	call	__chk_ty_raise
  .nodup:
	mov	rdi, rbx
	mov	rsi, [chkt_fSL]
	mov	rdx, [chkt_kSL]
	call	__chk_ty_setd
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_kSL]
	call	ast_decl_at
	mov	esi, [rax + AstDecl.ty]
	test	esi, esi
	jnz	.fty
	mov	rdi, rbx
	call	__chk_ty_err
	mov	r14, rax
	jmp	.value
  .fty:
	mov	rdi, rbx
	call	__chk_ty_placeless
	mov	r14, rax
  .value:
	mov	rdi, rbx
	mov	rsi, [chkt_vSL]
	mov	rdx, r14
	call	__chk_ty_want
	mov	rdi, rbx
	mov	rsi, [chkt_fSL]
	mov	rdx, r14
	call	__chk_ty_setty
	inc	qword [chkt_iSL]
	jmp	.i_loop
  .i_done:

	; ---- every field named? ------------------------------------------------
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	[chkt_zSL], rax
	mov	r13, [chkt_dSL]
	inc	r13
  .m_field:
	cmp	r13, [chkt_zSL]
	ja	.m_done
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_decl_at
	mov	ecx, [rax + AstDecl.parent]
	cmp	rcx, [chkt_dSL]
	jne	.m_done
	movzx	ecx, byte [rax + AstDecl.kind]
	cmp	ecx, AST_D_FIELD
	jne	.m_next
	xor	r14, r14
  .m_find:
	cmp	r14, [chkt_cSL]
	jae	.missing
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_oSL]
	add	rsi, r14
	call	ast_extra_at
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_node
	mov	ecx, [rax + AstNode.d]
	cmp	rcx, r13
	je	.m_next
	inc	r14
	jmp	.m_find
  .missing:
	mov	rdi, rbx
	mov	rsi, 304
	mov	rdx, r12
	call	__chk_ty_raise
	jmp	.m_done
  .m_next:
	inc	r13
	jmp	.m_field
  .m_done:
	mov	rax, [chkt_tSL]
	return
endp

