SUMMARY = "RAM-only image for Nest Gen 1/2, booted over USB with omap_loader"
DESCRIPTION = "Bundled into the kernel as an initramfs. Nothing is written to NAND; \
power-cycling the thermostat returns it to whatever firmware is installed."
LICENSE = "MIT"

PACKAGE_INSTALL = "${VIRTUAL-RUNTIME_base-utils} base-files base-passwd \
    ${VIRTUAL-RUNTIME_dev_manager} ${VIRTUAL-RUNTIME_init_manager} \
    packagegroup-nest-base"

# Development image: root logs in with no password on ttyO0/ttyGS0 and over
# ssh on usb0. Setting NEST_ROOT_AUTHORIZED_KEYS in local.conf to a public
# key file installs it for root and drops allow-empty-password (dropbear's
# -B), so ssh then needs the key while the serial consoles stay passwordless.
NEST_ROOT_AUTHORIZED_KEYS ?= ""
IMAGE_FEATURES = "empty-root-password allow-root-login \
    ${@'' if d.getVar('NEST_ROOT_AUTHORIZED_KEYS') else 'allow-empty-password'}"
IMAGE_LINGUAS = ""
IMAGE_FSTYPES = "${INITRAMFS_FSTYPES}"
IMAGE_NAME_SUFFIX ?= ""

# uImage is loaded at 0x80a00000 and the kernel decompresses below it; with
# 64 MiB RAM keep the unpacked initramfs well under ~20 MiB.
IMAGE_ROOTFS_MAXSIZE = "20480"
# The default minimum (65536K) would always trip the limit above.
IMAGE_ROOTFS_SIZE = "8192"
IMAGE_ROOTFS_EXTRA_SPACE = "0"

inherit core-image

# The kernel only runs an initramfs that has /init; without it the boot falls
# through to mounting a root device and panics.
# The kernel also opens /dev/console for init's stdio before devtmpfs is
# mounted; without the node, init and every rc script run with fds 0-2
# closed, and scripts using set -e (dropbear's) die on their first echo.
# (Booting from NAND, stock u-boot passes "console=" with no device, so there
# is no console either way; busybox-inittab's bbappend runs rcS on /dev/null
# for that case. A shell-script /init that redirected stdio itself made the
# NAND boot panic, so /init stays busybox init.)
nest_initramfs_init() {
    ln -sf /sbin/init ${IMAGE_ROOTFS}/init
    mknod -m 600 ${IMAGE_ROOTFS}/dev/console c 5 1
}
ROOTFS_POSTPROCESS_COMMAND += "nest_initramfs_init"

do_rootfs[file-checksums] += "${@'%s:True' % d.getVar('NEST_ROOT_AUTHORIZED_KEYS') if d.getVar('NEST_ROOT_AUTHORIZED_KEYS') else ''}"

nest_root_authorized_keys() {
    [ -n "${NEST_ROOT_AUTHORIZED_KEYS}" ] || return 0
    install -d -m 0700 ${IMAGE_ROOTFS}${ROOT_HOME}/.ssh
    install -m 0600 ${NEST_ROOT_AUTHORIZED_KEYS} ${IMAGE_ROOTFS}${ROOT_HOME}/.ssh/authorized_keys
}
ROOTFS_POSTPROCESS_COMMAND += "nest_root_authorized_keys"

# Optional, from local.conf: NEST_WIFI_SSID (and NEST_WIFI_PSK, unless the
# network is open) writes /etc/wpa_supplicant-wlan0.conf, which nest-wifi
# uses to join that network at boot. The image stores the derived WPA-PSK
# rather than the passphrase, but that key still joins the network, so treat
# images built with it as private.
NEST_WIFI_SSID ?= ""
NEST_WIFI_PSK ?= ""

python nest_wifi_credentials() {
    import hashlib, os
    ssid = d.getVar('NEST_WIFI_SSID')
    if not ssid:
        return
    psk = d.getVar('NEST_WIFI_PSK')
    raw = ssid.encode()
    lines = ['ctrl_interface=/run/wpa_supplicant', '', 'network={',
             '\tssid=' + raw.hex()]
    if psk:
        if not 8 <= len(psk) <= 63:
            bb.fatal('NEST_WIFI_PSK must be 8-63 characters')
        key = hashlib.pbkdf2_hmac('sha1', psk.encode(), raw, 4096, 32)
        lines.append('\tpsk=' + key.hex())
    else:
        lines.append('\tkey_mgmt=NONE')
    lines += ['}', '']
    path = os.path.join(d.getVar('IMAGE_ROOTFS'), 'etc', 'wpa_supplicant-wlan0.conf')
    with open(os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600), 'w') as f:
        f.write('\n'.join(lines))
}
ROOTFS_POSTPROCESS_COMMAND += "nest_wifi_credentials"
