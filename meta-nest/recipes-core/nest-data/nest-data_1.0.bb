SUMMARY = "Persistent /data on the stock scratch partition"
DESCRIPTION = "Mounts the stock JFFS2 scratch partition (mtd14) read-write and \
links a hidden .nest-yocto directory on it at /data. Never formats or erases."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "file://nest-data.init"
S = "${UNPACKDIR}"

inherit update-rc.d
INITSCRIPT_NAME = "nest-data"
# After nest-hw (S05), before dropbear (rc5) and nest-status (S50).
INITSCRIPT_PARAMS = "start 06 S . stop 90 0 6 ."

do_install() {
    install -D -m 0755 ${UNPACKDIR}/nest-data.init ${D}${sysconfdir}/init.d/nest-data
}
