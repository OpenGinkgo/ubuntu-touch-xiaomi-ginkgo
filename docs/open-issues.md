# Open issues

What is not done, not tested, or not understood. Contributions welcome.

## Blocking the first real Ubuntu Touch boot

| Item | Status |
| --- | --- |
| Halium initrd and rootfs | **[device]** the initrd runs and the PC sees `1209:0004` plus a new `enx...` network interface, **not** the panic id `18d1:d001`; so a later stage probably runs (**[hypothesis]**). Next: SSH in, see [testing-on-device.md](testing-on-device.md) |
| Flash `ubuntu.img` (to `system`, with `systempart=`) and boot | unknown whether it was flashed in the successful test; the phone stays on the Redmi logo with no UI |
| Display / Android container (hwcomposer, Lomiri) | next step; compare with the willow port, see below |
| Make the CI produce the `dtbo.img` and flash it with `boot.img` | implemented, **needs one CI run to confirm** the artifact |

## Never tested (do not assume)

- **A kernel size limit.** Round 1 in [bootloader-behavior.md](bootloader-behavior.md) suggested
  limits around 15.1 MB (kernel file) and between 4.1 and 8 MiB (ramdisk), but those images were
  booted with `fastboot boot`, which turned out to be unreliable. Re-run F2 and R1 flashed if you
  need to know.
- **DTB nodes that were never swapped:** `/firmware` (`slotselect`), `/reserved-memory` and
  `/soc` (Y1, Y2, Y4). We do not know whether the bootloader cares.
- **Whether the LineageOS overlay (board id `0x22`, "IDP") is right at runtime** for this
  hardware. It passes the bootloader; the board-specific nodes (touch, panel, regulators,
  audio codec) are unverified.
- **What was in the dtbo partition during the early rounds.** It was never dumped. We know only
  that the stock DTB was accepted with it and ours was not.
- **vbmeta:** whether our images need verification disabled.
- **Different ramdisk/dtb offsets.** Only `0x02000000`/`0x01f00000` were used in accepted images.

## Debuggability

- **No `pstore`/`ramoops`.** The stock DTB reserves `ramoops@61600000` (4 MB: console 1 MB,
  pmsg 2 MB, record 512 KB). To read the previous boot's kernel log from another ROM: enable
  `CONFIG_PSTORE`, `PSTORE_CONSOLE`, `PSTORE_PMSG`, `PSTORE_RAM` and add that node to our DT
  (patch the DTS in CI). The phone must reset without losing RAM; a forced power-button reset may
  not preserve it.
- **Serial console.** `earlycon=msm_geni_serial,0x4a90000` is in the command line, but nobody
  has attached a UART.

## Hardware

- **Wi-Fi.** The driver (`qcacld-3.0`, `CONFIG_QCA_CLD_WLAN=m`) is built as a module, but
  `deviceinfo_kernel_disable_modules="true"` and the kernel release ships no modules. Install and load
  `wlan.ko`, check the vermagic; the stock vendor module will probably not match.
- **Memory map.** The stock DTB shifts the ADSP/IPA/GPU regions by `+0x400000` and makes the ADSP
  region 4 MB bigger. If the Xiaomi firmware blobs are used, our DT must agree with them.
- **`slotselect` in the DTB.** The LineageOS tree says `wait,slotselect,avb` for the vendor
  partition but this device is A-only.
- **Everything else:** modem, audio, camera, GPU (Adreno 610), sensors, NFC, fingerprint, GPS,
  display brightness, battery/charging: not tried.

## Recovery

- The UBports recovery ramdisk is about 16 MB; whether the bootloader accepts a ramdisk that big
  is the open size question above. `recovery.img` is built (`deviceinfo_has_recovery_partition`)
  but untested. `build-tarball-mainline.sh` logs a harmless warning about a missing
  `ramdisk-recovery-overlay` directory.

## Userland

- **UI scale.** `overlay/system/etc/ubuntu-touch-session.d/android.conf` contains only comments;
  `GRID_UNIT_PX` and `QTWEBKIT_DPR` must be tuned on the first graphical boot.
- **udev rules.** `70-ginkgo.rules` comes from the Redmi Note 8T and is untested on ginkgo; see
  [udev-rules.md](udev-rules.md).
- **Missing libraries/packages for hardware services** (the usual Halium work).

## Cleanups

- `halium/config/slim.config` in the kernel repository exists because of a size theory that did not explain the failure.
  It is harmless, and the images that were accepted were built with it. Removing it should be
  tested.
- Drop the debug-only options listed in [kernel-config.md](kernel-config.md) if you want a leaner
  kernel.
- The generic build scripts could use a unit test for `fetch-kernel.sh` (today it was exercised by hand with a local release directory).
- The first full CI run with a real kernel release (`kernel-check` through `devel-flashable`) is still to be seen; see the status table in [build-pipeline.md](build-pipeline.md).
