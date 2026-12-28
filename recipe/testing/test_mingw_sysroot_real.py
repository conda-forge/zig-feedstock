"""Probe: x86_64-w64-mingw32-cc in ZIG_MINGW_SYSROOT mode against the real conda-forge mingw sysroot.

Links a C program that needs libgcc (__udivti3), checks the PE and its imports (UCRT, no
msvcrt/vcruntime/libgcc_s), that the gcc libdir is link-only, and C++ dynamic and -static links.
Runs the static C++ exe under wine only when wine is on PATH. Skips unless the gnu x86_64 variant and the sysroot are present.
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
PE_AMD64 = 0x8664
TRIPLET = "x86_64-w64-mingw32"
SRC = (
    "#include <stdio.h>\n"
    "int main(int argc, char **argv) {\n"
    "    unsigned __int128 a = (unsigned __int128)argc << 100;\n"
    "    unsigned __int128 b = (unsigned __int128)argc + 3;\n"
    '    printf("hi %d %d\\n", (int)(a / b), argv != 0);\n'
    "    return 0;\n"
    "}\n"
)
EXC_MSG = "caught-boom"
CFUNC_SRC = "int cfunc(int x) { return x * 2; }\n"
CXX_SRC = (
    "#include <iostream>\n#include <stdexcept>\n#include <string>\n#include <vector>\n"
    'extern "C" int cfunc(int);\n'
    "int main() {\n"
    '    std::vector<std::string> v{"a", "b"};\n'
    "    try {\n"
    '        if (cfunc((int)v.size()) == 4) throw std::runtime_error("%s");\n'
    "    } catch (const std::runtime_error &e) {\n"
    '        std::cout << e.what() << std::endl;\n'
    "    }\n"
    "    return 0;\n"
    "}\n"
) % EXC_MSG
LINK_FLAGS = ["-O1", "-Wl,--hash-size=31", "-Wl,--disable-dynamicbase", "-fno-sanitize=undefined"]


def _pe_header(exe):
    """(Machine, DllCharacteristics), or None when not a PE image."""
    data = Path(exe).read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe : pe + 4] != b"PE\0\0":
        return None
    return struct.unpack_from("<H", data, pe + 4)[0], struct.unpack_from("<H", data, pe + 24 + 70)[0]


def _imports(exe, td):
    tool = shutil.which("llvm-readobj")
    cmd = [tool, "--coff-imports", exe] if tool else None
    if cmd is None:
        tool = shutil.which("llvm-objdump")
        cmd = [tool, "--private-headers", exe] if tool else None
    if cmd is None:
        return None
    proc = subprocess.run(cmd, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S)
    return proc.stdout.lower() if proc.returncode == 0 else None


def _run(cc, td, args, sysroot):
    env = dict(os.environ, ZIG_MINGW_SYSROOT=str(sysroot))
    return subprocess.run([str(cc)] + args, cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S, env=env)


def _report(name, bad, detail=""):
    print("MINGW-SYSROOT-REAL %s: %s" % (name, "FAIL " + "; ".join(bad) if bad else "PASS"))
    if bad and detail:
        print("\n".join(detail.splitlines()[:STDERR_LINES]))
    return not bad


def _check_exe(td, exe):
    bad = []
    if not exe.exists():
        return ["no %s" % exe.name]
    if exe.read_bytes()[:2] != b"MZ":
        return ["no MZ magic"]
    hdr = _pe_header(exe)
    if hdr is None or hdr[0] != PE_AMD64:
        return ["machine=%r (want 0x8664)" % (hdr and hdr[0])]
    if hdr[1] & DYNAMIC_BASE:
        bad.append("DynamicBase set (0x%04x)" % hdr[1])
    out = _imports(exe.name, td)
    if out is None:
        return bad + ["no llvm-readobj/llvm-objdump or it failed"]
    if "api-ms-win-crt" not in out and "ucrtbase" not in out:
        bad.append("no UCRT import")
    bad += ["imports %s" % d for d in ("msvcrt.dll", "vcruntime140", "libgcc_s_seh") if d in out]
    bad += ["ubsan symbol imported"] if "__ubsan" in out else []
    return bad


def _case_link(cc, td, sysroot):
    Path(td, "u128.c").write_text(SRC)
    p = _run(cc, td, ["u128.c", "-o", "u128.exe"] + LINK_FLAGS, sysroot)
    if p.returncode != 0:
        return _report("link-int128", ["rc=%d" % p.returncode], p.stderr)
    return _report("link-int128", _check_exe(td, Path(td, "u128.exe")))


def _case_libdir_link_only(cc, td, sysroot):
    p = _run(cc, td, ["-c", "-v", "u128.c", "-o", "u128.o"], sysroot)
    out = p.stdout + p.stderr
    bad = ["rc=%d" % p.returncode] if p.returncode else []
    gcc_l = [a for a in re.findall(r"-L\S*", out) if "lib/gcc/" + TRIPLET in a]
    bad += ["gcc -L on compile-only command: %s" % gcc_l] if gcc_l else []
    return _report("gcc-libdir-link-only", bad, p.stderr)


def _cxx_build(cc, td, sysroot, exe, extra):
    Path(td, "cfunc.c").write_text(CFUNC_SRC)
    Path(td, "hello.cpp").write_text(CXX_SRC)
    p = _run(cc, td, ["-c", "cfunc.c", "-o", "cfunc.o"], sysroot)
    if p.returncode != 0:
        return p
    cxx = cc.parent / (TRIPLET + "-c++")
    return _run(cxx, td, ["hello.cpp", "cfunc.o", "-o", exe] + extra + LINK_FLAGS, sysroot)


def _case_cxx_dynamic(cc, td, sysroot):
    p = _cxx_build(cc, td, sysroot, "cxxdyn.exe", [])
    if p.returncode != 0:
        return _report("cxx-dynamic", ["rc=%d" % p.returncode], p.stderr)
    bad = [b for b in _check_exe(td, Path(td, "cxxdyn.exe")) if "libgcc_s_seh" not in b]
    out = _imports("cxxdyn.exe", td) or ""
    bad += ["no %s import" % d for d in ("libstdc++-6.dll", "libgcc_s_seh-1.dll") if d not in out]
    return _report("cxx-dynamic", bad)


def _case_cxx_static(cc, td, sysroot):
    p = _cxx_build(cc, td, sysroot, "cxxstat.exe", ["-static"])
    if p.returncode != 0:
        return _report("cxx-static", ["rc=%d" % p.returncode], p.stderr)
    bad = [b for b in _check_exe(td, Path(td, "cxxstat.exe")) if "libgcc_s_seh" not in b]
    out = _imports("cxxstat.exe", td) or ""
    bad += ["imports %s" % d for d in ("libstdc++", "libgcc", "libwinpthread") if d in out]
    return _report("cxx-static", bad)


def _case_cxx_wine(td):
    wine = shutil.which("wine")
    if not wine:
        print("MINGW-SYSROOT-REAL cxx-wine: SKIP no wine on PATH")
        return True
    p = subprocess.run([wine, "cxxstat.exe"], cwd=td, capture_output=True, text=True, timeout=TIMEOUT_S)
    bad = [] if EXC_MSG in p.stdout else ["output lacks %r" % EXC_MSG]
    bad += ["rc=%d" % p.returncode] if p.returncode else []
    return _report("cxx-wine", bad, p.stdout + p.stderr)


def main():
    if os.environ.get("ZIG_TEST_GNU_VARIANT") != "1":
        print("SKIP mingw sysroot real link (not the gnu win-64 variant)")
        return 0
    prefix = os.environ.get("PREFIX") or os.environ.get("CONDA_PREFIX")
    if not prefix:
        print("MINGW-SYSROOT-REAL: FAIL neither PREFIX nor CONDA_PREFIX set")
        return 1
    sysroot = Path(prefix, TRIPLET, "sysroot")
    if not (sysroot / "usr" / "lib" / "crt2.o").exists():
        print("MINGW-SYSROOT-REAL: FAIL gnu variant but %s has no usr/lib/crt2.o" % sysroot)
        return 1
    cc = Path(prefix, "bin", TRIPLET + "-cc")
    if not cc.exists():
        print("MINGW-SYSROOT-REAL: FAIL missing %s" % cc)
        return 1
    with tempfile.TemporaryDirectory() as td:
        results = [_case_link(cc, td, sysroot)]
        results.append(_case_libdir_link_only(cc, td, sysroot))
        results.append(_case_cxx_dynamic(cc, td, sysroot))
        results.append(_case_cxx_static(cc, td, sysroot))
        results.append(_case_cxx_wine(td))
    return 0 if all(results) else 1


if __name__ == "__main__":
    sys.exit(main())
