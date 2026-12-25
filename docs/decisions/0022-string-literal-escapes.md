# ADR 0022: String literal escape grammar

- **Status:** Accepted
- **Date:** 2026-12-24
- **Spec:** §8.1, §8.4

## Context

Spec §8.1 forbids raw bidi and invisible control codepoints anywhere in source
(`EXS-E0103`) and states that escapes are the only legal way to produce them.
Until now the escape grammar was `[OPEN]`: the lexer only skipped the byte
following `\` to locate the closing quote, and lowering copied the raw source
bytes verbatim (`compiler/x86_64/lower/expr.inc`, `__lwr_lit_textus`). As a
result, `"a\nb"` produced four bytes rather than a newline, and programs had to
emit newlines with `Scriptor.scribe_octeto(10)`.

## Decision

1. **Escape alphabet.** Inside a `"..."` string literal, a backslash begins
   one of seven escapes:

   | escape | decoded bytes |
   |---|---|
   | `\n` | `0x0A` (LF) |
   | `\r` | `0x0D` (CR) |
   | `\t` | `0x09` (HT) |
   | `\\` | `0x5C` (`\`) |
   | `\"` | `0x22` (`"`) |
   | `\0` | `0x00` (NUL) |
   | `\u{H...}` | 1 to 6 ASCII hex digits (`0-9`, `a-f`, `A-F`) encoding a Unicode scalar value (`0x0000..=0xD7FF` or `0xE000..=0x10FFFF`) as standard 1–4 byte UTF-8 |

   One canonical spelling per codepoint; `\u{...}` matches the diagnostic
   escape notation already used by `compiler/x86_64/diag/escape.inc`.

2. **Diagnostics.** Any other character after `\`, or a malformed `\u{...}`
   (missing braces, zero or more than six hex digits, non-hex character,
   surrogate `0xD800..=0xDFFF`, or value `> 0x10FFFF`), is `EXS-E0210`
   (malformed literal), reported by the lexer at the offending escape span. A
   trailing `\` at end of input remains `EXS-E0202` (unterminated literal).

3. **Single decode site.** The lexer validates escapes and keeps the raw token
   span; lowering (`__lwr_lit_textus`) decodes escapes once into the IR
   global's byte buffer before either backend runs. Both the fasmg `db`
   emitter and the C11 `static const` emitter read the same decoded IR bytes,
   guaranteeing byte-for-byte parity with no backend changes and no new
   syscalls.

4. **Interaction with §8.1.** Because `\u{202e}` is pure ASCII in source, it
   passes the §8.1 source gate while raw U+202E in source remains `EXS-E0103`.
