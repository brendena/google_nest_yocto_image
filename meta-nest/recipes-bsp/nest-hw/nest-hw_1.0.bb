SUMMARY = "Nest board bring-up: mounts the factory calibration partition read-only"
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "file://nest-hw.init"
S = "${UNPACKDIR}"

inherit update-rc.d
INITSCRIPT_NAME = "nest-hw"
INITSCRIPT_PARAMS = "start 05 S ."

PACKAGE_ARCH = "${MACHINE_ARCH}"

do_install() {
    install -d ${D}${sysconfdir}/init.d
    install -m 0755 ${UNPACKDIR}/nest-hw.init ${D}${sysconfdir}/init.d/nest-hw
}
