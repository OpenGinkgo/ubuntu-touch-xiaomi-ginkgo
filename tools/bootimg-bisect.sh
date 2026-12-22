#!/bin/bash
# Build diagnostic boot images that mix stock and port components, to find out
# what the bootloader rejects when `fastboot boot` snaps straight back to fastboot.
#
# Usage: tools/bootimg-bisect.sh STOCK_BOOT_IMG PORT_BOOT_IMG [OUT_DIR]
#
# Needs `mkbootimg` and `unpack_bootimg` (Debian: apt install mkbootimg).
# If the distro mkbootimg fails (e.g. "No module named 'gki'"), use the same one the
# CI uses:  git clone -b lineage-20.0 https://github.com/LineageOS/android_system_tools_mkbootimg
# and run:   MKBOOTIMG=/path/to/android_system_tools_mkbootimg/mkbootimg.py tools/bootimg-bisect.sh ...
set -euo pipefail

MKBOOTIMG=${MKBOOTIMG:-mkbootimg}
mkb() {
    if [[ "$MKBOOTIMG" == *.py ]]; then python3 "$MKBOOTIMG" "$@"; else "$MKBOOTIMG" "$@"; fi
}

STOCK_BOOT=${1:?usage: $0 STOCK_BOOT_IMG PORT_BOOT_IMG [OUT_DIR]}
PORT_BOOT=${2:?usage: $0 STOCK_BOOT_IMG PORT_BOOT_IMG [OUT_DIR]}
OUT=${3:-bisect}

mkdir -p "$OUT"
unpack_bootimg --boot_img "$STOCK_BOOT" --out "$OUT/stock" > /dev/null
unpack_bootimg --boot_img "$PORT_BOOT" --out "$OUT/port" > /dev/null

for f in "$OUT/stock/kernel" "$OUT/stock/dtb" "$OUT/port/kernel" "$OUT/port/dtb" "$OUT/port/ramdisk"; do
    [ -s "$f" ] || { echo "missing or empty: $f" >&2; exit 1; }
done

# Same cmdline and layout as the port (see deviceinfo)
CMDLINE="console=ttyMSM0,115200n8 androidboot.hardware=qcom androidboot.console=ttyMSM0 androidboot.memcg=1 lpm_levels.sleep_disabled=1 video=vfb:640x400,bpp=32,memsize=3072000 msm_rtb.filter=0x237 service_locator.enable=1 swiotlb=1 earlycon=msm_geni_serial,0x4a90000 loop.max_part=7 cgroup.memory=nokmem,nosocket buildvariant=user"
CMDLINE="$CMDLINE ${CMDLINE_EXTRA:-}"   # e.g. CMDLINE_EXTRA="androidboot.configfs=true"
COMMON=(
    --header_version 2 --pagesize 4096
    --base 0x00000000 --kernel_offset 0x00008000 --ramdisk_offset 0x02000000
    --second_offset 0x00000000 --tags_offset 0x00000100 --dtb_offset 0x01f00000
    --os_version 11.0.0 --os_patch_level 2022-02
    --cmdline "$CMDLINE"
)

# E: stock kernel + stock dtb, no ramdisk (control: the repack itself)
mkb --kernel "$OUT/stock/kernel" --dtb "$OUT/stock/dtb" "${COMMON[@]}" -o "$OUT/E_stock_repacked.img"
# A: stock kernel + stock dtb + Halium ramdisk
mkb --kernel "$OUT/stock/kernel" --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/A_stockkernel_halium_ramdisk.img"
# B: port kernel + stock dtb + Halium ramdisk
mkb --kernel "$OUT/port/kernel" --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/B_portkernel_stockdtb.img"
# C: port kernel + port dtb + Halium ramdisk (same as the CI image, rebuilt locally)
mkb --kernel "$OUT/port/kernel" --dtb "$OUT/port/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/C_portkernel_portdtb.img"

# F1/F2/F3: stock kernel padded with zeros, to tell "kernel size limit" from "kernel content".
# F1 is a control (tiny padding, must still boot); F3 has exactly the size of the port kernel.
PORT_SIZE=$(stat -c%s "$OUT/port/kernel")
pad() { cp "$OUT/stock/kernel" "$OUT/$1"; truncate -s "$2" "$OUT/$1"; }
pad kernel_pad_64k $(( $(stat -c%s "$OUT/stock/kernel") + 65536 ))
pad kernel_pad_16_5M 16500000
pad kernel_pad_portsize "$PORT_SIZE"
mkb --kernel "$OUT/kernel_pad_64k"      --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/F1_stock_pad64k.img"
mkb --kernel "$OUT/kernel_pad_16_5M"    --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/F2_stock_pad16_5M.img"
mkb --kernel "$OUT/kernel_pad_portsize" --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/F3_stock_pad_portsize.img"

# K1..K3: kernel-only size sweep. No ramdisk and the stock dtb, so the whole image stays
# far below the 20.3 MB that F1 proved acceptable: a rejection here can only come from the
# kernel size itself. R1: normal kernel but a bloated ramdisk, to test a whole-image limit.
for size in 15500000 16000000 16400000; do
    pad "kernel_$size" "$size"
done
mkb --kernel "$OUT/kernel_15500000" --dtb "$OUT/stock/dtb" "${COMMON[@]}" -o "$OUT/K1_kernelonly_15_5M.img"
mkb --kernel "$OUT/kernel_16000000" --dtb "$OUT/stock/dtb" "${COMMON[@]}" -o "$OUT/K2_kernelonly_16_0M.img"
mkb --kernel "$OUT/kernel_16400000" --dtb "$OUT/stock/dtb" "${COMMON[@]}" -o "$OUT/K3_kernelonly_16_4M.img"
cp "$OUT/port/ramdisk" "$OUT/ramdisk_8M"
truncate -s 8388608 "$OUT/ramdisk_8M"
mkb --kernel "$OUT/stock/kernel" --dtb "$OUT/stock/dtb" --ramdisk "$OUT/ramdisk_8M" "${COMMON[@]}" -o "$OUT/R1_stock_ramdisk8M.img"

# P1/G1/G2/H1/H2: kernel variants that differ from the stock kernel in ONE way each
# (see tools/kernel-variants.py). Same base as A, which passed: stock dtb + Halium ramdisk.
HERE=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
python3 -I "$HERE/kernel-variants.py" "$OUT/stock/kernel" "$OUT/port/kernel" "$OUT/variants"
for v in P1_stock_regzip G1_stock_zeropad G2_stock_zeropad_hdr H1_port_stockhdr H2_stock_porthdr J1_port_zlib; do
    mkb --kernel "$OUT/variants/$v.gz" --dtb "$OUT/stock/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/${v}.img"
done
# J3: H1 kernel (known to boot) but with the port dtb instead of the stock one.
mkb --kernel "$OUT/variants/H1_port_stockhdr.gz" --dtb "$OUT/port/dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/J3_H1kernel_portdtb.img"

# D1..D5: dtb container vs content (see tools/dtb-variants.py). Port kernel + Halium ramdisk.
# Needs the port boot.img to carry OUR single trinket.dtb (the CI image), not the stock blob.
python3 -I "$HERE/dtb-variants.py" "$OUT/stock/dtb" "$OUT/port/dtb" "$OUT/dtbs"
for v in D1_stock_blob_our_trinket D2_stock_trinket_only D3_stock_trinket_rtic D4_our_trinket_rtic D5_stock_blob_no_rtic; do
    mkb --kernel "$OUT/port/kernel" --dtb "$OUT/dtbs/$v.dtb" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/${v}.img"
done

# Y0..Y4: stock trinket dtb with ONE top-level node swapped for ours (tools/dtb-subtree-swap.py).
# Needs `dtc` (apt install device-tree-compiler). Same kernel/ramdisk as D1..D5.
if command -v dtc > /dev/null; then
    python3 -I "$HERE/dtb-subtree-swap.py" "$OUT/dtbs/D2_stock_trinket_only.dtb" "$OUT/port/dtb" "$OUT/swap"
    for f in "$OUT"/swap/*.dtb; do
        v=$(basename "$f" .dtb)
        mkb --kernel "$OUT/port/kernel" --dtb "$f" --ramdisk "$OUT/port/ramdisk" "${COMMON[@]}" -o "$OUT/${v}.img"
    done
else
    echo "dtc not found: skipping Y0..Y4 (apt install device-tree-compiler)" >&2
fi

echo
echo "Kernel facts (compressed / uncompressed bytes):"
for k in stock port; do
    if gzip -t "$OUT/$k/kernel" 2> /dev/null; then
        printf '  %-5s %10s / %10s (valid gzip)\n' "$k" "$(stat -c%s "$OUT/$k/kernel")" "$(gzip -dc "$OUT/$k/kernel" | wc -c)"
    else
        printf '  %-5s %10s / not a clean gzip stream (trailing data or other format)\n' "$k" "$(stat -c%s "$OUT/$k/kernel")"
    fi
done
echo "  gzip header (first 10 bytes, magic/method/flags/mtime/xfl/os):"
for k in stock port; do
    printf '    %-5s ' "$k"; head -c 10 "$OUT/$k/kernel" | od -An -tx1 | tr -d '\n'; echo
done
echo "  Image header (first 64 bytes, uncompressed):"
for k in stock port; do
    # head closes the pipe early, so gzip gets SIGPIPE: ignore that exit status
    printf '    %-5s ' "$k"; { gzip -dc "$OUT/$k/kernel" 2> /dev/null | head -c 64 | od -An -tx1 | tr -d '\n'; } || true; echo
done
echo
echo "Sizes (bytes):"
printf '  stock kernel: %s\n  port kernel:  %s\n' "$(stat -c%s "$OUT/stock/kernel")" "$(stat -c%s "$OUT/port/kernel")"
echo
ls -l "$OUT"/*.img
echo
echo "Round 1 (size sweeps, already run): K1, K2, K3, R1, E, A, F1, F2, F3, B, C"
echo "Round 2 (done, all accepted): P1, G1, G2, H1, H2"
echo "Round 3 (done): B and J1 accepted, C and J3 rejected -> the dtb is the culprit"
echo "Round 4 (done): D2, D3, D5 accepted; D1, D4 rejected -> culprit is inside our trinket dtb CONTENT"
echo "Round 5 (which top-level node?): Y0 (control, must boot), Y3, Y1, Y2, Y4"
echo "NOTE: use 'fastboot flash boot X.img && fastboot reboot'; 'fastboot boot' is unreliable on this bootloader."
