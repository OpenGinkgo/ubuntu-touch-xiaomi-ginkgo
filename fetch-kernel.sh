#!/bin/bash
# Fetch the prebuilt Halium kernel for this device instead of building one.
#
# Usage: fetch-kernel.sh TMPDOWN INSTALL_MOD_PATH PARTITIONS_DIR
#
# Downloads Image.gz, trinket.dtb, ginkgo-trinket-overlay.dtbo, dtbo.img, kernel.config, build-info.txt and SHA256SUMS from a
# release of $deviceinfo_kernel_release_repo, verifies the checksums and the dtb/dtbo pair, then
# lays the files out the way the other build scripts expect them:
#   $TMPDOWN/KERNEL_OBJ/arch/arm64/boot/Image.gz
#   $TMPDOWN/KERNEL_OBJ/arch/arm64/boot/dts/<deviceinfo_dtb>
#   $PARTITIONS_DIR/dtbo.img
#
# Environment:
#   KERNEL_RELEASE_TAG   release tag to use (default: deviceinfo_kernel_release_tag);
#                        "latest" means the newest non-prerelease release
#   KERNEL_RELEASE_DIR   use this local directory (a halium/build.sh output) instead of downloading
set -euo pipefail

TMPDOWN=$1
INSTALL_MOD_PATH=$2
PARTITIONS_DIR=$3
HERE=$(pwd)
source "${HERE}/deviceinfo"

FILES=(Image.gz trinket.dtb ginkgo-trinket-overlay.dtbo dtbo.img kernel.config build-info.txt SHA256SUMS)
REPO="${deviceinfo_kernel_release_repo:?deviceinfo_kernel_release_repo is not set}"
TAG="${KERNEL_RELEASE_TAG:-${deviceinfo_kernel_release_tag:-continuous}}"
DEST="$TMPDOWN/kernel-release"

rm -rf "$DEST"
mkdir -p "$DEST"

if [ -n "${KERNEL_RELEASE_DIR:-}" ]; then
    echo "Using local kernel build from $KERNEL_RELEASE_DIR"
    for f in "${FILES[@]}"; do
        cp "$KERNEL_RELEASE_DIR/$f" "$DEST/$f"
    done
else
    if [ "$TAG" = "latest" ]; then
        BASE="https://github.com/$REPO/releases/latest/download"
    else
        BASE="https://github.com/$REPO/releases/download/$TAG"
    fi
    echo "Downloading the kernel from $BASE"
    for f in "${FILES[@]}"; do
        # --fail: never keep an HTTP error page as a kernel
        curl --fail --location --retry 3 --output "$DEST/$f" "$BASE/$f"
    done
fi

(cd "$DEST" && sha256sum --check SHA256SUMS)

echo "=== kernel build info ==="
cat "$DEST/build-info.txt"

# The overlay in dtbo.img must resolve against this dtb or the bootloader rejects the boot
python3 "$HERE/tools/dtbo-check.py" "$DEST/dtbo.img" "$DEST/trinket.dtb"

KERNEL_OBJ="$TMPDOWN/KERNEL_OBJ"
BOOT="$KERNEL_OBJ/arch/arm64/boot"
rm -rf "$KERNEL_OBJ"
mkdir -p "$BOOT/dts/$(dirname "$deviceinfo_dtb")" "$PARTITIONS_DIR"
cp "$DEST/Image.gz" "$BOOT/Image.gz"
cp "$DEST/trinket.dtb" "$BOOT/dts/$deviceinfo_dtb"
cp "$DEST/dtbo.img" "$PARTITIONS_DIR/dtbo.img"
cp "$DEST/kernel.config" "$KERNEL_OBJ/.config"

if [ -n "${deviceinfo_use_overlaystore:-}" ]; then
    # Config this directory in the overlay store to override (i.e. bind-mount) the whole
    # directory. The rootfs won't ship any device-specific kernel module.
    mkdir -p "${INSTALL_MOD_PATH}/lib/modules"
    touch "${INSTALL_MOD_PATH}/lib/modules/.halium-override-dir"
fi
