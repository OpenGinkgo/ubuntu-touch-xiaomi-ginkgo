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

## Next steps

1. Build the kernel with the MTP fix, boot, and see how far the userland gets.
2. If the Android container still fights `usb-moded` for the gadget, replace or stub the vendor
   USB `.rc` in the Android overlay.
3. Fix the overlay markers.
