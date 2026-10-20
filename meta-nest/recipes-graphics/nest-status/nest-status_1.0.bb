SUMMARY = "Network status screen for the Nest's round display"
DESCRIPTION = "Draws hostname, Wi-Fi network, address and signal, the USB \
address and uptime to /dev/fb0 every few seconds, inside a ring coloured by \
Wi-Fi state."
# GPL because the bitmap font comes from the kernel's console fonts.
LICENSE = "GPL-2.0-only"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/GPL-2.0-only;md5=801f80980d171dd6425610833a22dbe6"

SRC_URI = "file://nest-status.c file://font8x16.h file://nest-status.init"
S = "${WORKDIR}"

inherit update-rc.d
INITSCRIPT_NAME = "nest-status"
INITSCRIPT_PARAMS = "start 50 S ."

do_compile() {
    ${CC} ${CFLAGS} ${LDFLAGS} -Wall -o nest-status nest-status.c
}

do_install() {
    install -D -m 0755 nest-status ${D}${bindir}/nest-status
    install -D -m 0755 ${WORKDIR}/nest-status.init ${D}${sysconfdir}/init.d/nest-status
}
