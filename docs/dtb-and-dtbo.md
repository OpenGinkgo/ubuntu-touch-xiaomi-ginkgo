> The canonical copy of this page lives in the kernel repository:
> [dtb-and-dtbo.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/dtb-and-dtbo.md). Edit it there and mirror the change here.

# DTB and dtbo: a matched pair

**The key finding of the port.** The bootloader of the Redmi Note 8 merges an overlay from the
`dtbo` partition into the DTB of the boot image. The two must be built from the same kernel
tree. Boot our DTB with the stock dtbo, or the stock DTB with our dtbo, and the bootloader
silently drops back to fastboot. Boot the matching pair and it goes on. **[device]**

If you port another Qualcomm device and your build "boots straight back to fastboot", check this
first.

## Background: base DTB + overlay

Qualcomm kernels ship a *base* DTB per SoC and an *overlay* (`.dtbo`) per board. The overlay
holds the board specifics. The bootloader (not the kernel) applies it at boot:

```
boot.img  ->  base DTB  (qcom-base/trinket.dtb)      \
dtbo part ->  overlay   (ginkgo-trinket-overlay.dtbo) /  merged by the bootloader  ->  kernel
```

An overlay refers to nodes of the base by **label**. Those labels are resolved through the
`__symbols__` node of the base (the overlay lists them in its `__fixups__` node). If the
overlay needs a label that the base does not have, the merge fails.

## What we measured

### The overlay our kernel builds **[offline]**

`arch/arm64/boot/dts/xiaomi/ginkgo-trinket-overlay.dtbo` (342,732 bytes, built by `make dtbs`
because the Makefile adds `dtbo-$(CONFIG_MACH_XIAOMI_C3J)`):

- needs **175 labels** from the base;
- our `qcom-base/trinket.dtb` has **all 175**;
- the stock `trinket` DTB lacks **15** of them: `cdc_dmic01_clk_active`, `cdc_dmic01_clk_sleep`,
  `cdc_dmic01_data_active`, `cdc_dmic01_data_sleep`, `cdc_dmic23_*` (4 more), `reserved_memory`,
  `spkr_1_sd_n_active`, `spkr_1_sd_n_sleep`, `wsa_swr_clk_*`, `wsa_swr_data_*`.
- its root says `model = "IDP"`, `compatible = "qcom,trinket-idp"`, `qcom,msm-id = <0x18a 0x10000>`,
  `qcom,board-id = <0x22 0>`. The name is Qualcomm's reference board, not a Xiaomi one, and the
  bootloader still accepted it. **[device]**

### The pair test **[device]**

| Boot DTB | dtbo partition | Result |
| --- | --- | --- |
| our DTB (CI `boot.img`) | our `dtbo.img` | accepted |
| stock `trinket` alone | our `dtbo.img` | **rejected** |
| our DTB | whatever dtbo the phone had (LineageOS 24.0 had been installed; the content was **never dumped**) | rejected (rounds 3 to 5 in [bootloader-behavior.md](bootloader-behavior.md)) |
| stock `trinket` | that same dtbo | accepted |

Our overlay and our DTB are a closed set; the stock overlay and the stock DTB are another.
Mixing them fails in both directions, which is what a label-resolution failure predicts.
The exact content of the old partition is unknown, so the third row is inferred from the fact that
the stock DTB booted with it and ours did not.

### The stock DTB blob **[offline]**

The `dtb` section of the stock `boot.img` is 1,172,101 bytes and holds **11** concatenated trees:

| # | Size | What it is | `msm-id` |
| --- | --- | --- | --- |
| 0 | 54,818 | Qualcomm APQ8016 SBC | none |
| 1 | 33,416 | DB820c | none |
| 2 | 4,065 | IPQ8074-HK01 | none |
| 3 | 46,749 | MSM8916 MTP | none |
| 4 | 5,306 | LG Nexus 5X | `0xfb`, `0xfc` |
| 5 | 4,753 | Huawei Nexus 6P | `0xcf` |
| 6 | 27,476 | MSM8996 MTP | none |
| 7 | 331,787 | `qcom,trinket-iot` | `0x1d3` |
| **8** | **331,775** | **`qcom,trinket`** | **`0x18a` rev `0x10000`** |
| 9 | 331,783 | `qcom,trinketp-iot` | `0x1d4` |
| 10 | 173 | only `qcom,rtic-id` and `MP_DATA` (Xiaomi runtime-integrity data) | none |

You do not need the container: tree #8 alone boots (D2 in [bootloader-behavior.md](bootloader-behavior.md)).
The first seven trees are leftovers from other boards.

### Stock `trinket` vs the LineageOS `trinket` **[offline]**

Both are 4.14 Qualcomm trees with identical match keys (`qcom,msm-id = <0x18a 0x10000>`,
`qcom,board-id = <0 0>`) but 328,099 vs 331,775 bytes. About 3,100 lines differ, almost all in
`/soc` (702 differing properties) and `/__symbols__` (41). The few differences outside `/soc`:

| Node | LineageOS | Stock (Xiaomi) |
| --- | --- | --- |
| `/firmware/android/fstab/vendor` `fsmgr_flags` | `wait,slotselect,avb` | `wait,avb` (the device is A-only) |
| `/firmware/android/vbmeta` `parts` | `vbmeta,boot,system,vendor,dtbo` | adds `,recovery` |
| `/reserved-memory/pil_adsp_region` | `0x55300000`, size `0x1e00000` | size `0x2200000` (+4 MB) |
| `ips_fw_region`, `ipa_gsi_region`, `gpu_region` | at `0x57100000`, `0x57110000`, `0x57115000` | shifted by `+0x400000` to `0x57500000`, `0x57510000`, `0x57515000` |
| `/reserved-memory/ramoops@61600000` | absent in the base; **added by our overlay** (`ginkgo-trinket-memory.dtsi`, same values) | present: 4 MB, console 1 MB, pmsg 2 MB, record 512 KB |
| `/soc/snfuse@0xA4128` (`qcom,sn-fuse`) | absent | present |
| `/__symbols__` | has `cdc_dmic*`, `spkr_1_sd_n_*`, `wsa_swr_*`, `reserved_memory` | has `cam_sel_*`, `ant_check_default`, `backlight_therm_default`, `pri_i2s_*`, `msm_gpio_92/93`, `ramoops_mem`, `sn_fuse`, ... |

Nobody has yet tested whether the bootloader cares about any of these beyond the symbol table.
The `slotselect`, `reserved-memory` and `/soc` swaps (Y1, Y2, Y4) were never flashed.
**[hypothesis]** that they do not matter for the bootloader.

**Correction (a mistake in earlier versions of this page).** The table compares *base* DTBs. At
boot the bootloader merges our `dtbo` overlay on top, and the Ginkgo overlay
(`ginkgo-trinket.dtsi` and its includes) overrides several of these items: the vendor `fsmgr_flags`
(`wait,avb`, so no `slotselect`), the ADSP/IPA/GPU memory regions
(`ginkgo-trinket-memory.dtsi`: ADSP `0x2200000`, IPA firmware at `0x57500000`, ...) and it adds
the `ramoops@61600000` node with the stock sizes. So the *running* tree most likely agrees with the
stock one on these points. **[source]**: read from the DTS sources; the merged tree was never
dumped from a running device (`/proc/device-tree` would show it).

## What the build does now

The kernel repository builds `trinket.dtb` and `dtbo.img` together and publishes them in one release
([release artifacts](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/release-artifacts.md)). This repository:

- downloads both from the same release (`fetch-kernel.sh`),
- runs `tools/dtbo-check.py dtbo.img trinket.dtb` and stops if any label is missing,
- puts `trinket.dtb` in the DTB section of `boot.img` and ships `dtbo.img` untouched, and
- offers both in the `flashable-ginkgo` artifact. **You must flash them together:**
  `fastboot flash dtbo dtbo.img`.

The packer (`make-dtbo.py`) and the build gate live in the kernel repository
([building](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/building.md)). Its `dtbo.img` is byte-identical to the one the device accepted in
the pair test. **[offline]**

## The Android DT table format (what the kernel repository's `make-dtbo.py` writes)

All fields big endian, 32 bit:

```
header (32 bytes): magic 0xD7B7AB1E, total_size, header_size=32, dt_entry_size=32,
                   dt_entry_count, dt_entries_offset=32, page_size=4096, version=0
entry  (32 bytes): dt_size, dt_offset, id, rev, custom0..custom3
payload: the overlay FDTs back to back
```

The bootloader accepted our entry with `id = 0`, `rev = 0`. **[hypothesis]** It selects the entry
by the `qcom,board-id` inside the overlay, not by the table `id`, but we did not test other values.

## How to diagnose this on another device

1. Dump the `dtbo` partition of the working ROM. Backup first.
2. `tools/dtbo-check.py dtbo_dump.img your_base.dtb stock_base.dtb`. If your base lacks labels
   that the stock base has, you found it.
3. Build and flash a matched pair (your overlay + your base), keeping the other partition
   restorable.
4. Remember the overlay applies on top of the base: everything in the base that the overlay
   overrides must exist under the same label.

## Caveats

- `fdtoverlay` from the `dtc` package refuses Qualcomm's overlays (`FDT_ERR_BADOVERLAY`), so it
  cannot be used to predict the bootloader's merge. We used a label check instead, which is
  necessary but possibly not sufficient. **[offline]**
- Our overlay is the LineageOS one. It is a board file for a different board id (`0x22`). Whether
  *all* of its contents suit the Xiaomi hardware at runtime is untested.
