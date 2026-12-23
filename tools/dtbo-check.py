#!/usr/bin/env python3
"""List the labels a dtbo overlay needs from its base dtb, and which ones a base lacks.

Usage: tools/dtbo-check.py DTBO_OR_IMG BASE_DTB [BASE_DTB ...]

DTBO_OR_IMG is either a dtbo partition dump / dtbo.img (Android DT table) or a single
overlay .dtbo. The bootloader merges the overlay into the base dtb by resolving the labels
listed in the overlay's `__fixups__` against the base's `__symbols__`. A missing label makes
the merge fail. This script reports exactly that, per overlay entry.

Exit status is 1 if any base lacks a label (the CI uses this as a gate).
"""
import importlib.util
import struct
import sys
from pathlib import Path

spec = importlib.util.spec_from_file_location("swap", Path(__file__).with_name("dtb-subtree-swap.py"))
swap = importlib.util.module_from_spec(spec)
spec.loader.exec_module(swap)

DT_TABLE_MAGIC = 0xD7B7AB1E
FDT_MAGIC = 0xD00DFEED


def overlays(blob: bytes) -> list[tuple[str, bytes]]:
    magic = struct.unpack(">I", blob[:4])[0]
    if magic == FDT_MAGIC:
        return [("overlay", blob[:struct.unpack(">I", blob[4:8])[0]])]
    if magic != DT_TABLE_MAGIC:
        raise SystemExit(f"neither a dt table nor an FDT (magic {magic:#x})")
    _, _, _, entry_size, count, entries_off = struct.unpack(">6I", blob[:24])
    out = []
    for i in range(count):
        size, off, ident, rev = struct.unpack(">4I", blob[entries_off + i * entry_size:entries_off + i * entry_size + 16])
        out.append((f"entry {i} (id {ident:#x}, rev {rev:#x}, {size:,} B)", blob[off:off + size]))
    return out


def needed_labels(overlay: bytes) -> list[str]:
    root, _ = swap.parse(overlay)
    fixups = root.child("__fixups__")
    return sorted(name for name, _ in fixups.props) if fixups else []


def base_labels(base: bytes) -> set[str]:
    root, _ = swap.parse(base)
    symbols = root.child("__symbols__")
    return {name for name, _ in symbols.props} if symbols else set()


def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    entries = overlays(Path(sys.argv[1]).read_bytes())
    bases = {Path(p).name: base_labels(Path(p).read_bytes()) for p in sys.argv[2:]}
    failed = False
    for title, fdt in entries:
        labels = needed_labels(fdt)
        print(f"{title}: needs {len(labels)} labels from the base")
        for name, have in bases.items():
            missing = [label for label in labels if label not in have]
            failed |= bool(missing)
            verdict = "OK, all labels present" if not missing else f"MISSING {len(missing)}"
            print(f"  vs {name:<28} {verdict}")
            for label in missing[:40]:
                print(f"       - {label}")
            if len(missing) > 40:
                print(f"       ... and {len(missing) - 40} more")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
