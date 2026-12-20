#!/bin/bash
# Assemble a super image from the built system image and the device's stock
# dynamic partition images, for devices that are flashed with a whole super
# partition (e.g. through a recovery) instead of individual logical partitions
# over fastbootd
#
# Usage: make-superimage.sh [SYSTEM_IMG] [STOCK_DIR] [OUTPUT]
#   SYSTEM_IMG  built system image, default out/rootfs.img
#   STOCK_DIR   directory holding the stock <name>.img, default partitions/
#   OUTPUT      super image to write, default out/super.img
set -e

HERE=$(pwd)
SYSTEM="$(realpath "${1:-${HERE}/out/rootfs.img}")"
PARTS="$(realpath "${2:-${HERE}/partitions}")"
OUT="$(realpath -m "${3:-${HERE}/out/super.img}")"

source "${HERE}/deviceinfo"

if [ -z "$deviceinfo_super_partition_size" ]; then
    echo "deviceinfo_super_partition_size is not set" 1>&2
    exit 1
fi

LPMAKE="${LPMAKE:-lpmake}"
if ! command -v "$LPMAKE" > /dev/null; then
    echo "lpmake not found in PATH, install otatools or point LPMAKE at it" 1>&2
    exit 1
fi

GROUP="${deviceinfo_super_partition_group:-ubuntu}"
STOCK="${deviceinfo_super_stock_partitions:-system_ext system_dlkm product vendor vendor_dlkm odm odm_dlkm}"

TOTAL=0
LPARGS=()
add_partition() {
    local name="$1" img="$2" size
    size=$(stat -c '%s' "$img")
    TOTAL=$((TOTAL + size))
    LPARGS+=(--partition "$name:readonly:$size:$GROUP" --image "$name=$img")
}

add_partition system "$SYSTEM"
for name in $STOCK; do
    if [ -f "$PARTS/$name.img" ]; then
        add_partition "$name" "$PARTS/$name.img"
    elif [ -n "$deviceinfo_super_stock_partitions" ]; then
        echo "missing $PARTS/$name.img" 1>&2
        exit 1
    fi
done

"$LPMAKE" \
    --metadata-size "${deviceinfo_super_metadata_size:-65536}" \
    --metadata-slots "${deviceinfo_super_metadata_slots:-2}" \
    --super-name super \
    --device "super:${deviceinfo_super_partition_size}" \
    --group "$GROUP:$TOTAL" \
    "${LPARGS[@]}" \
    --output "$OUT"
