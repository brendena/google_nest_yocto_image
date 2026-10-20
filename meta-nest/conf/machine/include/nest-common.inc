# Shared settings for Nest Learning Thermostat Gen 1 ("Diamond") and
# Gen 2 ("J49"). Both use a TI DM3730/AM3703-class OMAP3 (Cortex-A8),
# 64 MiB RAM and 256 MiB SLC NAND, per the vendor u-boot config
# (include/configs/diamond.h) and board-diamond.c in the vendor kernel.

require conf/machine/include/arm/armv7a/tune-cortexa8.inc
DEFAULTTUNE ?= "cortexa8thf-neon"

SOC_FAMILY = "omap3"

# Vendor 2.6.37 kernel: board files + ATAGs, no device tree.
PREFERRED_PROVIDER_virtual/kernel = "linux-nest"
PREFERRED_PROVIDER_virtual/bootloader = "u-boot-nest"
KERNEL_IMAGETYPE = "uImage"
KEEPUIMAGE = "yes"
UBOOT_LOADADDRESS = "0x80008000"
UBOOT_ENTRYPOINT = "0x80008000"
KERNEL_DEVICETREE = ""

# One u-boot build ("diamond") serves both generations; it picks the
# board variant from the nlmodel environment variable at runtime.
UBOOT_MACHINE = "diamond"

# ttyGS0 is the USB CDC-ACM gadget (CONFIG_USB_DYNAMIC_ACM in linux-nest).
# 2.6.37 can't put the kernel console on it, so it only carries a login.
SERIAL_CONSOLES = "115200;ttyO0 115200;ttyGS0"

MACHINE_FEATURES = "wifi usbgadget screen"
MACHINE_EXTRA_RRECOMMENDS = "nest-hw"
EXTRA_IMAGEDEPENDS += "x-loader-nest u-boot-nest"

# NAND geometry: 2 KiB pages, 128 KiB erase blocks. root0/root1 are 46 MiB
# JFFS2 partitions (mtdblock7 / mtdblock9).
IMAGE_FSTYPES ?= "tar.gz jffs2"
EXTRA_IMAGECMD:jffs2 = "-l -n -e 0x20000 -s 0x800"

# Stock firmware keeps per-unit Wi-Fi calibration here. Never erase it.
NEST_SYSTEM_CONFIG_MTD = "/dev/mtdblock10"

# Bundle the RAM-boot image into the kernel (produces uImage-initramfs-*.bin
# alongside the plain uImage used for NAND installs).
INITRAMFS_IMAGE ?= "nest-image-initramfs"
INITRAMFS_IMAGE_BUNDLE ?= "1"
