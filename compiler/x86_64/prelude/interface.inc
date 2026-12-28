; compiler/x86_64/prelude/interface.inc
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
; The prelude interface: what the checker resolves the prelude's names
; against. `docs/design/runtime.md` 2.2's table, assembled.
;
; WHY A TABLE AND NOT SOURCE. There is no source form for it. Spec 8.6 has no
; receiver syntax, no `Self`, no member declaration, and no way to declare
; `Christus` (runtime.md finding 1, CHK finding 6), and spec 12 as amended says
; the prelude's names are "pre-seeded declarations in a scope OUTSIDE the
; module's", which a module's own declaration shadows rather than colliding
; with. This file is that seed. It is included by `checker/resolve/`, which
; does not exist yet, so PART B below is [UNTESTED] and provisional: the
; FACTS are part A's constants, which are machine-checked against the blob
; every time both are assembled together, and the serialization in part B is
; the checker agent's to accept or replace.
;
; THIS FILE IS NOT EMITTED. Only prelude.asm and prelude_data.asm are `file`'d
; into `exsc` and copied into `OUT` (runtime.md 2.1). This one is `include`d
; into `exsc` itself.
;
; RUNTIME.MD H4 -- TWO COPIES OF THE SAME LAYOUT. `ExsAmbitus`, `Scriptor`,
; `Lector` and `ExsObj` offsets appear in the blob and here, and the emitter never
; sees them (runtime.md 2.2), so this pair is the only place they can
; disagree. Each offset is stated ONCE below, with the blob symbol it
; mirrors named in its comment -- and, whenever prelude.asm has been
; assembled alongside this file (which tests/unit/prelude_scribe.asm does),
; the `assert` block at the end of part A checks every one of them against
; the blob's own constant. The duplication is therefore self-checking rather
; than merely documented.
;
; SAFE TO INCLUDE ANYWHERE. Part A defines assemble-time constants only and
; emits no bytes, so a fixture may include it inside or outside a segment.
; Part B emits the table and is silent unless the includer defines
; EXS_IFACE_EMIT_DECLS first.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md 4.3, 4.6, 4.7, 5.1, 5.2, 8.6, 12;
; docs/design/runtime.md 2.2, 2.3, 2.4, 2.5, H4, H6; docs/design/checker.md 2.8.
; -----------------------------------------------------------------------------

; =============================================================================
; PART A -- the facts
; =============================================================================

; ---- declaration kinds ------------------------------------------------------
; Mirrors compiler/x86_64/ast/kinds.inc's AST_D_* (another agent's tree; the
; numbers are restated rather than `include`d so this file stays standalone,
; and cross-asserted below when both are present).
EXS_IFACE_K_FN		= 1		; AST_D_FN
EXS_IFACE_K_PARAM	= 2		; AST_D_PARAM
EXS_IFACE_K_STRUCT	= 4		; AST_D_STRUCT
EXS_IFACE_K_FIELD	= 5		; AST_D_FIELD

; ---- capability atoms -------------------------------------------------------
; Spec 4.6 order; mirrors ast/kinds.inc's AST_CAP_*, 1-based.
EXS_IFACE_CAP_CHRISTUS	= 1
EXS_IFACE_CAP_ALLOC	= 2
EXS_IFACE_CAP_HOROLOGIUM = 4
EXS_IFACE_CAP_ARCHIVUM	= 5
EXS_IFACE_CAP_RETE	= 6
EXS_IFACE_CAP_FORTUNA	= 7
EXS_IFACE_CAP_AMBITUS	= 8
EXS_IFACE_CAP_FILUM	= 9
EXS_IFACE_CAP_NONE	= 0

; ---- IR-level type codes ----------------------------------------------------
; The signature encoding below is the IR's, not the surface language's: the
; checker seeds a surface `Decl`, and the LOWERING needs to know what the call
; actually looks like (IR 2.9's hidden pointers included).
EXS_IFACE_T_VOID	= 0
EXS_IFACE_T_PTR		= 1
EXS_IFACE_T_U8		= 2
EXS_IFACE_T_U64		= 3		; `mensura` on x86_64-linux (runtime.md 2.3)
EXS_IFACE_T_I32		= 4
EXS_IFACE_T_U16		= 5		; `lege_octeto`'s result: a byte, or 256
EXS_IFACE_T_U32		= 6		; `alea_u32`'s result: 32-bit unsigned CSPRNG draw

; ---- declaration flags ------------------------------------------------------
EXS_IFACE_F_PUBLICA	= 0x01		; every prelude name is public
EXS_IFACE_F_ASSOCIATA	= 0x02		; called as `Type.name(...)`, no receiver
EXS_IFACE_F_CAPBEARING	= 0x04		; spec 4.3: the type carries a capability
EXS_IFACE_F_APERTUM	= 0x08		; [OPEN]: this row's surface spelling is
					; not settled by any spec section yet

; ---- Scriptor -- runtime.md 2.4 ---------------------------------------------
; `structura Scriptor { a: ambitus, descriptor: i32 }`, capability-bearing
; with mark {ambitus} (spec 4.3). Concrete, not `interfacies`:
; examples/initium.exsc writes `s: Scriptor` as a parameter type, and spec 8.6
; decision 4 makes trait objects explicit `dyn Scriptor`, so under the grammar
; as it stands `s: Scriptor` IS a concrete type. It becomes an interface when
; `norma` exists (runtime.md 2.4, finding 9).
;
; Fields are packed, alignment 1 (spec 5.2 as amended) -- but this is a
; PRELUDE type whose layout the prelude fixes, and the blob reads
; `descriptor` at +8. Stated once here; mirrors prelude.asm's
; EXS_SCRIPTOR_DESCRIPTOR.
;
; THE TWO FIELD ROWS BELOW (1 and 2) ARE LAYOUT FACTS, NOT MEMBERS. A source
; program cannot name `s.a` or `s.descriptor`: `__chk_ty_pre_member` does not
; answer them, so each is EXS-E0305, as for the ADR 0017 roots (R3) -- and so
; is every other name that is not one of a prelude capability type's own rows,
; even one a module declares an `interfacies` member for (`__chk_ty_member`
; asks `__chk_ty_closed_recv`; nothing a program writes adds a member). It did
; answer them once, and `s.a` then type-checked and killed the lowering with
; SIGILL -- a prelude member carries `Member.d` == 0 and `__lwr_member_read`
; has no case for a field (audit 2026-10-03, finding 5;
; tests/unit/chk_directorium.asm rows 27-34).
EXS_IFACE_SCRIPTOR_A		= 0	; mirrors prelude.asm EXS_SCRIPTOR_A
EXS_IFACE_SCRIPTOR_DESCRIPTOR	= 8	; mirrors prelude.asm EXS_SCRIPTOR_DESCRIPTOR
EXS_IFACE_SCRIPTOR_SIZE		= 16	; mirrors prelude.asm EXS_SCRIPTOR_SIZE
EXS_IFACE_SCRIPTOR_ALIGN	= 8

; ---- Lector -- the reader, `Scriptor`'s mirror ------------------------------
; `structura Lector { a: ambitus, descriptor: i32 }`, capability-bearing with
; mark {ambitus} (spec 4.3), concrete for `Scriptor`'s reason. Spec 4.6 puts
; standard INPUT in `ambitus` with the other two streams, and spec 3.3 gives
; `leg-` the supine `lect-`, so 3.4's `-or` agent noun of "read" is `Lector`
; -- the name 3.7's own derivation table prints. Same representation as
; `Scriptor`, byte for byte; mirrors prelude.asm's EXS_LECTOR_*.
;
; ITS FIELDS HAVE NO ROWS, and that is a decision. `Scriptor.a` and
; `Scriptor.descriptor` are rows 1 and 2 because a row is resolved by
; NAME through one pool (checker/types/prim.inc's `chk_ty_pre_names`), and a
; second `a` in that pool would be unreachable behind the first. (Neither
; pair is a MEMBER of a source program any more; see `Scriptor` above.)
; Nothing in the language needs `l.descriptor`, the prelude reads these two fields
; through the constants below, and the layout facts a consumer needs -- size
; and alignment -- are stated here. If `l.a` is ever wanted, the pool needs a
; (row, name) lookup rather than a name lookup; that is the edit, and it is
; not made speculatively.
EXS_IFACE_LECTOR_A		= 0	; mirrors prelude.asm EXS_LECTOR_A
EXS_IFACE_LECTOR_DESCRIPTOR	= 8	; mirrors prelude.asm EXS_LECTOR_DESCRIPTOR
EXS_IFACE_LECTOR_SIZE		= 16	; mirrors prelude.asm EXS_LECTOR_SIZE
EXS_IFACE_LECTOR_ALIGN		= 8

; ---- Directorium, Lectorium, Scriptorium -- ADR 0017 -----------------------
; `structura Directorium { a: archivum, descriptor: i32 }`, capability-bearing
; with mark {archivum} (spec 4.3, ADR 0017 decision 2): a ROOT. `descriptor`
; is an O_PATH|O_DIRECTORY descriptor and every open beneath it is an
; `openat2` relative to it (docs/design/archivum-beneath.md D1). `Scriptor`'s
; representation, byte for byte.
;
; `Lectorium` and `Scriptorium` are the reader and writer `lege_ex` and
; `crea` return (design D4, whose spelling it left [OPEN]): the same record
; again, mark {archivum}, `descriptor` a regular file opened beneath a root.
; TWO NEW TYPES, NOT `Lector`/`Scriptor` made generic over the atom: the
; smaller change, and the one that leaves those two -- their rows, their
; mark, their blob routines and every fixture pinning them -- byte for byte
; as they were. A generic prelude struct would need a type parameter on a
; row that has no `AstDecl` to hang one on, a mark that depends on the
; argument, and a lowering that sizes and names an instance; none of that
; exists. `-orium` is spec 3.4's instrument (`lectorium` is spec 3.7's own
; derivation of `leg-`), so the pair reads as the instruments of a
; `Directorium` rather than as the agents of a stream. Provisional under spec
; 3.9, as `Directorium` is.
;
; ALL THREE HAVE NO FIELD ROWS, `Lector`'s precedent (above), and here it is
; a soundness requirement, not a convenience (design D1, R3): `d.a` would
; hand out the unscoped atom, and `d.descriptor` an integer that could be
; compared, or forged into a second root. So `d.a` and `d.descriptor` do not
; resolve -- EXS-E0305, "operation not defined on the type", the code the
; checker gives every member a type lacks (measured on `Lector` before this
; type existed; the design's "EXS-E0301" was a misreading, corrected there).
EXS_IFACE_DIRECTORIUM_A			= 0	; mirrors archivum.asm EXS_DIRECTORIUM_A
EXS_IFACE_DIRECTORIUM_DESCRIPTOR	= 8	; mirrors archivum.asm EXS_DIRECTORIUM_DESCRIPTOR
EXS_IFACE_DIRECTORIUM_SIZE		= 16	; mirrors archivum.asm EXS_DIRECTORIUM_SIZE
EXS_IFACE_DIRECTORIUM_ALIGN		= 8
EXS_IFACE_LECTORIUM_SIZE		= 16	; mirrors archivum.asm EXS_LECTORIUM_SIZE
EXS_IFACE_LECTORIUM_ALIGN		= 8
EXS_IFACE_SCRIPTORIUM_SIZE		= 16	; mirrors archivum.asm EXS_SCRIPTORIUM_SIZE
EXS_IFACE_SCRIPTORIUM_ALIGN		= 8

; ---- Horologium and HorologiumMurale (ADR 0023) -----------------------------
; Two distinct opaque capability-bearing 16-byte records, mark {horologium},
; NO FIELD ROWS (Lector/Directorium precedent: neither the atom nor the clock
; id is readable or forgeable from source).
EXS_IFACE_HOROLOGIUM_H			= 0	; mirrors horologium.asm EXS_HOROLOGIUM_H
EXS_IFACE_HOROLOGIUM_ID			= 8	; mirrors horologium.asm EXS_HOROLOGIUM_ID
EXS_IFACE_HOROLOGIUM_SIZE		= 16	; mirrors horologium.asm EXS_HOROLOGIUM_SIZE
EXS_IFACE_HOROLOGIUM_ALIGN		= 8
EXS_IFACE_HOROLOGIUM_MURALE_H		= 0	; mirrors horologium.asm EXS_HOROLOGIUM_MURALE_H
EXS_IFACE_HOROLOGIUM_MURALE_ID		= 8	; mirrors horologium.asm EXS_HOROLOGIUM_MURALE_ID
EXS_IFACE_HOROLOGIUM_MURALE_SIZE	= 16	; mirrors horologium.asm EXS_HOROLOGIUM_MURALE_SIZE
EXS_IFACE_HOROLOGIUM_MURALE_ALIGN	= 8

; ---- Auscultator, Connexio, Datagramma -- ADR 0025 (`rete`) -----------------
EXS_IFACE_AUSCULTATOR_SIZE		= 16	; mirrors rete.asm EXS_RETE_SIZE
EXS_IFACE_AUSCULTATOR_ALIGN		= 8
EXS_IFACE_CONNEXIO_SIZE			= 16	; mirrors rete.asm EXS_RETE_SIZE
EXS_IFACE_CONNEXIO_ALIGN		= 8
EXS_IFACE_DATAGRAMMA_SIZE		= 16	; mirrors rete.asm EXS_RETE_SIZE
EXS_IFACE_DATAGRAMMA_ALIGN		= 8

; ---- Filum handles (ADR 0027): 16 bytes, align 8 ({ f: Filum, id: u64 }) ----
EXS_IFACE_FILUM_HANDLE_SIZE		= 16
EXS_IFACE_FILUM_HANDLE_ALIGN		= 8

; ---- an `eventus<T, erratum>` written by the prelude ------------------------
; docs/design/sum-types.md D6's layout, which checker/rows/layout.inc's
; `__chk_lay_suminst` computes and lower/sum.inc writes: the TAG at byte 0,
; one byte for two variants (`ast_sum_tagw`), the variant's index in
; declaration order (`prosperum` 0, `adversum` 1), and the payload packed
; straight after it at byte 1 -- no padding, spec 5.2's alignment 1. So
; `eventus<Directorium, erratum>` is 17 bytes with the Directorium at +1,
; and `adversum`'s `erratum { numerus: u16 }` is the two bytes at +1. The
; routines that return one write exactly these bytes through the hidden
; return pointer; tests/programs/archivum_*/ read them back through
; `discerne`, which is what holds the two halves to one layout.
EXS_IFACE_EVENTUS_TAG		= 0
EXS_IFACE_EVENTUS_PAYLOAD	= 1
EXS_IFACE_EVENTUS_PROSPERUM	= 0
EXS_IFACE_EVENTUS_ADVERSUM	= 1

; ---- ambitus -- the ExsAmbitus record, runtime.md 2.2 -----------------------
; NOT a surface type: `ambitus` is a capability atom and its carrier is one
; `ptr` (CHK 2.8). These offsets are here because the checker needs them for
; nothing and the LOWERING needs them for nothing either -- only the prelude
; reads this record. They are stated so that runtime.md H4's pair is complete
; and checkable, and so a future `a.introitus()` has one place to read.
EXS_IFACE_AMBITUS_IN	= 0		; mirrors prelude.asm EXS_AMBITUS_IN
EXS_IFACE_AMBITUS_OUT	= 4		; mirrors prelude.asm EXS_AMBITUS_OUT
EXS_IFACE_AMBITUS_ERR	= 8		; mirrors prelude.asm EXS_AMBITUS_ERR
EXS_IFACE_AMBITUS_ARGC	= 16		; mirrors prelude.asm EXS_AMBITUS_ARGC
EXS_IFACE_AMBITUS_ARGV	= 24		; mirrors prelude.asm EXS_AMBITUS_ARGV
EXS_IFACE_AMBITUS_ENVP	= 32		; mirrors prelude.asm EXS_AMBITUS_ENVP
EXS_IFACE_AMBITUS_SIZE	= 40		; mirrors prelude.asm EXS_AMBITUS_SIZE

; ---- textus -- runtime.md 2.3 ----------------------------------------------
; A two-word VALUE view: pointer and byte length, no header, no refcount, no
; destructor. Spec 5.1 as amended states this. An aggregate in the IR (IR 2.2
; has no 16-byte scalar), so a function returning one takes a hidden `ptr` to
; caller-owned storage.
EXS_IFACE_TEXTUS_PTR	= 0		; mirrors prelude.asm EXS_TEXTUS_PTR
EXS_IFACE_TEXTUS_LEN	= 8		; mirrors prelude.asm EXS_TEXTUS_LEN
EXS_IFACE_TEXTUS_SIZE	= 16		; mirrors prelude.asm EXS_TEXTUS_SIZE
EXS_IFACE_TEXTUS_ALIGN	= 8

; ---- ExsObj -- the ARC header, runtime.md 2.5 -------------------------------
; At the start of every `refero<T>` / `refero_communis<T>` allocation; payload
; at +16, so a 16-byte-aligned payload (an `acies<f64>`, say) is aligned for
; free. rc == 0 means UNDER DESTRUCTION (runtime.md H5: do not reuse 0).
EXS_IFACE_OBJ_RC	= 0		; mirrors prelude.asm EXS_OBJ_RC
EXS_IFACE_OBJ_DTOR	= 8		; mirrors prelude.asm EXS_OBJ_DTOR
EXS_IFACE_OBJ_HEADER	= 16		; mirrors prelude.asm EXS_OBJ_HEADER

; ---- ExsArena -- runtime.md 2.6 ---------------------------------------------
EXS_IFACE_ARENA_BASE	= 0		; mirrors prelude.asm EXS_ARENA_BASE
EXS_IFACE_ARENA_CUR	= 8		; mirrors prelude.asm EXS_ARENA_CUR
EXS_IFACE_ARENA_LIMIT	= 16		; mirrors prelude.asm EXS_ARENA_LIMIT
EXS_IFACE_ARENA_SIZE	= 24		; mirrors prelude.asm EXS_ARENA_SIZE

; ---- abort kinds ------------------------------------------------------------
; Not EXS-E codes. Spec 6.6 (as amended) owns the shape, runtime.md 2.5 the
; enum. Restated here so a checker or a conformance runner matching
; `abortus N` has one place to read the number from.
EXS_IFACE_ABORTUS_NUMERICUS	= 1
EXS_IFACE_ABORTUS_SATURATIO	= 2
EXS_IFACE_ABORTUS_RESURRECTIO	= 3
EXS_IFACE_ABORTUS_ARENA		= 4
EXS_IFACE_ABORTUS_TERMINUS	= 5	; spec 8.5's `dum ... terminus N` overrun

; ---- runtime.md H4, made checkable -----------------------------------------
; When prelude.asm has been assembled alongside this file, every offset above
; is checked against the blob's own constant. Two copies that cannot silently
; disagree.
if defined EXS_SCRIPTOR_A
	assert EXS_IFACE_SCRIPTOR_A = EXS_SCRIPTOR_A
	assert EXS_IFACE_SCRIPTOR_DESCRIPTOR = EXS_SCRIPTOR_DESCRIPTOR
	assert EXS_IFACE_SCRIPTOR_SIZE = EXS_SCRIPTOR_SIZE
	assert EXS_IFACE_LECTOR_A = EXS_LECTOR_A
	assert EXS_IFACE_LECTOR_DESCRIPTOR = EXS_LECTOR_DESCRIPTOR
	assert EXS_IFACE_LECTOR_SIZE = EXS_LECTOR_SIZE
	assert EXS_IFACE_AMBITUS_IN = EXS_AMBITUS_IN
	assert EXS_IFACE_AMBITUS_OUT = EXS_AMBITUS_OUT
	assert EXS_IFACE_AMBITUS_ERR = EXS_AMBITUS_ERR
	assert EXS_IFACE_AMBITUS_ARGC = EXS_AMBITUS_ARGC
	assert EXS_IFACE_AMBITUS_ARGV = EXS_AMBITUS_ARGV
	assert EXS_IFACE_AMBITUS_ENVP = EXS_AMBITUS_ENVP
	assert EXS_IFACE_AMBITUS_SIZE = EXS_AMBITUS_SIZE
	assert EXS_IFACE_TEXTUS_PTR = EXS_TEXTUS_PTR
	assert EXS_IFACE_TEXTUS_LEN = EXS_TEXTUS_LEN
	assert EXS_IFACE_TEXTUS_SIZE = EXS_TEXTUS_SIZE
	assert EXS_IFACE_OBJ_RC = EXS_OBJ_RC
	assert EXS_IFACE_OBJ_DTOR = EXS_OBJ_DTOR
	assert EXS_IFACE_OBJ_HEADER = EXS_OBJ_HEADER
	assert EXS_IFACE_ARENA_BASE = EXS_ARENA_BASE
	assert EXS_IFACE_ARENA_CUR = EXS_ARENA_CUR
	assert EXS_IFACE_ARENA_LIMIT = EXS_ARENA_LIMIT
	assert EXS_IFACE_ARENA_SIZE = EXS_ARENA_SIZE
	assert EXS_IFACE_ABORTUS_NUMERICUS = EXS_ABORTUS_NUMERICUS
	assert EXS_IFACE_ABORTUS_SATURATIO = EXS_ABORTUS_SATURATIO
	assert EXS_IFACE_ABORTUS_RESURRECTIO = EXS_ABORTUS_RESURRECTIO
	assert EXS_IFACE_ABORTUS_ARENA = EXS_ABORTUS_ARENA
	assert EXS_IFACE_ABORTUS_TERMINUS = EXS_ABORTUS_TERMINUS
end if

; The same check against archivum.asm, whenever it has been assembled with
; the atom on (its constants exist only then).
if defined EXS_DIRECTORIUM_A
	assert EXS_IFACE_DIRECTORIUM_A = EXS_DIRECTORIUM_A
	assert EXS_IFACE_DIRECTORIUM_DESCRIPTOR = EXS_DIRECTORIUM_DESCRIPTOR
	assert EXS_IFACE_DIRECTORIUM_SIZE = EXS_DIRECTORIUM_SIZE
	assert EXS_IFACE_LECTORIUM_SIZE = EXS_LECTORIUM_SIZE
	assert EXS_IFACE_SCRIPTORIUM_SIZE = EXS_SCRIPTORIUM_SIZE
	assert EXS_IFACE_EVENTUS_TAG = EXS_EVENTUS_TAG
	assert EXS_IFACE_EVENTUS_PAYLOAD = EXS_EVENTUS_PAYLOAD
	assert EXS_IFACE_EVENTUS_PROSPERUM = EXS_EVENTUS_PROSPERUM
	assert EXS_IFACE_EVENTUS_ADVERSUM = EXS_EVENTUS_ADVERSUM
end if

; The same check against horologium.asm, whenever it has been assembled with
; the atom on (ADR 0023).
if defined EXS_HOROLOGIUM_H
	assert EXS_IFACE_HOROLOGIUM_H = EXS_HOROLOGIUM_H
	assert EXS_IFACE_HOROLOGIUM_ID = EXS_HOROLOGIUM_ID
	assert EXS_IFACE_HOROLOGIUM_SIZE = EXS_HOROLOGIUM_SIZE
	assert EXS_IFACE_HOROLOGIUM_MURALE_H = EXS_HOROLOGIUM_MURALE_H
	assert EXS_IFACE_HOROLOGIUM_MURALE_ID = EXS_HOROLOGIUM_MURALE_ID
	assert EXS_IFACE_HOROLOGIUM_MURALE_SIZE = EXS_HOROLOGIUM_MURALE_SIZE
end if

; The same guard against ast/kinds.inc, whenever the checker has included it.
if defined AST_D_FN
	assert EXS_IFACE_K_FN = AST_D_FN
	assert EXS_IFACE_K_PARAM = AST_D_PARAM
	assert EXS_IFACE_K_STRUCT = AST_D_STRUCT
	assert EXS_IFACE_K_FIELD = AST_D_FIELD
	assert EXS_IFACE_CAP_CHRISTUS = AST_CAP_CHRISTUS
	assert EXS_IFACE_CAP_ALLOC = AST_CAP_ALLOC
	assert EXS_IFACE_CAP_AMBITUS = AST_CAP_AMBITUS
	assert EXS_IFACE_CAP_HOROLOGIUM = AST_CAP_HOROLOGIUM
	assert EXS_IFACE_CAP_ARCHIVUM = AST_CAP_ARCHIVUM
	assert EXS_IFACE_CAP_RETE = AST_CAP_RETE
	assert EXS_IFACE_CAP_FORTUNA = AST_CAP_FORTUNA

	assert EXS_IFACE_CAP_FILUM = AST_CAP_FILUM
end if

; =============================================================================
; PART B -- the pre-seeded declarations
; =============================================================================
; Emitted only when the includer defines EXS_IFACE_EMIT_DECLS, so that a
; fixture can take part A's constants without taking bytes it has no segment
; for.
;
; [UNTESTED] and provisional. `checker/resolve/` does not exist; when it does,
; its own `Decl` record wins and this serialization changes to match. What
; must NOT change is part A: those are the layout facts the blob enforces.
;
; RECORD (36 bytes, fixed width -- an index into the table is a decl id):
;   +0  u8   kind          EXS_IFACE_K_*
;   +1  u8   flags         EXS_IFACE_F_*
;   +2  u8   atom          EXS_IFACE_CAP_* for a capability-typed thing, else 0
;   +3  u8   reserved      0
;   +4  u32  name_off      byte offset into exsrt_iface_nomina
;   +8  u32  name_len
;   +12 u32  sym_off       byte offset of the PRELUDE SYMBOL, 0 = none
;   +16 u32  sym_len
;   +20 u32  parent        index of the owning decl, or EXS_IFACE_NULLUS
;   +24 u32  sig_off       byte offset into exsrt_iface_signa, or EXS_IFACE_NULLUS
;   +28 u32  extent        STRUCT: byte size. FIELD: byte offset. else 0
;   +32 u32  align         STRUCT/FIELD: alignment. else 0
;
; ORDER IS INSERTION ORDER and is part of the contract: a decl id is an index
; into this table, so permuting the rows renumbers every reference to them
; (CLAUDE.md, "Determinism is not optional").

EXS_IFACE_NULLUS	= 0xFFFFFFFF
EXS_IFACE_DECL_SIZE	= 36

; Row indices, so that a `parent` can be written by name.
EXS_IFACE_D_SCRIPTOR		= 0
EXS_IFACE_D_SCRIPTOR_A		= 1
EXS_IFACE_D_SCRIPTOR_DESCRIPTOR	= 2
EXS_IFACE_D_CHRISTUS_AMBITUS	= 3
EXS_IFACE_D_AD_EXITUM		= 4
EXS_IFACE_D_SCRIBE		= 5
EXS_IFACE_D_ALLOC_NOVUM		= 6
EXS_IFACE_D_SCRIBE_OCTETUM	= 7	; APPENDED, not inserted next to row 5:
					; an insertion renumbers alloc (above)
EXS_IFACE_D_LECTOR		= 8	; APPENDED for the same reason: a decl id
EXS_IFACE_D_AB_INTROITU		= 9	; is an INDEX into the table below, so a
EXS_IFACE_D_LEGE_OCTETO		= 10	; row next to `Scriptor`'s would renumber
					; every reference to rows 1-7
; ADR 0017 stage 2, APPENDED in one block for the same reason.
EXS_IFACE_D_DIRECTORIUM		= 11
EXS_IFACE_D_CHRISTUS_ARCHIVUM	= 12
EXS_IFACE_D_AD_RADICEM		= 13
EXS_IFACE_D_INFRA		= 14
EXS_IFACE_D_LEGE_EX		= 15
EXS_IFACE_D_CREA		= 16
EXS_IFACE_D_LECTORIUM		= 17
EXS_IFACE_D_EXLEGE_OCTETO	= 18
EXS_IFACE_D_SCRIPTORIUM		= 19
EXS_IFACE_D_INSCRIBE		= 20
EXS_IFACE_D_INSCRIBE_OCTETO	= 21
; spec §4.6: the bulk pair, APPENDED for the same reason as every row
; above. `scribe_octetos` writes n bytes from a buffer to a Scriptor;
; `lege_octetos` reads n bytes into one from a Lector. Both take a
; `&acies<u8, 0>` (length-polymorphic, EXS-E0312 when n exceeds the
; extent) and the length n. The authority is the RECEIVER's mark, same
; as the one-byte pair, so the function rows bear no capability.
EXS_IFACE_D_SCRIBE_OCTETOS	= 22
EXS_IFACE_D_LEGE_OCTETOS	= 23
; ADR 0023: explicit clocks (horologium), APPENDED in one block.
EXS_IFACE_D_CHRISTUS_HOROLOGIUM	= 24
EXS_IFACE_D_HOROLOGIUM		= 25
EXS_IFACE_D_MONOTONICUM		= 26
EXS_IFACE_D_NUNC_NS		= 27
EXS_IFACE_D_DORMI_NS		= 28
EXS_IFACE_D_HOROLOGIUM_MURALE	= 29
EXS_IFACE_D_MURALE		= 30
EXS_IFACE_D_EPOCHA_NS		= 31
; ADR 0024: explicit CSPRNG capability (`fortuna`, spec §4.6). APPENDED for
; insertion-order stability.
EXS_IFACE_D_CHRISTUS_FORTUNA	= 32
EXS_IFACE_D_IMPLE_OCTETOS	= 33
EXS_IFACE_D_ALEA_U64		= 34
EXS_IFACE_D_ALEA_U32		= 35
; ADR 0025: native IPv4 networking capability (`rete`), APPENDED in one block.
EXS_IFACE_D_CHRISTUS_RETE		= 36
EXS_IFACE_D_AUSCULTATOR		= 37
EXS_IFACE_D_AUSCULTA		= 38
EXS_IFACE_D_AUSC_PORTUS		= 39
EXS_IFACE_D_ACCIPE		= 40
EXS_IFACE_D_AUSC_PARATUS	= 41
EXS_IFACE_D_AUSC_CLAUDE		= 42
EXS_IFACE_D_CONNEXIO		= 43
EXS_IFACE_D_CONNECTE		= 44
EXS_IFACE_D_MITTE		= 45
EXS_IFACE_D_RECIPE		= 46
EXS_IFACE_D_CONN_PARATUS	= 47
EXS_IFACE_D_CONN_CLAUDE		= 48
EXS_IFACE_D_DATAGRAMMA		= 49
EXS_IFACE_D_LIGA		= 50
EXS_IFACE_D_DATA_PORTUS		= 51
EXS_IFACE_D_MITTE_AD		= 52
EXS_IFACE_D_RECIPE_EX		= 53
EXS_IFACE_D_DATA_PARATUS	= 54
EXS_IFACE_D_DATA_CLAUDE		= 55

; ADR 0027 -- `Filum` threading, atomics, futex mutex, and epoll/eventfd2 reactor
EXS_IFACE_D_CHRISTUS_FILUM	= 56
EXS_IFACE_D_OPERARIUS		= 57
EXS_IFACE_D_OPERARIUS_PARERE	= 58
EXS_IFACE_D_OPERARIUS_IUNGE	= 59
EXS_IFACE_D_ATOMICUS		= 60
EXS_IFACE_D_ATOMICUS_CREA	= 61
EXS_IFACE_D_ATOMICUS_CLAVIS	= 62
EXS_IFACE_D_ATOMICUS_APERI	= 63
EXS_IFACE_D_ATOMICUS_LEGE	= 64
EXS_IFACE_D_ATOMICUS_PONE	= 65
EXS_IFACE_D_ATOMICUS_ADDE	= 66
EXS_IFACE_D_ATOMICUS_COMMUTA	= 67
EXS_IFACE_D_ATOMICUS_LIBERA	= 68
EXS_IFACE_D_CLAUSTRUM		= 69
EXS_IFACE_D_CLAUSTRUM_CREA	= 70
EXS_IFACE_D_CLAUSTRUM_CLAVIS	= 71
EXS_IFACE_D_CLAUSTRUM_APERI	= 72
EXS_IFACE_D_CLAUSTRUM_OBSERA	= 73
EXS_IFACE_D_CLAUSTRUM_RESERA	= 74
EXS_IFACE_D_CLAUSTRUM_LIBERA	= 75
EXS_IFACE_D_SIGNUM		= 76
EXS_IFACE_D_SIGNUM_CREA		= 77
EXS_IFACE_D_SIGNUM_CLAVIS	= 78
EXS_IFACE_D_SIGNUM_APERI	= 79
EXS_IFACE_D_SIGNUM_SIGNA	= 80
EXS_IFACE_D_SIGNUM_HAURI	= 81
EXS_IFACE_D_SIGNUM_CLAUDE	= 82
EXS_IFACE_D_REACTOR		= 83
EXS_IFACE_D_REACTOR_CREA	= 84
EXS_IFACE_D_REACTOR_INSCRIBE	= 85
EXS_IFACE_D_REACTOR_EXIME	= 86
EXS_IFACE_D_REACTOR_EXPECTA	= 87
EXS_IFACE_D_REACTOR_CLAUDE	= 88
EXS_IFACE_DECL_COUNT		= 89

if defined EXS_IFACE_EMIT_DECLS

; ---- the name pool ----------------------------------------------------------
; UTF-8, NFC, no separators; every reference is (offset, length). All ASCII
; today; spec 8.1's NFC rule makes byte comparison the whole of identity.
exsrt_iface_nomina:
  .Scriptor		= $ - exsrt_iface_nomina
	db 'Scriptor'
  .Scriptor_len		= $ - exsrt_iface_nomina - .Scriptor
  .a			= $ - exsrt_iface_nomina
	db 'a'
  .a_len		= $ - exsrt_iface_nomina - .a
  .descriptor		= $ - exsrt_iface_nomina
	db 'descriptor'
  .descriptor_len	= $ - exsrt_iface_nomina - .descriptor
  .ambitus		= $ - exsrt_iface_nomina
	db 'ambitus'
  .ambitus_len		= $ - exsrt_iface_nomina - .ambitus
  .ad_exitum		= $ - exsrt_iface_nomina
	db 'ad_exitum'
  .ad_exitum_len	= $ - exsrt_iface_nomina - .ad_exitum
  .scribe		= $ - exsrt_iface_nomina
	db 'scribe'
  .scribe_len		= $ - exsrt_iface_nomina - .scribe
  .alloc		= $ - exsrt_iface_nomina
	db 'alloc'
  .alloc_len		= $ - exsrt_iface_nomina - .alloc
  .scribe_octeto	= $ - exsrt_iface_nomina
	db 'scribe_octeto'
  .scribe_octeto_len	= $ - exsrt_iface_nomina - .scribe_octeto
  .Lector		= $ - exsrt_iface_nomina
	db 'Lector'
  .Lector_len		= $ - exsrt_iface_nomina - .Lector
  .ab_introitu		= $ - exsrt_iface_nomina
	db 'ab_introitu'
  .ab_introitu_len	= $ - exsrt_iface_nomina - .ab_introitu
  .lege_octeto		= $ - exsrt_iface_nomina
	db 'lege_octeto'
  .lege_octeto_len	= $ - exsrt_iface_nomina - .lege_octeto
  .Directorium		= $ - exsrt_iface_nomina
	db 'Directorium'
  .Directorium_len	= $ - exsrt_iface_nomina - .Directorium
  .archivum		= $ - exsrt_iface_nomina
	db 'archivum'
  .archivum_len		= $ - exsrt_iface_nomina - .archivum
  .ad_radicem		= $ - exsrt_iface_nomina
	db 'ad_radicem'
  .ad_radicem_len	= $ - exsrt_iface_nomina - .ad_radicem
  .infra		= $ - exsrt_iface_nomina
	db 'infra'
  .infra_len		= $ - exsrt_iface_nomina - .infra
  .lege_ex		= $ - exsrt_iface_nomina
	db 'lege_ex'
  .lege_ex_len		= $ - exsrt_iface_nomina - .lege_ex
  .crea			= $ - exsrt_iface_nomina
	db 'crea'
  .crea_len		= $ - exsrt_iface_nomina - .crea
  .Lectorium		= $ - exsrt_iface_nomina
	db 'Lectorium'
  .Lectorium_len	= $ - exsrt_iface_nomina - .Lectorium
  .exlege_octeto	= $ - exsrt_iface_nomina
	db 'exlege_octeto'
  .exlege_octeto_len	= $ - exsrt_iface_nomina - .exlege_octeto
  .Scriptorium		= $ - exsrt_iface_nomina
	db 'Scriptorium'
  .Scriptorium_len	= $ - exsrt_iface_nomina - .Scriptorium
  .inscribe		= $ - exsrt_iface_nomina
	db 'inscribe'
  .inscribe_len		= $ - exsrt_iface_nomina - .inscribe
  .inscribe_octeto	= $ - exsrt_iface_nomina
	db 'inscribe_octeto'
  .inscribe_octeto_len	= $ - exsrt_iface_nomina - .inscribe_octeto
  ; spec §4.6: the bulk pair's names. Appended, like every row.
  .scribe_octetos	= $ - exsrt_iface_nomina
	db 'scribe_octetos'
  .scribe_octetos_len	= $ - exsrt_iface_nomina - .scribe_octetos
  .lege_octetos		= $ - exsrt_iface_nomina
	db 'lege_octetos'
  .lege_octetos_len	= $ - exsrt_iface_nomina - .lege_octetos
  ; ADR 0023: explicit clocks surface names.
  .horologium		= $ - exsrt_iface_nomina
	db 'horologium'
  .horologium_len	= $ - exsrt_iface_nomina - .horologium
  .Horologium		= $ - exsrt_iface_nomina
	db 'Horologium'
  .Horologium_len	= $ - exsrt_iface_nomina - .Horologium
  .monotonicum		= $ - exsrt_iface_nomina
	db 'monotonicum'
  .monotonicum_len	= $ - exsrt_iface_nomina - .monotonicum
  .nunc_ns		= $ - exsrt_iface_nomina
	db 'nunc_ns'
  .nunc_ns_len		= $ - exsrt_iface_nomina - .nunc_ns
  .dormi_ns		= $ - exsrt_iface_nomina
	db 'dormi_ns'
  .dormi_ns_len		= $ - exsrt_iface_nomina - .dormi_ns
  .HorologiumMurale	= $ - exsrt_iface_nomina
	db 'HorologiumMurale'
  .HorologiumMurale_len	= $ - exsrt_iface_nomina - .HorologiumMurale
  .murale		= $ - exsrt_iface_nomina
	db 'murale'
  .murale_len		= $ - exsrt_iface_nomina - .murale
  .epocha_ns		= $ - exsrt_iface_nomina
	db 'epocha_ns'
  .epocha_ns_len	= $ - exsrt_iface_nomina - .epocha_ns
  ; ---- prelude symbols. The label in the blob carries emit.inc's `bfausr_`
  ; prefix (runtime.md 2.2); the IR names the short form, and the emitter
  ; prints the prefix. These are the SHORT forms.
  .sym_christus_ambitus	= $ - exsrt_iface_nomina
	db 'exsrt_christus_ambitus'
  .sym_christus_ambitus_len = $ - exsrt_iface_nomina - .sym_christus_ambitus
  .sym_ad_exitum	= $ - exsrt_iface_nomina
	db 'exsrt_scriptor_ad_exitum'
  .sym_ad_exitum_len	= $ - exsrt_iface_nomina - .sym_ad_exitum
  .sym_scribe		= $ - exsrt_iface_nomina
	db 'exsrt_scriptor_scribe'
  .sym_scribe_len	= $ - exsrt_iface_nomina - .sym_scribe
  .sym_alloc_novum	= $ - exsrt_iface_nomina
	db 'exsrt_alloc_novum'
  .sym_alloc_novum_len	= $ - exsrt_iface_nomina - .sym_alloc_novum
  .sym_scribe_octeto	= $ - exsrt_iface_nomina
	db 'exsrt_scriptor_scribe_octeto'
  .sym_scribe_octeto_len = $ - exsrt_iface_nomina - .sym_scribe_octeto
  .sym_ab_introitu	= $ - exsrt_iface_nomina
	db 'exsrt_lector_ab_introitu'
  .sym_ab_introitu_len	= $ - exsrt_iface_nomina - .sym_ab_introitu
  .sym_lege_octeto	= $ - exsrt_iface_nomina
	db 'exsrt_lector_lege_octeto'
  .sym_lege_octeto_len	= $ - exsrt_iface_nomina - .sym_lege_octeto
  .sym_christus_archivum	= $ - exsrt_iface_nomina
	db 'exsrt_christus_archivum'
  .sym_christus_archivum_len = $ - exsrt_iface_nomina - .sym_christus_archivum
  .sym_ad_radicem	= $ - exsrt_iface_nomina
	db 'exsrt_directorium_ad_radicem'
  .sym_ad_radicem_len	= $ - exsrt_iface_nomina - .sym_ad_radicem
  .sym_infra		= $ - exsrt_iface_nomina
	db 'exsrt_directorium_infra'
  .sym_infra_len	= $ - exsrt_iface_nomina - .sym_infra
  .sym_lege_ex		= $ - exsrt_iface_nomina
	db 'exsrt_directorium_lege_ex'
  .sym_lege_ex_len	= $ - exsrt_iface_nomina - .sym_lege_ex
  .sym_crea		= $ - exsrt_iface_nomina
	db 'exsrt_directorium_crea'
  .sym_crea_len		= $ - exsrt_iface_nomina - .sym_crea
  .sym_exlege_octeto	= $ - exsrt_iface_nomina
	db 'exsrt_lectorium_exlege_octeto'
  .sym_exlege_octeto_len = $ - exsrt_iface_nomina - .sym_exlege_octeto
  .sym_inscribe		= $ - exsrt_iface_nomina
	db 'exsrt_scriptorium_inscribe'
  .sym_inscribe_len	= $ - exsrt_iface_nomina - .sym_inscribe
  .sym_inscribe_octeto	= $ - exsrt_iface_nomina
	db 'exsrt_scriptorium_inscribe_octeto'
  .sym_inscribe_octeto_len = $ - exsrt_iface_nomina - .sym_inscribe_octeto
  .sym_scribe_octetos	= $ - exsrt_iface_nomina
	db 'exsrt_scriptor_scribe_octetos'
  .sym_scribe_octetos_len = $ - exsrt_iface_nomina - .sym_scribe_octetos
  .sym_lege_octetos	= $ - exsrt_iface_nomina
	db 'exsrt_lector_lege_octetos'
  .sym_lege_octetos_len	= $ - exsrt_iface_nomina - .sym_lege_octetos
  .sym_christus_horologium	= $ - exsrt_iface_nomina
	db 'exsrt_christus_horologium'
  .sym_christus_horologium_len	= $ - exsrt_iface_nomina - .sym_christus_horologium
  .sym_monotonicum		= $ - exsrt_iface_nomina
	db 'exsrt_horologium_monotonicum'
  .sym_monotonicum_len		= $ - exsrt_iface_nomina - .sym_monotonicum
  .sym_nunc_ns			= $ - exsrt_iface_nomina
	db 'exsrt_horologium_nunc_ns'
  .sym_nunc_ns_len		= $ - exsrt_iface_nomina - .sym_nunc_ns
  .sym_dormi_ns			= $ - exsrt_iface_nomina
	db 'exsrt_horologium_dormi_ns'
  .sym_dormi_ns_len		= $ - exsrt_iface_nomina - .sym_dormi_ns
  .sym_murale			= $ - exsrt_iface_nomina
	db 'exsrt_horologium_murale'
  .sym_murale_len		= $ - exsrt_iface_nomina - .sym_murale
  .sym_epocha_ns		= $ - exsrt_iface_nomina
	db 'exsrt_horologium_epocha_ns'
  .sym_epocha_ns_len		= $ - exsrt_iface_nomina - .sym_epocha_ns
  ; ADR 0023: fortuna CSPRNG
  .fortuna		= $ - exsrt_iface_nomina
	db 'fortuna'
  .fortuna_len		= $ - exsrt_iface_nomina - .fortuna
  .imple_octetos	= $ - exsrt_iface_nomina
	db 'imple_octetos'
  .imple_octetos_len	= $ - exsrt_iface_nomina - .imple_octetos
  .alea_u64		= $ - exsrt_iface_nomina
	db 'alea_u64'
  .alea_u64_len		= $ - exsrt_iface_nomina - .alea_u64
  .alea_u32		= $ - exsrt_iface_nomina
	db 'alea_u32'
  .alea_u32_len		= $ - exsrt_iface_nomina - .alea_u32
  .sym_christus_fortuna	= $ - exsrt_iface_nomina
	db 'exsrt_christus_fortuna'
  .sym_christus_fortuna_len = $ - exsrt_iface_nomina - .sym_christus_fortuna
  .sym_imple_octetos	= $ - exsrt_iface_nomina
	db 'exsrt_fortuna_imple_octetos'
  .sym_imple_octetos_len = $ - exsrt_iface_nomina - .sym_imple_octetos
  .sym_alea_u64		= $ - exsrt_iface_nomina
	db 'exsrt_fortuna_alea_u64'
  .sym_alea_u64_len	= $ - exsrt_iface_nomina - .sym_alea_u64
  .sym_alea_u32		= $ - exsrt_iface_nomina
	db 'exsrt_fortuna_alea_u32'
  .sym_alea_u32_len	= $ - exsrt_iface_nomina - .sym_alea_u32
  ; ADR 0023: `rete` names.
  .rete			= $ - exsrt_iface_nomina
	db 'rete'
  .rete_len		= $ - exsrt_iface_nomina - .rete
  .Auscultator		= $ - exsrt_iface_nomina
	db 'Auscultator'
  .Auscultator_len	= $ - exsrt_iface_nomina - .Auscultator
  .ausculta		= $ - exsrt_iface_nomina
	db 'ausculta'
  .ausculta_len		= $ - exsrt_iface_nomina - .ausculta
  .portus		= $ - exsrt_iface_nomina
	db 'portus'
  .portus_len		= $ - exsrt_iface_nomina - .portus
  .accipe		= $ - exsrt_iface_nomina
	db 'accipe'
  .accipe_len		= $ - exsrt_iface_nomina - .accipe
  .paratus		= $ - exsrt_iface_nomina
	db 'paratus'
  .paratus_len		= $ - exsrt_iface_nomina - .paratus
  .claude		= $ - exsrt_iface_nomina
	db 'claude'
  .claude_len		= $ - exsrt_iface_nomina - .claude
  .Connexio		= $ - exsrt_iface_nomina
	db 'Connexio'
  .Connexio_len		= $ - exsrt_iface_nomina - .Connexio
  .connecte		= $ - exsrt_iface_nomina
	db 'connecte'
  .connecte_len		= $ - exsrt_iface_nomina - .connecte
  .mitte		= $ - exsrt_iface_nomina
	db 'mitte'
  .mitte_len		= $ - exsrt_iface_nomina - .mitte
  .recipe		= $ - exsrt_iface_nomina
	db 'recipe'
  .recipe_len		= $ - exsrt_iface_nomina - .recipe
  .Datagramma		= $ - exsrt_iface_nomina
	db 'Datagramma'
  .Datagramma_len	= $ - exsrt_iface_nomina - .Datagramma
  .liga			= $ - exsrt_iface_nomina
	db 'liga'
  .liga_len		= $ - exsrt_iface_nomina - .liga
  .mitte_ad		= $ - exsrt_iface_nomina
	db 'mitte_ad'
  .mitte_ad_len		= $ - exsrt_iface_nomina - .mitte_ad
  .recipe_ex		= $ - exsrt_iface_nomina
	db 'recipe_ex'
  .recipe_ex_len	= $ - exsrt_iface_nomina - .recipe_ex
  ; ADR 0023: `rete` prelude symbols.
  .sym_christus_rete	= $ - exsrt_iface_nomina
	db 'exsrt_christus_rete'
  .sym_christus_rete_len	= $ - exsrt_iface_nomina - .sym_christus_rete
  .sym_ausculta		= $ - exsrt_iface_nomina
	db 'exsrt_auscultator_ausculta'
  .sym_ausculta_len	= $ - exsrt_iface_nomina - .sym_ausculta
  .sym_rete_portus	= $ - exsrt_iface_nomina
	db 'exsrt_rete_portus'
  .sym_rete_portus_len	= $ - exsrt_iface_nomina - .sym_rete_portus
  .sym_accipe		= $ - exsrt_iface_nomina
	db 'exsrt_auscultator_accipe'
  .sym_accipe_len	= $ - exsrt_iface_nomina - .sym_accipe
  .sym_rete_paratus	= $ - exsrt_iface_nomina
	db 'exsrt_rete_paratus'
  .sym_rete_paratus_len	= $ - exsrt_iface_nomina - .sym_rete_paratus
  .sym_rete_claude	= $ - exsrt_iface_nomina
	db 'exsrt_rete_claude'
  .sym_rete_claude_len	= $ - exsrt_iface_nomina - .sym_rete_claude
  .sym_connecte		= $ - exsrt_iface_nomina
	db 'exsrt_connexio_connecte'
  .sym_connecte_len	= $ - exsrt_iface_nomina - .sym_connecte
  .sym_mitte		= $ - exsrt_iface_nomina
	db 'exsrt_connexio_mitte'
  .sym_mitte_len	= $ - exsrt_iface_nomina - .sym_mitte
  .sym_recipe		= $ - exsrt_iface_nomina
	db 'exsrt_connexio_recipe'
  .sym_recipe_len	= $ - exsrt_iface_nomina - .sym_recipe
  .sym_liga		= $ - exsrt_iface_nomina
	db 'exsrt_datagramma_liga'
  .sym_liga_len		= $ - exsrt_iface_nomina - .sym_liga
  .sym_mitte_ad		= $ - exsrt_iface_nomina
	db 'exsrt_datagramma_mitte_ad'
  .sym_mitte_ad_len	= $ - exsrt_iface_nomina - .sym_mitte_ad
  .sym_recipe_ex	= $ - exsrt_iface_nomina
	db 'exsrt_datagramma_recipe_ex'
  .sym_recipe_ex_len	= $ - exsrt_iface_nomina - .sym_recipe_ex

  ; ---- ADR 0027 Filum names & runtime symbols ----
  .filum		= $ - exsrt_iface_nomina
	db 'filum'
  .filum_len		= $ - exsrt_iface_nomina - .filum
  .Operarius		= $ - exsrt_iface_nomina
	db 'Operarius'
  .Operarius_len	= $ - exsrt_iface_nomina - .Operarius
  .parere		= $ - exsrt_iface_nomina
	db 'parere'
  .parere_len		= $ - exsrt_iface_nomina - .parere
  .iunge		= $ - exsrt_iface_nomina
	db 'iunge'
  .iunge_len		= $ - exsrt_iface_nomina - .iunge
  .Atomicus		= $ - exsrt_iface_nomina
	db 'Atomicus'
  .Atomicus_len		= $ - exsrt_iface_nomina - .Atomicus
  .crea_atomicum	= $ - exsrt_iface_nomina
	db 'crea_atomicum'
  .crea_atomicum_len	= $ - exsrt_iface_nomina - .crea_atomicum
  .clavis_atomici	= $ - exsrt_iface_nomina
	db 'clavis_atomici'
  .clavis_atomici_len	= $ - exsrt_iface_nomina - .clavis_atomici
  .aperi_atomicum	= $ - exsrt_iface_nomina
	db 'aperi_atomicum'
  .aperi_atomicum_len	= $ - exsrt_iface_nomina - .aperi_atomicum
  .lege_atomicum	= $ - exsrt_iface_nomina
	db 'lege_atomicum'
  .lege_atomicum_len	= $ - exsrt_iface_nomina - .lege_atomicum
  .pone_atomicum	= $ - exsrt_iface_nomina
	db 'pone_atomicum'
  .pone_atomicum_len	= $ - exsrt_iface_nomina - .pone_atomicum
  .adde_atomicum	= $ - exsrt_iface_nomina
	db 'adde_atomicum'
  .adde_atomicum_len	= $ - exsrt_iface_nomina - .adde_atomicum
  .commuta_atomicum	= $ - exsrt_iface_nomina
	db 'commuta_atomicum'
  .commuta_atomicum_len	= $ - exsrt_iface_nomina - .commuta_atomicum
  .libera_atomicum	= $ - exsrt_iface_nomina
	db 'libera_atomicum'
  .libera_atomicum_len	= $ - exsrt_iface_nomina - .libera_atomicum
  .Claustrum		= $ - exsrt_iface_nomina
	db 'Claustrum'
  .Claustrum_len	= $ - exsrt_iface_nomina - .Claustrum
  .crea_claustrum	= $ - exsrt_iface_nomina
	db 'crea_claustrum'
  .crea_claustrum_len	= $ - exsrt_iface_nomina - .crea_claustrum
  .clavis_claustri	= $ - exsrt_iface_nomina
	db 'clavis_claustri'
  .clavis_claustri_len	= $ - exsrt_iface_nomina - .clavis_claustri
  .aperi_claustrum	= $ - exsrt_iface_nomina
	db 'aperi_claustrum'
  .aperi_claustrum_len	= $ - exsrt_iface_nomina - .aperi_claustrum
  .obsera		= $ - exsrt_iface_nomina
	db 'obsera'
  .obsera_len		= $ - exsrt_iface_nomina - .obsera
  .resera		= $ - exsrt_iface_nomina
	db 'resera'
  .resera_len		= $ - exsrt_iface_nomina - .resera
  .libera_claustrum	= $ - exsrt_iface_nomina
	db 'libera_claustrum'
  .libera_claustrum_len	= $ - exsrt_iface_nomina - .libera_claustrum
  .Signum		= $ - exsrt_iface_nomina
	db 'Signum'
  .Signum_len		= $ - exsrt_iface_nomina - .Signum
  .crea_signum		= $ - exsrt_iface_nomina
	db 'crea_signum'
  .crea_signum_len	= $ - exsrt_iface_nomina - .crea_signum
  .clavis_signi		= $ - exsrt_iface_nomina
	db 'clavis_signi'
  .clavis_signi_len	= $ - exsrt_iface_nomina - .clavis_signi
  .aperi_signum		= $ - exsrt_iface_nomina
	db 'aperi_signum'
  .aperi_signum_len	= $ - exsrt_iface_nomina - .aperi_signum
  .signa		= $ - exsrt_iface_nomina
	db 'signa'
  .signa_len		= $ - exsrt_iface_nomina - .signa
  .hauri		= $ - exsrt_iface_nomina
	db 'hauri'
  .hauri_len		= $ - exsrt_iface_nomina - .hauri
  .claude_signum	= $ - exsrt_iface_nomina
	db 'claude_signum'
  .claude_signum_len	= $ - exsrt_iface_nomina - .claude_signum
  .Reactor		= $ - exsrt_iface_nomina
	db 'Reactor'
  .Reactor_len		= $ - exsrt_iface_nomina - .Reactor
  .crea_reactorem	= $ - exsrt_iface_nomina
	db 'crea_reactorem'
  .crea_reactorem_len	= $ - exsrt_iface_nomina - .crea_reactorem
  .inscribe_signum	= $ - exsrt_iface_nomina
	db 'inscribe_signum'
  .inscribe_signum_len	= $ - exsrt_iface_nomina - .inscribe_signum
  .exime_signum		= $ - exsrt_iface_nomina
	db 'exime_signum'
  .exime_signum_len	= $ - exsrt_iface_nomina - .exime_signum
  .expecta		= $ - exsrt_iface_nomina
	db 'expecta'
  .expecta_len		= $ - exsrt_iface_nomina - .expecta
  .claude_reactorem	= $ - exsrt_iface_nomina
	db 'claude_reactorem'
  .claude_reactorem_len	= $ - exsrt_iface_nomina - .claude_reactorem

  .sym_christus_filum	= $ - exsrt_iface_nomina
	db 'exsrt_christus_filum'
  .sym_christus_filum_len	= $ - exsrt_iface_nomina - .sym_christus_filum
  .sym_operarius_parere	= $ - exsrt_iface_nomina
	db 'exsrt_operarius_parere'
  .sym_operarius_parere_len = $ - exsrt_iface_nomina - .sym_operarius_parere
  .sym_operarius_iunge	= $ - exsrt_iface_nomina
	db 'exsrt_operarius_iunge'
  .sym_operarius_iunge_len = $ - exsrt_iface_nomina - .sym_operarius_iunge
  .sym_atomicus_crea	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_crea'
  .sym_atomicus_crea_len = $ - exsrt_iface_nomina - .sym_atomicus_crea
  .sym_atomicus_clavis	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_clavis'
  .sym_atomicus_clavis_len = $ - exsrt_iface_nomina - .sym_atomicus_clavis
  .sym_atomicus_aperi	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_aperi'
  .sym_atomicus_aperi_len = $ - exsrt_iface_nomina - .sym_atomicus_aperi
  .sym_atomicus_lege	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_lege'
  .sym_atomicus_lege_len = $ - exsrt_iface_nomina - .sym_atomicus_lege
  .sym_atomicus_pone	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_pone'
  .sym_atomicus_pone_len = $ - exsrt_iface_nomina - .sym_atomicus_pone
  .sym_atomicus_adde	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_adde'
  .sym_atomicus_adde_len = $ - exsrt_iface_nomina - .sym_atomicus_adde
  .sym_atomicus_commuta	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_commuta'
  .sym_atomicus_commuta_len = $ - exsrt_iface_nomina - .sym_atomicus_commuta
  .sym_atomicus_libera	= $ - exsrt_iface_nomina
	db 'exsrt_atomicus_libera'
  .sym_atomicus_libera_len = $ - exsrt_iface_nomina - .sym_atomicus_libera
  .sym_claustrum_crea	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_crea'
  .sym_claustrum_crea_len = $ - exsrt_iface_nomina - .sym_claustrum_crea
  .sym_claustrum_clavis	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_clavis'
  .sym_claustrum_clavis_len = $ - exsrt_iface_nomina - .sym_claustrum_clavis
  .sym_claustrum_aperi	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_aperi'
  .sym_claustrum_aperi_len = $ - exsrt_iface_nomina - .sym_claustrum_aperi
  .sym_claustrum_obsera	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_obsera'
  .sym_claustrum_obsera_len = $ - exsrt_iface_nomina - .sym_claustrum_obsera
  .sym_claustrum_resera	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_resera'
  .sym_claustrum_resera_len = $ - exsrt_iface_nomina - .sym_claustrum_resera
  .sym_claustrum_libera	= $ - exsrt_iface_nomina
	db 'exsrt_claustrum_libera'
  .sym_claustrum_libera_len = $ - exsrt_iface_nomina - .sym_claustrum_libera
  .sym_signum_crea	= $ - exsrt_iface_nomina
	db 'exsrt_signum_crea'
  .sym_signum_crea_len	= $ - exsrt_iface_nomina - .sym_signum_crea
  .sym_signum_clavis	= $ - exsrt_iface_nomina
	db 'exsrt_signum_clavis'
  .sym_signum_clavis_len = $ - exsrt_iface_nomina - .sym_signum_clavis
  .sym_signum_aperi	= $ - exsrt_iface_nomina
	db 'exsrt_signum_aperi'
  .sym_signum_aperi_len	= $ - exsrt_iface_nomina - .sym_signum_aperi
  .sym_signum_signa	= $ - exsrt_iface_nomina
	db 'exsrt_signum_signa'
  .sym_signum_signa_len	= $ - exsrt_iface_nomina - .sym_signum_signa
  .sym_signum_hauri	= $ - exsrt_iface_nomina
	db 'exsrt_signum_hauri'
  .sym_signum_hauri_len	= $ - exsrt_iface_nomina - .sym_signum_hauri
  .sym_signum_claude	= $ - exsrt_iface_nomina
	db 'exsrt_signum_claude'
  .sym_signum_claude_len = $ - exsrt_iface_nomina - .sym_signum_claude
  .sym_reactor_crea	= $ - exsrt_iface_nomina
	db 'exsrt_reactor_crea'
  .sym_reactor_crea_len	= $ - exsrt_iface_nomina - .sym_reactor_crea
  .sym_reactor_inscribe	= $ - exsrt_iface_nomina
	db 'exsrt_reactor_inscribe'
  .sym_reactor_inscribe_len = $ - exsrt_iface_nomina - .sym_reactor_inscribe
  .sym_reactor_exime	= $ - exsrt_iface_nomina
	db 'exsrt_reactor_exime'
  .sym_reactor_exime_len = $ - exsrt_iface_nomina - .sym_reactor_exime
  .sym_reactor_expecta	= $ - exsrt_iface_nomina
	db 'exsrt_reactor_expecta'
  .sym_reactor_expecta_len = $ - exsrt_iface_nomina - .sym_reactor_expecta
  .sym_reactor_claude	= $ - exsrt_iface_nomina
	db 'exsrt_reactor_claude'
  .sym_reactor_claude_len = $ - exsrt_iface_nomina - .sym_reactor_claude
EXS_IFACE_NOMINA_LEN = $ - exsrt_iface_nomina

; ---- signature pool ---------------------------------------------------------
; One record per signature: `db nparams, ret, param0, ...` in IR terms, so an
; aggregate return is already spelled as the hidden leading `ptr` IR 2.9
; passes and a `-> void`.
exsrt_iface_signa:
  .christus_ambitus	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR			; (ptr) -> ptr
  .ad_exitum		= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ptr ptr) -> void:
								; hidden return ptr first,
								; then `a`
  .scribe		= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ptr ptr) -> u64:
								; both aggregates by ptr
  .alloc_novum		= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64	; (ptr u64) -> ptr
  .scribe_octeto	= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_U8
								; (ptr u8) -> u64:
								; the Scriptor by ptr,
								; the byte by value
  .ab_introitu		= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ptr ptr) -> void:
								; `ad_exitum`'s shape --
								; hidden return ptr first,
								; then `a`
  .lege_octeto		= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_U16, EXS_IFACE_T_PTR	; (ptr) -> u16: the Lector by
						; ptr, the byte-or-256 by value
  ; ---- ADR 0017. Every one but `archivum` returns an `eventus<_, erratum>`,
  ; an aggregate, so each is spelled with the hidden return `ptr` FIRST, then
  ; the receiver (or, for the associated `ad_radicem`, the atom), then the
  ; declared arguments -- `__lwr_call_member`'s staging order.
  .christus_archivum	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR			; (ptr) -> ptr
  .ad_radicem		= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ret a via) -> void
  .directorium_via	= $ - exsrt_iface_signa			; infra, lege_ex, crea
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ret d via) -> void
  .exlege_octeto	= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ret r) -> void
  .inscribe		= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ret w t) -> void
  .inscribe_octeto	= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U8
								; (ret w b) -> void
  ; spec §4.6: the bulk pair's signatures.
  .scribe_octetos	= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
						; (ptr ptr u64) -> u64
  .lege_octetos		= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
						; (ptr ptr u64) -> u64
  ; ADR 0023: explicit clocks signatures.
  .christus_horologium	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR			; (ptr) -> ptr
  .horologium_ctor	= $ - exsrt_iface_signa			; monotonicum, murale
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR ; (ret h) -> void
  .horologium_ns	= $ - exsrt_iface_signa			; nunc_ns, epocha_ns
	db 1, EXS_IFACE_T_U64, EXS_IFACE_T_PTR			; (ptr) -> u64
  .dormi_ns		= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_U64	; (ptr u64) -> u64
  ; ADR 0023: fortuna CSPRNG
  .christus_fortuna	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR			; (ptr) -> ptr
  .imple_octetos	= $ - exsrt_iface_signa
	db 4, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
						; (ret f b n) -> void
  .alea_u64		= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_U64, EXS_IFACE_T_PTR			; (ptr) -> u64
  .alea_u32		= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_U32, EXS_IFACE_T_PTR			; (ptr) -> u32
  ; ADR 0023: `rete` signatures.
  .christus_rete		= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR			; (ptr) -> ptr
  .rete_addr		= $ - exsrt_iface_signa			; ausculta, connecte, liga
	db 4, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U32, EXS_IFACE_T_U16
								; (ret r ip portus) -> void
  .rete_unary		= $ - exsrt_iface_signa			; portus, accipe, claude
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR
								; (ret h) -> void
  .rete_paratus		= $ - exsrt_iface_signa			; paratus
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U32
								; (ret h ms) -> void
  .rete_buf		= $ - exsrt_iface_signa			; mitte, recipe, recipe_ex
	db 4, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
								; (ret h buf len) -> void
  .rete_buf_addr	= $ - exsrt_iface_signa			; mitte_ad
	db 6, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64, EXS_IFACE_T_U32, EXS_IFACE_T_U16
								; (ret u buf len ip portus) -> void

  ; ---- ADR 0027 Filum IR signatures ----
  .filum_ptr_ptr	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR					; (ptr) -> ptr
  .filum_parere		= $ - exsrt_iface_signa
	db 4, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
										; (ret, f, fn, arg) -> void
  .filum_ret_ptr	= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR		; (ret, recv/f) -> void
  .filum_ret_ptr_u64	= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
										; (ret, f/s, u64) -> void
  .filum_ptr_u64	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_U64, EXS_IFACE_T_PTR					; (ptr) -> u64
  .filum_ptr_u64_void	= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_U64		; (ptr, u64) -> void
  .filum_ptr_u64_u64	= $ - exsrt_iface_signa
	db 2, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_U64			; (ptr, u64) -> u64
  .filum_ptr_u64_u64_u64 = $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_U64, EXS_IFACE_T_PTR, EXS_IFACE_T_U64, EXS_IFACE_T_U64 ; (ptr, u64, u64) -> u64
  .filum_ptr_void	= $ - exsrt_iface_signa
	db 1, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR					; (ptr) -> void
  .filum_ret_ptr_ptr_u64 = $ - exsrt_iface_signa
	db 4, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_U64
										; (ret, r, s, tag) -> void
  .filum_ret_ptr_ptr	= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR ; (ret, r, s) -> void
  .filum_ret_ptr_i32	= $ - exsrt_iface_signa
	db 3, EXS_IFACE_T_VOID, EXS_IFACE_T_PTR, EXS_IFACE_T_PTR, EXS_IFACE_T_I32 ; (ret, r, ms) -> void
EXS_IFACE_SIGNA_LEN = $ - exsrt_iface_signa

; ---- the declarations -------------------------------------------------------
exsrt_iface_decls:

; 0: structura Scriptor { a: ambitus, descriptor: i32 }
;    Capability-bearing, mark {ambitus} (spec 4.3). Spec 4.3 says such a type
;    "must be declared so" and gives no syntax; CHK finding 7 has the checker
;    COMPUTE the mark, and for a prelude type this row simply states it.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Scriptor, exsrt_iface_nomina.Scriptor_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_SCRIPTOR_SIZE, EXS_IFACE_SCRIPTOR_ALIGN

; 1: Scriptor.a : ambitus
	db EXS_IFACE_K_FIELD, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_AMBITUS, 0
	dd exsrt_iface_nomina.a, exsrt_iface_nomina.a_len
	dd 0, 0
	dd EXS_IFACE_D_SCRIPTOR
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_SCRIPTOR_A, 8

; 2: Scriptor.descriptor : i32
	db EXS_IFACE_K_FIELD, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.descriptor, exsrt_iface_nomina.descriptor_len
	dd 0, 0
	dd EXS_IFACE_D_SCRIPTOR
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_SCRIPTOR_DESCRIPTOR, 4

; 3: functio ambitus(m: Christus) -> ambitus
;    The receiver is the first parameter (spec 8.6 decision 8), so
;    `m.ambitus()` is `ambitus(m)`. A CALL, not an intrinsic, under
;    runtime.md 2.2's rule: a name is an intrinsic iff its lowering has no
;    call form.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_AMBITUS, 0
	dd exsrt_iface_nomina.ambitus, exsrt_iface_nomina.ambitus_len
	dd exsrt_iface_nomina.sym_christus_ambitus, exsrt_iface_nomina.sym_christus_ambitus_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.christus_ambitus
	dd 0, 0

; 4: functio ad_exitum(a: ambitus) -> Scriptor, on Scriptor
;    Associated, not a method: `examples/initium.exsc` writes
;    `Scriptor.ad_exitum(a)`, with no receiver value.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.ad_exitum, exsrt_iface_nomina.ad_exitum_len
	dd exsrt_iface_nomina.sym_ad_exitum, exsrt_iface_nomina.sym_ad_exitum_len
	dd EXS_IFACE_D_SCRIPTOR
	dd exsrt_iface_signa.ad_exitum
	dd 0, 0

; 5: functio scribe(s: Scriptor, t: textus) -> mensura
;    [OPEN] spec 11 as amended says this returns `eventus<mensura>`; the
;    prelude returns the COUNT until `eventus` is inhabited
;    (docs/design/sum-types.md D1/D5), and that is what this row declares.
;    Marked APERTUM so the row cannot be mistaken for a settled signature.
;    The blocker is no longer syntax: D1's `typus ... = casus ...` parses and
;    builds, so what is missing is `eventus<T, E>` as a prelude declaration
;    (D5) and a value of it a program can construct.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.scribe, exsrt_iface_nomina.scribe_len
	dd exsrt_iface_nomina.sym_scribe, exsrt_iface_nomina.sym_scribe_len
	dd EXS_IFACE_D_SCRIPTOR
	dd exsrt_iface_signa.scribe
	dd 0, 0

; 6: functio alloc(m: Christus, n: mensura) -> alloc
;    [OPEN] the surface spelling and the unit of `n` (runtime.md 8); spec 4.5
;    says only that `sub alloc = a` binds an arena.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_ALLOC, 0
	dd exsrt_iface_nomina.alloc, exsrt_iface_nomina.alloc_len
	dd exsrt_iface_nomina.sym_alloc_novum, exsrt_iface_nomina.sym_alloc_novum_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.alloc_novum
	dd 0, 0

; 7: functio scribe_octeto(s: Scriptor, b: u8) -> mensura
;    docs/design/wire-codec.md D7. One byte, the low 8 bits of `b`, to `s`'s
;    descriptor -- the raw-byte writer a `textus` cannot be (spec 5.1: UTF-8).
;    Provisional for exactly `scribe`'s reason, and marked the same way:
;    APERTUM, returning the COUNT (1, or 0 on failure) until `eventus` is
;    inhabited (row 5's note, docs/design/sum-types.md D1/D5). A method on
;    `Scriptor` like row 5, not associated: `s` is the
;    receiver, so the checker gives it `scribe`'s shape and its row.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.scribe_octeto, exsrt_iface_nomina.scribe_octeto_len
	dd exsrt_iface_nomina.sym_scribe_octeto, exsrt_iface_nomina.sym_scribe_octeto_len
	dd EXS_IFACE_D_SCRIPTOR
	dd exsrt_iface_signa.scribe_octeto
	dd 0, 0

; 8: structura Lector { a: ambitus, descriptor: i32 }
;    `Scriptor`'s row, for the other direction. Capability-bearing, mark
;    {ambitus} (spec 4.3), stated here as row 0 states `Scriptor`'s -- and
;    with no FIELD rows after it, for the reason part A's Lector block gives.
;    The mark is therefore this row's `flags` and
;    checker/rows/compute.inc's `chk_row_pre_marks` byte, with no
;    `Lector.a : ambitus` row between them.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Lector, exsrt_iface_nomina.Lector_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_LECTOR_SIZE, EXS_IFACE_LECTOR_ALIGN

; 9: functio ab_introitu(a: ambitus) -> Lector, on Lector
;    Associated, not a method, exactly as `Scriptor.ad_exitum(a)` is: there is
;    no receiver value to have. Spec 3.1's qualifier rule wants an ABLATIVE
;    after the `_`, and `introitu` is the ablative of `introitus`, the
;    entrance -- `ab introitu`, "from the entrance", the preposition's own
;    case. (`ad_exitum`, row 4, writes the accusative; that mismatch predates
;    this row and is reported, not copied.)
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.ab_introitu, exsrt_iface_nomina.ab_introitu_len
	dd exsrt_iface_nomina.sym_ab_introitu, exsrt_iface_nomina.sym_ab_introitu_len
	dd EXS_IFACE_D_LECTOR
	dd exsrt_iface_signa.ab_introitu
	dd 0, 0

; 10: functio lege_octeto(l: Lector) -> u16
;    One raw byte from `l`'s descriptor, or 256 at end of input. `lege` is
;    spec 3.3's own worked root (`leg-` + the third-conjugation imperative
;    3.4 calls `-e`) and `octeto` is `scribe_octeto`'s ablative qualifier, so
;    the pair reads as one family.
;
;    PROVISIONAL, and marked APERTUM for `scribe`'s reason: spec 11 as
;    amended wants `eventus`, which is not inhabited yet
;    (docs/design/sum-types.md D1/D5 -- the grammar landed, a constructible
;    value did not), so the result is a `u16` with 256 for "no byte" -- and
;    EOF and error are NOT distinguished (the blob's own comment says so at
;    the routine). When `eventus` is inhabited this becomes `eventus<u8>` and
;    the sentinel goes.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.lege_octeto, exsrt_iface_nomina.lege_octeto_len
	dd exsrt_iface_nomina.sym_lege_octeto, exsrt_iface_nomina.sym_lege_octeto_len
	dd EXS_IFACE_D_LECTOR
	dd exsrt_iface_signa.lege_octeto
	dd 0, 0

; 11: structura Directorium { a: archivum, descriptor: i32 }
;    ADR 0017 decision 2. Capability-bearing, mark {archivum}, and -- like
;    `Lector`, row 8 -- NO FIELD ROWS after it (part A says why, and why here
;    it is soundness rather than economy).
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Directorium, exsrt_iface_nomina.Directorium_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_DIRECTORIUM_SIZE, EXS_IFACE_DIRECTORIUM_ALIGN

; 12: functio archivum(m: Christus) -> archivum
;    `m.archivum()`, row 3's shape. TOTAL (spec 4.7): whether a filesystem
;    exists is decided by `--hospes`; NAMING a root is the separate,
;    run-time-fallible `ad_radicem` (ADR 0017 decision 2).
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_ARCHIVUM, 0
	dd exsrt_iface_nomina.archivum, exsrt_iface_nomina.archivum_len
	dd exsrt_iface_nomina.sym_christus_archivum, exsrt_iface_nomina.sym_christus_archivum_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.christus_archivum
	dd 0, 0

; 13: functio ad_radicem(a: archivum, via: textus) -> eventus<Directorium, erratum>
;    Associated, on Directorium, taking the atom as an EXPLICIT VALUE --
;    `Scriptor.ad_exitum(a)`'s shape, and design D6's R2: no prelude routine
;    draws `archivum` implicitly, so a function holding only a Directorium
;    has no way to name a second root. Fails at run time for a relative
;    `via` (the prelude, before any syscall), a missing or non-directory one,
;    and a kernel or sandbox without openat2 (D9: never a fallback).
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.ad_radicem, exsrt_iface_nomina.ad_radicem_len
	dd exsrt_iface_nomina.sym_ad_radicem, exsrt_iface_nomina.sym_ad_radicem_len
	dd EXS_IFACE_D_DIRECTORIUM
	dd exsrt_iface_signa.ad_radicem
	dd 0, 0

; 14: functio infra(d: Directorium, via: textus) -> eventus<Directorium, erratum>
;    Attenuation (D3): a root beneath `d`, never above it.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.infra, exsrt_iface_nomina.infra_len
	dd exsrt_iface_nomina.sym_infra, exsrt_iface_nomina.sym_infra_len
	dd EXS_IFACE_D_DIRECTORIUM
	dd exsrt_iface_signa.directorium_via
	dd 0, 0

; 15: functio lege_ex(d: Directorium, via: textus) -> eventus<Lectorium, erratum>
;    An EXISTING REGULAR file beneath `d`, to read (D4).
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.lege_ex, exsrt_iface_nomina.lege_ex_len
	dd exsrt_iface_nomina.sym_lege_ex, exsrt_iface_nomina.sym_lege_ex_len
	dd EXS_IFACE_D_DIRECTORIUM
	dd exsrt_iface_signa.directorium_via
	dd 0, 0

; 16: functio crea(d: Directorium, via: textus) -> eventus<Scriptorium, erratum>
;    A NEW file beneath `d` (D4: O_EXCL, mode 0600).
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.crea, exsrt_iface_nomina.crea_len
	dd exsrt_iface_nomina.sym_crea, exsrt_iface_nomina.sym_crea_len
	dd EXS_IFACE_D_DIRECTORIUM
	dd exsrt_iface_signa.directorium_via
	dd 0, 0

; 17: structura Lectorium { a: archivum, descriptor: i32 } -- no field rows.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Lectorium, exsrt_iface_nomina.Lectorium_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_LECTORIUM_SIZE, EXS_IFACE_LECTORIUM_ALIGN

; 18: functio exlege_octeto(r: Lectorium) -> eventus<u16, erratum>
;    One byte: `prosperum(0..255)`, or `prosperum(256)` at end of file, or
;    `adversum(erratum { numerus: errno })` -- so, unlike `lege_octeto`
;    (row 10), end of file and a failure are NOT the same answer. The 256
;    for "no byte" is still a sentinel and provisional for row 10's reason.
;    `ex-` + `leg-` (spec 3.5: the first parameter is the source); a
;    distinct name from row 10 because a prelude member is found by NAME in
;    one pool (`checker/types/prim.inc`), so a second `lege_octeto` would be
;    unreachable behind the first.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.exlege_octeto, exsrt_iface_nomina.exlege_octeto_len
	dd exsrt_iface_nomina.sym_exlege_octeto, exsrt_iface_nomina.sym_exlege_octeto_len
	dd EXS_IFACE_D_LECTORIUM
	dd exsrt_iface_signa.exlege_octeto
	dd 0, 0

; 19: structura Scriptorium { a: archivum, descriptor: i32 } -- no field rows.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Scriptorium, exsrt_iface_nomina.Scriptorium_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_SCRIPTORIUM_SIZE, EXS_IFACE_SCRIPTORIUM_ALIGN

; 20: functio inscribe(w: Scriptorium, t: textus) -> eventus<mensura, erratum>
;    The whole `textus`, unbuffered: `prosperum(len)` when every byte was
;    written, else `adversum` with the errno that stopped it -- never a
;    silently short count (spec 11). `in-` + `scrib-` (spec 3.5: the first
;    parameter is the destination); distinct from row 5 for row 18's reason.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.inscribe, exsrt_iface_nomina.inscribe_len
	dd exsrt_iface_nomina.sym_inscribe, exsrt_iface_nomina.sym_inscribe_len
	dd EXS_IFACE_D_SCRIPTORIUM
	dd exsrt_iface_signa.inscribe
	dd 0, 0

; 21: functio inscribe_octeto(w: Scriptorium, b: u8) -> eventus<mensura, erratum>
;    One raw byte, the low 8 bits of `b` -- what a `textus` cannot carry
;    (spec 5.1: UTF-8). `prosperum(1)` or `adversum`.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.inscribe_octeto, exsrt_iface_nomina.inscribe_octeto_len
	dd exsrt_iface_nomina.sym_inscribe_octeto, exsrt_iface_nomina.sym_inscribe_octeto_len
	dd EXS_IFACE_D_SCRIPTORIUM
	dd exsrt_iface_signa.inscribe_octeto
	dd 0, 0

; 22: functio scribe_octetos(s: Scriptor, b: &acies<u8, 0>, n: mensura) -> mensura
;     spec §4.6: the bulk pair's write half. Writes up to n bytes from b to
;     the Scriptor's descriptor; returns the count written (short only at
;     end of capacity or error, like `inscribe`). The buffer's type is
;     `&acies<u8, 0>` -- length-polymorphic: 0 means "any length", and
;     the checker enforces n <= the array's extent (EXS-E0312).
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.scribe_octetos, exsrt_iface_nomina.scribe_octetos_len
	dd exsrt_iface_nomina.sym_scribe_octetos, exsrt_iface_nomina.sym_scribe_octetos_len
	dd EXS_IFACE_D_SCRIPTOR
	dd exsrt_iface_signa.scribe_octetos
	dd 0, 0

; 23: functio lege_octetos(l: Lector, b: &mutabilis acies<u8, 0>, n: mensura) -> mensura
;     The mirror: reads up to n bytes into b from the Lector's descriptor;
;     returns the count read (short at end of input). Loops until n bytes
;     are in, the kernel returns 0, or a non-EINTR error.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.lege_octetos, exsrt_iface_nomina.lege_octetos_len
	dd exsrt_iface_nomina.sym_lege_octetos, exsrt_iface_nomina.sym_lege_octetos_len
	dd EXS_IFACE_D_LECTOR
	dd exsrt_iface_signa.lege_octetos
	dd 0, 0

; 24: functio horologium(m: Christus) -> horologium
;     ADR 0023: total (spec 4.7), `m.horologium()` derives the clock atom.
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_HOROLOGIUM, 0
	dd exsrt_iface_nomina.horologium, exsrt_iface_nomina.horologium_len
	dd exsrt_iface_nomina.sym_christus_horologium, exsrt_iface_nomina.sym_christus_horologium_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.christus_horologium
	dd 0, 0

; 25: structura Horologium { h: horologium, id: i32 } -- no field rows.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Horologium, exsrt_iface_nomina.Horologium_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_HOROLOGIUM_SIZE, EXS_IFACE_HOROLOGIUM_ALIGN

; 26: functio monotonicum(h: horologium) -> Horologium (associated)
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.monotonicum, exsrt_iface_nomina.monotonicum_len
	dd exsrt_iface_nomina.sym_monotonicum, exsrt_iface_nomina.sym_monotonicum_len
	dd EXS_IFACE_D_HOROLOGIUM
	dd exsrt_iface_signa.horologium_ctor
	dd 0, 0

; 27: functio nunc_ns(c: Horologium) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.nunc_ns, exsrt_iface_nomina.nunc_ns_len
	dd exsrt_iface_nomina.sym_nunc_ns, exsrt_iface_nomina.sym_nunc_ns_len
	dd EXS_IFACE_D_HOROLOGIUM
	dd exsrt_iface_signa.horologium_ns
	dd 0, 0

; 28: functio dormi_ns(c: Horologium, ns: u64) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.dormi_ns, exsrt_iface_nomina.dormi_ns_len
	dd exsrt_iface_nomina.sym_dormi_ns, exsrt_iface_nomina.sym_dormi_ns_len
	dd EXS_IFACE_D_HOROLOGIUM
	dd exsrt_iface_signa.dormi_ns
	dd 0, 0

; 29: structura HorologiumMurale { h: horologium, id: i32 } -- no field rows.
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.HorologiumMurale, exsrt_iface_nomina.HorologiumMurale_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_HOROLOGIUM_MURALE_SIZE, EXS_IFACE_HOROLOGIUM_MURALE_ALIGN

; 30: functio murale(h: horologium) -> HorologiumMurale (associated)
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.murale, exsrt_iface_nomina.murale_len
	dd exsrt_iface_nomina.sym_murale, exsrt_iface_nomina.sym_murale_len
	dd EXS_IFACE_D_HOROLOGIUM_MURALE
	dd exsrt_iface_signa.horologium_ctor
	dd 0, 0

; 31: functio epocha_ns(w: HorologiumMurale) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.epocha_ns, exsrt_iface_nomina.epocha_ns_len
	dd exsrt_iface_nomina.sym_epocha_ns, exsrt_iface_nomina.sym_epocha_ns_len
	dd EXS_IFACE_D_HOROLOGIUM_MURALE
	dd exsrt_iface_signa.horologium_ns
	dd 0, 0

; 32: functio fortuna(m: Christus) -> fortuna (ADR 0024)
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_FORTUNA, 0
	dd exsrt_iface_nomina.fortuna, exsrt_iface_nomina.fortuna_len
	dd exsrt_iface_nomina.sym_christus_fortuna, exsrt_iface_nomina.sym_christus_fortuna_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.christus_fortuna
	dd 0, 0

; 33: functio imple_octetos(f: fortuna, b: &mutabilis acies<u8, 0>, n: mensura)
;     -> eventus<mensura, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.imple_octetos, exsrt_iface_nomina.imple_octetos_len
	dd exsrt_iface_nomina.sym_imple_octetos, exsrt_iface_nomina.sym_imple_octetos_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.imple_octetos
	dd 0, 0

; 34: functio alea_u64(f: fortuna) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.alea_u64, exsrt_iface_nomina.alea_u64_len
	dd exsrt_iface_nomina.sym_alea_u64, exsrt_iface_nomina.sym_alea_u64_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.alea_u64
	dd 0, 0

; 35: functio alea_u32(f: fortuna) -> u32
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.alea_u32, exsrt_iface_nomina.alea_u32_len
	dd exsrt_iface_nomina.sym_alea_u32, exsrt_iface_nomina.sym_alea_u32_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.alea_u32
	dd 0, 0

; ---- ADR 0023: native IPv4 networking capability (`rete`) -------------------
; 36: functio rete(m: Christus) -> rete
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_RETE, 0
	dd exsrt_iface_nomina.rete, exsrt_iface_nomina.rete_len
	dd exsrt_iface_nomina.sym_christus_rete, exsrt_iface_nomina.sym_christus_rete_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.christus_rete
	dd 0, 0

; 37: structura Auscultator
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_RETE, 0
	dd exsrt_iface_nomina.Auscultator, exsrt_iface_nomina.Auscultator_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_AUSCULTATOR_SIZE, EXS_IFACE_AUSCULTATOR_ALIGN

; 38: functio ausculta(r: rete, ip: u32, portus: u16) -> eventus<Auscultator, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.ausculta, exsrt_iface_nomina.ausculta_len
	dd exsrt_iface_nomina.sym_ausculta, exsrt_iface_nomina.sym_ausculta_len
	dd EXS_IFACE_D_AUSCULTATOR
	dd exsrt_iface_signa.rete_addr
	dd 0, 0

; 39: functio portus(l: Auscultator) -> eventus<u16, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.portus, exsrt_iface_nomina.portus_len
	dd exsrt_iface_nomina.sym_rete_portus, exsrt_iface_nomina.sym_rete_portus_len
	dd EXS_IFACE_D_AUSCULTATOR
	dd exsrt_iface_signa.rete_unary
	dd 0, 0

; 40: functio accipe(l: Auscultator) -> eventus<Connexio, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.accipe, exsrt_iface_nomina.accipe_len
	dd exsrt_iface_nomina.sym_accipe, exsrt_iface_nomina.sym_accipe_len
	dd EXS_IFACE_D_AUSCULTATOR
	dd exsrt_iface_signa.rete_unary
	dd 0, 0

; 41: functio paratus(l: Auscultator, ms: u32) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.paratus, exsrt_iface_nomina.paratus_len
	dd exsrt_iface_nomina.sym_rete_paratus, exsrt_iface_nomina.sym_rete_paratus_len
	dd EXS_IFACE_D_AUSCULTATOR
	dd exsrt_iface_signa.rete_paratus
	dd 0, 0

; 42: functio claude(l: Auscultator) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.claude, exsrt_iface_nomina.claude_len
	dd exsrt_iface_nomina.sym_rete_claude, exsrt_iface_nomina.sym_rete_claude_len
	dd EXS_IFACE_D_AUSCULTATOR
	dd exsrt_iface_signa.rete_unary
	dd 0, 0

; 43: structura Connexio
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_RETE, 0
	dd exsrt_iface_nomina.Connexio, exsrt_iface_nomina.Connexio_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_CONNEXIO_SIZE, EXS_IFACE_CONNEXIO_ALIGN

; 44: functio connecte(r: rete, ip: u32, portus: u16) -> eventus<Connexio, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.connecte, exsrt_iface_nomina.connecte_len
	dd exsrt_iface_nomina.sym_connecte, exsrt_iface_nomina.sym_connecte_len
	dd EXS_IFACE_D_CONNEXIO
	dd exsrt_iface_signa.rete_addr
	dd 0, 0

; 45: functio mitte(c: Connexio, b: &acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.mitte, exsrt_iface_nomina.mitte_len
	dd exsrt_iface_nomina.sym_mitte, exsrt_iface_nomina.sym_mitte_len
	dd EXS_IFACE_D_CONNEXIO
	dd exsrt_iface_signa.rete_buf
	dd 0, 0

; 46: functio recipe(c: Connexio, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.recipe, exsrt_iface_nomina.recipe_len
	dd exsrt_iface_nomina.sym_recipe, exsrt_iface_nomina.sym_recipe_len
	dd EXS_IFACE_D_CONNEXIO
	dd exsrt_iface_signa.rete_buf
	dd 0, 0

; 47: functio paratus(c: Connexio, ms: u32) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.paratus, exsrt_iface_nomina.paratus_len
	dd exsrt_iface_nomina.sym_rete_paratus, exsrt_iface_nomina.sym_rete_paratus_len
	dd EXS_IFACE_D_CONNEXIO
	dd exsrt_iface_signa.rete_paratus
	dd 0, 0

; 48: functio claude(c: Connexio) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.claude, exsrt_iface_nomina.claude_len
	dd exsrt_iface_nomina.sym_rete_claude, exsrt_iface_nomina.sym_rete_claude_len
	dd EXS_IFACE_D_CONNEXIO
	dd exsrt_iface_signa.rete_unary
	dd 0, 0

; 49: structura Datagramma
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_RETE, 0
	dd exsrt_iface_nomina.Datagramma, exsrt_iface_nomina.Datagramma_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_DATAGRAMMA_SIZE, EXS_IFACE_DATAGRAMMA_ALIGN

; 50: functio liga(r: rete, ip: u32, portus: u16) -> eventus<Datagramma, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.liga, exsrt_iface_nomina.liga_len
	dd exsrt_iface_nomina.sym_liga, exsrt_iface_nomina.sym_liga_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_addr
	dd 0, 0

; 51: functio portus(u: Datagramma) -> eventus<u16, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.portus, exsrt_iface_nomina.portus_len
	dd exsrt_iface_nomina.sym_rete_portus, exsrt_iface_nomina.sym_rete_portus_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_unary
	dd 0, 0

; 52: functio mitte_ad(u: Datagramma, b: &acies<u8, 0>, n: mensura, ip: u32, portus: u16) -> eventus<mensura, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.mitte_ad, exsrt_iface_nomina.mitte_ad_len
	dd exsrt_iface_nomina.sym_mitte_ad, exsrt_iface_nomina.sym_mitte_ad_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_buf_addr
	dd 0, 0

; 53: functio recipe_ex(u: Datagramma, b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.recipe_ex, exsrt_iface_nomina.recipe_ex_len
	dd exsrt_iface_nomina.sym_recipe_ex, exsrt_iface_nomina.sym_recipe_ex_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_buf
	dd 0, 0

; 54: functio paratus(u: Datagramma, ms: u32) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.paratus, exsrt_iface_nomina.paratus_len
	dd exsrt_iface_nomina.sym_rete_paratus, exsrt_iface_nomina.sym_rete_paratus_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_paratus
	dd 0, 0

; 55: functio claude(u: Datagramma) -> eventus<u8, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_APERTUM
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.claude, exsrt_iface_nomina.claude_len
	dd exsrt_iface_nomina.sym_rete_claude, exsrt_iface_nomina.sym_rete_claude_len
	dd EXS_IFACE_D_DATAGRAMMA
	dd exsrt_iface_signa.rete_unary
	dd 0, 0



; ---- ADR 0027: Filum (rows 56..88) ----------------------------------------
; 56: functio filum(m: Christus) -> Filum
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_FILUM, 0
	dd exsrt_iface_nomina.filum, exsrt_iface_nomina.filum_len
	dd exsrt_iface_nomina.sym_christus_filum, exsrt_iface_nomina.sym_christus_filum_len
	dd EXS_IFACE_NULLUS
	dd exsrt_iface_signa.filum_ptr_ptr
	dd 0, 0

; 57: structura Operarius
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Operarius, exsrt_iface_nomina.Operarius_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_FILUM_HANDLE_SIZE, EXS_IFACE_FILUM_HANDLE_ALIGN

; 58: functio parere(f: Filum, opifex: functio(Filum, u64) -> u64, arg: u64) -> eventus<Operarius, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.parere, exsrt_iface_nomina.parere_len
	dd exsrt_iface_nomina.sym_operarius_parere, exsrt_iface_nomina.sym_operarius_parere_len
	dd EXS_IFACE_D_OPERARIUS
	dd exsrt_iface_signa.filum_parere
	dd 0, 0

; 59: functio iunge(o: Operarius) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.iunge, exsrt_iface_nomina.iunge_len
	dd exsrt_iface_nomina.sym_operarius_iunge, exsrt_iface_nomina.sym_operarius_iunge_len
	dd EXS_IFACE_D_OPERARIUS
	dd exsrt_iface_signa.filum_ret_ptr
	dd 0, 0

; 60: structura Atomicus
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Atomicus, exsrt_iface_nomina.Atomicus_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_FILUM_HANDLE_SIZE, EXS_IFACE_FILUM_HANDLE_ALIGN

; 61: functio crea_atomicum(f: Filum, init: u64) -> eventus<Atomicus, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.crea_atomicum, exsrt_iface_nomina.crea_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_crea, exsrt_iface_nomina.sym_atomicus_crea_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ret_ptr_u64
	dd 0, 0

; 62: functio clavis_atomici(a: Atomicus) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.clavis_atomici, exsrt_iface_nomina.clavis_atomici_len
	dd exsrt_iface_nomina.sym_atomicus_clavis, exsrt_iface_nomina.sym_atomicus_clavis_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_u64
	dd 0, 0

; 63: functio aperi_atomicum(f: Filum, k: u64) -> eventus<Atomicus, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.aperi_atomicum, exsrt_iface_nomina.aperi_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_aperi, exsrt_iface_nomina.sym_atomicus_aperi_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ret_ptr_u64
	dd 0, 0

; 64: functio lege_atomicum(a: Atomicus) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.lege_atomicum, exsrt_iface_nomina.lege_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_lege, exsrt_iface_nomina.sym_atomicus_lege_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_u64
	dd 0, 0

; 65: functio pone_atomicum(a: Atomicus, v: u64) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.pone_atomicum, exsrt_iface_nomina.pone_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_pone, exsrt_iface_nomina.sym_atomicus_pone_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_u64_void
	dd 0, 0

; 66: functio adde_atomicum(a: Atomicus, d: u64) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.adde_atomicum, exsrt_iface_nomina.adde_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_adde, exsrt_iface_nomina.sym_atomicus_adde_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_u64_u64
	dd 0, 0

; 67: functio commuta_atomicum(a: Atomicus, exspectatum: u64, novum: u64) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.commuta_atomicum, exsrt_iface_nomina.commuta_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_commuta, exsrt_iface_nomina.sym_atomicus_commuta_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_u64_u64_u64
	dd 0, 0

; 68: functio libera_atomicum(a: Atomicus) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.libera_atomicum, exsrt_iface_nomina.libera_atomicum_len
	dd exsrt_iface_nomina.sym_atomicus_libera, exsrt_iface_nomina.sym_atomicus_libera_len
	dd EXS_IFACE_D_ATOMICUS
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

; 69: structura Claustrum
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Claustrum, exsrt_iface_nomina.Claustrum_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_FILUM_HANDLE_SIZE, EXS_IFACE_FILUM_HANDLE_ALIGN

; 70: functio crea_claustrum(f: Filum) -> eventus<Claustrum, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.crea_claustrum, exsrt_iface_nomina.crea_claustrum_len
	dd exsrt_iface_nomina.sym_claustrum_crea, exsrt_iface_nomina.sym_claustrum_crea_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ret_ptr
	dd 0, 0

; 71: functio clavis_claustri(c: Claustrum) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.clavis_claustri, exsrt_iface_nomina.clavis_claustri_len
	dd exsrt_iface_nomina.sym_claustrum_clavis, exsrt_iface_nomina.sym_claustrum_clavis_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ptr_u64
	dd 0, 0

; 72: functio aperi_claustrum(f: Filum, k: u64) -> eventus<Claustrum, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.aperi_claustrum, exsrt_iface_nomina.aperi_claustrum_len
	dd exsrt_iface_nomina.sym_claustrum_aperi, exsrt_iface_nomina.sym_claustrum_aperi_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ret_ptr_u64
	dd 0, 0

; 73: functio obsera(c: Claustrum) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.obsera, exsrt_iface_nomina.obsera_len
	dd exsrt_iface_nomina.sym_claustrum_obsera, exsrt_iface_nomina.sym_claustrum_obsera_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

; 74: functio resera(c: Claustrum) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.resera, exsrt_iface_nomina.resera_len
	dd exsrt_iface_nomina.sym_claustrum_resera, exsrt_iface_nomina.sym_claustrum_resera_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

; 75: functio libera_claustrum(c: Claustrum) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.libera_claustrum, exsrt_iface_nomina.libera_claustrum_len
	dd exsrt_iface_nomina.sym_claustrum_libera, exsrt_iface_nomina.sym_claustrum_libera_len
	dd EXS_IFACE_D_CLAUSTRUM
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

; 76: structura Signum
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Signum, exsrt_iface_nomina.Signum_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_FILUM_HANDLE_SIZE, EXS_IFACE_FILUM_HANDLE_ALIGN

; 77: functio crea_signum(f: Filum) -> eventus<Signum, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.crea_signum, exsrt_iface_nomina.crea_signum_len
	dd exsrt_iface_nomina.sym_signum_crea, exsrt_iface_nomina.sym_signum_crea_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ret_ptr
	dd 0, 0

; 78: functio clavis_signi(s: Signum) -> u64
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.clavis_signi, exsrt_iface_nomina.clavis_signi_len
	dd exsrt_iface_nomina.sym_signum_clavis, exsrt_iface_nomina.sym_signum_clavis_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ptr_u64
	dd 0, 0

; 79: functio aperi_signum(f: Filum, k: u64) -> eventus<Signum, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.aperi_signum, exsrt_iface_nomina.aperi_signum_len
	dd exsrt_iface_nomina.sym_signum_aperi, exsrt_iface_nomina.sym_signum_aperi_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ret_ptr_u64
	dd 0, 0

; 80: functio signa(s: Signum, v: u64) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.signa, exsrt_iface_nomina.signa_len
	dd exsrt_iface_nomina.sym_signum_signa, exsrt_iface_nomina.sym_signum_signa_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ret_ptr_u64
	dd 0, 0

; 81: functio hauri(s: Signum) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.hauri, exsrt_iface_nomina.hauri_len
	dd exsrt_iface_nomina.sym_signum_hauri, exsrt_iface_nomina.sym_signum_hauri_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ret_ptr
	dd 0, 0

; 82: functio claude_signum(s: Signum) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.claude_signum, exsrt_iface_nomina.claude_signum_len
	dd exsrt_iface_nomina.sym_signum_claude, exsrt_iface_nomina.sym_signum_claude_len
	dd EXS_IFACE_D_SIGNUM
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

; 83: structura Reactor
	db EXS_IFACE_K_STRUCT, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_CAPBEARING
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.Reactor, exsrt_iface_nomina.Reactor_len
	dd 0, 0
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_NULLUS
	dd EXS_IFACE_FILUM_HANDLE_SIZE, EXS_IFACE_FILUM_HANDLE_ALIGN

; 84: functio crea_reactorem(f: Filum) -> eventus<Reactor, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA or EXS_IFACE_F_ASSOCIATA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.crea_reactorem, exsrt_iface_nomina.crea_reactorem_len
	dd exsrt_iface_nomina.sym_reactor_crea, exsrt_iface_nomina.sym_reactor_crea_len
	dd EXS_IFACE_D_REACTOR
	dd exsrt_iface_signa.filum_ret_ptr
	dd 0, 0

; 85: functio inscribe_signum(r: Reactor, s: Signum, tag: u64) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.inscribe_signum, exsrt_iface_nomina.inscribe_signum_len
	dd exsrt_iface_nomina.sym_reactor_inscribe, exsrt_iface_nomina.sym_reactor_inscribe_len
	dd EXS_IFACE_D_REACTOR
	dd exsrt_iface_signa.filum_ret_ptr_ptr_u64
	dd 0, 0

; 86: functio exime_signum(r: Reactor, s: Signum) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.exime_signum, exsrt_iface_nomina.exime_signum_len
	dd exsrt_iface_nomina.sym_reactor_exime, exsrt_iface_nomina.sym_reactor_exime_len
	dd EXS_IFACE_D_REACTOR
	dd exsrt_iface_signa.filum_ret_ptr_ptr
	dd 0, 0

; 87: functio expecta(r: Reactor, timeout_ms: i32) -> eventus<u64, erratum>
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.expecta, exsrt_iface_nomina.expecta_len
	dd exsrt_iface_nomina.sym_reactor_expecta, exsrt_iface_nomina.sym_reactor_expecta_len
	dd EXS_IFACE_D_REACTOR
	dd exsrt_iface_signa.filum_ret_ptr_i32
	dd 0, 0

; 88: functio claude_reactorem(r: Reactor) -> unit
	db EXS_IFACE_K_FN, EXS_IFACE_F_PUBLICA
	db EXS_IFACE_CAP_NONE, 0
	dd exsrt_iface_nomina.claude_reactorem, exsrt_iface_nomina.claude_reactorem_len
	dd exsrt_iface_nomina.sym_reactor_claude, exsrt_iface_nomina.sym_reactor_claude_len
	dd EXS_IFACE_D_REACTOR
	dd exsrt_iface_signa.filum_ptr_void
	dd 0, 0

assert $ - exsrt_iface_decls = EXS_IFACE_DECL_COUNT * EXS_IFACE_DECL_SIZE

end if	; EXS_IFACE_EMIT_DECLS

; =============================================================================
; PART C -- what has NO declaration, and the H6 request
; =============================================================================
; Blob labels reachable from emitted code that this table does NOT declare,
; because the emitter reaches them by a HARDCODED label rather than by
; resolving an IR `@name`:
;
;   exsrt_retain  exsrt_release  exsrt_retain_c  exsrt_release_c
;       `retain`/`release` are IR INSTRUCTIONS, not names (IR 2.8). The
;       emitter picks the `_c` form from the value's type (`ref` vs `refc`,
;       IR 2.3).
;   exsrt_abort
;       `bfausr_trap` should become `mov edi, 1 / jmp exsrt_abort`
;       (runtime.md 2.5) -- a request to the backend agent.
;
; And blob labels that DO carry the `bfausr_exsrt_` prefix but have no row
; here, because they have no surface spelling to declare:
;
;   exsrt_alloc_da  exsrt_alloc_reconde  exsrt_alloc_dimitte
;
; RUNTIME.MD H6, STATED AS A REQUEST. A user function named `exsrt_...` is
; emitted as `bfausr_exsrt_...` and collides with a blob label at assembly
; time, naming neither file. The rows above make the DECLARED names a class-B
; redefinition at the checker; the three above and every private `exsrt_`
; name have no row and the collision is fasmg's to report, badly. The fix H6
; itself names is to reserve the whole prefix:
;
;   EXS_IFACE_PRAEFIXUM_RESERVATUM = 'exsrt_'
;
; A module-level declaration whose name begins with those six bytes should be
; refused by the checker with an existing section 13 code, or the backend
; should mangle. Neither is this agent's to write; both are in the report.
; [OPEN] until one lands.
