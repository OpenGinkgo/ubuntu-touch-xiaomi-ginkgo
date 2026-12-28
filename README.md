# ubuntu-touch-xiaomi-ginkgo

Ubuntu Touch (Halium 11) for the **Xiaomi Redmi Note 8 (`ginkgo`, SM6125)**, built entirely on
GitHub Actions. Based on the UBports `halium-generic-adaptation-build-tools`, vendored in this
repository so the scripts can be modified freely.

The kernel is **not** built here. It lives in its own repository,
[halium-kernel-xiaomi-ginkgo](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo), a
Halium kernel for the Redmi Note 8 that any Halium-based system can use. This repository downloads a
release of it (kernel, matching device tree, matching `dtbo.img`) and builds the Ubuntu Touch
boot image, recovery image and root filesystem around it.

## Status

Ubuntu Touch boots to **Lomiri** on a real Redmi Note 8 and runs the setup wizard **[device]**.
It is a work in progress, not a daily driver.

| Works **[device]** | Not working or not tried yet |
| --- | --- |
| Boot to Lomiri on its own (no manual steps) | Audio (the mix port "primary output" is missing) |
| Display (1080x2340, Adreno 610), backlight, rotation | Camera (`qtubuntu-camera` crashes) |
| Touch, vibration, notification LED, fingerprint wake | Bluetooth (`bluebinder` loops; gbinder API level is the suspect) |
| Wi-Fi, SIM detection | Calls, SMS, mobile data (modem and RIL not tested beyond the SIM) |
| USB networking, SSH (port 8022, user `phablet`), ADB | Suspend (no suspend entry in the power HAL) |
| AppArmor enforcing (22 profiles), click apps and OpenStore open | Keystore (aborts without SELinux), GPS, NFC, sensors beyond rotation |

AppArmor is **optional for now**: start the workflow by hand and pass `security=apparmor` in the
`extra_cmdline` input (see [Boot command line](#boot-command-line)). Without it the image still boots.

**The vendor partition is never touched.** The image works with the stock MIUI 12.5 (Android 11)
`vendor`. The one piece that would need SELinux, the vendor `vndservicemanager`, is replaced by our
own small program that lives in the Android system image
([`tools/vndservicemanager/`](tools/vndservicemanager),
[design and limits](docs/vndservicemanager-without-selinux.md)). The goal is a port the UBports
Installer can accept, so there are no changes to `vendor` or other partitions: only `dtbo`, `boot`
and `system`.

The full story, with evidence for every claim, is in [`docs/`](docs/README.md). If you are porting
another device, start with [`docs/porting-guide.md`](docs/porting-guide.md).

## Requirements

- A Redmi Note 8 (`ginkgo`) with an **unlocked bootloader**.
- The stock **MIUI 12.5 (Android 11)** firmware installed first, because we use its `vendor`,
  `modem` and the rest. We used `V12.5.2.0.RCOMIXM`. No Xiaomi blobs are in this repository.
- A PC with `fastboot` and `adb`.

## Layout

| File | Purpose |
| --- | --- |
| `deviceinfo` | All device-specific settings (kernel release to use, boot image, partitions, command line) |
| `fetch-kernel.sh` | Downloads and verifies the kernel release, checks the dtb/dtbo pair |
| `.github/workflows/build.yml` | CI: kernel check, build, flashable images, release |
| `overlay/` | Files added to the rootfs and to the Android system image: udev rules, the `vndservicemanager` init script, the Lomiri/Android helpers |
| `tools/vndservicemanager/` | Our own binder service manager for the vendor interface (plain C, host tests, static aarch64 build) |
| `tools/` | The service manager above and bring-up helpers: boot image bisect, DTB/dtbo analysis (see `docs/tools.md`) |
| `docs/` | Boot image, bootloader behaviour, Halium initrd, udev rules, porting guide |
| `build.sh` and friends | Generic Halium build tools (small, documented changes: `docs/build-pipeline.md`) |

## Pipeline

1. `kernel-check`: downloads the kernel release, verifies SHA256 checksums and that the overlay in
   `dtbo.img` resolves against `trinket.dtb`.
2. `build`: runs the host tests of `vndservicemanager` (ASAN and UBSAN), cross-builds it, then builds
   `boot.img`, `dtbo.img` and the device tarball (`out/device_ginkgo.tar.xz`).
3. `devel-flashable`: builds `ubuntu.img.zst` (the rootfs with the Android system image inside),
   `boot.img`, `dtbo.img`, `recovery.img` and sanity-checks them. Artifact: `flashable-ginkgo`.
4. `release`: on a `v*` tag, attaches the images to a GitHub release.

## Which kernel?

`deviceinfo_kernel_release_tag` selects the release of the kernel repository. The default is
`continuous` (rolling, newest build of the kernel repository). For a reproducible image set it to a
`v*` tag, or pick one when you start the workflow by hand (input `kernel_tag`).
The kernel repository's CI must have published at least once before this one can build.

## The one thing to know: boot.img and dtbo.img are a pair

The bootloader merges the overlay in the `dtbo` partition into the DTB in `boot.img`. They must come
from the same kernel build, so **always flash both** (details: [`docs/dtb-and-dtbo.md`](docs/dtb-and-dtbo.md)).

## Boot command line

The bootloader cuts the command line at about 511 characters, so extra options go through the
workflow input `extra_cmdline` (Actions, **Run workflow**). They are appended to the command line
that `deviceinfo` defines. Example: `security=apparmor`.

## Testing the build

1. Push to the `dev` branch; open the **Actions** tab.
2. Read the `kernel-check` log: it prints the kernel's `build-info.txt` and must report the overlay
   labels as present.
3. When all jobs are green, download the `flashable-ginkgo` artifact and unpack `ubuntu.img.zst`
   (`zstd -d ubuntu.img.zst`).

## Flashing (only after reading `docs/testing-on-device.md`)

Back up your current `boot` and `dtbo` partitions first, and have a ROM to restore. The bootloader
must be unlocked.

```bash
fastboot flash dtbo dtbo.img
fastboot flash boot boot.img
fastboot flash system ubuntu.img      # the whole Ubuntu Touch image goes to the system partition
fastboot reboot
```

- Use `fastboot flash`, not `fastboot boot`: RAM-booting is unreliable on this bootloader.
- `fastboot -w` wipes userdata and metadata. The metadata partition is then left raw and the
  Android container logs `wrong fs type`; avoid it unless you know you need it
  ([`docs/first-userland-boot.md`](docs/first-userland-boot.md)).
- First boot takes a while. Then connect USB and use `ssh -p 8022 phablet@10.15.19.82`.

More: [`docs/testing-on-device.md`](docs/testing-on-device.md) and
[`docs/halium-initrd.md`](docs/halium-initrd.md).

## Releases

Images are published from `v*` tags as a **pre-release**. Before tagging, pin
`deviceinfo_kernel_release_tag` to a kernel `v*` tag instead of `continuous`, so the image can be
rebuilt. Never publish an image with the debug SSH helper baked in
([`docs/testing-on-device.md`](docs/testing-on-device.md)).

## Contributing and AI assistance

Work lands on the `dev` branch first. Documentation keeps the evidence tags described in
[`docs/README.md`](docs/README.md). The project was built with Claude, see [`CLAUDE.md`](CLAUDE.md).

## License

Apache License 2.0, see `LICENSE` and `NOTICE` (the build scripts derive from UBports work).
The kernel repository is GPL-2.0.
