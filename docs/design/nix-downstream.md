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
