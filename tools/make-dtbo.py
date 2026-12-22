#!/usr/bin/env python3
"""Pack one or more overlay .dtbo files into an Android DT table image (dtbo.img).

Usage: tools/make-dtbo.py OUT.img OVERLAY.dtbo [OVERLAY.dtbo ...]

Same layout as AOSP mkdtboimg.py `create` (version 0, 4096-byte pages, id/rev 0), for
machines that do not have libufdt. All fields are big endian.
"""
import struct
import sys
from pathlib import Path

MAGIC = 0xD7B7AB1E
HEADER_SIZE = 32
ENTRY_SIZE = 32
PAGE_SIZE = 4096


def build(overlays: list[bytes]) -> bytes:
    entries_off = HEADER_SIZE
    data_off = entries_off + ENTRY_SIZE * len(overlays)
    entries, payload = b"", b""
    for blob in overlays:
        entries += struct.pack(">8I", len(blob), data_off + len(payload), 0, 0, 0, 0, 0, 0)
        payload += blob
    total = data_off + len(payload)
    header = struct.pack(">8I", MAGIC, total, HEADER_SIZE, ENTRY_SIZE, len(overlays), entries_off, PAGE_SIZE, 0)
    return header + entries + payload


def main() -> int:
    if len(sys.argv) < 3:
        print(__doc__)
        return 2
    overlays = [Path(p).read_bytes() for p in sys.argv[2:]]
    for path, blob in zip(sys.argv[2:], overlays):
        if blob[:4] != b"\xd0\x0d\xfe\xed":
            print(f"{path} is not a flattened devicetree", file=sys.stderr)
            return 1
    image = build(overlays)
    Path(sys.argv[1]).write_bytes(image)
    print(f"{sys.argv[1]}: {len(image):,} B, {len(overlays)} overlay(s)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
