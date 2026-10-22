SUMMARY = "Mainline Linux LTS for the Nest Learning Thermostat Gen 2"
DESCRIPTION = "Linux 6.18 LTS with a device tree for the J49 board. Porting \
work in progress, see docs/mainline-port.md."
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://COPYING;md5=6bc538ed5bd9a7fc9398086aedcd7e46"

inherit kernel

LINUX_VERSION = "6.18.57"
PV = "${LINUX_VERSION}"

SRC_URI = "https://cdn.kernel.org/pub/linux/kernel/v6.x/linux-${PV}.tar.xz \
    file://0001-mtd-rawnand-omap2-read-and-write-TI-2.6.37-legacy-BCH4.patch \
    file://0002-wlcore-sdio-read-clock-xtal-from-the-device-tree.patch \
    file://0003-ARM-omap2-pdata-quirks-MMC2-internal-clock-on-Nest-J49.patch \
    file://0004-drm-panel-add-Tianma-TM025ZDZ01.patch \
    file://0005-leds-lm3530-probe-from-the-device-tree.patch \
    file://0006-Input-add-Avago-ADBS-A320-A350-ring-driver.patch \
    file://0007-phy-twl4030-usb-power-cycle-a-PHY-left-powered-up.patch \
    file://0008-wlcore-wl12xx-warm-up-the-station-role-on-wl127x.patch \
    file://0009-ARM-gen-mach-types-do-not-embed-the-source-path.patch \
    file://omap3-nest-j49.dts \
    file://omap3-nest-j49-pinmux.dtsi \
    file://nest-mainline.cfg \
"
SRC_URI[sha256sum] = "5bd9acdc82ec5efc3790ae840e5aaa40dfde7efff261cf6dde902dc570acf98c"
S = "${UNPACKDIR}/linux-${PV}"

COMPATIBLE_MACHINE = "nest-mainline"

DEPENDS += "u-boot-tools-native"

DTS_DIR = "${S}/arch/arm/boot/dts/ti/omap"

# kernel-base would pull the kernel image into the initramfs (/boot).
RRECOMMENDS:${KERNEL_PACKAGE_NAME}-base = ""

# kernel.bbclass bundles the initramfs by passing CONFIG_INITRAMFS_SOURCE on
# the make command line, so Kconfig never offers the compression choice and
# kbuild links the cpio in raw: 10.7 MB of the 64 MB RAM, held until it is
# unpacked into tmpfs next to it. With the Wi-Fi stack added that ran out of
# memory ("Kernel panic - not syncing: write error" at 2 s). XZ keeps it at
# ~3.5 MB; gzip would also work but makes the uImage too big for boot1, since
# the outer LZMA can't shrink it further.
KERNEL_EXTRA_ARGS += "CONFIG_INITRAMFS_COMPRESSION_XZ=y"

do_configure:prepend() {
    # The board DT lives in the layer; omap3-nest-j49-pinmux.dtsi is generated
    # from the stock pad dump by gen-j49-pinmux.py.
    install -m 0644 ${UNPACKDIR}/omap3-nest-j49.dts ${UNPACKDIR}/omap3-nest-j49-pinmux.dtsi ${DTS_DIR}/
    grep -q 'omap3-nest-j49.dtb' ${DTS_DIR}/Makefile || \
        sed -i 's/^\(\tomap3-n9.dtb \\\)$/\1\n\tomap3-nest-j49.dtb \\/' ${DTS_DIR}/Makefile
    grep -q 'omap3-nest-j49.dtb' ${DTS_DIR}/Makefile || bbfatal "could not add omap3-nest-j49.dtb to the DT Makefile"

    oe_runmake -C ${S} O=${B} omap2plus_defconfig
    ${S}/scripts/kconfig/merge_config.sh -m -O ${B} ${B}/.config ${UNPACKDIR}/nest-mainline.cfg
}

do_configure:append() {
    # merge_config only warns when an option doesn't stick; fail instead. An
    # option that should be off may also vanish when its dependency is off.
    bad=""
    for opt in $(sed -n 's/^\(CONFIG_[A-Z0-9_]*\)=.*/\1/p' ${UNPACKDIR}/nest-mainline.cfg); do
        grep -qxF "$(grep "^$opt=" ${UNPACKDIR}/nest-mainline.cfg)" ${B}/.config || bad="$bad $opt"
    done
    for opt in $(sed -n 's/^# \(CONFIG_[A-Z0-9_]*\) is not set$/\1/p' ${UNPACKDIR}/nest-mainline.cfg); do
        ! grep -q "^$opt=" ${B}/.config || bad="$bad $opt"
    done
    [ -z "$bad" ] || bbfatal "config fragment options that did not stick:$bad"
}

# Stock u-boot loads uImages and passes ATAGs: wrap zImage (with the bundled
# initramfs when there is one) plus the appended DTB in a uImage, named so
# scripts/nest-usb-boot.sh and nest-boot pick it up.
do_deploy:append() {
    dtb=${B}/arch/arm/boot/dts/ti/omap/omap3-nest-j49.dtb
    for img in zImage.initramfs zImage; do
        [ -f ${B}/${KERNEL_OUTPUT_DIR}/$img ] || continue
        cat ${B}/${KERNEL_OUTPUT_DIR}/$img $dtb > ${B}/$img-dtb
        case $img in
        zImage.initramfs) name=uImage-initramfs-${MACHINE}.bin ;;
        *) name=uImage-${MACHINE}.bin ;;
        esac
        mkimage -A arm -O linux -T kernel -C none -a ${UBOOT_LOADADDRESS} \
            -e ${UBOOT_ENTRYPOINT} -n "Linux-${PV}" -d ${B}/$img-dtb ${DEPLOYDIR}/$name
    done
}
