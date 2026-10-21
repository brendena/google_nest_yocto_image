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
    file://omap3-nest-j49.dts \
    file://omap3-nest-j49-pinmux.dtsi \
    file://nest-mainline.cfg \
"
SRC_URI[sha256sum] = "5bd9acdc82ec5efc3790ae840e5aaa40dfde7efff261cf6dde902dc570acf98c"
S = "${WORKDIR}/linux-${PV}"

COMPATIBLE_MACHINE = "nest-mainline"

DEPENDS += "u-boot-tools-native"

DTS_DIR = "${S}/arch/arm/boot/dts/ti/omap"

# kernel-base would pull the kernel image into the initramfs (/boot).
RRECOMMENDS:${KERNEL_PACKAGE_NAME}-base = ""

do_configure:prepend() {
    # The board DT lives in the layer; omap3-nest-j49-pinmux.dtsi is generated
    # from Nest's 2.6.37 pin mux table by gen-j49-pinmux.py.
    install -m 0644 ${WORKDIR}/omap3-nest-j49.dts ${WORKDIR}/omap3-nest-j49-pinmux.dtsi ${DTS_DIR}/
    grep -q 'omap3-nest-j49.dtb' ${DTS_DIR}/Makefile || \
        sed -i 's/^\(\tomap3-n9.dtb \\\)$/\1\n\tomap3-nest-j49.dtb \\/' ${DTS_DIR}/Makefile
    grep -q 'omap3-nest-j49.dtb' ${DTS_DIR}/Makefile || bbfatal "could not add omap3-nest-j49.dtb to the DT Makefile"

    oe_runmake -C ${S} O=${B} omap2plus_defconfig
    ${S}/scripts/kconfig/merge_config.sh -m -O ${B} ${B}/.config ${WORKDIR}/nest-mainline.cfg
}

do_configure:append() {
    # merge_config only warns when an option doesn't stick; fail instead. An
    # option that should be off may also vanish when its dependency is off.
    bad=""
    for opt in $(sed -n 's/^\(CONFIG_[A-Z0-9_]*\)=.*/\1/p' ${WORKDIR}/nest-mainline.cfg); do
        grep -qxF "$(grep "^$opt=" ${WORKDIR}/nest-mainline.cfg)" ${B}/.config || bad="$bad $opt"
    done
    for opt in $(sed -n 's/^# \(CONFIG_[A-Z0-9_]*\) is not set$/\1/p' ${WORKDIR}/nest-mainline.cfg); do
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
