#!/bin/bash
set -xe
shopt -s extglob

BUILD_DIR=workdir
OUT=out
DEVICE=
ONLY_CLONE=
ONLY_KERNEL=

while [ $# -gt 0 ]
do
    case "$1" in
    (-b) BUILD_DIR="$2"; shift;;
    (-d) DEVICE="$2"; shift;;
    (-o) OUT="$2"; shift;;
    (-c) ONLY_CLONE="true";;
    (-k) ONLY_KERNEL="true";;
    (-*) echo "$0: Error: unknown option $1" 1>&2; exit 1;;
    (*) OUT="$2"; break;;
    esac
    shift
done

if [ "$ADAPTATION_TOOLS_USE_TMP_BUILD_DIR" ]; then
    BUILD_DIR="$(mktemp -d)"
else
    BUILD_DIR="$(realpath "$BUILD_DIR")"
fi
OUT="$(realpath "$OUT")"
mkdir -p "$BUILD_DIR" "$OUT"

TMP="$BUILD_DIR/tmp"
# Clean up installation dir in case of local builds
[ -d "$TMP" ] && rm -rf "$TMP"
mkdir -p "$TMP"
TMPDOWN="$BUILD_DIR/downloads"
mkdir -p "$TMPDOWN"

HERE=$(pwd)
SCRIPT="$(dirname "$(realpath "$0")")"/build
if [ ! -d "$SCRIPT" ]; then
    SCRIPT="$(dirname "$SCRIPT")"
fi

mkdir -p "${TMP}/system" "${TMP}/partitions"

if [ -n "$DEVICE" ]; then
    if [ ! -f "${HERE}/deviceinfo-${DEVICE}" ]; then
        echo "$0: Error: no deviceinfo-${DEVICE} in ${HERE}" 1>&2; exit 1
    fi
    ln -sf "deviceinfo-${DEVICE}" "${HERE}/deviceinfo"
fi

source "${HERE}/deviceinfo"
source "$SCRIPT/common_functions.sh"
source "$SCRIPT/setup_repositories.sh" "${TMPDOWN}"
if [ "$ONLY_CLONE" = "true" ]; then
    exit 0
fi

# The kernel is built in https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo: download the
# release (Image.gz, trinket.dtb and the matching dtbo.img) instead of compiling it here.
"$SCRIPT/fetch-kernel.sh" "${TMPDOWN}" "${TMP}/system" "${TMP}/partitions"
cp "${TMPDOWN}/kernel-release/build-info.txt" "${OUT}/kernel-build-info.txt"
cp "${TMPDOWN}/kernel-release/kernel.config" "${OUT}/kernel.config"

"$SCRIPT/make-bootimage.sh" "${TMPDOWN}" "${TMPDOWN}/KERNEL_OBJ" "${TMPDOWN}/halium-boot-ramdisk.img" \
    "${TMP}/partitions/boot.img" "${TMP}/system"
if [ "$ONLY_KERNEL" = "true" ]; then
    exit 0
fi

# Our own vndservicemanager (static aarch64, see docs/vndservicemanager-without-selinux.md). It goes
# into the Halium overlay, which is bind-mounted over /android/system/bin at boot.
# Needs: apt install gcc-aarch64-linux-gnu libc6-dev-arm64-cross (set VNDSM_CROSS for another prefix).
VNDSM_DIR="${HERE}/tools/vndservicemanager"
make -C "$VNDSM_DIR" clean vndservicemanager CROSS="${VNDSM_CROSS:-aarch64-linux-gnu-}"
VNDSM_OVERLAY="${TMP}/system/usr/share/halium-overlay/system/bin"
install -Dm755 "$VNDSM_DIR/vndservicemanager" "$VNDSM_OVERLAY/vndservicemanager"
touch "$VNDSM_OVERLAY/.halium-overlay-dir"

if [ -z "$deviceinfo_use_overlaystore" ]; then
    # create device tarball for https://wiki.debian.org/UsrMerge rootfs
    "$SCRIPT/build-tarball-mainline.sh" "${deviceinfo_codename}" "${OUT}" "${TMP}" "usrmerge"
else
    "$SCRIPT/build-tarball-mainline.sh" "${deviceinfo_codename}" "${OUT}" "${TMP}" "overlaystore"
fi
# compatibility symlink for  _usrmerge variant so that old pipelines just work
ln -f "${OUT}/device_${deviceinfo_codename}.tar.xz" "${OUT}/device_${deviceinfo_codename}_usrmerge.tar.xz"
ln -f "${OUT}/device_${deviceinfo_codename}.tar.build" "${OUT}/device_${deviceinfo_codename}_usrmerge.tar.build"

if [ -z "$BUILD_DIR" ]; then
    rm -r "${TMP}"
    rm -r "${TMPDOWN}"
fi

echo "done"
