; tests/unit/lex_hash_literal.asm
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
; HASH token (§8.4, §8.6, §10.1): `sha256-` followed by one or more ASCII hex
; digits lexes as one `TOK_HASH`.
;
; ACCEPTED:
;   A. `sha256-1a2b3c` (short illustration form from §10.1)
;   B. `sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855`
;      (full 64-hex-digit SHA-256 digest)
;   C. `sha256-DEADBEEF09` (uppercase and digits)
;   D. `sha256 - x` (ordinary identifier + minus + identifier, untouched)
;   E. `sha256-x` (non-hex after `-` stays identifier + minus + identifier)
;   F. `SHA256-123` (uppercase prefix stays ordinary identifier, one spelling)
;
; REJECTED (EXS-E0210, 1 diagnostic, exact span):
;   1. `sha256-1a2g` (hex digest running into non-hex XID_Continue)
;   2. `sha256-dead_beef` (underscore inside hash literal)
;
; Exit 0 = all checks passed.
;
; TEST: run=yes expect-exit=0 audit=pass

include 'format/format.inc'

format ELF64 executable 3
entry start

include '../../compiler/x86_64/lexer/lexer.inc'

LT_ARENA = 1 shl 20
ANY = 0xFFFFFFFF

segment readable executable
  start:
	call	lt_setup

	lea	rdi, [acc_a]
	mov	esi, ACC_A_LEN
	lea	rdx, [tok_a]
	mov	ecx, TOK_A_N
	mov	r8d, 21
	call	lt_check

	lea	rdi, [acc_b]
	mov	esi, ACC_B_LEN
	lea	rdx, [tok_b]
	mov	ecx, TOK_B_N
	mov	r8d, 22
	call	lt_check

	lea	rdi, [acc_c]
	mov	esi, ACC_C_LEN
	lea	rdx, [tok_c]
	mov	ecx, TOK_C_N
	mov	r8d, 23
	call	lt_check

	lea	rdi, [acc_d]
	mov	esi, ACC_D_LEN
	lea	rdx, [tok_d]
	mov	ecx, TOK_D_N
	mov	r8d, 24
	call	lt_check

	lea	rdi, [acc_e]
	mov	esi, ACC_E_LEN
	lea	rdx, [tok_e]
	mov	ecx, TOK_E_N
	mov	r8d, 25
	call	lt_check

	lea	rdi, [acc_f]
	mov	esi, ACC_F_LEN
	lea	rdx, [tok_f]
	mov	ecx, TOK_F_N
	mov	r8d, 26
	call	lt_check

	xor	rbx, rbx
  .case:
	cmp	rbx, CASE_COUNT
	jge	.case_done
	lea	rcx, [rbx + rbx*3]
	lea	rdi, [case_ptrs]
	mov	rax, [rdi + rbx*8]
	mov	rdi, rax
	mov	esi, [case_tab + rcx*4]
	call	lt_run
	lea	rcx, [rbx + rbx*3]
	mov	r12d, [case_tab + rcx*4 + 4]
	cmp	eax, r12d
	jne	.fail1
	call	lt_ndiag
	lea	rcx, [rbx + rbx*3]
	mov	r12d, [case_tab + rcx*4 + 8]
	cmp	eax, r12d
	jne	.fail2
	xor	rdi, rdi
	call	lt_diag
	lea	rcx, [rbx + rbx*3]
	mov	r12d, [case_tab + rcx*4 + 12]
	cmp	dword [rax + Diag.span.start], 0
	jne	.fail3
	cmp	[rax + Diag.span.len], r12d
	jne	.fail4
	inc	rbx
	jmp	.case
  .case_done:

	mov	eax, 231
	xor	edi, edi
	syscall

  .fail1:
	mov	eax, 231
	mov	edi, 11
	syscall
  .fail2:
	mov	eax, 231
	mov	edi, 12
	syscall
  .fail3:
	mov	eax, 231
	mov	edi, 13
	syscall
  .fail4:
	mov	eax, 231
	mov	edi, 14
	syscall

  lt_setup:
	push	rbx
	lea	rdi, [lt_arena]
	mov	rsi, LT_ARENA
	call	arena_init
	jc	.boom
	lea	rdi, [lt_iarena]
	mov	rsi, LT_ARENA
	call	arena_init
	jc	.boom
	lea	rdi, [lt_intern]
	lea	rsi, [lt_iarena]
	mov	rdx, 64
	call	intern_init
	pop	rbx
	ret
  .boom:
	mov	eax, 231
	mov	edi, 99
	syscall

  lt_run:
	push	rbx
	push	r12
	push	r13
	mov	r12, rdi
	mov	r13, rsi
	lea	rdi, [lt_arena]
	call	arena_reset
	lea	rdi, [lt_toks]
	lea	rsi, [lt_arena]
	mov	rdx, sizeof.Tok
	mov	rcx, 8
	call	vec_init
	lea	rdi, [lt_diags]
	lea	rsi, [lt_arena]
	mov	rdx, sizeof.Diag
	mov	rcx, 4
	call	vec_init
	lea	rdi, [lt_lx]
	lea	rsi, [lt_arena]
	lea	rdx, [lt_intern]
	lea	rcx, [lt_toks]
	lea	r8,  [lt_diags]
	call	lex_init
	lea	rdi, [lt_lx]
	mov	rsi, r12
	mov	rdx, r13
	lea	rcx, [lt_path]
	mov	r8d, LT_PATH_LEN
	call	lex_set_source
	lea	rdi, [lt_lx]
	call	lex_run
	pop	r13
	pop	r12
	pop	rbx
	ret

  lt_ndiag:
	lea	rax, [lt_diags]
	mov	rax, [rax + Vec.len]
	ret

  lt_diag:
	push	rbx
	mov	rsi, rdi
	lea	rdi, [lt_diags]
	call	vec_get
	pop	rbx
	ret

  lt_ntok:
	lea	rax, [lt_toks]
	mov	rax, [rax + Vec.len]
	ret

  lt_tok:
	push	rbx
	mov	rsi, rdi
	lea	rdi, [lt_toks]
	call	vec_get
	pop	rbx
	ret

  lt_check:
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	push	rbp
	mov	r13, rdx
	mov	r14, rcx
	mov	rbp, r8
	sub	rsp, 8
	call	lt_run
	test	eax, eax
	jnz	.dirty
	call	lt_ntok
	cmp	rax, r14
	jne	.bad
	xor	rbx, rbx
  .one:
	cmp	rbx, r14
	jge	.done
	mov	rdi, rbx
	call	lt_tok
	mov	r12, rax
	mov	rax, rbx
	shl	rax, 4
	lea	r15, [r13 + rax]
	mov	ecx, [r15]
	cmp	[r12 + Tok.kind], ecx
	jne	.bad
	mov	ecx, [r15 + 4]
	cmp	ecx, ANY
	je	.skip_aux
	cmp	[r12 + Tok.aux], ecx
	jne	.bad
  .skip_aux:
	mov	ecx, [r15 + 8]
	cmp	ecx, ANY
	je	.skip_start
	cmp	[r12 + Tok.span.start], ecx
	jne	.bad
  .skip_start:
	mov	ecx, [r15 + 12]
	cmp	ecx, ANY
	je	.skip_len
	cmp	[r12 + Tok.span.len], ecx
	jne	.bad
  .skip_len:
	inc	rbx
	jmp	.one
  .done:
	add	rsp, 8
	pop	rbp
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	ret
  .bad:
	mov	edi, ebp
	mov	eax, 231
	syscall
  .dirty:
	mov	eax, 231
	mov	edi, 30
	syscall

segment readable
  lt_path:	db 'fixture.exsc'
  lt_path_end:
  LT_PATH_LEN = lt_path_end - lt_path

  acc_a:
	db	"sha256-1a2b3c", 10
  acc_a_end:
  ACC_A_LEN = acc_a_end - acc_a
  tok_a:
	dd	TOK_HASH, ANY, 0, 13
	dd	TOK_EOF, 0, 14, 0
  tok_a_end:
  TOK_A_N = (tok_a_end - tok_a) / 16

  acc_b:
	db	"sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 10
  acc_b_end:
  ACC_B_LEN = acc_b_end - acc_b
  tok_b:
	dd	TOK_HASH, ANY, 0, 71
	dd	TOK_EOF, 0, 72, 0
  tok_b_end:
  TOK_B_N = (tok_b_end - tok_b) / 16

  acc_c:
	db	"sha256-DEADBEEF09", 10
  acc_c_end:
  ACC_C_LEN = acc_c_end - acc_c
  tok_c:
	dd	TOK_HASH, ANY, 0, 17
	dd	TOK_EOF, 0, 18, 0
  tok_c_end:
  TOK_C_N = (tok_c_end - tok_c) / 16

  acc_d:
	db	"sha256 - x", 10
  acc_d_end:
  ACC_D_LEN = acc_d_end - acc_d
  tok_d:
	dd	TOK_IDENT, ANY, 0, 6
	dd	TOK_PUNCT, PUN_MINUS, 7, 1
	dd	TOK_IDENT, ANY, 9, 1
	dd	TOK_EOF, 0, 11, 0
  tok_d_end:
  TOK_D_N = (tok_d_end - tok_d) / 16

  acc_e:
	db	"sha256-x", 10
  acc_e_end:
  ACC_E_LEN = acc_e_end - acc_e
  tok_e:
	dd	TOK_IDENT, ANY, 0, 6
	dd	TOK_PUNCT, PUN_MINUS, 6, 1
	dd	TOK_IDENT, ANY, 7, 1
	dd	TOK_EOF, 0, 9, 0
  tok_e_end:
  TOK_E_N = (tok_e_end - tok_e) / 16

  acc_f:
	db	"SHA256-123", 10
  acc_f_end:
  ACC_F_LEN = acc_f_end - acc_f
  tok_f:
	dd	TOK_IDENT, ANY, 0, 6
	dd	TOK_PUNCT, PUN_MINUS, 6, 1
	dd	TOK_NUMBER, 0, 7, 3
	dd	TOK_EOF, 0, 11, 0
  tok_f_end:
  TOK_F_N = (tok_f_end - tok_f) / 16

  rej_0:
	db	"sha256-1a2g", 10
  rej_0_end:
  REJ_0_LEN = rej_0_end - rej_0

  rej_1:
	db	"sha256-dead_beef", 10
  rej_1_end:
  REJ_1_LEN = rej_1_end - rej_1

  case_ptrs:
	dq	rej_0, rej_1
  case_tab:
	dd	REJ_0_LEN, 210, 1, 11
	dd	REJ_1_LEN, 210, 1, 16
  CASE_COUNT = 2

  include '../../compiler/shared/unicode/tables/tables.inc'

segment readable writeable
  lt_arena	rb sizeof.Arena
  lt_iarena	rb sizeof.Arena
  lt_intern	rb sizeof.Interner
  lt_toks	rb sizeof.Vec
  lt_diags	rb sizeof.Vec
  lt_lx		rb sizeof.Lexer
