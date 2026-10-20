# Run rcS with /dev/null as stdin/stdout/stderr. Booting from NAND, stock
# u-boot passes "console=" with no device, so the kernel has no console to
# give init; rc scripts then inherit unusable fds and those using set -e
# (dropbear's) die on their first echo. devtmpfs is mounted by the sysinit
# line before this one, so /dev/null exists by then.
do_install:append() {
    sed -i 's|^::sysinit:/etc/init.d/rcS$|null::sysinit:/etc/init.d/rcS|' ${D}${sysconfdir}/inittab
    grep -q '^null::sysinit:/etc/init.d/rcS$' ${D}${sysconfdir}/inittab || bbfatal "rcS line not found in inittab"
}
