/* tools/theca/rt/theca_rt.c -- theca Phase 0: freestanding wasm32 implementations of exsrt_abortus, the Christus -> ambitus derivation and the ambitus streams, over the "theca" host imports.
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 DeMoD LLC.
 */

/* FREESTANDING. No libc: only <stdint.h> and <stddef.h>, through the header.
 * Nothing here is executed by the Phase 0 check, which compiles, links and
 * audits the import section only (tools/theca/build-wasm32.sh).
 *
 * Behaviour mirrors tests/c/exsrt_shim.c's {Christus, ambitus} closure,
 * which mirrors the reference prelude: short writes are retried, a failed
 * write ends the loop, lege_octeto answers 256 at end of input or error,
 * lege_octetos reads until n bytes, end of input or error.
 *
 * NOT DEFINED, deliberately: exsrt_alloc_*, the archivum, horologium,
 * fortuna, rete and Filum surfaces. A module that reaches one fails to
 * LINK, loudly, which is the Phase 0 boundary (the RFC refuses rete and
 * Filum in v1; archivum, horologium and fortuna are later phases).
 */

#include "theca_rt.h"

static uint32_t guest_addr(const void *p)
{
    return (uint32_t)(uintptr_t)p;
}

static unsigned char *guest_ptr(uint32_t a)
{
    return (unsigned char *)(uintptr_t)a;
}

static void copy_bytes(unsigned char *dst, const unsigned char *src, uint32_t n)
{
    for (uint32_t i = 0; i < n; i++) dst[i] = src[i];
}

/* A length wider than the 32-bit address space cannot name guest memory;
 * clamp so the host import's i32 length is never a truncation. */
static uint32_t len32(uint64_t n)
{
    return n > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)n;
}

/* ---- the trap hook ----------------------------------------------------- */
int exsrt_abortus(unsigned kind)
{
    theca_host_abortus((uint32_t)kind);
    __builtin_trap();
    return 0;             /* unreachable; satisfies the returning ABI (ADR 0020) */
}

/* ---- Christus -> ambitus ------------------------------------------------ */
static ExsAmbitus g_ambitus;
static uint32_t g_argv[1] = { 0 };
static uint32_t g_envp[1] = { 0 };

unsigned char *exsrt_christus_ambitus(unsigned char *m)
{
    (void)m;
    /* The host decides whether this guest may hold ambitus. A host that
     * links the import has granted it; the check is kept so a host that
     * links it but answers 0 still refuses, by trap. */
    if (theca_host_christus_ambitus() == 0) {
        exsrt_abortus(5);
    }
    g_ambitus.in = 0;
    g_ambitus.out = 1;
    g_ambitus.err = 2;
    g_ambitus.pad = 0;
    g_ambitus.argc = 0;
    g_ambitus.argv = guest_addr(g_argv);
    g_ambitus.argv_hi = 0;
    g_ambitus.envp = guest_addr(g_envp);
    g_ambitus.envp_hi = 0;
    return (unsigned char *)&g_ambitus;
}

static int32_t stream_descriptor(const unsigned char *rec, uint32_t off)
{
    int32_t d;
    copy_bytes((unsigned char *)&d, rec + off, 4);
    return d;
}

void exsrt_scriptor_ad_exitum(unsigned char *ret, unsigned char *a)
{
    ExsScriptor s;
    s.a = guest_addr(a);
    s.a_hi = 0;
    s.descriptor = stream_descriptor(a, 4);   /* ExsAmbitus.out */
    s.pad = 0;
    copy_bytes(ret, (const unsigned char *)&s, 16);
}

void exsrt_lector_ab_introitu(unsigned char *ret, unsigned char *a)
{
    ExsLector l;
    l.a = guest_addr(a);
    l.a_hi = 0;
    l.descriptor = stream_descriptor(a, 0);   /* ExsAmbitus.in */
    l.pad = 0;
    copy_bytes(ret, (const unsigned char *)&l, 16);
}

static int32_t record_descriptor(const unsigned char *rec)
{
    return stream_descriptor(rec, 8);         /* Scriptor/Lector.descriptor */
}

/* ---- ambitus streams ---------------------------------------------------- */
static uint64_t write_all(int32_t fd, const unsigned char *p, uint64_t n)
{
    uint64_t done = 0;
    while (done < n) {
        uint32_t chunk = len32(n - done);
        int32_t w = theca_host_ambitus_scribe(fd, guest_addr(p + done), chunk);
        if (w <= 0) break;
        done += (uint64_t)(uint32_t)w;
    }
    return done;
}

uint64_t exsrt_scriptor_scribe(unsigned char *sp, unsigned char *tp)
{
    ExsTextus t;
    copy_bytes((unsigned char *)&t, tp, 16);
    return write_all(record_descriptor(sp), guest_ptr(t.ptr), t.len);
}

uint64_t exsrt_scriptor_scribe_octeto(unsigned char *sp, uint64_t b)
{
    unsigned char one = (unsigned char)(b & 0xFFu);
    int32_t w = theca_host_ambitus_scribe(record_descriptor(sp), guest_addr(&one), 1);
    return w == 1 ? 1u : 0u;
}

uint64_t exsrt_scriptor_scribe_octetos(unsigned char *sp, unsigned char *b, uint64_t n)
{
    return write_all(record_descriptor(sp), b, n);
}

uint64_t exsrt_lector_lege_octeto(unsigned char *lp)
{
    unsigned char one = 0;
    int32_t r = theca_host_ambitus_lege(record_descriptor(lp), guest_addr(&one), 1);
    if (r == 1) return one;
    return 256;
}

uint64_t exsrt_lector_lege_octetos(unsigned char *lp, unsigned char *b, uint64_t n)
{
    int32_t fd = record_descriptor(lp);
    uint64_t done = 0;
    while (done < n) {
        uint32_t chunk = len32(n - done);
        int32_t r = theca_host_ambitus_lege(fd, guest_addr(b + done), chunk);
        if (r <= 0) break;              /* end of input or error */
        done += (uint64_t)(uint32_t)r;
    }
    return done;
}
