; compiler/x86_64/prelude/rete.asm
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
; Native Linux IPv4 networking capability (`rete`, ADR 0023).
;
; EMITTED ONLY WHEN `rete` IS IN THE PROGRAM'S CAPABILITY MASK
; (backend_fasmg/program.inc, gated on BFA_POTESTAS_RETE). Programs that do
; not hold `rete` contain zero bytes of this file and zero socket syscalls.
;
; All three handle types (`Auscultator`, `Connexio`, `Datagramma`) share one
; 16-byte layout: { r: ptr @0, descriptor: i32 @8, pad: i32 @12 }.
; Every routine returns `eventus<T, erratum>` via the hidden return pointer in
; rdi: tag byte at +0 (0 = prosperum, 1 = adversum), payload packed at +1.
;
; Calling convention: plain SysV ABI (preserve rbx, rbp, r12-r15; scratch
; rax, rcx, rdx, rsi, rdi, r8-r11). Every `syscall` is immediately preceded
; by `mov eax, <nr>` so tools/syscall-audit.sh resolves every site statically.
; No data bytes are placed in this executable segment.
; -----------------------------------------------------------------------------

if EXS_POTESTAS_RETE

EXS_RETE_R		= 0
EXS_RETE_DESCRIPTOR	= 8
EXS_RETE_SIZE		= 16

EXS_RETE_EVENTUS_TAG	= 0
EXS_RETE_EVENTUS_PAY	= 1
EXS_RETE_PROSPERUM	= 0
EXS_RETE_ADVERSUM	= 1

EXS_AF_INET		= 2
EXS_SOCK_STREAM		= 1
EXS_SOCK_DGRAM		= 2
EXS_SOCK_CLOEXEC	= 0x80000
EXS_SOL_SOCKET		= 1
EXS_SO_REUSEADDR	= 2
EXS_MSG_NOSIGNAL	= 0x4000
EXS_POLLIN		= 1
EXS_POLLNVAL		= 0x20
EXS_EINTR		= 4
EXS_EBADF		= 9
EXS_LISTEN_BACKLOG	= 128

; bfausr_exsrt_christus_rete(m: rdi) -> rax
;   `m.rete()`. Total (spec §4.7). Returns the opaque `rete` carrier token.
bfausr_exsrt_christus_rete:
	mov	rax, rdi
	ret

; ---- internal eventus writers -----------------------------------------------

; __exsrt_rete_adversum(ret: rdi, errno_pos: eax)
__exsrt_rete_adversum:
	mov	byte [rdi + EXS_RETE_EVENTUS_TAG], EXS_RETE_ADVERSUM
	mov	word [rdi + EXS_RETE_EVENTUS_PAY], ax
	ret

; __exsrt_rete_manubrium(ret: rdi, r_tok: rsi, res: rax)
;   res >= 0 -> prosperum({ r_tok, fd, 0 }); res < 0 -> adversum(-res).
__exsrt_rete_manubrium:
	test	rax, rax
	js	.err
	mov	byte [rdi + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	[rdi + EXS_RETE_EVENTUS_PAY + EXS_RETE_R], rsi
	mov	dword [rdi + EXS_RETE_EVENTUS_PAY + EXS_RETE_DESCRIPTOR], eax
	mov	dword [rdi + EXS_RETE_EVENTUS_PAY + 12], 0
	ret
  .err:
	neg	rax
	jmp	__exsrt_rete_adversum

; __exsrt_rete_mensura(ret: rdi, res: rax)
;   res >= 0 -> prosperum(u64 res); res < 0 -> adversum(-res).
__exsrt_rete_mensura:
	test	rax, rax
	js	.err
	mov	byte [rdi + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	[rdi + EXS_RETE_EVENTUS_PAY], rax
	ret
  .err:
	neg	rax
	jmp	__exsrt_rete_adversum

; ---- Auscultator.ausculta(ret: rdi, r: rsi, ip: edx, portus: ecx) -----------
;   Creates IPv4 TCP socket, sets SO_REUSEADDR=1, binds, listens.
bfausr_exsrt_auscultator_ausculta:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp, 32				; [rsp+0..15] sockaddr_in, [rsp+16..19] one
	mov	r12, rdi			; ret
	mov	r13, rsi			; r token
	mov	r14d, edx			; ip (host order)
	mov	r15d, ecx			; portus (host order)

	; socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)
	mov	edi, EXS_AF_INET
	mov	esi, EXS_SOCK_STREAM or EXS_SOCK_CLOEXEC
	xor	edx, edx
	mov	eax, 41
	syscall
	test	rax, rax
	js	.fail_no_fd
	mov	rbx, rax			; fd

	; setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, 4)
	mov	dword [rsp + 16], 1
	mov	rdi, rbx
	mov	esi, EXS_SOL_SOCKET
	mov	edx, EXS_SO_REUSEADDR
	lea	r10, [rsp + 16]
	mov	r8d, 4
	mov	eax, 54
	syscall
	test	rax, rax
	js	.fail_close

	; build sockaddr_in at [rsp+0..15]
	mov	word [rsp + 0], EXS_AF_INET
	mov	eax, r15d
	xchg	al, ah
	mov	word [rsp + 2], ax
	mov	eax, r14d
	bswap	eax
	mov	dword [rsp + 4], eax
	mov	qword [rsp + 8], 0

	; bind(fd, &sa, 16)
	mov	rdi, rbx
	mov	rsi, rsp
	mov	edx, 16
	mov	eax, 49
	syscall
	test	rax, rax
	js	.fail_close

	; listen(fd, 128)
	mov	rdi, rbx
	mov	esi, EXS_LISTEN_BACKLOG
	mov	eax, 50
	syscall
	test	rax, rax
	js	.fail_close

	mov	rdi, r12
	mov	rsi, r13
	mov	rax, rbx
	call	__exsrt_rete_manubrium
	jmp	.done

  .fail_close:
	mov	r14, rax			; save -errno
	mov	rdi, rbx
	mov	eax, 3
	syscall
	mov	rax, r14
  .fail_no_fd:
	mov	rdi, r12
	neg	rax
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 32
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Auscultator.accipe(ret: rdi, l: rsi) -> eventus<Connexio, erratum> -----
bfausr_exsrt_auscultator_accipe:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	mov	r12, rdi			; ret
	mov	r13, [rsi + EXS_RETE_R]		; r token
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	test	rbx, rbx
	js	.ebadf
  .retry:
	mov	rdi, rbx
	xor	esi, esi
	xor	edx, edx
	mov	r10d, EXS_SOCK_CLOEXEC
	mov	eax, 288			; accept4
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	mov	rdi, r12
	mov	rsi, r13
	call	__exsrt_rete_manubrium
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Connexio.connecte(ret: rdi, r: rsi, ip: edx, portus: ecx) --------------
bfausr_exsrt_connexio_connecte:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp, 24				; [rsp+0..15] sockaddr_in
	mov	r12, rdi			; ret
	mov	r13, rsi			; r token
	mov	r14d, edx			; ip (host order)
	mov	r15d, ecx			; portus (host order)

	; socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0)
	mov	edi, EXS_AF_INET
	mov	esi, EXS_SOCK_STREAM or EXS_SOCK_CLOEXEC
	xor	edx, edx
	mov	eax, 41
	syscall
	test	rax, rax
	js	.fail_no_fd
	mov	rbx, rax

	; build sockaddr_in at [rsp+0..15]
	mov	word [rsp + 0], EXS_AF_INET
	mov	eax, r15d
	xchg	al, ah
	mov	word [rsp + 2], ax
	mov	eax, r14d
	bswap	eax
	mov	dword [rsp + 4], eax
	mov	qword [rsp + 8], 0

  .retry:
	mov	rdi, rbx
	mov	rsi, rsp
	mov	edx, 16
	mov	eax, 42				; connect
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	test	rax, rax
	js	.fail_close

	mov	rdi, r12
	mov	rsi, r13
	mov	rax, rbx
	call	__exsrt_rete_manubrium
	jmp	.done

  .fail_close:
	mov	r14, rax
	mov	rdi, rbx
	mov	eax, 3
	syscall
	mov	rax, r14
  .fail_no_fd:
	mov	rdi, r12
	neg	rax
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 24
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Connexio.mitte(ret: rdi, c: rsi, buf: rdx, len: rcx) -------------------
bfausr_exsrt_connexio_mitte:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	mov	r12, rdi			; ret
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	mov	r13, rdx			; buf
	mov	r14, rcx			; len
	test	rbx, rbx
	js	.ebadf
  .retry:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	mov	r10d, EXS_MSG_NOSIGNAL
	xor	r8d, r8d
	xor	r9d, r9d
	mov	eax, 44				; sendto
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	mov	rdi, r12
	call	__exsrt_rete_mensura
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Connexio.recipe / Datagramma.recipe_ex(ret: rdi, h: rsi, buf: rdx, len: rcx)
bfausr_exsrt_connexio_recipe:
bfausr_exsrt_datagramma_recipe_ex:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	mov	r12, rdi			; ret
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	mov	r13, rdx			; buf
	mov	r14, rcx			; len
	test	rbx, rbx
	js	.ebadf
  .retry:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	xor	r10d, r10d
	xor	r8d, r8d
	xor	r9d, r9d
	mov	eax, 45				; recvfrom
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	mov	rdi, r12
	call	__exsrt_rete_mensura
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Datagramma.liga(ret: rdi, r: rsi, ip: edx, portus: ecx) ----------------
bfausr_exsrt_datagramma_liga:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp, 24				; [rsp+0..15] sockaddr_in
	mov	r12, rdi			; ret
	mov	r13, rsi			; r token
	mov	r14d, edx			; ip (host order)
	mov	r15d, ecx			; portus (host order)

	; socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0)
	mov	edi, EXS_AF_INET
	mov	esi, EXS_SOCK_DGRAM or EXS_SOCK_CLOEXEC
	xor	edx, edx
	mov	eax, 41
	syscall
	test	rax, rax
	js	.fail_no_fd
	mov	rbx, rax

	; build sockaddr_in at [rsp+0..15]
	mov	word [rsp + 0], EXS_AF_INET
	mov	eax, r15d
	xchg	al, ah
	mov	word [rsp + 2], ax
	mov	eax, r14d
	bswap	eax
	mov	dword [rsp + 4], eax
	mov	qword [rsp + 8], 0

	; bind(fd, &sa, 16)
	mov	rdi, rbx
	mov	rsi, rsp
	mov	edx, 16
	mov	eax, 49
	syscall
	test	rax, rax
	js	.fail_close

	mov	rdi, r12
	mov	rsi, r13
	mov	rax, rbx
	call	__exsrt_rete_manubrium
	jmp	.done

  .fail_close:
	mov	r14, rax
	mov	rdi, rbx
	mov	eax, 3
	syscall
	mov	rax, r14
  .fail_no_fd:
	mov	rdi, r12
	neg	rax
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 24
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- Datagramma.mitte_ad(ret: rdi, u: rsi, buf: rdx, len: rcx, ip: r8d, portus: r9d)
bfausr_exsrt_datagramma_mitte_ad:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	sub	rsp, 32				; [rsp+0..15] sockaddr_in
	mov	r12, rdi			; ret
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	mov	r13, rdx			; buf
	mov	r14, rcx			; len
	test	rbx, rbx
	js	.ebadf

	; build sockaddr_in at [rsp+0..15]
	mov	word [rsp + 0], EXS_AF_INET
	mov	eax, r9d
	xchg	al, ah
	mov	word [rsp + 2], ax
	mov	eax, r8d
	bswap	eax
	mov	dword [rsp + 4], eax
	mov	qword [rsp + 8], 0

  .retry:
	mov	rdi, rbx
	mov	rsi, r13
	mov	rdx, r14
	xor	r10d, r10d
	mov	r8, rsp
	mov	r9d, 16
	mov	eax, 44				; sendto
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	mov	rdi, r12
	call	__exsrt_rete_mensura
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 32
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; ---- shared handle ops: portus, paratus, claude -----------------------------

; bfausr_exsrt_rete_portus(ret: rdi, h: rsi) -> eventus<u16, erratum>
bfausr_exsrt_rete_portus:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	sub	rsp, 32				; [rsp+0..15] sockaddr_in, [rsp+16..19] len
	mov	r12, rdi			; ret
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	test	rbx, rbx
	js	.ebadf
	mov	dword [rsp + 16], 16
	mov	rdi, rbx
	mov	rsi, rsp
	lea	rdx, [rsp + 16]
	mov	eax, 51				; getsockname
	syscall
	test	rax, rax
	js	.err
	movzx	eax, word [rsp + 2]
	xchg	al, ah				; ntohs
	mov	byte [r12 + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	word [r12 + EXS_RETE_EVENTUS_PAY], ax
	jmp	.done
  .err:
	neg	rax
	mov	rdi, r12
	call	__exsrt_rete_adversum
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 32
	pop	r12
	pop	rbx
	pop	rbp
	ret

; bfausr_exsrt_rete_paratus(ret: rdi, h: rsi, ms: edx) -> eventus<u8, erratum>
;   Polls for POLLIN up to ms milliseconds (clamped to 0x7FFFFFFF so a large
;   u32 never turns into poll's negative infinite wait). POLLNVAL -> EBADF.
bfausr_exsrt_rete_paratus:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	sub	rsp, 24				; [rsp+0..7] struct pollfd
	mov	r12, rdi			; ret
	movsxd	rbx, dword [rsi + EXS_RETE_DESCRIPTOR]
	mov	r13d, edx			; ms
	test	rbx, rbx
	js	.ebadf
	cmp	r13d, 0x7FFFFFFF
	jbe	.ms_ok
	mov	r13d, 0x7FFFFFFF
  .ms_ok:
	mov	dword [rsp + 0], ebx		; pfd.fd
	mov	word [rsp + 4], EXS_POLLIN	; pfd.events
	mov	word [rsp + 6], 0		; pfd.revents
  .retry:
	mov	rdi, rsp
	mov	esi, 1
	mov	edx, r13d
	mov	eax, 7				; poll
	syscall
	cmp	rax, -EXS_EINTR
	je	.retry
	test	rax, rax
	js	.err
	jz	.timeout
	movzx	ecx, word [rsp + 6]		; pfd.revents
	test	ecx, EXS_POLLNVAL
	jnz	.ebadf
	mov	byte [r12 + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	byte [r12 + EXS_RETE_EVENTUS_PAY], 1
	jmp	.done
  .timeout:
	mov	byte [r12 + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	byte [r12 + EXS_RETE_EVENTUS_PAY], 0
	jmp	.done
  .err:
	neg	rax
	mov	rdi, r12
	call	__exsrt_rete_adversum
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	add	rsp, 24
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; bfausr_exsrt_rete_claude(ret: rdi, h: rsi) -> eventus<u8, erratum>
bfausr_exsrt_rete_claude:
	push	rbp
	mov	rbp, rsp
	push	r12
	mov	r12, rdi			; ret
	movsxd	rdi, dword [rsi + EXS_RETE_DESCRIPTOR]
	test	rdi, rdi
	js	.ebadf
	mov	eax, 3				; close
	syscall
	test	rax, rax
	js	.err
	mov	byte [r12 + EXS_RETE_EVENTUS_TAG], EXS_RETE_PROSPERUM
	mov	byte [r12 + EXS_RETE_EVENTUS_PAY], 0
	jmp	.done
  .err:
	neg	rax
	mov	rdi, r12
	call	__exsrt_rete_adversum
	jmp	.done
  .ebadf:
	mov	rdi, r12
	mov	eax, EXS_EBADF
	call	__exsrt_rete_adversum
  .done:
	pop	r12
	pop	rbp
	ret

end if	; EXS_POTESTAS_RETE
