# Linux 7.3 for Allwinner A733

Use the [Armbian builder](https://github.com/chainsx/build/tree/a733-mainline) for Cubie A7Z and A7A images.

```sh
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
make defconfig
make -j"$(nproc)" Image modules dtbs
```

The standard DTBs select PowerVR DRM and Etnaviv.
The `-legacy.dtb` variants require matching PowerVR and Galcore modules with [vendor libraries](https://github.com/chainsx/a733-userspace).
Both variants use Cedrus V4L2 for H.264 and HEVC.

A7Z passed SD boot, UFS reads, HDMI timing and video tests.
A7A includes GMAC0 and eMMC. Only the A7Z has board test results.

[Linux documentation](README)
