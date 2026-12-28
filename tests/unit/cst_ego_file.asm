; tests/unit/cst_ego_file.asm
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
; CST fixture for §8.6 / §10.1 `EgoFile` (`cst_parse_ego`):
;   A. Full §10.1 manifest (versio, licentia, fontes with HASH tokens,
;      hospites, acceleratores, potestates, numeri, all 4 publica forms,
;      exitus): 0 diagnostics, root is CST_EGO_FILE, lossless length == input,
;      dump contains EGO_FILE, TK_HASH, EGO_TARGET, SIGNATURE.
;   B. Minimal manifest (`ego modulus { potestates { } }`): 0 diagnostics.
;   C. Malformed `fontes` (non-hash `sha256-x` where HASH expected): EXS-E0201.
;   D. Missing leading `ego` keyword: EXS-E0201.
;   E. Unknown entry inside `ego { ... }`: EXS-E0201.
;   F. Unclosed `{` at EOF: EXS-E0202.
;
; Exit 0 = all checks passed.
;
; TEST: run=yes expect-exit=0 audit=pass

include 'format/format.inc'

format ELF64 executable 3
entry start

include '../../compiler/x86_64/cst/cst.inc'

CT_ARENA = 4 shl 20
CT_BUF   = 64 shl 10

segment readable executable
  start:
	call	ct_setup

	; ---- A: full §10.1 manifest -----------------------------------------
	lea	rdi, [src_a]
	mov	rsi, SRC_A_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jnz	.fail11
	lea	rdi, [ct_tree]
	mov	esi, dword [ct_tree + CstTree.root]
	call	cst_green_ptr
	cmp	dword [rax + CstGreen.kind], CST_EGO_FILE
	jne	.fail12
	cmp	qword [rax + CstGreen.tlen], SRC_A_LEN
	jne	.fail13
	call	ct_dump
	lea	rdi, [m_hash]
	mov	rsi, M_HASH_LEN
	call	ct_count
	cmp	rax, 2
	jne	.fail14
	lea	rdi, [m_target]
	mov	rsi, M_TARGET_LEN
	call	ct_count
	cmp	rax, 8			; 5 hospites + 3 exitus
	jne	.fail15
	lea	rdi, [m_sig]
	mov	rsi, M_SIG_LEN
	call	ct_count
	cmp	rax, 1
	jne	.fail16

	; ---- B: minimal manifest --------------------------------------------
	lea	rdi, [src_b]
	mov	rsi, SRC_B_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jnz	.fail21

	; ---- C: bad fontes hash -> EXS-E0201 --------------------------------
	lea	rdi, [src_c]
	mov	rsi, SRC_C_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jz	.fail31
	xor	edi, edi
	call	ct_diag
	cmp	dword [rax + Diag.code_num], 201
	jne	.fail32
	lea	rdi, [ct_tree]
	mov	esi, dword [ct_tree + CstTree.root]
	call	cst_green_ptr
	cmp	qword [rax + CstGreen.tlen], SRC_C_LEN
	jne	.fail33

	; ---- D: missing `ego` -> EXS-E0201 ---------------------------------
	lea	rdi, [src_d]
	mov	rsi, SRC_D_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jz	.fail41
	xor	edi, edi
	call	ct_diag
	cmp	dword [rax + Diag.code_num], 201
	jne	.fail42

	; ---- E: unknown entry -> EXS-E0201 ----------------------------------
	lea	rdi, [src_e]
	mov	rsi, SRC_E_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jz	.fail51
	xor	edi, edi
	call	ct_diag
	cmp	dword [rax + Diag.code_num], 201
	jne	.fail52

	; ---- F: unclosed `{` -> EXS-E0202 ----------------------------------
	lea	rdi, [src_f]
	mov	rsi, SRC_F_LEN
	call	ct_run_ego
	call	ct_ndiag
	test	rax, rax
	jz	.fail61
	xor	edi, edi
	call	ct_diag
	cmp	dword [rax + Diag.code_num], 202
	jne	.fail62

	mov	eax, 231
	xor	edi, edi
	syscall

  .fail11: mov edi, 11
	jmp .die
  .fail12: mov edi, 12
	jmp .die
  .fail13: mov edi, 13
	jmp .die
  .fail14: mov edi, 14
	jmp .die
  .fail15: mov edi, 15
	jmp .die
  .fail16: mov edi, 16
	jmp .die
  .fail21: mov edi, 21
	jmp .die
  .fail31: mov edi, 31
	jmp .die
  .fail32: mov edi, 32
	jmp .die
  .fail33: mov edi, 33
	jmp .die
  .fail41: mov edi, 41
	jmp .die
  .fail42: mov edi, 42
	jmp .die
  .fail51: mov edi, 51
	jmp .die
  .fail52: mov edi, 52
	jmp .die
  .fail61: mov edi, 61
	jmp .die
  .fail62: mov edi, 62
  .die:
	mov	eax, 231
	syscall

  ct_setup:
	push	rbx
	lea	rdi, [ct_arena]
	mov	rsi, CT_ARENA
	call	arena_init
	jc	.boom
	lea	rdi, [ct_iarena]
	mov	rsi, CT_ARENA
	call	arena_init
	jc	.boom
	lea	rdi, [ct_intern]
	lea	rsi, [ct_iarena]
	mov	rdx, 256
	call	intern_init
	pop	rbx
	ret
  .boom:
	mov	eax, 231
	mov	edi, 99
	syscall

  ct_run_ego:
	push	rbx
	push	r12
	push	r13
	mov	r12, rdi
	mov	r13, rsi
	lea	rdi, [ct_arena]
	call	arena_reset
	lea	rdi, [ct_toks]
	lea	rsi, [ct_arena]
	mov	rdx, sizeof.Tok
	mov	rcx, 64
	call	vec_init
	lea	rdi, [ct_diags]
	lea	rsi, [ct_arena]
	mov	rdx, sizeof.Diag
	mov	rcx, 8
	call	vec_init
	lea	rdi, [ct_lx]
	lea	rsi, [ct_arena]
	lea	rdx, [ct_intern]
	lea	rcx, [ct_toks]
	lea	r8,  [ct_diags]
	call	lex_init
	lea	rdi, [ct_lx]
	mov	rsi, r12
	mov	rdx, r13
	lea	rcx, [ct_path]
	mov	r8d, CT_PATH_LEN
	call	lex_set_source
	lea	rdi, [ct_lx]
	call	lex_run
	lea	rdi, [ct_green]
	lea	rsi, [ct_arena]
	mov	rdx, sizeof.CstGreen
	mov	rcx, 128
	call	vec_init
	lea	rdi, [ct_work]
	lea	rsi, [ct_arena]
	mov	rdx, 4
	mov	rcx, 128
	call	vec_init
	lea	rdi, [ct_map]
	lea	rsi, [ct_arena]
	mov	rdx, 128
	call	map_init
	lea	rdi, [ct_tree]
	lea	rsi, [ct_arena]
	lea	rdx, [ct_intern]
	lea	rcx, [ct_green]
	lea	r8,  [ct_work]
	lea	r9,  [ct_map]
	call	cst_tree_init
	lea	rdi, [ct_parser]
	lea	rsi, [ct_lx]
	lea	rdx, [ct_tree]
	call	cst_parse_ego
	pop	r13
	pop	r12
	pop	rbx
	ret

  ct_ndiag:
	lea	rax, [ct_diags]
	mov	rax, [rax + Vec.len]
	ret

  ct_diag:
	push	rbx
	mov	rsi, rdi
	lea	rdi, [ct_diags]
	call	vec_get
	pop	rbx
	ret

  ct_dump:
	push	rbx
	lea	rdi, [ct_out]
	lea	rsi, [ct_buf]
	mov	rdx, CT_BUF
	call	diag_out_init
	lea	rdi, [ct_tree]
	lea	rsi, [ct_out]
	call	cst_dump
	pop	rbx
	ret

  ; ct_count(rdi = needle, rsi = nlen) -> rax = non-overlapping occurrences in ct_buf
  ct_count:
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	mov	r12, rdi
	mov	r13, rsi
	lea	r14, [ct_buf]
	mov	r15, qword [ct_out + DiagOut.len]
	xor	rax, rax
	xor	rbx, rbx
  .scan:
	lea	rcx, [rbx + r13]
	cmp	rcx, r15
	ja	.done
	lea	r9, [r14 + rbx]
	xor	rdx, rdx
  .cmp:
	cmp	rdx, r13
	jae	.hit
	mov	r8b, [r9 + rdx]
	cmp	r8b, [r12 + rdx]
	jne	.next
	inc	rdx
	jmp	.cmp
  .hit:
	inc	rax
	add	rbx, r13
	jmp	.scan
  .next:
	inc	rbx
	jmp	.scan
  .done:
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	ret

segment readable
  ct_path:	db 'ego.exsc'
  ct_path_end:
  CT_PATH_LEN = ct_path_end - ct_path

  m_hash:	db 'TK_HASH@'
  M_HASH_LEN = $ - m_hash
  m_target:	db 'EGO_TARGET@'
  M_TARGET_LEN = $ - m_target
  m_sig:	db 'SIGNATURE@'
  M_SIG_LEN = $ - m_sig

  src_a:
	db	"// ego.exsc fixture", 10
	db	"ego norma.textus {", 10
	db	'    versio    "0.4.1"', 10
	db	'    licentia  "LGPL-3.0-or-later"', 10
	db	"    fontes {", 10
	db	"        norma.nucleus  sha256-1a2b3c", 10
	db	"        unicode.data   sha256-e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", 10
	db	"    }", 10
	db	"    hospites [ x86_64-linux, aarch64-linux, riscv64-linux, wasm32-wasi, none-eabi ]", 10
	db	"    acceleratores [ ]", 10
	db	"    potestates { ambitus, archivum }", 10
	db	"    numeri {", 10
	db	"        rotundatio    ad_parem", 10
	db	"        reassociatio  vetita", 10
	db	"        contractio    explicita", 10
	db	"        subnormales   conservata", 10
	db	"    }", 10
	db	"    publica typus       textus", 10
	db	"    publica structura   lector", 10
	db	"    publica interfacies legibilis", 10
	db	"    publica interfacies legibilis in textus", 10
	db	"    publica functio     lege(l: lector) -> lectus", 10
	db	"    exitus [ lib, dev, doc ]", 10
	db	"}", 10
  src_a_end:
  SRC_A_LEN = src_a_end - src_a

  src_b:
	db	"ego modulus { potestates { } }", 10
  src_b_end:
  SRC_B_LEN = src_b_end - src_b

  src_c:
	db	"ego m { fontes { a.b sha256-x } }", 10
  src_c_end:
  SRC_C_LEN = src_c_end - src_c

  src_d:
	db	"modulus { }", 10
  src_d_end:
  SRC_D_LEN = src_d_end - src_d

  src_e:
	db	'ego m { bogus "1" }', 10
  src_e_end:
  SRC_E_LEN = src_e_end - src_e

  src_f:
	db	'ego m { versio "0.4"', 10
  src_f_end:
  SRC_F_LEN = src_f_end - src_f

  include '../../compiler/shared/unicode/tables/tables.inc'

segment readable writeable
  ct_arena	rb sizeof.Arena
  ct_iarena	rb sizeof.Arena
  ct_intern	rb sizeof.Interner
  ct_toks	rb sizeof.Vec
  ct_diags	rb sizeof.Vec
  ct_lx		rb sizeof.Lexer
  ct_green	rb sizeof.Vec
  ct_work	rb sizeof.Vec
  ct_map	rb sizeof.Map
  ct_tree	rb sizeof.CstTree
  ct_parser	rb sizeof.CstParser
  ct_out	rb sizeof.DiagOut
  ct_buf	rb CT_BUF
