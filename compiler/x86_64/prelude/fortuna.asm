; compiler/x86_64/prelude/fortuna.asm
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
; The runtime half of explicit cryptographic randomness (`fortuna`, spec §4.6,
; ADR 0023): Linux `getrandom(2)` (x86-64 syscall 318, flags = 0).
;
; GATED ON `EXS_POTESTAS_FORTUNA`. Copied into an emitted program ONLY when
; the program's capability closure includes `fortuna`, so programs without
; `fortuna` carry no `getrandom` syscall site and stay byte-for-byte identical.
;
; CALLING CONVENTION. Plain SysV AMD64. Scratch is restricted to caller-saved
; registers (`rax rcx rdx rsi rdi r8-r11`). `syscall` clobbers `rax`, `rcx`,
; and `r11` and preserves all other registers; nothing is held live in `rcx`
; or `r11` across `syscall`.
;
; SYSCALL AUDIT. The single syscall site is `mov eax, 318 / syscall`, with the
; immediate directly adjacent to `syscall` so `tools/syscall-audit.sh` resolves
; it to `getrandom(318)` under `--potestates ...fortuna`.
; -----------------------------------------------------------------------------

if ~ defined EXS_POTESTAS_FORTUNA
	err 'fortuna.asm: EXS_POTESTAS_FORTUNA is undefined -- include prelude.asm first'
end if

if EXS_POTESTAS_FORTUNA

EXS_FORTUNA_TAG		= 0
EXS_FORTUNA_PAYLOAD	= 1
EXS_FORTUNA_PROSPERUM	= 0
EXS_FORTUNA_ADVERSUM	= 1

; bfausr_exsrt_christus_fortuna(m: ptr) -> ptr
;   `m.fortuna()`. Total on `Christus` (spec §4.7), idempotent. The carrier is
;   opaque: holding the `fortuna` token authorizes CSPRNG draws and needs no
;   mutable storage in prelude_data.asm.
bfausr_exsrt_christus_fortuna:
	mov	rax, rdi
	ret

; exsrt_fortuna_fill(buf: rdi, n: rsi) -> rax = n on full fill, or -errno
;   Fills exactly `n` bytes at `buf` from Linux `getrandom(2)` with flags = 0
;   (blocks until the kernel CSPRNG is initialized; never falls back to weak
;   randomness or silent zero-fill). Loops on short reads and `-EINTR`.
;   `n == 0` issues no syscall and returns 0.
exsrt_fortuna_fill:
	mov	r8, rsi				; original requested length
	test	rsi, rsi
	jz	.done				; n == 0: no syscall
  .loop:
	xor	edx, edx			; flags = 0 (GRND_RANDOM/NONBLOCK clear)
	mov	eax, 318			; SYS_getrandom -- adjacent to syscall
	syscall
	cmp	rax, -4096			; raw -errno range: [-4095, -1]
	ja	.err
	test	rax, rax
	jz	.eio				; defensive: 0 bytes while remaining > 0
	add	rdi, rax
	sub	rsi, rax
	jnz	.loop				; short read: continue until full
  .done:
	mov	rax, r8
	ret
  .err:
	cmp	eax, -4				; -EINTR: retry with unchanged rdi, rsi
	je	.loop
	ret					; negative -errno in rax
  .eio:
	mov	rax, -5				; -EIO
	ret

; bfausr_exsrt_fortuna_imple_octetos(ret: ptr, f: ptr, b: ptr, n: u64) -> void
;   `f.imple_octetos(b, n)` -> `eventus<mensura, erratum>`.
;   Writes `prosperum(n)` when all `n` bytes were filled, or
;   `adversum(erratum { numerus: errno })` on kernel failure.
bfausr_exsrt_fortuna_imple_octetos:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	mov	[rbp - 8], rdi			; ret
	mov	rdi, rdx			; b
	mov	rsi, rcx			; n
	call	exsrt_fortuna_fill
	mov	rdi, [rbp - 8]			; ret
	test	rax, rax
	js	.adversum
	mov	byte [rdi + EXS_FORTUNA_TAG], EXS_FORTUNA_PROSPERUM
	mov	[rdi + EXS_FORTUNA_PAYLOAD], rax
	mov	rsp, rbp
	pop	rbp
	ret
  .adversum:
	neg	rax
	mov	byte [rdi + EXS_FORTUNA_TAG], EXS_FORTUNA_ADVERSUM
	mov	[rdi + EXS_FORTUNA_PAYLOAD], ax
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_fortuna_alea_u64(f: ptr) -> u64
;   `f.alea_u64()`: draws 8 cryptographically random bytes from `getrandom(2)`.
;   Traps via `exsrt_abort` on non-EINTR kernel failure (never returns zeros).
bfausr_exsrt_fortuna_alea_u64:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	lea	rdi, [rbp - 8]
	mov	esi, 8
	call	exsrt_fortuna_fill
	cmp	rax, 8
	jne	.trap
	mov	rax, [rbp - 8]
	mov	rsp, rbp
	pop	rbp
	ret
  .trap:
	mov	edi, EXS_ABORTUS_NUMERICUS
	jmp	exsrt_abort

; bfausr_exsrt_fortuna_alea_u32(f: ptr) -> u32
;   `f.alea_u32()`: draws 4 cryptographically random bytes from `getrandom(2)`.
;   Traps via `exsrt_abort` on non-EINTR kernel failure (never returns zeros).
bfausr_exsrt_fortuna_alea_u32:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	lea	rdi, [rbp - 8]
	mov	esi, 4
	call	exsrt_fortuna_fill
	cmp	rax, 4
	jne	.trap
	mov	eax, [rbp - 8]
	mov	rsp, rbp
	pop	rbp
	ret
  .trap:
	mov	edi, EXS_ABORTUS_NUMERICUS
	jmp	exsrt_abort

end if	; EXS_POTESTAS_FORTUNA
