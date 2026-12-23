# Build pipeline

The port is built entirely on GitHub Actions (a laptop with 120 GB of disk cannot hold an
Android + kernel build tree). The build scripts are the UBports
`halium-generic-adaptation-build-tools`, vendored in the repository root so they can be edited.

## `deviceinfo`

Everything device-specific lives in `deviceinfo` (a shell file that every script `source`s).
Keys we set, grouped:

| Group | Keys | Value / note |
| --- | --- | --- |
| Identity | `name`, `manufacturer`, `codename`, `arch` | Redmi Note 8, Xiaomi, `ginkgo`, `aarch64`. **Do not set `deviceinfo_kernel_arch="arm64"`**, see errors below |
| Halium | `halium_version`, `ubuntu_touch_release` | `11`, `24.04-2.x` |
| Kernel source | `kernel_source`, `kernel_source_branch`, `kernel_defconfig` | LineageOS tree, `lineage-18.1`, `ginkgo-perf_defconfig halium.config slim.config` |
| Compiler | `kernel_clang_compile`, `kernel_llvm_compile`, `kernel_use_lld` | `true`, `false`, `false` |
| Modules | `kernel_disable_modules` | `true` (skip `modules_install`; see [kernel-config.md](kernel-config.md)) |
| Compression | `kernel_recompress_zopfli` | `true` (our option, see below) |
| Image name | `kernel_image_name` | `Image.gz` |
| Boot image | `bootimg_header_version`, `flash_*`, `bootimg_os_*`, `bootimg_partition_size` | see [boot-image-layout.md](boot-image-layout.md) |
| DT | `dtb`, `dtbo`, `dtbo_packer`, `skip_recovery_dtbo` | see [dtb-and-dtbo.md](dtb-and-dtbo.md) |
| Ramdisks | `prebuilt_boot_ramdisk_source`, `prebuilt_recovery_ramdisk_source`, `has_recovery_partition`, `use_unified_recovery` | prebuilt Halium initrd and UBports recovery |
| Rootfs | `rootfs_image_sector_size`, `system_partition_size`, `use_overlaystore` | `4096`, `3584M`, `true` |
| Command line | `kernel_cmdline` | see [boot-image-layout.md](boot-image-layout.md) |

`deviceinfo` is ordinary shell: **any non-empty string counts as "set"**. A value like
`deviceinfo_dtbo="false"` is treated as a real path.

## Our changes to the generic scripts

| File | Change |
| --- | --- |
| `setup_repositories.sh` | copies `kernel-config/*.config` into the kernel tree; ramdisk URL expands `ARCH` and uses `curl --fail --location`; skips the libufdt/dtc clones when `deviceinfo_dtbo_packer=builtin` |
| `build-kernel.sh` | creates `lib/modules` before touching `.halium-override-dir` (modules disabled); optional zopfli recompression; prints a "Kernel size report"; optionally exports the final `.config` (`KERNEL_CONFIG_EXPORT`) |
| `make-dtboimage.sh` | `builtin` packer branch (`tools/make-dtbo.py`) |
| `make-bootimage.sh` | `deviceinfo_skip_recovery_dtbo` |

## The CI workflow (`.github/workflows/build.yml`)

Triggers: push to `dev`/`main`, tags `v*`, pull requests, manual dispatch.

| Job | What it does |
| --- | --- |
| `kernel-check` | Clones the kernel, checks the defconfig exists, merges defconfig + fragments and **verifies that every fragment line was applied**, builds the DTBs with `gcc-aarch64-linux-gnu`, asserts `deviceinfo_dtb` and the ginkgo overlay exist, and runs `tools/dtbo-check.py` so a broken DTB/overlay pair fails fast |
| `build` | Ubuntu 22.04, frees disk space, installs build dependencies (`libtinfo5`, `python2`, `zopfli`, ...), runs `./build.sh -o out`, uploads artifact `device-ginkgo` |
| `devel-flashable` | `prepare-fake-ota.sh` + `system-image-from-ota.sh`, zstd-compresses `ubuntu.img`, sanity-checks `boot.img`/`recovery.img` (ramdisk at least 1 MB, no overlapping regions) and `dtbo.img` (DT table magic), uploads `flashable-ginkgo` |
| `release` | On a `v*` tag, attaches the flashable files to a GitHub release |

Artifact `flashable-ginkgo` contains `boot.img`, `recovery.img`, `dtbo.img`, `ubuntu.img.zst`.

### Run it locally (optional)

`./build.sh -o out` needs the same dependencies as the workflow. The first run downloads
several GB of toolchains and sources into `downloads/`.

## Errors we hit and the fixes

| Symptom | Cause | Fix |
| --- | --- | --- |
| Workflow never triggered | wrong `on:` block | proper `push`/`tags`/`pull_request`/`workflow_dispatch` |
| `defconfig` not found | the real file is `ginkgo-perf_defconfig` at the root of `configs/`, not `vendor/...` | corrected `deviceinfo_kernel_defconfig` |
| `arm64-linux-android-ld: not found`, then a `CC_STACKPROTECTOR` error cascade | `deviceinfo_kernel_arch="arm64"` makes the scripts compose a cross-compiler prefix that does not exist (the scripts expect `aarch64` here) | removed `deviceinfo_kernel_arch` |
| `touch ...lib/modules/.halium-override-dir: No such file` after a successful compile | modules disabled, so the directory is never created | `mkdir -p` in `build-kernel.sh` |
| `mkbootimg.py: error: argument --recovery_dtbo: can't open dtbo.img` | `deviceinfo_dtbo="false"` is a non-empty string | do not set `deviceinfo_dtbo` unless you build one (now we do) |
| `cp: cannot stat 'overlay/*'` | `build-tarball-mainline.sh` copies `overlay/*` and the directory did not exist | created `overlay/` with a real file (`etc/ubuntu-touch-session.d/android.conf`) |
| Boot image with a **9-byte ramdisk** | the ramdisk URL still contained the literal `ARCH`, GitHub returned "Not Found", and `curl` without `--fail` saved the 9-byte error text | explicit `-arm64` URL, `ARCH` expansion, `--fail --location`, CI check that the ramdisk is at least 1 MB |
| `cp: cannot stat '.../ramdisk-recovery-overlay/*'` | recovery overlay directory does not exist | harmless, ignored for now |
| `bash -n setup_repositories.sh` complains at line 175 | the script uses `extglob`, which `build.sh` enables before sourcing it | not a bug (present in the original sample) |

## Environment notes

- `android.googlesource.com` is blocked in some sandboxes; the CI runner reaches it normally.
- `fastboot`, `unpack_bootimg` and `mkbootimg` are only needed on your PC for testing.
