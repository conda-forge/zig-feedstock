#!/usr/bin/env python
"""
Build script for zig_$xtarget_ activation package.

Installs:
1. Activation/deactivation scripts (all builds)
2. zig-cc wrapper scripts from templates (all Unix builds)
3. Native-triplet compiler suite (cross-compiler builds only) -- many
   downstream cross-compiling recipes invoke the build machine's own
   triplet-prefixed compiler for build-time tools in addition to the
   host/target compiler.
4. Triplet-prefixed cross-compiler wrappers (cross-compiler builds only)

All wrapper content lives in recipe/scripts/ as templates with @PLACEHOLDER@
substitution -- no script content is generated inline.
"""

import os
import platform
import re
import shutil
import stat
import subprocess
import sys
import tempfile
from pathlib import Path


def _dbg(msg: str) -> None:
    if os.environ.get("DEBUG_ZIG_BUILD") == "1":
        print(msg, flush=True)


def _host_is_nonunix() -> bool:
    return sys.platform == "win32"


def main():
    if os.environ.get("DEBUG_ZIG_BUILD") == "1":
        print("=== Installing Zig Activation Package ===")

    prefix = Path(os.environ.get("PREFIX", sys.prefix))
    recipe_dir = Path(os.environ.get("RECIPE_DIR", Path(__file__).parent))
    zig_triplet = os.environ.get("ZIG_TRIPLET", "native")
    conda_triplet = os.environ.get("CONDA_TRIPLET", "")
    # Both booleans are capitalization-normalized: rattler-build's jinja-boolean
    # serialization is version-dependent and a mismatch fails silently. See
    # ZIG_RECIPE_LLM_REFERENCE.md §3 "Activation env-var contract".
    cross_compiler = os.environ.get("CROSS_COMPILER", "false").strip().lower()
    shim_on_target = os.environ.get("SHIM_RUNS_ON_TARGET", "false").strip().lower() == "true"

    # Unix vs non-Unix is a property of the HOST, never of the target triplet
    # (a linux host can target *-windows-msvc).
    is_nonunix = _host_is_nonunix()
    # Execution architecture is independent of the compiler's codegen target.
    shim_exec_target = os.environ["SHIM_ZIG_TRIPLET"] if shim_on_target else None

    # Cross-target triplet: only set for cross-compiler builds
    cross_target_triplet = conda_triplet if cross_compiler == "true" else ""

    # Zig toolchain identification — compute from collision-free recipe env vars
    # (CONDA_ZIG_BUILD/HOST in os.environ may be polluted by activation of
    # native zig package installed as a build dep)
    native_triplet = os.environ.get("NATIVE_TRIPLET", conda_triplet)
    conda_zig_build = f"{native_triplet}-zig"
    conda_zig_host = f"{conda_triplet}-zig"
    # resinator ships in the zig_impl this package runs against (see recipe run deps).
    resinator_triplet = native_triplet if cross_compiler == "true" else conda_triplet

    if os.environ.get("DEBUG_ZIG_BUILD") == "1":
        print(f"PKG_NAME: {os.environ.get('PKG_NAME', 'unknown')}")
        print(f"zig_triplet: {zig_triplet}")
        print(f"conda_triplet: {conda_triplet}")
        print(f"CROSS_COMPILER: {cross_compiler}")
        print(f"CONDA_ZIG_BUILD: {conda_zig_build}")
        print(f"CONDA_ZIG_HOST: {conda_zig_host}")
        print(f"Platform: {'Non-Unix' if is_nonunix else 'Unix'}")

    # 1. Install activation/deactivation scripts
    install_activation_scripts(
        prefix, recipe_dir,
        zig_triplet=zig_triplet,
        conda_triplet=conda_triplet,
        cross_target_triplet=cross_target_triplet,
        is_nonunix=is_nonunix,
    )

    # 2. Install zig-cc wrapper scripts
    install_zig_cc_wrappers(
        prefix, recipe_dir,
        zig_triplet=zig_triplet,
        conda_triplet=conda_triplet,
        is_nonunix=is_nonunix,
        shim_on_target=shim_on_target,
        shim_exec_target=shim_exec_target,
        resinator_triplet=resinator_triplet,
    )


    # 3. Cross-compiler: install triplet-prefixed wrappers
    if cross_compiler == "true":
        native_triplet = os.environ.get("NATIVE_TRIPLET", "x86_64-conda-linux-gnu")
        native_zig_triplet = os.environ.get("NATIVE_ZIG_TRIPLET", "native")

        print(f"Native triplet: {native_triplet}")
        print(f"Native zig triplet: {native_zig_triplet}")
        print(f"Target triplet: {conda_triplet}")

        # Native-triplet compiler suite (zig-cc/cxx/ar/ranlib/asm/rc/lld/
        # windres/force-load-cc/force-load-cxx targeting the build machine
        # itself) — reuses install_zig_cc_wrappers with native_triplet/
        # native_zig_triplet substituted for conda_triplet/zig_triplet, so
        # the resulting suite is named f"{native_triplet}-{name}" instead
        # of f"{conda_triplet}-{name}". is_nonunix is shared with the target
        # suite because this recipe's xc_valid gating (xc_lnx/xc_osx/xc_nlo)
        # only allows same-OS-family cross builds — native and target are
        # never on opposite sides of the Unix/non-Unix boundary.
        install_zig_cc_wrappers(
            prefix, recipe_dir,
            zig_triplet=native_zig_triplet,
            conda_triplet=native_triplet,
            is_nonunix=is_nonunix,
            shim_on_target=shim_on_target,
            shim_exec_target=shim_exec_target,
            resinator_triplet=resinator_triplet,
        )

        if is_nonunix:
            install_nonunix_cross_wrappers(prefix, recipe_dir, native_triplet, conda_triplet, zig_triplet, shim_target=shim_exec_target)
        else:
            install_unix_cross_wrappers(prefix, recipe_dir, native_triplet, conda_triplet, zig_triplet)


def _install_template(src: Path, dst: Path, replacements: dict, executable: bool = False):
    """Read a template file, apply @PLACEHOLDER@ substitutions, write to dst."""
    content = src.read_text()
    for placeholder, value in replacements.items():
        content = content.replace(placeholder, value)
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_text(content)
    if executable:
        dst.chmod(dst.stat().st_mode | stat.S_IXUSR | stat.S_IXGRP | stat.S_IXOTH)
    print(f"  Installed: {dst}")


def _find_zig_compiler() -> tuple[str, bool]:
    """Find a zig binary suitable for compiling C shims at install time.

    Search order:
    1. CONDA_ZIG_BUILD (build machine's zig binary name)
    2. CONDA_ZIG_HOST (target machine's zig -- usable on win-arm64 via x86_64 emulation)
    3. Any *-zig.exe or zig.exe in known prefix directories

    Returns (path, is_foreign): is_foreign is True when the match came from
    CONDA_ZIG_HOST and CONDA_ZIG_HOST differs from CONDA_ZIG_BUILD, i.e. the
    resolved binary is a target-arch zig rather than a build-arch one.
    """
    conda_zig_build = os.environ.get("CONDA_ZIG_BUILD", "")
    conda_zig_host = os.environ.get("CONDA_ZIG_HOST", "")

    # Try CONDA_ZIG_BUILD first, then CONDA_ZIG_HOST as fallback
    # (cross-target builds on win-arm64 may only have the win-64 zig binary,
    # which runs fine via non-unix x86_64-on-ARM64 emulation)
    for zig_name in (conda_zig_build, conda_zig_host):
        if not zig_name:
            continue
        is_foreign = zig_name == conda_zig_host and conda_zig_host != conda_zig_build
        found = shutil.which(zig_name)
        if found:
            return found, is_foreign
        # Search known prefix directories
        for name in (zig_name, f"{zig_name}.exe"):
            for prefix_var in ("BUILD_PREFIX", "PREFIX", "CONDA_PREFIX"):
                prefix_path = os.environ.get(prefix_var, "")
                if not prefix_path:
                    continue
                for subdir in ("Library/bin", "bin"):
                    candidate = Path(prefix_path) / subdir / name
                    if candidate.exists():
                        return str(candidate), is_foreign

    raise RuntimeError(
        f"No zig binary found to compile C shim. "
        f"CONDA_ZIG_BUILD={conda_zig_build!r}, CONDA_ZIG_HOST={conda_zig_host!r}"
    )


_BASELINE_VIOLATION_MARKERS = (
    "%ymm", "%zmm", "vzeroupper",
    "%k0", "%k1", "%k2", "%k3", "%k4", "%k5", "%k6", "%k7",
)


def _assert_x86_baseline(binary: Path, target: str | None) -> None:
    """Fail the build if an x86_64 shim contains above-baseline instructions.

    zig's native CPU model can leak AVX/AVX-512 into a shim that then ships
    to an arbitrary x86_64 user machine. -mcpu=baseline should prevent this;
    this verifies it actually did rather than trusting the flag silently.
    """
    arch = target.split("-")[0] if target else platform.machine()
    if arch not in ("x86_64", "amd64", "AMD64"):
        return

    objdump = shutil.which("llvm-objdump")
    if not objdump:
        raise RuntimeError(
            f"llvm-objdump not found on PATH -- cannot verify baseline CPU "
            f"compliance of {binary}. Refusing to silently skip this check."
        )

    result = subprocess.run(
        [objdump, "-d", str(binary)],
        capture_output=True, text=True, check=True,
    )
    found = [m for m in _BASELINE_VIOLATION_MARKERS if m in result.stdout]
    if found:
        raise RuntimeError(
            f"{binary}: above-baseline x86 instructions detected "
            f"(markers found: {found}). -mcpu=baseline was not honored."
        )


def _compile_c_shim(src: Path, dst: Path, replacements: dict, extra_args: tuple = (), target: str | None = None):
    """Compile a C shim with @PLACEHOLDER@ substitution using zig cc.

    extra_args carries platform-specific link flags (e.g. "-lkernel32" for
    non-Unix targets) appended to the compile command.

    target controls the architecture the shim is compiled for. It defaults
    to None, which means "compile natively for the build machine" -- this is
    correct both for native builds and for HOSTED cross-compilers (where
    build_platform == target_platform and the resulting wrapper executes on
    the build machine, e.g. win-64 -> win-arm64). Set target to the target
    triple whenever target_platform != build_platform -- that is, for UNHOSTED
    cross-compilers AND for is_cross_target lanes such as ppc64le built on an
    x86_64 runner -- where the wrapper executes on the TARGET machine and a
    natively-compiled shim would be the wrong architecture. The bash
    wrappers this C port replaces were architecture-neutral text scripts,
    so this concern is introduced by the C port itself.

    Note: target only constrains architecture, not CPU features. The shim
    runs on the build machine only during the build; the shipped shim runs
    on the user's (unknown) x86_64 machine. So -mcpu=baseline is required
    in addition to target, not instead of it.
    """
    content = src.read_text()
    for placeholder, value in replacements.items():
        content = content.replace(placeholder, value)

    dst.parent.mkdir(parents=True, exist_ok=True)
    zig_bin, zig_is_foreign = _find_zig_compiler()
    # osx-64-on-osx-arm64 is zig_is_foreign but runs under Rosetta, not qemu.
    needs_emulation = os.environ.get("NEEDS_EMULATION", "false").strip().lower() == "true"
    if zig_is_foreign and needs_emulation:
        raise RuntimeError(
            "C shim must be compiled by the build-arch zig (CONDA_ZIG_BUILD); "
            f"resolved a target-arch zig instead: {zig_bin}"
        )

    with tempfile.TemporaryDirectory() as tmpdir:
        tmp_src = Path(tmpdir) / src.name
        tmp_src.write_text(content)
        target_args = ["-target", target] if target else []
        # ppc64le: IEEE-128 long double redirects printf to __printfieee128
        # (glibc 2.32+); this recipe targets 2.17, so pin the double-double ABI.
        abi_args = ["-mabi=ibmlongdouble"] if (target or "").startswith("powerpc64le") else []
        _dbg(f"[shim] zig={zig_bin!r} target={target!r} abi={abi_args!r}")
        subprocess.check_call(
            [
                zig_bin, "cc",
                *target_args,
                *abi_args,
            "-O2",
            "-mcpu=baseline",
            f"-I{src.parent}",
            "-o", str(dst),
            str(tmp_src),
                *extra_args,
            ],
        )

    pdb = dst.with_suffix(".pdb")
    if pdb.exists():
        pdb.unlink()
        print(f"  Removed: {pdb}")

    _assert_x86_baseline(dst, target)


def _strip_glibc_version(triplet: str) -> str:
    """Strip glibc version suffix from triplet for clang compatibility.

    zig cc/c++ internally invokes clang which rejects glibc version suffixes
    (e.g. x86_64-linux-gnu.2.17). Zig's own -target flag accepts it, but
    since these wrappers route through zig cc -> clang, strip the suffix.
    """
    m = re.match(r'^(.*-gnu[a-z]*)\.\d+\.\d+', triplet)
    return m.group(1) if m else triplet


_SHIM_GLIBC_FLOOR = "2.17"
_SHIM_GLIBC_FLOOR_BY_ARCH = {"riscv64": "2.39"}


def _with_glibc_floor(triplet: str, arch: str) -> str:
    # A bash wrapper had no glibc floor; a compiled ELF does.  Pin it low enough to
    # run on any conda-forge sysroot, not just the one that built it.  riscv64 is
    # higher by necessity: glibc gained riscv64 support long after 2.17.
    if "-linux-gnu" not in triplet:
        return triplet
    floor = _SHIM_GLIBC_FLOOR_BY_ARCH.get(arch, _SHIM_GLIBC_FLOOR)
    return f"{_strip_glibc_version(triplet)}.{floor}"


def _find_zig_bin(conda_triplet: str, is_nonunix: bool = False) -> str:
    """Return the zig binary reference for wrappers.

    Uses %CONDA_PREFIX% (NonUnix) or $CONDA_PREFIX (Unix) relative path
    so wrappers work after installation.
    """
    if is_nonunix:
        if conda_triplet:
            return f"%CONDA_PREFIX%\\Library\\bin\\{conda_triplet}-zig.exe"
        return "%CONDA_PREFIX%\\Library\\bin\\zig.exe"
    if conda_triplet:
        return f"${{CONDA_PREFIX}}/bin/{conda_triplet}-zig"
    return "${CONDA_PREFIX}/bin/zig"


def install_activation_scripts(
    prefix: Path,
    recipe_dir: Path,
    zig_triplet: str,
    conda_triplet: str,
    cross_target_triplet: str,
    is_nonunix: bool,
):
    """Install activation/deactivation scripts for all builds."""
    activate_dir = prefix / "etc" / "conda" / "activate.d"
    deactivate_dir = prefix / "etc" / "conda" / "deactivate.d"

    # CONDA_ZIG_BUILD: the build platform's conda triplet (who runs the compiler)
    # CONDA_ZIG_HOST: the target platform's conda triplet (what the compiler targets)
    # Compute from collision-free args — don't read from os.environ which may be
    # polluted by activation of native zig installed as build dep.
    native_triplet = os.environ.get("NATIVE_TRIPLET", conda_triplet)
    conda_zig_build = f"{native_triplet}-zig"
    conda_zig_host = f"{conda_triplet}-zig"

    scripts_dir = recipe_dir / "scripts"
    replacements = {
        "@ZIG_TRIPLET@": zig_triplet,
        "@CONDA_TRIPLET@": conda_triplet,
        "@CROSS_TARGET_TRIPLET@": cross_target_triplet,
        "@CONDA_ZIG_BUILD@": conda_zig_build,
        "@CONDA_ZIG_HOST@": conda_zig_host,
    }

    if is_nonunix:
        _install_template(scripts_dir / "activate.bat", activate_dir / "zig_activate.bat", replacements)
        _install_template(scripts_dir / "deactivate.bat", deactivate_dir / "zig_deactivate.bat", replacements)
    else:
        _install_template(scripts_dir / "activate.sh", activate_dir / "zig_activate.sh", replacements)
        _install_template(scripts_dir / "deactivate.sh", deactivate_dir / "zig_deactivate.sh", replacements)
        # gnu variant has no winsdk/msvc-headers-libs: skip the msvc libc hook.
        is_gnu_variant = os.environ.get("ZIG_FEEDSTOCK_WIN_ABI") == "gnu"
        if zig_triplet.endswith("-windows-msvc") and not is_gnu_variant:
            _install_template(scripts_dir / "zig_msvc_libc.sh", activate_dir / "zig_msvc_libc.sh", replacements)
            _install_template(scripts_dir / "zig_msvc_libc_deactivate.sh", deactivate_dir / "zig_msvc_libc.sh", replacements)


def install_zig_cc_wrappers(
    prefix: Path,
    recipe_dir: Path,
    zig_triplet: str,
    conda_triplet: str,
    is_nonunix: bool = False,
    shim_on_target: bool = False,
    shim_exec_target: str | None = None,
    resinator_triplet: str = "",
):
    """Install zig-cc/cxx/ar/ranlib/asm/rc wrapper scripts from templates."""
    resinator_name = f"{resinator_triplet or conda_triplet}-resinator"

    # Strip glibc version for cc/c++ target (clang rejects ".2.17" suffix)
    # llvm.zig-triple-no-glibc-version.patch stops it reaching LLVM's triple.
    cc_target = zig_triplet
    # Windows: rewrite the wrapper's compile target to gnu ABI (mingw) while
    # zig_triplet keeps msvc for -DZIG_TARGET_TRIPLE on the zig_impl build.
    # Scoped to aarch64 only: win-32 deliberately stays msvc after a measured
    # lld-link regression (undefined WinMain) from rewriting it to gnu.
    if cc_target.startswith("aarch64-"):
        cc_target = cc_target.replace("-windows-msvc", "-windows-gnu")
    # gnu variant ships no msvc libs: bake gnu into the <triplet>-zig-* wrappers too.
    if os.environ.get("ZIG_FEEDSTOCK_WIN_ABI") == "gnu":
        cc_target = cc_target.replace("-windows-msvc", "-windows-gnu")
    zig_bin = _find_zig_bin(conda_triplet, is_nonunix=is_nonunix)

    # Architecture prefix for sysroot detection (e.g. x86_64 from x86_64-linux-gnu.2.17)
    target_arch = zig_triplet.split("-")[0] if "-" in zig_triplet else ""

    replacements = {
        "@ZIG_BIN@": zig_bin,
        "@ZIG_TARGET@": cc_target,
        "@ZIG_TARGET_ARCH@": target_arch,
        "@WRAPPER_PREFIX@": f"{conda_triplet}-",
        "@RESINATOR_NAME@": resinator_name,
    }

    if is_nonunix:
        wrapper_dir = prefix / "Library" / "bin"
        # Extract zig binary filename from full %CONDA_PREFIX%\... path once
        zig_bin_name = zig_bin.rsplit("\\", 1)[-1]

        # Compile zig-cc.exe and zig-cxx.exe (native .exe with flag filtering)
        cc_src = recipe_dir / "building" / "zig-cc-nonunix.c"
        if cc_src.exists():
            is_mingw = "mingw32" in conda_triplet
            cc_modes = [("cc", "zig-cc"), ("c++", "zig-cxx")]
            for mode, exe_name in cc_modes:
                mode_replacements = {
                    **replacements,
                    "@ZIG_CC_MODE@": mode,
                    "@ZIG_BIN_NAME@": zig_bin_name,
                    "@IS_MINGW_TARGET@": "1" if is_mingw else "0",
                }
                _compile_c_shim(cc_src, wrapper_dir / f"{conda_triplet}-{exe_name}.exe", mode_replacements, extra_args=("-lkernel32",), target=shim_exec_target)
            print(f"Compiled {len(cc_modes)} cc/cxx shims")

        # Compile .exe shims for simple pass-through tools
        tool_src = recipe_dir / "building" / "zig-tool-nonunix.c"
        if tool_src.exists():
            zig_target_for_asm = replacements.get("@ZIG_TARGET@", "native")
            # Each arg ends ", " (NULL-terminated array); zig-rc execs resinator bare.
            tool_prefix_args = {
                "zig-ar":     '"ar", ',
                "zig-ranlib": '"ranlib", ',
                "zig-rc":     '',
                "zig-lld":    '"lld-link", ',
                "zig-asm":    f'"cc", "-target", "{zig_target_for_asm}", "-mcpu=baseline", ',
            }
            for name, prefix_args in tool_prefix_args.items():
                tool_replacements = {
                    **replacements,
                    "@ZIG_BIN_NAME@": f"{resinator_name}.exe" if name == "zig-rc" else zig_bin_name,
                    "@ZIG_PREFIX_ARGS@": prefix_args,
                }
                _compile_c_shim(tool_src, wrapper_dir / f"{conda_triplet}-{name}.exe", tool_replacements, extra_args=("-lkernel32",), target=shim_exec_target)
            print(f"Compiled {len(tool_prefix_args)} tool shims")

        # Compile zig-windres.exe (dedicated resinator shim with -o -> -fo translation)
        windres_src = recipe_dir / "building" / "zig-windres-nonunix.c"
        if windres_src.exists():
            windres_replacements = {
                **replacements,
                "@ZIG_BIN_NAME@": f"{resinator_name}.exe",
            }
            _compile_c_shim(windres_src, wrapper_dir / f"{conda_triplet}-zig-windres.exe", windres_replacements, extra_args=("-lkernel32",), target=shim_exec_target)

    else:
        wrapper_dir = prefix / "bin"
        building_dir = recipe_dir / "building"
        # No shell helpers are installed: the unix wrappers are the compiled
        # zig-cc-unix.c multiplexer, which has the flag translation compiled in
        # via _translate.inc. _translate.gen.sh stays in recipe/building/ for the
        # parity test only; nothing sources it at runtime.

        # The C multiplexer: ONE binary compiled once, then copied to each
        # wrapper name. It dispatches on basename(argv[0]) with the
        # @WRAPPER_PREFIX@ stripped, so every copy behaves as its own tool.
        # Covers all 10 names, including zig-force-load-cc / zig-force-load-cxx
        # (formerly bash, now dispatch arms in zig-cc-unix.c).
        mux_names = [
            "zig-cc", "zig-cxx", "zig-ar", "zig-ranlib",
            "zig-asm", "zig-rc", "zig-lld", "zig-windres",
            "zig-force-load-cc", "zig-force-load-cxx",
        ]

        mux_src = building_dir / "zig-cc-unix.c"
        # Compile natively unless the wrapper will run on the target machine
        # (target_platform != build_platform), where a natively compiled shim
        # would be the wrong architecture. See _compile_c_shim.
        # The shim's arch is the package host (SHIM_ZIG_TRIPLET), never the xtarget.
        shim_target = (
            _with_glibc_floor(shim_exec_target, shim_exec_target.split("-")[0])
            if shim_on_target and shim_exec_target else None
        )
        # macOS: reserve Mach-O header padding, else conda's post-build
        # install_name_tool rpath rewrite fails ("load commands do not fit").
        mux_extra = ("-Wl,-headerpad_max_install_names",) if "darwin" in conda_triplet else ()
        first = wrapper_dir / f"{conda_triplet}-{mux_names[0]}"
        _compile_c_shim(mux_src, first, replacements, extra_args=mux_extra, target=shim_target)
        for name in mux_names[1:]:
            dst = wrapper_dir / f"{conda_triplet}-{name}"
            shutil.copyfile(first, dst)
            shutil.copymode(first, dst)
        print(f"Installed {len(mux_names)} multiplexer wrappers (1 compiled, {len(mux_names) - 1} copied)")

        # Opt-in mingw names (unix-hosted win-64/win-arm64); ar/ranlib/windres/ld
        # are not aliased (binutils_impl_win-64 owns those names on win-64).
        if conda_triplet in ("x86_64-pc-windows-msvc", "aarch64-pc-windows-msvc"):
            mingw_prefix = f"{target_arch}-w64-mingw32"
            for tool in ("gcc", "g++", "cc", "c++", "cpp"):
                dst = wrapper_dir / f"{mingw_prefix}-{tool}"
                shutil.copyfile(first, dst)
                shutil.copymode(first, dst)
            print(f"Installed 5 {mingw_prefix}-* mingw aliases")

        if "-linux-gnu" in conda_triplet:
            install_cxx_overlay(prefix, conda_triplet)


# zig's generic-glibc header #errors below 2.32; libstdc++'s ext/atomicity.h
# includes it. 0 = never single-threaded, so libstdc++ always uses atomics.
_SINGLE_THREADED_H = (
    "#pragma once\n"
    "static const char __libc_single_threaded = 0;\n"
)


def install_cxx_overlay(prefix: Path, conda_triplet: str):
    """Install the sys/single_threaded.h overlay the C++ wrapper puts first on -I."""
    dst = prefix / "share" / "zig" / "cxx-overlay" / conda_triplet / "sys" / "single_threaded.h"
    dst.parent.mkdir(parents=True, exist_ok=True)
    dst.write_text(_SINGLE_THREADED_H)
    print(f"  Installed: {dst}")


def install_unix_cross_wrappers(
    prefix: Path, recipe_dir: Path,
    native_triplet: str, conda_triplet: str, zig_triplet: str,
):
    """Install Unix cross-compiler wrapper from template."""
    bin_dir = prefix / "bin"

    # Always use triplet-prefixed native zig (zig_impl provides it)
    native_zig = f"{native_triplet}-zig"

    # Strip glibc version for cc/c++ commands (clang rejects ".2.17" suffix)
    cc_triplet = zig_triplet

    replacements = {
        "@NATIVE_ZIG@": native_zig,
        "@CC_TRIPLET@": cc_triplet,
        "@ZIG_TRIPLET@": zig_triplet,
    }
    _install_template(
        recipe_dir / "building" / "cross-zig.sh",
        bin_dir / f"{conda_triplet}-zig",
        replacements, executable=True,
    )


def install_nonunix_cross_wrappers(
    prefix: Path, recipe_dir: Path,
    native_triplet: str, conda_triplet: str, zig_triplet: str,
    *, shim_target: str | None = None,
):
    """Install non-Unix cross-compiler .exe shim (replaces .bat/.cmd).

    Compiles a small C shim that forwards to the native zig binary with
    -target injection. This avoids .bat/.cmd issues with CMake's compiler
    detection (backslash escaping, command-line quoting).
    """
    bin_dir = prefix / "Library" / "bin"

    # Always use triplet-prefixed native zig (zig_impl provides it)
    native_zig_exe = f"{native_triplet}-zig.exe"

    # Strip glibc version for cc/c++ commands (clang rejects ".2.17" suffix)
    cc_triplet = zig_triplet

    replacements = {
        "@NATIVE_ZIG_EXE@": native_zig_exe,
        "@CC_TRIPLET@": cc_triplet,
        "@ZIG_TRIPLET@": zig_triplet,
    }
    _compile_c_shim(
        recipe_dir / "building" / "cross-zig-shim.c",
        bin_dir / f"{conda_triplet}-zig.exe",
        replacements,
        extra_args=("-lkernel32",),
        target=shim_target,
    )


if __name__ == "__main__":
    main()
