1. button is on the flex
    * between the base and the main processor



Questions
* i wonder if the base board is programmed over uart?
* Should i be ignoring all of hte build folder  
    * i have local.confs in there for the wifi, but is there other stuff?
    * why did it want me to do that vs the other way
    root@nest-gen2:~# wpa_passphrase "MY_SSID" "MY_PASSPHRASE" > /tmp/wpa.conf
    root@nest-gen2:~# wpa_supplicant -B -D nl80211,wext -i wlan0 -c /tmp/wpa.conf
