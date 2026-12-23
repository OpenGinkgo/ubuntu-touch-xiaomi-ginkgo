> This page exists in both repositories (kernel repository: [hardware-and-partitions.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/hardware-and-partitions.md)). Keep both in sync.

# Hardware and partitions

## The device

| | |
| --- | --- |
| Model / codename | Xiaomi Redmi Note 8, `ginkgo` (the Redmi Note 8T, `willow`, shares the SoC) |
| SoC | Qualcomm SM6125 ("trinket", Snapdragon 665) |
| Android baseline used | MIUI 12.5 `V12.5.2.0.RCOMIXM`, Android 11 |
| Kernel | 4.14.190 (stock and LineageOS `lineage-18.1`) |
| Partition scheme | **A-only** (no slots), so no `_a`/`_b` suffixes |
| Boot image header | **v2** (the DTB lives in its own section) **[device]** |

Halium 11 is the newest Halium base that matches this hardware's Android 11 vendor firmware.

## Partition sizes

Measured with `fastboot getvar partition-size:<name>` **[device]**:

| Partition | Size (hex) | Size (bytes) |
| --- | --- | --- |
| `boot` | `0x4000000` | 67,108,864 |
| `recovery` | `0x4000000` | 67,108,864 |
| `dtbo` | `0x1800000` | 25,165,824 |

The unusually large `boot` partition (64 MiB) is not a constraint for us. The constraint is what
the bootloader accepts, see [bootloader-behavior.md](bootloader-behavior.md).

## The stock boot image

Unpacked with `unpack_bootimg` from the AOSP `mkbootimg` tools **[device]** (read from the real
`boot.img` of the MIUI 12.5 package):

| Field | Value |
| --- | --- |
| header version | 2 |
| page size | 4096 |
| kernel offset | `0x00008000` |
| ramdisk offset | `0x01000000` |
| tags offset | `0x00000100` |
| dtb offset | `0x01f00000` |
| **ramdisk size** | **0** (the stock boot image has no ramdisk) |
| OS version / patch level | 11.0.0 / 2022-02 |
| recovery dtbo size | 0 |
| kernel (`Image.gz`) | 15,014,973 bytes, 35,795,456 bytes decompressed |
| dtb section | 1,172,101 bytes, 11 concatenated devicetrees, see [dtb-and-dtbo.md](dtb-and-dtbo.md) |

Stock command line:

```
console=ttyMSM0,115200n8 androidboot.hardware=qcom androidboot.console=ttyMSM0 androidboot.memcg=1
lpm_levels.sleep_disabled=1 video=vfb:640x400,bpp=32,memsize=3072000 msm_rtb.filter=0x237
service_locator.enable=1 swiotlb=1 earlycon=msm_geni_serial,0x4a90000 loop.max_part=7
cgroup.memory=nokmem,nosocket buildvariant=user
```

The stock kernel is `Image.gz` plus a *separate* DTB section. It is **not** `Image.gz-dtb`
(an early wrong assumption, see [history-of-mistakes.md](history-of-mistakes.md)).

## Getting the stock files

- The fastboot ROM from Xiaomi contains `images/boot.img`, `recovery.img`, `system.img`, ... The
  `dtbo.img` may be missing from the package of some versions.
- To dump the *current* dtbo partition from a running ROM with root:
  `adb exec-out su -c "dd if=/dev/block/bootdevice/by-name/dtbo bs=4M" > dtbo_backup.img`
  (expect 25,165,824 bytes). Always do this before flashing a different dtbo.

## Hardware identifiers used elsewhere

| What | Value | Where it matters |
| --- | --- | --- |
| USB controller | `4e00000.dwc3` (`ssusb@4e00000` / `dwc3@4e00000` in the DT) **[offline]** | `androidboot.usbcontroller=` |
| Early console UART | `msm_geni_serial` at `0x4a90000` | `earlycon=` (needs a serial cable, not used so far) |
| `msm-id` of the SoC | `0x18a` (rev `0x10000`) | which DTB the bootloader picks |
