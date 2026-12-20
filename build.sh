#!/bin/bash
set -xe
shopt -s extglob

BUILD_DIR=workdir
OUT=out
DEVICE=
ONLY_CLONE=
ONLY_KERNEL=
MENUCONFIG=

while [ $# -gt 0 ]
do
    case "$1" in
    (-b) BUILD_DIR="$2"; shift;;
    (-d) DEVICE="$2"; shift;;
    (-o) OUT="$2"; shift;;
    (-c) ONLY_CLONE="true";;
    (-k) ONLY_KERNEL="true";;
    (-m) MENUCONFIG="true";;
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

if [ -n "$deviceinfo_kernel_apply_overlay" ] && $deviceinfo_kernel_apply_overlay; then
    "$SCRIPT/build-ufdt-apply-overlay.sh" "${TMPDOWN}"
fi

if $deviceinfo_kernel_clang_compile; then
    if [ -n "$deviceinfo_kernel_llvm_compile" ] && $deviceinfo_kernel_llvm_compile; then
        # Restrict available binaries in PATH to make builds less susceptible to host differences
        ALLOWED_HOST_TOOLS="bash git perl sh sync tar yes"

        # The following tools on aarch64 hosts are required for building the kernel in build-kernel.sh.
        if [ -n "$AARCH64_HOST" ]; then
            ALLOWED_HOST_TOOLS+=" gcc g++ as ld"
        fi

        HOST_TOOLS=${TMPDOWN}/host_tools
        rm -rf ${HOST_TOOLS}
        mkdir -p ${HOST_TOOLS}
        for tool in ${ALLOWED_HOST_TOOLS}
        do
            ln -sf $(which $tool) ${HOST_TOOLS}
        done

        BUILD_TOOLS_BIN="${TMPDOWN}/build-tools/${BUILD_TOOLS_HOST_TAG}/bin"
        BUILD_TOOLS_PATH="${TMPDOWN}/build-tools/path/${BUILD_TOOLS_HOST_TAG}"

        if [ -n "$AARCH64_HOST" ]; then
            # build-tools has no path dir for linux_musl-arm64, mirror the linux-x86 one
            mkdir -p "${BUILD_TOOLS_PATH}"
            for link in "${TMPDOWN}/build-tools/path/linux-x86/"*
            do
                [ -L "$link" ] || continue
                target=$(readlink "$link")
                ln -sf "${target/linux-x86/${BUILD_TOOLS_HOST_TAG}}" "${BUILD_TOOLS_PATH}/$(basename "$link")"
            done
        fi

        EXTRA_TOYBOX_TOOLS="dd expr nproc tr"
        for tool in ${EXTRA_TOYBOX_TOOLS}
        do
            ln -sf "../../${BUILD_TOOLS_HOST_TAG}/bin/toybox" "${BUILD_TOOLS_PATH}/${tool}"
        done

        KERNEL_BUILD_TOOLS_BIN="${TMPDOWN}/kernel-build-tools/${HOST_TAG}/bin"

        PATH="$CLANG_PATH/bin:${BUILD_TOOLS_BIN}:${BUILD_TOOLS_PATH}:${KERNEL_BUILD_TOOLS_BIN}:${HOST_TOOLS}" \
            "$SCRIPT/build-kernel.sh" "${TMPDOWN}" "${TMP}/system" "${MENUCONFIG}"
    else
        CC=clang \
            PATH="$CLANG_PATH/bin:$GCC_PATH/bin:$GCC_ARM32_PATH/bin:${PATH}" \
            "$SCRIPT/build-kernel.sh" "${TMPDOWN}" "${TMP}/system" "${MENUCONFIG}"
    fi
else
    PATH="$GCC_PATH/bin:$GCC_ARM32_PATH/bin:${PATH}" \
        "$SCRIPT/build-kernel.sh" "${TMPDOWN}" "${TMP}/system" "${MENUCONFIG}"
fi

# If deviceinfo_skip_dtbo_partition is set to true, do not copy an image for dedicated dtbo partition.
# It does not affect recovery partition image build performed in make-bootimage.sh
if [ -z "$deviceinfo_skip_dtbo_partition" ] || ! $deviceinfo_skip_dtbo_partition; then
    if [ -n "$deviceinfo_prebuilt_dtbo" ]; then
        cp "$deviceinfo_prebuilt_dtbo" "${TMP}/partitions/dtbo.img"
    elif [ -n "$deviceinfo_dtbo" ]; then
        "$SCRIPT/make-dtboimage.sh" "${TMPDOWN}" "${TMPDOWN}/KERNEL_OBJ" "${TMP}/partitions/dtbo.img"
    fi
fi

"$SCRIPT/make-bootimage.sh" "${TMPDOWN}" "${TMPDOWN}/KERNEL_OBJ" "${TMPDOWN}/halium-boot-ramdisk.img" \
    "${TMP}/partitions/boot.img" "${TMP}/system"
if [ "$ONLY_KERNEL" = "true" ]; then
    exit 0
fi

if [ -z "$deviceinfo_use_overlaystore" ]; then
    # create device tarball for https://wiki.debian.org/UsrMerge rootfs
    "$SCRIPT/build-tarball-mainline.sh" "${deviceinfo_codename}" "${OUT}" "${TMP}" "usrmerge"
else
    "$SCRIPT/build-tarball-mainline.sh" "${deviceinfo_codename}" "${OUT}" "${TMP}" "overlaystore"
fi
# compatibility symlink for  _usrmerge variant so that old pipelines just work
ln -f "${OUT}/device_${deviceinfo_codename}.tar.xz" "${OUT}/device_${deviceinfo_codename}_usrmerge.tar.xz"
ln -f "${OUT}/device_${deviceinfo_codename}.tar.build" "${OUT}/device_${deviceinfo_codename}_usrmerge.tar.build"

# Upload Module.symvers to artifacts for GKI debugging
[ -f "${TMPDOWN}/KERNEL_OBJ/Module.symvers" ] && cp "${TMPDOWN}/KERNEL_OBJ/Module.symvers" "${OUT}"

if [ -z "$BUILD_DIR" ]; then
    rm -r "${TMP}"
    rm -r "${TMPDOWN}"
fi

echo "done"
