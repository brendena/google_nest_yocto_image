SUMMARY = "TI WiLink wl127x firmware (fw-5) for the mainline wl12xx driver"
DESCRIPTION = "Only the two wl127x fw-5 images mainline loads for station and \
multi-role use, from linux-firmware 20240909 (the release scarthgap packages). \
linux-firmware-wl12xx would bring every wl12xx/wl128x image (several MiB) \
and, through -wlcommon, a generic wl127x-nvs.bin that must not replace the \
unit's own calibration."
LICENSE = "Firmware-ti-connectivity"
NO_GENERIC_LICENSE[Firmware-ti-connectivity] = "LICENCE.ti-connectivity-${PV}"
LIC_FILES_CHKSUM = "file://LICENCE.ti-connectivity-${PV};md5=3b1e9cf54aba8146dad4b735777d406f"

FW_URI = "https://git.kernel.org/pub/scm/linux/kernel/git/firmware/linux-firmware.git/plain"
SRC_URI = " \
    ${FW_URI}/LICENCE.ti-connectivity?h=${PV};downloadfilename=LICENCE.ti-connectivity-${PV};name=license \
    ${FW_URI}/ti-connectivity/wl127x-fw-5-sr.bin?h=${PV};downloadfilename=wl127x-fw-5-sr-${PV}.bin;name=sr \
    ${FW_URI}/ti-connectivity/wl127x-fw-5-mr.bin?h=${PV};downloadfilename=wl127x-fw-5-mr-${PV}.bin;name=mr \
"
SRC_URI[license.sha256sum] = "190fdf103278cd69f489dc0d1d4da81d9a36af8b5baea336567fcb1df51a1973"
SRC_URI[sr.sha256sum] = "8acecb1c4fdb170cd9d7ff04528d10a0593c5a0d3287eeec2a3ebcb80e72ed60"
SRC_URI[mr.sha256sum] = "2d072e94ce9ec604b54b84cd12b5adb9939b2605a69d64d25463f2daba879851"
S = "${UNPACKDIR}"

inherit allarch

do_configure[noexec] = "1"
do_compile[noexec] = "1"

do_install() {
    # The plain URLs download under versioned names; install the usual ones.
    fw=${D}${nonarch_base_libdir}/firmware/ti-connectivity
    install -d $fw
    install -m 0644 ${UNPACKDIR}/wl127x-fw-5-sr-${PV}.bin $fw/wl127x-fw-5-sr.bin
    install -m 0644 ${UNPACKDIR}/wl127x-fw-5-mr-${PV}.bin $fw/wl127x-fw-5-mr.bin
    install -m 0644 ${UNPACKDIR}/LICENCE.ti-connectivity-${PV} ${D}${nonarch_base_libdir}/firmware/LICENCE.ti-connectivity
}

FILES:${PN} = "${nonarch_base_libdir}/firmware"
