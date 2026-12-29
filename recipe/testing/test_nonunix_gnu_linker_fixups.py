#!/usr/bin/env python3
"""Native Windows <triplet>-zig-cc.exe on the windows-gnu ABI: GNU-ld-only linker
args (win_gnu_fixups.h) must not reach zig. -Wl,--disable-dynamicbase links and,
on x86_64, clears the DYNAMIC_BASE bit; on aarch64 the flag is dropped."""

from __future__ import annotations

import os
import struct
import sys
import tempfile
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

from _test_utils import _build_is_win, _run, resolve_test_prefix, timed_out

DYNAMIC_BASE = 0x0040
LINK_TIMEOUT_S = 300
SRC = "int main(void) { return 0; }\n"

# (label, extra args, expect DYNAMIC_BASE cleared on x86_64)
CASES = [
    ("wl-dynbase", ["-Wl,--disable-dynamicbase"], True),
    ("wl-list", ["-Wl,--hash-size=7,--disable-dynamicbase,--disable-high-entropy-va"], True),
    ("xlinker-dynbase", ["-Xlinker", "--disable-dynamicbase"], True),
    ("gnu-ld-only", ["-Xlinker", "--hash-size", "-Xlinker", "31",
                     "-Wl,--reduce-memory-overheads", "-lucrt", "-lchkstk_ms"], False),
    ("wl-hash-size-split", ["-Wl,--hash-size", "-Wl,31"], False),
    ("abi-less-target", ["-target", "{arch}-windows", "-Wl,--reduce-memory-overheads"], False),
]


def _dll_characteristics(exe: Path) -> int | None:
    data = exe.read_bytes()
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        return None
    return struct.unpack_from("<H", data, pe + 24 + 70)[0]


def main() -> None:
    if not _build_is_win:
        print("SKIP: not a native Windows host")
        return
    host = os.environ.get("CONDA_ZIG_HOST", "")
    triplet = host.removesuffix("-zig") if host.endswith("-zig") else host
    arch = triplet.split("-")[0]
    wrapper = resolve_test_prefix("Library/bin") / "Library" / "bin" / f"{triplet}-zig-cc.exe"
    if not wrapper.is_file():
        sys.exit(f"FAIL: wrapper not found: {wrapper}")

    os.environ["ZIG_WIN_ABI"] = "gnu"
    failures: list[str] = []
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "t.c"
        src.write_text(SRC)
        # positive control: is DYNAMIC_BASE set by default? If not, the clear-bit check proves nothing.
        base_exe = Path(td) / "baseline.exe"
        base = _run([str(wrapper), str(src), "-o", str(base_exe)], cwd=td, timeout=LINK_TIMEOUT_S)
        if timed_out(base) or base.returncode != 0 or not base_exe.is_file():
            sys.exit(f"FAIL: baseline link: rc={base.returncode}\n{base.stderr[:2000]}")
        base_dc = _dll_characteristics(base_exe)
        discriminating = base_dc is not None and bool(base_dc & DYNAMIC_BASE)
        if arch == "x86_64" and not discriminating:
            print(f"NOTE: baseline DYNAMIC_BASE not set (DllCharacteristics={base_dc}); "
                  "clear-bit check is non-discriminating, asserting link success only")
        for label, extra, check_bit in CASES:
            out = Path(td) / f"{label}.exe"
            extra = [a.format(arch=arch) for a in extra]
            result = _run([str(wrapper), str(src), "-o", str(out), *extra], cwd=td,
                          timeout=LINK_TIMEOUT_S)
            if timed_out(result) or result.returncode != 0 or not out.is_file():
                print(f"FAIL: {label}: rc={result.returncode}\n{result.stderr[:2000]}")
                failures.append(label)
                continue
            if check_bit and arch == "x86_64" and discriminating:
                dc = _dll_characteristics(out)
                if dc is None or dc & DYNAMIC_BASE:
                    print(f"FAIL: {label}: DYNAMIC_BASE set (DllCharacteristics={dc})")
                    failures.append(label)
                    continue
            print(f"PASS: {label}")
    if failures:
        sys.exit("FAIL: " + ", ".join(failures))
    print("nonunix gnu linker fixups: OK")


if __name__ == "__main__":
    main()
