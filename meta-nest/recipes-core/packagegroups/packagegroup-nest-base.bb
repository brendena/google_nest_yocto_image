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

# The stock compat-wireless modules only load into Nest's 2.6.37 kernel; the
# mainline kernel gets its own Wi-Fi setup (docs/mainline-port.md, phase 3).
RDEPENDS:${PN}:remove:nest-mainline = "nest-wifi"
