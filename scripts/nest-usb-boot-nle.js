// RAM-boot a Yocto build on a Nest Gen 1/2 using NoLongerEvil's USB loader
// (flashOmap from the installer's omapLoaderUsb.js). Use this when
// omap_loader fails with LIBUSB_ERROR_PIPE / NO_DEVICE on the first stage.
// Nothing is written to flash.
//
// Usage (run with the installer's Electron binary in Node mode):
//   ELECTRON_RUN_AS_NODE=1 tools/nle-installer/nolongerevil-installer \
//       scripts/nest-usb-boot-nle.js gen1|gen2 <deploy-dir>
//
// tools/nle-installer is the unpacked AppImage (unsquashfs at the ELF end
// offset). Start this, then hold the display down for 10-15 s.
"use strict";
const fs = require("fs");
const path = require("path");

const [gen, deploy] = process.argv.slice(2);
if (!/^gen[12]$/.test(gen || "") || !deploy) {
    console.error("usage: nest-usb-boot-nle.js gen1|gen2 <deploy-dir>");
    process.exit(2);
}

const root = path.resolve(__dirname, "..");
const { flashOmap } = require(path.join(root,
    "tools/nle-installer/resources/app.asar/dist-electron/omapLoaderUsb.js"));

const kernel = fs.readdirSync(deploy)
    .filter((f) => /^uImage-initramfs-.*\.bin$/.test(f))
    .map((f) => path.join(deploy, f))[0];

// Same load addresses as nest-usb-boot.sh / NoLongerEvil's usb-handler.js.
const files = [
    { path: path.join(deploy, `x-load-${gen}.bin`) },
    { path: path.join(deploy, "u-boot.bin"), addr: 0x80100000 },
    { path: kernel, addr: 0x80a00000 },
];
for (const f of files) {
    if (!f.path || !fs.existsSync(f.path)) {
        console.error(`missing: ${f.path || "uImage-initramfs-*.bin"}`);
        process.exit(1);
    }
}

flashOmap(files, { jumpTarget: 0x80100000, verbose: true })
    .then(() => console.log("[+] done; u-boot should now bootm 0x80a00000"))
    .catch((err) => {
        console.error(`[-] ${err.message || err}`);
        process.exit(1);
    });
