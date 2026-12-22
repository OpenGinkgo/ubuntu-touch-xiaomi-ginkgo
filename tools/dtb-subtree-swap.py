#!/usr/bin/env python3
"""Find which top-level devicetree node makes the bootloader reject our trinket.dtb.

Usage: tools/dtb-subtree-swap.py STOCK_TRINKET_DTB OUR_TRINKET_DTB OUT_DIR
Needs `dtc` (Debian: apt install device-tree-compiler).

Starts from the stock trinket dtb (known to boot) and, one variant at a time, replaces a
single top-level node with the one from OUR dtb. A variant the bootloader rejects names
the node that contains the culprit.

  Y0  stock, decompiled and recompiled unchanged     -> CONTROL, must be accepted
  Y1  stock with /firmware          taken from ours
  Y2  stock with /reserved-memory   taken from ours
  Y3  stock with /__symbols__       taken from ours  (labels used by the dtbo overlay)
  Y4  stock with /soc               taken from ours  (the big one)

Phandle numbers differ between the two trees, so the hybrids are not valid for the kernel:
they only answer "does the bootloader accept this dtb".
"""
import subprocess
import sys
from pathlib import Path

SWAPS = {"Y1_firmware": "firmware", "Y2_reserved_memory": "reserved-memory",
         "Y3_symbols": "__symbols__", "Y4_soc": "soc"}


def decompile(dtb: Path) -> list[str]:
    result = subprocess.run(["dtc", "-I", "dtb", "-O", "dts", str(dtb)], capture_output=True, text=True, check=True)
    return result.stdout.splitlines(keepends=True)


def top_level_nodes(lines: list[str]) -> dict[str, tuple[int, int]]:
    """Map node name -> (first line, one past last line) for children of the root node."""
    nodes, start, name = {}, None, None
    for i, line in enumerate(lines):
        if line.startswith("\t") and not line.startswith("\t\t"):
            stripped = line.strip()
            if stripped.endswith("{"):
                start, name = i, stripped[:-1].strip()
            elif stripped == "};" and start is not None:
                nodes[name] = (start, i + 1)
                start = None
    return nodes


def compile_dts(text: str, dest: Path) -> None:
    # -f: the hybrids mix two phandle numberings, so dtc reports duplicate phandles; that is fine here
    subprocess.run(["dtc", "-f", "-I", "dts", "-O", "dtb", "-o", str(dest)], input=text, text=True,
                   capture_output=True, check=True)


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    stock_path, ours_path, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    stock, ours = decompile(stock_path), decompile(ours_path)
    stock_nodes, our_nodes = top_level_nodes(stock), top_level_nodes(ours)

    compile_dts("".join(stock), out / "Y0_stock_roundtrip.dtb")
    print(f"{'variant':<24}{'bytes':>10}  swapped node")
    print(f"{'Y0_stock_roundtrip':<24}{(out / 'Y0_stock_roundtrip.dtb').stat().st_size:>10,}  (none: control)")
    for variant, node in SWAPS.items():
        if node not in stock_nodes or node not in our_nodes:
            print(f"{variant:<24}{'-':>10}  /{node} missing in one of the trees, skipped", file=sys.stderr)
            continue
        s0, s1 = stock_nodes[node]
        o0, o1 = our_nodes[node]
        hybrid = stock[:s0] + ours[o0:o1] + stock[s1:]
        compile_dts("".join(hybrid), out / f"{variant}.dtb")
        print(f"{variant:<24}{(out / f'{variant}.dtb').stat().st_size:>10,}  /{node}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
