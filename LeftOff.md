* Follow the same steps as jailbreak thermostat
    * https://docs.nolongerevil.com/hosted/installation
    * but When in DFU mode use
        * bash scripts/nest-usb-boot.sh gen2 build/tmp/deploy/images/nest-gen2


* got the Uart from the Uart working.  
* ssh -o StrictHostKeyChecking=no -o UserKnownHostsFile=/dev/null root@192.168.7.2
    * need to wait currently 30 seconds to allow ssh server time.  Else you'll be rejected for ever 
* now it boots a program at start!!!!
    * wifi working
    * usb working
    * rotation knob working
    * piezo sensors working

* working on updating to a newer kernel version









* doens't work because it's on the backplate
    * motion sensing - on the front but routes to the back
    * tempiture
    * 

backplate - don't really care about now
* The backplate: temperature and humidity sensing, plus the relays that switch your heating and cooling. This is the core thermostat function but also the risky one, so keep the Nest off its wall base, or at least have the HVAC breakers off, while we work on it. Stock firmware talks to the backplate's own microcontroller over a serial link, and I'd start by only listening to that link.