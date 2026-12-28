; compiler/x86_64/prelude/filum.asm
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
; `Filum` runtime prelude (ADR 0023): OS threads (clone + mmap/munmap +
; CLONE_CHILD_CLEARTID + futex), cache-line-aligned 64-bit atomics, 3-state
; futex mutexes, and non-blocking epoll/eventfd2 async reactor.
;
; Executable text only -- NO data bytes in this file (syscall-audit.sh linear
; sweep). Copied into OUT only when BFA_POTESTAS_FILUM is set.
; -----------------------------------------------------------------------------

if ~ defined EXS_POTESTAS_FILUM
	err 'filum.asm: EXS_POTESTAS_FILUM is undefined'
end if

if EXS_POTESTAS_FILUM

; ---- handle record layout (16 bytes, align 8, shared by all 5 types) --------
EXS_FILUM_HANDLE_F		= 0
EXS_FILUM_HANDLE_ID		= 8
EXS_FILUM_HANDLE_SIZE		= 16

; ---- eventus<T, erratum> offsets (mirrors prelude/interface.inc) ------------
EXS_FILUM_EV_TAG		= 0
EXS_FILUM_EV_PAYLOAD		= 1
EXS_FILUM_EV_PROSPERUM		= 0
EXS_FILUM_EV_ADVERSUM		= 1

; ---- errno constants --------------------------------------------------------
EXS_FILUM_EINTR			= 4
EXS_FILUM_EBADF			= 9
EXS_FILUM_EAGAIN		= 11
EXS_FILUM_ENOMEM		= 12
EXS_FILUM_EINVAL		= 22

; ---- Linux syscall constants ------------------------------------------------
EXS_FILUM_STACK_SIZE		= 65536
EXS_FILUM_CLONE_FLAGS		= 0x00250F00	; VM|FS|FILES|SIGHAND|THREAD|SYSVSEM|CHILD_CLEARTID
EXS_FILUM_FUTEX_WAIT		= 0		; kernel CLONE_CHILD_CLEARTID wakes shared futex
EXS_FILUM_FUTEX_WAIT_PRIV	= 128
EXS_FILUM_FUTEX_WAKE_PRIV	= 129
EXS_FILUM_EFD_FLAGS		= 0x80800	; EFD_NONBLOCK | EFD_CLOEXEC
EXS_FILUM_EPOLL_CLOEXEC		= 0x80000
EXS_FILUM_EPOLL_CTL_ADD		= 1
EXS_FILUM_EPOLL_CTL_DEL		= 2
EXS_FILUM_EPOLLIN		= 1

; ---- pool dimensions and slot layouts ---------------------------------------
EXS_FILUM_MAX_THREADS		= 64
EXS_FILUM_THREAD_SIZE		= 64
EXS_FILUM_THR_STATE		= 0	; dd: 0=FREE, 1=RUNNING, 2=JOINING
EXS_FILUM_THR_GEN		= 4	; dd: monotonic generation (never 0 when live)
EXS_FILUM_THR_CTID		= 8	; dd: kernel CLONE_CHILD_CLEARTID word
EXS_FILUM_THR_STACK		= 16	; dq: mmap base
EXS_FILUM_THR_FN		= 24	; dq: worker fn ptr
EXS_FILUM_THR_ARG		= 32	; dq: u64 arg
EXS_FILUM_THR_CAP		= 40	; dq: Filum cap ptr
EXS_FILUM_THR_RES		= 48	; dq: u64 return value

EXS_FILUM_MAX_ATOMICS		= 64
EXS_FILUM_ATOMIC_SIZE		= 64
EXS_FILUM_ATM_STATE		= 0	; dd: 0=FREE, 1=LIVE
EXS_FILUM_ATM_GEN		= 4	; dd
EXS_FILUM_ATM_VAL		= 8	; dq

EXS_FILUM_MAX_CLAUSTRA		= 64
EXS_FILUM_CLAUSTRUM_SIZE	= 64
EXS_FILUM_CLS_STATE		= 0	; dd: 0=FREE, 1=LIVE
EXS_FILUM_CLS_GEN		= 4	; dd
EXS_FILUM_CLS_WORD		= 8	; dd: 0=unlocked, 1=locked, 2=contended

EXS_FILUM_MAX_SIGNA		= 64
EXS_FILUM_SIGNUM_SIZE		= 16
EXS_FILUM_SIG_STATE		= 0	; dd: 0=FREE, 1=LIVE
EXS_FILUM_SIG_GEN		= 4	; dd
EXS_FILUM_SIG_FD		= 8	; dd

EXS_FILUM_MAX_REACTORES		= 32
EXS_FILUM_REACTOR_SIZE		= 16
EXS_FILUM_RCT_STATE		= 0	; dd: 0=FREE, 1=LIVE
EXS_FILUM_RCT_GEN		= 4	; dd
EXS_FILUM_RCT_FD		= 8	; dd

; =============================================================================
; Helpers: eventus writers
; =============================================================================

; exsrt_filum_ev_adversum(rdi=ret, edx=errno_u16)
exsrt_filum_ev_adversum:
	mov	byte [rdi + EXS_FILUM_EV_TAG], EXS_FILUM_EV_ADVERSUM
	mov	[rdi + EXS_FILUM_EV_PAYLOAD], dx
	ret

; exsrt_filum_ev_handle(rdi=ret, rsi=f_cap, rdx=handle_id)
exsrt_filum_ev_handle:
	mov	byte [rdi + EXS_FILUM_EV_TAG], EXS_FILUM_EV_PROSPERUM
	mov	[rdi + EXS_FILUM_EV_PAYLOAD + EXS_FILUM_HANDLE_F], rsi
	mov	[rdi + EXS_FILUM_EV_PAYLOAD + EXS_FILUM_HANDLE_ID], rdx
	ret

; exsrt_filum_ev_u64(rdi=ret, rsi=val)
exsrt_filum_ev_u64:
	mov	byte [rdi + EXS_FILUM_EV_TAG], EXS_FILUM_EV_PROSPERUM
	mov	[rdi + EXS_FILUM_EV_PAYLOAD], rsi
	ret

; =============================================================================
; 1. Christus.filum(m: Christus) -> Filum
; =============================================================================
bfausr_exsrt_christus_filum:
	lea	rax, [exsrt_filum]
	ret

; =============================================================================
; 2. Operarius (OS threads: clone + mmap/munmap + CLONE_CHILD_CLEARTID + futex)
; =============================================================================

; bfausr_exsrt_operarius_parere(rdi=ret, rsi=f, rdx=fn, rcx=arg) -> void
bfausr_exsrt_operarius_parere:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp, 8			; 5 pushes + rbp = 6 pushes -> +8 aligns to 16

	mov	r12, rdi		; ret
	mov	r13, rsi		; f (Filum)
	mov	r14, rdx		; fn
	mov	r15, rcx		; arg

	test	r14, r14
	jz	.einval

	; Claim a FREE thread slot (CAS state 0 -> 1)
	xor	ebx, ebx
	lea	r9, [exsrt_filum_threads]
  .scan:
	cmp	ebx, EXS_FILUM_MAX_THREADS
	jae	.enomem
	mov	rdi, rbx
	shl	rdi, 6
	add	rdi, r9
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [rdi + EXS_FILUM_THR_STATE], ecx
	jz	.claimed
	inc	ebx
	jmp	.scan

  .claimed:
	; rdi = slot ptr, ebx = slot idx
	mov	[rbp - 48], rdi		; save slot ptr in our 8-byte scratch

	; Allocate 64 KiB thread stack via mmap(0, 65536, PROT_RW, MAP_PRIV|ANON, -1, 0)
	xor	edi, edi
	mov	esi, EXS_FILUM_STACK_SIZE
	mov	edx, 3			; PROT_READ | PROT_WRITE
	mov	r10d, 0x22		; MAP_PRIVATE | MAP_ANONYMOUS
	mov	r8, -1
	xor	r9d, r9d
	mov	eax, 9			; SYS_mmap
	syscall
	cmp	rax, -4095
	jae	.mmap_fail

	mov	rdi, [rbp - 48]		; slot ptr
	mov	[rdi + EXS_FILUM_THR_STACK], rax
	mov	[rdi + EXS_FILUM_THR_FN], r14
	mov	[rdi + EXS_FILUM_THR_ARG], r15
	mov	[rdi + EXS_FILUM_THR_CAP], r13
	mov	qword [rdi + EXS_FILUM_THR_RES], 0
	mov	dword [rdi + EXS_FILUM_THR_CTID], 1

	; Bump generation (never 0)
	mov	ecx, [rdi + EXS_FILUM_THR_GEN]
	inc	ecx
	test	ecx, ecx
	jnz	.gen_ok
	inc	ecx
  .gen_ok:
	mov	[rdi + EXS_FILUM_THR_GEN], ecx

	; Prepare child stack: top - 16, store slot ptr at [child_rsp]
	lea	rsi, [rax + EXS_FILUM_STACK_SIZE - 16]
	mov	[rsi], rdi

	; clone(CLONE_FLAGS, child_rsp, ptid=0, ctid=&slot.ctid, tls=0)
	lea	r10, [rdi + EXS_FILUM_THR_CTID]
	mov	edi, EXS_FILUM_CLONE_FLAGS
	xor	edx, edx
	xor	r8d, r8d
	mov	eax, 56			; SYS_clone
	syscall

	test	rax, rax
	jz	.child
	cmp	rax, -4095
	jae	.clone_fail

	; Parent: build handle = (gen << 32) | (slot_idx + 1)
	mov	rdi, [rbp - 48]
	mov	edx, [rdi + EXS_FILUM_THR_GEN]
	shl	rdx, 32
	lea	eax, [ebx + 1]
	or	rdx, rax
	mov	rdi, r12
	mov	rsi, r13
	call	exsrt_filum_ev_handle
	jmp	.out

  .child:
	; Child thread: slot ptr is at [rsp]; align stack 16-byte before call
	pop	r12
	and	rsp, -16
	mov	rdi, [r12 + EXS_FILUM_THR_CAP]
	mov	rsi, [r12 + EXS_FILUM_THR_ARG]
	mov	rax, [r12 + EXS_FILUM_THR_FN]
	call	rax
	mov	[r12 + EXS_FILUM_THR_RES], rax
	xor	edi, edi
	mov	eax, 60			; SYS_exit (thread-only; kernel clears ctid & wakes futex)
	syscall

  .clone_fail:
	neg	rax
	mov	r14d, eax		; save errno
	mov	rdi, [rbp - 48]
	mov	rdi, [rdi + EXS_FILUM_THR_STACK]
	mov	esi, EXS_FILUM_STACK_SIZE
	mov	eax, 11			; SYS_munmap
	syscall
	mov	rdi, [rbp - 48]
	mov	dword [rdi + EXS_FILUM_THR_STATE], 0
	mov	rdi, r12
	mov	edx, r14d
	call	exsrt_filum_ev_adversum
	jmp	.out

  .mmap_fail:
	neg	rax
	mov	r14d, eax
	mov	rdi, [rbp - 48]
	mov	dword [rdi + EXS_FILUM_THR_STATE], 0
	mov	rdi, r12
	mov	edx, r14d
	call	exsrt_filum_ev_adversum
	jmp	.out

  .enomem:
	mov	rdi, r12
	mov	edx, EXS_FILUM_ENOMEM
	call	exsrt_filum_ev_adversum
	jmp	.out

  .einval:
	mov	rdi, r12
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
  .out:
	add	rsp, 8
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; bfausr_exsrt_operarius_iunge(rdi=ret, rsi=o_ptr) -> void
bfausr_exsrt_operarius_iunge:
	push	rbp
	mov	rbp, rsp
	push	rbx
	push	r12
	push	r13
	push	r14

	mov	r12, rdi		; ret
	mov	rax, [rsi + EXS_FILUM_HANDLE_ID]
	mov	ecx, eax		; low 32 = idx + 1
	shr	rax, 32			; eax = expected gen
	test	eax, eax
	jz	.einval
	test	ecx, ecx
	jz	.einval
	dec	ecx
	cmp	ecx, EXS_FILUM_MAX_THREADS
	jae	.einval

	mov	r13d, eax		; expected gen
	mov	rbx, rcx
	shl	rbx, 6
	lea	rax, [exsrt_filum_threads]
	add	rbx, rax		; rbx = slot ptr

	; Single 64-bit atomic CAS on (gen@+4, state@+0): (gen, 1) -> (gen, 2).
	; Eliminates any ABA window between checking gen and claiming JOINING.
	mov	rax, r13
	shl	rax, 32
	or	rax, 1
	mov	rcx, r13
	shl	rcx, 32
	or	rcx, 2
	lock cmpxchg [rbx + EXS_FILUM_THR_STATE], rcx
	jnz	.einval

	; Wait until kernel clears ctid to 0 on thread exit (shared FUTEX_WAIT=0
	; matches kernel's mm_release() CLONE_CHILD_CLEARTID wake key).
  .wait_ctid:
	mov	edx, [rbx + EXS_FILUM_THR_CTID]
	test	edx, edx
	jz	.ctid_zero
	lea	rdi, [rbx + EXS_FILUM_THR_CTID]
	mov	esi, EXS_FILUM_FUTEX_WAIT
	xor	r10d, r10d
	xor	r8d, r8d
	xor	r9d, r9d
	mov	eax, 202		; SYS_futex
	syscall
	jmp	.wait_ctid

  .ctid_zero:
	; Child has completely exited; read result and unmap its stack
	mov	r14, [rbx + EXS_FILUM_THR_RES]
	mov	rdi, [rbx + EXS_FILUM_THR_STACK]
	mov	esi, EXS_FILUM_STACK_SIZE
	mov	eax, 11			; SYS_munmap
	syscall

	; Invalidate stale handles by bumping gen, then release slot
	mov	eax, [rbx + EXS_FILUM_THR_GEN]
	inc	eax
	test	eax, eax
	jnz	.gok
	inc	eax
  .gok:
	mov	[rbx + EXS_FILUM_THR_GEN], eax
	xor	eax, eax
	xchg	[rbx + EXS_FILUM_THR_STATE], eax

	mov	rdi, r12
	mov	rsi, r14
	call	exsrt_filum_ev_u64
	jmp	.out

  .einval:
	mov	rdi, r12
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
  .out:
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret

; =============================================================================
; 3. Atomicus (64-bit cache-line-aligned atomic cell)
; =============================================================================

; Internal helper: resolve Atomicus handle id in rdi -> rax = slot ptr or 0
exsrt_atomicus_slot:
	mov	ecx, edi
	shr	rdi, 32			; edi = gen
	test	edi, edi
	jz	.bad
	test	ecx, ecx
	jz	.bad
	dec	ecx
	cmp	ecx, EXS_FILUM_MAX_ATOMICS
	jae	.bad
	shl	rcx, 6
	lea	rax, [exsrt_filum_atomics]
	add	rax, rcx
	cmp	dword [rax + EXS_FILUM_ATM_STATE], 1
	jne	.bad
	cmp	dword [rax + EXS_FILUM_ATM_GEN], edi
	jne	.bad
	ret
  .bad:
	xor	eax, eax
	ret

; bfausr_exsrt_atomicus_crea(rdi=ret, rsi=f, rdx=init)
bfausr_exsrt_atomicus_crea:
	push	rbx
	xor	ebx, ebx
	lea	r9, [exsrt_filum_atomics]
  .scan:
	cmp	ebx, EXS_FILUM_MAX_ATOMICS
	jae	.enomem
	mov	r8, rbx
	shl	r8, 6
	add	r8, r9
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [r8 + EXS_FILUM_ATM_STATE], ecx
	jz	.claimed
	inc	ebx
	jmp	.scan
  .claimed:
	mov	eax, [r8 + EXS_FILUM_ATM_GEN]
	inc	eax
	test	eax, eax
	jnz	.gok
	inc	eax
  .gok:
	mov	[r8 + EXS_FILUM_ATM_GEN], eax
	xchg	[r8 + EXS_FILUM_ATM_VAL], rdx
	mov	edx, eax
	shl	rdx, 32
	lea	eax, [ebx + 1]
	or	rdx, rax
	call	exsrt_filum_ev_handle
	pop	rbx
	ret
  .enomem:
	mov	edx, EXS_FILUM_ENOMEM
	call	exsrt_filum_ev_adversum
	pop	rbx
	ret

; bfausr_exsrt_atomicus_clavis(rdi=a_ptr) -> rax = u64
bfausr_exsrt_atomicus_clavis:
	mov	rax, [rdi + EXS_FILUM_HANDLE_ID]
	ret

; bfausr_exsrt_atomicus_aperi(rdi=ret, rsi=f, rdx=k)
bfausr_exsrt_atomicus_aperi:
	push	rdi
	push	rsi
	push	rdx
	mov	rdi, rdx
	call	exsrt_atomicus_slot
	pop	rdx
	pop	rsi
	pop	rdi
	test	rax, rax
	jz	.einval
	call	exsrt_filum_ev_handle
	ret
  .einval:
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
	ret

; bfausr_exsrt_atomicus_lege(rdi=a_ptr) -> rax = u64
bfausr_exsrt_atomicus_lege:
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_atomicus_slot
	test	rax, rax
	jz	.zero
	mov	rax, [rax + EXS_FILUM_ATM_VAL]
	ret
  .zero:
	xor	eax, eax
	ret

; bfausr_exsrt_atomicus_pone(rdi=a_ptr, rsi=v) -> void
bfausr_exsrt_atomicus_pone:
	push	rsi
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_atomicus_slot
	pop	rsi
	test	rax, rax
	jz	.done
	xchg	[rax + EXS_FILUM_ATM_VAL], rsi
  .done:
	ret

; bfausr_exsrt_atomicus_adde(rdi=a_ptr, rsi=delta) -> rax = old u64
bfausr_exsrt_atomicus_adde:
	push	rsi
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_atomicus_slot
	pop	rsi
	test	rax, rax
	jz	.zero
	mov	rcx, rax
	mov	rax, rsi
	lock xadd [rcx + EXS_FILUM_ATM_VAL], rax
	ret
  .zero:
	xor	eax, eax
	ret

; bfausr_exsrt_atomicus_commuta(rdi=a_ptr, rsi=expected, rdx=desired) -> rax = 0 or 1
bfausr_exsrt_atomicus_commuta:
	push	rsi
	push	rdx
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_atomicus_slot
	pop	rdx
	pop	rsi
	test	rax, rax
	jz	.zero
	mov	rcx, rax
	mov	rax, rsi
	lock cmpxchg [rcx + EXS_FILUM_ATM_VAL], rdx
	sete	al
	movzx	eax, al
	ret
  .zero:
	xor	eax, eax
	ret

; bfausr_exsrt_atomicus_libera(rdi=a_ptr) -> void
bfausr_exsrt_atomicus_libera:
	mov	rdx, [rdi + EXS_FILUM_HANDLE_ID]
	mov	rdi, rdx
	call	exsrt_atomicus_slot
	test	rax, rax
	jz	.done
	mov	r8, rax
	shr	rdx, 32			; edx = expected gen
	mov	rax, rdx
	shl	rax, 32
	or	rax, 1
	mov	rcx, rdx
	shl	rcx, 32
	or	rcx, 2			; CLOSING
	lock cmpxchg [r8 + EXS_FILUM_ATM_STATE], rcx
	jnz	.done
	inc	edx
	test	edx, edx
	jnz	.gok
	inc	edx
  .gok:
	mov	[r8 + EXS_FILUM_ATM_GEN], edx
	xor	ecx, ecx
	xchg	[r8 + EXS_FILUM_ATM_STATE], ecx
  .done:
	ret

; =============================================================================
; 4. Claustrum (3-state futex mutex)
; =============================================================================

exsrt_claustrum_slot:
	mov	ecx, edi
	shr	rdi, 32
	test	edi, edi
	jz	.bad
	test	ecx, ecx
	jz	.bad
	dec	ecx
	cmp	ecx, EXS_FILUM_MAX_CLAUSTRA
	jae	.bad
	shl	rcx, 6
	lea	rax, [exsrt_filum_claustra]
	add	rax, rcx
	cmp	dword [rax + EXS_FILUM_CLS_STATE], 1
	jne	.bad
	cmp	dword [rax + EXS_FILUM_CLS_GEN], edi
	jne	.bad
	ret
  .bad:
	xor	eax, eax
	ret

; bfausr_exsrt_claustrum_crea(rdi=ret, rsi=f)
bfausr_exsrt_claustrum_crea:
	push	rbx
	xor	ebx, ebx
	lea	r9, [exsrt_filum_claustra]
  .scan:
	cmp	ebx, EXS_FILUM_MAX_CLAUSTRA
	jae	.enomem
	mov	r8, rbx
	shl	r8, 6
	add	r8, r9
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [r8 + EXS_FILUM_CLS_STATE], ecx
	jz	.claimed
	inc	ebx
	jmp	.scan
  .claimed:
	mov	dword [r8 + EXS_FILUM_CLS_WORD], 0
	mov	eax, [r8 + EXS_FILUM_CLS_GEN]
	inc	eax
	test	eax, eax
	jnz	.gok
	inc	eax
  .gok:
	mov	[r8 + EXS_FILUM_CLS_GEN], eax
	mov	edx, eax
	shl	rdx, 32
	lea	eax, [ebx + 1]
	or	rdx, rax
	call	exsrt_filum_ev_handle
	pop	rbx
	ret
  .enomem:
	mov	edx, EXS_FILUM_ENOMEM
	call	exsrt_filum_ev_adversum
	pop	rbx
	ret

; bfausr_exsrt_claustrum_clavis(rdi=c_ptr) -> rax = u64
bfausr_exsrt_claustrum_clavis:
	mov	rax, [rdi + EXS_FILUM_HANDLE_ID]
	ret

; bfausr_exsrt_claustrum_aperi(rdi=ret, rsi=f, rdx=k)
bfausr_exsrt_claustrum_aperi:
	push	rdi
	push	rsi
	push	rdx
	mov	rdi, rdx
	call	exsrt_claustrum_slot
	pop	rdx
	pop	rsi
	pop	rdi
	test	rax, rax
	jz	.einval
	call	exsrt_filum_ev_handle
	ret
  .einval:
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
	ret

; bfausr_exsrt_claustrum_obsera(rdi=c_ptr) -> void (lock)
bfausr_exsrt_claustrum_obsera:
	push	rbx
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_claustrum_slot
	test	rax, rax
	jz	.done
	mov	rbx, rax
	; Fast path: CAS 0 -> 1
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [rbx + EXS_FILUM_CLS_WORD], ecx
	jz	.done
	; Contended slow path (Drepper 3-state futex mutex)
	cmp	eax, 2
	je	.wait
  .mark_contended:
	mov	eax, 1
	mov	ecx, 2
	lock cmpxchg [rbx + EXS_FILUM_CLS_WORD], ecx
	test	eax, eax
	jz	.try_xchg
  .wait:
	lea	rdi, [rbx + EXS_FILUM_CLS_WORD]
	mov	esi, EXS_FILUM_FUTEX_WAIT_PRIV
	mov	edx, 2
	xor	r10d, r10d
	xor	r8d, r8d
	xor	r9d, r9d
	mov	eax, 202		; SYS_futex
	syscall
  .try_xchg:
	mov	eax, 2
	xchg	[rbx + EXS_FILUM_CLS_WORD], eax
	test	eax, eax
	jnz	.wait
  .done:
	pop	rbx
	ret

; bfausr_exsrt_claustrum_resera(rdi=c_ptr) -> void (unlock)
bfausr_exsrt_claustrum_resera:
	mov	rdi, [rdi + EXS_FILUM_HANDLE_ID]
	call	exsrt_claustrum_slot
	test	rax, rax
	jz	.done
	mov	rcx, rax
	mov	eax, -1
	lock xadd [rcx + EXS_FILUM_CLS_WORD], eax
	cmp	eax, 1
	je	.done			; was 1 -> now 0, uncontended
	xor	eax, eax
	xchg	[rcx + EXS_FILUM_CLS_WORD], eax
	lea	rdi, [rcx + EXS_FILUM_CLS_WORD]
	mov	esi, EXS_FILUM_FUTEX_WAKE_PRIV
	mov	edx, 1
	xor	r10d, r10d
	xor	r8d, r8d
	xor	r9d, r9d
	mov	eax, 202		; SYS_futex
	syscall
  .done:
	ret

; bfausr_exsrt_claustrum_libera(rdi=c_ptr) -> void
bfausr_exsrt_claustrum_libera:
	mov	rdx, [rdi + EXS_FILUM_HANDLE_ID]
	mov	rdi, rdx
	call	exsrt_claustrum_slot
	test	rax, rax
	jz	.done
	mov	r8, rax
	shr	rdx, 32
	mov	rax, rdx
	shl	rax, 32
	or	rax, 1
	mov	rcx, rdx
	shl	rcx, 32
	or	rcx, 2
	lock cmpxchg [r8 + EXS_FILUM_CLS_STATE], rcx
	jnz	.done
	inc	edx
	test	edx, edx
	jnz	.gok
	inc	edx
  .gok:
	mov	[r8 + EXS_FILUM_CLS_GEN], edx
	xor	ecx, ecx
	xchg	[r8 + EXS_FILUM_CLS_STATE], ecx
  .done:
	ret

; =============================================================================
; 5. Signum (non-blocking eventfd2 wakeup source)
; =============================================================================

exsrt_signum_slot:
	mov	ecx, edi
	shr	rdi, 32
	test	edi, edi
	jz	.bad
	test	ecx, ecx
	jz	.bad
	dec	ecx
	cmp	ecx, EXS_FILUM_MAX_SIGNA
	jae	.bad
	shl	rcx, 4
	lea	rax, [exsrt_filum_signa]
	add	rax, rcx
	cmp	dword [rax + EXS_FILUM_SIG_STATE], 1
	jne	.bad
	cmp	dword [rax + EXS_FILUM_SIG_GEN], edi
	jne	.bad
	ret
  .bad:
	xor	eax, eax
	ret

; bfausr_exsrt_signum_crea(rdi=ret, rsi=f)
bfausr_exsrt_signum_crea:
	push	rbx
	push	r12
	push	r13
	mov	r12, rdi
	mov	r13, rsi
	xor	ebx, ebx
	lea	r9, [exsrt_filum_signa]
  .scan:
	cmp	ebx, EXS_FILUM_MAX_SIGNA
	jae	.enomem
	mov	r8, rbx
	shl	r8, 4
	add	r8, r9
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [r8 + EXS_FILUM_SIG_STATE], ecx
	jz	.claimed
	inc	ebx
	jmp	.scan
  .claimed:
	push	r8
	xor	edi, edi		; initval = 0
	mov	esi, EXS_FILUM_EFD_FLAGS
	mov	eax, 290		; SYS_eventfd2
	syscall
	pop	r8
	test	rax, rax
	js	.efd_fail
	mov	[r8 + EXS_FILUM_SIG_FD], eax
	mov	eax, [r8 + EXS_FILUM_SIG_GEN]
	inc	eax
	test	eax, eax
	jnz	.gok
	inc	eax
  .gok:
	mov	[r8 + EXS_FILUM_SIG_GEN], eax
	mov	edx, eax
	shl	rdx, 32
	lea	eax, [ebx + 1]
	or	rdx, rax
	mov	rdi, r12
	mov	rsi, r13
	call	exsrt_filum_ev_handle
	pop	r13
	pop	r12
	pop	rbx
	ret
  .efd_fail:
	neg	rax
	mov	dword [r8 + EXS_FILUM_SIG_STATE], 0
	mov	rdi, r12
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	pop	r13
	pop	r12
	pop	rbx
	ret
  .enomem:
	mov	rdi, r12
	mov	edx, EXS_FILUM_ENOMEM
	call	exsrt_filum_ev_adversum
	pop	r13
	pop	r12
	pop	rbx
	ret

; bfausr_exsrt_signum_clavis(rdi=s_ptr) -> rax = u64
bfausr_exsrt_signum_clavis:
	mov	rax, [rdi + EXS_FILUM_HANDLE_ID]
	ret

; bfausr_exsrt_signum_aperi(rdi=ret, rsi=f, rdx=k)
bfausr_exsrt_signum_aperi:
	push	rdi
	push	rsi
	push	rdx
	mov	rdi, rdx
	call	exsrt_signum_slot
	pop	rdx
	pop	rsi
	pop	rdi
	test	rax, rax
	jz	.einval
	call	exsrt_filum_ev_handle
	ret
  .einval:
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
	ret

; bfausr_exsrt_signum_signa(rdi=ret, rsi=s_ptr, rdx=val)
bfausr_exsrt_signum_signa:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	mov	[rbp - 8], rdi		; ret
	mov	[rbp - 16], rdx		; val buffer
	mov	rdi, [rsi + EXS_FILUM_HANDLE_ID]
	call	exsrt_signum_slot
	test	rax, rax
	jz	.ebadf
	mov	ecx, [rax + EXS_FILUM_SIG_FD]
  .retry:
	mov	edi, ecx
	lea	rsi, [rbp - 16]
	mov	edx, 8
	mov	eax, 1			; SYS_write
	syscall
	cmp	rax, -EXS_FILUM_EINTR
	je	.retry
	test	rax, rax
	js	.err
	mov	rdi, [rbp - 8]
	mov	rsi, rax
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .err:
	neg	rax
	mov	rdi, [rbp - 8]
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .ebadf:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EBADF
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_signum_hauri(rdi=ret, rsi=s_ptr)
bfausr_exsrt_signum_hauri:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	mov	[rbp - 8], rdi
	mov	qword [rbp - 16], 0
	mov	rdi, [rsi + EXS_FILUM_HANDLE_ID]
	call	exsrt_signum_slot
	test	rax, rax
	jz	.ebadf
	mov	ecx, [rax + EXS_FILUM_SIG_FD]
  .retry:
	mov	edi, ecx
	lea	rsi, [rbp - 16]
	mov	edx, 8
	mov	eax, 0			; SYS_read
	syscall
	cmp	rax, -EXS_FILUM_EINTR
	je	.retry
	cmp	rax, -EXS_FILUM_EAGAIN
	je	.empty
	test	rax, rax
	js	.err
	mov	rdi, [rbp - 8]
	mov	rsi, [rbp - 16]
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .empty:
	mov	rdi, [rbp - 8]
	xor	esi, esi
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .err:
	neg	rax
	mov	rdi, [rbp - 8]
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .ebadf:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EBADF
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_signum_claude(rdi=s_ptr) -> void
bfausr_exsrt_signum_claude:
	mov	rdx, [rdi + EXS_FILUM_HANDLE_ID]
	mov	rdi, rdx
	call	exsrt_signum_slot
	test	rax, rax
	jz	.done
	mov	r8, rax
	shr	rdx, 32
	mov	rax, rdx
	shl	rax, 32
	or	rax, 1
	mov	rcx, rdx
	shl	rcx, 32
	or	rcx, 2			; CLOSING: prevents reuse until close(fd) finishes
	lock cmpxchg [r8 + EXS_FILUM_SIG_STATE], rcx
	jnz	.done
	mov	edi, [r8 + EXS_FILUM_SIG_FD]
	mov	dword [r8 + EXS_FILUM_SIG_FD], -1
	push	r8
	push	rdx
	mov	eax, 3			; SYS_close
	syscall
	pop	rdx
	pop	r8
	inc	edx
	test	edx, edx
	jnz	.gok
	inc	edx
  .gok:
	mov	[r8 + EXS_FILUM_SIG_GEN], edx
	xor	ecx, ecx
	xchg	[r8 + EXS_FILUM_SIG_STATE], ecx
  .done:
	ret

; =============================================================================
; 6. Reactor (explicit non-blocking epoll event loop)
; =============================================================================

exsrt_reactor_slot:
	mov	ecx, edi
	shr	rdi, 32
	test	edi, edi
	jz	.bad
	test	ecx, ecx
	jz	.bad
	dec	ecx
	cmp	ecx, EXS_FILUM_MAX_REACTORES
	jae	.bad
	shl	rcx, 4
	lea	rax, [exsrt_filum_reactores]
	add	rax, rcx
	cmp	dword [rax + EXS_FILUM_RCT_STATE], 1
	jne	.bad
	cmp	dword [rax + EXS_FILUM_RCT_GEN], edi
	jne	.bad
	ret
  .bad:
	xor	eax, eax
	ret

; bfausr_exsrt_reactor_crea(rdi=ret, rsi=f)
bfausr_exsrt_reactor_crea:
	push	rbx
	push	r12
	push	r13
	mov	r12, rdi
	mov	r13, rsi
	xor	ebx, ebx
	lea	r9, [exsrt_filum_reactores]
  .scan:
	cmp	ebx, EXS_FILUM_MAX_REACTORES
	jae	.enomem
	mov	r8, rbx
	shl	r8, 4
	add	r8, r9
	xor	eax, eax
	mov	ecx, 1
	lock cmpxchg [r8 + EXS_FILUM_RCT_STATE], ecx
	jz	.claimed
	inc	ebx
	jmp	.scan
  .claimed:
	push	r8
	mov	edi, EXS_FILUM_EPOLL_CLOEXEC
	mov	eax, 291		; SYS_epoll_create1
	syscall
	pop	r8
	test	rax, rax
	js	.ep_fail
	mov	[r8 + EXS_FILUM_RCT_FD], eax
	mov	eax, [r8 + EXS_FILUM_RCT_GEN]
	inc	eax
	test	eax, eax
	jnz	.gok
	inc	eax
  .gok:
	mov	[r8 + EXS_FILUM_RCT_GEN], eax
	mov	edx, eax
	shl	rdx, 32
	lea	eax, [ebx + 1]
	or	rdx, rax
	mov	rdi, r12
	mov	rsi, r13
	call	exsrt_filum_ev_handle
	pop	r13
	pop	r12
	pop	rbx
	ret
  .ep_fail:
	neg	rax
	mov	dword [r8 + EXS_FILUM_RCT_STATE], 0
	mov	rdi, r12
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	pop	r13
	pop	r12
	pop	rbx
	ret
  .enomem:
	mov	rdi, r12
	mov	edx, EXS_FILUM_ENOMEM
	call	exsrt_filum_ev_adversum
	pop	r13
	pop	r12
	pop	rbx
	ret

; bfausr_exsrt_reactor_inscribe(rdi=ret, rsi=r_ptr, rdx=s_ptr, rcx=tag)
bfausr_exsrt_reactor_inscribe:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 32
	mov	[rbp - 8], rdi		; ret
	mov	[rbp - 16], rcx		; tag
	test	rcx, rcx
	jz	.einval			; tag 0 reserved for timeout/no-event
	push	rdx
	mov	rdi, [rsi + EXS_FILUM_HANDLE_ID]
	call	exsrt_reactor_slot
	pop	rdx
	test	rax, rax
	jz	.ebadf
	mov	r8d, [rax + EXS_FILUM_RCT_FD]
	push	r8
	mov	rdi, [rdx + EXS_FILUM_HANDLE_ID]
	call	exsrt_signum_slot
	pop	r8
	test	rax, rax
	jz	.ebadf
	mov	edx, [rax + EXS_FILUM_SIG_FD]
	; struct epoll_event (packed on x86-64): events@+0 (4B), data.u64@+4 (8B)
	mov	dword [rbp - 32], EXS_FILUM_EPOLLIN
	mov	rax, [rbp - 16]
	mov	[rbp - 28], rax
	mov	edi, r8d
	mov	esi, EXS_FILUM_EPOLL_CTL_ADD
	lea	r10, [rbp - 32]
	mov	eax, 233		; SYS_epoll_ctl
	syscall
	test	rax, rax
	js	.err
	mov	rdi, [rbp - 8]
	mov	rsi, [rbp - 16]
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .err:
	neg	rax
	mov	rdi, [rbp - 8]
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .einval:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EINVAL
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .ebadf:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EBADF
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_reactor_exime(rdi=ret, rsi=r_ptr, rdx=s_ptr)
bfausr_exsrt_reactor_exime:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 16
	mov	[rbp - 8], rdi
	push	rdx
	mov	rdi, [rsi + EXS_FILUM_HANDLE_ID]
	call	exsrt_reactor_slot
	pop	rdx
	test	rax, rax
	jz	.ebadf
	mov	r8d, [rax + EXS_FILUM_RCT_FD]
	push	r8
	mov	rdi, [rdx + EXS_FILUM_HANDLE_ID]
	call	exsrt_signum_slot
	pop	r8
	test	rax, rax
	jz	.ebadf
	mov	edx, [rax + EXS_FILUM_SIG_FD]
	mov	edi, r8d
	mov	esi, EXS_FILUM_EPOLL_CTL_DEL
	xor	r10d, r10d
	mov	eax, 233		; SYS_epoll_ctl
	syscall
	test	rax, rax
	js	.err
	mov	rdi, [rbp - 8]
	mov	esi, 1
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .err:
	neg	rax
	mov	rdi, [rbp - 8]
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .ebadf:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EBADF
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_reactor_expecta(rdi=ret, rsi=r_ptr, edx=timeout_ms)
bfausr_exsrt_reactor_expecta:
	push	rbp
	mov	rbp, rsp
	sub	rsp, 32
	mov	[rbp - 8], rdi		; ret
	mov	[rbp - 12], edx		; timeout_ms (i32)
	mov	rdi, [rsi + EXS_FILUM_HANDLE_ID]
	call	exsrt_reactor_slot
	test	rax, rax
	jz	.ebadf
	mov	ecx, [rax + EXS_FILUM_RCT_FD]
  .retry:
	mov	edi, ecx
	lea	rsi, [rbp - 32]		; struct epoll_event (12 bytes)
	mov	edx, 1			; maxevents = 1
	mov	r10d, [rbp - 12]	; timeout_ms
	mov	eax, 232		; SYS_epoll_wait
	syscall
	cmp	rax, -EXS_FILUM_EINTR
	je	.retry
	test	rax, rax
	js	.err
	jz	.timeout
	mov	rdi, [rbp - 8]
	mov	rsi, [rbp - 28]		; ev.data.u64 at +4
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .timeout:
	mov	rdi, [rbp - 8]
	xor	esi, esi
	call	exsrt_filum_ev_u64
	mov	rsp, rbp
	pop	rbp
	ret
  .err:
	neg	rax
	mov	rdi, [rbp - 8]
	mov	edx, eax
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret
  .ebadf:
	mov	rdi, [rbp - 8]
	mov	edx, EXS_FILUM_EBADF
	call	exsrt_filum_ev_adversum
	mov	rsp, rbp
	pop	rbp
	ret

; bfausr_exsrt_reactor_claude(rdi=r_ptr) -> void
bfausr_exsrt_reactor_claude:
	mov	rdx, [rdi + EXS_FILUM_HANDLE_ID]
	mov	rdi, rdx
	call	exsrt_reactor_slot
	test	rax, rax
	jz	.done
	mov	r8, rax
	shr	rdx, 32
	mov	rax, rdx
	shl	rax, 32
	or	rax, 1
	mov	rcx, rdx
	shl	rcx, 32
	or	rcx, 2			; CLOSING: prevents reuse until close(epfd) finishes
	lock cmpxchg [r8 + EXS_FILUM_RCT_STATE], rcx
	jnz	.done
	mov	edi, [r8 + EXS_FILUM_RCT_FD]
	mov	dword [r8 + EXS_FILUM_RCT_FD], -1
	push	r8
	push	rdx
	mov	eax, 3			; SYS_close
	syscall
	pop	rdx
	pop	r8
	inc	edx
	test	edx, edx
	jnz	.gok
	inc	edx
  .gok:
	mov	[r8 + EXS_FILUM_RCT_GEN], edx
	xor	ecx, ecx
	xchg	[r8 + EXS_FILUM_RCT_STATE], ecx
  .done:
	ret

end if	; EXS_POTESTAS_FILUM
