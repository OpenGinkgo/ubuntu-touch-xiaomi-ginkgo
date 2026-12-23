# GinkgoTouch - Ubuntu Touch for Redmi Note 8 (ginkgo)

Halium/Ubuntu Touch port for the Xiaomi Redmi Note 8 (SM6125), built entirely
on GitHub Actions. Based on the UBports `halium-generic-adaptation-build-tools`
(vendored in this repo, so you can modify the scripts freely).

**Status: the bootloader accepts our `boot.img` + `dtbo.img` on a real Redmi Note 8. The Halium initrd,
the rootfs and the hardware have not been verified yet.** The full story, with evidence for
every claim, is in [`docs/`](docs/README.md). If you are porting another device, start with
[`docs/porting-guide.md`](docs/porting-guide.md).

## Layout

| File | Purpose |
| --- | --- |
| `deviceinfo` | All device-specific settings (kernel, boot image, DTB/dtbo, partitions) |
| `.github/workflows/build.yml` | CI: kernel check, build, flashable images, release |
| `kernel-config/halium.config` | Halium options missing from the kernel defconfig, merged at build time |
| `kernel-config/slim.config` | Size trims; see the comment inside before removing it |
| `overlay/system/usr/lib/udev/rules.d/70-ginkgo.rules` | Device node permissions (adapted from willow) |
| `tools/` | Bring-up helpers: boot image bisect, DTB/dtbo analysis, config diff (see `docs/tools.md`) |
| `docs/` | Bootloader behaviour, DTB/dtbo pairing, Halium initrd, kernel config, porting guide |
| `build.sh` and friends | Generic Halium build tools (small, documented changes: `docs/build-pipeline.md`) |

## Pipeline

1. `kernel-check`: clones the kernel from `deviceinfo`, checks the defconfig, verifies that every
   fragment line is applied, builds the DTBs and checks that the overlay's labels exist in the base DTB.
2. `build`: builds kernel, `boot.img`, `dtbo.img` and the device tarball (`out/device_ginkgo.tar.xz`).
3. `devel-flashable`: builds `ubuntu.img.zst`, `boot.img`, `dtbo.img`, `recovery.img` and sanity-checks them.
4. `release`: on a `v*` tag, attaches the images to a GitHub release.

## Kernel

LineageOS `android_kernel_xiaomi_sm6125`, branch `lineage-18.1` (4.14.190), defconfig
`ginkgo-perf_defconfig` + `kernel-config/halium.config` + `kernel-config/slim.config`.
The boot image is header v2: plain `Image.gz` plus a separate DTB section.
To add more options, append them to a fragment: the `kernel-check` job fails if one is not applied.

## The one thing to know: boot.img and dtbo.img are a pair

The bootloader merges the overlay in the `dtbo` partition into our DTB. They must come from the
same kernel tree, so **always flash both** (details: [`docs/dtb-and-dtbo.md`](docs/dtb-and-dtbo.md)).

## Testing the build

1. Push to the `dev` branch; open the **Actions** tab.
2. Read the `kernel-check` log: it must list your defconfig and report the overlay labels as present.
3. When `build` is green, download the `flashable-ginkgo` artifact.

## Flashing (only after reading `docs/testing-on-device.md`)

Back up your current `boot` and `dtbo` partitions first, and have a ROM to restore. The bootloader
must be unlocked.

```bash
fastboot flash dtbo dtbo.img
fastboot flash boot boot.img
fastboot reboot
```

Use `fastboot flash`, not `fastboot boot`: RAM-booting is unreliable on this bootloader.
What the result means and how to continue (USB debug shell, rootfs layout):
[`docs/testing-on-device.md`](docs/testing-on-device.md) and [`docs/halium-initrd.md`](docs/halium-initrd.md).

## License

Apache License 2.0, see `LICENSE` and `NOTICE` (the build scripts derive from UBports work).
