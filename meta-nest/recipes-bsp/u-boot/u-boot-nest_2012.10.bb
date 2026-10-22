SUMMARY = "Nest u-boot 2012.10 (GTVHacker NestDFUAttack tree)"
DESCRIPTION = "This build boots whatever kernel is already in RAM at 0x80a00000, \
which is what the USB (omap_loader) path needs. It is not meant to be written to NAND."
LICENSE = "GPL-2.0-or-later"
LIC_FILES_CHKSUM = "file://COPYING;md5=1707d6db1d42237583f50183a5651ecb"

inherit deploy nest-legacy-toolchain

PROVIDES = "virtual/bootloader"

# NestDFUAttack is ~2 GB (it vendors a toolchain). Mirroring Dev/u-boot into
# its own repo and pointing SRC_URI there will make fetches far faster.
SRC_URI = "git://github.com/exploiteers/NestDFUAttack.git;protocol=https;branch=master"
SRCREV = "930b834b7f1f082b8761aa5c5af765b4b3e99dc9"
S = "${UNPACKDIR}/${BP}/Dev/u-boot"

COMPATIBLE_MACHINE = "nest-gen1|nest-gen2"
PACKAGE_ARCH = "${MACHINE_ARCH}"

EXTRA_OEMAKE = "ARCH=arm CROSS_COMPILE=${NEST_LEGACY_PREFIX}"

do_configure() {
    unset CFLAGS LDFLAGS CPPFLAGS
    oe_runmake_call distclean || true
    # Default board model, used because no stored environment is read.
    sed -i 's|^\(#define[[:space:]]*DIAMOND_DEFAULT_MODEL_IDENTIFIER[[:space:]]*\)".*"|\1"${NEST_UBOOT_NLMODEL}"|' \
        board/nest/diamond/diamond.c
    grep -q '"${NEST_UBOOT_NLMODEL}"' board/nest/diamond/diamond.c || bbfatal "could not set default nlmodel"
    oe_runmake ${UBOOT_MACHINE}
}

do_compile() {
    unset CFLAGS LDFLAGS CPPFLAGS
    oe_runmake
}

do_install[noexec] = "1"

do_deploy() {
    install -m 0644 ${S}/u-boot.bin ${DEPLOYDIR}/u-boot.bin
}
addtask deploy after do_compile
