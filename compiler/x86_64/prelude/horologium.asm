; compiler/x86_64/prelude/horologium.asm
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
; Explicit clocks (`horologium`): ADR 0023.
;
; A verbatim executable blob copied into OUT by backend_fasmg/program.inc ONLY
; when the program's capability mask holds `horologium` (same contract as
; archivum.asm: no format, no entry, no segment, no include, no data).
;
; THE GATE. Everything below sits in `if EXS_POTESTAS_HOROLOGIUM`: with the
; atom at 0 this file assembles to zero bytes, so a binary whose closure lacks
; `horologium` is byte-identical with or without it, and its syscall audit is
; unchanged.
;
; SYSCALLS, under `horologium` and nothing else (ADR 0023):
;   clock_gettime(228)  nunc_ns (CLOCK_MONOTONIC = 1) and epocha_ns
;                       (CLOCK_REALTIME = 0); clock id is hardcoded per
;                       entry point so a monotonic clock can never query
;                       wall time and vice versa.
;   nanosleep(35)       dormi_ns (retries on EINTR with remaining time;
;                       ns == 0 issues no syscall).
;
; Calling convention: plain SysV, scratch only in rax rcx rdx rsi rdi r8-r11,
; nothing live in rcx or r11 across a syscall. No callee-saved register is
; touched.
;
; Spec: docs/spec/exsecutor-spec-v0.4.md 4.6, 4.7. ADR 0023.
; -----------------------------------------------------------------------------

if ~ defined EXS_POTESTAS_HOROLOGIUM
	err 'horologium.asm: EXS_POTESTAS_HOROLOGIUM is undefined -- include prelude.asm first'
end if

if EXS_POTESTAS_HOROLOGIUM

EXS_HOROLOGIUM_H		= 0
EXS_HOROLOGIUM_ID		= 8
EXS_HOROLOGIUM_SIZE		= 16
EXS_HOROLOGIUM_MURALE_H		= 0
EXS_HOROLOGIUM_MURALE_ID	= 8
EXS_HOROLOGIUM_MURALE_SIZE	= 16

EXS_CLOCK_REALTIME		= 0
EXS_CLOCK_MONOTONIC		= 1
EXS_SYS_CLOCK_GETTIME		= 228
EXS_SYS_NANOSLEEP		= 35
EXS_HOROLOGIUM_NS_PER_SEC	= 1000000000
EXS_HOROLOGIUM_EINTR		= 4

; bfausr_exsrt_christus_horologium(m: ptr) -> ptr
;   m.horologium() -- total (spec 4.7). Returns the Christus carrier address as
;   an opaque horologium atom token, matching exsrt_christus_archivum.
bfausr_exsrt_christus_horologium:
	mov	rax, rdi
	ret

; bfausr_exsrt_horologium_monotonicum(ret: ptr, h: ptr) -> void
;   Horologium.monotonicum(h) -- writes { h, CLOCK_MONOTONIC, 0 } into *ret.
bfausr_exsrt_horologium_monotonicum:
	mov	[rdi + EXS_HOROLOGIUM_H], rsi
	mov	dword [rdi + EXS_HOROLOGIUM_ID], EXS_CLOCK_MONOTONIC
	mov	dword [rdi + EXS_HOROLOGIUM_ID + 4], 0
	ret

; bfausr_exsrt_horologium_murale(ret: ptr, h: ptr) -> void
;   HorologiumMurale.murale(h) -- writes { h, CLOCK_REALTIME, 0 } into *ret.
bfausr_exsrt_horologium_murale:
	mov	[rdi + EXS_HOROLOGIUM_MURALE_H], rsi
	mov	dword [rdi + EXS_HOROLOGIUM_MURALE_ID], EXS_CLOCK_REALTIME
	mov	dword [rdi + EXS_HOROLOGIUM_MURALE_ID + 4], 0
	ret

; bfausr_exsrt_horologium_nunc_ns(c: ptr) -> u64
;   c.nunc_ns() -- CLOCK_MONOTONIC nanoseconds as u64.
;   clockid is hardcoded to EXS_CLOCK_MONOTONIC (1) rather than read from *c.
bfausr_exsrt_horologium_nunc_ns:
	sub	rsp, 24			; 16-byte struct timespec at [rsp], 16-aligned
	mov	edi, EXS_CLOCK_MONOTONIC
	mov	rsi, rsp
	mov	eax, EXS_SYS_CLOCK_GETTIME
	syscall
	test	rax, rax
	js	.err
	mov	rax, [rsp]		; tv_sec (i64)
	test	rax, rax
	js	.err
	mov	ecx, EXS_HOROLOGIUM_NS_PER_SEC
	mul	rcx			; rdx:rax = (u64)tv_sec * 1e9
	add	rax, [rsp + 8]		; + tv_nsec
	add	rsp, 24
	ret
  .err:
	xor	eax, eax
	add	rsp, 24
	ret

; bfausr_exsrt_horologium_epocha_ns(w: ptr) -> u64
;   w.epocha_ns() -- CLOCK_REALTIME UTC nanoseconds since Unix epoch as u64.
;   clockid is hardcoded to EXS_CLOCK_REALTIME (0) rather than read from *w.
bfausr_exsrt_horologium_epocha_ns:
	sub	rsp, 24			; 16-byte struct timespec at [rsp], 16-aligned
	xor	edi, edi		; EXS_CLOCK_REALTIME = 0
	mov	rsi, rsp
	mov	eax, EXS_SYS_CLOCK_GETTIME
	syscall
	test	rax, rax
	js	.err
	mov	rax, [rsp]		; tv_sec (i64)
	test	rax, rax
	js	.err
	mov	ecx, EXS_HOROLOGIUM_NS_PER_SEC
	mul	rcx			; rdx:rax = (u64)tv_sec * 1e9
	add	rax, [rsp + 8]		; + tv_nsec
	add	rsp, 24
	ret
  .err:
	xor	eax, eax
	add	rsp, 24
	ret

; bfausr_exsrt_horologium_dormi_ns(c: ptr, ns: u64) -> u64
;   c.dormi_ns(ns) -- sleeps for ns nanoseconds via nanosleep(35).
;   Returns 0 on full sleep (or ns == 0, with no syscall). Retries on EINTR
;   using the kernel-returned remaining timespec. On unrecoverable error,
;   returns remaining nanoseconds from req.
bfausr_exsrt_horologium_dormi_ns:
	test	rsi, rsi
	jz	.zero
	sub	rsp, 40			; [rsp..+15]=req, [+16..+31]=rem, 16-aligned
	mov	rax, rsi
	xor	edx, edx
	mov	r8d, EXS_HOROLOGIUM_NS_PER_SEC
	div	r8			; rax = tv_sec (<= 1.84e10 < INT64_MAX), rdx = tv_nsec
	mov	[rsp], rax
	mov	[rsp + 8], rdx
  .again:
	mov	rdi, rsp
	lea	rsi, [rsp + 16]
	mov	eax, EXS_SYS_NANOSLEEP
	syscall
	test	rax, rax
	jz	.ok
	cmp	rax, -EXS_HOROLOGIUM_EINTR
	jne	.fail
	mov	rax, [rsp + 16]
	mov	rdx, [rsp + 24]
	mov	[rsp], rax
	mov	[rsp + 8], rdx
	jmp	.again
  .ok:
	xor	eax, eax
	add	rsp, 40
	ret
  .fail:
	mov	rax, [rsp]
	mov	ecx, EXS_HOROLOGIUM_NS_PER_SEC
	mul	rcx
	add	rax, [rsp + 8]
	add	rsp, 40
	ret
  .zero:
	xor	eax, eax
	ret

end if	; EXS_POTESTAS_HOROLOGIUM
