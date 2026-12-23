# History of mistakes

Wrong turns and corrected claims, in the order they happened. Many came from confident but
unverified explanations (including those of AI assistants used during the work). Each entry says
what was claimed, what was true, and how it was found out. Keep adding to this file.

## Configuration and build

| # | What we believed or did | What was true | How we found out |
| --- | --- | --- | --- |
| 1 | The defconfig is `vendor/ginkgo-perf_defconfig` | It is `ginkgo-perf_defconfig` at the root of `configs/` | CI failure |
| 2 | Set `deviceinfo_kernel_arch="arm64"` | It breaks the cross-compiler prefix (`arm64-linux-android-ld: not found`) | CI log |
| 3 | `deviceinfo_dtbo="false"` means "no dtbo" | Any non-empty value is "set"; the build then needed a dtbo.img | `mkbootimg: can't open dtbo.img` |
| 4 | The ramdisk was built | It was 9 bytes: the download URL still had the literal `ARCH`, got a 404, `curl` saved the body | `unpack_bootimg` output |
| 5 | `--header_version 1`, then `Image.gz-dtb` | The stock image is header **v2** with a separate DTB and plain `Image.gz` | unpacking the stock `boot.img` |

## Understanding the bootloader

| # | Claim | Correction |
| --- | --- | --- |
| 6 | "The kernel/ramdisk memory regions overlap; fix the offsets" | Real hazard in principle, but moving the ramdisk to `0x02000000` did not change a rejected image |
| 7 | "Kernels over 16 MiB are rejected" | A 16.5 MB padded kernel (below 16 MiB = 16,777,216) was rejected, so the number was not 16 MiB |
| 8 | "A/B bisect proved a 100% kernel-size limit" | A vs B proved only that the *kernel file* matters in that setup. Padding tests (F1 to F3) suggested size; K and R tests showed a separate ramdisk limit |
| 9 | "The limit is exclusive to the kernel" | The 8 MiB ramdisk image was rejected with a normal kernel, so there is a second effect |
| 10 | "We shrank the kernel to 14.38 MB, it fits, it will boot" | It still returned to fastboot. The size was not (only) the problem |
| 11 | "`fastboot boot` results are reliable" | The device owner found `fastboot boot` rejected valid images; early rounds are marked unreliable |
| 12 | "So the size limit was never real" (a tempting over-correction) | **Unproven either way.** The padded-stock-kernel rejections used the stock DTB, but came from the unreliable mode. Needs a flashed re-test |

## The DTB chase

| # | Claim | Correction |
| --- | --- | --- |
| 13 | "The stock DTB blob contains the same trinket DTB as ours" | Same match keys, but 331,775 vs 328,099 bytes, with about 3,100 differing lines |
| 14 | "Round 4 proves the culprit is **exclusively** the content of the DTB" | It proved the DTB content is rejected. Which part of it was a separate question |
| 15 | "Y3 failing proves the dtbo overlay needs labels our DTB lacks" | Y3 put our symbol table into the stock tree, pointing at nodes that do not exist there; it proved the bootloader uses `__symbols__`, not which labels were missing |
| 16 | "Add the Xiaomi nodes, fix `slotselect` and the memory map, and the boot image will pass" | Those nodes (Y1, Y2, Y4) were never tested. The real fix was a matched `dtbo.img`, no DT patching needed |
| 17 | `dtb-subtree-swap.py` parsed `dtc` text by indentation | It silently skipped nodes on the tester's `dtc` version (Y1, Y2, Y4 missing). Rewritten to work on the binary |
| 18 | `fdtoverlay` can simulate the bootloader's overlay merge | It returns `FDT_ERR_BADOVERLAY` for Qualcomm overlays, even on the base that works. Replaced by a label check |
| 19 | Checking hybrids with `dtc -I dtb` | `dtc` refuses to decompile DTBs with duplicate phandles unless `-f`; an empty output looked like "marker absent" |

## Halium initrd

| # | Claim | Correction |
| --- | --- | --- |
| 20 | "No USB interface on the logo means the cmdline lacks `androidboot.usbcontroller`" | The initrd does not read that parameter. The USB shell exists only after a panic |
| 21 | "The initrd looks for the rootfs, then the telnet shell shows up" | It mounts **userdata** first, looks for `rootfs.img` / `ubuntu.img` / `halium-rootfs/`, otherwise assumes the `system` partition (needs `systempart=`) |
| 22 | "`systempart=` is just a path hint" | It makes the initrd boot that partition as the rootfs. With another ROM in `system` it will try to boot it |

## Process lessons

- A hypothesis that explains the first result is not a finding. Predict, then test.
- "Accepted by the bootloader" is a very small success. It does not mean the system runs.
- Overclaiming ("100% proven") was the most common error, from people and from tools. Prefer
  the evidence tags in [README.md](README.md).
- Verify descriptions of code against the code: three claims about the initrd above were fixed by
  actually reading its scripts.
