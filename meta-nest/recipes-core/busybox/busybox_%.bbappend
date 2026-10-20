FILESEXTRAPATHS:prepend := "${THISDIR}/files:"

# ntpd for nest-time; Poky's defconfig only has rdate.
SRC_URI += "file://ntpd.cfg"
