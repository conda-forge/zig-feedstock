# NOTES.md

Rationale relocated out of `recipe.yaml` comments during a 2026-09-29
readability pass. `recipe.yaml` keeps a short one-line pointer at each
original site, e.g. `# See recipe/NOTES.md 1.3.` -- cite subsections by
their `<group>.<number>` label, not by line number.

This file is tracked under `recipe/` and ships with the feedstock; it
carries the settled, per-patch and per-structure rationale a maintainer
needs to understand `recipe.yaml`. It is specific to the **0.17.1** track
(zig 0.17.1) -- do not assume parity with the 0.16 feedstock's
own `NOTES.md`, even where a patch name matches.

A pointer documents only the entry immediately following it, not every
entry down to the next pointer. An entry with no pointer of its own has
no subsection here, and that absence is deliberate -- it marks a patch
whose rationale is not written down, matching the rows
`recipe/PATCH_MANIFEST.yaml` scores UNRECORDED.

## 1. Patch rationale

Per-patch WHY, ordering constraints, and drop-when conditions.

### 1.1 Patch order: macho-lld-support before prefer-shared-libcxx <a id="patch-order-macho-lld-support-before-prefer-shared-libcxx"></a>
All platforms: wires LLD MachO into the zig cc pipeline and allows
`-fuse-ld=lld`. `Lld.zig-macho-lld-support.patch` must apply before
`Lld.zig-prefer-shared-libcxx.patch` because the latter patches code inside
the `machoLink` function the former adds.

`prefer-shared-libcxx` edits `Lld.zig` and `MachO.zig` link args, and a hook
in `src/libs/libcxx.zig` `buildLibCxx` does `.load_dso` of
`findSharedLibCxxPath` on macho. The probe searches the -L dirs
(`Compilation.lib_directories`), then `zig-llvm/lib` and `lib` relative to
zig_lib. `macho-lld-support` was regenerated (hunk move only).

`prefer-shared-libcxx` is applied on osx only and shared libc++ is opt-in
via `ZIG_LIBCXX=shared` (activation sets it under `CONDA_BUILD`); darwin
links pick a dylib only with a slice for the target arch (issue #220).

### 1.2 Compile-time deps on macho-lld-support <a id="compile-time-deps-on-macho-lld-support"></a>
`llvm.zig-lld-ofmt-macho.patch` uses the `.macho` arm of `switch (lld.ofmt)`,
added by `Lld.zig-macho-lld-support.patch`; it applies cleanly at zero fuzz
but will not compile without that provider. `main.zig-fuse-ld-lld-cc-path.patch`
calls `llvm.LinkMachO(...)`, whose binding is likewise added by
`Lld.zig-macho-lld-support.patch` via `bindings.zig`. Both are compile-time
symbol edges, not apply-time hunk conflicts, so `patch --dry-run` cannot
detect a missing provider -- `recipe.yaml` keeps `macho-lld-support` first
in the patch list for exactly this reason. NOTE: `main.zig-fuse-ld-lld-cc-path.patch`
is a misnomer -- it contains no gcc/cc-path resolution logic, only the
`ld64.lld` dispatch registration and linker-arg forwarding.

### 1.3 Patches: mingw setjmp-s and arm64-stubs <a id="patch-order-mingw-setjmp-s-before-arm64-stubs"></a>
`mingw.zig-01-include-setjmp-s.patch` and `mingw.zig-02-arm64-stubs.patch`
are unconditional (not gated to any one Windows target): `_mingw.sh` warms
all three windows-gnu triples on every build regardless of the recipe's own
target platform, so gating either patch to a single target left the
freshly built zig blind to it on the other two. The setjmp-s and
arm64-stubs patches edit different hunks of `src/libs/mingw.zig`, and
neither references anything the other introduces. The `-01`/`-02` ids are
labels; no ordering dependency is known.
`mingw-setjmp-no-crtimp.patch` (unconditional) edits a separate header --
it strips `_CRTIMP` from the shipped `setjmp.h`'s
`_setjmp`/`_setjmp3` declarations so `generate_mingw_import_libs()` does not
emit dllimport thunks for symbols `setjmp.S` already defines locally.

### 1.4 Patch: posix.zig-dl-iterate-phdr-no-pt-phdr (unconditional) <a id="patch-dl-iterate-phdr-no-pt-phdr"></a>
`PT_PHDR` is absent from static, non-PIE ELF images produced by GNU ld
(LLD and gold always emit one); `dl_iterate_phdr`'s single-image fallback
in `lib/std/posix.zig` previously hit `unreachable` on such an image. This
patch changes that arm to return `0`, a provable no-op on any image that
does carry a `PT_PHDR` (all PIE/dynamic images, and everything LLD links),
since the load bias there is already `0`. Unlike the 0.16 track, where the
equivalent patch is gated to ppc64le only (the one lane there whose final
link went through GNU ld/`ld.bfd`), this patch is **unconditional** on
0.17: it is a general ELF-correctness fix, and gating it to one platform
would leave the same panic reachable on any other lane that ever links a
static non-PIE binary through GNU ld. The wider scope costs nothing on
lanes that never hit the code path and closes the defect class everywhere
at once instead of one architecture at a time.

### 1.5 Patch: target.zig-glibc-needs-libunwind <a id="patch-glibc-needs-libunwind"></a>
Forces libunwind for all glibc targets. Drop when the conda-forge linux
glibc floor reaches a version that no longer forces libunwind.

### 1.6 Patch: target.zig-ppc64le-glibc-2.17-min <a id="patch-ppc64le-glibc-2-17-min"></a>
Lowers ppc64le `glibc_min` from 2.19 to 2.17: the abilists have full 2.17
data. Drop this patch when the conda-forge ppc64le glibc floor reaches 2.18
or higher.

### 1.7 Patch: Lld.zig-glibc-libs-honour-no-as-needed <a id="patch-lld-glibc-libs-honour-no-as-needed"></a>
Honours `-Wl,--no-as-needed` for bundled glibc libs (e.g. `-lm`), per
conda-forge/zig-feedstock#209. Default is pristine (all stubs `--as-needed`);
only a libc lib passed via `-l` while `--no-as-needed` was active is forced
into `DT_NEEDED`. Unconditional (target-keyed, identical on every host).
Replaced the linux-only patch that forced every stub `--no-as-needed`.

### 1.8 Patch: Sema.zig-shr-exact-safety-downgrade <a id="patch-sema-shr-exact-safety-downgrade"></a>
Retired in 0.17.1: upstream `zirShr` now emits `.shr` when safety is on.

### 1.9 Patch: linux/build.zig-01-maxrss-raise <a id="patch-build-zig-maxrss-raise"></a>
Raises the linux common-group `max_rss` ceiling toward a 16GB budget:
ppc64le Stage 1 peaks at 11.41GB, close enough to a tighter ceiling to risk
a false OOM abort under CI's resource accounting.

### 1.10 Patch gating: ppc64le patches gated on `linux` <a id="patch-ppc64le-gating-on-linux"></a>
The two ppc64le patches are gated on `linux` (any linux variant), not on
`ppc64le` alone, so the produced linux-64 / linux-aarch64 / linux-riscv64
zig binaries can also `zig cc -target powerpc64le-linux-gnu` as
cross-compilers.

### 1.11 Patch: ppc64le/0001-arch-support-LdScript.zig + 0002-build-config-build.zig <a id="patch-ppc64le-0001-0002"></a>
`0001` keeps only the `LdScript.zig` hunk (`elf64-powerpcle` format
recognition): its `outputFormat()` runs on every backend. The 8
self-hosted ELF-linker arch arms that used to ship alongside it
(relocation table, ELF TLS/thunk switch, stub reloc-scan, EH reloc, and
others) were removed as dead code -- ppc64le's final ELF link goes through
LLD (via the wrapper's `-fuse-ld=lld` auto-injection plus a `-fplt`
CFLAGS/CXXFLAGS lever), not through zig's self-hosted linker, so those arms
were never instantiated. `0002` forces `exe.use_llvm=true` and
`exe.root_module.link_libc=true`; it does **not** touch `use_lld` or
redirect the link to a system GCC/`ld.bfd` -- an earlier recipe.yaml
comment claimed otherwise and has been corrected. ppc64le carries no
GCC/`ld.bfd` linker-redirect patch at all on this track: the former pair of
such patches was removed from both `recipe.yaml` and disk once
LLD-linking ppc64le directly was confirmed working.

For the `R_PPC64_REL24` mitigation, `build.sh` uses `-fplt` as the only
lever; `-mlongcall` and the `libzig-lld-bundle.so` split were both removed.
On linux-ppc64le it also adds `-fno-partial-inlining -fno-ipa-cp-clone` to
CFLAGS/CXXFLAGS and `-Wl,--stub-group-size=0` to LDFLAGS, and turns on
verbose ninja and `--verbose-link` output.

### 1.12 Patch chain: mingw atexit removal / restoration / consumption <a id="patch-mingw-atexit-chain"></a>
Two patches form an inseparable removal-then-restoration pair, with a
third that uses the result. `mingw-crtexe-no-atexit.patch` removes the only
`atexit()` definition in `crtexe.c`. `ucrtbase-export-atexit-alias.patch`
restores it as an `atexit == _crt_atexit` alias in
`api-ms-win-crt-runtime-l1-1-0.def.in` (`ucrtbase.dll` only exports
`_crt_atexit` under that name). Dropping the
restoration while keeping the removal breaks the windows-gnu link with an
undefined `atexit`, and the error surfaces inside `gccmain.c`, two patches
away from the actual cause -- never drop the removal or the alias without
the other. Stock `gccmain.c` already calls `atexit`, so
`gccmain-do-global-ctors-guard.patch` can be dropped or ablated on its own.
It caps zig's mingw `__do_global_ctors` at 65536 entries, to contain a
malformed, flexlink-merged `__CTOR_LIST__` (no `-1` head / no NULL
terminator). A head count up to and including 65536 is accepted and a
larger one is refused. For a `-1` head the scan is bounded at 65536, so a
list that reaches 65536 entries is refused, terminated or not. A shorter
list with no NULL terminator is still read past its end
(`0xC00000FD STATUS_STACK_OVERFLOW` pre-main); zig ships no PE
crtbegin/crtend bookends, so this can occur whenever a binary composing
`__CTOR_LIST__` from multiple objects omits one of those markers.

## 2. Recipe structure

Output layout, context-var semantics, and test-leg purposes.

### 2.1 Context: build number / build string / zig_impl_pin <a id="context-snapshot-build-number-zig-impl-pin"></a>
Release scheme: the source is the zig release tarball, `build_number`
starts at 0 per version (increment per rebuild), and the build string is
`${{ hash }}_${{ build_number }}`. Uploads go to conda-forge main.
A version bump ships build 0 with `bootstrap_via_upstream: true` (the
previous zig_impl may not build the new source). Build 1 flips it to
false and self-hosts against the published zig_impl of the same version:
`zig_impl_pin` is `[version="==${{ version }}", build_number=">=${{ bootstrap_build_ref }}"]`
with `bootstrap_build_ref` "0". The same pin is the build dep of the cross
`zig_<target>` outputs on `zig_impl_<build_platform>`.

### 2.2 Context: target_triplet / zig_target_triplet mapping <a id="context-target-triplet-zig-target-triplet-mapping"></a>
`target_triplet` uses the same mapping as `build_triplet` but is keyed on
`target_platform` instead of `build_platform`; it feeds `xc_build_triplet`
for unhosted cross-compilers (which run ON `target_platform`).
`zig_target_triplet` mirrors `zig_build_triplet` (zig `-target` format) the
same way, keyed on `target_platform`, feeding `xc_build_zig_triplet` for
the same unhosted-cross-compiler case.

### 2.3 Output packaging layout (zig_impl_ / zig_ / zig / zig-compiler) <a id="output-packaging-layout"></a>
Four-output split:
- `zig_impl_${{ xtarget_ }}`: the actual zig compiler binary
  (triplet-prefixed) and standard library. No activation scripts, no
  wrappers -- just the implementation.
- `zig_${{ xtarget_ }}`: the activation/wrapper layer, depending on the
  matching `zig_impl_${{ xtarget_ }}`. No compiler binary of its own for
  native/cross-target builds.
- `zig` (metapackage): unprefixed symlink, `zig -> $TRIPLET-zig`. Built
  only when `xtarget_ == target_platform`.
- `zig-compiler` (toolchain metapackage): bundles `zig` with a C toolchain
  for a full development environment.

### 2.4 Tests: zig_impl -fuse-ld=lld pass-through <a id="tests-fuse-ld-lld-pass-through"></a>
Verifies the `-fuse-ld=lld` patch: zig cc must honour `-fuse-ld=lld` and
pass unrecognized linker args to LLD instead of rejecting them (Linux/ELF +
NonUnix/COFF; macOS/Mach-O is a separate branch of the same test block).
The osx branch passes either way: if the driver ignores `-fuse-ld=lld`, the
link goes through zig's self-hosted Mach-O linker, so green does not prove
LLD coverage.

### 2.5 Tests: test_mingw_crt.py coverage split <a id="tests-mingw-crt-coverage-split"></a>
`test_mingw_crt.py`'s deep content checks run on win-64 lanes and on native win-arm64 lanes
(`xc_w64`, or `xc_warm64` and `is_native`);
presence/size for all three mingw targets (x86_64/aarch64/x86-windows-gnu)
is asserted inside `_mingw.sh` itself, at generation time, on every lane
that runs it.

`_mingw.sh` CRT cache-warm zig choice: the fresh zig is used when its
`version` probe passes. On linux cross (emulated) lanes, where binfmt is
registered by smithy >=2026.10.21, the probe passes but runs under QEMU;
`_mingw_compare_trees` (match/drift/unknown) then decides: `match` uses the
native bootstrap zig, otherwise the fresh zig is kept with a WARN. osx and
native lanes are unchanged. Measured: emulated ppc64le 2h37m -> 36m,
riscv64 2h49m -> 46m.

### 2.6 Requirements.run (zig_ output): pin_subpackage vs external zig_impl <a id="requirements-run-pin-subpackage-vs-external-zig-impl"></a>
For native/cross-target: depends on `zig_impl` for the same `xtarget_`
(`pin_subpackage` works, since it is the same recipe's output). For
cross-compiler: depends on `zig_impl_<xc_build_platform>` instead: the
build platform for hosted cross-compilers, and the target platform for
unhosted ones, which run on the target. It is an
external package, since `pin_subpackage` only reaches same-recipe outputs
and the cross-compiler's own `zig_impl` is a different `xtarget_`'s build.
The `zig_` cross package runs on `zig_impl_<xc_build_platform>[version="${{ abi_version }}.*"]`.

### 2.7 Tests (zig_ output): native-triplet compiler suite listing <a id="tests-native-triplet-compiler-suite-listing"></a>
Cross-compiler builds only: alongside the target-triplet wrapper suite,
this block also lists the build machine's own zig-cc/cxx/etc, mirroring
the target suite but keyed on `xc_build_triplet` instead of
`conda_triplet`.

### 2.8 Tests: foreign import library link probe <a id="tests-foreign-import-lib-link-probe"></a>
Verifies the `<triplet>-zig-cc` wrapper can link a foreign (MSVC-built)
prebuilt import library (zstd). Deliberately native-keyed
(`is_native and (xc_w64 or xc_warm64)`): a win-64 test environment can only
install win-64 zstd, so a cross lane cannot exercise this probe against its
own target's zstd.

### 2.9 Tests: test_nonunix_shim_target.py <a id="tests-nonunix-shim-target"></a>
Shim target selection is pure logic; the guarded `.c` sources must be
copied into the test's `files:` list or `_compile_c_shim` is skipped
entirely and the count assertion misfires (passes vacuously instead of
exercising anything).

`install_zig_activation.py` `shim_exec_target` (was `nonunix_shim_target`)
is `SHIM_ZIG_TRIPLET` (the `target_platform` triple) whenever
`SHIM_RUNS_ON_TARGET` is true, for unix and non-unix alike. The unix C
multiplexer shim is cross-compiled for that execution host (with the glibc
floor), not for the xtarget codegen triple. Previously the aarch64
`zig_linux-64` package shipped an x86_64 shim and `osx_64_xtarget_osx-arm64`
shipped an arm64 shim inside an x86_64 package.

`zig-cc-unix.c`: an aarch64 macOS deployment target below 11.0 is raised to
11.0 in the codegen target (an osx-64 env can carry
`MACOSX_DEPLOYMENT_TARGET=10.9`).

### 2.10 Tests: test_flag_translation_parity.py unix shim leg <a id="tests-flag-translation-parity-unix-shim-leg"></a>
The Leg (C) syntax-check covers the unix shim. Both `zig-cc-unix.c` and
`unix_common.h` are needed in the test's `files:` list -- the `.c` file
`#include`s `unix_common.h`. Without both, the leg SKIPs and the shim can
silently rot uncompiled again. When only a cross-arch zig is present, the
genC and unix-shim legs SKIP (one SKIP each) and the coverage floor is 16
instead of 29.

### 2.11 Tests: osx-only libc++ and shim host-arch checks <a id="tests-osx-libcxx-shim-host-arch"></a>
`test_libcxx_shared.py` runs on osx only (echo SKIP elsewhere), matching
`Lld.zig-prefer-shared-libcxx.patch`, which is applied on osx only. The
activation script exports `ZIG_LIBCXX=shared` on every unix build under
`CONDA_BUILD` (unless already set); it is inert off osx. Its linux qemu/sysroot test requirements were dropped.
The linux libstdc++ contract is covered by `test_cxx_runtime.py`.

`_test_utils.check_shim_host_arch_darwin` (called from
`test_zig_toolchain.py` `main()`) reads the Mach-O thin/fat header of
`<triplet>-zig-cc` and compares it to `ZIG_TEST_TARGET_PLATFORM` (exported
by the `recipe.yaml` osx test script). It FAILs when the host arch cannot
be determined.
