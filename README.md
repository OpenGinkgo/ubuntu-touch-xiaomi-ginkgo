# ubuntu-touch-xiaomi-ginkgo

Ubuntu Touch (Halium 11) for the **Xiaomi Redmi Note 8 (`ginkgo`, SM6125)**, built entirely on
GitHub Actions. Based on the UBports `halium-generic-adaptation-build-tools`, vendored in this
repository so the scripts can be modified freely.

The kernel is **not** built here. It lives in its own repository,
[halium-kernel-xiaomi-ginkgo](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo), a
Halium kernel for the Redmi Note 8 that any Halium-based system can use. This repository downloads a
release of it (kernel, matching device tree, matching `dtbo.img`) and builds the Ubuntu Touch
boot image, recovery image and root filesystem around it.

**Status: the bootloader accepts our `boot.img` + `dtbo.img` on a real Redmi Note 8 and the Halium
initrd starts (the PC sees a USB device and the phone stays on the Redmi logo), but there is no UI yet; the rootfs and the hardware are not verified.** The full story, with evidence for
every claim, is in [`docs/`](docs/README.md). If you are porting another device, start with
[`docs/porting-guide.md`](docs/porting-guide.md).

## Layout

| File | Purpose |
| --- | --- |
| `deviceinfo` | All device-specific settings (kernel release to use, boot image, partitions, command line) |
| `fetch-kernel.sh` | Downloads and verifies the kernel release, checks the dtb/dtbo pair |
| `.github/workflows/build.yml` | CI: kernel check, build, flashable images, release |
| `overlay/system/usr/lib/udev/rules.d/70-ginkgo.rules` | Device node permissions (adapted from willow) |
| `tools/` | Bring-up helpers: boot image bisect, DTB/dtbo analysis (see `docs/tools.md`) |
| `docs/` | Boot image, bootloader behaviour, Halium initrd, udev rules, porting guide |
| `build.sh` and friends | Generic Halium build tools (small, documented changes: `docs/build-pipeline.md`) |

## Pipeline

1. `kernel-check`: downloads the kernel release, verifies SHA256 checksums and that the overlay in
   `dtbo.img` resolves against `trinket.dtb`.
2. `build`: builds `boot.img`, `dtbo.img` and the device tarball (`out/device_ginkgo.tar.xz`).
3. `devel-flashable`: builds `ubuntu.img.zst`, `boot.img`, `dtbo.img`, `recovery.img` and sanity-checks them.
4. `release`: on a `v*` tag, attaches the images to a GitHub release.

## Which kernel?

`deviceinfo_kernel_release_tag` selects the release of the kernel repository. The default is
`continuous` (rolling, newest build of the kernel repository). For a reproducible image set it to a
`v*` tag, or pick one when you start the workflow by hand (input `kernel_tag`).
The kernel repository's CI must have published at least once before this one can build.

## The one thing to know: boot.img and dtbo.img are a pair

The bootloader merges the overlay in the `dtbo` partition into the DTB in `boot.img`. They must come
from the same kernel build, so **always flash both** (details: [`docs/dtb-and-dtbo.md`](docs/dtb-and-dtbo.md)).

## Testing the build

1. Push to the `dev` branch; open the **Actions** tab.
2. Read the `kernel-check` log: it prints the kernel's `build-info.txt` and must report the overlay
   labels as present.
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
The kernel repository is GPL-2.0.
