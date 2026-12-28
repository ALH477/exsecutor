# Exsecutor — Language Specification v0.4

**Status:** design complete, implementation through Stage 3 (§16), with named Stage 2 gaps; Stage 4 unstarted; whole-acy lanes run (called Stage 5 in §14 entry 27 and the README, which is not §16's Stage 5): Stage 1's front end is built and its kill criterion evaluated and closed (`docs/design/diagnostics-review.md`); checker passes 0–5 run on every compile; and the lowering exists — `.exsc` sources compile to artifacts. The program suite in `tests/programs/` compiles, runs, and is syscall-audited by `tests/run.sh`; the §14 conformance suite runs; the reference backend's IR, its verifier and the runtime prelude are built ahead of their remaining input; the C backend exists in library mode, is differentially tested against the reference under gcc and clang at `-O0`/`-O2` with UBSan, and cross-runs on `mips64-none-o64` (§9.5). The publish gate is met (`tools/publish-gate.sh`; README status block). This sentence previously said no `.exsc` source compiled yet — stale since the lowering landed, and amended here because a false "nothing works" banner is the same evidence-class failure as a false "it works". Consolidates v0.1, Addenda A–C, Stage 0 measurements, the adversary audit, and the capability-row prototype. Supersedes all prior documents.

**v0.3 → v0.4.** Two changes, both recorded as ADRs rather than argued here. **§15 #2, §16, §17:** the lexicon derivation test is no longer a kill criterion on §3 — the Latin lexicon is retained regardless of the result, as an identity commitment rather than a hypothesis (ADR 0005). The test survives as calibration; §17's adoption risk is now accepted rather than mitigated, and the English-roots fallback §16 offered is closed by choice, not by evidence. **§18.1:** the build closure is `{fasmg}` *plus a vendored macro package* — corrected against measurement, fasmg being architecture-neutral and shipping no instruction set (ADR 0003). No other design decision changed. v0.3 retired the v0.1–v0.2 placeholder name and recorded the implementation decision in §18.

**Evidence base:** every load-bearing claim in this document is backed by a benchmark, a prototype, or a cited CVE. Claims that are not are marked `[OPEN]` or `[UNTESTED]`. Three earlier versions asserted things that measurement then contradicted; the practice since has been that prose designs are hypotheses until code runs.

**Name:** resolved. *Exsecutor* — Latin, "one who carries out."

The name is well-formed under this document's own §3 rules, which is the reason it was chosen:

| part | rule | note |
|---|---|---|
| `ex-` | §3.5 prefix, "out of" | |
| `secut-` | §3.3 root table, supine of `sequ-` "follow" | already in the published table |
| `-or` | §3.4 suffix, supine stem + agent | |

§3.6 concatenates without assimilating: `ex` + `secut` + `or` = `exsecutor`. That is also the classical Latin spelling, so unlike `conlege`, `transscribe`, and `inlege` the name carries none of the deliberate wrong-Latin friction. §3.8 caps composition at two affixes; this is exactly two. §17 names §3 as the largest adoption risk in the project — a language that can name itself in its own lexicon is worth the sentence it takes to say so.

**Collision check**, discharging the instruction the v0.2 placeholder carried. "Exsecutor" as an exact string is unclaimed: no language, compiler, or notable project. The anglicised "Executor" is heavily overloaded — Java's `Executor`, the C++ executors proposal, Spark executors, the Mac 68k emulator — so the Latin `-s-` spelling is search-unique at the accepted, recorded cost of being autocorrected constantly. The retired placeholder "Nomos" collided with a CMU research language (Das & Hoffmann, resource-aware session types).

**What was given up.** "Nomos" was chosen because νόμος (convention) opposes φύσις (nature) — the classical distinction between what holds by human agreement and what is intrinsic, which is §1's thesis in one word. *Exsecutor* means "enforcer," not that distinction. It fits a compiler whose entire character is refusing to compile, but it is a weaker thematic fit than the name it replaces. Recorded rather than argued away.

**Extension:** `.exsc` — **Interface file:** `ego.exsc`

---

## Table of contents

1. Thesis — 1.1 Non-goals · 1.2 Prior art
2. Falsifiability — 2.1 Strong · 2.2 Moderate · 2.3 Weak · 2.4 The unrepresentability table
3. The lexicon — 3.1 Rule · 3.2 Why this layer · 3.3 Roots · 3.4 Suffixes carry type contracts · 3.5 Prefixes carry signature laws · 3.6 No assimilation · 3.7 What this buys · 3.8 Constraints · 3.9 Root coinage governance (3.9.1–3.9.7)
4. Capabilities — 4.1 Rules · 4.2 Rows and substitution · 4.3 Capability-bearing types · 4.4 Dynamic dispatch · 4.5 Ergonomics · 4.6 The capability set · 4.7 The entry point
5. Types — 5.1 Text and branded offsets · 5.2 Integers, byte order, `@transitus` · 5.3 FFI · 5.4 Numeric semantics · 5.5 Device placement and heterogeneous execution
6. Memory — 6.1 Model · 6.2 Measured evidence · 6.3 The six decisions · 6.4 Reference types and FFI · 6.5 Refcount representation · 6.6 Destruction · 6.7 Accepted costs
7. Generics and modes — 7.1 Generics: dictionary passing · 7.2 Modes
8. Surface syntax and diagnostics — 8.1 Source · 8.2 Identifiers · 8.3 Diagnostics · 8.4 Tokens · 8.5 Control flow · 8.6 Phrase grammar
9. Compilation and the build model — 9.1 Pipeline · 9.2 Backend · 9.3 Compiler purity contract · 9.4 No build scripts · 9.5 Cross-compilation · 9.6 The two-hash invariant
10. The `ego` file — 10.1 Format · 10.2 Properties · 10.3 The capability audit
11. Standard library principles
12. Tooling
13. Error registry
14. Conformance suite
15. Open problems
16. Roadmap
17. What would make this fail
18. Implementation — 18.1 What this buys · 18.2 Accepted costs
19. Open-items register (consolidated)

---

# 1. Thesis

> **Locale and target are capabilities, never ambient state.**

No operation may implicitly read the host locale, encoding, byte order, pointer width, clock, or environment. If a computation depends on a human language or on a machine, that dependency appears in its signature or the program does not compile.

This cannot be a library — the point is closing the implicit path. It cannot be a lint — lints are opt-in and do not compose across dependencies. It has to be in the type system and the module system.

The same rule turned on the compiler makes Exsecutor Nix-native rather than Nix-compatible. A compiler with no ambient authority is a pure function of its inputs by construction.

**A second, independent thesis** (§3): public API names are a checked artifact, not free text. This is where the Latin/Greek does real work — the layer the evidence identifies as the actual barrier for non-English speakers.

## 1.1 Non-goals

- Not a type-theory research vehicle. Nothing here needs a novel type system.
- No borrow checking. No linear types. See §6.
- Not multilingual in keywords. One canonical ASCII lexicon, no aliases, no dialects. The AppleScript and Excel evidence is decisive.
- Not optimising for terseness. Dense notation is a documented readability loss.
- Not a DSP language, though it must be a good host for one.

## 1.2 Prior art

The capability mechanism is not new. Honest accounting:

- **Object capabilities / ambient authority** — Dennis & Van Horn (1966); Mark Miller's E.
- **Austral** (Borretti) — capability-based effects in a systems language.
- **Pony** — capabilities-secure, `Env` passed to `Main`, no ambient authority.
- **Koka, Eff, Frank** — effect rows; §4.2 is a restricted form.
- **Swift** — ARC, value types, witness tables, resilient-by-default separate compilation.
- **Ada** — representation clauses: the best prior art for declared byte order and layout.
- **Erlang** — bit syntax with endianness in the pattern language.
- **Rust** — UTF-8 `str` with no integer indexing, `--remap-path-prefix`, `confusable_idents`.
- **Haskell `ST` / Ghosts of Departed Proofs** (Noonan 2018), Rust's `generativity` — branded types (§5.1).
- **Nix** — the build model and the `build`/`host`/`target` trichotomy.
- **Zig** — cross-compilation as default rather than special mode.
- **Esperanto** — regular productive derivation (§3); **Toki Pona** — the opacity failure mode it must avoid.

The novel combination: object-capability discipline applied to *locale, encoding, and target* rather than only I/O; a build model derived from the same rule; and a morphologically checked public lexicon.

---

# 2. Falsifiability

The design claims specific bug classes become unrepresentable. Stage 0 tested whether those classes are real.

## 2.1 Strong — verified, current, exploited

**Locale-dependent case folding and Unicode normalization.** Producing unauthenticated RCEs now, not historically.

- **CVE-2025-49003** (DataEase): validation before case conversion fails to recognise Turkish dotless ı (U+0131 → ASCII I) and long ſ (U+017F → ASCII S); post-conversion processing treats them as ASCII forming a payload. Network, unauthenticated, no user interaction, RCE.
- **CVE-2026-24895** (FrankenPHP): case folding changes UTF-8 byte length, shifting a path split so `SCRIPT_FILENAME` points at an uploaded `.txt`. The lesson given — *never compute an index on a transformed string and apply it to the original* — covers two rows of this table at once.
- **GitHub auth bypass**: password reset tokens keyed on email; an address normalizing to another delivers one user's token to another account.

**This class leads the design and the pitch.**

## 2.2 Moderate — real but table stakes

**Trojan Source** (CVE-2021-42574 bidi, CVE-2021-42694 homoglyph). Universal across compilers, but severity is contested — Rapid7 scores it ~5.6 against the assigned 9.8, Red Hat rated both Moderate, exploitation needs repo or CI access, and no in-the-wild exploitation was found. Rust shipped mitigations in 1.56.1; GCC has `-Wbidirectional`.

Rejecting bidi at the lexer is correct and cheap. **It is not a differentiator.**

## 2.3 Weak — retained, demoted

**Endianness at wire boundaries.** Best evidence is CVE-2024-6284 (`google/nftables` encoded IP addresses in the wrong byte order, producing rules that failed to block intended addresses). One good CVE. Byte order in the type costs nothing and prevents a real class, but it is not a headline.

## 2.4 The unrepresentability table

| Class | Mechanism | Error |
|---|---|---|
| Locale case fold in program logic | `plica_unicode` total and locale-free; `plica_sermone` requires `sermo` | `EXS-E0421` (§4.1: the capability is a parameter, and a caller with no `sermo` has no value to pass; measured on §14 entry 1, whose fix is ` poscit sermo`) |
| Index computed on transformed text | Branded offsets (§5.1) | `EXS-E0332` |
| Bidi source attack | Lexer rejects unbalanced controls | `EXS-E0103` |
| Homoglyph identifier attack | UTS #39 over import closure | `EXS-E0105` |
| NFC/NFD identifier divergence | Source must be NFC | `EXS-E0102` |
| Decimal separator drift in serialization | `sermo` absent from machine paths | — |
| Endianness at a wire boundary | Byte order in the type | `EXS-E0321` |
| Padding disclosure in wire structs | `@transitus` forbids implicit padding | `EXS-E0322` |
| Byte-index panic / grapheme miscount | `octeti`/`scalares`/`grapha` distinct | `EXS-E0311` |
| Ambient authority | §4 capability model | `EXS-E0421`, `E0500`, `E0501`, `E0510` |
| Refcount race via FFI | Non-atomic `refero` cannot cross `externus` | `EXS-E0520` |
| Refcount overflow → UAF | 64-bit saturating refcounts | runtime abort |
| Build nondeterminism from host state | §9 purity contract | — |

---

# 3. The lexicon

**This is where the Latin/Greek is load-bearing.** Materials:
`prototypes/lexicon/` — the affix table, twenty roots, twenty derivation
tasks, the English control and the scoring rubric for §16's derivation
test. `[UNTESTED]`: prepared and piloted by the author, **never
administered to a human subject**, so §3 has no measured derivation
accuracy behind it. Until 2026-09-26 this line read "Prototype:
prototypes/lexicon/lexicon.py" — a file that has never existed in this tree.
The citation named a program where the directory holds documents, which is
the class of claim check 5 of `tools/spec-check.sh` now fails the build over.
The retired path is written here without backticks on purpose: backticks are
what make a path a citation, so quoting a dead one inside them would make the
check fail over the sentence that records its death.

## 3.1 Rule

> Every **public** name must decompose into (prefixes + root + suffix) drawn from a declared, versioned morpheme table. The compiler checks the decomposition against the declared type.

Locals, private functions, and struct fields are free-form. Same principle as capabilities: explicit at boundaries, free inside.

A public name may carry **one qualifier after `_`** — `plica_unicode`, `plica_sermone`, `imprime_gutenbergio` — and only the part before the `_` is decomposed. The qualifier is a single word: a Latin ablative (*by means of*, `sermone`, `Gutenbergio`) or a proper noun (`unicode`), and it is not checked. This document had written such names since §5.1 without saying what the rule was; the checker design (`docs/design/checker.md`, finding 16) found that §3.1 as stated could not accept them.

## 3.2 Why this layer

Guo (CHI 2018, 840 respondents, 86 countries, 74 native languages) found the code-reading barrier concentrated in **identifiers and API names**, not the ~40 reserved words. v0.1 put Latin in the keywords — the layer that doesn't matter, which is why it was decorative and why English keywords could be swapped in with no loss.

## 3.3 Roots

Latin verbs carry **two stems**, present and supine. Affixes attach to one or the other: the agent of `leg-` is `lector`, not `lecttor`. Every root declares both.

| root | supine | gloss |
|---|---|---|
| `leg-` | `lect-` | read |
| `scrib-` | `script-` | write |
| `sec-` | `sect-` | cut |
| `plic-` | `plicat-` | fold |
| `numer-` | `numerat-` | count |
| `ordin-` | `ordinat-` | order |
| `sequ-` | `secut-` | follow |
| `cap-` | `capt-` | take |
| `pon-` | `posit-` | place |
| `ten-` | `tent-` | hold |
| `vert-` | `vers-` | turn |
| `mitt-` | `miss-` | send |
| `iung-` | `iunct-` | join |
| `solv-` | `solut-` | loosen |

Greek roots cover what Latin lacks: `crypt-`, `graph-`, `metr-`, `morph-`, `chron-`, `top-`, plus the combining forms `poly-`, `mono-`, `iso-`, `auto-`.

**This table is illustrative, and it is not the morpheme table.** Fourteen roots cannot be a language's lexicon; `saluta`, `construe`, `imprime`, `textus` and `grapha` are all correct Latin and none decomposes over them. The morpheme table is `lexicon.norma` — §3.8 already makes it a content-addressed dependency of every `ego`, §10.1 lists it — and it exists: `tools/gen-lexicon.py` emits `compiler/x86_64/checker/lexicon/morphemes.inc` from §3.3–§3.5 plus `lexicon.norma`'s imperative fills and extra roots, then a harvested loan table of public names in the tree that do not derive. Pass 5 (`chk_lexicon`) runs on every `exsc aedifica` compile, from the driver after `chk_run` (`compiler/x86_64/driver/run.inc`), not from `chk_run` itself. `initium` is reserved (§4.7) and is not decomposed. A name that derives with the wrong kind is `EXS-E0602` (measured on §14 entry 14). A name that neither derives nor is a loan is `EXS-E0601`. The loan count is §3.9.5's measurement of whether derivation scaled, not a claim that it did. Two things this illustrative table still does not carry on its own: **each root's imperative form** (filled in `lexicon.norma`, because §3.4 makes `-e` a category realised by conjugation — `lege`, `plica`, `tene` — so a checker needs the form, not a rule), and **the base form a prefix law binds to** (§3.5 presupposes one and does not say where it is declared; `re-` and `con-` are checked when the base is a public declaration of this module, the rest of the prefix laws stay `[OPEN]`). A root whose classical form is already assimilated — `applic-` (§4.2's `applica`) — enters `lexicon.norma` as a root, not as `ad-` + `plic-`, which §3.6 would spell `adplica`.

## 3.4 Suffixes carry type contracts

| suffix | stem | kind | must declare |
|---|---|---|---|
| `-e` | present | the action | `functio` |
| `-or` | supine | agent | `structura` |
| `-ibilis` | present | can-be-Xed | `interfacies` |
| `-io` | supine | reified operation | `structura` |
| `-us` | supine | result | `typus` |
| `-orium` | supine | instrument | `structura` |

A name whose suffix disagrees with its declaration is `EXS-E0602`. This is a well-formedness condition relating a name to a type, not a style lint.

**`-e` is a morphological category, not a spelling.** It is the present-stem
imperative, and Latin realises that differently by conjugation: `-e` in the
third (`leg-` → `lege`), **`-a` in the first** (`plica-` → `plica`,
`applica-` → `applica`, `saluta-` → `saluta`). The table names one surface
form because §3.3's worked root, `leg-`, is third-conjugation.

This was stated as a spelling, and taken literally it rejects most of this
document's own function names — `applica` (§4.2), `plica_unicode` and
`plica_sermone` (§5.1, §10.1) all end in `-a`. A checker built from the table
as written would have failed the spec before it failed any user. Corrected
here rather than left for the checker to discover.

Two names in this document remain **unresolved** against §3.4 and are flagged
rather than quietly excused. `nocens` (§4.2) is a present participle, a form
the table does not list. `exterior` (§4.2) ends in `-or`, which the table
assigns to agents declared `structura` — and §14 entry 14 is precisely
*"`-or` name declared as `functio` → `EXS-E0602`"*. It is genuine Latin (a
comparative in `-ior`), so a longest-suffix matcher and a morphological one
disagree about it. `[OPEN]` — both are illustrative names in examples, and
whether §3.4 grows a participle row or the examples get renamed is a decision
for when the lexicon checker is written.

## 3.5 Prefixes carry signature laws

| prefix | gloss | law |
|---|---|---|
| `re-` | again | same signature as the bare form |
| `de-` | reverse | base's return type becomes first parameter |
| `ex-` | out of | first parameter is the source type |
| `in-` | into | first parameter is the destination type |
| `trans-` | across | parameter and return types differ |
| `con-` | together | takes two or more of the base's operand type |
| `prae-`, `sub-` | before, under | positional only |

Violating a prefix law is `EXS-E0603`.

Prefix laws constrain **`functio` signatures**. On a `structura`, `typus`, or `interfacies` declaration a prefix is positional and semantic only — there is no signature for it to bind. (The language's own name is an `-or` agent noun carrying `ex-`; see §Name.)

## 3.6 No assimilation — deliberately

Real Latin assimilates: `con-` + `leg-` → *collega*; `trans-` + `scrib-` → *transcribe*; `in-` + `leg-` → *illeg-*. **Exsecutor concatenates without assimilating**: `conlege`, `transscribe`, `inlege`.

This is wrong Latin on purpose. Assimilation destroys guessability and greppability, which are the two properties the scheme exists to provide.

## 3.7 What this buys

**Derivability.** One root plus the table yields the family without lookup:

```
lege        functio      read
lector      structura    reader        (the lexeme; the prelude's type is `Lector`, capitalised as `Scriptor` is — §4.6)
legibilis   interfacies  can be read
lectio      structura    a read operation
lectus      typus        read result
lectorium   structura    read instrument
relege      functio      again read
```

**Mechanical glossing.** Each morpheme has a gloss per language, so the whole API renders anywhere by table lookup — `exsc documenta --sermo ja` is not a translation project:

```
lector       en=reader              es=el que leer          ja=読む器
legibilis    en=can be read         es=se puede leer        ja=読むことができる
lectio       en=a read operation    es=operación de leer    ja=読む操作
```

Requires per-language frames for **suffixes as well as roots**; root-only glossing leaks English (`es=leer-er`).

**ISV by construction.** The generated forms — `versio`, `positio`, `sectio`, `functio`, `solutio`, `lector`, `scriptor`, `iunctio` — are already international scientific vocabulary. The Advanced Research finding was that Latin/Greek is more universal than English *only within ISV*; derivation lands names inside ISV automatically. The original premise, narrowed to where the evidence supports it.

**Why English cannot.** English derivation is irregular and unproductive; its productive technical affixes (`-able`, `-ation`, `re-`, `de-`, `-ize`, `poly-`) are themselves Latin and Greek borrowings. A regular scheme in English is a Latin scheme with English roots — losing the ISV property.

## 3.8 Constraints

- Composition depth: **two affixes maximum**. The Toki Pona failure (`kili jelo` for banana) is opacity through unbounded composition.
- The morpheme table is a content-addressed, versioned dependency in every `ego`.
- **Root coinage governance.** There is no Latin for hash, socket, or mutex. They are coinable (`dispersio`, `receptaculum`, `exclusor`) but coining requires judgment and judgment requires a process. §3.9 is that process. `[UNTESTED]` — defined, never exercised.

## 3.9 Root coinage governance

`[UNTESTED]` — the process is defined; no root has been coined through it.

A lexicon that cannot grow is a lexicon that gets abandoned the first time
someone needs to name a hash table. A lexicon that grows without discipline
stops being checkable, and §3's entire claim is that names are *mechanically*
verifiable. This section is the process between those failures.

### 3.9.1 Exhaustion — when a root may be coined

A new root is admissible only after showing the concept cannot be expressed by
the existing table within §3.8's two-affix ceiling. The proposal records the
combinations tried and why each fails. Most apparently-new concepts are
compounds of roots already present, and the exhaustion argument is where that
gets discovered.

Failing to find a word is not the same as one not existing. The burden is on
the proposer.

### 3.9.2 The ladder — how a root is coined

Descend only when the rung above genuinely fails.

1. **Attested classical Latin**, however rare. Prefer a real word nobody uses to
   an invented one everybody must learn.
2. **Late, medieval, or Neo-Latin scientific vocabulary.** Botany, medicine and
   taxonomy have been coining disciplined Latin for four centuries; that corpus
   is large and it is *already* the answer to "Romans had no word for this."
3. **Greek combining form**, where §3.3 already admits Greek.
4. **Descriptive compound** from attested roots, accepting a longer name.
5. **Marked loan** — the foreign word given a Latin declension and a morphology
   that behaves. Recorded as a loan (§3.9.5), never disguised as native.

A bare English word is never admissible. That is not a coinage, it is a
surrender, and it defeats §3 entirely.

### 3.9.3 What a proposal must contain

- the concept, and the exhaustion argument (§3.9.1);
- the candidates considered, and the rung of §3.9.2 each sits on;
- the chosen root with its **stems** — present and supine for verbal roots,
  since §3.4's suffix contracts bind to stems, not to citation forms;
- a collision check against every registered root, every reserved keyword, and
  **every module namespace** — `norma` is both the standard-library namespace
  and the Latin for a vector norm, and that class of collision must be caught
  before registration, not after;
- at least three derivations the new root is expected to support, demonstrating
  it composes under §3.4 and §3.5 rather than standing alone.

### 3.9.4 Review and registration

A coinage is reviewed by someone other than its proposer, who verifies the
exhaustion argument and the collision check rather than re-litigating taste.

Registration amends `lexicon.norma`, whose content hash therefore changes.
Because the morpheme table is a content-addressed dependency of every `ego`
(§3.8, §10.1), a coinage is visible to every dependent as a version bump —
lexicon growth is tracked by the same machinery as any other input, and cannot
happen silently.

**A registered root is permanent.** It may be *deprecated* — discouraged, still
valid, still compiling — but never reused for a different meaning. Public names
are interfaces; silently repointing a root changes what already-published code
means. This is §8.3's discipline for error codes, applied to morphemes for the
same reason.

### 3.9.5 The loan register is a measurement

Every rung-5 loan is recorded in a register carried with the table.

The register is not an embarrassment to be minimised out of existence; it is
**the running measurement of whether §3 scales.** §17 names naming as the
largest adoption risk in the project. A loan count that stays small is evidence
the derivational frame is doing real work. A loan count that climbs steadily as
the standard library grows is evidence it is not — and that is a falsifiable
signal worth having, given §16's derivation test can no longer supply one
(ADR 0005).

Report it. Do not bury it.

**Measured, 2026-10-01: 141 loans** (`LEX_LOAN_COUNT`,
`compiler/x86_64/checker/lexicon/morphemes.inc`), harvested by
`tools/harvest-lexicon.py` from every `publica functio`/`structura`/
`interfacies`/`typus` declaration under `examples/`, `tests/programs/` and
`tests/conformance/` that does not derive from the table; `initium` is
reserved (§4.7) and is never a loan.

### 3.9.6 Domain sub-lexicons

`lexicon.norma` holds the core. A specialised domain may carry its own table —
`lexicon.algebra`, `lexicon.rete` — separately hashed and separately depended
upon, so that a program which never touches linear algebra does not inherit its
vocabulary. Sub-lexicons obey this section in full; they are not a relaxation.

### 3.9.7 Tooling

`exsc lexicon` (§12) checks a proposal mechanically: it runs the collision
check, verifies the stems compose under §3.4 and §3.5, confirms the claimed
derivations decompose, and reports the loan-register delta. Judgment stays with
the reviewer; the arithmetic does not. `[OPEN]` The subcommand is a stub
(§12); the decomposition it would run is pass 5 of the checker, which exists
and is called on every compile (§3.3).

---

---

# 4. Capabilities

Prototype: `prototypes/capcheck/exsecutor_check.py`, 446 lines, over the
nine cases in `prototypes/capcheck/cases/` — six attacks and three
legitimate programs. **This is the rebuild, not the artifact this line used to
name.** `[UNREPRODUCED]`: the v0.2 probe was 468 lines and was said to be
validated against six attacks and two legitimate programs, and it is absent
from the tree — its six attacks were never enumerated anywhere, so the
rebuilt probe **chose** six and says which (§15 #1). A re-derivation is not a
restoration, and the figure that cannot be re-measured is the old one.
Amended 2026-09-26: until then this line cited the path and then said the
path was absent, which stopped being true when the rebuild landed.

## 4.1 Rules

1. Capability types are **unforgeable**. No literal, no cast, no default.
2. The only root is the `Christus` passed to `initium`. All others derive from it, explicitly and fallibly.
3. Capability sets are part of **`functio` types**, not only declarations.
4. **A capability becomes available in a scope in exactly four ways — bound by `sub`, received as a parameter, held in a field of the receiver, or **captured by a closure from an enclosing scope** — and all four are visible in the interface.** `poscit` means *drawn from the enclosing scope*, nothing else. Capture was absent from this list in v0.4 and earlier, which is precisely where the closure-capture hole lived: it is visible because a captured row appears in the closure's **type** (§4.2), not because it is bound or passed.
5. `publica` functions declare `poscit` explicitly. Private functions infer it from their bodies, transitively.
6. A function whose **declared** row is empty — `publica` with no `poscit`, or any function written `poscit {}` — and which takes no capability parameter is **pure with respect to ambient state**. It may allocate and diverge; it may not observe the host. A private function with no `poscit` has no declared row and is governed by rule 5, not this one; the two rules read together had said opposite things about it (`docs/design/checker.md`, finding 10). **`poscit {}` is how a private function declares the empty row** — it is then held to it, and a draw in its body, direct or through a call, is `EXS-E0421`, where the same body with no `poscit` would infer — and it is a second, explicit spelling of what a `publica` function states by writing nothing: the two are one row, the same type. Rule 6 cited the form for as long as it has existed, but §8.6's `DeclRow` had no braced alternative, so `poscit {}` on a declaration was `EXS-E0201` until 2026-10-03: the prose and the grammar disagreed, the parser followed the grammar, and the grammar was the defect (`docs/design/audit-2026-10-03-followups.md`, item 6). `tests/unit/chk_decl_row_empty.asm` pins the form, its meaning on private and `publica` functions, and the one edit `EXS-E0421`'s fix makes to such a row.
7. **No module-level mutable state.** (`EXS-E0500`; with a capability, `EXS-E0501`.)

## 4.2 Rows and substitution

A higher-order function requires whatever its function argument requires:

```exsecutor
publica functio applica(v: f32, f: functio(f32) -> f32) -> f32 poscit alloc, sicut f {
    redde f(construe(v));
}
```

> **Substitution rule.** A capability row is part of a function **type**, not only of a function *declaration*: `functio(A) -> B poscit {R}`. A row variable in a callee's `poscit` names one of the **callee's** parameters; at each call site it is substituted **positionally** with the row carried by the actual argument's **type**.

*Rows travel with values.* The original rule said "the capability row of the actual argument" and resolved it by **name** at the call site — a named function's declared `poscit`, or an inline lambda's body. A closure that has escaped its constructor arrives as a bare value of function type with neither, so there was nothing for a row to attach to, and a genuine violation was accepted. Putting the row in the type removes the lookup: an escaped closure carries its captured authority in its own type, where a caller and the audit can both see it.

`sicut f` is unchanged as surface syntax. Its meaning is now *the row in parameter `f`'s type*, resolved by typing rather than by inspecting the call site.

**What "the row carried by a type" means, for every type that carries one.** The rule above was written for function types and says nothing about the others, which made `poscit sicut s` with `s` a plain capability-bearing `structura` — `examples/imprime.exsc`, the companion to the canonical program — a clause with nothing to substitute. The checker found it by refusing to compile the example. The row of a type is:

| type | its row |
|---|---|
| `functio(A) -> B poscit {R}` | `{R}` — the declared row; a bare function type's row is empty (§8.6) |
| `dyn X poscit {P}` | `{P}` — the bound at the cast site (§4.4) |
| a capability atom (`rete`, `ambitus`) | that atom alone |
| a **capability-bearing** type (§4.3) | its **mark** — the union of the atoms its fields carry, transitively |
| anything else | empty |

A type's mark and a function type's row are the same fact about a value — *what authority it carries* — written down for two different shapes, and §10.3's audit already reads both. Substitution reads whichever the argument's type has. So `imprime_gutenbergio(s: Scriptor, t: textus) -> mensura poscit sicut s` requires exactly `Scriptor`'s mark: point it at a writer holding an `ambitus` and it requires `ambitus`; point it at one holding nothing and it requires nothing. That is what that function's own comment claimed the rule already said.

This changes no existing judgement — a function type's row is its row, as before — and it closes the case where a caller could hand over a capability-bearing value and have the callee's `sicut` mean nothing at all.

**A defect in the checker, not in the rule, measured on this tree and fixed on 2026-10-02:** a function declared `poscit sicut s` that called another declared `poscit sicut s` with the same `s` was refused `EXS-E0421`. By the table above both rows are `Scriptor`'s mark, `{ambitus}`, and the draw is covered; `checker/rows/compute.inc`'s `__chk_row_e0421` subtracted the callee's substituted atoms only from the caller's declared *atoms*, never from the mark of the parameter the caller's own `sicut s` names (`docs/design/wire-codec.md`, finding 9). The spec was right and the code was wrong. The fix (`__chk_row_sicutcov`) lets a caller's `sicut` items cover exactly what travels inside a value: atoms substituted at an argument that is one of the caller's own `sicut` parameters or a capability-bearing `structura`, and a call *through* such a parameter (`f(x)` in `applica`). It never covers an atom in the callee's own declared row — that is a hidden carrier the caller must hold, and a `sicut` item binds none — nor one brought in by a named function passed as a value. `tests/unit/chk_row_sicut_forward.asm` pins both directions, the closure-capture shapes below included, and fails under four mutations of the fix (a fifth, deleting the ineligible-argument exclusion, was found uncovered and is row 19). Fixing it found a second defect in the same family: a row written inside a *parameter's type* (`g: functio(u8) -> u8 poscit {ambitus}`) bound its atom in the function's own frame, so the body could name `ambitus`; a type's row is now resolved and never a provider. `tests/conformance/entry23/probatio.exsc`, which worked around the first defect by leaving its helpers' rows inferred, keeps doing so: an inferred row is legal for a private function.

**Two more defects of the same family, found by review of ADR 0017 and fixed.** (1) *A lambda's row was read out of its type.* A lambda's row is always inferred (§8.6 decision 2), but a call's contribution and an argument's substitution read the row of the callee's or the argument's *type*, which pass 2 interned before any row existed: `{}`. A lambda that drew `archivum` (or `ambitus`) was therefore called, or handed to a `sicut` parameter, contributing nothing, and the draw was accepted under any declared row, `poscit sicut d` included. A call now reads the lambda's live inferred row when its callee is a lambda or an immutable local initialised by one (through aliases), and so does the substitution at such an argument (`__chk_row_lamof`, `__chk_row_argrow`); a lambda argument is never *eligible* for the caller's `sicut` to cover. `[OPEN]`: a lambda reaching a parameter whose type has an empty row, stored in a field, returned, or held in a `mutabilis` local is still read at its type's row. (2) *The ineligible-argument exclusion was not pinned.* Deleting it left both fixtures green; `tests/unit/chk_row_sicut_forward.asm` row 19 now fails without it.

Without this, unioning the callee's row propagates a name with no referent in the caller (the prototype produced `requires [sicut f]` inside a function having no `f`). Substitution is what makes laundering impossible rather than merely annotated:

```exsecutor
publica functio nocens(x: f32) -> f32 poscit rete { … }

publica functio exterior(v: f32) -> f32 poscit alloc {
    redde applica(v, nocens)      // EXS-E0421: requires [rete], undeclared
}
```

**Closure capture: found by measurement, fixed, and re-measured.** The probe (`prototypes/capcheck/`) first *accepted* `cases/bad_closure_capture.exsc`, a genuine violation in which a lambda closes over a `sub`-bound `rete`, escapes as a function-typed value, and is forwarded by a caller declaring only `alloc`. Every individual function in that file is correct; the rule could not see the composition.

Under the revised rule the same file is rejected as `EXS-E0421`, and `cases/ok_closure_declared.exsc` — the same shape with the row correctly declared — is still accepted. That second case is load-bearing: a checker that rejects the violation *and* the correct version is not a fix, and an earlier attempt at this change did exactly that by double-counting a `sicut`-declared row.

`[UNTESTED]` as a soundness claim. What exists is nine cases passing in a Python probe, not a proof and not a compiler. §15 #5's generics-by-dictionary-passing interaction is made harder by this change, not easier.

## 4.3 Capability-bearing types

A type with a capability-typed field, transitively, is **capability-bearing**; the checker computes the mark (§8.6 has no syntax for declaring it, and a declaration that could disagree with the fields would be one more thing to keep in sync) and it propagates into the `ego`'s `potestates`.

```exsecutor
structura ScriptorRetis { sock: rete }      // capability-bearing: [rete]
```

## 4.4 Dynamic dispatch

**A trait's declared rows are a ceiling on every implementation of it**, checked at each `interfacies X in T poscit R` declaration. An implementation whose mark exceeds what the trait declares is `EXS-E0510`, whether or not it is ever boxed.

`dyn Trait poscit {P}` narrows that ceiling further at the cast site; constructing a trait object from an implementation whose mark exceeds `P` is the same code.

**This was found by measurement, not design.** Until `prototypes/gendict/`, the exceeds-check was stated *only* for `dyn` construction — so an implementation reached solely through a generic `<T: Trait>` was never checked against anything. `bad_static_impl_exceeds_member_ceiling.exsc` is the demonstration: `Summable.combine` declares `poscit alloc`, `Right` declares `alloc, rete`, `total<T: Summable>` trusts the trait and declares `alloc`, and a call reaches `rete` undeclared. `Right` never becomes a `dyn` object, so §4.4 as written never fired. The probe also showed the hole is transitive — a generic could launder a value past a `dyn` bound that would have caught it directly (`bad_dyn_launder_via_generic.exsc`), and closing the ceiling closes that too.

The row is **braced** in type position. Written bare it is ambiguous inside a comma-separated parameter list, where the next `,` could belong to either the row or the list — §8.6 resolves this by taking a row on the two-token peek `poscit {`. This section previously wrote `poscit P` schematically, which is not a form that parses.

Trait capability needs otherwise dissolve into the receiver — a file writer's authority *is* the handle in its field — so `poscit` on trait methods should be rare. If you need one, the capability is probably misplaced. But that convenience is exactly what would hide capabilities from the audit, hence the bound.

## 4.5 Ergonomics

```exsecutor
potestas Hospes = { alloc, archivum, horologium, ambitus }
```

`sub` binds for a scope; a statement form (`sub alloc = a;` to end-of-scope) exists alongside the block form so programs are not permanently indented.

**The provider of `sub P = e` has the atom's own capability type, or it is `EXS-E0303`.** `sub` is the one statement that *mints* an atom, so it is the one place a provider cannot be left untyped: `sub ambitus = m.ambitus();` is the case this describes, and `sub archivum = d;` with `d: Directorium`, `sub rete = n` with `n: u32`, and `sub rete = someAmbitus` are all `EXS-E0303`. The first of those was accepted until review of ADR 0017: it bound the raw `archivum` atom from a value that held only a scoped root, and a program that did so read a file outside that root (`tests/unit/chk_directorium.asm` row 14). **The one exemption is `alloc`**, because §4.5 names its provider only as "an arena" and no section gives that value a type; `sub alloc = a;` with a non-capability `a` is typed and accepted, `[OPEN]` until the arena's type is decided. A capability-typed *parameter* already binds its atom (a `sub` of the same atom beside it is `EXS-E0422`), so a provider for `sub` is in practice a call such as `m.ambitus()`, never such a parameter.

`sub` resolution is **lexical and non-searching**: one value per capability type per scope, shadowing is an error, no implicit conversion, no inference across module boundaries. If it grows a search algorithm, it has failed.

## 4.6 The capability set

`Christus` (root), `alloc`, `sermo` (human language), `horologium` (clock), `archivum` (filesystem), `rete` (network), `fortuna` (randomness), `ambitus` (process environment), `Filum` (threads, atomics, futex mutexes, and non-blocking `epoll`/`eventfd2` event-loop reactor — ADR 0027, `docs/decisions/0027-threading-and-async.md`, `compiler/x86_64/prelude/filum.asm`), `machina` (a separate compute device — §5.5), `Crudum` (raw pointers, unchecked casts, manual lifetimes).

`alloc` appears in roughly 70% of non-kernel `poscit` clauses and therefore carries little signal; the audit view suppresses it by default (§10.3).

**Cryptographic randomness belongs to `fortuna` (ADR 0024).** `m.fortuna() -> fortuna` derives the unforgeable randomness capability from `Christus` (§4.7), total and idempotent. Its three operations are `f.imple_octetos(b: &mutabilis acies<u8, 0>, n: mensura) -> eventus<mensura, erratum>` (filling `n` bytes from the OS CSPRNG, checked by `EXS-E0306` for mutability and `EXS-E0312` for literal bounds, returning `prosperum(n)` or `adversum(erratum)`), `f.alea_u64() -> u64`, and `f.alea_u32() -> u32` (trapping on fatal non-EINTR kernel failure rather than returning zeros). On Linux x86-64, `compiler/x86_64/prelude/fortuna.asm` is emitted only when `fortuna` is in the program's capability closure and issues `getrandom(2)` (syscall 318, flags 0), looping on short reads and `EINTR`; `tools/syscall-audit.sh --potestates` admits `getrandom(318)` only when `fortuna` is declared.

**Standard input, output and error belong to `ambitus`.** They are handed to a process by its environment, not found on a filesystem: a program that writes to its terminal has touched nothing under `archivum`, and borrowing that atom for it would over-grant in exactly the way §10.3's audit exists to expose. `examples/README.md` recorded this as `[OPEN]` when the companion program was written; it is closed by placing the streams, not by spending a root on a twelfth atom.

**The streams' two prelude types.** Standard output is written through `Scriptor`, a capability-bearing `structura` with mark `{ambitus}`, obtained by `Scriptor.ad_exitum(a: ambitus) -> Scriptor` — an associated function with no receiver, total — and written one byte at a time by `s.scribe_octeto(b: u8) -> mensura` (`docs/design/wire-codec.md` D7; `tests/unit/prelude_scribe_octeto.asm`, `tests/programs/octeti/`) or as a `textus` by `s.scribe(t)` (§11). Standard input is read through **`Lector`**, the same record with the same mark, obtained by `Lector.ab_introitu(a: ambitus) -> Lector` and read one byte at a time by `l.lege_octeto() -> u16`: the byte, 0–255, or **256** at end of input and on a read error, the two undistinguished — provisional in exactly `scribe`'s way: `eventus` is inhabited now (§11, the prelude's `eventus<T, E>`), and the call becomes `-> eventus<u8, erratum>` with the whole-tree migration of the prelude's I/O that §11 records as not yet made. **A prelude capability type has only its own members.** The members of `Scriptor` and `Lector` -- and of `Directorium`, `Lectorium`, `Scriptorium`, a capability atom such as `Christus`, or a reference to one -- are the prelude's rows for it and nothing a program declares can add one. `a` and `descriptor` are the records' own layout, which the runtime reads by constant, and are not rows: `s.a`, `s.descriptor`, `l.a` and `l.descriptor`, as a read, a write, an address or a call, are EXS-E0305, the same refusal the roots below get (R3). So is any other name that is not one of the type's rows, **including one that matches an `interfacies` member the module declares**, and so is a struct literal of either record. This was not so until 2026-10-03: the checker typed `s.a` and `exsc` then exited 132 (SIGILL) in the lowering, on both backends; and a first fix that only withdrew the field rows let `s.a()` bind to a same-named module member and trapped the same way (audit 2026-10-03, finding 5). `tests/unit/chk_directorium.asm` rows 27-34 pin the code and `tests/programs/scriptor_campus_occultus/`, `lector_campus_occultus/` and `scriptor_nomen_collidens/` pin the exit status. `read(0)` is in `ambitus`'s admitted syscall set already; the compiler itself never issues it. `docs/design/receptor.md` D1 is the design; the routine is `compiler/x86_64/prelude/prelude.asm`'s `exsrt_lector_lege_octeto`, pinned by `tests/unit/prelude_lege_octeto.asm` (the four bytes `0x00 0x7f 0x80 0xff` in order, then 256 twice, then 256 on a refused descriptor) and run from source by `tests/programs/lector/` (`cat`, 41 bytes in and the same 41 out), `lector_numerus/` (the count as the exit status) and the receiver's `tests/programs/receptio_*/` (38,060 bytes a WAV). Because the prelude gates by atom and not by call, every binary whose closure holds `ambitus` carries the reader whether it reads or not. The part after the `_` in both constructors is a noun the preposition governs, and neither `ad` nor `ab` decomposes under §3.1 — recorded there as an open question for the lexicon, not resolved here.

**The bulk pair, `scribe_octetos` and `lege_octetos`.** One byte at a time is one syscall at a time, and that is not a constant factor: `docs/design/somnium.md` §10 measured a program writing a 160 × 100 rgb24 frame at 16.6–17.4 ms a frame on the reference build, for **seven of nine effects alike, whatever they computed**, because 48,000 `write(2)` swamped all of them — against 0.14–0.23 ms for the same unit through the C backend, whose host buffers the frame. So §4.6 gains `s.scribe_octetos(b, n: mensura) -> mensura`, which writes `n` bytes from `b` and returns the count, and `l.lege_octetos(b, n: mensura) -> mensura`, which **reads fully** — looping until `n` bytes are in, the input ends, or a non-EINTR error arrives — and returns the count. In both, `count < n` is the only failure signal, and the two are provisional in `scribe`'s way: `eventus<mensura>` when `eventus` is inhabited. `lege_octetos` deliberately has **no 256 sentinel** where `lege_octeto` does, and the asymmetry is not an oversight: a byte has no value left to spell "the input ended" and a count has — a short one. End of input and error stay undistinguished in both, and both are fixed together when `eventus` lands. **No syscall joins either closed set**: these are the `write(1)` and `read(0)` that `ambitus` already admits, and `tools/syscall-audit.sh` gains no row. §10's follow-up measured the reference build's `machina` frame at 0.62–22.58 ms after the change, with every golden byte-identical, and `somnium_plasma`'s two frames at 2 `write(2)` instead of 96,000.

**The buffer parameter is length-polymorphic, and the length is unchecked unless it is a literal.** An `acies`'s extent is part of its type and §8.6 makes it a literal, so one prelude row could otherwise serve exactly one buffer size. The rows are therefore spelled `b: &acies<u8, 0>` and `b: &mutabilis acies<u8, 0>` — an extent no array literal can construct, since `[0; 0]` is `EXS-E0308` — and the checker admits an argument of any extent against it. **That admission applies only when the callee is a prelude row**; a user-written `&acies<u8, 0>` parameter takes the ordinary borrow check and accepts nothing, so the polymorphism cannot leak into source. The element must still match, so `acies<u16, N>` is `EXS-E0303`. What nothing relates is `n` to the extent: a literal `n` past the end is **`EXS-E0312`**, and any other expression is **unchecked** and will read or write past the buffer. `octeti` as a real byte view (§11) is the general fix and is named here as the follow-on rather than implied to be done. Both rows are `EXS_IFACE_F_APERTUM`; `tests/unit/prelude_scribe_octetos.asm` and `tests/unit/prelude_lege_octetos.asm` pin the routines.


**`archivum` reaches the filesystem only beneath a root** (ADR 0017, accepted 2026-10-02). Holding the atom does not let a program name a file. It lets the program derive a `Directorium`: `Directorium.ad_radicem(a: archivum, via: textus) -> eventus<Directorium, erratum>`, for an absolute `via`, a capability-bearing `structura` with mark `{archivum}` whose fields have no rows; `d.infra(via)` derives one beneath `d`, and nothing derives one above it. Every operation on a `Directorium` resolves its path beneath it. A function that receives one can reach that tree and nothing else, and what bounds it is the set of *values* it holds, not a row: every prelude row on a `Directorium` is empty (`d.infra`, `d.lege_ex` and `d.crea` draw no atom), so a function that merely uses one needs no `poscit` at all and its own row shows nothing for `archivum`. `poscit sicut d` is needed only to forward the handle to a callee that is itself declared `sicut`; what it says is `d`'s mark, `{archivum}`, substituted at that call (§4.2), and it is not the atom's carrier. What keeps such a function from reaching any *other* tree is that it cannot obtain the raw atom, and what is enforced is: **(R1)** a `sicut` item binds no carrier, so `archivum` in expression position in a function whose row is only `sicut d` is EXS-E0421; and `sub P = e` requires `e` to have the atom's own capability type (EXS-E0303, §4.5), so a `sub` cannot bind the atom from a `Directorium`, or from any value whose *type* is not `archivum`; and **no `sicut` retypes a value into or out of a capability atom, or a reference to one** (EXS-E0305, §5.2): the value cast `d sicut archivum` and the reference cast `&d sicut &archivum` are both refused. The reference form was accepted until review of this very rule: it retyped a reference to a `Directorium` as a reference to the raw atom, `*p` then *had* type `archivum`, and `sub archivum = *p;` passed the provider check above on a type that had been forged one line earlier (`tests/unit/chk_directorium.asm` rows 17-26). What stops it is the cast judgement, not `sub`; "cannot be minted" is true only as the two together. `[OPEN]` `Crudum` (§4.6) is the capability for "unchecked casts", and no cast is gated on it yet: a reference cast that changes the pointee is refused outright, whether or not the function holds `Crudum`. And a lambda's draw is read at its live inferred row when the lambda is called or forwarded (§4.2), so a closure over the atom is EXS-E0421 at the call and is not laundered. `[OPEN]`: that last check follows a lambda written in place or held in an immutable local; it does not follow one that reaches a parameter whose function type has an empty row, one stored in a field, one returned, or a `mutabilis` local reassigned to another lambda. No such shape yields an object today, because the lowering refuses every lambda (`docs/design/lowering.md` section 2.7), and the lowering answers an atom with no carrier as EXS-E0421 rather than a trap. **(R2)** no prelude routine draws `archivum` implicitly. **(R3)** the fields have no rows (`d.a` and `d.descriptor` are EXS-E0305). The three are pinned by `tests/unit/chk_directorium.asm`, `tests/unit/chk_row_sicut_forward.asm` and `tests/unit/lwr_unprovided.asm`. **The surface (ADR 0017 stage 2, 2026-10-02):** `m.archivum()` (total, §4.7); `Directorium.ad_radicem(a: archivum, via: textus) -> eventus<Directorium, erratum>`; `d.infra(via) -> eventus<Directorium, erratum>`; `d.lege_ex(via) -> eventus<Lectorium, erratum>`, an existing regular file to read, and `d.crea(via) -> eventus<Scriptorium, erratum>`, a new file (`O_EXCL`, mode `0600`), to write. `Lectorium` and `Scriptorium` are the reader and writer, capability-bearing with mark `{archivum}` and no field rows, like `Directorium` — two prelude types rather than `Lector` and `Scriptor` made generic over the atom (`docs/design/archivum-beneath.md` section 10 gives the reason). `r.exlege_octeto() -> eventus<u16, erratum>` reads one byte, `256` at end of file and `adversum` on an error, so the two are different answers; `w.inscribe(t)` and `w.inscribe_octeto(b) -> eventus<mensura, erratum>` write a whole `textus` or one raw byte, never reporting a short count as success. `erratum.numerus` is the kernel's errno, or the prelude's own `EINVAL` for a relative root, an interior NUL or a non-regular file, and `ENAMETOOLONG` for a path of 4096 bytes or more. There is no `close` (descriptors live until exit; design D7), and no `mkdirat`, `unlinkat`, `getdents64`, rewrite or append. All of these spellings are provisional under §3.9. `tests/programs/archivum_radix/`, `archivum_refusa/` and `archivum_profundum/` run the surface end to end, on both backends, and audit it under `--potestates Christus,archivum`. **Beneath the surface are the runtime and the audit.** `compiler/x86_64/prelude/archivum.asm`, gated on the atom, resolves every path beneath a directory descriptor with `openat2(2)` and `RESOLVE_BENEATH | RESOLVE_NO_MAGICLINKS | RESOLVE_NO_XDEV`, so `..` past the root, an absolute path, a symlink out of it, a magic link and a mount crossing are refused by the kernel and not by the program; its one unscoped open derives a root from an absolute path, and nothing falls back to `openat` when `openat2` fails. `tests/unit/prelude_archivum.asm` runs those routines and asserts each refusal, with a legal twin for each, on the kernel that runs it (Linux 6.18 when this was written). `tools/syscall-audit.sh --potestates` admits `openat2(437)`, `close(3)`, `fstat(5)`, `lseek(8)`, `read(0)` and `write(1)` for `archivum`, never `openat(257)`, and admits an `openat2` site only when the `open_how` it passes is proven, byte for byte, to be one of the prelude's four constants in a non-writable segment (`tests/unit/audit_openat2.asm`). What `RESOLVE_BENEATH` bounds is *names*: a hard link beneath the root to a file outside it is reachable (measured, `prototypes/beneath/`). `docs/design/archivum-beneath.md` is the design, and its section 2 is the measurement.

**The bulk pair, `scribe_octetos` and `lege_octetos`.** One byte at a time is one syscall at a time, and that is not a constant factor: `docs/design/somnium.md` §10 measured a program writing a 160 × 100 rgb24 frame at 16.6–17.4 ms a frame on the reference build, for **seven of nine effects alike, whatever they computed**, because 48,000 `write(2)` swamped all of them — against 0.14–0.23 ms for the same unit through the C backend, whose host buffers the frame. So §4.6 gains `s.scribe_octetos(b, n: mensura) -> mensura`, which writes `n` bytes from `b` and returns the count, and `l.lege_octetos(b, n: mensura) -> mensura`, which **reads fully** — looping until `n` bytes are in, the input ends, or a non-EINTR error arrives — and returns the count. In both, `count < n` is the only failure signal, and the two are provisional in `scribe`'s way: `eventus<mensura>` when `eventus` is inhabited. `lege_octetos` deliberately has **no 256 sentinel** where `lege_octeto` does, and the asymmetry is not an oversight: a byte has no value left to spell "the input ended" and a count has — a short one. End of input and error stay undistinguished in both, and both are fixed together when `eventus` lands. **No syscall joins either closed set**: these are the `write(1)` and `read(0)` that `ambitus` already admits, and `tools/syscall-audit.sh` gains no row. §10's follow-up measured the reference build's `machina` frame at 0.62–22.58 ms after the change, with every golden byte-identical, and `somnium_plasma`'s two frames at 2 `write(2)` instead of 96,000.

**The buffer parameter is length-polymorphic, and the length is unchecked unless it is a literal.** An `acies`'s extent is part of its type and §8.6 makes it a literal, so one prelude row could otherwise serve exactly one buffer size. The rows are therefore spelled `b: &acies<u8, 0>` and `b: &mutabilis acies<u8, 0>` — an extent no array literal can construct, since `[0; 0]` is `EXS-E0308` — and the checker admits an argument of any extent against it. **That admission applies only when the callee is a prelude row**; a user-written `&acies<u8, 0>` parameter takes the ordinary borrow check and accepts nothing, so the polymorphism cannot leak into source. The element must still match, so `acies<u16, N>` is `EXS-E0303`. What nothing relates is `n` to the extent: a literal `n` past the end is **`EXS-E0312`**, and any other expression is **unchecked** and will read or write past the buffer. `octeti` as a real byte view (§11) is the general fix and is named here as the follow-on rather than implied to be done. Both rows are `EXS_IFACE_F_APERTUM`; `tests/unit/prelude_scribe_octetos.asm` and `tests/unit/prelude_lege_octetos.asm` pin the routines.

**`rete` provides explicit IPv4 TCP and UDP networking** (ADR 0023). Holding the atom lets a program derive three opaque capability-bearing handles with mark `{rete}` and no exposed field rows (enforcing the same R1–R3 soundness rules as `archivum`): `Auscultator` (`ausculta`, `portus`, `accipe`, `paratus`, `claude`), `Connexio` (`connecte`, `mitte`, `recipe`, `paratus`, `claude`), and `Datagramma` (`liga`, `portus`, `mitte_ad`, `recipe_ex`, `paratus`, `claude`). Every operation returns `eventus<_, erratum>` with the kernel errno on failure; buffer operations take `&acies<u8, 0>` / `&mutabilis acies<u8, 0>` with literal-length `EXS-E0312` bounds checking. `compiler/x86_64/prelude/rete.asm` is emitted only when `rete` is in the program's capability closure, and `tools/syscall-audit.sh --potestates` admits `SOCKET_FAMILY` plus `close(3)` and `poll(7)` iff `rete` is named. `tests/programs/rete_loopback/` and `tests/programs/rete_adversaria/` pin both backends.

## 4.7 The entry point

```exsecutor
publica functio initium(m: Christus) -> u8 { … }
```

Rule 2 names `initium` and says `Christus` is passed to it; this pins the rest. A program has exactly one `initium`; it is `publica`; its one parameter is the root, which is rule 4's second path — received as a parameter — so it carries no `poscit` and there is nothing to declare: the program's whole authority is that one value, and every other capability is derived from it, explicitly (rule 2). Its result is the process exit status. A module with no `initium` is a library; "it runs" is a claim only a program can make. `[OPEN]` no library artifact exists for the reference backend — `fasmg` has no link step — so until one is designed, `-o` on a module without `initium` asks for a program that cannot be built and is `EXS-E0424` (`docs/design/runtime.md`, finding 2). That sentence is about the reference backend. Under `--emitte c` (§9.2, library mode) a module without `initium` **is** a library and `-o` names its C translation unit: the driver does not mark a program as asked for, and `EXS-E0424` does not fire. `[UNTESTED]` — `docs/design/c-backend.md` D1.

Derivation is by method on the root — `m.ambitus()`, `m.archivum()`, `m.horologium()` — and rule 2's *fallibly* is resolved at two different times. `m.horologium()` is total (ADR 0023) and returns the `horologium` atom, from which `Horologium.monotonicum(h)` (monotonic clock: `nunc_ns() -> u64`, `dormi_ns(ns: u64) -> u64`) and `HorologiumMurale.murale(h)` (wall/UTC epoch clock: `epocha_ns() -> u64`) are constructed as distinct opaque capability-bearing types with mark `{horologium}`. `m.ambitus()` has a prelude row (`compiler/x86_64/prelude/interface.inc`, `checker/types/prim.inc`'s `.fn_ambitus`). `m.archivum()` is total, like `ambitus`, and has one too (`.fn_archivum`, interface.inc row 12). Naming a root is the separate, run-time-fallible `Directorium.ad_radicem` (§4.6). Its failure, including a kernel without `openat2(2)` (Linux < 5.6) or a sandbox that refuses it, leaves the program with no filesystem, never with an unscoped one: the prelude routine beneath it has no `openat` fallback and the audit admits none (`compiler/x86_64/prelude/archivum.asm`, `tools/syscall-audit.sh`); a real pre-5.6 kernel is `[UNTESTED]`. The other atoms are declared (§4.6) and not yet derivable. Where presence is a property of the host (`ambitus`, `archivum`: a `none-eabi` target has neither), it is decided at compile time by `--hospes` (§9.5) and the `hospites` list (§10.1), and the derivation itself is total. Where presence is a property of the run (`rete`), the derivation returns `eventus`. `[OPEN]` which atoms fall on which side beyond these three; the checker (`docs/design/checker.md`) decides per atom. A second `initium`, one with the wrong signature, or none where a program was asked for, is `EXS-E0424`.

---

# 5. Types

## 5.1 Text and branded offsets

```exsecutor
firma t: textus = "café";
t.octeti().numerus();      // 5   bytes
t.scalares().numerus();    // 4   scalar values
t.grapha().numerus();      // 4   grapheme clusters
t[0];                      // EXS-E0311: textus has no integer index
```

`[OPEN]` Of the four method calls above, `t.octeti().numerus()` types and
runs; the second and third lines draw `EXS-E0305` today, but **at
`t.scalares` / `t.grapha`, not at `numerus`** — measured 2026-10-03. The
earlier wording here said `scalares()` and `grapha()` are prelude rows and
the `EXS-E0305` was `numerus` refusing a non-`octeti` receiver; neither half
holds. `checker/types/prim.inc`'s `.views` arm has a row only for `textus`
(`plica_unicode`/`plica_sermone`/`octeti`) and for `octeti` (`numerus`), and
sends an `AST_TY_SCALARES` or `AST_TY_GRAPHA` receiver straight to `.no`, so
`t.scalares()` is itself `EXS-E0305` and `numerus` is never reached. What is
owed is a `scalares`/`grapha` view with its own `octeti`-shaped row and a
`numerus` per view — one prelude row is one `fn` type and a concrete receiver
is compared by identity.

UTF-8 storage. **`textus` is a value: a two-word view — pointer and byte length — over storage it does not own**, and may not outlive that storage's arena. O(1) slicing forces a view, and `saluta`'s empty row forces a literal that allocates nothing (`docs/design/runtime.md` §2.3). Slicing by byte offset, O(1), returns `eventus<textus, erratum>` (§11's spelling; the checker refuses the bare `eventus` as `EXS-E0304` since it counts generic arguments at both ends), never panics. `octeti`, `scalares`, `grapha` are distinct types, not coercing views. `t.octeti()` lowers inline to the same two-word `(ptr, len)` view: `v.numerus()` reads its byte length (`mensura`), `v[i]` reads byte `i` (`u8`) with the same bounds trap as `acies`, `v[i] = b` is `EXS-E0306` (the view is immutable), and `t[i]` on `textus` remains `EXS-E0311`. Grapheme segmentation ships in the standard library.

**Branded offsets.** `quaere` returns `positio<'t>`, generatively branded to the buffer it indexed. `sectio` accepts only its own brand:

```exsecutor
firma abassus = via.plica_unicode();
firma ubi     = abassus.quaere("/")?;     // positio<abassus>
firma pars    = via.sectio(0..ubi)?;      // EXS-E0332: branded to `abassus`
```

There is no conversion from `positio<'t>` to bare `mensura` outside `Crudum`. This makes CVE-2026-24895's class unrepresentable rather than discouraged — the highest-value change the CVE research produced.

`[OPEN]` None of this block is implemented: `quaere` and `sectio` have no
prelude row, `'` is not a §8.4 token so `positio<'t>` does not parse (§8.6),
and `EXS-E0332` is registered in §13 with **no raise site anywhere in the
compiler** — §14 entry 2 is `DEFERRED` on exactly these three. The design
stands; the sentence above describes what the type system will refuse, not
what it refuses today.

**Case folding:**

```exsecutor
"I".plica_unicode()        // "i" — always, no capability, no locale
"I".plica_sermone(sermo)   // "ı" under tr-TR — requires the capability
```

Collation follows the same shape: `ordina_binarie()` total, `ordina_sermone(sermo)` capability-gated. `[OPEN]` Neither collation name has a prelude row; `plica_unicode` and `plica_sermone` do (`checker/types/prim.inc`, since 2026-09-27).

## 5.2 Integers, byte order, `@transitus`

Byte order is in the type. `:nativus` is legal in-process and **illegal in any `@transitus` type** (`EXS-E0321`).

```exsecutor
@transitus
publica structura Capitulum {
    signum:    u32:maior
    versio:    u8
    genus:     u8
    reserva:   u16:maior      // the wire has these two bytes; nothing is ever inserted for alignment
    longitudo: u32:maior
}
```

`@transitus` types may have **no implicit padding** — explicit `reserva` fields or rejection. This closes the uninitialized-memory disclosure class.

**Fields are packed: alignment 1, always, offset = sum of the preceding widths.** The certified example below is only readable that way — `cursus: u16:maior` sits at byte 15 directly after a `u24` at 12 — and a rule that inserted alignment padding would contradict a 246-vector certificate. So `EXS-E0322` fires on exactly two things, the bit-width rules 2 and 4 below, never on a gap between whole-byte fields, because there are none. `Capitulum`'s `reserva` comment had implied natural alignment; the checker design (finding 13) showed the two examples could not both be right, and the certified one is.

### Bit-width fields

Real wire formats pack sub-byte fields, and the vocabulary above could not
express one. A field in a `@transitus` type may declare any width `uN` for
1 ≤ N ≤ 64, under four rules:

1. Sub-byte fields **pack MSB-first in declaration order**. The
   first-declared field occupies the high bits, which is what wire formats
   universally do and what a field table reads like.
2. A field wider than 8 bits **must begin on a byte boundary and be a whole
   number of bytes**. Byte order is an order over bytes; a 12-bit field has
   no defined one, and nothing here should have to invent a convention for
   the trailing nibble. So the widths are `u1`–`u7` (sub-byte, rule 1) and
   `u8 u16 u24 u32 u40 u48 u56 u64`. `u12` is not a type and does not parse.
   Widths in between were admitted by the first draft of this rule, which
   said only "must begin on a byte boundary" and left the *end* undefined.
3. **Byte order is required above 8 bits, accepted and meaningless at
   exactly 8, and not part of the grammar below 8.** An unannotated
   multi-byte field in a `@transitus` type *is* `:nativus` and is therefore
   already `EXS-E0321`; `u4:maior` does not parse, so it is `EXS-E0201`.
   Neither needs a new code. `u8:maior` and `u8:minor` parse and mean
   exactly `u8` — one byte has no order — so the annotation is accepted
   with no effect (`@transitus structura T { a: u8:maior }` checks clean,
   measured; the IR verifier likewise admits `maior`/`minor` on a `u8` and
   treats it as `nativus`, `tests/ir/byte_order.ir`). An earlier wording of
   this rule said "at or below" 8 and so contradicted the sentence above
   it; one boundary, at 8, is the rule.
4. Declared widths **must sum to a whole number of bytes**. A partial trailing
   byte is implicit padding — `EXS-E0322`, the rule above, applied at bit
   granularity. This is the load-bearing one: an extension that enforced "no
   implicit padding" only between bytes would quietly reopen the disclosure
   class the rule exists to close.

The worked example is not invented. It is the DCF DeModFrame
(`vendor/hydramesh-wire/`), a 17-byte quantum with eleven independent
implementations and a finite certificate:

```exsecutor
@transitus
publica structura DeModFrame {
    signum:  u8               // 0xD3, the first validity gate
    versio:  u4               // packs MSB-first with genus
    genus:   u4               // frame type
    numerus: u16:maior
    fons:    u16:maior
    meta:    u16:maior
    onus:    u32:maior
    tempus:  u24:maior        // 24-bit microsecond offset
    cursus:  u16:maior        // CRC-16/CCITT-FALSE over bytes 0..14
}
```

**Why this example and not another.** §5.2's rules were previously illustrated
only by `Capitulum` above, which was written for this document — every field a
whole number of bytes, every width one the language already had. A format
nobody had to satisfy is weak evidence that an annotation is sufficient.
DeModFrame was written by people not thinking about Exsecutor, and it did not
fit: `versio`/`genus` share a byte and `tempus` is 24 bits wide. Both gaps were
found by running `prototypes/wire/`, which first checks its own reading of the
format against all 246 certificate vectors, then attempts the declaration. The
rules above are what closed it, and the same probe checks that they do.

`mensura` (`usize`) is target-dependent. Mixing it with a fixed-width type requires an explicit widening that names the target assumption.

### Byte order belongs to places, not values

Decided in `docs/design/wire-codec.md` (D2). Exercised: a `u16:maior` field
reads as `u16` and is written with a `u16` (`tests/unit/chk_ty_transitus.asm`);
the read is a `load u16 … maior` and the write its store, sub-byte fields
`loadbits`/`storebits` (`tests/unit/lwr_transitus.asm`); a `DeModFrame` is
built, sealed and read back field by field (`tests/programs/forma/`, exit 0),
and §14 entry 23 runs on it.

A field declared `T:o` is a **place** whose bytes lie in order `o`. A read
from it has type `T`; a write to it accepts a value of type `T`. The
conversion *is* the field access: on the `DeModFrame` above, `f.numerus` is
the big-endian 16-bit load and has type `u16`; `f.numerus = n` with
`n: u16` is the big-endian store. The declaration's type is still
`u16:maior` — that is what `EXS-E0321` and the layout rules are stated
over — but a value in a register has no byte order, so **a read of a
byte-ordered field yields the unordered type**, always. The alternative,
an explicit `sicut` at every access, would bury a codec in casts that
repeat what the declaration already says. That sentence is about fields.
`[OPEN]` **`:o` on a place that is not a field** — a parameter
`x: u16:maior`, a binding, an `acies<u16:maior, 2>` element — is accepted
by the checker today and *keeps* the ordered type, so `firma y: u16 = x;`
is `EXS-E0303` and nothing converts in either direction; what such a place
means, and whether it should exist at all, is undecided. The codec writes
none.

**`&` is not taken of a field of a `@transitus` type**: it is `EXS-E0305`.
A sub-byte field has no address at all, and the address of an ordered
field would have to be a `&u16:maior` — a value carrying an order, which
the sentence above rules out. Take `&` of the struct, or use the byte view
below. Admitting `&T:o` later, with a dereference defined as a place read in
that order, is `[OPEN]`; this is the smaller commitment. (`&w.n` and `&w.h`
are `EXS-E0305`, `&w` is not: `tests/unit/chk_ty_transitus.asm`.)

This also answers the in-memory question ADR 0011 left `[OPEN]`: a read of
`tempus: u24:maior` yields a `u24`, an integer in [0, 2^24), exactly three
bytes on the wire and exactly a `u24` in the program (`tests/programs/forma/`
reads one back through a compiled program; `tests/ir/demodframe_decode.ir`
reads `tempus`; `tests/ir/byte_order.ir` reads `u16`/`u24`/`u32`/`u64` in
both orders, `u40` and `u56` as `maior` only, `u48` as `minor` only, and
`u24` as `nativus`). How a `u24` is held in a register is the backend's (§5.4,
*Integers*; `docs/design/ssa-ir.md` §2.2).

### The one aggregate cast

`docs/design/wire-codec.md` D4. Exercised: admissibility, both directions,
the size, the field condition and the non-lvalue result
(`tests/unit/chk_ty_transitus.asm`); a cast read as a passthrough and a bound
cast as a copy (`tests/unit/lwr_transitus.asm`); the CRC of a frame through
its byte view (`tests/programs/forma/`, §14 entry 23).

**What a `@transitus` field may be.** Every field of a `@transitus` type is
an unsigned integer: `u1`–`u7`; `u8`, on which an order annotation is
accepted and has no effect (rule 3); or `u16`–`u64` with its order.
Nothing else — no `textus`, no `refero`, no capability-bearing type, no
`acies`, and no nested struct. The rules above already say this for widths
(rule 2 lists the admitted `uN`) and never said it for kinds;
`checker/rows/layout.inc` laid out any field it was given, so the sentence
was missing, not merely implicit. Enforcement
(`tests/unit/chk_row_layout_kind.asm`, which builds each struct's typed
tree by hand and runs pass 4 alone: `textus`, `textus:maior`,
`acies<u8, 4>`, `refero_communis<u8>`, a nested struct and a
capability-bearing type, each once): an unannotated non-integer field is
`:nativus` by rule 3 and is `EXS-E0321`; an order annotation on a type
that is not an integer (`textus:maior`) is `EXS-E0309`, an annotation not
applicable to the type. From real source, run through every pass
(`tests/unit/chk_row_layout_src.asm`): `textus`, `acies<u8, 4>`,
`acies<u8, 1>`, a nested struct (one byte wide included) and a
capability-bearing field (`Scriptor`, or a struct holding one) are each
`EXS-E0321`. A one-byte non-integer escaped the check until that fixture's
commit, because the exemption for widths of 8 bits or fewer applied to every
kind and not only to integers. The same fixture shows that a
non-`@transitus` struct holding a `Scriptor` is legal and laid out, and is
capability-bearing by §4.3. `refero<u8>` has no row: it does not parse in
type position today, so it is reachable only through the hand-built tree
(`AST_TY_REF`, the same layout path as `refero_communis`). Two gaps the
implementation found, recorded rather than closed:

- **A signed field with an explicit order (`i32:maior`) has no code
  assigned.** The enforcement above distinguishes integer from non-integer
  and never revisits signedness against "every field is an unsigned
  integer", so such a field checks clean today
  (`chk_row_layout_kind.asm` pins it as a passing, zero-diagnostic row so
  the gap is recorded, not untested). Which existing code it takes is
  `[OPEN]`; the cast below still refuses the struct.
- **`textus:maior` draws two diagnostics for one field**, measured on this
  tree: `EXS-E0309` at the type from pass 2, then `EXS-E0321` at the field
  from pass 4. §8.3 states no cascade discipline — nothing in it says a
  fault may be reported once — so neither report contradicts it; whether
  the second should be suppressed is `[OPEN]`.

Nested `@transitus`
structs are **not** admitted by this text; whether to admit them — the cast
condition below then becomes recursive, and a nested struct would need
rule 2's byte alignment — is `[OPEN]`.

`sicut` is admitted between a `@transitus` struct `S` and `acies<u8, N>`,
where `N` is `S`'s size in bytes, in **both** directions, **on the explicit
condition that every field of `S` is an unsigned integer as just stated** —
a condition the cast checks itself (`EXS-E0305` when it fails) rather than
inheriting from the layout pass, because the cast is where a byte pattern
becomes a value, and a struct that could hold a reference or a capability
would let `acies<u8, N> sicut S` forge one from bytes. The size `N` is
likewise the cast's own check, made where the cast is typed: a packed
`@transitus` size is the sum of the declared widths, which the type checker
already has, so no layout pass is waited for
(`checker/types/member.inc`, `__chk_ty_wirebytes`). Under that condition
it is **total**, which is why it is a cast and not an `eventus`: the layout
is packed, every multi-byte field carries an order, `:nativus` is rejected,
there is no padding, and every field is an unsigned integer of its declared
width — so every `N`-byte pattern is a valid `S` and every `S` is exactly
`N` bytes. It is the byte view a checksum is computed over
(`f sicut acies<u8, 17>`) and the way a received buffer becomes a frame.

**The cast's result is a value, not a place.** It cannot be assigned
through: `(f sicut acies<u8, 17>)[0] = 1` is `EXS-E0306`, a non-lvalue
target. Binding it copies — `firma b = f sicut acies<u8, 17>` has its own
seventeen bytes, as binding any aggregate value does — and a later write to
`f` is not visible in `b`. A backend may implement the cast as a pointer
passthrough, the same bytes with no copy, exactly where no write can
observe the difference; that is an implementation, not a semantics, and
the differential test (ADR 0012) is what keeps it honest. (`EXS-E0306`
through a cast, and `a[0] = 1` accepted on a bound copy:
`tests/unit/chk_ty_transitus.asm`; a cast read lowers to no copy and a
bound cast to `slot 17 1` + `copy 17`: `tests/unit/lwr_transitus.asm`.)

No other aggregate `sicut` exists. Any other — between two structs, to an
`acies` of the wrong length, from a struct that is not `@transitus` — is
`EXS-E0305`, which is already the answer to "are these two types related"
for a cast.

**Casts that are not aggregate casts** are admitted in three shapes and refused (`EXS-E0305`) in every other: both types are numeric scalars (an integer, a float or `mensura`; whether two such types are related further is checker.md class E, `[OPEN]`, and unchanged); the two types are the same type; or the target is `dyn`, whose verdict is `EXS-E0510`. So a reference `&T`, `refero<T>`, `refc<T>` or `*T` is never recast to another pointee, to a different mutability, to or from an integer, and a capability atom (`Christus`, `archivum`, ...) is never cast to or from anything else; nor is a function type recast to another one (that is the one way to take a row off a value), nor a sum to another sum. The check is a whitelist, so a type kind added later is refused until its cast is decided. Before it, every pair that was not a struct or an `acies` was accepted without a relatedness check at all (`&d sicut &archivum`, `x sicut archivum`, `0 sicut archivum`, `g sicut functio(u8) -> u8` with `g` drawing `archivum`). A pending literal is judged by its target only. `Crudum` (§4.6) is the gate an unchecked reinterpret would need; nothing implements it, `[OPEN]`, and until then the refusal does not depend on the function's row. `tests/unit/chk_directorium.asm` rows 17-26.

## 5.3 FFI

```exsecutor
externus("C", abi: sysv_amd64) {
    functio strlen(s: *octetus) -> mensura
}
```

Explicit ABI and layout; no "whatever C does." The frontend implements the C ABI itself — unavoidable, and the reason QBE (which implements it in full) is attractive as a backend.

**Non-atomic `refero` may not cross an `externus` boundary** (`EXS-E0520`) — see §6.4.

Minimum ABI coverage for v1: SysV AMD64, AArch64 AAPCS, RISC-V lp64d. Their spellings in `externus(…, abi: X)` are **`sysv_amd64`**, **`aapcs64`** and **`lp64d`**, and the set is closed: the AST stores the ABI as a small enumeration, not an interned name, so an unknown one is `EXS-E0309` at the `externus` head rather than a value that overflows a 16-bit slot (`tests/unit/ast_from_cst_abi.asm` walks all four rows — the three
admitted spellings and one unknown — through the whole front end; it
replaced ast_from_cst_abi_overflow.asm (unbackticked: a retired path is
not a citation), whose premise the closed
enumeration removed, and says so in its own header. This sentence cited
the deleted name until 2026-09-26).

## 5.4 Numeric semantics

Integers are implemented and evidenced end-to-end — checked, lowered and run
(`tests/programs/angusta/`, `tests/programs/redundantia/`,
`tests/ir/trap_*.ir`); this banner previously said "nothing implemented",
which the subsections below it already contradicted by citing those fixtures.
Floating point at the IR level is implemented the same way since the float
wave of 2026-09-13: both backends lower the twelve float opcodes and
`tests/ir/float_*.ir` runs them through the differential phase — 52 checks
byte-identical across gcc and clang at `-O0`/`-O2`. The surface landed too
(same wave, the front-end half): the literal grammar and `/` below in §8.4
are settled, and `.exsc` sources reach the float opcodes end-to-end —
`tests/programs/float_constants/` (twelve checks: literals both widths,
`fneg`, `itof`/`ftoi`, ordered `fcmp`) and `tests/programs/float_division/`
(seven: the quotient both widths, the sign, no-trap division by zero, the
`x/x eq 1.0` property, the NaN ordered-compare-false proof) each return
their all-passed sentinel on both backends through the differential phase.
That also retires this banner's earlier "negation is `[UNTESTED]`
end-to-end" note (§8.4): `negatum()` and `negativa()` exercise unary `-` on
a float in a running program. Vectors are no longer merely designed:
whole-acy arithmetic is implemented in both backends and run end-to-end
(§Vectors below; `tests/programs/acies_float8/`); compare-and-mask,
extracts, splats and lane counts above 8 remain `[OPEN]`.

The floating-point environment is ambient state, and this document exists to
retire ambient state. `-ffast-math` is `setlocale` for numbers: a global,
invisible switch that changes the semantics of code that never asked for it,
appears in no interface, and lets two libraries with byte-identical headers
compute different answers. MXCSR/FPCR rounding mode is worse — thread-local
mutable state that silently alters every result downstream of a call.

§5.2 puts byte order in the type. This section closes the same gap for
arithmetic.

### Floating point

Semantics are declared per module in the `ego`'s `numeri` block (§10.1), not
set by a compiler flag:

| declaration | meaning | default |
|---|---|---|
| `rotundatio` | rounding mode | `ad_parem` (nearest, ties to even) |
| `reassociatio` | may the compiler reassociate? | `vetita` — forbidden |
| `contractio` | FMA formation | `explicita` — only where written |
| `subnormales` | subnormal handling | `conservata` — no FTZ/DAZ |

`reassociatio vetita` is the default because reassociation is the part of
`-ffast-math` that silently changes results. A module wanting it must say so in
its interface, where a caller can see it.

**The fasmg backend is the reference for everything in this section** (§9.2).
`reassociatio`, `contractio` and `subnormales` are not expressible in portable
C, so a C target that cannot honour a declared `numeri` fails the build rather
than quietly producing different numbers. Where the two backends disagree, the
fasmg result is the answer.

**`numeri` is interface-affecting.** Changing it changes callers' results, so it
feeds the interface hash and dependents rebuild (§9.6). Calling between modules
with incompatible `numeri` requires an explicit coercion that names the
assumption — the same rule §5.2 applies to `mensura`.

Directed rounding (`ad_superius`, `ad_inferius`) is declarable because validated
numerics — interval arithmetic with provable error bounds — is impossible
without it.

**`radix_quadrata` — the square root, and the only one of its family here.**
`radix_quadrata x` is a prefix operator on a float: `f32 -> f32`,
`f64 -> f64`, binding like unary `-` (§8.6). An integer operand is
`EXS-E0305`; this language has no implicit conversions (§5.2), so
`radix_quadrata 2` does not mean `radix_quadrata 2.0`.

It is in the language, and `sinus`, `exponentialis` and `logarithmus` are not,
for one reason that is a property of IEEE-754 and not a preference: **754
requires `sqrt` to be correctly rounded**, the same as `+`, `-`, `*` and `/`.
It is the only operation outside the five basic ones that the standard pins
exactly. So it costs this section's guarantees nothing — `rotundatio` governs
it as it governs any other operation, `reassociatio` has nothing to
reassociate in a unary operation, and `subnormales conservata` holds over it
unchanged. The transcendentals are a different question entirely: 754
*recommends* them and does not require them, every libm answers them
differently, and admitting one would make a module's result depend on a C
library this document has spent §9.3 keeping out of the closure. They stay
out until something can state what they are allowed to return.

**A negative operand is NaN, not a trap.** `radix_quadrata (-1.0)` is a quiet
NaN with 754's invalid flag raised, which is the same policy the rest of
floating point here already follows — division by zero does not trap either
(the banner above cites `tests/programs/float_division/`'s no-trap proof).
Trapping belongs to the *integer* operators (§5.4's integer rules), and a float
operation that trapped would be the ambient-state-by-another-name this section
exists to refuse. `radix_quadrata (-0.0)` is `-0.0` and `radix_quadrata 0.0` is
`0.0`, per 754.

**It is a word, not a sigil** — the numeric vocabulary here is already words
rather than symbols (`residuum`, `atque`, `sive`, `aut`, `sursum`, `deorsum`).
But unlike every one of those it is **reserved** (§8.4 table 1), not
contextual, and the reason is a correction this document owes:

§8.4's argument for why an operator word can stay contextual is that *operator
position is never operand position*. **That argument is true of an infix word
and false of a prefix one**, which sits exactly where an operand may start. A
first draft of this section made `radix` contextual and leaned on a one-token
peek instead; the peek could not tell `radix ge n` (a name, then a comparison)
from `radix a` (the operator), because the contextual comparison words are
identifier tokens too. Reserving the word removes the question rather than
answering it, and costs the thirty-first reserved word.

**And the spelling is `radix_quadrata`, not `radix`, for a reason the tree
supplied.** `examples/streamdb/lector_streamdb.exsc` already binds a variable
named `radix` — a B-tree index root — so the short spelling would have taken a
name the corpus was using, and `radix` means *number base* to most readers of
any other language besides. `radix_quadrata` is the unambiguous Latin for this
one operation; `radix` stays an ordinary identifier
(`tests/unit/cst_radix_quadrata.asm` pins that it still does).

**Why it arrived when it did**, recorded because this section's other
operators arrived the same way — from a program that could not be written
without them. Kiln's brush CSG exists twice, once in host `f64` and once in
console `f32`, and both normalise every plane before an inside-every-other-
plane test. Neither could be expressed here, so the first consumer of §5.4's
guarantees from outside this repository's own test suite was blocked on a
single instruction. `/` and `residuum` were settled by a decimal printer and a
Base64 encoder; this is the same pattern.

`tests/programs/radix_quadrata/` runs it on both backends: the exact cases
(9.0, 0.25, f32 16.0) that a correctly-rounded root makes comparable with `eq`
without caring how anything rounded, the NaN that proves the negative operand
does not trap, and the nesting.

### Reduction shape is semantics, not optimization

Floating-point addition is not associative, so a parallel reduction is a
*reassociation*. Summing across eight lanes gives a different answer than
summing left to right. Most languages let the optimizer choose, which is why a
dot product changes value when the core count changes.

**The reduction tree shape is part of the operation.**

```exsecutor
summa_ordinata(v)         // strict left-to-right, exactly reproducible
summa_arborea(v, 8)       // fixed-width pairwise tree
```

A declared tree shape is deterministic *and* parallel. The machine decides how
long the reduction takes; it never decides what the reduction computes. This is
what makes byte-identical numerical output achievable across core counts and
target ISAs.

**The remainder is part of the shape.** `arborea w` over `n` elements where `w`
does not divide `n` is defined as `ceil(n / w)` groups in index order, the last
holding the remainder, combined by the same rule. Leaving this to the
implementation would put the machine back in charge of what is computed, which
is the one thing this section exists to prevent. `summa_arborea(v, 8)` on a
20-element vector is groups `[0..8) [8..16) [16..20)`, in that order, always.

**What a group computes, and how groups combine** — settled 2026-09-25, when
the lowering landed; before that this paragraph named the groups and not the
tree inside them, and the IR contract recorded the gap. The reference
lowering is the definition (ADR 0012), and it is this:
- Inside a group of `k ≤ w` elements, adjacent pairs are combined left to
  right, an odd trailing element passes up unchanged, and that repeats until
  one value remains: for `k = 8`, `((s0+s1)+(s2+s3))+((s4+s5)+(s6+s7))`; for
  `k = 5`, `((s0+s1)+(s2+s3))+s4`.
- Each completed group's value is folded into a running result **left to
  right, in index order**, starting from the operator's identity (`0` for
  the additive words, `1` for `*`). A tree over the groups was the other
  reading, and it is refused because it would hold `n/w` live partials —
  unbounded state for a streaming loop — and the machine, not the
  declaration, would then decide when to combine them. `w` slots, one
  accumulator and a count are the whole state; groups are independent, which
  is the parallelism, and the fold is fixed, which is the determinism.
- `ordinata` is that fold with every element its own group: strictly left
  to right from the identity, so zero contributions yield the identity, and
  the first contribution is `identity op x` — for floats, `0.0 + x`, which
  is `x` for every `x` but `-0.0`. That is the definition, recorded rather
  than special-cased.
- An integer operator traps, wraps or saturates inside the tree exactly as
  the standalone operator would.
Evidence: `tests/ir/red_arborea_f32.ir` (`w = 8` over twenty values, the
example above, with the remainder group of four), `red_ordinata_f32.ir`,
`red_empty.ir`, `red_w1.ir`, `red_arborea_int_trap.ir`, and from source
`tests/programs/contractio/`, whose three shapes over one input give three
different bit patterns — `0x41673021` (`ordinata`), `0x4167301F`
(`arborea 8`), `0x41673020` (`arborea 4`): three **adjacent** representables,
two ulps end to end — each byte-identical to an oracle that implements this
paragraph independently (`prototypes/contractio_oracle.py`; §14 entry 28).
**Byte-identity between the two backends is measured, since 2026-09-27.**
This sentence claimed it for one day in September, then said for a day that
it was not measured — library mode had no lowering for the reduction opcodes
and refused any module carrying one, so `tests/programs/contractio/` ran on
the reference alone. The C backend lowers `redinit`/`contrib`/`redfin` now
(`docs/design/c-backend.md` D4 rows 36–38; one pairwise combine per C
statement, so the contraction defence in `backend_c/prologue.c.in` still
holds), and the same program is built four ways on the host (gcc and clang,
`-O0` and `-O2`, under UBSan) and once big-endian under emulation, and every
build's 24 bytes equal the oracle's — §14 entry 28. What is **still
`[UNTESTED]` in both backends**: a `-0.0` in a partial `arborea` group, which
no fixture contains, so two backends agreeing there would be agreement on the
same unmeasured thing (`tests/ir/red_arborea_f32.ir`'s header).

**A running accumulator is not readable inside the reduction body**
(`contrahe`, §8.5). If the body could observe the partial total, the summation
order would be observable, and no tree shape but strictly-left-to-right would
be a valid implementation — the declaration would become a lie the moment
anything used it. The accumulator is write-only until the reduction completes. **Writing to it is the contribution:** inside the body, `acc = e;` contributes `e` under the operator `contrahe` declared, and is the only statement that may name `acc`; any other read is `EXS-E0341`. After the loop `acc` is an ordinary binding. **The operator must be associative:** `+`, `+%`, `+|`, `*` — §8.6's `ArithOp` also admits `-`, `-%` and `-|`, and subtraction under `arborea` has no meaning this section defines; a `contrahe` declared with one is `EXS-E0343` (`docs/design/lowering.md`, finding 4). §8.5 gave the declaration and §8.6 its grammar and neither had said how a value gets in (`docs/design/checker.md`, finding 9).

**`rumpe` is forbidden where it would exit a reduction** (`EXS-E0342`). An
early exit of the reduction makes the result depend on which iterations ran,
and under `quisque` that is not even well defined. A `rumpe` leaves its
**nearest enclosing loop** and nothing else (§8.6 has no labelled form), so the
rule is about the `rumpe` whose nearest enclosing loop is the one carrying the
`contrahe` — directly in its body, or under an `si`, `discerne` or block there
that is not itself inside a further loop. A `rumpe` of a loop nested *inside*
the body leaves only that inner loop: every iteration of the reduction still
runs to the end of its body, none is skipped, and the stated reason does not
apply — so it is accepted. An inner loop that itself carries a `contrahe` is a
reduction in its own right, and a `rumpe` that exits *it* is refused. Use `per`
with an explicit accumulator if an early-exit fold is what is wanted; it is
then ordinary sequential code and claims nothing about shape.
Evidence: `tests/unit/chk_ty_contrahe.asm` (`fx_a07`–`fx_a10` accepted,
`fx_c09`–`fx_c13` refused, each with its code and offset) and, run end to end,
`tests/programs/contractio_rumpe_interior/` — exit 18 on the reference backend
and through the C backend under gcc at `-O0` and `-O2` (UBSan); its clang
builds could not be linked in the environment that measured this (no UBSan
runtime), and it is not `cross=yes`. **Narrowed 2026-10-03.** This
paragraph, and §13's row for `EXS-E0342`, first read "`rumpe` is forbidden
*inside* an iteration carrying a `contrahe`", and the checker implemented that
wording: any `rumpe` lexically under a reduction was refused, including one
that leaves an inner `per` and so exits nothing the reduction depends on. The
wording was broader than its own reason; the checker was right to follow the
text and the text was wrong to say it, and the fix is to the text and the
checker together.

### Vectors

`acies<f32, 8>` carries its lane count **in the type**. Lane count is never
inferred from the host: a target-inferred width makes results machine-dependent,
which is the failure this document is written against. The compiler lowers to
AVX-512, AVX2, NEON, or a scalar loop as the target allows; the lowering changes
performance and never changes the value.

Whole-acy arithmetic is implemented (Stage 5): `a OP b` on two
`acies<T, N>` of one float element type (`f32` or `f64`), one lane count
`N ∈ {2, 4, 8}`, and `OP ∈ + - * /` is the elementwise operation — one IEEE
rounding per lane, nothing combined across lanes, the result the same `acies`
type (`tests/unit/chk_ty_aciesops.asm` pins every admission); anything else —
a lane count outside {2, 4, 8}, an integer element, a mismatched pair, an acies
with a scalar (no implicit broadcast: `[s; N]`, §8.6, is the broadcast), any
other operator, unary `-` — is one `EXS-E0305` at the operator. There is no
extract, splat, compare or mask: a lane is read and written by ordinary
indexing, which keeps every coverage tail scalar per lane. The lowering stages
one op as a nativus load of each operand's base, the packed opcode, and a store
(`tests/unit/lwr_aciesops.asm`); on x86-64 the reference backend emits the
unpacked SSE2 halves (two `addps` per `vf32.8`), and the C backend's portable
`vector_size` arithmetic reproduces every lane bit-identically on each target it
builds for — the big-endian mips64 qemu runs of `tests/programs/acies_float8/`
and of `tests/programs/pictura_octonaria/` (a whole 960×540 image over the
lane step) are the measured proof the soft lowering keeps the bytes, at both
scales.

### Integers

- **Arbitrary widths.** `u7`, `i23`, `u1`. Width is exact, not a minimum.
- **No implicit promotion.** C's integer promotion is a defect factory. Widening
  is explicit and names the target assumption, as `mensura` already requires
  (§5.2).
- **Overflow behaviour is in the operator, not a compiler flag.** `+` traps,
  `+%` wraps, `+|` saturates, `+?` yields an optional. A flag that changes
  whether arithmetic traps is ambient state by another name.
- `@transitus` extends to explicit **bit** offsets. No implicit bit padding, for
  the same reason §5.2 forbids implicit byte padding.
- **A value of `uN` is an integer in [0, 2^N).** The trapping
  operators are exact on it; the wrapping operators are arithmetic modulo
  2^N; the shifts below discard. That is the whole language-level
  statement. How the value is *held* — zero-extended in a wider register,
  masked on read, anything else — is the backend's, and the reference
  backend's answer is recorded in `docs/design/ssa-ir.md` §2.2, not here
  (`docs/design/wire-codec.md`, D5). Exercised at `u4 u8 u24 u32 i8`:
  wrapping in `tests/ir/narrow_wrap.ir`, trapping in
  `tests/ir/trap_add_u4.ir` and its siblings, and in source
  (`tests/programs/angusta/`: `+% -% +| +` and comparisons on
  `u8 u16 u32 i8`).
- **A value of `iN` is an integer in [−2^(N−1), 2^(N−1)), and a literal's
  sign decides which end it may reach.** A bare integer literal is
  non-negative (§8.6: `-` is a `Unary`, not part of the literal), so a
  *positive* `iN` literal is in `[0, 2^(N−1))` — `128: i8` and
  `2147483648: i32` are `EXS-E0308`, as `256: u8` is — while the SAME
  magnitude under a unary minus is `iN`::MIN and fits: `-128: i8`,
  `-2147483648: i32`. The checker admitted the magnitude `2^(N−1)`
  regardless of sign until 2026-10-03, a "known approximation" that let a
  bare `i64 = 2^63` type-check and then, because every 64-bit pattern is a
  canonical `iconst`, RUN as a reinterpreted i64::MIN — a silent wrong value,
  not a diagnostic. The rule is now sign-aware (`checker/types/types.inc`,
  `__chk_ty_fits`'s `neg` argument and the `.un` arm of `__chk_ty_expect`;
  `tests/unit/chk_ty_hexlit.asm`'s signed-boundary rows). The *lowering* now
  emits a sub-64 `iN`::MIN too: `__lwr_unary` FOLDS `−`<integer literal> into
  one canonical `iconst iN` of the two's-complement value
  (`compiler/x86_64/lower/expr.inc`), so `-128: i8` is `iconst i8 -128` and no
  longer the old `0 − e`'s non-canonical `iconst i8 128` (which the emitter
  refused, `docs/design/ssa-ir.md` §2.2), and `-9223372036854775808: i64`
  emits with no subtraction rather than `0 − i64::MIN` (which overflowed and
  TRAPPED). The fold is restricted to a SIGNED-integer literal: an unsigned
  `−V` keeps lowering as `0 − V` and traps on underflow, and a non-literal
  `−e` is unchanged. `tests/programs/integri_minimi/` builds `i8`/`i16`/`i32`/
  `i64` ::MIN from decimal literals and proves each equals MIN on both
  backends; `docs/design/lowering.md`'s `Unary −` row is the lowering
  reference. (This was `[OPEN]` until 2026-10-03, with the prose asserting the
  lowering could not emit it: that prose was the stale half — the fix is this
  fold, and the checker half was already in place.)
- **`sicut` between integer types is total and never traps.** Widening
  is §5.2's explicit sentence: a `uN` is zero-extended, an `iN`
  sign-extended, **by the source's sign**. The two other cases were not
  defined by this document until the HydraModem receiver leaned on both
  (`docs/design/receptor.md`, finding 13):
  - **Narrowing** (`u16 sicut u8`, `i64 sicut u8`, `i64 sicut i32`): the
    result is the **low N bits of the source's two's-complement
    representation**, read as the destination type — truncation, never a
    trap, never a diagnostic. `300 sicut u8` is 44. Why truncation and
    not a trap: overflow behaviour belongs to the *arithmetic operator*
    by this section's own rule — `+` traps, `+%` wraps — and a cast that
    trapped would be an operation with a failure mode its type does not
    show and no `sicut%` to opt out of; a program that wants the check
    compares first. Widening after narrowing does not round-trip above
    N bits, which is what "narrowing" means.
  - **Equal-width signed↔unsigned** (`u8 sicut i8`, `i64 sicut u64`): a
    reinterpretation of the same bits; the value is the two's-complement
    reading of them in the destination type. `200 sicut i8` is −56,
    `(−56) sicut u8` is 200. No trap.
  Both lower to one `trunc` (`lower/expr.inc`, `__lwr_cast`: a
  destination no wider than the source is `trunc`, wider is `zext`/`sext`
  by source sign) and the emitter normalises the result to the
  destination's canonical form (`docs/design/ssa-ir.md` §2.2), so the
  bits above N are right and a 64-bit compare sees the same value the
  narrow type does. **Evidence, exactly:** from source,
  `tests/programs/angusta/` runs one narrowing, `u16 300 sicut u8` = 44
  (check 5, unsigned to unsigned), and one equal-width change, `u8 200
  sicut i8` = −56 (check 6, unsigned to signed, and check 7 adds 100 to
  it and gets 44). At the IR, `tests/ir/conv_roundtrip.ir` runs the
  other directions: `trunc u8` of `i8` −56 is 200 (signed to unsigned,
  equal width), `trunc i32` of `i64` −1 is −1 (signed narrowing),
  `trunc u4` of `u8` 171 is 11; `tests/unit/bfa_emit_narrow.asm` pins the
  emitted text. From source the receiver adds the equal-width
  **signed-to-unsigned** change: `examples/hydramodem/receptor.exsc`
  (`mollia`) writes `d sicut u64` on an `i64` magnitude and the reverse
  `sicut i64` on the shifted result, run 316 times a decode by every
  `tests/programs/receptio_*/` directory, and `recipe.exsc` narrows the
  reader's `u16` to `u8` for every byte of the header. So from source,
  narrowing from a **signed** source or into a signed destination
  (`i64 sicut u8`, `i64 sicut i32`) is still `[UNTESTED]` — the lowering
  emits the same `trunc` for it and `conv_roundtrip.ir` runs that `trunc`,
  but no program has written one.
- **Exclusive or and shifts** are the contextual words `aut`, `sursum`,
  `deorsum` (§8.4 tier 2; precedence in §8.6). `docs/design/wire-codec.md`
  D1. Exercised: parsed (`tests/unit/cst_shift_xor.asm`), typed
  (`tests/unit/chk_ty_bitops.asm`, every rule below with a rejected row and
  an accepted twin), lowered (`tests/unit/lwr_bitops.asm`), run
  (`tests/ir/bitwise.ir`, `shift_narrow.ir`, `trap_shl_u8.ir`,
  `trap_shr_u32.ir`; `tests/programs/redundantia/`, whose CRC of
  `"123456789"` is `0x29B1` and of fifteen zero bytes `0x4EC3`).
  - `a aut b` is exclusive or. It is **strict**: both operands are always
    evaluated (it lowers to one `xor`, `tests/unit/lwr_bitops.asm`, so
    there is nothing to skip), left first — the order is `[UNTESTED]`: no
    fixture puts a call with a side effect on each side. Only `et` and
    `vel` short-circuit (§8.6), and they are logical; `aut` is arithmetic
    and its result depends on both operands always.
  - `a sursum n` shifts `a` toward **more** significance by `n` bits,
    `a deorsum n` toward less. Not "left" and "right": byte order lives in
    the type (§5.2) and a direction on paper would ask which paper.
    Significance is order-free.
  - **Unsigned operands only.** An `iN`, a float, or anything else on
    either side is `EXS-E0305`. Each operand is judged on its own, so
    `i8 sursum i8` is two `EXS-E0305`, one per operand; a pending literal
    is never blamed, so `i8 deorsum 1` is one, at the `i8`. When neither
    side is wrong alone — `1 aut 2` where an `i8` is expected — the
    expectation is judged and the one `EXS-E0305` is at the expression, its
    span starting where the left literal starts (`tests/unit/chk_ty_bitops.asm`
    row c07 pins the count, the code and that start; it does not pin the
    span's length). `mensura` is an unsigned integer
    (§5.2 calls it `usize`) and is admitted; it keeps its own type, so
    `mensura aut u64` is `EXS-E0303` while `mensura deorsum 1` is fine.
    Signed shifts have two sensible meanings and no program here has
    needed either; they stay `[OPEN]`.
  - **Both operands have the same type, including the shift count**, or
    `EXS-E0303`. The result has that type. A literal on either side takes
    the other side's type, as it does for `+`. The two checks run in that
    order — each operand's admissibility first, then the pairing — so
    `u8 aut i8` is `EXS-E0305` at the `i8`, not `EXS-E0303`; one
    diagnostic, at the operand that is wrong on its own.
  - **Bits shifted beyond the width are discarded.** That is the
    definition, not an overflow, so there is no `sursum%` or `sursum|`.
  - **A count ≥ the width traps**, as `+` traps on overflow (fixtured at
    two widths: `tests/ir/trap_shl_u8.ir`, count 8 in `u8`, and
    `tests/ir/trap_shr_u32.ir`, count 32 in `u32`; the rule at other widths
    is the same emitted compare, and untested). The hardware's
    answer to an out-of-range count is target-dependent — x86 masks the
    count — and a target-dependent answer is the ambient state §1 exists
    to remove.
- **Integer division and remainder** (settled 2026-09-25; both had been
  `[OPEN]` since the float wave settled `/` for floats only). `a / b` on two
  integers of one type `T` (`uN`, `iN`, `mensura`; the same-type rule as `+`,
  a pending literal takes the other side's type) is the quotient **truncated
  toward zero**, of type `T`. `a residuum b` is the remainder, of type `T`,
  with the **sign of the dividend**, so that `a eq (a / b) * b + (a residuum
  b)` holds for every pair that does not trap. Both **trap** on a zero
  divisor and, for signed `T`, on `T`'s minimum divided by −1 — the two
  inputs with no in-range answer; trapping is this section's default for
  `+`, and a quotient that wrapped would be an operation with a failure mode
  its type does not show. There is no `/%` or `/|`: the only case they could
  change is that minimum, and no program has asked for it (`[OPEN]`). Why
  truncation and not the floored quotient: it is what the x86 `idiv` and C99
  `/` both compute, so the reference and reach backends agree by
  construction rather than by a fix-up in each — and the reference
  lowering is the definition (ADR 0012). `residuum` is a contextual word
  (§8.4 tier 2) at the multiplicative level (§8.6); in operand position it
  is an identifier, which is how `examples/hydramodem/receptor.exsc`'s
  function of that name keeps it. Evidence: `tests/ir/divrem.ir`,
  `trap_div_zero.ir`, `trap_rem_zero.ir`, `trap_div_minneg1.ir`,
  `rem_sign.ir` at the IR; `tests/unit/chk_ty_intdiv.asm` for the typing;
  from source, `tests/programs/numerus_decimalis/`, the first program in
  this tree that prints a number.
- **Bitwise and/or** are the contextual words `atque` and `sive`
  (settled 2026-09-25 with the program §8.6 asked for). They are arithmetic
  on unsigned integers under exactly the rules `aut` has above — unsigned
  operands only (`EXS-E0305` per operand), both operands the same type
  (`EXS-E0303`), the result that type, both operands always evaluated —
  and lower to one `and` / `or`. `et` and `vel` stay logical and
  short-circuit; `aut` stays exclusive. The three bitwise words share one
  precedence level (§8.6, 5b): a chain of one word is left-associative, and
  **mixing two different bitwise words without parentheses is
  `EXS-E0201`** at the second word, by the mechanism that rejects
  `a sursum 1 sursum 2`. That is deliberate: C's `& ^ |` order is a
  documented source of bugs, and this section already refuses to let a
  shift chain for the same reason. Evidence: `tests/unit/cst_bitand_or.asm`
  (the chains), `tests/unit/chk_ty_bitops.asm` (the added rows),
  `tests/ir/bitwise.ir` (the opcodes, which both backends had lowered since
  the DeModFrame wave with nothing in the language able to reach them), and
  `tests/programs/basis64/`, a Base64 encoder whose 167 bytes are
  byte-identical to GNU coreutils 9.11's `base64` — host and, cross-compiled,
  big-endian. **That encoder is evidence for `atque` and not for `sive`**, and
  the distinction was found by running the mutation rather than by reading the
  program: replacing every `sive` with `aut` leaves the output **byte-identical
  to the golden**, because every join in Base64 is between *disjoint* bit
  ranges, where inclusive and exclusive or agree. Its masks have no such
  substitute, so `atque` is pinned by the encoder itself. `sive`'s semantics
  are pinned by the same directory's separate fold over deliberately
  *overlapping* operands, where the three words give three different answers
  (`sive` 0xff, `atque` 0x00, `aut` 0x09) — and it is that fold, not the
  Base64 bytes, that makes the `sive`-to-`aut` mutant fail (exit 6, measured
  2026-09-26). A program can be byte-perfect against an external reference and
  still not exercise the operator it was written for; this bullet said "the
  program that needed them" of both words until the mutation was run.

---

## 5.5 Device placement and heterogeneous execution

`[OPEN]` — the language surface below (`apud`, `@nucleus`, `poscit machina`,
`acceleratores`) is designed and not implemented: `apud machina` parses and is
lowered as host memory, `@nucleus` parses and constrains nothing. What IS
measured, since 2026-09-21, is the execution path underneath it — see "The
rule that makes CPU and GPU agree" below.

A GPU is not "more cores." It is a separate device with a separate address
space, a separate ISA, its own floating-point behaviour, and no business being
reached by accident. Every one of those is ambient state if the language stays
quiet about it, so §5.5 says three things: where data lives is in the type,
reaching a device is a capability, and a device that cannot honour the declared
numerics is a compile error rather than a different answer.

### Placement is in the type

```exsecutor
acies<f32, 1024>              // host memory
acies<f32, 1024> apud machina // device memory
```

`apud` ("at, in the presence of") marks residence. Transfer is explicit and
visible; there is no unified-memory abstraction that silently turns a pointer
dereference into a PCIe round trip. This is §5.2's rule — representation
assumptions belong in the type — applied to locality.

**ARC does not cross the device boundary.** Refcounting across an interconnect
is the wrong mechanism. Device buffers are region-allocated, owned by the host,
and released as a block, which is exactly §6.3's arena model and exactly what
device memory wants anyway.

### Reaching a device is a capability

`machina` (§4.6) gates it. `poscit machina` in a signature means this call
dispatches to an accelerator, and §10.3's audit answers "does anything in my
dependency closure quietly use the GPU?" across the whole closure. Nothing
reaches a device without saying so in its interface.

### `@nucleus` — device-executable functions

`@nucleus` restricts a `functio` for device execution as `@transitus` (§5.2)
restricts a `structura` for wire safety. Same pattern, same reason: a context
with fewer guarantees needs a type that admits fewer programs.

A `@nucleus` function may not allocate, may not recurse unboundedly, and may
observe nothing of the host. §4.1 rule 6 already gives most of this — a function
with no `poscit` is pure with respect to ambient state — but rule 6 permits
allocation and divergence, and a kernel permits neither. `@nucleus` is that
tightening, and the capability system carries the rest without a new annotation.

### The rule that makes CPU and GPU agree

> **If a target cannot honour the module's declared `numeri` (§5.4), compilation
> fails. It never silently degrades.**

GPUs routinely force denormal flushing and contract aggressively into FMA. Under
this rule a module declaring `subnormales conservata` will not build for a device
that cannot deliver it. That is the intended behaviour: the alternative — which
every existing toolchain chooses — is the same source producing different
numbers on the accelerator, discovered later by whoever trusted them.

Combined with §5.4's declared reduction shape, this yields the property the
design is actually for:

> The same source, with the same declared decomposition, produces **the same
> bits** on CPU and on GPU.

The tile nest maps onto device hierarchy without reinterpretation — grid, block,
warp, lane are tiles, exactly as cache block and SIMD group are tiles. Because
the nest is declared rather than inferred, the summation order is identical on
both, and the accelerator changes only how long the work takes.

**Measured, for a named set, on 2026-09-21** — and `[UNTESTED]` beyond it.
Through the C backend's unit built as one translation unit with
`tests/c/exsrt_shim_amdgpu.c` and dispatched by `tools/amd-dispatch/` on an
RDNA3 dGPU (gfx1102) and an RDNA3 APU (gfx1103), these programs produce the
bytes the reference backend produces: the hello world (§14 entry 15), the
whole-acies arithmetic program `acies_float8` (`vf32.8`/`vf64.8`, 640 bytes),
and both pictures (entries 26 and 27 — the 1,555,215-byte lane-parallel
rasterization included); `float_constants` and `float_division` exit as on
the CPU. `tests/run.sh --device=amdgcn` holds that set as a floor
(`docs/design/amdgpu-backend.md` §10). None of it engages the rule above:
no program in the set declares numerics a device could refuse, and the
device's rounding-mode and subnormal state was neither pinned nor examined
— that measurement, per generation, is the next stage. Until then the
claim stays a hypothesis for the rest of the language: no `@nucleus`, no
`apud machina`, no declared tile nest has run on a device; the measured
programs ran as one workitem each, which is a CPU program on a GPU core,
not a decomposition.

### Targets

`hospites` (§10.1) lists hosts. Devices are declared separately, because a
kernel target is not a host target — the host runs the driver:

```exsecutor
acceleratores [ spirv-vulkan, nvptx64-cuda, amdgcn-rocm ]
```

An empty `acceleratores` alongside `poscit machina` anywhere in the module is a
contradiction the `ego` checker rejects (§10.2), the same way `potestates { }`
with `none-eabi` is a machine-checked claim today.

---

---

# 6. Memory

## 6.1 Model

**ARC. Value types by default. Deterministic destruction always. Arenas via `alloc`. No tracing GC.**

Nix pulls two ways: cross-compilation and closure size want a small runtime; separate compilation and content-addressed early cutoff want uniform representation. ARC plus dictionary-passing generics satisfies both. Swift is the existence proof.

**Both Rust features that cost the most — monomorphization and borrow checking — are the two that fight Nix alignment hardest.** Dropping both is coherent, not a compromise. Result: Swift-shaped semantics on a Nix-shaped build model, and 8–12 months off the schedule.

## 6.2 Measured evidence

Xeon 2.10 GHz, gcc 13.3, `-O2`. Sources in `prototypes/stage0-bench/` — `[UNREPRODUCED]`, the sources are absent from the tree and the figures below are carried forward from v0.2 unverified. All variants verified **bit-identical** by numpy and confirmed by objdump to compile to identical arithmetic (9 scalar FP ops, no vectorization in any variant).

**Raw refcount cost:**

| | cycles |
|---|---|
| non-atomic retain/release pair | **~2.9** |
| atomic retain/release pair | **~25.4** (8.74×) |

**DSP inner loop** — 4-stage biquad, 512-sample blocks, 51.2M samples:

| variant | ns/sample | vs baseline |
|---|---|---|
| no refcounting | 7.007 | — |
| retain/release per **callback** | 6.993 | **−0.20%** |
| retain/release per **sample**, atomic | 15.590 | **+122%** |
| retain/release per **sample**, non-atomic | 6.889 | **−1.69%** |

**Object graph** — 4.19M-node AST, build + 8 traversals + teardown:

| variant | vs arena | vs malloc |
|---|---|---|
| arena, borrowed walk | — | — |
| malloc/free, borrowed walk | +179% | — |
| ARC atomic, borrowed walk | +308% | **+46%** |
| ARC non-atomic, borrowed walk | +159% | **−7%** |
| ARC atomic, *retaining* walk | +654% | +170% |

## 6.3 The six decisions, ordered by measured effect

1. **Arena allocation via `alloc`.** 2.8× over malloc — larger than every refcounting effect combined. `Arena.reconde()` resets in O(1). Documentation leads with **preallocate-and-reset**; creating an arena inside an audio callback is itself an allocation.
2. **Non-atomic refcounts where nothing crosses a thread boundary.** The difference between +46% and free. Load-bearing, not an optimization.
3. **Parameters are borrowed by default** (`guaranteed` convention). Retaining on each visit costs +85%. This decision is about **retains** and nothing else: the callee retains only what it stores. It has been widely miscited — by `docs/design/receptor.md` finding 11, `docs/design/c-backend.md` findings 12 and 14, ADR 0015 and two example programs — as the reason a function cannot write into an aggregate it was handed. That rule is real but it is **not here**: it is `docs/design/ssa-ir.md` section 2.9's, and section 2.9 now admits the marked exception below. A parameter declared `&mutabilis T` is a **mutable borrow**: the callee may write through it, and still retains nothing, so decision 3 is untouched. Unmarked, a write through a parameter is `EXS-E0306` — which until 2026-09-12 it was not, making `firma` violable by handing a binding to a callee (ADR 0016). Two arguments of one call may not name the same storage when either is a mutable borrow (`EXS-E0310`), except when the other parameter is a by-value scalar primitive (integer, float, or `mensura`), which is loaded before the call and cannot alias the callee's writes.
4. **`structura` is a value type. Always.** No implicit boxing.
5. **Arrays of value types are unboxed and contiguous.** `acies<f32>` is a flat buffer. An `acies` value comes from an array literal — `[e1, …, en]` or `[e; N]`, §8.6; `tests/programs/acies/` runs both — or from the byte view of a `@transitus` struct (§5.2); a binding declared without one is not zero-filled, and an element read or written before the binding is assigned is `EXS-E0307`.
6. **Reference semantics are explicit**: `refero<T>`.

## 6.4 Reference types and FFI

- `refero<T>` — non-atomic. **Cannot cross `externus`** (`EXS-E0520`). A foreign thread racing a non-atomic refcount is a use-after-free, and the type system cannot see the escape.
- `refero_communis<T>` — atomic. May cross.
- A module holding both `Crudum` and non-atomic references is flagged loudly in the audit.

## 6.5 Refcount representation

**64-bit on every target, including ilp32; the retain that would carry out of 64 bits aborts.** (This sentence said "saturating with hard abort", which names two behaviours; abort-at-the-event is the one meant — a clamped count that continues is exactly the overflow-to-UAF path below.) A 32-bit refcount overflows at 2³², which is reachable — CVE-2016-0728 (Linux keyring) is exactly this, overflow → UAF → local root. RISC-V ilp32 is in scope; the target's word size does not get to choose.

## 6.6 Destruction

RAII everywhere. Destructor **resurrection** — re-referencing an object under destruction — aborts. **Destruction at scope exit runs in reverse initialisation order**, at every exit — fall-through, `redde`, `rumpe`, `perge` (`docs/design/lowering.md` §2.6; `typed-ast.md` had chosen reverse declaration order, which coincides except for declarations never initialised).

**A runtime abort has one observable shape:** `abortus N` on fd 2, then `SIGILL`, where `N` is a permanent small integer naming the kind (refcount overflow, resurrection, double release, …). The kinds are owned by `docs/design/runtime.md` §2.5 the way §13 owns codes, and they are not `EXS-E` codes: a trap is not a diagnostic. `SIGILL` rather than an exit status because `initium -> u8` makes every status a legitimate result; §14 entry 15's `shape=abort` is checkable against exactly this.

## 6.7 Accepted costs

- Object-graph code pays **+46%** over manual malloc/free with atomic refcounts, free with non-atomic. Both documented honestly.
- **Reference cycles leak.** No collector. Weak references and discipline. Attacker-controlled input inducing cycles is a DoS vector; arenas are the recommended pattern for cycle-prone parsing of untrusted input. `[OPEN]`, no fix available.
- Cross-module ARC elision is limited by dictionary-passing generics — a genuine interaction cost between two independently correct decisions.

---

# 7. Generics and modes

## 7.1 Generics: dictionary passing

Generic code compiles **once**, using witness tables. Monomorphization is a link-time optimization within a compilation closure, never a semantic requirement.

- A module's artifact does not depend on consumers' instantiations → content addressing works.
- Editing a generic body without changing its interface does not rebuild dependents.
- Stable ABI becomes achievable, which matters for dynamic linking under Nix.
- Cost: dictionary indirection in unspecialized code; recovered at link time where it matters.

`[OPEN]` The three-way interaction of generics × capability rows × dictionary layout **is now prototyped** (`prototypes/gendict/`, ten cases) and partly answered.

Witness-table layout is **stable** across instantiations — same slots, same arities, which §7.2's "modes may never change representation" requires anyway. What varies is the *row* attached to a slot's type, and the fix is §4.4's ceiling: because a trait's declared rows now bind every implementation, a generic can trust the trait's row rather than any particular impl's. Layout does not depend on the row after all; the row is bounded by the interface.

What remains `[OPEN]`: no syntax exists for a row on a **type parameter**. `poscit sicut T` parses — §8.6's `RowItem` does not distinguish a value parameter from a type parameter — and is semantically inert. The probe notes it reproduces the shape of the pre-§4.2 closure-capture defect one level up, except it fails **closed** rather than open, which is the tolerable direction.

## 7.2 Modes

> **Modes may remove permissions. Modes may never change representation.**

Restriction modes work (Rust's `unsafe`, `use strict`, D's `@safe`): the restricted subset is valid in the permissive superset, so the ecosystem never splits. Representation modes fracture (D's `-betterC` breaks most of Phobos; Nim's `--mm` is whole-program precisely because per-module mixing was intractable). Haskell's 100+ `LANGUAGE` pragmas are the cognitive-tax evidence; Racket's `#lang` succeeds only because the runtime beneath is uniform.

**Capabilities already are the mode mechanism. Do not build a second one.** "C mode" is a function requesting no `alloc` — it compiles into an ISR, a WASM sandbox, and a desktop app unchanged, because representation never varies.

| contention | verdict |
|---|---|
| C: manual memory, no runtime | supported — as absence of `alloc` |
| C++: RAII | always on, not a mode |
| C++: monomorphization | rejected as default (§7.1) |
| Haskell: purity | already present; extended to allocation |
| Haskell: laziness | rejected — thunks are a representation change. Offered as a type, `pigra<T>` |
| Haskell: dictionary passing | adopted (§7.1) |
| Rust: `unsafe` | adopted as `potestas Crudum` |
| Rust: ownership/borrowing | deferred. ARC does not preclude adding opt-in ownership later, as Swift did |

---

# 8. Surface syntax and diagnostics

## 8.1 Source

- **UTF-8 only.** No BOM — a BOM is `EXS-E0101`, not a skipped byte.
- **LF only.** CRLF is `EXS-E0106`. The formatter converts; the compiler does not.
- **NFC required.** Non-NFC is `EXS-E0102`.
- Bidi and invisible controls (U+202A–202E, U+2066–2069, U+200B–200F, U+061C, U+FEFF) anywhere in source, **including strings and comments**, are `EXS-E0103`. Escapes (§8.4, `docs/decisions/0022-string-literal-escapes.md`) are the only way to produce them: `\u{202e}` is ASCII in source and decodes to UTF-8 during lowering.
- **U+FEFF is `EXS-E0101` at offset 0 and `EXS-E0103` anywhere else.** At the
  start it is a byte-order mark and the first bullet governs. Elsewhere it is a
  zero-width no-break space — invisible, and not covered by U+200B–200F, which
  stops at U+200F. It was missing from this list, which meant a file could
  carry an invisible character past the gate as long as it was not the first
  thing in the file. Found by the lexer implementing the rule.
- `[OPEN]` This class is enumerated, not derived. Unicode's
  `Default_Ignorable_Code_Point` property would cover it by construction —
  U+2060, U+180E and the variation selectors are all invisible and none is
  listed here. Deriving the set needs a generated table; enumerating it needs
  someone to keep remembering. Neither has happened.

## 8.2 Identifiers

- UAX #31 `XID_Start`/`XID_Continue` plus `_`.
- UTS #39 **Moderately Restrictive**. Mixed-script is `EXS-E0104`.
- **Confusable detection is scoped to the import closure**, not the compilation unit (`EXS-E0105`). Module A exporting Cyrillic `аdd` and module B calling `add` contains no confusable *pair* in either unit. The `ego` files make whole-closure checking cheap.
- Comparison is byte equality after NFC. Identifiers are case-sensitive, so locale case folding never reaches identifier resolution.
- **Non-ASCII identifiers are allowed. Non-ASCII keywords are not.** Private names in any script; the reserved words are enumerated in §8.4 and there are thirty-one of them, learned once. Public names additionally obey §3.

## 8.3 Diagnostics

- Stable machine-readable codes (`EXS-E0104`). Codes are permanent; text is not. Tools match codes, never English prose.
- Every diagnostic carries a source span — not retrofittable, which is why the CST is not optional. Spans are byte offsets, and the machine-readable rendering reports bytes; the human rendering's `line:col` header counts **characters**, the same count its caret is padded in, so the two never disagree (they did, by one column per non-ASCII byte, until the Stage 1 review).
- **All source echoed in a diagnostic is escaped.** A diagnostic rendering raw bidi makes the error message the attack surface.
- English text is canonical. Translation, if ever, is a lookup keyed on code. Rust's Fluent effort stalled because translation was entangled with 400+ formatting sites and there is now a proposal to remove it; do not repeat that.
- Capability and lexicon errors ship machine-applicable fixes; `exsc emenda` applies them. Both classes are unusually suited to auto-fix because the required edit is mechanically derivable.
- **A diagnostic may carry one note and one related span.** A note is a permanent small-integer `note_id` with at most one argument, and the argument is a compiler-owned token — a §8.4 reserved word or comparison word — never source text and never interpolated: the English for a note is a table lookup on the id, and the argument is appended after it. So the first bullet still holds with the note in place: tools match `code` (and may match `note_id`, which is equally permanent and equally not English); translation stays a lookup, now keyed on `(code, note_id)`. A related span is a second span with no text of its own — the opener that an `EXS-E0202` is unterminated from, for instance — and renders as a second gutter block in text and as `related` in JSON, or `null` when absent. Both are optional on every record; a diagnostic with neither still renders its code, span and fix. And a **`fix` is distinct from a `suggestion`**: a `fix` is machine-applicable and belongs only to the capability and lexicon classes the previous bullet names, where the edit is mechanically derivable; any other edit a diagnostic offers — a `;` a parser thinks is missing — is a `suggestion`, shown to a person and never applied by `exsc emenda`. The distinction is a property of the code, not of the record, so a tool can decide it without seeing the batch. (The review's D3 found that applying a parser's guesses as a batch made two files of eight worse.)

  > Added after the Stage 1 review (`docs/design/diagnostics-review.md`), which measured §16's kill criterion and found 37 of 46 diagnostics were the identical sentence, because the record had no field that could hold anything else. This is the smallest field that can, chosen so that the first bullet stays true rather than softened: a note is an id, not a format string.

## 8.4 Tokens

The keyword set is **closed** and listed here in full. This section is the
normative source: `compiler/x86_64/lexer/keywords.inc` is generated from it and
checked against it mechanically, the same arrangement §13 has with
`diag/codes.inc`. A keyword that appears in code but not in this table, or the
reverse, fails the build.

### Keywords are Latin, and §3 is not the reason

§3.1 scopes the lexicon rule to **public names**. §3.2 is explicit that keywords
are *"the layer that doesn't matter, which is why it was decorative and why
English keywords could be swapped in with no loss."* That judgement stands and
is not quietly reversed here.

Keywords are Latin because ADR 0005 made the lexicon an identity commitment, not
because §3 requires it. The distinction is load-bearing: §3's claim is
falsifiable and Guo-backed, and blurring it into an aesthetic preference is
precisely what made v0.1 decorative. **A reader who concludes from this table
that §3 governs keywords has read it wrong.**

One consequence: `dyn` (§4.4, §7.1) is an English abbreviation sitting among
Latin words. It stays — it is spec-established, it is a term of art, and
churning a settled term for consistency costs more than the documented
exception.

### Reserving a word spends root-space, permanently

§3.9.3 requires every proposed root to be collision-checked against **every
reserved keyword**. So each entry below is a word the morpheme table can never
use, for as long as the language exists. That is the reason the reserved set is
kept small and most of the vocabulary is *contextual* instead.

### Three tiers

**1. Reserved words** — never usable as an identifier, anywhere.

| group | words |
|---|---|
| declaration | `publica` `functio` `structura` `typus` `interfacies` `potestas` `externus` |
| binding | `firma` `mutabilis` |
| capability | `poscit` `sub` `sicut` `dyn` |
| value flow | `redde` `apud` `refero` |
| condition | `si` `sin` `aliter` |
| iteration | `dum` `per` `quisque` `in` `terminus` |
| reduction | `contrahe` `forma` |
| selection | `discerne` `casus` |
| jump | `rumpe` `perge` |
| arithmetic | `radix_quadrata` |

Thirty-one words. §8.2 used to say "~40 keywords learned once"; the real
number was under that, and §8.2 now gives the same count rather than the
estimate. It was thirty until §5.4's square root took the thirty-first:
`radix_quadrata` is RESERVED and not contextual, and the reason is in §5.4
-- a PREFIX operator cannot use the argument the contextual words rest on. `[UNTESTED]` The `ego`
structure words listed as contextual above (`versio`, `licentia`, `fontes`,
`hospites`, `acceleratores`, `potestates`, `exitus`, and the four `numeri`
keys) occur in no compiler table: the CST parses no `ego` block (§8.6, blocked
on the `HASH` token), so their contextual status is the grammar's claim and
nothing has measured it. The operator words are complete and measured.

**2. Contextual keywords** — meaningful only in a specific position, and
ordinary identifiers everywhere else.

- `ego`-file structure (§10.1): `ego` `versio` `licentia` `fontes` `hospites`
  `acceleratores` `potestates` `numeri` `exitus`
- `numeri` keys and values (§5.4): `rotundatio` `reassociatio` `contractio`
  `subnormales`; `ad_parem` `vetita` `explicita` `conservata`
- reduction shapes (§5.4): `ordinata` `arborea`
- comparison and connectives (§8.5, §8.6): `lt` `le` `gt` `ge` `eq` `ne`
  `et` `vel` — contextual because operator position is never operand
  position (§8.6), which is what lets `<` mean generic arguments and
  nothing else
- exclusive or and shifts (§5.4, §8.6): `aut` `sursum` `deorsum` — on the
  same rule (`docs/design/wire-codec.md` D1; `tests/unit/cst_shift_xor.asm`:
  `firma aut = 1;` binds a name, and `autem` is not `aut`)
- remainder and bitwise and/or (§5.4, §8.6): `residuum` `atque` `sive` —
  the same rule again (`tests/unit/cst_intdiv_rem.asm`,
  `tests/unit/cst_bitand_or.asm`; `receptor.exsc` calls a function named
  `residuum`, in operand position, and it stays a call)
- byte order (§5.2): `maior` `minor` `nativus`; FFI (§5.3): `abi`

These are contextual on purpose. `versio`, `numeri` and `forma` are good Latin
words and good variable names; reserving them globally would be hostile in a
language whose identifiers are Latin, and would spend root-space for nothing.

**3. Capability atoms** (§4.6) — `Christus` `alloc` `sermo` `horologium`
`archivum` `rete` `fortuna` `ambitus` `Filum` `machina` `Crudum`. Identifiers in
the capability namespace, not reserved words.

### Operators and sigils

All already in evidence in this document, recorded here rather than introduced.

| token | meaning | first shown |
|---|---|---|
| `&T` | reference | §10.1 |
| `*T` | raw pointer — requires `Crudum` | §5.3 |
| `T:maior` | explicit byte order | §5.2 |
| `A..B` | range | §5.1 |
| `E?` | error propagation | §5.1 |
| `<…>` | generic arguments | §5.5 |
| `@nomen` | annotation — `@transitus`, `@nucleus` | §5.2, §5.5 |
| `->` | result type | §4.2 |
| `+` `+%` `+\|` | trapping, wrapping, saturating arithmetic | §5.4 |
| `( )` | parameter lists, argument lists, grouping | §4.2 |
| `[ ]` | indexing; array literals (§8.6; `tests/unit/cst_acies.asm`) | §5.1 |
| `{ }` | blocks, capability rows, `ego` sections | §4.2, §10.1 |
| `,` | separator | §4.2 |
| `;` | statement terminator | §4.5 |
| `.` | field and method access | §5.1 |
| `=` | binding and assignment | §4.5 |
| `-` `-%` `-\|` | negation and subtraction, three overflow modes | §5.4 |
| `/` | quotient — float since the float wave, integer since 2026-09-25 (`PUN_SLASH`, `compiler/x86_64/lexer/token.inc`) | §5.4 |
| `%` | remainder — exact alias of `residuum` (level 4) | §5.4 |
| `\|` | bitwise or — exact alias of `sive` (level 5b) | §5.4 |
| `^` | bitwise xor — exact alias of `aut` (level 5b) | §5.4 |
| `<<` `>>` | shifts — exact aliases of `sursum` and `deorsum` (level 5a; `>>` splits in generic-argument context) | §5.4 |
| `:` | type annotation | §4.2 |

The second half of that table was **missing** from the first draft, which
claimed everything was "already in evidence" and then omitted the punctuation
this document's own examples lean on hardest — `functio applica(v: f32, ...)`
uses four of them in one line. Found by the lexer, which had to tokenize `(`
and discovered §8.4 did not admit it. A closed token set that omits its own
examples' tokens is not closed; it is merely short.

The comparison words (`lt le gt ge eq ne`), the connectives (`et vel`), and
the exclusive-or and shift words (`aut sursum deorsum`) are **contextual** —
§8.6 settles their precedence and shows why they can stay contextual:
operator position is never operand position. Shifts and exclusive or are
settled as those words (§5.4, §8.6; `docs/design/wire-codec.md` D1;
`tests/unit/cst_shift_xor.asm`, `tests/programs/redundantia/`), and shifts
did not become `<<`/`>>` tokens. Remainder and bitwise and/or left this
list on 2026-09-25 as the contextual words `residuum`, `atque` and `sive`
(§5.4, §8.6; `tests/unit/cst_intdiv_rem.asm`, `tests/unit/cst_bitand_or.asm`);
the `*%`/`*|` families remain `[OPEN]`. Negation left
this list when the lowering landed: unary `-` checks and lowers — on an
integer to a trapping `sub T 0 x`, on a float to `fneg`
(`compiler/x86_64/lower/expr.inc`) — and the float wave's programs exercise
it end-to-end on both backends (`float_constants/`'s `negatum()`,
`float_division/`'s `negativa()`). `/` left the list with the same wave
as the IEEE-754 quotient on two float operands, and on 2026-09-25 gained
its integer reading — the truncated quotient, trapping on a zero divisor
and on the signed minimum over −1 (§5.4; `tests/unit/chk_ty_intdiv.asm`;
`tests/unit/chk_ty_floatops.asm` still pins that a float and an integer do
not mix). The numeric literal grammar is settled for
hexadecimal and for floats (below); binary and octal bases and digit
separators remain `[OPEN]`.

### Literals, comments, layout

- Comments are `//` to end of line. §8.1's bidi and invisible-control rule
  applies **inside them** — that is the Trojan Source class, and a lexer that
  scans only identifiers is defeated by an override sitting in a comment.
- String literals are `"…"`. §8.1's rule applies inside these too. Escapes are
  the only legal way to produce a bidi or invisible control codepoint.
  The escape alphabet (`docs/decisions/0022-string-literal-escapes.md`) is
  `\n` (LF, `0x0A`), `\r` (CR, `0x0D`), `\t` (HT, `0x09`), `\\` (`0x5C`),
  `\"` (`0x22`), `\0` (`0x00`), and `\u{H...}` (1 to 6 ASCII hex digits
  encoding a Unicode scalar value `0x0000..=0xD7FF` or `0xE000..=0x10FFFF` as
  UTF-8). Any other escape or malformed `\u{...}` is `EXS-E0210`. Escapes are
  decoded once during lowering before either backend runs.
- **A string literal may contain raw newlines.** They are part of the value,
  LF only (§8.1 rejects CRLF in source, so a literal cannot smuggle one in).
  There is no separate multiline form and no indentation stripping — stripping
  would mean the value depends on the source's leading whitespace, which is
  the ambient-state class §1 exists to remove.
- A malformed literal is `EXS-E0210`; an unterminated one is `EXS-E0202`.
- **Integer literals are a run of decimal digits, or `0x` followed by one or
  more hexadecimal digits in either case** — `0xd3` and `0xD3` are the same
  literal (`docs/design/wire-codec.md` D6; `tests/unit/lex_hex_literal.asm`
  accepts `0x0` `0xd3` `0xDEADBEEF` `0xffffffffffffffff` and rejects `0X10`
  `0x` `0x1G` `0b101`; `tests/unit/chk_ty_hexlit.asm` types the value;
  `tests/programs/redundantia/` runs on `0x1021` and `0xffff`).
  `0X` is `EXS-E0210`: one spelling of the prefix, so a formatter has
  nothing to normalise. `0x` with no digit, and a hex or decimal run that
  runs into an identifier character (`0x1G`, `10u32`), are `EXS-E0210`. The
  token class is `INT` for both forms; the value is typed by its
  expectation exactly as a decimal literal is, so a literal too wide for
  the type it lands in, or beyond 64 bits, is `EXS-E0308`.
- **Float literals are `DIGITS.DIGITS`, optionally followed by `e` and a
  decimal exponent (`2.5e1`), or `DIGITS e Exp` with no dot (`5e-1`, `1e300`)**
  — lowercase `e` only, the same one-spelling rule the hexadecimal prefix
  takes above. The exponent is an optional sign and one to three decimal
  digits; a fraction carries at least one digit after the dot; a leading dot
  is never a literal (`.` is field access). Every other shape — `1e`, `1e+`,
  a fourth exponent digit, a suffix like `1.5f32` — is `EXS-E0210`
  (`tests/unit/lex_float_literal.asm` pins every shape in this sentence).
  More than seventeen significant mantissa digits, or a value above the
  width's finite range (`1e309` as `f64`) or underflowing to zero from
  nonzero digits (`1e-338` as `f64`), is `EXS-E0308`: the literal did not
  fit. There are no suffixes — a float literal takes `f32` or `f64` from
  its expectation exactly as an INT takes an integer type, and the classes
  never cross (`firma x: f32 = 1;` and `firma y: u8 = 1.5;` are both
  `EXS-E0308`; the explicit conversion is `sicut f64` on an integer value,
  never a silent one). A **known defect, open at time of writing**: the
  checker leaves a *literal* cast operand pending (`__chk_ty_expr`'s `.cast`
  answers the target and settles nothing) and the lowering dies on the
  unsettled node (`__lwr_nty`'s rassert) — `7 sicut u8` and `7 sicut f64`
  SIGILL `exsc` where `firma j: u8 = 7;` then `j sicut u8` run clean. The
  crash predates the float wave (82ca9c9 reproduces it); the corpus never
  cast a literal until the float programs did, and they route around it
  through a variable. The fix belongs to the checker's owner: `.cast`
  must settle a pending operand. The text becomes IEEE-754 bits exactly once, at checker
  expectation-settle, by pure integer big-division with a single
  round-to-nearest-even at the target width
  (`compiler/x86_64/rt/dec754.inc`, golden-pinned over eighty values by
  `tests/unit/dec754_golden.asm`; `tests/programs/float_constants/` runs
  the whole chain from source text on both backends). One conversion, one
  rounding: the `strtod` double-rounding hazard is structurally absent, and
  `exsc` stays FPU-free.
- Layout is not significant. Blocks are `{ }`.

`[OPEN]` The rest of the numeric literal grammar — binary and octal bases
and digit separators — is not settled and is deliberately not invented
here. Hexadecimal and float syntax are settled above; nothing else is.

## 8.5 Control flow

Implemented: the CST parses every construct in this section, and whole
program directories type-check, lower and run them (`tests/programs/discerne/`,
`tests/programs/forma/`, `tests/programs/phi_loops/`). This banner previously
said the section was design only and the CST did not exist — stale since the
parser landed, and amended here rather than left contradicting the fixture
record. The section's *internal* open items stand: `quisque`'s cross-iteration
dependency analysis is still `[OPEN]` below.

### The claim

Three commitments already in this document are all properties of a **loop**:

- §5.4 — reduction *shape* is semantics, never an optimization.
- §5.5 — the declared tile nest maps onto CPU cache/SIMD and GPU grid/block/lane
  without reinterpretation.
- `certus` rule 6 (`docs/design/profile-certus.md`) — every loop carries a bound.

They were arrived at separately, for numerics, for devices, and for
certification. They converge:

> A loop that declares its shape is **simultaneously** deterministic,
> parallelizable, bounded, and certifiable.

Each declaration below is a promise the compiler can cash. None is decoration.

### Condition

```exsecutor
si x lt 0        { … }
sin x eq 0       { … }
aliter           { … }
```

`sin` is attested classical Latin for *"but if"* — Cicero's `si … sin …`
correlative. Every language in this lineage compounds the idea (`elif`,
`else if`, `elsif`); Latin supplies it as one morpheme, so Exsecutor takes it
for free. `aliter` ("otherwise") serves both this construct and `discerne`
below — one word, one meaning, two places.

### Selection

```exsecutor
discerne modus {
    casus arborea  { … }
    casus ordinata { … }
    aliter         { … }
}
```

The scrutinee is an ordinary expression. This example first read `discerne
forma` — using `forma`, which §8.4 reserves two lines above, as an identifier.
That is `EXS-E0220`, the code added in the same amendment, and the example
would have been rejected by the rule it was written to illustrate. Recorded
rather than silently corrected: it is the first evidence that §8.4's reserved
set is checkable against real text, and the first thing it caught was this
document.

**Exhaustive, with no fallthrough.** A missing arm is a diagnostic that *lists
the missing cases* and ships the edit — mechanically derivable, which is exactly
the class §8.3 says is suited to `exsc emenda`.

**Enforced since 2026-10-02 (`docs/design/sum-types.md` D3), and for most of
this document's life it was not.** A `discerne` with no `aliter` is
`EXS-E0351` unless its arms cover the scrutinee: a **sum** scrutinee by naming
every variant — the diagnostic carries the missing arms, in declaration order,
as an insertion fix, so the rendered diagnostic lists them — and a **scalar**
scrutinee (`uN`, `iN`, `mensura`, `u1`), whose value space is 2^N, by
`aliter` alone, with no fix, since the body is the author's
(`compiler/x86_64/checker/types/sum.inc`, `tests/unit/chk_ty_exhaustive.asm`:
twelve rows, each pinning the exact code set). Until then this was a
comparison chain with a fall-through: with no `aliter` and no matching arm,
the chain's last false edge went to the join and **nothing ran**, and
`tests/programs/discerne/`'s header pinned that and recorded the
contradiction rather than papering over it, which was the right call while
§13 had no code to refuse with. That fixture now writes `aliter` wherever it
had none; an empty one runs nothing, so all thirty of its checks kept their
values (sum-types.md §6 had predicted four would have to go). Duplicate and
unreachable arms are still not diagnosed — the first matching arm wins — and
that rule is `[OPEN]` in D3, with no code.

### Iteration

```exsecutor
dum COND terminus N { … }        // sequential, explicitly bounded
per i in 0..n { … }              // ordered: iteration k may observe k-1
quisque i in 0..n { … }          // independent: order unspecified
```

`per` and `quisque` differ in **one declared claim**: whether iterations observe
one another. That single bit is what everything downstream consumes.

The loop variable takes the range's element type — the type of `a..b`,
which is its operands' — or an `acies`'s element type. **A range both of
whose bounds are pending literals (`per i in 0..17`) types them, and the
variable, as `mensura`** — the index type, and what anyone writes over an
array (`docs/design/wire-codec.md`, M4 of its review; before it,
`__chk_ty_settled` made that loop `EXS-E0308`, because nothing supplied the
literals a width). `tests/unit/chk_ty_transitus.asm`: `0..8` types `i` as
`mensura`, and `per i in 3` — a pending iterable that is not a range — is
one `EXS-E0308`; `tests/programs/forma/` and §14 entry 23's driver write
`per i in 0..17`.

```exsecutor
quisque i in 0..n
    contrahe summa: +
    forma arborea
{ … }
```

`contrahe` ("draw together") names the accumulator and its operator; `forma`
names the reduction shape. `ordinata` and `arborea` are not coined here — §5.4
already established them in `summa_ordinata` and `summa_arborea`.

### What each declaration buys

| declaration | what it buys |
|---|---|
| `terminus N` | termination, and `certus` rule 6 becomes **syntax** |
| `quisque` over `per` | licence to vectorize, thread, or dispatch |
| `contrahe … forma` | §5.4's declared shape → CPU/GPU **bit-identity** (§5.5) |

**What `terminus N` does when reached.** The bound is evaluated once, before the first iteration. Each time the condition is found true the count advances; the entry that would be the N+1th does not happen — it is a runtime abort (§6.6's shape). The abort is the point: a loop that outruns its declared bound has made a false declaration, and `certus` rule 6 is syntax only because the syntax is enforced. This paragraph was missing — the table above named the construct and nothing said what happens at the bound (`docs/design/lowering.md`, finding 1).

**`certus` rule 6 stops being an analysis.** The profile currently requires
"every loop carries a bound" and `profile-certus.md` section 5 lists loop-bound
syntax as work that does not exist. Under this design a `dum` without `terminus`
is a parse-level fact. A safety-critical rule that reduces to a missing keyword
is enormously cheaper than one requiring a call-graph pass.

### Three properties that make this worth the keywords

**1. Declaring independence is not a capability.** `quisque` asserts a property
of the *body* — iterations do not observe one another — not authority to spawn
anything. Whether the compiler vectorizes, threads, or does nothing is a
lowering decision, exactly as §5.4 already says of reduction shape. Dispatching
to a device still requires `machina` (§5.5). This falls out of existing rules
rather than needing new ones, and it means `certus` rule 12's ban on `Filum` in
the control path does not accidentally forbid parallel loops.

**2. A misdeclared `quisque` should be a compile error, not a race.** If the
body carries a cross-iteration dependency, the declaration is false and the
compiler says so. `[OPEN]` — this needs dependency analysis, it is the largest
unproven claim in this section, and it may not be affordable in a hand-written
assembly frontend. If it is not, `quisque` degrades to a *trusted assertion* —
still useful, considerably less attractive, and it must be labelled as such
rather than quietly downgraded. **This is that label:** no dependency analysis
exists — the checker performs none (`docs/design/checker.md`) and the lowering
emits `per`'s control flow plus a flag the naive backend ignores
(`docs/design/lowering.md` §2.5) — so today `quisque` *is* a trusted assertion.

**3. The compiler says what is being left on the table.** A `per` whose body has
no cross-iteration dependency earns a diagnostic naming what `quisque` would
buy, with the edit attached. §8.3 already promises machine-applicable fixes;
aiming them at the construct developers touch most is the most direct answer
available to §16's *"diagnostics quality is not retrofittable."*

### Mood, as a convention for new keywords

`poscit` is indicative — *"it requires"* — and describes. `redde` is imperative —
*"give back!"* — and acts. New keywords follow `redde`: `rumpe` (break),
`perge` (continue), `contrahe`, `discerne` are all imperatives, because they
tell the machine to do something.

Stated as an **adopted convention, not a law discovered across the existing
set**: `publica` and `firma` are ambiguous between imperative and adjective, and
claiming a clean pattern over them would be reading one in.

### What this section does not do

- It does **not** exercise §3.9. §3.9.3 requires a new root to be collision-
  checked *against* every reserved keyword, so keywords are a separate namespace
  from morpheme-table roots. §3.8 and §15 #4 stay `[UNTESTED]`; `norma.algebra`
  is still the coinage process's first real test.
- It spends root-space. Fourteen words here can never be roots (§8.4).
- Numeric literal grammar beyond decimal, hexadecimal and floats (§8.4 —
  binary and octal bases, digit separators), and `sub`'s interaction with
  loop scopes, are unsettled and deliberately not invented.

## 8.6 Phrase grammar

Normative, and exercised: `compiler/x86_64/cst/` is the hand-written
recursive-descent parser this section describes, it parses every fixture
in `tests/unit/cst_*.asm`, every `tests/programs/` source and every
conformance entry, and "What building the parser corrected" below records
what it found. (This paragraph said "no parser exists, and nothing below
has parsed a single file" from the day it was written until long after
that stopped being true.) What this section fixes is the grammar the CST
(§9.1) is built against; what it does not fix is listed at the end, marked
`[OPEN]`. `[UNTESTED]` still: the LL(1) claim as a *property* — that no
construct needs a peek not listed under *Peeks* — holds for everything
parsed so far and is not proved; and the recovery design has been
measured only by `docs/design/diagnostics-review.md`'s Stage 1 sample.
The design record is `docs/design/phrase-grammar.md`; where the two disagree
this section wins.

### The constraint

The parser is hand-written recursive descent in freestanding x86-64 assembly,
producing the lossless, error-tolerant red-green CST of §9.1. Therefore the
grammar is **LL(1) with a fixed, enumerated set of two-token peeks** — no
backtracking, no unbounded lookahead. Every item and statement is decided by
its leading token; the parser always knows whether it is reading a type or an
expression; and §16's kill criterion is diagnostics, so a construct that makes
recovery hard is wrong even if it is parseable. Every peek is listed under
*Peeks*; a parser that needs one not listed there has found a defect in this
section.

### Six decisions

1. **`;` terminates every simple statement.** `firma`, `mutabilis`, the
   statement form of `sub`, `redde`, `rumpe`, `perge`, expression and
   assignment statements, and the module items `typus`, `firma`, `mutabilis`.
   Constructs ending in `}` take none. Layout is insignificant (§8.4), so
   without `;` a line beginning `(` `[` `-` `*` `&` is swallowed by the
   previous expression and misdiagnosed. Struct, `interfacies` and `externus`
   bodies are **separator-free**, as §4.3, §5.2, §5.3 and §10.1 write them: a
   type cannot be continued by an identifier or by `functio`, so the next
   member is decidable. A missing `;` is `EXS-E0201` with the insertion as its
   §8.3 fix payload.
2. **A lambda is `functio` in expression position** —
   `functio(x: f32) -> f32 { … }` — parameter types required, no `poscit`
   (§4.1 rule 5: its row is inferred and appears in its *type*, §4.2).
   `functio` has three roles that never share a position: item position is a
   declaration, type position a function type, expression position a lambda.
   `poscit` after a lambda's result type is `EXS-E0201`.
3. **`sub` has one production and two endings:** `sub P = e;` binds to the end
   of the enclosing block; `sub P = e { … }` binds for the block. Identical
   prefix, one-token decision, identical recovery (§4.5).
4. **Implementation reuses `interfacies`; the cast is `sicut`.**
   `interfacies Scriptura { … }` declares; `interfacies Scriptura in Scriptor
   poscit rete { … }` implements. One token after the head decides. `in` is
   already reserved, and the §10.1 line `publica interfacies legibilis`
   extends to `publica interfacies legibilis in lector` with no new word. The
   alternative `implet` was considered and rejected on §8.4's rule that a
   reserved word spends a root forever. The cast is postfix `sicut Type`:
   `n sicut u64` is §5.2's explicit widening; `w sicut dyn Scriptura poscit
   {rete}` is §4.4's trait object. After an operand `sicut` is a cast, inside
   a row a row item — the positions are disjoint. `impl`, `for` and `as`, as
   used by the probe fixtures, are inadmissible (§3.9.2).
5. **Module level** is `Annotation* ['publica'] Item`. `mutabilis` at module
   level **parses** and is rejected by the checker (`EXS-E0500`, `EXS-E0501`):
   a parse error can neither name the rule nor tell the capability-typed case
   apart. Module `firma` is a constant. There is no import statement; dotted
   paths are `Path`.
6. **Comparison is spelled with words, so `<` is never an operator.**
   `lt le gt ge eq ne` are contextual: an identifier in *operator* position is
   an operator, and identifiers otherwise occur only in *operand* position, so
   nothing collides and nothing is reserved. `<` after a path segment always
   opens generic arguments, and the lexer never forms `<<` `>>` `<=` `>=` —
   §8.4's closed token set does not contain them, so `acies<acies<f32, 4>, 4>`
   lexes as two `>` tokens. `a < b` is `EXS-E0201` **with the `<`→`lt` edit
   attached**. This settles what §8.4 left `[OPEN]` for the comparison words;
   `/` stays open.

   > An earlier draft specified the English message here — *"`<` opens
   > generic arguments; comparison is `lt`"*. That was wrong twice. §8.3 says
   > "codes are permanent; text is not" and that tools match codes rather
   > than prose, so pinning a sentence in a grammar section makes text
   > normative that the diagnostics section deliberately does not. And it
   > went unkept: `docs/design/diagnostics-review.md` measured this exact
   > case and found the span and the fix correct and the message
   > `unexpected token`, because `struct Diag` has no field to hold anything
   > else. What a grammar can normatively require is the code, the span and
   > the edit. It cannot require a sentence.

7. **A braced row holds atoms only.** `TypeRow` takes `Path`, never
   `sicut IDENT`: a function type has no parameter names, so there is
   nothing a `sicut` could name (`docs/design/checker.md`, finding 5). The
   parser accepted it and the checker would have had to reject it under
   `EXS-E0423`; it is now `EXS-E0201`, which is earlier and cheaper.

8. **The receiver is the first parameter, and `x.m(a)` is `m(x, a)`.** There
   is no `self`, no `Self`, no receiver syntax: a member of an interface or
   of an `interfacies X in T` block is an ordinary `Signature` whose first
   parameter is the receiver — typed as `T` in an implementation, and as the
   interface's own name in the interface, which there means *the
   implementing type* exactly as `dyn X` names *some* implementing type. A
   call `x.m(a…)` resolves `m` in `x`'s type, then in the interfaces that
   type implements, and passes `x` first. This is what `examples/imprime.exsc`
   already writes (`s.scribe(t)`, with `scribe(s: Scriptor, t: textus)`),
   and what §14 entry 12's fixture did not (`scribe(t: textus)`, arity 1
   against a call of arity 2 — finding 6). No new keyword, and §3.9's
   root-space is not spent on one.

### Expressions

Precedence climbing over a fixed table, one-token peek per step.

| level | operators | assoc |
|---|---|---|
| 1 postfix | `.f` `(…)` `[…]` `?` `<…>` `{…}` (struct literal, not in `ExprNS`; `tests/unit/cst_structlit.asm`) | left |
| 2 prefix | `-` `&` `*` | — |
| 3 cast | `sicut Type` | left |
| 4 multiplicative | `*` `/` `residuum` — `/` on floats since the float wave, on integers and `residuum` since 2026-09-25, parsed *and typed and lowered* (§5.4; `tests/unit/cst_intdiv_rem.asm` for the parse, `tests/unit/chk_ty_intdiv.asm` for the typing, `tests/programs/numerus_decimalis/` from source on both backends and big-endian); the `*%` `*\|` overflow forms are `[OPEN]` | left |
| 5 additive | `+` `+%` `+\|` `-` `-%` `-\|` | left |
| 5a shift | `sursum` `deorsum` — §5.4; `tests/unit/cst_shift_xor.asm` | none |
| 5b bitwise | `aut` `atque` `sive` — §5.4; `tests/unit/cst_shift_xor.asm`, `tests/unit/cst_bitand_or.asm` for the parse, `tests/unit/chk_ty_bitops.asm` for the typing (unsigned-only, same-type), `tests/programs/basis64/` from source | left within one word; two different words in one chain is `EXS-E0201` at the second (parenthesise) |
| 6 range | `..` | none |
| 7 comparison | `lt` `le` `gt` `ge` `eq` `ne` | none |
| 8 conjunction | `et` | left, short-circuit |
| 9 disjunction | `vel` | left, short-circuit |

`et` and `vel` **short-circuit**: the right operand is evaluated only when the
left has not decided the result. A call on the right makes the difference
observable, which is why it is stated (`docs/design/lowering.md`, finding 13).

Levels 5a and 5b are lettered so that the level numbers already cited in
code comments do not move. Shifts are non-associative like
comparison: `a sursum 1 sursum 2` is `EXS-E0201` at the second word by the
mechanism that rejects `a lt b lt c` — the production takes one operator,
and the next word is then unexpected where `;` or a lower-level operator was
required (`tests/unit/cst_shift_xor.asm`, with the parenthesised twin
accepted). `aut` does **not** short-circuit: it is arithmetic on unsigned
integers (§5.4), and both operands are always evaluated — it lowers to one
`xor` instruction (`tests/unit/lwr_bitops.asm`), so there is no second
block for a short circuit to skip. Left-first evaluation and left
associativity are both `[UNTESTED]` (§5.4; no fixture observes either).

`&` and `*` are prefix in operand position and binary or type sigils
elsewhere; the position decides, never the token. So does `[`: after an
operand it indexes (level 1), in operand position it opens an array
literal (below, `[UNTESTED]`). Logical negation is
`[OPEN]`: no §8.4 token exists for it, and a word cannot serve — prefix
position *is* operand position, so `non(x)` would be a call. `et`, `vel`,
`aut`, `sursum` and `deorsum` are contextual words like `lt` and have their
§8.4 tier-2 entries. Assignment `=` is a **statement**, never an operator: it
is excluded from conditions, and the lvalue check is semantic.

Generic arguments and struct literals attach only directly after a path
segment (`IDENT`, `. IDENT`, or `<…>`). **A struct literal is
`Path '{' [IDENT ':' Expr (',' IDENT ':' Expr)*] '}'`** —
`docs/design/wire-codec.md` D3; parsed in `tests/unit/cst_structlit.asm`,
typed in `tests/unit/chk_ty_structlit.asm`, lowered in
`tests/unit/lwr_transitus.asm`, run in `tests/programs/forma/`. Every field
of the `structura` appears exactly once, in any order; commas between; no
trailing comma, as in every other list here. A field the struct does not
declare is `EXS-E0301`; a field named twice is `EXS-E0302`; a field left out
is `EXS-E0304`, **once per literal** however many are missing; a path that
is not a `structura` — a function, a binding, a type that is not one — is
`EXS-E0305`. Faults in one literal are all reported: the initialiser
faults (`E0301`, `E0302`, `E0303`, `E0308`) in source order as the walk
meets them, then a missing field's `E0304` last, after the walk, at the
literal (`S { a: 1, z: 2 }` is `E0301` at `z` then `E0304` at `S`;
`checker/types/member.inc`). Initialisers are evaluated in source order
and stored in declaration order, so the emitted stores are a function of
the declaration, not of the spelling. Inside an `ExprNS` position the
literal is **re-admitted** by any bracket that closes before the block can
begin — `( )`, `[ ]`, a call's arguments, a literal's own braces — and by
the statements of any block nested there, so `si (S { a: 1 }).a eq 1 {`
parses; this is the rule Rust uses for the same ambiguity.
`cst_structlit.asm` pins `( )` (row 6) and a call's arguments (row 7);
`[ ]`, a nested block's statements, and the `sin` position are
`[UNTESTED]` — the parser handles them by the same flag, and no row reads
the result.
Missing fields are **not** zero-filled: a binding read before assignment is
`EXS-E0307`, and zero-filling a `@transitus` literal would put bytes on the
wire that no source line wrote — the disclosure class `@transitus` exists
to close. **`ExprNS`** is the expression grammar with that suffix disabled,
and is used in every position where a `{` block follows an expression:
`si`, `sin`, `dum`, `terminus`, the `per`/`quisque` range, `discerne`, and
the right-hand side of `sub` — so `si x {` is a condition and a block, and a
literal in one of those positions is parenthesised.

**Array literals** — specified here from `docs/design/receptor.md` D2,
the HydraModem receiver's design; the transmitter's design
(`docs/design/modem.md` D4) recorded the first evidence for them and
deferred the decision to a program with the receiver's tables and buffers
in hand. Parsed, typed, lowered and run: `tests/unit/cst_acies.asm` (both
forms, `a[0]` still an index and `[1, 2][0]` a literal then an index, the
three `EXS-E0201`s), `tests/unit/chk_ty_acies.asm` (every rejection below
beside an accepted twin), `tests/unit/lwr_acies.asm` (source-order
evaluation, ascending stores, the repeat as a loop), `tests/programs/acies/`
(a literal at every admitted element type, the transmitter's 48-entry
sine table read back against the function that computes it), and the
receiver and transmitter in `examples/hydramodem/`, which are written in
them. Two forms, both in **operand position** — a `[` after an operand is
the index — and one token decides between them after `[ Expr`:

- `[e1, e2, …, en]`, `n ≥ 1`, commas between, no trailing comma (as in
  every other list here), of type `acies<T, n>`;
- `[e; N]`, `N` an integer literal, `N ≥ 1`: `e` is evaluated **once** and
  every element is a copy of its value; type `acies<T, N>`.

The element type `T` is the expected type's element type when there is an
expected type (a binding annotation, a parameter, a field initialiser);
otherwise the type of the first element that is not a pending literal;
pending literals then take it, as they take the other operand's type for
`+`. Every element must have that type, or `EXS-E0303` at the first that
does not. A list of pending literals alone, with no expected type, is
`EXS-E0308`, as a lone pending literal is. **`N` is part of the type**, so
`acies<u8, 17>` initialised by a sixteen-element list is `EXS-E0303`, not
an arity fault. Element types admitted: the integers (`uN`, `iN`,
`mensura`), the floats (`f32`, `f64`, with the float wave —
`tests/unit/chk_ty_floatops.asm` accepts `acies<f64, 4> = [1.5; 4]`, a
program now needing it), and `@transitus` structs (integer-element ones
only — a float field stays `EXS-E0321`, §5.2's wire settlement); any other
element is `EXS-E0305` until a program needs it. The float elements alone
carry whole-acy arithmetic: `+ - * /` on two acies of one float element
type and one lane count `N ∈ {2, 4, 8}`, every other whole-acy shape one
`EXS-E0305` at the operator (§5.4's Vectors;
`tests/unit/chk_ty_aciesops.asm`). `[]` is `EXS-E0201` and
`[e; 0]` is `EXS-E0308`. Elements are evaluated in source order and stored at
ascending indices. The literal is a **value**: binding it copies, as
binding any aggregate does (§5.2), and `[1, 2][0] = 3` is `EXS-E0306`.
**A binding declared without a literal is not zero-filled**: `mutabilis
a: acies<u8, 40>;` written by element before any assignment stays
`EXS-E0307` (as measured, `docs/design/modem.md` finding 6), and `[0; 40]`
is how a program asks for zeros — the rule struct literals took above,
for the same reason. A struct literal is re-admitted inside `[ ]` as
already stated, so `[S { a: 1 }; 4]` is a literal of four structs. The
literal is admitted in `ExprNS`: `[` cannot begin a block. A repeat form
lowers to a loop, not to `N` stores (the reference lowering unrolls at or
below eight elements and loops above, `tests/unit/lwr_acies.asm`; the
bytes are the same). Whether a literal may initialise a module-level
`firma` is admitted in principle (decision 5 makes one a constant) and
**does not lower today**: the front end accepts `publica firma probatio:
acies<u16, 4> = [1, 2, 3, 4];` and the lowering traps on the first read
under `-o`, because a module `firma`'s initializer must be a plain literal
node (`docs/design/modem.md` D4, measured) — an implementation gap, not a
rule; a table is written as a function returning the literal until it is
closed. Tuples, slices, open-ended ranges, named arguments and compound
assignment are `[OPEN]`; none of them needs a new peek.

### Types

`Type ::= ('&' ['mutabilis'] | '*')* CoreType (':' IDENT | 'apud' IDENT)*`. Prefixes are the
reference and raw-pointer sigils; suffixes are byte order (`u32:maior`) and
placement (`acies<f32, 1024> apud machina`, §5.5). `maior` `minor` `nativus`
are contextual. A `:` after a `CoreType` is a suffix; a `:` after an
identifier in a parameter, field, binding or generic parameter is an
annotation — `x: u32:maior` reads left to right with no peek.

**Bit-width types are decided by the parser.** In type position an identifier
of the form `u` followed by digits is a `BitType`, admitted only for widths
1–7 and 8, 16, 24, 32, 40, 48, 56, 64. This is what makes §5.2 rule 2 literally
true: `u12` *does not parse*, `EXS-E0201`. A byte-order suffix on a `BitType`
of width below 8 is likewise `EXS-E0201` (§5.2 rule 3). The check is one
table lookup on the token text.

Function types are `functio(A, B) -> C [poscit {R}]`, trait objects
`dyn Path [<…>] [poscit {R}]`. In type position the row is **braced**, because
these types sit in comma-separated lists where a bare row is ambiguous;
§4.4's `poscit P` is schematic for `poscit {P}`. Nested function types bind a
row innermost; parenthesise to override.

**`refero<T>` has a type form** (§6.4). `refero` is a tier-1 reserved word
(§8.4) and the `CoreType` alternative below is spelled with it directly rather
than through `Path`, so the peek is `refero <` — one token, at a token no
enclosing production can want, since `<` is a delimiter and never an operator
(decision 6). The amendment is deliberately this narrow: the TYPE form is
settled and a **bare** `refero` is still `EXS-E0201` at the word, because the
form the language admits is `refero<T>` and not the name. Evidence:
`tests/unit/cst_refero_type.asm` (the accepted form, the nested form
`refero<refero<u32>>`, the bare word refused, and the unclosed `<` carrying
decision 6's `lt` edit) and `tests/unit/chk_ty_e0520_refero_source.asm` (§14
entry 13's own source, now parsed rather than hand-built, reaching `EXS-E0520`).
`refero_communis<T>` needs none of this: it is an ordinary identifier and
always parsed as `Path [GenericArgs]`.

### Where `poscit` attaches

| position | form | ends at |
|---|---|---|
| function declaration, interface member, `externus` member | bare row after `-> Type` or `)`; or the empty row braced, `poscit {}` | first token that is not `,`; the `}` of `poscit {}` |
| implementation head (`interfacies … in T poscit …`) | bare row, or `poscit {}` | `{` |
| function type, `dyn` type | braced `poscit { … }` | `}` |
| lambda | none — `EXS-E0201` if present | — |

`RowItem ::= Path | 'sicut' IDENT` in both forms. `poscit {}` is an explicit
empty row, **in a declaration as in a type**. `DeclRow` admits exactly one
braced alternative, `'poscit' '{' '}'`, and no other: `poscit {rete}` on a
declaration is `EXS-E0201` at the `{`, as is a bare `poscit` with no item. What
decides it is the two tokens after `poscit`, `{ }`, both of them — a lone `{`
after a bare `poscit` is a function body, and reading it as the opening of a
braced row would swallow the body and move the error from the `{` to somewhere
inside it. A comment or whitespace between the braces is not a token, so
`poscit { }` is the same row. A written empty row is a *declared* row (§4.1
rule 6): a private function that writes it is held to it and does not infer.
A lambda still takes no `poscit`, `poscit {}` included (decision 2). A type consumes
`poscit` **only when the next token is `{`** — so a declaration whose result
type is a function type still takes a bare row without parentheses, and a
body is never mistaken for a row. The one odd corner is deterministic:
`-> functio(A) -> B poscit {rete} poscit alloc {` is a braced row on the
result type followed by the declaration's own bare row, then the body. It is
also where the declaration's own empty row is spelled when the result is a
function type: `-> functio(A) -> B poscit {} poscit {} {` — the first `poscit {`
is the type's, by the peek above, and the second is the declaration's. With
only one, the declaration has no row of its own.

### Grammar

Terminals are §8.4's tokens; `IDENT` `INT` `STRING` are the lexer's classes.
`[…]` optional, `(…)*` repetition, `|` alternation.

    Module        ::= Item* EOF
    Item          ::= Annotation* ['publica'] ItemBody
    Annotation    ::= ANNOT                                  (* one token: §8.4's `@nomen`; arguments [OPEN] *)
    ItemBody      ::= FunctionDecl | StructDecl | TypeDecl | InterfaceDecl
                    | PotestasDecl | ExternusBlock | BindingStmt
    FunctionDecl  ::= Signature Block
    Signature     ::= 'functio' IDENT [GenericParams] ParamList ['->' Type] [DeclRow]
    ParamList     ::= '(' [Param (',' Param)*] ')'
    Param         ::= IDENT ':' Type
    GenericParams ::= '<' GenericParam (',' GenericParam)* '>'
    GenericParam  ::= IDENT [':' Type]
    DeclRow       ::= 'poscit' ( RowItem (',' RowItem)* | '{' '}' )
    TypeRow       ::= 'poscit' '{' [Path (',' Path)*] '}'
    RowItem       ::= Path | 'sicut' IDENT
    StructDecl    ::= 'structura' IDENT [GenericParams] '{' Field* '}'
    Field         ::= IDENT ':' Type
    TypeDecl      ::= 'typus' IDENT [GenericParams] '=' (SumBody | Type) ';'
    SumBody       ::= Variant (',' Variant)*                 (* sum-types.md D1: parsed,
                                                      built and laid out;
                                                      constructors, patterns,
                                                      typing, lowering [OPEN] *)
    Variant       ::= 'casus' IDENT ['(' Type (',' Type)* ')']
    InterfaceDecl ::= 'interfacies' Path [GenericParams]
                      ( '{' Member* '}'
                      | 'in' Type [DeclRow] '{' FunctionDecl* '}' )
    Member        ::= Signature [Block]
    PotestasDecl  ::= 'potestas' IDENT '=' '{' [Path (',' Path)*] '}'
    ExternusBlock ::= 'externus' '(' STRING ',' IDENT ':' IDENT ')' '{' (['publica'] Signature)* '}'
    BindingStmt   ::= ('firma' | 'mutabilis') IDENT [':' Type] ['=' Expr] ';'

    Block         ::= '{' Stmt* '}'
    Stmt          ::= BindingStmt | SubStmt | JumpStmt | IfStmt | WhileStmt
                    | ForStmt | MatchStmt | Block | Expr ['=' Expr] ';'
    JumpStmt      ::= 'redde' [Expr] ';' | 'rumpe' ';' | 'perge' ';'
    SubStmt       ::= 'sub' Path '=' ExprNS ( ';' | Block )
    IfStmt        ::= 'si' ExprNS Block (('sin' | 'aliter' 'si') ExprNS Block)* ['aliter' Block]
    WhileStmt     ::= 'dum' ExprNS ['terminus' ExprNS] Block
    ForStmt       ::= ('per' | 'quisque') IDENT 'in' ExprNS
                      Contrahe* ['forma' IDENT [INT]] Block
    Contrahe      ::= 'contrahe' IDENT ':' ArithOp
    MatchStmt     ::= 'discerne' ExprNS '{' MatchArm* ['aliter' Block] '}'
    MatchArm      ::= 'casus' Pattern Block
    Pattern       ::= Literal | Path | Path '(' IDENT (',' IDENT)* ')'
                                                    (* sum-types.md D2: parsed and
                                                      built, bindings scoped to the
                                                      arm; typing against the
                                                      scrutinee's variants [OPEN];
                                                      nested patterns refused *)

    Expr          ::= Or           (* ExprNS: identical, level-1 '{' suffix disabled *)
    Or            ::= And ('vel' And)*
    And           ::= Cmp ('et' Cmp)*
    Cmp           ::= Range [CmpOp Range]
    CmpOp         ::= 'lt' | 'le' | 'gt' | 'ge' | 'eq' | 'ne'
    Range         ::= Xor ['..' Xor]
    Xor           ::= Shift (BitWord Shift)*                 (* level 5b (CST_XOR_EXPR); tests/unit/cst_shift_xor.asm, cst_bitand_or.asm *)
    BitWord       ::= 'aut' | 'atque' | 'sive'               (* xor / bitwise-and / bitwise-or; ALL BitWords in one
                                                      unparenthesised chain must be the SAME word -- mixing them,
                                                      as in `a atque b sive c`, is EXS-E0201, because C's `& ^ |`
                                                      precedence is a documented bug source (parse.inc, "one
                                                      level-5b word per unparenthesised chain"). This production
                                                      formerly listed only `aut`; `atque`/`sive` were parsed, typed,
                                                      lowered and run but absent from this BNF *)
    Shift         ::= Add [ShiftOp Add]                      (* non-associative; same fixture *)
    ShiftOp       ::= 'sursum' | 'deorsum'
    Add           ::= Mul (('+' | '+%' | '+|' | '-' | '-%' | '-|') Mul)*
    Mul           ::= Cast (MulOp Cast)*                      (* flat, left-associative, and MIXES
                                                      FREELY: `a / b residuum c * d` is one flat
                                                      MUL_EXPR with four operands *)
    MulOp         ::= '*' | '/' | 'residuum'
    Cast          ::= Unary ('sicut' Type)*
    Unary         ::= ('-' | '&' | '*') Unary | 'radix_quadrata' Unary | Postfix
                                                     (* §5.4's square root; a
                                                      RESERVED word, so no peek
                                                      -- tests/unit/cst_radix_quadrata.asm *)
    Postfix       ::= Primary Suffix*
    Suffix        ::= '.' IDENT | '(' [Expr (',' Expr)*] ')' | '[' Expr ']' | '?'
                    | GenericArgs                            (* after a path segment only *)
                    | StructLit                              (* after a path segment only; not in ExprNS; tests/unit/cst_structlit.asm *)
    StructLit     ::= '{' [FieldInit (',' FieldInit)*] '}'
    FieldInit     ::= IDENT ':' Expr
    Primary       ::= Literal | '(' Expr ')' | Lambda | IDENT | ArrayLit
    ArrayLit      ::= '[' Expr (',' Expr)* ']' | '[' Expr ';' INT ']'   (* [UNTESTED]; docs/design/receptor.md D2 *)
    Lambda        ::= 'functio' ParamList ['->' Type] Block
    Literal       ::= INT | STRING | FLOAT                  (* INT: decimal or 0x hex; FLOAT: §8.4's
                                                      two forms, one spelling of 'e', no suffixes;
                                                      binary/octal bases [OPEN] *)
    ArithOp       ::= '+' | '+%' | '+|' | '-' | '-%' | '-|' | '*' | '/'   (* '/': float and integer
                                                      operands, both settled 2026-09-25 (§5.4/§8.4);
                                                      `tests/unit/cst_intdiv_rem.asm`,
                                                      `tests/unit/chk_ty_intdiv.asm` *)

    Type          ::= ('&' ['mutabilis'] | '*')* CoreType (':' IDENT | 'apud' IDENT)*
    CoreType      ::= BitType | Path [GenericArgs] | '(' Type ')'
                    | 'dyn' Path [GenericArgs] [TypeRow]
                    | 'functio' '(' [Type (',' Type)*] ')' '->' Type [TypeRow]
                    | 'refero' GenericArgs                 (* §6.4; peek `refero <`;
                                                      tests/unit/cst_refero_type.asm *)
    BitType       ::= IDENT                                  (* 'u' + admitted width *)
    GenericArgs   ::= '<' TypeArg (',' TypeArg)* '>'
    TypeArg       ::= Type | INT
    Path          ::= IDENT ('.' IDENT)*

    EgoFile       ::= 'ego' Path '{' EgoEntry* '}' EOF
    EgoEntry      ::= 'versio' STRING | 'licentia' STRING
                    | 'fontes' '{' (Path HASH)* '}'
                    | ('hospites' | 'acceleratores' | 'exitus') '[' [Target (',' Target)*] ']'
                    | 'potestates' '{' [Path (',' Path)*] '}'
                    | 'numeri' '{' (IDENT IDENT)* '}'
                    | 'publica' ( Signature | 'typus' IDENT | 'structura' IDENT
                                | 'interfacies' Path ['in' Type] )
    Target        ::= IDENT ('-' IDENT)*

CST node kinds are these nonterminals plus `ERROR` and `MISSING`. The `ego`
file (§10.1) shares the lexer and the `Type`, `Signature` and `Path`
productions — the two must not drift — and has its own entry point, selected
by the driver and confirmed by the first token `ego`. Its entries are
keyword-led and self-delimiting, so it needs no `;`.

### Peeks

Every place the parser looks past the current token, and how it resolves.

| where | peek | resolution |
|---|---|---|
| statement start `functio` | `functio IDENT` | a nested named function: `EXS-E0201`, **no fix payload**; otherwise a lambda expression statement |
| after a function or `dyn` type | `poscit {` | braced `TypeRow` belongs to the type; bare `poscit` belongs to the enclosing declaration |
| after a declaration's `poscit` | `{ }` | the explicit empty row; anything else is a `RowItem` list, and a `{` not followed by `}` is the missing item's error, at the `{`, with the body still parsed as a body |
| struct / `interfacies` / `externus` body recovery | `IDENT :` or `}` | next member, or end of body |
| `TypeArg` | `INT` | value argument (`acies<f32, 1024>`); anything else is a `Type`; a named constant parses as `Path` and is resolved semantically |

Everything else is one token: `sub … ;` vs `sub … {`; `redde ;` vs
`redde Expr ;`; `interfacies X {` vs `<` vs `in`; `dum … terminus` vs
`dum … {`; `Expr =` vs `Expr ;`; `.` vs `..` (the lexer munches `..` first,
so `1..n` is `INT .. IDENT` — this depends on the `[OPEN]` numeric grammar
requiring a digit after a float's `.`); `casus` vs `aliter` vs `}`.

### Recovery

Synchronisation sets are small and fixed. Statement level: `;` and `}`, plus
the statement-leading keywords. Module level: `@`, `publica`, and the
item-leading keywords. Lists: `,` and the closing bracket. Bodies: the
`IDENT :` peek above. **No production consumes a `}` it did not open.** A
required token that is absent becomes a zero-width `MISSING` node; skipped
tokens go into an `ERROR` node; whitespace and comments are leading trivia of
the following token; and bytes the lexer consumed without tokenizing — an
`EXS-E0210` run, an `EXS-E0202` unterminated literal — reach the tree as
trivia, or the round trip is not byte-exact. **§8.1's rejected codepoints
never reach here at all**: §8.1 is a gate, so a file failing it is not
tokenized, and there is nothing to parse. An earlier draft of this paragraph
said they arrive as error tokens; that describes a lexer this project does
not have. Codes: `EXS-E0201` for any token where another was
required; `EXS-E0202` for a bracket, block, or `<…>` still open at end of
input; `EXS-E0203` for end of input inside any other construct; `EXS-E0220`
for a reserved word in identifier position; `EXS-E0210` is the lexer's. §13's
`02xx` range is coarse on purpose and nothing here needs a code it lacks.

### What this section corrects

`;` is now mandatory where §4.2 (`redde f(construe(v))`), §5.1 (`firma t:
textus = …`) and `examples/saluta.exsc` (`redde "…"`) omit it. Those were
written before this section and are wrong under it; the rule stands, because
the alternative is the misdiagnosis in decision 1. `examples/imprime.exsc`
parses as written. `interfacies` declaration bodies now hold `Member`, which
is §5.3's and §10.1's separator-free form, not a `;`-terminated one.

**`forma` takes a width, and the first draft of this grammar did not admit
one.** §5.4 defines `arborea w` and turns on it — the remainder rule is stated
in terms of `ceil(n / w)` — and `docs/design/ssa-ir.md` emits
`redinit f32 fadd arborea 8`. A bare `forma arborea` could not have been
lowered. The `INT` is **required after `arborea` and forbidden after
`ordinata`**, which is a semantic rule rather than a grammatical one: both
spellings parse, and a missing or surplus width is a checker diagnostic.
Found by `docs/design/typed-ast.md` asking what the tree must reserve.

### What building the parser corrected

`compiler/x86_64/cst/` implemented this section and reported ten findings.
Five were errors here and are fixed above: `Annotation` is **one** token
(§8.4's `@nomen`), not `'@' IDENT`; `abi` is a tier-2 contextual word, not a
terminal, and this notation did not distinguish the two kinds; `MatchArm` and
`Contrahe` needed names, because a CST cannot hold an unnamed repetition
group; the `functio IDENT` fix was specified as `firma nomen = functio(…) … ;`,
which is **three insertions at three places** where `diag/fix.inc` carries one
span and one text, so that diagnostic now carries no fix payload rather than a
partial one that would not compile; and recovery described error tokens that
§8.1's gate makes impossible.

Two were implementation latitude this section does not constrain and should
not. **A node per precedence level is not required where the level matched no
operator** — read literally, eleven levels would make every atom eleven nodes deep;
the parser emits a level's node only when that level consumed an operator.
And **`ExprNS` was exactly `Expr`** when the parser was built, because struct
literals were `[OPEN]` and they are the only thing it excludes; it stayed a
separate entry point because it is called from seven positions that would
differ once they existed. They are now specified above and parsed
(`tests/unit/cst_structlit.asm` walks six of the seven positions — `si`,
`dum`, `terminus`, `per`, `discerne`, `sub`; `sin` is `[UNTESTED]`), and
`ExprNS` is where they are excluded.

**What held is the part worth recording.** The parser needed *no two-token
peek this section does not list*. `-> functio(u32) -> u8 poscit {rete} poscit
alloc {` parses with zero diagnostics, as does `acies<acies<f32, 4>, 4>`, and
`a < b` is diagnosed at the `<` with a replace-fix to `lt`. Decision 6 —
refusing symbolic comparisons — is what makes that last one possible.

### Not settled here

- `[OPEN]` Numeric literal grammar beyond decimal, hexadecimal and floats
  (§8.4: binary and octal bases and digit separators are open; hex and floats
  are settled, `tests/unit/lex_hex_literal.asm`,
  `tests/unit/lex_float_literal.asm`, and the float rule's "a fraction carries
  at least one digit after the dot" is what lets `1..n` lex as `INT .. IDENT`).
  The `HASH` token is a separate gap that no literal rule closes:
  `sha256-1a2b…` is neither identifier nor literal under any rule, settled or
  open, and needs its own token (`docs/design/phrase-grammar.md` H12), so
  `fontes` cannot yet be lexed. An earlier version of this bullet listed
  floats as open and said the literal grammar blocked `HASH`; neither held.
- Sum types and constructor patterns — **settled, by
  `docs/design/sum-types.md` D1–D3 and D5, and implemented in the checker**;
  this bullet was `[OPEN]` until 2026-10-02 and keeps its history below.
  D1 puts variants under `typus`, led by the already-reserved `casus` (no new
  keyword, and no new sigil — `,` separates variants, for the reason shifts
  never became `<<`); the one-token peek after `typus IDENT [GenericParams]
  '='` is at `casus`, which no enclosing production can want
  (`compiler/x86_64/cst/parse.inc`'s `__cst_sum_body`,
  `tests/unit/cst_typus_sum.asm`). D2 adds `Path '(' IDENT (',' IDENT)* ')'`
  to `Pattern` above on a peek at `(`, and its typing: a **variant is a
  module-scope name** (so it collides with a constant of the same name,
  `EXS-E0302`); a **constructor** `prosperum(n)` — or a bare `ordinata` for a
  payload-less variant — has its sum's type, its payload count is checked
  (`EXS-E0304`) and each payload is typed against the variant's element type;
  a **generic** sum's type arguments come from an explicit
  `prosperum<mensura, erratum>(n)` or from the expected type (an annotation,
  a parameter, `redde`, an assignment target), and a generic constructor with
  neither is `EXS-E0304` — nothing is inferred from a payload. A **pattern's
  path is resolved against the scrutinee's variants first** and only then
  against the value namespace (`EXS-E0303` if it names something else,
  `EXS-E0301` if nothing), so a local constant cannot capture a variant
  pattern; its bindings take the payload's element types and are assigned by
  the match; their count is the payload's (`EXS-E0304`)
  (`compiler/x86_64/checker/types/sum.inc`, `tests/unit/chk_ty_sum_typing.asm`).
  D3 is §8.5's exhaustiveness rule above. The representation is the tree's
  (`AST_SUMBODY`, `AST_VARIANT`, `AST_D_VARIANT`, `AST_TY_SUM`, and
  `AST_TY_ARGS` for a generic sum's argument list,
  `compiler/x86_64/ast/kinds.inc`), and pass 4 lays a sum out by D6 — the tag
  at byte 0, the variant's index in declaration order, one byte up to 256
  variants; then the widest payload, packed; alignment 1; `:nativus`, so a
  sum on the wire is `EXS-E0321` through §5.2's existing rule
  (`tests/unit/chk_row_layout_sum.asm`, `tests/unit/chk_ty_typus_sum.asm`,
  which also pins that a recursive sum is refused as `EXS-E0303`, class C,
  whichever `typus` form spells the infinite type). An instance of a generic
  sum is sized from its substituted payloads. Both are LOWERED with no new IR
  instruction (`compiler/x86_64/lower/sum.inc`): a constructor is a `store`
  of the tag and one store per payload element, a sum-typed `discerne` loads
  the tag once and compares it with each arm's variant index, the last arm of
  an exhaustive match taken without a test, and a binding is a load of its
  element (`tests/unit/lwr_discerne.asm`, `tests/programs/summa/`,
  `tests/programs/eventus/`, on the reference backend and the C backend's
  differential builds). Still `[OPEN]`, each deferred
  there by name rather than folded in: nested patterns (refused as
  `EXS-E0201` at the parse), range patterns, the unreachable-arm rule, `?`'s
  meaning (the next bullet) and recursive sums beyond their refusal.
- `[OPEN]` **`?` is used by this document and refused by the compiler.** It
  is lexed (`PUN_QUESTION`, `compiler/x86_64/lexer/token.inc`), spelled in the
  CST's punctuation table, admitted by `Suffix` in the grammar above, named in
  §8.4's sigil table as `E?`, "error propagation", citing §5.1 — and §5.1 uses
  it twice in its own illustrative block (`abassus.quaere("/")?`,
  `via.sectio(0..ubi)?`) without a sentence anywhere in this document saying
  what it does. `docs/design/sum-types.md` D4 settles the meaning as design —
  the `prosperum` payload, or an early return of the `adversum` from an
  enclosing function whose error type matches, with error *conversion*
  deferred — and it is not built: D5 does not need it, since an `eventus` is
  matched with `discerne`. Until it is, **every `e?` is `EXS-E0305` at the
  `?`** (`compiler/x86_64/checker/types/types.inc`'s `.try:` arm;
  `tests/unit/chk_ty_eventus_arity.asm` row 7), which is D4's own interim
  rule. That arm used to require the builtin `eventus` kind and answer its
  first type argument — an unconditional unwrap with no error branch, which
  the lowering then refused by name, so a program that type-checked trapped
  the compiler; with `eventus` the prelude's sum no operand had that kind
  any more, and the refusal is now explicit rather than accidental. An
  earlier version of this bullet said `?` "means nothing" and that the
  checker's behaviour was "unmeasured", inferring the second from the corpus
  containing no `?`. It was wrong on both counts and on §5.1; recorded here
  per the evidence note rather than overwritten.
- `[OPEN]` Brand syntax `positio<'t>` (§5.1): `'` is not a §8.4 token.
- `[OPEN]` Generic implementation heads: `interfacies Legibilis<T> in
  acies<T, N>` leaves `N` unbound.
- `[OPEN]` Operators: logical negation and the `*%` `*|` family. This
  list used to lead with `/`, then with remainder and **bitwise and/or**;
  float `/` was settled by the float wave (`float_division/`); the integer
  quotient, `residuum`, `atque` and `sive` were parsed and lowered at the IR
  on 2026-09-25 and became reachable **from source** on 2026-09-26, when the
  checker's typing arms and `__lwr_binop`'s opcode map were widened (§5.4,
  §8.4; `tests/unit/cst_intdiv_rem.asm` and `cst_bitand_or.asm` for the
  parse, `tests/unit/chk_ty_intdiv.asm` and `chk_ty_bitops.asm` for the
  typing) — by the programs this bullet said to wait for: a decimal printer
  (`tests/programs/numerus_decimalis/`) and a Base64 encoder
  (`tests/programs/basis64/`). **For one day the spec claimed the settlement
  and the compiler refused all four**: `a / b` on two integers was
  `EXS-E0305` and `residuum`, `atque` and `sive` killed `exsc` with a
  checker `rassert`. The programs could not be written, which is how the
  gap was found — and `atque` and `sive` had a quieter half, admitted
  unchecked on the pending-literal path, so `firma q: i8 = 1 atque 2;`
  compiled clean on signed operands (both measured and now refused; §5.4's
  bitwise bullet records what the Base64 encoder does and does not pin). The DeModFrame codec
  (`docs/design/wire-codec.md`) had needed none of them — `@transitus`
  field access is the mask and shift machinery. Shifts and exclusive or
  were settled earlier as `sursum` `deorsum` `aut`
  (`tests/unit/cst_shift_xor.asm`), and none of these became symbol tokens.
- `[OPEN]` The `refero` EXPRESSION form — how a program CONSTRUCTS one. The
  TYPE form `refero<T>` is settled above (`tests/unit/cst_refero_type.asm`,
  `tests/unit/chk_ty_e0520_refero_source.asm`); this bullet used to say
  `refero` "has no phrase-level form here", and that half of it is no longer
  true. Also `[OPEN]`: `apud` is admitted only as a type suffix; annotation
  arguments; labelled `rumpe`/`perge`; a `sub` list form; `si`/`discerne` as
  expressions. Struct literals were on this list and are settled above
  (`tests/unit/cst_structlit.asm`); array literals were on it and are
  settled above (`tests/unit/cst_acies.asm`).
- `[OPEN]` `sub` inside `per`/`quisque` bodies (§8.5).
- `[OPEN]` Whether an unbounded `dum` is admitted outside the `certus` profile.
  The grammar makes `terminus` optional so that its absence is a CST fact the
  profile can reject (§8.5); the full language's answer is not given.

---

# 9. Compilation and the build model

## 9.1 Pipeline

```
source → lossless CST → typed AST → SSA IR → backend
```

- **Lossless CST** (red-green tree, Roslyn/rowan). Error-tolerant, preserves trivia. Required for LSP and formatter.
- **Typed AST**, spans on every node. *Typed* means the slots exist, not that
  they are filled: §16 puts the AST in Stage 1 and the type checker in Stage 2,
  so the tree is built with empty type slots and Stage 2 fills them **in
  place**. It is an annotation pass, not a rewrite — the language has no
  implicit conversions (§5.2's `mensura`, §5.4's promotion, §6.3's boxing are
  all explicit), so a checked tree has the same shape as an unchecked one. See
  `docs/design/typed-ast.md`; the checker that fills them is
  `docs/design/checker.md`.
- **SSA IR** built from the AST via Braun et al. (CC 2013) — on-the-fly, no prior analysis, minimal and pruned.

"Straight from IR" means **owning the mid-level SSA IR**, not skipping the AST. Skipping it costs diagnostics, LSP, and macros, and cannot be undone later.

## 9.2 Backend

**Two backends, with distinct roles.** This replaces "C backend first," which
was stated without defending an asymmetry it created: the compiler is written
in fasmg assembly for the purity contract (§18.1), and then emitted C — a
routing decision nobody priced.

| backend | role |
|---|---|
| **fasmg** | **the reference.** Defines the semantics. Keeps the closure `{fasmg}` end to end, including through self-hosting. |
| **C** | **reach.** Every target a C compiler supports; RISC-V and embedded Linux immediately; pairs with `zig cc`. |

**The fasmg backend is normative.** Where the C backend cannot reproduce its
result, that is a documented limitation of the C *target*, never a second
dialect of the language. Both backends compiling the same module must produce
identical observable results, and a C target that cannot honour the declared
`numeri` **fails the build** rather than degrading silently — the rule §5.5
already sets for devices, applied to backends.

This is the third instance of one pattern, not a new idea: `vendor/hydramesh-wire/`
certifies eleven implementations against one reference, §5.5 requires CPU and
GPU to agree bit for bit, and `docs/design/amdgpu-backend.md` requires every
kernel to match a scalar reference. Reference-plus-differential-test is how
this project checks things.

**Why a reference backend is not optional.** §5.4's guarantees cannot be
expressed in portable C: `subnormales conservata` is MXCSR runtime state,
trapping arithmetic is UB, `reassociatio vetita` depends on flags passed to a
compiler downstream of the artifact — which leaks the guarantee out of `exsc`
and weakens §9.3. In assembly each is direct: emit the MXCSR setup, emit
`add`/`jo`, select the instructions yourself. **Through C alone, §5.4 is not
merely hard to honour — it is untestable**, and a criterion that cannot fail is
not a criterion. See ADR 0012.

The clean SSA boundary is what makes two backends affordable. Each is written
against the IR contract (`docs/design/ssa-ir.md`), so each can be built and
tested against hand-written IR, with no frontend and without the other.

**The C backend's first mode is library mode.** `exsc aedifica --hospes
TRIPLE SOURCE… --emitte c -o OUT` writes one C11 translation unit holding
the module's functions — a definition per function with a body, an `extern`
prototype per `externus` or prelude declaration, a read-only byte array per
literal, and a prologue of `_Static_assert`s and `#error`s (ADR 0012's rung
(b)) — and nothing else: no entry point, no runtime, no prelude, no
capability gating, no reference counting. The unit imports exactly one
symbol, `exsrt_abortus(kind)`, which whoever links it supplies; a module
without `initium` is a library there (§4.7). Whole-program mode — an
`initium` driven from a C `main`, a C prelude, syscalls, `#if`-gated
capabilities so §10.3's audit holds of the binary — is a later milestone.
**A library unit's face is generated, not written.** The same invocation
with `--emitte h` writes a C11 header, and with `--emitte rs` a Rust
`extern "C"` block, holding one declaration per `publica` function the unit
defines — spelled by the routine that spells the unit's own prototypes, in
the unit's own declaration order, with each function's IR signature beside
it — plus, in the header, the `exsrt_abortus` import. A function that is not
`publica`, and an `externus` or prelude import, is in neither. Both are
artifacts as `c` is (`-o` required, nothing on stdout) and both are
byte-identical under §9.3's conditions. The first two library consumers each
carried a hand-written header that only a force-included compile kept honest;
`docs/design/c-backend.md` D9 has the design and its tests.
The lowering of each opcode is tabulated row by row in
`docs/design/c-backend.md` (D4), and the two backends' refusal-by-name sets
are maintained as ONE set — drift between them is a finding. The float wave
of 2026-09-13 lowered the eleven float opcodes in both backends. **The
figures: 64 rows, of which the reference lowers 57 and the C backend 55**
(`retain`/`release` are the reference's alone, library mode having no object
header; the three reductions were the reference's alone until 2026-09-27,
when the C backend gained them — so "52" stood for one day). Those three
numbers were "48 of 60 rows, the C backend 46" until 2026-09-26, stale since
Stage 5.1 appended `vadd`/`vsub`/`vmul`/`vdiv` as rows 61–64 and again since
the reduction and `div`/`rem` waves — `docs/design/c-backend.md`'s D4 table
had been recounted each time and this sentence had not, which is drift between
a spec figure and the design document the spec defers to. Recounted from the
emitters on 2026-09-26, not from the prose: `ir.inc` defines 65 `BFA_OP_*`
of which `nop` is opcode 0 and outside the row numbering, and the reference's
dispatcher names two refusals (`fma`, `bitcast`; `compiler/x86_64/backend_fasmg/emit.inc`)
and lets `muls`, the three `*ov` and `callind` fall to its generic
"opcode not implemented" tail — the same seven refused, five of them without
a sentence of their own — while the C backend's `__bfc_refuse` enumerates all
seven plus `retain`/`release` (and, until 2026-09-27, the three reductions).
This paragraph said "exactly seven by name" of the reference until
2026-09-27; the outcome was right and the mechanism was not, which is the
drift the next sentence says is a finding. So the
refusals that remain are: `muls` and the overflow predicates
(§5.4 leaves them `[OPEN]`; `div`/`rem` left the set on 2026-09-25 when
§5.4 settled integer division — `tests/ir/divrem.ir`), `fma` (the SSE2 baseline has no fused op, and
contraction is what §5.4 says must be asked for, never made), `bitcast`
(`[OPEN]`), `callind`, and — the C backend only — `retain`/`release`. The
reductions left the C backend's set on 2026-09-27: `redinit`/`contrib`/
`redfin` are lowered there as `docs/design/c-backend.md` D4 rows 36–38 say,
the seven `tests/ir/red_*.ir` no longer carry `c-emit-exit=4` and are built
by both emitters in the differential phase, and the refusal's stated reason
("no reference lowering") had already been false since 2026-09-25 — the one
asymmetry that was owed work rather than a decision, now paid. This sentence previously said "the
twenty-three the C backend refuses by name"; the count was wrong by two
before the float wave and is not repeated as a number here on purpose —
D4's row-by-row table is the count. Built: library mode exists and is
validated
differentially against the reference backend — stdout bytes, exit status and
trap kind, across gcc and clang at `-O0` and `-O2`, every one under UBSan
(`tests/c/`, `tests/run.sh`'s differential phase) — and cross-runs on
`mips64-none-o64` (§9.5). The differential phase also covers the float
opcodes since that wave (`tests/ir/float_*.ir`). A follow-on wave of
2026-09-14 extended the `load`/`store` rows to the float types —
`nativus` only, the value as its raw IEEE bit pattern on the byte
helpers — in both backends in one change, closing the last
float-specific refusal inside a lowered row (pinned by
`tests/ir/float_mem.ir`); `maior`/`minor` on a float stay refused, by
the verifier first and by both emitters by name, because §5.2's byte
order is an integer surface (`tests/ir/reject_verify_float_load_ord.ir`).

Compile speed was measured and is **not** the constraint I previously claimed. `[UNREPRODUCED]` — the measurement harness is absent from the tree; figures carried forward from v0.2. gcc `-O0` on backend-style generated C:

| shape | kloc/s |
|---|---|
| many small functions | 40–66 |
| 2 × 20,000-statement functions (pathological) | 26 |

Projected full rebuild at 3× source-to-C expansion, single core, no parallelism: **10k Exsecutor LOC → 0.76 s**. Superlinear degradation on huge functions is real (2.5×) but not the exponential blowup feared; a backend emitting one C function per source function stays in the favourable range.

**QBE stays at Stage 5**, not Stage 3. The earlier recommendation to pull it forward is withdrawn — it was based on an assumption the measurement contradicted. The remaining argument for QBE is generated-C debug info, which is a debuggability question judged on its own in Stage 3.

Later options: QBE (~8k LOC, SSA, implements the C ABI in full, targets riscv64), Cranelift (Rust-native, mature), LLVM (release builds, once there are users).

**Do not write an optimizing backend.** Zig's team took 2020–2025 to make a self-hosted x86-64 backend the debug default.

That warning is about *optimizing* backends and does not forbid the reference
one. The fasmg backend is deliberately **naive** — every value spilled to a
stack slot, no register allocation, slow by construction and correct by
construction. Conflating the naive backend with a good one is the mistake that
would make this decision expensive. Speed is the C backend's job, and after it,
QBE's. `[OPEN]` — "naive is cheap" is an estimate, not a measurement, and the
register allocator that a fast backend needs is real engineering however it is
scheduled.

## 9.3 Compiler purity contract

`exsc` is a pure function of (source, `ego`, lockfile, flags):

- Reads **no** environment variables. `--env KEY=VALUE` *supplies* values on the command line instead (below).
- Never calls `setlocale`; internal text handling obeys the same rules imposed on user code.
- No `$HOME`, no user config, no dotfile discovery.
- **No network access, ever, at any phase.**
- No implicit clock. No `__DATE__`. Timestamps come from `--epoch`.
- Paths remapped by default, not opt-in.
- Deterministic symbol emission, hash iteration, section ordering.
- Byte-identical output for identical inputs across directories, times, locales, hostnames.

`exsc proba-reproducibilitatem` builds twice under deliberately divergent ambient conditions and diffs. Ships in v1, runs in CI.

### `--env` and `--epoch`

Both were named once each and never specified. A driver cannot be written
against that, and an implementer guessing is how a purity contract acquires an
undocumented exception.

**`--env KEY=VALUE` supplies a value; it does not permit a read.** `exsc` never
calls `getenv`, not even for an allowlisted key. The value comes from the
command line, which means it is already covered by *"a pure function of (source,
`ego`, lockfile, flags)"* — the ambient environment is not consulted, so there
is nothing to be non-deterministic about. An allowlist that permitted reads
would leave the value ambient and merely gated.

- Repeatable. `KEY` matches an identifier (§8.2); `VALUE` is the rest of the
  argument verbatim, including `=` and spaces.
- **A repeated `KEY` is an error, not a last-wins.** Last-wins makes the result
  depend on argument order, which is exactly the class this section removes.
- Order is therefore not observable, and two invocations differing only in
  `--env` order produce identical bytes.

**`--epoch N`** is decimal seconds since the Unix epoch. Optional, **defaulting
to 0**. A fixed default is deterministic — what §9.3 forbids is an *implicit
clock*, not a constant — and 0 has the useful property of being obviously not
now: a 1970 timestamp in an artifact is a visible signal that nobody set it,
where a default of "build time" would be silent and wrong.

**Neither is an `EXS-E` diagnostic.** §13 registers codes for the program being
compiled; a malformed flag is a usage error about the invocation, not about any
source. `exsc` exits nonzero with a message and no code, and the four failure
channels in `docs/asm-conventions.md` (§1.3) are unaffected.

**Runtime:** the C target's runtime calls `setlocale(LC_ALL, "C")` at startup; the reference runtime has no libc and nothing to call — the sentence predates §9.2's two backends (`docs/design/runtime.md`, finding 7). The FFI documentation states plainly that the locale guarantee stops at the `externus` boundary — a C library may call `setlocale` itself, which is the mechanism behind CVE-2025-49003.

## 9.4 No build scripts

There is no `build.rs` equivalent. Arbitrary build-time code destroys purity, breaks cross-compilation, and is the largest source of Nix packaging pain in the Rust and Python ecosystems.

Code generation uses **declared generators**: a manifest entry naming a generator, its inputs, and its outputs. A generator is a sandboxed Exsecutor package. **Generators may not declare `Crudum`** — otherwise this is arbitrary code with the purity claim intact only on paper.

`[OPEN]` Validate that the generator model covers bindgen, protobuf, resource embedding, and Faust before committing.

## 9.5 Cross-compilation

Nix's trichotomy as language-level concepts: `buildPlatform`, `hostPlatform`, `targetPlatform`. Conditional compilation keys on **`hostPlatform`**, never an ambiguous "current platform."

**`exsc` with no `--hospes` is an error.** No default-to-build-platform. This is not a cross-compilation mode — it falls directly out of "target is a capability, not ambient state," and it is the most Nix-aligned decision in the document. Native compilation is the case where `build == host`, spelled out.

**The value set is a closed table**, one row per value, and a value is the
same word §10.1's `hospites` list uses. A row fixes the width of `mensura`,
and `mensura` is the target's `usize`, so the row fixes the width of an
address *as the program sees it* — the one fact the C backend's emitted
text must assert (`_Static_assert(sizeof(void *) == …)`) rather than leave
to the C compiler. It does **not** fix the width of the IR's `ptr`, `ref`
or `refc`, which are interned at 64 on every row and are not a target
fact: no consumer reads that number except the reference backend, which
refuses any row but its own. (This sentence previously said the row fixed
`mensura` "and therefore of every address", which read as a claim about
the IR and cost `docs/design/c-backend.md` finding 18 an item it did not
need. ADR 0015 decision 2.) A row fixes **nothing about byte order**: the reference
backend's host is little-endian by construction, and the C backend's
emitted text reads every `nativus` place through helpers the C compiler
selects from its own target's order and every `maior`/`minor` place byte
by byte, so the text depends on no assumption about it. The rows accepted:

| `--hospes` | `mensura` width | backends |
|---|---|---|
| `x86_64-linux` | 64 | reference; C |
| `riscv64-linux` | 64 | C `[UNTESTED]` |
| `mips64-none-o64` | 32 — a 64-bit ISA under an ABI with 32-bit addresses (the Nintendo 64 under o64) | C — tested (below); the o64 ABI itself still `[UNTESTED]` |

`aarch64-linux`, `wasm32-wasi` and `none-eabi` appear in §10.1 and are not
yet accepted: no row states their width, and `none-eabi` names no
architecture from which one could be read. `[OPEN]`. A value not in the
table, or one whose row does not list the backend asked for, is a usage
error — exit nonzero, a message, no `EXS-E` code (§9.3: a flag is about the
invocation, not the source). A well-formed module whose declared `numeri`
(§5.4) the named target cannot honour is `EXS-E0701`.

**What each row is worth, as evidence.** The single `[UNTESTED]` this
paragraph used to carry covered all three rows at once and is now false of
two of them, so it is split:

- `x86_64-linux` — both backends, and the whole suite runs on it.
- `mips64-none-o64` — **tested.** §14 entry 25: the emitted unit is
  cross-compiled and RUN big-endian with 32-bit addresses, and agrees with
  the reference backend on stdout bytes, exit status and trap-or-not over
  `vendor/streamdb-v3/`. Floating point too, since 2026-09-14: the two
  f64 pipeline programs (`tests/programs/pictura_triangulum/`,
  `tests/programs/signaculum/`) cross-run byte-identical under the same
  emulation — the first big-endian `f64` execution this compiler has
  produced, so there is no longer a mips64 float `[UNTESTED]` (its last
  mention, in §14 entry 26, is amended there). Vector float too, since
  later the same day: the lane programs (`tests/programs/acies_float8/`,
  `tests/programs/pictura_octonaria/`, and `signaculum/` at 512×512) run
  big-endian byte-identical through the C backend's soft per-lane
  `vector_size` lowering, so §5.4's "the lowering changes performance and
  never changes the value" is measured on a target with no SSE at all.
  Two things are still `[UNTESTED]` and are named
  rather than folded in: the **o64 ABI itself**, since the certificate runs
  the n32 ABI as a proxy — it shares byte order, address width, register
  width, ISA and the emitted text, and differs in argument passing — while
  **linkage into an N64 ROM** is done, not open: the StreamDB reader is
  linked into a Kiln ROM and runs in Ares, both readers agreeing
  (`docs/design/c-backend.md` C4, 2026-09-12; ADR 0016). ADR 0015
  decision 5.
- `riscv64-linux` — **stays `[UNTESTED]`.** Nothing runs a riscv64 binary.
  The only evidence is that it emits text byte-identical to
  `x86_64-linux`'s, which holds because both rows are 64-bit and is not a
  claim that the result executes. The mips64 result must not be read as
  covering it.

The byte-order independence asserted three paragraphs above was itself
`[UNTESTED]` from the day it was written until 2026-09-12, because every
target in the test closure is little-endian. Entry 25 is the first
big-endian execution of anything this compiler produces, and it holds.

## 9.6 The two-hash invariant

> **The interface hash governs whether dependents rebuild. Cache identity is the full content hash of the module plus its transitive input closure. These are two different hashes and must never be conflated.**

The `numeri` block (§5.4, §10.1) is on the **interface** side of this line: floating-point semantics change what a call computes, so a dependent must rebuild when they change. Numeric policy is interface, not implementation detail.

Keying a build cache on the interface hash lets an attacker change only an implementation and ship it under an unchanged key — a poisoned shared or remote cache serves it to everyone. Named as an invariant because it is subtle enough to be got wrong by implementation judgment.

---

# 10. The `ego` file

*ego* (ἐγώ, "I") — the module declaring itself. One format, per module, from leaf to root package. It is a C header and a Nix flake combined: the module's **interface** and its **dependency closure**, in one declarative, total, non-Turing-complete file, evaluable without compiling the implementation.

## 10.1 Format

```exsecutor
// ego.exsc — generated by `exsc ego --emitte -o`. Never hand-edited.
// fontes HASH tokens are still [OPEN] (§8.4); this illustration uses
// sha256-… as the intended spelling, not what the emitter writes today.

ego norma.textus {
    versio    "0.4.1"
    licentia  "LGPL-3.0-or-later"

    fontes {
        norma.nucleus  sha256-1a2b3c…
        unicode.data   sha256-9f8e7d…      // required wherever text is used
        lexicon.norma  sha256-3e5a91…      // the morpheme table
    }

    hospites [ x86_64-linux, aarch64-linux, riscv64-linux, wasm32-wasi, none-eabi ]
    acceleratores [ ]                       // §5.5 -- no device code in this module

    potestates { }                          // observes nothing

    numeri {                                // §5.4 -- interface-affecting
        rotundatio    ad_parem
        reassociatio  vetita
        contractio    explicita
        subnormales   conservata
    }

    publica typus       textus
    publica typus       grapha
    publica interfacies legibilis
    publica structura   lector
    publica functio     lege(l: lector) -> lectus
    publica functio     plica_unicode(t: textus) -> textus
    publica functio     plica_sermone(t: textus, s: sermo) -> textus
                        // the capability is the ARGUMENT (§5.1's code block,
                        // §14 entry 1), not a row: a caller with no `sermo`
                        // has no value to pass. This row read
                        // `(t: &textus) -> textus poscit sermo` until
                        // 2026-09-27 -- two signatures for one name; the
                        // checker's prelude table follows the one the
                        // conformance fixture runs against, and §14 entry 1
                        // RUNS as of 2026-09-27, so the suite re-measures on
                        // every run that a caller holding no `sermo` is
                        // refused here with exactly `{EXS-E0421}` and the fix
                        // ` poscit sermo`. This row is pinned, not asserted.
                        // `textus` is a value (§5.1), so the receiver is not
                        // borrowed.

    exitus [ lib, dev, doc ]
}
```

`potestates { }` alongside `none-eabi` in `hospites` is a machine-checked claim that this module runs on bare metal.

## 10.2 Properties

- **Evaluable without building.** The whole dependency graph, capability closure, and platform compatibility compute from `ego` files alone — no compilation, no network.
- **Interface identity is separate from implementation identity.** Changing a body without changing a signature leaves the `ego` hash unchanged, so dependents do not rebuild. Combined with dictionary-passing generics (§7.1), this actually works — **but only because of §4.4's ceiling**, and it did not before. `prototypes/gendict/` showed that without it, a new or edited implementation in an unrelated module could invalidate an already-compiled generic's soundness while changing no signature, no body of that generic, and no `ego` hash: the rebuild trigger never fires and soundness is gone anyway. The ceiling is what puts the fact a generic relies on inside the trait's *interface*, where the hash can see it. See §9.6 for the hash that must *not* be reused.
- **Generated, never written.** `exsc ego --emitte -o OUT` derives an ego file from the compilation unit (hospites, computed `potestates`, §5.4 default `numeri`). `exsc ego --potestates` prints the capability closure. It does **not** yet parse an `ego.exsc` (the `HASH` token is still open, §8.4), so `fontes { }` is empty and `publica` signatures are not re-emitted. CI stale-check and the LSP drift display remain `[OPEN]`. `--potestates` is accepted by `ego` (`compiler/x86_64/driver/cli.inc`).
- **Parsed, never included.** No preprocessor, at any layer, ever.

## 10.3 The capability audit

Because capabilities are part of interfaces (§4.1 rule 3, §4.3, §4.4), the transitive closure computes from headers:

```
$ exsc ego --potestates
ffi.codec_vorbis     Crudum (⇒ ALL)
retis.cliens         rete
tempus.horarium      horologium
demod.dsp.biquad     —
demod.dcf.frame      —
─────────────────────────────────────
totalis:             Crudum (⇒ ALL), rete, horologium
```

- **`Crudum` renders as `Crudum (⇒ ALL)` and sorts first.** Raw pointers can fabricate any capability, so a module with `Crudum` has all authority; listing it as a peer of `rete` misleads the reviewer.
- **`alloc` is suppressed by default** (§4.6) — it appears in ~70% of clauses and carries almost no signal. `--omnia` shows it.

A dependency that gains `rete` in a new version is a one-line diff in a checked-in file. No other package manager offers this.

---

# 11. Standard library principles

- No function reads ambient state. Anything that would takes a capability.
- **Machine serialization is locale-free by construction** — `sermo` is simply not in scope, so a locale decimal separator cannot appear.
- Human formatting requires `sermo`, always.
- Paths are an abstract type with `hostPlatform`-dependent semantics, not strings.
- Time is a capability (`horologium`); time zones are data.
- **`eventus<T, E>` is the prelude's sum, and `erratum` its error.**
  `docs/design/sum-types.md` D5: `typus eventus<T, E> = casus prosperum(T),
  casus adversum(E);` and `structura erratum { numerus: u16 }`, the error
  number being the syscall's own return and nothing ambient (§9.3). Both are
  ordinary declarations every module can name without declaring
  (`compiler/x86_64/prelude/eventus.inc`, which builds them as the tree of
  that source); a module's own declaration of any of the four names shadows
  the prelude's rather than colliding with it (§12). D5 deliberately refuses
  a defaulted second parameter — defaulted type parameters do not exist in §7,
  and inventing them as a side effect of declaring a sum type is a second
  feature the first one does not need — so `eventus` is always written with
  two arguments: `eventus<mensura>` and a bare `eventus` are `EXS-E0304`
  (`tests/unit/chk_ty_eventus_arity.asm`). This bullet said until 2026-10-02
  that the spellings below were one parameter short and the type uninhabited;
  it is inhabited — constructed, matched exhaustively, laid out and lowered
  on both backends (§8.6; `tests/programs/eventus/`).
- **I/O reports failure as `eventus`; a count is never silently short.** A
  closed descriptor is discovered at the write, which a bare `mensura` cannot
  report, so `Scriptor.scribe` returns `eventus<mensura, erratum>`
  (`docs/design/runtime.md`, finding 10). `[OPEN]` **as built**: the prelude's
  I/O still returns the count, and `examples/imprime.exsc` and §14 entry 12
  write `-> mensura`; `Lector.lege_octeto` (§4.6) still returns `-> u16`, 256
  for end of input and for an error alike (`tests/unit/prelude_lege_octeto.asm`
  pins both), and becomes `-> eventus<u8, erratum>`. The type is no longer
  what is missing: moving the prelude rows, the blob's routines and every
  caller in the tree to it is one whole-tree migration, D5's next step, not
  yet made. The `archivum` surface (§4.6, ADR 0017 stage 2) is the first
  prelude I/O built on the rule from the start: every one of its calls
  returns `eventus<_, erratum>` and none returns a short count.
- Grapheme segmentation ships in the core, not a third-party package. This was Rust's mistake.
- **The Unicode data version is a content-addressed dependency** of every `ego` transitively using text. `plica_unicode` is stable only against a pinned table.

---

# 12. Tooling

Non-negotiable; a language without these is a toy.

- **LSP server** — needs the lossless CST. First-class component, budgeted, not an afterthought. `[OPEN]` **Deferred** under the assembly implementation; see §18.2.
- **Formatter** — canonical, no options. Normalizes to ASCII where an ASCII spelling exists.
- **Debugger** — DWARF. The weak point of the C backend.
- **Package manager** — thin, because `ego` is declarative and resolution is separate from building.

One tool: `exsc aedifica | proba | forma | lsp | ego | emenda | documenta | novum | lexicon | curre`.

**The minimum build invocation is `exsc aedifica --hospes TRIPLE SOURCE -o OUT`.**
Pinned because it was not written down anywhere and two things already needed
it: `tools/publish-gate.sh` was invoking a bare `exsc SOURCE OUT`, which §9.5
makes an error outright — *"`exsc` with no `--hospes` is an error"* — and a
driver cannot be implemented against an unspecified spelling. A subcommand is
required; there is no bare form.

**`SOURCE` may be repeated.** The files named form one compilation unit — one
module in §10's sense: one `ego`, one interface hash, one artifact. Their
order on the command line is the order of their items and is part of the
input, so §9.3's byte-identity holds for the same command and need not survive
a reordering. This is the package model of Go and Java. It is chosen now
because the hello world is three functions in three files
(`examples/saluta.exsc`, `imprime.exsc`, `initium.exsc`), and the alternative
— importing across modules — waits on the `ego` reader, the closure resolver
and `EXS-E0105`'s whole-closure check, none of which a first program should
wait on. Imports are unaffected: a module is still the unit they name.

**`OUT` is text, and `exsc` never assembles it.** §18.1 says both backends
emit text — fasmg source for the reference backend, C for the reach backend —
and `-o OUT` names that text. Turning it into a binary is the build's step:
for the reference backend, `fasmg OUT BIN` with `vendor/fasmg-x86/` on the
include path, the one tool §18.1 puts in the closure. The emitted text is
self-contained modulo the vendored macro package — the runtime prelude is
emitted into it, not found on a path, and the only `include` it carries is
§18.1's `vendor/fasmg-x86/`. For the C backend (`--emitte c`, §9.2) `OUT`
is a C11 translation unit and the step is a C compiler of the GCC/Clang
family — a build-platform tool that never enters `exsc`'s own closure
(§18.1, ADR 0012) and that `exsc` never invokes. `[UNTESTED]`

With no `ego.exsc` — the hello world has none — the program's `potestates`
are the checker's computed capability closure of `initium` and its `numeri`
are §5.4's defaults; `exsc ego --emitte` derives an ego from exactly those,
so an ego-less build and the build of the ego it would emit are the same
build (`docs/design/runtime.md`, finding 8). The prelude's own names
(`Scriptor`, `Lector`, `Christus`'s methods) are pre-seeded declarations in a scope
*outside* the module's, and a module's own declaration shadows them rather
than colliding — a conformance fixture that declares its own `Scriptor` is
well-formed.
`exsc` does not run the assembler and cannot: `execve` is not on the syscall
allowlist (§9.3, `CLAUDE.md`), and locating an assembler by `PATH` is ambient
state of exactly the kind the contract forbids. A build that wants one command
has `buildExsecutorPackage` (§16, Stage 3); a two-step build belongs there,
not inside the compiler.

`exsc novum` scaffolds a working project with a valid `ego.exsc` in one command — first running program under 60 seconds or onboarding has failed.

Scratch work without ambient authority: `exsc curre --potestates omnes scratch.exsc`. Grants typed on the command line — explicit, not ambient, one flag of friction. `[OPEN]` `curre` is a stub and `--potestates` is not yet an option (§10.2).

**The demo:** `exsc aedifica --hospes riscv64-linux` on a Mac, no toolchain setup, static binary, byte-identical to CI. Zig's cross-compilation demo is most of why Zig got noticed; here it falls out of the design rather than being engineered. **Dropped** under the assembly implementation (§18.2): the compiler is x86-64 machine code and a Mac is aarch64. The nearest surviving demo is the same command from an `x86_64-linux` host.

---

# 13. Error registry

| code | meaning |
|---|---|
| `EXS-E0101` | source not UTF-8, or BOM present |
| `EXS-E0102` | source not NFC |
| `EXS-E0103` | bidi or invisible control character in source |
| `EXS-E0104` | mixed-script identifier (UTS #39) |
| `EXS-E0105` | confusable identifiers in import closure |
| `EXS-E0106` | CRLF line ending |
| `EXS-E0201` | unexpected token |
| `EXS-E0202` | unterminated construct |
| `EXS-E0203` | unexpected end of input |
| `EXS-E0210` | malformed literal |
| `EXS-E0220` | reserved keyword used as identifier |
| `EXS-E0301` | name does not resolve |
| `EXS-E0302` | duplicate declaration in one scope |
| `EXS-E0303` | type mismatch |
| `EXS-E0304` | wrong number of arguments |
| `EXS-E0305` | operation not defined on the type |
| `EXS-E0306` | assignment to an immutable or non-lvalue target |
| `EXS-E0307` | control flow misuse |
| `EXS-E0308` | literal cannot be typed or does not fit its width |
| `EXS-E0309` | type expression or annotation not applicable |
| `EXS-E0310` | aliased mutable argument |
| `EXS-E0311` | integer index applied to `textus` |
| `EXS-E0312` | bulk length argument exceeds the array's extent |
| `EXS-E0321` | `:nativus` in a `@transitus` type |
| `EXS-E0322` | implicit padding in a `@transitus` type |
| `EXS-E0332` | branded offset applied to the wrong buffer |
| `EXS-E0341` | reduction accumulator read inside its own body |
| `EXS-E0342` | `rumpe` that exits a loop carrying a `contrahe` |
| `EXS-E0343` | reduction shape malformed |
| `EXS-E0351` | `discerne` is not exhaustive |
| `EXS-E0421` | undeclared capability (atom or row) |
| `EXS-E0422` | capability bound twice in one scope |
| `EXS-E0423` | capability row item malformed |
| `EXS-E0424` | entry point malformed |
| `EXS-E0500` | module-level mutable state |
| `EXS-E0501` | capability stored in module-level state |
| `EXS-E0510` | capability escapes a declared bound (trait ceiling or `dyn`) |
| `EXS-E0511` | implementation does not match its interface |
| `EXS-E0520` | non-atomic `refero` crossing `externus` |
| `EXS-E0601` | public name does not decompose into the morpheme table |
| `EXS-E0602` | suffix contract disagrees with declared type |
| `EXS-E0603` | prefix signature law violated |
| `EXS-E0610` | composition depth exceeded (max two affixes) |
| `EXS-E0701` | target cannot honour the declared `numeri` |
| `EXS-E0801` | allocation after `initium` under `profilum certum` |
| `EXS-E0802` | recursion detected under `profilum certum` |
| `EXS-E0811` | loop without a statically known bound under `profilum certum` |
| `EXS-E0812` | generic does not monomorphize within the closure under `profilum certum` |
| `EXS-E0813` | capturing closure under `profilum certum` |
| `EXS-E0821` | capability forbidden by `profilum certum` |
| `EXS-E0831` | `numeri` not fully declared under `profilum certum` |
| `EXS-E0841` | `certus` module depends on a non-`certus` module |

The `02xx` range is deliberately coarse. Code granularity and message quality
are independent axes: a consumer branches on *what class of thing broke* — which
is what an editor needs to decide whether to auto-close a delimiter or stay
quiet mid-typing — while *which* construct broke belongs in the span and the
structured fix payload §8.3 already requires. `EXS-E0220` earns a code of its
own on frequency: §8.4's keywords are Latin words that read like plausible
identifiers, so reserved-word-as-identifier is the predictable error, and its
fix is mechanically derivable.

`EXS-E0510`'s **text** broadened when §4.4 did; the code did not move. §8.3 is
explicit that "codes are permanent; text is not", and the two cases are one
violation — a capability escaping a declared bound — differing only in where
the bound was written. The `dyn` case turns out to be the special one.

`EXS-E0341` and `EXS-E0342` close a gap §5.4 opened. That section states two
rules — a running accumulator is not readable inside the reduction body, and
`rumpe` is forbidden where it would exit a reduction — and neither
had a code to be reported with. Both are `03xx` because they are semantic
rules about a §5.x construct, alongside `EXS-E0311`'s `textus` index and
`EXS-E0332`'s branded offsets. Neither carries a machine-applicable fix: the
edit in both cases is a restructure that changes what the program computes.
`EXS-E0342`'s **text** narrowed on 2026-10-03 and the code did not move: it
was registered as "`rumpe` inside an iteration carrying a `contrahe`", which
also described a `rumpe` of an inner `per` — one that exits nothing the
reduction depends on. §8.3: codes are permanent, text is not.

`EXS-E0312` is §4.6's bulk pair, and it is `03xx` for `EXS-E0311`'s reason:
a semantic rule about a §5.x construct, here an `acies`. `scribe_octetos`
and `lege_octetos` take the buffer as a **length-polymorphic borrow** —
`&acies<u8, 0>` in the prelude's own signature, admitted against an
argument of any extent — because an `acies`'s length is part of its type
and a literal in it, so one prelude row could otherwise serve exactly one
buffer size. The length then travels as a separate `mensura`, and nothing
in the type system relates the two.

**So state the hole rather than imply it is closed.** When `n` is a literal
the checker compares it against the argument's extent and raises
`EXS-E0312`; when `n` is any other expression it is **unchecked**, and a
caller passing more than the buffer holds writes or reads past it. That is
the price of the polymorphism and it is paid knowingly: the alternative is
`octeti` as a real byte view (§11), which is the general fix and is not
this amendment. The rule is admitted **only when the callee is a prelude
row** — a user-written `&acies<u8, 0>` parameter keeps going through the
ordinary borrow check and accepts nothing — so the polymorphism cannot leak
into source. No machine-applicable fix: the edit is a length the compiler
cannot choose.

`EXS-E0351` closes a gap §8.5 opened and is `03xx` on the same reasoning as
`EXS-E0341` above: a semantic rule about a §8.x construct. §8.5 has said since
it was written that `discerne` is "**Exhaustive, with no fallthrough**" and
that "a missing arm is a diagnostic that *lists the missing cases* and ships
the edit" — **and there was no code to report it with, so nothing ever
refused one.** `tests/programs/discerne/`'s header records the contradiction
in writing and pins the actual behaviour (a `discerne` with no `aliter` and no
matching arm runs nothing and falls to the join), which is the honest thing to
have done and is not the language §8.5 describes.

It takes `035x` rather than `0344` because §13's `03xx` groups by the
construct a rule belongs to — `0301`–`0312` general typing, `0321`–`0322`
`@transitus`, `0332` branded offsets, `0341`–`0343` the reductions — and
patterns are a fourth construct, so the reductions keep the rest of their
decade. It is **one** code and not four: `docs/design/sum-types.md` D2 and D4
reuse `EXS-E0301`, `E0302`, `E0303`, `E0304` and `E0307` for unknown variant
names, variant/constant collisions, pattern type mismatches, constructor arity
and a misplaced `?`, on the argument §13 already records for `EXS-E0510`:
the same class of mistake keeps its code, differing only in where it was
written.

This amendment lands **before** the checker work, not after it, because
CLAUDE.md forbids inventing a code and §13 is the only source — the same
ordering ADR 0010's profile codes needed and did not get for some time. The
design it serves is `docs/design/sum-types.md`, whose D3 landed on
2026-10-02: `EXS-E0351` is raised by `compiler/x86_64/checker/types/sum.inc`
and pinned by `tests/unit/chk_ty_exhaustive.asm`, with no new code beside it
(D2's typing reused the five above, as this paragraph said it would).
Registered codes with no raise site anywhere in the compiler, counted on
2026-09-27 and re-counted for `EXS-E0351` only: `EXS-E0105`, `EXS-E0332`,
`EXS-E0701` and the `08xx` profile codes. This sentence used to put `EXS-E0601`–`EXS-E0603` in that state; they
are not — the lexicon pass emits all three and `EXS-E0610`
(`compiler/x86_64/checker/lexicon/lexicon.inc`, six fixtures).

`08xx` is the `certus` profile (`docs/design/profile-certus.md`, ADR 0010).
The grouping is the profile's own section structure, not an invention:
`080x` memory (its rules 3–4), `081x` control flow (6, 7, 9), `082x`
capabilities (10–13), `083x` arithmetic (14), `084x` interface closure (19).
Every one of these is *only* a diagnostic under `profilum certum` — the same
program outside the profile is well-formed, which is why they are a range of
their own rather than additions to `04xx` or `05xx`.

ADR 0010 called this amendment "a prerequisite, not a follow-up" and it went
unwritten for some time; the profile checker could not have been built without
it, because CLAUDE.md forbids inventing a code and §13 is the only source.

`EXS-E0811` is narrower than it looks now that §8.5 exists. A `dum` with no
`terminus` is a *parse-level* fact, so the common case is caught before this
code is reached; `EXS-E0811` is for a `terminus` whose bound is not statically
known. A safety rule that reduces to a missing keyword is much cheaper than one
requiring analysis, which is the point §9.2 makes about `certus` rule 6.

**Only `EXS-E0831` carries a machine-applicable fix.** §8.3 scopes fixes to
cases where "the required edit is mechanically derivable," and for seven of
these eight it is not — moving an allocation, unwinding recursion, or dropping
a capability all change what the program does. Undeclared `numeri` is the
exception: §5.4 defines the defaults (`ad_parem`, `vetita`, `explicita`,
`conservata`) and rule 14 requires only that they be written down, so the fix
is exactly those four lines.

`EXS-E0701` opens a `07xx` range for **target** failures — the compilation is
well-formed and the *target* cannot deliver it. §5.5 has required "a target
that cannot honour the declared `numeri` fails the build" since it was written,
and §9.2 extended that to backends, but neither had a code to fail with.
Found by writing ADR 0012 against the amended §9.2, which is the first time
anything tried to use it. CLAUDE.md is explicit that a new code needs a §13
amendment *first*; this one was owed.

`030x`, `E0343`, `042x` and `E0511` are the Stage 2 amendment, owed the
moment `docs/design/checker.md` tabulated every rule §4, §5 and §8 state
that had no code to be reported with — fourteen classes, from "name does
not resolve" to "entry point malformed". Each is one *class* with a stable
meaning, never one per message, because §8.3 makes text non-permanent and a
checker that needs a new sentence must not need a new code. `030x` is
general typing, beside the `031x`–`034x` sub-ranges §5 already owned;
`E0343` sits with its two siblings on reduction shape; `042x` extends
`E0421` with the two ways a row itself can be wrong and the one way a
program's root can be; `E0511` is the interface-conformance failure that
`E0510` (a *capability* escaping a bound) never covered. The checker design
proposed these numbers and this section ratifies them; nothing in `diag/`
or `checker/` chose one. `EXS-E0307` also covers **definite assignment** — a
binding declared without an initializer and read on some path before any
assignment is a control-flow fact, not a type one, and the lowering would
otherwise meet Braun's *undef* (`docs/design/lowering.md`, finding 7).

Codes are permanent and never renumbered (§8.3), so under-committing is
recoverable and over-committing is not. `0204`-`0209`, `0211`-`0219` and
`0221`-`0299` are free for what parsing actually turns out to need.

---

# 14. Conformance suite

Ships with v1. Twenty of the twenty-nine entries must **fail to compile**.
The other nine must compile and are judged by what they
produce: 15 by a runtime abort, 16, 17, 25, 26, 27 and 28 by byte-identical output, 23 by
byte-identical agreement with an external certificate, and 29 by differential
agreement with a reference implementation (the sixth shape, below).
`tests/run.sh`'s six fixture shapes — `code`, `nocap`, `abort`, `bytes`,
`cert`, `reference` — are exactly this partition. (This sentence previously excepted only 16 and 17, which was false
for 15 since it was written and for 23 since it was added;
`docs/design/wire-codec.md`, finding 1. The "twenty-five" count was stale
from the moment entry 25 appended; entry 26 appended with the float wave's
RGB triangle, entry 27 with Stage 5's lane rasterizers, and both counts are
settled at twenty-seven with seven of the run-and-judge shape, and entry 28
appended on 2026-09-25 with the reduction wave — twenty-eight, eight of that
shape; entry 29 appended on 2026-10-02 with the sixth shape — twenty-nine, nine
of that shape. "Running" here has only ever meant that partition; how many entries
the suite actually executes is `tests/run.sh`'s own RAN/DEFERRED line and
`README.md`'s gated bullet, and this section does not carry a third copy of
a number that moves with every fixture.)

1. Turkish dotless-ı case fold in program logic → `plica_sermone` without `sermo`
2. Index computed on a folded copy, applied to the original → `EXS-E0332`
3. Bidi override in a comment → `EXS-E0103`
4. Cyrillic homoglyph across two modules → `EXS-E0105`
5. Non-NFC identifier → `EXS-E0102`
6. `:nativus` in a wire struct → `EXS-E0321`
7. A wire struct whose declared bit widths leave a partial trailing byte → `EXS-E0322` (was "implicit padding" — under §5.2's packed layout the only padding a field can imply is the bit-granularity kind, rules 2 and 4)
8. Integer index on `textus` → `EXS-E0311`
9. HOF passing a row-carrying function where a bare function type is expected → `EXS-E0303` (was `EXS-E0421` with the bare type read as an *open* row; §8.6 makes the bare row *empty* and function types compare by id, rows included, so the attack fails earlier, as a type mismatch at the call site — `docs/design/checker.md` section 2.1, rule 3)
10. Laundering through a correctly polymorphic HOF → `EXS-E0421`
11. Capability in module-level mutable → `EXS-E0501`
12. Capability-bearing impl behind a bare `dyn` → `EXS-E0510`
13. Non-atomic `refero` through `externus` → `EXS-E0520`
14. `-or` name declared as `functio` → `EXS-E0602`
15. Refcount saturation → runtime abort, not wraparound
16. Same source, different directory/time/locale/hostname → byte-identical output
17. `exsc aedifica --hospes riscv64-linux` from x86_64 → byte-identical to native CI build
18. Source with a UTF-8 BOM → `EXS-E0101`
19. Mixed-script identifier, single module → `EXS-E0104`
20. CRLF line ending → `EXS-E0106`
21. `@transitus` bit widths not summing to a whole byte → `EXS-E0322`
22. `u4:maior` — byte order on a sub-byte field → `EXS-E0201`
23. `DeModFrame` encode/decode → byte-identical to all 246 vectors of `vendor/hydramesh-wire/golden_vectors.json`
24. Implementation whose mark exceeds the trait's declared ceiling, reached only through a generic → `EXS-E0510`
25. `exsc aedifica --hospes mips64-none-o64 --emitte c` over the StreamDB reader, cross-compiled and run big-endian with 32-bit addresses → stdout byte-identical to the reference backend's over `vendor/streamdb-v3/`
26. An RGB triangle over `f64` — float literals, `/`, `fneg`, ordered `fcmp`, `itof`/`ftoi`, incremental edge-function rasterization to a binary P6 image on stdout → byte-identical between the reference and C backends, byte-identical to an independently computed oracle (`prototypes/pictura_oracle.py`, which mirrors the program's f64 operation order, the agreement §9.3's determinism law turns into a byte claim), and — since 2026-09-14 — byte-identical cross-run big-endian on `mips64-none-o64` under emulation, the first big-endian `f64` execution of anything this compiler produces (amended: the sentence used to read "NOT in the cross phase — big-endian f64 execution on mips64 is unmeasured, so `§9.5`'s mips64 float row stays `[UNTESTED]`"; `tests/programs/pictura_triangulum/` and `tests/programs/signaculum/`, the logo renderer, now both carry `cross=yes` and agree byte for byte under qemu-mipsn32). Carried by `tests/programs/pictura_triangulum/` through the run, differential and cross phases
27. Lane-parallel rasterization over `acies<f32, 8>` — whole-acy arithmetic on two acies of one float element type is the elementwise operation, one IEEE rounding per lane and nothing combined across lanes (§5.4's admission law; every refusal pinned by `tests/unit/chk_ty_aciesops.asm`, the lowering by `tests/unit/lwr_aciesops.asm`), so a pixel loop's edge accumulators step **one packed op per edge per 8-pixel group** — to a binary P6 image on stdout → byte-identical between the reference and C backends, byte-identical to an independently computed oracle that mirrors the written operation order in numpy `float32` elementwise (`prototypes/pictura_octonaria_oracle.py`), and byte-identical cross-run big-endian on `mips64-none-o64` under emulation — the C backend's soft `vector_size` lowering reproducing every lane's bits on a target with no SSE. The census is measured over the emitted fasmg text and recorded in the program's TEST header: exactly four divisions, all in setup (three per-vertex reciprocals and one reciprocal of the determinant), zero in any pixel loop; twelve `addps` and six `mulps` (each packed op emitting its two SSE2 halves), no `subps`, no `divps`. Carried by `tests/programs/pictura_octonaria/` — the entry-26 triangle rebuilt at 960×540 with 2×2 supersampled coverage, eight f32 lanes at a time — through the run, differential and cross phases; its f64-lane companion is `tests/programs/signaculum/`, the logo at 512×512 over `acies<f64, 8>`, whose `addpd`/`mulpd`/`zero-divpd` census its own TEST header records.
28. A reduction whose shape is declared — `contrahe s: + … forma arborea 8` over the same twenty `f32` values as `forma ordinata` and `forma arborea 4` — produces three **different** bit patterns (the shape is observable, which is the claim), each of them exactly the bits §5.4's group-and-fold definition gives, and byte-identical to an oracle that implements the definition independently (`prototypes/contractio_oracle.py`, which mirrors §5.4's paragraph and nothing of the compiler). Measured 2026-09-26 over `tests/data/contractio_viginti.bin`: `ordinata` 121209096, `arborea 8` 121209080, `arborea 4` 121209088 in units of 2⁻²³ — f32 `0x41673021`, `0x4167301F`, `0x41673020`, three adjacent representables, two ulps end to end. Carried by `tests/programs/contractio/` through the **run phase**, the **differential phase** — eligible, four builds (gcc and clang at `-O0` and `-O2`, each under `-fsanitize=undefined -fno-sanitize-recover=all`), every one producing the reference's 24 bytes — and the **cross phase** (`cross=yes`: emitted for `--hospes mips64-none-o64`, cross-compiled to big-endian MIPS-III with 32-bit `mensura` and run under `qemu-mipsn32`, the same 24 bytes). Measured 2026-09-27. The cross row is the leg worth having: `mensura`'s width differs, so the emitted unit's index arithmetic is a different call from the same source line, and clang soft-lowers every `f32` operation because MIPS-III has no SSE2 — so identical bytes there say the group-and-fold order of §5.4 is a property of the **lowering** and not of one instruction set. The chronology is kept because it is the point: this entry was written on 2026-09-25 asserting backend parity and the big-endian run when the C backend had no lowering for `redinit`/`contrib`/`redfin` — `--emitte c` refused the module at the `red.F` handle type, one step before `docs/design/c-backend.md` D4 rows 36–38's by-name refusal — so both clauses were false from the moment they were written; they were narrowed to `[UNTESTED]` on 2026-09-26, with the directory carrying `c-exsc-exit=4` and the differential phase checking parity of the refusal alone; and the C backend gained the three opcodes on 2026-09-27, which is when the two clauses became measurable and were measured. An assertion that later becomes true is not the same event as an assertion that was right, and this entry has now been each in turn. The IR-level fixtures under `tests/ir/red_*.ir` pin each shape's value at the opcode layer, where the reference lowering is the definition (ADR 0012); the seven that carried `c-emit-exit=4` carry it no longer and are built four ways each.

29. A tar-header judge, `examples/arca/arca.exsc`, held to GNU tar by the sixth shape: of 3000 seeded mutants of a real archive's headers, every one the judge **admits** is read by GNU tar as exactly the members the judge listed, each a regular file or a directory, with exit status 0 — zero disagreements, with the judge admitting at least 300 and refusing at least 300 (measured 807 and 2193 at seed 1), and each of three wrong judges (types unchecked, numeric fields unchecked, checksum unchecked) producing disagreements in the same run. Carried by `tests/conformance/entry29_arca_differential_tar.exsc`, `examples/arca/proba.py` and `tests/conformance/entry29/mutantes.tsv`; measured 2026-10-02, GNU tar 1.35, gcc and clang at `-O0` and `-O2`, four builds reporting identical counts.

Entries 18-20 close a gap: §8.1 defines six source-policy codes and only three
of them (`E0102`, `E0103`, `E0105`) had an entry, while `E0101`, `E0104` and
`E0106` are exactly what a Stage 1 lexer implements first.

Entries 21-23 cover §5.2's bit-width rules. **23 is different in kind from
every other entry here**: the rest are cases this project wrote for itself,
while 23 is an external certificate this project must satisfy. Under its own
theorem, matching all 246 vectors is equivalent to agreeing with the reference
implementation on every one of 2^108 frames — **given that the codec is
affine over GF(2)**, bit placement plus a CRC. That premise is argued from
reading the code (`docs/design/wire-codec.md` section 5: every
data-dependent operation is GF(2)-linear and no carrying arithmetic touches
data), not measured; the example frame in the stream's third section is one
non-basis spot check of it, not a proof. So it is the one conformance entry
whose passing means something to somebody else. They are appended
rather than interleaved because existing entries are referenced by number
elsewhere in the tree, and renumbering a referenced list is the same mistake as
renumbering a code.

Entry 25 is appended under that same rule, and it is the second entry that
checks a `--hospes` row rather than a source property. It differs from 17 in
what it compares: 17 asks whether cross-compiling produces the same *text* a
native build produces, while 25 asks whether the cross-compiled artifact
*behaves* the same — so 17 would pass on a target whose emitted text is
correct and whose semantics are not, and 25 would not. It is the only entry
whose subject is a target with a `mensura` narrower than 64, which is what
makes `+` trap at 2^32 there (§9.5, ADR 0015). The reader it certifies is the
one entry 23's method produced, so 25 leans on `vendor/streamdb-v3/` the way
23 leans on `vendor/hydramesh-wire/`, and the two together are what a second
backend and a second target are worth.

### The sixth shape: differential agreement with a reference implementation

Entry 29 is appended under the same rule as 25, and it is the third entry whose
oracle is not this project's own: 23's is a certificate somebody else wrote, 26
and 27's is an oracle that mirrors the program's operation order, and 29's is a
**program** somebody else wrote. It exists because a gate that parses a format
differently from the program that acts on it can be shown one input while the
program does another — the failure `examples/arca/` was built to close for
`tar`, run as root. The method was used to build that example before it was
written down; this subsection is the written-down form, and the example's own
two findings are the evidence the method finds things. The shape, and what a
fixture of it must carry:

1. **The reference is external and off the build closure.** It is a program the
   subject's consumer also acts through (`tar`), run as a verification tool the
   way `gcc` and `clang` are in the differential phase (§18): never linked into
   the compiler, never in the closure that §9.3's determinism claim covers, and
   named in the fixture so a different reference is a different entry. Its
   version is recorded in every result line. The *subject* is an Exsecutor
   program compiled by the unmodified compiler; the fixture references it where
   it lives rather than copying it, since a differential over a copy proves
   nothing about the original.
2. **The generator is seeded and deterministic.** A fixed integer seed, printed
   in every result line, drives a pseudo-random mutation of inputs the
   *reference itself* produced (a valid archive made with the consumer's own
   flags), so the inputs sit near the boundary and not in the space of noise. The
   seed is part of the fixture. The generated *inputs* are a function of the
   seed **and of the reference's version**, because the base input is made by
   it; the contract is therefore the floors in 4, not exact counts.
3. **The property is one-directional where the subject is a gate.** *Everything
   the subject ADMITS, the reference reads identically.* For a subject that
   admits or refuses, **refusing more than the reference would is allowed** — a
   conservative gate is a correct one — and the entry says so by counting the
   refusals and never by calling them agreement. A **disagreement** is an
   admitted case the reference reads differently (other members, other types) or
   reads with a failing exit status. A subject that must compute the same value
   as the reference rather than admit or refuse (a codec, a formatter) is
   held instead to equality, and its fixture says that is what it checks.
4. **Non-vacuity is mandatory, and the runner enforces it itself.** The fixture
   declares three floors: a minimum number of cases, a minimum **admitted**,
   and a minimum **refused**, each at least 1. A run in which the subject
   admitted nothing compared nothing against the reference; a run in which it
   refused nothing never tested the gate's refusals. The runner reads the counts
   from the driver's summary line and applies the floors **itself**; the driver's
   own exit status is necessary and never sufficient. The four builds of the
   subject (`gcc` and `clang`, each at `-O0` and `-O2`, UBSan on) must report
   identical counts: the generator is seeded and the subject deterministic, so a
   count that differs across toolchains is a build that behaves differently.
5. **The shape must be shown able to fail.** The fixture carries at least one
   **mutant** — a deliberately wrong variant of the subject, made mechanically
   from the subject's own text — and each must produce disagreements greater
   than zero **from the differential itself**. A mutant that only fails some
   other check the driver carries (a hand-written corpus verdict, say) shows the
   driver can fail, not that the comparison with the reference can, and does not
   count. Entry 29's other three mutants, which only the corpus catches, are
   kept in `examples/arca/proba_c.sh` for that reason and are not this entry's.
6. **Disagreements are reported with enough to replay them:** the seed, the
   build, the counts, and the first cases the driver printed for the
   disagreement. The shape needs no new error code: a disagreement is a test
   failure, not a diagnostic of the compiler, and §13 is not touched.
7. **An absent reference is DEFERRED, never a pass.** If the reference program
   or `python3` is not on `PATH`, the runner reports the entry `DEFERRED`,
   naming which, counts it toward neither pass nor fail, and does **not** lower
   its run floor for it — so a machine that could not run the entry cannot make
   the suite green by omission.

**What passing proves and what it does not.** It proves that on this many
seeded inputs, near a valid input of one shape, the subject admitted none that
the reference reads differently, that the harness can see a disagreement when
one exists (5), and that the subject's four builds agree. It is a **sample, not
a proof**: the mutator flips one to three bytes of a few favoured header
offsets and never builds an input from nothing; agreement with GNU tar 1.35 is
not agreement with bsdtar, busybox, or another GNU tar; and zero disagreements
is "none found". Nothing here establishes that the subject and the reference
agree on the whole input space, and a fixture of this shape must say so in its
own header, as entry 29's does. `[UNTESTED]`: any reference other than GNU tar
1.35, and any seed other than the recorded one in the runner (the example's own
README records seeds 1 to 6, 18,000 mutants, 0 disagreements, run by hand with
`examples/arca/proba_c.sh`).

---

# 15. Open problems

Worst first, for items 1-8. **New items append rather than insert**, because
these are cited by number across the ADRs and design documents, and renumbering
a referenced list is the same mistake as renumbering an error code (§8.3).

1. **Closure capture in capability rows** (§4.2). **Found, fixed, re-measured.** The probe accepted a genuine violation; §4.2 was amended so rows travel with function-typed values rather than being resolved by name at a call site; the same file is now rejected as `EXS-E0421` and the correctly-declared variant is still accepted. No longer blocks Stage 1. What remains `[UNTESTED]` is soundness — nine probe cases are not a proof, and none of this is in a compiler. Note also that the six attacks the original prototype was said to be validated against were never enumerated anywhere; the rebuilt probe **chose** six, and says so.
2. **Lexicon derivation test** (§16). Cannot be retired by more engineering — needs human subjects. No longer gates whether §3 is load-bearing (ADR 0005); §3 is retained regardless. What remains open is the *size of its cost*, which is unmeasured.
3. **Reference cycles** (§6.7). No answer. Accepted cost, with a DoS exposure to document. **Still open for the full language.** The `certus` safety-critical profile (`docs/design/profile-certus.md`, ADR 0010) dissolves it by forbidding reference counting outright — arena-only, sized at `initium` — so cycles are structurally impossible there. That is a restriction, not a solution, and does not close this item.
4. **Root coinage governance** (§3.8). Resolved as design by §3.9 — exhaustion test, a five-rung coinage ladder, review, permanent registration against the content-addressed morpheme table, and a loan register kept as a running measurement of whether §3 scales. `[UNTESTED]`: no root has been coined through it, and `norma.algebra` (which needs *lane*, *stride*, *pivot*, *eigenvalue*) is its first real exercise.
5. **Generics × capability rows × dictionary layout** (§7.1). **Prototyped, and it found a soundness hole.** `prototypes/gendict/` demonstrated that §4.4's exceeds-check, stated only for `dyn` construction, left an implementation reached solely through a generic checked against nothing — and that a generic could launder a value past a `dyn` bound that would have caught it directly. §4.4 now makes a trait's declared rows a ceiling on *every* implementation, which closes both and is what makes §10.2's rebuild claim true rather than hopeful. Witness-table layout turned out to be stable; the row is bounded by the interface, so layout never depended on it. Still `[OPEN]`: no syntax for a row on a **type parameter** — `poscit sicut T` parses and is inert. `[UNTESTED]` — ten Python cases are not a proof and none of this is in a compiler.
6. **Generator model coverage** (§9.4). "No build scripts" may not survive real FFI binding generation.
7. **Generated-C debug info** (§9.2). If stepping through Exsecutor is unusable, QBE moves earlier.
8. **Ecosystem bootstrapping.** Unaddressed by anything in this document, and the actual reason languages die.
9. **Phrase grammar.** `[UNTESTED]` §8.6 now states it as normative — items, statements, the expression precedence table, types, `poscit` attachment, the lambda, `sub`'s two forms, `interfacies … in …` and the `sicut` cast, the `ego` entry point, every peek and every synchronisation set. That closes what this item originally recorded: there *is* a grammar, and it is the one the CST is built against. It did not close the item when written: nothing had parsed anything, §9.1's CST did not exist. The CST now exists (`compiler/x86_64/cst/`) and parses every fixture and program in the tree; what stays `[UNTESTED]` is the LL(1) claim as a property — no peek outside the listed set has been *needed*, which is evidence and not proof — and the recovery design beyond the Stage 1 sample. §8.6's own list is still open: numeric literals and the `HASH` token, sum types and constructor patterns, brand syntax, generic implementation heads, the operators §8.4 lacks, and `sub` inside loop bodies. It also found three contradictions it did not paper over, all since fixed: §4.2's and §5.1's illustrative blocks and `examples/saluta.exsc` omitted the `;` §8.6 requires; §8.4 still marked the comparison words `[OPEN]` and lacked their tier-2 entries; and §4.4 wrote `dyn Trait poscit P` bare, which is not a form that parses. The canonical program gaining a semicolon is the useful one — `tests/unit/lexer_tokens.asm` pins its token count precisely so a change there is a deliberate edit, and the assert caught it. Position in this list is chronological, per the note above. Later, the DeModFrame codec design (`docs/design/wire-codec.md`, M0) settled three items from that list — hexadecimal literals, shifts, and struct literals — and added exclusive or; each has since been parsed, typed, lowered and run by the fixtures §8.4–§8.6 now cite, and §14 entry 23 runs on all four; `/`, remainder, negation, the `*%`/`*|` family, bitwise and/or, and the rest of the numeric grammar remained open — until the float wave took `/` and negation, and 2026-09-25 took the integer quotient, `residuum`, `atque` and `sive` (§5.4); the `*%`/`*|` family and the rest of the numeric grammar are what is left.

---

# 16. Roadmap

Written in v0.3 as a plan with month estimates per stage; rewritten on
2026-09-27 as a status, stage by stage, because every stage it scheduled has
since been built or measured, and a roadmap in the future tense about the
past is the drift this document's evidence note exists to refuse. Each kill
criterion is kept as history: what would have stopped the work, and whether
it fired.

**Stage 0 — validation.** Four of five kill criteria retired with evidence: CVE gate passed (§2), ARC measured (§6.2), compile speed measured (§9.2), capability rows prototyped (§4.2). Closure capture in the prototype returned a negative; §4.2 was redesigned so rows travel with values, and the probe now rejects the violation while accepting the correctly-declared variant (§15 #1) — what a kill criterion looks like when it fires and the design survives. The derivation test is prepared and not administered (§15 #2); ADR 0005 closed the branch in which its result could have removed §3, so it is no longer a kill criterion and the risk stands undiluted (§17).

**Stage 1 — front end. Built.** Lexer with the full §8.1 policy (`compiler/x86_64/lexer/`), lossless CST (`compiler/x86_64/cst/`), typed AST (`compiler/x86_64/ast/`), diagnostics with spans and stable codes (`compiler/x86_64/diag/`, §8.3, §13). *Kill: diagnostics quality is not retrofittable.* Did not fire; `tests/diagnostics/` is the corpus the diagnostics are held to.

**Stage 2 — types and capabilities. Built, with named gaps.** Passes 0–5 of `compiler/x86_64/checker/` run on every compile: resolution, types, capability rows with substitution and inference, capability-bearing types and `dyn` bounds, `@transitus` layout, and the lexicon pass against `lexicon.norma` (loans for names that do not derive; `initium` skipped). Brands (`positio<'t>`) have no syntax (§8.6); sum types have their grammar, layout and declaration typing and not yet their patterns' typing or exhaustiveness (§8.5, §8.6). *Kill: if `sub` resolution needs a search algorithm, redesign.* Did not fire (`docs/design/checker.md` §2.1).

**Stage 3 — backends, runtime, Nix. Built, and not as planned.** SSA lowering via Braun (`compiler/x86_64/lower/`); the fasmg reference backend (§9.2) first — pulled forward, on the argument the note below makes, and it found what that note predicted (§5.4's guarantees are measured through it, not through C); then the C backend in library mode, held to the reference on stdout, exit status and trap-or-not across gcc and clang at two optimisation levels under UBSan (§9.2, `tests/run.sh`'s differential phase); `buildExsecutorPackage` (`flake.nix`). Cross-compilation went to `mips64-none-o64`, run big-endian under emulation (§9.5, §14 entry 25, ADR 0015), not to RISC-V: `riscv64-linux` emits C and has no comparison target (§14 entry 17, `[OPEN]`). Reproducibility is `tools/reproduce.sh` under `make reproduce`, in CI (§9.3, §14 entries 16, 25, 26); the `proba` subcommand §12 names for it is a stub. Beyond the plan: `acies` lanes on both backends (§5.4) and a single-translation-unit device build for `amdgcn` (§5.5, its placement surface `[OPEN]`), landed because the programs that needed them arrived. *Kill: undebuggable generated C → move to QBE.* Not evaluated: no one has yet had to debug the emitted C, because the reference backend is where §5.4 is debugged (§15 #7).

**Stage 4 — tooling. Not started.** LSP, formatter, package manager. Nine of §12's ten subcommands are stubs (`compiler/x86_64/driver/run.inc`); only `aedifica` is implemented. *Kill: if any is intractable because of a language decision, the decision is wrong. Change it.* Not yet evaluable.

**Stage 5 — users, then optimisation. Not started** as this stage was defined (QBE or Cranelift; self-hosting; LLVM). Whole-acy `acies` arithmetic, which the README and §14 entry 27 call "Stage 5," already runs on both backends; that work was pulled forward into Stage 3's "beyond the plan" sentence above. Do not read this line as "lanes are unbuilt." Self-hosting is the step that changes the cost of every change: the checker rules closed on 2026-09-27 were tens of lines of logic each and hours of assembly each.

> **The reference backend does not have to wait for Stage 1.** §9.2's clean SSA
> boundary means it is written against the IR contract
> (`docs/design/ssa-ir.md`), not against a frontend — so it can be built and
> tested against hand-written IR while the lexer and CST are still being
> written, the way LLVM backends are tested against `.ll` files no frontend
> produced.
>
> There is a reason to do exactly that. §9.2's own kill criterion —
> *undebuggable generated C* — **cannot fire until some C has been generated**,
> so as written it is a criterion that decides whether QBE moves earlier and is
> only evaluable after two stages have been built assuming it did not. The same
> holds for §5.4: its guarantees are untestable through C, so nothing verifies
> them until a reference backend exists. Both are arguments for pulling the
> reference backend forward rather than for the ordering above.
>
> The rescheduling question this note raised was answered by doing it: the
> reference backend was pulled forward on exactly this argument and landed
> first (Stage 3 above), and what it found is recorded in §5.4 and §9.2.
> `[OPEN]` The estimate that a naive backend is cheap has still not been
> measured — there is no compile-speed harness (§9.2).

The v0.3 estimate — 14–22 months to something usable — is not restated. Three
earlier estimates in this project were revised after measurement, all towards
more surprises; the stages above are dated by commits now, not by months.

---

# 17. What would make this fail

- The derivation test comes back negative and §3 costs more than it returns. Since ADR 0005 retains §3 regardless, this failure mode is now **accepted rather than mitigated** — the documented fallback of English roots in the same derivational frame has been closed by choice. The risk below is the same risk, undiluted.
- Closure capture cannot be checked soundly, and the audit view — the strongest artifact here — becomes theatre. This fired once: §4.2's original rule missed an escaped closure, demonstrated by a running probe, and the rule was changed so rows travel with values (§4.2). The risk is **reduced, not retired** — nine probe cases are not a soundness argument, and the interaction with dictionary-passing generics (§15 #5) is now harder.
- Naming constraints prove to be the thing developers will not tolerate. This is the largest adoption risk in the project, larger than ARC or capabilities.
- The no-build-scripts constraint blocks real FFI work.
- It never gets users, which is how almost all of them fail.

Design against these. Do not design around them.

---

# 18. Implementation

Recorded so the constraints are not rediscovered later. Nothing here changes a design decision above; it fixes how they get built.

- **Host language: x86-64 assembly**, freestanding — no libc, no dynamic linking, direct syscalls only.
- **Assembler: fasmg**, for its macro engine and because it is architecture-neutral: the macro dialect, the generated Unicode tables, and the test harness survive the eventual aarch64 and riscv64 ports even though the compiler body does not.
- **Design probes stay in Python** (`prototypes/`). They are instruments for answering design questions — never shipped, never on the build closure.

## 18.1 What this buys

- **§9.3's purity contract stops being a discipline and becomes a property of the artifact.** A freestanding static binary cannot call `setlocale`, read `$HOME`, or discover a dotfile, because the code to do so is not linked into it. "No network access, ever, at any phase" becomes checkable rather than promised: extract every `syscall` site and its `rax` value from the binary and diff against the declared allowlist. CI enforces this. No other candidate host language offered a guarantee of this shape.
- **Byte-identical output (§9.3) is close to free.** Insertion-ordered maps, no allocator nondeterminism, explicit symbol and section emission order — all of it under direct control rather than inherited from a runtime.
- **The build closure is `{fasmg}` plus a vendored macro package.** §1's Nix-native claim applied to the compiler itself rather than only to what it produces. The qualification is load-bearing, and was found by measurement rather than assumed: fasmg is architecture-neutral in the strong sense — the binary knows no machine instructions at all, and `mov eax, 60` on its own is `Error: illegal instruction`. The x86-64 instruction set and the ELF64 executable writer are *macro packages*, ordinary fasmg source, and the nixpkgs derivation ships only `bin/fasmg`. They are vendored at `vendor/fasmg-x86/`, which also retires the last network dependency in the build: upstream publishes to a rolling URL whose bytes have already drifted from the hash nixpkgs pins, so the package builds today only from cache. See `vendor/fasmg-x86/PROVENANCE.md`.
- **Both of §9.2's backends emit text, not machine code** — C for the reach backend, fasmg source for the reference one, and neither is machine encoding. Among the easier things to do in assembly. The costly parts of the pipeline are the CST (§9.1) and the Unicode layer (§8), not codegen. The reference backend also emits into the *same* assembler the compiler is written in, so it inherits the vendored macro package rather than needing a second emitter.

## 18.2 Accepted costs

- **§12's demo is dropped.** `exsc aedifica --hospes riscv64-linux` on a Mac is impossible when the compiler is x86-64 machine code. `buildPlatform` is pinned to `x86_64-linux`. Cross-compilation to RISC-V is unaffected — that is `targetPlatform` — but the demo §12 identified as the adoption hook is gone until an aarch64 host exists, and §17 lists never getting users as the top failure mode.
- `[OPEN]` **The LSP is deferred.** §12 calls it non-negotiable and that judgement stands unchanged; incremental reparse over a red-green tree in assembly is not Stage 1 work. This is an amendment, not an omission.
- **aarch64 and riscv64 hosts are full rewrites** of the architecture-specific tree. §5.3's minimum ABI coverage is about what `exsc` can target and is unaffected; this is about where `exsc` can run.
- **Debugging degrades.** §12 already flags DWARF as the C backend's weak point; hand-written assembly does not improve it. Mitigated by stage dumps at every pipeline boundary rather than by a debugger.
- **§16's revise-on-measurement loop gets expensive**, in direct tension with this document's method (see the evidence-base note above: prose designs are hypotheses until code runs). The Python probe layer is the mitigation — design questions get answered where iteration is cheap, and only settled answers are written in assembly.

---

# 19. Open-items register (consolidated)

§15 #9 already admits §8.6's "Not settled here" list is a second,
uncoordinated register. It is a third, counting this document's own
`[OPEN]`/`[UNTESTED]`/`[UNREPRODUCED]` markers scattered through every other
section: 95 of them currently open a bullet or a sentence as a live, present-
tense claim rather than narrating a past state a surrounding sentence then
closes (`docs/spec/marker-census.md` classifies all 110 occurrences on that
test and is the source this section is generated from by eye, not by tool —
re-run the classification before trusting a stale count here). This section
does not restate any of them; it indexes by location so a reader does not
have to walk 3200 lines to find what is still owed. The two pre-existing
registers are included by reference, not duplicated.

**§15, Open problems** — nine items, numbered, append-only (CLAUDE.md,
renumbering a referenced list is the same mistake as renumbering an error
code). Still open there: #2 lexicon derivation test (cost unmeasured), #3
reference cycles (no answer for the full language), #5 a row on a type
parameter (no syntax), #6 generator model coverage, #7 generated-C debug
info, #8 ecosystem bootstrapping, #9 the LL(1) property and the recovery
design beyond the Stage 1 sample.

**§8.6, Not settled here** — numeric literals beyond decimal/hex/float and
the `HASH` token; sum types' pattern typing and exhaustiveness, the `?`
form's design-vs-checker gap; brand syntax `positio<'t>`; generic
implementation heads; logical negation and the `*%`/`*|` family; the
`refero` expression form, `apud` as other than a type suffix, labelled
`rumpe`/`perge`, a `sub` list form, `si`/`discerne` as expressions; `sub`
inside `per`/`quisque` bodies; an unbounded `dum` outside `profilum certum`.

**Elsewhere in the document**, by section:

- §3 The lexicon — the derivation test is prepared, never administered to a
  human subject (`[UNTESTED]`, restated at §15 #2). §3.3: the rest of the
  prefix laws beyond `re-`/`con-` (`[OPEN]`). §3.8: root coinage governance
  process defined, never exercised (`[UNTESTED]`). §3.9: same, restated
  (`[UNTESTED]`). §3.9.7: `exsc lexicon` is a stub (`[OPEN]`).
- §4 Capabilities — the v0.2 capability-row probe is absent from the tree,
  its six attacks never enumerated anywhere (`[UNREPRODUCED]`). §4.2: the
  rebuilt probe's fix is `[UNTESTED]` as a soundness claim (nine cases, not a
  proof, restated at §15 #1). §4.7: no library artifact
  for the reference backend (`[OPEN]`); `--emitte c` library mode is
  `[UNTESTED]` (D1); only `m.ambitus()` has a prelude row, `archivum` and the
  rest do not (`[OPEN]`); which atoms derive fallibly vs. totally beyond the
  three named is `[OPEN]`.
- §5 Types — §5.1: four method calls on `octeti` views, only one typed
  (`[OPEN]`); `quaere`/`sectio` unimplemented (`[OPEN]`); collation names
  have no prelude row (`[OPEN]`). §5.2: `&T:o` dereference admission
  (`[OPEN]`); a signed `@transitus` field with an explicit order has no code
  assigned (`[OPEN]`); whether `textus:maior`'s double diagnostic should
  suppress (`[OPEN]`); nested `@transitus` structs (`[OPEN]`). §5.4: compare-
  and-mask, extracts, splats, lane counts above 8 (`[OPEN]`); narrowing from
  a signed source/destination (`[UNTESTED]`); `aut`'s left-first evaluation
  order (`[UNTESTED]`); signed shifts' two meanings (`[OPEN]`); `*%`/`*|`
  overflow division forms (`[OPEN]`); no `/%`/`/|` (`[OPEN]`). §5.5: the
  whole device-placement surface below `apud`/`@nucleus`/`poscit machina`
  (`[OPEN]`); the measurement is `[UNTESTED]` beyond the named RDNA3 set.
- §6 Memory — §6.2: `prototypes/stage0-bench/` is absent; the ARC figures are
  `[UNREPRODUCED]`. §6.7: no fix for reference-cycle leaks (`[OPEN]`,
  restated at §15 #3).
- §7 Generics and modes — §7.1: no syntax for a row on a type parameter
  (`[OPEN]`, restated at §15 #5).
- §8 Surface syntax — §8.1: the escape grammar (`[OPEN]`); Unicode's class
  enumeration is not derived (`[OPEN]`). §8.4: the `ego` structure words are
  `[UNTESTED]` as a compiler-table fact; `*%`/`*|` families and digit
  separators remain `[OPEN]`. §8.5: `quisque`'s cross-iteration dependency
  analysis (`[OPEN]`); exhaustiveness needs an enumeration (cross-referenced
  from §8.6); three keyword-driven properties' dependency analysis (`[OPEN]`).
  §8.6 Expressions: `sin` position for struct-literal re-admission
  (`[UNTESTED]`); array-literal re-admission in `[ ]`/nested blocks
  (`[UNTESTED]`); logical negation has no token (`[OPEN]`); tuples, slices,
  open-ended ranges, named arguments, compound assignment (`[OPEN]`). §8.6
  Grammar: annotation arguments, sum-type constructor/pattern typing and
  lowering, pattern-vs-scrutinee typing, binary/octal numeric bases (all
  `[OPEN]` or `[UNTESTED]` grammar-comment entries; see the productions
  directly). §8.6 Peeks: the numeric-grammar dependency in `1..n` lexing
  (`[OPEN]`, same underlying gap as §8.4's). §8.6 What building the parser
  corrected: the `sin` position for struct literals (`[UNTESTED]`).
- §9 Compilation and the build model — §9.2: `muls`/overflow predicates
  (`[OPEN]`); `bitcast` (`[OPEN]`); the compile-speed harness is
  `[UNREPRODUCED]`; "naive is cheap" is an estimate, not a measurement
  (`[OPEN]`, restated at §16). §9.4: the generator model is unvalidated
  against bindgen/protobuf/resource embedding/Faust (`[OPEN]`). §9.5:
  `riscv64-linux` is `[UNTESTED]` (nothing runs it); the `mips64-none-o64`
  row's `none-eabi`/`aarch64-linux`/`wasm32-wasi` are not yet accepted
  (`[OPEN]`); the o64 ABI itself (vs. the n32 proxy) stays `[UNTESTED]`.
- §10 The `ego` file — §10.1: `exsc ego` is a stub, the format is
  illustrative only (`[OPEN]`). §10.2: nine of ten §12 subcommands are
  `drv_stub`, `--potestates` is not an accepted option (`[OPEN]`).
- §11 Standard library principles — `eventus<T, E>` vs. the inhabited
  two-parameter spelling: the bare/under-parameterised forms are `[OPEN]`
  until D5 lands; `Scriptor.scribe`/`imprime.exsc`/entry 12's `-> mensura`
  stay `[OPEN]` until `eventus` is inhabited.
- §12 Tooling — the LSP is deferred (`[OPEN]`, restated at §18.2); the C
  backend step `exsc` never invokes is `[UNTESTED]`; `curre` is a stub and
  `--potestates` is not an option (`[OPEN]`).
- §15 Open problems — see above.
- §16 Roadmap — `riscv64-linux` has no comparison target (`[OPEN]`); the
  `amdgcn` device-build placement surface (`[OPEN]`); "naive is cheap" is
  still unmeasured (`[OPEN]`).
- §18 Implementation — §18.2: the LSP is deferred (`[OPEN]`, same item as
  §12's).

A marker not listed here either does not currently exist (retired by one of
this change's corrections) or was classified **narrative** by
`docs/spec/marker-census.md`'s test — it quotes a past state that the
surrounding prose already closes, and is not an action item.
