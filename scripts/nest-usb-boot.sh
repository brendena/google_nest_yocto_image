#!/usr/bin/env bash
# RAM-boot a Yocto build on a Nest Gen 1/2 over USB. Nothing is written to
# flash; power-cycling the thermostat returns it to its installed firmware.
#
# Usage: nest-usb-boot.sh gen1|gen2 <deploy-dir> [loader binary]
#
# The default loader is tools/nest-loader (Rust; build it with
# `cargo build --release` there). It follows NoLongerEvil's USB code, which
# works on hosts where tools/omap_loader fails on the first stage. Passing
# omap_loader as the third argument still works: the flags are the same.
#
# Then plug the Nest into USB and hold the display down for 10-15 s until it
# reboots; the OMAP boot ROM briefly enumerates as 0451:d00e and the loader
# catches it. Load addresses match NoLongerEvil's installer (usb-handler.js).
set -euo pipefail

GEN="${1:?gen1 or gen2}"
DEPLOY="${2:?path to tmp/deploy/images/nest-<gen>}"
LOADER="${3:-$(dirname "$0")/../tools/nest-loader/target/release/nest-loader}"

XLOAD="$DEPLOY/x-load-$GEN.bin"
UBOOT="$DEPLOY/u-boot.bin"
KERNEL="$(ls -1 "$DEPLOY"/uImage-initramfs-*.bin 2>/dev/null | head -n1 || true)"

for f in "$XLOAD" "$UBOOT" "$KERNEL"; do
    [ -n "$f" ] && [ -f "$f" ] || { echo "missing: ${f:-uImage-initramfs-*.bin}" >&2; exit 1; }
done

# u-boot runs "bootm 0x80a00000"; the next free slot NoLongerEvil uses is
# 0x81000000, so the kernel+initramfs uImage must stay under 6 MiB unless
# you move things around.
size=$(stat -c %s "$KERNEL" 2>/dev/null || stat -f %z "$KERNEL")
if [ "$size" -gt $((6 * 1024 * 1024)) ]; then
    echo "warning: $KERNEL is $size bytes (> 6 MiB); fine on its own, but nothing else can be loaded at 0x81000000" >&2
fi

command -v "$LOADER" >/dev/null || { echo "missing loader: $LOADER (cargo build --release in tools/nest-loader)" >&2; exit 1; }

# Address follows its file; the first file always goes to the 0x40200000
# SRAM base. No sudo: the 0451 udev rule makes the device world-writable.
exec "$LOADER" \
    -f "$XLOAD" \
    -f "$UBOOT"  -a 0x80100000 \
    -f "$KERNEL" -a 0x80A00000 \
    -j 0x80100000 -v
