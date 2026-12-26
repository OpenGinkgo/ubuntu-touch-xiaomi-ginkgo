# Tools

Scripts in `tools/`. Python 3 only needs the standard library. Every tool was run against the
real files of this port; see the evidence tags.

## `bootimg-bisect.sh`

Builds **many diagnostic boot images** that mix stock and port components, so you can flash them
one at a time and find what the bootloader rejects.

```bash
git clone -b lineage-20.0 https://github.com/LineageOS/android_system_tools_mkbootimg
MKBOOTIMG=$PWD/android_system_tools_mkbootimg/mkbootimg.py \
  tools/bootimg-bisect.sh stock_boot.img boot.img bisect/
```

- `stock_boot.img`: the stock `boot.img`. `boot.img`: the one built by CI (it must contain
  **your** DTB, not the stock blob, for the DTB rounds).
- Needs `mkbootimg` and `unpack_bootimg` (Debian `apt install mkbootimg`, but its copy may fail
  with "No module named 'gki'", hence the clone above) and `dtc` for the node-swap images.
- `CMDLINE_EXTRA="..."` appends to the kernel command line of every generated image.
- It prints the image families (rounds 1 to 5), a "Kernel facts" block (compressed and
  decompressed sizes, gzip header, Image header) and the order to flash them. All images use
  the same offsets and command line as `deviceinfo`.

Flash with `fastboot flash boot X.img && fastboot reboot`. **Not** `fastboot boot`, see
[bootloader-behavior.md](bootloader-behavior.md).

Image names: `E A B C F1..F3 K1..K3 R1` (round 1), `P1 G1 G2 H1 H2 J1 J3` (rounds 2 and 3),
`D1..D5` (round 4), `Y0..Y4` (round 5).

## `kernel-variants.py`

`kernel-variants.py STOCK_KERNEL_GZ PORT_KERNEL_GZ OUT_DIR`: builds kernels that differ from the
stock one in exactly one way (re-gzip, zero padding, patched `image_size`, swapped 64-byte Image
header, plain zlib of the port Image).

```
variant                 uncompressed    gzip bytes  note
P1_stock_regzip           35,795,456    15,014,968
G1_stock_zeropad          37,933,568    15,017,998
H1_port_stockhdr          37,933,568    14,811,454
```

## `dtb-variants.py`

`dtb-variants.py STOCK_DTB_BLOB OUR_TRINKET_DTB OUT_DIR`: splits the stock DTB section into its
trees, identifies `trinket` (`msm-id 0x18a`) and the RTIC tree, and writes D1 to D5 (replace,
single, with or without RTIC).

```
stock blob: 11 dtbs, trinket = #8 (331,775 B), rtic tail = #10 (173 B)
our dtb:    328,099 B
```

## `dtb-subtree-swap.py`

`dtb-subtree-swap.py STOCK_TRINKET_DTB OUR_TRINKET_DTB OUT_DIR [--soc]`: parses and
re-serialises the FDT **in binary** (no `dtc`), replacing one node of the stock tree by ours.
Writes `Y0_stock_roundtrip` (control), `Y1_firmware`, `Y2_reserved_memory`, `Y3_symbols`,
`Y4_soc`. With `--soc` it also writes one variant per differing child of `/soc` (about 135).

Also exposes `parse()` and `serialise()`, which other tools import. The hybrids mix two phandle
numberings, so they are only valid for the bootloader question, not for the kernel.

## `dtbo-check.py`

`dtbo-check.py DTBO_OR_IMG BASE_DTB [BASE_DTB ...]`: lists the labels an overlay needs and which
bases lack them. Accepts a `dtbo.img` / partition dump (Android DT table) or a single `.dtbo`.
Exit status 1 if any label is missing (`fetch-kernel.sh` uses it as a gate).

```
overlay: needs 175 labels from the base
  vs trinket.dtb                  OK, all labels present
  vs stock_trinket.dtb            MISSING 15
       - cdc_dmic01_clk_active
       ...
```

## `enable-debug-ssh.sh`

`sudo tools/enable-debug-ssh.sh ubuntu.img [KEY.pub]` (or `--dir ROOTFS`): adds a key-only sshd
and a log page (`http://10.15.19.82:8000/`) to a **local** rootfs image, for ports that have no UI
and no developer mode yet. Details, the reason for installing under `/usr` and the history of the
first (failed) version: [testing-on-device.md](testing-on-device.md). Tested **[offline]** only.
Idempotent: running it again on a modified image replaces the old helper files.

## `collect-device-logs.sh`

Runs **on the phone** (over SSH) and writes one `device-logs-<time>.tar.gz`: kernel and system
journal, failed units, the Android container state, `getprop`/`logcat` from inside it, display and
graphics nodes, USB gadget, mounts and the udev rules in effect. Usage and when to use it:
[testing-on-device.md](testing-on-device.md). Syntax-checked only **[offline]**; the commands inside
are best effort and have not run on a real device yet.

## Tools that moved to the kernel repository

`make-dtbo.py` (packs `dtbo.img`), `extract-ikconfig` and `config-diff.sh` (stock vs port kernel
config) belong to the kernel build and now live in
[`halium/tools/`](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/halium/tools) of `halium-kernel-xiaomi-ginkgo`
([docs](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/kernel-config.md)). `dtbo-check.py` and `dtb-subtree-swap.py` exist in both
repositories: here they verify the downloaded pair and support the boot image experiments.

## Environment notes

- Debian's `mkbootimg` package may lack the `gki` module; use the LineageOS clone.
- `fdtoverlay` cannot merge Qualcomm overlays (`FDT_ERR_BADOVERLAY`), so there is no offline
  merge simulator here; `dtbo-check.py` checks the label requirement only.
- `dtc` output formatting changes between versions. Tools that parse its text are fragile; that
  is why `dtb-subtree-swap.py` works on the binary.

## `vndservicemanager/`

Our own `vndservicemanager` for `/dev/vndbinder`, static aarch64 C, built by `build.sh` and
installed through the Halium overlay. Why, what it implements and how to test it:
[vndservicemanager-without-selinux.md](vndservicemanager-without-selinux.md).

```bash
make -C tools/vndservicemanager test
make -C tools/vndservicemanager CROSS=aarch64-linux-gnu-
```
