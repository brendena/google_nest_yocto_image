SUMMARY = "Nest x-loader (OMAP3 first-stage loader) with USB loader support"
LICENSE = "GPL-2.0-or-later"
LIC_FILES_CHKSUM = "file://lib/board.c;beginline=1;endline=25;md5=7139b25462f3170b04b95144bb46a530"

inherit deploy nest-legacy-toolchain

# Nest's GPL release for firmware 5.9.4, the same source NoLongerEvil builds from.
# The tree has no COPYING file, so the GPL notice in lib/board.c is used instead.
SRC_URI = "git://nest-open-source.googlesource.com/nest-learning-thermostat/5.9.4/x-loader;protocol=https;branch=master"
SRCREV = "9b7bb7281b715544e6f5201390d8dac416a4a494"
S = "${UNPACKDIR}/${BP}/x-loader"

COMPATIBLE_MACHINE = "nest-gen1|nest-gen2"
PACKAGE_ARCH = "${MACHINE_ARCH}"

EXTRA_OEMAKE = "ARCH=arm CROSS_COMPILE=${NEST_LEGACY_PREFIX} CC=${NEST_LEGACY_PREFIX}gcc"

do_configure() {
    if [ "${NEST_GENERATION}" = "gen1" ]; then
        # Same change NoLongerEvil makes: fall back to USB instead of hanging.
        # (board.c already calls do_usb() elsewhere, so only look at the line above.)
        grep -B1 'puts("Images exhausted' lib/board.c | grep -q 'do_usb();' || \
            sed -i '/^[[:space:]]*puts("Images exhausted\\n");[[:space:]]*$/i\        do_usb();' lib/board.c
    fi
    oe_runmake_call distclean || true
    oe_runmake ${XLOADER_MACHINE}
}

do_compile() {
    unset CFLAGS LDFLAGS CPPFLAGS
    oe_runmake
}

do_install[noexec] = "1"

do_deploy() {
    install -m 0644 ${S}/x-load.bin ${DEPLOYDIR}/x-load-${NEST_GENERATION}.bin
}
addtask deploy after do_compile
