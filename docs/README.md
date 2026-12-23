# GinkgoTouch documentation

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
| Kernel builds in CI (clang, `ginkgo-perf_defconfig` + fragments) | works **[offline]** |
| `boot.img` / `recovery.img` / device tarball in CI | works **[offline]** |
| Bootloader accepts our `boot.img` (kernel + DTB + Halium ramdisk) | **works with our own `dtbo.img`** **[device]** |
| Halium initrd runs, USB debug shell (telnet) reachable | **not verified yet** |
| `ubuntu.img` rootfs boots to Lomiri | not tried |
| Wi-Fi, modem, audio, camera, GPU | not tried |

## Index

| Document | What is in it |
| --- | --- |
| [hardware-and-partitions.md](hardware-and-partitions.md) | Device facts, partition sizes, the stock boot image, the MIUI baseline |
| [boot-image-layout.md](boot-image-layout.md) | Boot header v2, offsets, the memory overlap trap, the kernel command line |
| [bootloader-behavior.md](bootloader-behavior.md) | **How the bootloader accepts or rejects an image**, every experiment and its result, theories we disproved |
| [dtb-and-dtbo.md](dtb-and-dtbo.md) | **The key finding**: the DTB and the dtbo overlay must be a matched pair |
| [kernel-config.md](kernel-config.md) | Defconfig plus fragments, Halium options, size reduction, what the config diff tells us |
| [build-pipeline.md](build-pipeline.md) | `deviceinfo` explained, the CI jobs, every build error we hit and its fix |
| [halium-initrd.md](halium-initrd.md) | What the Halium initrd does, the USB debug shell, `systempart`, how to debug a failed boot |
| [udev-rules.md](udev-rules.md) | `70-ginkgo.rules`: origin, location, caveats |
| [tools.md](tools.md) | Every script in `tools/`, with usage and sample output |
| [testing-on-device.md](testing-on-device.md) | Safe flashing procedure, backups, how to read the results |
| [porting-guide.md](porting-guide.md) | A generic checklist to bring up another Qualcomm device, distilled from this port |
| [open-issues.md](open-issues.md) | What is untested, unknown or still to do |
| [history-of-mistakes.md](history-of-mistakes.md) | Wrong turns and corrections, so you do not repeat them |

## Conventions

- All numbers are bytes unless a unit is written.
- `stock` means the MIUI 12.5 (`V12.5.2.0.RCOMIXM`, Android 11) image of the device.
- `port` / `ours` means what this repository builds.
- Commands starting with `fastboot` change the device. Read
  [testing-on-device.md](testing-on-device.md) first.
