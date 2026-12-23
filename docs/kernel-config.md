# Kernel configuration

The kernel is built in its own repository,
[halium-kernel-xiaomi-ginkgo](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main), and this repository only downloads the result. The
configuration is documented there:

| Topic | Where |
| --- | --- |
| Defconfig `ginkgo-halium_defconfig`, the fragments, how to change them | [kernel-config.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/kernel-config.md) |
| Halium options and why each is needed | same page, section `halium.config` |
| Size history (18.2 MB to 14.4 MB), zopfli, `slim.config` | same page |
| Stock-vs-port config diff (93 options only in the port) | same page |
| How to build and what a release contains | [building.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/building.md), [release-artifacts.md](https://github.com/OpenGinkgo/halium-kernel-xiaomi-ginkgo/blob/main/docs/release-artifacts.md) |

What this repository still decides about the kernel: which release to use
(`deviceinfo_kernel_release_tag`), the image name (`Image.gz`), the boot image layout
([boot-image-layout.md](boot-image-layout.md)) and the command line.

Facts that matter here: the decompressed kernel is about 38 MB, which is why the ramdisk offset is
`0x02000000` (see the memory overlap trap in [boot-image-layout.md](boot-image-layout.md)), and the
release's `Image.gz` is about 14.4 MB (stock: 15.0 MB).
