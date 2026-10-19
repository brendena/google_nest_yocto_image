SUMMARY = "RAM-only image for Nest Gen 1/2, booted over USB with omap_loader"
DESCRIPTION = "Bundled into the kernel as an initramfs. Nothing is written to NAND; \
power-cycling the thermostat returns it to whatever firmware is installed."
LICENSE = "MIT"

PACKAGE_INSTALL = "${VIRTUAL-RUNTIME_base-utils} base-files base-passwd \
    ${VIRTUAL-RUNTIME_dev_manager} ${VIRTUAL-RUNTIME_init_manager} \
    packagegroup-nest-base"

IMAGE_FEATURES = ""
IMAGE_LINGUAS = ""
IMAGE_FSTYPES = "${INITRAMFS_FSTYPES}"
IMAGE_NAME_SUFFIX ?= ""

# uImage is loaded at 0x80a00000 and the kernel decompresses below it; with
# 64 MiB RAM keep the unpacked initramfs well under ~20 MiB.
IMAGE_ROOTFS_MAXSIZE = "20480"
# The default minimum (65536K) would always trip the limit above.
IMAGE_ROOTFS_SIZE = "8192"
IMAGE_ROOTFS_EXTRA_SPACE = "0"

inherit core-image

# The kernel only runs an initramfs that has /init; without it the boot falls
# through to mounting a root device and panics.
nest_initramfs_init() {
    ln -sf /sbin/init ${IMAGE_ROOTFS}/init
}
ROOTFS_POSTPROCESS_COMMAND += "nest_initramfs_init;"
