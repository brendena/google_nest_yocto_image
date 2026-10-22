SUMMARY = "Wi-Fi for the Nest: wl12xx stack, firmware and NVS link (stock's on 2.6.37, mainline's on nest-mainline)"
DESCRIPTION = "Installs the Wi-Fi modules and firmware that stock Nest firmware \
ships, taken from the user's own NAND backup by scripts/nest-extract-stock-wifi.sh, \
and loads them at boot. The per-unit NVS calibration is used read-only from \
system-config; the stock calibrator, which can rewrite it, is never run."
# The inputs are binaries from the unit's own flash (GPL-2.0 compat-wireless
# modules and TI-licensed firmware); this layer does not carry or
# redistribute them, so there is no licence text here to checksum.
LICENSE = "CLOSED"

SRC_URI = "file://nest-wifi.init"
S = "${UNPACKDIR}"

# Where nest-extract-stock-wifi.sh puts the files (build/stock-wifi).
NEST_STOCK_WIFI_DIR ?= "${TOPDIR}/stock-wifi"
do_install[file-checksums] += "${NEST_STOCK_WIFI_DIR}:True"

inherit update-rc.d
INITSCRIPT_NAME = "nest-wifi"
INITSCRIPT_PARAMS = "start 45 S ."

# firmware_class is a module in the stock config; mdev answers the
# firmware requests from /lib/firmware.
RDEPENDS:${PN} = "busybox kernel-module-firmware-class wpa-supplicant"

# Keep the stock modules byte-for-byte; stripping them is pointless and
# they are not ours to rebuild.
INHIBIT_PACKAGE_STRIP = "1"
INHIBIT_PACKAGE_DEBUG_SPLIT = "1"
INSANE_SKIP:${PN} += "already-stripped"

PACKAGE_ARCH = "${MACHINE_ARCH}"

do_install() {
    src="${NEST_STOCK_WIFI_DIR}"
    if [ ! -d "$src/modules" ] || [ ! -d "$src/firmware" ]; then
        bbfatal "No stock Wi-Fi files in $src. Run scripts/nest-extract-stock-wifi.sh <backups/nand-...> first."
    fi

    # Deliberately outside /lib/modules: depmod would index them there and
    # mdev's coldplug would modprobe wl12xx_sdio at S04, before nest-hw has
    # mounted system-config, so the NVS request fails. nest-wifi insmods them.
    install -d ${D}${nonarch_base_libdir}/nest-wifi
    cp -R --no-preserve=ownership $src/modules/. ${D}${nonarch_base_libdir}/nest-wifi/

    fw=${D}${nonarch_base_libdir}/firmware/ti-connectivity
    install -d $fw
    install -m 0644 $src/firmware/*.bin $fw/
    # The 912-byte NLCP NVS, as stock links it. nest-hw mounts system-config
    # read-only before this runs.
    ln -sf /media/system-config/wl12xx-nvs.bin $fw/wl1271-nvs.bin

    install -d ${D}${sysconfdir}/init.d
    install -m 0755 ${UNPACKDIR}/nest-wifi.init ${D}${sysconfdir}/init.d/nest-wifi
}

FILES:${PN} += "${nonarch_base_libdir}/nest-wifi ${nonarch_base_libdir}/firmware"

# Mainline kernel: its own wl12xx modules, linux-firmware's fw-5 and the NVS
# under the name mainline asks for. Nothing from the stock firmware.
SRC_URI:append:nest-mainline = " file://nest-wifi-mainline.init"
RDEPENDS:${PN}:nest-mainline = "busybox wpa-supplicant wl127x-firmware \
    wireless-regdb-static kernel-module-wl12xx kernel-module-wlcore-sdio"

do_install:nest-mainline() {
    # Mainline requests ti-connectivity/wl127x-nvs.bin. linux-firmware has a
    # generic file of that name; this link to the unit's own 912-byte NVS
    # must be the one installed (wl127x-firmware leaves it out).
    fw=${D}${nonarch_base_libdir}/firmware/ti-connectivity
    install -d $fw
    ln -sf /media/system-config/wl12xx-nvs.bin $fw/wl127x-nvs.bin

    install -d ${D}${sysconfdir}/init.d ${D}${sysconfdir}/modprobe.d
    install -m 0755 ${UNPACKDIR}/nest-wifi-mainline.init ${D}${sysconfdir}/init.d/nest-wifi
    # Keep mdev (coldplug and hotplug) from loading it before the NVS is
    # mounted; nest-wifi loads it by name.
    echo "blacklist wlcore_sdio" > ${D}${sysconfdir}/modprobe.d/nest-wifi.conf
}
