"""Probe: unix-hosted win-64 x86_64-w64-mingw32-{gcc,...} aliases target x86_64-windows-gnu.

Links hello.c with GNU-ld PE flags the wrapper must drop or tolerate, checks the
PE magic and that vcruntime140.dll is NOT imported (proves the gnu ABI), and
checks the names that binutils_impl_win-64 owns are not shipped.
"""

import os
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path

TIMEOUT_S = 900
STDERR_LINES = 20
DYNAMIC_BASE = 0x0040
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
            print("MINGW-WRAP names: FAIL %s%s must not ship (binutils_impl_win-64 owns it)" % (PREFIX_NAME, tool))
            ok = False
    if ok:
        print("MINGW-WRAP names: PASS")
    return ok


def _dll_characteristics(exe):
    data = Path(exe).read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe : pe + 4] != b"PE\0\0":
        return None
    # optional header follows the 4-byte signature + 20-byte COFF header;
    # DllCharacteristics is at offset 70 for both PE32 and PE32+
    return struct.unpack_from("<H", data, pe + 24 + 70)[0]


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
    print("MINGW-WRAP %s pe: PASS" % label)
    if check_dynbase:
        dllc = _dll_characteristics(exe)
        if dllc is None or dllc & DYNAMIC_BASE:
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
    explicit = _compile_obj(cc, td, ["--target=x86_64-windows-gnu"])
    if explicit is None:
        return False
    if UBSAN_MARK in explicit:
        print("MINGW-WRAP ubsan: FAIL --target=x86_64-windows-gnu compile references %r" % UBSAN_MARK)
        return False
    Path(td, "ub.c").write_text(HDR_SRC)
    bare = _compile_obj(cc, td, ["--target=x86_64-unknown-windows"])
    if bare is None:
        return False
    if UBSAN_MARK in bare:
        print("MINGW-WRAP ubsan: FAIL --target=x86_64-unknown-windows compile references %r" % UBSAN_MARK)
        return False
    print("MINGW-WRAP ubsan: PASS default has no ubsan refs; explicit -fsanitize=undefined does")
    print("MINGW-WRAP abi-less target: PASS --target=x86_64-unknown-windows compiles windows.h, no ubsan refs")
    return True


def main():
    bindir = _bin_dir()
    if bindir is None:
        print("MINGW-WRAP: FAIL neither PREFIX nor CONDA_PREFIX set")
        return 1
    ok_names = _check_names(bindir)
    with tempfile.TemporaryDirectory() as td:
        ok_link = _check_link("alias", bindir / (PREFIX_NAME + "gcc"), td, check_dynbase=True)
    with tempfile.TemporaryDirectory() as td:
        ok_ubsan = _check_ubsan(bindir / (PREFIX_NAME + "gcc"), td)
    triplet_cc = sorted(bindir.glob("*-windows-msvc-zig-cc"))
    if not triplet_cc:
        print("MINGW-WRAP env: FAIL no <triplet>-zig-cc in %s" % bindir)
        return 1
    with tempfile.TemporaryDirectory() as td:
        ok_env = _check_link("ZIG_WIN_ABI", triplet_cc[0], td, {"ZIG_WIN_ABI": "gnu"}, check_dynbase=True)
    return 0 if (ok_names and ok_link and ok_ubsan and ok_env) else 1


if __name__ == "__main__":
    sys.exit(main())
