# Porting the Nest Gen 2 to a mainline kernel

Plan and pre-checks, 2026-10-20. Today the image runs Nest's 2.6.37 kernel
(Nest GPL release for firmware 6.0; even Nest's last release, 6.4, is still
2.6.37 with only `crypto/` changed). Mainline is at 7.x.

## Why

Most workarounds in this layer exist because the kernel is from 2011:

- no `getrandom()` (3.17+), so OpenSSL 3 hung wpa_supplicant and we had to use
  its internal crypto;
- a 2012 compat-wireless stack that modern wpa_supplicant's nl80211 rejects
  (falls back to wext);
- a GCC 4.3 legacy toolchain for the kernel;
- stock binary Wi-Fi modules taken from the NAND backup.

## Binary pieces: can mainline still use them?

| Piece | Status | Detail |
|---|---|---|
| Wi-Fi firmware | **OK, replaced** | Mainline wl12xx asks for `ti-connectivity/wl127x-fw-5-sr.bin` / `-mr` / `-plt` and needs ≥ 6.3.10.x.133 (single role). linux-firmware ships `wl127x-fw-5-sr.bin` = **6.3.10.0.142**. Stock's `fw-4` files (Nest build, not byte-identical to linux-firmware's fw-4 = 6.3.5.0.98) are no longer needed, and neither are the stock modules. |
| Wi-Fi calibration (NVS) | **OK, needs a rename** | Unit-specific `/media/system-config/wl12xx-nvs.bin`, 912 bytes. Mainline's `struct wl1271_nvs_file` is unchanged: `WL12XX_NVS_FEM_MODULE_COUNT` = 2, so 912 bytes (same field layout as 2.6.37). Mainline requests **`ti-connectivity/wl127x-nvs.bin`**. **Trap:** linux-firmware ships a generic `wl127x-nvs.bin` under that exact name. Don't install it; link the name to the unit's file. |
| NAND ECC | **OK for reads, with a patch** | Nest uses TI 2.6.37's `OMAP_ECC_BCH4_CODE_HW`: four 7-byte codes together at OOB 36..63, each the 52-bit BCH remainder right-aligned. Mainline's BCH4 (hardware syndrome, lib/bch correction) has the same remainder left-aligned, XORed with `bch4_polynomial`, at OOB 2+8i. `0001-mtd-rawnand-omap2-read-and-write-TI-2.6.37-legacy-BCH4.patch` adds a `nest,legacy-bch4` DT flag that keeps the old layout and converts codes. Verified in phase 2. Writes not tested yet. |
| Bootloaders | OK | x-loader and u-boot are built from source. Stock u-boot 2012.10 passes ATAGs, so the kernel needs `ARM_APPENDED_DTB` + `ARM_ATAG_DTB_COMPAT` (DT appended to zImage, wrapped as a uImage). Both RAM boot and `nandboot1` stay as they are. |
| Backplate MCU firmware | Not touched | Lives on the MCU; we only talk serial. |
| Other blobs | None | No DSP/SGX use. Panel, ring sensor, backlight, PMIC and piezo need no firmware. |

## Hardware and drivers

| Part | Mainline | Work |
|---|---|---|
| SoC DM3730 (OMAP3630) | `omap36xx.dtsi` | New `j49` board DT |
| PMIC TPS65921 (TWL4030 family) | `twl4030` core, power button, MADC (IIO), USB PHY | Check TPS65921-specific DT/regulator support |
| USB OTG (MUSB) | `musb` + configfs gadget | ACM + ECM via configfs replaces Nest's "dynamic" gadget |
| NAND Micron 256 MiB 16-bit | `omap2` NAND + GPMC | BCH4 settings, 15 partitions in DT (see gate above) |
| Wi-Fi wl1271 on MMC2/SDIO | `wlcore`/`wl12xx` | DT node, 26 MHz ref clock, IRQ GPIO, vmmc2 |
| Display Tianma TM025ZDZ01, DPI + SPI init | omapdrm + DPI | **Port panel driver** (SPI init sequence) from Nest source; `/dev/fb0` via fbdev emulation |
| Backlight LM3530 (I²C3 0x36) | `leds-lm3530` (LED class) | Wire as backlight (`led-backlight`) or drive the LED directly |
| Ring ADBS-A330 (I²C2 0x57) | none | **New input driver**, port from Nest source |
| Display press | `twl4030-pwrbutton` | DT only |
| Piezo | `pwm-beeper` + OMAP dmtimer PWM | DT only |
| Battery voltage | `twl4030-madc` IIO channel 0 | `nest-status` reads IIO instead of hwmon (×3 divider stays) |
| Backplate UART3 (`ttyO2` today) | `8250_omap` (`ttyS2`) | Device name changes |

## Debugging without a console

So far all console access has been over USB (`ttyGS0`). If the board's
hardware UART (`ttyO0`) can be reached through test pads with a 1.8 V
adapter, early boot messages become visible and everything below gets easier.
Without it, a failed boot is invisible until USB gadget comes up, and stock
u-boot blanks `console=` anyway when booting from NAND. Plan:

1. **Bring up USB gadget (ACM + ECM) first**, built in, so a booting kernel
   looks like today's image (serial on `ttyACM0`, ssh on 192.168.7.2).
2. **ramoops** in a reserved RAM region (1 MiB at `0x83800000`): a panicking
   mainline kernel leaves its log in RAM. After a warm reset, RAM-boot the
   known-good 2.6.37 image and read the region through `/dev/mem`. The region
   avoids the RAM-boot loads (below `0x81100000`) and the top ~2 MiB, where
   u-boot relocates itself on every boot. The 2.6.37 kernel must not allocate
   over it before it is read: boot it with `mem=56M` for that.
3. Always test by **RAM boot** first (DFU loader). `boot1`/`bootcmd` stay on
   the working 2.6.37 image until mainline is solid.

## Phases

0. **Recipe and toolchain.** `linux-nest-mainline` built from a chosen
   stable/LTS release with the normal Yocto GCC (no legacy toolchain), a small
   config (`omap2plus_defconfig` trimmed), DT appended, uImage. Size budget:
   kernel + initramfs must fit `boot1` (8 MiB) and the RAM-boot load window.
   *Done:* `MACHINE=nest-gen2-mainline bitbake virtual/kernel` builds Linux
   6.18.57 (`linux-nest-mainline`), `omap3-nest-j49.dtb` and
   `uImage-initramfs-nest-gen2-mainline.bin` (6.6 MiB). `MODULES` stays on
   so omap2plus's `=m` drivers are not forced in (with it off the image was
   8.7 MiB); `do_configure` fails if any fragment option doesn't stick.
1. **Boot to userspace over USB.** DT with SoC, RAM, PMIC, MUSB; configfs ACM +
   ECM; ramoops. Success = `ssh root@192.168.7.2` on mainline.
   *Done:* RAM-booted 6.18.57 enumerates as 2464:0002 with the old MACs
   (host side `enx024e45535401`, `ttyACM0`), ssh is up ~21 s after boot.
   `nest-usb-gadget` (installed by `nest-usb-net` on `nest-mainline`) builds
   the configfs gadget; the USB serial number comes from u-boot's `serial#`
   and stays empty until NAND is readable (phase 2). Fixes found on the way:
   - The 32 KiHz clocksource starved the CRNG (ready at 234 s, dropbear's key
     generation blocked boot); system timers now run on sys_ck, ready at
     ~9 s. Costs idle power; revisit with power management.
   - `vdac`, `vmmc2` and `vsim` are disabled in the DT: stock never set them,
     mainline would have applied twl4030.dtsi's voltages.
   - A soft `reboot` reaches the boot ROM's USB window only sometimes (one of
     two tries); holding the display for a hardware reset is the reliable
     way. The loader gives up after 60 s, so run it in a retry loop.

   Open: the CPU runs at ~300 MHz because cpufreq has no `cpu0` supply
   (`cpu0-supply = <&vcc>` would enable DVFS, i.e. VDD1 voltage changes).
2. **NAND read-only (gate).** BCH4 config; read every partition and compare
   against `backups/nand-02AA01AC22140223-20261020-062914`; mount system-config
   and scratch read-only. No writes until clean.
   *Passed* (2026-10-20, `scripts/nest-nand-verify.sh`). All 15 partitions
   are `read-only` in the DT (kernel refuses write/erase/markbad), no on-flash
   BBT. Results:
   - Offline first: on the full raw dump, every written sector's legacy code,
     converted, equals lib/bch's BCH(13,4) code of its data.
   - On hardware, mainline and 2.6.37 read all 14 partitions (mtd1..mtd14)
     byte-for-byte identically; 0 ECC failures; the one bad block (in root1)
     matches. Partitions that differ from the backup changed since then
     (env, boot1, scratch, and stock's root0/user-config/data/log).
   - Mainline corrects ~920 single bitflips per full read (root0 455, root1
     416, boot0 39). 2.6.37 corrects the same ones without counting: raw vs
     corrected root0 differs in 449 bits, at most 2 per 512-byte sector
     (BCH4 corrects 4). The chip is ageing where it is read most.
   - system-config and scratch mount read-only; scratch shows the same JFFS2
     CRC notices (0x023d07c0, 0x04477ff8) under both kernels: old damage.
   - Gotcha: Nest's mux table gives `gpmc_d0..d15` no input enable. Applied
     as-is, NAND reads return 0 (READ ID all zeros, probe fails with -110);
     `gen-j49-pinmux.py` now adds it.
   - `nest-data` mounts scratch read-only when the kernel has mtd14
     read-only, so `/data` and the saved dropbear key still work.
3. **Wi-Fi.** wl12xx + linux-firmware fw-5 + NVS link; wpa_supplicant on
   nl80211 with OpenSSL (getrandom exists).
   *Done* (2026-10-21, RAM boot): wl1271 on MMC2 (`vwl1271` fixed regulator
   on gpio103, 70 ms; IRQ gpio102 level-high; 26 MHz XTAL), fw-5
   6.3.10.0.142 boots with the unit's NVS (MAC 18:b4:30:...), `nest-wifi`
   joins WPA2 over nl80211 at ~35 s, DHCP, internet and ssh over Wi-Fi work.
   wpa_supplicant stays on its internal TLS. Fixes found on the way:
   - Out of memory at 2 s (`Kernel panic - not syncing: write error`, read
     back from ramoops): kernel.bbclass links the initramfs in uncompressed
     (10.7 MB) and omap2plus reserves 16 MB CMA. Now XZ
     (`KERNEL_EXTRA_ARGS`) and 4 MB CMA; ~20 MB available after boot.
   - `mmc1: Failed to initialize a non-removable card`: MMC2 clocks from
     the absent `mmc2_clkin` unless DEVCONF1.MMCSDIO2ADPCLKISEL is set;
     mainline only sets it per board (patch 0003, `nest,j49`).
   - Mainline's SDIO glue ignores `clock-xtal` (patch 0002).
   - PTK install failed with -ENOENT after the 4-way handshake: mac80211
     needs `ccm(aes)`, and CCM/CTR as modules never reached the image;
     now built in.
   - The pinmux is now generated from the stock kernel's live pad state
     (`j49-stock-pads.txt`, read with `tools/gpmcprobe`), not its table.

   - The first authentication after every firmware boot failed: all three
     tries came back "failures 10 ... status 0x3" (never acked); the next
     attempt, the second station role start, always worked. Not timing (25 s
     after boot still failed) and not the tx power command sent before the
     role start (left out: still failed). Starting and stopping one station
     role first fixes it: patch 0008 (WLCORE_QUIRK_STA_ROLE_WARMUP, wl127x
     PG20). Boot, 3 fresh firmware boots and a reconnect: one auth frame
     each, no timeouts. Traced with `wlcore debug_level` (0x3860 =
     event, tx, mac80211, cmd, acx).
   - What is left of the join time is scanning: ~2.7 s from firmware boot to
     auth at boot; when wpa_supplicant starts right after the firmware it
     sometimes scans twice (~5.5 s apart) before joining.
   The uImage is 7.77 MiB, ~240 KiB short of `boot1`'s 8 MiB (phase 7).
4. **Display.** omapdrm, DPI, ported Tianma panel driver, LM3530 backlight;
   `nest-status` on `/dev/fb0`.
   *Done* (2026-10-21, RAM boot): omapdrm DPI (24 lines, VPLL2 as
   `vdds_dsi`) to the Tianma TM025ZDZ01, fbdev emulation gives `/dev/fb0`
   320x320 XRGB8888, and `nest-status` draws upright with correct colours.
   - Panel (patch 0004, `tianma,tm025zdz01`): Samsung S6D05A1 on McSPI1
     CS0, mode 3, 9-bit words (MIPI DBI type C1), 10 MHz; reset gpio109
     active low; VCI = VAUX2 2.8 V (TWL4030 table, as stock registered the
     PMIC as "twl4030"). The init bytes were generated by compiling stock's
     own macros and power-on function on the host, so they match stock
     exactly; stock's timings (7.18 MHz, 320x320, 60 Hz), syncs and DE
     active low, data on the falling edge. Everything runs from the panel's
     enable, after the pixel clock starts, as stock did. Reads ID 68 45 01.
   - HSYNC/VSYNC must change on the rising edge, opposite the data (stock's
     DISPC_POL_FREQ 0x0000f000, ONOFF = 0; mainline now 0x0003f000 via
     DRM_BUS_FLAG_SYNC_DRIVE_POSEDGE). With them on the falling edge too,
     the panel took its first frame and then kept showing it from GRAM, even
     across a reset: the screen looked right but never updated. Found by
     diffing DISPC/DSS/clock registers between the two kernels on the
     board (`/dev/mem`); everything else matched.
   - Backlight (patch 0005): LM3530 on I2C3 0x36 probed from DT, stock's
     settings (29 mA, exponential, 2 s ramps, max 120), HWEN gpio177 as its
     `vin` fixed regulator (3 ms), under `led-backlight`:
     `/sys/class/backlight/backlight`, which nest-status finds unchanged.
   - Blank/unblank and backlight 0/on both cycle the supplies and re-init.

   Open: the uImage is 8.03 MiB, over `boot1`'s 8 MiB; trim omap2plus
   (~9 MB of kernel code) before phase 7. nest-status gets Wi-Fi details
   through wireless extensions (kernel warns; fine on wl12xx).
5. **Inputs and sound.** Power button, ported ADBS-A330 driver, pwm-beeper.
   `nest-status` keeps its own 16-byte `input_event`: 32-bit ARM kernels
   still send 32-bit seconds, while musl's `time_t` is 64-bit.
   *Done* (2026-10-21, RAM boot): ring, display press and piezo drive
   `nest-status` unchanged (same input names). evdev and the drivers had
   been `=m` in omap2plus, so mainline had no input devices at all.
   - Ring (patch 0006, `avago,adbs-a330`): sensor reads as ADBS-A350 rev
     00 on I2C2 0x57; MOTION# gpio108 level-low (threaded, oneshot; stock
     passed IORESOURCE_IRQ_LOWEDGE, which is IRQF_TRIGGER_LOW), reset
     gpio110, shutdown gpio101, Y axis not inverted as stock on J49.
     Clockwise is negative as before (one test turn: -2127 / +2305).
   - Display press: `twl4030_pwrbutton`, KEY_POWER.
   - Piezo: `pwm-beeper` on GPT11's PWM (`gpmc_ncs6`), sys_ck, with the
     driver enable (gpio58, active low) as its `amp-supply`.

   Open: ring reports arrive every 33-40 ms (stock: 15.6 ms; the 16 ms
   delay rounds up to 2 jiffies at HZ=100 and starts at each motion IRQ).
   Once nest-status started without finding `pwm-beeper` (the node existed;
   not seen again, cause unknown). The init script's `restart` races (start
   runs before the old process exits).
6. **Battery and /data.** MADC via IIO; mount scratch read-write once phase 2
   has passed.
   *Done* (2026-10-21, NAND boot):
   - Battery: `twl4030-madc` as IIO (`IIO`, `TWL4030_MADC` built in).
     `in_voltage0_input` is the same millivolts stock's hwmon
     `in0_battery_type` gave (x3 for the divider: 3.93-3.95 V on USB),
     `in_voltage8_input` is VBUS. nest-status reads stock's file or, failing
     that, the IIO device; its pages show the battery again.
   - NAND writes checked before anything went writable, on 16 erased blocks
     at the end of root1 (880-895, a temporary `wtest` partition): a 128 KiB
     random pattern written by mainline is byte-for-byte (data and all OOB,
     i.e. the legacy BCH4 codes) what 2.6.37 wrote for the same data, both
     read back through ECC with 0 failures/0 corrections, mainline's JFFS2
     cleanmarker OOB (`ffff 8519032008000000 ff..`) equals stock JFFS2's in
     scratch, and a JFFS2 write/remount/verify round trip passed. root1 was
     then compared bit-for-bit with the backup: only bit-flip noise apart
     from the test blocks.
   - Now writable: env0/env1 (`fw_setenv`, `nest-boot stock|yocto` work from
     mainline), boot1 (mainline reflashes itself with `nest-boot flash`) and
     scratch (`/data` mounted rw, survives reboots). Stock's partitions stay
     read-only.
   - Do not run mtd-utils 2.x `flash_erase -j` on the 2.6.37 kernel: without
     the MEMWRITE ioctl libmtd falls back to MEMWRITEOOB, overflows its
     cleanmarker buffer and writes the cleanmarker at OOB 0..7, over the
     bad-block marker. That happened once here: root1 block 882 (0x6E40000)
     now reads as bad to every kernel and u-boot. Unused area; clearing it
     needs a raw erase (both kernels refuse to erase a bad block).
   - `nest-boot flash` ran mainline out of memory (rootfs + image + a second
     read-back copy in RAM, plus an 8 MB watermark boost): it now verifies by
     streaming, and the DT command line sets
     `sysctl.vm.watermark_boost_factor=0`.
   - The "reboot hang" (2026-10-21) was not a hang. After a mainline RAM
     (USB) boot, a warm reboot did restart and boot mainline from NAND
     (Wi-Fi, display, ssh over Wi-Fi all fine), but USB never came up:
     `musb VBUS_ERROR in b_idle (80, <SessEnd)` when the gadget connected,
     MUSB then in forced standby. A warm reset does not reset the TPS65921,
     and its PHY was left powered with the ULPI side stuck: the TWL showed
     VBUS (STS_HW_CONDITIONS, USB_INT_STS) while MUSB read DEVCTL 0x80.
     Found by diffing TWL/OTG/MUSB registers good vs. bad (scratch tools
     twldump, memrd); toggling PHY_PWR_CTRL.PHYPWD recovered it live.
     Patch 0007 power cycles the PHY at probe when it is found powered up;
     RAM boot + reboot now comes back with USB. NAND-boot reboots were never
     affected (50/50 before the fix).
7. **NAND boot.** `nest-boot flash` the mainline image into `boot1` once all
   of the above work from RAM.
   *Done* (2026-10-21): mainline is in `boot1` and boots by default
   (`bootcmd` = `run nandboot1 || run nandboot0 ...`, unchanged); stock in
   `boot0` stays the fallback if `boot1` fails to load. Flashed from the
   NAND 2.6.37 image with `nest-boot flash` (erase, write, read-back
   verified), whose write path is proven; mainline's partitions stay
   read-only. Wi-Fi, display, inputs and USB all work after a NAND boot.
   - Size: trimmed omap2plus (wired Ethernet, HID, SDHCI, spare gadget
     functions, IPsec, tracing, perf, audit, cgroups, FAT/ext2/cramfs) and
     XZ instead of LZMA: uImage 8.04 -> 6.80 MiB (1.2 MiB spare in boot1),
     kernel in RAM 18.0 -> 15.6 MB.
   - u-boot's `nboot.i` reads the size from the uImage header, so `boot1`'s
     8 MiB is the only limit (more would run into `root1`).
   - The 2.6.37 Yocto image is no longer on NAND; RAM-boot it
     (`scripts/nest-usb-boot.sh gen2 build/tmp/deploy/images/nest-gen2`)
     to change the boot order (`nest-boot stock`) or reflash, since mainline
     cannot write the u-boot environment yet.

   (A soft `reboot` after a RAM boot used to lose USB until the display
   was held; fixed by patch 0007, see phase 6.)
8. **Yocto upgrade** (scarthgap → wrynose) becomes straightforward.
   *Done* (2026-10-21): wrynose 6.0 LTS, tag yocto-6.0.4. There is no
   combined poky repository after 5.2, so the build uses three checkouts:
   `openembedded-core`, `bitbake` and `meta-yocto` (for `meta-poky`), next
   to the old `poky`. Build directory `build-wrynose` (downloads shared
   with `build/downloads`):

       export PATH=$PWD/host-tools/usr/bin:$PATH   # chrpath, diffstat, lz4
       source openembedded-core/oe-init-build-env build-wrynose
       bitbake nest-image-initramfs virtual/kernel u-boot-nest x-loader-nest

   The image has the same packages as before (busybox 1.37, musl 1.2.6,
   wpa_supplicant 2.11, dropbear 2025.89, ...) and everything checked on
   the board: USB ssh, Wi-Fi first try, display, inputs, battery, rw
   /data, fw_setenv, NTP. The dropbear host key in /data is kept.
   u-boot and x-loader are still built with the 2008 toolchain and are
   identical apart from their build timestamps. The 2.6.37 `nest-gen2`
   machine is no longer built; its last images stay in `build/tmp/deploy`.
   Changes needed:
   - Every recipe: `${WORKDIR}` → `${UNPACKDIR}` for its files and `S`; git
     checkouts are now `${UNPACKDIR}/${BP}`.
   - `nest-tiny`: `DISTRO_FEATURES_OPTED_OUT = "*"` (wrynose would add
     opengl, ptest, multiarch, ... by default).
   - Kernel patches need `Upstream-Status:` (QA error now); the build path
     in the generated `mach-types.h` is a `buildpaths` error now: patch 0009
     keeps only `arch/...`.
   - wpa_supplicant 2.11 enables OWE, which needs ECDH that the internal
     TLS lacks: disabled with SAE, DPP and EAP-pwd.
   - The legacy toolchain recipe overrides `uninative_changeinterp` instead
     of removing it from `SSTATEPOSTUNPACKFUNCS` (that gave its sstate
     tasks different signatures on re-parse).
   - busybox 1.37 no longer builds `ifconfig`, `route` or `netstat`:
     `nest-usb-net` uses `ip` (without it usb0 and lo stayed down).

## Sources

- Mainline: `drivers/net/wireless/ti/wl12xx/{main.c,wl12xx.h}`,
  `wlcore/{ini.h,sdio.c}`.
- linux-firmware `ti-connectivity/` (GitLab mirror).
- Nest 2.6.37: `arch/arm/mach-omap2/board-diamond.c` (ECC `OMAP_ECC_BCH4_CODE_HW`,
  partitions, devices), `drivers/net/wireless/wl12xx/wl1271_ini.h`.
