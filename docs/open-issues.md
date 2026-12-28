# Open issues

What is not done, not tested, or not understood. Contributions welcome.

## Done (kept for the record)

| Item | Status |
| --- | --- |
| Reset loop at about 14.7 s | **fixed [device]** by the kernel MTP/PTP patch. See [first-userland-boot.md](first-userland-boot.md) |
| No UI at boot: Mir cannot find a VT | **fixed [device]**: the kernel has `CONFIG_VT=y`, Lomiri starts on its own |
| `ubuntu.img` flashed to `system` boots | **works [device]**, Lomiri and the setup wizard |
| Composer needs a service manager without SELinux | **works [device]** with our own `vndservicemanager`, see [vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md) |
| AppArmor and click apps | **works [device]** with `security=apparmor` (22 profiles enforce) |

## Next

| Item | Status |
| --- | --- |
| Make `security=apparmor` the default | decision pending; today it is passed with `extra_cmdline`. The SELinux policy loader (`ginkgo-selinux-policy.service`) is not needed in that mode and can go once the default changes |
| Audio | the mix port "primary output" is missing |
| Bluetooth | `bluebinder` loops; the gbinder API level is the suspect **[hypothesis]** |
| Camera | `qtubuntu-camera` crashes |
| Suspend | no suspend entry in the power HAL |
| Keystore | aborts without SELinux |
| Boot time | slow steps listed in [first-userland-boot.md](first-userland-boot.md) |
| A tagged release | pin the kernel tag, pre-release, no debug image |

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

- **pstore works [device].** After a reset, `systemd-pstore` archives `console-ramoops-0`,
  `dmesg-ramoops-*` (oops/panic dumps) and `pmsg-ramoops-0` into `/var/lib/systemd/pstore/`; read
  them from the recovery. Recipe: [testing-on-device.md](testing-on-device.md).
- **Serial console.** `earlycon=msm_geni_serial,0x4a90000` is in the command line, but nobody
  has attached a UART.

## Hardware

- **Wi-Fi** works **[device]** (driver built in, `CONFIG_QCA_CLD_WLAN=y`; the `ipa_fws` helper from the willow port enables the device node, see [willow-port.md](willow-port.md)).
- **Memory map and `slotselect`.** The *base* DTB differs from stock here, but the Ginkgo overlay
  overrides both (ADSP `0x2200000`, IPA/GPU regions, vendor `fsmgr_flags = "wait,avb"`)
  **[source]**. Confirm on a running device with `/proc/device-tree`.
- **Not tried or not working:** modem beyond SIM detection, audio, camera, sensors beyond rotation, NFC, GPS, battery/charging details. Display, GPU (Adreno 610), backlight, fingerprint wake and LED work **[device]**.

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

## After the first Lomiri boot

The table of open points is in [first-userland-boot.md](first-userland-boot.md). AppArmor and
SELinux cannot both be active in this 4.14 kernel; we chose AppArmor (Ubuntu Touch needs it for
click apps) and replaced the one vendor piece that needs SELinux:
[vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md).
