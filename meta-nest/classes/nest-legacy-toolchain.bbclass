# Build a recipe with the arm-2008q3 toolchain instead of the Yocto cross compiler.
DEPENDS += "nest-legacy-toolchain-native"

NEST_LEGACY_TC = "${STAGING_DATADIR_NATIVE}/nest-legacy-toolchain"
NEST_LEGACY_PREFIX = "${NEST_LEGACY_TC}/bin/arm-none-linux-gnueabi-"

# Modern hardening/debug flags from the distro would break GCC 4.3.
SECURITY_CFLAGS = ""
SECURITY_LDFLAGS = ""
DEBUG_PREFIX_MAP = ""
TOOLCHAIN_OPTIONS = ""
