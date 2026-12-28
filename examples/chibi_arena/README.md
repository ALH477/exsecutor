# Pixel-Chibi Neural NPC Pet Arena (`chibi_arena`)

A zero-capability, allocation-free neural NPC simulation, 1-step training update, and software RGBA8 framebuffer renderer written in Exsecutor.

## The Three Council Pets

Each council member individually designed a 16×16 two-frame pixel-chibi sprite, an 8-color RGBA palette, a reward function, and trained a 90-parameter `f64` MLP (`8 → 8 → 2`, `fast_tanh(z) = z / (1 + |z|)`) via deterministic evolution strategies:

| Pet | Council Member | Role | Species | Gen 0 Orbs | Gen 60 Orbs |
|---|---|---|---|---:|---:|
| **Parilis** | Council Member 1 | Compiler, Backends & Multi-Host Architect | Steel-and-amber register golem chibi | 0.50 | 13.33 |
| **Thecula** | Council Member 2 | Tooling, Package Manager & DX Architect | Mint-teal craft-fox chibi | 0.50 | 14.00 |
| **Normula** | Council Member 3 | Language Spec, Stdlib & 1.0 Readiness Architect | Laurel-crowned royal-violet chibi owl | 0.67 | 14.33 (0 wall hits) |

## What `chibi_arena.exsc` Does

1. **Zero-capability simulation kernel (`simula_et_pinge`)**: Runs 180 deterministic ticks (`seed = 20261228`) of Parilis, Thecula, and Normula sharing a `64.0 × 64.0` arena with 3 glowing orbs (deterministic `xorshift32` respawn in `[8, 56]`). No `poscit`, no capability parameter, and no heap allocation.
2. **In-Exsecutor 1-step neural policy update (`mlp_gradus_hash`)**: Executes an exact 1-step gradient descent update (`w ← w - lr * ∂L/∂w`) through Parilis's `8 → 8 → 2` `fast_tanh` MLP and folds all 90 post-update weights into an FNV-1a digest (`0xfdc692df`).
3. **Software RGBA8 framebuffer (`Superficies`, `128×128×4 = 65536` bytes)**: Renders the studio grid floor, arena boundary, glowing orbs, drop shadows, and all three 4-bpp packed 16×16 chibi sprites, hashing the full 64 KiB framebuffer (`0x675f7273`).
4. **Boundary I/O only**: Authority enters once at `initium(m: Christus) -> u8` via `m.ambitus()` to print the scores, FNV-1a digests, and a compact `32×16` ASCII arena map, then verifies every digest against the independent Python oracle and exits `0` iff exact match.

## Build & Run

```sh
# Freestanding x86-64 ELF (fasmg backend)
./build/exsc aedifica --hospes x86_64-linux examples/chibi_arena/chibi_arena.exsc -o /tmp/chibi_arena.asm
INCLUDE="$PWD/vendor/fasmg-x86" fasmg /tmp/chibi_arena.asm /tmp/chibi_arena
/tmp/chibi_arena

# Portable C11 backend (bit-exact parity)
./build/exsc aedifica --hospes x86_64-linux --emitte c examples/chibi_arena/chibi_arena.exsc -o /tmp/chibi_arena.c
clang -O2 -fsanitize=undefined /tmp/chibi_arena.c tests/c/exsrt_shim.c -lm -o /tmp/chibi_arena_c
/tmp/chibi_arena_c
```

## Implementation Notes

- Weights are loaded into `Arena` via `pondera_init_*` (avoiding module-scope `acies<f64, N>` aggregate lowering), and 16×16 sprites are packed as `acies<u8, 128>` (4 bpp, two pixels per byte).
- All FNV-1a and `xorshift32` wrapping arithmetic runs in `u64` masked with `atque 4294967295` so no integer operation traps under Exsecutor's checked arithmetic or C11 UBSan.
