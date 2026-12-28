#!/usr/bin/env python3
# tools/theca/inspect-imports.py -- audit a linked core WebAssembly module's
# Import Section (section id 2) against the "theca" host-import table and a
# capability grant. Mirrors the intent of tools/syscall-audit.sh --potestates:
# list what the module imports and check it against what is granted.
# SPDX-License-Identifier: GPL-3.0-or-later
# SPDX-FileCopyrightText: 2026 DeMoD LLC
#
# usage: inspect-imports.py [--concede ATOM[,ATOM...]] MODULE.wasm...
#
# Exit status: 0 if every module imports only functions from module "theca"
# that are in the table and whose atom is granted; 1 otherwise; 2 on usage
# or an unreadable/malformed file.
#
# This reads the binary only. It says nothing about whether the module runs.

import sys

# import name -> capability atom (docs/design/theca-sandbox-package-manager.md,
# Seat 2; tools/theca/rt/README.md).
TABLE = {
    "abortus": "core",
    "christus_ambitus": "Christus",
    "ambitus_scribe": "ambitus",
    "ambitus_lege": "ambitus",
}
DEFAULT_GRANT = ["core", "Christus", "ambitus"]
KINDS = {0: "func", 1: "table", 2: "memory", 3: "global", 4: "tag"}


class Malformed(Exception):
    pass


def uleb(b, i, end):
    r = s = 0
    while True:
        if i >= end:
            raise Malformed("truncated LEB128")
        x = b[i]
        i += 1
        r |= (x & 0x7F) << s
        s += 7
        if x < 0x80:
            return r, i
        if s > 35:
            raise Malformed("LEB128 too long")


def name(b, i, end):
    n, i = uleb(b, i, end)
    if i + n > end:
        raise Malformed("truncated name")
    return b[i:i + n].decode("utf-8", "replace"), i + n


def skip_limits(b, k, end):
    fl, k = uleb(b, k, end)
    _, k = uleb(b, k, end)
    if fl & 1:
        _, k = uleb(b, k, end)
    return k


def imports(path):
    with open(path, "rb") as f:
        b = f.read()
    if len(b) < 8 or b[:4] != b"\x00asm":
        raise Malformed("not a WebAssembly binary")
    if b[4:8] != b"\x01\x00\x00\x00":
        raise Malformed("unsupported binary version")
    out = []
    i = 8
    while i < len(b):
        sid = b[i]
        size, j = uleb(b, i + 1, len(b))
        end = j + size
        if end > len(b):
            raise Malformed("section overruns file")
        if sid == 2:
            cnt, k = uleb(b, j, end)
            for _ in range(cnt):
                mod, k = name(b, k, end)
                nm, k = name(b, k, end)
                if k >= end:
                    raise Malformed("truncated import")
                kind = b[k]
                k += 1
                if kind == 0:
                    _, k = uleb(b, k, end)
                elif kind == 1:
                    k += 1
                    k = skip_limits(b, k, end)
                elif kind == 2:
                    k = skip_limits(b, k, end)
                elif kind == 3:
                    k += 2
                elif kind == 4:
                    k += 1
                    _, k = uleb(b, k, end)
                else:
                    raise Malformed("unknown import kind %d" % kind)
                out.append((mod, nm, KINDS[kind]))
        i = end
    return out


def main(argv):
    grant = list(DEFAULT_GRANT)
    files = []
    a = 0
    while a < len(argv):
        if argv[a] == "--concede":
            if a + 1 >= len(argv):
                print("inspect-imports: --concede needs a value", file=sys.stderr)
                return 2
            grant = [g for g in argv[a + 1].split(",") if g]
            a += 2
        elif argv[a].startswith("--concede="):
            grant = [g for g in argv[a][len("--concede="):].split(",") if g]
            a += 1
        elif argv[a] in ("-h", "--help"):
            print(__doc__ or "usage: inspect-imports.py [--concede ATOM[,ATOM...]] MODULE.wasm...")
            return 0
        else:
            files.append(argv[a])
            a += 1
    if not files:
        print("usage: inspect-imports.py [--concede ATOM[,ATOM...]] MODULE.wasm...", file=sys.stderr)
        return 2
    bad = 0
    for path in files:
        try:
            imps = imports(path)
        except (OSError, Malformed) as e:
            print("%s: ERROR %s" % (path, e))
            bad = max(bad, 2)
            continue
        problems = []
        shown = []
        for mod, nm, kind in imps:
            atom = TABLE.get(nm) if mod == "theca" else None
            shown.append("%s.%s:%s%s" % (mod, nm, kind, "" if atom is None else "[" + atom + "]"))
            if mod != "theca":
                problems.append("import %s.%s is not from module \"theca\"" % (mod, nm))
            elif kind != "func":
                problems.append("import theca.%s is a %s, not a function" % (nm, kind))
            elif atom is None:
                problems.append("import theca.%s is not in the host-import table" % nm)
            elif atom not in grant:
                problems.append("import theca.%s needs atom %s, which is not granted" % (nm, atom))
        verdict = "PASS" if not problems else "FAIL"
        print("%s: %s imports=[%s] concede=[%s]" % (path, verdict, " ".join(shown), ",".join(grant)))
        for p in problems:
            print("  %s" % p)
        if problems and bad == 0:
            bad = 1
    return bad


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
