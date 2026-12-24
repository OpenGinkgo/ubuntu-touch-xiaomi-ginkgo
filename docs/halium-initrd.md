# The Halium initrd and how to debug a failed boot

All of this was read from the initrd's own scripts **[source]**. None of it has been observed
running on the Redmi Note 8 yet. Treat it as a map, not as a result.

## Which initrd

`deviceinfo_prebuilt_boot_ramdisk_source` points to the Halium project's continuous build:

```
https://github.com/halium/initramfs-tools-halium/releases/download/continuous/initrd.img-touch-arm64
```

The file we inspected is 4,106,247 bytes, a gzip-compressed cpio archive. `setup_repositories.sh`
replaces the literal word `ARCH` in the URL by `arm64`. Download with `curl --fail --location`,
otherwise a 404 page is silently saved as a 9-byte "ramdisk" (this happened, see
[history-of-mistakes.md](history-of-mistakes.md)).

To look inside:

```bash
mkdir initrd && cd initrd
zcat ../initrd.img-touch-arm64 | cpio -idm
ls scripts   # halium  init-top  init-bottom  panic
```

## What `scripts/halium` does

1. **Mounts the data partition** (`userdata`) at `/tmpmnt`, looking it up through the Android
   fstab labels under `/dev/disk/by-partlabel`, `by-name`, ... If it cannot find or mount it,
   it panics with *"Couldn't find data partition."*
2. **Finds the rootfs** (`identify_file_layout`):

   | If userdata contains | Layout | Rootfs is |
   | --- | --- | --- |
   | `rootfs.img` | `halium` | that image (plus a separate `system.img`) |
   | `ubuntu.img` | `legacy` | that image |
   | directory `halium-rootfs/` | `subdir` | that folder |
   | none of them | `partition` | the **system partition**, which needs `systempart=` |

3. **`systempart=`** on the command line selects the block device used as rootfs in the
   `partition` layout; it is mounted read-write at `/halium-system`. The script warns that
   something is wrong if both an image file and `systempart` are set.
4. **Boot mode**: if `androidboot.mode` contains `charger` the initrd boots straight into
   Android (charger/factory mode) instead of Ubuntu Touch.
5. **Normal boot**: moves the rootfs into place, bind-mounts the Android data directory,
   reads `ro.product.device` from the Android `build.prop` to learn the device name, mounts the
   Android partitions from the fstab, bind-mounts `/lib/modules` from Android, and applies the
   Halium overlay (`/android/system/halium`).
6. Anything that cannot be found ends in `halium_panic` (for example *"Couldn't find a system
   partition."*), which starts the panic handlers, including the USB debug shell below.

It does **not** read `androidboot.configfs` or `androidboot.usbcontroller`.

### How the rootfs gets onto the phone

Two layouts are possible for our `ubuntu.img` (the CI renames `rootfs.img` to `ubuntu.img`):

- **`legacy`**: put `ubuntu.img` as a *file* on the userdata filesystem. No `systempart`.
- **`partition`**: flash `ubuntu.img` to the `system` partition and set
  `systempart=/dev/disk/by-partlabel/system` (what `deviceinfo` has now). Userdata must still be
  mountable, and, because of step 1, it must exist.

If the system partition still holds another ROM while `systempart` is set, the initrd tries to
boot **that** instead of failing into the debug shell.

## The USB debug shell exists only after a failure

`scripts/panic/telnet` is a panic handler. When the initrd cannot boot it:

- mounts `configfs` at `/config` and creates a USB gadget `g1` with vendor `0x18D1`, product
  `0xD001`, manufacturer "Halium initrd", product string **"Failed to boot"**;
- creates the functions `rndis.usb0` and `rndis_bam.rndis`, links them into configuration `c.1`
  and binds the first UDC listed in `/sys/class/udc` (or uses the legacy `android_usb` interface
  if `/sys/class/android_usb/android0` exists);
- sets `rndis0` (or `usb0`) to **`192.168.2.15`**, runs `udhcpd` handing out `192.168.2.20` to
  `192.168.2.90`, and serves a shell over telnet on port 23.

Consequences:

- While the initrd is still working normally the phone shows **no** USB device. A silent Redmi
  logo does not mean the kernel is dead.
- **If neither `rndis0` nor `usb0` comes up, the handler prints `dmesg`, sleeps 60 seconds and
  runs `reboot -f`.** A phone that "restarts about a minute after showing the logo" fits this
  path: the initrd panicked and could not set up the USB gadget. It is also what a bootloop on
  top of a foreign userdata looks like. **[hypothesis]** that this is what we saw.
- If you never see `18d1:d001`, it is one of: the kernel never started, the initrd found a
  rootfs it could start, or the gadget could not bind to the UDC. These cannot be told apart
  without a log.

## Connecting

```bash
lsusb | grep 18d1:d001            # "Failed to boot"
sudo dmesg -w                     # watch the new interface appear
ip -br link                       # usb0 / enx...
sudo ip addr add 192.168.2.1/24 dev <interface>     # if DHCP did not configure it
telnet 192.168.2.15
# inside the shell:
dmesg | head -80
uname -a
ls /dev/disk/by-partlabel
cat /proc/cmdline
```

## Things to check once you have the shell

- `uname -a` shows our kernel (confirms bootloader, kernel and initrd work end to end).
- `ls /sys/class/udc` shows `4e00000.dwc3`.
- `ls /dev/disk/by-partlabel/` lists `system` and `userdata` (needed by steps 1 and 3).
- `dmesg | grep -iE "error|fail|firmware|avc"` for the first real driver problems.
- The initrd's own messages go to the kernel log (`tell_kmsg`): look for "Halium rootfs is",
  "mounting system rootfs", "Normal boot".

## No log when it hangs

The kernel has `CONFIG_PSTORE_RAM=y` and the overlay adds the `ramoops@61600000` node, so the
previous boot's kernel log should be readable from `/sys/fs/pstore/` of the next boot (the
initrd's `tell_kmsg` lines and, with the extra command line in
[testing-on-device.md](testing-on-device.md), systemd's too). **[source]**: configured, never read
on the device. Earlier versions of this page said pstore was missing; that was wrong.
