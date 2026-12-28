; compiler/x86_64/prelude/math.asm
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
; Deterministic SSE2-only f64 transcendental math helpers (exp, ln, sin, cos,
; atan2), emitted into OUT only when a module uses a transcendental opcode.
; Every operation matches compiler/x86_64/backend_c/prologue.c.in bit-for-bit.
; No syscalls, no SSE4.1/FMA3, no external dependencies.
; -----------------------------------------------------------------------------

; ---- exsrt_fexp_f64(xmm0 = x) -> xmm0 = exp(x) ------------------------------
exsrt_fexp_f64:
	movq	rax, xmm0
	mov	rcx, 0x7fffffffffffffff
	mov	rdx, rax
	and	rdx, rcx
	mov	r8, 0x7ff0000000000000
	cmp	rdx, r8
	ja	.exp_nan

	mov	r9, 0x40862e42fefa39ef		; ~709.78271289338397
	movq	xmm1, r9
	ucomisd	xmm0, xmm1
	ja	.exp_pos_inf

	mov	r9, 0xc0874910d52d3051		; ~-745.1332191019412
	movq	xmm1, r9
	ucomisd	xmm1, xmm0
	ja	.exp_zero

	mov	r9, 0x3c90000000000000		; 2^-54
	cmp	rdx, r9
	jae	.exp_reduce
	mov	r9, 0x3ff0000000000000		; 1.0
	movq	xmm1, r9
	addsd	xmm0, xmm1
	ret

  .exp_nan:
	mov	rax, 0x7ff8000000000000
	movq	xmm0, rax
	ret
  .exp_pos_inf:
	mov	rax, 0x7ff0000000000000
	movq	xmm0, rax
	ret
  .exp_zero:
	xorpd	xmm0, xmm0
	ret

  .exp_reduce:
	mov	r9, 0x3ff71547652b82fe		; 1 / ln(2)
	movq	xmm1, r9
	movsd	xmm2, xmm0
	mulsd	xmm2, xmm1			; t = x * inv_ln2
	mov	r9, 0x4338000000000000		; 1.5 * 2^52
	movq	xmm3, r9
	addsd	xmm2, xmm3			; kf = t + magic
	movq	rax, xmm2
	sub	rax, r9				; k = (int64_t)(bits(kf) - magic)
	subsd	xmm2, xmm3			; kd = kf - magic

	mov	r9, 0x3fe62e42fee00000		; ln2_hi
	movq	xmm1, r9
	mulsd	xmm1, xmm2			; t1 = kd * ln2_hi
	subsd	xmm0, xmm1			; r1 = x - t1
	mov	r9, 0x3dea39ef35793c76		; ln2_lo
	movq	xmm1, r9
	mulsd	xmm1, xmm2			; t2 = kd * ln2_lo
	subsd	xmm0, xmm1			; r = r1 - t2

	; Degree-12 Horner polynomial in r (xmm0)
	mov	r9, 0x3e21eed8eff8d898		; 1/12!
	movq	xmm1, r9
	mulsd	xmm1, xmm0
	mov	r9, 0x3e5ae64567f544e4		; 1/11!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3e927e4fb7789f5c		; 1/10!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3ec71de3a556c734		; 1/9!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3efa01a01a01a01a		; 1/8!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3f2a01a01a01a01a		; 1/7!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3f56c16c16c16c17		; 1/6!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3f81111111111111		; 1/5!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3fa5555555555555		; 1/4!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3fc5555555555555		; 1/3!
	movq	xmm2, r9
	addsd	xmm1, xmm2
	mulsd	xmm1, xmm0
	mov	r9, 0x3fe0000000000000		; 1/2!
	movq	xmm2, r9
	addsd	xmm1, xmm2

	movsd	xmm2, xmm0
	mulsd	xmm2, xmm0			; r2 = r * r
	mulsd	xmm1, xmm2			; pr2 = p * r2
	addsd	xmm0, xmm1			; pr = r + pr2
	mov	r9, 0x3ff0000000000000		; 1.0
	movq	xmm2, r9
	addsd	xmm0, xmm2			; y = 1.0 + pr

	cmp	rax, 1023
	jg	.exp_hi_scale
	cmp	rax, -1021
	jl	.exp_lo_scale
	add	rax, 1023
	shl	rax, 52
	movq	xmm1, rax
	mulsd	xmm0, xmm1
	ret

  .exp_hi_scale:
	mov	rcx, 1535			; 512 + 1023
	shl	rcx, 52
	movq	xmm1, rcx
	mulsd	xmm0, xmm1
	add	rax, 511			; (k - 512) + 1023
	shl	rax, 52
	movq	xmm1, rax
	mulsd	xmm0, xmm1
	ret

  .exp_lo_scale:
	mov	rcx, 511			; -512 + 1023
	shl	rcx, 52
	movq	xmm1, rcx
	mulsd	xmm0, xmm1
	add	rax, 1535			; (k + 512) + 1023
	shl	rax, 52
	movq	xmm1, rax
	mulsd	xmm0, xmm1
	ret

; ---- exsrt_fln_f64(xmm0 = x) -> xmm0 = ln(x) --------------------------------
exsrt_fln_f64:
	movq	rax, xmm0
	mov	rcx, 0x7fffffffffffffff
	mov	rdx, rax
	and	rdx, rcx
	mov	r8, 0x7ff0000000000000
	cmp	rdx, r8
	ja	.ln_nan
	test	rdx, rdx
	jz	.ln_neg_inf
	test	rax, rax
	js	.ln_nan
	cmp	rax, r8
	je	.ln_pos_inf
	mov	r9, 0x3ff0000000000000		; 1.0
	cmp	rax, r9
	je	.ln_zero

	xor	r10, r10			; e = 0
	mov	rcx, rax
	shr	rcx, 52
	test	rcx, rcx
	jnz	.ln_norm
	mov	r9, 0x4350000000000000		; 2^54
	movq	xmm1, r9
	mulsd	xmm0, xmm1
	movq	rax, xmm0
	mov	r10, -54
  .ln_norm:
	mov	rcx, rax
	shr	rcx, 52
	sub	rcx, 1023
	add	r10, rcx			; e += (ux >> 52) - 1023

	mov	rcx, 0x000fffffffffffff
	and	rax, rcx
	mov	r9, 0x3ff0000000000000
	or	rax, r9				; um in [1, 2)
	mov	r8, 0x3ff6a09e667f3bcd		; sqrt(2)
	cmp	rax, r8
	jbe	.ln_in_range
	mov	r8, 0x0010000000000000
	sub	rax, r8				; um /= 2
	inc	r10				; e += 1
  .ln_in_range:
	movq	xmm0, rax			; m
	movq	xmm1, r9			; 1.0
	subsd	xmm0, xmm1			; f = m - 1.0
	mov	r8, 0x4000000000000000		; 2.0
	movq	xmm2, r8
	movsd	xmm3, xmm2
	addsd	xmm3, xmm0			; denom = 2.0 + f
	movsd	xmm4, xmm0
	divsd	xmm4, xmm3			; s = f / denom
	movsd	xmm5, xmm4
	mulsd	xmm5, xmm4			; w = s * s

	; p = 1/19 .. 1/3 in w (xmm5)
	mov	r9, 0x3faaf286bca1af28		; 1/19
	movq	xmm1, r9
	mulsd	xmm1, xmm5
	mov	r9, 0x3fae1e1e1e1e1e1e		; 1/17
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fb1111111111111		; 1/15
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fb3b13b13b13b14		; 1/13
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fb745d1745d1746		; 1/11
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fbc71c71c71c71c		; 1/9
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fc2492492492492		; 1/7
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fc999999999999a		; 1/5
	movq	xmm3, r9
	addsd	xmm1, xmm3
	mulsd	xmm1, xmm5
	mov	r9, 0x3fd5555555555555		; 1/3
	movq	xmm3, r9
	addsd	xmm1, xmm3

	mulsd	xmm1, xmm5			; R = p * w
	mulsd	xmm1, xmm2			; R = R * 2.0

	movsd	xmm2, xmm0
	mulsd	xmm2, xmm0			; f2 = f * f
	mov	r9, 0x3fe0000000000000		; 0.5
	movq	xmm3, r9
	mulsd	xmm2, xmm3			; hfsq = 0.5 * f2
	addsd	xmm1, xmm2			; hr = hfsq + R
	mulsd	xmm4, xmm1			; shr = s * hr
	subsd	xmm0, xmm2			; fh = f - hfsq
	addsd	xmm0, xmm4			; ln_m = fh + shr

	test	r10, r10
	jz	.ln_done
	cvtsi2sd xmm1, r10			; ed = (double)e
	mov	r9, 0x3dea39ef35793c76		; ln2_lo
	movq	xmm2, r9
	mulsd	xmm2, xmm1			; elo = ed * ln2_lo
	addsd	xmm0, xmm2			; lo = elo + ln_m
	mov	r9, 0x3fe62e42fee00000		; ln2_hi
	movq	xmm2, r9
	mulsd	xmm1, xmm2			; hi = ed * ln2_hi
	addsd	xmm0, xmm1			; hi + lo
  .ln_done:
	ret
  .ln_nan:
	mov	rax, 0x7ff8000000000000
	movq	xmm0, rax
	ret
  .ln_neg_inf:
	mov	rax, 0xfff0000000000000
	movq	xmm0, rax
	ret
  .ln_pos_inf:
	mov	rax, 0x7ff0000000000000
	movq	xmm0, rax
	ret
  .ln_zero:
	xorpd	xmm0, xmm0
	ret

; ---- exsrt_fsin_f64 / exsrt_fcos_f64 ----------------------------------------
exsrt_fsin_f64:
	xor	edi, edi			; is_cos = 0
	jmp	exsrt_trig_f64

exsrt_fcos_f64:
	mov	edi, 1				; is_cos = 1

exsrt_trig_f64:
	movq	rax, xmm0
	mov	rcx, 0x7fffffffffffffff
	mov	rdx, rax
	and	rdx, rcx
	mov	r8, 0x7ff0000000000000
	cmp	rdx, r8
	jae	.trig_nan
	test	rdx, rdx
	jnz	.trig_nonzero
	test	edi, edi
	jz	.trig_ret_self
	mov	rax, 0x3ff0000000000000		; cos(+-0.0) = 1.0
	movq	xmm0, rax
  .trig_ret_self:
	ret
  .trig_nan:
	mov	rax, 0x7ff8000000000000
	movq	xmm0, rax
	ret

  .trig_nonzero:
	mov	r8, 0x4120000000000000		; 2^19
	cmp	rdx, r8
	jae	.trig_large

	; Cody-Waite 3-part reduction for |x| < 2^19
	mov	r9, 0x3fe45f306dc9c883		; 2 / pi
	movq	xmm1, r9
	movsd	xmm2, xmm0
	mulsd	xmm2, xmm1			; t = x * inv_pio2
	mov	r9, 0x4338000000000000		; 1.5 * 2^52
	movq	xmm3, r9
	addsd	xmm2, xmm3			; kf = t + magic
	movq	rax, xmm2
	sub	rax, r9				; k
	subsd	xmm2, xmm3			; kd = kf - magic

	mov	r9, 0x3ff921fb54400000		; pio2_1
	movq	xmm1, r9
	mulsd	xmm1, xmm2
	subsd	xmm0, xmm1
	mov	r9, 0x3dd0b4611a600000		; pio2_2
	movq	xmm1, r9
	mulsd	xmm1, xmm2
	subsd	xmm0, xmm1
	mov	r9, 0x3ba3198a2e037073		; pio2_3
	movq	xmm1, r9
	mulsd	xmm1, xmm2
	subsd	xmm0, xmm1			; r
	jmp	.trig_eval

  .trig_large:
	; Payne-Hanek for |x| >= 2^19; preserve rbx, r12, r13, r14, r15
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp, 32				; w[0..4] at [rsp..rsp+19]

	mov	r15, rax			; save ux
	shr	r15, 63				; neg = ux >> 63
	mov	rcx, rax
	shr	rcx, 52
	and	ecx, 0x7ff
	sub	ecx, 1023			; e (>= 19)
	mov	rdx, 0x000fffffffffffff
	and	rax, rdx
	mov	rdx, 0x0010000000000000
	or	rax, rdx			; m (53-bit)
	mov	r12, rax
	shr	r12, 32				; m_hi
	mov	r13d, eax			; m_lo (zero-extended)

	add	ecx, 10				; bit0 = e + 10
	mov	esi, ecx
	shr	esi, 5				; wi = bit0 >> 5
	and	ecx, 31				; bi = bit0 & 31
	lea	r8, [exsrt_inv_pio2_tbl]
	xor	r9d, r9d			; i = 0
  .ph_wloop:
	mov	eax, esi
	add	eax, r9d
	mov	edx, [r8 + rax*4]		; a = tbl[wi + i]
	test	ecx, ecx
	jz	.ph_wstore
	mov	r10d, [r8 + rax*4 + 4]		; b = tbl[wi + i + 1]
	shl	edx, cl
	mov	r11d, 32
	sub	r11d, ecx
	xchg	ecx, r11d
	shr	r10d, cl
	xchg	ecx, r11d
	or	edx, r10d
  .ph_wstore:
	mov	[rsp + r9*4], edx
	inc	r9d
	cmp	r9d, 5
	jl	.ph_wloop

	; Overflow-proof 32-bit limb accumulation:
	; For each limb i = 3, 2, 1, 0:
	;   p_lo = m_lo * w[i], p_hi = m_hi * w[i+1]
	;   s1 = (p_lo & 0xffffffff) + (p_hi & 0xffffffff) + carry
	;   p[i] = (uint32_t)s1
	;   carry = (s1 >> 32) + (p_lo >> 32) + (p_hi >> 32)
	; i = 3 (only need carry)
	mov	eax, [rsp + 12]
	imul	rax, r13			; p_lo
	mov	edx, [rsp + 16]
	imul	rdx, r12			; p_hi
	mov	ecx, eax
	mov	esi, edx
	add	rcx, rsi			; s1
	shr	rcx, 32
	shr	rax, 32
	shr	rdx, 32
	add	rax, rdx
	add	rax, rcx			; carry in rax

	; i = 2 -> p2 (r14d)
	mov	r8d, [rsp + 8]
	imul	r8, r13				; p_lo
	mov	r9d, [rsp + 12]
	imul	r9, r12				; p_hi
	mov	ecx, r8d
	mov	esi, r9d
	add	rcx, rsi
	add	rcx, rax			; s1
	mov	r14d, ecx			; p2
	shr	rcx, 32
	shr	r8, 32
	shr	r9, 32
	lea	rax, [r8 + r9]
	add	rax, rcx			; carry

	; i = 1 -> p1 (r11d)
	mov	r8d, [rsp + 4]
	imul	r8, r13				; p_lo
	mov	r9d, [rsp + 8]
	imul	r9, r12				; p_hi
	mov	ecx, r8d
	mov	esi, r9d
	add	rcx, rsi
	add	rcx, rax			; s1
	mov	r11d, ecx			; p1
	shr	rcx, 32
	shr	r8, 32
	shr	r9, 32
	lea	rax, [r8 + r9]
	add	rax, rcx			; carry

	; i = 0 -> p0 (ebx)
	mov	r8d, [rsp]
	imul	r8, r13				; p_lo
	mov	r9d, [rsp + 4]
	imul	r9, r12				; p_hi
	mov	ecx, r8d
	mov	esi, r9d
	add	rcx, rsi
	add	rcx, rax			; s1
	mov	ebx, ecx			; p0

	mov	eax, ebx
	shr	eax, 30				; q = p0 >> 30 (zero-extended into rax)

	; frac = ((p0 & 0x3fffffff) << 34) | (p1 << 2) | (p2 >> 30)
	and	ebx, 0x3fffffff
	shl	rbx, 34
	mov	rdx, r11			; p1 (already zero-extended in r11)
	shl	rdx, 2
	or	rbx, rdx
	mov	edx, r14d
	shr	edx, 30
	or	rbx, rdx			; frac in rbx

	xor	ecx, ecx			; fneg = 0
	test	rbx, rbx
	jns	.ph_frac_pos
	inc	rax
	and	rax, 3
	neg	rbx
	mov	ecx, 1
  .ph_frac_pos:
	mov	rdx, rbx
	shr	rdx, 32				; frac >> 32 (unsigned 32-bit in 64-bit rdx)
	cvtsi2sd xmm0, rdx
	mov	r9, 0x3df0000000000000		; 2^-32
	movq	xmm1, r9
	mulsd	xmm0, xmm1			; f_hi

	mov	edx, ebx			; frac & 0xffffffff (zero-extended into rdx)
	cvtsi2sd xmm2, rdx
	mov	r9, 0x3bf0000000000000		; 2^-64
	movq	xmm1, r9
	mulsd	xmm2, xmm1			; f_lo

	mov	r9, 0x3ff921fb54442d18		; pio2_hi
	movq	xmm3, r9
	mov	r9, 0x3c91a62633145c07		; pio2_lo
	movq	xmm4, r9

	movsd	xmm1, xmm0
	mulsd	xmm1, xmm3			; a = f_hi * pio2_hi
	mulsd	xmm2, xmm3			; b = f_lo * pio2_hi
	mulsd	xmm0, xmm4			; c = f_hi * pio2_lo
	addsd	xmm2, xmm0			; bc = b + c
	addsd	xmm1, xmm2			; r = a + bc
	movsd	xmm0, xmm1

	mov	r9, 0x8000000000000000
	movq	xmm5, r9
	test	ecx, ecx
	jz	.ph_no_fneg
	xorpd	xmm0, xmm5
  .ph_no_fneg:
	test	r15, r15
	jz	.ph_done
	xorpd	xmm0, xmm5
	neg	rax
	and	rax, 3
  .ph_done:
	add	rsp, 32
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx

  .trig_eval:
	; rax = k, edi = is_cos, xmm0 = r
	movsxd	rcx, edi
	add	rax, rcx
	and	rax, 3				; q = (k + is_cos) & 3
	test	rax, 1
	jnz	.trig_cos_core

	; sin_core(r)
	movsd	xmm1, xmm0
	mulsd	xmm1, xmm0			; z = r * r
	mov	r9, 0x3de5d93a5acfd57c		; S6
	movq	xmm2, r9
	mulsd	xmm2, xmm1
	mov	r9, 0xbe5ae5e68a2b9ceb		; S5
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3ec71de357b1fe7d		; S4
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbf2a01a019c161d5		; S3
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3f8111111110f8a6		; S2
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfc5555555555549		; S1
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1			; pz = p * z
	mulsd	xmm2, xmm0			; pr = pz * r
	addsd	xmm0, xmm2			; r + pr
	jmp	.trig_sign

  .trig_cos_core:
	; cos_core(r)
	movsd	xmm1, xmm0
	mulsd	xmm1, xmm0			; z = r * r
	mov	r9, 0xbda8fae9be8838d4		; C6
	movq	xmm2, r9
	mulsd	xmm2, xmm1
	mov	r9, 0x3e21ee9ebdb4b1c4		; C5
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbe927e4f809c52ad		; C4
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3efa01a019ddbcd9		; C3
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbf56c16c16c15177		; C2
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fa555555555554c		; C1
	movq	xmm3, r9
	addsd	xmm2, xmm3

	mov	r9, 0x3fe0000000000000		; 0.5
	movq	xmm3, r9
	mulsd	xmm3, xmm1			; hz = 0.5 * z
	mov	r9, 0x3ff0000000000000		; 1.0
	movq	xmm4, r9
	movsd	xmm0, xmm4
	subsd	xmm0, xmm3			; w = 1.0 - hz
	subsd	xmm4, xmm0			; rem = 1.0 - w
	subsd	xmm4, xmm3			; rem = rem - hz
	movsd	xmm3, xmm1
	mulsd	xmm3, xmm1			; z2 = z * z
	mulsd	xmm2, xmm3			; pz2 = p * z2
	addsd	xmm2, xmm4			; tail = pz2 + rem
	addsd	xmm0, xmm2			; w + tail

  .trig_sign:
	test	rax, 2
	jz	.trig_done
	mov	r9, 0x8000000000000000
	movq	xmm1, r9
	xorpd	xmm0, xmm1
  .trig_done:
	ret

; ---- exsrt_atan_core(xmm0 = u) -> xmm0 = atan(u), |u| <= 0.268 --------------
exsrt_atan_core:
	movsd	xmm1, xmm0
	mulsd	xmm1, xmm0			; z = u * u
	mov	r9, 0x3fa47ae147ae147b		; +1/25
	movq	xmm2, r9
	mulsd	xmm2, xmm1
	mov	r9, 0xbfa642c8590b2164		; -1/23
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fa8618618618618		; +1/21
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfaaf286bca1af28		; -1/19
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fae1e1e1e1e1e1e		; +1/17
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfb1111111111111		; -1/15
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fb3b13b13b13b14		; +1/13
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfb745d1745d1746		; -1/11
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fbc71c71c71c71c		; +1/9
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfc2492492492492		; -1/7
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0x3fc999999999999a		; +1/5
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1
	mov	r9, 0xbfd5555555555555		; -1/3
	movq	xmm3, r9
	addsd	xmm2, xmm3
	mulsd	xmm2, xmm1			; pz = p * z
	mulsd	xmm2, xmm0			; pu = pz * u
	addsd	xmm0, xmm2			; u + pu
	ret

; ---- exsrt_atan_pos_le1(xmm0 = t) -> xmm0 = atan(t), 0 <= t <= 1 ------------
exsrt_atan_pos_le1:
	mov	r9, 0x3fd126145e9ecd56		; tan(pi/12)
	movq	xmm1, r9
	ucomisd	xmm1, xmm0
	jae	exsrt_atan_core

	mov	r9, 0x3fe5c28f5c28f5c3		; 0.68
	movq	xmm1, r9
	ucomisd	xmm1, xmm0
	jae	.atan_mid

	mov	r9, 0x3ff0000000000000		; 1.0
	movq	xmm1, r9
	movsd	xmm2, xmm0
	subsd	xmm2, xmm1			; num = t - 1.0
	addsd	xmm0, xmm1			; den = t + 1.0
	divsd	xmm2, xmm0			; u = num / den
	movsd	xmm0, xmm2
	call	exsrt_atan_core
	mov	r9, 0x3c81a62633145c07		; pi4_lo
	movq	xmm1, r9
	addsd	xmm0, xmm1
	mov	r9, 0x3fe921fb54442d18		; pi4_hi
	movq	xmm1, r9
	addsd	xmm0, xmm1
	ret

  .atan_mid:
	mov	r9, 0x3ffbb67ae8584caa		; sqrt(3)
	movq	xmm1, r9
	mov	r9, 0x3ff0000000000000		; 1.0
	movq	xmm2, r9
	movsd	xmm3, xmm0
	mulsd	xmm3, xmm1			; t * sqrt(3)
	subsd	xmm3, xmm2			; num = t * sqrt(3) - 1.0
	addsd	xmm0, xmm1			; den = t + sqrt(3)
	divsd	xmm3, xmm0			; u = num / den
	movsd	xmm0, xmm3
	call	exsrt_atan_core
	mov	r9, 0x3c8ee69e8e9d6321		; pi6_lo
	movq	xmm1, r9
	addsd	xmm0, xmm1
	mov	r9, 0x3fe0c152382d7365		; pi6_hi
	movq	xmm1, r9
	addsd	xmm0, xmm1
	ret

; ---- exsrt_fatan2_f64(xmm0 = y, xmm1 = x) -> xmm0 = atan2(y, x) -------------
exsrt_fatan2_f64:
	movq	rax, xmm0			; uy
	movq	rcx, xmm1			; ux
	mov	r8, 0x7fffffffffffffff
	mov	rdx, rax
	and	rdx, r8				; ay
	mov	rsi, rcx
	and	rsi, r8				; ax
	mov	r9, 0x7ff0000000000000
	cmp	rdx, r9
	ja	.a2_nan
	cmp	rsi, r9
	ja	.a2_nan

	mov	r10, 0x8000000000000000
	mov	rdi, rax
	and	rdi, r10			; sy
	and	rcx, r10			; sx

	test	rdx, rdx
	jnz	.a2_y_nz
	test	rcx, rcx
	jz	.a2_ret_y			; y == +-0, x >= +0 -> y
	mov	rax, 0x400921fb54442d18		; pi
	or	rax, rdi
	movq	xmm0, rax
  .a2_ret_y:
	ret

  .a2_y_nz:
	test	rsi, rsi
	jnz	.a2_x_nz
	mov	rax, 0x3ff921fb54442d18		; pi/2
	or	rax, rdi
	movq	xmm0, rax
	ret

  .a2_x_nz:
	cmp	rdx, r9
	jne	.a2_y_fin
	cmp	rsi, r9
	jne	.a2_pio2
	mov	rax, 0x3fe921fb54442d18		; pi/4
	test	rcx, rcx
	jz	.a2_inf_ret
	mov	rax, 0x4002d97c7f3321d2		; 3*pi/4
  .a2_inf_ret:
	or	rax, rdi
	movq	xmm0, rax
	ret
  .a2_pio2:
	mov	rax, 0x3ff921fb54442d18		; pi/2
	or	rax, rdi
	movq	xmm0, rax
	ret

  .a2_y_fin:
	cmp	rsi, r9
	jne	.a2_general
	xor	eax, eax			; 0.0
	test	rcx, rcx
	jz	.a2_xinf_ret
	mov	rax, 0x400921fb54442d18		; pi
  .a2_xinf_ret:
	or	rax, rdi
	movq	xmm0, rax
	ret

  .a2_nan:
	mov	rax, 0x7ff8000000000000
	movq	xmm0, rax
	ret

  .a2_general:
	; Save sy (rdi) and sx (rcx) on stack (16-byte aligned across call)
	push	rdi
	push	rcx
	sub	rsp, 8
	movq	xmm0, rdx			; dy = |y|
	movq	xmm1, rsi			; dx = |x|
	cmp	rdx, rsi
	ja	.a2_gt
	divsd	xmm0, xmm1			; t = dy / dx
	call	exsrt_atan_pos_le1
	jmp	.a2_quad
  .a2_gt:
	divsd	xmm1, xmm0			; t = dx / dy
	movsd	xmm0, xmm1
	call	exsrt_atan_pos_le1
	mov	r9, 0x3c91a62633145c07		; pio2_lo
	movq	xmm1, r9
	subsd	xmm1, xmm0			; d = pio2_lo - a
	mov	r9, 0x3ff921fb54442d18		; pio2_hi
	movq	xmm0, r9
	addsd	xmm0, xmm1			; z = pio2_hi + d

  .a2_quad:
	add	rsp, 8
	pop	rcx				; sx
	pop	rdi				; sy
	test	rcx, rcx
	jz	.a2_apply_sy
	mov	r9, 0x3ca1a62633145c07		; pi_lo
	movq	xmm1, r9
	subsd	xmm1, xmm0			; d = pi_lo - z
	mov	r9, 0x400921fb54442d18		; pi_hi
	movq	xmm0, r9
	addsd	xmm0, xmm1			; z = pi_hi + d
  .a2_apply_sy:
	movq	rax, xmm0
	xor	rax, rdi
	movq	xmm0, rax
	ret

; ---- Payne-Hanek 2/pi table (44 x uint32_t, zero 0F 05 sequences) -----------
exsrt_inv_pio2_tbl:
	dd	0x00000000, 0x00000000
	dd	0xa2f9836e, 0x4e441529, 0xfc2757d1, 0xf534ddc0
	dd	0xdb629599, 0x3c439041, 0xfe5163ab, 0xdebbc561
	dd	0xb7246e3a, 0x424dd2e0, 0x06492eea, 0x09d1921c
	dd	0xfe1deb1c, 0xb129a73e, 0xe88235f5, 0x2ebb4484
	dd	0xe99c7026, 0xb45f7e41, 0x3991d639, 0x835339f4
	dd	0x9c845f8b, 0xbdf9283b, 0x1ff897ff, 0xde05980f
	dd	0xef2f118b, 0x5a0a6d1f, 0x6d367ecf, 0x27cb09b7
	dd	0x4f463f66, 0x9e5fea2d, 0x7527bac7, 0xebe5f17b
	dd	0x3d0739f7, 0x8a5292ea, 0x6bfb5fb1, 0x1f8d5d08
	dd	0x56033046, 0xfc7b6bab, 0xf0cfbc20, 0x9af4361d
	dd	0x00000000, 0x00000000
