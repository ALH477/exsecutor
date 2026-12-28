#!/usr/bin/env python3
# tools/penus/penus.py
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 DeMoD LLC.
"""penus -- prototype of Exsecutor's primary static package manager.

Zero dependencies: Python 3 standard library only.  penus never opens a
network connection; every dependency source is a local path (a directory, a
local git repository, or a local tarball), so fetching and verifying are
split by construction and `penus verify --offline` is the normal case.

Subcommands:
  penus hash <dir>                 canonical NAR-style sha256-<hex> tree hash
  penus lock <dir>                 write <dir>/ego.clausum
  penus verify [--offline] <dir>   re-check <dir>/ego.clausum (no network)
  penus audit <dir>                capability ceiling + hash audit, fail closed
  penus nix-fod <ego.clausum>      Nix attrset pinning each dependency
  penus aedifica DIR [--hospes TARGET] [--emitte {elf,c}] [-o OUT]
                 [--exsc PATH] [--offline]
                                   verify, audit, then build with exsc

Exit status: 0 ok, 1 refused (audit/verify failure, malformed input),
2 usage error.
"""

import hashlib
import io
import os
import re
import stat
import subprocess
import sys
import tarfile
import tempfile

# The 13 capability atoms, in ordinal order, from
# compiler/x86_64/ast/kinds.inc (ast_cap_names): spec section 4.6 plus
# nucleus and guardia (ADR 0021).
CAP_ATOMS = (
    "Christus", "alloc", "sermo", "horologium", "archivum", "rete",
    "fortuna", "ambitus", "Filum", "machina", "Crudum", "nucleus", "guardia",
)
CAP_SET = frozenset(CAP_ATOMS)
CRUDUM = "Crudum"

MANIFEST = "ego.exsc"
LOCKFILE = "ego.clausum"
SOURCES = "penus.fontes"
LOCK_HEADER = "penus-clausum 1"

HASH_RE = re.compile(r"\Asha256-[0-9a-fA-F]+\Z")
FULL_HASH_RE = re.compile(r"\Asha256-[0-9a-f]{64}\Z")
REV_RE = re.compile(r"\A[0-9a-f]{40}([0-9a-f]{24})?\Z")


class PenusError(Exception):
    """A refusal.  Every refusal exits 1 (fail closed)."""


# --------------------------------------------------------------------------
# 1. Canonical tree hashing
# --------------------------------------------------------------------------
#
# Stream format (hashed with SHA-256):
#   "penus-tree-v1\0"
#   node(root)
# node(dir)  = "D" mode "\0" count "\0" ( name "\0" node(child) )*
#              entries sorted by the UTF-8 bytes of name
# node(file) = "F" mode "\0" length "\0" content
# mode is the permission bits (st_mode & 0o7777) in octal; count and length
# are decimal.  ego.clausum and .git entries are left out (the lockfile is
# written after hashing; .git is repository metadata, not source).

TREE_MAGIC = b"penus-tree-v1\0"
EXCLUDED_NAMES = frozenset({LOCKFILE, ".git"})


def _utf8_name(name, where):
    try:
        return name.encode("utf-8")
    except UnicodeEncodeError:
        raise PenusError("non-UTF-8 path name in %s: %r" % (where, name))


def _check_component(name):
    if name in ("", ".", "..") or "/" in name or "\0" in name:
        raise PenusError("path traversal component rejected: %r" % (name,))


def _hash_node(h, path, st, display):
    mode = stat.S_IMODE(st.st_mode)
    if stat.S_ISLNK(st.st_mode):
        raise PenusError("symlink rejected: %s" % display)
    if stat.S_ISDIR(st.st_mode):
        entries = []
        with os.scandir(path) as it:
            for e in it:
                if e.name in EXCLUDED_NAMES:
                    continue
                _check_component(e.name)
                key = _utf8_name(e.name, display)
                entries.append((key, e.name))
        entries.sort(key=lambda t: t[0])
        h.update(b"D" + oct(mode)[2:].encode("ascii") + b"\0")
        h.update(str(len(entries)).encode("ascii") + b"\0")
        for key, name in entries:
            child = os.path.join(path, name)
            cst = os.lstat(child)
            h.update(key + b"\0")
            _hash_node(h, child, cst, display + "/" + name)
        return
    if stat.S_ISREG(st.st_mode):
        h.update(b"F" + oct(mode)[2:].encode("ascii") + b"\0")
        h.update(str(st.st_size).encode("ascii") + b"\0")
        flags = os.O_RDONLY | getattr(os, "O_NOFOLLOW", 0)
        fd = os.open(path, flags)
        try:
            fst = os.fstat(fd)
            if not stat.S_ISREG(fst.st_mode) or fst.st_size != st.st_size:
                raise PenusError("file changed while hashing: %s" % display)
            remaining = st.st_size
            while remaining > 0:
                chunk = os.read(fd, min(1 << 20, remaining))
                if not chunk:
                    raise PenusError("file shrank while hashing: %s" % display)
                h.update(chunk)
                remaining -= len(chunk)
        finally:
            os.close(fd)
        return
    raise PenusError("not a regular file or directory: %s" % display)


def tree_hash(path):
    """Return 'sha256-<64 hex>' for the directory tree at path."""
    try:
        st = os.lstat(path)
    except OSError as exc:
        raise PenusError("cannot stat %s: %s" % (path, exc.strerror))
    if stat.S_ISLNK(st.st_mode):
        raise PenusError("symlink rejected: %s" % path)
    if not stat.S_ISDIR(st.st_mode):
        raise PenusError("not a directory: %s" % path)
    h = hashlib.sha256()
    h.update(TREE_MAGIC)
    _hash_node(h, path, st, os.path.basename(os.path.normpath(path)) or path)
    return "sha256-" + h.hexdigest()


def file_hash(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return "sha256-" + h.hexdigest()


# --------------------------------------------------------------------------
# Lexer shared by ego.exsc and the .exsc capability scan
# --------------------------------------------------------------------------

class Tok:
    __slots__ = ("kind", "text", "line")

    def __init__(self, kind, text, line):
        self.kind = kind
        self.text = text
        self.line = line

    def __repr__(self):
        return "Tok(%s,%r,%d)" % (self.kind, self.text, self.line)


def _is_ident_start(c):
    return c == "_" or c.isalpha()


def _is_ident_cont(c):
    return c == "_" or c.isalnum()


def tokenize(src, what):
    """Tokenize Exsecutor source text, dropping // comments (spec section 8.4).

    kinds: ident, string, hash, number, punct, eof.
    """
    toks = []
    i = 0
    n = len(src)
    line = 1
    while i < n:
        c = src[i]
        if c == "\n":
            line += 1
            i += 1
            continue
        if c.isspace():
            i += 1
            continue
        if src.startswith("//", i):
            j = src.find("\n", i)
            i = n if j < 0 else j
            continue
        if c == '"':
            j = i + 1
            buf = []
            while True:
                if j >= n:
                    raise PenusError("%s:%d: unterminated string literal" % (what, line))
                d = src[j]
                if d == "\\":
                    if j + 1 >= n:
                        raise PenusError("%s:%d: unterminated string literal" % (what, line))
                    buf.append(src[j:j + 2])
                    if src[j + 1] == "\n":
                        line += 1
                    j += 2
                    continue
                if d == '"':
                    j += 1
                    break
                if d == "\n":
                    line += 1
                buf.append(d)
                j += 1
            toks.append(Tok("string", "".join(buf), line))
            i = j
            continue
        if _is_ident_start(c):
            j = i + 1
            while j < n and _is_ident_cont(src[j]):
                j += 1
            word = src[i:j]
            if word == "sha256" and j < n and src[j] == "-":
                k = j + 1
                while k < n and (src[k].isalnum() or src[k] == "_"):
                    k += 1
                word = src[i:k]
                if not HASH_RE.match(word):
                    raise PenusError("%s:%d: malformed hash token %r" % (what, line, word))
                toks.append(Tok("hash", word.lower(), line))
                i = k
                continue
            toks.append(Tok("ident", word, line))
            i = j
            continue
        if c.isdigit():
            j = i + 1
            while j < n and (src[j].isalnum() or src[j] in "._"):
                j += 1
            toks.append(Tok("number", src[i:j], line))
            i = j
            continue
        if src.startswith("->", i):
            toks.append(Tok("punct", "->", line))
            i += 2
            continue
        toks.append(Tok("punct", c, line))
        i += 1
    toks.append(Tok("eof", "", line))
    return toks


def read_text(path):
    try:
        with open(path, "rb") as f:
            data = f.read()
    except OSError as exc:
        raise PenusError("cannot read %s: %s" % (path, exc.strerror))
    try:
        return data.decode("utf-8")
    except UnicodeDecodeError:
        raise PenusError("%s is not UTF-8" % path)


# --------------------------------------------------------------------------
# 2a. ego.exsc manifest (spec section 10.1)
# --------------------------------------------------------------------------

EGO_ENTRIES = ("versio", "licentia", "fontes", "hospites", "acceleratores",
               "exitus", "potestates", "numeri", "publica")


def _read_path(toks, i, what):
    """Path ::= IDENT ('.' IDENT)*  -- returns (dotted, next_index)."""
    if toks[i].kind != "ident":
        raise PenusError("%s:%d: expected a path, found %r" % (what, toks[i].line, toks[i].text))
    parts = [toks[i].text]
    i += 1
    while toks[i].kind == "punct" and toks[i].text == "." and toks[i + 1].kind == "ident":
        parts.append(toks[i + 1].text)
        i += 2
    return ".".join(parts), i


def _expect(toks, i, text, what):
    t = toks[i]
    if not (t.kind == "punct" and t.text == text):
        raise PenusError("%s:%d: expected %r, found %r" % (what, t.line, text, t.text))
    return i + 1


def _is_close(t, ch):
    return t.kind == "punct" and t.text == ch


class Manifest:
    def __init__(self):
        self.name = None
        self.versio = None
        self.licentia = None
        self.fontes = {}        # name -> hash or None
        self.potestates = None  # list, or None if the entry is absent
        self.hospites = []
        self.entries = []


def parse_manifest(text, what=MANIFEST):
    toks = tokenize(text, what)
    if not (toks[0].kind == "ident" and toks[0].text == "ego"):
        raise PenusError("%s:1: expected 'ego' at the start of the manifest" % what)
    m = Manifest()
    m.name, i = _read_path(toks, 1, what)
    i = _expect(toks, i, "{", what)
    seen = set()
    while not _is_close(toks[i], "}"):
        t = toks[i]
        if t.kind == "eof":
            raise PenusError("%s:%d: unexpected end of file, expected '}'" % (what, t.line))
        if t.kind != "ident" or t.text not in EGO_ENTRIES:
            raise PenusError("%s:%d: unknown ego entry %r" % (what, t.line, t.text))
        kind = t.text
        if kind != "publica" and kind in seen:
            raise PenusError("%s:%d: duplicate ego entry %r" % (what, t.line, kind))
        seen.add(kind)
        m.entries.append(kind)
        i += 1
        if kind in ("versio", "licentia"):
            if toks[i].kind != "string":
                raise PenusError("%s:%d: %s takes a string" % (what, toks[i].line, kind))
            setattr(m, kind, toks[i].text)
            i += 1
        elif kind == "fontes":
            i = _expect(toks, i, "{", what)
            while not _is_close(toks[i], "}"):
                if toks[i].kind == "eof":
                    raise PenusError("%s:%d: unterminated fontes block" % (what, toks[i].line))
                name, i = _read_path(toks, i, what)
                h = None
                if toks[i].kind == "hash":
                    h = toks[i].text
                    i += 1
                if name in m.fontes:
                    raise PenusError("%s:%d: duplicate fons %r" % (what, toks[i].line, name))
                m.fontes[name] = h
                if _is_close(toks[i], ","):
                    i += 1
            i += 1
        elif kind == "potestates":
            i = _expect(toks, i, "{", what)
            caps = []
            while not _is_close(toks[i], "}"):
                if toks[i].kind != "ident":
                    raise PenusError("%s:%d: expected a capability atom in potestates, found %r"
                                     % (what, toks[i].line, toks[i].text))
                if toks[i].text not in CAP_SET:
                    raise PenusError("%s:%d: unknown capability atom %r" % (what, toks[i].line, toks[i].text))
                caps.append(toks[i].text)
                i += 1
                if _is_close(toks[i], ","):
                    i += 1
            m.potestates = caps
            i += 1
        elif kind in ("hospites", "acceleratores", "exitus"):
            i = _expect(toks, i, "[", what)
            while not _is_close(toks[i], "]"):
                if toks[i].kind == "eof":
                    raise PenusError("%s:%d: unterminated %s list" % (what, toks[i].line, kind))
                if kind == "hospites" and toks[i].kind == "ident":
                    name = toks[i].text
                    i += 1
                    # Target ::= IDENT ('-' IDENT)*
                    while _is_close(toks[i], "-") and toks[i + 1].kind == "ident":
                        name += "-" + toks[i + 1].text
                        i += 2
                    m.hospites.append(name)
                    continue
                i += 1
            i += 1
        elif kind == "numeri":
            i = _expect(toks, i, "{", what)
            while not _is_close(toks[i], "}"):
                if toks[i].kind == "eof":
                    raise PenusError("%s:%d: unterminated numeri block" % (what, toks[i].line))
                i += 1
            i += 1
        elif kind == "publica":
            # publica <kind> <signature>: consume up to the next entry
            # keyword at bracket depth 0, or the ego block's closing brace.
            depth = 0
            start = i
            while True:
                t = toks[i]
                if t.kind == "eof":
                    raise PenusError("%s:%d: unexpected end of file in publica" % (what, t.line))
                if depth == 0 and _is_close(t, "}"):
                    break
                if depth == 0 and i > start and t.kind == "ident" and t.text in EGO_ENTRIES:
                    break
                if t.kind == "punct" and t.text in ("{", "(", "["):
                    depth += 1
                elif t.kind == "punct" and t.text in ("}", ")", "]"):
                    depth -= 1
                    if depth < 0:
                        break
                i += 1
    i += 1
    if toks[i].kind != "eof":
        raise PenusError("%s:%d: trailing tokens after the ego block" % (what, toks[i].line))
    return m


def load_manifest(pkg_dir):
    p = os.path.join(pkg_dir, MANIFEST)
    if os.path.islink(p):
        raise PenusError("symlink rejected: %s" % p)
    if not os.path.isfile(p):
        raise PenusError("%s: no %s manifest" % (pkg_dir, MANIFEST))
    return parse_manifest(read_text(p), p)


# --------------------------------------------------------------------------
# 2b. penus.fontes -- where each exact-pinned dependency comes from
# --------------------------------------------------------------------------
#
# One entry per line:   <name> <local|git|tarball> "<location>" ["<pin>"]
# local:   location is a directory; optional pin is its tree hash
# git:     location is a local git repository; pin is a full commit id
# tarball: location is a local .tar (optionally compressed); optional pin
#          is the archive's sha256
# A dependency named in ego.exsc fontes with no penus.fontes line is a
# local directory named <name> beside the package.

class Source:
    def __init__(self, name, kind, location, pin):
        self.name = name
        self.kind = kind
        self.location = location
        self.pin = pin


def _split_quoted(line):
    out = []
    i = 0
    n = len(line)
    while i < n:
        while i < n and line[i] in " \t":
            i += 1
        if i >= n:
            break
        if line[i] == '"':
            j = line.find('"', i + 1)
            if j < 0:
                raise PenusError("unterminated quoted string")
            out.append(line[i + 1:j])
            i = j + 1
            if i < n and line[i] not in " \t":
                raise PenusError("missing space after quoted string")
        else:
            j = i
            while j < n and line[j] not in " \t":
                j += 1
            out.append(line[i:j])
            i = j
    return out


def load_sources(pkg_dir):
    p = os.path.join(pkg_dir, SOURCES)
    res = {}
    if not os.path.lexists(p):
        return res
    if os.path.islink(p) or not os.path.isfile(p):
        raise PenusError("%s: not a regular file" % p)
    for ln, raw in enumerate(read_text(p).split("\n"), 1):
        line = raw.split("#", 1)[0].strip()
        if not line:
            continue
        try:
            f = _split_quoted(line)
        except PenusError as exc:
            raise PenusError("%s:%d: %s" % (p, ln, exc))
        if len(f) not in (3, 4):
            raise PenusError("%s:%d: expected '<name> <local|git|tarball> \"<location>\" [\"<pin>\"]'" % (p, ln))
        name, kind, loc = f[0], f[1], f[2]
        pin = f[3] if len(f) == 4 else None
        if kind not in ("local", "git", "tarball"):
            raise PenusError("%s:%d: unknown source kind %r" % (p, ln, kind))
        if "://" in loc or loc.startswith("git@"):
            raise PenusError("%s:%d: remote location %r refused: penus never uses the network; "
                             "fetch it first and point at the local copy" % (p, ln, loc))
        if os.path.isabs(loc):
            raise PenusError("%s:%d: absolute location %r refused" % (p, ln, loc))
        if kind == "git":
            if pin is None or not REV_RE.match(pin):
                raise PenusError("%s:%d: git source %r needs an exact full commit id pin" % (p, ln, name))
        elif pin is not None and not FULL_HASH_RE.match(pin):
            raise PenusError("%s:%d: %s pin must be sha256-<64 lowercase hex>" % (p, ln, kind))
        if name in res:
            raise PenusError("%s:%d: duplicate source %r" % (p, ln, name))
        res[name] = Source(name, kind, loc, pin)
    return res


# --------------------------------------------------------------------------
# Safe extraction of dependency trees
# --------------------------------------------------------------------------

def _safe_member_path(name):
    if name.startswith("/") or "\\" in name or "\0" in name:
        raise PenusError("archive member path rejected: %r" % name)
    parts = [c for c in name.split("/") if c not in ("", ".")]
    for c in parts:
        if c == "..":
            raise PenusError("archive path traversal rejected: %r" % name)
    return parts


def extract_tar_bytes(data, dest):
    try:
        tf = tarfile.open(fileobj=io.BytesIO(data), mode="r:*")
    except tarfile.TarError as exc:
        raise PenusError("not a readable tar archive: %s" % exc)
    with tf:
        for mem in tf:
            parts = _safe_member_path(mem.name)
            if not parts:
                if mem.isdir():
                    continue
                raise PenusError("archive member path rejected: %r" % mem.name)
            target = os.path.join(dest, *parts)
            if mem.isdir():
                os.makedirs(target, exist_ok=True)
                os.chmod(target, 0o755)
            elif mem.isreg():
                os.makedirs(os.path.dirname(target), exist_ok=True)
                src = tf.extractfile(mem)
                with open(target, "wb") as out:
                    while True:
                        chunk = src.read(1 << 20)
                        if not chunk:
                            break
                        out.write(chunk)
                os.chmod(target, 0o755 if (mem.mode & 0o111) else 0o644)
            else:
                raise PenusError("archive member %r is not a regular file or directory "
                                 "(symlinks, links and devices are rejected)" % mem.name)


def _git(repo, *args):
    env = {
        "PATH": os.environ.get("PATH", "/usr/bin:/bin"),
        "GIT_TERMINAL_PROMPT": "0",
        "GIT_ALLOW_PROTOCOL": "file",
        "GIT_CONFIG_NOSYSTEM": "1",
        "GIT_CONFIG_GLOBAL": "/dev/null",
        "HOME": "/nonexistent-penus",
        "LC_ALL": "C",
    }
    try:
        cp = subprocess.run(["git", "-C", repo] + list(args), stdout=subprocess.PIPE,
                            stderr=subprocess.PIPE, env=env, timeout=120)
    except FileNotFoundError:
        raise PenusError("git is not installed; cannot read git dependency %s" % repo)
    except subprocess.TimeoutExpired:
        raise PenusError("git timed out on %s" % repo)
    if cp.returncode != 0:
        raise PenusError("git %s failed in %s: %s" % (args[0], repo,
                                                     cp.stderr.decode("utf-8", "replace").strip()))
    return cp.stdout


def materialize(base_dir, src, workdir):
    """Return a directory holding the dependency's source tree."""
    loc = os.path.normpath(os.path.join(base_dir, src.location))
    if src.kind == "local":
        if os.path.islink(loc):
            raise PenusError("symlink rejected: %s" % loc)
        if not os.path.isdir(loc):
            raise PenusError("local dependency %r: %s is not a directory" % (src.name, loc))
        return loc
    if src.kind == "tarball":
        if os.path.islink(loc) or not os.path.isfile(loc):
            raise PenusError("tarball dependency %r: %s is not a regular file" % (src.name, loc))
        got = file_hash(loc)
        if src.pin is not None and got != src.pin:
            raise PenusError("tarball dependency %r: archive hash mismatch: pinned %s, got %s"
                             % (src.name, src.pin, got))
        with open(loc, "rb") as f:
            data = f.read()
        dest = os.path.join(workdir, "tar-" + hashlib.sha256((src.name + loc).encode()).hexdigest()[:16])
        os.makedirs(dest, exist_ok=True)
        extract_tar_bytes(data, dest)
        return dest
    if src.kind == "git":
        if not os.path.isdir(loc):
            raise PenusError("git dependency %r: %s is not a local git repository" % (src.name, loc))
        kind = _git(loc, "cat-file", "-t", src.pin).decode().strip()
        if kind != "commit":
            raise PenusError("git dependency %r: %s is not a commit" % (src.name, src.pin))
        data = _git(loc, "archive", "--format=tar", src.pin)
        dest = os.path.join(workdir, "git-" + hashlib.sha256((src.name + src.pin).encode()).hexdigest()[:16])
        os.makedirs(dest, exist_ok=True)
        extract_tar_bytes(data, dest)
        return dest
    raise PenusError("unknown source kind %r" % src.kind)


# --------------------------------------------------------------------------
# 3. Capability scan of .exsc sources
# --------------------------------------------------------------------------

def scan_source(text, what):
    """Return (row items requested by poscit rows, externus seen).

    Known atoms are returned as-is; any other row item is returned as
    "?" + item so the caller can fail closed on it.  'sicut' IDENT is a row
    variable (spec section 8.6, RowItem) and requests no atom by itself.
    """
    toks = tokenize(text, what)
    atoms = set()
    externus = False
    i = 0
    n = len(toks)
    while i < n:
        t = toks[i]
        if t.kind == "ident" and t.text == "externus":
            externus = True
            i += 1
            continue
        if not (t.kind == "ident" and t.text == "poscit"):
            i += 1
            continue
        i += 1
        braced = _is_close(toks[i], "{")
        if braced:
            i += 1
        expect_item = True
        while i < n:
            u = toks[i]
            if u.kind == "eof":
                break
            if braced and _is_close(u, "}"):
                i += 1
                break
            if _is_close(u, ","):
                i += 1
                expect_item = True
                continue
            if not braced and not expect_item:
                break
            if u.kind == "ident" and u.text == "sicut":
                i += 2 if toks[i + 1].kind == "ident" else 1
                expect_item = False
                continue
            if u.kind == "ident":
                item = u.text
                i += 1
                dotted = False
                while _is_close(toks[i], ".") and toks[i + 1].kind == "ident":
                    dotted = True
                    i += 2
                if item in CAP_SET and not dotted:
                    atoms.add(item)
                else:
                    atoms.add("?" + item)
                expect_item = False
                continue
            if not braced:
                break
            i += 1
    return atoms, externus


def scan_tree(root):
    """Scan every .exsc file under root."""
    files = []
    stack = [root]
    while stack:
        d = stack.pop()
        with os.scandir(d) as it:
            for e in it:
                if e.name in EXCLUDED_NAMES:
                    continue
                if e.is_symlink():
                    raise PenusError("symlink rejected: %s" % e.path)
                if e.is_dir(follow_symlinks=False):
                    stack.append(e.path)
                elif e.is_file(follow_symlinks=False) and e.name.endswith(".exsc"):
                    files.append(e.path)
    requested = set()
    externus_files = []
    unknown = set()
    for f in sorted(files, key=lambda p: os.path.relpath(p, root).encode("utf-8", "surrogateescape")):
        atoms, ext = scan_source(read_text(f), f)
        for a in atoms:
            if a.startswith("?"):
                unknown.add((os.path.relpath(f, root), a[1:]))
            else:
                requested.add(a)
        if ext:
            externus_files.append(os.path.relpath(f, root))
    if externus_files:
        requested.add(CRUDUM)
    return requested, externus_files, unknown


def sort_caps(caps):
    order = {a: k for k, a in enumerate(CAP_ATOMS)}
    return sorted(set(caps), key=lambda a: (0 if a == CRUDUM else 1, order.get(a, 99), a))


def ceiling_violations(requested, ceiling):
    if CRUDUM in ceiling:
        return []
    return [a for a in sort_caps(requested) if a not in ceiling]


def fmt_caps(caps):
    caps = sort_caps(caps)
    return "{ " + ", ".join(caps) + " }" if caps else "{ }"


# --------------------------------------------------------------------------
# Resolution
# --------------------------------------------------------------------------

class Resolved:
    def __init__(self, name, kind, location, pin, tree, declared, requested):
        self.name = name
        self.kind = kind
        self.location = location
        self.pin = pin
        self.tree = tree
        self.declared = declared
        self.requested = requested
        self.dir = None         # materialized source tree (aedifica only)
        self.manifest_path = None


class Package:
    def __init__(self, root):
        self.root = root
        self.manifest = load_manifest(root)
        self.tree = tree_hash(root)
        self.requested, self.externus_files, self.unknown = scan_tree(root)
        self.declared = list(self.manifest.potestates or [])
        self.deps = []


def _declared_pin(manifest, name):
    h = manifest.fontes.get(name)
    if h is None:
        return None
    if not FULL_HASH_RE.match(h):
        raise PenusError("fons %r in %s is not an exact pin (need sha256-<64 hex>): %s"
                         % (name, MANIFEST, h))
    return h


def resolve(root, workdir):
    pkg = Package(root)

    def walk(pkg_dir, manifest, chain):
        sources = load_sources(pkg_dir)
        names = set(manifest.fontes) | set(sources)
        out = []
        for name in sorted(names, key=lambda s: s.encode("utf-8")):
            src = sources.get(name) or Source(name, "local", name, None)
            if name in chain:
                raise PenusError("dependency cycle through %r" % name)
            dep_dir = materialize(pkg_dir, src, workdir)
            tree = tree_hash(dep_dir)
            pin = _declared_pin(manifest, name)
            if pin is not None and pin != tree:
                raise PenusError("dependency %r: hash mismatch: %s pins %s, tree is %s"
                                 % (name, MANIFEST, pin, tree))
            if src.kind == "local" and src.pin is not None and src.pin != tree:
                raise PenusError("dependency %r: hash mismatch: %s pins %s, tree is %s"
                                 % (name, SOURCES, src.pin, tree))
            dep_manifest = None
            if os.path.lexists(os.path.join(dep_dir, MANIFEST)):
                dep_manifest = load_manifest(dep_dir)
            declared = list(dep_manifest.potestates or []) if dep_manifest else []
            requested, _ext, unknown = scan_tree(dep_dir)
            if unknown:
                uf, u = sorted(unknown)[0]
                raise PenusError("dependency %r: %s: poscit row item %r is not a known capability atom"
                                 % (name, uf, u))
            rel = os.path.relpath(os.path.normpath(os.path.join(pkg_dir, src.location)), root)
            r = Resolved(name, src.kind, rel.replace(os.sep, "/"),
                         src.pin if src.kind != "local" else None,
                         tree, declared, requested)
            r.dir = dep_dir
            if dep_manifest is not None:
                r.manifest_path = os.path.join(dep_dir, MANIFEST)
            out.append(r)
            if dep_manifest is not None:
                out.extend(walk(dep_dir, dep_manifest, chain + [name]))
        return out

    deps = walk(root, pkg.manifest, [pkg.manifest.name])
    seen = {}
    for d in deps:
        if d.name in seen and seen[d.name].tree != d.tree:
            raise PenusError("dependency %r resolved to two different trees" % d.name)
        seen.setdefault(d.name, d)
    pkg.deps = [seen[k] for k in sorted(seen, key=lambda s: s.encode("utf-8"))]
    return pkg


# --------------------------------------------------------------------------
# Lockfile
# --------------------------------------------------------------------------

def _q(s):
    if '"' in s or "\n" in s or "\\" in s:
        raise PenusError("cannot write string %r in lockfile" % s)
    return '"' + s + '"'


def render_lock(pkg):
    m = pkg.manifest
    lines = [
        "# ego.clausum -- written by penus lock. Do not edit by hand.",
        LOCK_HEADER,
        "ego " + m.name,
        "versio " + _q(m.versio or ""),
        "arbor " + pkg.tree,
        "potestates " + fmt_caps(pkg.declared),
        "postulata " + fmt_caps(pkg.requested),
    ]
    for d in pkg.deps:
        pin = d.pin if d.pin else "-"
        lines.append("fons %s %s %s %s %s potestates %s postulata %s" % (
            d.name, d.kind, _q(d.location), pin, d.tree,
            fmt_caps(d.declared), fmt_caps(d.requested)))
    return "\n".join(lines) + "\n"


def _caps_from(fields, what):
    if len(fields) < 2 or fields[0] != "{" or fields[-1] != "}":
        raise PenusError("%s: malformed capability set" % what)
    caps = []
    inner = []
    for x in fields[1:-1]:
        inner.extend(part for part in x.replace(",", " , ").split() if part)
    for x in inner:
        if x == ",":
            continue
        if x not in CAP_SET:
            raise PenusError("%s: unknown capability atom %r" % (what, x))
        caps.append(x)
    return caps


def parse_lock(text, what=LOCKFILE):
    lines = text.split("\n")
    if lines and lines[-1] == "":
        lines = lines[:-1]
    body = [l for l in lines if not l.startswith("#")]
    if not body or body[0] != LOCK_HEADER:
        raise PenusError("%s: not a penus lockfile (expected %r)" % (what, LOCK_HEADER))
    info = {"fontes": []}
    for l in body[1:]:
        f = _split_quoted(l)
        if not f:
            continue
        key = f[0]
        if key == "ego" and len(f) == 2:
            info["ego"] = f[1]
        elif key == "versio" and len(f) == 2:
            info["versio"] = f[1]
        elif key == "arbor" and len(f) == 2 and FULL_HASH_RE.match(f[1]):
            info["arbor"] = f[1]
        elif key == "potestates":
            info["potestates"] = _caps_from(f[1:], what)
        elif key == "postulata":
            info["postulata"] = _caps_from(f[1:], what)
        elif key == "fons" and len(f) >= 6:
            name, kind, loc, pin, tree = f[1:6]
            rest = f[6:]
            if kind not in ("local", "git", "tarball") or not FULL_HASH_RE.match(tree):
                raise PenusError("%s: malformed fons line: %s" % (what, l))
            if "potestates" not in rest or "postulata" not in rest:
                raise PenusError("%s: malformed fons line: %s" % (what, l))
            k1 = rest.index("potestates")
            k2 = rest.index("postulata")
            info["fontes"].append({
                "name": name, "kind": kind, "location": loc, "pin": pin, "tree": tree,
                "potestates": _caps_from(rest[k1 + 1:k2], what),
                "postulata": _caps_from(rest[k2 + 1:], what),
            })
        else:
            raise PenusError("%s: malformed lockfile line: %s" % (what, l))
    for k in ("ego", "versio", "arbor", "potestates", "postulata"):
        if k not in info:
            raise PenusError("%s: lockfile lacks %r" % (what, k))
    return info


# --------------------------------------------------------------------------
# Audit and verify
# --------------------------------------------------------------------------

def compare_lock(pkg, lock, actual):
    problems = []
    if lock["ego"] != pkg.manifest.name:
        problems.append("%s: ego name %r != manifest %r" % (LOCKFILE, lock["ego"], pkg.manifest.name))
    if lock["arbor"] != pkg.tree:
        problems.append("%s: hash mismatch: arbor %s, tree is %s" % (LOCKFILE, lock["arbor"], pkg.tree))
    if sort_caps(lock["potestates"]) != sort_caps(pkg.declared):
        problems.append("%s: potestates ceiling %s differs from %s %s"
                        % (LOCKFILE, fmt_caps(lock["potestates"]), MANIFEST, fmt_caps(pkg.declared)))
    if sort_caps(lock["postulata"]) != sort_caps(pkg.requested):
        problems.append("%s: postulata %s differs from source %s"
                        % (LOCKFILE, fmt_caps(lock["postulata"]), fmt_caps(pkg.requested)))
    locked = {f["name"]: f for f in lock["fontes"]}
    current = {d.name: d for d in pkg.deps}
    for name in sorted(set(locked) | set(current)):
        if name not in locked:
            problems.append("%s: dependency %s is not locked" % (LOCKFILE, name))
            continue
        if name not in current:
            problems.append("%s: locked dependency %s is no longer declared" % (LOCKFILE, name))
            continue
        f, d = locked[name], current[name]
        if f["tree"] != d.tree:
            problems.append("%s: dependency %s hash mismatch: locked %s, tree is %s"
                            % (LOCKFILE, name, f["tree"], d.tree))
        if f["kind"] != d.kind:
            problems.append("%s: dependency %s kind changed" % (LOCKFILE, name))
        if sort_caps(f["potestates"]) != sort_caps(d.declared) or \
                sort_caps(f["postulata"]) != sort_caps(d.requested):
            problems.append("%s: dependency %s capability ceiling differs from source" % (LOCKFILE, name))
    if not problems and actual != render_lock(pkg):
        problems.append("%s: not in canonical form (re-run penus lock)" % LOCKFILE)
    return problems


def check(root, require_lock):
    """Resolve, audit ceilings, and compare the lockfile if present."""
    problems = []
    with tempfile.TemporaryDirectory(prefix="penus-") as wd:
        pkg = resolve(root, wd)
    if pkg.unknown:
        for uf, u in sorted(pkg.unknown):
            problems.append("%s: poscit row item %r is not a known capability atom" % (uf, u))
    ceiling = pkg.declared
    if pkg.manifest.potestates is None and pkg.requested:
        problems.append("%s declares no potestates ceiling but source requests %s"
                        % (MANIFEST, fmt_caps(pkg.requested)))
    else:
        for a in ceiling_violations(pkg.requested, ceiling):
            why = ""
            if a == CRUDUM and pkg.externus_files:
                why = " (externus FFI in %s => Crudum => ALL)" % ", ".join(pkg.externus_files)
            problems.append("source requests %s outside the declared potestates ceiling %s%s"
                            % (a, fmt_caps(ceiling), why))
    for d in pkg.deps:
        for a in ceiling_violations(d.requested, d.declared):
            problems.append("dependency %s: source requests %s outside its declared potestates ceiling %s"
                            % (d.name, a, fmt_caps(d.declared)))
    lock_path = os.path.join(root, LOCKFILE)
    if os.path.lexists(lock_path):
        if os.path.islink(lock_path) or not os.path.isfile(lock_path):
            problems.append("%s is not a regular file" % LOCKFILE)
        else:
            actual = read_text(lock_path)
            try:
                lock = parse_lock(actual, lock_path)
                problems.extend(compare_lock(pkg, lock, actual))
            except PenusError as exc:
                problems.append(str(exc))
    elif require_lock:
        problems.append("%s: no %s (run penus lock)" % (root, LOCKFILE))
    return pkg, problems


# --------------------------------------------------------------------------
# Nix fixed-output adapter
# --------------------------------------------------------------------------

def _nix_str(s):
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"').replace("${", "\\${") + '"'


def nix_fod(lock_path):
    lock = parse_lock(read_text(lock_path), lock_path)
    out = [
        "# Generated by penus nix-fod from %s. Deterministic." % os.path.basename(lock_path),
        "{",
        "  ego = %s;" % _nix_str(lock["ego"]),
        "  arbor = %s;" % _nix_str(lock["arbor"]),
        "  fontes = {",
    ]
    for f in sorted(lock["fontes"], key=lambda f: f["name"].encode("utf-8")):
        out.append("    %s = {" % _nix_str(f["name"]))
        out.append("      kind = %s;" % _nix_str(f["kind"]))
        out.append("      location = %s;" % _nix_str(f["location"]))
        out.append("      sha256 = %s;" % _nix_str(f["tree"]))
        out.append("    };")
    out.append("  };")
    out.append("}")
    return "\n".join(out) + "\n"


# --------------------------------------------------------------------------
# aedifica -- build a locked package with exsc
# --------------------------------------------------------------------------
#
# exsc has no import statement (spec 8.5 item 5): the SOURCE files named on
# one `exsc aedifica` command line form one compilation unit, one module
# (spec 12).  So a package and its resolved dependencies are built as one
# unit, and penus decides which files go in and in which order:
#
#   1. dependencies, depth-first post-order (a dependency's own dependencies
#      before it), siblings ordered by the UTF-8 bytes of the name;
#   2. the package itself last.
#
# Within one tree, files are ordered by the UTF-8 bytes of their path
# relative to that tree.  Every .exsc file is a source except ego.exsc,
# which is the manifest.  The lockfile is required, so a build only happens
# against hashes that `penus lock` recorded.
#
# --emitte elf (the default): exsc writes fasmg text, and penus assembles it
# with fasmg into a freestanding ELF binary.  --emitte c: exsc writes one
# C11 translation unit and penus stops there.

SOURCES_MAX = 256          # DRV_SOURCES_MAX in compiler/x86_64/driver/cli.inc
EMITTE_KINDS = ("elf", "c")
# exsc's closed --hospes table (compiler/x86_64/driver/cli.inc).
HOSPES_C_ONLY = ("riscv64-linux", "aarch64-linux", "mips64-none-o64")
TOOL_TIMEOUT = 600


def _run_tool(argv, env=None):
    try:
        return subprocess.run(argv, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                              env=env, timeout=TOOL_TIMEOUT)
    except FileNotFoundError:
        raise PenusError("cannot execute %s" % argv[0])
    except PermissionError:
        raise PenusError("cannot execute %s: permission denied" % argv[0])
    except subprocess.TimeoutExpired:
        raise PenusError("%s timed out" % argv[0])


def _repo_root():
    return os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))


def find_exsc(explicit):
    if explicit is not None:
        if not os.path.isfile(explicit) or not os.access(explicit, os.X_OK):
            raise PenusError("--exsc %s is not an executable file" % explicit)
        return os.path.abspath(explicit)
    cand = os.path.join(_repo_root(), "build", "exsc")
    if os.path.isfile(cand) and os.access(cand, os.X_OK):
        return cand
    for d in os.environ.get("PATH", "").split(os.pathsep):
        if not d:
            continue
        c = os.path.join(d, "exsc")
        if os.path.isfile(c) and os.access(c, os.X_OK):
            return os.path.abspath(c)
    raise PenusError("exsc not found: pass --exsc PATH, or build it with make "
                     "(looked in %s and on PATH)" % cand)


def find_fasmg():
    env = os.environ.get("FASMG")
    if env:
        if os.path.isfile(env) and os.access(env, os.X_OK):
            return os.path.abspath(env)
        raise PenusError("FASMG=%s is not an executable file" % env)
    for d in os.environ.get("PATH", "").split(os.pathsep):
        if not d:
            continue
        cand = os.path.join(d, "fasmg")
        if os.path.isfile(cand) and os.access(cand, os.X_OK):
            return os.path.abspath(cand)
    raise PenusError("fasmg not found: --emitte elf assembles exsc's fasmg text into an "
                     "ELF binary; put fasmg on PATH or set FASMG")


def _fasmg_env():
    env = dict(os.environ)
    if not env.get("INCLUDE"):
        vendor = os.path.join(_repo_root(), "vendor", "fasmg-x86")
        if os.path.isdir(vendor):
            env["INCLUDE"] = vendor
    return env


def _tree_sources(tree):
    """Compilable .exsc files of one tree, ordered by relative-path UTF-8 bytes."""
    found = []
    stack = [tree]
    while stack:
        d = stack.pop()
        with os.scandir(d) as it:
            for e in it:
                if e.name in EXCLUDED_NAMES:
                    continue
                if e.is_symlink():
                    raise PenusError("symlink rejected: %s" % e.path)
                if e.is_dir(follow_symlinks=False):
                    stack.append(e.path)
                elif e.is_file(follow_symlinks=False) and e.name.endswith(".exsc") \
                        and e.name != MANIFEST:
                    found.append(os.path.relpath(e.path, tree))
    found.sort(key=lambda p: p.encode("utf-8", "surrogateescape"))
    return [os.path.join(tree, p) for p in found]


def build_order(root, pkg):
    """[(label, tree dir)] in compilation order: dependencies first."""
    by_name = {d.name: d for d in pkg.deps}
    order = []
    done = set()

    def visit(pkg_dir, manifest, chain):
        sources = load_sources(pkg_dir)
        for name in sorted(set(manifest.fontes) | set(sources), key=lambda s: s.encode("utf-8")):
            if name in chain:
                raise PenusError("dependency cycle through %r" % name)
            d = by_name.get(name)
            if d is None or d.dir is None:
                raise PenusError("dependency %r was not resolved" % name)
            if name in done:
                continue
            if d.manifest_path is not None:
                visit(d.dir, load_manifest(d.dir), chain + [name])
            if name not in done:
                done.add(name)
                order.append((name, d.dir))

    visit(root, pkg.manifest, [pkg.manifest.name])
    order.append((pkg.manifest.name, root))
    return order


def _within(path, base):
    path = os.path.realpath(path)
    base = os.path.realpath(base)
    return path == base or path.startswith(base.rstrip(os.sep) + os.sep)


def verifica_manifests(exsc, manifests):
    problems = []
    for m in manifests:
        cp = _run_tool([exsc, "ego", "--verifica", m])
        if cp.returncode != 0:
            text = (cp.stderr + cp.stdout).decode("utf-8", "replace").strip()
            problems.append("exsc ego --verifica rejected %s (exit %d)%s"
                            % (m, cp.returncode, (":\n" + text) if text else ""))
    return problems


def aedifica(root, hospes, emitte, out, exsc_path):
    """Build root.  Returns (exit status, problems, stdout line or None)."""
    import shutil
    root = os.path.abspath(root)
    if os.path.islink(root):
        raise PenusError("symlink rejected: %s" % root)
    if not os.path.isdir(root):
        raise PenusError("not a directory: %s" % root)
    exsc = find_exsc(exsc_path)

    with tempfile.TemporaryDirectory(prefix="penus-aedifica-") as wd:
        pkg = resolve(root, wd)
        _pkg, problems = check(root, require_lock=True)
        manifests = [os.path.join(root, MANIFEST)]
        manifests += [d.manifest_path for d in pkg.deps if d.manifest_path]
        problems += verifica_manifests(exsc, manifests)

        if hospes is None:
            hs = pkg.manifest.hospites
            if len(hs) == 1:
                hospes = hs[0]
            else:
                raise PenusError("--hospes TARGET is required: %s lists %d hospites"
                                 % (MANIFEST, len(hs)))
        if pkg.manifest.hospites and hospes not in pkg.manifest.hospites:
            problems.append("--hospes %s is not in %s hospites [ %s ]"
                            % (hospes, MANIFEST, ", ".join(pkg.manifest.hospites)))
        if emitte == "elf" and hospes in HOSPES_C_ONLY:
            problems.append("--hospes %s has no native backend in exsc; build it with --emitte c"
                            % hospes)
        if problems:
            return 1, problems, None

        units = []
        for _label, tree in build_order(root, pkg):
            units.extend(_tree_sources(tree))
        if not units:
            return 1, ["no .exsc sources to compile in %s or its dependencies" % root], None
        if len(units) > SOURCES_MAX:
            return 1, ["%d source files exceed exsc's limit of %d per compilation unit"
                       % (len(units), SOURCES_MAX)], None
        # Every compiled file must come from the package or a resolved
        # dependency tree; nothing reached through a link or an escape.
        allowed = [root] + [d.dir for d in pkg.deps if d.dir]
        for f in units:
            if os.path.islink(f) or not any(_within(f, b) for b in allowed):
                return 1, ["source %s is outside the resolved package trees" % f], None

        if out is None:
            base = pkg.manifest.name.replace("/", "_")
            # Beside the package, not inside it: an artifact written into the
            # tree would change the tree hash the lockfile records.
            out = os.path.join(os.path.dirname(root), base + (".c" if emitte == "c" else ".elf"))
        out = os.path.abspath(out)
        for label, tree in [("the package", root)] + [(d.name, d.dir) for d in pkg.deps if d.dir]:
            if _within(os.path.dirname(out), tree) or _within(out, tree):
                return 1, ["output %s is inside %s (%s); an artifact written into a "
                           "source tree changes its tree hash, so write it elsewhere with -o OUT"
                           % (out, label, tree)], None
        outdir = os.path.dirname(out)
        if not os.path.isdir(outdir):
            return 1, ["output directory does not exist: %s" % outdir], None
        if os.path.isdir(out):
            return 1, ["output path is a directory: %s" % out], None

        stage = tempfile.mkdtemp(prefix=".penus-aedifica-", dir=outdir)
        try:
            if emitte == "c":
                artifact = os.path.join(stage, "out.c")
                cmd = [exsc, "aedifica", "--hospes", hospes, "--emitte", "c"] + units + ["-o", artifact]
            else:
                artifact = os.path.join(stage, "out.s")
                cmd = [exsc, "aedifica", "--hospes", hospes] + units + ["-o", artifact]
            cp = _run_tool(cmd)
            if cp.returncode != 0 or not os.path.isfile(artifact):
                text = (cp.stderr + cp.stdout).decode("utf-8", "replace").strip()
                return 1, ["exsc aedifica failed (exit %d)%s"
                           % (cp.returncode, (":\n" + text) if text else "")], None
            if emitte == "elf":
                fasmg = find_fasmg()
                binary = os.path.join(stage, "out")
                cp = _run_tool([fasmg, artifact, binary], env=_fasmg_env())
                if cp.returncode != 0 or not os.path.isfile(binary):
                    text = (cp.stderr + cp.stdout).decode("utf-8", "replace").strip()
                    return 1, ["fasmg failed to assemble exsc's output (exit %d)%s"
                               % (cp.returncode, (":\n" + text) if text else "")], None
                artifact = binary
            os.chmod(artifact, 0o755 if emitte == "elf" else 0o644)
            os.replace(artifact, out)
        finally:
            shutil.rmtree(stage, ignore_errors=True)
    kind = "ELF binary" if emitte == "elf" else "C11 translation unit"
    return 0, [], "penus aedifica: wrote %s -- %s for --hospes %s from %d source file%s\n" % (
        out, kind, hospes, len(units), "" if len(units) == 1 else "s")


def parse_aedifica_args(args):
    """Return (root, hospes, emitte, out, exsc); raise ValueError on usage errors."""
    hospes = out = exsc = None
    emitte = "elf"
    seen = set()
    positional = []
    i = 0
    while i < len(args):
        a = args[i]
        if a == "--offline":
            i += 1
            continue
        if a in ("--hospes", "--emitte", "-o", "--exsc"):
            if a in seen:
                raise ValueError("%s given twice" % a)
            seen.add(a)
            if i + 1 >= len(args):
                raise ValueError("%s needs a value" % a)
            v = args[i + 1]
            if a == "--hospes":
                hospes = v
            elif a == "--emitte":
                if v not in EMITTE_KINDS:
                    raise ValueError("--emitte expects elf or c, got %r" % v)
                emitte = v
            elif a == "-o":
                out = v
            else:
                exsc = v
            i += 2
            continue
        if a.startswith("-") and a != "-":
            raise ValueError("unknown option %s" % a)
        positional.append(a)
        i += 1
    if len(positional) != 1:
        raise ValueError("aedifica needs exactly one DIR")
    if hospes == "":
        raise ValueError("--hospes TARGET must not be empty")
    return positional[0], hospes, emitte, out, exsc


# --------------------------------------------------------------------------
# CLI
# --------------------------------------------------------------------------

USAGE = """usage: penus hash <dir>
       penus lock <dir>
       penus verify [--offline] <dir>
       penus audit <dir>
       penus nix-fod <ego.clausum>
       penus aedifica DIR [--hospes TARGET] [--emitte {elf,c}] [-o OUT]
                     [--exsc PATH] [--offline]
"""


def _lock_problem(p, root):
    return p.startswith(LOCKFILE) or p.startswith(os.path.join(root, LOCKFILE))


def main(argv):
    if len(argv) < 2 or argv[1] in ("-h", "--help"):
        sys.stdout.write(USAGE)
        return 0 if len(argv) >= 2 else 2
    cmd = argv[1]
    args = argv[2:]
    try:
        if cmd == "hash" and len(args) == 1:
            print(tree_hash(args[0]))
            return 0
        if cmd == "lock" and len(args) == 1:
            root = args[0]
            pkg, problems = check(root, require_lock=False)
            # lock rewrites a stale lockfile; everything else blocks it.
            problems = [p for p in problems if not _lock_problem(p, root)]
            if problems:
                for p in problems:
                    sys.stderr.write("penus lock: " + p + "\n")
                return 1
            lock_path = os.path.join(root, LOCKFILE)
            with open(lock_path, "w", encoding="utf-8", newline="\n") as fh:
                fh.write(render_lock(pkg))
            sys.stdout.write("wrote %s\n" % lock_path)
            return 0
        if cmd == "verify":
            offline = "--offline" in args
            rest = [a for a in args if a != "--offline"]
            if len(rest) != 1:
                sys.stderr.write(USAGE)
                return 2
            _pkg, problems = check(rest[0], require_lock=True)
            if problems:
                for p in problems:
                    sys.stderr.write("penus verify: " + p + "\n")
                return 1
            sys.stdout.write("penus verify: ok%s\n" % (" (offline)" if offline else ""))
            return 0
        if cmd == "audit" and len(args) == 1:
            pkg, problems = check(args[0], require_lock=False)
            if problems:
                for p in problems:
                    sys.stderr.write("penus audit: " + p + "\n")
                return 1
            sys.stdout.write("penus audit: ok potestates %s postulata %s\n"
                             % (fmt_caps(pkg.declared), fmt_caps(pkg.requested)))
            return 0
        if cmd == "nix-fod" and len(args) == 1:
            sys.stdout.write(nix_fod(args[0]))
            return 0
        if cmd == "aedifica":
            try:
                root, hospes, emitte, out, exsc = parse_aedifica_args(args)
            except ValueError as exc:
                sys.stderr.write("penus aedifica: %s\n" % exc)
                sys.stderr.write(USAGE)
                return 2
            rc, problems, line = aedifica(root, hospes, emitte, out, exsc)
            for prob in problems:
                sys.stderr.write("penus aedifica: " + prob + "\n")
            if line:
                sys.stdout.write(line)
            return rc
        sys.stderr.write(USAGE)
        return 2
    except PenusError as exc:
        sys.stderr.write("penus %s: %s\n" % (cmd, exc))
        return 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
