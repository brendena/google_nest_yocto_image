SUMMARY = "Static address and DHCP server on the USB gadget Ethernet link (usb0)"
DESCRIPTION = "The Nest is 192.168.7.2 on usb0 and hands the host 192.168.7.1 over \
DHCP, with no router or DNS option, so a host running NetworkManager or \
systemd-networkd just gets a link-local route and ssh root@192.168.7.2 works."
LICENSE = "MIT"
LIC_FILES_CHKSUM = "file://${COMMON_LICENSE_DIR}/MIT;md5=0835ade698e0bcf8506ecda2f7b4f302"

SRC_URI = "file://nest-usb-net.init file://udhcpd-usb0.conf"
S = "${UNPACKDIR}"

inherit update-rc.d
INITSCRIPT_NAME = "nest-usb-net"
INITSCRIPT_PARAMS = "start 40 S ."

# ifconfig and udhcpd are busybox applets.
RDEPENDS:${PN} = "busybox"

# On mainline the gadget (and with it usb0) is set up from userspace first.
SRC_URI:append:nest-mainline = " file://nest-usb-gadget"
RDEPENDS:${PN}:append:nest-mainline = " u-boot-fw-utils"
PACKAGE_ARCH = "${MACHINE_ARCH}"

do_install() {
    install -d ${D}${sysconfdir}/init.d
    install -m 0755 ${UNPACKDIR}/nest-usb-net.init ${D}${sysconfdir}/init.d/nest-usb-net
    install -m 0644 ${UNPACKDIR}/udhcpd-usb0.conf ${D}${sysconfdir}/udhcpd-usb0.conf
}

do_install:append:nest-mainline() {
    install -d ${D}${sbindir}
    install -m 0755 ${UNPACKDIR}/nest-usb-gadget ${D}${sbindir}/nest-usb-gadget
}
