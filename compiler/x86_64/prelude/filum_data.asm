; compiler/x86_64/prelude/filum_data.asm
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
; Mutable state for `Filum` (ADR 0023): carrier record plus zero-initialized
; runtime tables for Operarius, Atomicus, Claustrum, Signum, and Reactor.
; Copied into `segment readable writeable` only when EXS_POTESTAS_FILUM = 1.
; -----------------------------------------------------------------------------

if ~ defined EXS_POTESTAS_FILUM
	err 'filum_data.asm: EXS_POTESTAS_FILUM is undefined'
end if

if EXS_POTESTAS_FILUM

; ---- ExsFilum carrier (8 bytes, non-zero capability identity) ---------------
align 8
exsrt_filum:
	dq	0x46494C554D000001	; 'FILUM\0\0\1'

; ---- zero-initialized pools (BSS tail -- no file bloat) ---------------------
align 64
exsrt_filum_threads:
	rb	EXS_FILUM_MAX_THREADS * EXS_FILUM_THREAD_SIZE
align 64
exsrt_filum_atomics:
	rb	EXS_FILUM_MAX_ATOMICS * EXS_FILUM_ATOMIC_SIZE
align 64
exsrt_filum_claustra:
	rb	EXS_FILUM_MAX_CLAUSTRA * EXS_FILUM_CLAUSTRUM_SIZE
align 16
exsrt_filum_signa:
	rb	EXS_FILUM_MAX_SIGNA * EXS_FILUM_SIGNUM_SIZE
align 16
exsrt_filum_reactores:
	rb	EXS_FILUM_MAX_REACTORES * EXS_FILUM_REACTOR_SIZE

end if	; EXS_POTESTAS_FILUM
