#!/usr/bin/env python3
"""Find which devicetree node makes the bootloader reject our trinket.dtb.

Usage: tools/dtb-subtree-swap.py STOCK_TRINKET_DTB OUR_TRINKET_DTB OUT_DIR

Works on the binary FDT directly (no dtc needed, no text round trip). Starts from the stock
trinket dtb (known to boot) and, one variant at a time, replaces a single node with the one
from OUR dtb. A variant the bootloader rejects names the node that contains the culprit.

  Y0  stock, parsed and re-serialised unchanged      -> CONTROL, must be accepted
  Y1  /firmware          taken from ours
  Y2  /reserved-memory   taken from ours
  Y3  /__symbols__       taken from ours  (labels used by the dtbo overlay)
  Y4  /soc               taken from ours  (the big one)
  Y5.. every second-level child of /soc that differs, one per variant, with --soc

Phandle numbers differ between the two trees, so the hybrids are not valid for the kernel:
they only answer "does the bootloader accept this dtb".
"""
import struct
import sys
from pathlib import Path

BEGIN, END, PROP, NOP, END_ALL = 1, 2, 3, 4, 9
TOP_SWAPS = {"Y1_firmware": "firmware", "Y2_reserved_memory": "reserved-memory",
             "Y3_symbols": "__symbols__", "Y4_soc": "soc"}


class Node:
    def __init__(self, name: str):
        self.name = name
        self.props: list[tuple[str, bytes]] = []
        self.children: list["Node"] = []

    def child(self, name: str) -> "Node | None":
        return next((c for c in self.children if c.name == name), None)

    def signature(self) -> tuple:
        """Content ignoring phandle values, to tell real differences from renumbering."""
        return (tuple((n, v) for n, v in self.props if n not in ("phandle", "linux,phandle")),
                tuple((c.name, c.signature()) for c in self.children))


def parse(blob: bytes) -> tuple[Node, int]:
    _, _, off_struct, off_strings, _, _, _, boot_cpu = struct.unpack(">8I", blob[:32])
    pos, stack, root = off_struct, [], None
    while True:
        tag = struct.unpack(">I", blob[pos:pos + 4])[0]
        pos += 4
        if tag == BEGIN:
            end = blob.index(b"\0", pos)
            node = Node(blob[pos:end].decode())
            pos = (end + 4) & ~3
            if stack:
                stack[-1].children.append(node)
            else:
                root = node
            stack.append(node)
        elif tag == END:
            stack.pop()
        elif tag == PROP:
            length, name_off = struct.unpack(">II", blob[pos:pos + 8])
            pos += 8
            value = blob[pos:pos + length]
            pos = (pos + length + 3) & ~3
            start = off_strings + name_off
            stack[-1].props.append((blob[start:blob.index(b"\0", start)].decode(), value))
        elif tag == END_ALL:
            return root, boot_cpu
        elif tag != NOP:
            raise ValueError(f"bad FDT tag {tag}")


def serialise(root: Node, boot_cpu: int) -> bytes:
    strings, offsets, struct_block = bytearray(), {}, bytearray()

    def emit(node: Node) -> None:
        struct_block.extend(struct.pack(">I", BEGIN))
        name = node.name.encode() + b"\0"
        struct_block.extend(name + b"\0" * (-len(name) % 4))
        for pname, value in node.props:
            if pname not in offsets:
                offsets[pname] = len(strings)
                strings.extend(pname.encode() + b"\0")
            struct_block.extend(struct.pack(">III", PROP, len(value), offsets[pname]))
            struct_block.extend(value + b"\0" * (-len(value) % 4))
        for child in node.children:
            emit(child)
        struct_block.extend(struct.pack(">I", END))

    emit(root)
    struct_block.extend(struct.pack(">I", END_ALL))
    rsvmap = b"\0" * 16                      # empty memory reservation block
    off_rsv = 40
    off_struct = off_rsv + len(rsvmap)
    off_strings = off_struct + len(struct_block)
    total = off_strings + len(strings)
    header = struct.pack(">10I", 0xD00DFEED, total, off_struct, off_strings, off_rsv,
                         17, 16, boot_cpu, len(strings), len(struct_block))
    return header + rsvmap + bytes(struct_block) + bytes(strings)


def swapped(base: Node, donor: Node, path: list[str]) -> Node:
    """Copy of `base` where the node at `path` is replaced by the one from `donor`."""
    def rebuild(node: Node, src: Node, rest: list[str]) -> Node:
        copy = Node(node.name)
        copy.props = list(node.props)
        for child in node.children:
            if rest and child.name == rest[0]:
                donor_child = src.child(child.name)
                copy.children.append(donor_child if len(rest) == 1 else rebuild(child, donor_child, rest[1:]))
            else:
                copy.children.append(child)
        return copy
    return rebuild(base, donor, path)


def main() -> int:
    args = [a for a in sys.argv[1:] if a != "--soc"]
    if len(args) != 3:
        print(__doc__)
        return 2
    with_soc = "--soc" in sys.argv
    stock_root, boot_cpu = parse(Path(args[0]).read_bytes())
    ours_root, _ = parse(Path(args[1]).read_bytes())
    out = Path(args[2])
    out.mkdir(parents=True, exist_ok=True)

    print(f"{'variant':<34}{'bytes':>10}  swapped node")
    data = serialise(stock_root, boot_cpu)
    (out / "Y0_stock_roundtrip.dtb").write_bytes(data)
    print(f"{'Y0_stock_roundtrip':<34}{len(data):>10,}  (none: control)")

    for variant, node in TOP_SWAPS.items():
        if stock_root.child(node) is None or ours_root.child(node) is None:
            print(f"{variant}: /{node} is missing in one of the trees; top-level nodes are "
                  f"stock={[c.name for c in stock_root.children]} ours={[c.name for c in ours_root.children]}",
                  file=sys.stderr)
            return 1
        data = serialise(swapped(stock_root, ours_root, [node]), boot_cpu)
        (out / f"{variant}.dtb").write_bytes(data)
        print(f"{variant:<34}{len(data):>10,}  /{node}")

    if with_soc:
        stock_soc, our_soc = stock_root.child("soc"), ours_root.child("soc")
        for child in stock_soc.children:
            mate = our_soc.child(child.name)
            if mate is None or mate.signature() == child.signature():
                continue
            safe = child.name.replace("@", "_at_").replace(",", "_").replace("/", "_")
            variant = f"S_{safe}"
            data = serialise(swapped(stock_root, ours_root, ["soc", child.name]), boot_cpu)
            (out / f"{variant}.dtb").write_bytes(data)
            print(f"{variant:<34}{len(data):>10,}  /soc/{child.name}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
