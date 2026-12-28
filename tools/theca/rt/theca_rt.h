/* tools/theca/rt/theca_rt.h -- theca Phase 0: the freestanding wasm32 runtime shim's record layouts and host imports.
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 DeMoD LLC.
 */

#ifndef THECA_RT_H
#define THECA_RT_H

#include <stdint.h>
#include <stddef.h>

/* The shim is written for wasm32 only: guest pointers are 32-bit, which is
 * the width the `--hospes mips64-none-o64` emission asserts
 * (_Static_assert(sizeof(void *) == 4)). */
#if defined(__wasm32__)
_Static_assert(sizeof(void *) == 4, "theca_rt: wasm32 has 32-bit pointers");
#endif

/* ---- record layouts, interface.inc part A, for 32-bit pointers ----------
 * The byte offsets are the prelude's and do not move with the pointer
 * width: a pointer field keeps its 8-byte SLOT (prelude_data.asm stores
 * argv/envp with `dq`), and on the 32-bit row only its low 4 bytes are
 * written (the mips64-none-o64 emission stores textus.ptr with
 * `sizeof(void *)` = 4 at offset 0 and len at 8). So every pointer field
 * below is a uint32_t followed by 4 bytes of padding, which keeps the
 * 64-bit-pointer C spelling of tests/c/exsrt_shim.c from being reused
 * wrongly: there `void *a` is 4 bytes on wasm32 and would put
 * `descriptor` at 4.
 */

/* ExsAmbitus: in/out/err at 0/4/8, argc 16, argv 24, envp 32, size 40. */
typedef struct {
    int32_t  in;          /* 0  */
    int32_t  out;         /* 4  */
    int32_t  err;         /* 8  */
    int32_t  pad;         /* 12 */
    uint64_t argc;        /* 16 */
    uint32_t argv;        /* 24 */
    uint32_t argv_hi;     /* 28 */
    uint32_t envp;        /* 32 */
    uint32_t envp_hi;     /* 36 */
} ExsAmbitus;             /* 40 */

/* Scriptor and Lector: a at 0, descriptor at 8, size 16. */
typedef struct {
    uint32_t a;           /* 0 */
    uint32_t a_hi;        /* 4 */
    int32_t  descriptor;  /* 8 */
    int32_t  pad;         /* 12 */
} ExsScriptor;            /* 16 */
typedef ExsScriptor ExsLector;

/* textus: ptr at 0, len at 8, size 16. */
typedef struct {
    uint32_t ptr;         /* 0 */
    uint32_t ptr_hi;      /* 4 */
    uint64_t len;         /* 8 */
} ExsTextus;              /* 16 */

_Static_assert(sizeof(ExsAmbitus) == 40, "theca_rt: ExsAmbitus is 40 bytes");
_Static_assert(offsetof(ExsAmbitus, out) == 4, "theca_rt: ambitus.out at 4");
_Static_assert(offsetof(ExsAmbitus, err) == 8, "theca_rt: ambitus.err at 8");
_Static_assert(offsetof(ExsAmbitus, argc) == 16, "theca_rt: ambitus.argc at 16");
_Static_assert(offsetof(ExsAmbitus, argv) == 24, "theca_rt: ambitus.argv at 24");
_Static_assert(offsetof(ExsAmbitus, envp) == 32, "theca_rt: ambitus.envp at 32");
_Static_assert(sizeof(ExsScriptor) == 16, "theca_rt: Scriptor is 16 bytes");
_Static_assert(offsetof(ExsScriptor, descriptor) == 8, "theca_rt: Scriptor.descriptor at 8");
_Static_assert(sizeof(ExsTextus) == 16, "theca_rt: textus is 16 bytes");
_Static_assert(offsetof(ExsTextus, len) == 8, "theca_rt: textus.len at 8");

/* ---- the host imports: module "theca" ----------------------------------
 * Every call out of the guest goes through one of these. There is no WASI
 * import anywhere in the shim. See tools/theca/rt/README.md for the table
 * and the capability atom each import belongs to. */
#define THECA_IMPORT(n) __attribute__((import_module("theca"), import_name(n)))

/* core: report a trap kind. The host writes `exsecutor: abortus N`. */
THECA_IMPORT("abortus")
void theca_host_abortus(uint32_t kind);

/* Christus: may this guest derive `ambitus`? Non-zero = granted. */
THECA_IMPORT("christus_ambitus")
uint32_t theca_host_christus_ambitus(void);

/* ambitus: write up to `len` bytes of guest memory to standard stream
 * `fd` (1 = exitus/stdout, 2 = error/stderr). Returns bytes written,
 * 0 for no progress, or a negative value on error. */
THECA_IMPORT("ambitus_scribe")
int32_t theca_host_ambitus_scribe(int32_t fd, uint32_t ptr, uint32_t len);

/* ambitus: read up to `len` bytes from standard stream `fd` (0 = introitus/stdin)
 * into guest memory. Returns bytes read, 0 at end of input, negative on error. */
THECA_IMPORT("ambitus_lege")
int32_t theca_host_ambitus_lege(int32_t fd, uint32_t ptr, uint32_t len);

/* ---- the exsrt_* surface the emitted unit links against ----------------- */
int exsrt_abortus(unsigned kind);
unsigned char *exsrt_christus_ambitus(unsigned char *m);
void exsrt_scriptor_ad_exitum(unsigned char *ret, unsigned char *a);
void exsrt_lector_ab_introitu(unsigned char *ret, unsigned char *a);
uint64_t exsrt_scriptor_scribe(unsigned char *sp, unsigned char *tp);
uint64_t exsrt_scriptor_scribe_octeto(unsigned char *sp, uint64_t b);
uint64_t exsrt_scriptor_scribe_octetos(unsigned char *sp, unsigned char *b, uint64_t n);
uint64_t exsrt_lector_lege_octeto(unsigned char *lp);
uint64_t exsrt_lector_lege_octetos(unsigned char *lp, unsigned char *b, uint64_t n);

#endif /* THECA_RT_H */
