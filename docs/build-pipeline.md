# Build pipeline

The port is built entirely on GitHub Actions (a laptop with 120 GB of disk cannot hold an
Android + kernel build tree). The build scripts are the UBports
`halium-generic-adaptation-build-tools`, vendored in the repository root so they can be edited.

## `deviceinfo`

Everything device-specific lives in `deviceinfo` (a shell file that every script `source`s).
Keys we set, grouped:

| Group | Keys | Value / note |
| --- | --- | --- |
| Identity | `name`, `manufacturer`, `codename`, `arch` | Redmi Note 8, Xiaomi, `ginkgo`, `aarch64`. **Do not set `deviceinfo_kernel_arch="arm64"`** if you ever build a kernel with these scripts, see errors below |
| Halium | `halium_version`, `ubuntu_touch_release` | `11`, `24.04-2.x` |
| Kernel release | `kernel_release_repo`, `kernel_release_tag` | `OpenGinkgo/halium-kernel-xiaomi-ginkgo`, `continuous` (or a `v*` tag) |
| Image name | `kernel_image_name` | `Image.gz` |
| Modules | `kernel_disable_modules` | `true` (no modules shipped; see [kernel docs](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/kernel-config.md)) |
| Boot image | `bootimg_header_version`, `flash_*`, `bootimg_os_*`, `bootimg_partition_size` | see [boot-image-layout.md](boot-image-layout.md) |
| DT | `dtb` | path of `trinket.dtb` inside the kernel layout, see [dtb-and-dtbo.md](dtb-and-dtbo.md) |
| Ramdisks | `prebuilt_boot_ramdisk_source`, `prebuilt_recovery_ramdisk_source`, `has_recovery_partition`, `use_unified_recovery` | prebuilt Halium initrd and UBports recovery |
| Rootfs | `rootfs_image_sector_size`, `system_partition_size` (`use_overlaystore` is deliberately unset, see [udev-rules.md](udev-rules.md)) | `4096`, `3584M` |
| Command line | `kernel_cmdline` | see [boot-image-layout.md](boot-image-layout.md) |

`deviceinfo` is ordinary shell: **any non-empty string counts as "set"**. A value like
`deviceinfo_dtbo="false"` is treated as a real path.

## How the kernel gets in: `fetch-kernel.sh`

`build.sh` runs `fetch-kernel.sh` where the original tools ran `build-kernel.sh`:

1. downloads `Image.gz`, `trinket.dtb`, `dtbo.img`, `kernel.config`, `build-info.txt` and
   `SHA256SUMS` from `https://github.com/<kernel_release_repo>/releases/download/<tag>/`
   (`latest` selects the newest non-prerelease);
2. runs `sha256sum --check` (a tampered or truncated file stops the build);
3. runs `tools/dtbo-check.py dtbo.img trinket.dtb` (a mismatched pair stops the build);
4. lays the files out as the unchanged `make-bootimage.sh` expects them
   (`KERNEL_OBJ/arch/arm64/boot/Image.gz`, `.../dts/xiaomi/qcom-base/trinket.dtb`) and puts
   `dtbo.img` in the `partitions/` directory that goes into the device tarball;
5. creates `lib/modules/.halium-override-dir` (overlay store).

Environment overrides: `KERNEL_RELEASE_TAG=<tag>` picks another release for one build;
`KERNEL_RELEASE_DIR=<dir>` uses a local `halium/build.sh` output of the kernel repository
instead of downloading, which is the quick way to test a kernel change without publishing it:

```bash
# in the kernel repository
halium/build.sh -o /tmp/kout
# in this repository
KERNEL_RELEASE_DIR=/tmp/kout ./build.sh -o out
```

## Our changes to the generic scripts

| File | Change |
| --- | --- |
| `build.sh` | calls `fetch-kernel.sh` instead of compiling; copies `kernel-build-info.txt` and `kernel.config` to the output; the kernel build, clang and apply-overlay branches were removed |
| `setup_repositories.sh` | only tooling (avb, mkbootimg), vbmeta and the ramdisks are set up; the gcc/clang/kernel/libufdt steps were removed; ramdisk URL expands `ARCH` and uses `curl --fail --location` |
| `make-bootimage.sh` | `deviceinfo_skip_recovery_dtbo` |
| `fetch-kernel.sh` | new |
| `build-kernel.sh`, `build-ufdt-apply-overlay.sh`, `make-dtboimage.sh` | removed (they belong to a kernel build; the kernel repository has its own) |

## The CI workflow (`.github/workflows/build.yml`)

Triggers: push to `dev`/`main`, tags `v*`, pull requests, manual dispatch (with a `kernel_tag` input).

| Job | What it does |
| --- | --- |
| `kernel-check` | Runs `fetch-kernel.sh` into a scratch directory: release exists, checksums match, overlay labels all resolve against the base DTB. Fast failure when the kernel repository has not published or published a broken pair |
| `build` | Ubuntu 22.04, installs build dependencies (`libtinfo5`, `python2`, ...), runs `./build.sh -o out`, uploads artifact `device-ginkgo` |
| `devel-flashable` | `prepare-fake-ota.sh` + `system-image-from-ota.sh`, zstd-compresses `ubuntu.img`, sanity-checks `boot.img`/`recovery.img` (ramdisk at least 1 MB, no overlapping regions) and `dtbo.img` (DT table magic), uploads `flashable-ginkgo` |
| `release` | On a `v*` tag, attaches the flashable files to a GitHub release |

Artifact `flashable-ginkgo` contains `boot.img`, `recovery.img`, `dtbo.img`, `ubuntu.img.zst`.

### Status of this pipeline

| Step | Evidence |
| --- | --- |
| `fetch-kernel.sh` with a local release directory: copy, checksum, pair check, layout; a tampered file exits 1 | **[offline]** |
| `make-bootimage.sh` on that layout produced a header-v2 `boot.img` with the expected kernel, ramdisk, DTB (328,099 B) and command line | **[offline]** |
| Download from a real GitHub release, the whole workflow, recovery image | **not run yet** (needs the kernel repository's first release and the UBports recovery ramdisk download) |

### Run it locally (optional)

`./build.sh -o out` needs the same dependencies as the workflow (no compiler anymore). The first
run downloads the Halium ramdisks, mkbootimg and avb into `downloads/`.

## Errors we hit and the fixes

The first rows happened while the kernel was still built in this repository. They stay here because
the same scripts are reusable for other ports.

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
