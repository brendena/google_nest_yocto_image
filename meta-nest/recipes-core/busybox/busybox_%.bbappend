FILESEXTRAPATHS:prepend := "${THISDIR}/files:"

# ntpd for nest-time; Poky's defconfig only has rdate.
SRC_URI += "file://ntpd.cfg"

# modprobe blacklists (nest-wifi on the mainline kernel).
SRC_URI += "file://modprobe.cfg"
