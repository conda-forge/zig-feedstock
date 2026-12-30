#!/usr/bin/env python3
"""windows-gnu EXE links: an explicit --export-all-symbols reaches lld-link, so every
global lands in the export table (not only the .def names); plain -rdynamic does not."""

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

from _test_utils import _run, resolve_test_prefix, timed_out

LINK_TIMEOUT_S = 900
SRC = "int probe_def(void) { return 1; }\nint probe_auto(void) { return 2; }\nint main(void) { return 0; }\n"
DEF = "EXPORTS\n    probe_def\n"

# (label, extra args, uses .def, must export, must NOT export, exact export set or None)
CASES = [
    ("wl-export-all+def", ["-Wl,--export-all-symbols"], True, ["probe_def", "probe_auto"], [], None),
    ("xlinker-export-all", ["-Xlinker", "--export-all-symbols"], False, ["probe_auto"], [], None),
    ("rdynamic+def", ["-rdynamic"], True, ["probe_def"], ["probe_auto"], {"probe_def"}),
]


def _pe_export_names(path: Path) -> set[str]:
    """Names in a PE/PE32+ export directory; empty set if there is none."""
    d = path.read_bytes()
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        return set()
    nsec, optsize = struct.unpack_from("<H12xH", d, pe + 6)
    opt = pe + 24
    dd = opt + (0x70 if struct.unpack_from("<H", d, opt)[0] == 0x20B else 0x60)
    exp_rva = struct.unpack_from("<I", d, dd)[0]
    if not exp_rva:
        return set()
    secs = opt + optsize

    def off(rva: int) -> int:
        for i in range(nsec):
            vsize, va, rawsize, raw = struct.unpack_from("<4I", d, secs + 40 * i + 8)
            if va <= rva < va + max(vsize, rawsize):
                return rva - va + raw
        raise ValueError(f"RVA {rva:#x} not in any section")

    nnames, names_rva = struct.unpack_from("<I4xI", d, off(exp_rva) + 24)
    names = set()
    for i in range(nnames):
        s = off(struct.unpack_from("<I", d, off(names_rva) + 4 * i)[0])
        names.add(d[s:d.index(b"\0", s)].decode("ascii", "replace"))
    return names


def _find_wrapper() -> Path:
    host = os.environ.get("CONDA_ZIG_HOST", "")
    triplet = host.removesuffix("-zig") if host.endswith("-zig") else host
    return resolve_test_prefix("Library/bin") / "Library" / "bin" / f"{triplet}-zig-cc.exe"


def main() -> None:
    wrapper = _find_wrapper()
    if not wrapper.is_file():
        sys.exit(f"FAIL: wrapper not found: {wrapper}")

    os.environ["ZIG_WIN_ABI"] = "gnu"
    failures: list[str] = []
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "t.c"
        src.write_text(SRC)
        deffile = Path(td) / "t.def"
        deffile.write_text(DEF)
        for label, extra, use_def, want, forbid, exact in CASES:
            out = Path(td) / f"{label}.exe"
            cmd = [str(wrapper), str(src), *([str(deffile)] if use_def else []), "-o", str(out), *extra]
            result = _run(cmd, cwd=td, timeout=LINK_TIMEOUT_S)
            if timed_out(result) or result.returncode != 0 or not out.is_file():
                print(f"FAIL: {label}: rc={result.returncode}\n{result.stderr[:2000]}")
                failures.append(label)
                continue
            names = _pe_export_names(out)
            missing = [n for n in want if n not in names]
            extra_names = [n for n in forbid if n in names]
            if missing or extra_names or (exact is not None and names != exact):
                print(f"FAIL: {label}: missing={missing} unexpected={extra_names} exports={sorted(names)[:20]}")
                failures.append(label)
                continue
            print(f"PASS: {label}")
    if failures:
        sys.exit("FAIL: " + ", ".join(failures))
    print("mingw export-all-symbols: OK")


if __name__ == "__main__":
    main()
