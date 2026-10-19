#building

* MACHINE=nest-gen1 bitbake linux-nest u-boot-nest x-loader-nest
* bash scripts/nest-usb-boot.sh gen2 build/tmp/deploy/images/nest-gen2 tools/omap_loader/omap_loader
