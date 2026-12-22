# GinkgoTouch - Ubuntu Touch for Redmi Note 8 (ginkgo)

Halium/Ubuntu Touch port for the Xiaomi Redmi Note 8 (SM6125), built entirely
on GitHub Actions. Based on the UBports `halium-generic-adaptation-build-tools`
(vendored in this repo, so you can modify the scripts freely).

**Status: bring-up scaffold. Nothing here has been booted on a device yet.**

## Layout

| File | Purpose |
| --- | --- |
| `deviceinfo` | All device-specific settings (kernel, boot image, partitions) |
| `.github/workflows/build.yml` | CI: kernel check, build, flashable images, release |
| `kernel-config/halium.config` | Halium options missing from the kernel defconfig, merged at build time |
| `kernel-config/slim.config` | Size trims so the kernel fits the bootloader limit |
| `overlay/system/usr/lib/udev/rules.d/70-ginkgo.rules` | Device node permissions (adapted from willow) |
| `tools/` | Bring-up helpers (boot image bisect, config diff) |
| `build.sh` and friends | Generic Halium build tools (unchanged from the sample) |

## Pipeline

1. `kernel-check`: clones the kernel from `deviceinfo`, checks the defconfig and verifies that `halium.config` merges cleanly.
2. `build`: builds kernel, `boot.img`, device tarball (`out/device_ginkgo.tar.xz`).
3. `devel-flashable`: builds `ubuntu.img.zst`, `boot.img`, `recovery.img`.
4. `release`: on a `v*` tag, attaches the images to a GitHub release.

## Kernel

LineageOS `android_kernel_xiaomi_sm6125`, branch `lineage-18.1` (4.14.190, appended DTB),
defconfig `ginkgo-perf_defconfig` + `kernel-config/halium.config`.
To add more options, append them to the fragment: the `kernel-check` job fails if one is not applied.

## Before the first real build: fill the VERIFY values

Get the stock boot image for your exact MIUI version, then on your PC:

```bash
# unpack the stock boot.img (mkbootimg tools, e.g. from AOSP)
python3 unpack_bootimg.py --boot_img stock_boot.img --out stock_boot
# prints: header_version, base, page_size, kernel/ramdisk/second/tags offsets, cmdline, os_version
```

On the phone in fastboot mode (partition sizes are printed in hex):

```bash
fastboot getvar partition-size:boot
fastboot getvar partition-size:recovery
fastboot getvar partition-size:dtbo
```

On the phone (adb, stock ROM or recovery):

```bash
adb shell getprop ro.build.version.release        # must be 11 (Halium 11 needs the Android 11 vendor/MIUI 12.5)
adb shell uname -r                                # kernel version
adb shell su -c 'ls -l /dev/block/by-name'        # partition names (system, vendor, userdata...)
```

## Testing the build

1. Push to the `dev` branch; open the **Actions** tab.
2. Read the `kernel-check` log: it must list your defconfig. Fix `deviceinfo` if not.
3. When `build` is green, download the `flashable-ginkgo` artifact.

## First boot (only after the build is green and the values are verified)

Do NOT flash anything before backing up your stock `boot`, `recovery`, `dtbo`
and `vbmeta` partitions. Bootloader must be unlocked.

```bash
# Test-boot first, nothing is written to flash:
fastboot boot boot.img

# If it reaches the Halium/UT initrd, flash permanently:
fastboot flash boot boot.img
fastboot flash recovery recovery.img
```
