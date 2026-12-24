# The Halium 9 community port (willow / ginkgo)

UBports has a Halium 9 / Ubuntu Touch 16.04 port for the Redmi Note 8 and 8T
(`xiaomi-ginkgo-willow`, `community-ports/android9/xiaomi-redmi-note-8t`, Apache-2.0, 23 commits).
It is the same SoC (SM6125), so it is the best reference we have. The maintainer supplied the
repository as a zip; the notes below come from reading its files **[source]**. Nothing from it has
run on this port yet.

## What the repository contains

Only `deviceinfo`, `build.sh`, a GitLab CI file and an overlay (five files). The kernel lives in a
separate repository (`kernel-xiaomi-willow`, branch `halium-9.0`, `vendor/ginkgo-perf_defconfig`,
built with clang), which we could not read.

## `deviceinfo` compared with ours

| Item | Halium 9 port | Ours | Comment |
| --- | --- | --- | --- |
| `bootimg_os_version`, patch level | 9, 2021-09-01 | 11, 2022-02 | ours copies the MIUI 12.5 boot image |
| Kernel | own tree, `halium-9.0` | `halium-kernel-xiaomi-ginkgo` (LineageOS 18.1 based) | |
| `deviceinfo_dtbo` | built from the kernel tree | built from the kernel tree | same approach: the kernel builds the overlay, the image repository ships both |
| `systempart=/dev/disk/by-partlabel/system` | yes | yes | |
| Ramdisk offset | `0x01000000` | `0x02000000` | ours is higher because our kernel decompresses to about 38 MB, see [boot-image-layout.md](boot-image-layout.md) |
| Header | v0 style, `second` offset `0x00f00000` | v2 with DTB section | Android 11 stock layout |
| `firmware_class.path=/vendor/firmware_mnt/image` | **yes** | no | where the modem/DSP firmware is mounted; candidate for us, **untested** |
| `console=tty0` | yes | no | |
| `androidboot.configfs=true`, `androidboot.usbcontroller=4e00000.dwc3` | no | yes | from the stock MIUI 12.5 command line |

## The overlay, file by file

| File in the Halium 9 port | What it does | What we did |
| --- | --- | --- |
| `system/lib/udev/rules.d/70-willow.rules` | device node permissions | already adopted as `70-ginkgo.rules` ([udev-rules.md](udev-rules.md)), identical apart from the name **[offline]** |
| `system/etc/ubuntu-touch-session.d/android.conf` | `GRID_UNIT_PX=20`, `QTWEBKIT_DPR=2.0`, `FORM_FACTOR=handset` | adopted the same three values. They were tuned for Halium 9 and may need changing |
| `system/etc/ofono/ril_subscription.d/ginkgo.conf` | two SIM slots over binder (`slot1`, `slot2`), `SetRadioCapability=off`, no radio power cycling | copied unchanged; the file only matters once ofono runs |
| `system/etc/init/ipa_fws.conf` (Upstart) | after Android's `/vendor` is mounted: `echo 1 > /dev/ipa` if `ipa_fws.mdt` exists, `echo ON > /dev/wlan` | rewritten as a systemd unit `ipa-fws.service` plus `/usr/lib/ginkgo/ipa-fws.sh`. **Untested**; the unit ordering assumes `lxc-android-config.service` exists in the Halium 11 rootfs, and the script gives up after two minutes instead of blocking |
| `system/etc/init/repowerd.override` (Upstart) | `REPOWERD_BACKLIGHT_BACKEND=sysfs`, because the Android lights HAL misbehaves with repowerd | systemd drop-in `repowerd.service.d/ginkgo-backlight.conf`. Harmless if the unit has another name, **untested** |

Upstart does not exist in current Ubuntu Touch rootfs images, which is why two of the files
are translated rather than copied. All new overlay files live under `overlay/system/usr/lib` or
`overlay/system/etc` of this repository.

## Not taken over

- The kernel and its config: we use LineageOS 18.1, they use a Halium 9 tree.
- The generic build tools clone: they download the original UBports tools at build time; we vendor
  the scripts.
- CI: the Halium 9 pipeline builds `system.img` from the UBports `16.04/arm64/android9/devel`
  channel.

## Open question for the display

The phone stays on the Redmi logo after the initrd. What starts Lomiri on Halium 11 needs the
Android container (`lxc@android`), `hwcomposer`/`gralloc` and a GPU driver (Adreno 610) that match
the vendor partition. None of that is configured in the Halium 9 overlay either, so the display
problem is not answered by this repository; the logs are
([testing-on-device.md](testing-on-device.md), [tools.md](tools.md)).
