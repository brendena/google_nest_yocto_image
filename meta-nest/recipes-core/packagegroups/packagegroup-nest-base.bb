SUMMARY = "Base userspace for the Nest thermostat images"
PACKAGE_ARCH = "${MACHINE_ARCH}"
inherit packagegroup

RDEPENDS:${PN} = " \
    busybox \
    dropbear \
    mtd-utils \
    u-boot-fw-utils \
    wpa-supplicant \
    iw \
    nest-hw \
    nest-data \
    nest-boot \
    nest-usb-net \
    nest-wifi \
    nest-time \
    avahi-daemon \
    nest-status \
"

