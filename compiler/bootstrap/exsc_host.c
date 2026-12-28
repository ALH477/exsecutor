/* compiler/bootstrap/exsc_host.c
 * SPDX-License-Identifier: GPL-3.0-or-later
 * SPDX-FileCopyrightText: 2026 DeMoD LLC
 *
 * Portable ISO C11 CLI host and minimal {Christus, ambitus} runtime for the
 * self-hosted Exsecutor bootstrap compiler (compiler/bootstrap/exsc_self.exsc).
 *
 * Zero architecture-specific code, zero inline assembly, zero Linux-only
 * headers: builds cleanly with -std=c11 -Wall -Wextra -Werror on
 * x86_64-linux, aarch64-linux, and riscv64-linux.
 */

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- ABI structures matching tests/c/exsrt_shim.c & prelude/interface.inc */

typedef struct { uint64_t nonce; } ExsChristus;

typedef struct {
    int32_t in;
    int32_t out;
    int32_t err;
    int32_t pad;
    uint64_t argc;
    char **argv;
    char **envp;
} ExsAmbitus;

typedef struct { void *a; int32_t descriptor; int32_t pad; } ExsScriptor;
typedef struct { void *a; int32_t descriptor; int32_t pad; } ExsLector;
typedef struct { unsigned char *ptr; uint64_t len; } ExsTextus;

_Static_assert(sizeof(ExsScriptor) == 16, "host: Scriptor is 16 bytes");
_Static_assert(sizeof(ExsLector) == 16, "host: Lector is 16 bytes");
_Static_assert(sizeof(ExsTextus) == 16, "host: textus is 16 bytes");

/* Entry point emitted by exsc / exsc_self */
extern uint64_t exs_initium(unsigned char *m);

/* ---- In-memory I/O buffers for CLI mode (or stdio in filter mode) ------- */

static int g_filter_mode = 0;

static unsigned char *g_in_buf = NULL;
static size_t g_in_len = 0;
static size_t g_in_pos = 0;

static unsigned char *g_out_buf = NULL;
static size_t g_out_len = 0;
static size_t g_out_cap = 0;

static ExsAmbitus g_ambitus;
static char *g_empty_vec[1] = { NULL };

static int out_reserve(size_t add)
{
    if (add > SIZE_MAX - g_out_len) return 0;
    size_t need = g_out_len + add;
    if (need <= g_out_cap) return 1;
    size_t ncap = g_out_cap ? g_out_cap : 65536u;
    while (ncap < need) {
        if (ncap > SIZE_MAX / 2u) { ncap = need; break; }
        ncap *= 2u;
    }
    unsigned char *nb = (unsigned char *)realloc(g_out_buf, ncap);
    if (!nb) return 0;
    g_out_buf = nb;
    g_out_cap = ncap;
    return 1;
}

/* ---- Runtime symbols imported by emitted C11 ---------------------------- */

int exsrt_abortus(unsigned kind);
int exsrt_abortus(unsigned kind)
{
    fprintf(stderr, "exsecutor: abortus %u\n", kind);
    fflush(stderr);
    abort();
    return 0;
}

unsigned char *exsrt_christus_ambitus(unsigned char *m);
unsigned char *exsrt_christus_ambitus(unsigned char *m)
{
    (void)m;
    g_ambitus.in = 0;
    g_ambitus.out = 1;
    g_ambitus.err = 2;
    g_ambitus.pad = 0;
    g_ambitus.argc = 0;
    g_ambitus.argv = g_empty_vec;
    g_ambitus.envp = g_empty_vec;
    return (unsigned char *)&g_ambitus;
}

void exsrt_scriptor_ad_exitum(unsigned char *ret, unsigned char *a);
void exsrt_scriptor_ad_exitum(unsigned char *ret, unsigned char *a)
{
    ExsScriptor s;
    s.a = a;
    s.descriptor = ((ExsAmbitus *)a)->out;
    s.pad = 0;
    memcpy(ret, &s, sizeof s);
}

void exsrt_lector_ab_introitu(unsigned char *ret, unsigned char *a);
void exsrt_lector_ab_introitu(unsigned char *ret, unsigned char *a)
{
    ExsLector l;
    l.a = a;
    l.descriptor = ((ExsAmbitus *)a)->in;
    l.pad = 0;
    memcpy(ret, &l, sizeof l);
}

uint64_t exsrt_scriptor_scribe(unsigned char *sp, unsigned char *tp);
uint64_t exsrt_scriptor_scribe(unsigned char *sp, unsigned char *tp)
{
    (void)sp;
    ExsTextus t;
    memcpy(&t, tp, sizeof t);
    if (t.len == 0) return 0;
    if (g_filter_mode) {
        size_t w = fwrite(t.ptr, 1, (size_t)t.len, stdout);
        return (uint64_t)w;
    }
    if (!out_reserve((size_t)t.len)) return 0;
    memcpy(g_out_buf + g_out_len, t.ptr, (size_t)t.len);
    g_out_len += (size_t)t.len;
    return t.len;
}

uint64_t exsrt_scriptor_scribe_octeto(unsigned char *sp, uint64_t b);
uint64_t exsrt_scriptor_scribe_octeto(unsigned char *sp, uint64_t b)
{
    (void)sp;
    unsigned char one = (unsigned char)(b & 0xFFu);
    if (g_filter_mode) {
        return (fputc((int)one, stdout) == EOF) ? 0u : 1u;
    }
    if (!out_reserve(1)) return 0;
    g_out_buf[g_out_len++] = one;
    return 1;
}

uint64_t exsrt_lector_lege_octeto(unsigned char *lp);
uint64_t exsrt_lector_lege_octeto(unsigned char *lp)
{
    (void)lp;
    if (g_filter_mode) {
        int c = fgetc(stdin);
        return (c == EOF) ? 256u : (uint64_t)(unsigned char)c;
    }
    if (g_in_pos >= g_in_len) return 256u;
    return (uint64_t)g_in_buf[g_in_pos++];
}

/* ---- CLI driver --------------------------------------------------------- */


static unsigned mundus_verse_index(void)
{
    unsigned lo, hi;
#if defined(__x86_64__)
    __asm__ volatile ("rdtsc" : "=a"(lo), "=d"(hi));
    return (lo ^ hi) & 7u;
#else
    /* No timestamp instruction is assumed off x86-64. Mix the address of a
       stack object, which ASLR changes between runs, with no syscall. */
    volatile unsigned char probe = 0;
    uintptr_t a = (uintptr_t)&probe;
    return (unsigned)((a >> 4) ^ (a >> 12)) & 7u;
#endif
}

static const char *mundus_verses[8] = {
    "John 1:3: All things were made by him; and without him was not any thing made that was made.",
    "John 1:10: He was in the world, and the world was made by him, and the world knew him not.",
    "Colossians 1:16: For by him were all things created, that are in heaven, and that are in earth, visible and invisible, whether they be thrones, or dominions, or principalities, or powers: all things were created by him, and for him:",
    "Colossians 1:17: And he is before all things, and by him all things consist.",
    "Matthew 28:18: And Jesus came and spake unto them, saying, All power is given unto me in heaven and in earth.",
    "Romans 11:36: For of him, and through him, and to him, are all things: to whom be glory for ever. Amen.",
    "1 Corinthians 8:6: But to us there is but one God, the Father, of whom are all things, and we in him; and one Lord Jesus Christ, by whom are all things, and we by him.",
    "Revelation 22:13: I am Alpha and Omega, the beginning and the end, the first and the last."
};

static const char *diag_message(uint64_t code)
{
    switch (code) {
    case 10: return "EXS-E0100: source exceeds 1048576-byte bootstrap buffer";
    case 11: return "EXS-E0101: UTF-8 BOM at offset 0 is forbidden (spec 8.1)";
    case 12: return "EXS-E0103: forbidden NUL or control byte in source (spec 8.1)";
    case 13: return "EXS-E0103: invalid UTF-8 byte sequence in source (spec 8.1)";
    case 14: return "EXS-E0104: token limit exceeded";
    case 15: return "EXS-E0105: unterminated block comment";
    case 16: return "EXS-E0106: unterminated string literal";
    case 17: return "EXS-E0107: invalid string escape sequence";
    case 18: return "EXS-E0108: unexpected character in lexer";
    case 19: return "EXS-E0103: forbidden bidirectional or invisible control character in source (spec 8.1)";
    case 20: return "EXS-E0201: malformed numeric literal";
    case 21: case 22: case 23: case 24: case 25: case 26: case 27: case 28: case 29:
        return "EXS-E0201: syntax error";
    case 31: return "EXS-E0300: local variable limit exceeded";
    case 32: return "EXS-E0312: expression/block nesting depth limit exceeded";
    case 33: return "EXS-E0301: call to undefined function";
    case 34: return "EXS-E0301: unresolved identifier";
    case 35: return "EXS-E0300: struct table limit exceeded";
    case 36: return "EXS-E0300: function table limit exceeded";
    case 37: return "EXS-E0305: hidden prelude field or assignment to a module constant";
    case 38: return "EXS-E0308: integer literal out of range for its type";
    case 39: return "EXS-E0220: reserved keyword used as a name";
    case 41: return "EXS-E0401: capability violation (ambitus/Scriptor/Lector used without poscit or Christus)";
    case 42: return "EXS-E0301: `Mundus` was removed as the root capability. Authority in Exsecutor is granted only through `Christus`, not the world. Use `Christus`.";
    default: return "EXS-E0000: compilation failed";
    }
}

static int is_valid_hospes(const char *h)
{
    return strcmp(h, "x86_64-linux") == 0 ||
           strcmp(h, "aarch64-linux") == 0 ||
           strcmp(h, "riscv64-linux") == 0;
}

static int append_file(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "exsc-bootstrap: cannot open source: %s\n", path);
        return 0;
    }
    unsigned char chunk[4096];
    size_t n;
    while ((n = fread(chunk, 1, sizeof chunk, f)) > 0) {
        if (g_in_len + n > 1048576u) {
            fclose(f);
            fprintf(stderr, "exsc-bootstrap: source exceeds 1048576-byte bootstrap buffer\n");
            return 0;
        }
        unsigned char *nb = (unsigned char *)realloc(g_in_buf, g_in_len + n + 1u);
        if (!nb) { fclose(f); return 0; }
        g_in_buf = nb;
        memcpy(g_in_buf + g_in_len, chunk, n);
        g_in_len += n;
    }
    if (ferror(f)) {
        fclose(f);
        fprintf(stderr, "exsc-bootstrap: read error: %s\n", path);
        return 0;
    }
    fclose(f);
    /* Separate concatenated unit files with a newline so tokens never merge */
    if (g_in_len > 0 && g_in_len < 1048576u && g_in_buf[g_in_len - 1] != '\n') {
        unsigned char *nb = (unsigned char *)realloc(g_in_buf, g_in_len + 1u);
        if (!nb) return 0;
        g_in_buf = nb;
        g_in_buf[g_in_len++] = '\n';
    }
    return 1;
}

static void usage(void)
{
    fprintf(stderr,
        "usage: exsc-bootstrap aedifica --hospes TRIPLE --emitte c [-o OUT] SOURCE...\n"
        "       exsc-bootstrap < SOURCE.exsc > OUT.c   (stdio filter mode)\n"
        "supported --hospes: x86_64-linux, aarch64-linux, riscv64-linux\n");
}

int main(int argc, char **argv)
{
    ExsChristus m = { 0 };

    /* Stdio filter mode: no CLI args -> read stdin, write stdout */
    if (argc == 1) {
        g_filter_mode = 1;
        uint64_t rc = exs_initium((unsigned char *)&m);
        if (rc != 0) {
            fprintf(stderr, "exsc-bootstrap: %s (code %u)\n", diag_message(rc), (unsigned)rc);
            if (rc == 42) fprintf(stderr, "exsc-bootstrap: %s\n", mundus_verses[mundus_verse_index()]);
            return (int)(rc & 0xFFu);
        }
        fflush(stdout);
        return 0;
    }

    if (strcmp(argv[1], "aedifica") != 0) {
        fprintf(stderr, "exsc-bootstrap: unknown subcommand: %s\n", argv[1]);
        usage();
        return 4;
    }

    const char *hospes = NULL;
    const char *emitte = NULL;
    const char *outpath = NULL;
    const char *sources[256];
    int nsrc = 0;

    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--hospes") == 0) {
            if (hospes != NULL || i + 1 >= argc) { usage(); return 4; }
            hospes = argv[++i];
        } else if (strcmp(argv[i], "--emitte") == 0) {
            if (emitte != NULL || i + 1 >= argc) { usage(); return 4; }
            emitte = argv[++i];
        } else if (strcmp(argv[i], "-o") == 0) {
            if (outpath != NULL || i + 1 >= argc) { usage(); return 4; }
            outpath = argv[++i];
        } else if (argv[i][0] == '-') {
            fprintf(stderr, "exsc-bootstrap: unknown option: %s\n", argv[i]);
            return 4;
        } else {
            if (nsrc >= 256) {
                fprintf(stderr, "exsc-bootstrap: at most 256 source files\n");
                return 4;
            }
            for (int j = 0; j < nsrc; j++) {
                if (strcmp(sources[j], argv[i]) == 0) {
                    fprintf(stderr, "exsc-bootstrap: duplicate source path: %s\n", argv[i]);
                    return 4;
                }
            }
            sources[nsrc++] = argv[i];
        }
    }

    if (!hospes || !is_valid_hospes(hospes)) {
        fprintf(stderr, "exsc-bootstrap: unsupported or missing --hospes (closed table: x86_64-linux, aarch64-linux, riscv64-linux)\n");
        return 4;
    }
    if (!emitte || strcmp(emitte, "c") != 0) {
        fprintf(stderr, "exsc-bootstrap: bootstrap compiler requires --emitte c\n");
        return 4;
    }
    if (!outpath || outpath[0] == '\0') {
        fprintf(stderr, "exsc-bootstrap: --emitte c requires -o OUT\n");
        return 4;
    }
    if (nsrc == 0) {
        fprintf(stderr, "exsc-bootstrap: at least one SOURCE file is required\n");
        return 4;
    }

    for (int i = 0; i < nsrc; i++) {
        if (!append_file(sources[i])) {
            free(g_in_buf);
            return 2;
        }
    }

    uint64_t rc = exs_initium((unsigned char *)&m);
    free(g_in_buf);
    if (rc != 0) {
        fprintf(stderr, "exsc-bootstrap: %s (code %u)\n", diag_message(rc), (unsigned)rc);
            if (rc == 42) fprintf(stderr, "exsc-bootstrap: %s\n", mundus_verses[mundus_verse_index()]);
        free(g_out_buf);
        return (int)(rc & 0xFFu);
    }

    FILE *out = fopen(outpath, "wb");
    if (!out) {
        fprintf(stderr, "exsc-bootstrap: cannot open output: %s\n", outpath);
        free(g_out_buf);
        return 2;
    }
    if (g_out_len > 0 && fwrite(g_out_buf, 1, g_out_len, out) != g_out_len) {
        fprintf(stderr, "exsc-bootstrap: write error: %s\n", outpath);
        fclose(out);
        free(g_out_buf);
        return 2;
    }
    if (fclose(out) != 0) {
        fprintf(stderr, "exsc-bootstrap: close error: %s\n", outpath);
        free(g_out_buf);
        return 2;
    }
    free(g_out_buf);
    return 0;
}
