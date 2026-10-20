#!/bin/bash
# Pull Nest's stock Wi-Fi stack out of a NAND backup made by
# nest-nand-backup.sh, for the nest-wifi recipe: the compat-wireless modules
# (compat, cfg80211, mac80211, wl12xx, wl12xx_sdio) and TI's wl127x fw-4
# firmware from the root0 JFFS2. Nothing is redistributed by the layer; the
# files land in build/stock-wifi (gitignored with the rest of build/).
#
# Usage: nest-extract-stock-wifi.sh <backup-dir> [out-dir]
#
# The modules only load into a kernel built from the matching stock config
# (linux-nest uses nest-stock-2.6.37.config for exactly this reason).
set -euo pipefail

TOP="$(cd "$(dirname "$0")/.." && pwd)"
BACKUP="${1:?path to a backups/nand-* directory}"
OUT="${2:-$TOP/build/stock-wifi}"
ROOT0="$BACKUP/mtd7-root0.bin"
[ -f "$ROOT0" ] || { echo "missing $ROOT0" >&2; exit 1; }

# jefferson extracts JFFS2 images; keep it in its own venv under build/.
VENV="$TOP/build/jefferson-venv"
if [ ! -x "$VENV/bin/jefferson" ]; then
    python3 -m venv "$VENV"
    "$VENV/bin/pip" install -q jefferson
fi

TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT
echo "extracting $ROOT0 (takes a minute)"
"$VENV/bin/jefferson" -f -d "$TMP/root0" "$ROOT0" > "$TMP/jefferson.log" 2>&1
ROOT="$TMP/root0"
[ -d "$ROOT/lib" ] || ROOT="$(dirname "$(find "$TMP/root0" -maxdepth 2 -type d -name lib | head -n1)")"

rm -rf "$OUT"
mkdir -p "$OUT/firmware"
cp -R "$ROOT/lib/modules/2.6.37/updates" "$OUT/modules"
# sr = single role (station), mr = multi role; plt is factory calibration
# mode, which this image never runs.
cp "$ROOT/lib/firmware/ti-connectivity/wl127x-fw-4-sr.bin" \
   "$ROOT/lib/firmware/ti-connectivity/wl127x-fw-4-mr.bin" "$OUT/firmware/"
cp "$ROOT/etc/modprobe.d/wl12xx.conf" "$OUT/"

cd "$OUT"
find . -type f | sort | xargs sha256sum > SHA256SUMS
for ko in $(find modules -name '*.ko' | sort); do
    printf '%-45s %s\n' "$ko" "$(strings "$ko" | grep -m1 '^vermagic=')"
done
echo "done: $OUT"
