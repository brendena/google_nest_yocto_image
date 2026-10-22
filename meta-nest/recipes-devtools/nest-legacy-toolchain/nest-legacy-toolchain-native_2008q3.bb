SUMMARY = "CodeSourcery arm-2008q3 toolchain for Nest's vendor kernel, u-boot and x-loader"
DESCRIPTION = "The 2.6.37 kernel, u-boot 2012.10 and x-loader were developed with \
this GCC 4.3 toolchain and do not build cleanly with a modern compiler. It is used \
only for those three recipes; all userspace is built by the normal Yocto toolchain. \
The binaries are 32-bit x86, so the build host needs i386 libc (e.g. libc6:i386)."
# Prebuilt binary toolchain used at build time only; nothing from it ships in the image.
LICENSE = "CLOSED"

inherit native

SRC_URI = "https://files.embeddedts.com/ftp/ts-socket-macrocontrollers/ts-4200-linux/cross-toolchains/arm-2008q3-72-arm-none-linux-gnueabi-i686-pc-linux-gnu.tar.bz2;subdir=tc"
SRC_URI[sha256sum] = "d09f1580a9179a3c8346bde44d6c7d828937d7afcab0ec41207f24e65aa71dca"

S = "${UNPACKDIR}/tc/arm-2008q3"

INHIBIT_SYSROOT_STRIP = "1"
# uninative points every dynamic native executable at its 64-bit loader, which
# breaks these 32-bit binaries; they must keep the host's /lib/ld-linux.so.2.
# The function is overridden rather than removed from SSTATEPOSTUNPACKFUNCS:
# uninative appends it at ConfigParsed, and a :remove on top gave the sstate
# tasks different signatures when bitbake re-parsed the recipe.
python uninative_changeinterp () {
    return
}
INHIBIT_DEFAULT_DEPS = "1"

do_configure[noexec] = "1"
do_compile[noexec] = "1"

do_install() {
    install -d ${D}${datadir}/nest-legacy-toolchain
    cp -a ${S}/. ${D}${datadir}/nest-legacy-toolchain/
}

SYSROOT_DIRS_NATIVE += "${datadir}/nest-legacy-toolchain"
