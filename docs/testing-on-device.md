# Testing on the device

Flashing the wrong partition can leave the phone unable to boot until you restore it. Nothing here
touches the bootloader itself, `modem`, `persist` or `efs`-type partitions. Do not add them.

## Before anything: backups and a way back

1. A working ROM you can restore (we used MIUI 12.5 `V12.5.2.0.RCOMIXM`, and LineageOS).
2. **Back up the dtbo partition** of the ROM that is installed now (needs root in that ROM):

   ```bash
   adb exec-out su -c "dd if=/dev/block/bootdevice/by-name/dtbo bs=4M" > dtbo_backup.img
   ls -l dtbo_backup.img     # 25165824 bytes
   ```

3. Keep the `boot.img` of that ROM as well. To restore it later:
   `fastboot flash boot boot_backup.img && fastboot flash dtbo dtbo_backup.img`.
4. The bootloader must be unlocked. `fastboot getvar all` shows `partition-size:*`.

When the MIUI 12.5 fastboot ROM was flashed with Xiaomi's `flash_all.sh`, vbmeta verification
was disabled on that device. Whether that is *required* for our images was not tested.
**[hypothesis]** It is probably needed because our images are unsigned.

## Flash procedure for our images

Both images come from the CI artifact `flashable-ginkgo`:

```bash
fastboot flash dtbo dtbo.img          # the matched overlay, see dtb-and-dtbo.md
fastboot flash boot boot.img
fastboot reboot
```

**Use `fastboot flash`, not `fastboot boot`.** RAM-booting an image over USB was unreliable on
this bootloader.

`recovery.img` is built but not validated; do not rely on it yet (the UBports recovery ramdisk is
about 16 MB, see [open-issues.md](open-issues.md)).

## What you see and what it means

| You see | It means |
| --- | --- |
| Back in fastboot after a fraction of a second | The bootloader **rejected** the image. Most likely the DTB/dtbo pair, or a malformed image. See [bootloader-behavior.md](bootloader-behavior.md) |
| Redmi logo, stays | The bootloader accepted. Linux/initrd is probably running. Look for the USB gadget `18d1:d001` for a minute or two ([halium-initrd.md](halium-initrd.md)) |
| Redmi logo, stays, and the PC sees `1209:0004` ("Generic pid.codes Test PID") with a new `enx...` network interface | **Not** the initrd panic shell (the initrd only ever uses `18d1:d001`, checked in its scripts **[source]**). A later stage created this gadget, so the initrd got past mounting the rootfs and a userland is probably running while the screen is still on the logo. **[device]** observation, interpretation **[hypothesis]**. Use the SSH recipe below |
| Redmi logo, restarts after about a minute | Either the initrd panicked and could not set up USB (it reboots after 60 s), or a stock kernel is running on a foreign userdata |
| Black screen, no USB | Not distinguishable without a log; try the pstore recipe below |

"Accepted" is a statement about the bootloader only.

## Getting a shell on a booted userland (Ubuntu Touch)

When the PC shows a new `enx...` interface, the phone is probably running Ubuntu Touch. The usual
address of a Ubuntu Touch device on USB is `10.15.19.82`, the host side `10.15.19.100`
(**[hypothesis]** for this device: nobody has connected yet).

```bash
lsusb -v -d 1209:0004 2>/dev/null | grep -i "iManufacturer\|iProduct\|iSerial"   # who made the gadget
sudo ip addr add 10.15.19.100/24 dev enxXXXXXXXXXXXX     # your interface name, see `ip -br link`
ping -c 3 10.15.19.82
ssh -p 8022 phablet@10.15.19.82
```

Whether SSH is enabled and which password it takes on a fresh devel image is not known yet. If it
refuses, try the `phablet` password `phablet` and look for an `adb` interface in `lsusb -v`.
Report what you get either way.

### If the connection is refused: no sshd on a fresh image

`ping 10.15.19.82` answering while `ssh` says *Connection refused* means the USB network works
**[device]** and nothing listens on port 22. **Ubuntu Touch's own sshd uses port 8022** (`usb-moded-ssh.service`,
see [first-userland-boot.md](first-userland-boot.md)), so try `ssh -p 8022 phablet@10.15.19.82` first. The rest of
this section is the fallback when even that is closed (developer mode is off by default). To get in anyway,
bake a debug helper into a **local** copy of the image:

```bash
zstd -d ubuntu.img.zst                      # if you downloaded the .zst
sudo tools/enable-debug-ssh.sh ubuntu.img   # uses ~/.ssh/id_ed25519.pub, or pass another .pub
fastboot flash system ubuntu.img
```

It installs two systemd services under `/usr` (not under `/home`: on Ubuntu Touch `/home` is a bind
mount from the userdata partition, which would hide a key stored in the image):

| Service | What it does |
| --- | --- |
| `ginkgo-debug-sshd` | runs `/usr/sbin/sshd` itself on port 22, independent of `ssh.service`, `ssh.socket` and `network.target`; accepts only your public key (read from `/usr/share/ginkgo-debug/`), no passwords, no root |
| `ginkgo-debug-logs` | every 20 s saves `dmesg`, the journal, failed units, the sshd status and the listening ports, and serves them at `http://10.15.19.82:8000/` (bound to the USB address only) |

The log page works even when sshd does not, so it tells you why. Host keys are created inside the
image if missing. **[offline]**: tested on a fake rootfs and a loop-mounted ext4 only. A first
version of the helper (a one-shot unit that ran `systemctl start ssh.service`) was flashed and
SSH was still refused; the cause was not found, which is why this version has its own sshd and the
log page. Do not publish an image modified this way.

Checks that need no reflash: wait 2-3 minutes after the reboot (the first boots are slow);
`nc -zv 10.15.19.82 22 23 5555 8000 8080`; `sudo tcpdump -ni enx... -c 30` shows what the phone
sends (mDNS or DHCP traffic means a userland with networking is up). The `enx...` name and MAC
change on every boot, read it from `ip -br link`.

Once inside, collect everything with one command and bring it back to the PC:

```bash
# PC
scp tools/collect-device-logs.sh phablet@10.15.19.82:/tmp/
# phone
sudo bash /tmp/collect-device-logs.sh
# PC
scp phablet@10.15.19.82:/tmp/device-logs-*.tar.gz .
```

`tools/collect-device-logs.sh` saves the kernel log, the journal, the state of the Android
container (`lxc@android`), Android's own `logcat`/`getprop`, the display and graphics device
nodes, the USB gadget and the udev rules in effect. Every command is best effort.

## Reading the kernel log of a boot that gave no shell (pstore)

The kernel has `CONFIG_PSTORE_RAM=y` and the overlay reserves `ramoops@61600000` (console 1 MB), so
the log of the previous boot can survive a reset and show up in `/sys/fs/pstore/` of the next one
(`console-ramoops-0`). **[source]**; nobody has done this on the device yet, so treat every step as
an experiment.

1. Build a boot image whose kernel log also contains systemd's and the journal's messages. In
   GitHub **Actions, Run workflow**, fill `extra_cmdline` with:
   ```
   systemd.journald.forward_to_kmsg=1 systemd.log_target=kmsg systemd.log_level=info printk.devkmsg=on
   ```
   (Locally: `GINKGO_EXTRA_CMDLINE="..." ./build.sh -o out`.) The result has a command line longer
   than 512 bytes, which mkbootimg stores in the `extra_cmdline` field of the header; whether this
   bootloader passes that on was checked only on the image, not on the device **[offline]**. If
   the image is rejected, drop `systemd.log_level=info` and `printk.devkmsg=on` first.
2. Flash `dtbo.img` and `boot.img`, let the phone boot until it stops changing (3 minutes).
3. Reset it **without powering it off for long**: hold power for about 10-15 seconds.
4. Boot something that can read pstore and look: for example your LineageOS (flash back only
   `boot` and `dtbo`, they are small; a large flash such as `system` may overwrite RAM
   **[hypothesis]**), then `adb shell`, `su`, `ls -la /sys/fs/pstore` and
   `cat /sys/fs/pstore/console-ramoops-0`. LineageOS's kernel must use the same ramoops sizes as
   ours, which it does if it was built from the same tree **[hypothesis]**.
5. If nothing is there: RAM was not preserved (or the other kernel lays the region out
   differently). Say so in [open-issues.md](open-issues.md); that is a result too.

Other debugging command line arguments that exist in the Halium 9 port and are **not** in ours:
`firmware_class.path=/vendor/firmware_mnt/image` and `console=tty0`
([willow-port.md](willow-port.md)). They can be tried through `extra_cmdline` as well.

## Reading the result with the host tools

```bash
lsusb                         # new device?
sudo dmesg -w                 # on the PC, watch the USB events
fastboot getvar all 2>&1 | head -40
```

## Going back to a working ROM

```bash
fastboot flash boot <rom>/boot.img
fastboot flash dtbo dtbo_backup.img      # the backup you made above
fastboot reboot
```

If the ROM's `dtbo.img` is missing from its package (some MIUI packages omit it) you need the
partition backup, so make it **before** the first test.

## Running the bisect rounds

See [tools.md](tools.md) (`bootimg-bisect.sh`) and the table of results in
[bootloader-behavior.md](bootloader-behavior.md). Order: control first, then the variants; write
down accepted/rejected for each.
