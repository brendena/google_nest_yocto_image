# Booting this image from NAND

Set up 2026-10-20 on unit 02AA01AC22140223. The Nest boots this image from
NAND on power-up, with stock firmware kept intact as the fallback.

## How it works

Stock u-boot (in `spl0`/`spl1`) just runs `bootcmd` from its environment
(`env0`/`env1`, redundant copies). It has no boot counter or slot logic of its
own. Its two boot commands are:

| Command | Kernel from | `root=` |
|---|---|---|
| `nandboot0` | `boot0` (mtd6) | `/dev/mtdblock7` (root0, stock) |
| `nandboot1` | `boot1` (mtd8) | `/dev/mtdblock9` (root1) |

`boot1` held a second copy of the stock kernel (identical to `boot0`). It now
holds this image's `uImage-initramfs`. The kernel runs its bundled initramfs,
so `root=` is ignored and **root1 is untouched**, as are `boot0` and `root0`.

`bootcmd` decides which slot is tried first:

| Mode | `bootcmd` |
|---|---|
| yocto | `run nandboot1 \|\| run nandboot0 \|\| run mmcboot \|\| reset` |
| stock | `run nandboot0 \|\| run nandboot1 \|\| run mmcboot \|\| reset` (original) |

Booting from NAND, stock u-boot rewrites the command line to
`root=… rootfstype=jffs2 console= nlmodel=Display-2.8 brightness=48 panic=1`.
The blank `console=` means the kernel has no console, so the
`busybox-inittab` bbappend runs `rcS` with `/dev/null` as stdio (otherwise
dropbear's init script dies on its first `echo`). `panic=1` means a kernel
panic reboots after one second, straight back into the same image.

## Commands (on the Nest)

```
nest-boot               # which image boots by default
nest-boot stock         # boot stock first (this image stays in boot1)
nest-boot yocto         # boot this image first
nest-boot flash FILE    # write a uImage-initramfs to boot1, verified by read-back
```

`nest-boot` uses `fw_setenv`/`fw_printenv` with `/etc/fw_env.config`, which
matches stock's. Each change writes the inactive environment copy with a higher
flag, so the previous `bootcmd` stays in the other copy until the next change.

## Updating to a new build

From the PC, over USB (192.168.7.2) or Wi-Fi:

```
IMG=build/tmp/deploy/images/nest-gen2/uImage-initramfs-nest-gen2.bin
ssh root@192.168.7.2 'cat > /tmp/uImage' < $IMG
ssh root@192.168.7.2 'nest-boot flash /tmp/uImage && reboot'
```

## Recovery

The OMAP boot ROM's USB download runs before anything in NAND, so a RAM boot
always works:

```
bash scripts/nest-usb-boot.sh gen2 build/tmp/deploy/images/nest-gen2
```

- **Normal case:** hold the display to reboot, as for the jailbreak.
- **Boot loop** (for example a bad image in `boot1` panicking with `panic=1`):
  the boot ROM enumerates as `0451:d00e` for a moment on every cycle, so just
  run the loader and it catches one. No button needed.

Then, on the RAM-booted system, `nest-boot stock` (or flash a fixed image and
`nest-boot yocto`).

Going back to stock from stock itself isn't possible: stock firmware doesn't
have `nest-boot`. Use a RAM boot as above.

Full NAND backups: `backups/nand-02AA01AC22140223-20261020-062914`
(`scripts/nest-nand-backup.sh`).

## Things to know

- With `bootcmd` on yocto, a Nest mounted on its wall base runs this image,
  which doesn't drive the backplate, so **heating and cooling are not
  controlled**. Switch to stock (`nest-boot stock`) before putting it back in
  service.
- A shell-script `/init` that redirected stdio itself made the NAND boot panic
  (reason unknown, no console to see it). `/init` stays a symlink to busybox
  init.
- Stock's own software update would probably overwrite `boot1`/`root1` (the
  inactive slot) and reset `bootcmd`.
