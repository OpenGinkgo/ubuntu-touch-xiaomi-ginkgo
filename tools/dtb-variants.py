#!/usr/bin/env python3
"""Build dtb blobs that isolate WHY the bootloader rejects our single trinket.dtb.

Usage: tools/dtb-variants.py STOCK_DTB_BLOB OUR_TRINKET_DTB OUT_DIR

STOCK_DTB_BLOB is the `dtb` section unpacked from the stock boot.img: several concatenated
device trees (some unrelated to this SoC) plus a tiny trailing one that only carries
`qcom,rtic-id` / MP_DATA. OUR_TRINKET_DTB is what the kernel build produces.

Variants (the bootloader accepted the full stock blob and rejected our dtb alone):
  D1  stock blob, trinket (msm-id 0x18a) replaced by OUR dtb   -> is our dtb CONTENT acceptable?
  D2  stock trinket dtb alone                                   -> is a single dtb acceptable at all?
  D3  stock trinket dtb + trailing rtic dtb
  D4  OUR dtb + trailing rtic dtb                               -> does only the rtic tail matter?
  D5  stock blob without the trailing rtic dtb                  -> does the rtic tail matter at all?
"""
import struct
import sys
from pathlib import Path

FDT_MAGIC = b"\xd0\x0d\xfe\xed"
SOC_ID = 0x18A  # SM6125 / trinket


def split_fdts(blob: bytes) -> list[bytes]:
    out, pos = [], 0
    while True:
        start = blob.find(FDT_MAGIC, pos)
        if start < 0:
            return out
        total = struct.unpack(">I", blob[start + 4:start + 8])[0]
        out.append(blob[start:start + total])
        pos = start + total


def root_props(fdt: bytes) -> dict[str, bytes]:
    """Properties of the root node only (enough to identify a tree)."""
    # header: magic, totalsize, off_struct, off_strings, off_rsvmap, version, last_comp, boot_cpu, ...
    off_struct, off_strings = struct.unpack(">II", fdt[8:16])
    pos, depth, props = off_struct, 0, {}
    while True:
        tag = struct.unpack(">I", fdt[pos:pos + 4])[0]
        pos += 4
        if tag == 1:  # begin node
            end = fdt.index(b"\0", pos)
            pos = (end + 4) & ~3
            depth += 1
        elif tag == 2:  # end node
            depth -= 1
        elif tag == 3:  # property
            length, name_off = struct.unpack(">II", fdt[pos:pos + 8])
            pos += 8
            value = fdt[pos:pos + length]
            pos = (pos + length + 3) & ~3
            if depth == 1:
                start = off_strings + name_off
                props[fdt[start:fdt.index(b"\0", start)].decode()] = value
        elif tag == 9:
            return props
        elif tag != 4:
            raise ValueError(f"bad FDT tag {tag}")


def msm_ids(props: dict[str, bytes]) -> list[int]:
    raw = props.get("qcom,msm-id", b"")
    return list(struct.unpack(f">{len(raw) // 4}I", raw))[::2]


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    stock_blob, ours_path, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)
    stock = split_fdts(stock_blob.read_bytes())
    ours = ours_path.read_bytes()

    trinket = [i for i, f in enumerate(stock) if SOC_ID in msm_ids(root_props(f))
               and b"qcom,trinket\0" in root_props(f).get("compatible", b"")]
    rtic = [i for i, f in enumerate(stock) if "qcom,rtic-id" in root_props(f)]
    if len(trinket) != 1 or len(rtic) != 1:
        print(f"expected one trinket and one rtic dtb in the stock blob, got {trinket} / {rtic}", file=sys.stderr)
        return 1
    t, r = trinket[0], rtic[0]
    print(f"stock blob: {len(stock)} dtbs, trinket = #{t} ({len(stock[t]):,} B), rtic tail = #{r} ({len(stock[r])} B)")
    print(f"our dtb:    {len(ours):,} B")

    variants = {
        "D1_stock_blob_our_trinket": b"".join(ours if i == t else f for i, f in enumerate(stock)),
        "D2_stock_trinket_only": stock[t],
        "D3_stock_trinket_rtic": stock[t] + stock[r],
        "D4_our_trinket_rtic": ours + stock[r],
        "D5_stock_blob_no_rtic": b"".join(f for i, f in enumerate(stock) if i != r),
    }
    print(f"\n{'variant':<28}{'bytes':>12}")
    for name, data in variants.items():
        (out / f"{name}.dtb").write_bytes(data)
        print(f"{name:<28}{len(data):>12,}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
