* output all the usb commands to a file
sudo cat /sys/kernel/debug/usb/usbmon/1u > ~/Documents/Nest/usbmon-nle_rust.txt
* grep for ip address
ip -br addr | grep 192.168.7