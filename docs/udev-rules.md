# udev rules: `70-ginkgo.rules`

```
overlay/system/usr/lib/udev/rules.d/70-ginkgo.rules
```

## What it is

277 udev rules of the form

```
ACTION=="add", KERNEL=="kgsl-3d0", OWNER="system", GROUP="system", MODE="0666"
```

They set owner, group and mode of the device nodes that Qualcomm/Android drivers create (GPU,
audio, camera, modem, IPA, sensors, NFC, binder, ...). On Android the same permissions come from
`ueventd.rc`; Ubuntu Touch needs them as udev rules so the Android container and the Ubuntu side
can open the devices.

## Origin

Adapted from the `70-willow.rules` of the **Redmi Note 8T** (`willow`), renamed to
`70-ginkgo.rules`. The two devices share the SM6125 SoC and most of the platform, so the
device-node list carries over. Nothing in the file has been checked against the device.
**[hypothesis]** that it is correct for ginkgo.

## Why `usr/lib/udev`, not `lib/udev`

`build-tarball-mainline.sh` copies `overlay/*` into the device tarball and then:

- in `usrmerge` mode moves `system/lib` to `system/usr/lib` (because `/lib` is a symlink to
  `/usr/lib` on current Ubuntu);
- in `overlaystore` mode (selected by **any non-empty** `deviceinfo_use_overlaystore`, even `false`; it was ours until the boot test showed that `mount-halium-overlay` applied only files that already exist) moves everything under
  `system/` to `system/opt/halium-overlay/` and does **no** such conversion.

A `lib/` directory in the overlay could therefore conflict with the `/lib` symlink at runtime
**[hypothesis]**. Using `usr/lib` works in both modes **[source]**.

## How the rules reach the rootfs

**Update:** `build.sh` picks `usrmerge` mode when `deviceinfo_use_overlaystore` is empty, and we now leave it unset. The overlay is then copied into the rootfs at build time, so `70-ginkgo.rules` and the units are normal files. The notes below describe the old `overlaystore` mode.

- In `overlaystore` mode the tarball stores the overlay under `system/opt/halium-overlay/`
  (path **[source]**: `build-tarball-mainline.sh`). How the Ubuntu Touch image applies that
  directory at boot (the initrd checks `/android/system/halium`, a different path) was **not**
  verified here. **[hypothesis]** that the file ends up as `/usr/lib/udev/rules.d/70-ginkgo.rules`.
  First thing to check on the running device: `ls /usr/lib/udev/rules.d/70-ginkgo.rules`.
- Separately, the initrd reads the device name from the Android `build.prop`
  (`ro.product.device`) and, if `/usr/lib/lxc-android-config/70-<device>.rules` exists in the
  rootfs and the Android image's own Halium overlay has no `70-android.rules`, bind-mounts that
  file as `/lib/udev/rules.d/70-android.rules`. Our file is a normal extra rules file and is
  loaded by udev like any other. **[source]**

## What to know before relying on it

- **Owners and groups are Android ones**: `system`, `radio`, `audio`, `camera`, `graphics`,
  `bluetooth`, `nfc`, `wifi`, `gps`, `media`, `drmrpc`, `compass`, `usb`, `vpn`, `input`,
  `oem_2901`, `oem_2902`, `oem_2905`, ... (counts: owner `system` 149, `radio` 67, `root` 33).
  If the Ubuntu side lacks those users/groups, udev logs a warning and **ignores that field**
  for the rule. Check with `getent group system radio audio camera`. Whether Ubuntu Touch
  defines them is not verified. **[hypothesis]**
- **Duplicates, last one wins.** These nodes appear more than once: `diag`, `hw_random`, `kgsl`,
  `msm_camera/*`, `rtc0`, `smd0`, `wcnss_ctrl`, `wcnss_wlan`. For example `kgsl` is first
  `root:root 0666` and later `system:system 0666`.
- **SoC-specific paths.** The `by-name` rules list several storage controllers
  (`7824900.sdhci`, `624000.ufshc`, ...) for many Qualcomm SoCs. Only the ones of this device
  matter; the rest are harmless.
- **Old hardware.** Many nodes (`akm8973*`, `htc-acoustic`, `msm_pcm_*`, `mt9t013`, ...) belong
  to phones from 2010 and do not exist on ginkgo. They match nothing.
- `MODE="0666"` on GPU nodes is permissive, taken from the Android defaults.

## Trimming it later

Once the device boots, record which nodes exist (`ls /dev`, `udevadm info -e`) and remove the
rules that match nothing. Keep rules for hardware that is actually present: GPU (`kgsl*`,
`ion`, `dri/*`), audio (`snd/*`, `msm_*`), camera, modem (`smd*`, `ipa*`, `rmnet*`, `qmi*`), NFC,
sensors, `binder`, `hwbinder`, `vndbinder`, `ashmem`, `wlan`.

## How to test

On the running device:

```bash
udevadm test /sys/class/misc/binder 2>&1 | grep -E "70-ginkgo|Unknown (user|group)"
ls -l /dev/binder /dev/ion /dev/kgsl-3d0
```
