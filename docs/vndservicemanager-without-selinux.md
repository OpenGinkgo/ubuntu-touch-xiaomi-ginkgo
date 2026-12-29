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

## Step 1: which definition wins? [device]

`halium-overlay/system/etc/init/00-ginkgo-vndservicemanager.rc` (a copy of the vendor rc) was
added. Boot log of that image:

```
init: Parsing file /system/etc/init/00-ginkgo-vndservicemanager.rc...
init: Parsing file /vendor/etc/init/vndservicemanager.rc...
init: /vendor/etc/init/vndservicemanager.rc: 1: ignored duplicate definition of service 'vndservicemanager'
```

So a service defined in the Android system image replaces the vendor's definition, and the vendor
partition is not touched. The overlay mount was
`halium-overlay-init on /android/system/etc/init type overlay (ro,...,lowerdir=/usr/share/halium-overlay//system/etc/init://system/etc/init)`.
The `.halium-overlay-dir` marker is what lets a new file appear in an existing directory.

## Step 2: our own vndservicemanager

`tools/vndservicemanager/` (Apache-2.0, plain C, **static aarch64**, about 600 KB). The same
overlay mechanism puts it in `/android/system/bin/vndservicemanager` (`build.sh` builds it and
adds `halium-overlay/system/bin/` with the marker); the rc now runs `/system/bin/vndservicemanager
/dev/vndbinder`.

- `binder_loop.c` opens the device, becomes context manager and turns BR_* commands into calls.
- `svcmgr.c` is the registry: `android.os.IServiceManager` without any SELinux check.
- `parcel.c` is the small Parcel reader and writer it needs.
- Static, so the linker namespaces do not apply to it, and nothing links against libselinux.

Implemented: `getService`, `checkService`, `addService`, `listServices`,
`registerForNotifications` / `unregisterForNotifications` (with the `onRegistration` oneway call),
death notifications (a service that dies disappears from the list), `isDeclared` (false),
`getDeclaredInstances` (empty), `updatableViaApex` and `getConnectionInfo` (null), ping and
interface transactions. As in AOSP's `VENDORSERVICEMANAGER` build there is no VINTF check.
Not implemented (raise `EX_UNSUPPORTED_OPERATION`): lazy services
(`registerClientCallback`, `tryUnregisterService`) and `getServiceDebugInfo`.

### What it does **not** do (read this)

- **No access control per service.** The AOSP one asks SELinux whether a caller may add or find a
  name. This one only refuses `addService` from app UIDs (>= 10000, as AOSP does). With SELinux
  off nothing else could enforce it anyway; `/dev/vndbinder` is reachable only by processes the
  Android container and AppArmor let in.
- The wire format (the header of a request, the status in a reply, the flat binder objects) was
  written from the AOSP and kernel sources, **not captured from a real client**. The host tests
  only prove that the reader and the writer agree with each other. The first run on the device
  is the real test.
- Transaction codes 5 to 7 (`registerForNotifications`, `unregisterForNotifications`,
  `isDeclared`) come from the current `IServiceManager.aidl`; the codes are append-only, but the
  Android 11 file itself was not read.

### Review against the kernel driver

The code was read against the 4.14 `drivers/android/binder.c` by a second reviewer. Command
encodings, handle lifetime (acquire before freeing the request buffer, death records), replies with
handle objects and a null binder without an offsets entry were found correct. Two findings were
fixed: oneway notifications are now sent **after** the reply (a failed oneway makes the driver skip
the following commands, which would have left the caller blocked), and the death cookie carries a
generation so a stale `BR_DEAD_BINDER` cannot remove a service that reused the handle number. This
is reading, not running: nothing here has run against a real binder device yet.

### Tests

```bash
make -C tools/vndservicemanager test      # host, ASAN + UBSAN: 67 checks and a 200000-round fuzz
make -C tools/vndservicemanager CROSS=aarch64-linux-gnu-   # the real binary
```

CI installs `gcc-aarch64-linux-gnu libc6-dev-arm64-cross` and runs the host test first.

### Test on the device

```bash
adb shell "pgrep -af vndservicemanager"                 # /system/bin/vndservicemanager /dev/vndbinder
adb shell "dmesg | grep -i vndservicemanager"
adb shell "logcat -d | grep vndservicemanager"          # "context manager of /dev/vndbinder", "added '...'"
adb shell "lxc-attach -n android -- /system/bin/lshal | grep -i composer"
```

Expected: `added 'display.qservice'` (or whatever the composer registers) in logcat, the composer
in `lshal`, Lomiri starting. Try it first **without** `security=apparmor`, then with it.

## First run on the device [device]

The binary starts, becomes context manager, accepts `addService` (`added 'display.qservice'`) and
sees the death of the composer. But the composer then calls `getService("display.qservice")`
right after adding it and gets nothing for 5 s (`Waiting for service ... Returning NULL`), so it
gives up (`failed to open hwcomposer device`) and init restarts it every 5 s. Cause: the missing
stability int32, see the next section.

### Cause found with the trace [device]

Every binder in a Parcel is followed by an **int32 stability level** (Android 10 and later;
vendor = 3). The trace shows it: an `addService("display.qservice")` request is 148 bytes
(112 header and name, 24 flat object, then stability, allowIsolated, dumpPriority), and our
reply to `checkService` was 28 bytes (status and flat object only), one int short, so libbinder
could not read the binder and returned null. Also the strict-mode word of the header is
`0x80000000`, not what the first version wrote. Fixed: the stability is parsed from `addService`,
stored with the service and echoed in `getService`, `checkService` and the notifications. The
header bytes and the 148 and 32 byte sizes are now checked in `test_svcmgr.c` against the bytes
captured on the device.

### After the fix, run by hand [device]

The fixed binary was started by hand (`setpriv --reuid=1000`, stock service stopped). The trace shows
`added 'display.qservice' (handle 1, stability 3)`, then `checkService` answered with 32 bytes
(`offs=1(@4)`, ending in `03000000`), and `lshal` lists `android.hardware.graphics.composer@2.1`
to `@2.4` `IComposer/default`. Not shown yet: that the composer stays up (same pid for a minute)
and that Lomiri starts on an image that carries this binary.

Still open: `vendor.qcom.PeripheralManager` is asked for (about every 100 ms, answered with a null
binder) but nobody registers it. Which process should register it, and whether it needs SELinux
too, is not known. Look at `ps -A | grep -i pm-` and `logcat -d | grep -i -E 'pm-service|PeripheralManager'`.

## Debugging without flashing

`VNDSM_TRACE=1` logs every request and reply with a hex dump, `VNDSM_LOG_STDERR=1` also prints to
the terminal. Rejected requests are always logged. To run a freshly built binary by hand:

```bash
make -C tools/vndservicemanager CROSS=aarch64-linux-gnu-
adb push tools/vndservicemanager/vndservicemanager /tmp/vndsm      # or scp -P 8022
# on the phone (ssh -p 8022 phablet@...):
sudo lxc-attach -n android -- /system/bin/stop vndservicemanager
sudo env VNDSM_TRACE=1 VNDSM_LOG_STDERR=1 /tmp/vndsm /dev/vndbinder
```

The device node is the same driver instance inside and outside the container, so the context
manager can be any process. Android's init restarts the stock one after a few seconds if `stop`
did not take; then kill it and start yours quickly.

## Still open

- `keystore` aborts without SELinux as well (system binary): separate step.
- `ginkgo-selinux-policy.service` and `load-selinux-policy.sh` are removed: with `security=apparmor` (now in the default command line) there is no SELinux policy to load **[device]**.
