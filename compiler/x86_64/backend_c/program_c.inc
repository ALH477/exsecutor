; compiler/x86_64/backend_c/program_c.inc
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
; The whole C translation unit -- docs/design/c-backend.md D1 (library mode)
; and D5 (determinism). `bfc_emit_unit` assembles, in this order:
;
;   1. the PROLOGUE and the `exsi_*` helpers, carried VERBATIM from
;      `prologue.c.in` by fasmg's `file` directive at exsc's OWN assembly
;      time -- exactly the way program.inc carries prelude.asm, and for the
;      same two reasons: the text is then a function of exsc's bytes and
;      nothing else (spec 9.3), and it is reviewable as C rather than as a
;      thousand `db` bytes;
;   2. one `_Static_assert` on `sizeof(void *)`, the ONE line the `--hospes`
;      row contributes to the unit (D2). Everything else about the host --
;      byte order above all -- the emitted text asks the C compiler for
;      instead of asserting;
;   3. a `static const` byte array per `data` global, in global-id order;
;   4. the module: a prototype per function, then a definition per bodied
;      one (emit_c.inc's `bfc_emit_module`).
;
; GLOBALS PRECEDE PROTOTYPES, where c-backend.md D5's audit table wrote
; "prologue, prototypes, globals, definitions". Globals must precede the
; DEFINITIONS that name them and are independent of the prototypes, so the
; only constraint is satisfied either way; emitting them here, before one
; single call into the emitter, keeps `bfc_emit_module` a single
; self-contained routine that a unit fixture can pin on its own. D5's table
; is corrected in the same commit as this file.
;
; NO SYSCALL IS ISSUED HERE. This file builds bytes in an arena and returns
; them; opening and writing `OUT` is the driver's, exactly as it is for the
; reference backend.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md section 9.2, 9.3, 9.5, 12; ADR 0012.
; -----------------------------------------------------------------------------

include 'emit_c.inc'

; ---- the closed `--hospes` table, c-backend.md D2 ---------------------------
; One row per accepted value; the value fixes the width of `mensura` and
; therefore of `ptr`, which is the one fact the emitted text must ASSERT
; (ADR 0012's rung (b)) rather than leave to the C compiler.
;
;   x86_64-linux      64   reference backend and C backend
;   riscv64-linux     64   C backend only
;   mips64-none-o64   32   C backend only -- NOT ACCEPTED IN C1, see below
;
; C1 accepts the first two and REFUSES the third. The reason is not the
; driver's: `lower/ty.inc` interns `ref`/`refc` at width 64 unconditionally
; (`mov ecx, 64`, twice) and `bfa_ty_ptr` interns `ptr` at width 64 in
; `ir.inc` itself -- a file this milestone reuses UNCHANGED by contract.
; Both are other trees. `mensura` itself is already parameterised and was
; never the obstacle (see the correction to c-backend.md finding 6), so the
; o64 row is one small change in two files away rather than a redesign; it
; is C4's, as the milestone table says, and until then a value whose row
; this build cannot honour is a usage error rather than a wrong unit.
BFC_HOSPES_NONE     = 0
BFC_HOSPES_X86_64   = 1		; x86_64-linux
BFC_HOSPES_RISCV64  = 2		; riscv64-linux
BFC_HOSPES_MIPS64   = 3		; mips64-none-o64 -- parsed, refused in C1
BFC_HOSPES_AARCH64  = 4		; aarch64-linux

; ---- the frame-size guard constant, emitted into every unit ---------------
; K2 item 2. A kernel task gets 16 KB with a guard page, and the emitter
; has no frame-size analysis -- value semantics plus reference counting,
; with no borrow checker, is what drives frames this large, and it is
; structural, not an oversight (a kernel build's same defect is a
; guard-page double fault). The bound cannot be a compile error at the
; EXSC level; what CAN be compiled in is the LIMIT ITSELF, so the
; consuming build's own check has a named, overridable constant to hold
; its -fstack-usage report against:
;
;   - the unit defines EXS_FRAME_LIMIT (default 4096, one quarter of the
;     16 KB kernel stack) unless the integrator pre-defines it;
;   - the integrator compiles with -fstack-usage and fails the build
;     when the .su report names a frame at or above the limit (the
;     kernel-side gate is tests/k2_kbuild.sh in this tree, and
;     exsecutor-for-linux's tests/kbuild-shape.sh mirrors it);
;   - the constant is inert in builds that do not check it: it is one
;     #ifndef/#define pair, no code, no behaviour change.
;
; What this is NOT: an emitter-side frame bound. The emitter has no
; frame-size analysis, and adding one is a compiler change, not a
; prologue line. The constant makes the consuming build's check
; possible and named; it does not make the check happen by itself.
	jmp	__bfc_frame_guard_end
__bfc_frame_guard:
	db 10
	db '/* K2 item 2: the frame-size limit for consuming builds. A kernel', 10
	db ' * task gets 16 KB with a guard page; the default limit is one quarter', 10
	db ' * of that. Compile with -fstack-usage and fail the build when the', 10
	db ' * .su report names a function at or above this limit. Inert without', 10
	db ' * the check: one #ifndef/#define pair, no code, no behaviour change. */', 10
	db '#ifndef EXS_FRAME_LIMIT', 10
	db '#define EXS_FRAME_LIMIT 4096', 10
	db '#endif', 10
__bfc_frame_guard_end:

; ---- the -fno-math-errno guard, emitted only for a module that roots --------
	jmp	__bfc_sqrt_guard_end
__bfc_sqrt_guard:
	db 10
	db '#if !defined(__NO_MATH_ERRNO__)', 10
	db '# error "exsecutor: this module uses radix (spec 5.4) and must be compiled with -fno-math-errno -- under math-errno a possibly-negative operand routes through libm to set errno, and libm is outside the closure spec 9.3 defines"', 10
	db '#endif', 10
__bfc_sqrt_guard_end:

; __bfc_uses_fsqrt(module) -> eax = 1 if any function in the module holds a
; BFA_OP_FSQRT instruction. A whole-module scan, run once per emission; the
; alternative is threading a flag out of the lowerer, which would put a
; backend`s compile-flag requirement into the IR.
proc __bfc_uses_fsqrt, module
	uses	rbx, r12, r13, r14
	locals
		slot nf, dd
		slot ni, dd
	endl
	mov	rbx, [module]
	mov	rdi, [rbx + BfaModule.funcs]
	mov	rax, [rdi + Vec.len]
	mov	[nf], eax
	xor	r12d, r12d
  .func:
	mov	eax, r12d
	cmp	eax, [nf]
	jae	.no
	mov	rdi, [rbx + BfaModule.funcs]
	mov	esi, r12d
	call	vec_get
	mov	r13, [rax]			; -> BfaFunc
	test	r13, r13
	jz	.nextf
	mov	rdi, [r13 + BfaFunc.insts]
	test	rdi, rdi
	jz	.nextf
	mov	rax, [rdi + Vec.len]
	mov	[ni], eax
	xor	r14d, r14d
  .inst:
	mov	eax, r14d
	cmp	eax, [ni]
	jae	.nextf
	mov	rdi, [r13 + BfaFunc.insts]
	mov	esi, r14d
	call	vec_get
	movzx	ecx, word [rax + BfaInst.op]
	cmp	ecx, BFA_OP_FSQRT
	je	.yes
	inc	r14d
	jmp	.inst
  .nextf:
	inc	r12d
	jmp	.func
  .yes:
	mov	eax, 1
	return
  .no:
	xor	eax, eax
	return
endp

; ---- the prologue blob ------------------------------------------------------
; `file` reads prologue.c.in at EXSC's assembly time and lays its bytes down
; here; the `jmp` guards them, since this lands in an executable segment.
; The length is a label difference, so the two can never disagree.
	jmp	__bfc_prologue_end
__bfc_prologue:
	file	'prologue.c.in'
__bfc_prologue_end:

; __bfc_prog_hexnib(ctx, nib) -- one UPPERCASE hex digit. print.inc has a
; lowercase one for the IR printer's own purposes; a global's bytes are read
; by a human against a hex dump, and program.inc already chose uppercase for
; that reason on the reference side. The two spellings stay separate and
; each is fixed where it is read.
proc __bfc_prog_hexnib, ctx, nib
	locals
	endl
	mov	eax, [nib]
	and	eax, 15
	cmp	eax, 10
	jb	.digit
	add	eax, 'A' - 10
	jmp	.out
  .digit:
	add	eax, '0'
  .out:
	mov	rdi, [ctx]
	mov	esi, eax
	call	__bfa_out_byte
	return
endp

; __bfc_prog_hexbyte(ctx, val) -- "0xAB".
proc __bfc_prog_hexbyte, ctx, val
	locals
	endl
	__bfc_emtxt "0x"
	mov	rdi, [ctx]
	mov	eax, [val]
	shr	eax, 4
	mov	esi, eax
	call	__bfc_prog_hexnib
	mov	rdi, [ctx]
	mov	esi, [val]
	call	__bfc_prog_hexnib
	return
endp

BFC_PROG_HEXPERLINE = 12

; __bfc_prog_global(ctx, module, gptr2) -- one `data $N` global as
;
;   _Alignas(A) static const unsigned char exsi_gN[SIZE] = {
;   0x41,0x6C,0x69, ... };
;
; `static const`, because the reference puts these in `segment readable`:
; a `store` through a `gaddr` is a wrong program in BOTH backends, and C
; says so out loud. `data_len` may be less than `size` -- ir.inc allows the
; tail to be implicit -- and C zero-fills the rest of an initialised array,
; which is the same thing the reference's zero-filled tail does.
;
; `size == 0` emits `[1]` with a comment: C forbids a zero-length array
; (c-backend.md finding 7). Nothing in the corpus has one; the row exists so
; that the day something does, the unit still compiles and the comment says
; why the array is one byte longer than the IR asked for.
;
; The argument is `gptr2` and not `gptr` because `gptr` is a burned global
; name (docs/asm-conventions.md 4.1) -- program.inc hit exactly this and
; named its own argument the same way.
proc __bfc_prog_global, ctx, module, gptr2
	uses	rbx
	locals
		slot n,    dd
		slot off,  dd
		slot sz,   dd
		slot algn,   dd
		slot gid,  dd
	endl
	mov	rax, [gptr2]
	mov	ecx, [rax + BfaGlobal.id]
	mov	[gid], ecx
	mov	ecx, [rax + BfaGlobal.size]
	mov	[sz], ecx
	mov	ecx, [rax + BfaGlobal.algn]
	test	ecx, ecx
	jnz	.havealign
	mov	ecx, 1
  .havealign:
	mov	[algn], ecx
	mov	ecx, [rax + BfaGlobal.data_len]
	mov	[n], ecx
	mov	ecx, [rax + BfaGlobal.data_off]
	mov	[off], ecx

	__bfc_emtxt "_Alignas("
	mov	rdi, [ctx]
	mov	esi, [algn]
	call	__bfa_out_u64
	__bfc_emtxt ") static const unsigned char exsi_g"
	mov	rdi, [ctx]
	mov	esi, [gid]
	call	__bfa_out_u64
	__bfc_emtxt "["
	cmp	dword [sz], 0
	jne	.realsize
	__bfc_emtxt "1] = { 0 };   /* size 0: C forbids a zero-length array */", 10
	return
  .realsize:
	mov	rdi, [ctx]
	mov	esi, [sz]
	call	__bfa_out_u64
	__bfc_emtxt "] = {"

	cmp	dword [n], 0
	jne	.bytes
	__bfc_emtxt " 0 };   /* no initial data: the whole array is zero */", 10
	return

  .bytes:
	xor	ebx, ebx
  .byteloop:
	mov	eax, ebx
	cmp	eax, [n]
	jae	.bytesdone
	; The comma and the line break are INDEPENDENT: every byte but the
	; first is preceded by a comma, and every twelfth byte additionally
	; starts a new line. Folding the two into one choice is how the first
	; version of this loop dropped the comma at each line break -- caught
	; by gcc, "expected '}' before numeric constant", on the first unit it
	; ever compiled.
	test	ebx, ebx
	jz	.nocomma
	__bfc_emtxt ","
  .nocomma:
	mov	eax, ebx
	xor	edx, edx
	mov	ecx, BFC_PROG_HEXPERLINE
	div	ecx
	test	edx, edx
	jnz	.emitbyte
	mov	rdi, [ctx]
	call	__bfc_nl
  .emitbyte:
	mov	rdi, [module]
	mov	rdi, [rdi + BfaModule.gdata]
	mov	eax, [off]
	add	eax, ebx
	mov	esi, eax
	call	vec_get
	movzx	ecx, byte [rax]
	mov	rdi, [ctx]
	mov	esi, ecx
	call	__bfc_prog_hexbyte
	inc	ebx
	jmp	.byteloop
  .bytesdone:
	__bfc_emtxt 10, "};", 10
	return
endp

; __bfc_prog_hospes(ctx, hospes) -- the ONE line the `--hospes` row puts in
; the unit. A value this build cannot honour never reaches here: the driver
; refuses it as a usage error (D2's first bullet), and this refusal is the
; belt to that brace for any other caller.
proc __bfc_prog_hospes, ctx, hospes
	locals
	endl
	cmp	dword [hospes], BFC_HOSPES_X86_64
	je	.w64
	cmp	dword [hospes], BFC_HOSPES_RISCV64
	je	.w64
	cmp	dword [hospes], BFC_HOSPES_AARCH64
	je	.w64
	cmp	dword [hospes], BFC_HOSPES_MIPS64
	je	.w32
	jmp	.after_msg
  .msg db "hospes: no row. This build emits C for x86_64-linux, riscv64-linux, aarch64-linux and mips64-none-o64"
  .after_msg:
	lea	rdi, [.msg]
	mov	rsi, .after_msg - .msg
	call	__bfc_die
  .w32:
	; mips64-none-o64. This assert is the WHOLE of what the row
	; contributes textually -- but not the whole of what it contributes:
	; the row also sets `mensura` to 32 back in the checker, and that is
	; written through the unit as literal widths in every `exsi_norm_u`,
	; `exsi_add_u` and `exsi_ld_*` call. The o64 unit is a different,
	; larger file than the x86_64 one, and reading this proc alone gives
	; the opposite impression (ADR 0015, "the correction").
	__bfc_emtxt 10, "_Static_assert(sizeof(void *) == 4, "
	__bfc_emtxt 34, "exsecutor: this hospes has 32-bit addresses", 34, ");", 10, 10
	return
  .w64:
	__bfc_emtxt 10, "_Static_assert(sizeof(void *) == 8, "
	__bfc_emtxt 34, "exsecutor: this hospes has 64-bit addresses", 34, ");", 10, 10
	return
endp

; __bfc_module_uses_float(module) -> eax = 1 if any instruction needs the
; float/SIMD half of prologue.c.in, else 0. Opcode ranges from ir.inc:
; FADD..FTOI 24-34, REDINIT..REDFIN 36-38, FCONST 60, VADD..VDIV 61-64.
; Walk, do not add a BfaModule field: sizeof.BfaModule is load-bearing.
proc __bfc_module_uses_float, module
	uses	rbx, r12, r13
	locals
		slot nfunc, dd
		slot ninst, dd
	endl
	mov	rdi, [module]
	mov	rdi, [rdi + BfaModule.funcs]
	mov	rax, [rdi + Vec.len]
	mov	[nfunc], eax
	xor	ebx, ebx
  .floop:
	mov	eax, ebx
	cmp	eax, [nfunc]
	jae	.no
	mov	rdi, [module]
	mov	rdi, [rdi + BfaModule.funcs]
	mov	esi, ebx
	call	vec_get
	mov	r12, [rax]
	mov	rdi, [r12 + BfaFunc.insts]
	mov	rax, [rdi + Vec.len]
	mov	[ninst], eax
	mov	r13d, 1
  .iloop:
	mov	eax, r13d
	cmp	eax, [ninst]
	ja	.inext
	mov	rdi, r12
	mov	esi, r13d
	call	bfa_inst_ptr
	movzx	ecx, word [rax + BfaInst.op]
	cmp	ecx, BFA_OP_FADD
	jb	.notf
	cmp	ecx, BFA_OP_BITCAST
	jbe	.yes
  .notf:
	cmp	ecx, BFA_OP_REDINIT
	jb	.notred
	cmp	ecx, BFA_OP_REDFIN
	jbe	.yes
  .notred:
	cmp	ecx, BFA_OP_FCONST
	je	.yes
	cmp	ecx, BFA_OP_VADD
	jb	.notv
	cmp	ecx, BFA_OP_VDIV
	jbe	.yes
  .notv:
	cmp	ecx, BFA_OP_FABS
	jb	.iinc
	cmp	ecx, BFA_OP_FTRUNCI
	jbe	.yes
  .iinc:
	inc	r13d
	jmp	.iloop
  .inext:
	inc	ebx
	jmp	.floop
  .no:
	xor	eax, eax
	return
  .yes:
	mov	eax, 1
	return
endp

; bfc_emit_unit(module, arena, hospes) -> rax = the bytes, rdx = how many.
; The whole translation unit. `hospes` is a BFC_HOSPES_* row.
proc bfc_emit_unit, module, arena, hospes
	uses	rbx
	locals
		slot ctx,  dq
		slot n,    dd
		slot mptr, dq
		slot mlen, dq
	endl
	mov	rdi, [arena]
	mov	rsi, sizeof.BfaPrintCtx
	call	arena_alloc
	mov	[ctx], rax
	mov	rcx, [module]
	mov	[rax + BfaPrintCtx.module], rcx
	mov	dword [rax + BfaPrintCtx.curblk], 0

	mov	rdi, [arena]
	mov	rsi, sizeof.Vec
	call	arena_alloc
	mov	rcx, rax
	mov	rdi, [ctx]
	mov	[rdi + BfaPrintCtx.obuf], rcx
	mov	rdi, rcx
	mov	rsi, [arena]
	mov	rdx, 1
	mov	rcx, 65536
	call	vec_init

	; ---- 0. which half of the prologue this unit needs -----------------
	; `#define EXS_NEED_FLOAT N` must precede the verbatim blob so the
	; `#ifndef` default in prologue.c.in does not force the SIMD half on.
	mov	rdi, [module]
	call	__bfc_module_uses_float
	test	eax, eax
	jnz	.needf
	__bfc_emtxt "#define EXS_NEED_FLOAT 0", 10
	jmp	.prol
  .needf:
	__bfc_emtxt "#define EXS_NEED_FLOAT 1", 10
  .prol:

	; ---- 1. the prologue and the helpers, verbatim ----------------------
	mov	rdi, [ctx]
	lea	rsi, [__bfc_prologue]
	mov	rdx, __bfc_prologue_end - __bfc_prologue
	call	__bfa_out_bytes

	; ---- 1b. the frame-size guard, into every unit ---------------------
	; Unconditional (unlike the sqrt guard): the bound is a property of
	; the CONSUMING build, and the guard is inert without -fstack-usage,
	; so emitting it everywhere costs nothing and forgetting it nowhere.
	; It sits AFTER the prologue blob (which ends with the includes and
	; the EXS_NEED_FLOAT gate) and BEFORE the hospes assert, so the
	; unit's structure stays: define, prologue, guards, hospes, globals.
	mov	rdi, [ctx]
	lea	rsi, [__bfc_frame_guard]
	mov	rdx, __bfc_frame_guard_end - __bfc_frame_guard
	call	__bfa_out_bytes

	; ---- 2. the -fno-math-errno guard, ONLY if this module roots ---------
	; Emitted per MODULE, not in the prologue blob, and that distinction is
	; the point: the prologue's text is a function of exsc's own bytes
	; (c-backend.md D5) and every module gets it verbatim, so a requirement
	; put there would land on modules that never take a square root -- and
	; would break every existing consumer's build the day it was added.
	; `radix` is the only operation in the language that can reach libm, so
	; the flag it needs is demanded only where it is used.
	;
	; WHY THE FLAG IS NEEDED AT ALL. `__builtin_sqrt` lowers to the
	; instruction, except that under gcc/clang's DEFAULT -fmath-errno a
	; possibly-negative operand must still route through libm so errno can
	; be set. Measured: without the flag, gcc and clang both fail to link
	; this module with "undefined reference to `sqrt'" -- a loud failure,
	; but one that names the wrong thing. With it, gcc and clang at -O0 and
	; -O2 all produce the reference backend's exit status exactly.
	;
	; It changes no VALUE: §5.4 says a negative operand is a quiet NaN, and
	; it is one either way. What it removes is errno, which this language
	; does not have, and a libm dependency, which §9.3 keeps out of the
	; closure and which the N64 consumer could not satisfy if it wanted to.
	; Both compilers predefine __NO_MATH_ERRNO__ when given the flag, so
	; the guard is exact rather than advisory.
	mov	rdi, [module]
	call	__bfc_uses_fsqrt
	test	eax, eax
	jz	.no_sqrt_guard
	mov	rdi, [ctx]
	lea	rsi, [__bfc_sqrt_guard]
	mov	rdx, __bfc_sqrt_guard_end - __bfc_sqrt_guard
	call	__bfa_out_bytes
  .no_sqrt_guard:

	; ---- 2. the one per-hospes line --------------------------------------
	mov	rdi, [ctx]
	mov	esi, [hospes]
	call	__bfc_prog_hospes

	; ---- 3. the globals, in id order -------------------------------------
	mov	rdi, [module]
	mov	rdi, [rdi + BfaModule.globals]
	mov	rax, [rdi + Vec.len]
	mov	[n], eax
	xor	ebx, ebx
  .globloop:
	mov	eax, ebx
	cmp	eax, [n]
	jae	.globsdone
	mov	rdi, [module]
	mov	rdi, [rdi + BfaModule.globals]
	mov	esi, ebx
	call	vec_get
	push	rax
	mov	rdi, [ctx]
	mov	rsi, [module]
	pop	rdx
	call	__bfc_prog_global
	inc	ebx
	jmp	.globloop
  .globsdone:
	cmp	dword [n], 0
	je	.nogl
	mov	rdi, [ctx]
	call	__bfc_nl
  .nogl:

	; ---- 4. the module ---------------------------------------------------
	; bfc_emit_module builds its own ctx and its own buffer, and its bytes
	; are copied in here -- the same two-buffer shape bfa_emit_program and
	; bfa_emit_module already have, and for the same reason: a unit fixture
	; can call the inner one alone.
	mov	rdi, [module]
	mov	rsi, [arena]
	call	bfc_emit_module
	mov	[mptr], rax
	mov	[mlen], rdx
	mov	rdi, [ctx]
	mov	rsi, [mptr]
	mov	rdx, [mlen]
	call	__bfa_out_bytes

	mov	rdi, [ctx]
	mov	rdi, [rdi + BfaPrintCtx.obuf]
	mov	rax, [rdi + Vec.data]
	mov	rdx, [rdi + Vec.len]
	return
endp

; The FACE of the unit -- `--emitte h` / `--emitte rs` (c-backend.md D9). It
; reads `__bfc_emit_sig` and `__bfc_prog_hexnib`, so it comes after both.
include 'face_c.inc'
