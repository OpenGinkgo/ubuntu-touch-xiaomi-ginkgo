# Porting guide: bringing up another Qualcomm device

A checklist distilled from the Redmi Note 8 port. Nothing in it is specific to ginkgo except
where noted. It assumes the Halium build tools used in this repository.

## 0. Get the facts from the stock ROM first

Do this before writing any config. Each item saved us time later.

1. `fastboot getvar all`, especially `partition-size:boot`, `recovery`, `dtbo`, and whether the
   device is A/B (`slot-count`, `current-slot`).
2. Unpack the stock `boot.img` (`unpack_bootimg`): header version, page size, offsets, command
   line, ramdisk size (it can be 0), dtb size, OS version and patch level.
3. Count the devicetrees in the stock `dtb` section and read each root (`model`, `compatible`,
   `qcom,msm-id`, `qcom,board-id`). See `tools/dtb-variants.py` and `docs/dtb-and-dtbo.md`.
4. Dump the `dtbo` partition of the working ROM and **keep it** (backup).
5. Extract the stock kernel config (`extract-ikconfig`, in the [kernel repository](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/halium/tools)) if `CONFIG_IKCONFIG` is on.
6. Decompile the stock DTB (`dtc -I dtb -O dts`) and keep it next to your kernel's DTS for
   diffing.

## 1. Choose the kernel

Prefer the vendor's open source drop for your exact Android version. If none exists for it, the
LineageOS tree of the same SoC is a good base (we used `lineage-18.1` for an Android 11 device).
Check that the stock and the source kernel have the same major version.

## 2. Build config

- Merge the Halium requirements as a fragment, not into the vendor defconfig, and make CI verify
  that every fragment line applied (see `halium/config/halium.config` and the `checks` job in the
  [kernel repository](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main)).
- Keep the kernel in its own repository and publish `Image.gz`, DTB and `dtbo.img` as one release with
  checksums. Then every Halium-based system can reuse it, and the image repository stays small
  (this is how this port is organised, see [build-pipeline.md](build-pipeline.md)).
- Start with the vendor's own defconfig of the exact device.

## 3. Boot image

- Copy header version, page size, offsets and the OS version from the stock image.
- Make sure kernel, ramdisk and dtb do not overlap in the physical layout, **especially if the
  stock ramdisk size is 0**.
- Check the ramdisk really downloaded (size over 1 MB); a 404 is easy to miss.

## 4. If the phone "boots straight back to fastboot": the checklist

The bootloader gives no error. Work through this in order. Each step is cheap.

1. Flash with `fastboot flash boot`, **not** `fastboot boot`.
2. Build a **control** that must pass: the stock kernel and DTB repacked with your tools. If it
   fails, your repacking is wrong, not your port.
3. Mix one component at a time. Keep stock parts and replace: kernel, then dtb, then ramdisk.
   Tools: `bootimg-bisect.sh`.
4. Distinguish the cause of a rejection:
   - kernel *file* problem or not: put your kernel with the stock DTB;
   - if the stock DTB passes and yours does not, test the **DTB/dtbo pair** next. This is the
     most likely cause on Qualcomm devices that ship a `dtbo` partition. See
     [dtb-and-dtbo.md](dtb-and-dtbo.md).
5. Compare the labels: `tools/dtbo-check.py dtbo_dump.img your_base.dtb`.
6. Build and flash your own `dtbo.img` from the same kernel tree as the DTB. Check that the CI
   builds the pair together and fails if labels are missing.
7. Only after that, look at sizes. Our early "size limit" theories were wrong in important ways,
   see [history-of-mistakes.md](history-of-mistakes.md).

Things that are probably **not** your problem: the Image header fields, the decompressed kernel
size, zopfli-recompressed gzip, a trailing RTIC tree in the dtb section, the 11-tree container.

## 5. Once the bootloader accepts the image

1. Look for the Halium debug gadget `18d1:d001` ("Failed to boot") and telnet to
   `192.168.2.15`. It exists only after the initrd panics. See [halium-initrd.md](halium-initrd.md).
2. Decide the rootfs layout: `ubuntu.img` file on userdata, or flashed to `system` with
   `systempart=`.
3. Enable `pstore` and add the `ramoops` node if your device reserves one, so a hang leaves a log.
4. Then the usual Halium work: services, udev rules, Wi-Fi modules, audio, camera, sensors.

## 6. Method rules that paid off

- **One change per test image**, plus a control.
- **State the prediction before flashing.** "If X is the cause, image T1 passes and T2 fails."
  A test that can only confirm tells you little.
- **Write down every result with its evidence level** ([README.md](README.md)).
- **Do not trust a single explanation** that fits the first result; ask what else would produce
  the same symptom.
- Keep a **restore path** (dtbo backup, a ROM boot image) before the first flash.
- Make the CI check what you proved (`dtbo-check` as a gate), so it cannot regress silently.
