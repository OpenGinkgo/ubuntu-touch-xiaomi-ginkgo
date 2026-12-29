# Documentation: ubuntu-touch-xiaomi-ginkgo

Everything we learned bringing Ubuntu Touch (Halium 11) up on the Xiaomi Redmi Note 8
(`ginkgo`, SM6125 / "trinket"). It is written so that anyone porting another Qualcomm or Xiaomi
device can reuse the findings, the methodology and the tools.

## Evidence levels

Every non-trivial claim carries one of these tags. Please keep them when you edit.

| Tag | Meaning |
| --- | --- |
| **[device]** | Observed on a real Redmi Note 8 (flash, boot, reaction of the bootloader). |
| **[offline]** | Reproduced with tools on a PC (parsing, building, diffing). Reproducible from this repo. |
| **[source]** | Read from source code, an initrd or a build log. Not exercised on the device. |
| **[hypothesis]** | A plausible explanation that nobody has proven. Do not rely on it. |

## Where we are

| Stage | Status |
| --- | --- |
| Kernel builds in CI | done in the [kernel repository](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main); releases `continuous` and `v*` |
| Bootloader accepts our `boot.img` + `dtbo.img` (a matched pair) | works **[device]** |
| Halium initrd, Android container, vendor HALs | run **[device]**; the vendor partition stays untouched |
| `ubuntu.img` (flashed to `system`) boots to Lomiri and the setup wizard | works **[device]**, no manual steps |
| Display, touch, Wi-Fi, SIM detection, vibration, LED, rotation, fingerprint wake, SSH | work **[device]** |
| AppArmor + click apps | works **[device]**: 22 profiles enforce, OpenStore and click apps open; `security=apparmor` is in the default command line |
| Binder service manager without SELinux | our own `vndservicemanager`, see [vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md) **[device]** |
| Audio, camera, Bluetooth, suspend, keystore | not working yet, see [open-issues.md](open-issues.md) |
| Modem beyond SIM detection, GPS, NFC, sensors | not tried |

## Two repositories

| Repository | Contains |
| --- | --- |
| **ubuntu-touch-xiaomi-ginkgo** (this one) | Ubuntu Touch image build: boot image, recovery, rootfs, udev rules, Halium initrd findings, boot experiments |
| [halium-kernel-xiaomi-ginkgo](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/README.md) | The Halium kernel for the Redmi Note 8 (usable by any Halium system), its defconfig, device trees and the `dtbo.img` that goes with them |

This repository downloads a release of the kernel repository. Pages that exist in both are marked;
the canonical copy is named at the top of the page.

## Index

| Document | What is in it |
| --- | --- |
| [hardware-and-partitions.md](hardware-and-partitions.md) | Device facts, partition sizes, the stock boot image, the MIUI baseline |
| [boot-image-layout.md](boot-image-layout.md) | Boot header v2, offsets, the memory overlap trap, the kernel command line |
| [bootloader-behavior.md](bootloader-behavior.md) | **How the bootloader accepts or rejects an image**, every experiment and its result, theories we disproved |
| [dtb-and-dtbo.md](dtb-and-dtbo.md) | **The key finding**: the DTB and the dtbo overlay must be a matched pair |
| [kernel-config.md](kernel-config.md) | Pointer page: the kernel configuration is documented in the kernel repository |
| [build-pipeline.md](build-pipeline.md) | `deviceinfo` explained, the CI jobs, every build error we hit and its fix |
| [halium-initrd.md](halium-initrd.md) | What the Halium initrd does, the USB debug shell, `systempart`, how to debug a failed boot |
| [udev-rules.md](udev-rules.md) | `70-ginkgo.rules`: origin, location, caveats |
| [willow-port.md](willow-port.md) | What the Halium 9 community port of the same SoC contains and what we took from it |
| [tools.md](tools.md) | Every script in `tools/`, with usage and sample output |
| [testing-on-device.md](testing-on-device.md) | Safe flashing procedure, backups, how to read the results |
| [porting-guide.md](porting-guide.md) | A generic checklist to bring up another Qualcomm device, distilled from this port |
| [open-issues.md](open-issues.md) | What is untested, unknown or still to do |
| [history-of-mistakes.md](history-of-mistakes.md) | Wrong turns and corrections, so you do not repeat them |
| [first-userland-boot.md](first-userland-boot.md) | The first userland boots: the reset at 14.7 s, the composer, Lomiri, the table of open points |
| [vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md) | Why AppArmor broke the composer, and our own `vndservicemanager` that fixes it without touching the vendor (design, limits, device traces) |
| [mirror-gitlab.md](mirror-gitlab.md) | The read-only GitLab mirror: workflow, token, protected branches |

## Conventions

- All numbers are bytes unless a unit is written.
- `stock` means the MIUI 12.5 (`V12.5.2.0.RCOMIXM`, Android 11) image of the device.
- `port` / `ours` means what this repository builds.
- Commands starting with `fastboot` change the device. Read
  [testing-on-device.md](testing-on-device.md) first.
