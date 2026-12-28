# Exsecutor Lisp Frontend and Macro System (`tools/lisp/`)

`tools/lisp/` is a zero-dependency Lisp-based frontend and macro expander that
translates English S-expressions (`.exsl`) into valid, deterministic Latin
Exsecutor (`.exsc`) source.

It sits strictly **above** `exsc`:

```text
source.exsl
   |  tools/lisp/reader.py    (S-expression reader with source spans)
   v
S-expressions
   |  tools/lisp/expander.py  (defmacro, quasiquote, gensym, include)
   v
Expanded core forms           (--expand stops here for debugging)
   |  tools/lisp/emitter.py   (English-to-Latin .exsc emitter)
   v
output.exsc
   |  build/exsc aedifica --hospes TRIPLE
   +---> fasmg backend (freestanding x86-64 ELF)
   +---> C11 backend   (--emitte c)
```

## Invariants

- **Compiler build closure unchanged (§18.1).** `make all` still depends only
  on `fasmg`. `tools/lisp/` uses only the Python 3 standard library and is
  never on `exsc`'s build path.
- **Closed syscall allowlist unchanged (§9.3).** `exsc` and the binaries it
  produces pass `tools/syscall-audit.sh` identically whether the `.exsc` was
  hand-written or emitted from `.exsl`.
- **Capabilities remain explicit (§4.1).** No macro hides ambient I/O,
  allocation, clock, or filesystem authority. Capability parameters
  (`World`/`Christus`, `Writer`/`Scriptor`, `env`/`ambitus`, etc.) and
  `requires`/`poscit` rows are explicit in source and emitted verbatim to
  `.exsc`.
- **Deterministic emission (§9.3).** Identical `.exsl` inputs produce
  byte-identical `.exsc` output across runs.
- **Public name rule (§3.1, `EXS-E0601`).** Private functions, structs,
  enums, variables, and macros may use arbitrary English identifiers
  (kebab-case like `bump-point` is deterministically mangled to `bump_point`).
  `(pub fn main ...)` translates to `publica functio initium`. Other `pub`
  library exports are still checked by `exsc` against §3.1's morpheme table.

## CLI Usage

```sh
# Translate .exsl to .exsc on stdout or to a file
python3 tools/lisp/exsl.py tools/lisp/examples/hello.exsl -o hello.exsc

# Inspect macro-expanded S-expressions (for debugging macros)
python3 tools/lisp/exsl.py --expand tools/lisp/examples/macros_demo.exsl

# Include source-mapping comments (// exsl:<file>:<line>)
python3 tools/lisp/exsl.py --line-comments tools/lisp/examples/hello.exsl

# Translate and invoke exsc directly (fasmg assembly or C11)
python3 tools/lisp/exsl.py tools/lisp/examples/hello.exsl --compile-asm hello.asm
python3 tools/lisp/exsl.py tools/lisp/examples/hello.exsl --compile-c hello.c

# Run the unit and fasmg/C11 differential test suite
python3 -m unittest -v tools/lisp/test_exsl.py
# or: make test-lisp
```

## English-to-Latin Mapping

### Top-Level Declarations

| English Lisp (`.exsl`) | Emitted Exsecutor (`.exsc`) |
|---|---|
| `(pub fn main ((m World)) -> u8 ...)` | `publica functio initium(m: Christus) -> u8 { ... }` |
| `(fn f ((a u64) (b u64)) -> u64 ...)` | `functio f(a: u64, b: u64) -> u64 { ... }` |
| `(fn f ((w Writer)) -> usize (requires (as w)) ...)` | `functio f(w: Scriptor) -> mensura poscit sicut w { ... }` |
| `(struct Point (x u64) (y u64))` | `structura Point { x: u64  y: u64 }` |
| `(type Byte u8)` | `typus Byte = u8;` |
| `(enum Shape (case empty) (case rect u64 u64))` | `typus Shape = casus empty, casus rect(u64, u64);` |
| `(interface Show (fn-sig show ((s Show)) -> u8))` | `interfacies Show { functio show(s: Show) -> u8 }` |
| `(impl Show for Box (requires env) (fn ...))` | `interfacies Show in Box poscit ambitus { ... }` |
| `(cap-set IO (env fs))` | `potestas IO = { ambitus, archivum }` |
| `(extern "C" (abi c) (fn-sig ...))` | `externus("C", abi: c) { ... }` |
| `(const LIMIT u64 100)` | `firma LIMIT: u64 = 100;` |
| `(@ transitus (struct ...))` | `@transitus` followed by `structura ...` |

### Statements & Control Flow

| English Lisp (`.exsl`) | Emitted Exsecutor (`.exsc`) |
|---|---|
| `(let x expr)` / `(let (x T) expr)` | `firma x = expr;` / `firma x: T = expr;` |
| `(let-mut x expr)` / `(var (x T) expr)` | `mutabilis x = expr;` / `mutabilis x: T = expr;` |
| `(set! target expr)` | `target = expr;` |
| `(with-cap env a body...)` | `sub ambitus = a { ... }` |
| `(if cond then else)` | `si cond { ... } aliter { ... }` |
| `(if-chain (c1 ...) (c2 ...) (else ...))` | `si c1 { ... } sin c2 { ... } aliter { ... }` |
| `(while cond :bound N body...)` | `dum cond terminus N { ... }` |
| `(for i (range 0 n) body...)` | `per i in 0..n { ... }` |
| `(for-each i (range 0 n) :reduce (s +) :shape tree ...)` | `quisque i in 0..n contrahe s: + forma arborea { ... }` |
| `(match x (case pat ...) (else ...))` | `discerne x { casus pat { ... } aliter { ... } }` |
| `(return expr)` / `(break)` / `(continue)` | `redde expr;` / `rumpe;` / `perge;` |

### Types, Capabilities, and Operators

| English Lisp (`.exsl`) | Emitted Exsecutor (`.exsc`) |
|---|---|
| `str`, `usize`, `bytes`, `bool` | `textus`, `mensura`, `octeti`, `u1` |
| `(array T N)`, `(result T E)`, `(rc T)` | `acies<T, N>`, `eventus<T, E>`, `refero<T>` |
| `(ref T)`, `(mut-ref T)`, `(ptr T)` | `&T`, `&mutabilis T`, `*T` |
| `(endian u32 big)`, `(at T gpu)` | `u32:maior`, `T apud gpu` |
| `World`, `Writer`, `Reader`, `Dir` | `Christus`, `Scriptor`, `Lector`, `Directorium` |
| `env`, `fs`, `clock`, `net`, `rand`, `locale`, `Thread`, `device`, `Raw` | `ambitus`, `archivum`, `horologium`, `rete`, `fortuna`, `sermo`, `Filum`, `machina`, `Crudum` |
| `<`, `<=`, `>`, `>=`, `==`, `!=` | `lt`, `le`, `gt`, `ge`, `eq`, `ne` |
| `and`, `or`, `not` | `et`, `vel`, `(x eq 0)` |
| `bit-and`, `bit-or`, `bit-xor`, `shl`, `shr`, `%` | `atque`, `sive`, `aut`, `sursum`, `deorsum`, `residuum` |
| `(sqrt x)`, `(as x T)`, `(make S (f v))` | `(radix_quadrata x)`, `(x sicut T)`, `S { f: v }` |

## Macro System

`tools/lisp/expander.py` implements a full Lisp macro expander with bounded
recursion (`--max-depth`, default 256):

- `(defmacro name (params... [&rest rest]) body...)` defines a macro receiving
  unevaluated AST forms and returning a replacement form.
- Quasiquote (backtick), unquote (`,`), and unquote-splicing (`,@`) construct
  output forms cleanly.
- `(gensym "prefix")` generates collision-free identifiers for hygienic macros.
- `(define (helper args...) body...)` defines compile-time helper functions
  usable inside macro bodies, with builtins including `car`, `cdr`, `cadr`,
  `cons`, `list`, `append`, `reverse`, `length`, `nth`, `map`, `filter`,
  `fold`, `apply`, `concat-sym`, `sym->str`, `str->sym`, `str-concat`,
  `num->str`, predicates, arithmetic, and `error`.
- `(splice form...)` flattens multiple generated items or statements into the
  enclosing module or block.
- `(include "relative/path.exsl")` loads shared macro libraries with cycle
  detection.

## Hardening (red-team audit of PR #42)

- **Include containment.** `(include ...)` accepts only relative paths. The
  path is resolved lexically against the including file and, after symlink
  resolution, the real target must stay inside the source root (the directory
  of the top-level input file, or the current directory for stdin). Absolute
  paths, `..` escapes, NUL bytes, and symlinks (file or directory) that point
  outside the root are rejected. The bundled library directory `tools/lisp/`
  is a trusted include directory, and a file found there must stay inside it.
- **Expansion budgets.** Besides `--max-depth` (default 256), expansion and
  compile-time evaluation share a step budget (default 1,000,000) and a
  node budget (default 1,000,000) that counts nodes built by quasiquote,
  `cons`, `list`, `append`, and `str-concat`. Exponential expansion such as a
  30-deep billion-laughs bomb fails fast with `macro expansion step budget
  exceeded` or `node budget exceeded`. Compile-time recursion that exhausts
  the Python stack is reported as `compile-time recursion too deep`, and
  compile-time integer products are capped at 1,000,000 bits.
- **No lexical smuggling.** Identifiers must be ASCII
  (`[A-Za-z_][A-Za-z0-9_]*` after kebab-case mangling). Reduction operators
  are whitelisted, `extern` ABI names are mangled as identifiers, and string
  and numeric literal text is re-validated before emission. A raw newline
  inside a string literal is normalised to `\n`. Filenames in
  `--line-comments` output are sanitised to printable ASCII. `raw-exsc`,
  which emitted its string verbatim, is rejected everywhere.
- **Capabilities.** The frontend neither adds nor removes `requires`/`poscit`
  rows; `exsc` remains the checker, and binaries built from emitted `.exsc`
  go through the same syscall audit.

`tools/lisp/stdlib.exsl` is loaded by default (disable with `--no-stdlib`) and
provides `when`, `unless`, `cond`, `for-range`, `inc!`, `dec!`, `+=`, `-=`,
`swap!`, `defmain`, `world-env`, `writer-stdout`, `reader-stdin`,
`write-str`, `print!`, `write-byte!`, `read-byte`, `str-bytes`, `len`,
`thread->`, and `thread->>`.

## Pluggable Human-Language Dictionary System (`tools/lisp/dictionary.py`)

`tools/lisp/dictionary.py` adds a strict, bijective, explicit-locale dictionary
layer that lets `.exsl` programs be authored, compiled, and losslessly
translated across human languages while lowering to the exact same canonical
Latin `.exsc` core.

### Built-in Dictionaries (`tools/lisp/dicts/`)

- `en` — English (`en.json`, explicit default when `--lang` / `--dict` is omitted)
- `la` — Latin (`la.json`, canonical Latin aligned with Exsecutor's core lexicon)
- `es` — Spanish (`es.json`)
- `fr` — French (`fr.json`)

Every dictionary defines a complete 1-to-1 bijection over all 131 canonical
entries across 9 categories: `declarations`, `statements`, `expressions`,
`operators`, `types`, `capabilities`, `literals`, `keywords`, and `macros`.

### Strictness & Security Invariants (Fail-Closed)

- **Explicit locale only — never ambient.** `exsl.py` and `dictionary.py`
  never inspect `LANG`, `LC_ALL`, `LC_MESSAGES`, `LANGUAGE`, or OS locale
  settings. The input language is always an explicit CLI/API choice
  (`--lang CODE` or `--dict PATH`).
- **Complete & globally bijective (`EXSL-D0006`, `EXSL-D0007`, `EXSL-D0009`).**
  Every canonical category and key must be present with zero missing keys,
  zero extra keys, and zero surface-token collisions both within and across
  categories.
- **Strict JSON & file hygiene (`EXSL-D0002`–`EXSL-D0005`).** Files are capped
  at 256 KiB, must be valid UTF-8 without BOM, LF-only, NFC-normalized, with
  nesting depth <= 16, and duplicate JSON object keys are rejected via
  `object_pairs_hook`.
- **Lexical & Unicode hygiene (`EXSL-D0008`).** Surface tokens must be
  1–64 chars, NFC-normalized, single-script (UTS #39 style mixed-script
  homoglyph rejection), and free of NUL, C0/C1 controls, Unicode BiDi
  overrides/isolates (`U+202A..U+202E`, `U+2066..U+2069`, `U+200E..U+200F`,
  `U+061C`), invisible/format characters (`Cf`), whitespace, Lisp delimiters,
  comment delimiters (`//`, `/*`, `*/`), and numeric literals.
- **Confinement (`EXSL-D0001`).** `--lang` accepts only strict ASCII BCP-47
  slugs (`^[a-z]{2,3}(?:-[A-Za-z0-9]{2,8})*$`) and verifies path confinement
  inside `tools/lisp/dicts/`.
- **Foreign-keyword rejection & collision safety (`EXSL-D0011`).** Under any
  non-English language pack, foreign canonical keywords with a different
  spelling in the active dictionary are rejected loudly rather than silently
  accepted. Bidirectional source translation (`--translate-to`) preserves
  whitespace, comments, and literals verbatim and refuses to silently create
  a collision if a user identifier matches a target dictionary keyword.
- **No canonical drift (`EXSL-D0010`).** `--check-dict all` cross-checks
  `CANONICAL_SCHEMA` against `emitter.py` and `stdlib.exsl`.

### Dictionary CLI Usage

```sh
# List built-in verified language packs
python3 tools/lisp/exsl.py --list-langs

# Validate all built-in dictionaries + canonical drift check
python3 tools/lisp/exsl.py --check-dict all

# Compile Spanish / French / Latin / custom-dict .exsl -> canonical Latin .exsc
python3 tools/lisp/exsl.py --lang es programa.exsl -o programa.exsc
python3 tools/lisp/exsl.py --dict my_lang.json programa.exsl -o programa.exsc

# Losslessly translate .exsl source between any two verified dictionaries
python3 tools/lisp/exsl.py --lang en --translate-to es tools/lisp/examples/hello.exsl
```
