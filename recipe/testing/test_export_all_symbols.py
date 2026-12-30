#!/usr/bin/env python3
"""Native Windows <triplet>-zig-cc.exe on the windows-gnu ABI: --export-all-symbols
(via -Wl, or -Xlinker) exports every global; plain -rdynamic does not."""

from __future__ import annotations

import os
import sys
import tempfile
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
if hasattr(sys.stderr, "reconfigure"):
    sys.stderr.reconfigure(encoding="utf-8", errors="replace")

from _test_utils import _build_is_win, _run, resolve_test_prefix, timed_out

LINK_TIMEOUT_S = 300
RUN_TIMEOUT_S = 60
SRC = """#include <stdio.h>
#include <windows.h>
int export_probe_global = 42;
void def_listed(void) {}
int main(void) {
    const char *names[] = {"export_probe_global", "def_listed"};
    HMODULE self = GetModuleHandleA(NULL);
    for (int i = 0; i < 2; i++)
        printf("%s=%d\\n", names[i], GetProcAddress(self, names[i]) != NULL);
    return 0;
}
"""
DEF = "EXPORTS\n    def_listed\n"

# (label, extra args, use .def, expected {name: exported})
CASES = [
    ("wl-export-all", ["-Wl,--export-all-symbols"], True,
     {"export_probe_global": True, "def_listed": True}),
    ("xlinker-export-all", ["-Xlinker", "--export-all-symbols"], False,
     {"export_probe_global": True}),
    ("rdynamic-only", ["-rdynamic"], True,
     {"export_probe_global": False, "def_listed": True}),
]


def _parse(stdout: str) -> dict[str, bool]:
    got: dict[str, bool] = {}
    for line in stdout.splitlines():
        name, sep, val = line.strip().partition("=")
        if sep:
            got[name] = val == "1"
    return got


def main() -> None:
    if not _build_is_win:
        print("SKIP: not a native Windows host")
        return
    host = os.environ.get("CONDA_ZIG_HOST", "")
    triplet = host.removesuffix("-zig") if host.endswith("-zig") else host
    wrapper = resolve_test_prefix("Library/bin") / "Library" / "bin" / f"{triplet}-zig-cc.exe"
    if not wrapper.is_file():
        sys.exit(f"FAIL: wrapper not found: {wrapper}")

    os.environ["ZIG_WIN_ABI"] = "gnu"
    failures: list[str] = []
    with tempfile.TemporaryDirectory() as td:
        src = Path(td) / "t.c"
        src.write_text(SRC)
        deffile = Path(td) / "t.def"
        deffile.write_text(DEF)
        for label, extra, use_def, expect in CASES:
            out = Path(td) / f"{label}.exe"
            cmd = [str(wrapper), str(src), *([str(deffile)] if use_def else []),
                   "-o", str(out), *extra]
            result = _run(cmd, cwd=td, timeout=LINK_TIMEOUT_S)
            if timed_out(result) or result.returncode != 0 or not out.is_file():
                print(f"FAIL: {label}: link rc={result.returncode}\n{result.stderr[:2000]}")
                failures.append(label)
                continue
            run = _run([str(out)], cwd=td, timeout=RUN_TIMEOUT_S)
            got = _parse(run.stdout or "")
            if timed_out(run) or run.returncode != 0 or any(
                    got.get(n) != v for n, v in expect.items()):
                print(f"FAIL: {label}: rc={run.returncode} got={got} want={expect}")
                failures.append(label)
                continue
            print(f"PASS: {label}")
    if failures:
        sys.exit("FAIL: " + ", ".join(failures))
    print("export all symbols: OK")


if __name__ == "__main__":
    main()
