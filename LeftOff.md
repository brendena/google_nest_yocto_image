* Follow the same steps as jailbreak thermostat
    * https://docs.nolongerevil.com/hosted/installation
    * but When in DFU mode use
        * bash scripts/nest-usb-boot.sh gen2 build/tmp/deploy/images/nest-gen2


* got the Uart from the Uart working.  
* ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@192.168.7.2
    * need to wait currently 30 seconds to allow ssh server time.  Else you'll be rejected for ever 


* What AI wants to do next

USB networking: add CDC-ECM to the USB gadget next to the serial port, with a static usb0 address, so you can ssh root@192.168.7.2. At this point I'd also set a real root password or add your SSH key.
Backups over that link: stream nanddump of every partition to your PC. That's much faster and more reliable than over the serial console.
Bring-up: the display, Wi-Fi with this unit's calibration file, and the sensors.