#!/bin/bash
# Compare what a running Nest reads from NAND with a backup made by
# nest-nand-backup.sh. Read only: nanddump, hashes and info commands.
#
# Usage: nest-nand-verify.sh <backup-dir> [host]
#
# For each partition (mtd1..mtd14) the Nest hashes nanddump's ECC-corrected
# output (bad blocks padded, as in the backup) and counts the bitflips ECC
# corrected or failed on during that read (2.6.37 corrects without counting,
# so it always shows 0). A hash that differs from the backup is either a real change
# since the backup (env, boot1, scratch, stock's data/log) or a read
# problem: re-read those under the other kernel to tell which.
set -euo pipefail

BACKUP="${1:?backup dir from nest-nand-backup.sh}"
HOST="${2:-192.168.7.2}"
SSH=(ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null
     -o LogLevel=ERROR "root@$HOST")

echo "== kernel"
"${SSH[@]}" 'uname -r' </dev/null
echo "== NAND probe"
"${SSH[@]}" 'dmesg | grep -iE "nand|bch|bad block|mtd|jffs2|ecc"' </dev/null || true
echo "== partitions (flags 0x400 = writable)"
"${SSH[@]}" 'for m in /sys/class/mtd/mtd*[0-9]; do [ -e $m/name ] && echo "$(basename $m) $(cat $m/name) flags=$(cat $m/flags) bad=$(cat $m/bad_blocks 2>/dev/null) corrected=$(cat $m/corrected_bits 2>/dev/null) failed=$(cat $m/ecc_failures 2>/dev/null)"; done' </dev/null

echo "== per-partition hashes"
printf '%-6s %-14s %-8s %-6s %-5s %-4s %s\n' dev name result failed corr bad sha256
tail -n +2 "$BACKUP/proc-mtd.txt" | while read -r dev size erase name; do
    dev="${dev%:}"; name="${name//\"/}"
    [ "$dev" = mtd0 ] && continue
    want=$(awk -v f="$dev-$name.bin" '$2 == f { print $1 }' "$BACKUP/SHA256SUMS")
    out=$("${SSH[@]}" "nanddump --bb=padbad /dev/$dev 2>/tmp/nd.err | sha256sum | cut -d' ' -f1; cat /tmp/nd.err" </dev/null)
    got=$(echo "$out" | head -n 1)
    # nanddump's "ECC corrected:" header is the running total before this
    # read; the per-page lines are what this read hit.
    ecc_failed=$(echo "$out" | awk '/uncorrectable bitflip/ { n += $2 } END { print n + 0 }')
    ecc_corr=$(echo "$out" | awk '/corrected bitflip/ { n += $2 } END { print n + 0 }')
    bad=$(echo "$out" | sed -n 's/.*Number of bad blocks: *//p')
    [ "$got" = "$want" ] && result=same || result=CHANGED
    printf '%-6s %-14s %-8s %-6s %-5s %-4s %s\n' "$dev" "$name" "$result" "$ecc_failed" "$ecc_corr" "$bad" "$got"
done

echo "== mounts"
"${SSH[@]}" 'grep -E "mtdblock|jffs2" /proc/mounts; ls -la /media/system-config/ 2>&1 | head -n 20; sha256sum /media/system-config/wl12xx-nvs.bin 2>&1; ls -la /data/ 2>&1 | head -n 10' </dev/null
echo "== u-boot env (serial only)"
"${SSH[@]}" "fw_printenv -n 'serial#' 2>&1; fw_printenv -n bootcmd 2>&1" </dev/null
