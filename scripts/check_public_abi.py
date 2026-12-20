#!/usr/bin/env python3
"""W7-A01 — guard that the mobile ABI inventory matches the public headers.

Mobile facades may call only the approved ef_* functions (ADR-0011). This check
reads every EF_API declaration in core/include/edgeflow/*.h and compares it with
docs/mobile/abi-inventory.txt; a missing, extra or duplicated name fails, so no
invented function name can reach a binding and no exported function can be
forgotten from the boundary contract.
"""
from __future__ import annotations

import argparse
import re
import sys
from pathlib import Path

# EF_API <return type> ef_name( ... ); — declarations may span several lines.
DECLARATION = re.compile(r"EF_API\b[^;]*?\b(ef_[a-z0-9_]+)\s*\(", re.S)


def declared_functions(include_dir: Path) -> dict[str, str]:
    found: dict[str, str] = {}
    for header in sorted(include_dir.glob("*.h")):
        text = header.read_text(encoding="utf-8")
        for match in DECLARATION.finditer(text):
            found.setdefault(match.group(1), header.name)
    return found


def load_inventory(path: Path) -> list[str]:
    names: list[str] = []
    for raw in path.read_text(encoding="utf-8").splitlines():
        line = raw.split("#", 1)[0].strip()
        if line:
            names.append(line)
    return names


def main(argv=None) -> int:
    root = Path(__file__).resolve().parents[1]
    parser = argparse.ArgumentParser(description="Compare the mobile ABI inventory with public headers")
    parser.add_argument("--include-dir", default=str(root / "core" / "include" / "edgeflow"))
    parser.add_argument("--inventory", default=str(root / "docs" / "mobile" / "abi-inventory.txt"))
    args = parser.parse_args(argv)

    declared = declared_functions(Path(args.include_dir))
    inventory = load_inventory(Path(args.inventory))
    print(
        f"public ABI: {len(declared)} EF_API declaration(s) in headers, "
        f"{len(inventory)} name(s) in inventory"
    )

    failed = False
    duplicates = sorted({name for name in inventory if inventory.count(name) > 1})
    if duplicates:
        print(f"duplicate names in inventory: {', '.join(duplicates)}", file=sys.stderr)
        failed = True

    declared_not_listed = sorted(set(declared) - set(inventory))
    if declared_not_listed:
        print(
            "declared in public headers but missing from docs/mobile/abi-inventory.txt:",
            file=sys.stderr,
        )
        for name in declared_not_listed:
            print(f"  - {name} ({declared[name]})", file=sys.stderr)
        failed = True

    listed_not_declared = sorted(set(inventory) - set(declared))
    if listed_not_declared:
        print(
            "listed in docs/mobile/abi-inventory.txt but not declared in any public header:",
            file=sys.stderr,
        )
        for name in listed_not_declared:
            print(f"  - {name}", file=sys.stderr)
        failed = True

    if failed:
        return 1
    print(f"Public ABI inventory OK: {len(inventory)} approved functions match the headers")
    return 0


if __name__ == "__main__":
    sys.exit(main())
