# Canaries

Small, real programs that keep exercising the language features a domain
leans on, on both backends, every time `tests/run.sh` runs. They exist so
that a gap between what the language offers and what a real workload needs
shows up early, in a small isolated change, instead of in the middle of a
large port (as happened with DeMoD's orchestrator).

Each canary has a zero-capability kernel (no `poscit` row, no capability
parameter, no allocation) and a thin `initium(m: Christus) -> u8` harness
that derives only `ambitus`, checks the result against a golden computed by
an independent Python model of the same arithmetic, prints it, and returns
0 only on an exact match. The program lives here once; a
`tests/programs/canaria_*/` directory points at it with `sources=`.

## Present

| canary | file | what it exercises |
|---|---|---|
| DSP | `dsp_biquad.exsc` | f64 transposed-direct-form-II biquad and a Q14 fixed-point biquad, impulse and square-wave responses, FNV-1a over the quantized samples |
| Hardware-agnostic graphics | `gfx_superficies.exsc` | pure software 32x32 RGBA8 `Superficies`: gradient, shaded SDF disc (`radix_quadrata`), edge-function triangle, FNV-1a of the framebuffer, 16x8 ASCII summary |

## Planned

3. **RF**: IQ NCO/mixer, CIC/FIR decimator, FM/BPSK demodulation, FFT.
4. **CPU ML**: a tiny model forward pass and one optimizer step (GEMM, normalization, softmax), f32/i8.
5. **Video game neural AI training**: deterministic headless rollouts, seeded PRNG state, replay buffers, and tiny MLP policy-gradient / neuroevolution updates, so a training run replays bit for bit.

## Friction found while writing the first two

Gaps met on `main` at v0.4.0, recorded as input for later changes:

- **No transcendental math.** Only `radix_quadrata` exists; there is no
  `sin`, `cos`, `atan2`, `exp` or `log`. The DSP tone is a square wave, and
  an RF NCO would need a table or a polynomial.
- **No wrapping multiply.** `*%` is still `[OPEN]`, so FNV-1a's 64-bit
  multiply is written by hand from 32-bit halves and `+%`.
- **`sicut` on a computed float expression is `EXS-E0308`.**
  `(a * b) sicut i32` is rejected, pointing at the literals; binding the
  expression first and casting the binding works.
- **No signed shifts.** `>>` on `i64` is `EXS-E0305`, so fixed-point
  rescaling uses `/`, which truncates toward zero.
- **Fixed-size arrays only.** `acies<T, N>` carries its extent in the type,
  and there are no slices, so a `Superficies` is one compile-time size and a
  kernel cannot take a buffer of any length.
- **No allocation from source.** `m.alloc` is `EXS-E0305`, so every buffer
  is a fixed local array.
- **Borrows are implicit at call sites.** Passing `&mutabilis x` is a parse
  error; the bare name is passed and the parameter type borrows it.
- **Public names must decompose into the morpheme table** (`EXS-E0601`),
  which constrains the names a library-style canary can export.
