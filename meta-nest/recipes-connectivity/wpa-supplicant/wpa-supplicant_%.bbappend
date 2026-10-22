# OpenSSL 3 waits for /dev/random to become readable before generating
# anything on kernels without getrandom() (2.6.37), and nothing on this board
# feeds the entropy pool, so an OpenSSL-backed wpa_supplicant hangs before its
# first scan. The internal crypto takes randomness from /dev/urandom, as the
# stock wpa_supplicant 2.0 did. It has no elliptic curves, which only SAE
# (WPA3), OWE, DPP and EAP-pwd need; the wl127x cannot do WPA3 anyway.
PACKAGECONFIG:remove = "openssl"

do_configure:append() {
	echo 'CONFIG_TLS=internal' >>wpa_supplicant/.config
	# Bignum code bundled with wpa_supplicant (no external libtommath).
	echo 'CONFIG_INTERNAL_LIBTOMMATH=y' >>wpa_supplicant/.config
	echo 'CONFIG_INTERNAL_LIBTOMMATH_FAST=y' >>wpa_supplicant/.config
	sed -i -e 's/^\(CONFIG_DPP2\?=\)/#\1/' \
	       -e 's/^\(CONFIG_EAP_PWD=\)/#\1/' \
	       -e 's/^\(CONFIG_OWE=\)/#\1/' \
	       -e 's/^\(CONFIG_SAE=\)/#\1/' wpa_supplicant/.config
}
