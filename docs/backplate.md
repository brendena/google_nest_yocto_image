# Backplate, motion and light sensing (Nest Gen 2)

Reference notes from bring-up on unit 02AA01AC22140223 (Gen 2 / J49, nlmodel
Display-2.8), 2026-10-20. The protocol section was worked out offline from the
stock firmware in the NAND backup (root0, stock kernel built 2019-09-12, the
same source tree as Nest's 5.9–6.1 releases). Nothing here has been checked
against a live backplate yet.

Confidence markers:

- **confirmed**: read directly from code or data tables in the stock binaries.
- **inferred**: from nearby log strings, payload sizes or naming. Treat it as
  a hypothesis until it's checked on a live backplate.

## Where motion and light sensing actually come from

| Fact | Evidence |
|---|---|
| Production Gen 2 has **no SI1143** proximity/light sensor | Kernel `board-diamond.c` registers `si1143` (I²C 0x5A) only in `diamond_development_i2c_2_info`, and the header comment says "Si1143 … (Development Only)". Stock `/etc/nestlabs/product.config`: `hasproximitysensor = 0`. |
| Motion sensing is a **near-field PIR** read by the **backplate MCU** | `product.config`: `hasnearpirsensor = 1`, `nearpirthreshold = 15`. |
| Ambient light also comes from the backplate | `nlclient` handles `MSG_ALS` (visible + IR) and `MSG_ALS_BUF` from the backplate. |
| Temperature and humidity come from the backplate | `MSG_TEMP` handler logs `temp message %g %g`. |
| Backplate link is **`/dev/ttyO2`**, no flow control | `product.config`: `backplateserialdevice = /dev/ttyO2`, `backplateflowcontrol = 0`. |
| Backplate MCU is likely a TI **MSP430** | *inferred:* stock firmware talks about its "BSL" (MSP430 bootstrap loader) for backplate firmware updates. |

The kernel driver `diamond-backplate` (`arch/arm/mach-omap2/board-diamond-backplate.c`) exposes:

| sysfs | GPIO | Meaning |
|---|---|---|
| `/sys/devices/platform/diamond-backplate/detect#` | gpio65 | Backplate attached, active low: `1` = **not attached** (what we see on USB) |
| `/sys/devices/platform/diamond-backplate/reset` | gpio104 | Backplate MCU reset (stock uses it for "hard reset") |

With the display unit off its base on USB, `detect#` reads 1 and `ttyO2` receives
nothing, so none of this can be tested in that setup.

## Safety

The backplate switches the HVAC relays. Rules for any experiment:

1. Prefer a **bench backplate**: powered from a 24 VAC transformer with nothing
   wired to the HVAC terminals. If it's on the wall, assume the equipment can run.
2. Start by **listening only**: open `ttyO2` at 115200 8N1 and log frames. Send
   nothing.
3. **Never send** `0x82` (circuit/switch change) or any of the other commands
   marked "never send" below.
4. **Never run** `nlbpupdater` or send the firmware-update commands
   (`0x91`/`0x92`/`0x93`). They reflash the backplate MCU.
5. Never run the stock Wi-Fi calibrator either (separate issue; it can rewrite the
   per-unit NVS on system-config).

## Serial link (confirmed)

From `nlclient`'s serial-open routine (`0x1dae2c`):

- `open("/dev/ttyO2", O_RDWR)`, then `termios` zeroed except
  `c_cflag = 0x18B2` = `B115200 | CS8 | CREAD | CLOCAL`, i.e. **115200 baud, 8N1,
  raw, no flow control** (`CRTSCTS` is only ORed in when `backplateflowcontrol=1`).
- `VMIN = 1`, `VTIME = 1`.
- The code also uses `tcsendbreak(fd, …)`, `tcflush`, `tcdrain` and
  `ioctl(FIONREAD)`.

## Frame format (confirmed)

From the frame builder (`0x1daf50`) and reader (`0x1db17c`, `0x1db25c`):

```
offset  0   1   2   3       5       7              7+len
       +---+---+---+-------+-------+--------------+-------+
       |D5 |AA |96 | type  |  len  |   payload    |  crc  |
       +---+---+---+-------+-------+--------------+-------+
                     u16 LE  u16 LE  len bytes      u16 LE
                   \__________ CRC covers these __________/
```

- Start bytes `D5 AA 96`. The builder writes them as `mvn` immediates, so they
  don't appear as a byte string in the binary. The reader resynchronises on them
  byte by byte.
- `len` is the payload length only. The receiver rejects `len > 1024`.
- **CRC-16/XMODEM**: polynomial `0x1021`, initial value `0x0000`, no
  reflection, no final XOR, over `type`, `len` and `payload`, stored little-endian.
  Implemented by `crc16_ccitt()` in stock `libnlappcore.so` (table starts
  `0000 1021 2042 3063`). Check value: `"123456789"` → `0x31C3`.

```python
def crc16_xmodem(data, crc=0):
    for b in data:
        crc ^= b << 8
        for _ in range(8):
            crc = ((crc << 1) ^ 0x1021) & 0xFFFF if crc & 0x8000 else (crc << 1) & 0xFFFF
    return crc
```

## Messages from the backplate (confirmed)

Wire type → controller event, from the byte table at `0x414CE0` in `nlclient`
(lookup `0x1dd800`). Payload sizes are *inferred* from each handler's length
check.

| Wire | Message | Payload | Notes |
|---|---|---|---|
| `0x01` | Log | – | backplate log text |
| `0x02` | **Temp** | 4 | `int16` temperature at [0] (scale not yet confirmed); `uint16` humidity at [2] in tenths of %, `0xFFFF` = invalid (handler clamps to 1000 and divides by 10) |
| `0x04` | Wires | – | which HVAC terminals have wires |
| `0x05` | **PIR** | 4 | two `u16` (logged as `pir msg (0x%04x 0x%04x)`) |
| `0x06` | AckSwitch | – | reply to a switch change (`0x82`) |
| `0x07` | **NearPir** | 2 | `u16`; stock threshold 15 |
| `0x08` | Prox | – | (production config says no proximity sensor) |
| `0x09` | Pins | – | |
| `0x0A` | **ALS** | 4 | ambient light: visible + IR (`ALS vis. %d`, `ALS infra. %d`) |
| `0x0B` | Pwr | – | |
| `0x0C` | Sensor | 14 | |
| `0x0E` | Power | 4 | |
| `0x10` | FwId | 3 | |
| `0x11` | UpdateAck | – | firmware update flow |
| `0x12` | FwId2 | – | |
| `0x13` | Wakeup | – | |
| `0x14` | WakeupVec | – | wake reason bits (PIR, near PIR, ALS masks) |
| `0x15` / `0x16` | Thermopile / ThermopileWakeCrossing | – | product.config: `hasthermopilesensor = 0` |
| `0x17` | BPStatus | – | |
| `0x18` | FwVers | – | |
| `0x19` | FwInfo | – | |
| `0x1B`–`0x1D` | BslVers / BslInfo / BslId | – | bootloader identity |
| `0x1E` | Model | – | |
| `0x1F` | Serial | – | |
| `0x21` | IPSStatus | – | |
| `0x22`–`0x24` | TempBuf / TempBuf2 / TempBuf3 | n × sample | buffered history, sent after wake |
| `0x25` | NearPirBuf | n × sample | |
| `0x26` | ThermopileBuf | n × sample | |
| `0x27` | PirBuf | n × sample | |
| `0x28` | ProxBuf | n × sample | |
| `0x29` | AlsBuf | n × sample | |
| `0x2B` | PwrBuf | n × sample | |
| `0x2F` | EndBuf | – | end of buffered data; display unit answers with an ACK |
| `0x30` | ErrorVector | – | |
| `0x31` | OCError | – | over-current |
| `0x32` | TPError | – | |
| `0x38` | Error | – | |

## Commands to the backplate (codes confirmed, names inferred)

Every send goes through `Send(this, type, buf, len)` at `0x1c54d4`. The codes
below are the `r1` constants at its call sites; the names come from nearby log
strings.

| Wire | Probable meaning | Safe to send? |
|---|---|---|
| `0x82` | **Circuit / switch change**, payload `[circuit 0–12, state]` (confirmed from `0x1c558c`) | **NEVER** |
| `0x83` | Wire-state ACK / restart message flow | not until understood |
| `0x85`, `0x86`, `0x89`, `0x8A` | Sent on corrupt-event and description paths; meaning unclear | **no** |
| `0x8B` | Set MCU mode | no |
| `0x8C` | Request BP status | probably (read-only) |
| `0x8F` | Wire ACK | not until understood |
| `0x90` | Request pins/wires (part of the "describe yourself" sequence) | probably |
| `0x91` / `0x92` / `0x93` | Begin firmware update / send S-record / end update | **NEVER** |
| `0x98`, `0x99`, `0x9B`–`0x9F` | Requests for firmware ID/version/info, BSL ID/version/info, serial | probably (read-only) |
| `0xA1` | Quiet (sleep, with max sleep seconds) | no |
| `0xA2` | Flush buffers | no |
| `0xA3` / `0xC3` | End-of-buffers ACK | not until understood |
| `0xA4` | Set wakeup mask | no |
| `0xB1`–`0xBA` | Thresholds (ALS, temperature), temperature compensation mode | no |
| `0xC0` | Power-steal mode / `MSG_DISABLE_PS_WHILE_SWITCHED` | **NEVER** |
| `0xC2` | Unclear (seen near update and other paths) | no |
| `0xC4` / `0xC5` / `0xC6` | Get errors / OC errors / TP errors | probably (read-only) |
| `0xFF` | Reset (stock then waits for a wire-state response) | not until understood |

Also never touch the safety-temperature settings (`SetSafetyTemp`,
`ClearSafetyTempData`) or the HVAC lockout logic.

## Open questions for the first live test

1. Does the backplate stream sensor frames on its own, or only after the display
   unit sends something (stock does a reset/describe/ACK sequence at start-up)?
   A listen-only capture answers this.
2. Temperature scale for `MSG_TEMP` [0] (probably hundredths of °C).
3. Exact field layout of `MSG_PIR`, `MSG_ALS` and the `*_BUF` samples.
4. Whether the display unit stays powered between unplugging USB and seating on
   the base (battery), or whether a bench backplate is needed for RAM-boot tests.

## Related devices on the display unit (all confirmed on hardware)

| Device | Path | Notes |
|---|---|---|
| Ring | `/dev/input/event1`, `avago-adbs-a330` (I²C 2-0057) | `REL_X`; clockwise is negative; ~13,000 counts per turn |
| Display press | `/dev/input/event2`, `twl4030_pwrbutton` | `KEY_POWER` (116) down/up |
| Piezo | `/dev/input/event0`, `pwm-beeper` | `EV_SND`/`SND_TONE` |
| Backlight | `/sys/class/backlight/3-0036` (LM3530) | max 120 |
| Display | `/dev/fb0`, 320×320 XRGB8888 | Tianma TM025ZDZ01; needs `nlmodel=Display-2.8` |
| Battery voltage | `/sys/class/hwmon/hwmon0/device/in0_battery_type` (TWL4030 MADC ADCIN0) | volts = value × 3 / 1000 (1:3 divider), as stock `nlReadBatteryLevel()` in `libnlapputils.so` does; ~3.90 V on USB. `in12_main_battery_voltage` is *not* the battery (reads ~160). No `power_supply` class. |
| USB supply | `…/in8_vbus` | mV, ~5000 when plugged in |
| Battery disconnect | `/sys/devices/platform/diamond-battery/disconnect` (gpio161, output) | Cuts the battery off. **Never write it.** |

The kernel's `input_event` is 16 bytes (32-bit `timeval`). musl's
`struct input_event` is 24 bytes, so don't use it to read these devices.

## How this was derived

- `nlclient` is stripped. Strings were tied to code by resolving
  `movw`/`movt` address pairs (and `ldr`+`add pc` literals) in an `objdump -d`
  listing made with the Yocto `arm-poky-linux-musleabi-objdump`.
- Key addresses in stock `nlclient` (BuildID `31ee6d0a…`): serial open `0x1dae2c`,
  frame build `0x1daf50`, CRC check `0x1db17c`, frame reader `0x1db25c`, event
  dispatcher `0x1cb798` (jump table `0x1cb7d0`), wire→event table `0x414CE0`,
  event names `0x414BC0`, send helper `0x1c54d4`, switch command `0x1c558c`.
