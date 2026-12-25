# Open issues

What is not done, not tested, or not understood. Contributions welcome.

## Blocking the first real Ubuntu Touch boot

| Item | Status |
| --- | --- |
| Reset loop at about 14.7 s | **fixed [device]** by the kernel MTP/PTP patch: the phone stays up. See [first-userland-boot.md](first-userland-boot.md) |
| No UI at boot: Mir cannot find a VT | **[device]** with the policy loaded and `--console-provider=none` the wizard starts; the kernel gets `CONFIG_VT=y` so `lsc-wrapper` works unchanged (untested); see [first-userland-boot.md](first-userland-boot.md) |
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

- **pstore works [device].** After a reset, `systemd-pstore` archives `console-ramoops-0`,
  `dmesg-ramoops-*` (oops/panic dumps) and `pmsg-ramoops-0` into `/var/lib/systemd/pstore/`; read
  them from the recovery. Recipe: [testing-on-device.md](testing-on-device.md).
- **Serial console.** `earlycon=msm_geni_serial,0x4a90000` is in the command line, but nobody
  has attached a UART.

## Hardware

- **Wi-Fi.** The driver (`qcacld-3.0`, `CONFIG_QCA_CLD_WLAN=m`) is built as a module, but
  the driver is built into the kernel now (`CONFIG_QCA_CLD_WLAN=y`), so there is no module to match.
  It still needs the vendor firmware and config files, and the `ipa_fws` helper from the willow
  port ([willow-port.md](willow-port.md)) enables the WLAN device node.
- **Memory map and `slotselect`.** The *base* DTB differs from stock here, but the Ginkgo overlay
  overrides both (ADSP `0x2200000`, IPA/GPU regions, vendor `fsmgr_flags = "wait,avb"`)
  **[source]**. Confirm on a running device with `/proc/device-tree`.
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

## After the first Lomiri boot

Click apps (AppArmor), camera, audio, Bluetooth and suspend: see the table in
[first-userland-boot.md](first-userland-boot.md). AppArmor and SELinux cannot both be active in this
4.14 kernel; whichever is chosen, the other side needs a workaround (see the kernel repo's
`docs/kernel-config.md`).

The vendor `vndservicemanager` needs SELinux, so `security=apparmor` stops the composer. Plan and
evidence: [vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md).
