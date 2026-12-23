> Canonical copy. The kernel repository keeps a mirror ([bootloader-behavior.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/bootloader-behavior.md)); edit here and mirror the change there.

# How the bootloader accepts or rejects a boot image

This is the most expensive thing we learned. Read it before debugging a "boots straight back to
fastboot" problem on any Qualcomm/Xiaomi device.

## The symptom

After `fastboot flash boot X.img && fastboot reboot` (or `fastboot boot X.img`) the phone:

- **Rejected:** flashes the fastboot screen for a fraction of a second and is back in fastboot.
  `fastboot boot` even prints `Booting OKAY` first. There is no error message anywhere.
- **Accepted:** leaves fastboot and shows the Redmi logo. What happens next depends on the
  image: our Halium kernel stays on the logo; a stock kernel on top of a different ROM
  bootloops.

"Accepted" only means the *bootloader* handed control to the kernel. It does not mean Linux
runs properly.

On this device the splash logo is shown by the bootloader, and the bootloader is also the
fastboot implementation. So a rejected image looks like "the logo flashed and fastboot came
back".

## Use `fastboot flash`, not `fastboot boot`

The device owner reported that `fastboot boot` (RAM boot over USB) rejected images that were
valid when flashed. We therefore ran every later round with
`fastboot flash boot X.img && fastboot reboot`. **[device]**

Consequence: all results from the early rounds (below) that came from `fastboot boot` are
**unreliable** and are marked as such.

## Method: change one thing at a time

We never found a log, so we bisected. Take an image that boots (stock parts) and an image that
does not (our parts), build intermediate images that differ from the working one in exactly one
way, flash them in order, and record accepted/rejected. The script is
[`tools/bootimg-bisect.sh`](tools.md). Always include a **control** that must pass.

## All rounds and results

Legend: A = accepted, R = rejected. "fb" means the round used `fastboot boot` (unreliable),
"flash" means `fastboot flash boot`.

### Round 1: size sweeps (fb, port kernel 18,223,870 bytes) **[device]**

| Image | Content | Result |
| --- | --- | --- |
| E | stock kernel + stock DTB, repacked, no ramdisk | A |
| A | stock kernel + stock DTB + Halium ramdisk | A |
| B | port kernel + stock DTB + Halium ramdisk | R |
| C | port kernel + port DTB + Halium ramdisk | R |
| F1 | stock kernel + 64 KiB of zero padding (15,080,509 bytes) | A |
| F2 | stock kernel padded to 16,500,000 | R |
| F3 | stock kernel padded to the port kernel size | R |
| K1 / K2 / K3 | stock kernel padded to 15.5 / 16.0 / 16.4 MB, no ramdisk | R / R / R |
| R1 | stock kernel + 8 MiB ramdisk | R |

What this suggests but **does not prove** **[hypothesis]**: a limit on the compressed kernel
file somewhere between 15.08 MB and 15.5 MB, and a separate limit on ramdisk or total size (a
4.1 MB ramdisk was fine, an 8 MiB one was not). The padded images used the stock DTB, so the
rejection of F2/F3/K*/R1 cannot be blamed on the DTB. But these came from `fastboot boot`, and
the device owner later found that mode unreliable. **Nobody has re-run them with
`fastboot flash`.** If you need to know whether a size limit exists, re-run F2 and R1 flashed.

### Round 2: stock kernel variants (flash) **[device]**

| Image | Content | Result |
| --- | --- | --- |
| P1 | stock Image, re-gzipped (15,014,968 bytes) | A |
| G1 | stock Image + zero padding to the port Image size, then gzipped | A |
| G2 | G1 + `image_size` in the Image header patched | A |
| H1 | **port Image** with the stock 64-byte Image header, gzipped, + stock DTB | **A** (stayed on the logo) |
| H2 | stock Image with the port Image header | A |

Conclusions:

- The Image header values (`image_size`, `text_offset`, flags) do not matter. **[device]**
- The decompressed size (35.8 MB vs 37.9 MB) does not matter. **[device]**
- Re-compressing the gzip stream does not matter. **[device]**
- **Our kernel code is accepted by the bootloader.** **[device]**

### Round 3: what differs between H1 and the CI image? (flash) **[device]**

| Image | Compression | DTB | Result |
| --- | --- | --- | --- |
| B (new kernel) | zopfli | stock | A |
| J1 | zlib | stock | A |
| J3 | zlib | **port** | **R** |
| C (new kernel) | zopfli | **port** | **R** |

Conclusions: **zopfli is fine; the port DTB is rejected.** The 14.38 MB kernel with zopfli is
accepted when the DTB is stock.

### Round 4: DTB container vs content (flash) **[device]**

| Image | DTB section | Result |
| --- | --- | --- |
| D1 | stock blob with the `trinket` entry replaced by ours | R |
| D2 | stock `trinket` DTB alone | A |
| D3 | stock `trinket` + the 173-byte RTIC tree | A |
| D4 | **our** DTB + the RTIC tree | R |
| D5 | stock blob without the RTIC tree | A |

Conclusions: a single DTB is enough (D2). The RTIC tree is not needed (D2, D5). The 11-DTB
container is not needed. **The content of our DTB is what gets rejected.** The match keys
(`msm-id`, `board-id`) are identical in both DTBs, so it is not a selection problem.

### Round 5: swap one node of the stock DTB for ours (flash) **[device]**

| Image | Swapped node | Result |
| --- | --- | --- |
| Y0 | none (control) | A |
| Y3 | `/__symbols__` | R |
| Y1, Y2, Y4 | `/firmware`, `/reserved-memory`, `/soc` | **never run** (tool bug on the tester's dtc, fixed afterwards) |

Careful reading: Y3 puts *our* symbol table into the stock tree, where it points at nodes that
do not exist (for example `gpu_region@57115000`). So Y3 proves the bootloader **uses
`__symbols__`**, which fits the overlay explanation, but it does not by itself prove that the
labels missing from our real DTB were the cause. The decisive test is round 6.

### Round 6: the pair test (flash) **[device]**

The overlay built by our kernel (`ginkgo-trinket-overlay.dtbo`) was packed into `dtbo.img` and
flashed to the `dtbo` partition.

| Image | boot DTB | dtbo partition | Result |
| --- | --- | --- | --- |
| T1 | **our** DTB (the CI `boot.img`) | **our** dtbo | **A** |
| T2 | stock `trinket` alone | our dtbo | **R** |

Prediction made before the test: T1 accepted and T2 rejected, because our overlay needs 175
labels, our DTB has all of them and the stock DTB lacks 15 of them (checked with
`tools/dtbo-check.py`). Both came out as predicted. See [dtb-and-dtbo.md](dtb-and-dtbo.md).

## What the bootloader does (best current model)

1. Reads the boot image header, loads kernel, ramdisk and DTB(s).
2. Picks the DTB whose `qcom,msm-id` / `qcom,board-id` match the hardware.
3. Loads the matching overlay entry from the `dtbo` partition and merges it into the DTB,
   resolving every label the overlay needs from the base's `__symbols__`.
4. If any step fails it **silently drops back to fastboot**.

Steps 3 and 4 are inferred from rounds 4 to 6 **[device]**; the exact internals of the
closed-source bootloader are not known **[hypothesis]**.

## Things that are NOT the cause (disproved)

- The 16 MiB boundary theory: a 16.5 MB padded kernel was rejected, which is below 16 MiB.
- Kernel/ramdisk memory overlap: fixing the offsets did not change the outcome of a rejected
  image.
- A wrong ramdisk: an early image had a 9-byte ramdisk because the download URL returned 404
  (see [build-pipeline.md](build-pipeline.md)). Fixing it did not fix the boot, but it was a
  real bug.
- Kernel size, alone: a 14.38 MB kernel was rejected, as long as the DTB was ours.
- The Image header, the decompressed kernel size, zopfli, the RTIC tree, the DTB container.
