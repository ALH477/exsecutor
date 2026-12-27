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
  (`World`/`Mundus`, `Writer`/`Scriptor`, `env`/`ambitus`, etc.) and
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
| `(pub fn main ((m World)) -> u8 ...)` | `publica functio initium(m: Mundus) -> u8 { ... }` |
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
| `World`, `Writer`, `Reader`, `Dir` | `Mundus`, `Scriptor`, `Lector`, `Directorium` |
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

`tools/lisp/stdlib.exsl` is loaded by default (disable with `--no-stdlib`) and
provides `when`, `unless`, `cond`, `for-range`, `inc!`, `dec!`, `+=`, `-=`,
`swap!`, `defmain`, `world-env`, `writer-stdout`, `reader-stdin`,
`write-str`, `print!`, `write-byte!`, `read-byte`, `str-bytes`, `len`,
`thread->`, and `thread->>`.
