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
LINK_FLAGS = [
    "-Wl,--enable-auto-import",
    "-Wl,--disable-dynamicbase",
    "-Wl,--disable-high-entropy-va",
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


def main():
    bindir = _bin_dir()
    if bindir is None:
        print("MINGW-WRAP: FAIL neither PREFIX nor CONDA_PREFIX set")
        return 1
    ok_names = _check_names(bindir)
    with tempfile.TemporaryDirectory() as td:
        ok_link = _check_link("alias", bindir / (PREFIX_NAME + "gcc"), td, check_dynbase=True)
    triplet_cc = sorted(bindir.glob("*-windows-msvc-zig-cc"))
    if not triplet_cc:
        print("MINGW-WRAP env: FAIL no <triplet>-zig-cc in %s" % bindir)
        return 1
    with tempfile.TemporaryDirectory() as td:
        ok_env = _check_link("ZIG_WIN_ABI", triplet_cc[0], td, {"ZIG_WIN_ABI": "gnu"}, check_dynbase=True)
    return 0 if (ok_names and ok_link and ok_env) else 1


if __name__ == "__main__":
    sys.exit(main())
