SUMMARY = "Choose between stock and this image for NAND boot, and install new builds"
DESCRIPTION = "nest-boot switches the stock u-boot's bootcmd between boot0 \
(stock kernel + root0) and boot1 (this image's kernel with its bundled \
initramfs), and writes new kernel images into boot1 with a read-back check."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "file://nest-boot file://fw_env.config"
S = "${UNPACKDIR}"

RDEPENDS:${PN} = "busybox mtd-utils u-boot-fw-utils"

do_install() {
    install -D -m 0755 ${UNPACKDIR}/nest-boot ${D}${sbindir}/nest-boot
    install -D -m 0644 ${UNPACKDIR}/fw_env.config ${D}${sysconfdir}/fw_env.config
}
