SUMMARY = "Nest vendor Linux 2.6.37 (Nest's GPL release for thermostat firmware 6.0)"
DESCRIPTION = "Carries the board files and drivers for both Nest generations: \
board-diamond*.c / J49 mux, the LMS350DF03 and TM025ZDZ01 panels, LM3530 backlight, \
SI1143 light/proximity sensor, ADBS-A330 ring sensor, rotary encoder, wl1271 SDIO \
Wi-Fi, MUSB gadget and the 15-partition NAND layout. Machine type is chosen by the \
ATAG from u-boot and the board variant by the nlmodel= kernel argument."
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://COPYING;md5=d7810fab7487fb0aad327b76f1be7cd7"

inherit kernel nest-legacy-toolchain

# Nest's own published kernel, identical for firmware 5.9 through 6.1 (the
# stock kernel on this unit was built from it in 2019). Building from it,
# with the stock config below, keeps symbol CRCs equal to stock so the
# stock out-of-tree modules load. The 2014 NestDFUAttack tree predates it.
SRC_URI = "git://nest-open-source.googlesource.com/nest-learning-thermostat/6.0/linux;protocol=https;branch=master \
    file://0001-usb-gadget-dynamic-add-CDC-ECM-function.patch \
    file://nest-stock-2.6.37.config \
"
SRCREV = "3a9d41e77dffc59658d2e7b4180fba44cf2a0975"
S = "${UNPACKDIR}/${BP}/linux"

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

    # Start from the stock Nest kernel's own config (extracted from the boot0
    # partition with scripts/extract-ikconfig). Out-of-tree modules built for
    # the stock kernel, like its compat-wireless Wi-Fi stack, only pass the
    # modversions check if every symbol they import has the same CRC here.
    cp ${UNPACKDIR}/nest-stock-2.6.37.config ${B}/.config

    # Deviations from stock, none of which change an exported symbol's CRC:
    # - CDC-ACM and CDC-ECM in Nest's dynamic composite gadget: /dev/ttyGS0
    #   and usb0 on the Nest (USB_DYNAMIC_ECM comes from the patch)
    # - LZMA compression, so kernel + initramfs stay small enough to load
    # - no debug info, which only slows the build
    for opt in USB_DYNAMIC_ACM=y USB_DYNAMIC_ECM=y KERNEL_GZIP=n KERNEL_LZMA=y DEBUG_INFO=n; do
        name=${opt%=*}
        sed -i "/CONFIG_$name[ =]/d" ${B}/.config
        case $opt in
        *=n) echo "# CONFIG_$name is not set" >> ${B}/.config ;;
        *) echo "CONFIG_$opt" >> ${B}/.config ;;
        esac
    done
}

# The 2.6.37 build system races under parallel make (NoLongerEvil builds -j1).
PARALLEL_MAKE = ""


# Kernel module packages depend on kernel-base, which by default recommends
# kernel-image; in the bundled initramfs that puts a second copy of the
# uImage under /boot. u-boot loads the kernel from its own partition.
RRECOMMENDS:${KERNEL_PACKAGE_NAME}-base = ""
