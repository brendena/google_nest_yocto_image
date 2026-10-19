# Yocto for Nest Learning Thermostat Gen 1 and Gen 2

Status: research plus an **untested** skeleton layer (`meta-nest/`). Nothing here has been built or run on hardware yet.

## What the hardware and existing firmware actually are

All of this comes from the NoLongerEvil repo (commit `fabbe03`) and the GTVHacker NestDFUAttack tree it builds from (commit `930b834`).

| | Gen 1 ("Diamond") | Gen 2 ("J49") |
|---|---|---|
| SoC | TI OMAP3 DM3730/AM3703-class Cortex-A8 (`CONFIG_OMAP3730` in u-boot `diamond.h`) | same |
| RAM | 64 MiB (`diamond.h`) | 64 MiB (`j49.h`) |
| NAND | 256 MiB SLC, 2 KiB pages, 128 KiB blocks | same |
| Display | Samsung LMS350DF03 (SPI-configured, DPI) | Tianma TM025ZDZ01 |
| x-loader config | `diamond-usb-loader_config` (plus NLE's USB-fallback patch) | `j49-usb-loader_config` |
| u-boot | one build, `diamond` config, for both generations | same |
| Kernel | one 2.6.37 build for both; `MACH_DIAMOND` (3745) / `MACH_J49` (4082), variant picked by the `nlmodel=` argument | same |

Other peripherals in the vendor kernel: TPS65921 PMIC, LM3530 backlight, SI1143 light/proximity, ADBS-A330 optical ring sensor, rotary encoder, TI wl1271 Wi-Fi on SDIO, EM357 Zigbee on a UART, MUSB USB gadget. The **backplate** (the HVAC relay board) is a separate MCU that the stock `nlclient` daemon talks to over `/dev/ttyO2`; the kernel only handles its reset GPIO.

**NAND layout** (from `board-diamond.c`, which is why mtd numbers matter):

```
mtd0 nand0 (whole chip)   mtd5 env1      mtd10 system-config (4 MiB, Wi-Fi calibration!)
mtd1 ipl  (x-loader, RO)  mtd6 boot0     mtd11 user-config
mtd2 spl0 (u-boot)        mtd7 root0     mtd12 data
mtd3 spl1                 mtd8 boot1     mtd13 log
mtd4 env0                 mtd9 root1     mtd14 scratch
```

boot0/boot1 are 8 MiB raw kernel slots, root0/root1 are 46 MiB JFFS2 root filesystems. Stock firmware is A/B.

## How NoLongerEvil gets code onto the device

1. Hold the display for 10-15 s while on USB. The OMAP boot ROM reboots and briefly enumerates as `0451:d00e`.
2. `omap_loader` pushes three files into RAM: x-loader (to SRAM 0x40200000), u-boot to 0x80100000, a uImage to 0x80A00000, then jumps to u-boot.
3. That u-boot's boot command is just `bootm 0x80a00000`, so the kernel boots from RAM with an embedded initramfs.
4. The initramfs's `rootme` script mounts the NAND root (`mtdblock7`, JFFS2), copies in dropbear, a new CA cert, the NLE API shim and config edits, then the device reboots into its **stock** kernel and bootloader.

So NoLongerEvil never replaces the kernel or bootloader in NAND; it patches the stock userland. This USB RAM-boot path is the safe way in for us too.

## The decision that shapes everything: which kernel

**Option A: vendor 2.6.37 kernel (what the skeleton does).** Every driver above already works. The cost is the toolchain and userland:
- The kernel, u-boot 2012.10 and x-loader were built with CodeSourcery arm-2008q3 (GCC 4.3). The skeleton builds those three with that toolchain via a native recipe and builds everything else with Yocto's compiler. The build host needs 32-bit x86 libs for it.
- Modern glibc won't run on kernels older than 3.2, so the distro uses **musl**. musl targets 2.6.39+ officially, so expect a few rough edges on 2.6.37 (inferred, not tested).
- No systemd or eudev: busybox init + mdev.

**Option B: mainline kernel.** Modern userspace and glibc, but OMAP3 in mainline is device-tree only and there is no Nest DTS. It needs a DTS for the board, two panel drivers, SI1143 and ADBS-A330 drivers ported, wl1271 moved to `wlcore` with firmware from linux-firmware, NAND ECC set to match the stock layout, and the TPS65921 power scripts. That's weeks of driver work. Worth doing later, once Option A boots.

Recommendation: start with A to get a working image, then treat B as a separate project.

## Gaps

1. **Thermostat function.** No open driver for the backplate protocol exists in these repos. Without it the image boots and has Wi-Fi and a screen, but can't switch the HVAC. Options: run the stock `nlclient` from the original root filesystem in a chroot (it's glibc 2.11 soft-float, so it needs its own libs), or reverse-engineer the serial protocol. Wiring mistakes here can damage HVAC equipment, so test with the backplate disconnected first.
2. **Sources.** x-loader comes from Nest's GPL mirror (`nest-open-source.googlesource.com`, firmware 5.9.4). I couldn't reach it or the toolchain mirror from here, so that recipe has an unpinned SRCREV and placeholder checksums. NestDFUAttack is ~2 GB because it vendors a toolchain, so mirror `Dev/linux` and `Dev/u-boot` into their own repos.
3. **Wi-Fi.** Stock uses TI's out-of-tree `wilink.ko` plus a per-unit calibration file (`wl1271-nvs.bin`) on the system-config partition. The skeleton tries the in-tree `wl1271` driver first and links the calibration file read-only. That partition must never be erased.
4. **Persistent install flow.** You need to read the stock u-boot environment off the device (`fw_printenv`, from the RAM-booted image) to confirm how it chooses between boot0/root0 and boot1/root1 before writing a slot.
5. **Size.** 64 MiB RAM total. The RAM-boot initramfs is capped at 20 MiB unpacked and the NAND rootfs at 45 MiB.
6. **UI.** No graphics stack is planned; framebuffer only (`/dev/fb0`). LVGL or a small Qt/DirectFB app would be the next step.

## Phased plan

**Phase 0: build host.** Poky scarthgap (5.0 LTS) + `meta-nest`. `MACHINE=nest-gen1` or `nest-gen2`, `DISTRO=nest-tiny`. Fill in the toolchain checksum and x-loader SRCREV on the first fetch.

**Phase 1: kernel and bootloaders build.** `bitbake virtual/kernel u-boot-nest x-loader-nest`. Expect fixes to the kernel class running against a 2.6.37 tree (host-tool warnings, flag mismatches). Compare output against NLE's `uImage` and `x-load-gen*.bin`.

**Phase 2: RAM boot (no NAND writes).** `bitbake nest-image-initramfs`, then `scripts/nest-usb-boot.sh gen2 tmp/deploy/images/nest-gen2`. Success means a serial console on ttyO0 (115200) or dropbear over USB gadget/Wi-Fi. A power cycle returns the thermostat to stock.

**Phase 3: bring-up from the RAM image.** Back up every mtd partition (`nanddump`) off the device first. Then read the u-boot env, bring up Wi-Fi with the calibration file, the display and backlight, the ring and button, and the sensors.

**Phase 4: persistent install (touches NAND, needs explicit go-ahead).** Write the plain `uImage` to the inactive boot slot and `nest-image-base.jffs2` to the matching root slot, leaving stock in the other slot as a fallback. Then switch slots with `fw_setenv`. Bootloaders in NAND stay untouched.

**Phase 5: thermostat logic** (backplate) and UI.

## What's in `meta-nest/`

- `conf/machine/nest-gen1.conf`, `nest-gen2.conf`, `include/nest-common.inc`: cortexa8 hard-float tune, uImage at 0x80008000, ttyO0 console, JFFS2 geometry, initramfs bundling.
- `conf/distro/nest-tiny.conf`: musl, busybox init + mdev.
- `recipes-devtools/nest-legacy-toolchain`, `classes/nest-legacy-toolchain.bbclass`: GCC 4.3 for the three legacy components only.
- `recipes-kernel/linux/linux-nest_2.6.37.bb`: NestDFUAttack kernel, `gtvhacker_defconfig`, the Perl fix, `-j1`.
- `recipes-bsp/u-boot/u-boot-nest`, `recipes-bsp/x-loader/x-loader-nest`: the RAM-boot bootloaders (deployed, not installed to NAND).
- `recipes-bsp/nest-hw`: mounts system-config read-only and links the Wi-Fi calibration.
- `recipes-core/images/nest-image-initramfs.bb` (RAM boot) and `nest-image-base.bb` (NAND root slot).
- `../scripts/nest-usb-boot.sh`: wraps `omap_loader` with NLE's load addresses.
