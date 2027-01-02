# Linux 7.3 for Radxa Cubie A7Z

This tree adds Allwinner A733 support to Linux 7.3.
The [A7Z device tree](arch/arm64/boot/dts/allwinner/sun60i-a733-cubie-a7z.dts) enables four-bit SDR104 and the `ttyS0` console at 115200 8N1.

```sh
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
make defconfig
make -j"$(nproc)" Image modules allwinner/sun60i-a733-cubie-a7z.dtb
```

Use `BRANCH=edge` in the [image builder](https://github.com/chainsx/build/tree/a733/mainline) to build an SD image with [TF-A](https://github.com/chainsx/arm-trusted-firmware-sunxi/tree/main) and [U-Boot](https://github.com/chainsx/u-boot-sunxi/tree/main).

The kernel enables PowerVR DRM, Etnaviv for VIP9000, and Cedrus for H.264 and HEVC.
Use the V4L2 request API for decoding and the stateful encoder API for NV12 input.
Install `powervr/rogue_36.56.104.183_v1.fw` under `/lib/firmware` for PowerVR.
BSP libraries for `pvrsrvkm` and `galcore` require the vendor kernel.

A7Z hardware validation remains pending.
Use the [vendor kernel](https://github.com/chainsx/linux-sun55iw3-vendor/tree/linux-6.6) for UFS boot.

[Linux documentation](README)
