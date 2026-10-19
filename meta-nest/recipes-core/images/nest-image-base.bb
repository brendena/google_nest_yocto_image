SUMMARY = "JFFS2 root filesystem for a Nest NAND root slot (root0 or root1)"
LICENSE = "MIT"

IMAGE_INSTALL = "packagegroup-core-boot packagegroup-nest-base"
IMAGE_FEATURES += "ssh-server-dropbear"

# root0/root1 are 46 MiB each.
IMAGE_ROOTFS_MAXSIZE = "45056"

inherit core-image
