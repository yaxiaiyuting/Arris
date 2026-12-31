#!/usr/bin/env python3
"""Compare this preview's two-level Qt references against its bundled exports."""
import argparse
from pathlib import Path
import re
import subprocess

from verify_preview import CPUS, verify


def output(*args):
    return subprocess.check_output(args, text=True)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("app", type=Path)
    cli.add_argument("--arch", choices=CPUS, required=True)
    args = cli.parse_args()
    root = args.app / "Contents"
    report = {}
    verify(args.app, args.arch, report)
    definitions = {}
    for item in report:
        path = root / item
        if item.startswith("Frameworks/"):
            definitions[path.name] = set(output("llvm-nm", "-gUj", path).splitlines())
    total = 0
    missing = []
    for item in report:
        path = root / item
        if output("llvm-lipo", "-archs", path).strip() != args.arch:
            raise ValueError(f"unexpected CPU in {path}")
        for line in output("llvm-nm", "-um", path).splitlines():
            ref = re.search(r"external (\S+) \(from (Qt\w+)\)", line)
            if ref:
                total += 1
                if ref[1] not in definitions.get(ref[2], set()):
                    missing.append((item, ref[1], ref[2]))
    if not total or missing or len(definitions) != 8:
        raise ValueError(f"{total} Qt references, missing {missing[:5]}")
    print(args.arch, len(definitions), "Qt frameworks,", len(report), "Mach-O images,",
          total, "Qt imports,", len(missing), "unmatched")


if __name__ == "__main__":
    main()
