#!/bin/bash
# Back up every NAND partition of a RAM-booted Nest over ssh (usb0). Read
# only: it runs nanddump and a few info commands, nothing that writes flash.
#
# Usage: nest-nand-backup.sh [out-dir] [host]
#
# Per partition (mtd1..mtd14) you get <mtdN>-<name>.bin: ECC-corrected data,
# bad blocks padded with 0xFF so offsets match the flash (restore with
# nandwrite). Each one is read twice, once streamed here and once hashed on
# the Nest, and the hashes must match. nand0-full-oob.bin is the whole chip
# with OOB (2048+64 bytes per page), bad blocks included as-is, for forensics.
set -euo pipefail

HOST="${2:-192.168.7.2}"
OUT="${1:-$(dirname "$0")/../backups/nand-$(date +%Y%m%d-%H%M%S)}"
SSH=(ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null
     -o LogLevel=ERROR "root@$HOST")

# Private: the u-boot env holds the unit's cloud credentials.
umask 077
mkdir -p "$OUT"
cd "$OUT"
echo "backing up to $(pwd)"

# Context for later: layout, chip ID/bad blocks from the boot log, u-boot env.
"${SSH[@]}" 'cat /proc/mtd' > proc-mtd.txt
"${SSH[@]}" 'mtdinfo -a' > mtdinfo.txt 2>&1 || true
"${SSH[@]}" 'dmesg' > dmesg.txt
"${SSH[@]}" 'cat /proc/cmdline; uname -a' > kernel.txt
"${SSH[@]}" 'fw_printenv' > fw_printenv.txt 2>&1 || true

: > SHA256SUMS
: > nanddump.log
tail -n +2 proc-mtd.txt | while read -r dev size erase name; do
    dev="${dev%:}"
    name="${name//\"/}"
    [ "$dev" = mtd0 ] && continue
    file="$dev-$name.bin"
    printf '%-6s %-14s ' "$dev" "$name"

    { echo "== $dev $name"; } >> nanddump.log
    "${SSH[@]}" "nanddump --bb=padbad /dev/$dev" > "$file" 2>> nanddump.log </dev/null
    here=$(sha256sum "$file" | cut -d' ' -f1)
    there=$("${SSH[@]}" "nanddump -q --bb=padbad /dev/$dev | sha256sum" </dev/null | cut -d' ' -f1)

    got=$(stat -c %s "$file")
    want=$((16#$size))
    if [ "$here" != "$there" ] || [ "$got" -ne "$want" ]; then
        echo "MISMATCH (size $got/$want, sha $here vs $there)"
        exit 1
    fi
    echo "$here  $file" >> SHA256SUMS
    echo "ok  $(numfmt --to=iec "$got")  $here"
done

printf '%-6s %-14s ' mtd0 "full+oob"
echo "== mtd0 full chip with OOB" >> nanddump.log
"${SSH[@]}" 'nanddump -o --bb=dumpbad /dev/mtd0' > nand0-full-oob.bin 2>> nanddump.log </dev/null
sha256sum nand0-full-oob.bin >> SHA256SUMS
echo "ok  $(numfmt --to=iec "$(stat -c %s nand0-full-oob.bin)")"

# u-boot env is a CRC + flags byte, then NUL-separated var=value strings.
# fw_printenv has no /etc/fw_env.config on our image, so decode it here.
for env in mtd4-env0 mtd5-env1; do
    tail -c +6 "$env.bin" | tr '\0' '\n' | sed '/^$/q' | sed '/^$/d' > "$env.txt"
done

echo
grep -i bad nanddump.log | sort | uniq -c || echo "no bad-block messages from nanddump"

# Name the default output dir after the unit (serial# from the u-boot env).
serial=$(sed -n 's/^serial#=//p' mtd4-env0.txt)
if [ -z "${1:-}" ] && [ -n "$serial" ]; then
    new="../nand-$serial-$(basename "$(pwd)" | sed 's/^nand-//')"
    mv "$(pwd)" "$new"
    cd "$new"
fi
echo "done: $(pwd)"
echo "note: the env dumps hold this unit's Nest cloud credentials; keep the backup private"
