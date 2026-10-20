//! OMAP3 USB BootROM / X-Loader uploader for RAM-booting a Nest Gen 1/2.
//!
//! A port of omap_loader (GPLv2) that follows NoLongerEvil's omapLoaderUsb.js
//! instead of the C original. On some hosts the C loader's first-stage upload
//! fails (LIBUSB_ERROR_PIPE, then LIBUSB_ERROR_NO_DEVICE after 512 bytes) while
//! NLE's works. usbmon showed the bytes on the wire are identical; the C loader
//! is simply too fast, and the BootROM disconnects when the boot command, the
//! length and the first data packet arrive back to back. So every bulk write
//! here goes out in 512-byte chunks with a 1 ms pause before each one, and the
//! same device is reopened for the X-Loader stage (the BootROM hands its USB
//! connection to X-Loader without re-enumerating).
//!
//! Usage matches omap_loader:
//!   nest-loader -f x-load.bin -f u-boot.bin -a 0x80100000 \
//!       -f uImage -a 0x80A00000 -j 0x80100000 [-v]

use std::time::{Duration, Instant};
use std::{env, fs, path::Path, process, thread};

use rusb::{Device, DeviceHandle, GlobalContext};

const OMAP_VENDOR_ID: u16 = 0x0451;
const OMAP_PRODUCT_ID: u16 = 0xd00e;
const OMAP_BASE_ADDRESS: u32 = 0x4020_0000;
const OMAP_PERIPH_BOOT: u32 = 0xf003_0002;
const OMAP_ASIC_ID_LEN: usize = 69;

const EP_IN: u8 = 0x81;
const EP_OUT: u8 = 0x01;

const USB_TIMEOUT: Duration = Duration::from_millis(1000);
const DEVICE_TIMEOUT: Duration = Duration::from_secs(60);
const MAX_CHUNK: usize = 512;
const CHUNK_GAP: Duration = Duration::from_millis(1);
const XLOADER_SETTLE: Duration = Duration::from_millis(20);
const XLOADER_MAX_READ_FAILURES: u32 = 3;

/// PACK4('U','S','B','x') from the X-Loader USB protocol: the four ASCII
/// bytes in little-endian order.
const fn pack4(tag: &[u8; 4]) -> u32 {
    u32::from_le_bytes(*tag)
}

const USBLOAD_CMD_FILE: u32 = pack4(b"USBs"); // host -> x-load: size + address
const USBLOAD_CMD_FILE_REQ: u32 = pack4(b"USBf"); // x-load asks for the next file
const USBLOAD_CMD_JUMP: u32 = pack4(b"USBj"); // host -> x-load: execute
const USBLOAD_CMD_ECHO_SZ: u32 = pack4(b"USBn"); // x-load confirms the size
const USBLOAD_CMD_REPORT_SZ: u32 = pack4(b"USBo"); // x-load confirms receipt
const USBLOAD_CMD_MESSAGE: u32 = pack4(b"USBm"); // x-load debug string

type Result<T> = std::result::Result<T, String>;

struct Upload {
    name: String,
    data: Vec<u8>,
    addr: u32,
}

struct Args {
    files: Vec<Upload>,
    jump: Option<u32>,
    vendor: u16,
    product: u16,
    verbose: bool,
}

macro_rules! info {
    ($args:expr, $($fmt:tt)*) => {
        if $args.verbose {
            println!("[+] {}", format!($($fmt)*));
        }
    };
}

fn usage() -> ! {
    eprintln!(
        "nest-loader {}\n\
         Usage: nest-loader [options] -f first-stage [-f file -a addr]...\n\
         Options:\n  \
           -f, --file      file to upload; the first goes to 0x{:08x} via the BootROM,\n                  \
                           later ones need -a and go through X-Loader\n  \
           -a, --addr      load address of the preceding file\n  \
           -j, --jump      address to jump to afterwards (default: second file's address)\n  \
           -i, --vendor    USB vendor ID to wait for (default 0x{:04x})\n  \
           -p, --product   USB product ID to wait for (default 0x{:04x})\n  \
           -v, --verbose   print each protocol step\n  \
           -h, --help      show this message",
        env!("CARGO_PKG_VERSION"),
        OMAP_BASE_ADDRESS,
        OMAP_VENDOR_ID,
        OMAP_PRODUCT_ID
    );
    process::exit(2);
}

fn parse_u32(s: &str) -> Result<u32> {
    let parsed = match s.strip_prefix("0x").or_else(|| s.strip_prefix("0X")) {
        Some(hex) => u32::from_str_radix(hex, 16),
        None => s.parse(),
    };
    parsed.map_err(|_| format!("invalid number '{s}'"))
}

fn parse_u16(s: &str) -> Result<u16> {
    u16::try_from(parse_u32(s)?).map_err(|_| format!("'{s}' does not fit in 16 bits"))
}

fn parse_args() -> Result<Args> {
    let mut args = Args {
        files: Vec::new(),
        jump: None,
        vendor: OMAP_VENDOR_ID,
        product: OMAP_PRODUCT_ID,
        verbose: false,
    };
    // Addresses are filled in by -a; 0 means "not given yet".
    let mut it = env::args().skip(1);
    while let Some(opt) = it.next() {
        let mut value = |name: &str| it.next().ok_or_else(|| format!("{name} needs a value"));
        match opt.as_str() {
            "-f" | "--file" => {
                let path = value("-f")?;
                let data = fs::read(&path).map_err(|e| format!("reading '{path}': {e}"))?;
                if data.is_empty() {
                    return Err(format!("'{path}' is empty"));
                }
                let name = Path::new(&path)
                    .file_name()
                    .map(|n| n.to_string_lossy().into_owned())
                    .unwrap_or(path);
                let addr = if args.files.is_empty() { OMAP_BASE_ADDRESS } else { 0 };
                args.files.push(Upload { name, data, addr });
            }
            "-a" | "--addr" => {
                let addr = parse_u32(&value("-a")?)?;
                match args.files.len() {
                    0 => return Err("-a must follow a -f".into()),
                    1 => return Err("the first file always loads at the BootROM address; drop its -a".into()),
                    _ => args.files.last_mut().unwrap().addr = addr,
                }
            }
            "-j" | "--jump" => args.jump = Some(parse_u32(&value("-j")?)?),
            "-i" | "--vendor" => args.vendor = parse_u16(&value("-i")?)?,
            "-p" | "--product" => args.product = parse_u16(&value("-p")?)?,
            "-v" | "--verbose" => args.verbose = true,
            "-h" | "--help" => usage(),
            other => return Err(format!("unknown option '{other}'")),
        }
    }

    if args.files.is_empty() {
        usage();
    }
    if let Some(f) = args.files.iter().skip(1).find(|f| f.addr == 0) {
        return Err(format!("'{}' needs a load address (-a)", f.name));
    }
    Ok(args)
}

/// Polls the device list as fast as possible: the BootROM only waits briefly
/// for a host before falling through to NAND boot.
fn wait_for_device(args: &Args) -> Result<Device<GlobalContext>> {
    info!(args, "scanning for USB device {:04x}:{:04x} (timeout {}s)...",
        args.vendor, args.product, DEVICE_TIMEOUT.as_secs());
    let deadline = Instant::now() + DEVICE_TIMEOUT;
    while Instant::now() < deadline {
        let devices = rusb::devices().map_err(|e| format!("listing USB devices: {e}"))?;
        let found = devices.iter().find(|d| {
            d.device_descriptor()
                .map(|desc| desc.vendor_id() == args.vendor && desc.product_id() == args.product)
                .unwrap_or(false)
        });
        if let Some(dev) = found {
            info!(args, "found {:04x}:{:04x} on bus {} address {}",
                args.vendor, args.product, dev.bus_number(), dev.address());
            return Ok(dev);
        }
        thread::yield_now();
    }
    Err(format!(
        "timed out after {}s waiting for {:04x}:{:04x}",
        DEVICE_TIMEOUT.as_secs(),
        args.vendor,
        args.product
    ))
}

struct Session {
    handle: DeviceHandle<GlobalContext>,
    iface: u8,
}

impl Session {
    /// Opens without setting a configuration and claims the first interface,
    /// as NLE does.
    fn open(dev: &Device<GlobalContext>) -> Result<Self> {
        let iface = dev
            .config_descriptor(0)
            .ok()
            .and_then(|c| {
                c.interfaces()
                    .next()
                    .and_then(|i| i.descriptors().next())
                    .map(|d| d.interface_number())
            })
            .unwrap_or(0);
        let handle = dev.open().map_err(|e| match e {
            rusb::Error::Access => format!(
                "opening device: {e} (add a udev rule for 0451:d00e, or run with sudo)"
            ),
            _ => format!("opening device: {e}"),
        })?;
        handle
            .claim_interface(iface)
            .map_err(|e| format!("claiming interface {iface}: {e}"))?;
        Ok(Session { handle, iface })
    }

    fn read(&self, buf: &mut [u8]) -> Result<usize> {
        self.handle
            .read_bulk(EP_IN, buf, USB_TIMEOUT)
            .map_err(|e| format!("bulk read: {e}"))
    }

    fn write(&self, data: &[u8]) -> Result<()> {
        let total = data.len();
        let mut sent = 0;
        for chunk in data.chunks(MAX_CHUNK) {
            // Also before the first chunk: the BootROM drops off the bus if
            // the boot command, length and first data packet arrive within
            // ~60 us of each other (usbmon); NLE's Node overhead spaces them
            // ~100-400 us apart.
            thread::sleep(CHUNK_GAP);
            let mut off = 0;
            while off < chunk.len() {
                let n = self
                    .handle
                    .write_bulk(EP_OUT, &chunk[off..], USB_TIMEOUT)
                    .map_err(|e| format!("bulk write of {total} bytes failed after {}: {e}", sent + off))?;
                off += n;
            }
            sent += chunk.len();
        }
        Ok(())
    }
}

impl Drop for Session {
    fn drop(&mut self) {
        let _ = self.handle.release_interface(self.iface);
    }
}

fn first_stage(s: &Session, args: &Args) -> Result<()> {
    let first = &args.files[0];

    let mut asic = [0u8; 0x200];
    let n = s.read(&mut asic).map_err(|e| format!("reading ASIC ID: {e}"))?;
    if n < OMAP_ASIC_ID_LEN {
        return Err(format!("ASIC ID too short: {n} bytes (expected {OMAP_ASIC_ID_LEN})"));
    }
    info!(args, "ASIC ID: {}", hex(&asic[..OMAP_ASIC_ID_LEN]));

    s.write(&OMAP_PERIPH_BOOT.to_le_bytes())
        .map_err(|e| format!("sending peripheral boot command: {e}"))?;
    s.write(&(first.data.len() as u32).to_le_bytes())
        .map_err(|e| format!("sending first-stage length: {e}"))?;
    info!(args, "uploading '{}' ({} bytes) to 0x{:08x}", first.name, first.data.len(), first.addr);
    s.write(&first.data)
        .map_err(|e| format!("sending '{}': {e}", first.name))?;
    info!(args, "first stage '{}' sent", first.name);
    Ok(())
}

fn word(buf: &[u8], i: usize) -> u32 {
    u32::from_le_bytes(buf[i * 4..i * 4 + 4].try_into().unwrap())
}

fn other_files(s: &Session, args: &Args, jump: u32) -> Result<()> {
    let mut buf = [0u8; 512];
    let mut cur = 1;
    let mut failures = 0;

    while cur < args.files.len() {
        let f = &args.files[cur];
        let n = match s.read(&mut buf) {
            Ok(n) => n,
            Err(e) => {
                failures += 1;
                eprintln!("[-] reading X-Loader opcode ({failures}/{XLOADER_MAX_READ_FAILURES}): {e}");
                if failures >= XLOADER_MAX_READ_FAILURES {
                    return Err("X-Loader stopped responding".into());
                }
                thread::sleep(Duration::from_secs(2));
                continue;
            }
        };
        if n < 8 {
            return Err(format!("X-Loader opcode too short: {n} bytes"));
        }

        match word(&buf, 0) {
            USBLOAD_CMD_FILE_REQ => {
                let mut cmd = [0u8; 12];
                cmd[0..4].copy_from_slice(&USBLOAD_CMD_FILE.to_le_bytes());
                cmd[4..8].copy_from_slice(&(f.data.len() as u32).to_le_bytes());
                cmd[8..12].copy_from_slice(&f.addr.to_le_bytes());
                s.write(&cmd)?;
                info!(args, "uploading '{}' ({} bytes) to 0x{:08x}", f.name, f.data.len(), f.addr);
            }
            USBLOAD_CMD_ECHO_SZ => {
                let size = word(&buf, 1);
                if size as usize != f.data.len() {
                    return Err(format!("X-Loader expects {size} bytes for '{}', file is {}", f.name, f.data.len()));
                }
                s.write(&f.data).map_err(|e| format!("sending '{}': {e}", f.name))?;
            }
            USBLOAD_CMD_REPORT_SZ => {
                let size = word(&buf, 1);
                if size as usize != f.data.len() {
                    return Err(format!("X-Loader received {size} bytes of '{}', file is {}", f.name, f.data.len()));
                }
                info!(args, "X-Loader confirmed '{}'", f.name);
                cur += 1;
            }
            USBLOAD_CMD_MESSAGE => {
                let msg = &buf[4..n];
                let end = msg.iter().position(|&b| b == 0).unwrap_or(msg.len());
                info!(args, "X-Loader: {}", String::from_utf8_lossy(&msg[..end]));
            }
            op => {
                return Err(format!(
                    "unknown X-Loader opcode 0x{op:08x} ('{}')",
                    String::from_utf8_lossy(&buf[0..4])
                ));
            }
        }
    }

    let mut cmd = [0u8; 12];
    cmd[0..4].copy_from_slice(&USBLOAD_CMD_JUMP.to_le_bytes());
    cmd[4..8].copy_from_slice(&jump.to_le_bytes());
    s.write(&cmd).map_err(|e| format!("sending jump command: {e}"))?;
    info!(args, "jumped to 0x{jump:08x}");
    Ok(())
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

fn run(args: &Args) -> Result<()> {
    for f in &args.files {
        println!("File '{}' at 0x{:08x}, size {}", f.name, f.addr, f.data.len());
    }

    let dev = wait_for_device(args)?;
    {
        let s = Session::open(&dev)?;
        first_stage(&s, args)?;
    }
    if args.files.len() == 1 {
        println!("[+] first stage sent; nothing else to upload");
        return Ok(());
    }

    // X-Loader takes over the BootROM's USB connection, so the same device
    // reappears in the list rather than a new one.
    thread::sleep(XLOADER_SETTLE);
    let jump = args.jump.unwrap_or(args.files[1].addr);
    let dev = wait_for_device(args)?;
    let s = Session::open(&dev)?;
    other_files(&s, args, jump)?;
    println!("[+] uploaded {} files, jumped to 0x{jump:08x}", args.files.len());
    Ok(())
}

fn main() {
    let args = parse_args().unwrap_or_else(|e| {
        eprintln!("[-] {e}");
        process::exit(2);
    });
    if let Err(e) = run(&args) {
        eprintln!("[-] {e}");
        process::exit(1);
    }
}
