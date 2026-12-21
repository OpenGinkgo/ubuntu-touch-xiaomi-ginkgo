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

echo
echo "Sizes (bytes):"
printf '  stock kernel: %s\n  port kernel:  %s\n' "$(stat -c%s "$OUT/stock/kernel")" "$(stat -c%s "$OUT/port/kernel")"
echo
ls -l "$OUT"/*.img
echo
echo "Test each one with:  fastboot boot $OUT/<name>.img   (in this order: E, A, B, C)"
