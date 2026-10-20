SUMMARY = "Nest vendor Linux 2.6.37 (GTVHacker NestDFUAttack tree)"
DESCRIPTION = "Carries the board files and drivers for both Nest generations: \
board-diamond*.c / J49 mux, the LMS350DF03 and TM025ZDZ01 panels, LM3530 backlight, \
SI1143 light/proximity sensor, ADBS-A330 ring sensor, rotary encoder, wl1271 SDIO \
Wi-Fi, MUSB gadget and the 15-partition NAND layout. Machine type is chosen by the \
ATAG from u-boot and the board variant by the nlmodel= kernel argument."
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://COPYING;md5=d7810fab7487fb0aad327b76f1be7cd7"

inherit kernel nest-legacy-toolchain

SRC_URI = "git://github.com/exploiteers/NestDFUAttack.git;protocol=https;branch=master \
    file://0001-usb-gadget-dynamic-add-CDC-ECM-function.patch \
"
SRCREV = "930b834b7f1f082b8761aa5c5af765b4b3e99dc9"
S = "${WORKDIR}/git/Dev/linux"

LINUX_VERSION = "2.6.37"
PV = "${LINUX_VERSION}+git"

COMPATIBLE_MACHINE = "nest-gen1|nest-gen2"

# GCC 4.3 for the kernel itself; host tools (kconfig, etc.) still use the
# build host's compiler.
KERNEL_CC = "${NEST_LEGACY_PREFIX}gcc"
KERNEL_LD = "${NEST_LEGACY_PREFIX}ld"
KERNEL_AR = "${NEST_LEGACY_PREFIX}ar"
KERNEL_OBJCOPY = "${NEST_LEGACY_PREFIX}objcopy"
# KERNEL_STRIP stays on the Yocto binutils: do_package runs it under pseudo,
# whose 64-bit preload cannot follow the 32-bit legacy strip, and pseudo aborts.
KERNEL_EXTRA_ARGS += "CROSS_COMPILE=${NEST_LEGACY_PREFIX}"

do_configure:prepend() {
    # timeconst.pl uses defined(@array), which Perl 5.22+ rejects
    # (NoLongerEvil applies the same fix).
    sed -i 's/defined(@\(.*\))/\@\1/' ${S}/kernel/timeconst.pl

    if [ ! -f ${B}/.config ]; then
        cp ${S}/arch/arm/configs/gtvhacker_defconfig ${B}/.config
        # The stock defconfig points at GTVHacker's initramfs; Yocto bundles
        # its own through INITRAMFS_IMAGE instead.
        sed -i 's|^CONFIG_INITRAMFS_SOURCE=.*|CONFIG_INITRAMFS_SOURCE=""|' ${B}/.config
    fi

    # Add CDC-ACM and CDC-ECM to Nest's dynamic composite gadget, next to
    # mass storage: /dev/ttyGS0 and usb0 on the Nest, /dev/ttyACM0 and a
    # cdc_ether interface on the host. USB_DYNAMIC_ECM comes from the patch.
    for opt in USB_DYNAMIC_ACM USB_DYNAMIC_ECM; do
        sed -i "/CONFIG_$opt[ =]/d" ${B}/.config
        echo "CONFIG_$opt=y" >> ${B}/.config
    done
}

# The 2.6.37 build system races under parallel make (NoLongerEvil builds -j1).
PARALLEL_MAKE = ""

