#!/usr/bin/env python3
"""Build kernel variants that isolate WHY the bootloader rejects the port kernel.

Usage: tools/kernel-variants.py STOCK_KERNEL_GZ PORT_KERNEL_GZ OUT_DIR

Both inputs are the gzip-compressed `kernel` files unpacked from a boot.img.
Writes one gzip file per variant into OUT_DIR and prints a summary table.

Variants (each differs from the known-good stock kernel in exactly one way):
  P1  stock Image, re-gzipped            -> is our gzip stream acceptable at all?
  G1  stock Image + zero padding up to the port Image size (header untouched)
                                         -> does the DEcompressed size matter?
  G2  same as G1 + arm64 Image header image_size patched to the new size
                                         -> does the header field matter?
  H1  port Image with the stock 64-byte header
                                         -> is the port Image header the culprit?
  H2  stock Image with the port 64-byte header
                                         -> same question, opposite direction
  J1  port Image untouched (port header), plain zlib-9 gzip instead of zopfli
                                         -> is the zopfli stream the problem?
"""
import gzip
import struct
import sys
import zlib
from pathlib import Path

HEADER_LEN = 64
IMAGE_SIZE_OFFSET = 16  # arm64 Image header: u64 little endian image_size
SAFE_GZ_LIMIT = 15_080_509  # largest compressed kernel the bootloader accepted (F1)


def gunzip(path: Path) -> bytes:
    # Tolerate trailing garbage (padding) after the gzip stream.
    return zlib.decompressobj(31).decompress(path.read_bytes())


def regzip(data: bytes) -> bytes:
    return gzip.compress(data, compresslevel=9, mtime=0)


def patch_image_size(image: bytes, size: int) -> bytes:
    return image[:IMAGE_SIZE_OFFSET] + struct.pack("<Q", size) + image[IMAGE_SIZE_OFFSET + 8:]


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    stock_gz, port_gz, out = Path(sys.argv[1]), Path(sys.argv[2]), Path(sys.argv[3])
    out.mkdir(parents=True, exist_ok=True)

    stock = gunzip(stock_gz)
    port = gunzip(port_gz)
    for name, img in (("stock", stock), ("port", port)):
        if img[56:60] != b"ARM\x64":
            print(f"{name} kernel is not an arm64 Image (magic {img[56:60]!r})", file=sys.stderr)
            return 1

    padded = stock + b"\0" * (len(port) - len(stock)) if len(port) > len(stock) else stock
    variants = {
        "P1_stock_regzip": stock,
        "G1_stock_zeropad": padded,
        "G2_stock_zeropad_hdr": patch_image_size(padded, len(padded)),
        "H1_port_stockhdr": stock[:HEADER_LEN] + port[HEADER_LEN:],
        "H2_stock_porthdr": port[:HEADER_LEN] + stock[HEADER_LEN:],
        "J1_port_zlib": port,
    }

    print(f"stock Image: {len(stock):>11,} B  image_size field = {struct.unpack_from('<Q', stock, IMAGE_SIZE_OFFSET)[0]:,}")
    print(f"port  Image: {len(port):>11,} B  image_size field = {struct.unpack_from('<Q', port, IMAGE_SIZE_OFFSET)[0]:,}")
    print(f"\n{'variant':<22}{'uncompressed':>14}{'gzip bytes':>14}  note")
    for name, image in variants.items():
        blob = regzip(image)
        (out / f"{name}.gz").write_bytes(blob)
        note = "" if len(blob) <= SAFE_GZ_LIMIT else "ABOVE the known-safe compressed size!"
        print(f"{name:<22}{len(image):>14,}{len(blob):>14,}  {note}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
