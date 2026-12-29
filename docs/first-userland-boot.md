# First userland boot: what the logs showed

Evidence from a boot with `extra_cmdline` (systemd logs forwarded to the kernel log), read after the
phone reset, from the recovery: `/var/lib/systemd/pstore/*` and the persistent journal.

## Facts

| Fact | Evidence |
| --- | --- |
| The bootloader accepts the 511 + 64 byte command line (`cmdline` + `extra_cmdline`) | **[device]** |
| pstore works: console, two `dmesg` dumps and pmsg survive a reset and are archived by `systemd-pstore` | **[device]** |
| The Ubuntu Touch userland starts (systemd 255, NetworkManager, ofono, repowerd, snapd, usb-moded, Lomiri services) | **[device]** |
| The Android container (LXC) starts about 7.8 s after boot and its `init` runs vendor `.rc` files | **[device]** |
| The `1209:0004` gadget and the `enx...` interface come from `usb-moded` (`CONFIGFS detected`) | **[device]** log, vendor id not compared |
| The phone **resets itself at about 14.7 s, every time** | **[device]** |
| Cause of the reset: a NULL dereference in the kernel MTP/PTP gadget code | **[device]** oops + **[source]** code reading |

## The crash

Android `init` runs `init.qcom.usb.rc` from the vendor partition and creates USB functions in the
shared configfs gadget (`/config/usb_gadget/g1`), which `usb-moded` also owns.

1. `mkdir .../functions/mtp.gs0` fails with `Device or resource busy` (`mtp gadget driver failed
   to initialize`): an MTP device already exists, so `misc_register()` of the fixed misc device fails.
2. The error path of `__mtp_setup()` sets the global `_mtp_dev` to `NULL`.
3. The next function, PTP, calls `alloc_inst_mtp_ptp(false)`, which does
   `mutex_init(&fi_mtp->dev->read_mutex)` with `dev == NULL`.
4. `Internal error: Accessing user space memory outside uaccess.h routines: 96000045`, then
   `Kernel panic - not syncing: Fatal exception`. `CONFIG_QCOM_FORCE_WDOG_BITE_ON_PANIC=y` turns
   the panic into an immediate hardware reset.

Call trace: `__mutex_init <- ptp_alloc_inst <- try_get_usb_function_instance <- function_make <-
configfs_mkdir <- SyS_mkdirat` in process `init`.

Which first MTP instance existed is not known **[hypothesis]**: an earlier command of the same
vendor script is the likeliest. The kernel fix (see the kernel repository, `docs/patches.md`)
makes the second attempt fail cleanly instead of crashing.

Consequences: every boot dies at about 14.7 s, which is why SSH never answered (our units are
started later) and why the network interface changes its MAC address on every attempt.

## Not the cause, but still wrong

- **The overlay is not applied for new files.** `mount-halium-overlay` warns that six of our
  overlay items cannot be overlaid (`70-ginkgo.rules`, the ofono config, `ipa-fws`, the repowerd
  drop-in). It can only bind-mount over files that already exist; new files need a
  `.halium-overlay-dir` marker in their directory
  ([UBports overlay docs](https://docs.ubports.com/en/latest/porting/configure_test_fix/Overlay.html)).
  Only `android.conf` (a replacement) was applied. To fix, one change at a time.
- **Android `init` cannot create cgroups.** `libprocessgroup: Failed to mount ... cgroup:
  Operation not permitted` and `createProcessGroup ... Read-only file system` for most services.
- **LXC cannot load its device-control BPF program** (`bpf_program_load_kernel: Invalid
  argument`) and systemd cannot attach its `bpf-firewall` **[hypothesis]**: kernel 4.14 may lack
  features they use.
- SELinux relabeling errors (`Operation not supported on transport endpoint`) are normal without
  a loaded policy **[hypothesis]**.
- The RTC reports 1971; `Unknown username "nfc"`; `/userdata/backups` missing.
- An earlier boot ended at 9.1 s without any oops text in the surviving console log; its cause
  is unknown. If the MTP fix does not change that, look there.

## Result of the kernel fix **[device]**

Same image, no `mask`, kernel with the MTP/PTP patch (`extra_cmdline` with the systemd log flags):

- **No reset.** The phone stayed up until the tester powered it off, 338 s after boot. The oops is gone.
- **The Android container runs fully.** `hwservicemanager` works, `bluebinder` connects to the
  HIDL bluetooth service, and the vendor HALs start (`vendor.hwcomposer-2-4`,
  `vendor.qti.hardware.display.allocator`, `gpu`, `vendor.light-qti`, `vendor.power`, sensors).
- **SSH exists, on port 8022.** `usb-moded-ssh.service` runs
  `sshd -D -o PasswordAuthentication=yes -o PermitEmptyPasswords=yes -o PermitRootLogin=no -o ListenAddress=10.15.19.82:8022`.
  Port 22 is not used, which is why every earlier attempt on 22 was refused. `phablet` logs in
  with an empty password **[device]**.
- **No UI.** `lightdm` starts `unity-system-compositor` (Mir) five times in a row, each time
  `Exception while creating graphics platform` (`graphics-android2.so`), and gives up at 19.7 s
  (`Start request repeated too quickly`). Mir's log does not say why.
- **`vendor.hwcomposer-2-4` restarts every ~5 s** (13.4, 19.9, 25.0, 30.2, 35.4 s ...), so it
  probably crashes in a loop **[hypothesis]**: the exit reason is not in the kernel log. The Android
  `logcat` of the container is the missing piece.
- `hwservicemanager` reports `vendor.display.config@2.0::IDisplayConfig/default` not found once per second.
- Android `init` still cannot create cgroups (`/acct` read-only, no `/dev/stune`, no
  `/dev/cpuset/camera-daemon`); every service logs `createProcessGroup ... Read-only file system`.
- **`fastboot -w` breaks the metadata partition.** It is left raw and
  `mount: /android/metadata: wrong fs type` appears; earlier boots mounted it. Do not erase it
  between tests, or recreate an ext4 filesystem on it from the recovery.
- The clock warnings at 20.6 s come from the camera driver probe (CSID/CPP) and look harmless.

## Why the composer fails: vndservicemanager denies everything

The container's `logcat` (taken over `ssh -p 8022`) shows:

- `vendor.hwcomposer-2-4` waits for `display.qservice` on `/dev/vndbinder`, gives up and exits
  (`SDM: HWCSession::Init: Failed to acquire display.qservice`). As far as I remember the SDM
  source, the composer registers that service itself and then looks it up **[hypothesis]**.
- `vendor.per_mgr` fails the same way: `PerMgrSrv: Adding Peripheral Manager service fail`, so
  `per_proxy` logs `Service vendor.qcom.PeripheralManager didn't start`. Two unrelated vendor
  daemons cannot register on `vndbinder` **[device]**.
- `vndservicemanager` (pid 35) logs `SELinux: Unknown class service_manager`, 130 times in the last
  seconds of the log, in step with the composer's lookups **[device]**. `libselinux` asks the
  kernel for the `service_manager` class and there is none: no policy is ever loaded in the
  container (`init second stage started!` is followed by no policy load; the kernel runs
  `Starting in permissive mode` with nothing loaded) **[device]**.
- No `avc: denied` line exists, because the failure happens before an AV decision.

Reading: the service manager's access check fails for every `add`/`find`, so nothing vendor can
register on `vndbinder`. This connection (error -> refused registration) is **[hypothesis]**; it
fits all the lines above but has not been shown by a change on the device.

Smaller finding: `servicemanager` (pid 33, `/dev/binder`) logs `Parcel: Expecting header
0x53595354 but found 0x6e0061. Mixing copies of libbinder?` about once per second. A client on
the Ubuntu side seems to use the wrong binder protocol level for Android 11 (probably a gbinder
API-level setting) **[hypothesis]**. Not related to the display.

### Result of `selinux=0` **[device]**: wrong direction

Kernel with `CONFIG_SECURITY_SELINUX_BOOTPARAM=y`, `extra_cmdline` starting with `selinux=0`:

- `dmesg`: `SELinux:  Disabled at boot.`
- The old `display.qservice` / `PerMgrSrv` errors disappear, but only because the next process
  never gets that far. `/vendor/bin/vndservicemanager` now **aborts at start**, in a loop (init
  restarts it every 5 s, `received signal 6`):
  `F vndservicemanager: Check failed: selinux_status_open(true ) >= 0`, from
  `android::Access::Access()`. `keystore` aborts too: `SELinux: Could not acquire target context.`
  The `servicemanager` and `hwservicemanager` of the system image keep running.
- Without a context manager on `/dev/vndbinder`, the composer's main thread sleeps in a loop
  (`ProcessState: Not able to get context object on /dev/vndbinder`) and never registers
  `IComposer` or `IDisplayConfig` (`lshal` lists the allocator, `display.color`, wifidisplay,
  but no composer). `hwservicemanager` logs `IComposer/default is not registered` every second.
- So Mir's `Exception while creating graphics platform` is explained by the missing composer
  **[hypothesis]** (libhybris asks `hwservicemanager` for it); `test_hwcomposer` prints nothing.
- `lightdm`'s `Failed to find the current VT` is only a note, not the error.

Conclusion: the vendor binaries need SELinux **enabled** (`/sys/fs/selinux/status` must exist) and
a **loaded policy** that defines the `service_manager` class. `selinux=0` is not a fix.

### Test that was run: turn SELinux off with the kernel command line

The kernel had no `selinux=` parameter. It now has (`CONFIG_SECURITY_SELINUX_BOOTPARAM=y`, default
still on). With `selinux=0` the kernel registers no SELinux hooks and no `selinuxfs`, so
`libselinux` reports "disabled" and the service managers allow all requests **[source]**.

1. Kernel repo: build the new kernel (CI `Halium kernel`), then in the UT repo run the build
   workflow with `extra_cmdline`:
   ```
   selinux=0 systemd.journald.forward_to_kmsg=1 systemd.log_target=kmsg systemd.log_level=info printk.devkmsg=on
   ```
2. Flash `dtbo.img` and `boot.img`, boot, `ssh -p 8022 phablet@10.15.19.82`.
3. Check: `dmesg | grep -i selinux` (expect "Disabled at boot"), then
   `sudo lxc-attach -n android -- logcat -d | grep -E "qservice|composer|PerMgrSrv"`.
   Success looks like `hwcomposer-2-4` staying up and Lomiri appearing. If the screen stays dark,
   send `logcat` and `journalctl -u lightdm` again.

## The policy loaded at run time works **[device]**

Image without `selinux=0` (Actions build #39). In the running phone (container already up,
`enforce` = 0, `policyvers` = 31):

```
sudo dd if=/android/vendor/etc/selinux/precompiled_sepolicy of=/sys/fs/selinux/load bs=64M
```

- 892712 bytes written in one `write` (`0+1 records`), no error.
- `vndservicemanager` logs `Loaded service_contexts from /vendor/etc/selinux/vndservice_contexts`
  and `received policyload notice`. From then on it only prints `avc: denied ... permissive=1`
  for `display.qservice` and `vendor.qcom.PeripheralManager`: permissive, so the requests succeed.
- The composer (`android.hardware.graphics.composer@2.4-service`, restarted by `init`) now shows in
  `lshal` as `IComposer/default` for 2.1, 2.2, 2.3 and 2.4 **[device]**.
- Side effects seen: `avc: denied` audit lines in `dmesg` (unlabeled files, permissive), `bluebinder`
  restarting (`init: sys_prop: invalid command 2`, counter at 53 after 90 s), `adsprpcd`
  write denials (permissive). Not looked at yet.
- Reported but not seen in logs: loading the policy **before** starting the container makes
  `/init second_stage` segfault right after the container mounts `selinuxfs`. Hence the order below.
- Not yet known whether Lomiri then starts: the result of `systemctl restart lightdm` was not reported.

`/etc/gbinder.conf` is all comments and `/etc/gbinder.d/` is empty. libgbinder then uses its default
protocol, which matches the `Parcel ... SYST` errors in `servicemanager` and probably the
`bluebinder` loop **[hypothesis]**; `[General] ApiLevel = 30` is the candidate fix, not done.

### Automation (historical: removed)

A unit, `ginkgo-selinux-policy.service`, and its script `load-selinux-policy.sh` loaded the vendor
policy at boot (`dd` into `/sys/fs/selinux/load`, then waited for `IComposer@2.4/default`). They were
removed when the image moved to AppArmor with our own `vndservicemanager`
([vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md)); they are in the git
history. The manual recipe above still works on a kernel booted with SELinux.

- `deviceinfo_use_overlaystore` is no longer set, so the overlay is copied into the rootfs at build
  time (new files used to be ignored). This also activates the other overlay items for the first
  time: `70-ginkgo.rules`, `ipa-fws.service`, the `repowerd` drop-in and the ofono RIL file. If the
  boot regresses, those are the suspects besides the new unit.

## Lomiri starts **[device]**

With the policy loaded (see above) the composer registers. `lightdm` still failed with
`Failed to find the current VT`: the kernel has no `CONFIG_VT`, so `/dev/tty0` does not exist and
`lsc-wrapper` (`--console-provider=vt`) cannot start Mir. Starting the compositor by hand with
`--console-provider=none`, then bind-mounting a copy of `lsc-wrapper` with that flag and
restarting `lightdm`, showed the splash and the **setup wizard**.

Seen working in that session: display 1080x2340 (Adreno 610, OpenGL ES 3.2, `ubports:android2`),
touch, Wi-Fi, SIM detected, vibration, auto-rotation, backlight and wake by fingerprint sensor, the
notification LED, adb. Mir's log also has `libminisf.so` and `eglSubDriverAndroid.so` not found
(harmless so far).

Open points from that session, each to be handled on its own:

| Area | What was seen | Status |
| --- | --- | --- |
| Click apps | `aa-exec: ERROR: AppArmor interface not available` | needs AppArmor in the kernel, see the kernel repo's `docs/kernel-config.md` |
| Camera | `qtubuntu-camera` crashes with SIGSEGV after `Size QSize(-1, -1) is not supported` (the HAL opens Camera 0) | not investigated |
| Audio | `droid_card.primary` loads its ports but PulseAudio fails with `Couldn't find compatible configuration for mix port "primary output"` | not investigated |
| Bluetooth | `bluebinder` restarts forever (`init: sys_prop: invalid command 2`) | probably the gbinder API level (`/etc/gbinder.conf` has no `ApiLevel`) **[hypothesis]** |
| Suspend | no `PM: suspend entry` after two minutes with the screen off; several active wakeup sources | not investigated |

With `CONFIG_VT=y` Lomiri then started by itself **[device]**, but only after about a minute.
`systemd-analyze blame` showed `ginkgo-selinux-policy.service` at 1 min 1 s, holding back `lightdm`.
The journal explained it: `lxc-attach ... Failed to exec "lshal"`. `lxc-attach` runs the command
with systemd's `PATH`, which has no `/system/bin`, so the composer check always timed out although
the composer was registered **[device]**. The script now calls `/system/bin/lshal`.

## Next steps

1. Flash the kernel with `CONFIG_VT=y` and boot without touching `lsc-wrapper`: Lomiri should start
   on its own.
2. Then, one at a time: the unit's `lshal` check, the gbinder API level and `bluebinder`, AppArmor
   (`security=apparmor`), audio, camera, suspend.
3. Find out why `init second_stage` crashes when the policy is loaded before the container starts
   (`lxc-start -n android -F -l DEBUG -o /tmp/lxc.log`); the clean fix would let Android's own
   init load the policy.
