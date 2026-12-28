/* tests/c/exsrt_shim.c -- the differential test's stand-in for a runtime.
 * SPDX-License-Identifier: GPL-3.0-or-later
 * Copyright (C) 2026 DeMoD LLC.
 *
 * VERIFICATION-ONLY. This is NOT a C prelude and is no part of any milestone
 * that ships (docs/design/c-backend.md D1: whole-program mode, with a
 * freestanding C prelude and raw syscalls per architecture, is a later
 * milestone and is not designed). It is hosted, uses libc freely, and exists
 * so that a translation unit emitted by `--emitte c` in LIBRARY MODE can be
 * linked into something runnable and compared against the reference
 * backend's binary on D6's three observables.
 *
 * WHAT IT DEFINES
 *
 *   exsrt_abortus(kind)   the trap hook the emitted unit imports -- the ONE
 *                         symbol library mode requires of its host (D1).
 *                         Writes `exsecutor: abortus N` to fd 2 and then
 *                         __builtin_trap()s, which is `ud2` on x86-64 and so
 *                         SIGILL: exactly the shape tests/run.sh's
 *                         `check_run` already checks for the reference
 *                         (`signal 4` plus that line), so the same key
 *                         reads both backends.
 *
 *   six of the ten prelude routines -- the {Christus, ambitus} closure that
 *   tests/ir/emit_ir.asm fixes, over the records interface.inc lays out --
 *   and the eight of ADR 0017's `archivum` surface (`exsrt_christus_archivum`,
 *   `exsrt_directorium_*`, `exsrt_lectorium_exlege_octeto`,
 *   `exsrt_scriptorium_inscribe*`), which make the same openat2 calls with
 *   the same four `open_how` values as compiler/x86_64/prelude/archivum.asm
 *   and write the same `eventus` bytes, so the tests/programs/archivum_ dirs hold
 *   the C backend to the reference on them.
 *
 *   main(), which calls exs_initium and returns its value.
 *
 * WHAT IT DELIBERATELY DOES NOT DEFINE: the four `exsrt_alloc_*` routines.
 * A fixture that reaches one fails to LINK, which is the same statement
 * emit_ir.asm makes by fixing the closure at {Christus, ambitus} -- a missing
 * routine must be a loud failure, not a silently different program.
 *
 * THE LAYOUT FACTS BELOW ARE A SECOND COPY of compiler/x86_64/prelude/
 * interface.inc's part A. That is runtime.md hazard H4 (two copies of one
 * layout, kept in step by hand) and is recorded as such: c-backend.md's open
 * question 5 asks whether a generated header is worth its lines for six
 * numbers, and C1's answer is "not yet, but this comment is the receipt".
 * The _Static_asserts below at least pin the sizes the emitted `slot`s use.
 */

/* `syscall(2)` and `O_PATH` are not ISO C; the archivum routines below need
 * both (glibc exposes neither under plain -std=c11). */
#define _GNU_SOURCE 1
#include <stdint.h>
#include <stddef.h>
#include <unistd.h>
#include <pthread.h>
#include <stdatomic.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <poll.h>
#include <string.h>
#include <stdio.h>
#include <errno.h>
#include <time.h>

/* ---- interface.inc part A, mirrored ------------------------------------ */
/* ExsAmbitus: in/out/err at 0/4/8 (32-bit descriptors), argc 16, argv 24,
 * envp 32, size 40. */
typedef struct {
    int32_t  in;        /* 0  */
    int32_t  out;       /* 4  */
    int32_t  err;       /* 8  */
    int32_t  pad;       /* 12 -- interface.inc jumps 8 -> 16, so 12 is hole */
    uint64_t argc;      /* 16 */
    char   **argv;      /* 24 */
    char   **envp;      /* 32 */
} ExsAmbitus;           /* 40 */
_Static_assert(sizeof(ExsAmbitus) == 40, "shim: ExsAmbitus is 40 bytes");
_Static_assert(offsetof(ExsAmbitus, out) == 4, "shim: ambitus.out at 4");
_Static_assert(offsetof(ExsAmbitus, err) == 8, "shim: ambitus.err at 8");
_Static_assert(offsetof(ExsAmbitus, argc) == 16, "shim: ambitus.argc at 16");
_Static_assert(offsetof(ExsAmbitus, envp) == 32, "shim: ambitus.envp at 32");

/* Scriptor and Lector: `a` at 0, descriptor at 8, size 16 -- byte for byte
 * the same shape, interface.inc says so explicitly. */
typedef struct { void *a; int32_t descriptor; int32_t pad; } ExsScriptor;
typedef struct { void *a; int32_t descriptor; int32_t pad; } ExsLector;
_Static_assert(sizeof(ExsScriptor) == 16, "shim: Scriptor is 16 bytes");
_Static_assert(sizeof(ExsLector) == 16, "shim: Lector is 16 bytes");
_Static_assert(offsetof(ExsScriptor, descriptor) == 8, "shim: descriptor at 8");

/* textus: { ptr, len }, 16 bytes. */
typedef struct { unsigned char *ptr; uint64_t len; } ExsTextus;
_Static_assert(sizeof(ExsTextus) == 16, "shim: textus is 16 bytes");
_Static_assert(offsetof(ExsTextus, len) == 8, "shim: textus.len at 8");

/* ---- the trap hook ----------------------------------------------------- */
/* prelude/README.md: "One shape for every runtime abort: the line
 * `exsecutor: abortus N` on fd 2". The kinds are 1 numeric/chk, 2 and 3 ARC,
 * 4 arena, 5 `terminus`. The English before it is not promised and is not
 * compared (D6); the line is.
 *
 * ADR 0020: the ABI returns a verdict (int, not _Noreturn void). This shim
 * is a userspace host that CANNOT return from a trap, so it keeps the old
 * behaviour: write the line, __builtin_trap(). The _Noreturn qualifier is
 * dropped from the declaration to match the emitted unit's prologue (which
 * says `int exsrt_abortus(unsigned kind);`), but the body still never
 * returns. */
int exsrt_abortus(unsigned kind);
int exsrt_abortus(unsigned kind)
{
    char buf[64];
    int n = snprintf(buf, sizeof buf, "exsecutor: abortus %u\n", kind);
    if (n > 0) {
        ssize_t ignored = write(2, buf, (size_t)n);
        (void)ignored;
    }
    __builtin_trap();     /* ud2 on x86-64 -> SIGILL, `signal 4` to check_run */
    return 0;             /* unreachable; satisfies the returning ABI */
}

/* ---- the {Christus, ambitus} closure ------------------------------------- */
/* The emitted unit reaches these by their bare names: a BODILESS IR
 * declaration keeps its symbol verbatim, with no `exs_` prefix, because it
 * names something the LINKER must find (D5). */

static ExsAmbitus g_ambitus;
static char *g_argv[1] = { NULL };
static char *g_envp[1] = { NULL };

/* exsrt_christus_ambitus(m: ptr) -> ptr.
 * The reference derives argc/argv/envp from the initial rsp it stashed in
 * Christus. There is no such thing here and nothing in tests/ir/ reads them,
 * so they are a pinned empty vector: deterministic, and a fixture that
 * starts reading argv will see it and can then be given a real one. */
unsigned char *exsrt_christus_ambitus(unsigned char *m)
{
    (void)m;
    g_ambitus.in = 0;
    g_ambitus.out = 1;
    g_ambitus.err = 2;
    g_ambitus.argc = 0;
    g_ambitus.argv = g_argv;
    g_ambitus.envp = g_envp;
    return (unsigned char *)&g_ambitus;
}

/* exsrt_scriptor_ad_exitum(ret: ptr, a: ptr) -> void -- hidden return first
 * (IR 2.9). Reads the stream out of the ambitus rather than hardcoding 1,
 * exactly as the reference does. */
void exsrt_scriptor_ad_exitum(unsigned char *ret, unsigned char *a)
{
    ExsScriptor s;
    s.a = a;
    s.descriptor = ((ExsAmbitus *)a)->out;
    s.pad = 0;
    memcpy(ret, &s, sizeof s);
}

void exsrt_lector_ab_introitu(unsigned char *ret, unsigned char *a)
{
    ExsLector l;
    l.a = a;
    l.descriptor = ((ExsAmbitus *)a)->in;
    l.pad = 0;
    memcpy(ret, &l, sizeof l);
}

/* exsrt_scriptor_scribe(s: ptr, t: ptr) -> u64 -- bytes actually written,
 * looping on a short write and retrying EINTR, as the reference does. */
uint64_t exsrt_scriptor_scribe(unsigned char *sp, unsigned char *tp)
{
    ExsScriptor s;
    ExsTextus t;
    memcpy(&s, sp, sizeof s);
    memcpy(&t, tp, sizeof t);
    {
        uint64_t remaining = t.len;
        unsigned char *p = t.ptr;
        while (remaining != 0) {
            ssize_t w = write(s.descriptor, p, (size_t)remaining);
            if (w < 0) {
                if (errno == EINTR) continue;
                break;
            }
            p += w;
            remaining -= (uint64_t)w;
        }
        return t.len - remaining;
    }
}

/* exsrt_scriptor_scribe_octeto(s: ptr, b: u8) -> u64 -- one raw byte. */
uint64_t exsrt_scriptor_scribe_octeto(unsigned char *sp, uint64_t b)
{
    ExsScriptor s;
    unsigned char one = (unsigned char)(b & 0xFFu);
    memcpy(&s, sp, sizeof s);
    for (;;) {
        ssize_t w = write(s.descriptor, &one, 1);
        if (w == 1) return 1;
        if (w < 0 && errno == EINTR) continue;
        return 0;
    }
}

/* exsrt_lector_lege_octeto(l: ptr) -> u16 -- one raw byte, or 256 at end of
 * input: a value no byte has. EOF and error are not distinguished, which is
 * the reference's own [OPEN] and is mirrored rather than improved on. */
uint64_t exsrt_lector_lege_octeto(unsigned char *lp)
{
    ExsLector l;
    unsigned char one;
    memcpy(&l, lp, sizeof l);
    for (;;) {
        ssize_t r = read(l.descriptor, &one, 1);
        if (r == 1) return one;
        if (r < 0 && errno == EINTR) continue;
        return 256;
    }
}

/* exsrt_scriptor_scribe_octetos(s: ptr, b: ptr, n: u64) -> u64 -- `n` bytes
 * in as few write(2) as the kernel allows, returning the count written.
 * `count < n` is the only failure signal. Mirrors the reference exactly:
 * a partial write advances and retries, EINTR retries, any other errno
 * ends the loop returning what was already written. n == 0 issues no
 * syscall. */
uint64_t exsrt_scriptor_scribe_octetos(unsigned char *sp, unsigned char *b,
                                        uint64_t n)
{
    ExsScriptor s;
    uint64_t done = 0;
    memcpy(&s, sp, sizeof s);
    while (done < n) {
        ssize_t w = write(s.descriptor, b + done, (size_t)(n - done));
        if (w > 0) { done += (uint64_t)w; continue; }
        if (w == 0) continue;
        if (errno == EINTR) continue;
        break;
    }
    return done;
}

/* exsrt_lector_lege_octetos(l: ptr, b: ptr, n: u64) -> u64 -- reads fully:
 * loops until `n` bytes are in, the kernel returns 0, or a non-EINTR error
 * arrives. Returns the count. No 256 sentinel, unlike lege_octeto above. */
uint64_t exsrt_lector_lege_octetos(unsigned char *lp, unsigned char *b,
                                    uint64_t n)
{
    ExsLector l;
    uint64_t done = 0;
    memcpy(&l, lp, sizeof l);
    while (done < n) {
        ssize_t r = read(l.descriptor, b + done, (size_t)(n - done));
        if (r > 0) { done += (uint64_t)r; continue; }
        if (r == 0) break;              /* end of input, never a retry */
        if (errno == EINTR) continue;
        break;
    }
    return done;
}

/* ---- `archivum` beneath a root (ADR 0017 stage 2) ---------------------- */
/* compiler/x86_64/prelude/archivum.asm, routine for routine, hosted: the
 * same refusals before any syscall (a relative root, an interior NUL, 4096
 * bytes or more, a negative directory descriptor), the same four `open_how`
 * values (<fcntl.h>'s names, not archivum_rodata.asm's x86-64 numbers, so
 * the shim stays right wherever it is compiled), the same 16 EAGAIN retries
 * after the first try, the same fstat refusal of a non-regular file, and the
 * same `eventus` bytes: tag at 0 (`prosperum` 0, `adversum` 1), payload at 1
 * (interface.inc part A). No fallback to openat, as in the reference. */
#ifndef SYS_openat2
# define SYS_openat2 437      /* every Linux ABI, 5.6 on */
#endif
#define EXS_RESOLVE_NO_XDEV       0x01u
#define EXS_RESOLVE_NO_MAGICLINKS 0x02u
#define EXS_RESOLVE_BENEATH       0x08u
#define EXS_RESOLVE_SUB (EXS_RESOLVE_BENEATH | EXS_RESOLVE_NO_MAGICLINKS | EXS_RESOLVE_NO_XDEV)
#define EXS_VIA_MAX 4096u
#define EXS_ITERUM 16

/* Directorium, Lectorium, Scriptorium: `Scriptor`'s record. */
typedef struct { void *a; int32_t descriptor; int32_t pad; } ExsManubrium;
_Static_assert(sizeof(ExsManubrium) == 16, "shim: a handle is 16 bytes");
_Static_assert(offsetof(ExsManubrium, descriptor) == 8, "shim: descriptor at 8");

static void exs_adversum(unsigned char *ret, long err)
{
    uint16_t n = (uint16_t)err;
    ret[0] = 1;
    memcpy(ret + 1, &n, sizeof n);
}

static void exs_manubrium(unsigned char *ret, void *a, long r)
{
    ExsManubrium m;
    if (r < 0) { exs_adversum(ret, -r); return; }
    m.a = a;
    m.descriptor = (int32_t)r;
    m.pad = 0;
    ret[0] = 0;
    memcpy(ret + 1, &m, sizeof m);
}

static void exs_mensura(unsigned char *ret, long r)
{
    uint64_t n;
    if (r < 0) { exs_adversum(ret, -r); return; }
    n = (uint64_t)r;
    ret[0] = 0;
    memcpy(ret + 1, &n, sizeof n);
}

/* The textus into a NUL-terminated buffer: 0, -ENAMETOOLONG or -EINVAL. */
static long exs_via(const unsigned char *tp, char *buf)
{
    ExsTextus t;
    memcpy(&t, tp, sizeof t);
    if (t.len >= EXS_VIA_MAX) return -ENAMETOOLONG;
    if (t.len != 0) {
        if (memchr(t.ptr, 0, (size_t)t.len) != NULL) return -EINVAL;
        memcpy(buf, t.ptr, (size_t)t.len);
    }
    buf[t.len] = 0;
    return 0;
}

static long exs_openat2(int dirfd, const char *p, uint64_t flags, uint64_t mode,
                        uint64_t resolve)
{
    struct { uint64_t flags, mode, resolve; } how;
    int i;
    _Static_assert(sizeof how == 24, "shim: open_how VER0 is 24 bytes");
    how.flags = flags;
    how.mode = mode;
    how.resolve = resolve;
    for (i = 0; i <= EXS_ITERUM; i++) {
        long r = syscall(SYS_openat2, dirfd, p, &how, sizeof how);
        if (r >= 0) return r;
        if (errno != EAGAIN) return -errno;
    }
    return -EAGAIN;
}

/* exsrt_christus_archivum(m: ptr) -> ptr -- an opaque token, the reference's
 * choice: the Christus record's own address. Nothing dereferences it. */
unsigned char *exsrt_christus_archivum(unsigned char *m)
{
    return m;
}

void exsrt_directorium_ad_radicem(unsigned char *ret, unsigned char *a,
                                  unsigned char *via)
{
    char buf[EXS_VIA_MAX];
    long r = exs_via(via, buf);
    if (r == 0) {
        if (buf[0] != '/') r = -EINVAL;
        else r = exs_openat2(AT_FDCWD, buf, O_PATH | O_DIRECTORY | O_CLOEXEC, 0,
                             EXS_RESOLVE_NO_MAGICLINKS);
    }
    exs_manubrium(ret, a, r);
}

/* The three opens beneath a root: `kind` 0 infra, 1 lege_ex, 2 crea. */
static void exs_infra(unsigned char *ret, unsigned char *dp, unsigned char *via,
                      int kind)
{
    ExsManubrium d;
    char buf[EXS_VIA_MAX];
    long r;
    memcpy(&d, dp, sizeof d);
    if (d.descriptor < 0) { exs_manubrium(ret, d.a, -EBADF); return; }
    r = exs_via(via, buf);
    if (r == 0) {
        if (kind == 0)
            r = exs_openat2(d.descriptor, buf, O_PATH | O_DIRECTORY | O_CLOEXEC,
                            0, EXS_RESOLVE_SUB);
        else if (kind == 1)
            r = exs_openat2(d.descriptor, buf,
                            O_RDONLY | O_NOCTTY | O_NONBLOCK | O_CLOEXEC, 0,
                            EXS_RESOLVE_SUB);
        else
            r = exs_openat2(d.descriptor, buf,
                            O_WRONLY | O_CREAT | O_EXCL | O_NOCTTY | O_CLOEXEC,
                            0600, EXS_RESOLVE_SUB);
    }
    if (kind == 1 && r >= 0) {
        struct stat st;
        if (fstat((int)r, &st) != 0) {
            long e = -errno;
            close((int)r);
            r = e;
        } else if (!S_ISREG(st.st_mode)) {
            close((int)r);
            r = -EINVAL;
        }
    }
    exs_manubrium(ret, d.a, r);
}

void exsrt_directorium_infra(unsigned char *ret, unsigned char *d, unsigned char *via)
{
    exs_infra(ret, d, via, 0);
}

void exsrt_directorium_lege_ex(unsigned char *ret, unsigned char *d, unsigned char *via)
{
    exs_infra(ret, d, via, 1);
}

void exsrt_directorium_crea(unsigned char *ret, unsigned char *d, unsigned char *via)
{
    exs_infra(ret, d, via, 2);
}

/* exsrt_lectorium_exlege_octeto(ret: ptr, r: ptr) -> void --
 * eventus<u16, erratum>: the byte, or 256 at end of file, or adversum. */
void exsrt_lectorium_exlege_octeto(unsigned char *ret, unsigned char *rp)
{
    ExsManubrium r;
    unsigned char one;
    memcpy(&r, rp, sizeof r);
    for (;;) {
        ssize_t n = read(r.descriptor, &one, 1);
        uint16_t v;
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { exs_adversum(ret, errno); return; }
        v = (n == 1) ? (uint16_t)one : (uint16_t)256;
        ret[0] = 0;
        memcpy(ret + 1, &v, sizeof v);
        return;
    }
}

/* Every byte or the errno that stopped it -- never a short count. */
static long exs_inscribe(int fd, const unsigned char *p, uint64_t len)
{
    uint64_t remaining = len;
    while (remaining != 0) {
        ssize_t w = write(fd, p, (size_t)remaining);
        if (w < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        p += w;
        remaining -= (uint64_t)w;
    }
    return (long)len;
}

void exsrt_scriptorium_inscribe(unsigned char *ret, unsigned char *wp, unsigned char *tp)
{
    ExsManubrium w;
    ExsTextus t;
    memcpy(&w, wp, sizeof w);
    memcpy(&t, tp, sizeof t);
    exs_mensura(ret, exs_inscribe(w.descriptor, t.ptr, t.len));
}

void exsrt_scriptorium_inscribe_octeto(unsigned char *ret, unsigned char *wp, uint64_t b)
{
    ExsManubrium w;
    unsigned char one = (unsigned char)(b & 0xFFu);
    memcpy(&w, wp, sizeof w);
    exs_mensura(ret, exs_inscribe(w.descriptor, &one, 1));
}

/* ---- `horologium` explicit clocks (ADR 0023) --------------------------- */
/* Mirrors compiler/x86_64/prelude/horologium.asm routine for routine.
 * Horologium (CLOCK_MONOTONIC) and HorologiumMurale (CLOCK_REALTIME) are
 * distinct 16-byte records { h: ptr, id: i32, pad: i32 }; each read entry
 * point hardcodes its clockid so a monotonic clock can never query wall time
 * and vice versa. */
typedef struct { void *h; int32_t id; int32_t pad; } ExsHorologium;
_Static_assert(sizeof(ExsHorologium) == 16, "shim: Horologium is 16 bytes");
_Static_assert(offsetof(ExsHorologium, id) == 8, "shim: Horologium.id at 8");

unsigned char *exsrt_christus_horologium(unsigned char *m)
{
    return m;
}

void exsrt_horologium_monotonicum(unsigned char *ret, unsigned char *h)
{
    ExsHorologium c;
    c.h = h;
    c.id = CLOCK_MONOTONIC;
    c.pad = 0;
    memcpy(ret, &c, sizeof c);
}

void exsrt_horologium_murale(unsigned char *ret, unsigned char *h)
{
    ExsHorologium w;
    w.h = h;
    w.id = CLOCK_REALTIME;
    w.pad = 0;
    memcpy(ret, &w, sizeof w);
}

uint64_t exsrt_horologium_nunc_ns(unsigned char *cp)
{
    struct timespec ts;
    (void)cp;
    if (clock_gettime(CLOCK_MONOTONIC, &ts) != 0 || ts.tv_sec < 0) return 0;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

uint64_t exsrt_horologium_epocha_ns(unsigned char *wp)
{
    struct timespec ts;
    (void)wp;
    if (clock_gettime(CLOCK_REALTIME, &ts) != 0 || ts.tv_sec < 0) return 0;
    return (uint64_t)ts.tv_sec * UINT64_C(1000000000) + (uint64_t)ts.tv_nsec;
}

uint64_t exsrt_horologium_dormi_ns(unsigned char *cp, uint64_t ns)
{
    struct timespec req, rem;
    (void)cp;
    if (ns == 0) return 0;
    req.tv_sec = (time_t)(ns / UINT64_C(1000000000));
    req.tv_nsec = (long)(ns % UINT64_C(1000000000));
    for (;;) {
        if (nanosleep(&req, &rem) == 0) return 0;
        if (errno == EINTR) { req = rem; continue; }
        return (uint64_t)req.tv_sec * UINT64_C(1000000000) + (uint64_t)req.tv_nsec;
    }
}

/* ---- fortuna (ADR 0024: explicit CSPRNG capability) -------------------- */

unsigned char *exsrt_christus_fortuna(unsigned char *m)
{
    return m;
}

/* Fill exactly `n` bytes from the OS CSPRNG. Loops on short reads and EINTR;
 * returns `n` on full fill or `-errno` on failure (never silent zero-fill). */
static long exs_fortuna_fill(unsigned char *buf, uint64_t n)
{
    if (n == 0) return 0;
#if defined(__linux__)
    uint64_t done = 0;
    while (done < n) {
        long r = syscall(SYS_getrandom, buf + done, (size_t)(n - done), 0u);
        if (r < 0) {
            if (errno == EINTR) continue;
            return -errno;
        }
        if (r == 0) return -EIO;
        done += (uint64_t)r;
    }
    return (long)n;
#elif defined(__APPLE__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__)
    arc4random_buf(buf, (size_t)n);
    return (long)n;
#else
    (void)buf;
    return -ENOSYS;
#endif
}

void exsrt_fortuna_imple_octetos(unsigned char *ret, unsigned char *f,
                                 unsigned char *b, uint64_t n)
{
    (void)f;
    exs_mensura(ret, exs_fortuna_fill(b, n));
}

uint64_t exsrt_fortuna_alea_u64(unsigned char *f)
{
    uint64_t v = 0;
    (void)f;
    if (exs_fortuna_fill((unsigned char *)&v, sizeof v) != (long)sizeof v) {
        exsrt_abortus(1);
    }
    return v;
}

uint64_t exsrt_fortuna_alea_u32(unsigned char *f)
{
    uint32_t v = 0;
    (void)f;
    if (exs_fortuna_fill((unsigned char *)&v, sizeof v) != (long)sizeof v) {
        exsrt_abortus(1);
    }
    return (uint64_t)v;
}

/* ---- `rete` native IPv4 networking (ADR 0023) --------------------------- */
/* compiler/x86_64/prelude/rete.asm, routine for routine, hosted: the same
 * 16-byte handle layout (ExsManubrium), the same negative-fd EBADF refusal
 * before any syscall, SO_REUSEADDR=1 on Auscultator.ausculta, SOCK_CLOEXEC,
 * MSG_NOSIGNAL on Connexio.mitte, EINTR retries, ms clamped to 0x7FFFFFFF on
 * poll, POLLNVAL -> EBADF, and the same `eventus` bytes. */

unsigned char *exsrt_christus_rete(unsigned char *m)
{
    return m;
}

static void exs_fill_sockaddr_in(struct sockaddr_in *sa, uint64_t ip, uint64_t portus)
{
    memset(sa, 0, sizeof *sa);
    sa->sin_family = AF_INET;
    sa->sin_addr.s_addr = htonl((uint32_t)(ip & 0xFFFFFFFFu));
    sa->sin_port = htons((uint16_t)(portus & 0xFFFFu));
}

void exsrt_auscultator_ausculta(unsigned char *ret, unsigned char *r,
                                uint64_t ip, uint64_t portus)
{
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    int one = 1;
    struct sockaddr_in sa;
    if (fd < 0) { exs_adversum(ret, errno); return; }
    if (setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one) < 0) {
        int e = errno; close(fd); exs_adversum(ret, e); return;
    }
    exs_fill_sockaddr_in(&sa, ip, portus);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int e = errno; close(fd); exs_adversum(ret, e); return;
    }
    if (listen(fd, 128) < 0) {
        int e = errno; close(fd); exs_adversum(ret, e); return;
    }
    exs_manubrium(ret, r, fd);
}

void exsrt_auscultator_accipe(unsigned char *ret, unsigned char *lp)
{
    ExsManubrium l;
    memcpy(&l, lp, sizeof l);
    if (l.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    for (;;) {
        int fd = accept4(l.descriptor, NULL, NULL, SOCK_CLOEXEC);
        if (fd < 0 && errno == EINTR) continue;
        if (fd < 0) { exs_adversum(ret, errno); return; }
        exs_manubrium(ret, l.a, fd);
        return;
    }
}

void exsrt_connexio_connecte(unsigned char *ret, unsigned char *r,
                             uint64_t ip, uint64_t portus)
{
    int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in sa;
    if (fd < 0) { exs_adversum(ret, errno); return; }
    exs_fill_sockaddr_in(&sa, ip, portus);
    for (;;) {
        int rc = connect(fd, (struct sockaddr *)&sa, sizeof sa);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) {
            int e = errno; close(fd); exs_adversum(ret, e); return;
        }
        exs_manubrium(ret, r, fd);
        return;
    }
}

void exsrt_connexio_mitte(unsigned char *ret, unsigned char *cp,
                          unsigned char *buf, uint64_t len)
{
    ExsManubrium c;
    memcpy(&c, cp, sizeof c);
    if (c.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    for (;;) {
        ssize_t n = sendto(c.descriptor, buf, (size_t)len, MSG_NOSIGNAL, NULL, 0);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { exs_adversum(ret, errno); return; }
        exs_mensura(ret, (long)n);
        return;
    }
}

void exsrt_connexio_recipe(unsigned char *ret, unsigned char *cp,
                           unsigned char *buf, uint64_t len)
{
    ExsManubrium c;
    memcpy(&c, cp, sizeof c);
    if (c.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    for (;;) {
        ssize_t n = recvfrom(c.descriptor, buf, (size_t)len, 0, NULL, NULL);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { exs_adversum(ret, errno); return; }
        exs_mensura(ret, (long)n);
        return;
    }
}

void exsrt_datagramma_liga(unsigned char *ret, unsigned char *r,
                           uint64_t ip, uint64_t portus)
{
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    struct sockaddr_in sa;
    if (fd < 0) { exs_adversum(ret, errno); return; }
    exs_fill_sockaddr_in(&sa, ip, portus);
    if (bind(fd, (struct sockaddr *)&sa, sizeof sa) < 0) {
        int e = errno; close(fd); exs_adversum(ret, e); return;
    }
    exs_manubrium(ret, r, fd);
}

void exsrt_datagramma_mitte_ad(unsigned char *ret, unsigned char *up,
                               unsigned char *buf, uint64_t len,
                               uint64_t ip, uint64_t portus)
{
    ExsManubrium u;
    struct sockaddr_in sa;
    memcpy(&u, up, sizeof u);
    if (u.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    exs_fill_sockaddr_in(&sa, ip, portus);
    for (;;) {
        ssize_t n = sendto(u.descriptor, buf, (size_t)len, 0,
                           (struct sockaddr *)&sa, sizeof sa);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { exs_adversum(ret, errno); return; }
        exs_mensura(ret, (long)n);
        return;
    }
}

void exsrt_datagramma_recipe_ex(unsigned char *ret, unsigned char *up,
                                unsigned char *buf, uint64_t len)
{
    exsrt_connexio_recipe(ret, up, buf, len);
}

void exsrt_rete_portus(unsigned char *ret, unsigned char *hp)
{
    ExsManubrium h;
    struct sockaddr_in sa;
    socklen_t slen = sizeof sa;
    uint16_t port;
    memcpy(&h, hp, sizeof h);
    if (h.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    memset(&sa, 0, sizeof sa);
    if (getsockname(h.descriptor, (struct sockaddr *)&sa, &slen) < 0) {
        exs_adversum(ret, errno);
        return;
    }
    port = ntohs(sa.sin_port);
    ret[0] = 0;
    memcpy(ret + 1, &port, sizeof port);
}

void exsrt_rete_paratus(unsigned char *ret, unsigned char *hp, uint64_t ms)
{
    ExsManubrium h;
    struct pollfd pfd;
    int timeout;
    memcpy(&h, hp, sizeof h);
    if (h.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    timeout = (ms > 0x7FFFFFFFu) ? 0x7FFFFFFF : (int)ms;
    pfd.fd = h.descriptor;
    pfd.events = POLLIN;
    pfd.revents = 0;
    for (;;) {
        int rc = poll(&pfd, 1, timeout);
        if (rc < 0 && errno == EINTR) continue;
        if (rc < 0) { exs_adversum(ret, errno); return; }
        if (rc == 0) {
            ret[0] = 0;
            ret[1] = 0;
            return;
        }
        if ((pfd.revents & POLLNVAL) != 0) {
            exs_adversum(ret, EBADF);
            return;
        }
        ret[0] = 0;
        ret[1] = 1;
        return;
    }
}

void exsrt_rete_claude(unsigned char *ret, unsigned char *hp)
{
    ExsManubrium h;
    memcpy(&h, hp, sizeof h);
    if (h.descriptor < 0) { exs_adversum(ret, EBADF); return; }
    if (close(h.descriptor) < 0) {
        exs_adversum(ret, errno);
        return;
    }
    ret[0] = 0;
    ret[1] = 0;
}


/* ---- the entry point --------------------------------------------------- */
/* Every tests/ir/ fixture declares `functio @initium (ptr) -> u8`, so the
 * emitted definition is `uint64_t exs_initium(unsigned char *p0)` and its
 * argument is the Christus token. The reference's Christus carries the initial
 * rsp; nothing in library mode can, and nothing in the corpus reads it
 * except through exsrt_christus_ambitus above, which ignores it. */
uint64_t exs_initium(unsigned char *p0);

static unsigned char g_christus[64];

/* MXCSR: the float image the reference's own prelude pins for every program
 * it emits (program.inc's BFA_MXCSR_AD_PAREM, 0x1F80). C1 measured this
 * process STARTING at 0x1FA0 (c-backend.md D3) -- the same six masks plus
 * a stale precision flag -- and that is a different program from the one
 * the reference runs before its first float instruction: the reference
 * image has the flags CLEAR, rounding pinned to nearest-even (bits 13-14
 * zero), and FTZ and DAZ clear, which is what makes a subnormal a value
 * (spec 5.4 subnormales conservata) and a float op a non-trapping one.
 * The differential corpus can only differ on rounding, denormals or flag
 * state if the shim sets the same image, so it does -- x86-64 only, since
 * this shim is also linked for riscv64 (FPCR there is untouched: the
 * emitted text asserts nothing about it, and the reference's prelude owns
 * the same pins on its own targets). Verified-only, like everything here:
 * a shipped prelude would set this before main, not in it. */
#if defined(__x86_64__)
# include <xmmintrin.h>
#endif

int main(void)
{
#if defined(__x86_64__)
    _mm_setcsr(0x1F80u);
#endif
    return (int)(exs_initium(g_christus) & 0xFFu);
}

/* ============================================================================
 * ADR 0027 -- Filum threading, atomics, mutex, and epoll/eventfd2 reactor
 * ============================================================================ */

typedef struct {
    unsigned char *f;
    uint64_t       id;
} ExsFilumHandle;
_Static_assert(sizeof(ExsFilumHandle) == 16, "shim: Filum handle size");

static unsigned char g_filum[8] = { 'F','I','L','U','M',0,0,1 };

static void exs_filum_ev_handle(unsigned char *ret, unsigned char *f, uint64_t id)
{
    ExsFilumHandle h;
    h.f = f;
    h.id = id;
    ret[0] = 0;
    memcpy(ret + 1, &h, sizeof h);
}

static void exs_filum_ev_u64(unsigned char *ret, uint64_t v)
{
    ret[0] = 0;
    memcpy(ret + 1, &v, sizeof v);
}

unsigned char *exsrt_christus_filum(unsigned char *m)
{
    (void)m;
    return g_filum;
}

/* ---- Operarius (pthread) ---- */
#define EXS_FILUM_MAX_THREADS 64
typedef uint64_t (*ExsWorkerFn)(unsigned char *, uint64_t);

typedef struct {
    _Atomic uint64_t gs;   /* (gen << 32) | state; 0=FREE, 1=RUNNING, 2=JOINING */
    pthread_t        pt;
    ExsWorkerFn      fn;
    unsigned char   *f;
    uint64_t         arg;
    uint64_t         res;
} ExsThreadSlot;

static ExsThreadSlot g_filum_threads[EXS_FILUM_MAX_THREADS];

static void *exs_thread_trampoline(void *p)
{
    ExsThreadSlot *s = (ExsThreadSlot *)p;
    s->res = s->fn(s->f, s->arg);
    return NULL;
}

void exsrt_operarius_parere(unsigned char *ret, unsigned char *f,
                            unsigned char *fn_ptr, uint64_t arg)
{
    ExsWorkerFn fn = (ExsWorkerFn)(uintptr_t)fn_ptr;
    if (!fn) { exs_adversum(ret, EINVAL); return; }
    for (uint32_t i = 0; i < EXS_FILUM_MAX_THREADS; i++) {
        uint64_t cur = atomic_load_explicit(&g_filum_threads[i].gs, memory_order_acquire);
        if ((cur & 0xFFFFFFFFu) != 0) continue;
        uint32_t gen = (uint32_t)(cur >> 32) + 1u;
        if (gen == 0) gen = 1u;
        uint64_t next = ((uint64_t)gen << 32) | 1u;
        if (!atomic_compare_exchange_strong_explicit(
                &g_filum_threads[i].gs, &cur, next,
                memory_order_acq_rel, memory_order_acquire))
            continue;
        g_filum_threads[i].fn = fn;
        g_filum_threads[i].f = f;
        g_filum_threads[i].arg = arg;
        g_filum_threads[i].res = 0;
        int rc = pthread_create(&g_filum_threads[i].pt, NULL,
                                exs_thread_trampoline, &g_filum_threads[i]);
        if (rc != 0) {
            atomic_store_explicit(&g_filum_threads[i].gs, ((uint64_t)gen << 32),
                                  memory_order_release);
            exs_adversum(ret, rc);
            return;
        }
        uint64_t handle = ((uint64_t)gen << 32) | (uint64_t)(i + 1u);
        exs_filum_ev_handle(ret, f, handle);
        return;
    }
    exs_adversum(ret, ENOMEM);
}

void exsrt_operarius_iunge(unsigned char *ret, unsigned char *op)
{
    ExsFilumHandle h;
    memcpy(&h, op, sizeof h);
    uint32_t idx1 = (uint32_t)(h.id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(h.id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_THREADS) {
        exs_adversum(ret, EINVAL);
        return;
    }
    ExsThreadSlot *s = &g_filum_threads[idx1 - 1u];
    uint64_t expected = ((uint64_t)gen << 32) | 1u;
    uint64_t joining = ((uint64_t)gen << 32) | 2u;
    if (!atomic_compare_exchange_strong_explicit(
            &s->gs, &expected, joining,
            memory_order_acq_rel, memory_order_acquire)) {
        exs_adversum(ret, EINVAL);
        return;
    }
    pthread_join(s->pt, NULL);
    uint64_t res = s->res;
    uint32_t ngen = gen + 1u;
    if (ngen == 0) ngen = 1u;
    atomic_store_explicit(&s->gs, ((uint64_t)ngen << 32), memory_order_release);
    exs_filum_ev_u64(ret, res);
}

/* ---- Atomicus (stdatomic.h) ---- */
#define EXS_FILUM_MAX_ATOMICS 64
typedef struct {
    _Atomic uint64_t gs;   /* (gen << 32) | state; 0=FREE, 1=LIVE, 2=CLOSING */
    _Atomic uint64_t val;
} ExsAtomicSlot;

static ExsAtomicSlot g_filum_atomics[EXS_FILUM_MAX_ATOMICS];

static ExsAtomicSlot *exs_atomic_slot(uint64_t id)
{
    uint32_t idx1 = (uint32_t)(id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_ATOMICS) return NULL;
    ExsAtomicSlot *s = &g_filum_atomics[idx1 - 1u];
    uint64_t cur = atomic_load_explicit(&s->gs, memory_order_acquire);
    if (cur != (((uint64_t)gen << 32) | 1u)) return NULL;
    return s;
}

void exsrt_atomicus_crea(unsigned char *ret, unsigned char *f, uint64_t init)
{
    for (uint32_t i = 0; i < EXS_FILUM_MAX_ATOMICS; i++) {
        uint64_t cur = atomic_load_explicit(&g_filum_atomics[i].gs, memory_order_acquire);
        if ((cur & 0xFFFFFFFFu) != 0) continue;
        uint32_t gen = (uint32_t)(cur >> 32) + 1u;
        if (gen == 0) gen = 1u;
        uint64_t next = ((uint64_t)gen << 32) | 1u;
        if (!atomic_compare_exchange_strong_explicit(
                &g_filum_atomics[i].gs, &cur, next,
                memory_order_acq_rel, memory_order_acquire))
            continue;
        atomic_store_explicit(&g_filum_atomics[i].val, init, memory_order_seq_cst);
        exs_filum_ev_handle(ret, f, ((uint64_t)gen << 32) | (uint64_t)(i + 1u));
        return;
    }
    exs_adversum(ret, ENOMEM);
}

uint64_t exsrt_atomicus_clavis(unsigned char *ap)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    return h.id;
}

void exsrt_atomicus_aperi(unsigned char *ret, unsigned char *f, uint64_t k)
{
    if (!exs_atomic_slot(k)) { exs_adversum(ret, EINVAL); return; }
    exs_filum_ev_handle(ret, f, k);
}

uint64_t exsrt_atomicus_lege(unsigned char *ap)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    ExsAtomicSlot *s = exs_atomic_slot(h.id);
    if (!s) return 0;
    return atomic_load_explicit(&s->val, memory_order_seq_cst);
}

void exsrt_atomicus_pone(unsigned char *ap, uint64_t v)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    ExsAtomicSlot *s = exs_atomic_slot(h.id);
    if (!s) return;
    atomic_store_explicit(&s->val, v, memory_order_seq_cst);
}

uint64_t exsrt_atomicus_adde(unsigned char *ap, uint64_t d)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    ExsAtomicSlot *s = exs_atomic_slot(h.id);
    if (!s) return 0;
    return atomic_fetch_add_explicit(&s->val, d, memory_order_seq_cst);
}

uint64_t exsrt_atomicus_commuta(unsigned char *ap, uint64_t expected, uint64_t desired)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    ExsAtomicSlot *s = exs_atomic_slot(h.id);
    if (!s) return 0;
    return atomic_compare_exchange_strong_explicit(
        &s->val, &expected, desired, memory_order_seq_cst, memory_order_seq_cst) ? 1u : 0u;
}

void exsrt_atomicus_libera(unsigned char *ap)
{
    ExsFilumHandle h;
    memcpy(&h, ap, sizeof h);
    uint32_t idx1 = (uint32_t)(h.id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(h.id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_ATOMICS) return;
    ExsAtomicSlot *s = &g_filum_atomics[idx1 - 1u];
    uint64_t expected = ((uint64_t)gen << 32) | 1u;
    uint64_t closing = ((uint64_t)gen << 32) | 2u;
    if (!atomic_compare_exchange_strong_explicit(
            &s->gs, &expected, closing, memory_order_acq_rel, memory_order_acquire))
        return;
    uint32_t ngen = gen + 1u;
    if (ngen == 0) ngen = 1u;
    atomic_store_explicit(&s->gs, ((uint64_t)ngen << 32), memory_order_release);
}

/* ---- Claustrum (pthread_mutex_t for TSan clarity + parity) ---- */
#define EXS_FILUM_MAX_CLAUSTRA 64
typedef struct {
    _Atomic uint64_t gs;
    pthread_mutex_t  mtx;
} ExsClaustrumSlot;

static ExsClaustrumSlot g_filum_claustra[EXS_FILUM_MAX_CLAUSTRA];

static ExsClaustrumSlot *exs_claustrum_slot(uint64_t id)
{
    uint32_t idx1 = (uint32_t)(id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_CLAUSTRA) return NULL;
    ExsClaustrumSlot *s = &g_filum_claustra[idx1 - 1u];
    uint64_t cur = atomic_load_explicit(&s->gs, memory_order_acquire);
    if (cur != (((uint64_t)gen << 32) | 1u)) return NULL;
    return s;
}

void exsrt_claustrum_crea(unsigned char *ret, unsigned char *f)
{
    for (uint32_t i = 0; i < EXS_FILUM_MAX_CLAUSTRA; i++) {
        uint64_t cur = atomic_load_explicit(&g_filum_claustra[i].gs, memory_order_acquire);
        if ((cur & 0xFFFFFFFFu) != 0) continue;
        uint32_t gen = (uint32_t)(cur >> 32) + 1u;
        if (gen == 0) gen = 1u;
        uint64_t next = ((uint64_t)gen << 32) | 1u;
        if (!atomic_compare_exchange_strong_explicit(
                &g_filum_claustra[i].gs, &cur, next,
                memory_order_acq_rel, memory_order_acquire))
            continue;
        pthread_mutex_init(&g_filum_claustra[i].mtx, NULL);
        exs_filum_ev_handle(ret, f, ((uint64_t)gen << 32) | (uint64_t)(i + 1u));
        return;
    }
    exs_adversum(ret, ENOMEM);
}

uint64_t exsrt_claustrum_clavis(unsigned char *cp)
{
    ExsFilumHandle h;
    memcpy(&h, cp, sizeof h);
    return h.id;
}

void exsrt_claustrum_aperi(unsigned char *ret, unsigned char *f, uint64_t k)
{
    if (!exs_claustrum_slot(k)) { exs_adversum(ret, EINVAL); return; }
    exs_filum_ev_handle(ret, f, k);
}

void exsrt_claustrum_obsera(unsigned char *cp)
{
    ExsFilumHandle h;
    memcpy(&h, cp, sizeof h);
    ExsClaustrumSlot *s = exs_claustrum_slot(h.id);
    if (!s) return;
    pthread_mutex_lock(&s->mtx);
}

void exsrt_claustrum_resera(unsigned char *cp)
{
    ExsFilumHandle h;
    memcpy(&h, cp, sizeof h);
    ExsClaustrumSlot *s = exs_claustrum_slot(h.id);
    if (!s) return;
    pthread_mutex_unlock(&s->mtx);
}

void exsrt_claustrum_libera(unsigned char *cp)
{
    ExsFilumHandle h;
    memcpy(&h, cp, sizeof h);
    uint32_t idx1 = (uint32_t)(h.id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(h.id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_CLAUSTRA) return;
    ExsClaustrumSlot *s = &g_filum_claustra[idx1 - 1u];
    uint64_t expected = ((uint64_t)gen << 32) | 1u;
    uint64_t closing = ((uint64_t)gen << 32) | 2u;
    if (!atomic_compare_exchange_strong_explicit(
            &s->gs, &expected, closing, memory_order_acq_rel, memory_order_acquire))
        return;
    pthread_mutex_destroy(&s->mtx);
    uint32_t ngen = gen + 1u;
    if (ngen == 0) ngen = 1u;
    atomic_store_explicit(&s->gs, ((uint64_t)ngen << 32), memory_order_release);
}

/* ---- Signum (eventfd2) ---- */
#define EXS_FILUM_MAX_SIGNA 64
typedef struct {
    _Atomic uint64_t gs;
    int              fd;
} ExsSignumSlot;

static ExsSignumSlot g_filum_signa[EXS_FILUM_MAX_SIGNA];

static ExsSignumSlot *exs_signum_slot(uint64_t id)
{
    uint32_t idx1 = (uint32_t)(id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_SIGNA) return NULL;
    ExsSignumSlot *s = &g_filum_signa[idx1 - 1u];
    uint64_t cur = atomic_load_explicit(&s->gs, memory_order_acquire);
    if (cur != (((uint64_t)gen << 32) | 1u)) return NULL;
    return s;
}

void exsrt_signum_crea(unsigned char *ret, unsigned char *f)
{
    for (uint32_t i = 0; i < EXS_FILUM_MAX_SIGNA; i++) {
        uint64_t cur = atomic_load_explicit(&g_filum_signa[i].gs, memory_order_acquire);
        if ((cur & 0xFFFFFFFFu) != 0) continue;
        uint32_t gen = (uint32_t)(cur >> 32) + 1u;
        if (gen == 0) gen = 1u;
        uint64_t next = ((uint64_t)gen << 32) | 1u;
        if (!atomic_compare_exchange_strong_explicit(
                &g_filum_signa[i].gs, &cur, next,
                memory_order_acq_rel, memory_order_acquire))
            continue;
        int fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
        if (fd < 0) {
            int e = errno;
            atomic_store_explicit(&g_filum_signa[i].gs, ((uint64_t)gen << 32),
                                  memory_order_release);
            exs_adversum(ret, e);
            return;
        }
        g_filum_signa[i].fd = fd;
        exs_filum_ev_handle(ret, f, ((uint64_t)gen << 32) | (uint64_t)(i + 1u));
        return;
    }
    exs_adversum(ret, ENOMEM);
}

uint64_t exsrt_signum_clavis(unsigned char *sp)
{
    ExsFilumHandle h;
    memcpy(&h, sp, sizeof h);
    return h.id;
}

void exsrt_signum_aperi(unsigned char *ret, unsigned char *f, uint64_t k)
{
    if (!exs_signum_slot(k)) { exs_adversum(ret, EINVAL); return; }
    exs_filum_ev_handle(ret, f, k);
}

void exsrt_signum_signa(unsigned char *ret, unsigned char *sp, uint64_t v)
{
    ExsFilumHandle h;
    memcpy(&h, sp, sizeof h);
    ExsSignumSlot *s = exs_signum_slot(h.id);
    if (!s) { exs_adversum(ret, EBADF); return; }
    for (;;) {
        ssize_t w = write(s->fd, &v, sizeof v);
        if (w < 0 && errno == EINTR) continue;
        if (w < 0) { exs_adversum(ret, errno); return; }
        exs_filum_ev_u64(ret, (uint64_t)w);
        return;
    }
}

void exsrt_signum_hauri(unsigned char *ret, unsigned char *sp)
{
    ExsFilumHandle h;
    memcpy(&h, sp, sizeof h);
    ExsSignumSlot *s = exs_signum_slot(h.id);
    if (!s) { exs_adversum(ret, EBADF); return; }
    uint64_t v = 0;
    for (;;) {
        ssize_t r = read(s->fd, &v, sizeof v);
        if (r < 0 && errno == EINTR) continue;
        if (r < 0 && errno == EAGAIN) { exs_filum_ev_u64(ret, 0); return; }
        if (r < 0) { exs_adversum(ret, errno); return; }
        exs_filum_ev_u64(ret, v);
        return;
    }
}

void exsrt_signum_claude(unsigned char *sp)
{
    ExsFilumHandle h;
    memcpy(&h, sp, sizeof h);
    uint32_t idx1 = (uint32_t)(h.id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(h.id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_SIGNA) return;
    ExsSignumSlot *s = &g_filum_signa[idx1 - 1u];
    uint64_t expected = ((uint64_t)gen << 32) | 1u;
    uint64_t closing = ((uint64_t)gen << 32) | 2u;
    if (!atomic_compare_exchange_strong_explicit(
            &s->gs, &expected, closing, memory_order_acq_rel, memory_order_acquire))
        return;
    int fd = s->fd;
    s->fd = -1;
    if (fd >= 0) close(fd);
    uint32_t ngen = gen + 1u;
    if (ngen == 0) ngen = 1u;
    atomic_store_explicit(&s->gs, ((uint64_t)ngen << 32), memory_order_release);
}

/* ---- Reactor (epoll) ---- */
#define EXS_FILUM_MAX_REACTORES 32
typedef struct {
    _Atomic uint64_t gs;
    int              epfd;
} ExsReactorSlot;

static ExsReactorSlot g_filum_reactores[EXS_FILUM_MAX_REACTORES];

static ExsReactorSlot *exs_reactor_slot(uint64_t id)
{
    uint32_t idx1 = (uint32_t)(id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_REACTORES) return NULL;
    ExsReactorSlot *s = &g_filum_reactores[idx1 - 1u];
    uint64_t cur = atomic_load_explicit(&s->gs, memory_order_acquire);
    if (cur != (((uint64_t)gen << 32) | 1u)) return NULL;
    return s;
}

void exsrt_reactor_crea(unsigned char *ret, unsigned char *f)
{
    for (uint32_t i = 0; i < EXS_FILUM_MAX_REACTORES; i++) {
        uint64_t cur = atomic_load_explicit(&g_filum_reactores[i].gs, memory_order_acquire);
        if ((cur & 0xFFFFFFFFu) != 0) continue;
        uint32_t gen = (uint32_t)(cur >> 32) + 1u;
        if (gen == 0) gen = 1u;
        uint64_t next = ((uint64_t)gen << 32) | 1u;
        if (!atomic_compare_exchange_strong_explicit(
                &g_filum_reactores[i].gs, &cur, next,
                memory_order_acq_rel, memory_order_acquire))
            continue;
        int epfd = epoll_create1(EPOLL_CLOEXEC);
        if (epfd < 0) {
            int e = errno;
            atomic_store_explicit(&g_filum_reactores[i].gs, ((uint64_t)gen << 32),
                                  memory_order_release);
            exs_adversum(ret, e);
            return;
        }
        g_filum_reactores[i].epfd = epfd;
        exs_filum_ev_handle(ret, f, ((uint64_t)gen << 32) | (uint64_t)(i + 1u));
        return;
    }
    exs_adversum(ret, ENOMEM);
}

void exsrt_reactor_inscribe(unsigned char *ret, unsigned char *rp,
                            unsigned char *sp, uint64_t tag)
{
    if (tag == 0) { exs_adversum(ret, EINVAL); return; }
    ExsFilumHandle rh, sh;
    memcpy(&rh, rp, sizeof rh);
    memcpy(&sh, sp, sizeof sh);
    ExsReactorSlot *r = exs_reactor_slot(rh.id);
    ExsSignumSlot *s = exs_signum_slot(sh.id);
    if (!r || !s) { exs_adversum(ret, EBADF); return; }
    struct epoll_event ev;
    memset(&ev, 0, sizeof ev);
    ev.events = EPOLLIN;
    ev.data.u64 = tag;
    if (epoll_ctl(r->epfd, EPOLL_CTL_ADD, s->fd, &ev) < 0) {
        exs_adversum(ret, errno);
        return;
    }
    exs_filum_ev_u64(ret, tag);
}

void exsrt_reactor_exime(unsigned char *ret, unsigned char *rp, unsigned char *sp)
{
    ExsFilumHandle rh, sh;
    memcpy(&rh, rp, sizeof rh);
    memcpy(&sh, sp, sizeof sh);
    ExsReactorSlot *r = exs_reactor_slot(rh.id);
    ExsSignumSlot *s = exs_signum_slot(sh.id);
    if (!r || !s) { exs_adversum(ret, EBADF); return; }
    if (epoll_ctl(r->epfd, EPOLL_CTL_DEL, s->fd, NULL) < 0) {
        exs_adversum(ret, errno);
        return;
    }
    exs_filum_ev_u64(ret, 1u);
}

void exsrt_reactor_expecta(unsigned char *ret, unsigned char *rp, uint64_t timeout_ms)
{
    ExsFilumHandle rh;
    memcpy(&rh, rp, sizeof rh);
    ExsReactorSlot *r = exs_reactor_slot(rh.id);
    if (!r) { exs_adversum(ret, EBADF); return; }
    int ms = (int)(int32_t)(uint32_t)timeout_ms;
    struct epoll_event ev;
    for (;;) {
        int n = epoll_wait(r->epfd, &ev, 1, ms);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) { exs_adversum(ret, errno); return; }
        if (n == 0) { exs_filum_ev_u64(ret, 0); return; }
        exs_filum_ev_u64(ret, ev.data.u64);
        return;
    }
}

void exsrt_reactor_claude(unsigned char *rp)
{
    ExsFilumHandle rh;
    memcpy(&rh, rp, sizeof rh);
    uint32_t idx1 = (uint32_t)(rh.id & 0xFFFFFFFFu);
    uint32_t gen = (uint32_t)(rh.id >> 32);
    if (gen == 0 || idx1 == 0 || idx1 > EXS_FILUM_MAX_REACTORES) return;
    ExsReactorSlot *r = &g_filum_reactores[idx1 - 1u];
    uint64_t expected = ((uint64_t)gen << 32) | 1u;
    uint64_t closing = ((uint64_t)gen << 32) | 2u;
    if (!atomic_compare_exchange_strong_explicit(
            &r->gs, &expected, closing, memory_order_acq_rel, memory_order_acquire))
        return;
    int epfd = r->epfd;
    r->epfd = -1;
    if (epfd >= 0) close(epfd);
    uint32_t ngen = gen + 1u;
    if (ngen == 0) ngen = 1u;
    atomic_store_explicit(&r->gs, ((uint64_t)ngen << 32), memory_order_release);
}

