# flake.nix -- Exsecutor build and development environment.
#
# Exsecutor -- GPL-3.0-or-later WITH the output-and-runtime exception in
# LICENSE.EXCEPTION. Compiling with exsc places no GPL obligation on the
# compiled program. vendor/ is third-party and keeps its own license.
#
# Binding invariants (see /CLAUDE.md and docs/spec/exsecutor-spec-v0.4.md):
#
#   - spec §18: "The build closure is `{fasmg}`." A *package* build (fasmg-x86,
#     buildExsecutorPackage, exsc) depends on exactly fasmg plus the vendored
#     x86 macro package at vendor/fasmg-x86 (read-only third-party input --
#     see vendor/fasmg-x86/PROVENANCE.md). Verification-only tooling
#     (python3, binutils, ...) lives only in devShells, never in a package's
#     build inputs.
#   - spec §9.3: no network access at build time; byte-identical output.
#     Every `packages` and `checks` derivation below builds offline, inside
#     the Nix sandbox. (The one exception is the `vendor-fasmg-x86` app,
#     which explicitly needs the network to re-fetch upstream -- that is
#     exactly why it is an `app`, run by a human, and not a `check`.)
#   - spec §9.5 / §18.2: buildPlatform is pinned to x86_64-linux, deliberately
#     -- "the most Nix-aligned decision in the document" applied to the
#     compiler itself. One system, enumerated by hand: no flake-utils, no
#     eachDefaultSystem. Fewer inputs is the point.
#
# `compiler/x86_64/exsc.asm` exists and builds (Stage 1 closed 2026-09-10);
# the `compilerExists` guards below were written when it did not and stay
# because they cost nothing and keep the placeholder branch honest if the
# file is ever absent. `lib.buildExsecutorProgram` (native freestanding x86_64-linux) and
# `lib.buildExsecutorCProgram` / `lib.emitExsecutorC` / `lib.checkGeneratedC`
# (portable C11 across x86_64-linux, aarch64-linux, and riscv64-linux) are the
# supported downstream Nix builders. `lib.buildExsecutorPackage` remains the
# future `ego`-manifest scaffold.

{
  description = "Exsecutor -- a freestanding, Nix-native systems language. fasmg-based x86-64 bootstrap toolchain.";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    # The README gate (CONTRIBUTING.md, "The README gate"): github.com/ALH477/
    # TrvthNvke, the same evidence discipline as `make audit` applied to
    # prose. A flake INPUT, as its README prescribes for DeMoD trees, not a
    # vendored package. `follows` keeps it on this flake's nixpkgs so it adds
    # no second Python; its own flake-utils dependency is locked transitively
    # and used by nothing here -- this flake still enumerates one system by
    # hand. Verification-only, like python3 below: it is in the devShell and
    # in `checks.readme`, and on no package's build closure.
    trvthnvke = {
      url = "github:ALH477/TrvthNvke";
      inputs.nixpkgs.follows = "nixpkgs";
    };
  };

  outputs = { self, nixpkgs, trvthnvke }:
    let
      system = "x86_64-linux"; # spec §18.2: buildPlatform pinned here, deliberately.
      pkgs = import nixpkgs { inherit system; };
      nixpkgsLib = pkgs.lib;
      buildPkgs = pkgs; # the build platform's nixpkgs; system is pinned to x86_64-linux

      # ----------------------------------------------------------------------
      # vendor/fasmg-x86, installed into the store.
      #
      # fasmg is architecture-neutral: the binary knows no machine
      # instructions at all until the x86-64 instruction-set and ELF64
      # writer macro packages are included. Those packages are not shipped
      # by nixpkgs' fasmg derivation (it installs only bin/fasmg) -- they are
      # vendored in this repo instead, and read-only from here (see
      # vendor/fasmg-x86/PROVENANCE.md for why: the upstream archive URL is
      # not content-stable). This derivation only copies that tree, verbatim,
      # into the store so package builds get a hermetic INCLUDE path. It does
      # not edit vendor/fasmg-x86, and neither should anything reached from
      # this file.
      fasmg-x86 = pkgs.stdenvNoCC.mkDerivation {
        pname = "fasmg-x86-includes";
        # Version of the fasmg dialect these includes are written against
        # (see vendor/fasmg-x86/PROVENANCE.md), not an independent release.
        version = "l8vn";
        src = ./vendor/fasmg-x86;
        dontConfigure = true;
        dontBuild = true;
        # Verbatim copy. PROVENANCE.md records a deliberate CRLF exception
        # for this tree (upstream ships CRLF; byte-identity to upstream is
        # the entire point of vendoring it) -- plain `cp` does not touch
        # line endings, so that exception survives into the store.
        installPhase = ''
          runHook preInstall
          mkdir -p "$out"
          cp -r --no-preserve=mode -- . "$out"/
          runHook postInstall
        '';
        meta = {
          description = "fasmg x86/x86-64 instruction-set and ELF64 executable-writer macro package (vendored from Tomasz Grysztar's fasmg.l8vn.zip; see vendor/fasmg-x86/PROVENANCE.md)";
          license = nixpkgsLib.licenses.bsd3;
          platforms = [ system ];
        };
      };

      fasmgPkg = pkgs.fasmg;

      # ----------------------------------------------------------------------
      # lib.buildExsecutorPackage -- scaffold, not the real thing yet.
      #
      # Named as a Stage 3 roadmap deliverable (spec §16: "buildExsecutorPackage.").
      # Its eventual *semantics* are shaped by the `ego` file (spec §10.1):
      # resolve `fontes` as content-addressed dependencies, honour
      # `hospites`/`potestates`, split `exitus` into lib/dev/doc outputs --
      # and, centrally, compile *Exsecutor* (.xsc) source by invoking `exsc`.
      # None of that is implementable today: `exsc` exists (this function
      # builds it, below) but has no `ego` reader, so there is nothing for
      # the function to resolve `fontes` or `potestates` from. (This comment
      # said "`exsc` does not exist" until the documentation pass that
      # corrected it.) Rather than fake it:
      #
      # [UNIMPLEMENTED]:
      #   - `fontes` dependency resolution against declared content hashes
      #     (spec §10.1, §11)
      #   - `hospites` / cross-compilation, i.e. an Exsecutor-level
      #     `targetPlatform` (spec §9.5's `--hospes`). Unrelated to, and not
      #     fixed by, this file's own `buildPlatform` pin to x86_64-linux.
      #   - `potestates` capability audit (spec §10.3)
      #   - `exitus` multi-output (lib/dev/doc) splitting (spec §10.1)
      #   - compiling Exsecutor source at all -- there is no `exsc` binary
      #     for this function to invoke.
      #
      # What this scaffold actually does today: assemble fasmg-dialect
      # source (an entry .asm file plus whatever it includes) into a
      # freestanding ELF64 binary, using vendor/fasmg-x86 as the INCLUDE
      # root. That is the one thing genuinely buildable right now -- and not
      # incidentally: it is also exactly the mechanism spec §18 describes for
      # building `exsc` itself ("Host language: x86-64 assembly. Assembler:
      # fasmg."). `packages.exsc` below is defined in terms of this function.
      #
      # Signature: `{ pname, version, src, ... }` as instructed, plus `main`
      # (the fasmg entry file, relative to `src`) since fasmg's own CLI is
      # exactly `fasmg source [output]` -- something has to name `source`.
      buildExsecutorPackage =
        { pname
        , version
        , src
        , main ? "${pname}.asm" # entry source file, relative to `src`
        , includeDir ? fasmg-x86 # INCLUDE search root; see vendor/fasmg-x86
        , meta ? { }
        , ...
        }@args:
        let
          passthroughArgs = builtins.removeAttrs args [ "pname" "version" "src" "main" "includeDir" "meta" ];
        in
        pkgs.stdenvNoCC.mkDerivation (passthroughArgs // {
          inherit pname version src meta;
          nativeBuildInputs = [ fasmgPkg ] ++ (passthroughArgs.nativeBuildInputs or [ ]);
          INCLUDE = "${includeDir}";
          dontConfigure = true;
          buildPhase = ''
            runHook preBuild
            fasmg ${nixpkgsLib.escapeShellArg main} ${nixpkgsLib.escapeShellArg pname}
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            mkdir -p "$out/bin"
            install -m 0755 ${nixpkgsLib.escapeShellArg pname} "$out/bin/${pname}"
            runHook postInstall
          '';
        });

      compilerSrcPath = ./compiler/x86_64/exsc.asm;
      # NOTE: under `nix flake check`/`nix build` without --impure, this also
      # reads false for a file that exists on disk but is not yet tracked by
      # git -- flakes filter their source to the tracked tree. Once exsc.asm
      # exists AND is `git add`-ed (even just `-N`), this flips to true under
      # plain evaluation too -- no flake.nix change needed then.
      #
      # That same filter is load-bearing for `checks.test` below, and it once
      # hid a real defect. The check stages ./compiler (added 2026-09-09)
      # because 14 of 19 tests/unit fixtures `include` ../../compiler/x86_64/
      # by relative path. Before that line existed the check still passed --
      # not because the includes resolved, but because only 4 of the 19
      # fixtures were git-tracked, and those 4 are exactly the ones that touch
      # no compiler/ path. A green check that cannot see what it is checking
      # is the failure mode to watch for here: staging a directory is only
      # half the fix, the files must also be tracked. tests/run.sh carries a
      # fixture-count floor for this reason.
      compilerExists = builtins.pathExists compilerSrcPath;

      # spec §18.1 / docs/design/c-backend.md D6: a C compiler is a
      # verification-only tool. It is in the devShell and in checks.test and
      # on no package's build closure. Stated as an assertion rather than a
      # comment so that adding one to exsc is a flake *evaluation* error --
      # `nativeBuildInputs` on an exsc build is exactly [ fasmg ], one entry.
      assertBuildClosure = drv:
        assert builtins.length drv.nativeBuildInputs == 1;
        drv;

      exscPkg =
        if compilerExists then
          assertBuildClosure (buildExsecutorPackage {
            pname = "exsc";
            version = "0.0.0-unreleased"; # no versioning scheme exists yet; honest placeholder
            # The source root must be ./compiler, not ./compiler/x86_64. The lexer
            # reaches sideways into the shared Unicode tables --
            #   compiler/x86_64/lexer/token.inc:
            #     include '../../shared/unicode/nfc.inc'  (also script.inc, xid.inc)
            # -- which resolves to compiler/shared/unicode/. Rooted at x86_64/ those
            # paths escape the source, fasmg falls back to the INCLUDE store path, and
            # the build dies with "source file '.../fasmg-x86-includes-l8vn/../../
            # shared/unicode/nfc.inc' not found". `make` never hit this because the dev
            # shell assembles in the work tree, where the relative paths do exist.
            src = ./compiler;
            main = "x86_64/exsc.asm";
            meta = {
              description = "Exsecutor compiler (exsc) -- freestanding x86-64, assembled by fasmg";
              # Plain GPL-3.0-or-later is correct for the compiler itself. The
              # output grant (Exception A, LICENSE.EXCEPTION) has no registered
              # SPDX id, so it cannot be expressed here -- it is prose, and an
              # auditor must read the file. Exception B (Classpath, per-file
              # designation) DOES have one, but applies only to target-runtime
              # files, none of which exist yet.
              # See docs/decisions/0006-license-gpl3-with-exception.md.
              license = nixpkgsLib.licenses.gpl3Plus;
              platforms = [ system ];
            };
          })
        else
          pkgs.stdenvNoCC.mkDerivation {
            name = "exsc-not-yet-written";
            dontUnpack = true;
            buildCommand = ''
              echo "exsc: compiler/x86_64/exsc.asm does not exist yet." >&2
              echo "The Exsecutor compiler is not written (spec Stage 1 is not complete)." >&2
              echo "This is a deliberate failure, not a build error: see /CLAUDE.md and" >&2
              echo "docs/spec/exsecutor-spec-v0.4.md section 18. Nothing here fakes a" >&2
              echo "successful compiler build." >&2
              exit 1
            '';
            meta = {
              description = "placeholder: compiler/x86_64/exsc.asm does not exist yet";
              license = nixpkgsLib.licenses.gpl3Plus;   # see LICENSE.EXCEPTION
              # Deliberately NOT `broken = true`: nixpkgs' mkDerivation refuses to
              # even evaluate a broken-marked package (an assert in
              # lib/customisation.nix) unless the caller sets
              # `config.allowBroken`, which replaces this derivation's own clear
              # stderr message with a generic Nix config error before it ever
              # runs (confirmed empirically while writing this file). A plain
              # failing `buildCommand` (above) is the honest choice instead:
              # `nix build .#exsc` reaches this message and fails with it,
              # rather than failing on an unrelated config error first.
            };
          };

      # ----------------------------------------------------------------------
      # lib.buildExsecutorProgram -- compile .exsc sources to a binary.
      #
      # What buildExsecutorPackage above is scaffolding for, done the only
      # way that is honest today: no `ego` file, no `fontes` resolution, no
      # `potestates` audit -- just the two commands README.md's hello world
      # runs, `exsc aedifica --hospes H SOURCES -o P.asm` then `fasmg P.asm P`,
      # in the sandbox. `sources` are paths relative to `src`, in the order
      # exsc is to read them (there is no module system; the unit is the
      # list, as a tests/programs TEST line's `sources=` is).
      #
      # Build closure: exsc and fasmg, both of which are themselves built
      # from fasmg alone (spec §18.1). No C compiler, no libc, no python.
      # The emitted program is freestanding like exsc itself.
      #
      # Only x86_64-linux is emitted as an executable here: the other §9.5
      # row (mips64-none-o64) is a C translation unit in library mode, which
      # is not something this function can hand back as a bin/.
      buildExsecutorProgram =
        { pname
        , version
        , src
        , sources
        , postInstall ? ""
        , meta ? { }
        }:
        pkgs.stdenvNoCC.mkDerivation {
          inherit pname version src meta postInstall;
          nativeBuildInputs = [ exscPkg fasmgPkg ];
          INCLUDE = "${fasmg-x86}";
          dontConfigure = true;
          buildPhase = ''
            runHook preBuild
            exsc aedifica --hospes x86_64-linux \
              ${nixpkgsLib.escapeShellArgs sources} \
              -o ${nixpkgsLib.escapeShellArg pname}.asm
            fasmg ${nixpkgsLib.escapeShellArg pname}.asm ${nixpkgsLib.escapeShellArg pname}
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            install -Dm0755 ${nixpkgsLib.escapeShellArg pname} "$out/bin/${pname}"
            runHook postInstall
          '';
        };

      # ----------------------------------------------------------------------
      # lib.buildExsecutorCProgram -- the same sources through the C backend.
      #
      # `exsc --emitte c` writes a C11 translation unit in library mode
      # (docs/design/c-backend.md): pure functions and the `exsrt_*` imports
      # a host must define. `host` is that host, a C file relative to `src`
      # (examples/somnium/hospes.c is one written to ship). The build is the
      # differential suite's -std=c11 at -O2, plus two flags stated rather
      # than inherited: -ffp-contract=off (GCC's default under -std=c11, but
      # clang's default is `on`, and with an FMA-capable -march it would
      # fuse a*b+c and move the last bit of a float program off the
      # reference build's) and -fno-fast-math. Then `cflags` for the
      # machine: `-march=znver4` on a Framework 16, `-march=x86-64-v3` for
      # any recent x86-64, nothing for a binary that runs everywhere.
      #
      # NOT the freestanding build: this one links libc and is outside the
      # syscall audit. It is the fast path, and `hospes` picks its §9.5 row
      # (x86_64-linux or riscv64-linux; the C unit is otherwise target-
      # neutral, which the suite's big-endian cross phase is what measures).
      buildExsecutorCProgram =
        { pname
        , version
        , src
        , sources
        , host
        , pkgs ? null
        , hospes ? (if pkgs == null then "x86_64-linux" else hospesForPkgs pkgs)
        , buildInputs ? [ ]
        , cflags ? [ ]
        , ldflags ? [ ]
        , postInstall ? ""
        , meta ? { }
        }:
        let
          hostSources = if builtins.isList host then host else [ host ];
        in
        # pkgs given (cross support): compile C with that pkgs' stdenv (e.g.
        # pkgsCross.riscv64) and run exsc natively on the build platform.
        (if pkgs == null then buildPkgs else pkgs).stdenv.mkDerivation {
          inherit pname version src buildInputs meta postInstall;
          nativeBuildInputs = [ (if pkgs == null then exscPkg else buildPlatformExsc) ];
          dontConfigure = true;
          buildPhase = ''
            runHook preBuild
            exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c \
              ${nixpkgsLib.escapeShellArgs sources} \
              -o ${nixpkgsLib.escapeShellArg pname}.c
            $CC -std=c11 -O2 -ffp-contract=off -fno-fast-math \
              ${nixpkgsLib.escapeShellArgs cflags} \
              ${nixpkgsLib.escapeShellArg pname}.c ${nixpkgsLib.escapeShellArgs hostSources} \
              ${nixpkgsLib.escapeShellArgs ldflags} \
              -o ${nixpkgsLib.escapeShellArg pname}
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            install -Dm0755 ${nixpkgsLib.escapeShellArg pname} "$out/bin/${pname}"
            install -Dm0644 ${nixpkgsLib.escapeShellArg pname}.c "$out/share/${pname}/${pname}.c"
            runHook postInstall
          '';
        };

      # examples/somnium/: the screensaver engine (docs/design/somnium.md).
      # Packaged because a consumer -- Oligarchy's custom.screensaver -- runs
      # it; tests/programs/somnium_*/ is what holds its bytes to the oracle.
      # Its unit includes the 3D engine, examples/signaculum/forma.exsc,
      # unmodified, and ships the model that engine draws: somnium 8 reads it
      # after its request, from $out/share/somnium/signaculum_mesh.bin.
      somniumSrc = nixpkgsLib.fileset.toSource {
        root = ./.;
        fileset = nixpkgsLib.fileset.unions [
          ./examples/somnium
          ./examples/signaculum/forma.exsc
          ./tests/data/signaculum_mesh.bin
        ];
      };
      # The order is the TEST lines' order (tests/programs/somnium_*/TEST):
      # the unit that is tested is the unit that is shipped.
      somniumSources = [
        "examples/somnium/somnium.exsc"
        "examples/somnium/plasma.exsc"
        "examples/somnium/ignis.exsc"
        "examples/somnium/vita.exsc"
        "examples/somnium/pluvia.exsc"
        "examples/somnium/stellae.exsc"
        "examples/somnium/cuniculus.exsc"
        "examples/somnium/abyssus.exsc"
        "examples/somnium/titulus.exsc"
        "examples/signaculum/forma.exsc"
        "examples/somnium/signum.exsc"
        "examples/somnium/fulmen.exsc"
        "examples/somnium/cruor.exsc"
        "examples/somnium/pyramis.exsc"
        "examples/somnium/edictum.exsc"
        "examples/somnium/machina.exsc"
      ];
      somniumModel = ''
        install -Dm0644 tests/data/signaculum_mesh.bin "$out/share/somnium/signaculum_mesh.bin"
      '';
      somniumPkg = buildExsecutorProgram {
        pname = "somnium";
        version = "0.2.0";
        src = somniumSrc;
        sources = somniumSources;
        postInstall = somniumModel;
        meta = {
          description = "somnium -- a screensaver engine written in Exsecutor: raw rgb24 160x100 frames on stdout from a request on stdin (freestanding reference build)";
          license = nixpkgsLib.licenses.gpl3Plus;
          platforms = [ system ];
          mainProgram = "somnium";
        };
      };
      # The fast path, same unit. A consumer that wants its own -march calls
      #   lib.buildExsecutorCProgram (lib.somniumCArgs // { cflags = [ ... ]; })
      # as Oligarchy does; packages.somnium-c is the portable build (no -march).
      somniumCArgs = {
        pname = "somnium";
        version = "0.2.0";
        src = somniumSrc;
        sources = somniumSources;
        host = "examples/somnium/hospes.c";
        postInstall = somniumModel;
        meta = {
          description = "somnium through the C backend with a buffered host: one write(2) a frame instead of 48,000";
          license = nixpkgsLib.licenses.gpl3Plus;
          platforms = [ system ];
          mainProgram = "somnium";
        };
      };
      somniumCPkg = buildExsecutorCProgram somniumCArgs;

      # examples/cryptographia/: vetted standard cryptography integration
      # (OpenSSL 3 libcrypto via audited C11 shim; ADR 0023).
      cryptographiaSrc = nixpkgsLib.fileset.toSource {
        root = ./.;
        fileset = ./examples/cryptographia;
      };
      cryptographiaCPkg = buildExsecutorCProgram {
        pname = "cryptographia";
        version = "0.1.0";
        src = cryptographiaSrc;
        sources = [ "examples/cryptographia/cryptographia.exsc" ];
        host = [
          "examples/cryptographia/exsc_crypto_openssl.c"
          "examples/cryptographia/proba.c"
        ];
        buildInputs = [ pkgs.openssl ];
        cflags = [ "-Iexamples/cryptographia" ];
        ldflags = [ "-lcrypto" ];
        meta = {
          description = "cryptographia -- demonstrated vetted standard cryptography integration (OpenSSL 3 libcrypto)";
          license = nixpkgsLib.licenses.gpl3Plus;
          platforms = [ system ];
          mainProgram = "cryptographia";
        };
      };

      # ----------------------------------------------------------------------
      # lib.buildExsecutorGuard -- a buildExsecutorProgram whose syscall
      # surface is audited inside the derivation (docs/design/guards.md).
      #
      #   lib.buildExsecutorGuard {
      #     pname, version, src, sources,
      #     potestates ? [ "Christus" "ambitus" ],
      #     installCheck ? "",   # shell run against $out/bin/<pname>
      #     meta ? { },
      #   }
      #
      # The binary is exactly buildExsecutorProgram's (same buildPhase; the
      # override adds steps, never touches the bytes). After it is assembled
      # and before anything is installed, these must hold or there is no
      # output at all:
      #
      #   0. guardTable below still matches the audit script (see there).
      #   1. tools/syscall-audit.sh --potestates <atoms> passes on it.
      #   2. The pass saw something: at least one syscall site is in its table.
      #   3. The declared set is MINIMAL: for every declared atom other than
      #      Christus, the audit with that atom dropped must FAIL (exit 1, not
      #      2 -- a usage error is not a refusal). The audit's admitted set is
      #      a union over atoms, so it is monotone, and "every one-smaller set
      #      fails" implies "every strictly smaller set fails". This is a
      #      build-time check, not a test beside the package, because it is
      #      what makes passthru.systemCallFilter honest: every atom in it is
      #      one the binary was shown to need. (examples/custos/proba_c.sh
      #      does the {Christus} case of this by hand for filtrum.)
      #
      # The audit's tools (python3, binutils) are build inputs of this
      # derivation only. `allowedReferences = [ ]` makes "they are not on the
      # runtime closure" a build failure rather than a comment: a freestanding
      # binary references no store path, and neither does the audit report
      # installed beside it. The script is the one in THIS flake's tree,
      # referenced by store path, so a consumer's own `src` cannot swap it.
      #
      # Refused at evaluation, with the reason:
      #   - an atom that is not one of spec §4.6's eleven spellings;
      #   - `rete`: the audit admits the socket family wholesale for it, so
      #     there is no closed list to derive a filter from, and a guard that
      #     can open a socket is not the thing this helper is for;
      #   - an atom other than Christus whose row in the audit's table is empty
      #     today (sermo, horologium, archivum, fortuna, Filum, machina,
      #     Crudum): it admits nothing, so check 3 could never pass for it,
      #     and declaring it would put an atom in passthru that nothing
      #     measured. Christus is exempt because it is the root every
      #     `initium` receives; it admits nothing by design.
      #
      # guardTable is a transcription of tools/syscall-audit.sh's
      # POTESTATES_CORE and POTESTATES_TABLE. A transcription can drift, so
      # the build reads both dicts back out of the script it runs and fails
      # if any row differs. Core here also carries write(1): the audit admits
      # exsrt_abort's write to fd 2 under every atom set, in code rather than
      # in the dict, so a seccomp filter that omitted write would kill a
      # trapping guard with SIGSYS instead of letting it report the trap.
      guardAtoms = [
        "Christus" "alloc" "sermo" "horologium" "archivum" "rete"
        "fortuna" "ambitus" "Filum" "machina" "Crudum"
      ];
      guardSyscallName = {
        "0" = "read";
        "1" = "write";
        "3" = "close";
        "9" = "mmap";
        "11" = "munmap";
        "35" = "nanosleep";
        "56" = "clone";
        "60" = "exit";
        "202" = "futex";
        "228" = "clock_gettime";
        "231" = "exit_group";
        "232" = "epoll_wait";
        "233" = "epoll_ctl";
        "290" = "eventfd2";
        "291" = "epoll_create1";
        "318" = "getrandom";
      };
      guardCore = [ 231 ];
      guardCoreAbortWrite = 1;
      guardTable = {
        Christus = [ ];
        alloc = [ 9 11 ];
        sermo = [ ];
        horologium = [ 35 228 ];
        archivum = [ ];
        fortuna = [ 318 ];
        ambitus = [ 0 1 ];
        Filum = [ 0 1 3 9 11 56 60 202 232 233 290 291 ];
        machina = [ ];
        Crudum = [ ];
      };
      auditScript = ./tools/syscall-audit.sh;

      buildExsecutorGuard =
        { pname
        , version
        , src
        , sources
        , potestates ? [ "Christus" "ambitus" ]
        , installCheck ? ""
        , meta ? { }
        }:
        let
          unknown = builtins.filter (a: !(builtins.elem a guardAtoms)) potestates;
          empty = builtins.filter (a: a != "Christus" && a != "rete" && guardTable.${a} == [ ])
            (builtins.filter (a: builtins.elem a guardAtoms) potestates);
          dropped = builtins.filter (a: a != "Christus") potestates;
          reduced = a:
            let rest = builtins.filter (b: b != a) potestates;
            in if rest == [ ] then [ "Christus" ] else rest;
          numbers = nixpkgsLib.sort builtins.lessThan (nixpkgsLib.unique
            (guardCore ++ [ guardCoreAbortWrite ]
              ++ builtins.concatMap (a: guardTable.${a}) potestates));
          syscalls = map (n: guardSyscallName.${toString n}) numbers;
          csv = nixpkgsLib.concatStringsSep "," potestates;
          checked =
            if potestates == [ ] then
              throw "buildExsecutorGuard ${pname}: potestates is empty; name the atoms the program derives (at least Christus)"
            else if unknown != [ ] then
              throw "buildExsecutorGuard ${pname}: not one of spec §4.6's eleven atom spellings: ${toString unknown}"
            else if nixpkgsLib.unique potestates != potestates then
              throw "buildExsecutorGuard ${pname}: potestates lists an atom twice"
            else if builtins.elem "rete" potestates then
              throw "buildExsecutorGuard ${pname}: 'rete' admits the socket family wholesale in tools/syscall-audit.sh, so no closed SystemCallFilter can be derived for it, and a guard with a socket is not a guard (spec §9.3). Use buildExsecutorProgram."
            else if empty != [ ] then
              throw "buildExsecutorGuard ${pname}: ${toString empty} admit(s) no syscall in tools/syscall-audit.sh's table today, so the minimality check could never pass for it and nothing would measure it. Drop it."
            else true;
        in
        assert checked;
        (buildExsecutorProgram { inherit pname version src sources meta; }).overrideAttrs (old: {
          nativeBuildInputs = old.nativeBuildInputs ++ [ pkgs.python3 pkgs.binutils-unwrapped ];
          # The bytes fasmg wrote are the bytes that ship: no strip, no
          # patchelf (fasmg's ELF has no section table for either to read).
          dontStrip = true;
          dontPatchELF = true;
          allowedReferences = [ ];
          postBuild = ''
            guard=./${nixpkgsLib.escapeShellArg pname}
            audit() { bash ${auditScript} "$@"; }

            echo "== guard: audit table vs flake.nix's transcription =="
            python3 - ${auditScript} ${nixpkgsLib.escapeShellArg (builtins.toJSON { core = guardCore; table = guardTable; })} <<'PYEOF'
            import ast, json, re, sys
            text = open(sys.argv[1], encoding='utf-8').read()
            want = json.loads(sys.argv[2])
            def grab(name):
                m = re.search(r'^' + name + r' = (\{[^\n]*\})$', text, re.M) or \
                    re.search(r'^' + name + r' = (\{.*?^\})', text, re.S | re.M)
                if not m:
                    sys.exit('guard: %s not found in the audit script' % name)
                body = re.sub(r'#[^\n]*', "", m.group(1))
                return ast.literal_eval(body)
            core = grab('POTESTATES_CORE')
            table = grab('POTESTATES_TABLE')
            bad = []
            if sorted(core) != sorted(want['core']):
                bad.append('core: script %s, flake %s' % (sorted(core), want['core']))
            for atom in sorted((set(table) | set(want['table'])) - {'rete'}):
                s = sorted(table.get(atom, {'missing': 0}))
                f = sorted(want['table'].get(atom, ['missing']))
                if s != f:
                    bad.append('%s: script %s, flake %s' % (atom, s, f))
            if bad:
                print('FAIL: guardTable has drifted from tools/syscall-audit.sh:')
                for b in bad:
                    print('  ' + b)
                sys.exit(1)
            print('ok: %d atoms and the core row agree' % (len(table) - 1))
            PYEOF

            echo "== guard: audit --potestates ${csv} (must PASS) =="
            audit --potestates ${nixpkgsLib.escapeShellArg csv} "$guard" | tee guard-audit.txt
            sites=$(grep -cE '^0x[0-9a-f]+ +[0-9]+ ' guard-audit.txt || true)
            if [ "$sites" -lt 1 ]; then
              echo "FAIL: the audit passed with no syscall site in its table -- it saw nothing" >&2
              exit 1
            fi
            echo "ok: $sites syscall site(s) audited"

            ${nixpkgsLib.concatMapStrings (a: let r = nixpkgsLib.concatStringsSep "," (reduced a); in ''
              echo "== guard: audit --potestates ${r} (${a} dropped; must FAIL) =="
              rc=0
              audit --potestates ${nixpkgsLib.escapeShellArg r} "$guard" > guard-minus.txt || rc=$?
              if [ "$rc" -ne 1 ] || ! grep -q '^AUDIT: FAIL' guard-minus.txt; then
                cat guard-minus.txt
                echo "FAIL: dropping '${a}' gave exit $rc, not a refusal (1). Either ${a} is not needed by this binary -- declare less -- or the audit saw nothing." >&2
                exit 1
              fi
              echo "ok: refused without ${a}"
            '') dropped}
          '';
          postInstall = ''
            install -Dm0644 guard-audit.txt "$out/share/exsecutor-guard/${pname}.audit"
          '';
          doInstallCheck = installCheck != "";
          installCheckPhase = ''
            runHook preInstallCheck
            guard="$out/bin/${pname}"
            ${installCheck}
            runHook postInstallCheck
          '';
          passthru = (old.passthru or { }) // {
            potestates = potestates; syscalls;
            # The allow-list line for a systemd unit (docs/design/guards.md):
            # the audited set plus execve, which the launcher needs because
            # the filter is installed before it execs the binary. systemd adds
            # its own @default set to any allow-list regardless; pair this
            # with SystemCallArchitectures = "native".
            systemCallFilter = syscalls ++ [ "execve" ];
          };
        });

      # examples/custos/filtrum.exsc: the DCF datagram gate as a process
      # holding only `ambitus` (examples/custos/README.md). The first guard.
      # Unit order is proba_c.sh's: entry 23's fixture, its certified codec,
      # the gate, the process.
      custosFiltrumPkg = buildExsecutorGuard {
        pname = "custos-filtrum";
        version = "0.1.0";
        src = nixpkgsLib.fileset.toSource {
          root = ./.;
          fileset = nixpkgsLib.fileset.unions [
            ./tests/conformance/entry23_demodframe_golden_vectors.exsc
            ./tests/conformance/entry23/codex.exsc
            ./examples/custos/custos.exsc
            ./examples/custos/filtrum.exsc
          ];
        };
        sources = [
          "tests/conformance/entry23_demodframe_golden_vectors.exsc"
          "tests/conformance/entry23/codex.exsc"
          "examples/custos/custos.exsc"
          "examples/custos/filtrum.exsc"
        ];
        potestates = [ "Christus" "ambitus" ];
        # proba_c.sh's two runtime checks, on the installed binary: a filler
        # frame (0), a filler SuperPack (0), a bad-CRC frame (3), a 200-byte
        # record (6); then a record cut off mid-way exits 2 with no verdict.
        installCheck = ''
          hx() { printf '%s' "$1" | sed 's/../\\x&/g'; }
          { printf '\x11'; printf "$(hx d310000000000000000000000000005b80)"
            printf '\x20'; printf "$(hx d315100000000000000000000000000010000000000000000000000000005b75)"
            printf '\x11'; printf "$(hx d310000000000000000000000000005b81)"
            printf '\xc8'; head -c 200 /dev/zero; } > in.bin
          got="$("$guard" < in.bin | od -An -tu1 | tr -s ' ' | sed 's/^ //')"
          if [ "$got" != "0 0 3 6" ]; then
            echo "FAIL: verdicts '$got', want '0 0 3 6'" >&2
            exit 1
          fi
          echo "ok: verdicts $got"
          rc=0
          printf '\x11\xd3\x10' | "$guard" > trunc.out || rc=$?
          if [ "$rc" -ne 2 ] || [ -s trunc.out ]; then
            echo "FAIL: truncated record gave exit $rc" >&2
            exit 1
          fi
          echo "ok: truncated record exits 2 with no verdict"
        '';
        meta = {
          description = "custos as a process: the DCF datagram gate on stdin/stdout, freestanding, syscall surface audited to read/write/exit_group at build time";
          license = nixpkgsLib.licenses.gpl3Plus;
          platforms = [ system ];
          mainProgram = "custos-filtrum";
        };
      };

      # ----------------------------------------------------------------------
      # Fixtures shared by the checks below.
      smokeAsmSrc = pkgs.writeText "exsecutor-smoke.asm" ''
        include 'format/format.inc'

        format ELF64 executable 3
        entry start

        segment readable executable
          start:
            mov eax,1
            mov edi,1
            lea rsi,[msg]
            mov edx,msg.len
            syscall
            mov eax,60
            xor edi,edi
            syscall

        segment readable writeable
          msg db 'exsecutor: fasmg toolchain live',10
          .len = $ - msg
      '';

      buildExsecutorPackageSmokeSrc = pkgs.writeTextDir "smoke-pkg.asm" ''
        include 'format/format.inc'

        format ELF64 executable 3
        entry start

        segment readable executable
          start:
            mov eax,1
            mov edi,1
            lea rsi,[msg]
            mov edx,msg.len
            syscall
            mov eax,60
            xor edi,edi
            syscall

        segment readable writeable
          msg db 'exsecutor: buildExsecutorPackage smoke',10
          .len = $ - msg
      '';

      buildExsecutorPackageSmokePkg = buildExsecutorPackage {
        pname = "exsecutor-build-lib-smoke";
        version = "0.0.0";
        src = buildExsecutorPackageSmokeSrc;
        main = "smoke-pkg.asm";
      };

      # Recorded in vendor/fasmg-x86/PROVENANCE.md:
      #   find vendor/fasmg-x86 -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum
      # -> 9e17fab0e357c097d1b48969c50dc629fae5e3a0b2658151546c17b0ae90ea47
      #
      # Verified by hand outside Nix (2026-09-09) that this reproduces --
      # UNDER THE INVOKING SHELL'S AMBIENT LOCALE. It does not reproduce
      # under `LC_ALL=C`: `sort`'s collation order for these filenames
      # (`LICENSE.txt` vs lowercase names; `avx512.inc` vs
      # `avx512_ifma.inc`-style names with underscores) depends on locale,
      # so the byte order `sha256sum` hashes over is not locale-independent.
      # Under `LC_ALL=C` -- which is what a Nix build sandbox uses regardless
      # (stdenv sets it, precisely for reproducibility, and the sandbox
      # normally has no other locale data available to fall back to) -- the
      # identical recipe instead produces:
      #   3a21ac587fdb291667977aa3a2ccfb94257c39ccabf075b685086718c3b44b66
      # Both figures are measured, not assumed -- reproduced independently,
      # interactively and inside this flake's own sandboxed check.
      #
      # This flake does not own PROVENANCE.md and does not edit its recorded
      # value. But it also will not pull in a locale-data package just to
      # reproduce a result that depends on ambient locale -- that is exactly
      # the kind of dependency spec §9.3 rules out ("byte-identical output
      # ... across ... locales"). So this check verifies the LC_ALL=C figure,
      # pins LC_ALL=C explicitly rather than relying on the sandbox default,
      # and reports both numbers on every run so the discrepancy stays
      # visible instead of silently going stale in either direction. Report
      # to whoever owns vendor/fasmg-x86/PROVENANCE.md: its recorded command
      # is locale-sensitive and its own recipe likely wants `LC_ALL=C` added.
      vendorIntegrityProvenanceDigest = "9e17fab0e357c097d1b48969c50dc629fae5e3a0b2658151546c17b0ae90ea47";
      vendorIntegrityExpectedDigest = "3a21ac587fdb291667977aa3a2ccfb94257c39ccabf075b685086718c3b44b66"; # LC_ALL=C

      # vendor/hydramesh-wire: the DCF DeModFrame spec plus its 246-vector
      # golden certificate (ADR 0011). Reference DATA, not code -- nothing here
      # links into exsc, and the files keep their own LGPL-3.0-only identifier.
      # Same digest discipline as fasmg-x86 above: PROVENANCE.md excluded,
      # LC_ALL=C pinned, because a digest that moves with the developer's LANG
      # is not an integrity check.
      wireVendorDigest = "770382f1f32b672fdee15a0d54d7231ba38729dd01c5494ec75c29f39a62d5e5"; # LC_ALL=C

      # vendor/hydramodem-tx: three WAVs rendered by HydraModem's own reference
      # transmitter (frame_tx, reference DSP, default profile) for the three
      # frames vendor/hydramodem-tx/PROVENANCE.md names, symbola_basis.bin,
      # the symbol streams of 137 further renders (the modem design's D9
      # basis) reduced by the rule PROVENANCE.md prints, and profiles/, the
      # M4 renders of the same three frames under the aux-cable-cli, 4-FSK,
      # 8-FSK and 125-baud profiles (PROVENANCE.md's "Profiles (M4)"
      # section). Program OUTPUT vendored as a test certificate, not code --
      # nothing here links into exsc, and the files keep their upstream
      # LGPL-3.0-only identifier. Same digest discipline as fasmg-x86 and
      # hydramesh-wire above: PROVENANCE.md excluded, LC_ALL=C pinned.
      modemVendorDigest = "f3d58691816242e1e0de86d60ef2defb7a323a6c85551c12a2e3f96f721c6ac2"; # LC_ALL=C

      # vendor/hydramodem-rx: seventy impaired WAVs made from the three above
      # (white noise, sample-clock offsets, carrier-frequency offsets) and
      # verdicta.tsv, HydraModem's own frame_rx verdict on each --
      # vendor/hydramodem-rx/PROVENANCE.md has the generator verbatim, the
      # integers every vector is a function of, and the per-file digests. The
      # OTHER kind of evidence from hydramodem-tx: that tree is what the
      # reference produces, this one is what it judges (ADR 0014 decision 2).
      # Program output vendored as a test certificate, not code; nothing here
      # links into exsc and the files keep upstream's LGPL-3.0-only
      # identifier. Same digest discipline as the three above: PROVENANCE.md
      # excluded, LC_ALL=C pinned.
      rxVendorDigest = "4d8769c2a544057600d7271cfc75bac58dfe2801d97a9486eb6dbcddcc9ca05e"; # LC_ALL=C

      # vendor/hydramodem-melos: the MUSICAL (melody-profile) transmitter's
      # reference output -- two WAVs and the 137-word symbol basis, rendered by
      # Punctim's hydramodem at 5c6a4e1 (PROVENANCE.md there has the recipe).
      # Certifies examples/hydramodem/melos*.exsc (tests/programs/melos_*/).
      # A separate tree and digest from hydramodem-tx: a different profile,
      # re-vendored for different reasons. Same discipline: PROVENANCE.md
      # excluded, LC_ALL=C pinned.
      melosVendorDigest = "106744814f7cc21f7e331ca2e5473d42da001e0131d9a7c2871b3a9c7deefd34"; # LC_ALL=C
      # vendor/hydramodem-bicinium: the bass voice and the duet (two frames, one
      # burst) -- Punctim hydramodem at 3aeff9d. Certifies bassus*/bicinium*.exsc.
      biciniumVendorDigest = "4f729256777d326c6d00e93036304738013223efffd0f2455962d9db31071e72"; # LC_ALL=C
      # vendor/hydramodem-auditus: impaired melody/duet WAVs (impair.py, stdlib) and
      # the reference receiver's verdicts. Certifies auditus*.exsc.
      auditusVendorDigest = "e80367754244ffc3b70bdd886e46b3c17d992cd3ae94d07f58bcd4e2f1fcb3e9"; # LC_ALL=C

      # vendor/streamdb-v3: a 24-document StreamDB v3 container written by the
      # real upstream C writer, three mechanically-corrupted copies of it, the
      # 24 raw document payloads, and expectation.json -- a machine-readable
      # manifest of what the N64-embedded reference reader (Kiln's reader)
      # says about all of it. Vendored as a certificate for a StreamDB v3
      # reader written in Exsecutor, which does not exist yet -- see
      # vendor/streamdb-v3/PROVENANCE.md, including why the container itself
      # is not byte-reproducible (the writer mints UUIDs from /dev/urandom)
      # and is therefore generated once and frozen rather than rebuilt at
      # test time. Program output vendored as test data, not code; nothing
      # here links into exsc and the files keep the C edition's own
      # LGPL-2.1-or-later identifier (PROVENANCE.md's licensing section --
      # the upstream repo's one root LICENSE file is LGPLv3 text, but that
      # governs the Rust edition; the C edition that produced these bytes is
      # LGPL-2.1-or-later by its own file headers and the upstream README).
      # Same digest discipline as the four above: PROVENANCE.md excluded,
      # LC_ALL=C pinned.
      streamdbVendorDigest = "1a07a7a4dba9ff71e9f71b66bf3e5e2125ee21e7a6fd5a25250fbb6d20ff8934"; # LC_ALL=C

      # ----------------------------------------------------------------------
      # Multi-system downstream support (issue #28, docs/design/nix-downstream.md).
      #
      # exsc itself is freestanding x86_64-linux assembly (spec §18.2, ADR 0002).
      # On aarch64-linux and riscv64-linux, packages.<system>.exsc wraps the
      # audited x86_64-linux binary under qemu-user (qemu-x86_64), so downstream
      # flakes can emit portable C11 from .exsc at Nix build time instead of
      # committing generated C. Hand-enumerated (no flake-utils input).
      defaultHospesFor = targetSystem:
        if targetSystem == "riscv64-linux" then "riscv64-linux"
        else if targetSystem == "aarch64-linux" then "aarch64-linux"
        else "x86_64-linux";

      mkEmulatedExsc = targetSystem:
        let
          targetPkgs = import nixpkgs { system = targetSystem; };
        in
        targetPkgs.writeShellScriptBin "exsc" ''
          exec ${targetPkgs.qemu-user}/bin/qemu-x86_64 ${exscPkg}/bin/exsc "$@"
        '';

      exscFor = targetSystem:
        if targetSystem == system then exscPkg else mkEmulatedExsc targetSystem;

      # Native C11 bootstrapped compiler (ADR 0028, Issue #27). Built natively
      # on x86_64-linux, aarch64-linux, and riscv64-linux with stdenv.cc and
      # zero qemu-user. On x86_64-linux this is exposed as packages.exsc-c11
      # (and alias packages.exsc-bootstrap), keeping packages.exsc strictly on
      # its single-tool [ fasmg ] closure. On aarch64-linux and riscv64-linux
      # this IS packages.exsc and packages.default.
      mkBootstrapExsc = targetSystem:
        let
          targetPkgs = import nixpkgs { system = targetSystem; };
        in
        targetPkgs.stdenv.mkDerivation {
          pname = "exsc-c11";
          version = "0.0.0-unreleased";
          src = ./compiler/bootstrap;
          dontConfigure = true;
          buildPhase = ''
            runHook preBuild
            $CC -std=c11 -O2 -Wall -Wextra -Werror \
              exsc_bootstrap.c exsc_host.c -o exsc
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            install -Dm0755 exsc "$out/bin/exsc"
            ln -s exsc "$out/bin/exsc-bootstrap"
            runHook postInstall
          '';
          meta = {
            description = "Self-hosted Exsecutor -> C11 bootstrap compiler (native C11 build)";
            license = nixpkgsLib.licenses.gpl3Plus;
            mainProgram = "exsc";
            platforms = [ "x86_64-linux" "aarch64-linux" "riscv64-linux" ];
          };
        };

      # Native smoke + fixed-point check for mkBootstrapExsc on targetSystem:
      # verifies that exsc --emitte c self-compiles compiler/bootstrap/exsc_self.exsc
      # byte-identically to compiler/bootstrap/exsc_bootstrap.c and compiles real
      # Exsecutor programs to working native binaries on the host architecture.
      mkBootstrapSmokeCheck = targetSystem:
        let
          targetPkgs = import nixpkgs { system = targetSystem; };
          bootstrapExsc = mkBootstrapExsc targetSystem;
          hospes = defaultHospesFor targetSystem;
        in
        targetPkgs.stdenv.mkDerivation {
          name = "check-exsc-c11-smoke-${targetSystem}";
          src = self;
          nativeBuildInputs = [ bootstrapExsc targetPkgs.diffutils ];
          dontConfigure = true;
          buildPhase = ''
            runHook preBuild
            exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c \
              compiler/bootstrap/exsc_self.exsc -o reemitted_self.c
            cmp compiler/bootstrap/exsc_bootstrap.c reemitted_self.c

            exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c \
              examples/saluta.exsc examples/imprime.exsc examples/initium.exsc -o saluta.c
            $CC -std=c11 -O2 -Wall -Wextra -Werror saluta.c tests/c/exsrt_shim.c -o saluta
            ./saluta > saluta.out
            cmp saluta.out examples/saluta.expected

            exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c \
              tests/programs/mutabilis/mutabilis.exsc -o mutabilis.c
            $CC -std=c11 -O2 -Wall -Wextra -Werror mutabilis.c tests/c/exsrt_shim.c -o mutabilis
            test "$(./mutabilis)" = "ABCDMWZ"
            runHook postBuild
          '';
          installPhase = ''
            runHook preInstall
            mkdir -p "$out"
            echo "exsc-c11 smoke ok (${targetSystem})" > "$out/receipt"
            runHook postInstall
          '';
        };

      # exsc as it runs on the build platform: the native audited binary on
      # x86_64-linux (always, as system is pinned there), or the qemu-user
      # wrapper if the build platform were ever something else.
      buildPlatformExsc = exscFor system;

      # Cross support: the default --hospes for a caller-supplied pkgs, from
      # the platform its stdenv compiles for. riscv64 -> riscv64-linux; the
      # 32-bit big-endian MIPS rows -> mips64-none-o64; everything else
      # 64-bit (x86_64, aarch64, ...) -> x86_64-linux, the same choice
      # defaultHospesFor makes for aarch64-linux.
      hospesForPkgs = p:
        let hp = p.stdenv.hostPlatform; in
        if hp.isRiscV64 then "riscv64-linux"
        else if hp.isAarch64 then "aarch64-linux"
        else if hp.isMips && hp.isBigEndian && hp.is32bit then "mips64-none-o64"
        else "x86_64-linux";

      mkLibFor = targetSystem:
        let
          targetPkgs = import nixpkgs { system = targetSystem; };
          targetExsc = exscFor targetSystem;
          defaultHospes = defaultHospesFor targetSystem;

          emitExsecutorC =
            { pname
            , version ? "0.0.0"
            , src
            , sources
            , pkgs ? null
            , hospes ? (if pkgs == null then defaultHospes else hospesForPkgs pkgs)
            , meta ? { }
            }:
            (if pkgs == null then targetPkgs else pkgs).stdenvNoCC.mkDerivation {
              inherit pname version src meta;
              nativeBuildInputs = [ (if pkgs == null then targetExsc else buildPlatformExsc) ];
              dontConfigure = true;
              buildPhase = ''
                runHook preBuild
                exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c                   ${nixpkgsLib.escapeShellArgs sources}                   -o ${nixpkgsLib.escapeShellArg pname}.c
                runHook postBuild
              '';
              installPhase = ''
                runHook preInstall
                install -Dm0644 ${nixpkgsLib.escapeShellArg pname}.c "$out/${pname}.c"
                if [ -f ${nixpkgsLib.escapeShellArg pname}.h ]; then
                  install -Dm0644 ${nixpkgsLib.escapeShellArg pname}.h "$out/${pname}.h"
                fi
                runHook postInstall
              '';
            };

          buildExsecutorCProgramFor =
            { pname
            , version
            , src
            , sources
            , host
            , pkgs ? null
            , hospes ? (if pkgs == null then defaultHospes else hospesForPkgs pkgs)
            , buildInputs ? [ ]
            , cflags ? [ ]
            , ldflags ? [ ]
            , postInstall ? ""
            , meta ? { }
            }:
            let
              hostSources = if builtins.isList host then host else [ host ];
            in
            (if pkgs == null then targetPkgs else pkgs).stdenv.mkDerivation {
              inherit pname version src buildInputs meta postInstall;
              nativeBuildInputs = [ (if pkgs == null then targetExsc else buildPlatformExsc) ];
              dontConfigure = true;
              buildPhase = ''
                runHook preBuild
                exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c                   ${nixpkgsLib.escapeShellArgs sources}                   -o ${nixpkgsLib.escapeShellArg pname}.c
                $CC -std=c11 -O2 -ffp-contract=off -fno-fast-math                   ${nixpkgsLib.escapeShellArgs cflags}                   ${nixpkgsLib.escapeShellArg pname}.c ${nixpkgsLib.escapeShellArgs hostSources}                   ${nixpkgsLib.escapeShellArgs ldflags}                   -o ${nixpkgsLib.escapeShellArg pname}
                runHook postBuild
              '';
              installPhase = ''
                runHook preInstall
                install -Dm0755 ${nixpkgsLib.escapeShellArg pname} "$out/bin/${pname}"
                install -Dm0644 ${nixpkgsLib.escapeShellArg pname}.c "$out/share/${pname}/${pname}.c"
                runHook postInstall
              '';
            };

          checkGeneratedC =
            { name ? "check-generated-c"
            , src
            , sources
            , committed
            , hospes ? defaultHospes
            }:
            targetPkgs.runCommand name {
              inherit src;
              nativeBuildInputs = [ targetExsc targetPkgs.diffutils ];
            } ''
              cp -r "$src"/. .
              chmod -R u+w .
              exsc aedifica --hospes ${nixpkgsLib.escapeShellArg hospes} --emitte c                 ${nixpkgsLib.escapeShellArgs sources}                 -o reemitted.c
              diff -u ${nixpkgsLib.escapeShellArg committed} reemitted.c
              mkdir -p "$out"
              echo ok > "$out/receipt"
            '';
        in
        {
          inherit emitExsecutorC checkGeneratedC;
          buildExsecutorCProgram = buildExsecutorCProgramFor;
        } // nixpkgsLib.optionalAttrs (targetSystem == system) {
          inherit buildExsecutorPackage buildExsecutorProgram buildExsecutorGuard somniumCArgs;
        };

      x86Lib = mkLibFor system;
    in
    {
      packages = {
        ${system} = rec {
          inherit fasmg-x86;
          fasmg = fasmgPkg;
          exsc = exscPkg;
          exsc-c11 = mkBootstrapExsc system;
          exsc-bootstrap = exsc-c11;
          somnium = somniumPkg;
          somnium-c = somniumCPkg;
          cryptographia-c = cryptographiaCPkg;
          custos-filtrum = custosFiltrumPkg;
          default = if compilerExists then exscPkg else fasmg-x86;
        };
        aarch64-linux = rec {
          exsc-c11 = mkBootstrapExsc "aarch64-linux";
          exsc-bootstrap = exsc-c11;
          exsc-emulated = mkEmulatedExsc "aarch64-linux";
          exsc = exsc-c11;
          default = exsc;
        };
        riscv64-linux = rec {
          exsc-c11 = mkBootstrapExsc "riscv64-linux";
          exsc-bootstrap = exsc-c11;
          exsc-emulated = mkEmulatedExsc "riscv64-linux";
          exsc = exsc-c11;
          default = exsc;
        };
      };

      lib = {
        inherit buildExsecutorPackage buildExsecutorProgram buildExsecutorCProgram buildExsecutorGuard somniumCArgs;
        inherit (x86Lib) emitExsecutorC checkGeneratedC;
        forSystem = mkLibFor;
        x86_64-linux = x86Lib;
        aarch64-linux = mkLibFor "aarch64-linux";
        riscv64-linux = mkLibFor "riscv64-linux";
      };

      devShells.${system}.default = pkgs.mkShell {
        packages = [
          pkgs.fasmg
          pkgs.python3 # verification-only: design probes (spec §18), never on the build closure
          pkgs.binutils # verification-only: readelf/objdump, needed by `make audit`
          # verification-only: the C backend's differential test compiles
          # emitted C with both, at -O0 and -O2 (docs/design/c-backend.md D6).
          # exsc never invokes a C compiler (spec §12: execve is on no
          # allowlist) and neither is on any package's build closure -- the
          # assertion beside exscPkg below is what keeps that true.
          pkgs.gcc
          pkgs.clang
          # verification-only, as gcc/clang/python3/binutils above are: the CROSS
          # phase (spec 14 entry 25, ADR 0015) cross-compiles the mips64-none-o64
          # unit with the clang already here and RUNS it big-endian under
          # emulation. `lld` because there is no MIPS `ld` in this closure, and
          # `qemu-user` for `qemu-mipsn32`. Both are in the binary cache, which is
          # why this phase costs a download rather than an hour of building a
          # cross GCC -- nixpkgs' pkgsCross MIPS toolchain is NOT cached, and ADR
          # 0015 decision 4 chose against it on exactly that ground. exsc still
          # never invokes a compiler, a linker or an emulator: spec 12 puts execve
          # on no allowlist, and these are the harness's, not the compiler's.
          pkgs.lld
          pkgs.qemu-user
          pkgs.gnumake
          pkgs.file
          # verification-only: the README gate. `trvthnvke verify --fail` is
          # what hooks/pre-commit runs and what `checks.readme` below runs in
          # the sandbox; `trvthnvke-mcp` is the agent server .mcp.json starts.
          trvthnvke.packages.${system}.default
        ];
        shellHook = ''
          REPO_ROOT="$(git rev-parse --show-toplevel 2>/dev/null || pwd)"
          export INCLUDE="$REPO_ROOT/vendor/fasmg-x86"
          FASMG_BANNER="$(fasmg 2>&1 | head -n1)"
          echo "exsecutor devShell -- $FASMG_BANNER"
          echo "INCLUDE=$INCLUDE"
        '';
      };

      checks = {
        ${system} = {
        # The README gate as a Nix check, equivalent to `trvthnvke verify
        # --fail` (TrvthNvke's own consumer template, adapted to this flake's
        # one-system layout). The policy's command allowlist runs only `grep`
        # and `wc`, which runCommand's stdenv provides; the lock must match
        # the policy or this fails, exactly as the hook and CI do.
        readme = pkgs.runCommand "check-trvthnvke-readme" {
          nativeBuildInputs = [ trvthnvke.packages.${system}.default ];
          src = self;
        } ''
          cp -r "$src"/. .
          chmod -R u+w .
          trvthnvke verify --fail
          mkdir -p "$out"
          echo ok > "$out/receipt"
        '';

        # Assembles the verified smoke fixture inside a sandboxed derivation
        # (store INCLUDE path, no network, no ambient state) and checks that
        # the toolchain is actually live: it runs, exits 0, produces the
        # expected output, and the binary is genuinely freestanding (no
        # dynamic section, no PT_INTERP).
        smoke = pkgs.stdenvNoCC.mkDerivation {
          name = "check-fasmg-toolchain-smoke";
          nativeBuildInputs = [ fasmgPkg pkgs.binutils pkgs.coreutils ];
          INCLUDE = "${fasmg-x86}";
          dontUnpack = true;
          buildCommand = ''
            set -e
            cp ${smokeAsmSrc} smoke.asm
            fasmg smoke.asm smoke
            chmod +x smoke

            echo "== size =="
            stat -c '%s bytes' smoke

            echo "== run =="
            set +e
            smoke_stdout="$(./smoke)"
            smoke_exit=$?
            set -e
            if [ "$smoke_exit" -ne 0 ]; then
              echo "FAIL: smoke binary exited $smoke_exit, expected 0" >&2
              exit 1
            fi
            if [ "$smoke_stdout" != "exsecutor: fasmg toolchain live" ]; then
              echo "FAIL: unexpected stdout: $smoke_stdout" >&2
              exit 1
            fi
            echo "stdout ok: $smoke_stdout"

            echo "== readelf -d (expect: no dynamic section) =="
            dyn="$(readelf -d ./smoke 2>&1)"
            echo "$dyn"
            case "$dyn" in
              *"There is no dynamic section"*) ;;
              *) echo "FAIL: expected no dynamic section" >&2; exit 1 ;;
            esac

            echo "== readelf -l (expect: no PT_INTERP -- no dynamic linker) =="
            phdrs="$(readelf -l ./smoke 2>&1)"
            echo "$phdrs"
            case "$phdrs" in
              *INTERP*) echo "FAIL: PT_INTERP present -- not freestanding" >&2; exit 1 ;;
              *) ;;
            esac

            mkdir -p "$out"
            cp smoke "$out"/smoke
            echo pass > "$out"/PASS
          '';
        };

        # Cross support: lib.buildExsecutorCProgram with pkgs =
        # pkgsCross.riscv64, built on this x86_64-linux builder. exsc must be
        # the native audited binary (no qemu anywhere in the closure), the
        # default --hospes must be riscv64-linux, the emitted C must equal the
        # native build's, and the result must be a RISC-V ELF that exits 42
        # (run under qemu-riscv64 only to execute it; exsc itself is native).
        cross-riscv64-c =
          let
            crossPkgs = pkgs.pkgsCross.riscv64;
            crossArgs = {
              pname = "arithmetica";
              version = "0";
              src = self;
              sources = [ "tests/programs/arithmetica/arithmetica.exsc" ];
              host = "tests/c/exsrt_shim.c";
            };
            crossProg = buildExsecutorCProgram (crossArgs // { pkgs = crossPkgs; });
            nativeProg = buildExsecutorCProgram crossArgs;
            crossC = x86Lib.emitExsecutorC {
              pname = "arithmetica";
              src = self;
              sources = [ "tests/programs/arithmetica/arithmetica.exsc" ];
              pkgs = crossPkgs;
            };
          in
          pkgs.runCommand "check-cross-riscv64-c" {
            nativeBuildInputs = [ pkgs.binutils pkgs.qemu-user ];
          } ''
            hdr="$(readelf -h ${crossProg}/bin/arithmetica)"
            echo "$hdr" | grep -E 'Class|Machine'
            echo "$hdr" | grep -q 'Machine:.*RISC-V' || { echo "FAIL: not a RISC-V ELF" >&2; exit 1; }
            grep -q -- '--hospes riscv64-linux' ${crossProg.drvPath} || { echo "FAIL: default hospes is not riscv64-linux" >&2; exit 1; }
            if grep -q qemu ${crossProg.drvPath} ${crossC.drvPath}; then echo "FAIL: cross derivation references qemu" >&2; exit 1; fi
            grep -q '${exscPkg}' ${crossProg.drvPath} || { echo "FAIL: cross derivation does not use the native exsc" >&2; exit 1; }
            cmp ${crossProg}/share/arithmetica/arithmetica.c ${nativeProg}/share/arithmetica/arithmetica.c
            cmp ${crossC}/arithmetica.c ${nativeProg}/share/arithmetica/arithmetica.c
            set +e
            qemu-riscv64 -L ${crossPkgs.glibc} ${crossProg}/bin/arithmetica
            rc=$?
            set -e
            echo "qemu-riscv64 exit=$rc"
            [ "$rc" = 42 ] || { echo "FAIL: expected exit 42" >&2; exit 1; }
            mkdir -p "$out"
            echo ok > "$out/receipt"
          '';

        # Exercises lib.buildExsecutorPackage end to end (not just "does it
        # evaluate"): builds a trivial fasmg package through it and runs the
        # result, inside the sandbox, no network.
        buildExsecutorPackage-smoke = pkgs.stdenvNoCC.mkDerivation {
          name = "check-buildExsecutorPackage-smoke";
          nativeBuildInputs = [ pkgs.coreutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            smoke_stdout="$(${buildExsecutorPackageSmokePkg}/bin/exsecutor-build-lib-smoke)"
            echo "$smoke_stdout"
            if [ "$smoke_stdout" != "exsecutor: buildExsecutorPackage smoke" ]; then
              echo "FAIL: unexpected output from buildExsecutorPackage-built binary" >&2
              exit 1
            fi
            mkdir -p "$out"
            echo pass > "$out"/PASS
          '';
        };

        # Verifies the vendored tree still hashes to a known value, using
        # PROVENANCE.md's own recipe (find | sort | xargs sha256sum |
        # sha256sum), staged at the same relative path ("vendor/fasmg-x86")
        # the recorded command used, since the recipe is path-prefix-
        # sensitive by construction.
        #
        # The digest asserted here is the LC_ALL=C figure, not the one
        # written in PROVENANCE.md -- measured to differ from it because
        # `sort`'s collation is locale-dependent for these filenames. See the
        # long comment on vendorIntegrityExpectedDigest above for the
        # measurement and why this check pins LC_ALL=C rather than chasing
        # PROVENANCE.md's ambient-locale figure. Both numbers are echoed
        # below on every run.
        vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-fasmg-x86-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/fasmg-x86} work/vendor/fasmg-x86
            cd work
            actual="$(find vendor/fasmg-x86 -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "PROVENANCE.md recorded (ambient-locale sort):  ${vendorIntegrityProvenanceDigest}"
            echo "this check asserts (LC_ALL=C sort):            ${vendorIntegrityExpectedDigest}"
            echo "actual (LC_ALL=C, this sandbox):               $actual"
            if [ "$actual" != "${vendorIntegrityExpectedDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/fasmg-x86 content hash (LC_ALL=C) does not match the" >&2
              echo "value this check expects. This flake does not own PROVENANCE.md and" >&2
              echo "does not edit its recorded hash from here -- report the mismatch." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # The unit fixtures and the syscall audit, run hermetically -- the same
        # scripts `make test` and `make audit` invoke, staged into a repo-shaped
        # tree so their own SCRIPT_DIR/.. root resolution works unchanged.
        #
        # These take python3 and binutils as *check* inputs. That does not widen
        # the build closure: `packages.exsc` still builds from fasmg plus the
        # vendored macro package and nothing else. A check is verification, not a
        # shipped artifact, which is exactly the line spec §18.1 draws.
        wire-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramesh-wire-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramesh-wire} work/vendor/hydramesh-wire
            cd work
            actual="$(find vendor/hydramesh-wire -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${wireVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${wireVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramesh-wire content hash does not match." >&2
              echo "These files are copied verbatim from upstream and are never" >&2
              echo "edited here. A mismatch means a local edit or a re-vendor;" >&2
              echo "report it rather than updating this digest to match." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check as wire-vendor-integrity above, for vendor/hydramodem-tx
        # (ADR-adjacent to 0011: the transmitter-output certificate, not the
        # wire-format spec itself). See vendor/hydramodem-tx/PROVENANCE.md.
        modem-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramodem-tx-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-tx} work/vendor/hydramodem-tx
            cd work
            actual="$(find vendor/hydramodem-tx -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${modemVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${modemVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramodem-tx content hash does not match." >&2
              echo "These files are HydraModem reference-transmitter output," >&2
              echo "vendored verbatim and never edited here. A mismatch means" >&2
              echo "a local edit or a re-vendor; report it rather than" >&2
              echo "updating this digest to match." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check again, for vendor/hydramodem-rx (ADR 0014 decision 2: the
        # impaired set and the reference receiver's verdict on each). Its own
        # check and not an extension of modem-vendor-integrity above, because
        # the two trees are re-vendored for different reasons and a single
        # digest over both would not say which moved.
        rx-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramodem-rx-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-rx} work/vendor/hydramodem-rx
            cd work
            actual="$(find vendor/hydramodem-rx -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${rxVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${rxVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramodem-rx content hash does not match." >&2
              echo "These are impaired WAVs derived from HydraModem's own" >&2
              echo "transmitter output by the integer generator printed in" >&2
              echo "PROVENANCE.md, plus the reference receiver's verdict on" >&2
              echo "each. They are never edited here. A mismatch means a local" >&2
              echo "edit or a re-vendor; report it rather than updating this" >&2
              echo "digest to match -- the verdicts are attached to THESE" >&2
              echo "bytes and mean nothing attached to others." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check for vendor/hydramodem-melos (the melody-profile reference
        # output, melosVendorDigest above).
        melos-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramodem-melos-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-melos} work/vendor/hydramodem-melos
            cd work
            actual="$(find vendor/hydramodem-melos -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${melosVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${melosVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramodem-melos content hash does not match." >&2
              echo "These files are HydraModem's melody-profile reference output," >&2
              echo "vendored verbatim and never edited here. A mismatch means a" >&2
              echo "local edit or a re-vendor; report it rather than updating" >&2
              echo "this digest to match." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check for vendor/hydramodem-bicinium (biciniumVendorDigest above).
        bicinium-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramodem-bicinium-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-bicinium} work/vendor/hydramodem-bicinium
            cd work
            actual="$(find vendor/hydramodem-bicinium -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${biciniumVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${biciniumVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramodem-bicinium content hash does not match." >&2
              echo "These files are HydraModem's bass/duet reference output," >&2
              echo "vendored verbatim and never edited here. A mismatch means a" >&2
              echo "local edit or a re-vendor; report it rather than updating" >&2
              echo "this digest to match." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check for vendor/hydramodem-auditus (auditusVendorDigest above).
        auditus-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-hydramodem-auditus-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-auditus} work/vendor/hydramodem-auditus
            cd work
            actual="$(find vendor/hydramodem-auditus -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${auditusVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${auditusVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/hydramodem-auditus content hash does not match." >&2
              echo "These files are impaired inputs and reference verdicts," >&2
              echo "vendored verbatim and never edited here. A mismatch means a" >&2
              echo "local edit or a re-vendor; report it rather than updating" >&2
              echo "this digest to match." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        # Same check again, for vendor/streamdb-v3 (a StreamDB v3 container
        # from the real upstream C writer, its three negative-case copies, the
        # 24 raw payloads, and expectation.json). Program output and this
        # project's own manifest vendored as a test certificate, never
        # edited here; nothing here links into exsc and the container/payload
        # files keep the C edition's LGPL-2.1-or-later identifier (see
        # vendor/streamdb-v3/PROVENANCE.md's licensing section).
        streamdb-vendor-integrity = pkgs.stdenvNoCC.mkDerivation {
          name = "check-vendor-streamdb-v3-integrity";
          nativeBuildInputs = [ pkgs.coreutils pkgs.findutils ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            export LC_ALL=C
            mkdir -p work/vendor
            cp -r --no-preserve=mode -- ${./vendor/streamdb-v3} work/vendor/streamdb-v3
            cd work
            actual="$(find vendor/streamdb-v3 -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"
            echo "expected (LC_ALL=C): ${streamdbVendorDigest}"
            echo "actual   (LC_ALL=C): $actual"
            if [ "$actual" != "${streamdbVendorDigest}" ]; then
              echo "" >&2
              echo "FAIL: vendor/streamdb-v3 content hash does not match." >&2
              echo "This container was written once by the upstream C writer" >&2
              echo "and is never rebuilt or edited here (it is not even" >&2
              echo "byte-reproducible from identical inputs -- see" >&2
              echo "PROVENANCE.md's non-reproducibility section). A mismatch" >&2
              echo "means a local edit or a re-vendor; report it rather than" >&2
              echo "updating this digest to match -- expectation.json's" >&2
              echo "recorded results are attached to THESE bytes and mean" >&2
              echo "nothing attached to others." >&2
              exit 1
            fi
            mkdir -p "$out"
            echo "$actual" > "$out"/digest
          '';
        };

        test = pkgs.stdenvNoCC.mkDerivation {
          name = "check-unit-tests";
          nativeBuildInputs = [
            fasmgPkg pkgs.bash pkgs.python3 pkgs.binutils
            pkgs.coreutils pkgs.gnugrep pkgs.gawk pkgs.diffutils
            # verification-only, as python3 and binutils above are: the C
            # backend's differential phase (docs/design/c-backend.md D6)
            # compiles emitted C under both compilers at -O0 and -O2. A
            # missing one is a phase failure, not a skip, so they are check
            # inputs and not optional.
            pkgs.gcc pkgs.clang
            # verification-only, as gcc/clang/python3/binutils above are: the CROSS
            # phase (spec 14 entry 25, ADR 0015) cross-compiles the mips64-none-o64
            # unit with the clang already here and RUNS it big-endian under
            # emulation. `lld` because there is no MIPS `ld` in this closure, and
            # `qemu-user` for `qemu-mipsn32`. Both are in the binary cache, which is
            # why this phase costs a download rather than an hour of building a
            # cross GCC -- nixpkgs' pkgsCross MIPS toolchain is NOT cached, and ADR
            # 0015 decision 4 chose against it on exactly that ground. exsc still
            # never invokes a compiler, a linker or an emulator: spec 12 puts execve
            # on no allowlist, and these are the harness's, not the compiler's.
            pkgs.lld pkgs.qemu-user
          ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            mkdir -p repo/vendor
            cp -r --no-preserve=mode -- ${./tests} repo/tests
            cp -r --no-preserve=mode -- ${./tools} repo/tools
            cp -r --no-preserve=mode -- ${./compiler} repo/compiler
            cp -r --no-preserve=mode -- ${./examples} repo/examples
            cp -r --no-preserve=mode -- ${./vendor/fasmg-x86} repo/vendor/fasmg-x86
            # §14 entry 23's expected stream is built from the vendored
            # certificate (tests/conformance/entry23/expecta.py reads
            # vendor/hydramesh-wire/golden_vectors.json); without it here the
            # cert branch would have nothing to compare against.
            cp -r --no-preserve=mode -- ${./vendor/hydramesh-wire} repo/vendor/hydramesh-wire
            # tests/programs/hydramodem_*/ compare stdout against these
            # reference files (stdout=vendor/hydramodem-tx/<name>); without
            # them here those tests would have nothing to compare against.
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-tx} repo/vendor/hydramodem-tx
            # tests/programs/receptio_vec_*/ read these seventy impaired WAVs
            # on stdin (stdin=vendor/hydramodem-rx/<kind>/<name>.wav); without
            # them here those directories would have nothing to decode.
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-rx} repo/vendor/hydramodem-rx
            # tests/programs/melos_*/, bassus_*/ and bicinium_*/ compare stdout
            # against the musical transmitter's reference renders, and
            # tests/programs/auditus_*/ read those renders and the impaired WAVs
            # on stdin. Every vendor tree a TEST names must be copied here: the
            # sandbox sees only what this list copies, so a tree left off it
            # fails every test that reads it (51 failures in the first CI run,
            # while the full checkout passed locally).
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-melos} repo/vendor/hydramodem-melos
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-bicinium} repo/vendor/hydramodem-bicinium
            cp -r --no-preserve=mode -- ${./vendor/hydramodem-auditus} repo/vendor/hydramodem-auditus
            # tests/programs/streamdb_*/ read these four containers on stdin.
            # This comment said "no Exsecutor StreamDB v3 reader exists yet,
            # so nothing under tests/ reads this tree today" and the tree was
            # staged ahead of one; the reader landed with c-backend.md section
            # 6, and section 6.7 runs it through the C backend too. Four
            # directories x (1 reference build + 4 C builds) read these files
            # every run (see vendor/streamdb-v3/PROVENANCE.md).
            cp -r --no-preserve=mode -- ${./vendor/streamdb-v3} repo/vendor/streamdb-v3
            chmod +x repo/tests/run.sh repo/tools/*.sh
            # The sandbox has no /usr/bin/env, and tests/run.sh invokes the
            # audit as an executable -- so the `#!/usr/bin/env bash` shebang is
            # resolved by the kernel and fails. Rewrite to store paths here
            # rather than changing the scripts, which must stay portable
            # outside Nix.
            patchShebangs repo/tests repo/tools
            cd repo
            bash tests/run.sh
            mkdir -p "$out"
            echo "unit fixtures passed" > "$out"/result
          '';
        };

        # §9.3: "no network access, ever, at any phase" as a checkable property.
        # --self-test asserts the audit PASSES the clean fixture and REJECTS the
        # socket fixture, so the audit is proven to catch what it claims before
        # there is any exsc to point it at.
        audit = pkgs.stdenvNoCC.mkDerivation {
          name = "check-syscall-audit";
          nativeBuildInputs = [
            fasmgPkg pkgs.bash pkgs.python3 pkgs.binutils
            pkgs.coreutils pkgs.gnugrep pkgs.gawk
          ];
          dontUnpack = true;
          buildCommand = ''
            set -e
            mkdir -p repo/vendor
            cp -r --no-preserve=mode -- ${./tests} repo/tests
            cp -r --no-preserve=mode -- ${./tools} repo/tools
            cp -r --no-preserve=mode -- ${./compiler} repo/compiler
            cp -r --no-preserve=mode -- ${./vendor/fasmg-x86} repo/vendor/fasmg-x86
            chmod +x repo/tools/*.sh
            patchShebangs repo/tools   # no /usr/bin/env in the sandbox
            cd repo
            bash tools/syscall-audit.sh --self-test

            # Audit the REAL binary once there is one -- not just the two
            # fixtures. This is where §9.3's "no network access, ever, at any
            # phase" stops being a property of a test and becomes a property
            # of the shipped artifact. `make audit` already switches this way
            # (Makefile:61-66); without this, `nix flake check` would keep
            # self-testing while make audited exsc, and CI would be weaker
            # than the developer's own command.
            #
            # Rendered as a shell flag rather than Nix string concatenation:
            # compilerExists reads false for an untracked file (see the note
            # at compilerSrcPath), so this silently skips until exsc.asm is
            # BOTH present and `git add`-ed. That is the same trap that once
            # let checks.test run 4 of 19 fixtures and still print PASS.
            EXSC_PRESENT=${if compilerExists then "1" else "0"}
            if [ "$EXSC_PRESENT" = 1 ]; then
              echo "auditing the real exsc, not the fixtures"
              # INCLUDE is required: fasmg resolves `include 'format/...'`
              # via it, and unlike tests/run.sh (which exports a default)
              # this invocation is direct. Absolute, because Makefile:14-19
              # records that a relative INCLUDE breaks the moment anything
              # builds from a different cwd.
              export INCLUDE="$PWD/vendor/fasmg-x86"
              "${fasmgPkg}/bin/fasmg" compiler/x86_64/exsc.asm exsc.bin
              bash tools/syscall-audit.sh exsc.bin
            else
              echo "no tracked compiler/x86_64/exsc.asm -- fixtures only"
            fi

            mkdir -p "$out"
            echo "syscall audit self-test passed" > "$out"/result
          '';
        };

        exsc-c11-smoke = mkBootstrapSmokeCheck system;
        };

        aarch64-linux = {
          exsc-c11-smoke = mkBootstrapSmokeCheck "aarch64-linux";
        };

        riscv64-linux = {
          exsc-c11-smoke = mkBootstrapSmokeCheck "riscv64-linux";
        };
      };

      # Re-vendoring helper: refetches the upstream fasmg.l8vn.zip archive,
      # extracts examples/x86/include/**, and diffs it against
      # vendor/fasmg-x86. Needs the network -- that is exactly why this is an
      # `app` (human-invoked, `nix run`) and not a `check` (sandboxed, no
      # network, part of CI). Never overwrites vendor/fasmg-x86 without an
      # explicit --write, and even then never touches PROVENANCE.md -- its
      # hashes and provenance narrative are updated by hand, on purpose (see
      # PROVENANCE.md's own "Re-vendoring" section).
      apps.${system}.vendor-fasmg-x86 =
        let
          script = pkgs.writeShellApplication {
            name = "vendor-fasmg-x86";
            runtimeInputs = [ pkgs.curl pkgs.unzip pkgs.diffutils pkgs.coreutils pkgs.findutils pkgs.git ];
            text = ''
              export LC_ALL=C
              URL="https://flatassembler.net/fasmg.l8vn.zip"
              # PROVENANCE.md's own recorded figure was measured (see flake.nix)
              # to depend on the sorting shell's locale; this script always
              # hashes under LC_ALL=C, so compares against the LC_ALL=C figure,
              # not the one printed in PROVENANCE.md.
              EXPECTED_DIGEST_C_LOCALE="${vendorIntegrityExpectedDigest}"
              PROVENANCE_RECORDED_DIGEST="${vendorIntegrityProvenanceDigest}"
              WRITE=0

              for a in "$@"; do
                case "$a" in
                  --write)
                    WRITE=1
                    ;;
                  -h|--help)
                    echo "usage: vendor-fasmg-x86 [--write]"
                    echo ""
                    echo "Refetches $URL, extracts examples/x86/include/**, and diffs it"
                    echo "against vendor/fasmg-x86. Reports differences; does not write unless"
                    echo "--write is given. Never touches PROVENANCE.md."
                    exit 0
                    ;;
                  *)
                    echo "unknown argument: $a (use --write or --help)" >&2
                    exit 2
                    ;;
                esac
              done

              REPO_ROOT="$(git rev-parse --show-toplevel 2>/dev/null || pwd)"
              VENDOR_DIR="$REPO_ROOT/vendor/fasmg-x86"

              TMP="$(mktemp -d)"
              trap 'rm -rf "$TMP"' EXIT

              echo "fetching $URL ..." >&2
              curl -fsSL "$URL" -o "$TMP/fasmg.zip"
              archive_sha="$(sha256sum "$TMP/fasmg.zip" | cut -d' ' -f1)"
              echo "fetched archive sha256: $archive_sha" >&2

              mkdir -p "$TMP/extracted"
              unzip -q "$TMP/fasmg.zip" -d "$TMP/extracted"

              src_include="$TMP/extracted/examples/x86/include"
              if [ ! -d "$src_include" ]; then
                echo "error: examples/x86/include/ not found in the fetched archive." >&2
                echo "Upstream layout has changed; vendor/fasmg-x86/PROVENANCE.md's 'Path taken' needs review." >&2
                exit 1
              fi

              mkdir -p "$TMP/staged/vendor/fasmg-x86"
              cp -r "$src_include"/. "$TMP/staged/vendor/fasmg-x86"/
              if [ -f "$TMP/extracted/license.txt" ]; then
                cp "$TMP/extracted/license.txt" "$TMP/staged/vendor/fasmg-x86/LICENSE.txt"
              fi
              stage="$TMP/staged/vendor/fasmg-x86"

              new_digest="$(cd "$TMP/staged" && find vendor/fasmg-x86 -type f ! -name PROVENANCE.md | sort | xargs sha256sum | sha256sum | cut -d' ' -f1)"

              echo "" >&2
              echo "== diff: freshly fetched upstream vs $VENDOR_DIR (PROVENANCE.md excluded) ==" >&2
              if diff -rq --exclude=PROVENANCE.md "$VENDOR_DIR" "$stage" 1>&2; then
                echo "no differences." >&2
              fi
              echo "" >&2
              echo "fetched-tree digest (PROVENANCE.md's recipe, LC_ALL=C): $new_digest" >&2
              echo "vendored-tree digest this flake expects (LC_ALL=C):     $EXPECTED_DIGEST_C_LOCALE" >&2
              echo "vendored-tree digest as recorded in PROVENANCE.md:      $PROVENANCE_RECORDED_DIGEST" >&2
              echo "(the last two rows differ because PROVENANCE.md's recipe is locale-" >&2
              echo "sensitive -- see flake.nix; not a sign anything here is broken)" >&2

              if [ "$WRITE" -eq 0 ]; then
                echo "" >&2
                echo "dry run -- not writing. Re-run with --write to overwrite vendor/fasmg-x86" >&2
                echo "(PROVENANCE.md is never touched by this script; update its hashes and" >&2
                echo "provenance note by hand, per its own 'Re-vendoring' section)." >&2
                exit 0
              fi

              echo "" >&2
              echo "--write given: overwriting $VENDOR_DIR (except PROVENANCE.md) ..." >&2
              find "$VENDOR_DIR" -mindepth 1 -maxdepth 1 ! -name PROVENANCE.md -exec rm -rf {} +
              cp -r "$stage"/. "$VENDOR_DIR"/
              echo "done. Update vendor/fasmg-x86/PROVENANCE.md's hashes and provenance note by hand." >&2
            '';
          };
        in
        {
          type = "app";
          program = "${script}/bin/vendor-fasmg-x86";
          meta = {
            description = "Refetch upstream fasmg.l8vn.zip and diff it against vendor/fasmg-x86 (network; --write to overwrite)";
          };
        };
    };
}
