# NOTES.md

Rationale relocated out of `recipe.yaml` comments during a 2026-09-29
readability pass. `recipe.yaml` keeps a short one-line pointer at each
original site, e.g. `# See recipe/NOTES.md 1.3.` -- cite subsections by
their `<group>.<number>` label, not by line number.

This file is tracked under `recipe/` and ships with the feedstock; it
carries the settled, per-patch and per-structure rationale a maintainer
needs to understand `recipe.yaml`. It is specific to the **dev** track
(branch `conda-forge/dev`, building zig 0.18.0-dev snapshots on branches
`snapshot/dev-<N>+<sha>`) -- do not assume parity with the 0.16 feedstock's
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

Scope (2026-10-11): `Lld.zig-prefer-shared-libcxx.patch` is applied under
`if: osx` only (recipe.yaml:181-183). conda-forge libcxx is rendered only for
linux-64/osx-64/osx-arm64 (none for windows), so linux and windows-gnu always
link zig's static libc++/libc++abi. macho-lld-support itself stays on all
platforms.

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

### 1.3 Patch order: mingw setjmp-s before arm64-stubs <a id="patch-order-mingw-setjmp-s-before-arm64-stubs"></a>
`mingw.zig-01-include-setjmp-s.patch` and `mingw.zig-02-arm64-stubs.patch`
are unconditional (not gated to any one Windows target): `_mingw.sh` warms
all three windows-gnu triples on every build regardless of the recipe's own
target platform, so gating either patch to a single target left the
freshly built zig blind to it on the other two. Both patches insert entries
into the same `src/libs/mingw.zig` region, so the "-01 before -02"
constraint is an apply-time hunk-offset dependency (dry-run-detectable),
not a compile-time symbol edge -- neither patch references anything the
other introduces. The `-01`/`-02` filename ids encode this order directly.
`mingw-setjmp-no-crtimp.patch` (unconditional) sits between them in the
patch list -- it strips `_CRTIMP` from the bootstrap header's
`_setjmp`/`_setjmp3` declarations so `generate_mingw_import_libs()` does not
emit dllimport thunks for symbols `setjmp.S` already defines locally; its
own position is not order-sensitive against either `-01` or `-02`.

### 1.4 Patch: posix.zig-dl-iterate-phdr-no-pt-phdr (unconditional) <a id="patch-dl-iterate-phdr-no-pt-phdr"></a>
`PT_PHDR` is absent from static, non-PIE ELF images produced by GNU ld
(LLD and gold always emit one); `dl_iterate_phdr`'s single-image fallback
in `lib/std/posix.zig` previously hit `unreachable` on such an image. This
patch changes that arm to return `0`, a provable no-op on any image that
does carry a `PT_PHDR` (all PIE/dynamic images, and everything LLD links),
since the load bias there is already `0`. Unlike the 0.16 track, where the
equivalent patch is gated to ppc64le only (the one lane there whose final
link went through GNU ld/`ld.bfd`), this patch is **unconditional** on
this track: it is a general ELF-correctness fix, and gating it to one platform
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
Removed at 0.18.0-dev.131: absorbed upstream (src/Sema.zig emits .shr when safety is on).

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

### 1.12 Patch chain: mingw atexit removal / restoration / consumption <a id="patch-mingw-atexit-chain"></a>
Three patches form a removal-then-restoration chain, not a simple
apply-order pair. `mingw-crtexe-no-atexit.patch` removes the only
`atexit()` definition in `crtexe.c`. `ucrtbase-export-atexit-alias.patch`
restores it as an `atexit == _crt_atexit` alias in
`api-ms-win-crt-runtime-l1-1-0.def.in` (`ucrtbase.dll` only exports
`_crt_atexit` under that name). `gccmain-do-global-ctors-guard.patch` is a
silent third consumer -- its own file calls `atexit(__do_global_dtors)`
without mentioning either of the other two patches. Dropping the
restoration while keeping the removal breaks the windows-gnu link with an
undefined `atexit`, and the error surfaces inside `gccmain.c`, two patches
away from the actual cause -- never drop one of the three without the
other two. `gccmain-do-global-ctors-guard.patch` itself bounds zig's mingw
`__do_global_ctors` walk so a malformed, flexlink-merged `__CTOR_LIST__`
(no `-1` head / no NULL terminator) cannot run off the end
(`0xC00000FD STATUS_STACK_OVERFLOW` pre-main); zig ships no PE
crtbegin/crtend bookends, so this can occur whenever a binary composing
`__CTOR_LIST__` from multiple objects omits one of those markers.

### 1.13 Patch: Compilation.zig-macos-host-sdk-sysroot <a id="patch-compilation-macos-host-sdk-sysroot"></a>
On a macOS host, an explicit `-target <arch>-macos` makes zig treat the build
as non-native (the target query sets `os_tag`). `LibCDirs` then skips native
detection (`LibCDirs.zig:40` gates on `is_native_abi`) and the
`detectFromBuilding` darwin branch returns a null sysroot (`:162`). With no
sysroot, `MachO.zig` resolves absolute re-exports bare. conda-forge libcxx
23.1.5 build 1+ makes `$PREFIX/lib/libc++.1.dylib` re-export
`/usr/lib/libc++abi.dylib`, so `zig c++ -target <host>-macos` linking the
shared conda libc++ (via `Lld.zig-prefer-shared-libcxx`) fails with
`unable to resolve dependency /usr/lib/libc++abi.dylib`. The fix is in
`Compilation.zig` `create()`: when `link_libc` is set, host and target are
both macOS and no sysroot is set, use `darwin.getSdk` (xcrun). Only the
linker sysroot changes; `comp.sysroot` is not forwarded to clang cc argv, so
the bundled libc headers stay. Scope is broad by decision: host-macOS +
target-macOS, any arch, matching clang. Applied LAST in `recipe.yaml` (it was
generated on top of all osx patches; `Lld.zig-glibc-libs-honour-no-as-needed`
also touches `src/Compilation.zig`). Not upstreamable as-is: upstream
deliberately keeps non-native builds hermetic.
Test: `testing/test_libcxx_shared.py` `<host>-macos-consumer-prefix-libcxx`.

### 1.14 Patch: MachO.zig-dylib-dependents-no-desync <a id="patch-macho-dylib-dependents-no-desync"></a>
When a dylib re-export cannot be resolved, a `continue` in `MachO.zig`
desynced the dependents list and a later `for` loop panicked with `for loop
over objects with non-equal lengths`. The patch keeps the lists aligned, so
the failure surfaces as `unable to resolve dependency`. The recipe comment
cites codeberg ziglang/zig issue 37641, but that issue text does not mention
re-exports: the citation is UNVERIFIED.

### 1.15 Patch: c.zig-fcntl64-glibc-2.28-gate (unconditional) <a id="patch-c-fcntl64-glibc-2-28-gate"></a>
Upstream commit 1d9bc07c ("std.c: consistently use lfs64/inode64 symbols when
available") made `lib/std/c.zig` (~:11128) select `private.fcntl64` for every
gnu target via `lfs64 and native_abi.isGnu()`, with no glibc version gate.
glibc only has `fcntl64` from 2.28, so with the 2.17 floor the link fails
with `undefined symbol: fcntl64`: all 4 linux natives fail the zig self-link,
and the riscv64 libc-linking test fails. The patch adds the file's existing
`versionCheck(2.28)` on linux; hurd and android are unchanged. Candidate for
upstream.

### 1.16 Patch: Lld.zig-mingw-export-all-symbols (unconditional) <a id="patch-lld-mingw-export-all-symbols"></a>
Adds an explicit `linker_export_all_symbols` flag, set only by
`--export-all-symbols` / `-export-all-symbols` (also via `-Wl` or `-Xlinker`),
threaded to the link `OpenOptions` and `Lld.Coff` `export_all_symbols`, and
hashed next to `dynamicbase`. `coffLink` passes `-export-all-symbols` to
`lld-link` when `isMinGW` and the output is an Exe or DLL. The `-rdynamic`
mapping is unchanged, so plain `-rdynamic` does not export-all on COFF
(dropping only `is_dyn_lib` was rejected: CMake `ENABLE_EXPORTS`).
Consumer: sbcl win-arm64. Test: `testing/test_mingw_export_all_symbols.py`,
native win only (unix-hosted win lanes run the published bootstrap
`zig_impl`). Same shape as main 0.17.1 build 4. Candidate for upstream.

### 1.17 Patch: non_unix/DepTokenizer.zig-rhs-leading-backslash-prereq (`if: not unix`) <a id="patch-deptokenizer-rhs-leading-backslash-prereq"></a>
`DepTokenizer.zig` `.rhs` -> `.rhs_continuation` accepted only a newline
after a backslash, so a depfile prerequisite that is a drive-less Windows
root-relative path (`\bld\...`) failed with `continuation_eol` and the compile
with `InvalidDepFile`. The patch makes a backslash followed by a non-newline
char start a prerequisite. Upstream not filed. Drop when upstream accepts a
leading backslash in a prerequisite. Guarded by
`testing/test_zig_toolchain.py::test_driveless_abs_path`.

### 1.18 Patch: build.zig-02-doctest-forward-target <a id="patch-build-zig-02-doctest-forward-target"></a>
Adds a `-Ddoctest-target` build option, forwarded to `tools/doctest.zig` as
`--default-target`, used for doctests with no `// target=` so cross langref
builds compile (and skip execution when not natively runnable) for the
requested target. Langref-only. Full langref (SKIP_LANGREF=0, recipe.yaml:362,
recipe/build.sh:466-495) is the only langref-time path that passes
`-Ddoctest-target` (the compiler build also passes it, build.sh:125 and
building/build_native.sh:142). The
langref smoke subset (SKIP_LONG_TEST=0, recipe.yaml:40-41, :365) compiles doctest
at recipe/building/_langref.sh:63 but passes `--default-target` directly, so it
does not exercise this option; it also requires linux, a testable config and a
runnable stage3. Both are off by default, so `-Ddoctest-target`
at langref time is UNVERIFIED. Upstream doctest.zig forwards `target_str` on
one further zig test path that this fallback does not cover. Regenerated on
upstream churn; payload unchanged. Why cross langref needs it: UNRECORDED.

### 1.19 Patch: libcxx.zig-darwin-typeinfo-comparison <a id="patch-libcxx-darwin-typeinfo-comparison"></a>
In `src/libs/libcxx.zig` `addCxxArgs`, darwin targets get
`-D_LIBCPP_TYPEINFO_COMPARISON_IMPLEMENTATION=2` (compare `type_info` by
name). With the static libc++ path each image (dylib, exe) carries its own
hidden-visibility libc++abi and thus its own `std::exception` typeinfo, so the
default pointer comparison left an exception thrown in a dylib uncaught in
the exe. `addCxxArgs` serves the bundled libc++/libc++abi builds and user C++
compiles alike. The block sits before the linux `TIME_ZONE_DATABASE` block so
`non_unix/Compilation.zig-msvc-no-libcxxabi.patch` applies at zero fuzz.
Residual (INFERRED): `std::uncaught_exceptions()` / rethrow across images may
still be unreliable.

## 2. Recipe structure

Output layout, context-var semantics, and test-leg purposes.

### 2.1 Context: snapshot / build-number / zig_impl_pin machinery <a id="context-snapshot-build-number-zig-impl-pin"></a>
`recipe.yaml` pins `version` to the constant `"0.18.0"` across every dev
snapshot, so `build_number` is the only monotonic ordering lever a solver
has between two same-version dev packages. The build number is
`<snapshot ordinal><rev>`: a new snapshot starts at `<ordinal>0` (e.g.
snapshot 2038 -> build 20380); rebuilds of the SAME snapshot increment only
the trailing rev digit (20381, 20382, ...), capped at 10 revs per
snapshot. `snapshot` (e.g. `"2038+a539e62dd"`) is folded into the package
build STRING (`${{ hash }}_${{ snapshot | replace("+","_") }}_${{ build_number }}`;
`+` is illegal in a build string, sanitized to `_`) -- it is cosmetic
identity, not a solver-ordering key. Bootstrapping self-hosts against a
PREVIOUSLY PUBLISHED snapshot's `zig_impl`, never the snapshot currently
being built (that package cannot exist yet): `snapshot_ref`/`build_ref`
name that prior snapshot and its build floor, and both must deliberately
LAG `snapshot`. `zig_impl_pin` is the matchspec built from them:
`[version="${{ abi_version }}.*", build="*_${{ snapshot_ref }}_*", build_number=">=${{ build_ref }}"]`.
Its `build=` glob keys on the SNAPSHOT field embedded in the build string
(`*_<snapshot_ref>_*`), never on `build_number` -- the rev enters the pin
through `build_ref` instead, which floors `build_number` (a `>=` floor, not
an exact match: it rejects builds below the floor, accepts any published
build at or above it, and fails the solve loudly rather than silently
downgrading when nothing qualifying is published yet). `build_ref` must
therefore name an already-PUBLISHED rev of `snapshot_ref`, or the pin will
not resolve.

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

### 2.5 Tests: test_mingw_crt.py coverage split <a id="tests-mingw-crt-coverage-split"></a>
`test_mingw_crt.py`'s deep content checks are win-64-only (`xc_w64`);
presence/size for all three mingw targets (x86_64/aarch64/x86-windows-gnu)
is asserted inside `_mingw.sh` itself, at generation time, on every lane
that runs it.

### 2.6 Requirements.run (zig_ output): pin_subpackage vs external zig_impl <a id="requirements-run-pin-subpackage-vs-external-zig-impl"></a>
For native/cross-target: depends on `zig_impl` for the same `xtarget_`
(`pin_subpackage` works, since it is the same recipe's output). For
cross-compiler: depends on `zig_impl` for the BUILD platform instead -- an
external package, since `pin_subpackage` only reaches same-recipe outputs
and the cross-compiler's own `zig_impl` is a different `xtarget_`'s build.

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

### 2.10 Tests: test_flag_translation_parity.py unix shim leg <a id="tests-flag-translation-parity-unix-shim-leg"></a>
The Leg (C) syntax-check covers the unix shim. Both `zig-cc-unix.c` and
`unix_common.h` are needed in the test's `files:` list -- the `.c` file
`#include`s `unix_common.h`. Without both, the leg SKIPs and the shim can
silently rot uncompiled again.
