; compiler/x86_64/checker/types/prim.inc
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
; PASS 2, PART 1 -- THE PRIMITIVE TABLE, THE PRELUDE TABLE, AND TYPE-EXPRESSION
; INTERNING. `docs/design/checker.md` section 2.2's pass 2, finding 14:
;
;	"Raising `E0301` in type position would report every `i32` in every
;	 program, so pass 1 leaves a type-position miss silent and PASS 2 OWNS
;	 THE PRIMITIVE TABLE (its `int`/`float`/`textus` kinds ARE that table)."
;
; THE HEAD OF THIS MODULE'S CHAIN. `checker/verify.inc` states the pass chain
; -- resolve <- types <- rows <- lexicon <- verify. This file is where `types`
; joins it: it includes the PREVIOUS LINK (`../resolve/resolve.inc`) and
; nothing else from `checker/`, so the graph stays a chain and never a diamond
; (fasmg has one flat namespace; a `struct` or `proc` processed twice by two
; paths fails on the second). `rows/rowdefs.inc`'s `include` line moved from
; `../resolve/resolve.inc` to `../types/types.inc` in the same change, exactly
; as its own header instructed.
;
; It also includes `../../prelude/interface.inc`, which is PART A CONSTANTS
; ONLY unless the includer defines `EXS_IFACE_EMIT_DECLS` (that file's own
; header). Nothing else in the tree includes it, so this is not a second path
; to anything; and because `ast/kinds.inc` has been processed by the time it
; arrives, its `if defined AST_D_FN` block fires and cross-checks the two
; copies of the declaration kinds and the atom ordinals for free.
;
; =============================================================================
; 1. THE PRIMITIVE TABLE -- what a type-position name means when nothing
;    declares it
; =============================================================================
;
; `u1`-`u64` never reach here: spec §8.6 makes `u` + admitted digits a
; `BitType`, the parser builds `AST_TYBIT` with the width in `aux`, and `u12`
; does not parse at all (`EXS-E0201`, cst/parse.inc). Everything else in spec
; §5.1's and §5.2's vocabulary parses as `TyPath -> Path -> Seg` and NOTHING in
; this repository declares it, so a spelling is all there is to go on:
;
;	i1..i8 i16 i24 i32 i40 i48 i56 i64   `int`, sign = i, width = N
;	f32 f64                              `float`
;	mensura                              `mensura`, width = --hospes's pointer bits
;	textus octeti scalares grapha        four distinct kinds (spec §5.1)
;	unit                                 `unit`
;	refero<T> refero_communis<T>         `ref` / `refc` (spec §6.4)
;	eventus<T>                           `eventus` -- UNREACHABLE from
;	                                     source: the prelude's `typus
;	                                     eventus<T, E>` is a declaration and
;	                                     is found first (sum-types.md D5)
;	acies<T, N>                          `acies`, lane count in the type (spec §5.4)
;
; THE SIGNED WIDTHS MIRROR §5.2'S UNSIGNED ONES, and that is a decision, not a
; reading. §8.6's `BitType` rule is written for `u` alone; §5.2's four bit-width
; rules are written for `uN`; nothing in the spec enumerates the signed widths
; at all, and typed-ast.md section 2.5 says only "`uN` `iN`, 1 <= N <= 64". Two
; choices were available -- admit every width 1..64, or admit exactly the set
; §5.2 rule 2 admits -- and the second is taken, because admitting `i12` while
; `u12` "does not parse" would make the two halves of one table disagree for
; no stated reason. `i12` is therefore an unknown type NAME and gets `EXS-E0301`
; here rather than `EXS-E0201` at the parser: a difference in code and in
; column that is recorded as a finding rather than smoothed over.
;
; `octetus` IS DELIBERATELY ABSENT. Spec §5.3's own example writes
; `functio strlen(s: *octetus) -> mensura`, and no section of the spec defines
; `octetus` as a type -- §5.1 defines `octeti`, the plural view. Guessing that
; it means `u8` would put a type in the language that nothing declares and no
; section names; the gap is reported instead, and a program that writes
; `*octetus` gets `EXS-E0301` at the segment, which is the honest answer.
;
; =============================================================================
; 2. THE PRELUDE TABLE -- the representation, and why the tag
; =============================================================================
;
; `docs/design/runtime.md` 2.2 and spec §12: the prelude's names are
; "pre-seeded declarations in a scope OUTSIDE the module", which a module's own
; declaration SHADOWS rather than colliding with. `prelude/interface.inc` part
; B serializes eleven of them and says its serialization "is the checker agent's
; to accept or replace". It is ACCEPTED as the source of the facts (part A's
; offsets and part B's row order) and REPLACED as the storage: this file
; carries its own name pool and builds real `Ast.types` entries, because a
; `Decl` record in a second table would need a second set of accessors for
; every consumer.
;
; **THE REPRESENTATION IS A TAGGED `d` ON A `Seg`/`Path`, AND A SIDE TABLE ON A
; `Member`.** `Seg.d` and `Path.d` hold `CHK_TY_PRELUDE or k`, where `k` is the
; 1-based row index of `prelude/interface.inc` part B (`EXS_IFACE_D_* + 1`).
; `Member.d` holds **0** and `ChkTyWork.wpre[node]` holds `k`.
;
; THE SPLIT IS NOT A PREFERENCE; IT WAS MEASURED. `Member.d` began as a tagged
; value too, and `examples/initium.exsc` then trapped inside PASS 3:
; `__chk_row_contrib`'s `.named` arm (checker/rows/compute.inc, the line after
; `cmp ecx, AST_MEMBER`) reads a CALLEE's `d` and hands it straight to
; `ast_decl_at`, whose bounds `rassert` fired on `0x80000004` for
; `m.ambitus()`. That path is one of the five compute.inc's own header marks
; `[UNTESTED]`, and it is a defect this pass FOUND rather than caused -- but
; the fix is one line in another agent's file (test bit 31 before the
; dereference and fall to `.indirect`), so what is done HERE is to keep
; `Member.d` at 0, which sends that arm to `.indirect`, where it reads the
; member's TYPE and gets the same answer through the row in the `fn` type. The
; defect and its one-line fix are in the report; when it lands, `Member.d` can
; carry the tag and this side table can go.
;
; WHY NOT PUSH `AstDecl` RECORDS. Because `ast_verify`'s "the atoms are the
; last eleven declarations" must survive, and `ast_cap_base` (ast/build.inc) is
; a BOUNDS CHECK on exactly that -- `decls.len - 11 + 1`, kind-checked -- not a
; scan. Eight declarations appended after Stage 1 move the atoms off the end
; and `ast_cap_base` answers 0, which silently turns every capability lookup,
; every row item and the whole of pass 3 into a no-op. Appending a second copy
; of the eleven atoms after them does not help either: pass 1's `RowItem.d` and
; `Sub.d` already name the FIRST copy, and `__chk_row_masks` computes an atom's
; bit as `id - ast_cap_base(tree)`, which would then go negative and trap. So
; the atoms stay last and a prelude reference is tagged.
;
; WHY BIT 31 IS FREE. The same argument resolve.inc's `CHK_MEMB_AMBIG` makes:
; `Ast.decls` cannot reach 2^31 entries in a 16 MiB arena (`AST_ARENA_HINT`,
; ast/node.inc) -- one `AstDecl` is 32 bytes, so 2^31 of them is 64 GiB.
;
; WHAT THIS COSTS ELSEWHERE, stated exactly rather than left to be found:
;
;   - `chk_verify`'s `__chk_v_path` asserts that a filled `d` names a
;     declaration that exists. One line was added there -- `btr r13, 31`,
;     immediately after the `jz .unresolved` -- which drops the tag and leaves
;     the row index, a number in 1..11 that is always <= `ast_decl_count` (the
;     eleven atoms alone make the count >= 11). A one-segment `Path`'s
;     `rassert r14 eq r13` still compares two TAGGED values and is unaffected,
;     because it runs before that line. That edit is outside this agent's tree
;     and is reported.
;   - `chk_prelude_lookup` (resolve.inc) is the hook pass 1 left; its body now
;     forwards to `chk_ty_prelude_lookup` below. Also outside this tree, also
;     reported. WITHOUT IT, `Scriptor.ad_exitum(a)` in `examples/initium.exsc`
;     is `EXS-E0301` raised by PASS 1, and no amount of work in pass 2 can
;     retract a diagnostic another pass already buffered.
;   - Anything that dereferences a `Seg.d`/`Path.d`/`Member.d` must test bit 31
;     FIRST. Inside this module that is `__chk_ty_is_pre`. Pass 3 does not read
;     those slots (compute.inc's use-list header: "Re-scanning `Path` nodes
;     would double-count every draw"), which is why nothing there changed.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md §5.1, §5.2, §5.3, §5.4, §5.5, §6.4,
; §8.6 (the `Type` grammar), §9.5 (`mensura` is `--hospes`'s), §12 (the prelude
; scope), §13; docs/design/checker.md sections 2.2, 2.4, 2.5, 2.6, finding 14;
; docs/design/runtime.md 2.2-2.5; docs/design/typed-ast.md section 2.5.
; -----------------------------------------------------------------------------

include '../resolve/resolve.inc'
include '../../prelude/interface.inc'

; ---- the prelude tag -------------------------------------------------------
CHK_TY_PRELUDE	= 0x80000000
CHK_TY_PRE_MASK	= 0x7FFFFFFF

; 1-based row indices into `prelude/interface.inc` part B, so that a tagged
; `d` is `CHK_TY_PRELUDE or CHK_TY_PRE_*`. Written as that file's own
; constants plus one rather than as literals: if a row is ever inserted there,
; this file follows without an edit.
CHK_TY_PRE_SCRIPTOR	= EXS_IFACE_D_SCRIPTOR + 1
CHK_TY_PRE_SCR_A	= EXS_IFACE_D_SCRIPTOR_A + 1
CHK_TY_PRE_SCR_FD	= EXS_IFACE_D_SCRIPTOR_DESCRIPTOR + 1
CHK_TY_PRE_AMBITUS	= EXS_IFACE_D_CHRISTUS_AMBITUS + 1
CHK_TY_PRE_AD_EXITUM	= EXS_IFACE_D_AD_EXITUM + 1
CHK_TY_PRE_SCRIBE	= EXS_IFACE_D_SCRIBE + 1
CHK_TY_PRE_ALLOC	= EXS_IFACE_D_ALLOC_NOVUM + 1
CHK_TY_PRE_SCRIBE_OCT	= EXS_IFACE_D_SCRIBE_OCTETUM + 1
CHK_TY_PRE_LECTOR	= EXS_IFACE_D_LECTOR + 1
CHK_TY_PRE_AB_INTROITU	= EXS_IFACE_D_AB_INTROITU + 1
CHK_TY_PRE_LEGE_OCT	= EXS_IFACE_D_LEGE_OCTETO + 1
; ADR 0017 stage 2 -- `archivum` beneath a root
CHK_TY_PRE_DIRECTORIUM	= EXS_IFACE_D_DIRECTORIUM + 1
CHK_TY_PRE_ARCHIVUM	= EXS_IFACE_D_CHRISTUS_ARCHIVUM + 1
CHK_TY_PRE_AD_RADICEM	= EXS_IFACE_D_AD_RADICEM + 1
CHK_TY_PRE_INFRA	= EXS_IFACE_D_INFRA + 1
CHK_TY_PRE_LEGE_EX	= EXS_IFACE_D_LEGE_EX + 1
CHK_TY_PRE_CREA		= EXS_IFACE_D_CREA + 1
CHK_TY_PRE_LECTORIUM	= EXS_IFACE_D_LECTORIUM + 1
CHK_TY_PRE_EXLEGE_OCT	= EXS_IFACE_D_EXLEGE_OCTETO + 1
CHK_TY_PRE_SCRIPTORIUM	= EXS_IFACE_D_SCRIPTORIUM + 1
CHK_TY_PRE_INSCRIBE	= EXS_IFACE_D_INSCRIBE + 1
CHK_TY_PRE_INSCRIBE_OCT	= EXS_IFACE_D_INSCRIBE_OCTETO + 1
CHK_TY_PRE_SCRIBE_OCTS	= EXS_IFACE_D_SCRIBE_OCTETOS + 1
CHK_TY_PRE_LEGE_OCTS	= EXS_IFACE_D_LEGE_OCTETOS + 1
CHK_TY_PRE_HOROLOGIUM_ATOM = EXS_IFACE_D_CHRISTUS_HOROLOGIUM + 1
CHK_TY_PRE_HOROLOGIUM	= EXS_IFACE_D_HOROLOGIUM + 1
CHK_TY_PRE_MONOTONICUM	= EXS_IFACE_D_MONOTONICUM + 1
CHK_TY_PRE_NUNC_NS	= EXS_IFACE_D_NUNC_NS + 1
CHK_TY_PRE_DORMI_NS	= EXS_IFACE_D_DORMI_NS + 1
CHK_TY_PRE_HOROLOGIUM_MURALE = EXS_IFACE_D_HOROLOGIUM_MURALE + 1
CHK_TY_PRE_MURALE	= EXS_IFACE_D_MURALE + 1
CHK_TY_PRE_EPOCHA_NS	= EXS_IFACE_D_EPOCHA_NS + 1
CHK_TY_PRE_FORTUNA	= EXS_IFACE_D_CHRISTUS_FORTUNA + 1
CHK_TY_PRE_IMPLE_OCTS	= EXS_IFACE_D_IMPLE_OCTETOS + 1
CHK_TY_PRE_ALEA_U64	= EXS_IFACE_D_ALEA_U64 + 1
CHK_TY_PRE_ALEA_U32	= EXS_IFACE_D_ALEA_U32 + 1
; ADR 0023 -- native IPv4 networking (`rete`)
CHK_TY_PRE_RETE		= EXS_IFACE_D_CHRISTUS_RETE + 1
CHK_TY_PRE_AUSCULTATOR	= EXS_IFACE_D_AUSCULTATOR + 1
CHK_TY_PRE_AUSCULTA	= EXS_IFACE_D_AUSCULTA + 1
CHK_TY_PRE_AUSC_PORTUS	= EXS_IFACE_D_AUSC_PORTUS + 1
CHK_TY_PRE_ACCIPE	= EXS_IFACE_D_ACCIPE + 1
CHK_TY_PRE_AUSC_PARATUS	= EXS_IFACE_D_AUSC_PARATUS + 1
CHK_TY_PRE_AUSC_CLAUDE	= EXS_IFACE_D_AUSC_CLAUDE + 1
CHK_TY_PRE_CONNEXIO	= EXS_IFACE_D_CONNEXIO + 1
CHK_TY_PRE_CONNECTE	= EXS_IFACE_D_CONNECTE + 1
CHK_TY_PRE_MITTE	= EXS_IFACE_D_MITTE + 1
CHK_TY_PRE_RECIPE	= EXS_IFACE_D_RECIPE + 1
CHK_TY_PRE_CONN_PARATUS	= EXS_IFACE_D_CONN_PARATUS + 1
CHK_TY_PRE_CONN_CLAUDE	= EXS_IFACE_D_CONN_CLAUDE + 1
CHK_TY_PRE_DATAGRAMMA	= EXS_IFACE_D_DATAGRAMMA + 1
CHK_TY_PRE_LIGA		= EXS_IFACE_D_LIGA + 1
CHK_TY_PRE_DATA_PORTUS	= EXS_IFACE_D_DATA_PORTUS + 1
CHK_TY_PRE_MITTE_AD	= EXS_IFACE_D_MITTE_AD + 1
CHK_TY_PRE_RECIPE_EX	= EXS_IFACE_D_RECIPE_EX + 1
CHK_TY_PRE_DATA_PARATUS	= EXS_IFACE_D_DATA_PARATUS + 1
CHK_TY_PRE_DATA_CLAUDE	= EXS_IFACE_D_DATA_CLAUDE + 1
; ADR 0027 -- Filum threading, atomics, futex mutex, and epoll/eventfd2 reactor
CHK_TY_PRE_FILUM	= EXS_IFACE_D_CHRISTUS_FILUM + 1
CHK_TY_PRE_OPERARIUS	= EXS_IFACE_D_OPERARIUS + 1
CHK_TY_PRE_PARERE	= EXS_IFACE_D_OPERARIUS_PARERE + 1
CHK_TY_PRE_IUNGE	= EXS_IFACE_D_OPERARIUS_IUNGE + 1
CHK_TY_PRE_ATOMICUS	= EXS_IFACE_D_ATOMICUS + 1
CHK_TY_PRE_CREA_ATM	= EXS_IFACE_D_ATOMICUS_CREA + 1
CHK_TY_PRE_CLAVIS_ATM	= EXS_IFACE_D_ATOMICUS_CLAVIS + 1
CHK_TY_PRE_APERI_ATM	= EXS_IFACE_D_ATOMICUS_APERI + 1
CHK_TY_PRE_LEGE_ATM	= EXS_IFACE_D_ATOMICUS_LEGE + 1
CHK_TY_PRE_PONE_ATM	= EXS_IFACE_D_ATOMICUS_PONE + 1
CHK_TY_PRE_ADDE_ATM	= EXS_IFACE_D_ATOMICUS_ADDE + 1
CHK_TY_PRE_COMMUTA_ATM	= EXS_IFACE_D_ATOMICUS_COMMUTA + 1
CHK_TY_PRE_LIBERA_ATM	= EXS_IFACE_D_ATOMICUS_LIBERA + 1
CHK_TY_PRE_CLAUSTRUM	= EXS_IFACE_D_CLAUSTRUM + 1
CHK_TY_PRE_CREA_CLS	= EXS_IFACE_D_CLAUSTRUM_CREA + 1
CHK_TY_PRE_CLAVIS_CLS	= EXS_IFACE_D_CLAUSTRUM_CLAVIS + 1
CHK_TY_PRE_APERI_CLS	= EXS_IFACE_D_CLAUSTRUM_APERI + 1
CHK_TY_PRE_OBSERA	= EXS_IFACE_D_CLAUSTRUM_OBSERA + 1
CHK_TY_PRE_RESERA	= EXS_IFACE_D_CLAUSTRUM_RESERA + 1
CHK_TY_PRE_LIBERA_CLS	= EXS_IFACE_D_CLAUSTRUM_LIBERA + 1
CHK_TY_PRE_SIGNUM	= EXS_IFACE_D_SIGNUM + 1
CHK_TY_PRE_CREA_SIG	= EXS_IFACE_D_SIGNUM_CREA + 1
CHK_TY_PRE_CLAVIS_SIG	= EXS_IFACE_D_SIGNUM_CLAVIS + 1
CHK_TY_PRE_APERI_SIG	= EXS_IFACE_D_SIGNUM_APERI + 1
CHK_TY_PRE_SIGNA	= EXS_IFACE_D_SIGNUM_SIGNA + 1
CHK_TY_PRE_HAURI	= EXS_IFACE_D_SIGNUM_HAURI + 1
CHK_TY_PRE_CLAUDE_SIG	= EXS_IFACE_D_SIGNUM_CLAUDE + 1
CHK_TY_PRE_REACTOR	= EXS_IFACE_D_REACTOR + 1
CHK_TY_PRE_CREA_RCT	= EXS_IFACE_D_REACTOR_CREA + 1
CHK_TY_PRE_INSCRIBE_SIG	= EXS_IFACE_D_REACTOR_INSCRIBE + 1
CHK_TY_PRE_EXIME_SIG	= EXS_IFACE_D_REACTOR_EXIME + 1
CHK_TY_PRE_EXPECTA	= EXS_IFACE_D_REACTOR_EXPECTA + 1
CHK_TY_PRE_CLAUDE_RCT	= EXS_IFACE_D_REACTOR_CLAUDE + 1
CHK_TY_PRE_COUNT	= EXS_IFACE_DECL_COUNT

; ---- the §5.1 TEXT-VIEW rows, which `prelude/interface.inc` DOES NOT HAVE ----
; Spec §5.1's `t.octeti().numerus()` and `"I".plica_unicode()` are methods on
; types that have no `AstDecl` and no `Impl` -- `textus` and its views are
; `AstType` KINDS (ast/kinds.inc), so `__chk_ty_method`'s impl scan has nothing
; to scan and every such call was `EXS-E0305`, "operation not defined on the
; type". docs/design/checker.md section 2.6 said these were "resolved as every
; method is -- through impls"; they cannot be.
;
; THEY ARE ROWS 12..15 OF THIS FILE'S POOL AND OF NOTHING ELSE, and that
; asymmetry is the point to notice before adding another. Rows 1..11 are
; `prelude/interface.inc` part B's, index-for-index (`EXS_IFACE_D_* + 1`), and
; three other tables are keyed on that correspondence:
;
;   * `checker/rows/compute.inc`'s `chk_row_pre_marks` -- one byte per part-B
;     row, `assert $ - chk_row_pre_marks = CHK_TY_PRE_COUNT`, read ONLY by
;     `__chk_row_tyatoms`'s `.pre` arm and only for an `AST_TY_STRUCT` whose
;     `a` carries the prelude tag. No row below ever becomes a struct's `a`
;     (all four are `fn` types), so that arm cannot see 12..15 and its
;     `rassert rsi le CHK_TY_PRE_COUNT` stays true;
;   * `lower/expr.inc`'s `__lwr_pre_decl`, same bound, reached only after
;     `__lwr_pre_row` has FOUND a name in `exsrt_iface_nomina` -- which these
;     four are not in, so it answers 0 and the lowering refuses the call by
;     name before any bound is tested (that file says so at the site);
;   * `__chk_ty_pre_is_type`, which answers "not a type" for every member row
;     and needs no edit.
;
; So `CHK_TY_PRE_COUNT` keeps meaning "part B's row count" and is NOT the pool
; length. `CHK_TY_PRE_NAMES_LEN` is the pool's extent and is what every lookup
; passes. A row that needs a part-B record -- a symbol, an IR signature,
; anything the lowering must EMIT rather than refuse -- belongs in
; `prelude/interface.inc` instead, and then here as row 12 with everything
; shifted; these four are checker-only by construction, because §5.1's text
; operations have no implementation anywhere in this tree.
CHK_TY_PRE_PLICA_UNI	= CHK_TY_PRE_COUNT + 1
CHK_TY_PRE_PLICA_SERM	= CHK_TY_PRE_COUNT + 2
CHK_TY_PRE_OCTETI	= CHK_TY_PRE_COUNT + 3
CHK_TY_PRE_NUMERUS	= CHK_TY_PRE_COUNT + 4
CHK_TY_PRE_F32_RADIX	= CHK_TY_PRE_COUNT + 5
CHK_TY_PRE_F32_ABS	= CHK_TY_PRE_COUNT + 6
CHK_TY_PRE_F32_MIN	= CHK_TY_PRE_COUNT + 7
CHK_TY_PRE_F32_MAX	= CHK_TY_PRE_COUNT + 8
CHK_TY_PRE_F32_PAVIMENTUM	= CHK_TY_PRE_COUNT + 9
CHK_TY_PRE_F32_TECTUM	= CHK_TY_PRE_COUNT + 10
CHK_TY_PRE_F32_TRUNCA	= CHK_TY_PRE_COUNT + 11
CHK_TY_PRE_F32_OCTETI_U32	= CHK_TY_PRE_COUNT + 12
CHK_TY_PRE_F64_OCTETI_U64	= CHK_TY_PRE_COUNT + 13
CHK_TY_PRE_U32_AD_F32	= CHK_TY_PRE_COUNT + 14
CHK_TY_PRE_U64_AD_F64	= CHK_TY_PRE_COUNT + 15
CHK_TY_PRE_F32_CLAMPA	= CHK_TY_PRE_COUNT + 16
CHK_TY_PRE_F32_FMA	= CHK_TY_PRE_COUNT + 17
CHK_TY_PRE_F32_SINUS	= CHK_TY_PRE_COUNT + 18
CHK_TY_PRE_F32_COSINUS	= CHK_TY_PRE_COUNT + 19
CHK_TY_PRE_F32_ATAN2	= CHK_TY_PRE_COUNT + 20
CHK_TY_PRE_F32_EXP	= CHK_TY_PRE_COUNT + 21
CHK_TY_PRE_F32_LN	= CHK_TY_PRE_COUNT + 22
; Synthetic rows for f64 shared method names (mapped by __chk_ty_pre_member)
CHK_TY_PRE_F64_RADIX	= CHK_TY_PRE_COUNT + 23
CHK_TY_PRE_F64_ABS	= CHK_TY_PRE_COUNT + 24
CHK_TY_PRE_F64_MIN	= CHK_TY_PRE_COUNT + 25
CHK_TY_PRE_F64_MAX	= CHK_TY_PRE_COUNT + 26
CHK_TY_PRE_F64_PAVIMENTUM	= CHK_TY_PRE_COUNT + 27
CHK_TY_PRE_F64_TECTUM	= CHK_TY_PRE_COUNT + 28
CHK_TY_PRE_F64_TRUNCA	= CHK_TY_PRE_COUNT + 29
CHK_TY_PRE_F64_CLAMPA	= CHK_TY_PRE_COUNT + 30
CHK_TY_PRE_F64_FMA	= CHK_TY_PRE_COUNT + 31
CHK_TY_PRE_F64_SINUS	= CHK_TY_PRE_COUNT + 32
CHK_TY_PRE_F64_COSINUS	= CHK_TY_PRE_COUNT + 33
CHK_TY_PRE_F64_ATAN2	= CHK_TY_PRE_COUNT + 34
CHK_TY_PRE_F64_EXP	= CHK_TY_PRE_COUNT + 35
CHK_TY_PRE_F64_LN	= CHK_TY_PRE_COUNT + 36

; ---- primitive pool indices ------------------------------------------------
CHK_TY_P_MENSURA	= 1
CHK_TY_P_TEXTUS		= 2
CHK_TY_P_OCTETI		= 3
CHK_TY_P_SCALARES	= 4
CHK_TY_P_GRAPHA		= 5
CHK_TY_P_UNIT		= 6
CHK_TY_P_F32		= 7
CHK_TY_P_F64		= 8
CHK_TY_P_REFERO		= 9
CHK_TY_P_REFC		= 10
CHK_TY_P_EVENTUS	= 11
CHK_TY_P_ACIES		= 12

; ---- the alias-resolution state, one byte per declaration ------------------
CHK_TY_A_NEW	= 0
CHK_TY_A_BUSY	= 1	; a `typus` currently being resolved -- a cycle
CHK_TY_A_DONE	= 2

; ---- definite assignment, one byte per declaration (spec §13's `E0307`) ----
; `CHK_TY_D_SET` is also what a REPORTED violation is left as, so that one
; uninitialised binding read three times is one diagnostic and not three.
CHK_TY_D_SET	= 0	; assigned, initialised, or not a binding at all
CHK_TY_D_UNSET	= 1	; declared with an annotation and no initializer

CHK_TY_IMPL_BUCKETS = 64

; ---- how deep a `TySuffix` chain or an alias chain may go ------------------
; Both are bounded rather than trusted: spec §8.6's `Type ::= ... (':' IDENT |
; 'apud' IDENT)*` admits any number of suffixes, and a `typus` chain is only
; acyclic because this pass checks it.
CHK_TY_DEPTH_MAX = 32

; =============================================================================
; the working state
; =============================================================================
; Allocated from `ChkCtx.arena` (the checker's scratch), exactly as
; `ChkRowWork` is, and for the same reason: `ChkCtx` is `checker-resolve`'s
; record and a pass does not grow another agent's struct to hold its own
; bookkeeping.
struct ChkTyWork
	field wcx,    dq	; -> ChkCtx
	field wtre,   dq	; -> Ast
	field wres,   dd	; the enclosing function's RESULT type id, 0 outside one
	field wfnd,   dd	; the enclosing `Fn`/`Lambda` DECLARATION, 0 at module level
	field wredd,  dd	; 1 if any `redde` was seen in the current body
	field wloop,  dd	; loop nesting depth (spec §8.5: `rumpe`/`perge`)
	field wcon,   dd	; nesting depth of loops CARRYING a `contrahe` (§5.4)
	field wext,   dd	; 1 while inside an `externus` signature (`EXS-E0520`)
	field wpb,    dd	; --hospes pointer width in bits; `mensura` needs it
	field wdep,   dd	; alias / suffix recursion depth
	field wnpar,  dd	; the enclosing `Sig`'s parameter count, for `sicut f`
	field wsigp,  dd	; that `Sig`'s parameter list `extra` offset
	field wnint,  dd	; the interner's live id count, for the bounds guard
	field winfer, dd	; 1 while a lambda's result type is being INFERRED
	field winf,   dd	; the type of that lambda's first `redde`
	field wnear,  dd	; 1 while the NEAREST enclosing loop is one CARRYING
				; a `contrahe`, else 0 (§5.4/§8.5, `EXS-E0342`). A
				; `rumpe` targets the nearest loop and nothing else
				; (§8.6 has no labelled form), so this -- and not
				; `wcon`, which counts EVERY enclosing reduction --
				; is "does this `rumpe` exit a reduction". It is
				; also the field that keeps the `Map` and the three
				; `Vec`s below on an eight-byte boundary: 14 dwords
				; after two qwords, and `map_init`/`vec_init` write
				; qwords on a struct that is byte-packed
				; (macros/struct.inc inserts nothing)
	wimpl  Map		; 8 key bytes (iface decl, target type id) -> impl decl
	field wikey,  dq	; stable key block for the map above
	field wikn,   dq	; the next free 8-byte key slot in it
	wast   Vec		; db per declaration -- CHK_TY_A_*
	wdef   Vec		; db per declaration -- CHK_TY_D_*, definite assignment
	wpre   Vec		; db per NODE -- the prelude row a `Member` resolved
				; to, 0 for every other node. See below.
end struct
; 16 + 14*4 + 32 + 16 + 3*40 = 240. Asserted rather than assumed, the way
; every other record in `checker/` is (resolve.inc's `ChkFrame`, `ChkDiag`,
; `ChkUse`; rows/rowdefs.inc's `ChkRowItem`).
assert sizeof.ChkTyWork = 240

; ---- the primitive name pool ----------------------------------------------
; `db LEN, 'name'` runs in pool-index order, walked by `ast_name_id`
; (ast/node.inc). A pool and a linear scan, for ast/kinds.inc's reason: twelve
; entries is nothing, and a scan is the only lookup whose order cannot depend
; on a hash (CLAUDE.md, "Determinism is not optional").
;
; Between two `proc` bodies and never fallen into -- the placement
; diag/render.inc, ast/kinds.inc and resolve.inc all use.
chk_ty_prim_names:
	db 7,'mensura'
	db 6,'textus'
	db 6,'octeti'
	db 8,'scalares'
	db 6,'grapha'
	db 4,'unit'
	db 3,'f32'
	db 3,'f64'
	db 6,'refero'
	db 15,'refero_communis'
	db 7,'eventus'
	db 5,'acies'
CHK_TY_PRIM_NAMES_LEN = $ - chk_ty_prim_names

; ---- the prelude name pool -------------------------------------------------
; ROWS 1..22 ARE IN THE SAME ORDER AS `prelude/interface.inc` PART B's rows, so
; the pool index IS `EXS_IFACE_D_* + 1` and a tagged `d` needs no second table
; to print. That correspondence is asserted, not assumed: `CHK_TY_PRE_INSCRIBE_OCT`
; is part B's last row and 22 is its count. Rows 12..22 are ADR 0017's,
; inserted here as this header always said a part-B row must be -- after
; part B's last, before the four below, which shifted by eleven.
;
; ROWS 23..26 ARE THIS FILE'S ALONE -- spec §5.1's text operations, which part B
; has no record of. The `CHK_TY_PRE_*` block above says in full why they are
; here and not there, and which three bounds that leaves intact.
chk_ty_pre_names:
	db 8,'Scriptor'
	db 1,'a'
	db 10,'descriptor'
	db 7,'ambitus'
	db 9,'ad_exitum'
	db 6,'scribe'
	db 5,'alloc'
	db 13,'scribe_octeto'
	db 6,'Lector'
	db 11,'ab_introitu'
	db 11,'lege_octeto'
	db 11,'Directorium'
	db 8,'archivum'
	db 10,'ad_radicem'
	db 5,'infra'
	db 7,'lege_ex'
	db 4,'crea'
	db 9,'Lectorium'
	db 13,'exlege_octeto'
	db 11,'Scriptorium'
	db 8,'inscribe'
	db 15,'inscribe_octeto'
	db 14,'scribe_octetos'
	db 12,'lege_octetos'
	db 10,'horologium'
	db 10,'Horologium'
	db 11,'monotonicum'
	db 7,'nunc_ns'
	db 8,'dormi_ns'
	db 16,'HorologiumMurale'
	db 6,'murale'
	db 9,'epocha_ns'
	db 7,'fortuna'
	db 13,'imple_octetos'
	db 8,'alea_u64'
	db 8,'alea_u32'
	db 4,'rete'
	db 11,'Auscultator'
	db 8,'ausculta'
	db 6,'portus'
	db 6,'accipe'
	db 7,'paratus'
	db 6,'claude'
	db 8,'Connexio'
	db 8,'connecte'
	db 5,'mitte'
	db 6,'recipe'
	db 7,'paratus'
	db 6,'claude'
	db 10,'Datagramma'
	db 4,'liga'
	db 6,'portus'
	db 8,'mitte_ad'
	db 9,'recipe_ex'
	db 7,'paratus'
	db 6,'claude'
	db 5,'filum'
	db 9,'Operarius'
	db 6,'parere'
	db 5,'iunge'
	db 8,'Atomicus'
	db 13,'crea_atomicum'
	db 14,'clavis_atomici'
	db 14,'aperi_atomicum'
	db 13,'lege_atomicum'
	db 13,'pone_atomicum'
	db 13,'adde_atomicum'
	db 16,'commuta_atomicum'
	db 15,'libera_atomicum'
	db 9,'Claustrum'
	db 14,'crea_claustrum'
	db 15,'clavis_claustri'
	db 15,'aperi_claustrum'
	db 6,'obsera'
	db 6,'resera'
	db 16,'libera_claustrum'
	db 6,'Signum'
	db 11,'crea_signum'
	db 12,'clavis_signi'
	db 12,'aperi_signum'
	db 5,'signa'
	db 5,'hauri'
	db 13,'claude_signum'
	db 7,'Reactor'
	db 14,'crea_reactorem'
	db 15,'inscribe_signum'
	db 12,'exime_signum'
	db 7,'expecta'
	db 16,'claude_reactorem'
	db 13,'plica_unicode'
	db 13,'plica_sermone'
	db 6,'octeti'
	db 7,'numerus'
	db 5,'radix'
	db 3,'abs'
	db 3,'min'
	db 3,'max'
	db 10,'pavimentum'
	db 6,'tectum'
	db 6,'trunca'
	db 10,'octeti_u32'
	db 10,'octeti_u64'
	db 6,'ad_f32'
	db 6,'ad_f64'
	db 6,'clampa'
	db 3,'fma'
	db 5,'sinus'
	db 7,'cosinus'
	db 5,'atan2'
	db 3,'exp'
	db 2,'ln'
CHK_TY_PRE_NAMES_LEN = $ - chk_ty_pre_names
assert CHK_TY_PRE_ALLOC = 7
assert CHK_TY_PRE_SCRIBE_OCT = 8
assert CHK_TY_PRE_LEGE_OCT = 11
assert CHK_TY_PRE_INSCRIBE_OCT = 22
assert CHK_TY_PRE_SCRIBE_OCTS = 23
assert CHK_TY_PRE_LEGE_OCTS = 24
assert CHK_TY_PRE_EPOCHA_NS = 32
assert CHK_TY_PRE_FORTUNA = 33
assert CHK_TY_PRE_IMPLE_OCTS = 34
assert CHK_TY_PRE_ALEA_U64 = 35
assert CHK_TY_PRE_ALEA_U32 = 36
assert CHK_TY_PRE_CLAUDE_RCT = 89
assert CHK_TY_PRE_COUNT = 89
assert CHK_TY_PRE_NUMERUS = 93

; `arborea` and `ordinata` -- spec §5.4's two reduction shapes, §8.6's
; `['forma' IDENT [INT]]`. Not keywords (lexer/keywords.inc does not know
; them); the shape is an `IDENT` and this is the table that gives it meaning.
chk_ty_forma_names:
	db 8,'ordinata'
	db 7,'arborea'
CHK_TY_FORMA_NAMES_LEN = $ - chk_ty_forma_names
CHK_TY_FORMA_ORDINATA	= 1
CHK_TY_FORMA_ARBOREA	= 2

; =============================================================================
; construction
; =============================================================================

; chk_ty_work_init(w, cx) -- fill a `ChkTyWork` the caller has allocated from
; `ChkCtx.arena`.
proc chk_ty_work_init, chkt_w, chkt_cx
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_w]
	mov	r12, [chkt_cx]
	mov	[rbx + ChkTyWork.wcx], r12
	mov	rax, [r12 + ChkCtx.tree]
	mov	[rbx + ChkTyWork.wtre], rax
	mov	dword [rbx + ChkTyWork.wres], 0
	mov	dword [rbx + ChkTyWork.wfnd], 0
	mov	dword [rbx + ChkTyWork.wredd], 0
	mov	dword [rbx + ChkTyWork.wloop], 0
	mov	dword [rbx + ChkTyWork.wcon], 0
	mov	dword [rbx + ChkTyWork.wext], 0
	mov	dword [rbx + ChkTyWork.wdep], 0
	mov	dword [rbx + ChkTyWork.wnpar], 0
	mov	dword [rbx + ChkTyWork.wsigp], 0
	mov	dword [rbx + ChkTyWork.winfer], 0
	mov	dword [rbx + ChkTyWork.winf], 0
	mov	dword [rbx + ChkTyWork.wnear], 0
	mov	eax, [r12 + ChkCtx.ptrbits]
	mov	[rbx + ChkTyWork.wpb], eax

	; the interner's live id count -- see `__chk_ty_bytes`
	xor	eax, eax
	mov	rcx, [rbx + ChkTyWork.wtre]
	mov	rcx, [rcx + Ast.names]
	test	rcx, rcx
	jz	.no_names
	mov	rcx, [rcx + Interner.map]
	mov	rcx, [rcx + Map.entries]
	mov	rax, [rcx + Vec.len]
  .no_names:
	mov	[rbx + ChkTyWork.wnint], eax

	; the impl map: (interface declaration, target type id) -> impl decl
	mov	r13, [r12 + ChkCtx.arena]
	lea	rdi, [rbx + ChkTyWork.wimpl]
	mov	rsi, r13
	mov	rdx, CHK_TY_IMPL_BUCKETS
	call	map_init
	; stable keys: `rt/map.inc` BORROWS a key and never copies it, so a key
	; may not live in a `Vec` that `vec_push` can move -- one flat
	; allocation, eight bytes per declaration, never grown. The same fix
	; ast/types.inc made for its type keys and resolve.inc for `ChkCtx.keys`.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	inc	rax
	shl	rax, 3
	mov	rdi, r13
	mov	rsi, rax
	call	arena_alloc
	mov	[rbx + ChkTyWork.wikey], rax
	mov	[rbx + ChkTyWork.wikn], rax

	; one alias-resolution state byte per declaration, 1-based
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_decl_count
	mov	r12, rax
	inc	r12
	lea	rdi, [rbx + ChkTyWork.wast]
	mov	rsi, r13
	mov	rdx, 1
	mov	rcx, r12
	call	vec_init
	mov	[rbx + ChkTyWork.wast.len], r12
	mov	rdi, [rbx + ChkTyWork.wast.data]
	mov	rcx, r12
	xor	eax, eax
	cld
	rep	stosb

	; and one definite-assignment state byte, same shape
	lea	rdi, [rbx + ChkTyWork.wdef]
	mov	rsi, r13
	mov	rdx, 1
	mov	rcx, r12
	call	vec_init
	mov	[rbx + ChkTyWork.wdef.len], r12
	mov	rdi, [rbx + ChkTyWork.wdef.data]
	mov	rcx, r12
	xor	eax, eax
	cld
	rep	stosb

	; one byte per NODE for the prelude-member side table
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_node_count
	mov	r12, rax
	inc	r12
	lea	rdi, [rbx + ChkTyWork.wpre]
	mov	rsi, r13
	mov	rdx, 1
	mov	rcx, r12
	call	vec_init
	mov	[rbx + ChkTyWork.wpre.len], r12
	mov	rdi, [rbx + ChkTyWork.wpre.data]
	mov	rcx, r12
	xor	eax, eax
	cld
	rep	stosb
	return
endp

; =============================================================================
; small accessors
; =============================================================================

; __chk_ty_node(w, n) -> rax = a pointer to node `n`. Valid until the next push
; on `Ast.nodes`, which nothing in pass 2 does.
proc __chk_ty_node, chkt_w2, chkt_n2
	locals
	endl
	mov	rdi, [chkt_w2]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rsi, [chkt_n2]
	call	ast_node_at
	return
endp

; __chk_ty_kind(w, n) -> rax = node `n`'s kind, 0 for node 0.
proc __chk_ty_kind, chkt_w3, chkt_n3
	locals
	endl
	cmp	qword [chkt_n3], 0
	je	.none
	mov	rdi, [chkt_w3]
	mov	rsi, [chkt_n3]
	call	__chk_ty_node
	movzx	eax, word [rax + AstNode.kind]
	return
  .none:
	xor	eax, eax
	return
endp

; __chk_ty_setty(w, n, ty) -- annotate node `n`. Node 0 is a no-op, which is
; what makes every optional-child call site one line instead of three.
proc __chk_ty_setty, chkt_w4, chkt_n4, chkt_t4
	locals
	endl
	cmp	qword [chkt_n4], 0
	je	.out
	mov	rdi, [chkt_w4]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rsi, [chkt_n4]
	mov	rdx, [chkt_t4]
	call	ast_node_ty
  .out:
	return
endp

; __chk_ty_ty(w, n) -> rax = node `n`'s type id, 0 for node 0.
proc __chk_ty_ty, chkt_w5, chkt_n5
	locals
	endl
	cmp	qword [chkt_n5], 0
	je	.none
	mov	rdi, [chkt_w5]
	mov	rsi, [chkt_n5]
	call	__chk_ty_node
	mov	eax, [rax + AstNode.ty]
	return
  .none:
	xor	eax, eax
	return
endp

; __chk_ty_setd(w, n, d) -- write node `n`'s declaration slot. `ast_node_cd`
; writes `c` AND `d`, and `c` is a live operand on `Seg`, `Member` and `Path`,
; so this writes the one slot directly.
proc __chk_ty_setd, chkt_w6, chkt_n6, chkt_d6
	locals
	endl
	cmp	qword [chkt_n6], 0
	je	.out
	mov	rdi, [chkt_w6]
	mov	rsi, [chkt_n6]
	call	__chk_ty_node
	mov	ecx, [chkt_d6]
	mov	[rax + AstNode.d], ecx
  .out:
	return
endp

; __chk_ty_is_pre(d) -> eax = 1 if `d` is a TAGGED prelude reference.
; EVERY dereference of a `Seg.d` / `Path.d` / `Member.d` in this module goes
; through this first -- see this file's header.
proc __chk_ty_is_pre, chkt_d7
	locals
	endl
	mov	rax, [chkt_d7]
	test	rax, rax
	jz	.no
	mov	rcx, CHK_TY_PRELUDE
	test	rax, rcx
	jz	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_pre_is_type(k) -> eax = 1 if 1-based prelude row `k` names a TYPE
; -- a row `prelude/interface.inc` gives `EXS_IFACE_K_STRUCT`. Two today,
; `Scriptor` and `Lector`, and every reader that used to compare against
; `CHK_TY_PRE_SCRIPTOR` alone asks this instead: module-scope lookup (below),
; type position (sig.inc), expression position (types.inc) and an associated
; call's receiver (member.inc). A third prelude struct is then one line here
; and one row there, which is what "generalised" has to mean for a table the
; compiler cannot read at runtime (it holds part A's constants only --
; compute.inc's `chk_row_pre_marks` header states that bargain in full).
proc __chk_ty_pre_is_type, chkt_kpt
	locals
	endl
	mov	rax, [chkt_kpt]
	cmp	rax, CHK_TY_PRE_SCRIPTOR
	je	.yes
	cmp	rax, CHK_TY_PRE_LECTOR
	je	.yes
	cmp	rax, CHK_TY_PRE_DIRECTORIUM
	je	.yes
	cmp	rax, CHK_TY_PRE_LECTORIUM
	je	.yes
	cmp	rax, CHK_TY_PRE_SCRIPTORIUM
	je	.yes
	cmp	rax, CHK_TY_PRE_HOROLOGIUM
	je	.yes
	cmp	rax, CHK_TY_PRE_HOROLOGIUM_MURALE
	je	.yes
	cmp	rax, CHK_TY_PRE_AUSCULTATOR
	je	.yes
	cmp	rax, CHK_TY_PRE_CONNEXIO
	je	.yes
	cmp	rax, CHK_TY_PRE_DATAGRAMMA
	je	.yes
	cmp	rax, CHK_TY_PRE_OPERARIUS
	je	.yes
	cmp	rax, CHK_TY_PRE_ATOMICUS
	je	.yes
	cmp	rax, CHK_TY_PRE_CLAUSTRUM
	je	.yes
	cmp	rax, CHK_TY_PRE_SIGNUM
	je	.yes
	cmp	rax, CHK_TY_PRE_REACTOR
	je	.yes
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; __chk_ty_raise(w, code, n) -> rax = the buffered `ChkDiag`, so a caller may
; attach a note or a related span. Every diagnostic this pass raises goes
; through `chk_raise` with `CHK_P_TYPES`, so that `chk_flush` can put the
; whole checker's output in checker.md section 4's order -- pass number first,
; node index second. Nothing here writes to a descriptor, formats a message,
; or names a code in English (spec §8.3: tools match codes).
proc __chk_ty_raise, chkt_w8, chkt_c8, chkt_n8
	locals
	endl
	mov	rdi, [chkt_w8]
	mov	rdi, [rdi + ChkTyWork.wcx]
	mov	rsi, CHK_P_TYPES
	mov	rdx, [chkt_c8]
	mov	rcx, [chkt_n8]
	call	chk_raise
	return
endp

; __chk_ty_bytes(w, nameid) -> rax = the interned bytes, rdx = the length;
; rdx = 0 when the id names nothing.
;
; THE BOUNDS TEST IS NOT DEFENSIVE PROGRAMMING, it is what keeps checker.md
; section 6's testing strategy usable. `intern_bytes` `rassert`s an id past
; the last one assigned, and that is right for the compiler -- a bad id from
; `exsc`'s own code is a contract violation. But section 6 says "hand-built
; trees through `ast/load.inc` make every pass testable without a parser", and
; a hand-written dump carries whatever name ids its author wrote while the
; fixture's interner holds only what the fixture interned. Answering "no
; bytes" for such an id degrades to `EXS-E0301` at that segment, which is a
; visible, diagnosable outcome; trapping would make five existing `chk_*`
; fixtures die at `ud2` the moment this pass was wired in.
proc __chk_ty_bytes, chkt_w9, chkt_nm9
	uses	rbx
	locals
	endl
	mov	rbx, [chkt_w9]
	mov	rax, [chkt_nm9]
	test	rax, rax
	jz	.none
	mov	ecx, [rbx + ChkTyWork.wnint]
	cmp	rax, rcx
	ja	.none
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rdi, [rdi + Ast.names]
	test	rdi, rdi
	jz	.none
	mov	rsi, rax
	call	intern_bytes
	return
  .none:
	xor	eax, eax
	xor	edx, edx
	return
endp

; =============================================================================
; the tables
; =============================================================================

; __chk_ty_width_ok(w) -> eax = 1 for one of spec §5.2 rule 2's admitted bit
; widths. The same set `cst/parse.inc`'s `__cst_width_ok` admits for `uN`,
; applied to `iN` -- see this file's header for why the two halves are one set.
proc __chk_ty_width_ok, chkt_wd
	locals
	endl
	mov	ecx, [chkt_wd]
	cmp	ecx, 8
	jbe	.small
	cmp	ecx, 64
	ja	.no
	test	ecx, 7
	jnz	.no
	mov	eax, 1
	return
  .small:
	xor	eax, eax
	test	ecx, ecx
	jz	.no
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_signed(w, nameid) -> eax = the width of `iN`, 0 if the spelling is
; not `i` followed by an admitted width. Reads the shape only; admissibility
; is `__chk_ty_width_ok`, so that `i12` is recognised as a signed integer
; spelling and REJECTED rather than silently read as an ordinary path name.
; At most three digits: `i4294967296` needs no more precision than "not one of
; them" (cst/parse.inc's `__cst_bitwidth` makes the same call for `u`).
proc __chk_ty_signed, chkt_wa, chkt_nma
	uses	rbx, r12, r13, r14
	locals
	endl
	mov	rdi, [chkt_wa]
	mov	rsi, [chkt_nma]
	call	__chk_ty_bytes
	mov	rbx, rax
	mov	r12, rdx
	cmp	r12, 2
	jb	.no
	cmp	r12, 4
	ja	.no
	cmp	byte [rbx], 'i'
	jne	.no
	xor	r13d, r13d
	mov	r14d, 1
  .digit:
	cmp	r14, r12
	jae	.done
	movzx	eax, byte [rbx + r14]
	cmp	al, '0'
	jb	.no
	cmp	al, '9'
	ja	.no
	sub	eax, '0'
	imul	r13d, r13d, 10
	add	r13d, eax
	inc	r14
	jmp	.digit
  .done:
	mov	edi, r13d
	call	__chk_ty_width_ok
	test	eax, eax
	jz	.no
	mov	eax, r13d
	return
  .no:
	xor	eax, eax
	return
endp

; __chk_ty_pool(w, nameid, pool, poollen) -> rax = the 1-based pool index, or 0.
proc __chk_ty_pool, chkt_wb, chkt_nmb, chkt_pl, chkt_pn
	uses	rbx, r12
	locals
	endl
	mov	rdi, [chkt_wb]
	mov	rsi, [chkt_nmb]
	call	__chk_ty_bytes
	mov	rbx, rax
	mov	r12, rdx
	test	r12, r12
	jz	.no
	mov	rdi, [chkt_pl]
	mov	rsi, [chkt_pn]
	mov	rdx, rbx
	mov	rcx, r12
	call	ast_name_id
	return
  .no:
	xor	eax, eax
	return
endp

; chk_ty_prelude_lookup(cx, nameid) -> rax = a TAGGED prelude declaration
; reference for a MODULE-SCOPE prelude name, or 0.
;
; THIS IS THE BODY `chk_prelude_lookup` (checker/resolve/resolve.inc) LEFT AS A
; HOOK. That routine's header names two blockers -- what `Seg.d` would hold,
; and that the table has no entry for spec §5.1's type names -- and both are
; answered here: the tag (this file's header) and the primitive table (part 1).
;
; ONLY THE TYPE ROWS ARE IN MODULE SCOPE -- `Scriptor` and `Lector`. The other
; rows are members and associated functions of one of them, reached through
; `Member` and resolved against a receiver's TYPE (`__chk_ty_member`,
; types.inc), never by a bare name; and
; `ambitus` and `alloc` are spec §4.6 capability ATOMS before they are anything
; else, so `ast_cap_of_name` answers them in pass 1 and this table must not
; also claim the spelling. Spec §12: a module's own declaration SHADOWS the
; prelude's, which falls out of the order `__chk_lookup` already walks -- the
; module table is consulted before this routine, not after.
;
; TAKES `ChkCtx`, NOT `ChkTyWork`: it is called from pass 1, before pass 2's
; working state exists, so it builds what it needs on its own frame.
proc chk_ty_prelude_lookup, chkt_cx2, chkt_nm2
	uses	rbx
	locals
		slot chkt_w2a, sizeof.ChkTyWork
	endl
	mov	rbx, [chkt_cx2]
	test	rbx, rbx
	jz	.none
	; only the fields `__chk_ty_bytes` reads are needed, so this is three
	; stores rather than `chk_ty_work_init` (which allocates two tables).
	lea	rdi, [chkt_w2a]
	mov	[rdi + ChkTyWork.wcx], rbx
	mov	rax, [rbx + ChkCtx.tree]
	mov	[rdi + ChkTyWork.wtre], rax
	xor	ecx, ecx
	test	rax, rax
	jz	.no_names
	mov	rax, [rax + Ast.names]
	test	rax, rax
	jz	.no_names
	mov	rax, [rax + Interner.map]
	mov	rax, [rax + Map.entries]
	mov	rcx, [rax + Vec.len]
  .no_names:
	mov	[rdi + ChkTyWork.wnint], ecx

	lea	rdi, [chkt_w2a]
	mov	rsi, [chkt_nm2]
	lea	rdx, [chk_ty_pre_names]
	mov	rcx, CHK_TY_PRE_NAMES_LEN
	call	__chk_ty_pool
	mov	rbx, rax
	mov	rdi, rax
	call	__chk_ty_pre_is_type
	test	eax, eax
	jz	.none
	mov	eax, ebx
	or	eax, CHK_TY_PRELUDE	; 0x80000000: a 32-bit `or`, which
					; is what fits in an imm32
	return
  .none:
	xor	eax, eax
	return
endp

; =============================================================================
; interning the primitive and prelude types
; =============================================================================

; __chk_ty_mensura(w) -> rax = the id of `mensura`.
;
; CONCRETE, NOT ABSTRACT. Spec §9.5 forbids defaulting to the build platform,
; so the width comes from `--hospes` through `chk_set_target`, and a pass that
; reached this point with none set is a driver bug, not a program error: the
; `rassert` is the channel docs/asm-conventions.md 1.3 assigns to a violated
; internal contract. `mensura` keeps its OWN kind rather than becoming `uN`,
; because spec §5.2 closes with "Mixing it with a fixed-width type requires an
; explicit widening that names the target assumption" -- if it interned to the
; same id as `u64` there would be nothing left to require.
proc __chk_ty_mensura, chkt_wm
	uses	rbx
	locals
		slot chkt_tm, 16
	endl
	mov	rbx, [chkt_wm]
	mov	eax, [rbx + ChkTyWork.wpb]
	rassert	rax ne 0
	lea	rdi, [chkt_tm]
	call	ast_type_clear
	mov	byte [chkt_tm + AstType.kind], AST_TY_MENSURA
	mov	eax, [rbx + ChkTyWork.wpb]
	mov	[chkt_tm + AstType.width], eax
	mov	rdi, [rbx + ChkTyWork.wtre]
	lea	rsi, [chkt_tm]
	call	ast_type_intern
	return
endp

; __chk_ty_bulkbuf(w, mut) -> rax = the type id of `&acies<u8, 0>` when `mut`
; is 0, `&mutabilis acies<u8, 0>` when it is 1.
;
; §4.6's two bulk rows spell their buffer this way and nothing else does. The
; ZERO EXTENT is the whole trick: an `acies`'s length is part of its type and
; §8.6 makes it a literal, so a prelude row with a real extent would serve one
; buffer size and refuse every other. Zero is the extent no array literal can
; produce -- `[0; 0]` is `EXS-E0308`, measured -- so the spelling cannot
; collide with any buffer a program actually has, and
; `checker/types/member.inc`'s `__chk_ty_bulkparam` can read it as "any
; extent" without that reading ever applying to a real type.
;
; THE ELEMENT IS `u8` AND `nativus`: a byte has no order, as row 7's `b: u8`
; already says. So this and `scribe_octeto`'s parameter agree about what a
; byte is, which is what keeps the one-byte and bulk rows one family rather
; than two spellings of neighbouring ideas.
proc __chk_ty_bulkbuf, chkt_wbb, chkt_mbb
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wbb]
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r12, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_ACIES
	mov	rdx, r12
	xor	rcx, rcx			; the extent: 0, deliberately
	call	ast_type_una
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	mov	rdx, [chkt_mbb]
	call	ast_type_borrow
	return
endp


; __chk_ty_simple(w, kind) -> rax = the id of a field-less type kind.
proc __chk_ty_simple, chkt_ws, chkt_ks
	locals
	endl
	mov	rdi, [chkt_ws]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rsi, [chkt_ks]
	call	ast_type_simple
	return
endp

; __chk_ty_unit(w) -> rax = the id of `unit`.
proc __chk_ty_unit, chkt_wu
	locals
	endl
	mov	rdi, [chkt_wu]
	mov	rsi, AST_TY_UNIT
	call	__chk_ty_simple
	return
endp

; __chk_ty_err(w) -> rax = 1, the ERROR type (ast/types.inc: id 1 by
; construction). typed-ast.md section 2.2's cascade suppression: a node whose
; typing failed carries this and its operands raise nothing further.
proc __chk_ty_err, chkt_we
	locals
	endl
	mov	rdi, [chkt_we]
	mov	rdi, [rdi + ChkTyWork.wtre]
	call	ast_type_error
	return
endp

; __chk_ty_u1(w) -> rax = `u1`, spec §5.1's boolean.
proc __chk_ty_u1, chkt_wo
	locals
	endl
	mov	rdi, [chkt_wo]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 1
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	return
endp

; __chk_ty_kindof(w, tyid) -> rax = the `AstType.kind` of type id `tyid`, or 0.
proc __chk_ty_kindof, chkt_wk, chkt_tk
	locals
	endl
	mov	rsi, [chkt_tk]
	test	rsi, rsi
	jz	.none
	mov	rdi, [chkt_wk]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rax, [rdi + Ast.types.len]
	cmp	rsi, rax
	ja	.none
	call	ast_type_at
	movzx	eax, byte [rax + AstType.kind]
	return
  .none:
	xor	eax, eax
	return
endp

; __chk_ty_field(w, tyid, off) -> rax = the dword at byte offset `off` of type
; `tyid`'s record (`AstType.a`, `.b`, `.width`), 0 for type 0.
proc __chk_ty_field, chkt_wf, chkt_tf, chkt_of
	locals
	endl
	mov	rsi, [chkt_tf]
	test	rsi, rsi
	jz	.none
	mov	rdi, [chkt_wf]
	mov	rdi, [rdi + ChkTyWork.wtre]
	mov	rax, [rdi + Ast.types.len]
	cmp	rsi, rax
	ja	.none
	call	ast_type_at
	mov	rcx, [chkt_of]
	mov	eax, [rax + rcx]
	return
  .none:
	xor	eax, eax
	return
endp

; chk_ty_prelude_type(w, k) -> rax = the interned type of prelude row `k`
; (1-based, `CHK_TY_PRE_*`). The rows of `prelude/interface.inc` part B, built
; as real `Ast.types` entries so that a prelude value compares by id exactly as
; every other value does (checker.md section 1.5).
;
; `Scriptor` HAS NO `AstDecl`, so its nominal `struct` type cannot carry a
; declaration id in `a` the way a source struct does. It carries the TAGGED
; prelude reference instead -- the same tag `Seg.d` carries -- which keeps
; "nominal identity is one number" true and keeps the two `Scriptor`s in one
; program the same id. Every reader of `struct.a` must therefore test bit 31
; before treating it as a declaration. This comment used to say pass 4's
; layout "walks `Ast.decls` and therefore never sees this type at all"; it
; does see it, as the type of a FIELD (`structura T { x: Scriptor }`), and
; trapped on the tagged id until `checker/rows/layout.inc`'s `.prestruc`
; (`tests/unit/chk_row_layout_src.asm`). The other readers already test it:
; pass 3's `__chk_row_tyatoms` (`.pre`) and the lowering's `lwr_ty_size`.
proc chk_ty_prelude_type, chkt_wp, chkt_kp
	uses	rbx, r12
	locals
		slot chkt_ep, dq
		slot chkt_np, dq
		slot chkt_rp, dq	; an `eventus` result, built before the list
		slot chkt_ap, dq	; a parameter type, likewise
	endl
	mov	rbx, [chkt_wp]
	mov	r12, [chkt_kp]
	cmp	r12, CHK_TY_PRE_SCRIPTOR
	je	.scriptor
	cmp	r12, CHK_TY_PRE_SCR_A
	je	.amb
	cmp	r12, CHK_TY_PRE_SCR_FD
	je	.i32
	cmp	r12, CHK_TY_PRE_AMBITUS
	je	.fn_ambitus
	cmp	r12, CHK_TY_PRE_AD_EXITUM
	je	.fn_adexitum
	cmp	r12, CHK_TY_PRE_SCRIBE
	je	.fn_scribe
	cmp	r12, CHK_TY_PRE_ALLOC
	je	.fn_alloc
	cmp	r12, CHK_TY_PRE_SCRIBE_OCT
	je	.fn_scribe_oct
	cmp	r12, CHK_TY_PRE_LECTOR
	je	.lector
	cmp	r12, CHK_TY_PRE_AB_INTROITU
	je	.fn_abintroitu
	cmp	r12, CHK_TY_PRE_LEGE_OCT
	je	.fn_lege_oct
	cmp	r12, CHK_TY_PRE_DIRECTORIUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_LECTORIUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_SCRIPTORIUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_ARCHIVUM
	je	.fn_archivum
	cmp	r12, CHK_TY_PRE_AD_RADICEM
	je	.fn_adradicem
	cmp	r12, CHK_TY_PRE_INFRA
	je	.fn_infra
	cmp	r12, CHK_TY_PRE_LEGE_EX
	je	.fn_legeex
	cmp	r12, CHK_TY_PRE_CREA
	je	.fn_crea
	cmp	r12, CHK_TY_PRE_EXLEGE_OCT
	je	.fn_exlege_oct
	cmp	r12, CHK_TY_PRE_INSCRIBE
	je	.fn_inscribe
	cmp	r12, CHK_TY_PRE_INSCRIBE_OCT
	je	.fn_inscribe_oct
	cmp	r12, CHK_TY_PRE_SCRIBE_OCTS
	je	.fn_scribe_octs
	cmp	r12, CHK_TY_PRE_LEGE_OCTS
	je	.fn_lege_octs
	cmp	r12, CHK_TY_PRE_HOROLOGIUM_ATOM
	je	.fn_horologium
	cmp	r12, CHK_TY_PRE_HOROLOGIUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_MONOTONICUM
	je	.fn_monotonicum
	cmp	r12, CHK_TY_PRE_NUNC_NS
	je	.fn_nunc_ns
	cmp	r12, CHK_TY_PRE_DORMI_NS
	je	.fn_dormi_ns
	cmp	r12, CHK_TY_PRE_HOROLOGIUM_MURALE
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_MURALE
	je	.fn_murale
	cmp	r12, CHK_TY_PRE_EPOCHA_NS
	je	.fn_epocha_ns
	cmp	r12, CHK_TY_PRE_FORTUNA
	je	.fn_fortuna
	cmp	r12, CHK_TY_PRE_IMPLE_OCTS
	je	.fn_imple_octs
	cmp	r12, CHK_TY_PRE_ALEA_U64
	je	.fn_alea_u64
	cmp	r12, CHK_TY_PRE_ALEA_U32
	je	.fn_alea_u32
	cmp	r12, CHK_TY_PRE_RETE
	je	.fn_rete
	cmp	r12, CHK_TY_PRE_AUSCULTATOR
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_CONNEXIO
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_DATAGRAMMA
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_AUSCULTA
	je	.fn_ausculta
	cmp	r12, CHK_TY_PRE_AUSC_PORTUS
	je	.fn_ausc_portus
	cmp	r12, CHK_TY_PRE_ACCIPE
	je	.fn_accipe
	cmp	r12, CHK_TY_PRE_AUSC_PARATUS
	je	.fn_ausc_paratus
	cmp	r12, CHK_TY_PRE_AUSC_CLAUDE
	je	.fn_ausc_claude
	cmp	r12, CHK_TY_PRE_CONNECTE
	je	.fn_connecte
	cmp	r12, CHK_TY_PRE_MITTE
	je	.fn_mitte
	cmp	r12, CHK_TY_PRE_RECIPE
	je	.fn_recipe
	cmp	r12, CHK_TY_PRE_CONN_PARATUS
	je	.fn_conn_paratus
	cmp	r12, CHK_TY_PRE_CONN_CLAUDE
	je	.fn_conn_claude
	cmp	r12, CHK_TY_PRE_LIGA
	je	.fn_liga
	cmp	r12, CHK_TY_PRE_DATA_PORTUS
	je	.fn_data_portus
	cmp	r12, CHK_TY_PRE_MITTE_AD
	je	.fn_mitte_ad
	cmp	r12, CHK_TY_PRE_RECIPE_EX
	je	.fn_recipe_ex
	cmp	r12, CHK_TY_PRE_DATA_PARATUS
	je	.fn_data_paratus
	cmp	r12, CHK_TY_PRE_DATA_CLAUDE
	je	.fn_data_claude
	cmp	r12, CHK_TY_PRE_FILUM
	je	.fn_filum
	cmp	r12, CHK_TY_PRE_OPERARIUS
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_PARERE
	je	.fn_parere
	cmp	r12, CHK_TY_PRE_IUNGE
	je	.fn_iunge
	cmp	r12, CHK_TY_PRE_ATOMICUS
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_CREA_ATM
	je	.fn_crea_atm
	cmp	r12, CHK_TY_PRE_CLAVIS_ATM
	je	.fn_clavis_atm
	cmp	r12, CHK_TY_PRE_APERI_ATM
	je	.fn_aperi_atm
	cmp	r12, CHK_TY_PRE_LEGE_ATM
	je	.fn_lege_atm
	cmp	r12, CHK_TY_PRE_PONE_ATM
	je	.fn_pone_atm
	cmp	r12, CHK_TY_PRE_ADDE_ATM
	je	.fn_adde_atm
	cmp	r12, CHK_TY_PRE_COMMUTA_ATM
	je	.fn_commuta_atm
	cmp	r12, CHK_TY_PRE_LIBERA_ATM
	je	.fn_libera_atm
	cmp	r12, CHK_TY_PRE_CLAUSTRUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_CREA_CLS
	je	.fn_crea_cls
	cmp	r12, CHK_TY_PRE_CLAVIS_CLS
	je	.fn_clavis_cls
	cmp	r12, CHK_TY_PRE_APERI_CLS
	je	.fn_aperi_cls
	cmp	r12, CHK_TY_PRE_OBSERA
	je	.fn_obsera
	cmp	r12, CHK_TY_PRE_RESERA
	je	.fn_resera
	cmp	r12, CHK_TY_PRE_LIBERA_CLS
	je	.fn_libera_cls
	cmp	r12, CHK_TY_PRE_SIGNUM
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_CREA_SIG
	je	.fn_crea_sig
	cmp	r12, CHK_TY_PRE_CLAVIS_SIG
	je	.fn_clavis_sig
	cmp	r12, CHK_TY_PRE_APERI_SIG
	je	.fn_aperi_sig
	cmp	r12, CHK_TY_PRE_SIGNA
	je	.fn_signa
	cmp	r12, CHK_TY_PRE_HAURI
	je	.fn_hauri
	cmp	r12, CHK_TY_PRE_CLAUDE_SIG
	je	.fn_claude_sig
	cmp	r12, CHK_TY_PRE_REACTOR
	je	.struct_pre
	cmp	r12, CHK_TY_PRE_CREA_RCT
	je	.fn_crea_rct
	cmp	r12, CHK_TY_PRE_INSCRIBE_SIG
	je	.fn_inscribe_sig
	cmp	r12, CHK_TY_PRE_EXIME_SIG
	je	.fn_exime_sig
	cmp	r12, CHK_TY_PRE_EXPECTA
	je	.fn_expecta
	cmp	r12, CHK_TY_PRE_CLAUDE_RCT
	je	.fn_claude_rct
	cmp	r12, CHK_TY_PRE_PLICA_UNI
	je	.fn_plica_uni
	cmp	r12, CHK_TY_PRE_PLICA_SERM
	je	.fn_plica_serm
	cmp	r12, CHK_TY_PRE_OCTETI
	je	.fn_octeti
	cmp	r12, CHK_TY_PRE_NUMERUS
	je	.fn_numerus
	cmp	r12, CHK_TY_PRE_F32_RADIX
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_ABS
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_MIN
	je	.fn_f32_bin
	cmp	r12, CHK_TY_PRE_F32_MAX
	je	.fn_f32_bin
	cmp	r12, CHK_TY_PRE_F32_PAVIMENTUM
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_TECTUM
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_TRUNCA
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_OCTETI_U32
	je	.fn_f32_octeti_u32
	cmp	r12, CHK_TY_PRE_F64_OCTETI_U64
	je	.fn_f64_octeti_u64
	cmp	r12, CHK_TY_PRE_U32_AD_F32
	je	.fn_u32_ad_f32
	cmp	r12, CHK_TY_PRE_U64_AD_F64
	je	.fn_u64_ad_f64
	cmp	r12, CHK_TY_PRE_F64_RADIX
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_ABS
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_MIN
	je	.fn_f64_bin
	cmp	r12, CHK_TY_PRE_F64_MAX
	je	.fn_f64_bin
	cmp	r12, CHK_TY_PRE_F64_PAVIMENTUM
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_TECTUM
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_TRUNCA
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F32_CLAMPA
	je	.fn_f32_tern
	cmp	r12, CHK_TY_PRE_F32_FMA
	je	.fn_f32_tern
	cmp	r12, CHK_TY_PRE_F32_SINUS
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_COSINUS
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_ATAN2
	je	.fn_f32_bin
	cmp	r12, CHK_TY_PRE_F32_EXP
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F32_LN
	je	.fn_f32_un
	cmp	r12, CHK_TY_PRE_F64_CLAMPA
	je	.fn_f64_tern
	cmp	r12, CHK_TY_PRE_F64_FMA
	je	.fn_f64_tern
	cmp	r12, CHK_TY_PRE_F64_SINUS
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_COSINUS
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_ATAN2
	je	.fn_f64_bin
	cmp	r12, CHK_TY_PRE_F64_EXP
	je	.fn_f64_un
	cmp	r12, CHK_TY_PRE_F64_LN
	je	.fn_f64_un
	mov	rdi, rbx
	call	__chk_ty_err
	return

  .scriptor:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_STRUCT
	mov	rdx, CHK_TY_PRELUDE or CHK_TY_PRE_SCRIPTOR
	xor	rcx, rcx
	call	ast_type_una
	return

  .amb:
	; `Scriptor.a : ambitus` -- a capability-typed field (spec §4.3), which
	; is what makes `Scriptor` capability-bearing with mark {ambitus}.
	mov	rdi, rbx
	mov	rsi, AST_CAP_AMBITUS
	call	__chk_ty_atom
	return

  .i32:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_I
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	return

  .fn_ambitus:
	; functio ambitus(m: Christus) -> ambitus
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_AMBITUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_adexitum:
	; functio ad_exitum(a: ambitus) -> Scriptor  (associated, no receiver)
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_AMBITUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_scribe:
	; functio scribe(s: Scriptor, t: textus) -> mensura
	; [OPEN] spec §11 as amended says this returns `eventus<mensura,
	; erratum>`; prelude/interface.inc row 5 is marked EXS_IFACE_F_APERTUM
	; for exactly that reason and returns the COUNT. `eventus` IS INHABITED
	; now -- the prelude's `typus eventus<T, E>` with `prosperum`/`adversum`,
	; constructed, matched and lowered (docs/design/sum-types.md D5) -- so
	; what remains is the MIGRATION: this row, row 5's symbol and the blob's
	; `exsrt_scriptor_scribe` returning the sum, and every caller in the tree
	; matching it, in one whole-tree change. Not done here; D5 records it as
	; the next step. This table follows the row, not the amendment, so that
	; the two cannot disagree silently.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_alloc:
	; functio alloc(m: Christus, n: mensura) -> alloc  -- [OPEN], as part B says
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_ALLOC
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_scribe_oct:
	; functio scribe_octeto(s: Scriptor, b: u8) -> mensura
	; `scribe`'s shape with `u8` where `textus` was, and `scribe`'s [OPEN]:
	; prelude/interface.inc row 7 is APERTUM and returns the COUNT, and so
	; does this. The same empty row as `scribe`, so `s.scribe_octeto(b)`
	; draws exactly what `s.scribe(t)` draws -- `Scriptor`'s mark, through
	; the receiver's type (spec 4.2) -- and a caller writes `poscit sicut s`
	; for both. `u8` is `nativus`: a byte has no order.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .lector:
	; `structura Lector { a: ambitus, descriptor: i32 }` -- `Scriptor`'s
	; representation for the input stream. Nominal identity is the tagged
	; row, exactly as above, so `Lector` and `Scriptor` are DIFFERENT ids
	; and neither is assignable to the other.
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_STRUCT
	mov	rdx, CHK_TY_PRELUDE or CHK_TY_PRE_LECTOR
	xor	rcx, rcx
	call	ast_type_una
	return

  .fn_abintroitu:
	; functio ab_introitu(a: ambitus) -> Lector  (associated, no receiver)
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_AMBITUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_lege_oct:
	; functio lege_octeto(l: Lector) -> u16
	; THE RESULT IS `u16`, NOT `mensura` AND NOT `u8`: the routine answers a
	; byte or 256, and 256 is not a byte (prelude/interface.inc row 10 and
	; the blob's own comment). `u8` has no value left for "the input ended",
	; and `mensura` would promise a count this call does not return. The row
	; is APERTUM for `scribe`'s reason and this table follows the ROW, not
	; the amendment, so the two cannot disagree silently. The same empty row
	; as `scribe`: the authority is the receiver's mark (spec §4.2's table),
	; so a caller writes `poscit sicut l`.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 16
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  ; ---- ADR 0017: `archivum` beneath a root ------------------------------------
  ; Every row below has the EMPTY row (`__chk_ty_fn_empty`), and that is the
  ; design's R2 rather than an economy: no prelude routine draws `archivum`
  ; implicitly. `ad_radicem` takes the atom as parameter 0, an explicit value
  ; -- so a function that holds only a `Directorium` has no expression to pass
  ; there (R1: a `sicut` row item binds no carrier) -- and every other row's
  ; authority is its receiver's mark, as for `scribe` (spec 4.2's table).
  ; tests/unit/chk_directorium.asm pins R1-R3.

  .struct_pre:
	; `structura Directorium`, `Lectorium`, `Scriptorium` -- the tagged
	; nominal type, exactly as `.lector` builds `Lector`'s: three DIFFERENT
	; ids, none assignable to another or to `Scriptor`/`Lector`.
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_STRUCT
	mov	edx, r12d
	or	edx, CHK_TY_PRELUDE		; a 32-bit `or`: what fits an imm32
	xor	rcx, rcx
	call	ast_type_una
	return

  .fn_archivum:
	; functio archivum(m: Christus) -> archivum -- `.fn_ambitus`'s shape
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_ARCHIVUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_adradicem:
	; functio ad_radicem(a: archivum, via: textus)
	;	-> eventus<Directorium, erratum>  (associated, no receiver)
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DIRECTORIUM
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_ARCHIVUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	jmp	.via_ret

  .fn_infra:
	; functio infra(d: Directorium, via: textus) -> eventus<Directorium, erratum>
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DIRECTORIUM
	jmp	.dir_method
  .fn_legeex:
	; functio lege_ex(d: Directorium, via: textus) -> eventus<Lectorium, erratum>
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTORIUM
	jmp	.dir_method
  .fn_crea:
	; functio crea(d: Directorium, via: textus) -> eventus<Scriptorium, erratum>
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTORIUM
  .dir_method:
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DIRECTORIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
  .via_ret:
	; the shared tail: `via: textus`, then the result, two parameters
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_exlege_oct:
	; functio exlege_octeto(r: Lectorium) -> eventus<u16, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 16
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTORIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_inscribe:
	; functio inscribe(w: Scriptorium, t: textus) -> eventus<mensura, erratum>
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	jmp	.scr_method
  .fn_inscribe_oct:
	; functio inscribe_octeto(w: Scriptorium, b: u8) -> eventus<mensura, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
  .scr_method:
	mov	[chkt_ap], rax			; parameter 1's type
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTORIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_scribe_octs:
	; functio scribe_octetos(s: Scriptor, b: &acies<u8, 0>, n: mensura)
	;     -> mensura
	; The borrow is IMMUTABLE -- this reads the buffer and writes a
	; descriptor. `&` and `&mutabilis` intern as distinct type ids
	; (`ast_type_borrow`'s `mut` travels in the `sign` byte), so the two
	; rows cannot be confused for one another by the acceptance rule.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SCRIPTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	xor	rsi, rsi			; mut = 0
	call	__chk_ty_bulkbuf
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_lege_octs:
	; functio lege_octetos(l: Lector, b: &mutabilis acies<u8, 0>,
	;     n: mensura) -> mensura
	; THE RESULT IS `mensura` AND THERE IS NO 256 SENTINEL, where
	; `lege_octeto` above returns `u16` and uses one. A byte has no value
	; left to mean "the input ended", a COUNT has -- a short one. So this
	; returns the count, and `count < n` means end of input or error, the
	; two undistinguished exactly as row 10's 256 leaves them.
	;
	; The borrow is `&mutabilis`: this one writes the buffer, so ADR 0016
	; requires a `mutabilis` root at the call site.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_LECTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, 1				; mut = 1
	call	__chk_ty_bulkbuf
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  ; ---- ADR 0023: explicit clocks (horologium) ------------------------------
  .fn_horologium:
	; functio horologium(m: Christus) -> horologium
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_HOROLOGIUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_monotonicum:
	; functio monotonicum(h: horologium) -> Horologium (associated)
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_HOROLOGIUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_nunc_ns:
	; functio nunc_ns(c: Horologium) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_dormi_ns:
	; functio dormi_ns(c: Horologium, ns: u64) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_murale:
	; functio murale(h: horologium) -> HorologiumMurale (associated)
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_HOROLOGIUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM_MURALE
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_epocha_ns:
	; functio epocha_ns(w: HorologiumMurale) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_HOROLOGIUM_MURALE
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  ; ---- spec §5.1's text operations ------------------------------------------
  ; PARAMETER 0 IS THE RECEIVER, spelled as the receiver's own type, exactly as
  ; `scribe(s: Scriptor, …)` is: §8.6 decision 8 spends no keyword on a
  ; receiver, so a method's first parameter IS it, and `__chk_ty_call`'s
  ; `.args:` compares it by identity for a concrete receiver. `textus` and
  ; `octeti` are concrete, so the spelling has to be exact.
  ;
  ; §10.1 SPELLED `plica_unicode(t: &textus)`, A BORROW, AND THIS TABLE DID
  ; NOT -- reported from here rather than reconciled, because `docs/spec/` is
  ; not edited from this file. Commit 884b662 (2026-09-27) settled it the way
  ; this table already had: the manifest row now reads `(t: textus)`. The
  ; reasons stand as the record of why this side was the right one. Every row
  ; here spells its receiver plainly (`scribe(s: Scriptor, …)`,
  ; `lege_octeto(l: Lector)`), a borrow parameter would be BOUND by
  ; `__chk_ty_borrowparam` instead of compared, and ADR 0016 admits
  ; `&mutabilis` on aggregates only -- `textus` is a two-word value (§5.1).

  .fn_fortuna:
	; functio fortuna(m: Christus) -> fortuna (ADR 0023)
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_FORTUNA
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_imple_octs:
	; functio imple_octetos(f: fortuna, b: &mutabilis acies<u8, 0>,
	;     n: mensura) -> eventus<mensura, erratum>
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FORTUNA
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, 1				; mut = 1
	call	__chk_ty_bulkbuf
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_alea_u64:
	; functio alea_u64(f: fortuna) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	jmp	.alea_ret
  .fn_alea_u32:
	; functio alea_u32(f: fortuna) -> u32
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
  .alea_ret:
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FORTUNA
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  ; ---- ADR 0023: native IPv4 networking (`rete`) ----------------------------
  .fn_rete:
	; functio rete(m: Christus) -> rete
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_RETE
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_ausculta:
	mov	rsi, CHK_TY_PRE_AUSCULTATOR
	jmp	.rete_ctor
  .fn_connecte:
	mov	rsi, CHK_TY_PRE_CONNEXIO
	jmp	.rete_ctor
  .fn_liga:
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
  .rete_ctor:
	; functio ctor(r: rete, ip: u32, portus: u16) -> eventus<Handle, erratum>
	mov	rdi, rbx
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_RETE
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 16
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_ausc_portus:
	mov	rsi, CHK_TY_PRE_AUSCULTATOR
	jmp	.rete_portus
  .fn_data_portus:
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
  .rete_portus:
	; functio portus(h: Handle) -> eventus<u16, erratum>
	mov	[chkt_ap], rsi
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 16
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	jmp	.rete_unary_emit

  .fn_accipe:
	; functio accipe(l: Auscultator) -> eventus<Connexio, erratum>
	mov	qword [chkt_ap], CHK_TY_PRE_AUSCULTATOR
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_CONNEXIO
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	jmp	.rete_unary_emit

  .fn_ausc_claude:
	mov	rsi, CHK_TY_PRE_AUSCULTATOR
	jmp	.rete_claude
  .fn_conn_claude:
	mov	rsi, CHK_TY_PRE_CONNEXIO
	jmp	.rete_claude
  .fn_data_claude:
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
  .rete_claude:
	; functio claude(h: Handle) -> eventus<u8, erratum>
	mov	[chkt_ap], rsi
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
  .rete_unary_emit:
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_ausc_paratus:
	mov	rsi, CHK_TY_PRE_AUSCULTATOR
	jmp	.rete_paratus
  .fn_conn_paratus:
	mov	rsi, CHK_TY_PRE_CONNEXIO
	jmp	.rete_paratus
  .fn_data_paratus:
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
  .rete_paratus:
	; functio paratus(h: Handle, ms: u32) -> eventus<u8, erratum>
	mov	[chkt_ap], rsi
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 8
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_mitte:
	; functio mitte(c: Connexio, b: &acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	mov	qword [chkt_ap], CHK_TY_PRE_CONNEXIO
	xor	esi, esi			; mut = 0
	jmp	.rete_buf_emit
  .fn_recipe:
	; functio recipe(c: Connexio, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	mov	qword [chkt_ap], CHK_TY_PRE_CONNEXIO
	mov	esi, 1				; mut = 1
	jmp	.rete_buf_emit
  .fn_recipe_ex:
	; functio recipe_ex(u: Datagramma, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	mov	qword [chkt_ap], CHK_TY_PRE_DATAGRAMMA
	mov	esi, 1				; mut = 1
  .rete_buf_emit:
	mov	rdi, rbx
	call	__chk_ty_bulkbuf
	mov	[chkt_ep], rax			; temp save bulkbuf type
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ap]
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ep]
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_mitte_ad:
	; functio mitte_ad(u: Datagramma, b: &acies<u8, 0>, n: mensura, ip: u32, portus: u16) -> eventus<mensura, erratum>
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_DATAGRAMMA
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	xor	esi, esi			; mut = 0
	call	__chk_ty_bulkbuf
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 16
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 5
	call	__chk_ty_fn_empty
	return


  ; ---- ADR 0027 Filum function types ----
  .fn_filum:
	; functio filum(m: Christus) -> Filum
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_CHRISTUS
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_FILUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_parere:
	; functio parere(f: Filum, opifex: functio(Filum, u64) -> u64, arg: u64) -> eventus<Operarius, erratum>
	; First build opifex type: functio(Filum, u64) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FILUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r13, rax			; r13 = u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	mov	[chkt_rp], rax			; chkt_rp = functio(Filum, u64) -> u64
	; Build eventus<Operarius, erratum>
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_OPERARIUS
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_ep], rax			; chkt_ep = return type
	; Build parere param list
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FILUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ep]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_iunge:
	; functio iunge(o: Operarius) -> eventus<u64, erratum>
	mov	r13, CHK_TY_PRE_OPERARIUS
	jmp	.fn_pre_to_ev_u64
  .fn_hauri:
	; functio hauri(s: Signum) -> eventus<u64, erratum>
	mov	r13, CHK_TY_PRE_SIGNUM
  .fn_pre_to_ev_u64:
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_crea_atm:
  .fn_aperi_atm:
	; (f: Filum, u64) -> eventus<Atomicus, erratum>
	mov	r13, CHK_TY_PRE_ATOMICUS
	jmp	.fn_filum_u64_to_ev
  .fn_aperi_cls:
	mov	r13, CHK_TY_PRE_CLAUSTRUM
	jmp	.fn_filum_u64_to_ev
  .fn_aperi_sig:
	mov	r13, CHK_TY_PRE_SIGNUM
  .fn_filum_u64_to_ev:
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FILUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_crea_cls:
	mov	r13, CHK_TY_PRE_CLAUSTRUM
	jmp	.fn_filum_to_ev
  .fn_crea_sig:
	mov	r13, CHK_TY_PRE_SIGNUM
	jmp	.fn_filum_to_ev
  .fn_crea_rct:
	mov	r13, CHK_TY_PRE_REACTOR
  .fn_filum_to_ev:
	; (f: Filum) -> eventus<T, erratum>
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_CAP_FILUM
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_clavis_atm:
  .fn_lege_atm:
	mov	r13, CHK_TY_PRE_ATOMICUS
	jmp	.fn_pre_to_u64
  .fn_clavis_cls:
	mov	r13, CHK_TY_PRE_CLAUSTRUM
	jmp	.fn_pre_to_u64
  .fn_clavis_sig:
	mov	r13, CHK_TY_PRE_SIGNUM
  .fn_pre_to_u64:
	; (recv: T) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_pone_atm:
	; (a: Atomicus, v: u64) -> unit
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_ATOMICUS
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_UNIT
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_adde_atm:
	; (a: Atomicus, d: u64) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_ATOMICUS
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r13, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_commuta_atm:
	; (a: Atomicus, exspectatum: u64, novum: u64) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_ATOMICUS
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r13, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_libera_atm:
	mov	r13, CHK_TY_PRE_ATOMICUS
	jmp	.fn_pre_to_unit
  .fn_obsera:
  .fn_resera:
  .fn_libera_cls:
	mov	r13, CHK_TY_PRE_CLAUSTRUM
	jmp	.fn_pre_to_unit
  .fn_claude_sig:
	mov	r13, CHK_TY_PRE_SIGNUM
	jmp	.fn_pre_to_unit
  .fn_claude_rct:
	mov	r13, CHK_TY_PRE_REACTOR
  .fn_pre_to_unit:
	; (recv: T) -> unit
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, r13
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_UNIT
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_signa:
	; (s: Signum, v: u64) -> eventus<u64, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SIGNUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_inscribe_sig:
	; (r: Reactor, s: Signum, tag: u64) -> eventus<u64, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	r13, rax
	mov	rdi, rbx
	mov	rsi, r13
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_REACTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SIGNUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r13
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_exime_sig:
	; (r: Reactor, s: Signum) -> eventus<u64, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_REACTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_SIGNUM
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_expecta:
	; (r: Reactor, timeout_ms: i32) -> eventus<u64, erratum>
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, rbx
	mov	rsi, rax
	call	__chk_ty_pre_eventus
	mov	[chkt_rp], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, CHK_TY_PRE_REACTOR
	call	chk_ty_prelude_type
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_I
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_rp]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	rdi, rbx
	mov	rsi, rax
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_plica_uni:
	; functio plica_unicode(t: textus) -> textus
	; §5.1: "total and locale-free ... always, no capability, no locale", so
	; the EMPTY row is the honest one and `__chk_ty_fn_empty` gives it.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_plica_serm:
	; functio plica_sermone(t: textus, s: sermo) -> textus
	;
	; THE CAPABILITY IS THE ARGUMENT, NOT A ROW, and §5.1's own code block is
	; why: `"I".plica_sermone(sermo)` passes `sermo` as a value, and §14 entry
	; 1's whole point is that "a function with no `sermo` in scope has no
	; value to pass" -- which is what makes the CVE-2025-49003 class a
	; signature error rather than a lint. The row stays empty because the
	; authority travels in parameter 1's TYPE (§4.2: rows travel with a
	; value's type), so nothing is lost by it.
	;
	; §10.1 SPELLED THE SAME FUNCTION `-> textus poscit sermo`, WITH ONE
	; PARAMETER -- two signatures for one name, both held by the spec. This
	; table followed §5.1 and §14 entry 1, because entry 1 is the conformance
	; fixture that has to run against it, and the difference was reported
	; rather than silently reconciled (`docs/spec/` is not edited from here).
	; Commit 884b662 (2026-09-27) reconciled it in this row's favour: §10.1
	; now reads `(t: textus, s: sermo) -> textus`, keeping the old spelling on
	; the line as history.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_CAP_SERMO
	call	__chk_ty_atom
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_octeti:
	; functio octeti(t: textus) -> octeti
	; §5.1: "`octeti`, `scalares`, `grapha` are distinct types, not coercing
	; views", so the result is the `octeti` KIND and nothing converts back.
	; `scalares()` and `grapha()` are the same shape and are NOT written here
	; -- see `__chk_ty_pre_member`'s arm for what that costs and why the two
	; were left out of this wave rather than guessed at.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_TY_TEXTUS
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	mov	rsi, AST_TY_OCTETI
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_numerus:
	; functio numerus(b: octeti) -> mensura
	;
	; `mensura`, NOT `u64`: §5.2 makes `mensura` the target's own width and
	; §9.5 forbids defaulting to the build platform, so a COUNT of elements in
	; a host-side view is a `mensura` by construction. Answering `u64` would
	; hard-code a 64-bit host into every `t.octeti().numerus()` and §5.2's
	; "mixing it with a fixed-width type requires an explicit widening" would
	; have nothing left to require.
	;
	; PARAMETER 0 IS `octeti` AND ONLY `octeti`, and §5.1 writes `numerus` on
	; all three views (`t.scalares().numerus()`, `t.grapha().numerus()`). One
	; prelude row is one `fn` type, and a concrete receiver is compared by
	; identity, so one row cannot serve three receivers. `scalares` and
	; `grapha` therefore still answer `EXS-E0305` for every method; closing
	; that needs either three rows per operation or a receiver-polymorphic
	; form this table has no shape for, and this wave chose neither rather
	; than half of one. `[OPEN]`, and `__chk_ty_pre_member` names it too.
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, rbx
	mov	rsi, AST_TY_OCTETI
	call	__chk_ty_simple
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, rbx
	call	__chk_ty_mensura
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_f32_un:
	; functio(x: f32) -> f32
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 32
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_f32_bin:
	; functio(x: f32, y: f32) -> f32
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 32
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_f64_un:
	; functio(x: f64) -> f64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 64
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_f64_bin:
	; functio(x: f64, y: f64) -> f64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 64
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 2
	call	__chk_ty_fn_empty
	return

  .fn_f32_tern:
	; functio(x: f32, a: f32, b: f32) -> f32
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 32
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_f64_tern:
	; functio(x: f64, a: f64, b: f64) -> f64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 64
	call	ast_type_float
	mov	[chkt_ap], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_ap]
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 3
	call	__chk_ty_fn_empty
	return

  .fn_f32_octeti_u32:
	; functio octeti_u32(x: f32) -> u32
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 32
	call	ast_type_float
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_f64_octeti_u64:
	; functio octeti_u64(x: f64) -> u64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 64
	call	ast_type_float
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_u32_ad_f32:
	; functio ad_f32(b: u32) -> f32
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 32
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 32
	call	ast_type_float
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return

  .fn_u64_ad_f64:
	; functio ad_f64(b: u64) -> f64
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_list_mark
	mov	[chkt_np], rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_SIGN_U
	mov	rdx, 64
	mov	rcx, AST_ORD_NATIVUS
	call	ast_type_int
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, 64
	call	ast_type_float
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, rax
	call	ast_list_push
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, [chkt_np]
	call	ast_list_emit
	mov	[chkt_ep], rax
	mov	rdi, rbx
	mov	rsi, [chkt_ep]
	mov	rdx, 1
	call	__chk_ty_fn_empty
	return
endp

; __chk_ty_pre_eventus(w, T) -> rax = the type `eventus<T, erratum>`, built
; over the PRELUDE's `eventus` and `erratum` (compiler/x86_64/prelude/
; eventus.inc), or the error type when the tree holds neither.
;
; THE PRELUDE'S, NOT WHATEVER THE MODULE CALLS `eventus`. A module may shadow
; the name (spec 12; `examples/onus/onus.exsc` declares `functio eventus`),
; and an ADR 0017 row must still return the prelude's sum. So the two
; declarations are found by NAME AND by `ast_decl_synth` -- the zero span
; that marks a declaration nobody wrote -- never through scope. They are in
; the tree whenever a module names `Directorium`, `Lectorium` or
; `Scriptorium` (eventus.inc's trigger list), which every module that can
; reach one of these rows does. The instance is keyed exactly as
; `__chk_ty_decl_inst` keys `eventus<T, erratum>` written in source --
; `ast_type_sum(decl, args(T, args(erratum, 0)))` -- so the two are ONE type
; id and `discerne` on a prelude result is `discerne` on any `eventus`.
proc __chk_ty_pre_eventus, chkt_wPE, chkt_tPE
	uses	rbx, r12, r13, r14
	locals
		slot chkt_ePE, dq	; the `eventus` declaration
		slot chkt_rPE, dq	; the `erratum` declaration
		slot chkt_nPE, dq	; the declaration count
	endl
	mov	rbx, [chkt_wPE]
	mov	r14, [rbx + ChkTyWork.wtre]
	mov	qword [chkt_ePE], 0
	mov	qword [chkt_rPE], 0
	mov	rdi, r14
	mov	rsi, AST_PRE_N_EVENTUS
	xor	edx, edx
	call	__ast_pre_name
	mov	r12, rax			; `eventus`'s name id, or 0
	mov	rdi, r14
	mov	rsi, AST_PRE_N_ERRATUM
	xor	edx, edx
	call	__ast_pre_name
	mov	r13, rax			; `erratum`'s
	test	r12, r12
	jz	.none
	test	r13, r13
	jz	.none
	mov	rdi, r14
	call	ast_decl_count
	mov	[chkt_nPE], rax
	mov	rbx, 1				; the declaration id; `w` is
						; reloaded after the scan
  .scan:
	cmp	rbx, [chkt_nPE]
	ja	.scanned
	mov	rdi, r14
	mov	rsi, rbx
	call	ast_decl_at
	movzx	ecx, byte [rax + AstDecl.kind]
	mov	edx, [rax + AstDecl.name]
	cmp	ecx, AST_D_TYPUS
	jne	.not_ev
	cmp	rdx, r12
	jne	.next
	mov	rdi, r14
	mov	rsi, rbx
	call	ast_decl_synth
	test	eax, eax
	jz	.next
	mov	[chkt_ePE], rbx
	jmp	.next
  .not_ev:
	cmp	ecx, AST_D_STRUCT
	jne	.next
	cmp	rdx, r13
	jne	.next
	mov	rdi, r14
	mov	rsi, rbx
	call	ast_decl_synth
	test	eax, eax
	jz	.next
	mov	[chkt_rPE], rbx
  .next:
	inc	rbx
	jmp	.scan
  .scanned:
	mov	rbx, [chkt_wPE]
	cmp	qword [chkt_ePE], 0
	je	.none
	cmp	qword [chkt_rPE], 0
	je	.none
	mov	rdi, rbx
	mov	rsi, [chkt_rPE]
	call	__chk_ty_decl_type		; `erratum`'s nominal type
	mov	rdi, r14
	mov	rsi, rax
	xor	edx, edx
	call	ast_type_args			; (erratum)
	mov	rdi, r14
	mov	rsi, [chkt_tPE]
	mov	rdx, rax
	call	ast_type_args			; (T, erratum)
	mov	rdi, r14
	mov	rsi, [chkt_ePE]
	mov	rdx, rax
	call	ast_type_sum
	return
  .none:
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp

; __chk_ty_fn_empty(w, off, nparams) -> rax = an `fn` type over an already
; emitted `extra` run, with THE EMPTY ROW.
;
; `chk_row_empty(tree)`, NEVER 0. rows/rowdefs.inc's "THE EMPTY ROW IS A REAL
; ROW WITH A NON-ZERO ID": `poscit {}` is spec §8.6's explicit empty row and
; checker.md section 2.1 rule 3 makes a bare `functio(A) -> B` the same row, so
; a bare fn type and one whose row slot was left 0 must not be the same id --
; IR 2.9's hidden-argument count is a function of the type.
proc __chk_ty_fn_empty, chkt_wn, chkt_on, chkt_pn2
	uses	rbx, r12, r13
	locals
	endl
	mov	rbx, [chkt_wn]
	mov	r12, [chkt_on]
	mov	r13, [chkt_pn2]
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	chk_row_empty
	mov	rcx, rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, r12
	mov	rdx, r13
	call	ast_type_fn
	return
endp

; __chk_ty_atom(w, ord) -> rax = the `cap` type of spec §4.6 atom `ord`.
; `AST_TY_CAP` (ast/kinds.inc, checker.md finding 1) with `a` = the atom's own
; declaration, so `m: Christus`, a `sub`'s `Decl.ty` and a capability-typed
; parameter all intern to ONE id per atom and compare like every other type.
proc __chk_ty_atom, chkt_wt, chkt_or
	uses	rbx, r12
	locals
	endl
	mov	rbx, [chkt_wt]
	mov	r12, [chkt_or]
	rassert	r12 ge 1
	mov	rax, AST_CAP_COUNT
	rassert	r12 le rax
	mov	rdi, [rbx + ChkTyWork.wtre]
	call	ast_cap_base
	test	rax, rax
	jz	.none
	lea	rdx, [rax + r12 - 1]	; the atom's declaration id
	mov	rdi, [rbx + ChkTyWork.wtre]
	mov	rsi, AST_TY_CAP
	xor	rcx, rcx
	call	ast_type_una
	return
  .none:
	; no atoms in the tree at all -- `ast_verify` admits all-eleven-or-none
	mov	rdi, rbx
	call	__chk_ty_err
	return
endp
