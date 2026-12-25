# Downstream Nix Builds from `.exsc` Sources

Downstream repositories do not need to commit generated C files to build
Exsecutor programs across `x86_64-linux`, `aarch64-linux`, and
`riscv64-linux`.

## Flake Outputs

- `packages.<system>.exsc` (and `default`):
  - On `x86_64-linux`: the freestanding, syscall-audited native `exsc` binary.
  - On `aarch64-linux` and `riscv64-linux`: a `qemu-user` (`qemu-x86_64`)
    wrapper around the exact audited `x86_64-linux` `exsc` binary. Emitted
    C11 is byte-identical across all hosts, offline inside the Nix sandbox,
    without requiring a separate remote x86-64 builder.
- `lib.<system>.buildExsecutorCProgram` (also via `lib.forSystem system`):
  compiles `.exsc` sources with `exsc --emitte c --hospes <hospes>` and
  links them with a host C file under `-std=c11 -O2 -ffp-contract=off -fno-fast-math`.
  Default `hospes` is `riscv64-linux` on `riscv64-linux` and `x86_64-linux`
  on `x86_64-linux` and `aarch64-linux` (all three are 64-bit `mensura`).
- `lib.<system>.emitExsecutorC`: emits only the C11 translation unit (`.c`
  and `.h` when present) into `$out`.
- `lib.<system>.checkGeneratedC`: for repos that still commit generated C,
  re-emits C from `.exsc` and fails the check if `diff -u` finds any drift.

## Downstream Flake Example

```nix
{
  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    exsecutor.url = "github:ALH477/exsecutor";
  };

  outputs = { self, nixpkgs, exsecutor }:
    let
      forSystems = f: nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-linux" "riscv64-linux" ] f;
    in {
      packages = forSystems (system: {
        default = exsecutor.lib.${system}.buildExsecutorCProgram {
          pname = "my-app";
          version = "0.1.0";
          src = ./.;
          sources = [ "src/main.exsc" ];
          host = "src/host.c";
        };
      });
    };
}
```

## Cross builds with a caller-supplied `pkgs`

`lib.forSystem` / `lib.<system>` import nixpkgs natively *for that system*:
`lib.riscv64-linux.buildExsecutorCProgram` compiles the C with a riscv64-native
compiler and runs the qemu-user `exsc` wrapper, so on an x86_64 builder it is not a
cross build (and it tries to build riscv64 bash and stdenv from source).

For a cheap cross build, `buildExsecutorCProgram` and `emitExsecutorC` (top-level
`lib` and every `lib.<system>` / `lib.forSystem`) accept an optional `pkgs`:

- `pkgs` given (for example `pkgs.pkgsCross.riscv64`): the C is compiled and linked
  with `pkgs.stdenv` (`$CC` is that pkgs' compiler, a cross compiler when `pkgs` is
  cross); `exsc` runs natively on the build platform, which this flake pins to
  x86_64-linux, so it is the audited native `exsc` and qemu is not used (were the
  build platform ever not x86_64, the qemu-user wrapper would be used instead);
  the default `hospes` comes from `pkgs.stdenv.hostPlatform`: `riscv64-linux` for
  riscv64, `mips64-none-o64` for 32-bit big-endian MIPS, and `x86_64-linux` for other
  64-bit platforms (x86_64, aarch64, ...). An explicit `hospes` still wins.
- `pkgs` omitted: exactly the previous behaviour (same derivation apart from the
  flake source hash).

```nix
# in a downstream flake, on an x86_64-linux builder
let pkgs = import nixpkgs { system = "x86_64-linux"; }; in
exsecutor.lib.buildExsecutorCProgram {
  pname = "arithmetica";
  version = "0.1.0";
  src = ./.;
  sources = [ "src/arithmetica.exsc" ];
  host = "src/exsrt_shim.c";
  pkgs = pkgs.pkgsCross.riscv64;   # -> riscv64 binary, --hospes riscv64-linux
}
```

`checks.x86_64-linux.cross-riscv64-c` builds `tests/programs/arithmetica` this way,
checks the result is a RISC-V ELF, that the cross derivation names the native
`exsc` and no qemu, that the emitted C equals the native build's, and that the
binary exits 42 (run under `qemu-riscv64` only to execute it).
