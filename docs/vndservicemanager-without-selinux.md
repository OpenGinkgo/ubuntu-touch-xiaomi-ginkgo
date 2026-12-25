# vndservicemanager without SELinux

Goal: `security=apparmor` (click apps need AppArmor) **and** a working composer, without touching
the vendor partition (UBports Installer eligibility). Evidence tags: [device], [source],
[hypothesis].

## The problem

- This 4.14 kernel runs one major LSM only; SELinux and AppArmor exclude each other [source].
- Vendor `/vendor/bin/vndservicemanager` aborts with `Check failed: selinux_status_open(true) >= 0`
  in `android::Access::Access()` when SELinux is off [device]. That class exists only in the
  AIDL-based AOSP 11 `servicemanager`, built for the vendor [hypothesis from the log line].
- Without it nothing registers on `/dev/vndbinder`, so the composer never publishes
  `display.qservice` and Lomiri does not start [device].
- AppArmor itself works: 22 profiles in enforce mode, `aa-exec` ok [device].

## Facts gathered on the device [device]

- It imports exactly 11 functions from `libselinux.so` (`@LIBSELINUX_R`): `freecon`, `getcon`,
  `getpidcon`, `selabel_close`, `selabel_lookup`, `selinux_android_vendor_service_context_handle`,
  `selinux_check_access`, `selinux_set_callback`, `selinux_status_open`, `selinux_status_updated`,
  `selinux_vendor_log_callback`.
- Vendor rc: `service vndservicemanager /vendor/bin/vndservicemanager /dev/vndbinder`, class core,
  user system, group system readproc.
- `/android` is `android-rootfs.img` mounted read-only; `/android/vendor` is the stock vendor
  partition (`mmcblk0p85`, ro). The image is part of our build (inside `ubuntu.img`), not vendor.
- The `[vendor]` linker namespace is isolated (permitted: `/odm`, `/vendor`, `/system/vendor`).
  `libselinux.so` reaches vendor binaries through the link to the `system` namespace, i.e. from
  `/android/system/lib64/libselinux.so` of the GSI. There is no copy in the VNDK APEX.
- `/android/odm/*` and `/android/system/vendor` are symlinks into `/vendor`, so there is no
  neutral directory in the vendor namespace where a preloaded shim could live.
- `/android/system/etc/init` exists (GSI).

## Rejected

- Binary patch of the vendor binary: a hack, and it ships a modified vendor blob.
- Replacing `/system/lib64/libselinux.so`: affects init, servicemanager, hwservicemanager and
  keystore, not only vndservicemanager.
- `LD_PRELOAD` of a shim: blocked by the isolated vendor namespace, and the only permitted paths
  are the vendor's own.

## Plan

1. **Step 1 (this change): which definition wins?** `halium-overlay/system/etc/init/` gets a
   `00-ginkgo-vndservicemanager.rc` identical to the vendor one. Android init parses
   `/system/etc/init` before `/vendor/etc/init` and ignores a duplicate service without
   `override` [source: init's service parser, not re-read here]. Expected `dmesg` line:
   `ignored duplicate definition of service 'vndservicemanager'` pointing at the vendor file.
2. **Step 2: our own `vndservicemanager`** in `/system/bin`, built in CI with the NDK: becomes
   the binder context manager of `/dev/vndbinder`, no SELinux checks. Needs the Android 11
   `IServiceManager` AIDL surface; not written yet.
3. `keystore` aborts without SELinux as well (system binary, not isolated): separate step.

## Test of step 1

```
adb shell "dmesg | grep -i 'vndservicemanager'"
adb shell "ls -la /android/system/etc/init | grep ginkgo"
adb shell "mount | grep 'android/system/etc/init'"
adb shell "pgrep -a vndservicemanager"
```

Not yet confirmed that `mount-halium-overlay` accepts a new file in a directory with the
`.halium-overlay-dir` marker [source: UBports overlay docs] on this image.
