"""Probe: unix-hosted win-64/win-arm64 <arch>-w64-mingw32-{gcc,...} aliases target <arch>-windows-gnu.

Links hello.c with GNU-ld PE flags the wrapper must drop or tolerate, checks the
PE magic/machine and that vcruntime140.dll is NOT imported (proves the gnu ABI),
and checks the binutils names are not shipped. Never executes the .exe.
"""

import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

TIMEOUT_S = 900
STDERR_LINES = 20
DYNAMIC_BASE = 0x0040
PE_MACHINE = {"x86_64": 0x8664, "aarch64": 0xAA64}
ARCH = "x86_64"  # set in main() from the installed <arch>-pc-windows-msvc-zig-cc
PREFIX_NAME = "x86_64-w64-mingw32-"
PROVIDED = ("gcc", "g++", "cc", "c++", "cpp")
ABSENT = ("ar", "ranlib", "windres", "dlltool", "objcopy")
C_SRC = '#include <stdio.h>\nint main(void) { puts("hi"); return 0; }\n'
UBSAN_SRC = "int add(int a, int b) { return a + b; }\n"
UBSAN_MARK = b"__ubsan_handle"
HDR_SRC = "#include <windows.h>\n#include <stdio.h>\nint f(int a,int b){return a+b;}\n"
LINK_FLAGS = [
    "-Wl,--enable-auto-import",
    "-Wl,--hash-size=7,--disable-dynamicbase",
    "-Wl,--disable-high-entropy-va",
    "-Wl,--hash-size=31",
    "-Wl,--reduce-memory-overheads",
    "-Xlinker",
    "--hash-size=31",
    "-Wl,--disable-high-entropy-va,--hash-size,31",
    "-Xlinker",
    "--hash-size",
    "-Xlinker",
    "31",
    "-Xlinker",
    "--reduce-memory-overheads",
    "-lchkstk_ms",
    "-lucrt",
]


def _bin_dir():
    prefix = os.environ.get("PREFIX") or os.environ.get("CONDA_PREFIX")
    return Path(prefix, "bin") if prefix else None


def _imports(exe, td):
    tool = shutil.which("llvm-readobj")
    cmd = [tool, "--coff-imports", exe] if tool else None
    if cmd is None:
        tool = shutil.which("llvm-objdump")
        cmd = [tool, "--private-headers", exe] if tool else None
    if cmd is None:
        print("MINGW-WRAP imports: FAIL no llvm-readobj/llvm-objdump")
        return None
    proc = subprocess.run(cmd, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S)
    return proc.stdout.lower() if proc.returncode == 0 else None


def _check_names(bindir):
    ok = True
    for tool in PROVIDED:
        if not (bindir / (PREFIX_NAME + tool)).exists():
            print("MINGW-WRAP names: FAIL missing %s%s" % (PREFIX_NAME, tool))
            ok = False
    for tool in ABSENT:
        if (bindir / (PREFIX_NAME + tool)).exists():
            print("MINGW-WRAP names: FAIL %s%s must not ship (binutils name)" % (PREFIX_NAME, tool))
            ok = False
    if ok:
        print("MINGW-WRAP names: PASS")
    return ok


def _pe_header(exe):
    """(Machine, DllCharacteristics), or None when not a PE image."""
    data = Path(exe).read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe : pe + 4] != b"PE\0\0":
        return None
    # optional header follows the 4-byte signature + 20-byte COFF header;
    # DllCharacteristics is at offset 70 for both PE32 and PE32+
    return struct.unpack_from("<H", data, pe + 4)[0], struct.unpack_from("<H", data, pe + 24 + 70)[0]


def _check_link(label, cc, td, env_extra=None, check_dynbase=False):
    Path(td, "hello.c").write_text(C_SRC)
    cmd = [str(cc), "-o", "hello.exe", "hello.c"] + LINK_FLAGS
    env = dict(os.environ, **(env_extra or {}))
    proc = subprocess.run(cmd, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)
    if proc.returncode != 0:
        print("MINGW-WRAP %s link: FAIL rc=%d" % (label, proc.returncode))
        print("\n".join((proc.stderr or "").splitlines()[:STDERR_LINES]))
        return False
    print("MINGW-WRAP %s link: PASS (-lucrt -lchkstk_ms dropped)" % label)
    exe = Path(td, "hello.exe")
    magic = exe.read_bytes()[:2]
    if magic != b"MZ":
        print("MINGW-WRAP %s pe: FAIL magic=%r" % (label, magic))
        return False
    hdr = _pe_header(exe)
    if hdr is None or hdr[0] != PE_MACHINE[ARCH]:
        print("MINGW-WRAP %s pe: FAIL machine=%r (want 0x%04x)" % (label, hdr and hdr[0], PE_MACHINE[ARCH]))
        return False
    print("MINGW-WRAP %s pe: PASS machine 0x%04x" % (label, hdr[0]))
    if check_dynbase and ARCH == "aarch64":
        # --disable-dynamicbase must be dropped on arm64 (lld-link rejects /dynamicbase:no)
        if not hdr[1] & DYNAMIC_BASE:
            print("MINGW-WRAP %s dynamicbase: FAIL DllCharacteristics=0x%04x (arm64 needs bit 0x0040)" % (label, hdr[1]))
            return False
        print("MINGW-WRAP %s dynamicbase: PASS --disable-dynamicbase dropped, bit 0x0040 set" % label)
    elif check_dynbase:
        dllc = hdr[1]
        if dllc & DYNAMIC_BASE:
            print("MINGW-WRAP %s dynamicbase: FAIL DllCharacteristics=%r (bit 0x0040 must be clear)" % (label, dllc))
            return False
        print("MINGW-WRAP %s dynamicbase: PASS bit 0x0040 clear (0x%04x)" % (label, dllc))
    out = _imports("hello.exe", td)
    if out is None:
        return False
    if "vcruntime140" in out:
        print("MINGW-WRAP %s abi: FAIL imports vcruntime140 (msvc ABI)" % label)
        return False
    print("MINGW-WRAP %s abi: PASS no vcruntime140 import" % label)
    return True


def _compile_obj(cc, td, extra):
    cmd = [str(cc), "-c", "-o", "ub.o", "ub.c"] + extra
    proc = subprocess.run(cmd, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S)
    if proc.returncode != 0:
        print("MINGW-WRAP ubsan: FAIL compile rc=%d %s" % (proc.returncode, extra))
        print("\n".join((proc.stderr or "").splitlines()[:STDERR_LINES]))
        return None
    return Path(td, "ub.o").read_bytes()


def _check_ubsan(cc, td):
    Path(td, "ub.c").write_text(UBSAN_SRC)
    plain = _compile_obj(cc, td, [])
    sanitized = _compile_obj(cc, td, ["-fsanitize=undefined"])
    if plain is None or sanitized is None:
        return False
    if UBSAN_MARK not in sanitized:
        print("MINGW-WRAP ubsan: FAIL explicit -fsanitize=undefined emitted no %r (probe broken)" % UBSAN_MARK)
        return False
    if UBSAN_MARK in plain:
        print("MINGW-WRAP ubsan: FAIL default compile references %r" % UBSAN_MARK)
        return False
    explicit = _compile_obj(cc, td, ["--target=%s-windows-gnu" % ARCH])
    if explicit is None:
        return False
    if UBSAN_MARK in explicit:
        print("MINGW-WRAP ubsan: FAIL --target=%s-windows-gnu compile references %r" % (ARCH, UBSAN_MARK))
        return False
    Path(td, "ub.c").write_text(HDR_SRC)
    bare = _compile_obj(cc, td, ["--target=%s-unknown-windows" % ARCH])
    if bare is None:
        return False
    if UBSAN_MARK in bare:
        print("MINGW-WRAP ubsan: FAIL --target=%s-unknown-windows compile references %r" % (ARCH, UBSAN_MARK))
        return False
    print("MINGW-WRAP ubsan: PASS default has no ubsan refs; explicit -fsanitize=undefined does")
    print("MINGW-WRAP abi-less target: PASS --target=%s-unknown-windows compiles windows.h, no ubsan refs" % ARCH)
    return True


def _run_sysroot(cc, td, args, sysroot):
    env = dict(os.environ, ZIG_MINGW_SYSROOT=str(sysroot))
    return subprocess.run([str(cc)] + args, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)


def _sysroot_case(name, ok, detail="", reason=""):
    tag = "FAIL " + reason if reason else "FAIL"
    print("MINGW-WRAP sysroot %s: %s%s" % (name, "PASS" if ok else tag, " " + detail if detail and not ok else ""))
    return ok


def _check_sysroot_rejected(cc, td):
    """aarch64: sysroot mode must refuse (no conda-forge aarch64 mingw sysroot)."""
    Path(td, "hello.c").write_text(C_SRC)
    results = []
    for name, args in (("default", []), ("explicit", ["--target=aarch64-w64-mingw32"])):
        p = _run_sysroot(cc, td, ["-c", "hello.c", "-o", "x.o"] + args, Path(td, "nonexistent"))
        ok = p.returncode != 0 and "aarch64 sysroot mode is unsupported" in p.stderr
        results.append(_sysroot_case("aarch64-rejected-" + name, ok, p.stderr[:300]))
    return all(results)


def _check_sysroot(cc, td):
    if ARCH == "aarch64":
        return _check_sysroot_rejected(cc, td)
    Path(td, "hello.c").write_text(C_SRC)
    Path(td, "hello.o").write_bytes(b"")
    fake = Path(td, "win", "Library", "x86_64-w64-mingw32", "sysroot")
    (fake / "usr" / "include").mkdir(parents=True)
    (fake / "usr" / "lib").mkdir(parents=True)
    (fake / "usr" / "include" / "_mingw.h").write_bytes(b"")
    (fake / "usr" / "lib" / "crt2.o").write_bytes(b"")
    results = []
    p = _run_sysroot(cc, td, ["-c", "hello.c", "-o", "x.o"], Path(td, "nonexistent"))
    results.append(_sysroot_case("missing", p.returncode != 0 and "ZIG_MINGW_SYSROOT" in p.stderr, p.stderr[:300]))
    p = _run_sysroot(cc, td, ["-###", "-c", "hello.c", "--target=x86_64-unknown-windows"], fake)
    out = p.stdout + p.stderr
    bad = ["rc=%d" % p.returncode] if p.returncode else []
    bad += ["missing %s" % t for t in ("x86_64-w64-windows-gnu", str(fake / "usr")) if t not in out]
    bad += ["unexpected %s" % t for t in ("x86_64-unknown-windows", "windows-msvc", '"-faddrsig"') if t in out]
    bad += ["missing lib/zig/include"] if "lib/zig/include" not in out else []
    bad += ["unexpected lib/clang/"] if "lib/clang/" in out else []
    results.append(_sysroot_case("compile", not bad, out[:500], " ".join(bad)))
    fakecl = Path(td, "fakeclang")
    fakecl.write_text('#!/bin/sh\necho "FAKECLANG $*"\n')
    fakecl.chmod(0o755)
    env = dict(os.environ, ZIG_MINGW_SYSROOT=str(fake), ZIG_MINGW_CLANG=str(fakecl))
    p = subprocess.run([str(cc), "-c", "hello.c"], cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)
    ok = p.returncode == 0 and "FAKECLANG --target=x86_64-w64-mingw32 --sysroot=" in p.stdout
    ok = ok and "-resource-dir" not in p.stdout
    results.append(_sysroot_case("clang-override", ok, p.stdout[:300] + p.stderr[:300]))
    p = _run_sysroot(cc, td, ["-###", "-c", "hello.c", "-faddrsig"], fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and "-faddrsig" in out and "-fno-addrsig" not in out
    results.append(_sysroot_case("addrsig-optin", ok, out[:500]))
    link = ["-###", "hello.o", "-o", "hello.exe", "-Wl,--hash-size=31,--image-base=0x10000"]
    link += ["-Xlinker", "--reduce-memory-overheads", "-lucrt", "-lmsvcrt"]
    p = _run_sysroot(cc, td, link, fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and all(s in out for s in ("ld.lld", "-lucrt", "--image-base"))
    ok = ok and "--hash-size" not in out and "--reduce-memory-overheads" not in out
    results.append(_sysroot_case("link", ok, out[:500]))
    base = ["-###", "hello.o", "-o", "hello.exe"]
    p = _run_sysroot(cc, td, base + ["-Wl,--hash-size,31", "-lucrt"], fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and "ld.lld" in out and "--hash-size" not in out
    results.append(_sysroot_case("hash-size-split", ok and "31" not in re.findall(r'"([^"]*)"', out), out[:500]))
    p = _run_sysroot(cc, td, base + ["-Wl,--hash-size", "-Wl,31", "-lucrt"], fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and "ld.lld" in out and "--hash-size" not in out
    results.append(_sysroot_case("hash-size-split-wl", ok and "31" not in re.findall(r'"([^"]*)"', out), out[:500]))
    p = _run_sysroot(cc, td, base + ["-Xlinker", "--hash-size", "-Xlinker", "31", "-lucrt"], fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and "ld.lld" in out and "--hash-size" not in out
    results.append(_sysroot_case("hash-size-xlinker", ok and "31" not in re.findall(r'"([^"]*)"', out), out[:500]))
    p = _run_sysroot(cc, td, base + ["-Wl,", "-lucrt"], fake)
    out = p.stdout + p.stderr
    results.append(_sysroot_case("empty-wl", p.returncode == 0 and "ld.lld" in out and "-Wl," not in out, out[:500]))
    p = _run_sysroot(cc, td, base + ["-target"], fake)
    out = p.stdout + p.stderr
    ok = p.returncode == 0 and "ld.lld" in out and "-target" not in re.findall(r'"([^"]*)"', out)
    results.append(_sysroot_case("trailing-target", ok, out[:500]))
    p = _run_sysroot(cc, td, ["-c", "hello.c", "--target=i686-w64-mingw32"], fake)
    results.append(_sysroot_case("arch", p.returncode != 0 and "x86_64 only" in p.stderr, p.stderr[:300]))
    cxx = cc.parent / (PREFIX_NAME + "g++")
    p = _run_sysroot(cxx, td, ["-c", "hello.c"], fake)
    ok = p.returncode != 0 and "libstdcxx-devel_win-64" in p.stderr
    results.append(_sysroot_case("cxx-missing-libstdcxx", ok, p.stderr[:300]))
    results.append(_check_gcc_libdir(cc, td, fake, base))
    results.append(_check_cxx_argv(cxx, td, fake, base))
    return all(results)


def _check_cxx_argv(cxx, td, fake, base):
    gdir = fake.parents[1] / "lib" / "gcc" / "x86_64-w64-mingw32" / "16.2.0"
    (gdir / "include" / "c++").mkdir(parents=True, exist_ok=True)

    fakecl = Path(td, "argvclang")
    fakecl.write_text('#!/bin/sh\nfor a in "$@"; do echo "ARG:$a"; done\n')
    fakecl.chmod(0o755)
    env = dict(os.environ, ZIG_MINGW_SYSROOT=str(fake), ZIG_MINGW_CLANG=str(fakecl))

    def argv(args):
        p = subprocess.run([str(cxx)] + args, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)
        return p.returncode, [x[4:] for x in p.stdout.splitlines() if x.startswith("ARG:")]

    bad = []
    flags = ["--driver-mode=g++", "-nostdlib++", "-I%s/include/c++" % gdir, "-I%s/include/c++/x86_64-w64-mingw32" % gdir]
    rc, a = argv(["-c", "hello.c", "-o", "x.o"])
    bad += ["compile rc=%d" % rc] if rc else []
    bad += ["compile lacks %s" % f for f in flags if f not in a]
    bad += ["libstdc++ on -c"] if any("libstdc++" in x for x in a) else []
    rc, a = argv(base[1:])
    bad += ["link rc=%d" % rc] if rc else []
    bad += ["link lacks %s" % f for f in flags if f not in a]
    bad += ["link lacks libstdc++.dll.a"] if "%s/libstdc++.dll.a" % gdir not in a else []
    rc, a = argv(base[1:] + ["-static"])
    bad += ["static rc=%d" % rc] if rc else []
    bad += ["static lacks libstdc++.a"] if "%s/libstdc++.a" % gdir not in a else []
    bad += ["static has dll.a"] if any(x.endswith("libstdc++.dll.a") for x in a) else []
    return _sysroot_case("cxx-argv", not bad, "", " ".join(bad))


def _check_gcc_libdir(cc, td, fake, base):
    def lflags(args):
        p = _run_sysroot(cc, td, args, fake)
        return p.returncode, [a for a in re.findall(r'"([^"]*)"', p.stdout + p.stderr) if a.startswith("-L")]

    gccdir = fake.parents[1] / "lib" / "gcc" / "x86_64-w64-mingw32"
    rc, ls = lflags(base)
    ok = rc == 0 and not any("gcc" in a for a in ls)
    bad = [] if ok else ["-L injected with dir absent"]
    for ver in ("9.4.0", "16.2.0"):
        (gccdir / ver).mkdir(parents=True, exist_ok=True)
        (gccdir / ver / "libgcc.a").write_bytes(b"")
    rc, ls = lflags(base + ["-L/user/lib"])
    want = "-L%s" % (gccdir / "16.2.0")
    bad += ["rc=%d" % rc] if rc else []
    bad += ["missing %s (got %s)" % (want, ls)] if want not in ls else []
    bad += ["user -L not before gcc -L"] if want in ls and "-L/user/lib" in ls and ls.index("-L/user/lib") > ls.index(want) else []
    rc, ls = lflags(["-c", "hello.c", "-o", "x.o"])
    bad += ["-L injected with -c"] if any("gcc" in a for a in ls) else []
    return _sysroot_case("gcc-libdir", not bad, "", " ".join(bad))


def _check_baked_gnu(cc, td):
    Path(td, "t.c").write_text(C_SRC)
    env = {k: v for k, v in os.environ.items() if k != "ZIG_WIN_ABI"}
    proc = subprocess.run([str(cc), "-###", "-c", "t.c"], cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)
    out = proc.stdout + proc.stderr
    if proc.returncode != 0 or "windows-gnu" not in out or "windows-msvc" in out:
        print("MINGW-WRAP baked-gnu: FAIL rc=%d" % proc.returncode)
        print("\n".join(out.splitlines()[:STDERR_LINES]))
        return False
    print("MINGW-WRAP baked-gnu: PASS <triplet>-zig-cc targets windows-gnu")
    return True


def main():
    global ARCH, PREFIX_NAME
    bindir = _bin_dir()
    if bindir is None:
        print("MINGW-WRAP: FAIL neither PREFIX nor CONDA_PREFIX set")
        return 1
    triplet_cc = sorted(bindir.glob("*-pc-windows-msvc-zig-cc"))
    if not triplet_cc:
        print("MINGW-WRAP env: FAIL no <triplet>-zig-cc in %s" % bindir)
        return 1
    ARCH = triplet_cc[0].name.split("-", 1)[0]
    if ARCH not in PE_MACHINE:
        print("MINGW-WRAP env: FAIL unknown arch %r" % ARCH)
        return 1
    PREFIX_NAME = "%s-w64-mingw32-" % ARCH
    print("MINGW-WRAP arch: %s" % ARCH)
    ok_names = _check_names(bindir)
    with tempfile.TemporaryDirectory() as td:
        ok_link = _check_link("alias", bindir / (PREFIX_NAME + "gcc"), td, check_dynbase=True)
    with tempfile.TemporaryDirectory() as td:
        ok_ubsan = _check_ubsan(bindir / (PREFIX_NAME + "gcc"), td)
    with tempfile.TemporaryDirectory() as td:
        ok_sysroot = _check_sysroot(bindir / (PREFIX_NAME + "gcc"), td)
    with tempfile.TemporaryDirectory() as td:
        ok_env = _check_link("ZIG_WIN_ABI", triplet_cc[0], td, {"ZIG_WIN_ABI": "gnu"}, check_dynbase=True)
    ok_baked = True
    if os.environ.get("ZIG_TEST_GNU_VARIANT"):
        with tempfile.TemporaryDirectory() as td:
            ok_baked = _check_baked_gnu(triplet_cc[0], td)
    return 0 if (ok_names and ok_link and ok_ubsan and ok_env and ok_sysroot and ok_baked) else 1


if __name__ == "__main__":
    sys.exit(main())
