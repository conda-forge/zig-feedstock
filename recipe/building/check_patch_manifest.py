#!/usr/bin/env python3
"""Drift guard: recipe.yaml source.patches vs PATCH_MANIFEST.yaml vs patches/ on disk.

Exit 0 on success (prints per-selector counts); exit 1 with one line per problem.
"""
import re
import sys
from collections import Counter
from pathlib import Path

import yaml

RECIPE = Path(__file__).resolve().parent.parent
DOCS = ("PATCH_MANIFEST.yaml", "PATCH_MAINTENANCE.md", "NOTES.md")
# Whole filename token ending exactly in _LLM_REFERENCE.md.
LLM_REF = re.compile(r"(?<![\w.-])[\w.-]*_LLM_REFERENCE\.md(?![\w-]|\.\w)")
# Recipe-side file types only; upstream refs (.zig, .c, .h, .S, ...) stay allowed.
LINE_REF = re.compile(r"[\w./-]+\.(?:yaml|yml|sh|py|md|bat|ps1|toml|txt)(?::L?\d+|#L\d+)(?!\w)")
PPC_DIR = "patches/ppc64le/"
# Composed conditions (set of (name, positive) literals) -> manifest selector.
SELECTORS = {
    frozenset(): "unconditional",
    frozenset({("linux", True)}): "linux",
    frozenset({("osx", True)}): "osx",
    frozenset({("unix", False)}): "not-unix",
}


def _literal(text):
    m = re.match(r"^not\s+(\w+)$", text.strip())
    return (m.group(1), False) if m else (text.strip(), True)


def _selector(cond, path, problems):
    sel = SELECTORS.get(frozenset(cond))
    if sel is None or len({n for n, _ in cond}) != len(cond):
        shown = " and ".join(n if pos else f"not {n}" for n, pos in cond)
        problems.append(f"recipe.yaml: {path}: condition '{shown}' does not map to a manifest selector")
        return "?"
    return sel


def _branch(node, label, cond, found, problems):
    if node is None:
        return
    if isinstance(node, str):
        _item(node, cond, found, problems)
    elif isinstance(node, list):
        _list(node, cond, found, problems)
    else:
        problems.append(f"recipe.yaml: unsupported '{label}' node of type {type(node).__name__} in patches")


def _item(path, cond, found, problems):
    if path in found:
        problems.append(f"recipe.yaml: duplicate patch {path}")
    found[path] = _selector(cond, path, problems)


def _list(items, cond, found, problems):
    for node in items:
        if isinstance(node, str):
            _item(node, cond, found, problems)
        elif isinstance(node, dict) and isinstance(node.get("if"), str) and set(node) <= {"if", "then", "else"}:
            name, pos = _literal(node["if"])
            _branch(node.get("then"), "then", cond + ((name, pos),), found, problems)
            _branch(node.get("else"), "else", cond + ((name, not pos),), found, problems)
        else:
            problems.append(f"recipe.yaml: unsupported node in patches list: {node!r}")


def _sources(node, cond, found, problems):
    if isinstance(node, list):
        for sub in node:
            _sources(sub, cond, found, problems)
    elif isinstance(node, dict) and set(node) <= {"if", "then", "else"} and isinstance(node.get("if"), str):
        name, pos = _literal(node["if"])
        _sources(node.get("then"), cond + ((name, pos),), found, problems)
        _sources(node.get("else"), cond + ((name, not pos),), found, problems)
    elif isinstance(node, dict):
        if "patches" in node:
            patches = node["patches"]
            if isinstance(patches, list):
                _list(patches, cond, found, problems)
            else:
                problems.append("recipe.yaml: source 'patches' is not a list")
    elif node is not None:
        problems.append(f"recipe.yaml: unsupported source node: {node!r}")


def recipe_patches(problems):
    data = yaml.safe_load((RECIPE / "recipe.yaml").read_text(encoding="utf-8"))
    if not isinstance(data, dict) or "source" not in data:
        problems.append("recipe.yaml: no 'source' found")
        return {}
    found = {}
    _sources(data["source"], (), found, problems)
    if not found:
        problems.append("recipe.yaml: no source patches found")
    return found


def manifest_rows(problems):
    data = yaml.safe_load((RECIPE / "PATCH_MANIFEST.yaml").read_text(encoding="utf-8"))
    rows = {}
    if not isinstance(data, list):
        problems.append("PATCH_MANIFEST.yaml: top level is not a list of rows")
        return rows
    for row in data:
        if not isinstance(row, dict) or not isinstance(row.get("file"), str):
            problems.append(f"PATCH_MANIFEST.yaml: row without a 'file' key: {row!r}")
            continue
        name = row["file"]
        if "NOT A PATCH" in name:
            continue
        key = "patches/" + name
        if key in rows:
            problems.append(f"PATCH_MANIFEST.yaml: duplicate row for {name}")
        rows[key] = row.get("selector")
    return rows


def _selector_problems(rec, man):
    out = []
    for p in sorted(rec.keys() & man.keys()):
        in_ppc = p.startswith(PPC_DIR)
        if man[p] == "linux-ppc64le":
            if rec[p] != "linux":
                out.append(f"{p}: manifest linux-ppc64le but recipe.yaml selector is {rec[p]} (need linux)")
            if not in_ppc:
                out.append(f"{p}: manifest linux-ppc64le but file is not under {PPC_DIR}")
        elif in_ppc:
            out.append(f"{p}: under {PPC_DIR} but manifest selector is {man[p]} (need linux-ppc64le)")
        elif rec[p] != man[p]:
            out.append(f"{p}: selector mismatch (recipe.yaml={rec[p]}, manifest={man[p]})")
    return out


def main():
    problems = []
    rec = recipe_patches(problems)
    man = manifest_rows(problems)
    disk = {p.relative_to(RECIPE).as_posix() for p in (RECIPE / "patches").rglob("*") if p.is_file()}

    for p in sorted(rec.keys() - man.keys()):
        problems.append(f"{p}: in recipe.yaml but has no PATCH_MANIFEST.yaml row")
    for p in sorted(man.keys() - rec.keys()):
        problems.append(f"{p}: PATCH_MANIFEST.yaml row but not in recipe.yaml source.patches")
    problems.extend(_selector_problems(rec, man))
    for p in sorted(disk - rec.keys()):
        problems.append(f"{p}: on disk but not listed in recipe.yaml (orphan)")
    for p in sorted(rec.keys() - disk):
        problems.append(f"{p}: listed in recipe.yaml but missing on disk")
    for name in DOCS:
        text = (RECIPE / name).read_text(encoding="utf-8")
        for n, ln in enumerate(text.splitlines(), 1):
            if LLM_REF.search(ln):
                problems.append(f"{name}:{n}: cites an untracked *_LLM_REFERENCE.md file")
            for m in LINE_REF.finditer(ln):
                problems.append(f"{name}:{n}: line-number reference {m.group(0)}; use a stable anchor")

    if problems:
        for msg in problems:
            print(f"check_patch_manifest: {msg}", file=sys.stderr)
        return 1
    labels = ["linux-ppc64le" if s == "linux" and p.startswith(PPC_DIR) else s for p, s in rec.items()]
    counts = Counter(labels)
    summary = ", ".join(f"{k}={counts[k]}" for k in sorted(counts))
    print(f"check_patch_manifest: OK, {len(rec)} patches ({summary})")
    return 0


if __name__ == "__main__":
    sys.exit(main())
