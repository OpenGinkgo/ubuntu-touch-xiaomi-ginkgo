#!/bin/bash
set -ex

kernel_arch="${deviceinfo_kernel_arch:-$deviceinfo_arch}"

case "$kernel_arch" in
    aarch64|arm64) RAMDISK_ARCH="arm64";;
    arm) RAMDISK_ARCH="armhf";;
    x86) RAMDISK_ARCH="i386";;
esac

case "$kernel_arch" in
    aarch64) ARCH="arm64" ;;
    *) ARCH="$kernel_arch" ;;
esac

clone_if_not_existing() {
    local repo_url="$1"
    local repo_branch="$2"
    if [ -z ${3+x} ]; then
        local repo_name="${repo_url##*/}"
    else
        local repo_name="$3"
    fi

    if [ -d "$repo_name" ]; then
        print_info "$repo_name - already exists, skipping download"
    else
        git clone "$repo_url" -b "$repo_branch" "$repo_name" --depth 1 --recursive
    fi
}

setup_tooling() {
    print_header "Setting up additional tooling repositories"

    clone_if_not_existing "https://android.googlesource.com/platform/external/avb" "android13-gsi"

    if [ -n "$deviceinfo_bootimg_append_vbmeta" ] && $deviceinfo_bootimg_append_vbmeta; then
        if [ -f "vbmeta.img" ]; then
            print_info "vbmeta.img - already exists, skipping download"
        else
            wget https://dl.google.com/developers/android/qt/images/gsi/vbmeta.img
        fi
    fi

    clone_if_not_existing "https://github.com/LineageOS/android_system_tools_mkbootimg" "lineage-20.0"
}

setup_ramdisk() {
    if [ -f halium-boot-ramdisk.img ]; then
        print_info "halium-boot-ramdisk.img - already exists, skipping download"
        return
    fi

    print_header "Setting up ramdisk"

    # shellcheck disable=SC2154
    if [ -n "$deviceinfo_prebuilt_boot_ramdisk" ] && [ -f "$HERE/$deviceinfo_prebuilt_boot_ramdisk" ]; then
        print_message "Using prebuilt ramdisk: $deviceinfo_prebuilt_boot_ramdisk"
        cp "$HERE/$deviceinfo_prebuilt_boot_ramdisk" halium-boot-ramdisk.img
    elif [ -n "$deviceinfo_prebuilt_boot_ramdisk_source" ]; then
        print_message "Downloading prebuilt ramdisk from: $deviceinfo_prebuilt_boot_ramdisk_source"
        # The sample deviceinfo uses an ARCH placeholder: expand it to arm64/armhf/i386.
        RAMDISK_URL="${deviceinfo_prebuilt_boot_ramdisk_source//ARCH/$RAMDISK_ARCH}"
        # --fail: never save an HTTP error page (e.g. a 9 byte "Not Found") as the ramdisk
        curl --fail --location --output halium-boot-ramdisk.img "$RAMDISK_URL"
    else
        print_message "Downloading dynparts ramdisk for devices with dynamic partitions"
        RAMDISK_URL="https://github.com/halium/initramfs-tools-halium/releases/download/dynparts/initrd.img-touch-${RAMDISK_ARCH}"
        curl --location --output halium-boot-ramdisk.img "$RAMDISK_URL"
    fi
}

setup_recovery_ramdisk() {
    if [ -z "$deviceinfo_use_unified_recovery" ] || ! $deviceinfo_use_unified_recovery; then
        return
    fi

    if [ "$RAMDISK_ARCH" != "arm64" ]; then
	print_error "Unified UBports recovery ramdisk has no $RAMDISK_ARCH build"
	exit 1
    fi

    if [[ -f "$HERE/ramdisk-recovery.img" || -f "$HERE/ramdisk-overlay/ramdisk-recovery.img" ]]; then
	print_error "Remove other ramdisk-recovery.img files from your port tree to use unified UBports recovery ramdisk"
	exit 1
    fi

    print_header "Setting up unified UBports recovery ramdisk"

    if [[ -n "$deviceinfo_unified_recovery_ui_density" && "$deviceinfo_unified_recovery_ui_density" != "mdpi" ]]; then
        clone_if_not_existing "https://github.com/ubports/halium_bootable_recovery" "halium-14.0"
    fi

    if [ -f ramdisk-recovery.img ]; then
        print_info "ramdisk-recovery.img - already exists, skipping download"
	return
    fi

    : "${deviceinfo_prebuilt_recovery_ramdisk_source:=https://ci.ubports.com/job/UBportsCommunityPortsJenkinsCI/job/ubports%2Fporting%2Fcommunity-ports%2Fjenkins-ci%2Fgeneric_arm64/job/halium-14.0/lastSuccessfulBuild/artifact/ramdisk-recovery.img}"
    curl --fail --location --output ramdisk-recovery.img "$deviceinfo_prebuilt_recovery_ramdisk_source"
}

cd "$TMPDOWN"
    setup_tooling
    setup_ramdisk
    setup_recovery_ramdisk

    ls .
cd "$HERE"
