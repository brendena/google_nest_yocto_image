SUMMARY = "Set the clock over NTP"
DESCRIPTION = "Runs busybox ntpd as a client against pool.ntp.org. It keeps \
retrying until Wi-Fi and DNS are up. The timezone comes from tzdata-core's \
/etc/localtime (DEFAULT_TIMEZONE)."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "file://nest-time.init"
S = "${UNPACKDIR}"

inherit update-rc.d
INITSCRIPT_NAME = "nest-time"
INITSCRIPT_PARAMS = "start 46 S ."

RDEPENDS:${PN} = "busybox tzdata-core"

do_install() {
    install -D -m 0755 ${UNPACKDIR}/nest-time.init ${D}${sysconfdir}/init.d/nest-time
}
