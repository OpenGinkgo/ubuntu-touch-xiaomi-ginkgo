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
  Port 22 is not used, which is why every earlier attempt on 22 was refused. Whether `phablet`
  accepts an empty password is untested.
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

## Next steps

1. Get a shell: `ssh -p 8022 phablet@10.15.19.82` (try an empty password), then run
   `tools/collect-device-logs.sh` and read the container's `logcat`.
2. Find why the composer fails and what Mir needs (`lsc-wrapper`, `hwcomposer`, `/dev/graphics`).
3. Fix the overlay markers (one change at a time).
