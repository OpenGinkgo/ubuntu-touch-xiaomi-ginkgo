# Boot image layout

## What `deviceinfo` produces

```
deviceinfo_bootimg_header_version="2"
deviceinfo_flash_pagesize="4096"
deviceinfo_flash_offset_base="0x00000000"
deviceinfo_flash_offset_kernel="0x00008000"
deviceinfo_flash_offset_ramdisk="0x02000000"   # stock: 0x01000000, see below
deviceinfo_flash_offset_second="0x00000000"
deviceinfo_flash_offset_tags="0x00000100"
deviceinfo_flash_offset_dtb="0x01f00000"
```

A boot image v2 contains: kernel (`Image.gz`), ramdisk (the Halium initrd, about 4.1 MB), a DTB
section and the command line. The DTB section is separate, so we use plain `Image.gz`, not
`Image.gz-dtb`.

## The memory overlap trap **[source]**

The offsets are physical offsets from `base`. With the stock values the regions would be:

| Region | Start | Size we have | End |
| --- | --- | --- | --- |
| kernel | `0x00008000` | 15 MB compressed, **38 MB decompressed** | up to ~`0x025xxxxx` |
| ramdisk (stock offset) | `0x01000000` | ~4 MB | `0x01400000` |
| dtb | `0x01f00000` | ~0.3 MB | `0x01f50000` |

The stock kernel works with a ramdisk at `0x01000000` only because the stock ramdisk has size 0.
Our ramdisk is real, so we moved it to `0x02000000`, above the DTB and the decompressed kernel.
The CI has a sanity check (job `devel-flashable`) that fails if kernel, ramdisk and dtb regions
overlap or if the ramdisk is smaller than 1 MB.

**[hypothesis]** Qualcomm's UEFI-based bootloader may ignore these header addresses and use
its own load addresses. We never tested other offsets: every image the bootloader accepted used
the offsets above, and moving the ramdisk to `0x02000000` did not change the outcome of an image
that was being rejected for another reason (the DTB). So the move is a precaution that has not
been proven necessary. We keep the layout consistent because the header is the documented
contract.

## Header fields we verified

- Header v2 stores the DTB size at byte offset 1648 and its address at 1652 (the CI sanity check
  parses them).
- OS version `11.0.0` and patch level `2022-02` are copied from the stock image. **[hypothesis]**
  They matter for Android's rollback protection, not for our boot, but copying them costs nothing.

## Kernel command line

Current value (`deviceinfo_kernel_cmdline`):

| Parameter | Meaning | Read by |
| --- | --- | --- |
| `console=ttyMSM0,115200n8`, `earlycon=msm_geni_serial,0x4a90000` | serial console | kernel |
| `androidboot.hardware=qcom`, `androidboot.console=ttyMSM0`, `androidboot.memcg=1` | Android init properties | Android (inside the Halium container) |
| `lpm_levels.sleep_disabled=1`, `msm_rtb.filter=0x237`, `service_locator.enable=1`, `swiotlb=1` | Qualcomm kernel tuning copied from stock | kernel |
| `video=vfb:640x400,bpp=32,memsize=3072000` | virtual framebuffer reservation | kernel |
| `loop.max_part=7`, `cgroup.memory=nokmem,nosocket` | loop partitions, cgroup memory | kernel |
| `buildvariant=user` | Android build variant | Android |
| `androidboot.configfs=true`, `androidboot.usbcontroller=4e00000.dwc3` | USB gadget via configfs on the right controller | Android's `init.usb.configfs.rc` **[source]** |
| `systempart=/dev/disk/by-partlabel/system` | mount this partition as the Halium rootfs | **Halium initrd** **[source]** |

Important: the Halium initrd reads `systempart=` and `androidboot.mode=` but **not**
`androidboot.configfs` or `androidboot.usbcontroller`. Those two are for the Android side that
starts later. See [halium-initrd.md](halium-initrd.md).

### `systempart` trade-off

`systempart=` selects the block device the initrd mounts as the root filesystem in the
`partition` layout, so `ubuntu.img` must be flashed to the `system` partition (sized by
`deviceinfo_system_partition_size`, 3584M). The initrd also still needs a mountable `userdata`.
If the system partition still holds another ROM, the initrd tries to boot *that* instead of
failing into the USB debug shell. To only reach the debug shell, build an image without
`systempart`. See [halium-initrd.md](halium-initrd.md) for the two rootfs layouts.

The kernel command line limit for header v2 is 1536 bytes (512 + 1024 extra). Ours is about 446 (it includes `security=apparmor`); the bootloader cut at about 511 in earlier tests, so keep it below that.
